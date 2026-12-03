/**
 * @file
 * @brief SoapySDR::Device for a Tektronix RSA500A/300 series analyzer: one RX channel of IQ, the tracking generator as TX.
 *
 * The module has no API for applications (they reach it through SoapySDR::Device::make). This header is the interface between the module,
 * its unit tests and the private loader; it is not installed. The mapping and the limits are in doc/user_guide.md.
 */

#ifndef SOAPY_RSA_RSA_DEVICE_HPP
#define SOAPY_RSA_RSA_DEVICE_HPP

#include <SoapySDR/Device.hpp>

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <tuple>
#include <vector>

namespace soapy_rsa {

struct Api; // the vendor functions, resolved at run time (soapy_rsa_private/rsa_api.hpp)

/**
 * One analyzer found by the vendor library.
 */
struct FoundDevice {
  int id;
  std::string serial;
  std::string type;
};

inline constexpr double base_rate_sps = 56e6; // the IQ stream runs at 56 MS/s / 2^N, N 0..12
inline constexpr int max_rate_exponent = 12;
inline constexpr double min_frequency_hz = 9e3;
inline constexpr uint64_t default_tick_rate_hz = 112000000; // until REFTIME_GetTimestampRate tells
// What a new device starts with
inline constexpr double default_center_hz = 100e6;
inline constexpr double default_rate_sps = 14e6;
inline constexpr double default_reference_dbm = -30;
inline constexpr double bandwidth_per_rate = 5.0 / 7.0; // 40 MHz at 56 MS/s
inline constexpr double max_reference_dbm = 30;
inline constexpr double min_reference_dbm = -130;
inline constexpr double max_attenuator_db = 51;         // CONFIG_SetRFAttenuator 0..51 dB, 1 dB steps (RSA500A data sheet; the header gives no range)
inline constexpr double preamp_max_reference_dbm = -10; // preamp setting true: on at this reference level and below
// Tracking generator output level range: the RSA500A data sheet (the vendor header gives none)
inline constexpr double tg_min_level_dbm = -43;
inline constexpr double tg_max_level_dbm = -3;
// AGC: attack (+10 dB) at once when the block peak is over -1 dBFS or the ADC is over range. Release when the peak stayed under -16 dBFS for
// 0.25 s: one step (3..30 dB) that puts that peak at -10 dBFS, so the level settles in a few windows (6 dB per second was too slow on the
// bench). Attack and release thresholds are 15 dB apart, more than the attack step, so the two do not alternate; a wider gap (-25 dBFS, tried)
// left the level at -6 dBm, above the preamp threshold. A burst that a window misses is caught by the attack. Never under -50 dBm, where the
// noise floor with the preamp stops falling (measured -82.5 dBm/2 MHz at -30, -84 at -40 and -50).
inline constexpr double agc_min_reference_dbm = -50;
inline constexpr double agc_release_dbfs = -16;
inline constexpr double agc_target_dbfs = -10;
inline constexpr double agc_release_seconds = 0.25;
inline constexpr double agc_no_peak_dbfs = -200; // no block seen in the window yet

// After the last device is destroyed the connection is kept this long (disconnecting costs 4 s, connecting 4 s): a new device of the same
// serial within the time reuses it. A different serial, or the process exit, disconnects at once.
inline constexpr std::chrono::seconds keep_alive{30};
// Largest numElems of one readStream or writeStream
inline constexpr size_t stream_mtu = 65536;

/**
 * Test hook: sets how long the connection is kept after the last device is destroyed.
 *
 * @param idle the idle time; 0 disconnects when the device goes
 */
void set_keep_alive(std::chrono::milliseconds idle);

/**
 * Test hook: disconnects the held connection now.
 */
void drop_connection();

/**
 * Lists the analyzers the vendor library finds (the held one from memory, without a search).
 *
 * @param args the find arguments: serial filters, rsa_library selects the vendor library on the first call of the process
 *
 * @return {"driver": "rsa", "serial": ..., "type": ..., "label": ...} for each analyzer; empty (logged once) when the library is not usable
 */
SoapySDR::KwargsList find_devices(SoapySDR::Kwargs const &args);

class RsaDevice final : public SoapySDR::Device {
public:
  /**
   * Claims the analyzer; the connection is made by the first call that needs the hardware.
   *
   * @param args serial=..., ref_clock=internal|external (alias of the clock source), preamp=true|false (auto|on|off still accepted),
   *    rsa_library=... (doc/user_guide.md)
   *
   * @throws std::runtime_error when the library is not usable, no analyzer matches, or a device already exists in this process
   */
  explicit RsaDevice(SoapySDR::Kwargs const &args);
  ~RsaDevice() override;
  RsaDevice(RsaDevice const &) = delete;
  RsaDevice &operator=(RsaDevice const &) = delete;
  RsaDevice(RsaDevice &&) = delete;
  RsaDevice &operator=(RsaDevice &&) = delete;

