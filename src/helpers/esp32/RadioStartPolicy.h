#pragma once

#include <stdint.h>

// Memory a radio needs before it may start on a board without PSRAM. Set from a Heltec
// Wireless Tracker V1: each start takes about 50 KB, and Wi-Fi another 8 KB once it is
// connected. BLE next to Wi-Fi works with 89 KB free. By calculation it had 47 KB where
// it froze.
// Tune per board with the `[boot] heap` lines (-D in platformio.ini).
#ifndef BLE_START_MIN_FREE
#ifdef WITH_MQTT_BRIDGE
// Not measured with brokers connected, and checked with PSRAM too: the limit they had.
#define BLE_START_MIN_FREE (50 * 1024)
#else
#define BLE_START_MIN_FREE (68 * 1024)
#endif
#endif
// The same with Wi-Fi connected: the 8 KB for the connection is already taken then.
#ifndef BLE_START_MIN_FREE_CONNECTED
#if defined(WITH_MQTT_BRIDGE) || BLE_START_MIN_FREE < (8 * 1024)
#define BLE_START_MIN_FREE_CONNECTED BLE_START_MIN_FREE
#else
#define BLE_START_MIN_FREE_CONNECTED (BLE_START_MIN_FREE - 8 * 1024)
#endif
#endif
#ifndef BLE_START_MIN_BLOCK
#define BLE_START_MIN_BLOCK (20 * 1024)
#endif
#ifndef WIFI_START_MIN_FREE
#define WIFI_START_MIN_FREE (68 * 1024)
#endif
#ifndef WIFI_START_MIN_BLOCK
#define WIFI_START_MIN_BLOCK (20 * 1024)
#endif

// The web client (WITH_COMPANION_WEB). What its HTTP server takes: 8 KB for the task of the library, which stays
// after the first start, and the routes and connections. Estimates, not measured on a board.
#ifndef WEB_SERVER_TASK_BYTES
#define WEB_SERVER_TASK_BYTES (8 * 1024)
#endif
#ifndef WEB_SERVER_BYTES
#define WEB_SERVER_BYTES (8 * 1024)
#endif
// To be left over for Wi-Fi and BLE at work when both are up.
#ifndef WEB_START_MIN_LEFT
#define WEB_START_MIN_LEFT (16 * 1024)
#endif

// Whether Wi-Fi and BLE may start, and what to tell the user when one may not.
//
// On an ESP32-S3 without PSRAM both drivers share about 200 KB of heap. Neither fails
// cleanly when it runs out: esp_wifi_init() returns ESP_ERR_NO_MEM and leaves USB dead
// after a few tries, and NimBLEDevice::init() waits forever for a host that never
// syncs. So the memory is checked before the start, not after.
//
// Header-only and free of Arduino, so it runs on `native` (test/test_radio_start_policy).
// The device side is RadioStart.h.
namespace RadioStartPolicy {

  enum class Reason : uint8_t {
    Running,        // started, or may start
    Off,            // switched off by the user
    NoNetwork,      // Wi-Fi only: no saved network, so nothing to start for
    LowMemory,      // refused, the driver was not touched
    LastStartHung,  // BLE only: the previous start hung and restarted the board
    StartFailed,    // the driver was tried and returned an error
  };

  struct Heap {
    uint32_t free_bytes;
    uint32_t largest_block;
  };

  struct Limits {
    uint32_t min_free;
    uint32_t min_block;
  };

  inline Limits bleLimits(bool wifi_connected) {
    return {(uint32_t)(wifi_connected ? BLE_START_MIN_FREE_CONNECTED : BLE_START_MIN_FREE), BLE_START_MIN_BLOCK};
  }
  static const Limits kWifiLimits = {WIFI_START_MIN_FREE, WIFI_START_MIN_BLOCK};

  inline bool fits(const Heap& heap, const Limits& limits) {
    return heap.free_bytes >= limits.min_free && heap.largest_block >= limits.min_block;
  }

  struct WifiInputs {
    bool radio_enabled;  // saved setting
    bool has_network;    // saved network, or another reason to start (a scan)
    bool driver_ready;   // wifiDriverReady(): starting takes no new memory
    bool check_memory;   // false on boards with PSRAM
    Heap heap;
  };

  // Switching Wi-Fi off releases the driver's memory (esp_wifi_deinit), so only a driver
  // that is on counts. `just_released` is for a re-init that stops the driver and starts
  // it again at once.
  inline bool wifiDriverReady(bool driver_on, bool just_released) {
    return driver_on || just_released;
  }

  inline Reason decideWifi(const WifiInputs& in, const Limits& limits) {
    if (!in.radio_enabled) return Reason::Off;
    if (!in.has_network) return Reason::NoNetwork;
    if (in.check_memory && !in.driver_ready && !fits(in.heap, limits)) return Reason::LowMemory;
    return Reason::Running;
  }

  struct BleInputs {
    bool wanted;           // saved setting at boot, or the user asking for it now
    bool last_start_hung;  // lastBleStartHung(), at boot only
    bool check_memory;     // false on boards with PSRAM
    Heap heap;
  };

  inline Reason decideBle(const BleInputs& in, const Limits& limits) {
    if (!in.wanted) return Reason::Off;
    if (in.last_start_hung) return Reason::LastStartHung;
    if (in.check_memory && !fits(in.heap, limits)) return Reason::LowMemory;
    return Reason::Running;
  }

