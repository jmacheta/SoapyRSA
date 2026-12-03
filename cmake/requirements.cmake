include(${CMAKE_CURRENT_LIST_DIR}/CPM.cmake)

# SoapySDR: found, not fetched (the module must match the SoapySDR it is loaded by)
find_package(SoapySDR CONFIG REQUIRED)

# The vendor header (and the default path of the library): the tests use their own fake, so only the module needs it
if (SOAPY_RSA_MODULE)
  find_package(RSA_API REQUIRED)
endif ()

if (SOAPY_RSA_TESTS)
  CPMAddPackage("gh:google/googletest@1.17.0")
endif ()
