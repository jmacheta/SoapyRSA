# SoapyRSA user guide

To a host, an RSA analyzer is an SDR with one RX channel (antenna `RF`) and, on units with the option, a TX channel
(antenna `TG`) for the tracking generator. It still behaves like a measuring instrument: the gain is a reference level,
the bandwidth follows the sample rate, every setting change restarts the stream, and connecting takes seconds.

The RSA507A tunes from 9 kHz to 7.5 GHz. Other models take their upper limit from the model name, and an unknown model
gets 7.5 GHz:

| Model | Upper limit |
| --- | --- |
| RSA306 | 6.2 GHz |
| RSA503A, RSA505A | 3 GHz |
| RSA507A | 7.5 GHz |
| RSA513A | 13.6 GHz |
| RSA518A | 18 GHz |

## The Tektronix library

Tektronix does not allow the RSA API to be redistributed, so you download it yourself. On Linux use version 1.0.0014:
the module refuses 2.x, which delivers every IQ block twice ([measured](rsa507a.md#the-vendor-library)). On Windows any
version is accepted and logged, because none has been tried yet.

The Linux SDK keeps `RSA_API.h`, `libRSA_API.so` and `libcyusb_shared.so` in one folder and names no install location.
The convention here is the header in `/usr/local/include` and both libraries in `/usr/local/lib`, but you can also leave
them in the SDK folder and pass it as `RSA_API_ROOT` to the build; either way `libcyusb_shared.so` must sit next to
`libRSA_API.so`. On Windows the installer puts the SDK into `C:\Tektronix\RSA_API`, with `include\RSA_API.h`,
`lib\x64\RSA_API.dll` (and `lib\x86`) and the import library `RSA_API.lib`, which is also where Tektronix's examples in
the GitHub repository `tektronix/RSA_API` expect it. The build looks there and in a few more places
([search order](development/building_and_testing.md#finding-the-tektronix-library)) and compiles the path in. At run
time the module opens the first library it is given in this order:

1. the device argument `rsa_library=<path>`, which counts only in the first `find` or `make` of the process, since the
   library is loaded once;
2. the environment variable `SOAPY_RSA_API_LIBRARY`;
3. the path found by the build.

A missing or unusable library makes `find` return nothing with one warning; it never crashes the host.

On Linux the analyzer needs a USB 3 port and the SDK's udev rule (`ATTR{idVendor}=="0699"`); the SDK's
`README_Install.txt` also asks for the cyusb configuration in `/etc` and the `plugdev` group. Only one process can hold
the analyzer at a time, and the library writes a `Tektronix/` calibration cache into the current directory of the
process.

## Installing the module

Build the module as in [building and testing](development/building_and_testing.md) and install it with `cmake
--install`. It lands in `<prefix>/lib/SoapySDR/modules0.8` (`lib64` or a multiarch name where SoapySDR uses one; 0.8 is
SoapySDR's ABI version) as `librsaSupport.so` on Linux, `rsaSupport.dll` on Windows and `librsaSupport.dll` with MinGW,
and the documentation goes to `<prefix>/share/doc/SoapyRSA`. SoapySDR searches its own module directory and the
directories in `SOAPY_SDR_PLUGIN_PATH` (separated by `:` on Linux, `;` on Windows), so any prefix other than SoapySDR's
needs

    export SOAPY_SDR_PLUGIN_PATH=$HOME/.local/lib/SoapySDR/modules0.8

`SoapySDRUtil --info` shows the searched directories and the loaded modules, and the same tool makes the first contact:

    SoapySDRUtil --find=driver=rsa
    SoapySDRUtil --probe=driver=rsa
    SoapySDRUtil --args=driver=rsa --rate=14e6 --direction=RX --channels=0

`--find` lists the analyzers without connecting, and `--probe` returns at once because the module answers it without
the hardware. Only `--rate` streams, for a few seconds, and connecting costs about 4 s the first time.

## Using it from a host

Every host opens the device with `driver=rsa`, followed by `serial=...` when several analyzers are attached or
`rsa_library=...` to name the library. The sample rates are 56 MS/s divided by 2^N for N from 0 to 12; 14 MS/s is a good
start.

**GQRX** takes `driver=rsa` as its device string, lists the rates and shows the gain elements `REF` and `ATT` as
sliders. Its automatic gain control, where it has one, switches the [AGC](#gain-reference-level-and-agc).

**GNU Radio** 3.10 and later uses the `soapy: Source` block with `driver=rsa`, a sample rate, a frequency and the format
`CF32` or `CS16`. Settings such as `preamp=true` go into the block's "Settings" or "Device arguments" field, and
overflows arrive as `SOAPY_SDR_OVERFLOW` from `readStream`.

**SDR++** needs its `soapy_source` module, which is off by default, so build it with `-DOPT_BUILD_SOAPY_SOURCE=ON`.
Stock SDR++ then works, but it ignores boolean settings and does not know that the AGC owns the gains. The patch series
`contrib/sdrpp/soapy_source.patch` fixes that: three commits made with `git format-patch` against SDR++ upstream commit
`bad387c`, touching only `source_modules/soapy_source/src/main.cpp`.

    git clone https://github.com/AlexandreRouma/SDRPlusPlus.git
    cd SDRPlusPlus
    git switch -c soapy-rsa bad387c
    git am <SoapyRSA>/contrib/sdrpp/soapy_source.patch
    cmake -B build -DOPT_BUILD_SOAPY_SOURCE=ON
    cmake --build build

With the patch, every boolean device setting (`SOAPY_SDR_ARG_INFO_BOOL` in `getSettingInfo`) becomes a checkbox, here
`preamp`, `att_auto`, `tg_enable` and `gnss_antenna_power`, which SDR++ writes when the source starts and when it
changes, and saves per device. The gain sliders are disabled while the AGC runs, and the slider of a gain element `X` is
disabled while a bool setting `x_auto` is checked, which is how `att_auto` greys out `ATT`. SoapySDR and module log
messages go through SDR++'s logger instead of stderr. The patch also starts the frequency at 0: stock SDR++ 1.2 called
`setFrequency` with an uninitialized value before the first tune, which the module clamps or ignores anyway.

**Python** uses the SoapySDR bindings:

    import SoapySDR
    from SoapySDR import SOAPY_SDR_RX, SOAPY_SDR_CS16

    sdr = SoapySDR.Device(dict(driver="rsa"))
    sdr.setSampleRate(SOAPY_SDR_RX, 0, 14e6)
    sdr.setFrequency(SOAPY_SDR_RX, 0, 2.427e9)
    stream = sdr.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16)
    sdr.activateStream(stream)

## How the device behaves

### Gain: reference level and AGC

A spectrum analyzer has no gain knob: you tell it the strongest signal to expect, the reference level, and it sets its
attenuator and amplifiers for that. The gain element `REF` (0 to 160 dB) is the headroom below the highest reference
level, +30 dBm, so the default gain of 60 means -30 dBm. More gain lowers the noise floor until strong signals drive
the ADC over range, which the module logs and reports in the sensor `adc_overrange`.

The Soapy gain mode switches on an AGC. When a block peaks above -1 dBFS or the ADC goes over range, it raises the
reference level by 10 dB at once; when the peak stays below -16 dBFS for 0.25 s, it lowers the reference level in one
step of 3 to 30 dB that puts the peak at -10 dBFS, but never below -50 dBm. Each step restarts the stream for about
10 ms. While the AGC runs it owns the gains, so `setGain` on any element is ignored and logged once per AGC session:
hosts such as SDR++ keep their sliders live and must not fight it. A host that sets every element right after switching
the AGC off, as SDR++ does, gets its manual values back.

The analyzer picks the RF attenuator for the reference level while the setting `att_auto` is true, the default. To set
it yourself, make `att_auto` false and use the gain element `ATT` (-51 to 0 dB in 1 dB steps), the attenuation as a
negative gain, so a slider moved up attenuates less. While `att_auto` is true, a value written to `ATT` is kept for
later and `getGain` reads back the analyzer's choice; neither `REF` nor the AGC touches `ATT`. The RF preamp follows the
reference level: with the setting `preamp` true, the default, it is on at -10 dBm and below (gain 40 and above), where
it lowers the noise floor considerably ([measured](rsa507a.md#rf-levels-and-noise)); with `preamp` false it stays off,
and it cannot be forced on.

### Rate, bandwidth and samples

A requested sample rate is rounded to the nearest 56 MS/s / 2^N, with a logged warning when it was not exact. The
analyzer fixes the bandwidth at 5/7 of the rate (40 MHz at 56 MS/s), so `listBandwidths` is empty, which makes SDR++
hide its selector, `setBandwidth` is ignored, and a narrower bandwidth needs a lower rate.

The native format `CS16` delivers the API's int16 counts; the full scale from `getNativeStreamFormat` is the count of a
signal at the reference level once a block has been read, and 32768 before. In `CF32` a magnitude of 1 is a signal at
the reference level (volts into 50 ohm over the volts of the reference level), so the power in dBm is 20 log10 |x| plus
the reference level; whether the API means peak or RMS power is not verified. `readStream` sets `SOAPY_SDR_HAS_TIME`
with the hardware timestamp of the first sample, returns `SOAPY_SDR_OVERFLOW` without samples ahead of a block that
follows lost samples, and `SOAPY_SDR_TIMEOUT` after `timeoutUs`. `activateStream` takes no flags, so there is no timed
start and no burst mode.

### Clock, time and GNSS

The clock sources are `internal`, `external` (the 10 MHz input) and, on units with GNSS, `gnss`; `ref_clock` selects
the same. A source without signal makes the API report "Local oscillator did not achieve lock", and the module logs it
and stays on the previous source. `getHardwareTime` returns the 112 MHz timestamp counter (`REFTIME_GetCurrentTime`) in
nanoseconds, the clock of the `timeNs` of `readStream`. There is no `setHardwareTime`, because
`REFTIME_SetReferenceTime` only maps the counter to wall time.

Units with GNSS add the settings `gnss_antenna_power` and `gnss_system` and the time source `gnss`, which aligns the
time reference to GNSS (`CONFIG_SetEnableGnssTimeRefAlign`; the default is `internal`). The receiver is switched on only
when one of these or the clock source `gnss` is used.

### Tracking generator

The TX channel exists only when the unit reports a tracking generator (`TRKGEN_GetHwInstalled`). It outputs a CW at the
analyzer's center frequency and transmits no samples, so TX `getFrequency` returns the shared center and TX
`setFrequency` retunes RX, with a log line. The TX gain element `TG` is the output level in dBm: -43 to -3 per the
RSA500A data sheet, -20 by default, read back as set. The vendor header gives no range, and the API clamps below -43 and
accepts higher values.

An active TX stream (`CF32` or `CS16`) switches the output on; deactivating or closing it switches it off. `writeStream`
discards the samples, returns `numElems` and sleeps to keep the TX sample rate, which is all `setSampleRate` on TX sets
(1 MS/s by default). Hosts without a TX stream, such as SDR++, use the setting `tg_enable`: the output is on while it is
true or a TX stream is active, and off when the device opens and closes. The API sets the level only while the
generator is enabled, so the module enables it first, and since both survive a stream restart, the generator never
interrupts RX.

### Settings, arguments and sensors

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

The read-only sensors return `error: ...` when the API call fails, never an exception:

| Sensor | Meaning |
| --- | --- |
| `over_temperature` | the analyzer is too hot |
| `warmed_up` | the analyzer reached its operating temperature |
| `alignment_needed` | the API asks for an alignment, which the module never runs |
| `adc_overrange` | the last IQ block was over range |
| `reference_level_dbm` | the reference level in use |
| `ref_locked` | the external 10 MHz reference is selected and detected |
| `external_power` | the DC supply is connected |
| `battery_percent` | battery charge, empty without a battery |
| `gnss_locked` | the GNSS receiver has a fix |

Whether a unit has the tracking generator or GNSS is known only after connecting, so `tg_enable`, `gnss_antenna_power`,
`gnss_system` and `gnss_locked` are always listed, with a description naming the option, and a unit without it logs and
ignores them. `listClockSources` and `listTimeSources` offer `gnss` once the connection has found it.

### Connecting and the keep-alive

Connecting takes about 4 s, so making the device does not connect: it checks the arguments and takes the model from the
search. What a host asks while it only probes the device (antennas, gains and ranges, rates, bandwidths, the gain mode,
the frequency range, the setting info and all RX setters) is answered without the hardware, so selecting the device in
SDR++ costs nothing. The first call that needs the hardware connects: `activateStream`, a sensor other than
`adc_overrange` and `reference_level_dbm`, `getHardwareTime`, anything about the tracking generator (including
`getNumChannels` for TX and `tg_enable`), or the clock or time source `gnss`. Settings made before are applied by the
first `activateStream`.

Closing the device stops the stream and the tracking generator and switches off the GNSS receiver and the external
reference, but the connection stays for 30 s. A new device for the same serial reuses it without the wait, and `find`
lists the held analyzer from memory, because searching while connected is not known to be safe. A device for another
serial disconnects the held one first, and quitting the host disconnects too, which can take up to 4 s. Meanwhile no
other process can open the analyzer: it gets "Failure to claim Tektronix USB interface" for up to 30 s.

The vendor library closes its USB handle with transfers in flight, and libusb prints "Device handle closed while
transfer was still being processed" at every disconnect. To keep that out of the log, the module sets `LIBUSB_DEBUG=0`
on Linux before the library loads, unless you set it yourself; this is process-wide, so other libusb users in the host
lose their libusb log too.

## Limits

The vendor API allows one analyzer per process, and a device counts as soon as it is made. It can have one RX stream
and, alongside it, one TX stream for the tracking generator.

The API wants the analyzer stopped for every setting change, so `setFrequency`, `setGain`, `setSampleRate`, the clock
source and the settings restart a running stream, and the samples in between are lost without a flag. On the RSA507A at
14 MS/s a frequency change takes about 0.6 s (the first up to 1.4 s), a rate change about 1.6 s and a gain change about
10 ms, while settings made before `activateStream` cost nothing extra.

Never run an alignment (`ALIGN_RunAlignment`) on a unit you use with the module: from Linux it shifted all levels by
about -5.6 dB until the USB cable was replugged. The module never calls it, so `alignment_needed` stays true, and a
script that shares the unit should not call it either. At 56 MS/s the vendor library once hung and ignored SIGTERM, and
the next start failed with "Failure to claim Tektronix USB interface" until the hung process was killed with `kill -9`,
so run scripts under `timeout -s KILL`.

Everything was tested on one RSA507A under Linux. Other models, Windows, the power convention of `CF32` and several
optional features are not verified; [rsa507a.md](rsa507a.md#not-verified) lists them.

## Troubleshooting

- `find` returns nothing: run `SoapySDRUtil --find=driver=rsa -v` and read the warning. It names a library that was not
  found (check the path and `SOAPY_RSA_API_LIBRARY`), a missing `libcyusb_shared.so` next to it, a missing symbol, or a
  refused API 2.x.
- "could not find module RSA_API.dll (or one of its dependencies)" on Windows has been reported when the other
  Tektronix DLLs, for example those of SignalVu-PC, are not found.
- "Failure to claim Tektronix USB interface": another process holds the analyzer, or a killed one still did. Wait 30 s
  or replug the cable.
- Levels about 5 dB low after a script ran an alignment: replug the USB cable.
