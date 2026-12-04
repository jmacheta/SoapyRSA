/**
 * @file
 * @brief SoapySDR::Device for a Tektronix RSA306/500A analyzer: RX IQ, the tracking generator as TX.
 */

#ifndef SOAPY_RSA_RSA_DEVICE_HPP
#define SOAPY_RSA_RSA_DEVICE_HPP

#include <SoapySDR/Device.hpp>
#include <SoapySDR/Types.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <string>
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

/**
 * What the connection told about the analyzer: optional hardware and the timestamp clock.
 */
struct Link {
  FoundDevice device;
  bool gnss_installed = false;
  bool tg_installed = false;
  uint64_t tick_rate_hz = 0;
};

// Choice settings; their SoapySDR names are in rsa_device.cpp
enum class ClockSource : uint8_t { internal, external, gnss }; // external: the 10 MHz input
enum class TimeSource : uint8_t { internal, gnss };            // gnss aligns the reference time to the GNSS 1PPS
enum class GnssSystem : uint8_t { gps_glonass, gps_beidou, gps, glonass, beidou };
enum class SampleFormat : uint8_t { cs16, cf32 };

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
 * Lists the analyzers the vendor library finds; the held one comes from memory.
 *
 * @param args serial filters; rsa_library selects the vendor library on the first call of the process
 *
 * @return {"driver": "rsa", "serial": ..., "type": ..., "label": ...} per analyzer; when the library fails to load, one entry labelled
 *    "vendor library not loaded" (the reason is logged once)
 */
[[nodiscard]] SoapySDR::KwargsList find_devices(SoapySDR::Kwargs const &args);

class RsaDevice final : public SoapySDR::Device {
public:
  /**
   * Claims the analyzer; the connection is made by the first call that needs the hardware.
   *
   * @param args serial=..., ref_clock=internal|external (the clock source), preamp=true|false (also auto|on|off), rsa_library=<path of
   *    the vendor library>
   *
   * @throws std::runtime_error when the library is not usable, no analyzer matches, or a device already exists in this process
   * @throws std::invalid_argument when ref_clock is not internal or external
   */
  explicit RsaDevice(SoapySDR::Kwargs const &args);
  ~RsaDevice() override;
  RsaDevice(RsaDevice const &) = delete;
  RsaDevice &operator=(RsaDevice const &) = delete;
  RsaDevice(RsaDevice &&) = delete;
  RsaDevice &operator=(RsaDevice &&) = delete;

  // NOLINTBEGIN(readability-identifier-naming): the SoapySDR::Device interface names its functions in camelCase

  [[nodiscard]] std::string getDriverKey() const override;
  [[nodiscard]] std::string getHardwareKey() const override;
  [[nodiscard]] SoapySDR::Kwargs getHardwareInfo() const override;

  // TX is the tracking generator (CW at the centre frequency), only when the hardware is installed
  [[nodiscard]] size_t getNumChannels(int direction) const override; // TX connects: only the hardware knows about the tracking generator
  [[nodiscard]] bool getFullDuplex(int direction, size_t channel) const override;

  [[nodiscard]] std::vector<std::string> getStreamFormats(int direction, size_t channel) const override;
  [[nodiscard]] std::string getNativeStreamFormat(int direction, size_t channel, double &full_scale) const override;
  [[nodiscard]] SoapySDR::Stream *setupStream(int direction, std::string const &format, std::vector<size_t> const &channels,
                                              SoapySDR::Kwargs const &args) override;
  void closeStream(SoapySDR::Stream *stream) override;
  [[nodiscard]] size_t getStreamMTU(SoapySDR::Stream *stream) const override;
  [[nodiscard]] int activateStream(SoapySDR::Stream *stream, int flags, long long time_ns, size_t elements) override;
  [[nodiscard]] int deactivateStream(SoapySDR::Stream *stream, int flags, long long time_ns) override;
  [[nodiscard]] int readStream(SoapySDR::Stream *stream, void *const *buffers, size_t elements, int &flags, long long &time_ns,
                               long timeout_us) override;
  [[nodiscard]] int writeStream(SoapySDR::Stream *stream, void const *const *buffers, size_t elements, int &flags, long long time_ns,
                                long timeout_us) override;

  [[nodiscard]] std::vector<std::string> listAntennas(int direction, size_t channel) const override;
  void setAntenna(int direction, size_t channel, std::string const &name) override;
  [[nodiscard]] std::string getAntenna(int direction, size_t channel) const override;

  [[nodiscard]] std::vector<std::string> listGains(int direction, size_t channel) const override;
  void setGain(int direction, size_t channel, std::string const &name, double value) override;
  [[nodiscard]] double getGain(int direction, size_t channel, std::string const &name) const override;
  [[nodiscard]] bool hasGainMode(int direction, size_t channel) const override;
  void setGainMode(int direction, size_t channel, bool automatic) override;
  [[nodiscard]] bool getGainMode(int direction, size_t channel) const override;
  [[nodiscard]] SoapySDR::Range getGainRange(int direction, size_t channel, std::string const &name) const override;
  // The overall gain is REF (RX) or TG (TX)
  void setGain(int direction, size_t channel, double value) override;
  [[nodiscard]] double getGain(int direction, size_t channel) const override;
  [[nodiscard]] SoapySDR::Range getGainRange(int direction, size_t channel) const override;

