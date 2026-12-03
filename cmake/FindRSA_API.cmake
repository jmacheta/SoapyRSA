# FindRSA_API
# Finds the Tektronix RSA API (the vendor's header and shared library). The library is never linked: SoapyRSA opens it at run time, so
# the path found here is only compiled in as the default (overridden at run time by SOAPY_RSA_API_LIBRARY or the device argument rsa_library).
#
# Where it looks, in this order:
#   1. the cache variables RSA_API_INCLUDE_DIR and RSA_API_LIBRARY, when set by the user (they are never overwritten)
#   2. RSA_API_ROOT (cache variable, or the environment variable of the same name): the SDK folder, or a prefix with include/ and lib/
#   3. the default install locations of the OS (Linux: /usr/local, /opt, /usr; Windows: C:/Tektronix/RSA_API)
#
# Result variables:
#   RSA_API_FOUND        true when both were found
#   RSA_API_INCLUDE_DIR  the directory with RSA_API.h
#   RSA_API_LIBRARY      the full path of libRSA_API.so / RSA_API.dll
# and the interface target RSA_API::headers (the include directory).
#
# The Linux SDK (RSA_API-1.0.0014, 2.0.0096) keeps RSA_API.h, libRSA_API.so and libcyusb_shared.so in one folder; its readme names no install
# location, so /usr/local/include and /usr/local/lib (or a subfolder rsa_api*) are the convention here.

set(RSA_API_ROOT "" CACHE PATH "Root of the Tektronix RSA API (SDK folder, or a prefix with include/ and lib/)")

set(_rsa_roots ${RSA_API_ROOT})
if (DEFINED ENV{RSA_API_ROOT})
  list(APPEND _rsa_roots "$ENV{RSA_API_ROOT}")
endif ()

if (WIN32)
  set(_rsa_library_name RSA_API.dll)
  set(_rsa_default_roots "C:/Tektronix/RSA_API" "C:/Program Files/Tektronix/RSA_API" "C:/Program Files (x86)/Tektronix/RSA_API")
  set(_rsa_lib_suffixes lib/x64 lib/x86 lib)
else ()
  set(_rsa_library_name libRSA_API.so)
  file(
    GLOB
    _rsa_globbed
    /usr/local/lib/rsa_api*
    /usr/local/include/rsa_api*
    /opt/Tektronix/RSA_API*
    /opt/tektronix/rsa_api*
    /opt/rsa_api*
  )
  set(_rsa_default_roots /usr/local /opt/Tektronix/RSA_API /opt/tektronix /opt/rsa_api /usr ${_rsa_globbed})
  set(_rsa_lib_suffixes lib lib64 lib/x86_64-linux-gnu .)
endif ()

# a variable of the user is kept: find_path and find_file do nothing when it is set
find_path(RSA_API_INCLUDE_DIR RSA_API.h HINTS ${_rsa_roots} PATHS ${_rsa_default_roots} PATH_SUFFIXES include .
          DOC "Directory with the vendor's RSA_API.h"
)
# find_file, not find_library: the library is opened with dlopen/LoadLibrary, so it is a file name, not a linker input
find_file(RSA_API_LIBRARY ${_rsa_library_name} HINTS ${_rsa_roots} PATHS ${_rsa_default_roots} PATH_SUFFIXES ${_rsa_lib_suffixes}
          DOC "${_rsa_library_name}, opened at run time"
)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(RSA_API REQUIRED_VARS RSA_API_INCLUDE_DIR RSA_API_LIBRARY)

if (RSA_API_FOUND AND NOT TARGET RSA_API::headers)
  add_library(RSA_API::headers INTERFACE IMPORTED)
  set_target_properties(RSA_API::headers PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${RSA_API_INCLUDE_DIR}")
endif ()

mark_as_advanced(RSA_API_INCLUDE_DIR RSA_API_LIBRARY)
unset(_rsa_roots)
unset(_rsa_library_name)
unset(_rsa_default_roots)
unset(_rsa_lib_suffixes)
unset(_rsa_globbed)
