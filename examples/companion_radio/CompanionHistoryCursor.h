#pragma once

#include <stdint.h>

// Sequence number of the first history entry. 0 means "nothing delivered" and "not stored".
static const uint32_t COMPANION_FIRST_HISTORY_SEQ = 1;

// Cursor for a new client: one before the oldest stored entry, so that it gets all of them.
// `next_seq` is the number of the next entry to be stored, `count` how many are stored.
inline uint32_t companionHistoryStart(uint32_t next_seq, uint32_t count) {
  return next_seq > count ? next_seq - count - 1 : 0;
}
