#include <SoapySDR/Registry.hpp>

#include "soapy_rsa/rsa_device.hpp"

static SoapySDR::Device *make_rsa(SoapySDR::Kwargs const &args) { return new soapy_rsa::RsaDevice(args); }

static SoapySDR::Registry register_rsa("rsa", &soapy_rsa::find_devices, &make_rsa, SOAPY_SDR_ABI_VERSION);
