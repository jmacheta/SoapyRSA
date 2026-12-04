// The binary interface of the RSA API, one line per fact, from the declarations included before this header. Signatures appear as mangled
// type names.
#pragma once

#include <cstddef>
#include <format>
#include <string>
#include <typeinfo>
#include <vector>

#include "soapy_rsa_private/rsa_api_functions.hpp"

// NOLINTBEGIN(cppcoreguidelines-macro-usage,bugprone-macro-parentheses,cppcoreguidelines-pro-type-vararg): offsetof and names need macros
#define SOAPY_RSA_TYPE(type) out.push_back(std::format("{}: size {}, align {}", #type, sizeof(RSA_API::type), alignof(RSA_API::type)));
#define SOAPY_RSA_FIELD(type, field)                                                                                                                 \
  out.push_back(std::format("{}::{}: offset {}, {}", #type, #field, offsetof(RSA_API::type, field), typeid(decltype(RSA_API::type::field)).name()));
#define SOAPY_RSA_VALUE(name) out.push_back(std::format("{} = {}", #name, static_cast<long long>(RSA_API::name)));
#define SOAPY_RSA_FUNCTION(function) out.push_back(std::format("{}: {}", #function, typeid(decltype(&RSA_API::function)).name()));

namespace {

[[maybe_unused]] std::vector<std::string> rsa_api_dump() {
  std::vector<std::string> out{};
  SOAPY_RSA_FUNCTIONS(SOAPY_RSA_FUNCTION)

  SOAPY_RSA_TYPE(ReturnStatus)
  SOAPY_RSA_VALUE(noError)
  SOAPY_RSA_VALUE(errorNotConnected)
  SOAPY_RSA_VALUE(errorParameter)
  SOAPY_RSA_VALUE(errorStreamingInvalidParameters)
  SOAPY_RSA_VALUE(errorFailed)

  SOAPY_RSA_VALUE(DEVSRCH_MAX_NUM_DEVICES)
  SOAPY_RSA_VALUE(DEVSRCH_SERIAL_MAX_STRLEN)
  SOAPY_RSA_VALUE(DEVSRCH_TYPE_MAX_STRLEN)

  SOAPY_RSA_TYPE(FREQREF_SOURCE)
  SOAPY_RSA_VALUE(FRS_INTERNAL)
  SOAPY_RSA_VALUE(FRS_EXTREF)
  SOAPY_RSA_VALUE(FRS_GNSS)
  SOAPY_RSA_VALUE(FRS_USER)

  SOAPY_RSA_TYPE(IQSOUTDEST)
  SOAPY_RSA_VALUE(IQSOD_CLIENT)
  SOAPY_RSA_VALUE(IQSOD_FILE_TIQ)
  SOAPY_RSA_VALUE(IQSOD_FILE_SIQ)
  SOAPY_RSA_VALUE(IQSOD_FILE_SIQ_SPLIT)
  SOAPY_RSA_TYPE(IQSOUTDTYPE)
  SOAPY_RSA_VALUE(IQSODT_SINGLE)
  SOAPY_RSA_VALUE(IQSODT_INT32)
  SOAPY_RSA_VALUE(IQSODT_INT16)

  SOAPY_RSA_VALUE(IQSTRM_STATUS_OVERRANGE)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_XFER_DISCONTINUITY)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_IBUFF75PCT)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_IBUFFOVFLOW)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_OBUFF75PCT)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_OBUFFOVFLOW)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_NONSTICKY_SHIFT)
  SOAPY_RSA_VALUE(IQSTRM_STATUS_STICKY_SHIFT)

  SOAPY_RSA_TYPE(IQSTRMIQINFO)
  SOAPY_RSA_FIELD(IQSTRMIQINFO, timestamp)
  SOAPY_RSA_FIELD(IQSTRMIQINFO, triggerCount)
  SOAPY_RSA_FIELD(IQSTRMIQINFO, triggerIndices)
  SOAPY_RSA_FIELD(IQSTRMIQINFO, scaleFactor)
  SOAPY_RSA_FIELD(IQSTRMIQINFO, acqStatus)

  SOAPY_RSA_TYPE(GNSS_SATSYS)
  SOAPY_RSA_VALUE(GNSS_NOSYS)
  SOAPY_RSA_VALUE(GNSS_GPS_GLONASS)
  SOAPY_RSA_VALUE(GNSS_GPS_BEIDOU)
  SOAPY_RSA_VALUE(GNSS_GPS)
  SOAPY_RSA_VALUE(GNSS_GLONASS)
  SOAPY_RSA_VALUE(GNSS_BEIDOU)

  SOAPY_RSA_TYPE(POWER_INFO)
  SOAPY_RSA_FIELD(POWER_INFO, externalPowerPresent)
  SOAPY_RSA_FIELD(POWER_INFO, batteryPresent)
  SOAPY_RSA_FIELD(POWER_INFO, batteryChargeLevel)
  SOAPY_RSA_FIELD(POWER_INFO, batteryCharging)
  SOAPY_RSA_FIELD(POWER_INFO, batteryOverTemperature)
  SOAPY_RSA_FIELD(POWER_INFO, batteryHardwareError)
  return out;
}

} // namespace
// NOLINTEND(cppcoreguidelines-macro-usage,bugprone-macro-parentheses,cppcoreguidelines-pro-type-vararg)
