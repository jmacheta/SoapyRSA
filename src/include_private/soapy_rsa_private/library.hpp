#ifndef SOAPY_RSA_LIBRARY_HPP
#define SOAPY_RSA_LIBRARY_HPP

#include <expected>
#include <string>
#include <string_view>
#include <vector>

// The platform-specific code (src/library.cpp): opening the vendor library, resolving symbols, accepting API versions.

namespace soapy_rsa {

using LibraryHandle = void *;

/**
 * Opens the vendor library. Linux preloads libstdc++, libusb and libcyusb_shared.so and silences libusb; Windows loads the dependencies
 * from the DLL's folder.
 *
 * @param path the vendor library file
 *
 * @return the handle, never closed; or the loader's error message
 */
[[nodiscard]] std::expected<LibraryHandle, std::string> open_library(std::string const &path);

/**
 * Lists where the vendor library is looked for by default.
 *
 * @return the bare file name (the system's library search), then the vendor's install folder
 */
[[nodiscard]] std::vector<std::string> default_library_paths();

/**
 * Looks up an exported function.
 *
 * @param handle a handle from open_library
 * @param name the symbol name
 *
 * @return the address, or nullptr when the library does not export it
 */
[[nodiscard]] void *find_symbol(LibraryHandle handle, char const *name);

/**
 * Accepts or refuses the vendor API version. Linux: 1.x only (2.0.0096 duplicates every IQ block); Windows: any, logged.
 *
 * @param version the DEVICE_GetAPIVersion string
 *
 * @return nothing, or why the version is refused
 */
[[nodiscard]] std::expected<void, std::string> check_api_version(std::string_view version);

} // namespace soapy_rsa

#endif
