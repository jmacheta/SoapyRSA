// RsaDevice against the fake RSA API (test/fake_rsa): no hardware, no SDK. What the real library does differently is in README.md.
#include <SoapySDR/Formats.hpp>
#include <SoapySDR/Logger.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>

#include "fake_rsa.hpp"
#include "rsa_device.hpp"

using namespace soapy_rsa;
namespace fake = fake_rsa;

static int failures = 0;
#define CHECK(cond) \
  do { \
    if(!(cond)) { \
      std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
      ++failures; \
    } \
  } while(0)

constexpr long kTimeout_us = 20000;

// a test starts with nothing held and no idle time (the device disconnects when it is destroyed), unless it sets one
static void fresh() {
  drop_connection();
  set_keep_alive(std::chrono::milliseconds::zero());
  fake::reset();
}

// through the base class: it carries the default arguments of the Soapy calls
static std::unique_ptr<SoapySDR::Device> open_device(SoapySDR::Kwargs args = {}) {
  fresh();
  return std::make_unique<RsaDevice>(args);
}

static void test_find() {
  fresh();
  auto const found = find_devices({});
  CHECK(found.size() == 1);
  CHECK(found[0].at("driver") == "rsa" && found[0].at("serial") == "B012345" && found[0].at("type") == "RSA507A");
  CHECK(found[0].at("label") == "Tektronix RSA507A B012345");
  CHECK(find_devices({{"serial", "other"}}).empty());
}

static void test_refuses_api_2() {
  fresh();
  fake::state().api_version = "2.0.0096";
  auto const loaded = load_api();
  CHECK(!loaded && loaded.error().find("2.0.0096") != std::string::npos);
  fresh();
  CHECK(load_api().has_value());
}

static void test_rates_gain_frequency() {
  auto dev = open_device();
  auto const rates = dev->listSampleRates(SOAPY_SDR_RX, 0);
  CHECK(rates.size() == 13 && rates.front() == 56e6 / 4096 && rates.back() == 56e6);
  dev->setSampleRate(SOAPY_SDR_RX, 0, 13.9e6); // nearest
  CHECK(dev->getSampleRate(SOAPY_SDR_RX, 0) == 14e6);
  CHECK(std::abs(dev->getBandwidth(SOAPY_SDR_RX, 0) - 10e6) < 1);
  dev->setBandwidth(SOAPY_SDR_RX, 0, 1e6); // ignored
  CHECK(dev->getSampleRate(SOAPY_SDR_RX, 0) == 14e6);
  dev->setGain(SOAPY_SDR_RX, 0, 500);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0) == 160);
  dev->setGain(SOAPY_SDR_RX, 0, 20);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0) == 20);
  auto const range = dev->getFrequencyRange(SOAPY_SDR_RX, 0);
  CHECK(range.size() == 1 && range[0].maximum() == 7.5e9 && range[0].minimum() == 9e3);
  dev->setFrequency(SOAPY_SDR_RX, 0, 8e9); // clamped, no throw: hosts like SDR++ do not catch
  CHECK(dev->getFrequency(SOAPY_SDR_RX, 0) == 7.5e9);
  dev->setFrequency(SOAPY_SDR_RX, 0, 1.822388113e-314); // SDR++ 1.2 soapy_source, uninitialised: ignored
  CHECK(dev->getFrequency(SOAPY_SDR_RX, 0) == 7.5e9);
  CHECK(dev->listAntennas(SOAPY_SDR_RX, 0) == std::vector<std::string>{"RF"});
  CHECK(dev->getNumChannels(SOAPY_SDR_TX) == 0); // no tracking generator in the fake by default
}

