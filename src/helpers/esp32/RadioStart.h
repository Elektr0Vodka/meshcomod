#pragma once

#if defined(ESP32)

#include "RadioStartPolicy.h"

// Device side of RadioStartPolicy.h: reads the heap, starts the station interface,
// guards a BLE start against a hang and remembers why a radio is off.
// Call from the loop task only.
namespace RadioStart {

  // Internal RAM only: PSRAM is no use to either driver.
  RadioStartPolicy::Heap heapNow();
  // False with PSRAM: those boards start both radios without a check, as before.
  bool checksMemory();

  // Whether the Wi-Fi driver may start now. Changes nothing. `just_released`: the caller
  // stopped the driver a moment ago and takes the same memory back, so skip the check.
  RadioStartPolicy::Reason checkWifi(bool just_released = false);
  // Brings the station interface up unless it is up already. On false the driver was
  // refused or failed, and nothing that needs lwIP may run (TCP server, WiFi.begin).
  bool startWifiSta(bool just_released = false);
  // The same for a caller that keeps asking: waits between refused attempts and gives up
  // on a failing driver until resetWifiRetry() (the user changed a Wi-Fi setting).
  bool retryWifiSta();
  void resetWifiRetry();
  RadioStartPolicy::Reason wifiReason();

  // True when the previous BLE start hung and the watchdog restarted the board. Reads and
  // clears the marker once per boot, so the next reset of any kind tries BLE again.
  bool lastBleStartHung();
  // Memory a BLE start needs now: less when Wi-Fi is connected already.
  RadioStartPolicy::Limits bleLimitsNow();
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
