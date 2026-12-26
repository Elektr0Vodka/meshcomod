#pragma once

// Ported from agessaman/MeshCore (https://github.com/agessaman/MeshCore),
// branch observer-firmware-dev, commit 28a57bb2, MIT license.

#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace CompanionWebRequest {
constexpr char LoginPath[] = "/api/login";
constexpr char FormType[] = "application/x-www-form-urlencoded";
constexpr char SessionPath[] = "/api/session";
constexpr char TicketPath[] = "/api/ws-ticket";

// ASCII case-insensitive strncmp == 0. strings.h is not a standard C++ header.
inline bool samePrefix(const char* a, const char* b, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
    if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
    if (x != y) return false;
    if (!x) break;
  }
  return true;
}

template <class Headers>
const char* uniqueHeader(const Headers& headers, const char* name) {
  const char* result = nullptr;
  for (const auto& header : headers) {
    const char* key = header.name().c_str();
    if (!samePrefix(key, name, strlen(name) + 1)) continue;
    const char* value = header.value().c_str();
    if (result || !value || !*value || header.value().length() != strlen(value)) return nullptr;
    result = value;
  }
  return result;
}

inline bool matches(const char* host, const char* name, unsigned port) {
  if (!name || !*name) return false;
  size_t n = strlen(name);
  if (!samePrefix(host, name, n)) return false;
  if (port == 80) return !host[n];
  char suffix[12];
  snprintf(suffix, sizeof(suffix), ":%u", port);
  return strcmp(host + n, suffix) == 0;
}

// The only request that may have a body. `multipart`: the library has seen a multipart type, also when another
// Content-Type header came after it.
inline bool isLoginForm(bool post, const char* path, const char* type, bool multipart) {
  return post && !multipart && !strcmp(path, LoginPath) && !strcmp(type, FormType);
}

// Returns 0, 401, 403 or 421.
inline int check(const char* host, const char* ip, const char* hostname, unsigned port, unsigned httpPort,
                 bool post, bool upgrade, const char* origin, const char* protocol) {
  const char* name = nullptr;
  if (host && *host) {
    if (matches(host, ip, port)) name = ip;
    else if (matches(host, hostname, port)) name = hostname;
  }
  if (!name) return 421;
  if (post || upgrade) {
    if (!origin || !*origin || !strcmp(origin, "null")) return upgrade ? 401 : 403;
    if (strncmp(origin, "http://", 7) || !matches(origin + 7, name, httpPort)) return upgrade ? 401 : 403;
  }
  if (upgrade && (!protocol || strcmp(protocol, "meshcore-companion-v1"))) return 401;
  return 0;
}
}
