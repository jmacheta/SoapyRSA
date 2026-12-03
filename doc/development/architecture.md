# Architecture and design constraints

This document describes the repository layout, the language and platform constraints, and the design assumptions that
must be preserved. It is for developers; how the module behaves for a user is in the [user guide](../user_guide.md).

## Language and platform

- Language: C++23. Platforms: Linux (GCC, Clang) and Windows (MSVC, MinGW-w64). The code uses `std::expected`,
  `std::format` and `std::jthread`.
- The module is a SoapySDR plugin: a shared library that SoapySDR loads from its module directory. It registers the driver
  `rsa` (`src/module.cpp`) with `find_devices` and a factory.
- The Tektronix library is **not linked**. The module opens it at run time and resolves the functions it uses, listed once
  in the `SOAPY_RSA_FUNCTIONS` X-macro of `src/include_private/soapy_rsa_private/rsa_api.hpp`. To use another function, add
  it there and to the fake. Reasons and the path rules: [user guide](../user_guide.md#the-tektronix-library).

## Repository layout

- `src/include/soapy_rsa/rsa_device.hpp` - the only "public" header. The module has no API for applications: they reach
  it through `SoapySDR::Device::make`. The header holds the `RsaDevice` class, the tuning constants and `find_devices`;
  it is shared by the module, the unit tests and the loader code, and is **not installed**. It does not include the
  vendor header, so it can be read without the SDK.
- `src/include_private/soapy_rsa_private` - `rsa_api.hpp` (the function table, the vendor header) and `library.hpp`
  (the platform loader).
- `src/module.cpp` - registration. `src/rsa_device.cpp` - the device, the connection holder, the AGC, the sensors.
  `src/rsa_api.cpp` - loading and the search. `src/library.cpp` - the platform code.
- `tests/unit_tests` - Google Test tests of the device against the fake. `tests/fake_rsa` - a stand-in for the vendor
  library and `RSA_API.h` (its own header with the declarations used here), feeding a synthetic signal.
- `cmake` - `FindRSA_API.cmake`, `requirements.cmake` (CPM packages), `versioning.cmake`, `install.cmake`, the MinGW
  toolchain file, `CPM.cmake` (vendored, never edited).
- `doc` - this documentation. `VERSION.txt` - the version, read by CMake.

## The platform split

Everything platform specific is in `src/library.cpp` (`open_library`, `find_symbol`, `check_api_version`), one file with an
`#ifdef _WIN32` split into two implementations. Linux: `dlopen` with the preloads of `libstdc++`, `libusb` and
`libcyusb_shared.so`, `RTLD_DEEPBIND`, `LIBUSB_DEBUG=0`; version rule `1.x` only. Windows: `LoadLibraryExW` with
`LOAD_WITH_ALTERED_SEARCH_PATH`, `GetProcAddress`; any version accepted, logged. The rest of the module is portable; do not
add `#ifdef _WIN32` outside that file.

## Design assumptions to preserve

- **Entry points that hosts do not guard do not throw.** SoapySDR's own `make`, `setupStream` and `activateStream` run
  inside a `try` of the Soapy C API and report the exception, so the constructor and those calls may throw
  `std::runtime_error` or `std::invalid_argument`. Hosts (SDR++ among them) do not catch around the getters and setters,
  `readStream`, `readSensor` and `getHardwareTime`: these never throw. A bad value is logged and ignored, `setFrequency`
  clamps, a failed sensor read gives `error: ...`. New entry points follow this rule.
- **One device per process, and the connection outlives the device.** `Holder` in `rsa_device.cpp` owns the connection
  (lazy connect, 30 s keep-alive, a background thread that disconnects). It is built after `api()` so that it is destroyed
  before the function table.
- **The API wants the device stopped for every setting change.** `apply_if_streaming` restarts a running stream; the
  samples in between are lost. All API calls are under `mutex_`.
- **Never call `ALIGN_RunAlignment`.** See [rsa507a.md](../rsa507a.md).
- **The vendor library is loaded once.** `api()` keeps the result (or the error) in a function-local static; the first
  call decides the library path.
- Respect the SoapySDR conventions of the host side: bool settings are `ArgInfo::BOOL` (the patched SDR++ makes them
  checkboxes), a gain element `X` with a bool setting `x_auto` is greyed out while it is checked.

## Related

- Building and testing: [building_and_testing.md](building_and_testing.md)
- Coding style: [coding_style.md](coding_style.md)
