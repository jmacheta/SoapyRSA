// RsaDevice against the fake RSA API (tests/fake_rsa): no hardware, no SDK. What the real library does differently is in doc/rsa507a.md.
#include <SoapySDR/Formats.hpp>
#include <SoapySDR/Logger.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <tuple>

#include <gtest/gtest.h>

#include "fake_rsa.hpp"
#include "soapy_rsa/rsa_device.hpp"
#include "soapy_rsa_private/library.hpp"
#include "soapy_rsa_private/rsa_api.hpp"

// the log of the module is noise in the test output
namespace {
[[maybe_unused]] bool const quiet = (SoapySDR::setLogLevel(SOAPY_SDR_ERROR), true);
}

using namespace soapy_rsa;
namespace fake = fake_rsa;

constexpr long timeout_us = 20000;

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

TEST(RsaDevice, Find) {
  fresh();
  auto const found = find_devices({});
  EXPECT_TRUE(found.size() == 1);
  EXPECT_TRUE(found[0].at("driver") == "rsa" && found[0].at("serial") == "B012345" && found[0].at("type") == "RSA507A");
  EXPECT_TRUE(found[0].at("label") == "Tektronix RSA507A B012345");
  EXPECT_TRUE(find_devices({{"serial", "other"}}).empty());
}

TEST(RsaDevice, ApiVersions) {
  fresh();
  fake::state().api_version = "2.0.0096";
  auto const loaded = load_api();
  EXPECT_TRUE(!loaded.has_value() && loaded.error().find("2.0.0096") != std::string::npos);
  EXPECT_TRUE(check_api_version("1.0.0014").has_value());
  EXPECT_TRUE(check_api_version("3.23.0022.0").has_value());
  EXPECT_TRUE(check_api_version("5.6.0295.0").has_value());
  fresh();
  EXPECT_TRUE(load_api().has_value());
}

TEST(RsaDevice, RatesGainFrequency) {
  auto dev = open_device();
  auto const rates = dev->listSampleRates(SOAPY_SDR_RX, 0);
  EXPECT_TRUE(rates.size() == 13 && rates.front() == 56e6 / 4096 && rates.back() == 56e6);
  dev->setSampleRate(SOAPY_SDR_RX, 0, 13.9e6); // nearest
  EXPECT_TRUE(dev->getSampleRate(SOAPY_SDR_RX, 0) == 14e6);
  EXPECT_TRUE(std::abs(dev->getBandwidth(SOAPY_SDR_RX, 0) - 10e6) < 1);
  dev->setBandwidth(SOAPY_SDR_RX, 0, 1e6); // ignored
  EXPECT_TRUE(dev->getSampleRate(SOAPY_SDR_RX, 0) == 14e6);
  dev->setGain(SOAPY_SDR_RX, 0, 500);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0) == 160);
  dev->setGain(SOAPY_SDR_RX, 0, 20);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0) == 20);
  auto const range = dev->getFrequencyRange(SOAPY_SDR_RX, 0);
  EXPECT_TRUE(range.size() == 1 && range[0].maximum() == 7.5e9 && range[0].minimum() == 9e3);
  dev->setFrequency(SOAPY_SDR_RX, 0, 8e9); // clamped, no throw: hosts like SDR++ do not catch
  EXPECT_TRUE(dev->getFrequency(SOAPY_SDR_RX, 0) == 7.5e9);
  dev->setFrequency(SOAPY_SDR_RX, 0, 1.822388113e-314); // SDR++ 1.2 soapy_source, uninitialized: ignored
  EXPECT_TRUE(dev->getFrequency(SOAPY_SDR_RX, 0) == 7.5e9);
  EXPECT_TRUE(dev->listAntennas(SOAPY_SDR_RX, 0) == std::vector<std::string>{"RF"});
  EXPECT_TRUE(dev->getNumChannels(SOAPY_SDR_TX) == 0); // no tracking generator in the fake by default
}

