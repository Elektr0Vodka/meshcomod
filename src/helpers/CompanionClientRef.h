#pragma once

#include <stdint.h>

// One companion connection: where to send, and which connection was there.
// A target (slot) is reused by later clients, the connection id is not.
struct CompanionClientRef {
  int target;      // same values as BaseSerialInterface::getReplyTarget()
  uint32_t conn;   // connection id, 0 = not connected
};

inline bool sameClient(const CompanionClientRef& a, const CompanionClientRef& b) {
  return a.target == b.target && a.conn == b.conn;
}
