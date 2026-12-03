#include "soapy_rsa/rsa_device.hpp"

#include "RSA_API.h"
#include "soapy_rsa_private/rsa_api.hpp"

#include <SoapySDR/Constants.h>
#include <SoapySDR/Device.hpp>
#include <SoapySDR/Errors.h>
#include <SoapySDR/Formats.h>
#include <SoapySDR/Logger.h>
#include <SoapySDR/Logger.hpp>
#include <SoapySDR/Types.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <exception>
#include <expected>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace soapy_rsa {
namespace {

using namespace RSA_API;

constexpr std::string_view gain_ref = "REF";
constexpr std::string_view gain_tg = "TG";
constexpr std::string_view gain_att = "ATT";

// GNSS_SATSYS by the names of the gnss_system setting
constexpr auto gnss_systems = std::to_array<std::pair<std::string_view, GNSS_SATSYS>>(
    {{"gps+glonass", GNSS_GPS_GLONASS}, {"gps+beidou", GNSS_GPS_BEIDOU}, {"gps", GNSS_GPS}, {"glonass", GNSS_GLONASS}, {"beidou", GNSS_BEIDOU}});

// Highest tuning frequency by model, from the data sheets. The RSA306 and 500A series share the 40 MHz IQ stream.
struct Model {
  std::string_view prefix;
  double max_hz;
};
constexpr auto models = std::to_array<Model>({{.prefix = "RSA306", .max_hz = 6.2e9},
                                              {.prefix = "RSA503", .max_hz = 3e9},
                                              {.prefix = "RSA505", .max_hz = 3e9},
                                              {.prefix = "RSA507", .max_hz = 7.5e9},
                                              {.prefix = "RSA513", .max_hz = 13.6e9},
                                              {.prefix = "RSA518", .max_hz = 18e9}});

FREQREF_SOURCE reference_source(std::string_view name) {
  if(name == "gnss") {
    return FRS_GNSS;
  }
  return name == "external" ? FRS_EXTREF : FRS_INTERNAL;
}

// An unknown type gets the range of the RSA507A, the model the module was run on
double model_max_frequency_hz(std::string_view type) {
  for(auto const &model : models) {
    if(type.starts_with(model.prefix)) {
      return model.max_hz;
    }
  }
  return 7.5e9; // NOLINT(readability-magic-numbers): the RSA507 row of the table
}

// The name was checked against the table when it was set
GNSS_SATSYS gnss_system_of(std::string_view name) {
  for(auto const &[system_name, system] : gnss_systems) {
    if(system_name == name) {
      return system;
    }
  }
  return gnss_systems.front().second;
}

// "true"/"false"; the old preamp values auto and on mean true, off means false
std::optional<bool> parse_bool(std::string_view value, bool legacy_preamp = false) {
  if(value == "true" || (legacy_preamp && (value == "auto" || value == "on"))) {
    return true;
  }
  if(value == "false" || (legacy_preamp && value == "off")) {
    return false;
  }
  return std::nullopt;
}

double rate_of(int exponent) { return std::ldexp(base_rate_sps, -exponent); }

void check_status(Api const &api, ReturnStatus status, char const *what) {
  if(status != noError) {
    throw std::runtime_error(std::format("RSA {} failed: {} ({})", what, api.DEVICE_GetErrorString(status), static_cast<int>(status)));
  }
}

struct Link {
  FoundDevice device;
  bool gnss = false;
  bool tg = false;
  uint64_t tick_rate_hz = default_tick_rate_hz;
};

constexpr double impedance_ohm = 50.0;
constexpr std::chrono::microseconds read_poll_interval{200}; // readStream waits for the next block in these steps

// Volts into 50 ohm of a signal at the reference level: |x| = 1 in CF32
double reference_volts(double reference_dbm) { return std::sqrt(impedance_ohm * 1e-3 * std::pow(10.0, reference_dbm / 10.0)); }

// The process-wide owner of the connection. The analyzer takes one device per process, and connecting and disconnecting cost about 4 s each
// (the first disconnect; 0.2 s later), so the connection outlives the device: after the last one goes it is kept for `idle` and a device of
// the same serial reuses it. A background thread disconnects after the idle time; the destructor (process exit, or dlclose of the module)
// joins it and disconnects. Searching while connected is not known to be safe: a held or open one is listed from memory.
class Holder {
public:
  // Built after api() so that it is destroyed before it: the destructor uses the functions
  Holder() { std::ignore = api(); }
  ~Holder() {
    thread.request_stop();
    if(thread.joinable()) {
      thread.join();
    }
    std::scoped_lock const lock(mutex);
    disconnect();
  }
  Holder(Holder const &) = delete;
  Holder &operator=(Holder const &) = delete;
  Holder(Holder &&) = delete;
  Holder &operator=(Holder &&) = delete;

  // A device is made: the analyzer to use (from memory when held), and nobody else may have one. A held connection of another serial goes.
  std::expected<FoundDevice, std::string> claim(std::string const &serial) {
    std::scoped_lock const lock(mutex);
    if(alive) {
      return std::unexpected("RSA: a device is already open in this process (the API allows one)");
    }
    if(link && !serial.empty() && serial != link->device.serial) {
      disconnect();
    }
    FoundDevice chosen{};
    if(link.has_value()) {
      chosen = link->device;
    } else {
      auto const devices = search();
      if(!devices.has_value()) {
        return std::unexpected("RSA: " + devices.error());
      }
      auto const it = std::ranges::find_if(*devices, [&](FoundDevice const &device) { return serial.empty() || device.serial == serial; });
      if(it == devices->end()) {
        return std::unexpected(serial.empty() ? "RSA: no device found" : "RSA: no device with serial " + serial);
      }
      chosen = *it;
    }
    alive = true;
    ++generation;
    changed.notify_all();
    return chosen;
  }

  // The device needs the hardware: the held connection, or a new one (about 4 s). Throws.
  Link connect(Api const &api, FoundDevice const &want) {
    std::scoped_lock const lock(mutex);
    if(link.has_value()) {
      SoapySDR::log(SOAPY_SDR_DEBUG, "RSA: reusing the held connection");
      return *link;
    }
    auto const devices = search(); // the id may differ from the one of claim()
    if(!devices.has_value()) {
      throw std::runtime_error("RSA: " + devices.error());
    }
    auto const it = std::ranges::find(*devices, want.serial, &FoundDevice::serial);
    if(it == devices->end()) {
      throw std::runtime_error("RSA: no device with serial " + want.serial);
    }
    check_status(api, api.DEVICE_Connect(it->id), "DEVICE_Connect");
    Link made{.device = *it};
    try {
      check_status(api, api.CONFIG_Preset(),
                   "CONFIG_Preset"); // never ALIGN_RunAlignment: it shifted the levels by -5.6 dB until the USB cable was replugged
      check_status(api, api.REFTIME_GetTimestampRate(&made.tick_rate_hz), "REFTIME_GetTimestampRate");
      if(made.tick_rate_hz == 0) {
        throw std::runtime_error("RSA: REFTIME_GetTimestampRate returned 0");
      }
      bool gnss = false;
      made.gnss = api.GNSS_GetHwInstalled(&gnss) == noError && gnss;
      bool generator = false;
      made.tg = api.TRKGEN_GetHwInstalled(&generator) == noError && generator;
      if(made.tg) {
        api.TRKGEN_SetEnable(false); // never transmit unless asked
      }
    } catch(...) {
      api.DEVICE_Disconnect();
      throw;
    }
    vendor_api = &api;
    link = made;
    return made;
  }

