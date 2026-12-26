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
