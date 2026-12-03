#include "soapy_rsa/rsa_device.hpp"

#include "soapy_rsa_private/rsa_api.hpp"

#include <SoapySDR/Formats.hpp>
#include <SoapySDR/Logger.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <format>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <utility>

namespace soapy_rsa {
namespace {

using namespace RSA_API;

constexpr std::string_view gain_ref = "REF";
constexpr std::string_view gain_tg = "TG";
constexpr std::string_view gain_att = "ATT";

// GNSS_SATSYS by the names of the gnss_system setting
constexpr std::pair<std::string_view, GNSS_SATSYS> gnss_systems[] = {
    {"gps+glonass", GNSS_GPS_GLONASS}, {"gps+beidou", GNSS_GPS_BEIDOU}, {"gps", GNSS_GPS}, {"glonass", GNSS_GLONASS}, {"beidou", GNSS_BEIDOU}};

// Highest tuning frequency by model, from the data sheets. The RSA306 and 500A series share the 40 MHz IQ stream.
struct Model {
  std::string_view prefix;
  double max_hz;
};
constexpr Model models[] = {{"RSA306", 6.2e9}, {"RSA503", 3e9}, {"RSA505", 3e9}, {"RSA507", 7.5e9}, {"RSA513", 13.6e9}, {"RSA518", 18e9}};

FREQREF_SOURCE reference_source(std::string_view name) {
  if(name == "gnss") {
    return FRS_GNSS;
  }
  return name == "external" ? FRS_EXTREF : FRS_INTERNAL;
}

double max_frequency_hz(std::string_view type) {
  auto const *const model = std::ranges::find_if(models, [&](Model const &m) { return type.starts_with(m.prefix); });
  return model != std::end(models) ? model->max_hz : 7.5e9;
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

constexpr double rate_of(int n) { return base_rate_sps / static_cast<double>(1 << n); }

void check_status(Api const &api, ReturnStatus status, char const *what) {
  if(status != noError) {
    throw std::runtime_error(std::format("RSA {} failed: {} ({})", what, api.DEVICE_GetErrorString(status), static_cast<int>(status)));
  }
}

struct Link {
  FoundDevice device;
  bool gnss = false;
  bool tg = false;
  uint64_t tick_rate_hz = 112000000;
};

// Volts into 50 ohm of a signal at the reference level: |x| = 1 in CF32
double reference_volts(double reference_dbm) { return std::sqrt(50.0 * 1e-3 * std::pow(10.0, reference_dbm / 10.0)); }

// The process-wide owner of the connection. The analyzer takes one device per process, and connecting and disconnecting cost about 4 s each
// (the first disconnect; 0.2 s later), so the connection outlives the device: after the last one goes it is kept for `idle` and a device of
// the same serial reuses it. A background thread disconnects after the idle time; the destructor (process exit, or dlclose of the module)
// joins it and disconnects. Searching while connected is not known to be safe: a held or open one is listed from memory.
class Holder {
public:
  // Built after api() so that it is destroyed before it: the destructor uses the functions
  Holder() { std::ignore = api(); }
  ~Holder() {
    thread_.request_stop();
    if(thread_.joinable()) {
      thread_.join();
    }
    std::scoped_lock const lock(m_);
    disconnect();
  }
  Holder(Holder const &) = delete;
  Holder &operator=(Holder const &) = delete;
  Holder(Holder &&) = delete;
  Holder &operator=(Holder &&) = delete;

  // A device is made: the analyzer to use (from memory when held), and nobody else may have one. A held connection of another serial goes.
  std::expected<FoundDevice, std::string> claim(std::string const &serial) {
    std::scoped_lock const lock(m_);
    if(alive_) {
      return std::unexpected("RSA: a device is already open in this process (the API allows one)");
    }
    if(link_ && !serial.empty() && serial != link_->device.serial) {
      disconnect();
    }
    FoundDevice chosen{};
    if(link_) {
      chosen = link_->device;
    } else {
      auto const devices = search();
      if(!devices) {
        return std::unexpected("RSA: " + devices.error());
      }
      auto const it = std::ranges::find_if(*devices, [&](FoundDevice const &d) { return serial.empty() || d.serial == serial; });
      if(it == devices->end()) {
        return std::unexpected(serial.empty() ? "RSA: no device found" : "RSA: no device with serial " + serial);
      }
      chosen = *it;
    }
    alive_ = true;
    ++generation_;
    cv_.notify_all();
    return chosen;
  }

  // The device needs the hardware: the held connection, or a new one (about 4 s). Throws.
  Link connect(Api const &api, FoundDevice const &want) {
    std::scoped_lock const lock(m_);
    if(link_) {
      SoapySDR_log(SOAPY_SDR_DEBUG, "RSA: reusing the held connection");
      return *link_;
    }
    auto const devices = search(); // the id may differ from the one of claim()
    if(!devices) {
      throw std::runtime_error("RSA: " + devices.error());
    }
    auto const it = std::ranges::find(*devices, want.serial, &FoundDevice::serial);
    if(it == devices->end()) {
      throw std::runtime_error("RSA: no device with serial " + want.serial);
    }
    check_status(api, api.DEVICE_Connect(it->id), "DEVICE_Connect");
    Link link{*it};
    try {
      check_status(api, api.CONFIG_Preset(),
                   "CONFIG_Preset"); // never ALIGN_RunAlignment: it shifted the levels by -5.6 dB until the USB cable was replugged
      check_status(api, api.REFTIME_GetTimestampRate(&link.tick_rate_hz), "REFTIME_GetTimestampRate");
      if(link.tick_rate_hz == 0) {
        throw std::runtime_error("RSA: REFTIME_GetTimestampRate returned 0");
      }
      bool gnss = false;
      link.gnss = api.GNSS_GetHwInstalled(&gnss) == noError && gnss;
      bool tg = false;
      link.tg = api.TRKGEN_GetHwInstalled(&tg) == noError && tg;
      if(link.tg) {
        api.TRKGEN_SetEnable(false); // never transmit unless asked
      }
    } catch(...) {
      api.DEVICE_Disconnect();
      throw;
    }
    api_ = &api;
    link_ = link;
    return link;
  }

  // The device is gone (stream and generator already stopped): keep the connection for the idle time
  void release() {
    std::scoped_lock const lock(m_);
    alive_ = false;
    ++generation_;
    until_ = std::chrono::steady_clock::now() + idle_;
    if(!link_) {
      return;
    }
    if(idle_ == std::chrono::milliseconds::zero()) {
      disconnect();
    } else {
      if(!thread_.joinable()) {
        thread_ = std::jthread([this](std::stop_token const &stop) { run(stop); });
      }
      cv_.notify_all();
    }
  }

  void set_idle(std::chrono::milliseconds idle) {
    std::scoped_lock const lock(m_);
    idle_ = idle;
  }

  void drop() {
    std::scoped_lock const lock(m_);
    disconnect();
  }

  // The held analyzer from memory, else a search. Under m_: a search must not overlap a connect or disconnect.
  std::expected<std::vector<FoundDevice>, std::string> devices() {
    std::scoped_lock const lock(m_);
    if(link_) {
      return std::vector<FoundDevice>{link_->device};
    }
    return search();
  }

private:
  void disconnect() { // m_ held
    if(link_) {
      api_->DEVICE_Disconnect();
      link_.reset();
    }
  }

  void run(std::stop_token const &stop) {
    std::unique_lock lock(m_);
    while(!stop.stop_requested()) {
      if(!cv_.wait(lock, stop, [&] { return link_ && !alive_; })) {
        return;
      }
      auto const seen = generation_;
      if(!cv_.wait_until(lock, stop, until_, [&] { return generation_ != seen; }) && !stop.stop_requested()) {
        disconnect(); // idle for the whole time
      }
    }
  }

  std::mutex m_{};
  std::condition_variable_any cv_{};
  Api const *api_ = nullptr;
  std::optional<Link> link_{};
  bool alive_ = false; // a device exists (connected or not)
  unsigned generation_ = 0;
  std::chrono::milliseconds idle_ = keep_alive;
  std::chrono::steady_clock::time_point until_{};
  std::jthread thread_{}; // last: started on the first release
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
  if(auto devices = holder().devices()) {
    found = std::move(*devices);
  } else if(!reported.exchange(true)) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: %s", devices.error().c_str());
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
  if(!loaded) {
    throw std::runtime_error("RSA: " + loaded.error());
  }
  api_ = *loaded;
  char version[200] = {};
  api_->DEVICE_GetAPIVersion(version);
  api_version_ = version;

  auto const get = [&](char const *key, std::string const &fallback) {
    auto const it = args.find(key);
    return it != args.end() ? it->second : fallback;
  };
  clock_ = get("ref_clock", "internal");
  if(clock_ != "internal" && clock_ != "external") {
    throw std::invalid_argument("RSA: ref_clock must be internal or external");
  }
  if(auto const preamp = parse_bool(get("preamp", "true"), true)) {
    preamp_ = *preamp;
  } else {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: preamp=%s is not true or false, ignored", get("preamp", "").c_str());
  }

  // No connection yet (it costs 4 s): the hardware is touched by the first call that needs it. The type gives the model, so the frequency range.
  auto const chosen = holder().claim(get("serial", ""));
  if(!chosen) {
    throw std::runtime_error(chosen.error());
  }
  found_ = *chosen;
  serial_ = chosen->serial;
  type_ = chosen->type;
  max_frequency_hz_ = max_frequency_hz(type_);
  SoapySDR_logf(SOAPY_SDR_DEBUG, "RSA: %s %s, API %s", type_.c_str(), serial_.c_str(), api_version_.c_str());
}

// Stream and generator stop in any case: nothing streams or transmits on a connection that is held idle. The analyzer is left as a new device
// expects it (internal reference, GNSS receiver off).
RsaDevice::~RsaDevice() {
  {
    std::scoped_lock const lock(mutex_);
    if(connected_) {
      stop();
      if(tg_installed_) {
        api_->TRKGEN_SetEnable(false);
      }
      if(applied_gnss_) {
        api_->CONFIG_SetEnableGnssTimeRefAlign(false);
        api_->GNSS_SetAntennaPower(false);
        api_->GNSS_SetEnable(false);
      }
      if(applied_clock_ != "internal") {
        api_->CONFIG_SetFrequencyReferenceSource(FRS_INTERNAL);
      }
    }
  }
  holder().release();
}

// The first call that needs the hardware (mutex_ held)
void RsaDevice::connect() const {
  if(connected_) {
    return;
  }
  auto const link = holder().connect(*api_, found_);
  tick_rate_hz_ = link.tick_rate_hz;
  gnss_installed_ = link.gnss;
  tg_installed_ = link.tg;
  connected_ = true;
  SoapySDR_logf(SOAPY_SDR_INFO, "RSA: %s %s, API %s", type_.c_str(), serial_.c_str(), api_version_.c_str());
}

bool RsaDevice::try_connect() const {
  try {
    connect();
  } catch(std::exception const &error) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "%s", error.what());
    return false;
  }
  return true;
}

bool RsaDevice::tg_available() const { return try_connect() && tg_installed_; }

void RsaDevice::warn_failed(int status, char const *what) const {
  if(status != noError) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA %s failed: %s (%d)", what, api_->DEVICE_GetErrorString(static_cast<ReturnStatus>(status)), status);
  }
}

