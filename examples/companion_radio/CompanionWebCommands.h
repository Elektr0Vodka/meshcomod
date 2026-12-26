#pragma once

// The `web.` commands of a build with the web client, and who may run them. Standard C++ only. A command from the
// mesh has no CliOrigin: its caller must not come here.

#include "CompanionBrowserPolicy.h"
#include "CompanionWebAuth.h"

enum class WebCommand : uint8_t {
  None,            // not one of these commands
  GetPassword,     // get web.password
  SetPassword,     // set web.password <8 to 64 bytes>
  ResetPassword,   // web.password reset
  GetEnabled,      // get web.enabled
  SetEnabled,      // set web.enabled 0|1
  GetStatus,       // get web.status
  Invalid          // one of these, written wrong
};

struct WebCommandParsed {
  WebCommand cmd;
  const char* arg;   // SetPassword: the new password, inside `text`. Invalid: the reply.
  bool on;           // SetEnabled
};

// An Invalid `text` can hold a password too: keep it out of logs and histories, as SetPassword.
inline WebCommandParsed parseWebCommand(const char* text) {
  const auto parsed = [](WebCommand cmd) { return WebCommandParsed{cmd, nullptr, false}; };
  const auto invalid = [](const char* reply) { return WebCommandParsed{WebCommand::Invalid, reply, false}; };

  const char* p = text;
  if (takeCliWord(p, "web.password")) {
    if (takeCliWord(p, "reset") && !*p) return parsed(WebCommand::ResetPassword);
    return invalid("ERR: use web.password reset");
  }
  const bool read = takeCliWord(p, "get");
  if (!read && !takeCliWord(p, "set")) return parsed(WebCommand::None);

  const char* const name = p;
  if (takeCliWord(p, "web.password")) {
    if (read) return parsed(WebCommand::GetPassword);
    if (!*p) return invalid("ERR: use set web.password <new password>");
    // One blank or tab separates the password from the name. All that follows is the password, nothing is cut off.
    const char* const password = name + strlen("web.password") + 1;
    const size_t len = strlen(password);
    // A password field on a web page cannot take control characters, so nobody could log in with them.
    for (size_t i = 0; i < len; ++i) {
      const unsigned char byte = password[i];
      if (byte < 0x20 || byte == 0x7F) return invalid("ERR: password has a control character");
    }
    if (password[0] == ' ' || password[len - 1] == ' ') {
      return invalid("ERR: password must not start or end with a blank");
    }
    if (len < 8 || len > CompanionWebAuth::MaxPassword) return invalid("ERR: password must be 8 to 64 bytes");
    return WebCommandParsed{WebCommand::SetPassword, password, false};
  }
  if (takeCliWord(p, "web.enabled")) {
    if (read) return parsed(WebCommand::GetEnabled);
    const bool on = takeCliWord(p, "1");
    if ((!on && !takeCliWord(p, "0")) || *p) return invalid("ERR: use 0 or 1");
    return WebCommandParsed{WebCommand::SetEnabled, nullptr, on};
  }
  if (read && takeCliWord(p, "web.status")) return parsed(WebCommand::GetStatus);
  return parsed(WebCommand::None);
}

// The password is read and changed only over USB and Bluetooth, everything else from any local client.
inline bool webCommandAllowed(WebCommand cmd, CliOrigin origin) {
  switch (cmd) {
    case WebCommand::GetPassword:
    case WebCommand::SetPassword:
    case WebCommand::ResetPassword:
      return mayChangeWebSecurity(origin);
    case WebCommand::None:
      return false;
    default:
      return true;
  }
}
