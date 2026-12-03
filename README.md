# SoapyRSA

A [SoapySDR](https://github.com/pothosware/SoapySDR) module that makes the Tektronix RSA507A (and the other RSA500A/RSA306 analyzers that
the RSA API 1.0.0014 supports) an RX SDR for GQRX, GNU Radio, SDR++ (soapy_source), `SoapySDRUtil` and the like. Licence: BSL-1.0.

The driver key is `rsa`. One RX channel, antenna `RF` (and one TX channel, antenna `TG`, the tracking generator, when the unit has one), 9 kHz up to 7.5 GHz (RSA507A; the limit follows the model name: RSA306 6.2 GHz,
RSA503A/505A 3 GHz, RSA513A 13.6 GHz, RSA518A 18 GHz), sample rates 56 MS/s / 2^N (N 0..12) with a bandwidth of 5/7 of the rate (40 MHz at 56 MS/s).

## Build

Needs SoapySDR 0.8 development files (`libsoapysdr-dev`), a C++23 compiler and CMake 3.20. The Tektronix SDK is not redistributable and is not in this
repository: install RSA API **1.0.0014** yourself. **Do not use 2.0.0096**: it delivers every IQ block twice. The module refuses any 2.x.

```sh
cmake -S . -B build -DRSA_API_INCLUDE_DIR=/usr/local/include -DRSA_API_LIBRARY=/usr/local/lib/libRSA_API.so   # these are the defaults
cmake --build build
ctest --test-dir build            # unit tests against a fake of the API, no hardware
```

`libcyusb_shared.so` must lie next to `libRSA_API.so`. The library is **not linked**: the module opens it with
`dlopen(RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND)` by the configured path, because it exports about 900 boost symbols that clash with host
applications (libuhd and others). A missing library makes `find` return nothing (one warning), not crash the host. The vendor header is only
needed at build time.

Without installing: `SOAPY_SDR_PLUGIN_PATH=$PWD/build SoapySDRUtil --find=driver=rsa`. Or `cmake --install build` into the SoapySDR module directory.

The RSA needs a USB 3 port, the udev rule of the SDK (`ATTR{idVendor}=="0699"`), and nobody else holding it. The SDK writes a `Tektronix/` cache directory into the
current directory.

## Use

```sh
SoapySDRUtil --find=driver=rsa
SoapySDRUtil --probe=driver=rsa
SoapySDRUtil --args=driver=rsa --rate=14e6 --direction=RX --channels=0
gqrx          # device string: driver=rsa
```

Device arguments: `serial=B010676` (default: the first found), `ref_clock=internal|external` (alias of the clock source), `preamp=true|false` (`auto`, `on`, `off` of earlier versions are accepted; `on` and `auto` mean `true`).