TEST(RsaDevice, Cf32ScaleAndTimestamp) {
  auto dev = open_device();
  // 0 dBm into 50 ohm is |x| = 1 in the fake; the reference level is -30 dBm by default, so |x| = 1 is 30 dB over it: 31.6 in CF32
  fake::state().signal.assign(16384, std::complex<float>(0.5F, 0));
  fake::state().chunk = 4096;
  dev->setSampleRate(SOAPY_SDR_RX, 0, 14e6);
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CF32);
  EXPECT_TRUE(dev->activateStream(stream) == 0);
  std::vector<std::complex<float>> buf(1000);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  int n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us);
  EXPECT_TRUE(n == 1000);
  EXPECT_TRUE((flags & SOAPY_SDR_HAS_TIME) != 0 && time_ns == 0);
  EXPECT_TRUE(std::abs(buf[0].real() - 0.5F * std::sqrt(1000.0F)) < 0.01F && buf[0].imag() == 0);
  // the rest of the 4096-pair block, then the next block: the timestamps follow the samples (14 MS/s)
  n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us);
  EXPECT_TRUE(n == 1000 && std::abs(static_cast<double>(time_ns) - 1000 * 1e9 / 14e6) < 200);
  dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us);
  dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us);     // 4000 pairs read
  n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us); // 96 left of block 1, block 2 next call
  EXPECT_TRUE(n == 96);
  n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us);
  EXPECT_TRUE(n == 1000 && std::abs(static_cast<double>(time_ns) - 4096 * 1e9 / 14e6) < 200);
  double full_scale = 0;
  EXPECT_TRUE(dev->getNativeStreamFormat(SOAPY_SDR_RX, 0, full_scale) == SOAPY_SDR_CS16);
  EXPECT_TRUE(std::abs(full_scale - 8192 * std::sqrt(1e-3)) < 1); // counts of a signal at -30 dBm
  EXPECT_TRUE(dev->deactivateStream(stream) == 0);
  dev->closeStream(stream);
}

TEST(RsaDevice, Cs16TimeoutAndOverflow) {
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
    int n = dev->readStream(stream, buffs, 8192, flags, time_ns, timeout_us);
    if(n == SOAPY_SDR_OVERFLOW) {
      ++overflows;
    } else {
      EXPECT_TRUE(n == 4096);
      EXPECT_TRUE(buf[0] == 2048 && buf[1] == -2048);
      total += static_cast<size_t>(n);
    }
  }
  EXPECT_TRUE(total == 4 * 4096 && overflows == 1);
  EXPECT_TRUE(dev->readStream(stream, buffs, 8192, flags, time_ns, timeout_us) == SOAPY_SDR_TIMEOUT);
  dev->closeStream(stream);
}

TEST(RsaDevice, RestartOnSettingChange) {
  auto dev = open_device();
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  EXPECT_TRUE(fake::state().calls.find("Run") == std::string::npos); // nothing before the stream starts
  dev->setGain(SOAPY_SDR_RX, 0, 60);                                 // not streaming: stored only
  dev->setFrequency(SOAPY_SDR_RX, 0, 868e6);
  EXPECT_TRUE(fake::state().calls.find("Run") == std::string::npos);
  dev->activateStream(stream);
  EXPECT_TRUE(fake::state().center_hz == 868e6 && fake::state().reference_dbm == -30 && fake::state().preamp); // auto: on at -30 dBm
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, 20); // reference level +10 dBm: preamp auto off
  EXPECT_TRUE(fake::state().calls == "StreamStop Stop CenterFreq AutoAtt RefLevel Preamp Run StreamStart ");
  EXPECT_TRUE(fake::state().reference_dbm == 10 && !fake::state().preamp);
  dev->writeSetting("preamp", "true");
  EXPECT_TRUE(!fake::state().preamp && dev->readSetting("preamp") == "true"); // no forced on: still off at +10 dBm
  dev->writeSetting("ref_clock", "external");
  EXPECT_TRUE(fake::state().ext_ref == 1);
  dev->setSampleRate(SOAPY_SDR_RX, 0, 56e6);
  EXPECT_TRUE(std::abs(fake::state().requested_bandwidth_hz - 40e6) < 1);
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, 20); // unchanged: no restart
  EXPECT_TRUE(fake::state().calls.empty());
  dev->deactivateStream(stream);
  EXPECT_TRUE(!fake::state().running);
  dev->closeStream(stream);
}

TEST(RsaDevice, OneDeviceAndDisconnect) {
  fresh();
  {
    RsaDevice dev({});
    EXPECT_TRUE(!fake::state().connected); // lazy: nothing yet
    std::ignore = dev.getHardwareTime();   // connects
    EXPECT_TRUE(fake::state().connected);
    bool threw = false;
    try {
      RsaDevice second({});
    } catch(std::runtime_error const &) {
      threw = true;
    }
    EXPECT_TRUE(threw);
    EXPECT_TRUE(find_devices({}).size() == 1); // from memory: no Search while open
  }
  EXPECT_TRUE(!fake::state().connected);
}

