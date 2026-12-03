cmake_minimum_required(VERSION 3.20)
project(SoapyRSA VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The Tektronix SDK is not redistributable and not part of this repository: header and libraries are used from where it is installed.
set(RSA_API_INCLUDE_DIR /usr/local/include CACHE PATH "directory with the vendor's RSA_API.h (API 1.0.0014)")
set(RSA_API_LIBRARY /usr/local/lib/libRSA_API.so CACHE FILEPATH "libRSA_API.so, opened at run time (libcyusb_shared.so must lie next to it)")

find_package(SoapySDR CONFIG REQUIRED)

# The module: no link to libRSA_API (see README.md), only to SoapySDR
SOAPY_SDR_MODULE_UTIL(TARGET rsaSupport SOURCES src/module.cpp src/rsa_device.cpp src/rsa_api.cpp)
target_include_directories(rsaSupport PRIVATE ${RSA_API_INCLUDE_DIR})
target_compile_definitions(rsaSupport PRIVATE SOAPY_RSA_LIBRARY="${RSA_API_LIBRARY}")
target_compile_options(rsaSupport PRIVATE -Wall -Wextra)

# Unit tests against a fake of the RSA API: no hardware, no SDK
option(SOAPY_RSA_TESTS "build the unit tests" ON)
if(SOAPY_RSA_TESTS)
  enable_testing()
  add_subdirectory(test/fake_rsa)
  add_executable(rsa_test test/rsa_test.cpp src/rsa_device.cpp src/rsa_api.cpp)
  target_include_directories(rsa_test PRIVATE src)
  target_compile_definitions(rsa_test PRIVATE SOAPY_RSA_FAKE)
  target_compile_options(rsa_test PRIVATE -Wall -Wextra)
  target_link_libraries(rsa_test PRIVATE fake_rsa SoapySDR)
  add_test(NAME rsa_test COMMAND rsa_test)
endif()
