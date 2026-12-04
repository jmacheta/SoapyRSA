#include "soapy_rsa_private/rsa_api.hpp"

#include "soapy_rsa/rsa_device.hpp"
#include "soapy_rsa_private/library.hpp"

#include <array>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace soapy_rsa {

#ifndef SOAPY_RSA_FAKE
namespace {

// Resolves one function; the first one missing is named in `missing`
template <typename Function> bool resolve(LibraryHandle handle, char const *name, Function *&function, std::string &missing) {
  function = reinterpret_cast<Function *>(find_symbol(handle, name)); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): dlsym gives void *
  if(function == nullptr) {
    missing = name;
  }
  return function != nullptr;
}

} // namespace
#endif

std::vector<std::string> library_candidates(std::string_view from_args) {
  if(!from_args.empty()) {
    return {std::string(from_args)};
  }
  // NOLINTNEXTLINE(concurrency-mt-unsafe): the module never calls setenv on this variable
  if(char const *const from_env = std::getenv("SOAPY_RSA_API_LIBRARY"); from_env != nullptr && *from_env != '\0') {
    return {from_env};
  }
  return default_library_paths();
}

std::expected<void, std::string> check_api_version(std::string_view version) {
  if(version == "2.0.0096") {
    return std::unexpected("RSA API 2.0.0096 is not supported: it delivers every IQ block twice");
  }
  return {};
}

std::expected<std::string, std::string> version_of(Api const &api) {
  constexpr size_t version_length = 200; // the header gives no length; versions are about 10 characters
  std::array<char, version_length> version{};
  if(auto const status = api.DEVICE_GetAPIVersion(version.data()); status != RSA_API::noError) {
    return std::unexpected(std::string("DEVICE_GetAPIVersion: ") + api.DEVICE_GetErrorString(status));
  }
  return std::string(version.data());
}

std::expected<Api, std::string> load_api(std::string_view library_from_args) {
  Api result{};
#ifdef SOAPY_RSA_FAKE
  static_cast<void>(library_from_args);
#define X(name) result.name = &RSA_API::name; // NOLINT(cppcoreguidelines-macro-usage): X-macro over SOAPY_RSA_FUNCTIONS
  SOAPY_RSA_FUNCTIONS(X)
#undef X
#else
  std::string library{};
  std::expected<LibraryHandle, std::string> handle = std::unexpected(std::string{});
  std::string errors{};
  for(auto const &candidate : library_candidates(library_from_args)) {
    handle = open_library(candidate);
    if(handle.has_value()) {
      library = candidate;
      break;
    }
    errors += (errors.empty() ? "" : "; ") + handle.error();
  }
  if(!handle.has_value()) {
    return std::unexpected("cannot load the Tektronix RSA API (" + errors + "): install it from tek.com or set SOAPY_RSA_API_LIBRARY to its path");
  }
  std::string missing{};
#define X(name) resolve(*handle, #name, result.name, missing) && // NOLINT(cppcoreguidelines-macro-usage): X-macro over SOAPY_RSA_FUNCTIONS
  if(!(SOAPY_RSA_FUNCTIONS(X) true)) { // NOLINT(readability-simplify-boolean-expr): ends the && chain of the X-macro
    return std::unexpected(missing + " not found in " + library);
  }
#undef X
#endif
  auto const version = version_of(result);
  if(!version.has_value()) {
    return std::unexpected(version.error());
  }
  if(auto const accepted = check_api_version(*version); !accepted.has_value()) {
    return std::unexpected(accepted.error());
  }
  return result;
}

std::expected<Api const *, std::string> api(std::string_view library_from_args) {
  static std::expected<Api, std::string> const instance = load_api(library_from_args);
  if(!instance.has_value()) {
    return std::unexpected(instance.error());
  }
  return &*instance;
}

std::expected<std::vector<FoundDevice>, std::string> search() {
  auto const loaded = api();
  if(!loaded.has_value()) {
    return std::unexpected(loaded.error());
  }
  int count = 0;
  // DEVICE_Search takes C arrays (char[][N] for the strings)
  // NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays)
  int ids[RSA_API::DEVSRCH_MAX_NUM_DEVICES] = {};
  char serials[RSA_API::DEVSRCH_MAX_NUM_DEVICES][RSA_API::DEVSRCH_SERIAL_MAX_STRLEN] = {};
  char types[RSA_API::DEVSRCH_MAX_NUM_DEVICES][RSA_API::DEVSRCH_TYPE_MAX_STRLEN] = {};
  // NOLINTEND(cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays)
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