  std::string getDriverKey() const override { return "rsa"; }
  std::string getHardwareKey() const override { return type; }
  SoapySDR::Kwargs getHardwareInfo() const override { return {{"serial", serial}, {"api_version", api_version}}; }

  // TX is the tracking generator (CW at the centre frequency), only when the hardware is installed
  size_t getNumChannels(int direction) const override; // TX connects: only the hardware knows about the tracking generator
  bool getFullDuplex(int direction, size_t channel) const override {
    std::ignore = direction;
    std::ignore = channel;
    return false;
  }

  std::vector<std::string> getStreamFormats(int direction, size_t channel) const override;
  std::string getNativeStreamFormat(int direction, size_t channel, double &fullScale) const override;
  SoapySDR::Stream *setupStream(int direction, std::string const &format, std::vector<size_t> const &channels, SoapySDR::Kwargs const &args) override;
  void closeStream(SoapySDR::Stream *stream) override;
  size_t getStreamMTU(SoapySDR::Stream *stream) const override;
  int activateStream(SoapySDR::Stream *stream, int flags, long long timeNs, size_t numElems) override;
  int deactivateStream(SoapySDR::Stream *stream, int flags, long long timeNs) override;
  int readStream(SoapySDR::Stream *stream, void *const *buffs, size_t numElems, int &flags, long long &timeNs, long timeoutUs) override;
  int writeStream(SoapySDR::Stream *stream, void const *const *buffs, size_t numElems, int &flags, long long timeNs, long timeoutUs) override;

  std::vector<std::string> listAntennas(int direction, size_t channel) const override;
  void setAntenna(int direction, size_t channel, std::string const &name) override;
  std::string getAntenna(int direction, size_t channel) const override {
    std::ignore = channel;
    return direction == SOAPY_SDR_RX ? "RF" : "TG";
  }

  std::vector<std::string> listGains(int direction, size_t channel) const override;
  void setGain(int direction, size_t channel, std::string const &name, double value) override;
  double getGain(int direction, size_t channel, std::string const &name) const override;
  bool hasGainMode(int direction, size_t channel) const override;
  void setGainMode(int direction, size_t channel, bool automatic) override;
  bool getGainMode(int direction, size_t channel) const override;
  SoapySDR::Range getGainRange(int direction, size_t channel, std::string const &name) const override;
  // The overall gain is REF (RX) or TG (TX); the base class would distribute it over the elements
  void setGain(int direction, size_t channel, double value) override { setGain(direction, channel, direction == SOAPY_SDR_RX ? "REF" : "TG", value); }
  double getGain(int direction, size_t channel) const override { return getGain(direction, channel, direction == SOAPY_SDR_RX ? "REF" : "TG"); }
  SoapySDR::Range getGainRange(int direction, size_t channel) const override {
    return getGainRange(direction, channel, direction == SOAPY_SDR_RX ? "REF" : "TG");
  }

  std::vector<std::string> listClockSources() const override;
  void setClockSource(std::string const &source) override;
  std::string getClockSource() const override;

  std::vector<std::string> listTimeSources() const override;
  void setTimeSource(std::string const &source) override;
  std::string getTimeSource() const override;
  bool hasHardwareTime(std::string const &what = "") const override;
  long long getHardwareTime(std::string const &what = "") const override;

  std::vector<std::string> listSensors() const override;
  SoapySDR::ArgInfo getSensorInfo(std::string const &key) const override;
  std::string readSensor(std::string const &key) const override;

  std::vector<std::string> listFrequencies(int direction, size_t channel) const override;
  void setFrequency(int direction, size_t channel, std::string const &name, double frequency, SoapySDR::Kwargs const &args) override;
  double getFrequency(int direction, size_t channel, std::string const &name) const override;
  SoapySDR::RangeList getFrequencyRange(int direction, size_t channel, std::string const &name) const override;

  std::vector<double> listSampleRates(int direction, size_t channel) const override;
  void setSampleRate(int direction, size_t channel, double rate) override;
  double getSampleRate(int direction, size_t channel) const override;

  std::vector<double> listBandwidths(int direction, size_t channel) const override;
  void setBandwidth(int direction, size_t channel, double bandwidth) override;
  double getBandwidth(int direction, size_t channel) const override;

  SoapySDR::ArgInfoList getSettingInfo() const override;
  void writeSetting(std::string const &key, std::string const &value) override;
  std::string readSetting(std::string const &key) const override;

