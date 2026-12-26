#pragma once

// Which frame of a full send queue makes room for a new one: an RX log frame first, else the oldest if the caller
// allows that. -1: none, refuse the new frame. `is_low(i)` is true if queued frame i is an RX log frame.
template <class IsLow>
int frameToEvict(int queued, bool new_is_low, bool may_drop_oldest, IsLow is_low) {
  if (new_is_low) return -1;
  for (int i = 0; i < queued; i++)
    if (is_low(i)) return i;
  return may_drop_oldest ? 0 : -1;
}
