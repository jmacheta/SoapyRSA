#include "rsa_device.hpp"

#include <SoapySDR/Formats.hpp>
#include <SoapySDR/Logger.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>

namespace soapy_rsa {
namespace {

using namespace RSA_API;

constexpr std::string_view kGain = "REF";

// Highest tuning frequency by model, from the data sheets. The RSA306 and 500A series share the 40 MHz IQ stream.
struct Model {
  std::string_view prefix;
  double max_hz;
};
constexpr Model kModels[] = {{"RSA306", 6.2e9}, {"RSA503", 3e9}, {"RSA505", 3e9}, {"RSA507", 7.5e9}, {"RSA513", 13.6e9}, {"RSA518", 18e9}};

double max_frequency_hz(std::string_view type) {
  auto const model = std::ranges::find_if(kModels, [&](Model const &m) { return type.starts_with(m.prefix); });
  return model != std::end(kModels) ? model->max_hz : 7.5e9;
}

constexpr double rate_of(int n) { return kBaseRate_Sps / static_cast<double>(1 << n); }

// The analyzer takes one device per process: an open one is listed from memory (searching while connected is not known to be safe).
std::mutex open_mutex;
std::optional<FoundDevice> open_device;

} // namespace

SoapySDR::KwargsList find_devices(SoapySDR::Kwargs const &args) {
  static bool reported = false;
  std::vector<FoundDevice> found{};
  {
    std::lock_guard lock(open_mutex);
    if(open_device) {
      found.push_back(*open_device);
    } else if(auto searched = search()) {
      found = std::move(*searched);
    } else if(!std::exchange(reported, true)) {
      SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: %s", searched.error().c_str());
    }
  }
  SoapySDR::KwargsList result{};
  for(auto const &device : found) {
    if(auto const serial = args.find("serial"); serial != args.end() && serial->second != device.serial) {
      continue;
    }
    result.push_back({{"driver", "rsa"}, {"serial", device.serial}, {"type", device.type}, {"label", std::format("Tektronix {} {}", device.type, device.serial)}});
  }
  return result;
}

RsaDevice::RsaDevice(SoapySDR::Kwargs const &args) {
  auto const loaded = api();
  if(!loaded) {
    throw std::runtime_error("RSA: " + loaded.error());
  }
  api_ = *loaded;
  char version[200] = {};
  api_->DEVICE_GetAPIVersion(version);
  api_version_ = version;

  auto const get = [&](char const *key, std::string fallback) {
    auto const it = args.find(key);
    return it != args.end() ? it->second : fallback;
  };
  external_reference_ = get("ref_clock", "internal") == "external";
  preamp_ = get("preamp", "auto");
  if(preamp_ != "auto" && preamp_ != "on" && preamp_ != "off") {
    throw std::invalid_argument("RSA: preamp must be auto, on or off");
  }

  std::lock_guard open_lock(open_mutex);
  if(open_device) {
    throw std::runtime_error("RSA: a device is already open in this process (the API allows one)");
  }
  auto const devices = search();
  if(!devices) {
    throw std::runtime_error("RSA: " + devices.error());
  }
  std::string const serial = get("serial", "");
  auto const chosen = std::ranges::find_if(*devices, [&](FoundDevice const &d) { return serial.empty() || d.serial == serial; });
  if(chosen == devices->end()) {
    throw std::runtime_error(serial.empty() ? "RSA: no device found" : "RSA: no device with serial " + serial);
  }
  check(api_->DEVICE_Connect(chosen->id), "DEVICE_Connect");
  serial_ = chosen->serial;
  type_ = chosen->type;
  max_frequency_hz_ = max_frequency_hz(type_);
  try {
    check(api_->CONFIG_Preset(), "CONFIG_Preset"); // never ALIGN_RunAlignment: it shifted the levels by -5.6 dB until the USB cable was replugged
    check(api_->REFTIME_GetTimestampRate(&tick_rate_), "REFTIME_GetTimestampRate");
  } catch(...) {
    api_->DEVICE_Disconnect();
    throw;
  }
  open_device = *chosen;
  SoapySDR_logf(SOAPY_SDR_INFO, "RSA: %s %s, API %s", type_.c_str(), serial_.c_str(), api_version_.c_str());
}

RsaDevice::~RsaDevice() {
  {
    std::lock_guard lock(mutex_);
    stop();
    api_->DEVICE_Disconnect();
  }
  std::lock_guard lock(open_mutex);
  open_device.reset();
}

void RsaDevice::check(ReturnStatus status, char const *what) const {
  if(status != noError) {
    throw std::runtime_error(std::format("RSA {} failed: {} ({})", what, api_->DEVICE_GetErrorString(status), static_cast<int>(status)));
  }
}

bool RsaDevice::preamp_on() const { return preamp_ == "on" || (preamp_ == "auto" && reference_dbm_ <= kPreampMaxReference_dbm); }

// Settings only change with the device stopped: stop stream, DEVICE_Stop, change, DEVICE_Run, IQSTREAM_Start
void RsaDevice::stop() {
  if(streaming_) {
    api_->IQSTREAM_Stop();
  }
  api_->DEVICE_Stop();
  streaming_ = false;
  raw_len_ = raw_pos_ = 0;
}

void RsaDevice::start() {
  try {
    check(api_->CONFIG_SetCenterFreq(center_hz_), "CONFIG_SetCenterFreq");
    check(api_->CONFIG_SetReferenceLevel(reference_dbm_), "CONFIG_SetReferenceLevel");
    // The API leaves the preamp off, and the reference level alone does not lower the noise floor (-65 dBm in 2 MHz at 2.4 GHz); the preamp
    // gives -82 dBm. scaleFactor includes its gain, so the levels read the same.
    check(api_->CONFIG_SetRFPreampEnable(preamp_on()), "CONFIG_SetRFPreampEnable");
    if(external_reference_ != applied_external_reference_) {
      check(api_->CONFIG_SetFrequencyReferenceSource(external_reference_ ? FRS_EXTREF : FRS_INTERNAL), "CONFIG_SetFrequencyReferenceSource");
      applied_external_reference_ = external_reference_;
    }
    check(api_->IQSTREAM_SetAcqBandwidth(rate_ * kBandwidthPerRate), "IQSTREAM_SetAcqBandwidth");
    double bandwidth = 0;
    double rate = 0;
    check(api_->IQSTREAM_GetAcqParameters(&bandwidth, &rate), "IQSTREAM_GetAcqParameters");
    if(std::abs(rate - rate_) > 1.0) {
      throw std::runtime_error(std::format("RSA runs the stream at {} S/s, not the {} S/s asked", rate, rate_));
    }
    check(api_->IQSTREAM_SetOutputConfiguration(IQSOD_CLIENT, IQSODT_INT16), "IQSTREAM_SetOutputConfiguration");
    check(api_->IQSTREAM_SetIQDataBufferSize(1 << 16), "IQSTREAM_SetIQDataBufferSize"); // in IQ pairs
    check(api_->IQSTREAM_GetIQDataBufferSize(&buffer_pairs_), "IQSTREAM_GetIQDataBufferSize");
    raw_.assign(2 * static_cast<size_t>(buffer_pairs_), 0);
    api_->IQSTREAM_ClearAcqStatus();
    check(api_->DEVICE_Run(), "DEVICE_Run");
    check(api_->IQSTREAM_Start(), "IQSTREAM_Start");
  } catch(...) {
    stop();
    throw;
  }
  streaming_ = true;
  overrange_reported_ = false;
  overflow_ = false;
  active_reference_dbm_ = reference_dbm_;
}

void RsaDevice::apply_if_streaming() {
  if(!streaming_) {
    return;
  }
  auto const begin = std::chrono::steady_clock::now();
  stop();
  start();
  SoapySDR_logf(SOAPY_SDR_DEBUG, "RSA: restarted in %lld ms",
                static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count()));
}

