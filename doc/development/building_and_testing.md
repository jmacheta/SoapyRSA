# Building and testing

The module needs CMake 3.25 or newer, Ninja and a C++23 compiler (GCC 13, Clang 17, MSVC 2022 or newer), since the code
uses `std::expected`, `std::format` and `std::jthread`. It builds against the SoapySDR 0.8 development files
(`libsoapysdr-dev`, or vcpkg `soapysdr` on Windows), found with `find_package(SoapySDR CONFIG)`, and against the
Tektronix header `RSA_API.h`, which is not redistributable and therefore not in the repository. The unit tests need
neither the SDK nor hardware, because they run against their own fake. The first configure fetches googletest through
CPM, which needs network access once; the sources are then cached in `.cpm-cache`.

## Presets

Everything builds through `CMakePresets.json`. With the SDK installed, the everyday flow on Linux is

    cmake --preset native-linux
    cmake --build --preset native-linux-debug
    ctest --preset native-linux

or the same in one step, `cmake --workflow --preset native-linux`. Each configure preset has its own Ninja Multi-Config
build directory, `build/<preset>`, holding Debug and Release:

| Configure preset | Builds | Build presets | Workflow |
| --- | --- | --- | --- |
| `native-linux` | the module and the unit tests | `native-linux-debug`, `native-linux-release` | yes |
| `native-linux-tests` | the unit tests only (`SOAPY_RSA_MODULE=OFF`), no SDK needed | `native-linux-tests-debug` | yes |
| `native-linux-asan` | the unit tests under AddressSanitizer and UndefinedBehaviorSanitizer | `native-linux-asan-debug` | yes |
| `x86_64-w64-mingw32` | the module cross-compiled for Windows, no tests | `x86_64-w64-mingw32-release` | no |

Debug builds add `-D_GLIBCXX_ASSERTIONS` (the libstdc++ bounds checks on `std::span` and `std::vector`),
`-fstack-protector-strong` and `-ftrivial-auto-var-init=pattern` through `CMAKE_CXX_FLAGS_DEBUG`; keep them out of
Release. There is no ThreadSanitizer preset, because the fake keeps its call log in a plain string that the connection
thread and the test read without a lock, and TSan reports that test-side race in `KeepAlive`. Fix the fake before adding
one.

Three options control what the build produces:

| Option | Default | Effect |
| --- | --- | --- |
| `SOAPY_RSA_MODULE` | `ON` | build the module; it needs the vendor header |
| `SOAPY_RSA_TESTS` | `ON` when SoapyRSA is the top-level project | configure the unit tests |
| `SOAPY_RSA_INSTALL` | `ON` | configure the install target |

## Finding the Tektronix library