size_t RsaDevice::getNumChannels(int direction) const {
  if(direction == SOAPY_SDR_RX) {
    return 1;
  }
  std::scoped_lock const lock(mutex_);
  return tg_available() ? 1 : 0;
}

void RsaDevice::check(int status, char const *what) const { check_status(*api_, static_cast<ReturnStatus>(status), what); }

bool RsaDevice::preamp_on() const { return preamp_ && reference_dbm_ <= preamp_max_reference_dbm; }

// Settings only change with the device stopped: stop stream, DEVICE_Stop, change, DEVICE_Run, IQSTREAM_Start
void RsaDevice::stop() {
  if(!connected_) {
    return;
  }
  if(streaming_) {
    api_->IQSTREAM_Stop();
  }
  api_->DEVICE_Stop();
  streaming_ = false;
  raw_len_ = raw_pos_ = 0;
}

void RsaDevice::start() {
  connect();
  try {
    check(api_->CONFIG_SetCenterFreq(center_hz_), "CONFIG_SetCenterFreq");
    check(api_->CONFIG_SetAutoAttenuationEnable(attenuation_auto_), "CONFIG_SetAutoAttenuationEnable");
    check(api_->CONFIG_SetReferenceLevel(reference_dbm_), "CONFIG_SetReferenceLevel");
    if(!attenuation_auto_) {
      check(api_->CONFIG_SetRFAttenuator(-attenuation_db_), "CONFIG_SetRFAttenuator"); // the API counts it in negative dB (0 to -51)
    }
    // The API leaves the preamp off, and the reference level alone does not lower the noise floor (-65 dBm in 2 MHz at 2.4 GHz); the preamp
    // gives -82 dBm. scaleFactor includes its gain, so the levels read the same.
    check(api_->CONFIG_SetRFPreampEnable(preamp_on()), "CONFIG_SetRFPreampEnable");
    apply_gnss();
    if(clock_ != applied_clock_) {
      // Fails when the source has no signal ("Local oscillator did not achieve lock", 3009): the stream still has to start, on the old source
      auto const select = [&](std::string const &source) { return api_->CONFIG_SetFrequencyReferenceSource(reference_source(source)); };
      if(auto const status = select(clock_); status != noError) {
        SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: clock source %s failed: %s (%d), back to %s", clock_.c_str(), api_->DEVICE_GetErrorString(status),
                      static_cast<int>(status), applied_clock_.c_str());
        clock_ = applied_clock_;
        check(select(clock_), "CONFIG_SetFrequencyReferenceSource");
      }
      applied_clock_ = clock_;
    }
    check(api_->IQSTREAM_SetAcqBandwidth(rate_sps_ * bandwidth_per_rate), "IQSTREAM_SetAcqBandwidth");
    double bandwidth = 0;
    double rate = 0;
    check(api_->IQSTREAM_GetAcqParameters(&bandwidth, &rate), "IQSTREAM_GetAcqParameters");
    if(std::abs(rate - rate_sps_) > 1.0) {
      throw std::runtime_error(std::format("RSA runs the stream at {} S/s, not the {} S/s asked", rate, rate_sps_));
    }
    check(api_->IQSTREAM_SetOutputConfiguration(IQSOD_CLIENT, IQSODT_INT16), "IQSTREAM_SetOutputConfiguration");
    // The smallest block the API allows: GetIQData returns only whole blocks, and a large one arrives in bursts that break host audio
    // at low rates (doc/rsa507a.md: block sizes by rate)
    check(api_->IQSTREAM_SetIQDataBufferSize(1), "IQSTREAM_SetIQDataBufferSize"); // in IQ pairs
    check(api_->IQSTREAM_GetIQDataBufferSize(&buffer_pairs_), "IQSTREAM_GetIQDataBufferSize");
    if(buffer_pairs_ <= 0) {
      throw std::runtime_error(std::format("RSA IQSTREAM_GetIQDataBufferSize returned {} pairs", buffer_pairs_));
    }
    raw_.assign(2 * static_cast<size_t>(buffer_pairs_), 0);
    api_->IQSTREAM_ClearAcqStatus();
    check(api_->DEVICE_Run(), "DEVICE_Run");
    check(api_->IQSTREAM_Start(), "IQSTREAM_Start");
  } catch(...) {
    stop();
    throw;
  }
  streaming_ = true;
  applied_ = true;
  overrange_reported_ = false;
  overflow_ = false;
  active_reference_dbm_ = reference_dbm_;
}