// AGC: a strong signal raises the reference level at once, a weak one lowers it after 1 s of stream; the bandwidth is no setting
TEST(RsaDevice, AgcAndBandwidth) {
  auto dev = open_device();
  EXPECT_TRUE(dev->listBandwidths(SOAPY_SDR_RX, 0).empty());
  EXPECT_TRUE(dev->hasGainMode(SOAPY_SDR_RX, 0) && !dev->getGainMode(SOAPY_SDR_RX, 0));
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
      int const n = dev->readStream(stream, buffs, 4096, flags, time_ns, timeout_us);
      if(n == SOAPY_SDR_TIMEOUT) {
        break;
      }
      got += n > 0 ? static_cast<size_t>(n) : 0;
    }
    dev->closeStream(stream);
  };
  dev->setGain(SOAPY_SDR_RX, 0, 60);                                      // reference level -30 dBm
  fake::state().signal.assign(8 * 4096, std::complex<float>(0.1F, 0.0F)); // -20 dBm
  read_all(4096);
  EXPECT_TRUE(fake::state().reference_dbm == -10); // -30 -> -20 (peak +10 dBFS) -> -10 (peak 0 dBFS > -1) -> stays (-10 dBFS)
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0) == 40);
  fresh();
  fake::state().signal.assign(7700000, std::complex<float>(0.001F, 0.0F)); // -60 dBm
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  read_all(7700000);
  EXPECT_TRUE(fake::state().reference_dbm == -50); // -30 dBFS for 0.25 s: -20 dB to -50 dBm (the floor), where the peak reads -10 dBFS
}

// REF and ATT elements: ATT is a negative gain (-51..0), turns auto attenuation off; REF and the AGC turn it back on; the overall gain stays REF
TEST(RsaDevice, GainElements) {
  auto dev = open_device();
  EXPECT_TRUE((dev->listGains(SOAPY_SDR_RX, 0) == std::vector<std::string>{"REF", "ATT"}));
  EXPECT_TRUE(dev->getGainRange(SOAPY_SDR_RX, 0, "ATT").minimum() == -51 && dev->getGainRange(SOAPY_SDR_RX, 0, "ATT").maximum() == 0);
  EXPECT_TRUE(dev->getGainRange(SOAPY_SDR_RX, 0).maximum() == 160); // the overall gain is REF, not the sum of the elements
  dev->setGain(SOAPY_SDR_RX, 0, 40);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0) == 40 && dev->getGain(SOAPY_SDR_RX, 0, "REF") == 40);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0, "ATT") == 0);
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->activateStream(stream);
  EXPECT_TRUE(fake::state().auto_attenuation);
  EXPECT_TRUE(dev->readSetting("att_auto") == "true");
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -20.4); // att_auto on: kept, not applied, no restart
  EXPECT_TRUE(fake::state().calls.empty() && fake::state().auto_attenuation);
  dev->writeSetting("att_auto", "false"); // restarts with the kept value, rounded to the 1 dB step
  EXPECT_TRUE(fake::state().calls == "StreamStop Stop CenterFreq AutoAtt RefLevel Att Preamp Run StreamStart ");
  EXPECT_TRUE(!fake::state().auto_attenuation && fake::state().attenuator_db == -20);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0, "ATT") == -20); // read back from the device, same sign
  dev->setGain(SOAPY_SDR_RX, 0, 60);                        // REF leaves the manual attenuation alone
  EXPECT_TRUE(!fake::state().auto_attenuation && fake::state().attenuator_db == -20);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -99);
  EXPECT_TRUE(fake::state().attenuator_db == -51);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", 10); // a positive gain is no attenuation
  EXPECT_TRUE(fake::state().attenuator_db == 0 && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == 0);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -51);
  fake::state().calls.clear();
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -51); // unchanged: no restart
  EXPECT_TRUE(fake::state().calls.empty());
  dev->setGainMode(SOAPY_SDR_RX, 0, true); // the AGC moves REF only: the manual attenuation stays
  EXPECT_TRUE(!fake::state().auto_attenuation);
  dev->setGainMode(SOAPY_SDR_RX, 0, false);
  dev->writeSetting("att_auto", "true");
  EXPECT_TRUE(fake::state().auto_attenuation && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == -13); // what the device chose at -30 dBm
  dev->setGain(SOAPY_SDR_RX, 0, "NOPE", 3);                                                   // no throw
  dev->setGain(SOAPY_SDR_RX, 0, "PREAMP", 1);                                                 // gone
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", std::nan(""));
  EXPECT_TRUE(fake::state().auto_attenuation);
  dev->closeStream(stream);
}

