#ifndef SOAPY_RSA_RSA_API_HPP
#define SOAPY_RSA_RSA_API_HPP

// The RSA API functions, resolved at run time.

#include <expected>
#include <string>
#include <string_view>
#include <vector>

#include "soapy_rsa/rsa_device.hpp"
#include "soapy_rsa_private/rsa_api_declarations.hpp"
#include "soapy_rsa_private/rsa_api_functions.hpp"

namespace soapy_rsa {

/**
 * The resolved RSA API functions, one pointer per entry of SOAPY_RSA_FUNCTIONS.
 */
struct Api {
#define X(name) decltype(&RSA_API::name) name = nullptr; // NOLINT(bugprone-macro-parentheses,cppcoreguidelines-macro-usage): a declarator
  SOAPY_RSA_FUNCTIONS(X)                                 // NOLINT(readability-identifier-naming): the vendor's names
#undef X
};

/**
 * Lists the vendor libraries to try, in order.
 *
 * @param from_args the device argument rsa_library, empty when not given
 *
 * @return from_args, else the environment variable SOAPY_RSA_API_LIBRARY, else default_library_paths()
 */
[[nodiscard]] std::vector<std::string> library_candidates(std::string_view from_args);

/**
 * Opens the first library of library_candidates() that loads, resolves the functions and checks the API version.
 *
 * @param library_from_args the device argument rsa_library, empty when not given
 *
 * @return the functions, or why the library is not usable
 */
[[nodiscard]] std::expected<Api, std::string> load_api(std::string_view library_from_args = {});

/**
 * Accepts or refuses the vendor API version: every version except 2.0.0096, which delivers every IQ block twice.
 *
 * @param version the DEVICE_GetAPIVersion string
 *
 * @return nothing, or why the version is refused
 */
[[nodiscard]] std::expected<void, std::string> check_api_version(std::string_view version);

/**
 * Reads the vendor API version.
 *
 * @param api the loaded functions
 *
 * @return the DEVICE_GetAPIVersion string, or why the call failed
 */
[[nodiscard]] std::expected<std::string, std::string> version_of(Api const &api);

/**
 * The process-wide functions, loaded by the first call. Its failure (library or symbol missing, version refused) is returned on every call.
 *
 * @param library_from_args the device argument rsa_library; only the first call of the process uses it
 *
 * @return the functions, or why the library is not usable
 */
[[nodiscard]] std::expected<Api const *, std::string> api(std::string_view library_from_args = {});

/**
 * Searches for analyzers (DEVICE_Search). Only while disconnected: Holder in rsa_device.cpp lists the held one from memory.
 *
 * @return the analyzers found, or why the search failed
 */
[[nodiscard]] std::expected<std::vector<FoundDevice>, std::string> search();

} // namespace soapy_rsa

#endif
