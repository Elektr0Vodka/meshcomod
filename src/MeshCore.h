#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

#define MAX_HASH_SIZE        8
#define PUB_KEY_SIZE        32
#define PRV_KEY_SIZE        64
#define SEED_SIZE           32
#define SIGNATURE_SIZE      64
#define MAX_ADVERT_DATA_SIZE  32
#define CIPHER_KEY_SIZE     16
#define CIPHER_BLOCK_SIZE   16

// V1
#define CIPHER_MAC_SIZE      2
#define PATH_HASH_SIZE       1

#define MAX_PACKET_PAYLOAD  184
#define MAX_GROUP_DATA_LENGTH  (MAX_PACKET_PAYLOAD - CIPHER_BLOCK_SIZE - 3)
#define MAX_PATH_SIZE        64
#define MAX_TRANS_UNIT      255

#if MESH_DEBUG && ARDUINO
  #include <Arduino.h>
  #define MESH_DEBUG_PRINT(F, ...) Serial.printf("DEBUG: " F, ##__VA_ARGS__)
  #define MESH_DEBUG_PRINTLN(F, ...) Serial.printf("DEBUG: " F "\n", ##__VA_ARGS__)
#else
  #define MESH_DEBUG_PRINT(...) {}
  #define MESH_DEBUG_PRINTLN(...) {}
#endif

#if BRIDGE_DEBUG && ARDUINO
#define BRIDGE_DEBUG_PRINTLN(F, ...) Serial.printf("%s BRIDGE: " F, getLogDateTime(), ##__VA_ARGS__)
#else
#define BRIDGE_DEBUG_PRINTLN(...) {}
#endif

namespace mesh {

#define  BD_STARTUP_NORMAL     0  // getStartupReason() codes
#define  BD_STARTUP_RX_PACKET  1

class MainBoard {
public:
  virtual uint16_t getBattMilliVolts() = 0;
  // False when mv is not a battery reading (no sense pin, mains powered; a running board
  // never reads 0 V from a real cell). Callers then leave the voltage out.
  virtual bool isBattReadingValid(uint16_t mv) const { return mv > 0; }
  virtual float getMCUTemperature() { return NAN; }
  virtual bool setAdcMultiplier(float multiplier) { return false; };
  virtual float getAdcMultiplier() const { return 0.0f; }
  virtual const char* getManufacturerName() const = 0;
  virtual void onBeforeTransmit() { }
  virtual void onAfterTransmit() { }
  virtual void reboot() = 0;
  virtual void powerOff() { /* no op */ }
  // Called by example setup() functions to signal that boot is complete.
  // Boards may override to stop a boot-indicator LED sequence or similar.
  // Default no-op: boards that don't care need not implement anything.
  virtual void onBootComplete() { /* no op */ }
  virtual uint32_t getIRQGpio() { return -1; } // not supported. Returns DIO1 (SX1262) and DIO0 (SX127x)
  virtual void sleep(uint32_t secs)  { /* no op */ }
  virtual uint32_t getGpio() { return 0; }
  virtual void setGpio(uint32_t values) {}
  virtual uint8_t getStartupReason() const = 0;
  virtual bool getBootloaderVersion(char* version, size_t max_len) { return false; }
  virtual bool startOTAUpdate(const char* id, char reply[]) { return false; }   // not supported
  /** Pull app firmware from HTTPS URL (allowlisted). Sets reply; on success schedules reboot via pollHttpOtaReboot(). */
  virtual bool startHttpOtaFromUrl(const char* url, char reply[]) { (void)url; (void)reply; return false; }
  /** ESP32 HTTP OTA: tear down non-active Wi-Fi transports before download (repeater_tcp registers callbacks). */
  virtual void prepareHttpOtaMinimalTransport(uint8_t wifi_path) { (void)wifi_path; }
  /** Restore transports after failed HTTP OTA (success path reboots). */
  virtual void restoreHttpOtaMinimalTransport() { }
  /** ESP32 HTTP OTA builds: emit WiFi/DNS diagnostic lines via meshcoreRepeaterTcpOtaEmitLine (no download). */
  virtual void emitHttpOtaNetDiagnosticLines() { }
  virtual void pollHttpOtaReboot() { }
  /** Manifest pull OTA (`ota check` / `ota update`): read this build's manifest on the OTA server and
   *  compare it with current_ver. Returns true when an installable update exists; file_url then holds
   *  the image URL for startHttpOtaFromUrl(). reply (160 bytes) gets a one-line report, and stays
   *  empty when the board has no manifest OTA. */
  virtual bool checkManifestOta(const char* current_ver, char* file_url, size_t file_url_sz, char reply[]) {
    (void)current_ver;
    if (file_url_sz) file_url[0] = 0;
    reply[0] = 0;
    return false;
  }