  // The device is gone (stream and generator already stopped): keep the connection for the idle time
  void release() {
    std::scoped_lock const lock(mutex);
    alive = false;
    ++generation;
    until = std::chrono::steady_clock::now() + idle;
    if(!link.has_value()) {
      return;
    }
    if(idle == std::chrono::milliseconds::zero()) {
      disconnect();
    } else {
      if(!thread.joinable()) {
        thread = std::jthread([this](std::stop_token const &stop) { run(stop); });
      }
      changed.notify_all();
    }
  }

  void set_idle(std::chrono::milliseconds time) {
    std::scoped_lock const lock(mutex);
    idle = time;
  }

  void drop() {
    std::scoped_lock const lock(mutex);
    disconnect();
  }

  // The held analyzer from memory, else a search. Under mutex: a search must not overlap a connect or disconnect.
  std::expected<std::vector<FoundDevice>, std::string> devices() {
    std::scoped_lock const lock(mutex);
    if(link.has_value()) {
      return std::vector<FoundDevice>{link->device};
    }
    return search();
  }

private:
  void disconnect() { // mutex held
    if(link.has_value()) {
      vendor_api->DEVICE_Disconnect();
      link.reset();
    }
  }

  void run(std::stop_token const &stop) {
    std::unique_lock lock(mutex);
    while(!stop.stop_requested()) {
      if(!changed.wait(lock, stop, [&] { return link.has_value() && !alive; })) {
        return;
      }
      auto const seen = generation;
      if(!changed.wait_until(lock, stop, until, [&] { return generation != seen; }) && !stop.stop_requested()) {
        disconnect(); // idle for the whole time
      }
    }
  }

  std::mutex mutex;
  std::condition_variable_any changed;
  Api const *vendor_api = nullptr;
  std::optional<Link> link;
  bool alive = false; // a device exists (connected or not)
  unsigned generation = 0;
  std::chrono::milliseconds idle = keep_alive;
  std::chrono::steady_clock::time_point until;
  std::jthread thread; // last: started on the first release
};

Holder &holder() {
  static Holder instance;
  return instance;
}

// The device argument rsa_library: the vendor library to load (used by the first call of the process, see doc/user_guide.md)
std::string library_arg(SoapySDR::Kwargs const &args) {
  auto const it = args.find("rsa_library");
  return it != args.end() ? it->second : std::string{};
}

} // namespace

void set_keep_alive(std::chrono::milliseconds idle) { holder().set_idle(idle); }
void drop_connection() { holder().drop(); }

SoapySDR::KwargsList find_devices(SoapySDR::Kwargs const &args) {
  static std::atomic<bool> reported = false;
  std::ignore = api(library_arg(args)); // before holder(): the first call decides which library is loaded
  std::vector<FoundDevice> found{};
  if(auto devices = holder().devices(); devices.has_value()) {
    found = std::move(*devices);
  } else if(!reported.exchange(true)) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: {}", devices.error()));
  }
  SoapySDR::KwargsList result{};
  for(auto const &device : found) {
    if(auto const serial = args.find("serial"); serial != args.end() && serial->second != device.serial) {
      continue;
    }
    result.push_back(
        {{"driver", "rsa"}, {"serial", device.serial}, {"type", device.type}, {"label", std::format("Tektronix {} {}", device.type, device.serial)}});
  }
  return result;
}

RsaDevice::RsaDevice(SoapySDR::Kwargs const &args) {
  auto const loaded = api(library_arg(args));
  if(!loaded.has_value()) {
    throw std::runtime_error("RSA: " + loaded.error());
  }
  vendor_api = *loaded;
  api_version = version_of(*vendor_api).value_or("unknown");

  auto const get = [&](char const *key, std::string const &fallback) {
    auto const it = args.find(key);
    return it != args.end() ? it->second : fallback;
  };
  clock = get("ref_clock", "internal");
  if(clock != "internal" && clock != "external") {
    throw std::invalid_argument("RSA: ref_clock must be internal or external");
  }
  if(auto const parsed = parse_bool(get("preamp", "true"), true); parsed.has_value()) {
    preamp = *parsed;
  } else {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: preamp={} is not true or false, ignored", get("preamp", "")));
  }

  // No connection yet (it costs 4 s): the hardware is touched by the first call that needs it. The type gives the model, so the frequency range.
  auto const chosen = holder().claim(get("serial", ""));
  if(!chosen.has_value()) {
    throw std::runtime_error(chosen.error());
  }
  found = *chosen;
  serial = chosen->serial;
  type = chosen->type;
  max_frequency_hz = model_max_frequency_hz(type);
  SoapySDR::log(SOAPY_SDR_DEBUG, std::format("RSA: {} {}, API {}", type, serial, api_version));
}

// Stream and generator stop in any case: nothing streams or transmits on a connection that is held idle. The analyzer is left as a new device
// expects it (internal reference, GNSS receiver off).
RsaDevice::~RsaDevice() {
  {
    std::scoped_lock const lock(mutex);
    if(connected) {
      stop();
      if(tg_installed) {
        vendor_api->TRKGEN_SetEnable(false);
      }
      if(applied_gnss) {
        vendor_api->CONFIG_SetEnableGnssTimeRefAlign(false);
        vendor_api->GNSS_SetAntennaPower(false);
        vendor_api->GNSS_SetEnable(false);
      }
      if(applied_clock != "internal") {
        vendor_api->CONFIG_SetFrequencyReferenceSource(FRS_INTERNAL);
      }
    }
  }
  holder().release();
}

// The first call that needs the hardware (mutex held)
void RsaDevice::connect() const {
  if(connected) {
    return;
  }
  auto const link = holder().connect(*vendor_api, found);
  tick_rate_hz = link.tick_rate_hz;
  gnss_installed = link.gnss;
  tg_installed = link.tg;
  connected = true;
  SoapySDR::log(SOAPY_SDR_INFO, std::format("RSA: {} {}, API {}", type, serial, api_version));
}

bool RsaDevice::try_connect() const {
  try {
    connect();
  } catch(std::exception const &error) {
    SoapySDR::log(SOAPY_SDR_WARNING, error.what());
    return false;
  }
  return true;
}

bool RsaDevice::tg_available() const { return try_connect() && tg_installed; }

