/* Test-only stand-in for Tektronix's RSA_API.h: only what SoapyRSA uses, declared as in the vendor header (see doc/rsa507a.md for what the real
 * library does differently). The vendor header is not redistributable and not needed to unit-test SoapyRSA. */
#ifndef EMBENET_FAKE_RSA_API_H
#define EMBENET_FAKE_RSA_API_H

#include <stdint.h>
#include <time.h>

#define RSA_API_DLL

#ifdef __cplusplus
namespace RSA_API { // as in the vendor header
extern "C" {
#endif

enum { DEVSRCH_MAX_NUM_DEVICES = 20, DEVSRCH_SERIAL_MAX_STRLEN = 100, DEVSRCH_TYPE_MAX_STRLEN = 20 };

typedef enum { noError = 0, errorNotConnected = 101, errorParameter = 302, errorFailed = 3004, errorStreamingInvalidParameters = 1209 } ReturnStatus;
typedef enum { FRS_INTERNAL = 0, FRS_EXTREF = 1, FRS_GNSS = 2, FRS_USER = 3 } FREQREF_SOURCE;
typedef enum { IQSOD_CLIENT = 0, IQSOD_FILE_TIQ = 1, IQSOD_FILE_SIQ = 2, IQSOD_FILE_SIQ_SPLIT = 3 } IQSOUTDEST;
typedef enum { IQSODT_SINGLE = 0, IQSODT_INT32 = 1, IQSODT_INT16 = 2 } IQSOUTDTYPE;

typedef struct {
  uint64_t timestamp;
  int triggerCount;
  int *triggerIndices;
  double scaleFactor;
  uint32_t acqStatus;
} IQSTRMIQINFO;

typedef struct {
  bool externalPowerPresent;
  bool batteryPresent;
  double batteryChargeLevel;
  bool batteryCharging;
  bool batteryOverTemperature;
  bool batteryHardwareError;
} POWER_INFO;

enum {
  IQSTRM_STATUS_OVERRANGE = (1 << 0),
  IQSTRM_STATUS_XFER_DISCONTINUITY = (1 << 1),
  IQSTRM_STATUS_IBUFF75PCT = (1 << 2),
  IQSTRM_STATUS_IBUFFOVFLOW = (1 << 3),
  IQSTRM_STATUS_OBUFF75PCT = (1 << 4),
  IQSTRM_STATUS_OBUFFOVFLOW = (1 << 5),
  IQSTRM_STATUS_NONSTICKY_SHIFT = 0,
  IQSTRM_STATUS_STICKY_SHIFT = 16
};

RSA_API_DLL ReturnStatus DEVICE_Search(int *numDevicesFound, int deviceIDs[], char deviceSerial[][DEVSRCH_SERIAL_MAX_STRLEN],
                                       char deviceType[][DEVSRCH_TYPE_MAX_STRLEN]);
RSA_API_DLL ReturnStatus DEVICE_Connect(int deviceID);
RSA_API_DLL ReturnStatus DEVICE_Run();
RSA_API_DLL ReturnStatus DEVICE_Stop();
RSA_API_DLL ReturnStatus DEVICE_Disconnect();
RSA_API_DLL ReturnStatus DEVICE_GetAPIVersion(char *apiVersion);
RSA_API_DLL const char *DEVICE_GetErrorString(ReturnStatus status);
RSA_API_DLL ReturnStatus CONFIG_Preset();
RSA_API_DLL ReturnStatus CONFIG_SetReferenceLevel(double refLevel);
RSA_API_DLL ReturnStatus CONFIG_SetRFPreampEnable(bool enable);
RSA_API_DLL ReturnStatus CONFIG_SetCenterFreq(double cf);
RSA_API_DLL ReturnStatus CONFIG_SetFrequencyReferenceSource(FREQREF_SOURCE src);
RSA_API_DLL ReturnStatus IQSTREAM_SetAcqBandwidth(double bwHz_req);
RSA_API_DLL ReturnStatus IQSTREAM_GetAcqParameters(double *bwHz_act, double *srSps);
RSA_API_DLL ReturnStatus IQSTREAM_SetOutputConfiguration(IQSOUTDEST dest, IQSOUTDTYPE dtype);
RSA_API_DLL ReturnStatus IQSTREAM_SetIQDataBufferSize(int reqSize);
RSA_API_DLL ReturnStatus IQSTREAM_GetIQDataBufferSize(int *maxSize);
RSA_API_DLL ReturnStatus IQSTREAM_Start();
RSA_API_DLL ReturnStatus IQSTREAM_Stop();
RSA_API_DLL ReturnStatus IQSTREAM_GetIQData(void *iqdata, int *iqlen, IQSTRMIQINFO *iqinfo);
RSA_API_DLL void IQSTREAM_ClearAcqStatus();
RSA_API_DLL ReturnStatus CONFIG_GetAutoAttenuationEnable(bool *enable);
RSA_API_DLL ReturnStatus CONFIG_SetAutoAttenuationEnable(bool enable);
RSA_API_DLL ReturnStatus CONFIG_GetRFPreampEnable(bool *enable);
RSA_API_DLL ReturnStatus CONFIG_GetRFAttenuator(double *value);
RSA_API_DLL ReturnStatus CONFIG_SetRFAttenuator(double value);
RSA_API_DLL ReturnStatus CONFIG_GetExternalRefFrequency(double *extFreq);
RSA_API_DLL ReturnStatus CONFIG_GetFrequencyReferenceSource(FREQREF_SOURCE *src);
RSA_API_DLL ReturnStatus DEVICE_GetOverTemperatureStatus(bool *overTemperature);
RSA_API_DLL ReturnStatus ALIGN_GetWarmupStatus(bool *warmedUp);
RSA_API_DLL ReturnStatus ALIGN_GetAlignmentNeeded(bool *needed);
typedef enum { GNSS_NOSYS = 0, GNSS_GPS_GLONASS = 1, GNSS_GPS_BEIDOU = 2, GNSS_GPS = 3, GNSS_GLONASS = 4, GNSS_BEIDOU = 5 } GNSS_SATSYS;
RSA_API_DLL ReturnStatus GNSS_GetHwInstalled(bool *installed);
RSA_API_DLL ReturnStatus GNSS_SetEnable(bool enable);
RSA_API_DLL ReturnStatus GNSS_SetSatSystem(GNSS_SATSYS satSystem);
RSA_API_DLL ReturnStatus GNSS_SetAntennaPower(bool powered);
RSA_API_DLL ReturnStatus CONFIG_SetEnableGnssTimeRefAlign(bool enable);
RSA_API_DLL ReturnStatus GNSS_GetStatusRxLock(bool *lock);
RSA_API_DLL ReturnStatus POWER_GetStatus(POWER_INFO *powerInfo);
RSA_API_DLL ReturnStatus REFTIME_GetCurrentTime(time_t *o_timeSec, uint64_t *o_timeNsec, uint64_t *o_timestamp);
RSA_API_DLL ReturnStatus REFTIME_GetTimestampRate(uint64_t *o_refTimestampRate);
RSA_API_DLL ReturnStatus TRKGEN_GetHwInstalled(bool *installed);
RSA_API_DLL ReturnStatus TRKGEN_SetEnable(bool enable);
RSA_API_DLL ReturnStatus TRKGEN_SetOutputLevel(double leveldBm);

#ifdef __cplusplus
}
}
#endif

#endif
