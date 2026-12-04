add_executable(soapy_rsa_ut)
target_sources(soapy_rsa_ut PRIVATE ut_rsa_device.cpp ${module_sources})
target_compile_definitions(soapy_rsa_ut PRIVATE SOAPY_RSA_FAKE)
target_link_libraries(soapy_rsa_ut PRIVATE soapy_rsa_headers fake_rsa ${CMAKE_DL_LIBS} GTest::gtest_main)

include(GoogleTest)
gtest_discover_tests(soapy_rsa_ut)
