# RSA507A and vendor library behavior

The module relies on several things that the hardware and the vendor library do but their documentation does not say.
They were found and measured on an RSA507A, serial B010676, on USB 3 with RSA API 1.0.0014 under Linux, on 2026-12-03.
How the module behaves as a result is in the [user guide](user_guide.md).

## The vendor library

The module refuses API 2.x because version 2.0.0096 delivers every IQ block twice on Linux, at 2.03 times the reported
rate and with `XFER_DISCONTINUITY` set on each block; 1.0.0014 is the only version that streams correctly there. It
never runs an alignment either, because `ALIGN_RunAlignment` called from Linux shifted all levels by about -5.6 dB until
the USB cable was replugged, so after connecting the module calls `CONFIG_Preset` and nothing of the alignment.

The connection is kept open after the device closes because it is expensive: `DEVICE_Connect` takes about 3.8 s, and the
first `DEVICE_Disconnect` in a process about 4 s, while a later one takes about 0.2 s. The library closes its USB handle
with transfers still in flight, which libusb reports as `do_close` errors. `IQSTREAM_GetIQData` returns at once when no
data is ready, so the module polls it every 200 us, and every setting change needs the device stopped, so the module
restarts a running stream.

For the tracking generator the vendor header gives no level range, while the RSA500A data sheet gives -43 to -3 dBm; the
API clamps below -43 dBm and accepts higher values. `TRKGEN_SetOutputLevel` fails with error 3004 while the generator is
disabled, and both the enable and the level survive `DEVICE_Stop` and `DEVICE_Run`. `POWER_GetStatus` fails with 3502,
"not available", on this unit.

## RF levels and noise

The preamp decides the noise floor far more than the reference level does. Without it the floor stays at about -65 dBm
per 2 MHz whatever the reference level: at 2427 MHz, 56 MS/s and gain 60 (reference level -30 dBm), the median noise in
`CF32` was -63.4 dBm per 2 MHz without the preamp and -82.9 dBm with it, 19.5 dB lower. With the preamp the floor stops
falling below a reference level of -50 dBm: a second series measured -82.5 dBm per 2 MHz at -30 dBm and -84 dBm at both
-40 and -50 dBm, which is why the AGC never goes lower. The attenuator matters little by comparison: at 2427 MHz, 14
MS/s, `CF32` and `REF` 60, setting `ATT` to -20 instead of 0 raised the median noise by only 1 to 1.5 dB.

## Streaming

Each setting change restarts the stream, and the cost depends on what changes. Measured at 14 MS/s with five changes
each, from the set call to the first samples, a frequency change took about 0.6 s (the first one up to 1.4 s), a sample
rate change about 1.6 s and a gain change between 5 and 30 ms, typically about 10 ms.

The rates themselves hold. `SoapySDRUtil --find`, `--probe` and a 30 s `--rate=14e6` run worked, the last one at 13.999
MS/s without an overflow. Reading for 30 s from Python in `CS16` gave 13.9988 MS/s by wall time and 14.0000 MS/s by the
hardware timestamps at 14 MS/s, and 55.9964 and 56.0000 MS/s at 56 MS/s, with no overflow and no timeout; the longest
gap between two reads was 8.3 ms and 5.2 ms. Once, at 56 MS/s, the library hung and ignored SIGTERM.

`IQSTREAM_GetIQData` returns only whole blocks of the size set by `IQSTREAM_SetIQDataBufferSize`, which the API rounds
up to its minimum: 65536 pairs at 7 MS/s and above, below that the pairs of about 9.4 ms (32768 at 3.5 MS/s, 8192 at
875 kS/s, 128 at 13.7 kS/s). A fixed 65536 meant 75 ms bursts at 875 kS/s, which broke WFM audio in SDR++ below 3.5
MS/s, so the module asks for the minimum. With it, 20 s at each of 56, 14, 3.5, 1.75 and 0.875 MS/s in `CF32` ran
without an overflow or a timestamp gap, and an FM station stood the same 9 dB above the noise at every rate.

The AGC, set to a 0.25 s window and a one-step release, settled from gain 100 to its final gain of 50 in 0.1 s, and from
gain 0 in about 0.5 s, in two steps. Its thresholds and the reasons for them are documented with the constants in
`src/include/soapy_rsa/rsa_device.hpp`.

## Time, sensors and options

The hardware time advances with real time, 50.2 ms per 50 ms of sleep. The sensors on this unit read `over_temperature`
false, `warmed_up` false, `alignment_needed` true (no alignment was ever run) and `gnss_locked` false, since no antenna
was connected.

Enabling GNSS, the system `gps` and the time source `gnss` all switched at run time without an error. The tracking
generator was tested through the API only: `TRKGEN_SetEnable` and `TRKGEN_SetOutputLevel` succeed while the IQ stream
runs, RX keeps delivering blocks, and the level reads back as set over the whole range from -43 to -3 dBm.

## Not verified

The power convention of `scaleFactor` is unknown, peak or RMS, which could mean a 3 dB offset in `CF32`. The RF output
of the tracking generator, its level and frequency, was never measured, since it was not looped back to the input. No
real external reference was connected, so `ref_locked` was never seen true, and without a GNSS antenna neither `gnss` as
the clock source nor `gnss_antenna_power` was tried. `external_power` and `battery_percent` fail on this unit with
`POWER_GetStatus` error 3502. Whether `getHardwareTime` shares its epoch with the `readStream` timestamps was not
checked. No RSA model other than the RSA507A was used, and the module has
never run on Windows.