| Soapy | Mapping |
| --- | --- |
| Sample rate | the nearest of 56e6 / 2^N (a warning when it was not exact) |
| Bandwidth | not a setting: the API ties it to the rate (5/7 of it). `listBandwidths` is empty (SDR++ hides its selector), `setBandwidth` is ignored, `getBandwidth` gives 5/7 of the rate; a narrower bandwidth comes with a lower rate |
| Gain `REF` (0..160 dB) | headroom under the highest reference level: reference level = +30 dBm - gain (default gain 60 = -30 dBm). Gain mode automatic (AGC, `setGainMode`): +10 dB reference level at once when a block peaks over -1 dBFS or the ADC is over range, after 0.25 s with the peak under -16 dBFS one step down that puts the peak at -10 dBFS (3..30 dB), never under -50 dBm; each step restarts the stream (about 10 ms) |
| Gain `ATT` (-51..0 dB, step 1) | the RF attenuator as a negative gain (gain = -attenuation, so a slider moved up means less attenuation). Applied only with the setting `att_auto` false; with `att_auto` true (default) the value is kept, the analyser picks the attenuator for the reference level, and `getGain` reads back its choice. `REF` and the AGC do not touch it |
| AGC owns the gains | while the gain mode is automatic, `setGain` (overall and any element) is ignored, logged once per AGC session: hosts like SDR++ keep their sliders live and must not fight the AGC. A host that sets every element right after turning the AGC off (SDR++ does) gets its manual values back |
| Clock source | `internal`, `external` (10 MHz input), `gnss` only when `GNSS_GetHwInstalled` says so. The setting `ref_clock` is the same thing. A source without signal (the API: "Local oscillator did not achieve lock") is logged and the module stays on the previous one |
| GNSS hardware only | settings `gnss_antenna_power` (`true`/`false`, DC bias of the antenna input, off by default) and `gnss_system` (`gps+glonass` default, `gps+beidou`, `gps`, `glonass`, `beidou`); time source `gnss` (`CONFIG_SetEnableGnssTimeRefAlign`; `internal` is the default). The receiver is switched on (`GNSS_SetEnable`) only when one of these or the clock source `gnss` is used |
| Hardware time | `hasHardwareTime` is true; `getHardwareTime` is the 112 MHz timestamp counter (`REFTIME_GetCurrentTime`) in ns, the clock of the `timeNs` of `readStream`. No `setHardwareTime`: `REFTIME_SetReferenceTime` only maps the counter to wall time, it cannot set it |
| Sensors | read only: `over_temperature`, `warmed_up`, `alignment_needed` (read only: the module never runs an alignment), `adc_overrange` (last block), `reference_level_dbm`, `ref_locked` (external reference selected and a frequency detected), `external_power`, `battery_percent` (empty without battery), `gnss_locked` (GNSS hardware only). A failed API call gives `error: ...`, never an exception |
| Setting `preamp` (bool, label "RF preamp") | `true` (default): the RF preamp is used at reference level <= -10 dBm (gain >= 40), where it lowers the noise floor by up to 19 dB (-65 to -82 dBm per 2 MHz at 2.4 GHz); `false`: always off. There is no forced-on mode. `writeSetting` also takes `auto`/`on` (= true) and `off` (= false); `readSetting` gives `true`/`false` |
| Setting `att_auto` (bool, default true) | "Auto attenuation": the analyser picks the attenuator; false: `ATT` sets it. The patched SDR++ greys `ATT` out while it is on (convention: a bool setting `<element>_auto` in lower case belongs to the gain element) |
| TX: tracking generator | only when `TRKGEN_GetHwInstalled` is true at open (otherwise 0 TX channels). One channel, antenna `TG`, formats `CF32`/`CS16`. The output is a **CW at the centre frequency** of the analyzer: the generator tracks it, so TX `getFrequency` is the shared RX centre and TX `setFrequency` sets that centre too (retuning RX, logged). Gain element `TG` = output level in dBm, -43..-3 (the RSA500A data sheet; the header gives no range, and the API clamps below -43 and accepts higher values), read back from what was set. `activateStream` switches the output on (`TRKGEN_SetEnable(true)`), `deactivateStream`/`closeStream` off; `writeStream` discards the samples, returns `numElems` and sleeps to the TX sample rate (`setSampleRate` on TX only sets that pacing, default 1 MS/s). Setting `tg_enable` (bool, "Tracking generator output") does the same for hosts without a TX stream (SDR++); the output is on while the setting is true or the TX stream active. Off at open and at close, never on by default |
| Formats | `CS16` (native, the int16 of the API) and `CF32` |
| CF32 scale | `|x| = 1` is a signal at the reference level (volts into 50 ohm over the volts of the reference level); dBm = 20 log10 |x| + reference level (up to the convention of power: peak or RMS, see below) |
| CS16 scale | raw counts; the full scale reported by `getNativeStreamFormat` is the count of a signal at the reference level once a block has been read (32768 before) |
| `readStream` | `SOAPY_SDR_HAS_TIME` with the 112 MHz hardware timestamp of the first returned sample; `SOAPY_SDR_OVERFLOW` (no samples) ahead of a block that follows lost samples; `SOAPY_SDR_TIMEOUT` after `timeoutUs` |
| `activateStream` | no flags (no timed start, no burst) |

## Connect and keep-alive

- **Lazy connect.** `DEVICE_Connect` takes about 4 s, so `make` does not call it: it validates the arguments and takes the model from the search (`type`). The first call that needs the hardware connects: `activateStream`, `readSensor` (except `adc_overrange`, `reference_level_dbm`), `getHardwareTime`, the tracking generator (`getNumChannels(TX)`, TX antennas, gains and streams, `tg_enable`), clock or time source `gnss`. Antennas, gains and ranges, rates, bandwidths, gain mode, frequency range, setting info and all setters of RX settings answer from static knowledge, so a host that only probes a device (SDR++ at selection) costs nothing. Settings set before the connection are applied by the first `activateStream`.
- **Optional hardware** (tracking generator, GNSS) is only known after the connection. The settings `tg_enable`, `gnss_antenna_power`, `gnss_system` and the sensor `gnss_locked` are always listed (the description says which option they need); on a unit without the option they are logged and ignored. `listClockSources` and `listTimeSources` offer `gnss` only once the connection told the unit has it.
- **Keep-alive.** When the device is destroyed the stream and the tracking generator stop (and the GNSS receiver and external reference are switched off), but the connection stays for 30 s (`kKeepAlive`). A new device of the same serial within that time reuses it with no connect (and `find` lists it from memory: searching while connected is not known to be safe). After the idle time a background thread disconnects; so does the process exit (static destructor, which joins the thread, so a quit takes up to the first disconnect, 4 s). A `make` of another serial disconnects the held one first. While it is held, no other process can open the analyzer (a second process says "Failure to claim Tektronix USB interface" for up to 30 s).
- **libusb log.** The vendor library prints `libusb: error [do_close] Device handle closed while transfer was still being processed` at each disconnect. The module sets `LIBUSB_DEBUG=0` (unless the user set it) before the library loads. This is process-wide: other libusb users in the same host lose their libusb log too.