static void test_cf32_scale_and_timestamp() {
  auto dev = open_device();
  // 0 dBm into 50 ohm is |x| = 1 in the fake; the reference level is -30 dBm by default, so |x| = 1 is 30 dB over it: 31.6 in CF32
  fake::state().signal.assign(16384, std::complex<float>(0.5F, 0));
  fake::state().chunk = 4096;
  dev->setSampleRate(SOAPY_SDR_RX, 0, 14e6);
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CF32);
  CHECK(dev->activateStream(stream) == 0);
  std::vector<std::complex<float>> buf(1000);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  int n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, kTimeout_us);
  CHECK(n == 1000);
  CHECK((flags & SOAPY_SDR_HAS_TIME) != 0 && time_ns == 0);
  CHECK(std::abs(buf[0].real() - 0.5F * std::sqrt(1000.0F)) < 0.01F && buf[0].imag() == 0);
  // the rest of the 4096-pair block, then the next block: the timestamps follow the samples (14 MS/s)
  n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, kTimeout_us);
  CHECK(n == 1000 && std::abs(time_ns - 1000 * 1e9 / 14e6) < 200);
  dev->readStream(stream, buffs, buf.size(), flags, time_ns, kTimeout_us);
  dev->readStream(stream, buffs, buf.size(), flags, time_ns, kTimeout_us); // 4000 pairs read
  n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, kTimeout_us); // 96 left of block 1, block 2 next call
  CHECK(n == 96);
  n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, kTimeout_us);
  CHECK(n == 1000 && std::abs(time_ns - 4096 * 1e9 / 14e6) < 200);
  double full_scale = 0;
  CHECK(dev->getNativeStreamFormat(SOAPY_SDR_RX, 0, full_scale) == SOAPY_SDR_CS16);
  CHECK(std::abs(full_scale - 8192 * std::sqrt(1e-3)) < 1); // counts of a signal at -30 dBm
  CHECK(dev->deactivateStream(stream) == 0);
  dev->closeStream(stream);
}

static void test_cs16_timeout_and_overflow() {
  auto dev = open_device();
  fake::state().signal.assign(4096 * 4, std::complex<float>(0.25F, -0.25F));
  fake::state().chunk = 4096;
  // block 1 clean, block 2 lost samples, block 3 ADC over range (not a loss), block 4 clean
  fake::state().status_per_call = {0, RSA_API::IQSTRM_STATUS_XFER_DISCONTINUITY, RSA_API::IQSTRM_STATUS_OVERRANGE, 0};
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  dev->activateStream(stream);
  std::vector<int16_t> buf(2 * 8192);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  size_t total = 0;
  int overflows = 0;
  for(int i = 0; i < 5; ++i) {
    int n = dev->readStream(stream, buffs, 8192, flags, time_ns, kTimeout_us);
    if(n == SOAPY_SDR_OVERFLOW) {
      ++overflows;
    } else {
      CHECK(n == 4096);
      CHECK(buf[0] == 2048 && buf[1] == -2048);
      total += static_cast<size_t>(n);
    }
  }
  CHECK(total == 4 * 4096 && overflows == 1);
  CHECK(dev->readStream(stream, buffs, 8192, flags, time_ns, kTimeout_us) == SOAPY_SDR_TIMEOUT);
  dev->closeStream(stream);
}

static void test_restart_on_setting_change() {
  auto dev = open_device();
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  CHECK(fake::state().calls.find("Run") == std::string::npos); // nothing before the stream starts
  dev->setGain(SOAPY_SDR_RX, 0, 60);                           // not streaming: stored only
  dev->setFrequency(SOAPY_SDR_RX, 0, 868e6);
  CHECK(fake::state().calls.find("Run") == std::string::npos);
  dev->activateStream(stream);
  CHECK(fake::state().center_hz == 868e6 && fake::state().reference_dbm == -30 && fake::state().preamp); // auto: on at -30 dBm
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, 20); // reference level +10 dBm: preamp auto off
  CHECK(fake::state().calls == "StreamStop Stop CenterFreq AutoAtt RefLevel Preamp Run StreamStart ");
  CHECK(fake::state().reference_dbm == 10 && !fake::state().preamp);
  dev->writeSetting("preamp", "true");
  CHECK(!fake::state().preamp && dev->readSetting("preamp") == "true"); // no forced on: still off at +10 dBm
  dev->writeSetting("ref_clock", "external");
  CHECK(fake::state().ext_ref == 1);
  dev->setSampleRate(SOAPY_SDR_RX, 0, 56e6);
  CHECK(std::abs(fake::state().requested_bandwidth_hz - 40e6) < 1);
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, 20); // unchanged: no restart
  CHECK(fake::state().calls.empty());
  dev->deactivateStream(stream);
  CHECK(!fake::state().running);
  dev->closeStream(stream);
}