void RsaDevice::warn_failed(int status, char const *what) const {
  if(status != noError) {
    SoapySDR::log(SOAPY_SDR_WARNING,
                  std::format("RSA {} failed: {} ({})", what, vendor_api->DEVICE_GetErrorString(static_cast<ReturnStatus>(status)), status));
  }
}

size_t RsaDevice::getNumChannels(int direction) const {
  if(direction == SOAPY_SDR_RX) {
    return 1;
  }
  std::scoped_lock const lock(mutex);
  return tg_available() ? 1 : 0;
}

void RsaDevice::check(int status, char const *what) const { check_status(*vendor_api, static_cast<ReturnStatus>(status), what); }

bool RsaDevice::preamp_on() const { return preamp && reference_dbm <= preamp_max_reference_dbm; }

// Settings only change with the device stopped: stop stream, DEVICE_Stop, change, DEVICE_Run, IQSTREAM_Start
void RsaDevice::stop() {
  if(!connected) {
    return;
  }
  if(streaming) {
    vendor_api->IQSTREAM_Stop();
  }
  vendor_api->DEVICE_Stop();
  streaming = false;
  raw_len = raw_pos = 0;
}

void RsaDevice::start() {
  connect();
  try {
    check(vendor_api->CONFIG_SetCenterFreq(center_hz), "CONFIG_SetCenterFreq");
    check(vendor_api->CONFIG_SetAutoAttenuationEnable(attenuation_auto), "CONFIG_SetAutoAttenuationEnable");
    check(vendor_api->CONFIG_SetReferenceLevel(reference_dbm), "CONFIG_SetReferenceLevel");
    if(!attenuation_auto) {
      check(vendor_api->CONFIG_SetRFAttenuator(-attenuation_db), "CONFIG_SetRFAttenuator"); // the API counts it in negative dB (0 to -51)
    }
    // The API leaves the preamp off, and the reference level alone does not lower the noise floor (-65 dBm in 2 MHz at 2.4 GHz); the preamp
    // gives -82 dBm. scaleFactor includes its gain, so the levels read the same.
    check(vendor_api->CONFIG_SetRFPreampEnable(preamp_on()), "CONFIG_SetRFPreampEnable");
    apply_gnss();
    if(clock != applied_clock) {
      // Fails when the source has no signal ("Local oscillator did not achieve lock", 3009): the stream still has to start, on the old source
      auto const select = [&](std::string const &source) { return vendor_api->CONFIG_SetFrequencyReferenceSource(reference_source(source)); };
      if(auto const status = select(clock); status != noError) {
        SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: clock source {} failed: {} ({}), back to {}", clock,
                                                     vendor_api->DEVICE_GetErrorString(status), static_cast<int>(status), applied_clock));
        clock = applied_clock;
        check(select(clock), "CONFIG_SetFrequencyReferenceSource");
      }
      applied_clock = clock;
    }
    check(vendor_api->IQSTREAM_SetAcqBandwidth(rate_sps * bandwidth_per_rate), "IQSTREAM_SetAcqBandwidth");
    double bandwidth = 0;
    double rate = 0;
    check(vendor_api->IQSTREAM_GetAcqParameters(&bandwidth, &rate), "IQSTREAM_GetAcqParameters");
    if(std::abs(rate - rate_sps) > 1.0) {
      throw std::runtime_error(std::format("RSA runs the stream at {} S/s, not the {} S/s asked", rate, rate_sps));
    }
    check(vendor_api->IQSTREAM_SetOutputConfiguration(IQSOD_CLIENT, IQSODT_INT16), "IQSTREAM_SetOutputConfiguration");
    // The smallest block the API allows: GetIQData returns only whole blocks, and a large one arrives in bursts that break host audio
    // at low rates (doc/rsa507a.md: block sizes by rate)
    check(vendor_api->IQSTREAM_SetIQDataBufferSize(1), "IQSTREAM_SetIQDataBufferSize"); // in IQ pairs
    check(vendor_api->IQSTREAM_GetIQDataBufferSize(&buffer_pairs), "IQSTREAM_GetIQDataBufferSize");
    if(buffer_pairs <= 0) {
      throw std::runtime_error(std::format("RSA IQSTREAM_GetIQDataBufferSize returned {} pairs", buffer_pairs));
    }
    raw.assign(2 * static_cast<size_t>(buffer_pairs), 0);
    vendor_api->IQSTREAM_ClearAcqStatus();
    check(vendor_api->DEVICE_Run(), "DEVICE_Run");
    check(vendor_api->IQSTREAM_Start(), "IQSTREAM_Start");
  } catch(...) {
    stop();
    throw;
  }
  streaming = true;
  applied = true;
  overrange_reported = false;
  overflow = false;
  active_reference_dbm = reference_dbm;
}

// The tracking generator needs no stopped device and no restart (measured: enable and level change while the IQ stream runs, and they
// survive DEVICE_Stop/Run). The level can only be set while it is enabled, so it follows the enable. A failure is logged.
void RsaDevice::apply_tg() {
  if(!tg_installed) {
    return;
  }
  warn_failed(vendor_api->TRKGEN_SetEnable(tg_on()), "TRKGEN_SetEnable");
  if(tg_on()) {
    warn_failed(vendor_api->TRKGEN_SetOutputLevel(tg_level_dbm), "TRKGEN_SetOutputLevel");
  }
}

// Optional hardware: a failure is logged, the stream still starts (the antenna bias stays off unless asked for)
void RsaDevice::apply_gnss() {
  if(!gnss_installed) {
    if((gnss_antenna_power || gnss_time) && !std::exchange(gnss_missing_logged, true)) {
      SoapySDR::log(SOAPY_SDR_WARNING, "RSA: GNSS settings ignored: no GNSS hardware in this analyzer");
    }
    return;
  }
  bool const wanted = gnss_antenna_power || gnss_time || clock == "gnss";
  if(wanted) {
    warn_failed(vendor_api->GNSS_SetEnable(true), "GNSS_SetEnable");
    warn_failed(vendor_api->GNSS_SetSatSystem(gnss_system_of(gnss_system)), "GNSS_SetSatSystem");
    warn_failed(vendor_api->GNSS_SetAntennaPower(gnss_antenna_power), "GNSS_SetAntennaPower");
    warn_failed(vendor_api->CONFIG_SetEnableGnssTimeRefAlign(gnss_time), "CONFIG_SetEnableGnssTimeRefAlign");
  } else if(applied_gnss) {
    warn_failed(vendor_api->CONFIG_SetEnableGnssTimeRefAlign(false), "CONFIG_SetEnableGnssTimeRefAlign");
    warn_failed(vendor_api->GNSS_SetAntennaPower(false), "GNSS_SetAntennaPower");
    warn_failed(vendor_api->GNSS_SetEnable(false), "GNSS_SetEnable");
  }
  applied_gnss = wanted;
}

