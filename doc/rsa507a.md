# RSA507A measurements and findings

Facts about the hardware and the vendor API that the module relies on, and what was measured. The unit is an RSA507A
B010676 on USB 3 with RSA API 1.0.0014 on Linux, measured on 2026-12-03. What the module does with them is in the
[user guide](user_guide.md).

## Vendor API findings

- **API 2.0.0096 duplicates every IQ block** (2.03 times the reported rate, `XFER_DISCONTINUITY` on each). Linux module
  refuses 2.x; 1.0.0014 is the supported version.
- **Never `ALIGN_RunAlignment`** from Linux: it shifted the levels by about -5.6 dB until the cable was replugged. The
  module calls `CONFIG_Preset` after connecting and nothing else of the alignment.
- The library exports about 900 boost symbols: it is opened `RTLD_LOCAL | RTLD_DEEPBIND`, never linked.
- It closes its USB handle with transfers in flight (libusb logs `do_close`), connecting costs about 4 s and the first
  disconnect about 4 s (the next 0.2 s later).
- `IQSTREAM_GetIQData` does not block. The API wants the device stopped for every setting change.
- Tracking generator: `TRKGEN_SetOutputLevel` fails (3004) while the generator is disabled; enable and level survive
  `DEVICE_Stop` and `DEVICE_Run`. The header gives no level range; the RSA500A data sheet says -43 to -3 dBm.
- `POWER_GetStatus` fails with 3502 "not available" on this unit.

## RF numbers

- CF32 level at 2427 MHz, 56 MS/s, gain 60 (reference level -30 dBm), median noise in 2 MHz: -82.9 dBm with the preamp,
  -63.4 dBm with the preamp off.
- Gain elements at 2427 MHz, 14 MS/s, CF32, reference level -30 dBm (REF 60), noise in 2 MHz from a plain FFT estimate (not
  the median of the line above, so not comparable with it): preamp on -77.5 dBm with `ATT` 0, -75.0 with `ATT` 20;
  preamp off -72.8 with `ATT` 0, -55.4 with `ATT` 20. Re-checked with `ATT` 0 and -20 (14 MS/s, CF32, REF 60): the noise
  median rises by 1 to 1.5 dB with the attenuation. Each change restarts the stream (5 to 30 ms).
- The preamp lowers the noise floor by up to 19 dB (-65 to -82 dBm per 2 MHz at 2.4 GHz). The module uses it at reference
  level -10 dBm and below. Noise floor with the preamp stops falling under -50 dBm reference (measured -82.5 dBm per 2 MHz
  at -30, -84 at -40 and -50): the AGC never goes lower.

## Streaming

- `SoapySDRUtil --find`, `--probe`, `--rate=14e6` (30 s, 13.999 MS/s, no overflow).
- 30 s of `readStream` from Python (CS16): 14 MS/s delivers 13.9988 MS/s by wall time and 14.0000 by the hardware
  timestamps, 56 MS/s 55.9964 and 56.0000; no overflow and no timeout; the longest gap between two reads 8.3 ms and 5.2 ms.
- Retune cost (14 MS/s, 5 retunes each): frequency about 0.6 s (the first up to 1.4 s), sample rate about 1.6 s, gain about
  10 ms.
- One hang at 56 MS/s ignored SIGTERM; the next start said "Failure to claim Tektronix USB interface" until `kill -9`.

## AGC

Attack (+10 dB) at once when the block peak is over -1 dBFS or the ADC is over range. Release when the peak stayed under
-16 dBFS for 0.25 s: one step (3 to 30 dB) that puts that peak at -10 dBFS, so the level settles in a few windows (6 dB per
second was too slow on the bench). The thresholds are 15 dB apart, more than the attack step, so the two do not
alternate; a wider gap (-25 dBFS, tried) left the level at -6 dBm, above the preamp threshold. A burst that a window
misses is caught by the attack. Settling (0.25 s window, one-step release): from gain 100 it reaches its final level (gain
50) in 0.1 s, from gain 0 in about 0.5 s (two steps).

## Time, sensors, GNSS, tracking generator

- `getHardwareTime` advances with real time (50.2 ms per 50 ms sleep) and shares the epoch of the `readStream`
  timestamps (the stream lags it by the unread blocks).
- Sensors on the unit: over_temperature false, warmed_up false, alignment_needed true (never run), gnss_locked false (no
  antenna). GNSS enable, system `gps` and time source `gnss` switched at run time without error.
- Tracking generator (API calls only): `TRKGEN_SetEnable` and `SetOutputLevel` succeed with the IQ stream running and RX
  keeps delivering blocks; the level reads back as set (-43 to -3 tested). The RF output was not looped back to the input.

## Not verified

The power convention of `scaleFactor` (peak or RMS, a possible 3 dB offset), a real external reference, `gnss` as the clock
source and the antenna bias, `getHardwareTime` against the stream timestamps, rates below 14 MS/s, other RSA models and
everything on Windows.
