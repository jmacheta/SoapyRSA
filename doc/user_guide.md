# SoapyRSA user guide

Installation and SDR++ setup are in the [README](../README.md). This guide covers how the analyzer behaves once a host
opens it. Only an RSA507A under Linux was tested; [rsa507a.md](rsa507a.md#not-verified) lists what was never verified.

## Device and library

The device has one RX channel (antenna `RF`) and, on units with a tracking generator, one TX channel (antenna `TG`). It
tunes from 9 kHz to the model's limit: 3 GHz (RSA503A, RSA505A), 6.2 GHz (RSA306), 7.5 GHz (RSA507A and unknown models),
13.6 GHz (RSA513A), 18 GHz (RSA518A).

The vendor library is loaded at run time from the device argument `rsa_library=<path>`, else the environment variable
`SOAPY_RSA_API_LIBRARY`, else the first that loads of `libRSA_API.so` / `RSA_API.dll` (the system's library search) and
`/usr/local/lib/libRSA_API.so` / `C:\Tektronix\RSA_API\lib\x64\RSA_API.dll`. It is loaded once per process. If loading
fails, `find` returns one entry labelled `Tektronix RSA: vendor library not loaded`, so GUI hosts (SDR++, GQRX) show it
in their device list; opening it fails with the reason (SDR++ writes it to its log, GQRX shows it in a dialog), and
`SoapySDRUtil --find=driver=rsa` logs it. The library writes a `Tektronix/` calibration cache into the process's current
directory.

## Gain is a reference level

The gain element `REF` (0 to 160 dB) is the headroom below +30 dBm, so the default 60 means a -30 dBm reference level.
More gain lowers the noise floor until the ADC goes over range, which is logged and reported by the sensor
`adc_overrange`.

- **AGC** (Soapy gain mode): raises the reference level by 10 dB when a block nears full scale, lowers it after 0.25 s
  of weaker signal, never below -50 dBm. While it runs, `setGain` is ignored (logged once).
- **Attenuator**: picked by the analyzer while `att_auto` is true. With `att_auto` false, the gain element `ATT` (-51 to
  0 dB) sets it as a negative gain.
- **Preamp**: with `preamp` true (default) it is on at a reference level of -10 dBm and below (gain 40+), which lowers
  the noise floor by about 20 dB ([measured](rsa507a.md#rf-levels-and-noise)). With `preamp` false it stays off.

## Sample rate, bandwidth and format

Rates are 56 MS/s / 2^N for N = 0..12; other values are rounded with a warning. The bandwidth is fixed at 5/7 of the
rate (40 MHz at 56 MS/s), so `listBandwidths` is empty and `setBandwidth` is ignored.

`CS16` is the API's int16 counts; `getNativeStreamFormat` reports the count of a reference-level signal as full scale.
In `CF32`, magnitude 1 is a signal at the reference level, so power in dBm is 20 log10 |x| plus the reference level.
`readStream` sets `SOAPY_SDR_HAS_TIME`, returns `SOAPY_SDR_OVERFLOW` before a block that follows lost samples, and
`SOAPY_SDR_TIMEOUT` after `timeoutUs`. There is no timed start and no burst mode.

## Clock, time, GNSS and tracking generator

Clock sources are `internal`, `external` (10 MHz input) and `gnss`. If the chosen source does not lock, the module logs
it and keeps the previous one. `getHardwareTime` returns the analyzer's timestamp counter in ns; there is no
`setHardwareTime`. The GNSS receiver runs only when `gnss_antenna_power`, the time source `gnss` or the clock source
`gnss` is selected.

The tracking generator outputs a CW at the RX center frequency, so TX `setFrequency` retunes RX. The TX gain `TG` is the
output level in dBm (-43 to -3, default -20). The output is on while a TX stream is active (its samples are discarded)
or while the setting `tg_enable` is true, which is what SDR++ uses.

## Settings and sensors

| Key | Kind | Values | Default | Meaning |
| --- | --- | --- | --- | --- |
| `serial` | argument | serial number | first found | the analyzer to open |
| `rsa_library` | argument | path | the build's | the vendor library |
| `ref_clock` | both | `internal`, `external` | `internal` | clock source |
| `preamp` | both | `true`, `false` | `true` | RF preamp at -10 dBm reference level and below |
| `att_auto` | setting | `true`, `false` | `true` | analyzer picks the attenuator; false: `ATT` sets it |
| `tg_enable` | setting | `true`, `false` | `false` | tracking generator output |
| `gnss_antenna_power` | setting | `true`, `false` | `false` | DC bias for an active GNSS antenna |
| `gnss_system` | setting | `gps+glonass`, `gps+beidou`, `gps`, `glonass`, `beidou` | `gps+glonass` | satellite systems |

Option settings are always listed, because options are known only after connecting; a unit without the option logs and
ignores them.

Sensors: `over_temperature`, `warmed_up`, `alignment_needed` (always true, the module never aligns), `adc_overrange`,
`reference_level_dbm`, `ref_locked`, `external_power`, `battery_percent`, `gnss_locked`. A failed read returns
`error: ...`.

## Connection

Connecting takes about 4 s, so creating the device does not connect. RX queries and setters work without hardware. The
first stream connects, as do `getHardwareTime`, hardware sensors, GNSS sources and anything on the TX side. Settings
made earlier are applied when the stream starts.

After the device closes, the connection is held for 30 s and reused by a new device for the same serial. Meanwhile other
processes get "Failure to claim Tektronix USB interface". The module silences libusb's log for the host process unless
`LIBUSB_DEBUG` is set.

## Limits

- One analyzer per process, with one RX stream and one TX stream.
- `setFrequency`, `setGain`, `setSampleRate`, the clock source and RX settings restart a running stream; samples in
  between are lost without a flag. A frequency change costs about 0.6 s, a rate change 1.6 s, a gain change about 10 ms
  ([measured](rsa507a.md#streaming)). If the restart fails (a USB fault, the analyzer unplugged), the error is logged and
  the stream stays stopped: `readStream` returns `SOAPY_SDR_STREAM_ERROR` until the host activates the stream again.
- Never run an alignment (`ALIGN_RunAlignment`): from Linux it shifts all levels until the USB cable is replugged.
- The vendor library can hang and ignore SIGTERM; later starts then fail to claim the USB interface until the process is
  killed with `kill -9`. Run scripts under `timeout -s KILL`.
