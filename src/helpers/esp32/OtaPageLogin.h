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

// The paths that ask for the login. All others answer 404, which the page of the web client counts on for /api/.
inline bool isPagePath(const char* path) {
  if (!path) return false;   // no memory for it
  const auto under = [path](const char* dir) {
    const size_t n = strlen(dir);
    return strncmp(path, dir, n) == 0 && (path[n] == 0 || path[n] == '/');
  };
  return strcmp(path, "/") == 0 || under("/log") || under("/update");
}

struct Field {
  const char* text;
  size_t len;   // 0: empty or missing
};

// `name=value` or `name="value"` of a digest header. A comma always ends a value, as in the web server library.
inline Field field(const char* header, const char* name) {
  const size_t n = strlen(name);
  for (const char* p = header; *p;) {
    p += strspn(p, " \t,");
    const size_t len = strcspn(p, ",");
    if (len > n && memcmp(p, name, n) == 0 && p[n] == '=') {
      Field f = {p + n + 1, len - n - 1};
      while (f.len > 0 && (f.text[f.len - 1] == ' ' || f.text[f.len - 1] == '\t')) --f.len;
      if (f.len >= 2 && f.text[0] == '"' && f.text[f.len - 1] == '"') f = {f.text + 1, f.len - 2};
      return f;
    }
    p += len;
  }
  return {"", 0};
}

static constexpr size_t MaxHeader = 512;   // browsers send about 300

// The digest login, without the heap. The check of ESPAsyncWebServer 3.10.3 passes without the password: it hashes
// the text length modulo 65536, and leaves out what it has no memory for.
// `header`: what follows "Digest ". Md5: update(const char*, size_t), then once hex(char (&)[33]) in lower case.
template <class Md5>
bool digestOk(const char* header, const char* method, const char* password) {
  if (!header || !password[0] || strnlen(header, MaxHeader + 1) > MaxHeader) return false;
  const Field user = field(header, "username");
  const Field response = field(header, "response");
  if (user.len != strlen(User) || memcmp(user.text, User, user.len) != 0 || response.len != 32) return false;

  const auto add = [](Md5& md5, const char* text, size_t len) {
    md5.update(text, len);
    md5.update(":", 1);
  };
  char ha1[33], ha2[33], expected[33];
  Md5 first;
  add(first, User, strlen(User));
  const Field realm = field(header, "realm");
  add(first, realm.text, realm.len);
  first.update(password, strlen(password));
  first.hex(ha1);

  Md5 second;
  add(second, method, strlen(method));
  const Field uri = field(header, "uri");
  second.update(uri.text, uri.len);
  second.hex(ha2);

  Md5 all;
  add(all, ha1, 32);
  for (const char* name : {"nonce", "nc", "cnonce", "qop"}) {
    const Field f = field(header, name);
    add(all, f.text, f.len);
  }
  all.update(ha2, 32);
  all.hex(expected);
  return memcmp(expected, response.text, 32) == 0;
}

}  // namespace OtaPageLogin
