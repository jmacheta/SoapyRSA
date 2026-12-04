#include <algorithm>
#include <cmath>
#include <cstring>

#include "fake_rsa.hpp"
#include "soapy_rsa_private/rsa_api_declarations.hpp"

namespace fake_rsa {

State &state() {
  static State instance{};
  return instance;
}

void reset() { state() = State{}; }

std::mutex &mutex() {
  static std::mutex instance{};
  return instance;
}

State snapshot() {
  std::scoped_lock lock(mutex());
  return state();
}

} // namespace fake_rsa

constexpr double counts_per_unit = 8192;
constexpr double bandwidth_per_rate = 5.0 / 7.0;

using fake_rsa::State;
using fake_rsa::state;

namespace RSA_API {
extern "C" {

ReturnStatus DEVICE_Search(int *numDevicesFound, int deviceIDs[], char deviceSerial[][DEVSRCH_SERIAL_MAX_STRLEN],
                           char deviceType[][DEVSRCH_TYPE_MAX_STRLEN]) {
  state().calls += "Search ";
  *numDevicesFound = 1;
  deviceIDs[0] = 7;
  std::strcpy(deviceSerial[0], "B012345");
  std::strcpy(deviceType[0], "RSA507A");
  return noError;
}

ReturnStatus DEVICE_Connect(int deviceID) {
  state().calls += "Connect ";
  state().connected = deviceID == 7;
  return state().connected ? noError : errorNotConnected;
}

ReturnStatus DEVICE_Run() {
  state().calls += "Run ";
  if(state().run_fails) {
    return errorFailed;
  }
  state().running = true;
  return noError;
}

ReturnStatus DEVICE_Stop() {
  state().calls += "Stop ";
  state().running = false;
  return noError;
}

ReturnStatus DEVICE_Disconnect() {
  std::scoped_lock lock(fake_rsa::mutex());
  state().calls += "Disconnect ";
  state().connected = false;
  return noError;
}

ReturnStatus DEVICE_GetAPIVersion(char *apiVersion) {
  std::strcpy(apiVersion, state().api_version.c_str());
  return noError;
}

char const *DEVICE_GetErrorString(ReturnStatus status) { return status == noError ? "no error" : "fake error"; }

ReturnStatus CONFIG_Preset() {
  state().calls += "Preset ";
  return noError;
}

ReturnStatus CONFIG_SetReferenceLevel(double refLevel) {
  state().calls += "RefLevel ";
  state().reference_dbm = refLevel;
  return noError;
}

ReturnStatus CONFIG_SetRFPreampEnable(bool enable) {
  state().calls += "Preamp ";
  state().preamp = enable;
  return noError;
}

ReturnStatus CONFIG_SetCenterFreq(double cf) {
  state().calls += "CenterFreq ";
  state().center_hz = cf;
  return noError;
}

ReturnStatus CONFIG_SetFrequencyReferenceSource(FREQREF_SOURCE src) {
  if(src == FRS_EXTREF && state().ext_ref_no_signal) {
    return errorFailed;
  }
  state().ext_ref = static_cast<int>(src);
  return noError;
}

ReturnStatus CONFIG_GetFrequencyReferenceSource(FREQREF_SOURCE *src) {
  *src = static_cast<FREQREF_SOURCE>(state().ext_ref);
  return noError;
}

ReturnStatus CONFIG_GetExternalRefFrequency(double *f) {
  *f = state().ext_ref_hz;
  return noError;
}

ReturnStatus CONFIG_SetAutoAttenuationEnable(bool enable) {
  state().calls += "AutoAtt ";
  state().auto_attenuation = enable;
  return noError;
}

ReturnStatus CONFIG_GetAutoAttenuationEnable(bool *enable) {
  *enable = state().auto_attenuation;
  return noError;
}

ReturnStatus CONFIG_SetRFAttenuator(double value) {
  state().calls += "Att ";
  state().attenuator_db = value;
  return noError;
}

// negative dB as the real API; the fake's auto attenuation follows what was measured (-13 at -30 dBm, -51 at +10 dBm), not the real rule
ReturnStatus CONFIG_GetRFAttenuator(double *value) {
  *value = state().auto_attenuation ? -std::clamp(state().reference_dbm + 43, 0.0, 51.0) : state().attenuator_db;
  return noError;
}

ReturnStatus CONFIG_GetRFPreampEnable(bool *enable) {
  *enable = state().preamp;
  return noError;
}

#define FAKE_STATUS(name, arg, field)                                                                                                                \
  ReturnStatus name(arg) {                                                                                                                           \
    if(state().sensor_calls_fail) {                                                                                                                  \
      return errorFailed;                                                                                                                            \
    }                                                                                                                                                \
    *value = state().field;                                                                                                                          \
    return noError;                                                                                                                                  \
  }
FAKE_STATUS(DEVICE_GetOverTemperatureStatus, bool *value, over_temperature)
FAKE_STATUS(ALIGN_GetWarmupStatus, bool *value, warmed_up)
FAKE_STATUS(ALIGN_GetAlignmentNeeded, bool *value, alignment_needed)
FAKE_STATUS(GNSS_GetHwInstalled, bool *value, gnss_installed)
FAKE_STATUS(GNSS_GetStatusRxLock, bool *value, gnss_lock)
FAKE_STATUS(TRKGEN_GetHwInstalled, bool *value, tg_installed)

ReturnStatus TRKGEN_SetEnable(bool enable) {
  state().calls += "TgEnable ";
  state().tg_enabled = enable;
  return noError;
}

ReturnStatus TRKGEN_SetOutputLevel(double level) {
  state().calls += "TgLevel ";
  if(!state().tg_enabled) { // as the real API: the level can only be set while the generator is enabled
    return errorFailed;
  }
  state().tg_level_dbm = level;
  return noError;
}

ReturnStatus GNSS_SetEnable(bool enable) {
  state().gnss_enabled = enable;
  return noError;
}

ReturnStatus GNSS_SetSatSystem(GNSS_SATSYS system) {
  state().gnss_system = static_cast<int>(system);
  return noError;
}

ReturnStatus GNSS_SetAntennaPower(bool powered) {
  state().gnss_antenna_power = powered;
  return noError;
}

ReturnStatus CONFIG_SetEnableGnssTimeRefAlign(bool enable) {
  state().gnss_time_align = enable;
  return noError;
}

ReturnStatus POWER_GetStatus(POWER_INFO *info) {
  if(state().sensor_calls_fail) {
    return errorFailed;
  }
  *info = {true, state().battery_present, state().battery_percent, false, false, false};
  return noError;
}

ReturnStatus REFTIME_GetCurrentTime(time_t *sec, uint64_t *nsec, uint64_t *timestamp) {
  if(state().sensor_calls_fail) {
    return errorFailed;
  }
  *sec = 1700000000;
  *nsec = 5;
  *timestamp = state().timestamp;
  return noError;
}

ReturnStatus IQSTREAM_SetAcqBandwidth(double bwHz_req) {
  state().requested_bandwidth_hz = bwHz_req;
  return noError;
}

// The rate: the slowest 56 MS/s / 2^N whose bandwidth (5/7 of it) holds the request
ReturnStatus IQSTREAM_GetAcqParameters(double *bwHz_act, double *srSps) {
  double rate = 56e6;
  while(rate / 2 * bandwidth_per_rate >= state().requested_bandwidth_hz - 1.0 && rate > 3.5e6) {
    rate /= 2;
  }
  *srSps = rate;
  state().rate_hz = rate;
  *bwHz_act = rate * bandwidth_per_rate;
  return noError;
}

ReturnStatus IQSTREAM_SetOutputConfiguration(IQSOUTDEST dest, IQSOUTDTYPE dtype) {
  return dest == IQSOD_CLIENT && dtype == IQSODT_INT16 ? noError : errorStreamingInvalidParameters;
}

ReturnStatus IQSTREAM_SetIQDataBufferSize(int) { return noError; }

ReturnStatus IQSTREAM_GetIQDataBufferSize(int *maxSize) {
  *maxSize = 8192;
  return noError;
}

ReturnStatus IQSTREAM_Start() {
  state().calls += "StreamStart ";
  state().position = 0;
  return state().running ? noError : errorFailed; // the stream needs the device running
}

ReturnStatus IQSTREAM_Stop() {
  state().calls += "StreamStop ";
  return noError;
}

ReturnStatus IQSTREAM_GetIQData(void *iqdata, int *iqlen, IQSTRMIQINFO *iqinfo) {
  State &s = state();
  size_t n = std::min({static_cast<size_t>(*iqlen), s.chunk, s.signal.size() - s.position});
  auto *out = static_cast<int16_t *>(iqdata);
  for(size_t i = 0; i < n; ++i) {
    std::complex<float> x = s.signal[s.position + i];
    out[2 * i] = static_cast<int16_t>(std::lround(static_cast<double>(x.real()) * counts_per_unit));
    out[2 * i + 1] = static_cast<int16_t>(std::lround(static_cast<double>(x.imag()) * counts_per_unit));
  }
  iqinfo->timestamp = static_cast<uint64_t>(static_cast<double>(s.position) * 112e6 / s.rate_hz);
  s.position += n;
  *iqlen = static_cast<int>(n);
  iqinfo->scaleFactor = std::sqrt(50.0 * 1e-3) / counts_per_unit; // volts into 50 ohm: 1.0 = 0 dBm
  iqinfo->acqStatus = 0;
  if(n > 0 && !s.status_per_call.empty()) {
    iqinfo->acqStatus = s.status_per_call.front();
    s.status_per_call.erase(s.status_per_call.begin());
  }
  return noError;
}

void IQSTREAM_ClearAcqStatus() {}

ReturnStatus REFTIME_GetTimestampRate(uint64_t *o_refTimestampRate) {
  *o_refTimestampRate = 112000000;
  return noError;
}

} // extern "C"
} // namespace RSA_API
