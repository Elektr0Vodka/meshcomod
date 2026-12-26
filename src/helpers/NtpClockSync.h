#pragma once

#include <atomic>
#include <stdint.h>

// Decides when the system time may be copied to the mesh clock as NTP time.
//
// A plausible system time does not prove that SNTP has answered: ESP32RTCClock::begin()
// restores a saved time at boot, and system time also survives deep sleep. Only the SNTP
// callback counts. No Arduino or SDK headers, so host tests can cover it.
class NtpClockSync {
  std::atomic<uint32_t> _syncs{0};   // written by the SNTP callback, on the network task
  uint32_t _handled = 0;
  bool _synced = false;

public:
  static constexpr uint32_t kMinEpoch = 1700000000UL;   // Nov 2023, rejects a nonsense answer

  // From the SNTP callback: the system time has just been set.
  void onSntpSync() { _syncs.fetch_add(1); }

  // From the main loop. True once for each new sync (syncs that pile up count as one),
  // when `now` should be copied to the mesh clock.
  bool takeSync(uint32_t now) {
    const uint32_t syncs = _syncs.load();
    if (syncs == _handled) return false;
    _handled = syncs;
    if (now <= kMinEpoch) return false;
    _synced = true;
    return true;
  }

  // A usable sync has been taken since boot.
  bool synced() const { return _synced; }
};
