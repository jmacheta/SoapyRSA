# Architecture and design constraints

SoapyRSA is a SoapySDR plugin: a shared library that SoapySDR loads from its module directory, which registers the
driver `rsa` with a `find_devices` function and a factory (`src/module.cpp`). The module has no API of its own, since
applications reach it through `SoapySDR::Device::make`. Its one interface header,
`src/include/soapy_rsa/rsa_device.hpp`, holds the `RsaDevice` class, the tuning constants and `find_devices` for the
module, the unit tests and the loader. It is not installed, and it does not include the vendor header, so it can be read
without the SDK.

## The vendor library is opened, not linked

`libRSA_API.so` exports about 900 boost symbols that clash with those of host applications such as libuhd, so linking
it, or even loading it into the global symbol namespace, would break them. The module opens the library at run time
instead and resolves every function it uses by name. The functions are listed once, in the `SOAPY_RSA_FUNCTIONS` X-macro
of `src/include_private/soapy_rsa_private/rsa_api.hpp`; to use another one, add it there and to the fake in
`tests/fake_rsa`. `api()` loads the library on its first call and keeps the result, or the error, in a function-local
static, so the first call of the process decides the library path.

All platform code lives in `src/library.cpp` (`open_library`, `find_symbol`, `check_api_version`), with one
`#ifdef _WIN32` split into two implementations. On Linux the module first sets `LIBUSB_DEBUG=0` unless the user set it,
because libusb reads it when it initializes and would otherwise log a warning for every transfer the vendor library
leaves in flight at a disconnect. The library leaves the cyusb symbols undefined, so the module then loads
`libstdc++.so.6`, `libusb-1.0.so.0` and the `libcyusb_shared.so` next to the library globally; libstdc++ goes first
because cyusb needs its typeinfo, and a host that loads modules `RTLD_LOCAL`, such as Python, has none in the global
namespace. Only then does it open the library with `RTLD_NOW | RTLD_LOCAL | RTLD_DEEPBIND`, so that the library keeps
its own boost, and `check_api_version` accepts only API versions `1.x`.

On Windows, `LoadLibraryExW` with `LOAD_WITH_ALTERED_SEARCH_PATH` lets the DLL find its dependencies in its own
directory, so no preloads are needed; `GetProcAddress` resolves the functions, and any API version is accepted with a
log line. The rest of the module is portable: keep `#ifdef _WIN32` out of every other file.

## Repository layout

| Path | Contents |
| --- | --- |
| `src/include/soapy_rsa/rsa_device.hpp` | the device class, tuning and AGC constants, `find_devices` |
| `src/include_private/soapy_rsa_private/` | `rsa_api.hpp` (the function table and the vendor header), `library.hpp` (the platform loader) |
| `src/rsa_device.cpp` | the device, the connection holder, the AGC, the sensors |
| `src/rsa_api.cpp` | loading the library and the device search |
| `src/library.cpp` | the platform code |
| `tests/unit_tests/` | Google Test tests of the device against the fake |
| `tests/fake_rsa/` | a stand-in for the vendor library with its own `RSA_API.h`, feeding a synthetic signal |
| `cmake/` | `FindRSA_API.cmake`, `requirements.cmake` (CPM packages), `versioning.cmake`, `install.cmake`, the MinGW toolchain file, the vendored `CPM.cmake` (never edited) |
| `contrib/sdrpp/` | the SDR++ `soapy_source` patch series |

## Design assumptions to preserve

Hosts do not guard every call into a driver. SoapySDR runs `make`, `setupStream` and `activateStream` inside a `try` of
its C API and reports the exception, so the constructor and those calls may throw `std::runtime_error` or
`std::invalid_argument`. Hosts, SDR++ among them, do not catch around the getters and setters, `readStream`,
`readSensor` and `getHardwareTime`, so these never throw: a bad value is logged and ignored, `setFrequency` clamps, and
a failed sensor read returns `error: ...`. Every new entry point follows the same rule.

SDR++ with the patch in `contrib/sdrpp` relies on two conventions of the settings: bool settings are `ArgInfo::BOOL`, so
they appear as checkboxes, and a bool setting `x_auto` disables the slider of the gain element `X` while it is checked.
A new setting keeps to both.

The vendor API allows one device per process, and connecting and the first disconnect cost seconds
([measured](../rsa507a.md#the-vendor-library)), so the connection outlives the device. `Holder` in `rsa_device.cpp` owns
it: it connects lazily, keeps the connection for 30 s after the last device goes, and a background thread disconnects
after that idle time. `Holder` is a static object built after `api()`, so it is destroyed before the function table it
uses; its destructor, at process exit or when the module is unloaded, joins the thread and disconnects. Searching while
connected is not known to be safe, so `find` lists a held analyzer from memory. The [user
guide](../user_guide.md#connecting-costs-seconds) describes what a user sees of all this.

The API wants the device stopped for every setting change, so `apply_if_streaming` restarts a running stream and the
samples in between are lost. All API calls are made under `mutex_`, because hosts change settings from another thread
than the one that reads the stream and the API is not documented as thread safe. The module never calls
`ALIGN_RunAlignment`, because it shifts the levels ([measured](../rsa507a.md#the-vendor-library)).
