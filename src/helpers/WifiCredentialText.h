#pragma once

#include <string.h>

// SSID and password as they arrive on the command line. Header-only and free of
// Arduino, so it runs on `native` (test/test_wifi_diag).
namespace WifiCredentialText {

  static const size_t kMaxSsidLen = 32;   // 802.11 limit
  static const size_t kMaxPwdLen = 63;    // WPA passphrase limit

  inline bool ssidFits(const char* s) { return s != nullptr && strlen(s) <= kMaxSsidLen; }
  inline bool pwdFits(const char* s) { return s != nullptr && strlen(s) <= kMaxPwdLen; }

  inline char* trimWsInPlace(char* s) {
    if (!s) return s;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
      s[--n] = '\0';
    }
    return s;
  }

  // Trims, then removes one pair of matching quotes. Everything between the quotes
  // is kept, so `" net "` keeps its spaces.
  inline char* unquoteInPlace(char* s) {
    s = trimWsInPlace(s);
    if (!s) return s;
    size_t n = strlen(s);
    if (n >= 2 && (s[0] == '"' || s[0] == '\'') && s[n - 1] == s[0]) {
      s[n - 1] = '\0';
      s++;
    }
    return s;
  }

}  // namespace WifiCredentialText
