# SoapyRSA

A [SoapySDR](https://github.com/pothosware/SoapySDR) module that makes the Tektronix RSA507A (and the other RSA500A/RSA306 analyzers that
the RSA API 1.0.0014 supports) an RX SDR for GQRX, GNU Radio, SDR++ (soapy_source), `SoapySDRUtil` and the like. Licence: BSL-1.0.

The driver key is `rsa`. One RX channel, antenna `RF`, 9 kHz up to 7.5 GHz (RSA507A; the limit follows the model name: RSA306 6.2 GHz,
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

Device arguments: `serial=B010676` (default: the first found), `ref_clock=internal|external`, `preamp=auto|on|off`.

| Soapy | Mapping |
| --- | --- |
| Sample rate | the nearest of 56e6 / 2^N (a warning when it was not exact) |
| Bandwidth | not a setting: the API ties it to the rate (5/7 of it). `listBandwidths` is empty (SDR++ hides its selector), `setBandwidth` is ignored, `getBandwidth` gives 5/7 of the rate; a narrower bandwidth comes with a lower rate |
| Gain `REF` (0..160 dB) | headroom under the highest reference level: reference level = +30 dBm - gain (default gain 60 = -30 dBm). Gain mode automatic (AGC, `setGainMode`): +10 dB reference level at once when a block peaks over -1 dBFS or the ADC is over range, -6 dB after 1 s with the peak under -16 dBFS, never under -50 dBm; each step restarts the stream (about 10 ms). On the bench (2.4 GHz, peaks of about -30 dBm) it settles at -18 to -20 dBm from either end |
| Setting `preamp` | `auto` (default): RF preamp on at reference level <= -10 dBm (gain >= 40), where it lowers the noise floor by up to 19 dB (-65 to -82 dBm per 2 MHz at 2.4 GHz); `on`, `off` |
| Setting `ref_clock` | `internal` or `external` (10 MHz input) |
| Formats | `CS16` (native, the int16 of the API) and `CF32` |
| CF32 scale | `|x| = 1` is a signal at the reference level (volts into 50 ohm over the volts of the reference level); dBm = 20 log10 |x| + reference level (up to the convention of power: peak or RMS, see below) |
| CS16 scale | raw counts; the full scale reported by `getNativeStreamFormat` is the count of a signal at the reference level once a block has been read (32768 before) |
| `readStream` | `SOAPY_SDR_HAS_TIME` with the 112 MHz hardware timestamp of the first returned sample; `SOAPY_SDR_OVERFLOW` (no samples) ahead of a block that follows lost samples; `SOAPY_SDR_TIMEOUT` after `timeoutUs` |
| `activateStream` | no flags (no timed start, no burst) |

## Limits

- **RX only, one channel, one device per process** (the API allows one), one open stream.
- **Retune restarts the stream.** The API wants the device stopped for every setting, so `setFrequency`, `setGain`, `setSampleRate` and the settings stop
  and restart the stream when it runs (the samples in between are lost, not flagged). Measured on the RSA507A (14 MS/s, 5 retunes each, set call until the first
  samples): frequency about 0.6 s (the first one up to 1.4 s), sample rate about 1.6 s, gain about 10 ms. Settings made before
  `activateStream` cost nothing extra.
- `IQSTREAM_GetIQData` does not block: the reader polls every 200 us until samples or the timeout.
- Never `ALIGN_RunAlignment` (it shifted the levels by about -5.6 dB until the cable was replugged): the module does not call it.
- One hang at 56 MS/s was seen with this API that ignored SIGTERM; the next start then says "Failure to claim Tektronix USB interface" until the process is killed
  with `kill -9`. Use `timeout -s KILL` in scripts.
- Not verified: the power convention of `scaleFactor` (peak or RMS, a possible 3 dB offset), `ref_clock=external`, rates below 14 MS/s,
  RSA models other than the RSA507A.

## Verified on the RSA507A B010676 (USB 3, API 1.0.0014, 2026-12-03)

- `SoapySDRUtil --find`, `--probe`, `--rate=14e6` (30 s, 13.999 MS/s, no overflow).
- 30 s of `readStream` from Python (CS16): 14 MS/s delivers 13.9988 MS/s by wall time and 14.0000 by the hardware timestamps, 56 MS/s 55.9964 and 56.0000;
  no overflow and no timeout; the longest gap between two reads 8.3 ms and 5.2 ms.
- CF32 level at 2427 MHz, 56 MS/s, gain 60 (reference level -30 dBm), median noise in 2 MHz: -82.9 dBm with the preamp (`auto`), -63.4 dBm with `preamp=off`.

## Layout

`src/rsa_api.*` loads the library and resolves the functions, `src/rsa_device.*` is the device, `src/module.cpp` registers it. `test/fake_rsa` is a
stand-in for the API (its own header with the declarations used here; the vendor header is not needed) that feeds a synthetic signal.
