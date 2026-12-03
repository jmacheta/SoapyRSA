add_executable(soapy_rsa_ut)

# The module code against the fake RSA API: no hardware, no SDK
target_sources(soapy_rsa_ut PRIVATE ${SOAPY_RSA_SOURCES} ut_rsa_device.cpp)
target_include_directories(soapy_rsa_ut PRIVATE ${PROJECT_SOURCE_DIR}/src/include ${PROJECT_SOURCE_DIR}/src/include_private)
target_compile_definitions(soapy_rsa_ut PRIVATE SOAPY_RSA_FAKE SOAPY_RSA_LIBRARY="")
target_link_libraries(soapy_rsa_ut PRIVATE fake_rsa SoapySDR ${CMAKE_DL_LIBS} GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(soapy_rsa_ut)