// The tracking generator needs no stopped device and no restart (measured: enable and level change while the IQ stream runs, and they
// survive DEVICE_Stop/Run). The level can only be set while it is enabled, so it follows the enable. A failure is logged.
void RsaDevice::apply_tg() {
  if(!tg_installed_) {
    return;
  }
  warn_failed(api_->TRKGEN_SetEnable(tg_on()), "TRKGEN_SetEnable");
  if(tg_on()) {
    warn_failed(api_->TRKGEN_SetOutputLevel(tg_level_dbm_), "TRKGEN_SetOutputLevel");
  }
}

// Optional hardware: a failure is logged, the stream still starts (the antenna bias stays off unless asked for)
void RsaDevice::apply_gnss() {
  if(!gnss_installed_) {
    if((gnss_antenna_power_ || gnss_time_) && !std::exchange(gnss_missing_logged_, true)) {
      SoapySDR_log(SOAPY_SDR_WARNING, "RSA: GNSS settings ignored: no GNSS hardware in this analyzer");
    }
    return;
  }
  bool const wanted = gnss_antenna_power_ || gnss_time_ || clock_ == "gnss";
  if(wanted) {
    warn_failed(api_->GNSS_SetEnable(true), "GNSS_SetEnable");
    auto const *const system = std::ranges::find(gnss_systems, gnss_system_, &std::pair<std::string_view, GNSS_SATSYS>::first);
    warn_failed(api_->GNSS_SetSatSystem(system->second), "GNSS_SetSatSystem");
    warn_failed(api_->GNSS_SetAntennaPower(gnss_antenna_power_), "GNSS_SetAntennaPower");
    warn_failed(api_->CONFIG_SetEnableGnssTimeRefAlign(gnss_time_), "CONFIG_SetEnableGnssTimeRefAlign");
  } else if(applied_gnss_) {
    warn_failed(api_->CONFIG_SetEnableGnssTimeRefAlign(false), "CONFIG_SetEnableGnssTimeRefAlign");
    warn_failed(api_->GNSS_SetAntennaPower(false), "GNSS_SetAntennaPower");
    warn_failed(api_->GNSS_SetEnable(false), "GNSS_SetEnable");
  }
  applied_gnss_ = wanted;
}