static void test_one_device_and_disconnect() {
  fresh();
  {
    RsaDevice dev({});
    CHECK(!fake::state().connected); // lazy: nothing yet
    dev.getHardwareTime();
    CHECK(fake::state().connected);
    bool threw = false;
    try {
      RsaDevice second({});
    } catch(std::runtime_error const &) {
      threw = true;
    }
    CHECK(threw);
    CHECK(find_devices({}).size() == 1); // from memory: no Search while open
  }
  CHECK(!fake::state().connected);
}

// AGC: a strong signal raises the reference level at once, a weak one lowers it after 1 s of stream; the bandwidth is no setting
static void test_agc_and_bandwidth() {
  auto dev = open_device();
  CHECK(dev->listBandwidths(SOAPY_SDR_RX, 0).empty());
  CHECK(dev->hasGainMode(SOAPY_SDR_RX, 0) && !dev->getGainMode(SOAPY_SDR_RX, 0));
  dev->setSampleRate(SOAPY_SDR_RX, 0, 3.5e6); // the lowest rate of the fake: 1 s of stream is 3.5 M samples
  auto read_all = [&](size_t samples) {
    auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CF32);
    dev->setGainMode(SOAPY_SDR_RX, 0, true);
    dev->activateStream(stream);
    std::vector<float> buf(2 * 4096);
    void *buffs[] = {buf.data()};
    int flags = 0;
    long long time_ns = 0;
    for(size_t got = 0; got < samples;) {
      int const n = dev->readStream(stream, buffs, 4096, flags, time_ns, kTimeout_us);
      if(n == SOAPY_SDR_TIMEOUT) {
        break;
      }
      got += n > 0 ? static_cast<size_t>(n) : 0;
    }
    dev->closeStream(stream);
  };
  dev->setGain(SOAPY_SDR_RX, 0, 60); // reference level -30 dBm
  fake::state().signal.assign(8 * 4096, std::complex<float>(0.1F, 0.0F)); // -20 dBm
  read_all(4096);
  CHECK(fake::state().reference_dbm == -10); // -30 -> -20 (peak +10 dBFS) -> -10 (peak 0 dBFS > -1) -> stays (-10 dBFS)
  CHECK(dev->getGain(SOAPY_SDR_RX, 0) == 40);
  fresh();
  fake::state().signal.assign(7700000, std::complex<float>(0.001F, 0.0F)); // -60 dBm
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  read_all(7700000);
  CHECK(fake::state().reference_dbm == -50); // -30 dBFS for 0.25 s: -20 dB to -50 dBm (the floor), where the peak reads -10 dBFS
}

// REF and ATT elements: ATT is a negative gain (-51..0), turns auto attenuation off; REF and the AGC turn it back on; the overall gain stays REF
static void test_gain_elements() {
  auto dev = open_device();
  CHECK((dev->listGains(SOAPY_SDR_RX, 0) == std::vector<std::string>{"REF", "ATT"}));
  CHECK(dev->getGainRange(SOAPY_SDR_RX, 0, "ATT").minimum() == -51 && dev->getGainRange(SOAPY_SDR_RX, 0, "ATT").maximum() == 0);
  CHECK(dev->getGainRange(SOAPY_SDR_RX, 0).maximum() == 160); // the overall gain is REF, not the sum of the elements
  dev->setGain(SOAPY_SDR_RX, 0, 40);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0) == 40 && dev->getGain(SOAPY_SDR_RX, 0, "REF") == 40);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0, "ATT") == 0);
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->activateStream(stream);
  CHECK(fake::state().auto_attenuation);
  CHECK(dev->readSetting("att_auto") == "true");
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -20.4); // att_auto on: kept, not applied, no restart
  CHECK(fake::state().calls.empty() && fake::state().auto_attenuation);
  dev->writeSetting("att_auto", "false"); // restarts with the kept value, rounded to the 1 dB step
  CHECK(fake::state().calls == "StreamStop Stop CenterFreq AutoAtt RefLevel Att Preamp Run StreamStart ");
  CHECK(!fake::state().auto_attenuation && fake::state().attenuator_db == -20);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0, "ATT") == -20); // read back from the device, same sign
  dev->setGain(SOAPY_SDR_RX, 0, 60); // REF leaves the manual attenuation alone
  CHECK(!fake::state().auto_attenuation && fake::state().attenuator_db == -20);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -99);
  CHECK(fake::state().attenuator_db == -51);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", 10); // a positive gain is no attenuation
  CHECK(fake::state().attenuator_db == 0 && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == 0);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -51);
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -51); // unchanged: no restart
  CHECK(fake::state().calls.empty());
  dev->setGainMode(SOAPY_SDR_RX, 0, true); // the AGC moves REF only: the manual attenuation stays
  CHECK(!fake::state().auto_attenuation);
  dev->setGainMode(SOAPY_SDR_RX, 0, false);
  dev->writeSetting("att_auto", "true");
  CHECK(fake::state().auto_attenuation && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == -13); // what the device chose at -30 dBm
  dev->setGain(SOAPY_SDR_RX, 0, "NOPE", 3); // no throw
  dev->setGain(SOAPY_SDR_RX, 0, "PREAMP", 1); // gone
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", std::nan(""));
  CHECK(fake::state().auto_attenuation);
  dev->closeStream(stream);
}