void RsaDevice::apply_if_streaming() {
  if(!streaming) {
    return;
  }
  auto const begin = std::chrono::steady_clock::now();
  stop();
  // The callers (setters, readStream through the AGC) are called by hosts that do not catch. A failed restart (a USB fault, an unplug)
  // leaves the stream stopped: readStream returns SOAPY_SDR_STREAM_ERROR and the host can activate it again.
  try {
    start();
  } catch(std::exception const &error) {
    SoapySDR::log(SOAPY_SDR_ERROR, std::format("RSA: restart failed, stream stopped: {}", error.what()));
    return;
  }
  SoapySDR::log(SOAPY_SDR_DEBUG,
                std::format("RSA: restarted in {} ms",
                            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count()));
}

// Stream

std::vector<std::string> RsaDevice::getStreamFormats(int direction, size_t channel) const {
  std::ignore = direction;
  std::ignore = channel;
  return {SOAPY_SDR_CS16, SOAPY_SDR_CF32};
}

// fullScale is the int16 value of a signal at the reference level (|x| = 1 in CF32); 32768 until a block told the scale factor
std::string RsaDevice::getNativeStreamFormat(int direction, size_t channel, double &fullScale) const {
  std::ignore = channel;
  if(direction != SOAPY_SDR_RX) {
    fullScale = 1.0;
    return SOAPY_SDR_CF32;
  }
  std::scoped_lock const lock(mutex);
  fullScale = 32768;
  if(scale > 0) {
    fullScale = reference_volts(active_reference_dbm) / scale;
  }
  return SOAPY_SDR_CS16;
}

SoapySDR::Stream *RsaDevice::setupStream(int direction, std::string const &format, std::vector<size_t> const &channels,
                                         SoapySDR::Kwargs const &args) {
  std::ignore = args;
  if(direction != SOAPY_SDR_RX && direction != SOAPY_SDR_TX) {
    throw std::invalid_argument("RSA: direction must be RX or TX");
  }
  if(channels.size() > 1 || (channels.size() == 1 && channels[0] != 0)) {
    throw std::invalid_argument("RSA: one channel (0)");
  }
  if(format != SOAPY_SDR_CS16 && format != SOAPY_SDR_CF32) {
    throw std::invalid_argument("RSA: stream format " + format + " not supported (CS16, CF32)");
  }
  std::scoped_lock const lock(mutex);
  if(direction == SOAPY_SDR_TX) {
    if(!tg_available()) {
      throw std::invalid_argument("RSA: no tracking generator in this analyzer, RX only");
    }
    if(tx_open) {
      throw std::runtime_error("RSA: the TX stream is already open");
    }
    tx_open = true;
    return tx_handle();
  }
  if(stream_open) {
    throw std::runtime_error("RSA: the stream is already open");
  }
  stream_open = true;
  cf32 = format == SOAPY_SDR_CF32;
  return rx_handle();
}

void RsaDevice::closeStream(SoapySDR::Stream *stream) {
  std::scoped_lock const lock(mutex);
  if(stream == tx_handle() && tx_open) {
    tx_open = false;
    set_tx_active(false);
  } else if(stream == rx_handle() && stream_open) {
    stop();
    stream_open = false;
  }
}

size_t RsaDevice::getStreamMTU(SoapySDR::Stream *stream) const {
  std::ignore = stream;
  return stream_mtu;
}

// The TX stream (tracking generator) on or off: the output follows tx_active or the setting tg_enable
void RsaDevice::set_tx_active(bool active) {
  if(tx_active == active) {
    return;
  }
  tx_active = active;
  tx_next = std::chrono::steady_clock::now();
  apply_tg();
}

int RsaDevice::activateStream(SoapySDR::Stream *stream, int flags, long long timeNs, size_t numElems) {
  std::ignore = timeNs;
  std::ignore = numElems;
  if(flags != 0) {
    return SOAPY_SDR_NOT_SUPPORTED; // no timed start, no burst
  }
  std::scoped_lock const lock(mutex);
  if(stream == tx_handle() && tx_open) {
    set_tx_active(true);
    return 0;
  }
  if(stream != rx_handle() || !stream_open) {
    return SOAPY_SDR_STREAM_ERROR;
  }
  if(!streaming) {
    start();
  }
  return 0;
}

int RsaDevice::deactivateStream(SoapySDR::Stream *stream, int flags, long long timeNs) {
  std::ignore = timeNs;
  if(flags != 0) {
    return SOAPY_SDR_NOT_SUPPORTED;
  }
  std::scoped_lock const lock(mutex);
  if(stream == tx_handle() && tx_open) {
    set_tx_active(false);
    return 0;
  }
  if(stream != rx_handle() || !stream_open) {
    return SOAPY_SDR_STREAM_ERROR;
  }
  stop();
  return 0;
}

// Exact in integers: the remainder term stays under tick_rate_hz * 1e9, and the whole fits 64 bits for 584 years of ticks
long long RsaDevice::ticks_to_ns(uint64_t ticks) const {
  constexpr uint64_t ns_per_s = 1'000'000'000;
  uint64_t const nanoseconds = (ticks / tick_rate_hz * ns_per_s) + (ticks % tick_rate_hz * ns_per_s / tick_rate_hz);
  return static_cast<long long>(nanoseconds);
}

// Timestamp of the next unread pair: block timestamp (112 MHz ticks) plus the pairs already handed out
long long RsaDevice::block_time_ns() const {
  auto const pair_ticks = std::llround(static_cast<double>(raw_pos) * static_cast<double>(tick_rate_hz) / rate_sps);
  return ticks_to_ns(block_ticks + static_cast<uint64_t>(pair_ticks));
}

// GetIQData does not block: it returns 0 pairs when nothing is ready. An AGC step restarts the stream and drops the block. False on an
// error (logged).
bool RsaDevice::fetch_block() {
  int length = buffer_pairs;
  IQSTRMIQINFO info{};
  if(auto const status = vendor_api->IQSTREAM_GetIQData(raw.data(), &length, &info); status != noError) {
    SoapySDR::log(SOAPY_SDR_ERROR,
                  std::format("RSA IQSTREAM_GetIQData failed: {} ({})", vendor_api->DEVICE_GetErrorString(status), static_cast<int>(status)));
    return false;
  }
  if(length <= 0) {
    return true;
  }
  raw_len = std::min(static_cast<size_t>(length), static_cast<size_t>(buffer_pairs)); // never past raw
  raw_pos = 0;
  scale = info.scaleFactor;
  block_ticks = info.timestamp;
  // Non-sticky status bits describe this block only: a transfer discontinuity or a buffer overflow lost samples before it
  auto const status_bits = info.acqStatus >> IQSTRM_STATUS_NONSTICKY_SHIFT;
  overrange = (status_bits & IQSTRM_STATUS_OVERRANGE) != 0;
  // NOLINTNEXTLINE(hicpp-signed-bitwise): the vendor flags are int constants
  overflow = (status_bits & (IQSTRM_STATUS_XFER_DISCONTINUITY | IQSTRM_STATUS_IBUFFOVFLOW | IQSTRM_STATUS_OBUFFOVFLOW)) != 0;
  if(overrange && !std::exchange(overrange_reported, true)) {
    SoapySDR::log(SOAPY_SDR_WARNING, "RSA: ADC over range (raise the reference level: lower the gain)");
  }
  if(agc) {
    agc_update();
  }
  return true;
}

