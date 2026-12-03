# SoapyRSA

A [SoapySDR](https://github.com/pothosware/SoapySDR) module (driver key `rsa`) that makes the Tektronix RSA507A, and the
other RSA500A/600A and RSA306 analyzers, an RX SDR for GQRX, GNU Radio, SDR++, `SoapySDRUtil` and Python. One RX channel
up to 40 MHz wide, the tracking generator as a TX channel. C++23, Linux and Windows. License: BSL-1.0
([LICENSE.txt](LICENSE.txt)).

The Tektronix RSA API is not part of this repository and is not linked: install it yourself (Linux: version 1.0.0014, 2.x
is refused; Windows: unverified) and the module opens it at run time.

## Quick start

    cmake --preset native-linux
    cmake --build --preset native-linux-debug
    ctest --preset native-linux
    cmake --install build/native-linux --config Debug --prefix /tmp/soapyrsa
    SOAPY_SDR_PLUGIN_PATH=/tmp/soapyrsa/lib/SoapySDR/modules0.8 SoapySDRUtil --find=driver=rsa

The configure step looks for the Tektronix header and library in the usual places; set `RSA_API_ROOT` (or
`RSA_API_INCLUDE_DIR` and `RSA_API_LIBRARY`) otherwise. At run time `SOAPY_RSA_API_LIBRARY` or the device argument
`rsa_library` overrides the library path. The unit tests need no SDK and no hardware.

## Documentation

See [doc/README.md](doc/README.md): the [user guide](doc/user_guide.md) (install, hosts, settings, limits), the
[measurements](doc/rsa507a.md) and the [developer documents](doc/development/).