// The preamp setting is a bool; auto/on/off stay accepted; true means on at reference level <= -10 dBm, false always off
static void test_preamp_setting() {
  auto dev = open_device();
  auto const info = dev->getSettingInfo();
  CHECK(info.size() == 5 && info[1].key == "att_auto" && info[0].key == "preamp" && info[0].type == SoapySDR::ArgInfo::BOOL && info[0].value == "true" && info[0].name == "RF preamp");
  CHECK(dev->readSetting("preamp") == "true");
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  dev->activateStream(stream);
  CHECK(fake::state().preamp);
  dev->setGain(SOAPY_SDR_RX, 0, 20); // reference level +10 dBm
  CHECK(!fake::state().preamp);
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  dev->writeSetting("preamp", "false");
  CHECK(!fake::state().preamp && dev->readSetting("preamp") == "false");
  dev->writeSetting("preamp", "true");
  CHECK(fake::state().preamp && dev->readSetting("preamp") == "true");
  dev->writeSetting("preamp", "off");
  CHECK(!fake::state().preamp && dev->readSetting("preamp") == "false");
  dev->writeSetting("preamp", "on");
  CHECK(fake::state().preamp && dev->readSetting("preamp") == "true");
  dev->writeSetting("preamp", "off");
  dev->writeSetting("preamp", "auto");
  CHECK(fake::state().preamp);
  dev->writeSetting("preamp", "maybe"); // ignored, no throw
  CHECK(dev->readSetting("preamp") == "true");
  dev->closeStream(stream);
  dev.reset();
  fresh();
  RsaDevice off({{"preamp", "off"}});
  CHECK(off.readSetting("preamp") == "false");
}

// The AGC owns the gains: setGain is ignored while the gain mode is automatic, and works again right after it is turned off
static void test_agc_ignores_setgain() {
  auto dev = open_device();
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  dev->setGainMode(SOAPY_SDR_RX, 0, true);
  dev->setGain(SOAPY_SDR_RX, 0, 20);
  dev->setGain(SOAPY_SDR_RX, 0, "REF", 20);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -30);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0) == 60 && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == 0);
  dev->setGainMode(SOAPY_SDR_RX, 0, false); // SDR++ then sets every element again
  dev->writeSetting("att_auto", "false");
  dev->setGain(SOAPY_SDR_RX, 0, "REF", 20);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -30);
  CHECK(dev->getGain(SOAPY_SDR_RX, 0) == 20 && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == -30);
}