int RsaDevice::readStream(SoapySDR::Stream *stream, void *const *buffs, size_t numElems, int &flags, long long &timeNs, long timeoutUs) {
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(timeoutUs);
  flags = 0;
  while(true) {
    {
      std::scoped_lock const lock(mutex);
      if(stream != rx_handle() || !streaming) {
        return SOAPY_SDR_STREAM_ERROR;
      }
      if(raw_pos == raw_len && !fetch_block()) {
        return SOAPY_SDR_STREAM_ERROR;
      }
      if(raw_pos < raw_len) {
        flags = SOAPY_SDR_HAS_TIME;
        timeNs = block_time_ns();
        if(overflow) { // reported once, ahead of the block that follows the gap; the block is handed out by the next call
          overflow = false;
          return SOAPY_SDR_OVERFLOW;
        }
        auto const count = std::min(numElems, raw_len - raw_pos);
        auto const *pairs = raw.data() + (2 * raw_pos);
        if(cf32) {
          // |x| = 1 is the reference level: volts into 50 ohm of the sample over the volts of the reference level
          auto const factor = static_cast<float>(scale / reference_volts(active_reference_dbm));
          auto *out = static_cast<float *>(buffs[0]);
          for(size_t i = 0; i < 2 * count; ++i) {
            out[i] = static_cast<float>(pairs[i]) * factor;
          }
        } else {
          std::memcpy(buffs[0], pairs, 2 * count * sizeof(int16_t));
        }
        raw_pos += count;
        return static_cast<int>(count);
      }
    }
    if(std::chrono::steady_clock::now() >= deadline) {
      return SOAPY_SDR_TIMEOUT;
    }
    std::this_thread::sleep_for(read_poll_interval);
  }
}

// The samples are discarded: the tracking generator is a CW at the centre frequency. The call is paced to the sample rate so a host that
// writes as fast as it can does not spin.
int RsaDevice::writeStream(SoapySDR::Stream *stream, void const *const *buffs, size_t numElems, int &flags, long long timeNs, long timeoutUs) {
  std::ignore = buffs;
  std::ignore = timeNs;
  std::ignore = timeoutUs;
  flags = 0;
  if(stream != tx_handle()) {
    return SOAPY_SDR_STREAM_ERROR;
  }
  numElems = std::min(numElems, stream_mtu); // the return value is an int
  std::chrono::steady_clock::time_point until;
  {
    std::scoped_lock const lock(mutex);
    if(!tx_active) {
      return SOAPY_SDR_STREAM_ERROR;
    }
    auto const now = std::chrono::steady_clock::now();
    tx_next = std::max(tx_next, now - std::chrono::milliseconds(20)); // after a pause do not catch up in a burst
    tx_next += std::chrono::nanoseconds(static_cast<long long>(static_cast<double>(numElems) * 1e9 / tx_rate_sps));
    until = tx_next;
  }
  std::this_thread::sleep_until(until);
  return static_cast<int>(numElems);
}

// Antenna, gain, frequency, rate

std::vector<std::string> RsaDevice::listAntennas(int direction, size_t channel) const {
  std::ignore = channel;
  if(direction == SOAPY_SDR_RX) {
    return {"RF"};
  }
  std::scoped_lock const lock(mutex);
  return tg_available() ? std::vector<std::string>{"TG"} : std::vector<std::string>{};
}

void RsaDevice::setAntenna(int direction, size_t channel, std::string const &name) {
  std::ignore = channel;
  if(name != (direction == SOAPY_SDR_RX ? "RF" : "TG")) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no antenna {} (the only one is {}), ignored", name, direction == SOAPY_SDR_RX ? "RF" : "TG"));
  }
}

// Gain elements. REF is the overall gain: the headroom under the highest reference level, reference level = +30 dBm - gain, with auto
// attenuation. ATT (the RF attenuator, manual, -51..0 dB: a negative gain) is the knob under it for hosts that show sliders. TX: TG, the
// tracking generator level in dBm.
std::vector<std::string> RsaDevice::listGains(int direction, size_t channel) const {
  std::ignore = channel;
  if(direction != SOAPY_SDR_RX) {
    std::scoped_lock const lock(mutex);
    return tg_available() ? std::vector<std::string>{std::string(gain_tg)} : std::vector<std::string>{};
  }
  return {std::string(gain_ref), std::string(gain_att)};
}

void RsaDevice::setGain(int direction, size_t channel, std::string const &name, double value) {
  std::ignore = channel;
  if(!std::isfinite(value)) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: gain {} ignored", value));
    return;
  }
  std::scoped_lock const lock(mutex);
  bool changed = false;
  if(direction != SOAPY_SDR_RX) {
    if(!tg_available() || name != gain_tg) {
      SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no TX gain element {}, ignored", name));
      return;
    }
    double const level = std::clamp(value, tg_min_level_dbm, tg_max_level_dbm);
    tg_level_dbm = level;
    apply_tg(); // no restart of the receiver
  } else if(agc) {
    // The AGC owns the gains. SDR++ does not grey the sliders out, so a moved slider must not fight it; SDR++ sets every element again
    // right after the AGC is turned off.
    if(!std::exchange(agc_gain_ignored_logged, true)) {
      SoapySDR::log(SOAPY_SDR_INFO, "RSA: gain mode is automatic (AGC), setGain ignored until it is turned off");
    }
    return;
  } else if(name == gain_ref) {
    double const reference = max_reference_dbm - std::clamp(value, 0.0, max_reference_dbm - min_reference_dbm);
    changed = reference != reference_dbm;
    reference_dbm = reference;
  } else if(name == gain_att) {
    // Kept in any case, so that turning att_auto off applies the slider's value; applied only with att_auto off
    double const attenuation = std::round(std::clamp(-value, 0.0, max_attenuator_db)); // the gain is -attenuation
    changed = attenuation != attenuation_db && !attenuation_auto;
    attenuation_db = attenuation;
    if(attenuation_auto && !std::exchange(att_ignored_logged, true)) {
      SoapySDR::log(SOAPY_SDR_INFO, "RSA: auto attenuation is on (setting att_auto), ATT is kept and applied when it is turned off");
    }
  } else {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no gain element {}, ignored", name));
  }
  if(changed) {
    apply_if_streaming();
  }
}

