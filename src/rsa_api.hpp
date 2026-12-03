// The RSA API 1.0.0014 functions SoapyRSA uses, resolved at run time (see README.md: why the library is not linked).
#pragma once

#include <expected>
#include <string>
#include <vector>

#include "RSA_API.h"

namespace soapy_rsa {

#define SOAPY_RSA_FUNCTIONS(X) \
  X(ALIGN_GetAlignmentNeeded) \
  X(ALIGN_GetWarmupStatus) \
  X(CONFIG_GetAutoAttenuationEnable) \
  X(CONFIG_GetExternalRefFrequency) \
  X(CONFIG_GetFrequencyReferenceSource) \
  X(CONFIG_GetRFAttenuator) \
  X(CONFIG_GetRFPreampEnable) \
  X(CONFIG_Preset) \
  X(CONFIG_SetAutoAttenuationEnable) \
  X(CONFIG_SetCenterFreq) \
  X(CONFIG_SetEnableGnssTimeRefAlign) \
  X(CONFIG_SetFrequencyReferenceSource) \
  X(CONFIG_SetRFAttenuator) \
  X(CONFIG_SetRFPreampEnable) \
  X(CONFIG_SetReferenceLevel) \
  X(DEVICE_Connect) \
  X(DEVICE_Disconnect) \
  X(DEVICE_GetAPIVersion) \
  X(DEVICE_GetErrorString) \
  X(DEVICE_GetOverTemperatureStatus) \
  X(DEVICE_Run) \
  X(DEVICE_Search) \
  X(DEVICE_Stop) \
  X(GNSS_GetHwInstalled) \
  X(GNSS_SetAntennaPower) \
  X(GNSS_SetSatSystem) \
  X(GNSS_SetEnable) \
  X(GNSS_GetStatusRxLock) \
  X(IQSTREAM_ClearAcqStatus) \
  X(IQSTREAM_GetAcqParameters) \
  X(IQSTREAM_GetIQData) \
  X(IQSTREAM_GetIQDataBufferSize) \
  X(IQSTREAM_SetAcqBandwidth) \
  X(IQSTREAM_SetIQDataBufferSize) \
  X(IQSTREAM_SetOutputConfiguration) \
  X(IQSTREAM_Start) \
  X(IQSTREAM_Stop) \
  X(POWER_GetStatus) \
  X(REFTIME_GetCurrentTime) \
  X(REFTIME_GetTimestampRate) \
  X(TRKGEN_GetHwInstalled) \
  X(TRKGEN_SetEnable) \
  X(TRKGEN_SetOutputLevel)

struct Api {
#define X(name) decltype(&RSA_API::name) name = nullptr;
  SOAPY_RSA_FUNCTIONS(X)
#undef X
};

// Opens the library and checks the API version (1.x only); api() does it once.
std::expected<Api, std::string> load_api();

// Loaded once; a failure (library missing, symbol missing, API 2.x) is kept and returned on every call.
std::expected<Api const *, std::string> api();

struct FoundDevice {
  int id;
  std::string serial;
  std::string type;
};
std::expected<std::vector<FoundDevice>, std::string> search();

} // namespace soapy_rsa
