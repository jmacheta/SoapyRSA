#include "soapy_rsa_private/library.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <SoapySDR/Logger.h>
#include <SoapySDR/Logger.hpp>

#include <format>
#include <system_error>
#else
#include <dlfcn.h>
#include <stdlib.h> // NOLINT(modernize-deprecated-headers,hicpp-deprecated-headers): POSIX declares setenv here, not in <cstdlib>
#endif

namespace soapy_rsa {

#ifdef _WIN32

std::expected<LibraryHandle, std::string> open_library(std::string const &path) {
  int const length = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
  if(length <= 0) {
    return std::unexpected("not a valid path: " + path);
  }
  std::wstring wide(static_cast<size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wide.data(), length);
  // LOAD_WITH_ALTERED_SEARCH_PATH looks up the dependencies next to the DLL; it needs a path, a bare name uses the standard search
  bool const has_folder = path.find_first_of("/\\") != std::string::npos;
  LibraryHandle handle = reinterpret_cast<LibraryHandle>(LoadLibraryExW(wide.c_str(), nullptr, has_folder ? LOAD_WITH_ALTERED_SEARCH_PATH : 0));
  if(handle == nullptr) {
    return std::unexpected(path + ": " + std::system_category().message(static_cast<int>(GetLastError())));
  }
  return handle;
}

void *find_symbol(LibraryHandle handle, char const *name) {
  return reinterpret_cast<void *>(GetProcAddress(reinterpret_cast<HMODULE>(handle), name));
}

std::vector<std::string> default_library_paths() { return {"RSA_API.dll", "C:/Tektronix/RSA_API/lib/x64/RSA_API.dll"}; }

std::expected<void, std::string> check_api_version(std::string_view version) {
  SoapySDR::log(SOAPY_SDR_INFO, std::format("RSA API {} (the Windows API versions are not verified: no check of the IQ stream rate)", version));
  return {};
}

#else

std::expected<LibraryHandle, std::string> open_library(std::string const &path) {
  // The vendor library closes its USB handle with transfers still in flight and libusb then prints "Device handle closed while transfer was
  // still being processed" for each one at every disconnect. libusb reads LIBUSB_DEBUG when the library initialises it, so it is set before
  // anything is loaded. It is process-wide: every libusb user of the host (other SDR sources) loses its log output too. A value the user set
  // stays.
  // Not thread safe against a getenv on another thread of the host. A known, accepted risk: it runs once, on the first api() call.
  setenv("LIBUSB_DEBUG", "0", 0); // NOLINT(concurrency-mt-unsafe)
  // libRSA_API.so exports about 900 boost symbols that clash with host applications (libuhd, ...): RTLD_DEEPBIND keeps its own. It leaves the
  // cyusb symbols undefined, so libcyusb_shared.so (next to it) goes in first, global, and needs libusb.
  std::string const cyusb = path.substr(0, path.rfind('/') + 1) + "libcyusb_shared.so";
  dlopen("libstdc++.so.6", RTLD_NOW | RTLD_GLOBAL); // cyusb needs its typeinfo; a host that loads modules RTLD_LOCAL (python) has none global
  dlopen("libusb-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
  // NOLINTBEGIN(concurrency-mt-unsafe): dlerror keeps its message per thread in glibc and musl, so it is thread safe there
  if(dlopen(cyusb.c_str(), RTLD_NOW | RTLD_GLOBAL) == nullptr) {
    return std::unexpected(dlerror());
  }
  LibraryHandle handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND);
  if(handle == nullptr) {
    return std::unexpected(dlerror());
  }
  // NOLINTEND(concurrency-mt-unsafe)
  return handle;
}

void *find_symbol(LibraryHandle handle, char const *name) { return dlsym(handle, name); }

std::vector<std::string> default_library_paths() { return {"libRSA_API.so", "/usr/local/lib/libRSA_API.so"}; }

std::expected<void, std::string> check_api_version(std::string_view version) {
  // RSA API 2.0.0096 delivers every IQ block twice (2.03x the reported rate, XFER_DISCONTINUITY on each): refuse it
  if(!version.starts_with("1.")) {
    return std::unexpected("RSA API " + std::string(version) + " is not supported (2.0.0096 duplicates the IQ blocks), use 1.0.0014");
  }
  return {};
}

#endif

} // namespace soapy_rsa