## Limits

- **RX channel plus the tracking generator as TX, one device per process** (the API allows one; a device that is not connected yet counts), one open stream.
- **Retune restarts the stream.** The API wants the device stopped for every setting, so `setFrequency`, `setGain` (any element), `setSampleRate`, the clock source and the settings stop
  and restart the stream when it runs (the samples in between are lost, not flagged). Measured on the RSA507A (14 MS/s, 5 retunes each, set call until the first
  samples): frequency about 0.6 s (the first one up to 1.4 s), sample rate about 1.6 s, gain about 10 ms. Settings made before
  `activateStream` cost nothing extra.
- `IQSTREAM_GetIQData` does not block: the reader polls every 200 us until samples or the timeout.
- Never `ALIGN_RunAlignment` (it shifted the levels by about -5.6 dB until the cable was replugged): the module does not call it.
- One hang at 56 MS/s was seen with this API that ignored SIGTERM; the next start then says "Failure to claim Tektronix USB interface" until the process is killed
  with `kill -9`. Use `timeout -s KILL` in scripts.
- Tracking generator: no samples are transmitted, only a CW at the centre frequency; the level can only be set while the generator is enabled (the module enables, then sets the level). Enable and level change while the IQ stream runs and survive `DEVICE_Stop`/`DEVICE_Run`, so TG changes do not restart RX. The RF output was not looped back to the input, so its level and frequency were not measured.
- Not verified: the power convention of `scaleFactor` (peak or RMS, a possible 3 dB offset), a real external reference (`ref_locked` true), `gnss` as the clock source and `gnss_antenna_power` (no antenna was connected), `external_power`/`battery_percent` (`POWER_GetStatus` fails with 3502 "not available" on this unit, the sensors say so), `getHardwareTime` against the stream timestamps, rates below 14 MS/s,
  RSA models other than the RSA507A.

## Verified on the RSA507A B010676 (USB 3, API 1.0.0014, 2026-12-03)

- `SoapySDRUtil --find`, `--probe`, `--rate=14e6` (30 s, 13.999 MS/s, no overflow).
- 30 s of `readStream` from Python (CS16): 14 MS/s delivers 13.9988 MS/s by wall time and 14.0000 by the hardware timestamps, 56 MS/s 55.9964 and 56.0000;
  no overflow and no timeout; the longest gap between two reads 8.3 ms and 5.2 ms.
- CF32 level at 2427 MHz, 56 MS/s, gain 60 (reference level -30 dBm), median noise in 2 MHz: -82.9 dBm with the preamp (`auto`), -63.4 dBm with `preamp=off`.
- Tracking generator on the RSA507A B010676 (API calls, 2026-12-03): `TRKGEN_SetEnable`/`SetOutputLevel` succeed with the IQ stream running and RX keeps delivering blocks; `SetOutputLevel` fails (3004) while the generator is disabled; the level reads back as set (-43..-3 tested).
- Gain elements at 2427 MHz, 14 MS/s, CF32, reference level -30 dBm (REF 60), noise in 2 MHz from a plain FFT estimate (not the median of the line above, so
  not comparable with it): preamp on -77.5 dBm with `ATT` 0, -75.0 with `ATT` 20; preamp off -72.8 with `ATT` 0, -55.4 with `ATT` 20. The read-back of `ATT` follows the setting (since the ATT sign change the element is -20 for 20 dB). Re-checked with `ATT` 0 and -20 (14 MS/s, CF32, REF 60): the noise median rises by 1 to 1.5 dB with the attenuation. Each change restarts the stream (5 to 30 ms).
- `getHardwareTime` advances with real time (50.2 ms per 50 ms sleep) and shares the epoch of the `readStream` timestamps (the stream lags it by the unread blocks).
  Sensors on the unit: over_temperature false, warmed_up false, alignment_needed true (never run), gnss_locked false (no antenna).
  GNSS enable, system `gps` and time source `gnss` switched at run time without error.
- AGC settling (0.25 s window, one-step release): from gain 100 it reaches its final level (gain 50) in 0.1 s, from gain 0 in about 0.5 s (two steps).

## Layout

`src/rsa_api.*` loads the library and resolves the functions, `src/rsa_device.*` is the device, `src/module.cpp` registers it. `test/fake_rsa` is a
stand-in for the API (its own header with the declarations used here; the vendor header is not needed) that feeds a synthetic signal.
