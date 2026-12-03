# Building and testing

Everything builds through the presets in `CMakePresets.json`:

| Preset | What it does | Needs the Tektronix SDK |
| --- | --- | --- |
| `native-linux` | module and unit tests | yes |
| `native-linux-tests` | unit tests only, against the fake API (CI) | no |
| `native-linux-asan` | unit tests under ASan and UBSan (CI) | no |
| `native-linux-tsan` | unit tests under TSan (CI) | no |
| `x86_64-w64-mingw32` | Windows cross-compile of the module, no tests | header only |

The first four have workflow presets, for example `cmake --workflow --preset native-linux-tests`. If the SDK is not in
a default location (see `cmake/FindRSA_API.cmake`), pass `-DRSA_API_ROOT=<SDK folder>` to the configure step.

The unit tests run against the fake in `tests/fake_rsa`, which cannot show what the real library does differently.
Behavior that was not tried on hardware must be marked as such in the docs.

## Hardware test

Install into a scratch prefix and always cap the run, because the vendor library can hang and ignore SIGTERM. Make sure
no other process (SDR++, a script) holds the analyzer.

    cmake --install build/native-linux --config Release --prefix /tmp/soapyrsa
    timeout -s KILL 60 env SOAPY_SDR_PLUGIN_PATH=/tmp/soapyrsa/lib/SoapySDR/modules0.8 SoapySDRUtil --probe=driver=rsa

## Windows cross-compile

SoapySDR has no MinGW package: build tag `soapy-sdr-0.8.1` into a prefix with `cmake/toolchain-x86_64-w64-mingw32.cmake`
and `-DENABLE_PYTHON=OFF -DENABLE_APPS=OFF -DENABLE_TESTS=OFF` (add `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` with CMake 4).
The Linux `RSA_API.h` works for the cross build:

    cmake --preset x86_64-w64-mingw32 -DCMAKE_PREFIX_PATH=<soapy prefix> -DSoapySDR_DIR=<soapy prefix>/cmake \
          -DRSA_API_INCLUDE_DIR=/usr/local/include -DRSA_API_LIBRARY=C:/Tektronix/RSA_API/lib/x64/RSA_API.dll
    cmake --build --preset x86_64-w64-mingw32-release