// The preamp setting is a bool; auto/on/off stay accepted; true means on at reference level <= -10 dBm, false always off
TEST(RsaDevice, PreampSetting) {
  auto dev = open_device();
  auto const info = dev->getSettingInfo();
  EXPECT_TRUE(info.size() == 5 && info[1].key == "att_auto" && info[0].key == "preamp" && info[0].type == SoapySDR::ArgInfo::BOOL &&
              info[0].value == "true" && info[0].name == "RF preamp");
  EXPECT_TRUE(dev->readSetting("preamp") == "true");
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  dev->activateStream(stream);
  EXPECT_TRUE(fake::state().preamp);
  dev->setGain(SOAPY_SDR_RX, 0, 20); // reference level +10 dBm
  EXPECT_TRUE(!fake::state().preamp);
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  dev->writeSetting("preamp", "false");
  EXPECT_TRUE(!fake::state().preamp && dev->readSetting("preamp") == "false");
  dev->writeSetting("preamp", "true");
  EXPECT_TRUE(fake::state().preamp && dev->readSetting("preamp") == "true");
  dev->writeSetting("preamp", "off");
  EXPECT_TRUE(!fake::state().preamp && dev->readSetting("preamp") == "false");
  dev->writeSetting("preamp", "on");
  EXPECT_TRUE(fake::state().preamp && dev->readSetting("preamp") == "true");
  dev->writeSetting("preamp", "off");
  dev->writeSetting("preamp", "auto");
  EXPECT_TRUE(fake::state().preamp);
  dev->writeSetting("preamp", "maybe"); // ignored, no throw
  EXPECT_TRUE(dev->readSetting("preamp") == "true");
  dev->closeStream(stream);
  dev.reset();
  fresh();
  RsaDevice off({{"preamp", "off"}});
  EXPECT_TRUE(off.readSetting("preamp") == "false");
}

// The AGC owns the gains: setGain is ignored while the gain mode is automatic, and works again right after it is turned off
TEST(RsaDevice, AgcIgnoresSetgain) {
  auto dev = open_device();
  dev->setGain(SOAPY_SDR_RX, 0, 60);
  dev->setGainMode(SOAPY_SDR_RX, 0, true);
  dev->setGain(SOAPY_SDR_RX, 0, 20);
  dev->setGain(SOAPY_SDR_RX, 0, "REF", 20);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -30);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0) == 60 && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == 0);
  dev->setGainMode(SOAPY_SDR_RX, 0, false); // SDR++ then sets every element again
  dev->writeSetting("att_auto", "false");
  dev->setGain(SOAPY_SDR_RX, 0, "REF", 20);
  dev->setGain(SOAPY_SDR_RX, 0, "ATT", -30);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_RX, 0) == 20 && dev->getGain(SOAPY_SDR_RX, 0, "ATT") == -30);
}

