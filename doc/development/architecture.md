# Architecture

## The vendor library is opened, not linked

`libRSA_API.so` exports boost symbols that clash with host applications (libuhd), so the module `dlopen`s it with
`RTLD_LOCAL | RTLD_DEEPBIND` and resolves functions by name. Every function used is listed once in the
`SOAPY_RSA_FUNCTIONS` X-macro in `src/include_private/soapy_rsa_private/rsa_api.hpp`. To use another one, add it there
and to the fake in `tests/fake_rsa`. All platform code lives in `src/library.cpp`; keep `#ifdef _WIN32` out of every
other file.

## Entry points that must not throw

SoapySDR catches exceptions only around `make`, `setupStream` and `activateStream`. Hosts such as SDR++ call getters,
setters, `readStream`, `readSensor` and `getHardwareTime` unguarded, so those never throw: log and ignore a bad value,
clamp frequencies, return `error: ...` from a failed sensor read. Every new entry point follows this rule.

## Connection and threading

The API allows one device per process, and connecting costs seconds, so the connection outlives the device: `Holder` in
`src/rsa_device.cpp` connects lazily and disconnects 30 s after the last device closes. The API wants the device stopped
for every setting change, so setters call `apply_if_streaming` to restart a running stream. All API calls run under
`mutex_`, because hosts change settings from another thread than the one reading the stream. Never call
`ALIGN_RunAlignment` ([why](../rsa507a.md#the-vendor-library)).

## Settings convention for SDR++

The patch in `contrib/sdrpp` shows `ArgInfo::BOOL` settings as checkboxes, and a bool setting `x_auto` disables the
slider of gain element `X` while checked. New settings follow both conventions.
