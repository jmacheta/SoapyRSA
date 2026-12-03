include(${PROJECT_SOURCE_DIR}/cmake/versioning.cmake)
get_version_string(SOAPY_RSA_VERSION_STRING VERSION ${PROJECT_VERSION})

# The module code, shared by the module and the unit tests (which build it against the fake RSA API instead of the vendor header)
set(SOAPY_RSA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/rsa_api.cpp ${CMAKE_CURRENT_SOURCE_DIR}/rsa_device.cpp ${CMAKE_CURRENT_SOURCE_DIR}/library.cpp
    CACHE INTERNAL "sources of the module"
)

if (NOT SOAPY_RSA_MODULE)
  return()
endif ()

# The module: no link to libRSA_API (see doc/development/architecture.md), only to SoapySDR
soapy_sdr_module_util(
  TARGET
  rsaSupport
  SOURCES
  module.cpp
  ${SOAPY_RSA_SOURCES}
  VERSION
  ${PROJECT_VERSION}
)
add_library(soapy_rsa::module ALIAS rsaSupport)

target_include_directories(rsaSupport PUBLIC include PRIVATE include_private)
target_link_libraries(rsaSupport PRIVATE RSA_API::headers ${CMAKE_DL_LIBS})
target_compile_definitions(rsaSupport PRIVATE SOAPY_RSA_LIBRARY="${RSA_API_LIBRARY}" SOAPY_RSA_VERSION="${SOAPY_RSA_VERSION_STRING}")
