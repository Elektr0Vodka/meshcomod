#pragma once

#include <stddef.h>
#include <stdint.h>

// Sends a whole frame or nothing. `send(buf, len)` returns how many bytes the socket took at once, 0 if it has no
// room. False if the frame was not sent. The caller may then try again, except after a part of the frame: the
// client would take a new header for the rest of it, so `drop()` has to close that connection.
template <class Send, class Drop>
bool sendWholeFrame(const uint8_t* buf, size_t len, Send send, Drop drop) {
  size_t sent = send(buf, len);
  if (sent > 0 && sent < len) drop();
  return sent == len;
}
