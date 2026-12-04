# The RSA API functions the module calls, faked for the unit tests
add_library(fake_rsa STATIC)
target_sources(fake_rsa PRIVATE fake_rsa.cpp PUBLIC FILE_SET HEADERS BASE_DIRS include FILES include/fake_rsa.hpp)
target_link_libraries(fake_rsa PUBLIC soapy_rsa_headers)
