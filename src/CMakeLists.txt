include(${PROJECT_SOURCE_DIR}/cmake/versioning.cmake)
get_version_string(SOAPY_RSA_VERSION_STRING VERSION ${PROJECT_VERSION})

# The vendor library is opened at run time (doc/development/architecture.md)
soapy_sdr_module_util(
  TARGET
  soapy_rsa
  SOURCES
  module.cpp
  rsa_api.cpp
  rsa_device.cpp
  library.cpp
  VERSION
  ${SOAPY_RSA_VERSION_STRING}
)
target_sources(
  soapy_rsa
  PRIVATE FILE_SET
          HEADERS
          BASE_DIRS
          include
          include_private
          FILES
          include/soapy_rsa/rsa_device.hpp
          include_private/soapy_rsa_private/library.hpp
          include_private/soapy_rsa_private/rsa_api.hpp
          include_private/soapy_rsa_private/rsa_api_declarations.hpp
          include_private/soapy_rsa_private/rsa_api_functions.hpp
)
target_compile_features(soapy_rsa PRIVATE cxx_std_23)
target_link_libraries(soapy_rsa PRIVATE ${CMAKE_DL_LIBS})
