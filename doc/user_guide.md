# SoapyRSA user guide

To a host, an RSA analyzer is an SDR with one RX channel (antenna `RF`) and, on units with the option, a TX channel
(antenna `TG`) for the tracking generator. It still behaves like a measuring instrument: the gain is a reference level,
the bandwidth follows the sample rate, every setting change restarts the stream, and connecting takes seconds. The
RSA507A tunes from 9 kHz to 7.5 GHz; for other models the module takes the upper limit from the model name (3 GHz for
the RSA503A and RSA505A, 6.2 GHz for the RSA306, 13.6 GHz for the RSA513A and 18 GHz for the RSA518A) and assumes 7.5
GHz for a model it does not know. Only one RSA507A under Linux was used on the bench, so everything said here about
other models or Windows is untested; [rsa507a.md](rsa507a.md#not-verified) lists what was never verified.

## The Tektronix library

Tektronix does not allow the RSA API to be redistributed, so you download it yourself. On Linux use version 1.0.0014,
because the module refuses 2.x, which streams incorrectly ([measured](rsa507a.md#the-vendor-library)). On Windows any
version is accepted and logged, since none has been tried.

The Linux SDK keeps `RSA_API.h`, `libRSA_API.so` and `libcyusb_shared.so` in one folder and names no install location.
The convention here is the header in `/usr/local/include` and both libraries in `/usr/local/lib`, but you can also leave
them in the SDK folder and pass it to the build as `RSA_API_ROOT`; either way `libcyusb_shared.so` must sit next to
`libRSA_API.so`. The analyzer needs a USB 3 port and the SDK's udev rule (`ATTR{idVendor}=="0699"`), and the SDK's
`README_Install.txt` also asks for the cyusb configuration in `/etc` and membership in the `plugdev` group.

On Windows the installer puts the SDK into `C:\Tektronix\RSA_API`, with `include\RSA_API.h` and `lib\x64\RSA_API.dll`.
The build looks there and in a few more places ([search
order](development/building_and_testing.md#finding-the-tektronix-library)) and compiles the path it finds into the
module. At run time the module opens the first library it is given in this order:

1. the device argument `rsa_library=<path>`;
2. the environment variable `SOAPY_RSA_API_LIBRARY`;
3. the path found by the build.

The library is loaded once per process, so `rsa_library` counts only in the first `find` or `make`. A missing or
unusable library makes `find` return nothing with one warning, and `SoapySDRUtil --find=driver=rsa -v` shows that
warning, which names a library that was not found, a missing `libcyusb_shared.so`, a missing symbol or a refused API
2.x; the host itself never crashes over it. Once loaded, the library writes a `Tektronix/` calibration cache into the
current directory of the process.

## Installing the module

Build the module as [building and testing](development/building_and_testing.md) describes and install it with
`cmake --install`. The module goes to `<prefix>/lib/SoapySDR/modules0.8`, where 0.8 is SoapySDR's ABI version (with
`lib64` or a multiarch directory on systems where SoapySDR uses one). SoapySDR searches its own module directory and the
directories in `SOAPY_SDR_PLUGIN_PATH`, separated by `:` on Linux and `;` on Windows, so a prefix other than SoapySDR's
needs

    export SOAPY_SDR_PLUGIN_PATH=$HOME/.local/lib/SoapySDR/modules0.8

`SoapySDRUtil --info` then lists the module. `--find=driver=rsa` answers without connecting to the analyzer, while
`--probe=driver=rsa` asks for the TX channel and so connects, as does the first stream:

    SoapySDRUtil --args=driver=rsa --rate=14e6 --direction=RX --channels=0

## Opening the analyzer from a host

Every host opens the device with `driver=rsa`, followed by `serial=...` when several analyzers are attached or
`rsa_library=...` to name the library. The sample rates are 56 MS/s divided by 2^N for N from 0 to 12, and 14 MS/s is a
good start. Only SDR++, `SoapySDRUtil` and the Python bindings were used with the hardware; GQRX and GNU Radio's `soapy`
source block go through the same standard SoapySDR calls but were not tried.

SDR++ needs its `soapy_source` module, which is off by default, so build SDR++ with `-DOPT_BUILD_SOAPY_SOURCE=ON`. Stock
SDR++ then works, but it ignores boolean settings and does not know that the AGC owns the gains. The patch series
`contrib/sdrpp/soapy_source.patch`, made against SDR++ commit `bad387c`, fixes both:

    git clone https://github.com/AlexandreRouma/SDRPlusPlus.git
    cd SDRPlusPlus
    git switch -c soapy-rsa bad387c
    git am <SoapyRSA>/contrib/sdrpp/soapy_source.patch
    cmake -B build -DOPT_BUILD_SOAPY_SOURCE=ON
    cmake --build build

With the patch, every boolean device setting becomes a checkbox (`preamp`, `att_auto`, `tg_enable` and
`gnss_antenna_power`), which SDR++ writes when the source starts and whenever it changes, and saves per device. The gain
sliders are disabled while the AGC runs, and the slider of a gain element `X` is disabled while a boolean setting
`x_auto` is checked, which is how `att_auto` greys out `ATT`. Log messages of SoapySDR and the module go to SDR++'s log
instead of stderr.

## The gain is a reference level

A spectrum analyzer has no gain knob: you tell it the strongest signal to expect, the reference level, and it sets its
attenuator and amplifiers for that. The gain element `REF` (0 to 160 dB) is the headroom below the highest reference
level, +30 dBm, so the default gain of 60 means -30 dBm. More gain lowers the noise floor until strong signals drive the
ADC over range, which the module logs and reports in the sensor `adc_overrange`.

The Soapy gain mode switches on an AGC that raises the reference level by 10 dB as soon as a block comes close to full
scale and lowers it in one step after a quarter of a second of weaker signal, but never below -50 dBm, where the noise
floor stops improving ([measured](rsa507a.md#rf-levels-and-noise)). While the AGC runs it owns the gains, so `setGain`
on any element is ignored and logged once per AGC session: hosts such as SDR++ keep their sliders live, and the module
ignores them instead of fighting the AGC. A host that sets every element right after switching the AGC off, as SDR++
does, gets its manual values back.

The analyzer picks the RF attenuator for the reference level while the setting `att_auto` is true, the default. To set
it yourself, make `att_auto` false and use the gain element `ATT` (-51 to 0 dB in 1 dB steps), which is the attenuation
as a negative gain, so a slider moved up attenuates less. While `att_auto` is true, a value written to `ATT` is kept for
later and `getGain` reads back the analyzer's choice; neither `REF` nor the AGC touches `ATT`. The RF preamp follows the
reference level: with the setting `preamp` true, the default, it is on at -10 dBm and below (gain 40 and above), where
it lowers the noise floor considerably ([measured](rsa507a.md#rf-levels-and-noise)); with `preamp` false it stays off,
and it cannot be forced on.

## The bandwidth follows the sample rate

The bandwidth is not a free parameter: the analyzer fixes it at 5/7 of the sample rate, 40 MHz at 56 MS/s. The module
therefore returns an empty `listBandwidths`, which makes SDR++ hide its selector, and ignores `setBandwidth`, so a
narrower bandwidth needs a lower rate. A requested rate is rounded to the nearest 56 MS/s / 2^N, with a logged warning
when it was not exact.

The native format `CS16` delivers the API's int16 counts. Its full scale from `getNativeStreamFormat` is the count of a
signal at the reference level once a block has been read, and 32768 before. In `CF32` a magnitude of 1 is a signal at
the reference level (volts into 50 ohm over the volts of the reference level), so the power in dBm is 20 log10 |x| plus
the reference level; whether the API means peak or RMS power is not verified. `readStream` sets `SOAPY_SDR_HAS_TIME`
with the hardware timestamp of the first sample, returns `SOAPY_SDR_OVERFLOW` without samples ahead of a block that
follows lost samples, and returns `SOAPY_SDR_TIMEOUT` after `timeoutUs`. `activateStream` takes no flags, so there is no
timed start and no burst mode.

## Clock, time and the options

The clock sources are `internal`, `external` (the 10 MHz input) and, on units with GNSS, `gnss`. When the chosen source
has no signal, the API reports "Local oscillator did not achieve lock", and the module logs it and stays on the previous
source. `getHardwareTime` returns the analyzer's 112 MHz timestamp counter in nanoseconds. There is no
`setHardwareTime`, because the API can only map that counter to wall time, not set it. Units with GNSS add the settings
`gnss_antenna_power` and `gnss_system` and the time source `gnss`, which aligns the time reference to GNSS. The receiver
is switched on only by `gnss_antenna_power`, the time source `gnss` or the clock source `gnss`; `gnss_system` alone
only picks the constellation for when it runs.

The TX channel exists only when the unit reports a tracking generator. The generator outputs a CW at the analyzer's
center frequency and transmits no samples, so TX `getFrequency` returns the shared center and TX `setFrequency` retunes
RX. The TX gain element `TG` is the output level in dBm, -43 to -3 per the RSA500A data sheet and -20 by default. An
active TX stream switches the output on, and `writeStream` discards the samples while it sleeps to keep the TX sample
rate (1 MS/s by default). Hosts without a TX stream, such as SDR++, use the setting `tg_enable` instead: the output is
on while it is true or a TX stream is active, and switching it does not restart the RX stream.

## Settings and sensors

Device arguments are given when the device is made, settings at any time through `writeSetting`:

| Key | Kind | Values | Default | Meaning |
| --- | --- | --- | --- | --- |
| `serial` | argument | serial number | first found | the analyzer to open, for example `B010676` |
| `rsa_library` | argument | path | the build's | the vendor library |
| `ref_clock` | both | `internal`, `external` | `internal` | the clock source; not listed by `getSettingInfo` |
| `preamp` | both | `true`, `false` (`on`, `auto`, `off` accepted) | `true` | RF preamp at -10 dBm reference level and below |
| `att_auto` | setting | `true`, `false` | `true` | the analyzer picks the attenuator; false: `ATT` sets it |
| `tg_enable` | setting | `true`, `false` | `false` | tracking generator output |
| `gnss_antenna_power` | setting | `true`, `false` | `false` | DC bias on the GNSS antenna input for an active antenna |
| `gnss_system` | setting | `gps+glonass`, `gps+beidou`, `gps`, `glonass`, `beidou` | `gps+glonass` | satellite systems |

Whether a unit has the tracking generator or GNSS is known only after connecting, so `tg_enable`, `gnss_antenna_power`,
`gnss_system` and the sensor `gnss_locked` are always listed, with a description naming the option, and a unit without
it logs and ignores them. `listClockSources` and `listTimeSources` offer `gnss` once the connection has found it.

The read-only sensors are `over_temperature`, `warmed_up`, `alignment_needed`, `adc_overrange` (the last block was over
range), `reference_level_dbm`, `ref_locked` (the external reference is selected and detected), `external_power`,
`battery_percent` and `gnss_locked`. A sensor whose API call fails reads `error: ...`. Three of them surprise:
`alignment_needed` stays true because the module never runs an alignment, `battery_percent` is empty without a battery,
and both `external_power` and `battery_percent` failed on the tested unit.

## Connecting costs seconds

Connecting takes several seconds ([measured](rsa507a.md#the-vendor-library)), so making the device does not connect.
What a host asks about the RX side, from the gain ranges and rates to the RX setters, is answered without the
hardware, so selecting the analyzer in SDR++ costs nothing. The first stream connects, and so do `getHardwareTime`, the
sensors that ask the analyzer, the GNSS sources and every question about the TX side, because only the connection tells
whether the tracking generator exists; settings made before are applied when the stream starts.

Closing the device stops the stream and the tracking generator and switches off the GNSS receiver and the external
reference, but the connection stays open for 30 s, and a new device for the same serial reuses it without the wait. A
device for another serial disconnects the held one first, and quitting the host disconnects as well, which costs seconds
the first time in a process. Until the connection closes, any other process that opens the analyzer gets "Failure to
claim Tektronix USB interface". Because the vendor library would make libusb print a warning at every disconnect, the
module silences libusb's log for the whole host process unless you set `LIBUSB_DEBUG` yourself, so other libusb users in
the host lose that log too.

## Limits

The vendor API allows one analyzer per process, and a device counts as soon as it is made. It can have one RX stream
and, alongside it, one TX stream for the tracking generator.

The API wants the analyzer stopped for every setting change, so `setFrequency`, `setGain`, `setSampleRate`, the clock
source and the RX settings restart a running stream, and the samples in between are lost without a flag. A frequency or
rate change costs the better part of a second or more, a gain change only milliseconds
([measured](rsa507a.md#streaming)), and settings made before `activateStream` cost nothing extra.

Never run an alignment (`ALIGN_RunAlignment`) on a unit you use with the module, because from Linux it shifts all levels
until the USB cable is replugged ([measured](rsa507a.md#the-vendor-library)); levels that read low after some script ran
one come back after a replug. The vendor library can hang and ignore SIGTERM ([seen once](rsa507a.md#streaming)), and
every later start then fails with "Failure to claim Tektronix USB interface" until the hung process is killed with
`kill -9`. Run scripts that use the analyzer under `timeout -s KILL` for that reason, and when the claim fails without
such a hang, wait 30 s for the held connection of another process to close or replug the cable.
