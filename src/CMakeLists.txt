include(${PROJECT_SOURCE_DIR}/cmake/versioning.cmake)
get_version_string(SOAPY_RSA_VERSION_STRING VERSION ${PROJECT_VERSION})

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
  ${SOAPY_RSA_VERSION_STRING}
)
add_library(soapy_rsa::module ALIAS rsaSupport)

target_include_directories(rsaSupport PUBLIC include PRIVATE include_private)
target_link_libraries(rsaSupport PRIVATE RSA_API::headers ${CMAKE_DL_LIBS})
target_compile_definitions(rsaSupport PRIVATE SOAPY_RSA_LIBRARY="${RSA_API_LIBRARY}")