// REF is what we set; ATT is read back from the device once it holds our settings
double RsaDevice::getGain(int direction, size_t channel, std::string const &name) const {
  std::ignore = channel;
  std::scoped_lock const lock(mutex);
  if(direction != SOAPY_SDR_RX) {
    return tg_level_dbm;
  }
  if(name == gain_att) {
    double value = attenuation_auto ? 0 : -attenuation_db;
    if(applied) {
      vendor_api->CONFIG_GetRFAttenuator(
          &value); // negative dB in the API as in the element (measured: auto attenuation reads -13 at -30 dBm reference level, -51 at +10 dBm)
    }
    return value == 0 ? 0.0 : value; // no -0
  }
  if(name != gain_ref) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no gain element {}", name));
  }
  return max_reference_dbm - reference_dbm;
}

bool RsaDevice::hasGainMode(int direction, size_t channel) const {
  std::ignore = channel;
  return direction == SOAPY_SDR_RX;
}

void RsaDevice::setGainMode(int direction, size_t channel, bool automatic) {
  std::ignore = channel;
  if(direction != SOAPY_SDR_RX) {
    return;
  }
  std::scoped_lock const lock(mutex);
  agc = automatic;
  agc_gain_ignored_logged = false;
  agc_peak_dbfs = agc_no_peak_dbfs;
  agc_seconds = 0;
}

bool RsaDevice::getGainMode(int direction, size_t channel) const {
  std::ignore = channel;
  std::scoped_lock const lock(mutex);
  return direction == SOAPY_SDR_RX && agc;
}

void RsaDevice::agc_update() {
  int16_t peak = 0;
  for(auto const sample : std::span(raw).first(2 * raw_len)) {
    peak = std::max<int16_t>(peak, static_cast<int16_t>(std::min(std::abs(static_cast<int>(sample)), 32767)));
  }
  double const peak_dbfs = 20.0 * std::log10(std::max(static_cast<double>(peak) * scale, 1e-12) / reference_volts(active_reference_dbm));
  agc_peak_dbfs = std::max(agc_peak_dbfs, peak_dbfs);
  agc_seconds += static_cast<double>(raw_len) / rate_sps;
  double reference = reference_dbm;
  if(overrange || peak_dbfs > -1.0) {
    reference = std::min(reference_dbm + 10.0, max_reference_dbm);
  } else if(agc_seconds >= agc_release_seconds) {
    if(agc_peak_dbfs < agc_release_dbfs) { // one step that puts the peak of the window at the target
      double const step = std::clamp(std::floor(agc_target_dbfs - agc_peak_dbfs), 3.0, 30.0);
      reference = std::max(reference_dbm - step, agc_min_reference_dbm);
    }
    agc_peak_dbfs = agc_no_peak_dbfs;
    agc_seconds = 0;
  }
  if(reference != reference_dbm) {
    SoapySDR::log(SOAPY_SDR_DEBUG, std::format("RSA AGC: peak {:.1f} dBFS, reference level {} -> {} dBm", peak_dbfs, reference_dbm, reference));
    reference_dbm = reference;
    agc_peak_dbfs = agc_no_peak_dbfs;
    agc_seconds = 0;
    apply_if_streaming();
  }
}

SoapySDR::Range RsaDevice::getGainRange(int direction, size_t channel, std::string const &name) const {
  std::ignore = channel;
  if(direction != SOAPY_SDR_RX) {
    return {tg_min_level_dbm, tg_max_level_dbm, 1};
  }
  if(name == gain_att) {
    return {-max_attenuator_db, 0, 1};
  }
  return {0, max_reference_dbm - min_reference_dbm, 1};
}

std::vector<std::string> RsaDevice::listFrequencies(int direction, size_t channel) const {
  std::ignore = direction;
  std::ignore = channel;
  return {"RF"};
}

void RsaDevice::setFrequency(int direction, size_t channel, std::string const &name, double frequency, SoapySDR::Kwargs const &args) {
  std::ignore = channel;
  std::ignore = args;
  if(name != "RF") {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no frequency component {}, ignored", name));
    return;
  }
  // Hosts do not catch: SDR++ 1.2 soapy_source calls this with its uninitialized frequency before the first tune. A value that is no
  // frequency at all is ignored, one outside the range is clamped, as other Soapy drivers do.
  if(!std::isnormal(frequency)) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: frequency {} Hz ignored", frequency));
    return;
  }
  if(frequency < min_frequency_hz || frequency > max_frequency_hz) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: {} Hz is outside 9 kHz to {} Hz, clamped", frequency, max_frequency_hz));
    frequency = std::clamp(frequency, min_frequency_hz, max_frequency_hz);
  }
  if(direction == SOAPY_SDR_TX) {
    SoapySDR::log(SOAPY_SDR_INFO,
                  std::format("RSA: the tracking generator follows the centre frequency: TX {} Hz sets the RX centre frequency too", frequency));
  }
  std::scoped_lock const lock(mutex);
  if(frequency != center_hz) {
    center_hz = frequency;
    apply_if_streaming();
  }
}

double RsaDevice::getFrequency(int direction, size_t channel, std::string const &name) const {
  std::ignore = direction;
  std::ignore = channel;
  std::ignore = name;
  std::scoped_lock const lock(mutex);
  return center_hz;
}

SoapySDR::RangeList RsaDevice::getFrequencyRange(int direction, size_t channel, std::string const &name) const {
  std::ignore = direction;
  std::ignore = channel;
  std::ignore = name;
  return {{min_frequency_hz, max_frequency_hz}};
}

std::vector<double> RsaDevice::listSampleRates(int direction, size_t channel) const {
  std::ignore = direction;
  std::ignore = channel;
  std::vector<double> rates{};
  for(int exponent = max_rate_exponent; exponent >= 0; --exponent) {
    rates.push_back(rate_of(exponent));
  }
  return rates;
}

// The nearest 56 MS/s / 2^N (Soapy sets the nearest the hardware does)
void RsaDevice::setSampleRate(int direction, size_t channel, double rate) {
  std::ignore = channel;
  if(!std::isnormal(rate)) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: sample rate {} ignored", rate));
    return;
  }
  auto const rates = listSampleRates(SOAPY_SDR_RX, 0);
  auto const nearest = *std::ranges::min_element(rates, {}, [&](double candidate) { return std::abs(std::log(candidate / rate)); });
  if(std::abs(nearest - rate) > 1.0) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: {} S/s is not 56 MS/s / 2^N, using {} S/s", rate, nearest));
  }
  std::scoped_lock const lock(mutex);
  if(direction != SOAPY_SDR_RX) { // TX: only the pacing of writeStream
    tx_rate_sps = nearest;
  } else if(nearest != rate_sps) {
    rate_sps = nearest;
    apply_if_streaming();
  }
}

double RsaDevice::getSampleRate(int direction, size_t channel) const {
  std::ignore = channel;
  std::scoped_lock const lock(mutex);
  return direction == SOAPY_SDR_RX ? rate_sps : tx_rate_sps;
}

