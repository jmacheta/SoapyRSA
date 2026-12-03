#ifndef SOAPY_RSA_LIBRARY_HPP
#define SOAPY_RSA_LIBRARY_HPP

#include <expected>
#include <string>
#include <string_view>

// The only platform-specific code of the module (src/library.cpp): opening the vendor library, resolving its symbols and the rule of the
// accepted API versions. Linux uses dlopen, Windows LoadLibraryExW.

namespace soapy_rsa {

using LibraryHandle = void *;

/// Opens the vendor library by path and prepares the process for it (Linux: preloads of libstdc++, libusb and libcyusb_shared.so, a quiet
/// libusb; Windows: the DLL directory is searched for its dependencies). The handle is never closed.
std::expected<LibraryHandle, std::string> open_library(std::string const &path);

/// The address of an exported function, or nullptr.
void *find_symbol(LibraryHandle handle, char const *name);

/// Accepts or refuses the DEVICE_GetAPIVersion string. Linux: 1.x only (2.0.0096 duplicates every IQ block). Windows: anything, with a log
/// line (the Windows API versions are not verified).
std::expected<void, std::string> check_api_version(std::string_view version);

} // namespace soapy_rsa

#endif
