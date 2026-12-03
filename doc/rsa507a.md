# RSA507A measurements

The module relies on several things that the hardware and the vendor library do but their documentation does not say.
They were found and measured on an RSA507A, serial B010676, on USB 3 with RSA API 1.0.0014 under Linux, on 2026-12-03.
How the module behaves as a result is in the [user guide](user_guide.md).

## The vendor library

RSA API 1.0.0014 is the only version that streams correctly on Linux. Version 2.0.0096 delivers every IQ block twice,
at 2.03 times the reported rate and with `XFER_DISCONTINUITY` set on each block, so the module refuses it.

`ALIGN_RunAlignment` run from Linux shifted the levels by about -5.6 dB until the USB cable was replugged. After
connecting, the module therefore calls `CONFIG_Preset` and nothing of the alignment.

Connecting costs about 4 s, and the first disconnect about 4 s as well (the next one 0.2 s later). The library
closes its USB handle with transfers still in flight, which libusb reports as `do_close` errors. `IQSTREAM_GetIQData`
returns at once when no data is ready, so the module polls it every 200 us, and every setting change needs the device
stopped, so the module restarts a running stream.

For the tracking generator the vendor header gives no level range, while the RSA500A data sheet gives -43 to -3 dBm.
`TRKGEN_SetOutputLevel` fails with error 3004 while the generator is disabled, and both the enable and the level survive
`DEVICE_Stop` and `DEVICE_Run`. `POWER_GetStatus` fails with 3502, "not available", on this unit.

## RF levels and noise

At 2427 MHz, 56 MS/s and gain 60 (reference level -30 dBm), the median noise in `CF32` was -82.9 dBm per 2 MHz with the
preamp and -63.4 dBm without it. In general the preamp lowers the noise floor by up to 19 dB at 2.4 GHz, from -65 to
-82 dBm per 2 MHz. With the preamp, the noise floor stops falling below a reference level of -50 dBm: it measured
-82.5 dBm per 2 MHz at -30 dBm and -84 dBm at both -40 and -50 dBm, which is why the AGC never goes lower.

The gain elements were compared at 2427 MHz, 14 MS/s, `CF32` and reference level -30 dBm (`REF` 60), with the noise in
2 MHz taken from a plain FFT estimate. These values are not medians, so they cannot be compared with the ones above:

| Preamp | `ATT` 0 | `ATT` 20 |
| --- | --- | --- |
| on | -77.5 dBm | -75.0 dBm |
| off | -72.8 dBm | -55.4 dBm |

A second run with `ATT` at 0 and -20 under the same conditions saw the noise median rise by 1 to 1.5 dB with the
attenuation. Each gain change restarted the stream for 5 to 30 ms.

## Streaming

`SoapySDRUtil --find`, `--probe` and a 30 s `--rate=14e6` run worked, the last one at 13.999 MS/s without an overflow.
Reading for 30 s from Python in `CS16` gave 13.9988 MS/s by wall time and 14.0000 MS/s by the hardware timestamps at
14 MS/s, and 55.9964 and 56.0000 MS/s at 56 MS/s, with no overflow and no timeout; the longest gap between two reads was
8.3 ms and 5.2 ms. The retune costs in the user guide were measured at 14 MS/s with five retunes each, from the set call
to the first samples.

The AGC, set to a 0.25 s window and a one-step release, settled from gain 100 to its final gain of 50 in 0.1 s, and from
gain 0 in about 0.5 s, in two steps. Its thresholds and the reasons for them are documented with the constants in
`src/include/soapy_rsa/rsa_device.hpp`.

## Time, sensors and options

The hardware time advances with real time (50.2 ms per 50 ms of sleep) and shares its epoch with the `readStream`
timestamps, which lag it by the blocks not yet read. The sensors on this unit read `over_temperature` false,
`warmed_up` false, `alignment_needed` true (no alignment was ever run) and `gnss_locked` false, since no antenna was
connected. Enabling GNSS, the system `gps` and the time source `gnss` all switched at run time without an error.

The tracking generator was tested through the API only: `TRKGEN_SetEnable` and `TRKGEN_SetOutputLevel` succeed while
the IQ stream runs, RX keeps delivering blocks, and the level reads back as set over the whole range from -43 to -3 dBm.

## Not verified

- the power convention of `scaleFactor`, peak or RMS, which could mean a 3 dB offset
- the RF output of the tracking generator, its level and frequency (it was not looped back to the input)
- a real external reference, with `ref_locked` true
- `gnss` as the clock source, and `gnss_antenna_power` (no antenna was connected)
- `external_power` and `battery_percent`, which fail with `POWER_GetStatus` error 3502 on this unit
- `getHardwareTime` against the stream timestamps
- sample rates below 14 MS/s
- RSA models other than the RSA507A
- everything on Windows
