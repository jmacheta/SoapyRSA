# RSA507A and vendor library behavior

What the analyzer and the vendor library do that their documentation does not say, and what the module does about it.

## Library versions

| Version | Platform | Checked | Works | Comment |
| --- | --- | --- | --- | --- |
| 1.0.0014 | Linux x86_64 | ✅ | ✅ | |
| 2.0.0096 | Linux x86_64 | ✅ | ❌ | Delivers every IQ block twice; the module refuses it. |
| 3.23.0022 | Windows x64 | ✅ | ✅ | |
| 5.6.0295 | Windows x64 | ✅ | ✅ | |

The module accepts every other version.

## The vendor library

- `ALIGN_RunAlignment` called from Linux shifts all levels by several dB until the USB cable is replugged, so the module
  never runs it and calls `CONFIG_Preset` after connecting.
- `DEVICE_Connect` takes seconds, and so does the first `DEVICE_Disconnect` of a process, so the module keeps the
  connection open after the device closes.
- The library closes its USB handle with transfers in flight, which libusb reports as `do_close` errors.
- The library can hang and ignore SIGTERM.
- `IQSTREAM_GetIQData` returns at once when no block is ready, so the module polls it.
- Every setting change needs the device stopped, so the module restarts a running stream.
- `IQSTREAM_GetIQData` returns whole blocks only. `IQSTREAM_SetIQDataBufferSize` rounds up to a minimum: 65536 pairs at
  7 MS/s and above, about 9.4 ms of samples below. The module asks for the minimum, because large blocks at low rates
  arrive in bursts that break audio in SDR++.
- The tracking generator outputs -43 to -3 dBm (RSA500A data sheet); the API clamps lower levels and accepts higher
  ones. `TRKGEN_SetOutputLevel` fails with 3004 while the generator is disabled. Enable and level survive `DEVICE_Stop`
  and `DEVICE_Run`, and both can change while the IQ stream runs.
- `POWER_GetStatus` can fail with 3502, "not available".

## RF levels and noise

The preamp lowers the noise floor by about 20 dB; the reference level alone barely moves it. With the preamp, the floor
stops falling below a reference level of -50 dBm, which is the AGC's lower limit. The attenuator changes the noise floor
by 1 to 2 dB.

## Streaming

A setting change restarts the stream: about 0.6 s for a frequency, 1.6 s for a sample rate, 10 ms for a gain.

## Not verified

- Whether `scaleFactor` is a peak or an RMS scale, a possible 3 dB offset in `CF32`.
- The RF output of the tracking generator.
- Lock to a real external reference, GNSS as the clock source, and the GNSS antenna power.
- Whether `getHardwareTime` shares its epoch with the `readStream` timestamps.
- Models other than the RSA507A.
