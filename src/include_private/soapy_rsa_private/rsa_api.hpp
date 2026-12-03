#ifndef SOAPY_RSA_RSA_API_HPP
#define SOAPY_RSA_RSA_API_HPP

// The RSA API functions SoapyRSA uses, resolved at run time (doc/development/architecture.md: why the library is not linked).

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "RSA_API.h"
#include "soapy_rsa/rsa_device.hpp"

namespace soapy_rsa {

// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): an X-macro, the one list of the functions for the struct and the loader
#define SOAPY_RSA_FUNCTIONS(X)                                                                                                                       \
  X(ALIGN_GetAlignmentNeeded)                                                                                                                        \
  X(ALIGN_GetWarmupStatus)                                                                                                                           \
  X(CONFIG_GetAutoAttenuationEnable)                                                                                                                 \
  X(CONFIG_GetExternalRefFrequency)                                                                                                                  \
  X(CONFIG_GetFrequencyReferenceSource)                                                                                                              \
  X(CONFIG_GetRFAttenuator)                                                                                                                          \
  X(CONFIG_GetRFPreampEnable)                                                                                                                        \
  X(CONFIG_Preset)                                                                                                                                   \
  X(CONFIG_SetAutoAttenuationEnable)                                                                                                                 \
  X(CONFIG_SetCenterFreq)                                                                                                                            \
  X(CONFIG_SetEnableGnssTimeRefAlign)                                                                                                                \
  X(CONFIG_SetFrequencyReferenceSource)                                                                                                              \
  X(CONFIG_SetRFAttenuator)                                                                                                                          \
  X(CONFIG_SetRFPreampEnable)                                                                                                                        \
  X(CONFIG_SetReferenceLevel)                                                                                                                        \
  X(DEVICE_Connect)                                                                                                                                  \
  X(DEVICE_Disconnect)                                                                                                                               \
  X(DEVICE_GetAPIVersion)                                                                                                                            \
  X(DEVICE_GetErrorString)                                                                                                                           \
  X(DEVICE_GetOverTemperatureStatus)                                                                                                                 \
  X(DEVICE_Run)                                                                                                                                      \
  X(DEVICE_Search)                                                                                                                                   \
  X(DEVICE_Stop)                                                                                                                                     \
  X(GNSS_GetHwInstalled)                                                                                                                             \
  X(GNSS_SetAntennaPower)                                                                                                                            \
  X(GNSS_SetSatSystem)                                                                                                                               \
  X(GNSS_SetEnable)                                                                                                                                  \
  X(GNSS_GetStatusRxLock)                                                                                                                            \
  X(IQSTREAM_ClearAcqStatus)                                                                                                                         \
  X(IQSTREAM_GetAcqParameters)                                                                                                                       \
  X(IQSTREAM_GetIQData)                                                                                                                              \
  X(IQSTREAM_GetIQDataBufferSize)                                                                                                                    \
  X(IQSTREAM_SetAcqBandwidth)                                                                                                                        \
  X(IQSTREAM_SetIQDataBufferSize)                                                                                                                    \
  X(IQSTREAM_SetOutputConfiguration)                                                                                                                 \
  X(IQSTREAM_Start)                                                                                                                                  \
  X(IQSTREAM_Stop)                                                                                                                                   \
  X(POWER_GetStatus)                                                                                                                                 \
  X(REFTIME_GetCurrentTime)                                                                                                                          \
  X(REFTIME_GetTimestampRate)                                                                                                                        \
  X(TRKGEN_GetHwInstalled)                                                                                                                           \
  X(TRKGEN_SetEnable)                                                                                                                                \
  X(TRKGEN_SetOutputLevel)

struct Api {
#define X(name) decltype(&RSA_API::name) name = nullptr; // NOLINT(bugprone-macro-parentheses,cppcoreguidelines-macro-usage): a declarator
  SOAPY_RSA_FUNCTIONS(X)                                 // NOLINT(readability-identifier-naming): not our code
#undef X
};

/**
 * Chooses the vendor library to load.
 *
 * @param from_args the device argument rsa_library, empty when not given
 *
 * @return from_args, else the environment variable SOAPY_RSA_API_LIBRARY, else the path found at configure time
 */
[[nodiscard]] std::string library_path(std::string_view from_args);

/**
 * Opens the library, resolves the functions and checks the API version (rule per platform: library.hpp).
 *
 * @param library_from_args the device argument rsa_library, empty when not given
 *
 * @return the functions, or why the library is not usable
 */
[[nodiscard]] std::expected<Api, std::string> load_api(std::string_view library_from_args = {});

/**
 * Reads the vendor API version.
 *
 * @param api the loaded functions
 *
 * @return the DEVICE_GetAPIVersion string, or why the call failed
 */
[[nodiscard]] std::expected<std::string, std::string> version_of(Api const &api);

/**
 * The process-wide functions, loaded by the first call. A failure (library missing, symbol missing, API version refused) is kept and
 * returned on every call.
 *
 * @param library_from_args the device argument rsa_library; only the first call of the process uses it
 *
 * @return the functions, or why the library is not usable
 */
[[nodiscard]] std::expected<Api const *, std::string> api(std::string_view library_from_args = {});

/**
 * Searches for analyzers (DEVICE_Search). Not to be called while connected: Holder in rsa_device.cpp lists the held one from memory.
 *
 * @return the analyzers found, or why the search failed
 */
[[nodiscard]] std::expected<std::vector<FoundDevice>, std::string> search();

} // namespace soapy_rsa

#endif
