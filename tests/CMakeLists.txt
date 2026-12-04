# The module's code and headers, taken from its target: the tests compile them against the fake RSA API
get_target_property(module_dir soapy_rsa SOURCE_DIR)
get_target_property(module_sources soapy_rsa SOURCES)
get_target_property(module_header_dirs soapy_rsa HEADER_DIRS)
get_target_property(module_headers soapy_rsa HEADER_SET)
list(FILTER module_sources INCLUDE REGEX "^[a-z_]+\\.cpp$")
list(REMOVE_ITEM module_sources module.cpp)
list(TRANSFORM module_sources PREPEND ${module_dir}/)

add_library(soapy_rsa_headers INTERFACE)
target_sources(soapy_rsa_headers INTERFACE FILE_SET HEADERS BASE_DIRS ${module_header_dirs} FILES ${module_headers})
target_compile_features(soapy_rsa_headers INTERFACE cxx_std_23)
target_link_libraries(soapy_rsa_headers INTERFACE SoapySDR)

add_subdirectory(fake_rsa)
add_subdirectory(unit_tests)
add_subdirectory(rsa_api_check)
