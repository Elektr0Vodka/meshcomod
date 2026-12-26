#pragma once

#include <stdint.h>
#include <stdio.h>

// Why the Wi-Fi station is not usable, in plain words. Fed from the ESP32 station
// events. Header-only and free of Arduino, so it runs on `native`
// (test/test_wifi_diag).
namespace WifiDisconnectReason {

  // wifi_err_reason_t values (esp_wifi_types.h).
  static const uint8_t kAssocLeave = 8;   // raised by our own WiFi.disconnect()
  static const uint16_t kNone = 0;
  static const uint16_t kNoIp = 0x100;    // not an ESP code: associated, no address

  inline const char* words(uint16_t code) {
    switch (code) {
      case 2:     return "authentication expired";
      case 15:                                    // 4-way handshake timeout
      case 204:   return "wrong password";        // handshake timeout
      case 200:   return "signal lost";           // beacon timeout
      case 201:   return "network not found";
      case 202:   return "authentication failed, check password";
      case 203:   return "association failed";
      case 205:   return "connection failed";
      case 210:   return "network found, security not compatible";   // ESP-IDF 5 (C6)
      case 211:   return "network found, security too weak";
      case 212:   return "network found, signal too weak";
      case kNoIp: return "no IP address";
      default:    return nullptr;
    }
  }

  inline void describe(uint16_t code, char* buf, size_t len) {
    const char* w = words(code);
    if (code == kNoIp) snprintf(buf, len, "%s", w);
    else if (w) snprintf(buf, len, "%s (%u)", w, (unsigned)code);
    else snprintf(buf, len, "code %u", (unsigned)code);
  }

  // The event calls come from the Wi-Fi event task, the reads and reset() from the
  // loop task, with no lock. Each field is a single word, so a read sees the old or
  // the new value. A race costs at most one stale or missing line of diagnostics.
  class Tracker {
  public:
    void onAssociated() { _associated = true; }

    void onGotIp() {
      _associated = true;
      _has_ip = true;
      _last = kNone;
      _reported = kNone;
    }

    void onDisconnected(uint8_t reason) {
      // Our own retry drops the link with ASSOC_LEAVE; that must not replace the
      // reason the router gave. It does end an association that never got DHCP.
      if (reason != kAssocLeave) _last = reason;
      else if (_associated && !_has_ip) _last = kNoIp;
      _associated = false;
      _has_ip = false;
    }

    // New credentials: the old failure says nothing about them.
    // Runs on the loop task: a disconnect arriving meanwhile can put the old
    // attempt's reason back until the next event, which is harmless.
    void reset() {
      _last = kNone;
      _reported = kNone;
    }

    // Words for a status reply. `connected` and `has_ip` are the live link state.
    // False when there is nothing to report.
    bool format(bool connected, bool has_ip, char* buf, size_t len) const {
      uint16_t code = _last;
      if (connected) code = has_ip ? kNone : kNoIp;
      else if (_associated) code = kNoIp;
      if (code == kNone) return false;
      describe(code, buf, len);
      return true;
    }

    // True once for each new reason, for a log line that does not repeat on every
    // retry.
    // Loop task only. A reason that changes between these reads is picked up on the
    // next call.
    bool takeChange(char* buf, size_t len) {
      const uint16_t code = _last;
      if (code == kNone || code == _reported) return false;
      _reported = code;
      describe(code, buf, len);
      return true;
    }

  private:
    volatile uint16_t _last = kNone;
    uint16_t _reported = kNone;
    volatile bool _associated = false;
    volatile bool _has_ip = false;
  };

}  // namespace WifiDisconnectReason