void RsaDevice::apply_if_streaming() {
  if(!streaming_) {
    return;
  }
  auto const begin = std::chrono::steady_clock::now();
  stop();
  // The callers (setters, readStream through the AGC) are called by hosts that do not catch. A failed restart (a USB fault, an unplug)
  // leaves the stream stopped: readStream returns SOAPY_SDR_STREAM_ERROR and the host can activate it again.
  try {
    start();
  } catch(std::exception const &error) {
    SoapySDR_logf(SOAPY_SDR_ERROR, "RSA: restart failed, stream stopped: %s", error.what());
    return;
  }
  SoapySDR_logf(SOAPY_SDR_DEBUG, "RSA: restarted in %lld ms",
                static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count()));
}

// Stream

std::vector<std::string> RsaDevice::getStreamFormats(int, size_t) const { return {SOAPY_SDR_CS16, SOAPY_SDR_CF32}; }

// fullScale is the int16 value of a signal at the reference level (|x| = 1 in CF32); 32768 until a block told the scale factor
std::string RsaDevice::getNativeStreamFormat(int direction, size_t, double &fullScale) const {
  if(direction != SOAPY_SDR_RX) {
    fullScale = 1.0;
    return SOAPY_SDR_CF32;
  }
  std::scoped_lock const lock(mutex_);
  fullScale = 32768;
  if(scale_ > 0) {
    fullScale = reference_volts(active_reference_dbm_) / scale_;
  }
  return SOAPY_SDR_CS16;
}

SoapySDR::Stream *RsaDevice::setupStream(int direction, std::string const &format, std::vector<size_t> const &channels, SoapySDR::Kwargs const &) {
  if(direction != SOAPY_SDR_RX && direction != SOAPY_SDR_TX) {
    throw std::invalid_argument("RSA: direction must be RX or TX");
  }
  if(channels.size() > 1 || (channels.size() == 1 && channels[0] != 0)) {
    throw std::invalid_argument("RSA: one channel (0)");
  }
  if(format != SOAPY_SDR_CS16 && format != SOAPY_SDR_CF32) {
    throw std::invalid_argument("RSA: stream format " + format + " not supported (CS16, CF32)");
  }
  std::scoped_lock const lock(mutex_);
  if(direction == SOAPY_SDR_TX) {
    if(!tg_available()) {
      throw std::invalid_argument("RSA: no tracking generator in this analyzer, RX only");
    }
    if(tx_open_) {
      throw std::runtime_error("RSA: the TX stream is already open");
    }
    tx_open_ = true;
    return tx_handle();
  }
  if(stream_open_) {
    throw std::runtime_error("RSA: the stream is already open");
  }
  stream_open_ = true;
  cf32_ = format == SOAPY_SDR_CF32;
  return rx_handle();
}

void RsaDevice::closeStream(SoapySDR::Stream *stream) {
  std::scoped_lock const lock(mutex_);
  if(stream == tx_handle() && tx_open_) {
    tx_open_ = false;
    set_tx_active(false);
  } else if(stream == rx_handle() && stream_open_) {
    stop();
    stream_open_ = false;
  }
}

size_t RsaDevice::getStreamMTU(SoapySDR::Stream *) const { return stream_mtu; }

// The TX stream (tracking generator) on or off: the output follows tx_active_ or the setting tg_enable
void RsaDevice::set_tx_active(bool active) {
  if(tx_active_ == active) {
    return;
  }
  tx_active_ = active;
  tx_next_ = std::chrono::steady_clock::now();
  apply_tg();
}

int RsaDevice::activateStream(SoapySDR::Stream *stream, int flags, long long, size_t) {
  if(flags != 0) {
    return SOAPY_SDR_NOT_SUPPORTED; // no timed start, no burst
  }
  std::scoped_lock const lock(mutex_);
  if(stream == tx_handle() && tx_open_) {
    set_tx_active(true);
    return 0;
  }
  if(stream != rx_handle() || !stream_open_) {
    return SOAPY_SDR_STREAM_ERROR;
  }
  if(!streaming_) {
    start();
  }
  return 0;
}

int RsaDevice::deactivateStream(SoapySDR::Stream *stream, int flags, long long) {
  if(flags != 0) {
    return SOAPY_SDR_NOT_SUPPORTED;
  }
  std::scoped_lock const lock(mutex_);
  if(stream == tx_handle() && tx_open_) {
    set_tx_active(false);
    return 0;
  }
  if(stream != rx_handle() || !stream_open_) {
    return SOAPY_SDR_STREAM_ERROR;
  }
  stop();
  return 0;
}

// Exact in integers: the remainder term stays under tick_rate_hz_ * 1e9, and the whole fits 64 bits for 584 years of ticks
long long RsaDevice::ticks_to_ns(uint64_t ticks) const {
  constexpr uint64_t ns_per_s = 1'000'000'000;
  uint64_t const ns = (ticks / tick_rate_hz_ * ns_per_s) + (ticks % tick_rate_hz_ * ns_per_s / tick_rate_hz_);
  return static_cast<long long>(ns);
}

// Timestamp of the next unread pair: block timestamp (112 MHz ticks) plus the pairs already handed out
long long RsaDevice::block_time_ns() const {
  auto const pair_ticks = std::llround(static_cast<double>(raw_pos_) * static_cast<double>(tick_rate_hz_) / rate_sps_);
  return ticks_to_ns(block_ticks_ + static_cast<uint64_t>(pair_ticks));
}

