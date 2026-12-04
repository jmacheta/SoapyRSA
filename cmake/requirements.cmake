include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

# SoapySDR is found: the module must match the SoapySDR that loads it
find_package(SoapySDR CONFIG REQUIRED)

if (SOAPY_RSA_TESTS)
  # the dynamic CRT on MSVC: the tests pass std types across the SoapySDR DLL
  CPMAddPackage(NAME googletest GITHUB_REPOSITORY google/googletest VERSION 1.17.0 OPTIONS "gtest_force_shared_crt ON" "INSTALL_GTEST OFF")
endif ()