// Tracking generator as TX channel 0
static void test_tracking_generator() {
  auto none = open_device(); // no hardware in the fake by default
  CHECK(none->getNumChannels(SOAPY_SDR_TX) == 0 && none->listGains(SOAPY_SDR_TX, 0).empty() && none->getSettingInfo().size() == 5);
  none->writeSetting("tg_enable", "true"); // ignored
  CHECK(!fake::state().tg_enabled);
  bool threw = false;
  try {
    none->setupStream(SOAPY_SDR_TX, SOAPY_SDR_CF32);
  } catch(std::invalid_argument const &) {
    threw = true;
  }
  CHECK(threw);
  none.reset();

  fresh();
  fake::state().tg_installed = true;
  fake::state().tg_enabled = true; // left on by someone: off at open
  std::unique_ptr<SoapySDR::Device> dev = std::make_unique<RsaDevice>(SoapySDR::Kwargs{});
  CHECK(dev->getNumChannels(SOAPY_SDR_TX) == 1 && !fake::state().tg_enabled && // connects
         dev->listAntennas(SOAPY_SDR_TX, 0) == std::vector<std::string>{"TG"} && dev->getAntenna(SOAPY_SDR_TX, 0) == "TG");
  CHECK(dev->listGains(SOAPY_SDR_TX, 0) == std::vector<std::string>{"TG"});
  auto const range = dev->getGainRange(SOAPY_SDR_TX, 0, "TG");
  CHECK(range.minimum() == -43 && range.maximum() == -3);
  CHECK(!dev->hasGainMode(SOAPY_SDR_TX, 0));
  auto const info = dev->getSettingInfo();
  CHECK(info.size() == 5 && info[2].key == "tg_enable" && info[2].type == SoapySDR::ArgInfo::BOOL && info[2].name == "Tracking generator output");
  CHECK(dev->readSetting("tg_enable") == "false");

  // frequency: shared with RX
  dev->setFrequency(SOAPY_SDR_TX, 0, 2427e6);
  CHECK(dev->getFrequency(SOAPY_SDR_RX, 0) == 2427e6 && dev->getFrequency(SOAPY_SDR_TX, 0) == 2427e6);
  dev->setFrequency(SOAPY_SDR_RX, 0, 868e6);
  CHECK(dev->getFrequency(SOAPY_SDR_TX, 0) == 868e6);

  // level
  dev->setGain(SOAPY_SDR_TX, 0, -20);
  CHECK(dev->getGain(SOAPY_SDR_TX, 0) == -20 && dev->getGain(SOAPY_SDR_TX, 0, "TG") == -20);
  dev->setGain(SOAPY_SDR_TX, 0, 10);
  CHECK(dev->getGain(SOAPY_SDR_TX, 0) == -3);
  dev->setGain(SOAPY_SDR_TX, 0, "TG", -100);
  CHECK(dev->getGain(SOAPY_SDR_TX, 0) == -43);
  dev->setGain(SOAPY_SDR_TX, 0, "TG", -20);
  dev->setGain(SOAPY_SDR_TX, 0, "NOPE", 0); // no throw
  dev->setGain(SOAPY_SDR_TX, 0, std::nan(""));
  CHECK(dev->getGain(SOAPY_SDR_TX, 0) == -20);

  // a TX stream while RX streams: the generator follows activate/deactivate, RX keeps running
  auto *rx = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->activateStream(rx);
  CHECK(!fake::state().tg_enabled);
  auto *tx = dev->setupStream(SOAPY_SDR_TX, SOAPY_SDR_CF32);
  CHECK(!fake::state().tg_enabled); // nothing before activate
  fake::state().calls.clear();
  dev->activateStream(tx);
  CHECK(fake::state().tg_enabled && fake::state().tg_level_dbm == -20 && fake::state().running);
  CHECK(fake::state().calls == "TgEnable TgLevel "); // no restart of the receiver
  dev->setGain(SOAPY_SDR_TX, 0, -25); // live
  CHECK(fake::state().tg_level_dbm == -25 && fake::state().calls.find("Stop") == std::string::npos);
  dev->setGain(SOAPY_SDR_TX, 0, -20);
  dev->setSampleRate(SOAPY_SDR_TX, 0, 1e6);
  std::vector<std::complex<float>> samples(1000);
  void const *buffs[] = {samples.data()};
  int flags = 0;
  auto const begin = std::chrono::steady_clock::now();
  for(int i = 0; i < 5; ++i) {
    CHECK(dev->writeStream(tx, buffs, samples.size(), flags, 0, 100000) == 1000);
  }
  CHECK(std::chrono::steady_clock::now() - begin >= std::chrono::milliseconds(4)); // 5 x 1000 samples at 1 MS/s: paced to 5 ms
  dev->deactivateStream(tx);
  CHECK(!fake::state().tg_enabled && fake::state().running);
  CHECK(dev->writeStream(tx, buffs, samples.size(), flags, 0, 1000) == SOAPY_SDR_STREAM_ERROR);
  dev->activateStream(tx);
  CHECK(fake::state().tg_enabled);
  dev->closeStream(tx);
  CHECK(!fake::state().tg_enabled);

  // tg_enable for hosts without a TX stream
  dev->writeSetting("tg_enable", "true");
  CHECK(fake::state().tg_enabled && dev->readSetting("tg_enable") == "true");
  dev->writeSetting("tg_enable", "false");
  CHECK(!fake::state().tg_enabled);
  dev->writeSetting("tg_enable", "bogus"); // ignored
  dev->writeSetting("tg_enable", "true");
  dev->closeStream(rx);
  dev.reset(); // off at close
  CHECK(!fake::state().tg_enabled);
}