// Tracking generator as TX channel 0
TEST(RsaDevice, TrackingGenerator) {
  auto none = open_device(); // no hardware in the fake by default
  EXPECT_TRUE(none->getNumChannels(SOAPY_SDR_TX) == 0 && none->listGains(SOAPY_SDR_TX, 0).empty() && none->getSettingInfo().size() == 5);
  none->writeSetting("tg_enable", "true"); // ignored
  EXPECT_TRUE(!fake::state().tg_enabled);
  bool threw = false;
  try {
    none->setupStream(SOAPY_SDR_TX, SOAPY_SDR_CF32);
  } catch(std::invalid_argument const &) {
    threw = true;
  }
  EXPECT_TRUE(threw);
  none.reset();

  fresh();
  fake::state().tg_installed = true;
  fake::state().tg_enabled = true; // left on by someone: off at open
  std::unique_ptr<SoapySDR::Device> dev = std::make_unique<RsaDevice>(SoapySDR::Kwargs{});
  EXPECT_TRUE(dev->getNumChannels(SOAPY_SDR_TX) == 1 && !fake::state().tg_enabled && // connects
              dev->listAntennas(SOAPY_SDR_TX, 0) == std::vector<std::string>{"TG"} && dev->getAntenna(SOAPY_SDR_TX, 0) == "TG");
  EXPECT_TRUE(dev->listGains(SOAPY_SDR_TX, 0) == std::vector<std::string>{"TG"});
  auto const range = dev->getGainRange(SOAPY_SDR_TX, 0, "TG");
  EXPECT_TRUE(range.minimum() == -43 && range.maximum() == -3);
  EXPECT_TRUE(!dev->hasGainMode(SOAPY_SDR_TX, 0));
  auto const info = dev->getSettingInfo();
  EXPECT_TRUE(info.size() == 5 && info[2].key == "tg_enable" && info[2].type == SoapySDR::ArgInfo::BOOL &&
              info[2].name == "Tracking generator output");
  EXPECT_TRUE(dev->readSetting("tg_enable") == "false");

  // frequency: shared with RX
  dev->setFrequency(SOAPY_SDR_TX, 0, 2427e6);
  EXPECT_TRUE(dev->getFrequency(SOAPY_SDR_RX, 0) == 2427e6 && dev->getFrequency(SOAPY_SDR_TX, 0) == 2427e6);
  dev->setFrequency(SOAPY_SDR_RX, 0, 868e6);
  EXPECT_TRUE(dev->getFrequency(SOAPY_SDR_TX, 0) == 868e6);

  // level
  dev->setGain(SOAPY_SDR_TX, 0, -20);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_TX, 0) == -20 && dev->getGain(SOAPY_SDR_TX, 0, "TG") == -20);
  dev->setGain(SOAPY_SDR_TX, 0, 10);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_TX, 0) == -3);
  dev->setGain(SOAPY_SDR_TX, 0, "TG", -100);
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_TX, 0) == -43);
  dev->setGain(SOAPY_SDR_TX, 0, "TG", -20);
  dev->setGain(SOAPY_SDR_TX, 0, "NOPE", 0); // no throw
  dev->setGain(SOAPY_SDR_TX, 0, std::nan(""));
  EXPECT_TRUE(dev->getGain(SOAPY_SDR_TX, 0) == -20);

  // a TX stream while RX streams: the generator follows activate/deactivate, RX keeps running
  auto *rx = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->activateStream(rx);
  EXPECT_TRUE(!fake::state().tg_enabled);
  auto *tx = dev->setupStream(SOAPY_SDR_TX, SOAPY_SDR_CF32);
  EXPECT_TRUE(!fake::state().tg_enabled); // nothing before activate
  fake::state().calls.clear();
  dev->activateStream(tx);
  EXPECT_TRUE(fake::state().tg_enabled && fake::state().tg_level_dbm == -20 && fake::state().running);
  EXPECT_TRUE(fake::state().calls == "TgEnable TgLevel "); // no restart of the receiver
  dev->setGain(SOAPY_SDR_TX, 0, -25);                      // live
  EXPECT_TRUE(fake::state().tg_level_dbm == -25 && fake::state().calls.find("Stop") == std::string::npos);
  dev->setGain(SOAPY_SDR_TX, 0, -20);
  dev->setSampleRate(SOAPY_SDR_TX, 0, 1e6);
  std::vector<std::complex<float>> samples(1000);
  void const *buffs[] = {samples.data()};
  int flags = 0;
  auto const begin = std::chrono::steady_clock::now();
  for(int i = 0; i < 5; ++i) {
    EXPECT_TRUE(dev->writeStream(tx, buffs, samples.size(), flags, 0, 100000) == 1000);
  }
  EXPECT_TRUE(std::chrono::steady_clock::now() - begin >= std::chrono::milliseconds(4)); // 5 x 1000 samples at 1 MS/s: paced to 5 ms
  dev->deactivateStream(tx);
  EXPECT_TRUE(!fake::state().tg_enabled && fake::state().running);
  EXPECT_TRUE(dev->writeStream(tx, buffs, samples.size(), flags, 0, 1000) == SOAPY_SDR_STREAM_ERROR);
  dev->activateStream(tx);
  EXPECT_TRUE(fake::state().tg_enabled);
  dev->closeStream(tx);
  EXPECT_TRUE(!fake::state().tg_enabled);

  // tg_enable for hosts without a TX stream
  dev->writeSetting("tg_enable", "true");
  EXPECT_TRUE(fake::state().tg_enabled && dev->readSetting("tg_enable") == "true");
  dev->writeSetting("tg_enable", "false");
  EXPECT_TRUE(!fake::state().tg_enabled);
  dev->writeSetting("tg_enable", "bogus"); // ignored
  dev->writeSetting("tg_enable", "true");
  dev->closeStream(rx);
  dev.reset(); // off at close
  EXPECT_TRUE(!fake::state().tg_enabled);
}

TEST(RsaDevice, ClockSourceAndTime) {
  auto dev = open_device();
  EXPECT_TRUE((dev->listClockSources() == std::vector<std::string>{"internal", "external"})); // no GNSS hardware in the fake
  EXPECT_TRUE(dev->getClockSource() == "internal");
  dev->setClockSource("gnss"); // not offered: ignored
  EXPECT_TRUE(dev->getClockSource() == "internal");
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  dev->activateStream(stream);
  EXPECT_TRUE(fake::state().ext_ref == 0);
  dev->setClockSource("external");
  EXPECT_TRUE(fake::state().ext_ref == 1 && dev->getClockSource() == "external" && dev->readSetting("ref_clock") == "external");
  dev->writeSetting("ref_clock", "internal"); // the alias
  EXPECT_TRUE(fake::state().ext_ref == 0 && dev->getClockSource() == "internal");
  fake::state().ext_ref_no_signal = true; // no reference connected: the stream keeps running on the internal one
  dev->setClockSource("external");
  EXPECT_TRUE(dev->getClockSource() == "internal" && fake::state().running && fake::state().ext_ref == 0);
  fake::state().ext_ref_no_signal = false;
  dev->writeSetting("ref_clock", "bogus"); // ignored, no throw
  dev->writeSetting("nope", "1");
  dev->closeStream(stream);
  dev.reset();
  fresh();
  fake::state().gnss_installed = true;
  RsaDevice with_gnss({});
  EXPECT_TRUE((with_gnss.listClockSources() == std::vector<std::string>{"internal", "external"})); // not known before the connection
  with_gnss.setClockSource("gnss");
  EXPECT_TRUE((with_gnss.listClockSources() == std::vector<std::string>{"internal", "external", "gnss"}));
  auto *s2 = with_gnss.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
  EXPECT_TRUE(with_gnss.activateStream(s2, 0, 0, 0) == 0);
  EXPECT_TRUE(fake::state().ext_ref == 2);
  with_gnss.closeStream(s2);
}