// Stream

std::vector<std::string> RsaDevice::getStreamFormats(int, size_t) const { return {SOAPY_SDR_CS16, SOAPY_SDR_CF32}; }

// fullScale is the int16 value of a signal at the reference level (|x| = 1 in CF32); 32768 until a block told the scale factor
std::string RsaDevice::getNativeStreamFormat(int, size_t, double &fullScale) const {
  std::lock_guard lock(mutex_);
  fullScale = 32768;
  if(scale_ > 0) {
    fullScale = std::sqrt(50.0 * 1e-3 * std::pow(10.0, active_reference_dbm_ / 10.0)) / scale_;
  }
  return SOAPY_SDR_CS16;
}

SoapySDR::Stream *RsaDevice::setupStream(int direction, std::string const &format, std::vector<size_t> const &channels, SoapySDR::Kwargs const &) {
  if(direction != SOAPY_SDR_RX) {
    throw std::invalid_argument("RSA: RX only");
  }
  if(channels.size() > 1 || (channels.size() == 1 && channels[0] != 0)) {
    throw std::invalid_argument("RSA: one channel (0)");
  }
  if(format != SOAPY_SDR_CS16 && format != SOAPY_SDR_CF32) {
    throw std::invalid_argument("RSA: stream format " + format + " not supported (CS16, CF32)");
  }
  std::lock_guard lock(mutex_);
  if(stream_open_) {
    throw std::runtime_error("RSA: the stream is already open");
  }
  stream_open_ = true;
  cf32_ = format == SOAPY_SDR_CF32;
  return reinterpret_cast<SoapySDR::Stream *>(this);
}

