#include "soapy_rsa_private/rsa_api.hpp"

#include <cstdlib>

#include "soapy_rsa_private/library.hpp"

namespace soapy_rsa {

#ifndef SOAPY_RSA_FAKE
namespace {

// Resolves one function; the first one missing is named in `missing`
template <typename Function> bool resolve(LibraryHandle handle, char const *name, Function *&function, std::string &missing) {
  function = reinterpret_cast<Function *>(find_symbol(handle, name));
  if(function == nullptr) {
    missing = name;
  }
  return function != nullptr;
}

} // namespace
#endif

std::string library_path(std::string_view from_args) {
  if(!from_args.empty()) {
    return std::string(from_args);
  }
  if(char const *const from_env = std::getenv("SOAPY_RSA_API_LIBRARY"); from_env != nullptr && *from_env != '\0') {
    return from_env;
  }
  return SOAPY_RSA_LIBRARY; // found at configure time (cmake/FindRSA_API.cmake)
}

std::expected<Api, std::string> load_api(std::string_view library_from_args) {
  Api result{};
#ifdef SOAPY_RSA_FAKE
  static_cast<void>(library_from_args);
#define X(name) result.name = &RSA_API::name;
  SOAPY_RSA_FUNCTIONS(X)
#undef X
#else
  std::string const library = library_path(library_from_args);
  auto const handle = open_library(library);
  if(!handle) {
    return std::unexpected(handle.error());
  }
  std::string missing{};
#define X(name) resolve(*handle, #name, result.name, missing) &&
  if(!(SOAPY_RSA_FUNCTIONS(X) true)) { // NOLINT(readability-simplify-boolean-expr): ends the && chain of the X-macro
    return std::unexpected(missing + " not found in " + library);
  }
#undef X
#endif
  char version[200] = {};
  if(auto const status = result.DEVICE_GetAPIVersion(version); status != RSA_API::noError) {
    return std::unexpected(std::string("DEVICE_GetAPIVersion: ") + result.DEVICE_GetErrorString(status));
  }
  if(auto const accepted = check_api_version(version); !accepted) {
    return std::unexpected(accepted.error());
  }
  return result;
}

std::expected<Api const *, std::string> api(std::string_view library_from_args) {
  static std::expected<Api, std::string> const instance = load_api(library_from_args);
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