static void test_clock_source_and_time() {
  auto dev = open_device();
  CHECK((dev->listClockSources() == std::vector<std::string>{"internal", "external"})); // no GNSS hardware in the fake
  CHECK(dev->getClockSource() == "internal");
  dev->setClockSource("gnss"); // not offered: ignored
  CHECK(dev->getClockSource() == "internal");
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->activateStream(stream);
  CHECK(fake::state().ext_ref == 0);
  dev->setClockSource("external");
  CHECK(fake::state().ext_ref == 1 && dev->getClockSource() == "external" && dev->readSetting("ref_clock") == "external");
  dev->writeSetting("ref_clock", "internal"); // the alias
  CHECK(fake::state().ext_ref == 0 && dev->getClockSource() == "internal");
  fake::state().ext_ref_no_signal = true; // no reference connected: the stream keeps running on the internal one
  dev->setClockSource("external");
  CHECK(dev->getClockSource() == "internal" && fake::state().running && fake::state().ext_ref == 0);
  fake::state().ext_ref_no_signal = false;
  dev->writeSetting("ref_clock", "bogus"); // ignored, no throw
  dev->writeSetting("nope", "1");
  dev->closeStream(stream);
  dev.reset();
  fresh();
  fake::state().gnss_installed = true;
  RsaDevice with_gnss({});
  CHECK((with_gnss.listClockSources() == std::vector<std::string>{"internal", "external"})); // not known before the connection
  with_gnss.setClockSource("gnss");
  CHECK((with_gnss.listClockSources() == std::vector<std::string>{"internal", "external", "gnss"}));
  auto *s2 = with_gnss.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
  with_gnss.activateStream(s2, 0, 0, 0);
  CHECK(fake::state().ext_ref == 2);
  with_gnss.closeStream(s2);
}

static void test_gnss_optional() {
  auto dev = open_device();
  CHECK(dev->listTimeSources().empty() && dev->getSettingInfo().size() == 5);
  dev->writeSetting("gnss_antenna_power", "true"); // no hardware: ignored
  CHECK(!fake::state().gnss_antenna_power);
  dev.reset();
  fresh();
  fake::state().gnss_installed = true;
  RsaDevice gnss({});
  gnss.setTimeSource("internal"); // no connect
  CHECK(gnss.listTimeSources().empty());
  gnss.setTimeSource("gnss"); // connects
  gnss.setTimeSource("internal");
  CHECK(gnss.getSettingInfo().size() == 5 && gnss.readSetting("gnss_antenna_power") == "false" && gnss.readSetting("gnss_system") == "gps+glonass");
  CHECK((gnss.listTimeSources() == std::vector<std::string>{"internal", "gnss"}) && gnss.getTimeSource() == "internal");
  auto *stream = gnss.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  gnss.activateStream(stream, 0, 0, 0);
  CHECK(!fake::state().gnss_enabled); // nothing asked: the receiver stays off
  gnss.writeSetting("gnss_antenna_power", "true");
  gnss.writeSetting("gnss_system", "gps");
  gnss.writeSetting("gnss_system", "bogus"); // ignored
  CHECK(fake::state().gnss_enabled && fake::state().gnss_antenna_power && fake::state().gnss_system == 3);
  gnss.setTimeSource("gnss");
  CHECK(fake::state().gnss_time_align && gnss.getTimeSource() == "gnss");
  gnss.setTimeSource("internal");
  gnss.writeSetting("gnss_antenna_power", "false");
  CHECK(!fake::state().gnss_enabled && !fake::state().gnss_antenna_power && !fake::state().gnss_time_align);
  gnss.closeStream(stream);
}

