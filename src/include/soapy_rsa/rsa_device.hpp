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

// The settings that name one of a few choices (their names for SoapySDR are in rsa_device.cpp)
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
 * Lists the analyzers the vendor library finds (the held one from memory, without a search).
 *
 * @param args the find arguments: serial filters, rsa_library selects the vendor library on the first call of the process
 *
 * @return {"driver": "rsa", "serial": ..., "type": ..., "label": ...} for each analyzer; empty (logged once) when the library is not usable
 */
[[nodiscard]] SoapySDR::KwargsList find_devices(SoapySDR::Kwargs const &args);

class RsaDevice final : public SoapySDR::Device {
public:
  /**
   * Claims the analyzer; the connection is made by the first call that needs the hardware.
   *
   * @param args serial=..., ref_clock=internal|external (alias of the clock source), preamp=true|false (auto|on|off still accepted),
   *    rsa_library=... (doc/user_guide.md)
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
  // The overall gain is REF (RX) or TG (TX); the base class would distribute it over the elements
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
  // What the user asked for. start() applies all of it with the device stopped; the tracking generator is applied at once (apply_tg()).
  // The defaults are in settings_from().
  struct Settings {
    double center_hz = 0;
    double rate_sps = 0;
    double reference_dbm = 0;
    bool preamp = true;           // on at reference level <= preamp_max_reference_dbm; false: always off
    bool attenuation_auto = true; // setting att_auto: the API picks the attenuator for the reference level; ATT is then kept, not applied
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

  // The defaults with the device arguments (ref_clock, preamp); throws std::invalid_argument for a bad ref_clock
  [[nodiscard]] static Settings settings_from(SoapySDR::Kwargs const &args);
  // Everything answered from static knowledge needs no connection; the first call that touches the API connects (connect()).
  void connect() const;                       // mutex held; throws
  [[nodiscard]] bool try_connect() const;     // mutex held; connects, false (logged) when that fails
  [[nodiscard]] bool is_tg_available() const; // mutex held; connects, false (logged) when that fails or the unit has no tracking generator
  [[nodiscard]] bool is_gnss_installed() const;
  [[nodiscard]] bool is_tg_installed() const;
  [[nodiscard]] uint64_t tick_rate_hz() const;
  [[nodiscard]] std::vector<ClockSource> clock_sources() const;
  [[nodiscard]] std::vector<TimeSource> time_sources() const;
  // all under mutex (the API is not documented thread safe; the caller changes settings from another thread than the reader)
  void start(RxStream &stream); // the open RX stream
  void stop();
  [[nodiscard]] bool is_streaming() const;
  void apply_gnss();               // GNSS enable, system, antenna power, time alignment: only with GNSS hardware
  void apply_if_streaming();       // a setting changed: the API wants the device stopped for it, so a running stream restarts
  void apply_tg();                 // tracking generator enable and level, applied at once (no restart), only with the hardware
  void set_tx_active(bool active); // mutex held
  [[nodiscard]] bool is_tg_on() const;
  [[nodiscard]] bool is_preamp_on() const;
  [[nodiscard]] long long ticks_to_ns(uint64_t ticks) const;
  [[nodiscard]] long long block_time_ns() const;
  [[nodiscard]] bool fetch_block();                     // the next IQ block, if one is ready
  void agc_update(Agc &state);                          // after a new block; may restart the stream
  void check(int status, char const *what) const;       // throws on an error status
  void warn_failed(int status, char const *what) const; // logs an error status
  [[nodiscard]] SoapySDR::Stream *rx_handle();          // a stream handle is opaque to SoapySDR: the address of the stream state the device owns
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