// GetIQData does not block: it returns 0 pairs when nothing is ready. An AGC step restarts the stream and drops the block. False on an
// error (logged).
bool RsaDevice::fetch_block() {
  int length = buffer_pairs_;
  IQSTRMIQINFO info{};
  if(auto const status = api_->IQSTREAM_GetIQData(raw_.data(), &length, &info); status != noError) {
    SoapySDR_logf(SOAPY_SDR_ERROR, "RSA IQSTREAM_GetIQData failed: %s (%d)", api_->DEVICE_GetErrorString(status), static_cast<int>(status));
    return false;
  }
  if(length <= 0) {
    return true;
  }
  raw_len_ = std::min(static_cast<size_t>(length), static_cast<size_t>(buffer_pairs_)); // never past raw_
  raw_pos_ = 0;
  scale_ = info.scaleFactor;
  block_ticks_ = info.timestamp;
  // Non-sticky status bits describe this block only: a transfer discontinuity or a buffer overflow lost samples before it
  auto const status_bits = info.acqStatus >> IQSTRM_STATUS_NONSTICKY_SHIFT;
  overrange_ = (status_bits & IQSTRM_STATUS_OVERRANGE) != 0;
  overflow_ = (status_bits & (IQSTRM_STATUS_XFER_DISCONTINUITY | IQSTRM_STATUS_IBUFFOVFLOW | IQSTRM_STATUS_OBUFFOVFLOW)) != 0;
  if(overrange_ && !std::exchange(overrange_reported_, true)) {
    SoapySDR_log(SOAPY_SDR_WARNING, "RSA: ADC over range (raise the reference level: lower the gain)");
  }
  if(agc_) {
    agc_update(overrange_);
  }
  return true;
}

int RsaDevice::readStream(SoapySDR::Stream *stream, void *const *buffs, size_t numElems, int &flags, long long &timeNs, long timeoutUs) {
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(timeoutUs);
  flags = 0;
  while(true) {
    {
      std::scoped_lock const lock(mutex_);
      if(stream != rx_handle() || !streaming_) {
        return SOAPY_SDR_STREAM_ERROR;
      }
      if(raw_pos_ == raw_len_ && !fetch_block()) {
        return SOAPY_SDR_STREAM_ERROR;
      }
      if(raw_pos_ < raw_len_) {
        flags = SOAPY_SDR_HAS_TIME;
        timeNs = block_time_ns();
        if(overflow_) { // reported once, ahead of the block that follows the gap; the block is handed out by the next call
          overflow_ = false;
          return SOAPY_SDR_OVERFLOW;
        }
        auto const n = std::min(numElems, raw_len_ - raw_pos_);
        auto const *in = raw_.data() + (2 * raw_pos_);
        if(cf32_) {
          // |x| = 1 is the reference level: volts into 50 ohm of the sample over the volts of the reference level
          auto const k = static_cast<float>(scale_ / reference_volts(active_reference_dbm_));
          auto *out = static_cast<float *>(buffs[0]);
          for(size_t i = 0; i < 2 * n; ++i) {
            out[i] = static_cast<float>(in[i]) * k;
          }
        } else {
          std::memcpy(buffs[0], in, 2 * n * sizeof(int16_t));
        }
        raw_pos_ += n;
        return static_cast<int>(n);
      }
    }
    if(std::chrono::steady_clock::now() >= deadline) {
      return SOAPY_SDR_TIMEOUT;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
}

// The samples are discarded: the tracking generator is a CW at the centre frequency. The call is paced to the sample rate so a host that
// writes as fast as it can does not spin.
int RsaDevice::writeStream(SoapySDR::Stream *stream, void const *const *, size_t numElems, int &flags, long long, long) {
  flags = 0;
  if(stream != tx_handle()) {
    return SOAPY_SDR_STREAM_ERROR;
  }
  numElems = std::min(numElems, stream_mtu); // the return value is an int
  std::chrono::steady_clock::time_point until;
  {
    std::scoped_lock const lock(mutex_);
    if(!tx_active_) {
      return SOAPY_SDR_STREAM_ERROR;
    }
    auto const now = std::chrono::steady_clock::now();
    tx_next_ = std::max(tx_next_, now - std::chrono::milliseconds(20)); // after a pause do not catch up in a burst
    tx_next_ += std::chrono::nanoseconds(static_cast<long long>(static_cast<double>(numElems) * 1e9 / tx_rate_sps_));
    until = tx_next_;
  }
  std::this_thread::sleep_until(until);
  return static_cast<int>(numElems);
}

// Antenna, gain, frequency, rate

std::vector<std::string> RsaDevice::listAntennas(int direction, size_t) const {
  if(direction == SOAPY_SDR_RX) {
    return {"RF"};
  }
  std::scoped_lock const lock(mutex_);
  return tg_available() ? std::vector<std::string>{"TG"} : std::vector<std::string>{};
}

void RsaDevice::setAntenna(int direction, size_t, std::string const &name) {
  if(name != (direction == SOAPY_SDR_RX ? "RF" : "TG")) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no antenna %s (the only one is %s), ignored", name.c_str(), direction == SOAPY_SDR_RX ? "RF" : "TG");
  }
}

// Gain elements. REF is the overall gain: the headroom under the highest reference level, reference level = +30 dBm - gain, with auto
// attenuation. ATT (the RF attenuator, manual, -51..0 dB: a negative gain) is the knob under it for hosts that show sliders. TX: TG, the
// tracking generator level in dBm.
std::vector<std::string> RsaDevice::listGains(int direction, size_t) const {
  if(direction != SOAPY_SDR_RX) {
    std::scoped_lock const lock(mutex_);
    return tg_available() ? std::vector<std::string>{std::string(gain_tg)} : std::vector<std::string>{};
  }
  return {std::string(gain_ref), std::string(gain_att)};
}

void RsaDevice::setGain(int direction, size_t, std::string const &name, double value) {
  if(!std::isfinite(value)) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: gain %g ignored", value);
    return;
  }
  std::scoped_lock const lock(mutex_);
  bool changed = false;
  if(direction != SOAPY_SDR_RX) {
    if(!tg_available() || name != gain_tg) {
      SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no TX gain element %s, ignored", name.c_str());
      return;
    }
    double const level = std::clamp(value, tg_min_level_dbm, tg_max_level_dbm);
    tg_level_dbm_ = level;
    apply_tg(); // no restart of the receiver
  } else if(agc_) {
    // The AGC owns the gains. SDR++ does not grey the sliders out, so a moved slider must not fight it; SDR++ sets every element again
    // right after the AGC is turned off.
    if(!std::exchange(agc_gain_ignored_logged_, true)) {
      SoapySDR_log(SOAPY_SDR_INFO, "RSA: gain mode is automatic (AGC), setGain ignored until it is turned off");
    }
    return;
  } else if(name == gain_ref) {
    double const reference = max_reference_dbm - std::clamp(value, 0.0, max_reference_dbm - min_reference_dbm);
    changed = reference != reference_dbm_;
    reference_dbm_ = reference;
  } else if(name == gain_att) {
    // Kept in any case, so that turning att_auto off applies the slider's value; applied only with att_auto off
    double const attenuation = std::round(std::clamp(-value, 0.0, max_attenuator_db)); // the gain is -attenuation
    changed = attenuation != attenuation_db_ && !attenuation_auto_;
    attenuation_db_ = attenuation;
    if(attenuation_auto_ && !std::exchange(att_ignored_logged_, true)) {
      SoapySDR_log(SOAPY_SDR_INFO, "RSA: auto attenuation is on (setting att_auto), ATT is kept and applied when it is turned off");
    }
  } else {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no gain element %s, ignored", name.c_str());
  }
  if(changed) {
    apply_if_streaming();
  }
}