// The API ties the bandwidth to the rate (5/7 of it, pairs of 56e6/2^N): no bandwidth of its own. An empty list tells clients there is
// nothing to choose (SDR++ hides the selector); a narrower bandwidth comes with a lower sample rate.
std::vector<double> RsaDevice::listBandwidths(int direction, size_t channel) const {
  std::ignore = direction;
  std::ignore = channel;
  return {};
}

void RsaDevice::setBandwidth(int direction, size_t channel, double bandwidth) {
  std::ignore = direction;
  std::ignore = channel;
  if(bandwidth > 0) { // 0 means automatic to some clients
    SoapySDR::log(SOAPY_SDR_DEBUG, std::format("RSA: bandwidth {} Hz ignored, it is 5/7 of the sample rate (set the rate)", bandwidth));
  }
}

double RsaDevice::getBandwidth(int direction, size_t channel) const {
  std::ignore = direction;
  std::ignore = channel;
  std::scoped_lock const lock(mutex);
  return rate_sps * bandwidth_per_rate;
}

// Settings

SoapySDR::ArgInfoList RsaDevice::getSettingInfo() const {
  SoapySDR::ArgInfo preamp_info;
  preamp_info.key = "preamp";
  preamp_info.value = "true";
  preamp_info.name = "RF preamp";
  preamp_info.description =
      "used at reference level -10 dBm and below (gain 40 dB and more), where it lowers the noise floor by up to 19 dB; false: always off";
  preamp_info.type = SoapySDR::ArgInfo::BOOL;
  SoapySDR::ArgInfo att_info;
  att_info.key = "att_auto"; // hosts that know the "<gain element>_auto" convention (the patched SDR++) grey the ATT slider out while it is on
  att_info.value = "true";
  att_info.name = "Auto attenuation";
  att_info.description = "the analyzer picks the RF attenuator for the reference level; false: the ATT gain element sets it";
  att_info.type = SoapySDR::ArgInfo::BOOL;
  SoapySDR::ArgInfoList list{preamp_info, att_info}; // ref_clock is an alias of the clock source and not listed
  // Optional hardware is only known after the connection: listed in any case, ignored (logged) on a unit without it
  SoapySDR::ArgInfo tg_info;
  tg_info.key = "tg_enable";
  tg_info.value = "false";
  tg_info.name = "Tracking generator output";
  tg_info.description =
      "CW output at the centre frequency, level: TX gain TG (-43 to -3 dBm); also switched by an active TX stream (needs the tracking "
      "generator option)";
  tg_info.type = SoapySDR::ArgInfo::BOOL;
  list.push_back(tg_info);
  SoapySDR::ArgInfo power_info;
  power_info.key = "gnss_antenna_power";
  power_info.value = "false";
  power_info.name = "GNSS antenna power";
  power_info.description = "DC bias on the GNSS antenna input (active antenna) (needs the GNSS option)";
  power_info.type = SoapySDR::ArgInfo::BOOL;
  SoapySDR::ArgInfo system_info;
  system_info.key = "gnss_system";
  system_info.value = "gps+glonass";
  system_info.name = "GNSS system";
  system_info.description = "satellite systems of the receiver (needs the GNSS option)";
  system_info.type = SoapySDR::ArgInfo::STRING;
  for(auto const &entry : gnss_systems) {
    system_info.options.emplace_back(entry.first);
  }
  list.push_back(power_info);
  list.push_back(system_info);
  return list;
}

// A host does not catch: a bad key or value is logged and ignored
void RsaDevice::writeSetting(std::string const &key, std::string const &value) {
  if(key == "ref_clock" && (value == "internal" || value == "external")) {
    setClockSource(value);
    return;
  }
  std::scoped_lock const lock(mutex);
  if(auto const flag = parse_bool(value, key == "preamp"); key == "preamp" && flag.has_value()) {
    preamp = *flag;
  } else if(key == "att_auto" && flag.has_value()) {
    attenuation_auto = *flag;
    att_ignored_logged = false;
  } else if(key == "tg_enable" && flag.has_value()) {
    if(!tg_available()) {
      SoapySDR::log(SOAPY_SDR_WARNING, "RSA: setting tg_enable ignored: no tracking generator in this analyzer");
      return;
    }
    tg_enable = *flag;
    apply_tg(); // no restart of the receiver
    return;
  } else if(key == "gnss_antenna_power" && (value == "true" || value == "false")) {
    gnss_antenna_power = value == "true";
  } else if(key == "gnss_system" && std::ranges::contains(gnss_systems, value, &std::pair<std::string_view, GNSS_SATSYS>::first)) {
    gnss_system = value;
  } else {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: setting {}={} not supported, ignored", key, value));
    return;
  }
  apply_if_streaming();
}

std::string RsaDevice::readSetting(std::string const &key) const {
  if(key == "ref_clock") {
    return getClockSource();
  }
  std::scoped_lock const lock(mutex);
  if(key == "preamp") {
    return preamp ? "true" : "false";
  }
  if(key == "att_auto") {
    return attenuation_auto ? "true" : "false";
  }
  if(key == "tg_enable") {
    return tg_enable ? "true" : "false";
  }
  if(key == "gnss_antenna_power") {
    return gnss_antenna_power ? "true" : "false";
  }
  if(key == "gnss_system") {
    return gnss_system;
  }
  SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no setting {}", key));
  return "";
}

// Clock source

// gnss is listed once the connection told the unit has the hardware
std::vector<std::string> RsaDevice::clock_sources() const {
  std::vector<std::string> sources{"internal", "external"}; // external: the 10 MHz input
  if(connected && gnss_installed) {
    sources.emplace_back("gnss");
  }
  return sources;
}

std::vector<std::string> RsaDevice::listClockSources() const {
  std::scoped_lock const lock(mutex);
  return clock_sources();
}

void RsaDevice::setClockSource(std::string const &source) {
  std::scoped_lock const lock(mutex);
  if(source == "gnss") { // the only name that needs the hardware to be told valid
    try_connect();       // a failure is logged and the name is then not offered
  }
  auto const sources = clock_sources();
  if(std::ranges::find(sources, source) == sources.end()) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no clock source {}, ignored", source));
    return;
  }
  if(source != clock) {
    clock = source;
    apply_if_streaming();
  }
}

std::string RsaDevice::getClockSource() const {
  std::scoped_lock const lock(mutex);
  return clock;
}

// Time source: the default is the free-running counter; gnss aligns the reference time to the GNSS 1PPS (GNSS hardware only)
std::vector<std::string> RsaDevice::time_sources() const {
  return connected && gnss_installed ? std::vector<std::string>{"internal", "gnss"} : std::vector<std::string>{};
}

std::vector<std::string> RsaDevice::listTimeSources() const {
  std::scoped_lock const lock(mutex);
  return time_sources();
}

void RsaDevice::setTimeSource(std::string const &source) {
  std::scoped_lock const lock(mutex);
  if(source == "gnss") {
    try_connect();
  }
  auto const sources = time_sources();
  if(std::ranges::find(sources, source) == sources.end()) {
    SoapySDR::log(SOAPY_SDR_WARNING, std::format("RSA: no time source {}, ignored", source));
    return;
  }
  if((source == "gnss") != gnss_time) {
    gnss_time = source == "gnss";
    apply_if_streaming();
  }
}

