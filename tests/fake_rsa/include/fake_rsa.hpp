// Control of the fake RSA API (fake_rsa.cpp): what the "device" streams and what the library called on it.
#pragma once

#include <complex>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace fake_rsa {

struct State {
  // Set by the test before the source is opened. The signal is absolute: |x|^2 = 1 is 0 dBm at the input (the fake quantizes it to int16 with
  // 8192 counts per unit and reports the matching scaleFactor, independent of the reference level).
  std::vector<std::complex<float>> signal{};
  size_t chunk = 4096;                     // samples delivered per GetIQData at most
  std::vector<uint32_t> status_per_call{}; // acqStatus of successive GetIQData calls with data (0 once exhausted)

  std::string api_version = "1.0.0014";

  // Recorded
  std::string calls{}; // names of the calls, space separated, in order
  double center_hz = 0;
  double reference_dbm = 0;
  bool preamp = false;
  double requested_bandwidth_hz = 0;
  bool running = false;
  bool connected = false;
  int ext_ref = 0;
  bool ext_ref_no_signal = false; // selecting the external reference fails (no lock)
  bool auto_attenuation = true;   // Preset: on
  double attenuator_db = 0;       // what auto attenuation chose, or the manual value
  bool sensor_calls_fail = false; // every status read returns an error
  bool run_fails = false;         // DEVICE_Run returns an error (a USB fault)
  bool over_temperature = false;
  bool warmed_up = true;
  bool alignment_needed = false;
  bool gnss_installed = false;
  bool gnss_lock = false;
  bool gnss_enabled = false;
  int gnss_system = 0;
  bool gnss_antenna_power = false;
  bool gnss_time_align = false;
  bool tg_installed = false;
  bool tg_enabled = false;
  double tg_level_dbm = 0;
  double ext_ref_hz = 0; // 0: no reference seen
  bool battery_present = true;
  double battery_percent = 80;
  uint64_t timestamp = 112000000; // REFTIME_GetCurrentTime
  double rate_hz = 56e6;
  size_t position = 0; // next sample of `signal`
};

/** @return the state of the fake, shared by all its functions */
State &state();

/** Puts the state back to its defaults. */
void reset();

/** @return the lock under which the module's keep-alive thread disconnects */
std::mutex &mutex();

/** @return a copy of the state, taken under mutex() */
State snapshot();

} // namespace fake_rsa