// REF is what we set; ATT is read back from the device once it holds our settings
double RsaDevice::getGain(int direction, size_t, std::string const &name) const {
  std::scoped_lock const lock(mutex_);
  if(direction != SOAPY_SDR_RX) {
    return tg_level_dbm_;
  }
  if(name == gain_att) {
    double value = attenuation_auto_ ? 0 : -attenuation_db_;
    if(applied_) {
      api_->CONFIG_GetRFAttenuator(
          &value); // negative dB in the API as in the element (measured: auto attenuation reads -13 at -30 dBm reference level, -51 at +10 dBm)
    }
    return value == 0 ? 0.0 : value; // no -0
  }
  if(name != gain_ref) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no gain element %s", name.c_str());
  }
  return max_reference_dbm - reference_dbm_;
}

bool RsaDevice::hasGainMode(int direction, size_t) const { return direction == SOAPY_SDR_RX; }

void RsaDevice::setGainMode(int direction, size_t, bool automatic) {
  if(direction != SOAPY_SDR_RX) {
    return;
  }
  std::scoped_lock const lock(mutex_);
  agc_ = automatic;
  agc_gain_ignored_logged_ = false;
  agc_peak_dbfs_ = -200;
  agc_seconds_ = 0;
}

bool RsaDevice::getGainMode(int direction, size_t) const {
  std::scoped_lock const lock(mutex_);
  return direction == SOAPY_SDR_RX && agc_;
}

void RsaDevice::agc_update(bool overrange) {
  int16_t peak = 0;
  for(auto const v : std::span(raw_).first(2 * raw_len_)) {
    peak = std::max<int16_t>(peak, static_cast<int16_t>(std::min(std::abs(static_cast<int>(v)), 32767)));
  }
  double const peak_dbfs = 20.0 * std::log10(std::max(static_cast<double>(peak) * scale_, 1e-12) / reference_volts(active_reference_dbm_));
  agc_peak_dbfs_ = std::max(agc_peak_dbfs_, peak_dbfs);
  agc_seconds_ += static_cast<double>(raw_len_) / rate_sps_;
  double reference = reference_dbm_;
  if(overrange || peak_dbfs > -1.0) {
    reference = std::min(reference_dbm_ + 10.0, max_reference_dbm);
  } else if(agc_seconds_ >= agc_release_seconds) {
    if(agc_peak_dbfs_ < agc_release_dbfs) { // one step that puts the peak of the window at the target
      double const step = std::clamp(std::floor(agc_target_dbfs - agc_peak_dbfs_), 3.0, 30.0);
      reference = std::max(reference_dbm_ - step, agc_min_reference_dbm);
    }
    agc_peak_dbfs_ = -200;
    agc_seconds_ = 0;
  }
  if(reference != reference_dbm_) {
    SoapySDR_logf(SOAPY_SDR_DEBUG, "RSA AGC: peak %.1f dBFS, reference level %g -> %g dBm", peak_dbfs, reference_dbm_, reference);
    reference_dbm_ = reference;
    agc_peak_dbfs_ = -200;
    agc_seconds_ = 0;
    apply_if_streaming();
  }
}

SoapySDR::Range RsaDevice::getGainRange(int direction, size_t, std::string const &name) const {
  if(direction != SOAPY_SDR_RX) {
    return {tg_min_level_dbm, tg_max_level_dbm, 1};
  }
  if(name == gain_att) {
    return {-max_attenuator_db, 0, 1};
  }
  return {0, max_reference_dbm - min_reference_dbm, 1};
}

std::vector<std::string> RsaDevice::listFrequencies(int, size_t) const { return {"RF"}; }

