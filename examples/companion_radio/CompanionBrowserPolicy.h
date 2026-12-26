#pragma once

// What a browser, and who else is connected, may do in a build with the web client. Standard C++ only.

#include <stdint.h>
#include <string.h>
#include <helpers/CompanionTargets.h>
#include "CompanionWebRequest.h"

// A browser gets no live copy of a message, only the "message waiting" push: its page takes a message as the answer
// to an open sync request.
// Messages come at the next sync, but channel data (27) does not: no sync sends it, to any client. So a browser does
// not get channel data at all.
inline bool browserGetsBroadcast(uint8_t code) {
  switch (code) {
    case 7:    // RESP_CODE_CONTACT_MSG_RECV
    case 8:    // RESP_CODE_CHANNEL_MSG_RECV
    case 16:   // RESP_CODE_CONTACT_MSG_RECV_V3
    case 17:   // RESP_CODE_CHANNEL_MSG_RECV_V3
    case 27:   // RESP_CODE_CHANNEL_DATA_RECV
      return false;
    default:
      return true;
  }
}

// Where a command came from. A command from the mesh has none of these.
enum class CliOrigin : uint8_t { Usb, Ble, Tcp, WebSocket, Browser, Screen };

// `target` as in CompanionTargets.h, so only right for the multi-transport builds.
inline CliOrigin cliOriginOf(int target, bool browser) {
  if (browser) return CliOrigin::Browser;
  if (target == REPLY_TARGET_USB) return CliOrigin::Usb;
  if (target == REPLY_TARGET_BLE) return CliOrigin::Ble;
  return target >= REPLY_TARGET_WS_0 ? CliOrigin::WebSocket : CliOrigin::Tcp;
}

// Anyone on the network can use TCP and the WebSocket.
inline bool mayChangeWebSecurity(CliOrigin o) {
  return o == CliOrigin::Usb || o == CliOrigin::Ble;
}

// If the next word of `p` is `word`, in upper or lower case, steps over it and the blanks around it.
inline bool takeCliWord(const char*& p, const char* word) {
  const size_t n = strlen(word);
  const char* s = p + strspn(p, " \t");
  if (!CompanionWebRequest::samePrefix(s, word, n) || (s[n] && s[n] != ' ' && s[n] != '\t')) return false;
  p = s + n;
  p += strspn(p, " \t");
  return true;
}

// `get ws.auth`, `set ws.auth open` and `set ws.auth ticket`. False: another command.
//   get()          true if a ticket is needed
//   set(bool)      saves and applies it, false if that failed
template <class Get, class Set>
bool wsAuthCommand(const char* command, CliOrigin origin, Get get, Set set, const char*& reply) {
  const bool read = takeCliWord(command, "get");
  if (!read && !takeCliWord(command, "set")) return false;
  if (!takeCliWord(command, "ws.auth")) return false;
  if (read) {
    reply = get() ? "> ticket" : "> open";
    return true;
  }
  if (!mayChangeWebSecurity(origin)) {
    reply = "ERR: only over USB or Bluetooth";
    return true;
  }
  const bool ticket = takeCliWord(command, "ticket");
  if ((!ticket && !takeCliWord(command, "open")) || *command) reply = "ERR: use open or ticket";
  else reply = set(ticket) ? "OK" : "ERR: could not be saved";
  return true;
}
