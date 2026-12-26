#pragma once

#include <stdint.h>
#include <string.h>

// USB serial carries both typed commands and binary companion frames. A new line
// is taken as a command when it starts with a letter; this decides what happens to
// the rest of it when it does not arrive in one read. Header-only and free of
// Arduino, so it runs on `native` (test/test_wifi_diag).
namespace SerialCliRouting {

  // An unfinished line is dropped after this much silence.
  static const uint32_t kStaleLineMs = 30000;
  // '<' is part of a Wi-Fi value only this soon after the previous byte. Later than
  // that it is a companion app starting a frame on the port.
  static const uint32_t kAngleMs = 2000;

  enum class Byte {
    Append,       // part of the line
    EndOfLine,
    FrameStart,   // leave it unread for the frame reader and drop the line
    Reject,       // consume it and drop the line, store nothing
  };

  inline bool lineIsStale(uint32_t idle_ms) { return idle_ms >= kStaleLineMs; }

  // True for a line that stores what follows in flash as SSID or password. That includes the password of the web
  // client, in builds that have it.
  inline bool isWifiValueLine(const char* partial) {
#ifdef WITH_COMPANION_WEB
    if (strncmp(partial, "set web.password ", 17) == 0) return true;
#endif
    return strncmp(partial, "set wifi.ssid ", 14) == 0 || strncmp(partial, "set wifi.pwd ", 13) == 0;
  }

  // '<' starts a binary frame, except inside a Wi-Fi SSID or password being typed.
  inline bool isLiteralAngle(const char* partial, uint32_t idle_ms) {
    return isWifiValueLine(partial) && idle_ms < kAngleMs;
  }

  // A CR or LF after a Wi-Fi value that ends in '<' can be the low length byte of
  // an app frame instead of Enter: the reader then waits briefly for one more byte.
  inline bool mayBeFrameHeader(const char* partial) {
    const size_t len = strlen(partial);
    return isWifiValueLine(partial) && len > 0 && partial[len - 1] == '<';
  }

  // `following` is that byte, -1 if none came. A zero is the high length byte.
  inline bool isFrameHeader(const char* partial, int following) {
    return following == 0 && mayBeFrameHeader(partial);
  }

  // What to do with the next byte of the line in `partial`. A control byte in a
  // Wi-Fi value is frame data (every frame length has a zero high byte), and a
  // zero would also hide the rest of the line from strlen(). DEL is what many
  // terminals send for Backspace, which this reader does not edit with.
  inline Byte classify(const char* partial, int next, uint32_t idle_ms) {
    if (next == '<' && !isLiteralAngle(partial, idle_ms)) return Byte::FrameStart;
    if (next == '\r' || next == '\n') return Byte::EndOfLine;
    if (next >= 0 && (next < 0x20 || next == 0x7F) && isWifiValueLine(partial)) return Byte::Reject;
    return Byte::Append;
  }

  // True when `next` belongs to the command line already started in `partial`, even
  // if it is a space, digit or '!', which the frame reader would drop.
  inline bool continuesLine(const char* partial, int next, uint32_t idle_ms) {
    if (partial[0] == '\0' || lineIsStale(idle_ms)) return false;
    if (next == '<' && !isLiteralAngle(partial, idle_ms)) return false;
    static const char* const starts[] = { "set ", "get ", "wifi.",
#ifdef WITH_COMPANION_WEB
                                          "web.",   // web.password reset
#endif
                                        };
    const size_t len = strlen(partial);
    for (const char* start : starts) {
      const size_t n = strlen(start);
      if (strncmp(partial, start, len < n ? len : n) == 0) return true;
    }
    return false;
  }

}  // namespace SerialCliRouting
