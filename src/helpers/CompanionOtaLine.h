#pragma once

#include <string.h>
#include "BaseSerialInterface.h"

// Builds the frame that carries one line of OTA progress to a companion client: PUSH_CODE_BINARY_RESPONSE with tag 0.
// `frame` has room for MAX_FRAME_SIZE bytes, a longer line is cut. Returns the length of the frame.
inline size_t companionOtaLineFrame(const char* line, uint8_t* frame) {
  const size_t header = 6;   // code, reserved, tag (4)
  memset(frame, 0, header);
  frame[0] = 0x8C;
  size_t len = strlen(line);
  if (len > MAX_FRAME_SIZE - header) len = MAX_FRAME_SIZE - header;
  memcpy(&frame[header], line, len);
  return header + len;
}

// For a response from the mesh that no client asked for. The same push code carries it to all clients, so its own tag
// comes where the tag 0 of an OTA line is. A contact picks these bytes: with tag 0 it could pretend that the radio
// updates or restarts. Our requests never have tag 0, see RTCClock::getCurrentTimeUnique().
inline bool mayForwardResponse(const uint8_t* data, size_t len) {
  return len >= 4 && (data[0] | data[1] | data[2] | data[3]) != 0;
}
