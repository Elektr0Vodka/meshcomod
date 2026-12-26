#pragma once

#include <stdint.h>
#include <string.h>

// Appends `len` bytes to a frame that has `used` bytes, cutting off what goes past `max` (MAX_FRAME_SIZE).
// Returns the new length of the frame. The largest mesh response plus its frame header is longer than a frame.
inline int appendToFrame(uint8_t* frame, int used, int max, const uint8_t* data, int len) {
  if (len > max - used) len = max - used;
  if (len <= 0) return used;
  memcpy(&frame[used], data, len);
  return used + len;
}
