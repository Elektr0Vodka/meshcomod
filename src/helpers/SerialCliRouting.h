#pragma once

#include <string.h>

// USB serial carries both typed commands and binary companion frames. A new line
// is taken as a command when it starts with a letter; this decides what happens to
// the rest of it when it does not arrive in one read. Header-only and free of
// Arduino, so it runs on `native` (test/test_wifi_diag).
namespace SerialCliRouting {

  // '<' starts a binary frame, except inside a Wi-Fi SSID or password.
  inline bool isLiteralAngle(const char* partial) {
    return strncmp(partial, "set wifi.ssid ", 14) == 0 || strncmp(partial, "set wifi.pwd ", 13) == 0;
  }

  // True when `next` belongs to the command line already started in `partial`, even
  // if it is a space, digit or '!', which the frame reader would drop.
  inline bool continuesLine(const char* partial, int next) {
    if (partial[0] == '\0') return false;
    if (next == '<' && !isLiteralAngle(partial)) return false;
    static const char* const starts[] = { "set ", "get ", "wifi." };
    const size_t len = strlen(partial);
    for (const char* start : starts) {
      const size_t n = strlen(start);
      if (strncmp(partial, start, len < n ? len : n) == 0) return true;
    }
    return false;
  }

}  // namespace SerialCliRouting