  // Whether the web server may open its port. If BLE is not up, the user can still switch it on, and with too little
  // memory that hangs. So then its room is left too, also on boards with PSRAM, which start BLE without a check.
  inline bool webFits(const Heap& heap, bool ble_up, bool task_running, const Limits& ble) {
    const uint32_t own = WEB_SERVER_BYTES + (task_running ? 0 : WEB_SERVER_TASK_BYTES);
    const Limits left = ble_up ? Limits{WEB_START_MIN_LEFT, 0} : ble;
    const uint32_t block = left.min_block > WEB_SERVER_TASK_BYTES ? left.min_block : WEB_SERVER_TASK_BYTES;
    return fits(heap, {own + left.min_free, block});
  }

  // The web server's .local name (mDNS), started while that server runs. It leaves room to open the server again, and
  // for BLE as above. By estimate: a task with 4 KB of stack, its queue, sockets and packets.
  static const uint32_t LOCAL_NAME_BYTES = 10240;

  inline bool localNameFits(const Heap& heap, bool ble_up, const Limits& ble) {
    if (heap.free_bytes < LOCAL_NAME_BYTES || heap.largest_block < LOCAL_NAME_BYTES) return false;
    return webFits({heap.free_bytes - LOCAL_NAME_BYTES, heap.largest_block - LOCAL_NAME_BYTES}, ble_up, true, ble);
  }

  // Only a start that worked is worth remembering. A refusal keeps what was saved.
  inline bool savedBlePreference(bool saved, Reason outcome) {
    return outcome == Reason::Running ? true : saved;
  }

  // Written to RTC memory for the duration of a BLE start. Still there after a crash
  // reset means the start never returned. RTC memory holds garbage after power-on, and
  // a user pressing reset halfway is no hang, so the reset cause has to agree.
  static const uint32_t kBleStartMarker = 0xB1E57A27u;

  inline bool lastBleStartHung(uint32_t marker, bool crash_reset) {
    return crash_reset && marker == kBleStartMarker;
  }

  // Wi-Fi retries from the main loop. Checking the heap again costs nothing. Trying a
  // driver that keeps failing does (it took USB down), so that stops until the user acts.
  static const uint32_t kWifiRetryMs = 60000;
  static const uint8_t kWifiMaxDriverFailures = 3;

  inline bool wifiRetryDue(Reason last, uint8_t driver_failures, uint32_t since_last_ms) {
    if (last == Reason::StartFailed && driver_failures >= kWifiMaxDriverFailures) return false;
    return since_last_ms >= kWifiRetryMs;
  }

  // Last resort for an unattended node: reboot when Wi-Fi worked this session and has been
  // unusable this long despite every retry. It does not depend on the driver: when that
  // keeps failing the retries stop, and a reboot is the only way back. Long enough for an
  // access point or DHCP server to restart.
  static const uint32_t kDeadLinkRebootMs = 15UL * 60UL * 1000UL;

  struct DeadLinkInputs {
    bool radio_enabled;      // saved setting
    bool has_network;        // saved network: without one there was nothing to recover
    bool was_usable;         // had an address since boot or the last Wi-Fi setting change.
                             // Else the node is just out of range, and would keep rebooting.
    uint32_t down_since_ms;  // 0 while the link is up
    uint32_t now_ms;
  };

  inline bool deadLinkRebootDue(const DeadLinkInputs& in) {
    if (!in.radio_enabled || !in.has_network || !in.was_usable) return false;
    if (in.down_since_ms == 0) return false;
    return (uint32_t)(in.now_ms - in.down_since_ms) >= kDeadLinkRebootMs;
  }

  // The user wanted the radio and did not get it.
  inline bool isRefusal(Reason r) {
    return r == Reason::LowMemory || r == Reason::LastStartHung || r == Reason::StartFailed;
  }

  // For `ble status`, `wifi status` and the boot log.
  inline const char* statusText(Reason r) {
    switch (r) {
      case Reason::Running:       return "on";
      case Reason::Off:           return "off";
      case Reason::NoNetwork:     return "off, no network set";
      case Reason::LowMemory:     return "off, not enough memory";
      case Reason::LastStartHung: return "off, last start hung";
      case Reason::StartFailed:   return "off, start failed";
    }
    return "off";
  }

  // One line on a 128 pixel display (21 characters).
  inline const char* screenText(Reason r) {
    switch (r) {
      case Reason::Running:       return "On";
      case Reason::Off:           return "Off";
      case Reason::NoNetwork:     return "No network set";
      case Reason::LowMemory:     return "Not enough memory";
      case Reason::LastStartHung: return "Last start hung";
      case Reason::StartFailed:   return "Start failed";
    }
    return "Off";
  }

  // Wi-Fi off gives its memory back at once. BLE off keeps it until the next boot.
  inline const char* bleHelp(Reason r) {
    switch (r) {
      case Reason::LowMemory:
        return "To use BLE instead of Wi-Fi: wifi off, then ble on.";
      case Reason::LastStartHung:
        return "To try again: ble on, or reboot. If it hangs again: wifi off, then ble on.";
      case Reason::StartFailed:
        return "To try again: reboot.";
      default:
        return "";
    }
  }

  inline const char* wifiHelp(Reason r) {
    switch (r) {
      case Reason::LowMemory:
      case Reason::LastStartHung:
        return "With a saved network, reboot: Wi-Fi then starts before BLE. To scan first: ble off, then reboot.";
      case Reason::StartFailed:
        return "To try again: ble off, then reboot.";
      default:
        return "";
    }
  }

}  // namespace RadioStartPolicy
