# SoapyRSA

A Tektronix RSA507A is a calibrated spectrum analyzer that streams up to 40 MHz of IQ over USB 3, but Tektronix supports
it only through its own software and the RSA API. SoapyRSA is a [SoapySDR](https://github.com/pothosware/SoapySDR)
module (driver key `rsa`) that wraps that API, so the analyzer works as a receiver in any SoapySDR host; SDR++,
`SoapySDRUtil` and the Python bindings were used with it. The module knows the RSA306 and the RSA500A series, with one
RX channel and, on units that have the option, the tracking generator as a TX channel, but it has been run only on an
RSA507A under Linux. It is written in C++23 and released under the BSL-1.0 ([LICENSE.txt](LICENSE.txt)). The code is in
`src/`, the tests in `tests/` and the documentation in `doc/`.

The RSA API is neither part of this repository nor linked, so you download it from Tektronix and the module opens it at
run time. On Linux only version 1.0.0014 works: 2.x is refused. For Windows the module is cross-compiled with MinGW to
check that it builds, but it has never been run there.

## Quick start

Install the Tektronix library as the [user guide](doc/user_guide.md#the-tektronix-library) describes, then build the
module, install it and check that SoapySDR finds the analyzer:

    cmake --preset native-linux
    cmake --build --preset native-linux-release
    cmake --install build/native-linux --config Release --prefix $HOME/.local
    export SOAPY_SDR_PLUGIN_PATH=$HOME/.local/lib/SoapySDR/modules0.8
    SoapySDRUtil --find=driver=rsa

When the library is not in a default location, add `-DRSA_API_ROOT=<SDK folder>` to the first command. Installed into
SoapySDR's own prefix, the module needs no `SOAPY_SDR_PLUGIN_PATH`.

The [documentation index](doc/README.md) leads to the user guide, the bench measurements and the developer documents.
