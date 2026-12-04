#ifndef SOAPY_RSA_RSA_API_DECLARATIONS_HPP
#define SOAPY_RSA_RSA_API_DECLARATIONS_HPP

// The part of the Tektronix RSA API the module calls, declared from the public RSA API Programmer Manual for interoperability.
// tests/rsa_api_check compares the binary interface with the vendor header.

#include <cstdint>
#include <ctime>

// NOLINTBEGIN: the library's names, C types and arrays
namespace RSA_API { // the vendor's namespace
extern "C" {

/** The status the calls return; int holds all codes of the library (-1 to 9999). */
enum ReturnStatus : int {
  noError = 0,
  errorNotConnected = 101,
  errorParameter = 302,
  errorStreamingInvalidParameters = 1209,
  errorFailed = 3004,
};

/** The array sizes of DEVICE_Search. */
enum { DEVSRCH_MAX_NUM_DEVICES = 20, DEVSRCH_SERIAL_MAX_STRLEN = 100, DEVSRCH_TYPE_MAX_STRLEN = 20 };

/**
 * Lists the connected analyzers.
 *
 * @param numDevicesFound the number found, at most DEVSRCH_MAX_NUM_DEVICES
 * @param deviceIDs the ID of each, for DEVICE_Connect
 * @param deviceSerial the serial number of each
 * @param deviceType the model of each, e.g. "RSA507A"
 */
ReturnStatus DEVICE_Search(int *numDevicesFound, int deviceIDs[], char deviceSerial[][DEVSRCH_SERIAL_MAX_STRLEN],
                           char deviceType[][DEVSRCH_TYPE_MAX_STRLEN]);

/**
 * Connects to one analyzer; one connection per process.
 *
 * @param deviceID an ID from DEVICE_Search
 */
ReturnStatus DEVICE_Connect(int deviceID);

/** Disconnects from the analyzer. */
ReturnStatus DEVICE_Disconnect();

/** Starts the acquisition. */
ReturnStatus DEVICE_Run();

/** Stops the acquisition; configuration changes need it stopped. */
ReturnStatus DEVICE_Stop();

/**
 * Reads the version of the library.
 *
 * @param apiVersion receives the version string, e.g. "1.0.0014"
 */
ReturnStatus DEVICE_GetAPIVersion(char *apiVersion);

/**
 * Describes a status.
 *
 * @param status a returned status
 *
 * @return the text, owned by the library
 */
char const *DEVICE_GetErrorString(ReturnStatus status);

/**
 * Reads the over-temperature flag.
 *
 * @param overTemperature receives whether the analyzer is too hot
 */
ReturnStatus DEVICE_GetOverTemperatureStatus(bool *overTemperature);

/**
 * Reads whether the analyzer has warmed up.
 *
 * @param warmedUp receives the result
 */
ReturnStatus ALIGN_GetWarmupStatus(bool *warmedUp);

/**
 * Reads whether the analyzer asks for an alignment.
 *
 * @param needed receives the result
 */
ReturnStatus ALIGN_GetAlignmentNeeded(bool *needed);

/** The frequency reference: internal oscillator, the 10 MHz input, GNSS, or a user calibration. */
typedef enum { FRS_INTERNAL = 0, FRS_EXTREF = 1, FRS_GNSS = 2, FRS_USER = 3 } FREQREF_SOURCE;

/** Puts the configuration back to its defaults. */
ReturnStatus CONFIG_Preset();

/**
 * Tunes the analyzer.
 *
 * @param cf the centre frequency in Hz
 */
ReturnStatus CONFIG_SetCenterFreq(double cf);

/**
 * Sets the reference level: the input level the ADC range is set for.
 *
 * @param refLevel the level in dBm
 */
ReturnStatus CONFIG_SetReferenceLevel(double refLevel);

/**
 * Reads the preamp state.
 *
 * @param enable receives whether the preamp is on
 */
ReturnStatus CONFIG_GetRFPreampEnable(bool *enable);

/**
 * Switches the preamp.
 *
 * @param enable whether the preamp is on
 */
ReturnStatus CONFIG_SetRFPreampEnable(bool enable);

/**
 * Reads whether the analyzer picks the attenuator.
 *
 * @param enable receives the result
 */
ReturnStatus CONFIG_GetAutoAttenuationEnable(bool *enable);

/**
 * Lets the analyzer pick the attenuator from the reference level, or not.
 *
 * @param enable whether the attenuator is automatic
 */
ReturnStatus CONFIG_SetAutoAttenuationEnable(bool enable);

/**
 * Reads the attenuator.
 *
 * @param value receives the attenuation in negative dB (0 to -51)
 */
ReturnStatus CONFIG_GetRFAttenuator(double *value);

/**
 * Sets the attenuator, used when auto attenuation is off.
 *
 * @param value the attenuation in negative dB (0 to -51)
 */
ReturnStatus CONFIG_SetRFAttenuator(double value);

/**
 * Reads the frequency reference in use.
 *
 * @param src receives the source
 */
ReturnStatus CONFIG_GetFrequencyReferenceSource(FREQREF_SOURCE *src);

/**
 * Selects the frequency reference.
 *
 * @param src the source; FRS_EXTREF fails without a signal at the 10 MHz input
 */
ReturnStatus CONFIG_SetFrequencyReferenceSource(FREQREF_SOURCE src);

/**
 * Reads the frequency at the external reference input.
 *
 * @param extFreq receives the frequency in Hz, 0 without a signal
 */
ReturnStatus CONFIG_GetExternalRefFrequency(double *extFreq);

/**
 * Aligns the reference time to the GNSS 1PPS, or not.
 *
 * @param enable whether the time follows GNSS
 */
ReturnStatus CONFIG_SetEnableGnssTimeRefAlign(bool enable);

/** Where the IQ stream goes: the client, or a file of the given format. */
typedef enum { IQSOD_CLIENT = 0, IQSOD_FILE_TIQ = 1, IQSOD_FILE_SIQ = 2, IQSOD_FILE_SIQ_SPLIT = 3 } IQSOUTDEST;
/** The IQ sample type: float32, int32 or int16. */
typedef enum { IQSODT_SINGLE = 0, IQSODT_INT32 = 1, IQSODT_INT16 = 2 } IQSOUTDTYPE;

/** Bits of IQSTRMIQINFO::acqStatus: the low half for this block, the same bits shifted by 16 for the whole run. */
enum {
  IQSTRM_STATUS_OVERRANGE = (1 << 0),
  IQSTRM_STATUS_XFER_DISCONTINUITY = (1 << 1),
  IQSTRM_STATUS_IBUFF75PCT = (1 << 2),
  IQSTRM_STATUS_IBUFFOVFLOW = (1 << 3),
  IQSTRM_STATUS_OBUFF75PCT = (1 << 4),
  IQSTRM_STATUS_OBUFFOVFLOW = (1 << 5),
  IQSTRM_STATUS_NONSTICKY_SHIFT = 0,
  IQSTRM_STATUS_STICKY_SHIFT = 16,
};

/** What IQSTREAM_GetIQData tells about a block. */
typedef struct {
  uint64_t timestamp;  ///< the timestamp counter at the first pair
  int triggerCount;    ///< triggers in the block
  int *triggerIndices; ///< their pair indices, owned by the library
  double scaleFactor;  ///< sample value to volts into 50 ohm
  uint32_t acqStatus;  ///< IQSTRM_STATUS_* bits
} IQSTRMIQINFO;

/**
 * Requests the IQ bandwidth; the library picks the sample rate for it.
 *
 * @param bwHz_req the bandwidth in Hz
 */
ReturnStatus IQSTREAM_SetAcqBandwidth(double bwHz_req);

/**
 * Reads what the library chose for the requested bandwidth.
 *
 * @param bwHz_act receives the bandwidth in Hz
 * @param srSps receives the sample rate in samples per second
 */
ReturnStatus IQSTREAM_GetAcqParameters(double *bwHz_act, double *srSps);

/**
 * Selects where the IQ stream goes and its sample type.
 *
 * @param dest the destination; IQSOD_CLIENT delivers through IQSTREAM_GetIQData
 * @param dtype the sample type
 */
ReturnStatus IQSTREAM_SetOutputConfiguration(IQSOUTDEST dest, IQSOUTDTYPE dtype);

/**
 * Requests the block size of IQSTREAM_GetIQData; the library rounds it up to its minimum for the rate.
 *
 * @param reqSize the size in IQ pairs
 */
ReturnStatus IQSTREAM_SetIQDataBufferSize(int reqSize);

/**
 * Reads the block size of IQSTREAM_GetIQData.
 *
 * @param maxSize receives the size in IQ pairs
 */
ReturnStatus IQSTREAM_GetIQDataBufferSize(int *maxSize);

/** Starts the IQ stream; the device must be running. */
ReturnStatus IQSTREAM_Start();

/** Stops the IQ stream. */
ReturnStatus IQSTREAM_Stop();

/**
 * Takes the next IQ block, without waiting.
 *
 * @param iqdata receives interleaved I and Q of the configured type
 * @param iqlen receives the pairs delivered, 0 when no block is ready
 * @param iqinfo receives the block's timestamp, scale and status
 */
ReturnStatus IQSTREAM_GetIQData(void *iqdata, int *iqlen, IQSTRMIQINFO *iqinfo);

/** Clears the sticky status bits of IQSTRMIQINFO::acqStatus. */
void IQSTREAM_ClearAcqStatus();

/** The satellite systems the GNSS receiver tracks. */
typedef enum { GNSS_NOSYS = 0, GNSS_GPS_GLONASS = 1, GNSS_GPS_BEIDOU = 2, GNSS_GPS = 3, GNSS_GLONASS = 4, GNSS_BEIDOU = 5 } GNSS_SATSYS;

/**
 * Reads whether the analyzer has the GNSS receiver.
 *
 * @param installed receives the result
 */
ReturnStatus GNSS_GetHwInstalled(bool *installed);

/**
 * Switches the GNSS receiver.
 *
 * @param enable whether it runs
 */
ReturnStatus GNSS_SetEnable(bool enable);

/**
 * Selects the satellite systems the receiver tracks.
 *
 * @param satSystem the systems
 */
ReturnStatus GNSS_SetSatSystem(GNSS_SATSYS satSystem);

/**
 * Switches the bias voltage at the GNSS antenna input.
 *
 * @param powered whether the antenna is powered
 */
ReturnStatus GNSS_SetAntennaPower(bool powered);

/**
 * Reads whether the receiver is locked to the satellites.
 *
 * @param lock receives the result
 */
ReturnStatus GNSS_GetStatusRxLock(bool *lock);

/** The power supply and battery state of POWER_GetStatus. */
typedef struct {
  bool externalPowerPresent;
  bool batteryPresent;
  double batteryChargeLevel; ///< in percent
  bool batteryCharging;
  bool batteryOverTemperature;
  bool batteryHardwareError;
} POWER_INFO;

/**
 * Reads the power supply and battery state.
 *
 * @param powerInfo receives the state
 */
ReturnStatus POWER_GetStatus(POWER_INFO *powerInfo);

/**
 * Reads the analyzer's reference time.
 *
 * @param o_timeSec receives the seconds since the epoch
 * @param o_timeNsec receives the nanoseconds within the second
 * @param o_timestamp receives the timestamp counter at that time
 */
ReturnStatus REFTIME_GetCurrentTime(time_t *o_timeSec, uint64_t *o_timeNsec, uint64_t *o_timestamp);

/**
 * Reads the rate of the timestamp counter of IQ blocks and reference time.
 *
 * @param o_refTimestampRate receives the rate in Hz
 */
ReturnStatus REFTIME_GetTimestampRate(uint64_t *o_refTimestampRate);

/**
 * Reads whether the analyzer has the tracking generator.
 *
 * @param installed receives the result
 */
ReturnStatus TRKGEN_GetHwInstalled(bool *installed);

/**
 * Switches the tracking generator output.
 *
 * @param enable whether it is on
 */
ReturnStatus TRKGEN_SetEnable(bool enable);

/**
 * Sets the tracking generator level; it outputs a carrier at the centre frequency.
 *
 * @param leveldBm the level in dBm
 */
ReturnStatus TRKGEN_SetOutputLevel(double leveldBm);

} // extern "C"
} // namespace RSA_API
// NOLINTEND

#endif
