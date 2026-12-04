#include "soapy_rsa/rsa_device.hpp"

#include <SoapySDR/Registry.hpp>
#include <SoapySDR/Types.hpp>
#include <SoapySDR/Version.h>

namespace {

SoapySDR::Device *make_rsa(SoapySDR::Kwargs const &args) { return new soapy_rsa::RsaDevice(args); }

// Registration at load time is how SoapySDR finds a module; its constructor only stores the functions
SoapySDR::Registry const register_rsa("rsa", &soapy_rsa::find_devices, &make_rsa, SOAPY_SDR_ABI_VERSION); // NOLINT(cert-err58-cpp)

} // namespace
