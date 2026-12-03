#include "rsa_api.hpp"

#include <string_view>

#ifndef SOAPY_RSA_FAKE
#include <dlfcn.h>
#include <cstdlib>
#endif

namespace soapy_rsa {
std::expected<Api, std::string> load_api() {
  Api result{};
#ifdef SOAPY_RSA_FAKE
#define X(name) result.name = &RSA_API::name;
  SOAPY_RSA_FUNCTIONS(X)
#undef X
#else
  // libRSA_API.so exports about 900 boost symbols that clash with host applications (libuhd, ...): RTLD_DEEPBIND keeps its own. It leaves the
  // cyusb symbols undefined, so libcyusb_shared.so (next to it) goes in first, global, and needs libusb.
  // The vendor library closes its USB handle with transfers still in flight and libusb then prints "Device handle closed while transfer was
  // still being processed" for each one at every disconnect. libusb reads LIBUSB_DEBUG when the library initialises it, so it is set before
  // anything is loaded. It is process-wide: every libusb user of the host (other SDR sources) loses its log output too. A value the user set
  // stays.
  setenv("LIBUSB_DEBUG", "0", 0);
  std::string const library = SOAPY_RSA_LIBRARY;
  std::string const cyusb = library.substr(0, library.rfind('/') + 1) + "libcyusb_shared.so";
  dlopen("libstdc++.so.6", RTLD_NOW | RTLD_GLOBAL); // cyusb needs its typeinfo; a host that loads modules RTLD_LOCAL (python) has none global
  dlopen("libusb-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
  if(dlopen(cyusb.c_str(), RTLD_NOW | RTLD_GLOBAL) == nullptr) {
    return std::unexpected(dlerror());
  }
  void *handle = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND);
  if(handle == nullptr) {
    return std::unexpected(dlerror());
  }
#define X(name) \
  if((result.name = reinterpret_cast<decltype(result.name)>(dlsym(handle, #name))) == nullptr) { \
    return std::unexpected(#name " not found in " + library); \
  }
  SOAPY_RSA_FUNCTIONS(X)
#undef X
#endif
  // RSA API 2.0.0096 delivers every IQ block twice (2.03x the reported rate, XFER_DISCONTINUITY on each): refuse it
  char version[200] = {};
  if(auto const status = result.DEVICE_GetAPIVersion(version); status != RSA_API::noError) {
    return std::unexpected(std::string("DEVICE_GetAPIVersion: ") + result.DEVICE_GetErrorString(status));
  }
  if(!std::string_view(version).starts_with("1.")) {
    return std::unexpected(std::string("RSA API ") + version + " is not supported (2.0.0096 duplicates the IQ blocks), use 1.0.0014");
  }
  return result;
}

std::expected<Api const *, std::string> api() {
  static std::expected<Api, std::string> const instance = load_api();
  if(!instance) {
    return std::unexpected(instance.error());
  }
  return &*instance;
}

std::expected<std::vector<FoundDevice>, std::string> search() {
  auto const loaded = api();
  if(!loaded) {
    return std::unexpected(loaded.error());
  }
  int count = 0;
  int ids[RSA_API::DEVSRCH_MAX_NUM_DEVICES] = {};
  char serials[RSA_API::DEVSRCH_MAX_NUM_DEVICES][RSA_API::DEVSRCH_SERIAL_MAX_STRLEN] = {};
  char types[RSA_API::DEVSRCH_MAX_NUM_DEVICES][RSA_API::DEVSRCH_TYPE_MAX_STRLEN] = {};
  if(auto const status = (*loaded)->DEVICE_Search(&count, ids, serials, types); status != RSA_API::noError) {
    return std::unexpected(std::string("DEVICE_Search: ") + (*loaded)->DEVICE_GetErrorString(status));
  }
  std::vector<FoundDevice> result{};
  for(int i = 0; i < count && i < RSA_API::DEVSRCH_MAX_NUM_DEVICES; ++i) {
    result.push_back({ids[i], serials[i], types[i]});
  }
  return result;
}

} // namespace soapy_rsa
