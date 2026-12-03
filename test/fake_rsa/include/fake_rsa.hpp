// Control of the fake RSA API (fake_rsa.cpp): what the "device" streams and what the library called on it.
#pragma once

#include <complex>
#include <cstdint>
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
  double rate_hz = 56e6;
  size_t position = 0; // next sample of `signal`
};

State &state();
void reset();

} // namespace fake_rsa