void RsaDevice::setFrequency(int direction, size_t, std::string const &name, double frequency, SoapySDR::Kwargs const &) {
  if(name != "RF") {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no frequency component %s, ignored", name.c_str());
    return;
  }
  // Hosts do not catch: SDR++ 1.2 soapy_source calls this with its uninitialized frequency before the first tune. A value that is no
  // frequency at all is ignored, one outside the range is clamped, as other Soapy drivers do.
  if(!std::isnormal(frequency)) {
    SoapySDR::logf(SOAPY_SDR_WARNING, "RSA: frequency %g Hz ignored", frequency);
    return;
  }
  if(frequency < 9e3 || frequency > max_frequency_hz_) {
    SoapySDR::logf(SOAPY_SDR_WARNING, "RSA: %g Hz is outside 9 kHz to %g Hz, clamped", frequency, max_frequency_hz_);
    frequency = std::clamp(frequency, 9e3, max_frequency_hz_);
  }
  if(direction == SOAPY_SDR_TX) {
    SoapySDR_logf(SOAPY_SDR_INFO, "RSA: the tracking generator follows the centre frequency: TX %g Hz sets the RX centre frequency too", frequency);
  }
  std::scoped_lock const lock(mutex_);
  if(frequency != center_hz_) {
    center_hz_ = frequency;
    apply_if_streaming();
  }
}

double RsaDevice::getFrequency(int, size_t, std::string const &) const {
  std::scoped_lock const lock(mutex_);
  return center_hz_;
}

SoapySDR::RangeList RsaDevice::getFrequencyRange(int, size_t, std::string const &) const { return {{9e3, max_frequency_hz_}}; }

std::vector<double> RsaDevice::listSampleRates(int, size_t) const {
  std::vector<double> rates{};
  for(int n = 12; n >= 0; --n) {
    rates.push_back(rate_of(n));
  }
  return rates;
}

// The nearest 56 MS/s / 2^N (Soapy sets the nearest the hardware does)
void RsaDevice::setSampleRate(int direction, size_t, double rate) {
  if(!std::isnormal(rate)) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: sample rate %g ignored", rate);
    return;
  }
  auto const rates = listSampleRates(SOAPY_SDR_RX, 0);
  auto const nearest = *std::ranges::min_element(rates, {}, [&](double r) { return std::abs(std::log(r / rate)); });
  if(std::abs(nearest - rate) > 1.0) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: %g S/s is not 56 MS/s / 2^N, using %g S/s", rate, nearest);
  }
  std::scoped_lock const lock(mutex_);
  if(direction != SOAPY_SDR_RX) { // TX: only the pacing of writeStream
    tx_rate_sps_ = nearest;
  } else if(nearest != rate_sps_) {
    rate_sps_ = nearest;
    apply_if_streaming();
  }
}

double RsaDevice::getSampleRate(int direction, size_t) const {
  std::scoped_lock const lock(mutex_);
  return direction == SOAPY_SDR_RX ? rate_sps_ : tx_rate_sps_;
}

// The API ties the bandwidth to the rate (5/7 of it, pairs of 56e6/2^N): no bandwidth of its own. An empty list tells clients there is
// nothing to choose (SDR++ hides the selector); a narrower bandwidth comes with a lower sample rate.
std::vector<double> RsaDevice::listBandwidths(int, size_t) const { return {}; }

void RsaDevice::setBandwidth(int, size_t, double bandwidth) {
  if(bandwidth > 0) { // 0 means automatic to some clients
    SoapySDR_logf(SOAPY_SDR_DEBUG, "RSA: bandwidth %g Hz ignored, it is 5/7 of the sample rate (set the rate)", bandwidth);
  }
}

double RsaDevice::getBandwidth(int, size_t) const {
  std::scoped_lock const lock(mutex_);
  return rate_sps_ * bandwidth_per_rate;
}

// Settings

SoapySDR::ArgInfoList RsaDevice::getSettingInfo() const {
  SoapySDR::ArgInfo preamp;
  preamp.key = "preamp";
  preamp.value = "true";
  preamp.name = "RF preamp";
  preamp.description =
      "used at reference level -10 dBm and below (gain 40 dB and more), where it lowers the noise floor by up to 19 dB; false: always off";
  preamp.type = SoapySDR::ArgInfo::BOOL;
  SoapySDR::ArgInfo att;
  att.key = "att_auto"; // hosts that know the "<gain element>_auto" convention (the patched SDR++) grey the ATT slider out while it is on
  att.value = "true";
  att.name = "Auto attenuation";
  att.description = "the analyzer picks the RF attenuator for the reference level; false: the ATT gain element sets it";
  att.type = SoapySDR::ArgInfo::BOOL;
  SoapySDR::ArgInfoList list{preamp, att}; // ref_clock is an alias of the clock source and not listed
  // Optional hardware is only known after the connection: listed in any case, ignored (logged) on a unit without it
  SoapySDR::ArgInfo tg;
  tg.key = "tg_enable";
  tg.value = "false";
  tg.name = "Tracking generator output";
  tg.description = "CW output at the centre frequency, level: TX gain TG (-43 to -3 dBm); also switched by an active TX stream (needs the tracking "
                   "generator option)";
  tg.type = SoapySDR::ArgInfo::BOOL;
  list.push_back(tg);
  SoapySDR::ArgInfo power;
  power.key = "gnss_antenna_power";
  power.value = "false";
  power.name = "GNSS antenna power";
  power.description = "DC bias on the GNSS antenna input (active antenna) (needs the GNSS option)";
  power.type = SoapySDR::ArgInfo::BOOL;
  SoapySDR::ArgInfo system;
  system.key = "gnss_system";
  system.value = "gps+glonass";
  system.name = "GNSS system";
  system.description = "satellite systems of the receiver (needs the GNSS option)";
  system.type = SoapySDR::ArgInfo::STRING;
  for(auto const &entry : gnss_systems) {
    system.options.emplace_back(entry.first);
  }
  list.push_back(power);
  list.push_back(system);
  return list;
}