void RsaDevice::closeStream(SoapySDR::Stream *) {
  std::lock_guard lock(mutex_);
  stop();
  stream_open_ = false;
}

size_t RsaDevice::getStreamMTU(SoapySDR::Stream *) const { return 1 << 16; }

int RsaDevice::activateStream(SoapySDR::Stream *, int flags, long long, size_t) {
  if(flags != 0) {
    return SOAPY_SDR_NOT_SUPPORTED; // no timed start, no burst
  }
  std::lock_guard lock(mutex_);
  if(!streaming_) {
    start();
  }
  return 0;
}

int RsaDevice::deactivateStream(SoapySDR::Stream *, int flags, long long) {
  if(flags != 0) {
    return SOAPY_SDR_NOT_SUPPORTED;
  }
  std::lock_guard lock(mutex_);
  stop();
  return 0;
}

// Timestamp of the next unread pair: block timestamp (112 MHz ticks) plus the pairs already handed out
double RsaDevice::block_time_ns() const {
  auto const ticks = block_ticks_ + static_cast<uint64_t>(std::llround(static_cast<double>(raw_pos_) * static_cast<double>(tick_rate_) / rate_));
  return static_cast<double>(ticks / tick_rate_) * 1e9 + static_cast<double>(ticks % tick_rate_) * 1e9 / static_cast<double>(tick_rate_);
}

