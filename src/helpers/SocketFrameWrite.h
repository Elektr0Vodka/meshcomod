#pragma once

#include <stddef.h>
#include <stdint.h>
#include "StallTimer.h"

// A socket reports room only while more than half of its send buffer is free. Bulk frames (contact lists, RX log,
// messages to all) stop there, so the rest is a reserve in which a reply to a command still fits.
enum class FrameKind : uint8_t {
  Bulk,
  Reply   // also for the few small pushes an app waits for
};

// Sends a whole frame or nothing, without waiting. False if it was not sent; the caller may then try again.
//   has_room()       true if the socket reports room
//   send(buf, len)   returns how many bytes the socket took at once, 0 if none
//   drop()           closes the connection. Needed after a part of a frame: the client would take the header of the
//                    next frame for the rest of this one.
template <class HasRoom, class Send, class Drop>
bool sendSocketFrame(const uint8_t* buf, size_t len, FrameKind kind, StallTimer& stall, uint32_t now,
                     HasRoom has_room, Send send, Drop drop) {
  if (has_room()) {
    stall.clear();
  } else {
    stall.noRoom(now);   // a reply from the reserve does not stop the timer
    if (kind == FrameKind::Bulk) return false;
  }
  size_t sent = send(buf, len);
  if (sent > 0 && sent < len) drop();
  return sent == len;
}
