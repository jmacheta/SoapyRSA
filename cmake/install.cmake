include(GNUInstallDirs)

# The module goes where SOAPY_SDR_MODULE_UTIL installs it: <prefix>/lib<LIB_SUFFIX>/SoapySDR/modules<ABI> (the TARGETS install is in the macro). Only
# the documentation and the licence are added here. There is no exported config package: nothing links the module.
install(DIRECTORY ${PROJECT_SOURCE_DIR}/doc/ DESTINATION ${CMAKE_INSTALL_DOCDIR} FILES_MATCHING PATTERN "*.md")
install(FILES ${PROJECT_SOURCE_DIR}/README.md ${PROJECT_SOURCE_DIR}/LICENSE.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})
