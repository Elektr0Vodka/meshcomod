#pragma once

#include <lwip/sockets.h>
#include <stddef.h>
#include <stdint.h>

// WiFiClient::write() waits up to 10 seconds when the client does not read, and the mesh with it.
// These never wait. `fd` is WiFiClient::fd().

// True if the socket takes a frame now. lwIP wants a good part of its send buffer free for this, much more than one frame.
inline bool socketHasRoom(int fd) {
  if (fd < 0) return false;
  fd_set set;
  FD_ZERO(&set);
  FD_SET(fd, &set);
  struct timeval no_wait = {0, 0};
  return select(fd + 1, NULL, &set, NULL, &no_wait) > 0 && FD_ISSET(fd, &set);
}

// Returns the number of bytes the socket took, 0 if it has no room or is closed.
inline size_t socketSendNow(int fd, const uint8_t* buf, size_t len) {
  if (!socketHasRoom(fd)) return 0;
  int n = send(fd, buf, len, MSG_DONTWAIT);
  return n > 0 ? (size_t)n : 0;
}