  // the Device versions without a component name call the ones below
  using SoapySDR::Device::getFrequency;
  using SoapySDR::Device::getFrequencyRange;
  using SoapySDR::Device::getGain;
  using SoapySDR::Device::getGainRange;
  using SoapySDR::Device::setFrequency;
  using SoapySDR::Device::setGain;

private:
  // Everything answered from static knowledge needs no connection; the first call that touches the API connects (connect()).
  void connect() const;      // mutex held; throws
  bool try_connect() const;  // mutex held; connects, false (logged) when that fails
  bool tg_available() const; // mutex held; connects, false (logged) when that fails or the unit has no tracking generator
  std::vector<std::string> clock_sources() const;
  std::vector<std::string> time_sources() const;
  // all under mutex (the API is not documented thread safe; the caller changes settings from another thread than the reader)
  void start();
  void stop();
  void apply_gnss();               // GNSS enable, system, antenna power, time alignment: only with GNSS hardware
  void apply_if_streaming();       // a setting changed: the API wants the device stopped for it, so a running stream restarts
  void apply_tg();                 // tracking generator enable and level, applied at once (no restart), only with the hardware
  void set_tx_active(bool active); // mutex held
  bool tg_on() const { return tg_enable || tx_active; }
  bool preamp_on() const;
  long long ticks_to_ns(uint64_t ticks) const;
  long long block_time_ns() const;
  void check(int status, char const *what) const;       // throws on an error status
  void warn_failed(int status, char const *what) const; // logs an error status
  // A stream handle is opaque to SoapySDR: the address of something the device owns
  SoapySDR::Stream *rx_handle() { return reinterpret_cast<SoapySDR::Stream *>(this); }      // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)
  SoapySDR::Stream *tx_handle() { return reinterpret_cast<SoapySDR::Stream *>(&tx_token); } // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast)

  Api const *vendor_api = nullptr;
  std::string serial;
  std::string type;
  std::string api_version;
  double max_frequency_hz = 0;
  FoundDevice found{};
  mutable uint64_t tick_rate_hz = default_tick_rate_hz; // REFTIME_GetTimestampRate
  mutable bool connected = false;

  mutable std::mutex mutex;
  double center_hz = default_center_hz;
  double rate_sps = default_rate_sps;
  double reference_dbm = default_reference_dbm;
  bool preamp = true;             // true: on at reference level <= preamp_max_reference_dbm; false: always off
  std::string clock = "internal"; // internal | external | gnss
  std::string applied_clock = "internal";
  mutable bool gnss_installed = false; // known after connect
  bool attenuation_auto = true;        // setting att_auto: the API picks the attenuator for the reference level; ATT is then kept, not applied
  double attenuation_db = 0;           // the manual attenuation (ATT), applied when att_auto is false
  bool att_ignored_logged = false;
  bool applied = false;            // start() ran once: the device holds our settings, getGain reads them back
  bool gnss_antenna_power = false; // the antenna bias; off until the user asks
  std::string gnss_system = "gps+glonass";
  bool gnss_time = false; // time source gnss
  bool applied_gnss = false;
  bool gnss_missing_logged = false;
  bool overrange = false; // the last block was over range

  // Tracking generator (TX channel 0): a CW at the shared centre frequency; the TX stream only switches it and discards the samples
  mutable bool tg_installed = false; // known after connect
  bool tg_enable = false;            // setting tg_enable
  double tg_level_dbm = -20;
  bool tx_open = false;
  bool tx_active = false;
  double tx_rate_sps = 1e6; // pacing of writeStream only
  std::chrono::steady_clock::time_point tx_next;
  char tx_token = 0; // its address is the TX stream handle

  bool stream_open = false;
  bool cf32 = false;
  bool streaming = false;
  bool overrange_reported = false;
  double active_reference_dbm = 0; // the reference level the running stream was started with
  int buffer_pairs = 0;
  std::vector<int16_t> raw;
  size_t raw_pos = 0; // pairs of the last block already handed out
  size_t raw_len = 0; // pairs in the last block
  double scale = 0;   // scaleFactor of the last block: int16 to volts into 50 ohm
  uint64_t block_ticks = 0;
  bool overflow = false; // the last block follows lost samples
  bool agc = false;
  bool agc_gain_ignored_logged = false;    // setGain during the AGC is ignored; logged once per AGC session
  double agc_peak_dbfs = agc_no_peak_dbfs; // highest block peak since the last AGC step
  double agc_seconds = 0;                  // stream time since the last AGC step
  bool fetch_block();                      // mutex held; the next IQ block, if one is ready
  void agc_update();                       // after a new block, mutex held; may restart the stream
};

} // namespace soapy_rsa

#endif
