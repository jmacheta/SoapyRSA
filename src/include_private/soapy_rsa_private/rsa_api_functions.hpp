#ifndef SOAPY_RSA_RSA_API_FUNCTIONS_HPP
#define SOAPY_RSA_RSA_API_FUNCTIONS_HPP

// The RSA API functions the module resolves (rsa_api.hpp: Api); tests/rsa_api_check expands the list against the vendor header too.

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

#endif
