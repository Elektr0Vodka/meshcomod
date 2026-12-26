#pragma once

#if defined(ESP32)

#include "RadioStartPolicy.h"

// Memory a radio needs before it may start on a board without PSRAM. First guesses:
// tune them with the `[boot] heap` lines, per board if needed (-D in platformio.ini).
// The BLE pair is what the MQTT builds and the touch build already used.
#ifndef BLE_START_MIN_FREE
#define BLE_START_MIN_FREE (50 * 1024)
#endif
#ifndef BLE_START_MIN_BLOCK
#define BLE_START_MIN_BLOCK (20 * 1024)
#endif
#ifndef WIFI_START_MIN_FREE
#define WIFI_START_MIN_FREE (60 * 1024)
#endif
#ifndef WIFI_START_MIN_BLOCK
#define WIFI_START_MIN_BLOCK (20 * 1024)
#endif

// Device side of RadioStartPolicy.h: reads the heap, starts the station interface,
// guards a BLE start against a hang and remembers why a radio is off.
// Call from the loop task only.
namespace RadioStart {

  static const RadioStartPolicy::Limits kBleLimits = {BLE_START_MIN_FREE, BLE_START_MIN_BLOCK};
  static const RadioStartPolicy::Limits kWifiLimits = {WIFI_START_MIN_FREE, WIFI_START_MIN_BLOCK};

  // Internal RAM only: PSRAM is no use to either driver.
  RadioStartPolicy::Heap heapNow();
  // False with PSRAM: those boards start both radios without a check, as before.
  bool checksMemory();

  // Whether the Wi-Fi driver may start now. Changes nothing.
  RadioStartPolicy::Reason checkWifi();
  // Brings the station interface up unless it is up already. On false the driver was
  // refused or failed, and nothing that needs lwIP may run (TCP server, WiFi.begin).
  bool startWifiSta();
  // The same for a caller that keeps asking: waits between refused attempts and gives up
  // on a failing driver until resetWifiRetry() (the user changed a Wi-Fi setting).
  bool retryWifiSta();
  void resetWifiRetry();
  RadioStartPolicy::Reason wifiReason();

  // True when the previous BLE start hung and the watchdog restarted the board. Reads and
  // clears the marker once per boot, so the next reset of any kind tries BLE again.
  bool lastBleStartHung();
  RadioStartPolicy::Reason bleReason();
  void setBleReason(RadioStartPolicy::Reason reason);

  // Holds the marker and the task watchdog around a BLE start. If the start hangs, the
  // watchdog (5 s, panic) restarts the board and lastBleStartHung() is true after it.
  class BleStartWatch {
  public:
    BleStartWatch();
    ~BleStartWatch();
    BleStartWatch(const BleStartWatch&) = delete;
    BleStartWatch& operator=(const BleStartWatch&) = delete;
  private:
    bool _watching;   // false if the loop task was on the watchdog already
  };

  // "[boot] heap <when>: free=N block=N <note>". Prints now and once more from
  // repeatBootHeapLog(): starting a radio can interrupt native USB, which loses or holds
  // back what is printed right after it.
  void logBootHeap(const char* when, const char* note = "");
  void repeatBootHeapLog();

}  // namespace RadioStart

#endif