`cmake/FindRSA_API.cmake` looks for the header and for the library file, `libRSA_API.so` or `RSA_API.dll`. The library
is a file rather than a link input: nothing is linked, and the path found is compiled in as `SOAPY_RSA_LIBRARY`, the
default that the [run-time overrides](../user_guide.md#the-tektronix-library) replace. The first hit wins:

1. the cache variables `RSA_API_INCLUDE_DIR` and `RSA_API_LIBRARY`, when you set them (they are never overwritten);
2. `RSA_API_ROOT`, as a cache or an environment variable: the SDK folder, or a prefix with `include` and `lib`;
3. the default locations:

| OS | Locations |
| --- | --- |
| Linux | `/usr/local`, `/usr/local/lib/rsa_api*`, `/usr/local/include/rsa_api*`, `/opt/Tektronix/RSA_API*`, `/opt/tektronix`, `/opt/tektronix/rsa_api*`, `/opt/rsa_api*`, `/usr`; libraries under `lib`, `lib64`, `lib/x86_64-linux-gnu` or the folder itself |
| Windows | `C:/Tektronix/RSA_API`, `C:/Program Files/Tektronix/RSA_API`, `C:/Program Files (x86)/Tektronix/RSA_API`; libraries under `lib/x64`, `lib/x86` or `lib` |

For example:

    cmake --preset native-linux -DRSA_API_ROOT=$HOME/Downloads/RSA_API-1.0.0014
    cmake --preset native-linux -DRSA_API_INCLUDE_DIR=/usr/local/include -DRSA_API_LIBRARY=/usr/local/lib/libRSA_API.so

## Unit tests

The tests in `tests/unit_tests/ut_rsa_device.cpp` use Google Test, fetched by CPM (`cmake/requirements.cmake`), with
one `TEST(RsaDevice, ...)` per area. They compile the module sources with `SOAPY_RSA_FAKE`, which points the function
table to the fake in `tests/fake_rsa`; the fake streams a synthetic signal and records the calls, and each test starts
with `fresh()`. New behavior needs a new or extended test. The fake cannot show what the real library does differently,
which [rsa507a.md](../rsa507a.md) records, so say when hardware behavior was not tested on the bench.

## Windows

The Windows code path loads `RSA_API.dll` without the Linux preloads, and its API version rule is permissive because no
Windows version has been verified. CI builds the unit tests with MSVC and vcpkg `soapysdr`
(`.github/workflows/ci.yml`); the module itself builds the same way once the SDK is installed:

    cmake -B build -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake -DRSA_API_ROOT=C:/Tektronix/RSA_API

From Linux, a MinGW-w64 cross-compile checks that the module compiles and links for Windows, although its binaries are
never run. SoapySDR is not packaged for MinGW, so first build it into a prefix from its tag `soapy-sdr-0.8.1` with the
toolchain file `cmake/toolchain-x86_64-w64-mingw32.cmake` and `-DENABLE_PYTHON=OFF -DENABLE_APPS=OFF
-DENABLE_TESTS=OFF` (plus `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` with CMake 4). The Linux `RSA_API.h` handles `_WIN32`,
so it serves for the cross build:

    cmake --preset x86_64-w64-mingw32 -DCMAKE_PREFIX_PATH=<soapy prefix> -DSoapySDR_DIR=<soapy prefix>/cmake \
          -DRSA_API_INCLUDE_DIR=/usr/local/include -DRSA_API_LIBRARY=C:/Tektronix/RSA_API/lib/x64/RSA_API.dll
    cmake --build --preset x86_64-w64-mingw32-release

The resulting DLL has no import of `RSA_API.dll`, since the module loads it at run time.

## Install and hardware test

`cmake --install <build-dir> --config Release --prefix <prefix>` installs the module where `SOAPY_SDR_MODULE_UTIL` puts
it, and the documentation and `LICENSE.txt` into `share/doc/SoapyRSA`; the [user
guide](../user_guide.md#installing-the-module) has the paths and how SoapySDR finds them. There is no exported CMake
package, because nothing links the module. A scratch prefix keeps the system untouched while you try a build on the
hardware:

    cmake --install build/native-linux --config Release --prefix /tmp/soapyrsa
    timeout -s KILL 60 env SOAPY_SDR_PLUGIN_PATH=/tmp/soapyrsa/lib/SoapySDR/modules0.8 SoapySDRUtil --probe=driver=rsa

Before such a run, check that no other process, such as an open SDR++ or a script, holds the analyzer. Always cap the
run with `timeout -s KILL`, because the vendor library can hang and ignore SIGTERM.

## Version and CI

`VERSION.txt` holds the version, and `cmake/versioning.cmake` appends the git state against the tag `v<version>`: a
build six commits past `v0.1.0` is `0.1.0+6-g<hash>`, and one with local changes or without git gets `+dirty`. The
result is compiled in as `SOAPY_RSA_VERSION` and reported as the module version. `.github/workflows/ci.yml` runs the
`native-linux-tests` and `native-linux-asan` workflows on Linux and builds and runs the unit tests with MSVC and vcpkg
`soapysdr` on Windows. It never builds the module, because the vendor header cannot be redistributed.