  [[nodiscard]] std::vector<std::string> listClockSources() const override;
  void setClockSource(std::string const &source) override;
  [[nodiscard]] std::string getClockSource() const override;

  [[nodiscard]] std::vector<std::string> listTimeSources() const override;
  void setTimeSource(std::string const &source) override;
  [[nodiscard]] std::string getTimeSource() const override;
  [[nodiscard]] bool hasHardwareTime(std::string const &what = "") const override;
  [[nodiscard]] long long getHardwareTime(std::string const &what = "") const override;

  [[nodiscard]] std::vector<std::string> listSensors() const override;
  [[nodiscard]] SoapySDR::ArgInfo getSensorInfo(std::string const &key) const override;
  [[nodiscard]] std::string readSensor(std::string const &key) const override;

  [[nodiscard]] std::vector<std::string> listFrequencies(int direction, size_t channel) const override;
  void setFrequency(int direction, size_t channel, std::string const &name, double frequency, SoapySDR::Kwargs const &args) override;
  [[nodiscard]] double getFrequency(int direction, size_t channel, std::string const &name) const override;
  [[nodiscard]] SoapySDR::RangeList getFrequencyRange(int direction, size_t channel, std::string const &name) const override;

  [[nodiscard]] std::vector<double> listSampleRates(int direction, size_t channel) const override;
  void setSampleRate(int direction, size_t channel, double rate) override;
  [[nodiscard]] double getSampleRate(int direction, size_t channel) const override;

  [[nodiscard]] std::vector<double> listBandwidths(int direction, size_t channel) const override;
  void setBandwidth(int direction, size_t channel, double bandwidth) override;
  [[nodiscard]] double getBandwidth(int direction, size_t channel) const override;

  [[nodiscard]] SoapySDR::ArgInfoList getSettingInfo() const override;
  void writeSetting(std::string const &key, std::string const &value) override;
  [[nodiscard]] std::string readSetting(std::string const &key) const override;

  // the Device versions without a component name call the ones below
  using SoapySDR::Device::getFrequency;
  using SoapySDR::Device::getFrequencyRange;
  using SoapySDR::Device::getGain;
  using SoapySDR::Device::getGainRange;
  using SoapySDR::Device::setFrequency;
  using SoapySDR::Device::setGain;

  // NOLINTEND(readability-identifier-naming)

private:
  // What the user asked for, with the defaults of settings_from(). start() applies it with the device stopped, apply_tg() at once.
  struct Settings {
    double center_hz = 0;
    double rate_sps = 0;
    double reference_dbm = 0;
    bool preamp = true;           // on at reference level <= preamp_max_reference_dbm; false: always off
    bool attenuation_auto = true; // setting att_auto: the API picks the attenuator; ATT applies when it is false
    double attenuation_db = 0;    // the manual attenuation (ATT), applied when att_auto is false
    ClockSource clock = ClockSource::internal;
    TimeSource time = TimeSource::internal;
    bool gnss_antenna_power = false; // the antenna bias; off until the user asks
    GnssSystem gnss_system = GnssSystem::gps_glonass;
    bool tg_enable = false; // setting tg_enable
    double tg_level_dbm = 0;
    double tx_rate_sps = 0; // pacing of writeStream only
  };

  // What the analyzer holds from the last start(); the destructor puts the clock and the GNSS receiver back
  struct Applied {
    std::optional<double> reference_dbm; // the reference level of the running or last stream; empty before the first start()
    ClockSource clock = ClockSource::internal;
    bool gnss_on = false;
  };

  // The last IQ block. The API fills the buffer with interleaved int16 I and Q; readStream hands out the pairs not read yet.
  struct Block {
    std::vector<int16_t> buffer;     // the size the API delivers at most (IQSTREAM_GetIQDataBufferSize)
    std::span<int16_t const> unread; // in buffer: the values of the last block not handed out yet
    size_t pairs = 0;                // pairs in the last block
    double scale = 0;                // scaleFactor: int16 to volts into 50 ohm
    uint64_t timestamp_ticks = 0;    // of the first pair
    bool overrange = false;          // the ADC was over range in this block
    bool overflow = false;           // samples were lost before this block; reported once, ahead of it
  };

  // An open RX stream
  struct RxStream {
    SampleFormat format = SampleFormat::cs16;
    bool running = false; // activated: the device runs and the IQ stream is started
  };

  // An open TX stream: it switches the tracking generator and discards the samples
  struct TxStream {
    bool active = false;
    std::chrono::steady_clock::time_point next_write; // writeStream is paced to the sample rate
  };