TEST(RsaDevice, GnssOptional) {
  auto dev = open_device();
  EXPECT_TRUE(dev->listTimeSources().empty() && dev->getSettingInfo().size() == 5);
  dev->writeSetting("gnss_antenna_power", "true"); // no hardware: ignored
  EXPECT_TRUE(!fake::state().gnss_antenna_power);
  dev.reset();
  fresh();
  fake::state().gnss_installed = true;
  RsaDevice gnss({});
  gnss.setTimeSource("internal"); // no connect
  EXPECT_TRUE(gnss.listTimeSources().empty());
  gnss.setTimeSource("gnss"); // connects
  gnss.setTimeSource("internal");
  EXPECT_TRUE(gnss.getSettingInfo().size() == 5 && gnss.readSetting("gnss_antenna_power") == "false" &&
              gnss.readSetting("gnss_system") == "gps+glonass");
  EXPECT_TRUE((gnss.listTimeSources() == std::vector<std::string>{"internal", "gnss"}) && gnss.getTimeSource() == "internal");
  auto *stream = gnss.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  EXPECT_TRUE(gnss.activateStream(stream, 0, 0, 0) == 0);
  EXPECT_TRUE(!fake::state().gnss_enabled); // nothing asked: the receiver stays off
  gnss.writeSetting("gnss_antenna_power", "true");
  gnss.writeSetting("gnss_system", "gps");
  gnss.writeSetting("gnss_system", "bogus"); // ignored
  EXPECT_TRUE(fake::state().gnss_enabled && fake::state().gnss_antenna_power && fake::state().gnss_system == 3);
  gnss.setTimeSource("gnss");
  EXPECT_TRUE(fake::state().gnss_time_align && gnss.getTimeSource() == "gnss");
  gnss.setTimeSource("internal");
  gnss.writeSetting("gnss_antenna_power", "false");
  EXPECT_TRUE(!fake::state().gnss_enabled && !fake::state().gnss_antenna_power && !fake::state().gnss_time_align);
  gnss.closeStream(stream);
}

TEST(RsaDevice, HardwareTime) {
  auto dev = open_device();
  EXPECT_TRUE(dev->hasHardwareTime());
  fake::state().timestamp = 224000000; // 2 s at 112 MHz
  EXPECT_TRUE(dev->getHardwareTime() == 2000000000LL);
  fake::state().timestamp = 112000001;
  EXPECT_TRUE(dev->getHardwareTime() == 1000000008LL); // 1 tick = 8.93 ns, truncated
  fake::state().sensor_calls_fail = true;              // no throw
  dev->getHardwareTime();
}

TEST(RsaDevice, Sensors) {
  auto dev = open_device();
  auto const keys = dev->listSensors();
  EXPECT_TRUE(std::ranges::find(keys, "over_temperature") != keys.end() && std::ranges::find(keys, "gnss_locked") != keys.end());
  EXPECT_TRUE(dev->readSensor("gnss_locked").starts_with("error: ")); // no GNSS hardware
  for(auto const &key : keys) {
    EXPECT_TRUE(dev->getSensorInfo(key).key == key && !dev->getSensorInfo(key).name.empty());
  }
  EXPECT_TRUE(dev->readSensor("over_temperature") == "false" && dev->readSensor("warmed_up") == "true" &&
              dev->readSensor("alignment_needed") == "false");
  fake::state().over_temperature = true;
  fake::state().alignment_needed = true;
  EXPECT_TRUE(dev->readSensor("over_temperature") == "true" && dev->readSensor("alignment_needed") == "true");
  EXPECT_TRUE(dev->readSensor("reference_level_dbm") == "-30");
  dev->setGain(SOAPY_SDR_RX, 0, 50);
  EXPECT_TRUE(dev->readSensor("reference_level_dbm") == "-20");
  EXPECT_TRUE(dev->readSensor("ref_locked") == "false");
  fake::state().ext_ref = 1;
  fake::state().ext_ref_hz = 10e6;
  EXPECT_TRUE(dev->readSensor("ref_locked") == "true");
  EXPECT_TRUE(dev->readSensor("external_power") == "true" && dev->readSensor("battery_percent") == "80");
  fake::state().battery_present = false;
  EXPECT_TRUE(dev->readSensor("battery_percent").empty());
  // adc_overrange follows the last block
  EXPECT_TRUE(dev->readSensor("adc_overrange") == "false");
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  fake::state().signal.assign(8192, std::complex<float>(0, 0));
  fake::state().status_per_call = {RSA_API::IQSTRM_STATUS_OVERRANGE, 0};
  dev->activateStream(stream);
  std::vector<int16_t> buf(2 * 4096);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  dev->readStream(stream, buffs, 4096, flags, time_ns, timeout_us);
  EXPECT_TRUE(dev->readSensor("adc_overrange") == "true");
  dev->readStream(stream, buffs, 4096, flags, time_ns, timeout_us);
  EXPECT_TRUE(dev->readSensor("adc_overrange") == "false");
  dev->closeStream(stream);
  // failing calls: an error string, no throw
  fake::state().sensor_calls_fail = true;
  for(auto const &key : {"over_temperature", "warmed_up", "alignment_needed", "external_power", "battery_percent"}) {
    EXPECT_TRUE(dev->readSensor(key).starts_with("error: "));
  }
  EXPECT_TRUE(dev->readSensor("bogus").starts_with("error: "));
  // GNSS sensor only with the hardware
  dev.reset();
  fresh();
  fake::state().gnss_installed = true;
  fake::state().gnss_lock = true;
  RsaDevice with_gnss({});
  auto const gnss_keys = with_gnss.listSensors();
  EXPECT_TRUE(std::ranges::find(gnss_keys, "gnss_locked") != gnss_keys.end() && with_gnss.readSensor("gnss_locked") == "true");
}

