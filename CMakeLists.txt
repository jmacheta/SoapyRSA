cmake_minimum_required(VERSION 3.25)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" PROJECT_VERSION)
project(SoapyRSA VERSION ${PROJECT_VERSION} LANGUAGES CXX)

option(SOAPY_RSA_MODULE "Build the module (needs the vendor header; CI builds the tests only)" ON)
option(SOAPY_RSA_TESTS "Configure unit tests" ${PROJECT_IS_TOP_LEVEL})
option(SOAPY_RSA_INSTALL "Configure install target" ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

include(CTest)
include(cmake/requirements.cmake)
include(cmake/static_analysis.cmake)

# The module code, shared by the module and the unit tests (which build it against the fake RSA API instead of the vendor header)
set(SOAPY_RSA_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/rsa_api.cpp ${CMAKE_CURRENT_SOURCE_DIR}/src/rsa_device.cpp
                      ${CMAKE_CURRENT_SOURCE_DIR}/src/library.cpp
)

add_subdirectory(src)

if (SOAPY_RSA_TESTS)
  add_subdirectory(tests)
endif ()

if (SOAPY_RSA_INSTALL)
  include(cmake/install.cmake)
endif ()