  // The automatic gain: it steps the reference level from the block peaks
  struct Agc {
    double peak_dbfs = 0;                   // highest block peak since the last step
    std::chrono::duration<double> window{}; // stream time since the last step
    bool set_gain_logged = false;           // setGain is ignored while the AGC runs; logged once
  };

  // Warnings logged once
  struct LoggedOnce {
    bool attenuator_kept = false; // ATT set while att_auto is on
    bool gnss_missing = false;    // GNSS settings on a unit without the hardware
    bool overrange = false;       // since the stream started
  };

  // The member functions below run with mutex held, except settings_from.

  /**
   * Parses the device arguments over the defaults.
   *
   * @param args the device arguments (ref_clock, preamp)
   *
   * @return the settings
   *
   * @throws std::invalid_argument when ref_clock is not internal or external
   */
  [[nodiscard]] static Settings settings_from(SoapySDR::Kwargs const &args);

  /**
   * Connects to the claimed analyzer unless connected.
   *
   * @throws std::runtime_error when the connection fails
   */
  void connect() const;

  /**
   * Connects to the claimed analyzer unless connected.
   *
   * @return whether it is connected; a failure is logged
   */
  [[nodiscard]] bool try_connect() const;

  /**
   * Connects and checks for the tracking generator.
   *
   * @return whether the analyzer is connected and has a tracking generator; a failure is logged
   */
  [[nodiscard]] bool is_tg_available() const;

  /** @return whether the connected analyzer has the GNSS receiver */
  [[nodiscard]] bool is_gnss_installed() const;

  /** @return whether the connected analyzer has the tracking generator */
  [[nodiscard]] bool is_tg_installed() const;

  /** @return the rate of the timestamp counter: from the connection, else the nominal 112 MHz */
  [[nodiscard]] uint64_t tick_rate_hz() const;

  /** @return the clock sources the hardware offers */
  [[nodiscard]] std::vector<ClockSource> clock_sources() const;

  /** @return the time sources the hardware offers; none without GNSS */
  [[nodiscard]] std::vector<TimeSource> time_sources() const;

  /**
   * Applies all settings with the device stopped, then runs the device and starts the IQ stream.
   *
   * @param stream the open RX stream, marked running
   *
   * @throws std::runtime_error when the API refuses a setting or the start
   */
  void start(RxStream &stream);

  /** Stops the IQ stream and the device. */
  void stop();

  /** @return whether an RX stream is running */
  [[nodiscard]] bool is_streaming() const;

  /** Applies GNSS enable, satellite system, antenna power and time alignment; only with the GNSS hardware. */
  void apply_gnss();

  /** Restarts a running stream so that the API applies a changed setting. */
  void apply_if_streaming();

  /** Applies tracking generator enable and level at once, without a restart; only with the hardware. */
  void apply_tg();

  /**
   * Switches the TX stream, and with it the tracking generator.
   *
   * @param active whether the TX stream is active
   */
  void set_tx_active(bool active);

  /** @return whether the tracking generator output is wanted: the setting tg_enable or an active TX stream */
  [[nodiscard]] bool is_tg_on() const;

  /** @return whether the preamp is on at the current reference level */
  [[nodiscard]] bool is_preamp_on() const;

  /**
   * Converts the timestamp counter to time.
   *
   * @param ticks a counter value
   *
   * @return the time in ns
   */
  [[nodiscard]] long long ticks_to_ns(uint64_t ticks) const;

  /** @return the time of the first unread pair of the last block in ns */
  [[nodiscard]] long long block_time_ns() const;

  /**
   * Fetches the next IQ block into block, if one is ready.
   *
   * @return false when the API call fails (logged)
   */
  [[nodiscard]] bool fetch_block();

  /**
   * Steps the reference level from the peak of the new block; may restart the stream.
   *
   * @param state the AGC state
   */
  void agc_update(Agc &state);

  /**
   * Throws on an error status of the API.
   *
   * @param status the returned status
   * @param what the call, for the message
   *
   * @throws std::runtime_error when status is an error
   */
  void check(int status, char const *what) const;

  /**
   * Logs an error status of the API.
   *
   * @param status the returned status
   * @param what the call, for the message
   */
  void warn_failed(int status, char const *what) const;

  /** @return the handle of the RX stream: the address of its state */
  [[nodiscard]] SoapySDR::Stream *rx_handle();

  /** @return the handle of the TX stream: the address of its state */
  [[nodiscard]] SoapySDR::Stream *tx_handle();

  // Fixed for the life of the device. The order matters: the analyzer is claimed last, when nothing else of the constructor can throw.
  Api const *const vendor_api;
  std::string const api_version;
  mutable std::mutex mutex;
  Settings settings; // parsed from the device arguments before the claim
  FoundDevice const device;
  double const max_frequency_hz;

  // The rest is under mutex
  mutable std::optional<Link> link; // connected; set by the first call that needs the hardware
  Applied applied;
  std::optional<RxStream> rx;
  std::optional<TxStream> tx;
  Block block;
  std::optional<Agc> agc; // gain mode automatic
  LoggedOnce logged_once;
};

} // namespace soapy_rsa

#endif