static size_t count(std::string const &text, std::string const &what) {
  size_t n = 0;
  for(auto at = text.find(what); at != std::string::npos; at = text.find(what, at + 1)) {
    ++n;
  }
  return n;
}

// Nothing connects until a call needs the hardware; the optional settings are listed all the same
TEST(RsaDevice, LazyConnect) {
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
  EXPECT_TRUE((keys == std::vector<std::string>{"preamp", "att_auto", "tg_enable", "gnss_antenna_power", "gnss_system"}));
  EXPECT_TRUE((dev->listClockSources() == std::vector<std::string>{"internal", "external"}));
  EXPECT_TRUE(count(calls, "Connect") == 0 && !fake::state().connected);
  // no option in the fake: connects, ignores
  dev->writeSetting("tg_enable", "true");
  EXPECT_TRUE(fake::state().connected && !fake::state().tg_enabled && dev->readSetting("tg_enable") == "false");
  EXPECT_TRUE(dev->getNumChannels(SOAPY_SDR_TX) == 0 && count(calls, "Connect") == 1);
}

// The connection outlives the device for the idle time (the state is read through snapshot(): the keep-alive thread disconnects); the next device of
// the same serial reuses it
TEST(RsaDevice, KeepAlive) {
  fresh();
  set_keep_alive(std::chrono::milliseconds(300));
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  {
    RsaDevice dev({});
    auto *stream = dev.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
    EXPECT_TRUE(dev.activateStream(stream, 0, 0, 0) == 0);
    EXPECT_TRUE(fake::snapshot().running);
    // gone with the stream still running: it stops at once
  }
  EXPECT_TRUE(!fake::snapshot().running && fake::snapshot().connected && count(fake::snapshot().calls, "Disconnect") == 0);
  {
    RsaDevice dev({});
    EXPECT_TRUE(find_devices({}).size() == 1);
    std::ignore = dev.getHardwareTime(); // connects
    auto *stream = dev.setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16, {}, {});
    EXPECT_TRUE(dev.activateStream(stream, 0, 0, 0) == 0);
    EXPECT_TRUE(fake::snapshot().running);
    dev.closeStream(stream);
  }
  EXPECT_TRUE(count(fake::snapshot().calls, "Connect") == 1 && count(fake::snapshot().calls, "Disconnect") == 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(700)); // idle time over
  EXPECT_TRUE(!fake::snapshot().connected && count(fake::snapshot().calls, "Disconnect") == 1);
  {
    RsaDevice dev({});
    std::ignore = dev.getHardwareTime(); // connects
  }
  EXPECT_TRUE(count(fake::snapshot().calls, "Connect") == 2 && fake::snapshot().connected);
  // the idle time restarts with every release: still held 200 ms after the second release
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  EXPECT_TRUE(fake::snapshot().connected);
  // another serial (the fake knows one only): disconnects the held one first
  bool threw = false;
  try {
    RsaDevice other({{"serial", "B000000"}});
  } catch(std::runtime_error const &) {
    threw = true;
  }
  EXPECT_TRUE(threw && !fake::snapshot().connected);
  // a tracking generator on a held connection is off
  fresh();
  set_keep_alive(std::chrono::seconds(10));
  fake::state().tg_installed = true;
  {
    RsaDevice dev({});
    dev.writeSetting("tg_enable", "true");
    EXPECT_TRUE(fake::snapshot().tg_enabled);
  }
  EXPECT_TRUE(!fake::snapshot().tg_enabled && fake::snapshot().connected);
  drop_connection();
  EXPECT_TRUE(!fake::snapshot().connected);
}

