# SoapyRSA

A [SoapySDR](https://github.com/pothosware/SoapySDR) module that turns a Tektronix USB real-time spectrum analyzer
(RSA306, RSA500A series) into an SDR receiver for any SoapySDR application: SDR++, GQRX, GNU Radio, `SoapySDRUtil` or
Python. You get one RX channel with up to 40 MHz of bandwidth (56 MS/s) from 9 kHz to 7.5 GHz on an RSA507A, and on
units with the option the tracking generator as a TX channel.

## 1. Get the Tektronix RSA API

Tektronix does not allow the library to be redistributed, so download it from tek.com:

| OS | Version | Download |
| --- | --- | --- |
| Linux x86_64 | 1.0.0014 (2.0.0096 streams incorrectly and is refused) | [RSA API for 64-bit Linux V1.0.0014](https://www.tek.com/en/support/software/application/rsa-application-programming-interface--api-for-64bit-linux--v100014) |
| Windows x64 | 3.23.0022 and 5.6.0295 tested | [RSA API for 64-bit Windows V5.6.0295](https://www.tek.com/en/support/software/application/rsa-application-programming-interface-api-for-64bit-windows-v560295) |

On Linux, unpack the archive and follow its `README_Install.txt` (udev rule, cyusb configuration, `plugdev` group). On
Windows, run the installer. The module finds the library in the system's library search path and in the default install
folders (`/usr/local/lib`, `C:\Tektronix\RSA_API\lib\x64`); anywhere else, set `SOAPY_RSA_API_LIBRARY` to its path.

## 2. Build and install the module

You need CMake 3.25+, Ninja, a C++23 compiler (GCC 13 or Clang 17) and the SoapySDR development files
(`sudo apt install libsoapysdr-dev soapysdr-tools`).

    cmake --preset native-linux
    cmake --build --preset native-linux-release
    cmake --install build/native-linux --config Release --prefix $HOME/.local
    export SOAPY_SDR_PLUGIN_PATH=$HOME/.local/lib/SoapySDR/modules0.8

Put the `export` into your shell profile, or install with SoapySDR's own prefix (`--prefix /usr` for the distribution
package) and skip it. Check that SoapySDR sees the analyzer:

    SoapySDRUtil --find=driver=rsa

## 3. Use it with SDR++

SDR++ talks to SoapySDR through its `soapy_source` module, which official builds may lack, so build SDR++ with it. The
patch in [contrib/sdrpp](contrib/sdrpp/soapy_source.patch) is optional but recommended: it shows the module's on/off
settings (preamp, auto attenuator, tracking generator, GNSS antenna power) as checkboxes and greys out the gain sliders
while the AGC or the auto attenuator owns them.

    git clone https://github.com/AlexandreRouma/SDRPlusPlus.git
    cd SDRPlusPlus
    git switch -c soapy-rsa bad387c
    git am <path to SoapyRSA>/contrib/sdrpp/soapy_source.patch
    cmake -B build -DOPT_BUILD_SOAPY_SOURCE=ON
    cmake --build build -j

In SDR++, pick the source **SoapySDR**, select the analyzer, choose a sample rate (14 MS/s is a good start) and press
play. The first start takes a few seconds while the analyzer connects. The gain slider `REF` is the reference level:
raise it for weak signals until the log reports ADC overrange.

## Other applications

Any SoapySDR host opens the analyzer with the device arguments `driver=rsa` (add `serial=<serial>` when several are
attached). For example, in GNU Radio use the Soapy source block with device `driver=rsa`, or from Python:

    import SoapySDR
    sdr = SoapySDR.Device("driver=rsa")

## Good to know

The analyzer behaves like a measuring instrument, not a typical SDR: gain sets the reference level, the bandwidth
follows the sample rate, each setting change briefly restarts the stream, and only one process can use the analyzer at a
time. Never run an alignment on a unit used with this module. The [user guide](doc/user_guide.md) explains the settings,
sensors and limits; [doc/README.md](doc/README.md) lists all documents.

## License and disclaimer

SoapyRSA is licensed under the [Boost Software License 1.0](LICENSE.txt) and is not affiliated with or endorsed by
Tektronix, Inc.

The Tektronix RSA API is proprietary software under its own license and is not part of SoapyRSA. TEKTRONIX and TEK are
registered trademarks of Tektronix, Inc.
