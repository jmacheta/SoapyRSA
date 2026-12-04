# rsa_api_declarations.hpp against the vendor's RSA_API.h, where the SDK is installed. RSA_API_VENDOR_INCLUDE_DIR points at it.
find_path(RSA_API_VENDOR_INCLUDE_DIR RSA_API.h PATHS /usr/local/include C:/Tektronix/RSA_API PATH_SUFFIXES include .
          DOC "Folder of the vendor's RSA_API.h"
)
if (NOT RSA_API_VENDOR_INCLUDE_DIR)
  message(STATUS "rsa_api_check: skipped, the vendor's RSA_API.h was not found")
  return()
endif ()
message(STATUS "rsa_api_check: against ${RSA_API_VENDOR_INCLUDE_DIR}/RSA_API.h")

add_executable(rsa_api_check)
# vendor_dump.cpp includes the vendor header, ut_rsa_api_check.cpp rsa_api_declarations.hpp; both expand rsa_api_dump.hpp
target_sources(
  rsa_api_check
  PRIVATE ut_rsa_api_check.cpp vendor_dump.cpp
  PRIVATE FILE_SET
          HEADERS
          FILES
          rsa_api_dump.hpp
          FILE_SET
          vendor
          TYPE
          HEADERS
          BASE_DIRS
          ${RSA_API_VENDOR_INCLUDE_DIR}
          FILES
          ${RSA_API_VENDOR_INCLUDE_DIR}/RSA_API.h
)
target_link_libraries(rsa_api_check PRIVATE soapy_rsa_headers GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(rsa_api_check)
