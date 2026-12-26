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

// Time for an answer of many frames, sent in one go while the mesh waits.
class CompanionAnswerDeadline {
  uint32_t _started;

public:
  static const uint32_t LIMIT_MS = 1000;   // for all frames together

  explicit CompanionAnswerDeadline(uint32_t now) : _started(now) { }

  // Sends the next frame when the client has room. False if it did not go: stop the answer there.
  // `can_wait` is false for a queue that only the main loop empties, where waiting does not help.
  template <class Now, class Busy, class Pause, class Send>
  bool send(bool can_wait, Now now, Busy busy, Pause pause, Send send) {
    while (can_wait && busy()) {
      if ((uint32_t)(now() - _started) >= LIMIT_MS) return false;
      pause();
    }
    return send();
  }
};