static void test_hardware_time() {
  auto dev = open_device();
  CHECK(dev->hasHardwareTime());
  fake::state().timestamp = 224000000; // 2 s at 112 MHz
  CHECK(dev->getHardwareTime() == 2000000000LL);
  fake::state().timestamp = 112000001;
  CHECK(dev->getHardwareTime() == 1000000008LL); // 1 tick = 8.93 ns, truncated
  fake::state().sensor_calls_fail = true; // no throw
  dev->getHardwareTime();
}

static void test_sensors() {
  auto dev = open_device();
  auto const keys = dev->listSensors();
  CHECK(std::ranges::find(keys, "over_temperature") != keys.end() && std::ranges::find(keys, "gnss_locked") != keys.end());
  CHECK(dev->readSensor("gnss_locked").starts_with("error: ")); // no GNSS hardware
  for(auto const &key : keys) {
    CHECK(dev->getSensorInfo(key).key == key && !dev->getSensorInfo(key).name.empty());
  }
  CHECK(dev->readSensor("over_temperature") == "false" && dev->readSensor("warmed_up") == "true" && dev->readSensor("alignment_needed") == "false");
  fake::state().over_temperature = true;
  fake::state().alignment_needed = true;
  CHECK(dev->readSensor("over_temperature") == "true" && dev->readSensor("alignment_needed") == "true");
  CHECK(dev->readSensor("reference_level_dbm") == "-30");
  dev->setGain(SOAPY_SDR_RX, 0, 50);
  CHECK(dev->readSensor("reference_level_dbm") == "-20");
  CHECK(dev->readSensor("ref_locked") == "false");
  fake::state().ext_ref = 1;
  fake::state().ext_ref_hz = 10e6;
  CHECK(dev->readSensor("ref_locked") == "true");
  CHECK(dev->readSensor("external_power") == "true" && dev->readSensor("battery_percent") == "80");
  fake::state().battery_present = false;
  CHECK(dev->readSensor("battery_percent").empty());
  // adc_overrange follows the last block
  CHECK(dev->readSensor("adc_overrange") == "false");
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(8192, std::complex<float>(0, 0));
  fake::state().status_per_call = {RSA_API::IQSTRM_STATUS_OVERRANGE, 0};
  dev->activateStream(stream);
  std::vector<int16_t> buf(2 * 4096);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  dev->readStream(stream, buffs, 4096, flags, time_ns, kTimeout_us);
  CHECK(dev->readSensor("adc_overrange") == "true");
  dev->readStream(stream, buffs, 4096, flags, time_ns, kTimeout_us);
  CHECK(dev->readSensor("adc_overrange") == "false");
  dev->closeStream(stream);
  // failing calls: an error string, no throw
  fake::state().sensor_calls_fail = true;
  for(auto const &key : {"over_temperature", "warmed_up", "alignment_needed", "external_power", "battery_percent"}) {
    CHECK(dev->readSensor(key).starts_with("error: "));
  }
  CHECK(dev->readSensor("bogus").starts_with("error: "));
  // GNSS sensor only with the hardware
  dev.reset();
  fresh();
  fake::state().gnss_installed = true;
  fake::state().gnss_lock = true;
  RsaDevice with_gnss({});
  auto const gnss_keys = with_gnss.listSensors();
  CHECK(std::ranges::find(gnss_keys, "gnss_locked") != gnss_keys.end() && with_gnss.readSensor("gnss_locked") == "true");
}

static size_t count(std::string const &text, std::string const &what) {
  size_t n = 0;
  for(auto at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
    ++n;
  }
  return n;
}

