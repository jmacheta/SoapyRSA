# Building and testing

This document describes how to build, test and install the module, how the Tektronix library is found, and how the
Windows build is checked. The rules in short form are in [AGENTS.md](../../AGENTS.md).

## Prerequisites

- CMake 3.25 or newer, Ninja, a C++23 compiler (GCC 13 or newer, Clang 17 or newer, MSVC 2022).
- SoapySDR 0.8 development files (`libsoapysdr-dev`), found with `find_package(SoapySDR CONFIG)`. On Windows use vcpkg
  `soapysdr`.
- The Tektronix RSA API **header** (`RSA_API.h`) for the module. It is not redistributable and is not in the repository.
  The unit tests need no SDK: they use their own fake.
- Network access at configure time for the first fetch of googletest by CPM. The sources are cached in `.cpm-cache`.

## Presets

Build and test through `CMakePresets.json`. The everyday flow on Linux with the SDK installed:

    cmake --preset native-linux
    cmake --build --preset native-linux-debug
    ctest --preset native-linux

or in one step: `cmake --workflow --preset native-linux`. Presets:

- `native-linux` - the module and the unit tests.
- `native-linux-tests` - the unit tests only (`SOAPY_RSA_MODULE=OFF`), no SDK needed; this is what CI runs.
- `native-linux-asan` - the unit tests under AddressSanitizer and UndefinedBehaviorSanitizer.
- `x86_64-w64-mingw32` - cross-compile of the module for Windows, see below.

There is no ThreadSanitizer preset: the fake RSA API keeps its call log in a plain string that the connection thread and
the test read without a lock, so TSan reports that test-side race in `KeepAlive`. Fix the fake before adding one.

Debug configurations define `_GLIBCXX_ASSERTIONS` (libstdc++ bounds checks on `std::span`, `std::vector`),
`-fstack-protector-strong` and `-ftrivial-auto-var-init=pattern` through `CMAKE_CXX_FLAGS_DEBUG`; keep them in Debug only.

Options: `SOAPY_RSA_MODULE` (build the module, default ON), `SOAPY_RSA_TESTS` (default ON at top level),
`SOAPY_RSA_INSTALL` (default ON).

## Finding the Tektronix library

`cmake/FindRSA_API.cmake` finds the header and the library file (`libRSA_API.so` or `RSA_API.dll`; it is a file, not a
link input). Nothing is linked: the path found is compiled in as `SOAPY_RSA_LIBRARY`, the default of the run-time search
(see [the user guide](../user_guide.md#the-tektronix-library) for the override by `SOAPY_RSA_API_LIBRARY` and `rsa_library`).

Order of the search, the first hit wins:

1. cache variables `RSA_API_INCLUDE_DIR` and `RSA_API_LIBRARY`, when set (never overwritten);
2. `RSA_API_ROOT`, as a cache variable or an environment variable: the SDK folder, or a prefix with `include` and `lib`;
3. default locations. Linux: `/usr/local`, `/usr/local/lib/rsa_api*`, `/opt/Tektronix/RSA_API`, `/opt/tektronix`,
   `/opt/rsa_api`, `/usr`. Windows: `C:/Tektronix/RSA_API` (`include`, `lib/x64`) and the same under `Program Files`.

Examples:

    cmake --preset native-linux -DRSA_API_ROOT=$HOME/Downloads/RSA_API-1.0.0014
    cmake --preset native-linux -DRSA_API_INCLUDE_DIR=/usr/local/include -DRSA_API_LIBRARY=/usr/local/lib/libRSA_API.so

## Unit tests

- Google Test, fetched by CPM (`cmake/requirements.cmake`, the same as the border router). The tests are in
  `tests/unit_tests/ut_rsa_device.cpp`, one `TEST(RsaDevice, ...)` per area.
- The code under test is the module sources compiled with `SOAPY_RSA_FAKE`: the function table points to the fake of
  `tests/fake_rsa`, which streams a synthetic signal and records the calls. Each test starts with `fresh()`.
- New behavior needs a new or extended test. What the real library does differently from the fake is in
  [rsa507a.md](../rsa507a.md): hardware behavior that the fake cannot show must be said to be untested on the bench.

## Windows

The code supports Windows (`RSA_API.dll`, no cyusb or libusb preloads, `LoadLibraryExW`). The Windows API version rule is
permissive and **unverified**. Two ways to build:

- MSVC with vcpkg `soapysdr` (CI does this, see `.github/workflows/ci.yml`):

        cmake -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake -DRSA_API_ROOT=C:/Tektronix/RSA_API

- MinGW-w64 cross-compile from Linux (a compile and link check only; the binaries are not run). SoapySDR for Windows is
  not packaged for MinGW, so build it into a prefix first from the tag `soapy-sdr-0.8.1` with the toolchain file
  `cmake/toolchain-x86_64-w64-mingw32.cmake` (`-DCMAKE_POLICY_VERSION_MINIMUM=3.5` for CMake 4, `-DENABLE_PYTHON=OFF
  -DENABLE_APPS=OFF -DENABLE_TESTS=OFF`). The Linux `RSA_API.h` compiles for it (the header handles `_WIN32`):

        cmake --preset x86_64-w64-mingw32 -DCMAKE_PREFIX_PATH=<soapy prefix> -DSoapySDR_DIR=<soapy prefix>/cmake \
              -DRSA_API_INCLUDE_DIR=/usr/local/include -DRSA_API_LIBRARY=C:/Tektronix/RSA_API/lib/x64/RSA_API.dll
        cmake --build --preset x86_64-w64-mingw32-release

  The DLL has no import of `RSA_API.dll`: it is loaded at run time.

## Install

`cmake --install <build-dir> --prefix <prefix>` installs the module into the SoapySDR module directory under the prefix
(`SOAPY_SDR_MODULE_UTIL` decides the path: `lib/SoapySDR/modules<ABI>`), and the documentation into
`share/doc/SoapyRSA`. There is no exported CMake package: nothing links the module. Try an install without touching the
system:

    cmake --install build/native-linux --config Release --prefix /tmp/soapyrsa
    SOAPY_SDR_PLUGIN_PATH=/tmp/soapyrsa/lib/SoapySDR/modules0.8 SoapySDRUtil --find=driver=rsa

## Version

`VERSION.txt` holds the version. `cmake/versioning.cmake` appends the git state (`0.1.0-<hash>` style, `+dirty` without
git) and the result is compiled in as `SOAPY_RSA_VERSION` and used as the module version.

## Hardware test

With an analyzer connected, after an install to a scratch prefix as above:

    pgrep -a 'sdrpp|embenet-sniffer|run.py'    # nothing else may hold the analyzer
    timeout -s KILL 60 env SOAPY_SDR_PLUGIN_PATH=... SoapySDRUtil --probe=driver=rsa

Always cap runs with `timeout -s KILL` (the vendor API can hang and ignore SIGTERM).

## CI

`.github/workflows/ci.yml` builds and tests on Linux (`native-linux-tests` and the ASan preset, no SDK) and builds the unit
tests with MSVC and vcpkg `soapysdr` on Windows. The module itself needs the vendor header, which is not redistributable,
so CI does not build it. The workflow has not been run yet.

## Related

- Coding style and the format commands: [coding_style.md](coding_style.md)
- Layout: [architecture.md](architecture.md)
