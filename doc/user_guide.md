# SoapyRSA user guide

SoapyRSA is a [SoapySDR](https://github.com/pothosware/SoapySDR) module (driver key `rsa`) that makes a Tektronix RSA507A
(and the other RSA500A/600A and RSA306 analyzers that the RSA API supports) an RX SDR for GQRX, GNU Radio, SDR++,
`SoapySDRUtil`, Python and the like. This guide covers installing it, pointing it at the Tektronix library, using it from
the common hosts, and what each Soapy call and setting does. Measured numbers are in [rsa507a.md](rsa507a.md), the build
is in [development/building_and_testing.md](development/building_and_testing.md).

The driver exposes one RX channel (antenna `RF`) and, when the unit has the option, one TX channel (antenna `TG`, the
tracking generator). Tuning range 9 kHz up to 7.5 GHz for the RSA507A; the limit follows the model name: RSA306 6.2 GHz,
RSA503A/505A 3 GHz, RSA513A 13.6 GHz, RSA518A 18 GHz. Sample rates are 56 MS/s / 2^N (N 0 to 12) with a bandwidth of 5/7
of the rate (40 MHz at 56 MS/s).

## The Tektronix library

The module does not ship the Tektronix RSA API (it is not redistributable) and does not link it. It opens the library at
run time (`dlopen` on Linux, `LoadLibraryExW` on Windows) by a path that is decided in this order:

1. the device argument `rsa_library=<path>`. The library is loaded once per process, so only the first `find` or `make`
   of the process counts;
2. the environment variable `SOAPY_RSA_API_LIBRARY`;
3. the path found when the module was configured (`RSA_API_LIBRARY`, see below), compiled in as the default.

A missing or unusable library makes `find` return nothing (one warning in the log); it never crashes the host.

Why it is not linked: the library exports about 900 boost symbols that clash with host applications (libuhd and others).
On Linux it is opened with `RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND` so that it keeps its own. It leaves the `cyusb`
symbols undefined, so the module first loads `libstdc++.so.6` and `libusb-1.0.so.0` (global) and `libcyusb_shared.so`
from the same directory as the library. On Windows none of that is needed: the DLL directory is searched for its
dependencies and no preloads are done.

### API versions

- Linux: RSA API **1.0.0014** is the one that works. **API 2.0.0096 is refused** (the module reads
  `DEVICE_GetAPIVersion` and accepts `1.x` only), because it delivers every IQ block twice: 2.03 times the reported rate,
  with `XFER_DISCONTINUITY` on each block.
- Windows: any version is accepted and logged at INFO. This is **unverified**: no Windows API version has been run
  against the module; the rule will be decided when one has.

### Default install locations

The configure step searches these (see [building](development/building_and_testing.md#finding-the-tektronix-library) for
the cache variables). The module itself uses only the path that was found, or the override.

- Linux: the SDK archives (`RSA_API-1.0.0014`, `RSA_API-2.0.0096`) keep `RSA_API.h`, `libRSA_API.so` and
  `libcyusb_shared.so` in one folder, and their `README_Install.txt` names no install directory (it asks for the cyusb
  config in `/etc`, the `plugdev` group and a udev rule, and runs the examples with `LD_LIBRARY_PATH` set to the SDK
  folder). The convention used here: header in `/usr/local/include`, both libraries in `/usr/local/lib` (or a
  `rsa_api*` subfolder), also `/opt/Tektronix/RSA_API`, `/opt/tektronix`, `/opt/rsa_api`, `/usr`. The `.so` files can be
  left in the SDK folder: set `RSA_API_ROOT` to it.
- Windows: the "RSA API for Windows" installer puts the SDK in `C:\Tektronix\RSA_API`: header `include\RSA_API.h`, DLL
  `lib\x64\RSA_API.dll` (and `lib\x86\RSA_API.dll`), import library `RSA_API.lib`. Confirmed from Tektronix's own
  examples in the GitHub repository `tektronix/RSA_API` (the C++ example includes `C:/Tektronix/RSA_API/include/RSA_API.h`,
  the Python example loads `C:\Tektronix\RSA_API\lib\x64\RSA_API.dll`). Not tried on a Windows machine for this module.
  A load failure "could not find module RSA_API.dll (or one of its dependencies)" has been reported by users when the
  other Tektronix DLLs (for example from SignalVu-PC) are not found.

### USB access on Linux

The RSA needs a USB 3 port, the udev rule of the SDK (`ATTR{idVendor}=="0699"`, see its `README_Install.txt`) and nobody
else holding it. The SDK writes a `Tektronix/` calibration cache directory into the current directory of the process.

## Installing the module

Build and install as in [building](development/building_and_testing.md). `cmake --install` puts the module into the
module directory of SoapySDR under the install prefix (as `SOAPY_SDR_MODULE_UTIL` does):

- Linux: `<prefix>/lib/SoapySDR/modules0.8/librsaSupport.so` (the directory name carries the SoapySDR ABI version, and
  `lib64` or a multiarch name when SoapySDR uses one);
- Windows: `<prefix>/lib/SoapySDR/modules0.8/rsaSupport.dll` (`librsaSupport.dll` with MinGW).

The documentation goes to `<prefix>/share/doc/SoapyRSA`.

SoapySDR finds modules in its own module directory and in the directories of `SOAPY_SDR_PLUGIN_PATH` (a list separated
by `:` on Linux and `;` on Windows). To use a module that is not installed into SoapySDR's own prefix:

    SOAPY_SDR_PLUGIN_PATH=/home/me/soapyrsa/lib/SoapySDR/modules0.8 SoapySDRUtil --find

`SoapySDRUtil --info` lists the module directories and the loaded modules.

## Using it

Device arguments (all optional):

- `serial=B010676`: the analyzer to open (default: the first found);
- `ref_clock=internal|external`: the clock source at open (an alias of the clock source setting);
- `preamp=true|false`: the RF preamp (`auto`, `on`, `off` of earlier versions are accepted: `on` and `auto` mean `true`);
- `rsa_library=<path>`: the vendor library, see above.

### SoapySDRUtil

    SoapySDRUtil --find=driver=rsa
    SoapySDRUtil --probe=driver=rsa
    SoapySDRUtil --args=driver=rsa --rate=14e6 --direction=RX --channels=0

`--find` lists the analyzers from the search without connecting. `--probe` answers from static knowledge, so it is fast.
`--rate` streams for a few seconds, which connects (about 4 s the first time).

### GQRX

Set the device string to `driver=rsa` (add `,serial=...` or `,rsa_library=...` when needed). Pick a sample rate from the
list (56e6 / 2^N; 14 MS/s is a good start). GQRX shows the gain elements `REF` and `ATT` as sliders. Its automatic-gain
control, where it offers one, is the Soapy gain mode (the AGC below).

### GNU Radio (gr-soapy)

Use a `soapy: Source` block (GNU Radio 3.10 and later) with the device argument `driver=rsa`, the sample rate and the
frequency. The format is `CF32` (or `CS16`). Settings go in the block's "Settings" and "Device arguments" fields, for
example `preamp=true`. Overflows are reported by `readStream` as `SOAPY_SDR_OVERFLOW`.

### SDR++

SDR++ needs a build with the `soapy_source` module (`OPT_BUILD_SOAPY_SOURCE=ON`). Stock SDR++ works with the module, but
it ignores the boolean settings and does not know that the AGC owns the gains. A patched SDR++ on the branch
`soapy-settings-agc` (repository `~/Dokumenty/priv/SDRPlusPlus`, only `source_modules/soapy_source/src/main.cpp`) adds:

- boolean device settings (`SOAPY_SDR_ARG_INFO_BOOL` from `getSettingInfo`) as checkboxes: `preamp`, `att_auto`,
  `tg_enable`, `gnss_antenna_power` here. They are written when the source starts and when they change, and saved per
  device;
- gains greyed out while the Soapy AGC (gain mode automatic) is on, because the device sets the gains itself;
- the `x_auto` convention: a bool setting named `<element>_auto` in lower case belongs to the gain element `<ELEMENT>`;
  while it is checked that gain slider is greyed out (here `att_auto` and the `ATT` element);
- SoapySDR and module log messages go through SDR++'s `flog` instead of the SoapySDR default to stderr;
- the frequency starts at 0 instead of uninitialized (stock SDR++ 1.2 called `setFrequency` with garbage before the first
  tune; the module clamps and ignores non-numbers in any case).

### Python

    import SoapySDR
    from SoapySDR import SOAPY_SDR_RX, SOAPY_SDR_CS16

    sdr = SoapySDR.Device(dict(driver="rsa"))
    sdr.setSampleRate(SOAPY_SDR_RX, 0, 14e6)
    sdr.setFrequency(SOAPY_SDR_RX, 0, 2.427e9)
    stream = sdr.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16)
    sdr.activateStream(stream)

When the module is loaded by a Python host that loads extension modules `RTLD_LOCAL`, the module preloads `libstdc++`
itself. Run long scripts under `timeout -s KILL` (see the limits).

## Mapping of the Soapy API

- **Sample rate.** The nearest of 56e6 / 2^N; a warning is logged when it was not exact.
- **Bandwidth.** Not a setting: the API ties it to the rate (5/7 of it). `listBandwidths` is empty (SDR++ hides its
  selector), `setBandwidth` is ignored, `getBandwidth` gives 5/7 of the rate. A narrower bandwidth comes with a lower rate.
- **Gain `REF`** (0 to 160 dB). Headroom under the highest reference level: reference level = +30 dBm - gain (default gain
  60 = -30 dBm). Gain mode automatic (AGC, `setGainMode`): +10 dB reference level at once when a block peaks over
  -1 dBFS or the ADC is over range; after 0.25 s with the peak under -16 dBFS one step down that puts the peak at
  -10 dBFS (3 to 30 dB), never under -50 dBm. Each step restarts the stream (about 10 ms).
- **Gain `ATT`** (-51 to 0 dB, step 1). The RF attenuator as a negative gain (gain = -attenuation, so a slider moved up
  means less attenuation). Applied only with the setting `att_auto` false; with `att_auto` true (default) the value is
  kept, the analyzer picks the attenuator for the reference level, and `getGain` reads back its choice. `REF` and the AGC
  do not touch it.
- **The AGC owns the gains.** While the gain mode is automatic, `setGain` (overall and any element) is ignored, logged
  once per AGC session: hosts like SDR++ keep their sliders live and must not fight the AGC. A host that sets every
  element right after turning the AGC off (SDR++ does) gets its manual values back.
- **Clock source.** `internal`, `external` (10 MHz input), `gnss` only when `GNSS_GetHwInstalled` says so. The setting
  `ref_clock` is the same thing. A source without signal (the API: "Local oscillator did not achieve lock") is logged
  and the module stays on the previous one.
- **GNSS hardware only.** Settings `gnss_antenna_power` (`true`/`false`, DC bias of the antenna input, off by default) and
  `gnss_system` (`gps+glonass` default, `gps+beidou`, `gps`, `glonass`, `beidou`); time source `gnss`
  (`CONFIG_SetEnableGnssTimeRefAlign`; `internal` is the default). The receiver is switched on (`GNSS_SetEnable`) only when
  one of these or the clock source `gnss` is used.
- **Hardware time.** `hasHardwareTime` is true; `getHardwareTime` is the 112 MHz timestamp counter
  (`REFTIME_GetCurrentTime`) in ns, the clock of the `timeNs` of `readStream`. No `setHardwareTime`:
  `REFTIME_SetReferenceTime` only maps the counter to wall time, it cannot set it.
- **Sensors** (read only): `over_temperature`, `warmed_up`, `alignment_needed` (the module never runs an alignment),
  `adc_overrange` (last block), `reference_level_dbm`, `ref_locked` (external reference selected and a frequency
  detected), `external_power`, `battery_percent` (empty without battery), `gnss_locked` (GNSS hardware only). A failed API
  call gives `error: ...`, never an exception.
- **Setting `preamp`** (bool, label "RF preamp"). `true` (default): the RF preamp is used at reference level <= -10 dBm
  (gain >= 40), where it lowers the noise floor by up to 19 dB (-65 to -82 dBm per 2 MHz at 2.4 GHz); `false`: always off.
  There is no forced-on mode. `writeSetting` also takes `auto`/`on` (= true) and `off` (= false); `readSetting` gives
  `true`/`false`.
- **Setting `att_auto`** (bool, default true, "Auto attenuation"). The analyzer picks the attenuator; false: `ATT` sets it.
- **TX: tracking generator.** Only when `TRKGEN_GetHwInstalled` is true at open (otherwise 0 TX channels). One channel,
  antenna `TG`, formats `CF32`/`CS16`. The output is a CW at the centre frequency of the analyzer: the generator tracks
  it, so TX `getFrequency` is the shared RX centre and TX `setFrequency` sets that centre too (retuning RX, logged). Gain
  element `TG` = output level in dBm, -43 to -3 (the RSA500A data sheet; the header gives no range, and the API clamps
  below -43 and accepts higher values), read back from what was set. `activateStream` switches the output on
  (`TRKGEN_SetEnable(true)`), `deactivateStream`/`closeStream` off; `writeStream` discards the samples, returns
  `numElems` and sleeps to the TX sample rate (`setSampleRate` on TX only sets that pacing, default 1 MS/s). The setting
  `tg_enable` (bool, "Tracking generator output") does the same for hosts without a TX stream (SDR++); the output is on
  while the setting is true or the TX stream is active. Off at open and at close, never on by default.
- **Formats.** `CS16` (native, the int16 of the API) and `CF32`.
- **CF32 scale.** `|x| = 1` is a signal at the reference level (volts into 50 ohm over the volts of the reference level);
  dBm = 20 log10 |x| + reference level (up to the convention of power, peak or RMS, see the limits).
- **CS16 scale.** Raw counts; the full scale reported by `getNativeStreamFormat` is the count of a signal at the reference
  level once a block has been read (32768 before).
- **`readStream`.** `SOAPY_SDR_HAS_TIME` with the 112 MHz hardware timestamp of the first returned sample;
  `SOAPY_SDR_OVERFLOW` (no samples) ahead of a block that follows lost samples; `SOAPY_SDR_TIMEOUT` after `timeoutUs`.
- **`activateStream`.** No flags (no timed start, no burst).

## Connect and keep-alive

- **Lazy connect.** `DEVICE_Connect` takes about 4 s, so `make` does not call it: it validates the arguments and takes the
  model from the search (`type`). The first call that needs the hardware connects: `activateStream`, `readSensor` (except
  `adc_overrange`, `reference_level_dbm`), `getHardwareTime`, the tracking generator (`getNumChannels(TX)`, TX antennas,
  gains and streams, `tg_enable`), clock or time source `gnss`. Antennas, gains and ranges, rates, bandwidths, gain mode,
  frequency range, setting info and all setters of RX settings answer from static knowledge, so a host that only probes a
  device (SDR++ at selection) costs nothing. Settings set before the connection are applied by the first
  `activateStream`.
- **Optional hardware** (tracking generator, GNSS) is only known after the connection. The settings `tg_enable`,
  `gnss_antenna_power`, `gnss_system` and the sensor `gnss_locked` are always listed (the description says which option
  they need); on a unit without the option they are logged and ignored. `listClockSources` and `listTimeSources` offer
  `gnss` only once the connection told the unit has it.
- **Keep-alive.** When the device is destroyed the stream and the tracking generator stop (and the GNSS receiver and
  external reference are switched off), but the connection stays for 30 s. A new device of the same serial within that
  time reuses it with no connect (and `find` lists it from memory: searching while connected is not known to be safe).
  After the idle time a background thread disconnects; so does the process exit (a static destructor that joins the
  thread, so a quit takes up to the first disconnect, 4 s). A `make` of another serial disconnects the held one first.
  While it is held, no other process can open the analyzer (a second process says "Failure to claim Tektronix USB
  interface" for up to 30 s).
- **libusb log.** The vendor library prints `libusb: error [do_close] Device handle closed while transfer was still being
  processed` at each disconnect. On Linux the module sets `LIBUSB_DEBUG=0` (unless the user set it) before the library
  loads. This is process-wide: other libusb users in the same host lose their libusb log too.

## Limits

- **One device per process** (the API allows one; a device that is not connected yet counts), one open stream: the RX
  channel plus the tracking generator as TX.
- **Retune restarts the stream.** The API wants the device stopped for every setting, so `setFrequency`, `setGain` (any
  element), `setSampleRate`, the clock source and the settings stop and restart the stream when it runs (the samples in
  between are lost, not flagged). Measured on the RSA507A (14 MS/s, 5 retunes each, set call until the first samples):
  frequency about 0.6 s (the first one up to 1.4 s), sample rate about 1.6 s, gain about 10 ms. Settings made before
  `activateStream` cost nothing extra.
- `IQSTREAM_GetIQData` does not block: the reader polls every 200 us until samples or the timeout.
- **Never `ALIGN_RunAlignment`** (from Linux it shifted the levels by about -5.6 dB until the cable was replugged): the
  module does not call it, and neither should a script that shares the unit.
- One hang at 56 MS/s was seen with this API that ignored SIGTERM; the next start then says "Failure to claim Tektronix
  USB interface" until the process is killed with `kill -9`. Use `timeout -s KILL` in scripts.
- Tracking generator: no samples are transmitted, only a CW at the centre frequency; the level can only be set while the
  generator is enabled (the module enables, then sets the level). Enable and level change while the IQ stream runs and
  survive `DEVICE_Stop`/`DEVICE_Run`, so TG changes do not restart RX. The RF output was not looped back to the input, so
  its level and frequency were not measured.
- **Not verified:** the power convention of `scaleFactor` (peak or RMS, a possible 3 dB offset), a real external reference
  (`ref_locked` true), `gnss` as the clock source and `gnss_antenna_power` (no antenna was connected),
  `external_power`/`battery_percent` (`POWER_GetStatus` fails with 3502 "not available" on this unit, the sensors say
  so), `getHardwareTime` against the stream timestamps, rates below 14 MS/s, RSA models other than the RSA507A, and
  everything on Windows.

## Troubleshooting

- `find` returns nothing: run `SoapySDRUtil --find=driver=rsa -v` and read the warning:
  library not found (check the path, `SOAPY_RSA_API_LIBRARY`), `libcyusb_shared.so` missing next to it, a symbol missing,
  or API 2.x refused.
- "Failure to claim Tektronix USB interface": another process holds the analyzer, or a killed process did; wait 30 s or
  replug.
- Levels about 5 dB low after a script that ran an alignment: replug the USB cable.
