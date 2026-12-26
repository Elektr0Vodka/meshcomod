#pragma once

// The login of the page that `ota start` opens in companion builds. Standard C++ only, tested natively.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace OtaPageLogin {

static const char* const User = "ota";
static constexpr size_t PasswordSize = 9;
static constexpr size_t ReplySize = 160;   // of the buffer for the reply to `ota start`, also what fits in one frame

// 8 characters that are easy to type on a phone: no capitals, and no l, o, 0 or 1. 32 characters divide the range of
// `random`, so none is preferred.
inline void generate(char (&password)[PasswordSize], uint32_t (*random)()) {
  static const char alphabet[] = "abcdefghijkmnpqrstuvwxyz23456789";
  static_assert(sizeof(alphabet) - 1 == 32, "a power of two");
  for (size_t i = 0; i < PasswordSize - 1; ++i) password[i] = alphabet[random() % 32];
  password[PasswordSize - 1] = 0;
}

// Adds lines to "Started: http://<address of the access point>/update", which stays as it is for apps that look for
// it. `wifi_ip`: "" if the radio is not on a Wi-Fi network.
inline void append(char* reply, size_t size, const char* wifi_ip, const char* password) {
  size_t len = strlen(reply);
  if (wifi_ip[0] && len < size) {
    snprintf(reply + len, size - len, "\nOn Wi-Fi: http://%s/update", wifi_ip);
    len = strlen(reply);
  }
  if (len < size) snprintf(reply + len, size - len, "\nUser: %s\nPassword: %s", User, password);
}

}  // namespace OtaPageLogin
