#pragma once

#include <stddef.h>
#include <stdio.h>

// Reply target: -1 = USB, -2 = BLE (when BLE_PIN_CODE), 0..N = TCP client index, 100+ = WebSocket client index
#define REPLY_TARGET_USB   (-1)
#define REPLY_TARGET_BLE   (-2)
#define REPLY_TARGET_WS_0  100

// Slot and default client id of every reply target. TCP, WS and BROWSERS are the numbers of places. The places for
// browsers come after those for the other WebSocket clients, so they do not change any other slot, target or id.
template <int TCP, int WS, int BROWSERS>
struct CompanionTargets {
  static constexpr int SLOTS = 2 + TCP + WS + BROWSERS;   // usb, ble, tcp0.., ws0.., web0..

  static bool isBrowser(int target) {
    return target >= REPLY_TARGET_WS_0 + WS && target < REPLY_TARGET_WS_0 + WS + BROWSERS;
  }

  // -1 if the target does not exist
  static int slotOf(int target) {
    if (target == REPLY_TARGET_USB) return 0;
    if (target == REPLY_TARGET_BLE) return 1;
    if (target >= 0 && target < TCP) return 2 + target;
    if (target >= REPLY_TARGET_WS_0 && target < REPLY_TARGET_WS_0 + WS + BROWSERS)
      return 2 + TCP + (target - REPLY_TARGET_WS_0);
    return -1;
  }

  // Inverse of slotOf()
  static int targetOf(int slot) {
    if (slot == 0) return REPLY_TARGET_USB;
    if (slot == 1) return REPLY_TARGET_BLE;
    slot -= 2;
    return slot < TCP ? slot : REPLY_TARGET_WS_0 + (slot - TCP);
  }

  static void defaultId(int target, char* dest, size_t max_len) {
    if (target == REPLY_TARGET_USB) snprintf(dest, max_len, "usb");
    else if (target == REPLY_TARGET_BLE) snprintf(dest, max_len, "ble");
    else if (isBrowser(target)) snprintf(dest, max_len, "web%d", target - REPLY_TARGET_WS_0 - WS);
    else if (target >= REPLY_TARGET_WS_0) snprintf(dest, max_len, "ws%d", target - REPLY_TARGET_WS_0);
    else snprintf(dest, max_len, "tcp%d", target);
  }

  // Every id of a browser starts with this, and no other id does. So whatever is kept per id (place in the history,
  // protocol version) is never shared by a browser and another client that use the same name.
  static constexpr char BROWSER_ID_MARK = '\x01';

  static bool isBrowserId(const char* id) { return BROWSERS > 0 && id && id[0] == BROWSER_ID_MARK; }

  // `own` is the id that the client gave itself, "" if none.
  static void clientId(int target, const char* own, char* dest, size_t max_len) {
    if (isBrowser(target) && max_len > 1) {
      *dest++ = BROWSER_ID_MARK;
      max_len--;
    } else if (isBrowserId(own)) {
      own = "";
    }
    if (own[0] != '\0') snprintf(dest, max_len, "%s", own);
    else defaultId(target, dest, max_len);
  }
};