// Nothing connects until a call needs the hardware; the optional settings are listed all the same
static void test_lazy_connect() {
  auto dev = open_device();
  auto &calls = fake::state().calls;
  dev->listAntennas(SOAPY_SDR_RX, 0);
  dev->listGains(SOAPY_SDR_RX, 0);
  dev->getGainRange(SOAPY_SDR_RX, 0, "REF");
  dev->listSampleRates(SOAPY_SDR_RX, 0);
  dev->listBandwidths(SOAPY_SDR_RX, 0);
  dev->hasGainMode(SOAPY_SDR_RX, 0);
  dev->getGain(SOAPY_SDR_RX, 0, "ATT");
  dev->setFrequency(SOAPY_SDR_RX, 0, 100e6);
  dev->listClockSources();
  dev->writeSetting("gnss_system", "gps");
  auto const info = dev->getSettingInfo();
  std::vector<std::string> keys{};
  for(auto const &entry : info) {
    keys.push_back(entry.key);
  }
  CHECK((keys == std::vector<std::string>{"preamp", "att_auto", "tg_enable", "gnss_antenna_power", "gnss_system"}));
  CHECK((dev->listClockSources() == std::vector<std::string>{"internal", "external"}));
  CHECK(count(calls, "Connect") == 0 && !fake::state().connected);
  // no option in the fake: connects, ignores
  dev->writeSetting("tg_enable", "true");
  CHECK(fake::state().connected && !fake::state().tg_enabled && dev->readSetting("tg_enable") == "false");
  CHECK(dev->getNumChannels(SOAPY_SDR_TX) == 0 && count(calls, "Connect") == 1);
}

// The connection outlives the device for the idle time; the next device of the same serial reuses it
static void test_keep_alive() {
  fresh();
  set_keep_alive(std::chrono::milliseconds(300));
  auto &calls = fake::state().calls;
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  {
    RsaDevice dev({});
    auto *stream = dev.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
    dev.activateStream(stream, 0, 0, 0);
    CHECK(fake::state().running);
    // gone with the stream still running: it stops at once
  }
  CHECK(!fake::state().running && fake::state().connected && count(calls, "Disconnect") == 0);
  {
    RsaDevice dev({});
    CHECK(find_devices({}).size() == 1);
    dev.getHardwareTime();
    auto *stream = dev.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
    dev.activateStream(stream, 0, 0, 0);
    CHECK(fake::state().running);
    dev.closeStream(stream);
  }
  CHECK(count(calls, "Connect") == 1 && count(calls, "Disconnect") == 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(700)); // idle time over
  CHECK(!fake::state().connected && count(calls, "Disconnect") == 1);
  {
    RsaDevice dev({});
    dev.getHardwareTime();
  }
  CHECK(count(calls, "Connect") == 2 && fake::state().connected);
  // the idle time restarts with every release: still held 200 ms after the second release
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(fake::state().connected);
  // another serial (the fake knows one only): disconnects the held one first
  bool threw = false;
  try {
    RsaDevice other({{"serial", "B000000"}});
  } catch(std::runtime_error const &) {
    threw = true;
  }
  CHECK(threw && !fake::state().connected);
  // a tracking generator on a held connection is off
  fresh();
  set_keep_alive(std::chrono::seconds(10));
  fake::state().tg_installed = true;
  {
    RsaDevice dev({});
    dev.writeSetting("tg_enable", "true");
    CHECK(fake::state().tg_enabled);
  }
  CHECK(!fake::state().tg_enabled && fake::state().connected);
  drop_connection();
  CHECK(!fake::state().connected);
}

int main() {
  SoapySDR::setLogLevel(SOAPY_SDR_ERROR);
  test_find();
  test_refuses_api_2();
  test_rates_gain_frequency();
  test_cf32_scale_and_timestamp();
  test_cs16_timeout_and_overflow();
  test_restart_on_setting_change();
  test_one_device_and_disconnect();
  test_agc_and_bandwidth();
  test_gain_elements();
  test_preamp_setting();
  test_agc_ignores_setgain();
  test_tracking_generator();
  test_clock_source_and_time();
  test_gnss_optional();
  test_hardware_time();
  test_sensors();
  test_lazy_connect();
  test_keep_alive();
  std::printf(failures == 0 ? "all tests passed\n" : "%d checks failed\n", failures);
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
