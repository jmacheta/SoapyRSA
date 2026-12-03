# SoapyRSA

A Tektronix RSA507A is a calibrated spectrum analyzer that streams up to 40 MHz of IQ over USB 3, but Tektronix supports
it only through its own software and the RSA API. SoapyRSA is a [SoapySDR](https://github.com/pothosware/SoapySDR)
module (driver key `rsa`) that wraps that API, so the analyzer, and the other RSA500A, RSA600A and RSA306 models, works
as a receiver in SDR++, GQRX, GNU Radio, `SoapySDRUtil` and Python. The module exposes one RX channel and, on units that
have the option, the tracking generator as a TX channel. It is written in C++23, runs on Linux and Windows, and is
released under the BSL-1.0 ([LICENSE.txt](LICENSE.txt)).

The RSA API is neither part of this repository nor linked, so you download it from Tektronix and the module opens it at
run time. On Linux only version 1.0.0014 works: 2.x is refused, and no Windows version has been tried yet.

## Quick start

Install the Tektronix library as the [user guide](doc/user_guide.md#the-tektronix-library) describes, then build the
module, install it and check that SoapySDR finds the analyzer:

    cmake --preset native-linux
    cmake --build --preset native-linux-release
    cmake --install build/native-linux --config Release --prefix $HOME/.local
    export SOAPY_SDR_PLUGIN_PATH=$HOME/.local/lib/SoapySDR/modules0.8
    SoapySDRUtil --find=driver=rsa

When the library is not in a default location, add `-DRSA_API_ROOT=<SDK folder>` to the first command. Installed into
SoapySDR's own prefix, the module needs no `SOAPY_SDR_PLUGIN_PATH`, and the analyzer appears in any SoapySDR host as
`driver=rsa`. The [documentation index](doc/README.md) leads to the user guide, the bench measurements and the developer
documents.