namespace {
void set_env(char const *name, char const *value) {
#ifdef _WIN32
  _putenv_s(name, value);
#else
  setenv(name, value, 1);
#endif
}
} // namespace

TEST(RsaDevice, LibraryPathOrder) {
  set_env("SOAPY_RSA_API_LIBRARY", "");
  EXPECT_TRUE(library_candidates("") == default_library_paths());
  set_env("SOAPY_RSA_API_LIBRARY", "/from/env.so");
  EXPECT_TRUE(library_candidates("") == std::vector<std::string>{"/from/env.so"});
  EXPECT_TRUE(library_candidates("/from/arg.so") == std::vector<std::string>{"/from/arg.so"});
  set_env("SOAPY_RSA_API_LIBRARY", "");
}

// A failed restart (a USB fault while the user tunes, or an AGC step) stops the stream instead of throwing into the host
TEST(RsaDevice, RestartFailureStopsTheStream) {
  auto dev = open_device();
  fake::state().signal.assign(1 << 20, std::complex<float>(0.5F, 0.0F)); // 0 dBm: the AGC attacks at once
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  EXPECT_TRUE(dev->activateStream(stream) == 0);
  std::vector<int16_t> buf(2 * 4096);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  fake::state().run_fails = true;
  EXPECT_NO_THROW(dev->setFrequency(SOAPY_SDR_RX, 0, 200e6));
  EXPECT_TRUE(dev->readStream(stream, buffs, 4096, flags, time_ns, timeout_us) == SOAPY_SDR_STREAM_ERROR);
  EXPECT_NO_THROW(dev->setGain(SOAPY_SDR_RX, 0, 60)); // not streaming: stored only (-30 dBm, 0 dBm of signal is over it)
  fake::state().run_fails = false;
  EXPECT_TRUE(dev->activateStream(stream) == 0);
  EXPECT_TRUE(dev->readStream(stream, buffs, 4096, flags, time_ns, timeout_us) > 0);
  // the AGC restarts from inside readStream
  dev->setGainMode(SOAPY_SDR_RX, 0, true);
  // the next block is 30 dB over the reference level: the AGC raises it
  fake::state().run_fails = true;
  int result = 0;
  EXPECT_NO_THROW(result = dev->readStream(stream, buffs, 4096, flags, time_ns, timeout_us));
  EXPECT_TRUE(result == SOAPY_SDR_STREAM_ERROR);
  dev->closeStream(stream);
}

// Only the handles of open streams are accepted
TEST(RsaDevice, StreamHandles) {
  auto dev = open_device();
  fake::state().signal.assign(4096, std::complex<float>(0, 0));
  auto *rx = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CS16);
  dev->closeStream(rx);
  EXPECT_TRUE(dev->activateStream(rx) == SOAPY_SDR_STREAM_ERROR && !fake::state().running);
  dev->closeStream(rx); // twice: nothing
  dev.reset();
  fresh();
  fake::state().tg_installed = true;
  RsaDevice with_tg({});
  auto *tx = with_tg.setupStream(SOAPY_SDR_TX, SOAPY_SDR_CF32, {}, {});
  std::vector<int16_t> buf(2 * 16);
  void *buffs[] = {buf.data()};
  int flags = 0;
  long long time_ns = 0;
  EXPECT_TRUE(with_tg.readStream(tx, buffs, 16, flags, time_ns, timeout_us) == SOAPY_SDR_STREAM_ERROR);
  with_tg.closeStream(tx);
}

// A reader thread and a thread that changes settings, as in SDR++ (run under the native-linux-tsan preset for the races)
TEST(RsaDevice, ConcurrentReadAndSettings) {
  auto dev = open_device();
  fake::state().signal.assign(1 << 16, std::complex<float>(0.01F, 0.0F));
  auto *stream = dev->setupStream(SOAPY_SDR_RX, SOAPY_SDR_CF32);
  dev->activateStream(stream);
  std::atomic<bool> done = false;
  size_t got = 0;
  std::thread reader([&] {
    std::vector<std::complex<float>> buf(4096);
    void *buffs[] = {buf.data()};
    int flags = 0;
    long long time_ns = 0;
    while(!done) {
      int const n = dev->readStream(stream, buffs, buf.size(), flags, time_ns, timeout_us);
      got += n > 0 ? static_cast<size_t>(n) : 0;
    }
  });
  for(int i = 0; i < 200; ++i) {
    dev->setFrequency(SOAPY_SDR_RX, 0, 100e6 + (i * 1e3));
    dev->setGain(SOAPY_SDR_RX, 0, 40 + (i % 2));
    dev->setGainMode(SOAPY_SDR_RX, 0, i % 3 == 0);
    static_cast<void>(dev->readSensor("reference_level_dbm"));
  }
  done = true;
  reader.join();
  EXPECT_TRUE(got > 0);
  dev->closeStream(stream);
}