std::string RsaDevice::getTimeSource() const {
  std::scoped_lock const lock(mutex);
  return gnss_time ? "gnss" : "internal";
}

// Hardware time: the 112 MHz timestamp counter in ns, the same clock as the timeNs of readStream. REFTIME_SetReferenceTime only maps the
// counter to wall time (it cannot set the counter), so there is no setHardwareTime.
bool RsaDevice::hasHardwareTime(std::string const &what) const {
  std::ignore = what;
  return true;
}

long long RsaDevice::getHardwareTime(std::string const &what) const {
  std::ignore = what;
  std::scoped_lock const lock(mutex);
  if(!try_connect()) {
    return 0;
  }
  time_t seconds = 0;
  uint64_t nanoseconds = 0;
  uint64_t timestamp = 0;
  if(auto const status = vendor_api->REFTIME_GetCurrentTime(&seconds, &nanoseconds, &timestamp); status != noError) {
    SoapySDR::log(SOAPY_SDR_WARNING,
                  std::format("RSA REFTIME_GetCurrentTime failed: {} ({})", vendor_api->DEVICE_GetErrorString(status), static_cast<int>(status)));
    return block_time_ns(); // the last block's time: stale but of the same clock
  }
  return ticks_to_ns(timestamp);
}

// Sensors (read only; never ALIGN_RunAlignment). A failed call gives an error string: hosts do not catch.

namespace {

std::string failed(Api const &api, char const *what, ReturnStatus status) {
  return std::format("error: {} {} ({})", what, api.DEVICE_GetErrorString(status), static_cast<int>(status));
}

std::string flag(Api const &api, char const *what, ReturnStatus (*get)(bool *)) {
  bool value = false;
  auto const status = get(&value);
  return status == noError ? std::string(value ? "true" : "false") : failed(api, what, status);
}

// The external reference is selected and seen
std::string ref_locked(Api const &api) {
  FREQREF_SOURCE source{};
  if(auto const status = api.CONFIG_GetFrequencyReferenceSource(&source); status != noError) {
    return failed(api, "CONFIG_GetFrequencyReferenceSource", status);
  }
  if(source != FRS_EXTREF) { // the call fails with "External Reference Not Enabled" otherwise
    return "false";
  }
  double frequency = 0;
  if(auto const status = api.CONFIG_GetExternalRefFrequency(&frequency); status != noError) {
    return failed(api, "CONFIG_GetExternalRefFrequency", status);
  }
  return frequency > 0 ? "true" : "false";
}

std::string power_sensor(Api const &api, bool battery) {
  POWER_INFO power{};
  if(auto const status = api.POWER_GetStatus(&power); status != noError) {
    return failed(api, "POWER_GetStatus", status);
  }
  if(!battery) {
    return power.externalPowerPresent ? "true" : "false";
  }
  return power.batteryPresent ? std::format("{:.0f}", power.batteryChargeLevel) : "";
}

struct SensorDef {
  std::string_view key;
  std::string_view name;
  std::string_view description;
  SoapySDR::ArgInfo::Type type;
  std::string_view units;
};
// One row per sensor, the columns in the order of SensorDef
// NOLINTBEGIN(modernize-use-designated-initializers)
constexpr auto sensor_table = std::to_array<SensorDef>({
    {"over_temperature", "Over temperature", "the analyzer is too hot", SoapySDR::ArgInfo::BOOL, ""},
    {"warmed_up", "Warmed up", "the analyzer reached its operating temperature", SoapySDR::ArgInfo::BOOL, ""},
    {"alignment_needed", "Alignment needed", "the API asks for an alignment (never run by this module: see doc/user_guide.md)",
     SoapySDR::ArgInfo::BOOL, ""},
    {"adc_overrange", "ADC over range", "the last IQ block was over range", SoapySDR::ArgInfo::BOOL, ""},
    {"reference_level_dbm", "Reference level", "the reference level in use", SoapySDR::ArgInfo::FLOAT, "dBm"},
    {"ref_locked", "Reference present", "the external 10 MHz reference is selected and detected", SoapySDR::ArgInfo::BOOL, ""},
    {"external_power", "External power", "the DC supply is connected", SoapySDR::ArgInfo::BOOL, ""},
    {"battery_percent", "Battery", "battery charge, empty without a battery", SoapySDR::ArgInfo::FLOAT, "%"},
    {"gnss_locked", "GNSS locked", "the GNSS receiver has a fix", SoapySDR::ArgInfo::BOOL, ""},
});
// NOLINTEND(modernize-use-designated-initializers)
} // namespace

std::vector<std::string> RsaDevice::listSensors() const {
  std::vector<std::string> keys{};
  keys.reserve(sensor_table.size());
  for(auto const &sensor : sensor_table) {
    keys.emplace_back(sensor.key); // gnss_locked too: the option is only known after the connection
  }
  return keys;
}

SoapySDR::ArgInfo RsaDevice::getSensorInfo(std::string const &key) const {
  SoapySDR::ArgInfo info;
  info.key = key;
  for(auto const &sensor : sensor_table) {
    if(sensor.key == key) {
      info.name = sensor.name;
      info.description = sensor.description;
      info.type = sensor.type;
      info.units = sensor.units;
    }
  }
  return info;
}

std::string RsaDevice::readSensor(std::string const &key) const {
  std::scoped_lock const lock(mutex);
  if(key != "adc_overrange" && key != "reference_level_dbm") {
    try {
      connect();
    } catch(std::exception const &error) {
      return std::string("error: ") + error.what();
    }
  }
  if(key == "over_temperature") {
    return flag(*vendor_api, "DEVICE_GetOverTemperatureStatus", vendor_api->DEVICE_GetOverTemperatureStatus);
  }
  if(key == "warmed_up") {
    return flag(*vendor_api, "ALIGN_GetWarmupStatus", vendor_api->ALIGN_GetWarmupStatus);
  }
  if(key == "alignment_needed") {
    return flag(*vendor_api, "ALIGN_GetAlignmentNeeded", vendor_api->ALIGN_GetAlignmentNeeded);
  }
  if(key == "adc_overrange") {
    return overrange ? "true" : "false";
  }
  if(key == "reference_level_dbm") {
    return std::format("{}", reference_dbm);
  }
  if(key == "ref_locked") {
    return ref_locked(*vendor_api);
  }
  if(key == "external_power" || key == "battery_percent") {
    return power_sensor(*vendor_api, key == "battery_percent");
  }
  if(key == "gnss_locked") {
    return gnss_installed ? flag(*vendor_api, "GNSS_GetStatusRxLock", vendor_api->GNSS_GetStatusRxLock) : "error: no GNSS hardware";
  }
  return "error: no sensor " + key;
}

} // namespace soapy_rsa
