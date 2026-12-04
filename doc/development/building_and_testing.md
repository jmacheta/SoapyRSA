# Building and testing

Everything builds through the presets in `CMakePresets.json`:

| Preset | What it does |
| --- | --- |
| `native-linux` | module and unit tests (CI) |
| `native-linux-asan` | the same under ASan and UBSan (CI) |
| `native-linux-tsan` | the same under TSan (CI) |
| `x86_64-w64-mingw32` | Windows cross-compile of the module, no tests |

The first three have workflow presets, for example `cmake --workflow --preset native-linux`.

`tests/rsa_api_check` builds only where the vendor's `RSA_API.h` is found (`/usr/local/include`, or
`-DRSA_API_VENDOR_INCLUDE_DIR=<folder>`); run it after any change to `rsa_api_declarations.hpp`. Behavior that was not
tried on hardware must be marked as such in the docs: the fake in `tests/fake_rsa` cannot show it.

## Hardware test

Install into a scratch prefix and always cap the run, because the vendor library can hang and ignore SIGTERM. Make sure
no other process (SDR++, a script) holds the analyzer.

    cmake --install build/native-linux --config Release --prefix /tmp/soapyrsa
    timeout -s KILL 60 env SOAPY_SDR_PLUGIN_PATH=/tmp/soapyrsa/lib/SoapySDR/modules0.8 SoapySDRUtil --probe=driver=rsa

## Windows cross-compile

SoapySDR has no MinGW package: build tag `soapy-sdr-0.8.1` into a prefix with `cmake/toolchain-x86_64-w64-mingw32.cmake`
and `-DENABLE_PYTHON=OFF -DENABLE_APPS=OFF -DENABLE_TESTS=OFF` (add `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` with CMake 4).
Then:

    cmake --preset x86_64-w64-mingw32 -DCMAKE_PREFIX_PATH=<soapy prefix> -DSoapySDR_DIR=<soapy prefix>/cmake
    cmake --build --preset x86_64-w64-mingw32-release
