cmake_minimum_required(VERSION 3.25)

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION.txt" PROJECT_VERSION)
project(SoapyRSA VERSION ${PROJECT_VERSION} LANGUAGES CXX)

option(SOAPY_RSA_TESTS "Configure unit tests" ${PROJECT_IS_TOP_LEVEL})
option(SOAPY_RSA_INSTALL "Configure install target" ON)

include(CTest)
include(cmake/requirements.cmake)
include(cmake/static_analysis.cmake)

add_subdirectory(src)

if (SOAPY_RSA_TESTS)
  add_subdirectory(tests)
endif ()

if (SOAPY_RSA_INSTALL)
  include(cmake/install.cmake)
endif ()