  // Chip capabilities the companion CLI and SNMP agent report. Defaults say "not
  // available", so app code needs no chip #if: each platform's board answers for itself.
  enum { DEVICE_MAC_WIFI = 0, DEVICE_MAC_BLE = 1 };
  /** Factory MAC of the Wi-Fi station or BLE interface into mac[6], most significant byte
   *  first. Returns false when the chip has no such interface. */
  virtual bool getDeviceMac(uint8_t kind, uint8_t mac[6]) { (void)kind; (void)mac; return false; }
  /** True when rebootToBootloader() can enter the ROM serial/USB download mode. */
  virtual bool canRebootToBootloader() const { return false; }
  /** Reboot into download mode. Does not return when supported; does nothing otherwise. */
  virtual void rebootToBootloader() { }
  /** Pull OTA from a manifest server, as the Dutch-MeshCore observer firmware does
   *  (the vendored MQTT observer CLI calls these). The companion has its own manifest
   *  OTA, so boards here answer "not supported". */
  virtual bool otaFromManifest(const char* manifest_base, const char* current_ver, bool dry_run, char reply[]) {
    (void)manifest_base; (void)current_ver; (void)dry_run;
    strcpy(reply, "ERR: not supported on this build");
    return false;
  }
  virtual void otaCheck(uint8_t channel, const char* current_ver, char reply[]) {
    (void)channel; (void)current_ver;
    strcpy(reply, "ERR: not supported on this build");
  }
  struct MemStats {
    uint32_t free_heap;       // bytes free now
    uint32_t max_alloc_heap;  // largest block that can be allocated
    uint32_t min_free_heap;   // lowest free heap since boot
    uint32_t free_internal;   // free internal RAM
    uint32_t free_psram;      // free PSRAM, 0 without PSRAM
  };
  /** Heap figures in bytes. Returns false, with s zeroed, when the board does not report them. */
  virtual bool getMemStats(MemStats& s) { s = MemStats(); return false; }
  /** A running HTTP OTA download: pct is 0-100 or 0xFF when the size is unknown, line a short
   *  status text (may be empty). Returns false when no download is running. */
  virtual bool getHttpOtaProgress(uint8_t& pct, const char*& line) { (void)pct; (void)line; return false; }

  virtual bool setLoRaFemLnaEnabled(bool enable) { return false; }
  virtual bool canControlLoRaFemLna() const { return false; }
  virtual bool isLoRaFemLnaEnabled() const { return false; }

  // Power management interface (boards with power management override these)
  virtual bool isPwrMgtInitialised() const { return false; }
  virtual bool isExternalPowered() { return false; }
  // True while a board can identify an active battery-charging source.
  virtual bool isChargerActive() { return false; }

  // Optional, source-specific power detection. Boards that can distinguish a USB
  // supply from a solar charger override these; defaults keep every other board
  // unaffected (the generic CLI prints "n/a" when a capability is absent).
  virtual bool hasUsbPowerDetect() const { return false; }
  virtual bool isUsbPowered() { return false; }
  virtual bool hasSolarChargerDetect() const { return false; }
  virtual bool isSolarChargerActive() { return false; }
  virtual uint16_t getBootVoltage() { return 0; }
  virtual bool getWakeLpcompSupported() const { return false; }
  virtual uint32_t getResetReason() const { return 0; }
  virtual const char* getResetReasonString(uint32_t reason) { return "Not available"; }
  virtual uint8_t getShutdownReason() const { return 0; }
  virtual const char* getShutdownReasonString(uint8_t reason) { return "Not available"; }

  virtual bool handleCommand(const char* command, uint32_t sender_timestamp, char* reply) { return false; }

  // Called from the example main loops. Lets a board feed its watchdog and
  // run periodic housekeeping. Default no-op.
  virtual void loop() { /* no op */ }
};

/**
 * An abstraction of the device's Realtime Clock.
*/
class RTCClock {
  uint32_t last_unique;
protected:
  RTCClock() { last_unique = 0; }

public:
  /**
   * \returns  the current time. in UNIX epoch seconds.
  */
  virtual uint32_t getCurrentTime() = 0;

  /**
   * \param time  current time in UNIX epoch seconds.
  */
  virtual void setCurrentTime(uint32_t time) = 0;

  /**
   * override in classes that need to periodically update internal state
   */
  virtual void tick() { /* no op */}

  uint32_t getCurrentTimeUnique() {
    uint32_t t = getCurrentTime();
    if (t <= last_unique) {
      return ++last_unique;
    }
    return last_unique = t;
  }
};

}