int RsaDevice::readStream(SoapySDR::Stream *, void *const *buffs, size_t numElems, int &flags, long long &timeNs, long timeoutUs) {
  auto const deadline = std::chrono::steady_clock::now() + std::chrono::microseconds(timeoutUs);
  flags = 0;
  while(true) {
    {
      std::lock_guard lock(mutex_);
      if(!streaming_) {
        return SOAPY_SDR_STREAM_ERROR;
      }
      if(raw_pos_ == raw_len_) { // GetIQData does not block: it returns 0 pairs when nothing is ready
        int length = buffer_pairs_;
        IQSTRMIQINFO info{};
        if(auto const status = api_->IQSTREAM_GetIQData(raw_.data(), &length, &info); status != noError) {
          SoapySDR_logf(SOAPY_SDR_ERROR, "RSA IQSTREAM_GetIQData failed: %s (%d)", api_->DEVICE_GetErrorString(status), static_cast<int>(status));
          return SOAPY_SDR_STREAM_ERROR;
        }
        if(length > 0) {
          raw_len_ = static_cast<size_t>(length);
          raw_pos_ = 0;
          scale_ = info.scaleFactor;
          block_ticks_ = info.timestamp;
          // Non-sticky status bits describe this block only: a transfer discontinuity or a buffer overflow lost samples before it
          auto const status_bits = info.acqStatus >> IQSTRM_STATUS_NONSTICKY_SHIFT;
          overflow_ = (status_bits & (IQSTRM_STATUS_XFER_DISCONTINUITY | IQSTRM_STATUS_IBUFFOVFLOW | IQSTRM_STATUS_OBUFFOVFLOW)) != 0;
          if((status_bits & IQSTRM_STATUS_OVERRANGE) != 0 && !std::exchange(overrange_reported_, true)) {
            SoapySDR_log(SOAPY_SDR_WARNING, "RSA: ADC over range (raise the reference level: lower the gain)");
          }
          if(agc_) {
            agc_update((status_bits & IQSTRM_STATUS_OVERRANGE) != 0);
            continue; // from the top: this block, or after a restart (the block dropped) the next one
          }
        }
      }
      if(raw_pos_ < raw_len_) {
        flags = SOAPY_SDR_HAS_TIME;
        timeNs = static_cast<long long>(block_time_ns());
        if(overflow_) { // reported once, ahead of the block that follows the gap; the block is handed out by the next call
          overflow_ = false;
          return SOAPY_SDR_OVERFLOW;
        }
        auto const n = std::min(numElems, raw_len_ - raw_pos_);
        auto const *in = raw_.data() + 2 * raw_pos_;
        if(cf32_) {
          // |x| = 1 is the reference level: volts into 50 ohm of the sample over the volts of the reference level
          auto const k = static_cast<float>(scale_ / std::sqrt(50.0 * 1e-3 * std::pow(10.0, active_reference_dbm_ / 10.0)));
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

// Antenna, gain, frequency, rate

std::vector<std::string> RsaDevice::listAntennas(int direction, size_t) const { return direction == SOAPY_SDR_RX ? std::vector<std::string>{"RF"} : std::vector<std::string>{}; }

void RsaDevice::setAntenna(int, size_t, std::string const &name) {
  if(name != "RF") {
    throw std::invalid_argument("RSA: the only antenna is RF");
  }
}

// One gain: the headroom under the highest reference level, reference level = +30 dBm - gain
std::vector<std::string> RsaDevice::listGains(int, size_t) const { return {std::string(kGain)}; }

void RsaDevice::setGain(int, size_t, std::string const &name, double value) {
  if(name != kGain) {
    throw std::invalid_argument("RSA: no gain " + name);
  }
  std::lock_guard lock(mutex_);
  double const reference = kMaxReference_dbm - std::clamp(value, 0.0, kMaxReference_dbm - kMinReference_dbm);
  if(reference != reference_dbm_) {
    reference_dbm_ = reference;
    apply_if_streaming();
  }
}

double RsaDevice::getGain(int, size_t, std::string const &) const {
  std::lock_guard lock(mutex_);
  return kMaxReference_dbm - reference_dbm_;
}

bool RsaDevice::hasGainMode(int, size_t) const { return true; }

void RsaDevice::setGainMode(int, size_t, bool automatic) {
  std::lock_guard lock(mutex_);
  agc_ = automatic;
  agc_peak_dbfs_ = -200;
  agc_seconds_ = 0;
}

bool RsaDevice::getGainMode(int, size_t) const {
  std::lock_guard lock(mutex_);
  return agc_;
}

void RsaDevice::agc_update(bool overrange) {
  int16_t peak = 0;
  for(auto const v : std::span(raw_).first(2 * raw_len_)) {
    peak = std::max<int16_t>(peak, static_cast<int16_t>(std::min(std::abs(static_cast<int>(v)), 32767)));
  }
  double const reference_v = std::sqrt(50.0 * 1e-3 * std::pow(10.0, active_reference_dbm_ / 10.0));
  double const peak_dbfs = 20.0 * std::log10(std::max(static_cast<double>(peak) * scale_, 1e-12) / reference_v);
  agc_peak_dbfs_ = std::max(agc_peak_dbfs_, peak_dbfs);
  agc_seconds_ += static_cast<double>(raw_len_) / rate_;
  double reference = reference_dbm_;
  if(overrange || peak_dbfs > -1.0) {
    reference = std::min(reference_dbm_ + 10.0, kMaxReference_dbm);
  } else if(agc_seconds_ >= kAgcReleaseSeconds) {
    if(agc_peak_dbfs_ < kAgcReleaseDbfs) { // one step that puts the peak of the window at the target
      double const step = std::clamp(std::floor(kAgcTargetDbfs - agc_peak_dbfs_), 3.0, 30.0);
      reference = std::max(reference_dbm_ - step, kAgcMinReference_dbm);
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

SoapySDR::Range RsaDevice::getGainRange(int, size_t, std::string const &) const { return {0, kMaxReference_dbm - kMinReference_dbm, 1}; }

std::vector<std::string> RsaDevice::listFrequencies(int, size_t) const { return {"RF"}; }

void RsaDevice::setFrequency(int, size_t, std::string const &name, double frequency, SoapySDR::Kwargs const &) {
  if(name != "RF") {
    throw std::invalid_argument("RSA: no frequency component " + name);
  }
  // Hosts do not catch: SDR++ 1.2 soapy_source calls this with its uninitialised frequency before the first tune. A value that is no
  // frequency at all is ignored, one outside the range is clamped, as other Soapy drivers do.
  if(!std::isnormal(frequency)) {
    SoapySDR::logf(SOAPY_SDR_WARNING, "RSA: frequency %g Hz ignored", frequency);
    return;
  }
  if(frequency < 9e3 || frequency > max_frequency_hz_) {
    SoapySDR::logf(SOAPY_SDR_WARNING, "RSA: %g Hz is outside 9 kHz to %g Hz, clamped", frequency, max_frequency_hz_);
    frequency = std::clamp(frequency, 9e3, max_frequency_hz_);
  }
  std::lock_guard lock(mutex_);
  if(frequency != center_hz_) {
    center_hz_ = frequency;
    apply_if_streaming();
  }
}

double RsaDevice::getFrequency(int, size_t, std::string const &) const {
  std::lock_guard lock(mutex_);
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
void RsaDevice::setSampleRate(int, size_t, double rate) {
  auto const rates = listSampleRates(SOAPY_SDR_RX, 0);
  auto const nearest = *std::ranges::min_element(rates, {}, [&](double r) { return std::abs(std::log(r / rate)); });
  if(std::abs(nearest - rate) > 1.0) {
    SoapySDR_logf(SOAPY_SDR_WARNING, "RSA: %g S/s is not 56 MS/s / 2^N, using %g S/s", rate, nearest);
  }
  std::lock_guard lock(mutex_);
  if(nearest != rate_) {
    rate_ = nearest;
    apply_if_streaming();
  }
}

double RsaDevice::getSampleRate(int, size_t) const {
  std::lock_guard lock(mutex_);
  return rate_;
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
  std::lock_guard lock(mutex_);
  return rate_ * kBandwidthPerRate;
}

// Settings

SoapySDR::ArgInfoList RsaDevice::getSettingInfo() const {
  SoapySDR::ArgInfo preamp;
  preamp.key = "preamp";
  preamp.value = "auto";
  preamp.name = "RF preamp";
  preamp.description = "auto: on at reference level -10 dBm and below (gain 40 dB and more), where it lowers the noise floor by up to 19 dB";
  preamp.type = SoapySDR::ArgInfo::STRING;
  preamp.options = {"auto", "on", "off"};
  SoapySDR::ArgInfo ref;
  ref.key = "ref_clock";
  ref.value = "internal";
  ref.name = "Frequency reference";
  ref.description = "internal, or the external 10 MHz input";
  ref.type = SoapySDR::ArgInfo::STRING;
  ref.options = {"internal", "external"};
  return {preamp, ref};
}

void RsaDevice::writeSetting(std::string const &key, std::string const &value) {
  std::lock_guard lock(mutex_);
  if(key == "preamp" && (value == "auto" || value == "on" || value == "off")) {
    preamp_ = value;
  } else if(key == "ref_clock" && (value == "internal" || value == "external")) {
    external_reference_ = value == "external";
  } else {
    throw std::invalid_argument("RSA: setting " + key + "=" + value + " not supported");
  }
  apply_if_streaming();
}

std::string RsaDevice::readSetting(std::string const &key) const {
  std::lock_guard lock(mutex_);
  if(key == "preamp") {
    return preamp_;
  }
  if(key == "ref_clock") {
    return external_reference_ ? "external" : "internal";
  }
  throw std::invalid_argument("RSA: no setting " + key);
}

} // namespace soapy_rsa
