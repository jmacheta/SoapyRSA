# Test-only fake of the RSA API functions SoapyRSA uses (a stand-in for the vendor library and RSA_API.h)
add_library(fake_rsa STATIC fake_rsa.cpp)
target_include_directories(fake_rsa PUBLIC include)