// A host does not catch: a bad key or value is logged and ignored
void RsaDevice::writeSetting(std::string const &key, std::string const &value) {
  if(key == "ref_clock" && (value == "internal" || value == "external")) {
    setClockSource(value);
    return;
  }
  std::scoped_lock const lock(mutex_);
  if(auto const flag = parse_bool(value, key == "preamp"); key == "preamp" && flag) {
    preamp_ = *flag;
  } else if(key == "att_auto" && flag) {
    attenuation_auto_ = *flag;
    att_ignored_logged_ = false;
  } else if(key == "tg_enable" && flag) {
    if(!tg_available()) {
      SoapySDR_log(SOAPY_SDR_WARNING, "RSA: setting tg_enable ignored: no tracking generator in this analyzer");
      return;
    }
    tg_enable_ = *flag;
    apply_tg(); // no restart of the receiver
    return;
  } else if(key == "gnss_antenna_power" && (value == "true" || value == "false")) {
    gnss_antenna_power_ = value == "true";
  } else if(key == "gnss_system" && std::ranges::contains(gnss_systems, value, &std::pair<std::string_view, GNSS_SATSYS>::first)) {
    gnss_system_ = value;
  } else {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: setting %s=%s not supported, ignored", key.c_str(), value.c_str());
    return;
  }
  apply_if_streaming();
}

std::string RsaDevice::readSetting(std::string const &key) const {
  if(key == "ref_clock") {
    return getClockSource();
  }
  std::scoped_lock const lock(mutex_);
  if(key == "preamp") {
    return preamp_ ? "true" : "false";
  }
  if(key == "att_auto") {
    return attenuation_auto_ ? "true" : "false";
  }
  if(key == "tg_enable") {
    return tg_enable_ ? "true" : "false";
  }
  if(key == "gnss_antenna_power") {
    return gnss_antenna_power_ ? "true" : "false";
  }
  if(key == "gnss_system") {
    return gnss_system_;
  }
  SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no setting %s", key.c_str());
  return "";
}

// Clock source

// gnss is listed once the connection told the unit has the hardware
std::vector<std::string> RsaDevice::clock_sources() const {
  std::vector<std::string> sources{"internal", "external"}; // external: the 10 MHz input
  if(connected_ && gnss_installed_) {
    sources.emplace_back("gnss");
  }
  return sources;
}

std::vector<std::string> RsaDevice::listClockSources() const {
  std::scoped_lock const lock(mutex_);
  return clock_sources();
}

void RsaDevice::setClockSource(std::string const &source) {
  std::scoped_lock const lock(mutex_);
  if(source == "gnss") { // the only name that needs the hardware to be told valid
    try_connect();       // a failure is logged and the name is then not offered
  }
  auto const sources = clock_sources();
  if(std::ranges::find(sources, source) == sources.end()) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no clock source %s, ignored", source.c_str());
    return;
  }
  if(source != clock_) {
    clock_ = source;
    apply_if_streaming();
  }
}

std::string RsaDevice::getClockSource() const {
  std::scoped_lock const lock(mutex_);
  return clock_;
}

// Time source: the default is the free-running counter; gnss aligns the reference time to the GNSS 1PPS (GNSS hardware only)
std::vector<std::string> RsaDevice::time_sources() const {
  return connected_ && gnss_installed_ ? std::vector<std::string>{"internal", "gnss"} : std::vector<std::string>{};
}

std::vector<std::string> RsaDevice::listTimeSources() const {
  std::scoped_lock const lock(mutex_);
  return time_sources();
}

void RsaDevice::setTimeSource(std::string const &source) {
  std::scoped_lock const lock(mutex_);
  if(source == "gnss") {
    try_connect();
  }
  auto const sources = time_sources();
  if(std::ranges::find(sources, source) == sources.end()) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: no time source %s, ignored", source.c_str());
    return;
  }
  if((source == "gnss") != gnss_time_) {
    gnss_time_ = source == "gnss";
    apply_if_streaming();
  }
}

std::string RsaDevice::getTimeSource() const {
  std::scoped_lock const lock(mutex_);
  return gnss_time_ ? "gnss" : "internal";
}

// Hardware time: the 112 MHz timestamp counter in ns, the same clock as the timeNs of readStream. REFTIME_SetReferenceTime only maps the
// counter to wall time (it cannot set the counter), so there is no setHardwareTime.
bool RsaDevice::hasHardwareTime(std::string const &) const { return true; }

long long RsaDevice::getHardwareTime(std::string const &) const {
  std::scoped_lock const lock(mutex_);
  if(!try_connect()) {
    return 0;
  }
  time_t seconds = 0;
  uint64_t nanoseconds = 0;
  uint64_t timestamp = 0;
  if(auto const status = api_->REFTIME_GetCurrentTime(&seconds, &nanoseconds, &timestamp); status != noError) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA REFTIME_GetCurrentTime failed: %s (%d)", api_->DEVICE_GetErrorString(status), static_cast<int>(status));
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
constexpr SensorDef sensor_table[] = {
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
};
} // namespace

std::vector<std::string> RsaDevice::listSensors() const {
  std::vector<std::string> keys{};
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
  std::scoped_lock const lock(mutex_);
  if(key != "adc_overrange" && key != "reference_level_dbm") {
    try {
      connect();
    } catch(std::exception const &error) {
      return std::string("error: ") + error.what();
    }
  }
  if(key == "over_temperature") {
    return flag(*api_, "DEVICE_GetOverTemperatureStatus", api_->DEVICE_GetOverTemperatureStatus);
  }
  if(key == "warmed_up") {
    return flag(*api_, "ALIGN_GetWarmupStatus", api_->ALIGN_GetWarmupStatus);
  }
  if(key == "alignment_needed") {
    return flag(*api_, "ALIGN_GetAlignmentNeeded", api_->ALIGN_GetAlignmentNeeded);
  }
  if(key == "adc_overrange") {
    return overrange_ ? "true" : "false";
  }
  if(key == "reference_level_dbm") {
    return std::format("{}", reference_dbm_);
  }
  if(key == "ref_locked") {
    return ref_locked(*api_);
  }
  if(key == "external_power" || key == "battery_percent") {
    return power_sensor(*api_, key == "battery_percent");
  }
  if(key == "gnss_locked") {
    return gnss_installed_ ? flag(*api_, "GNSS_GetStatusRxLock", api_->GNSS_GetStatusRxLock) : "error: no GNSS hardware";
  }
  return "error: no sensor " + key;
}

} // namespace soapy_rsa
