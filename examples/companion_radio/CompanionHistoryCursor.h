#pragma once

#include <stdint.h>
#include <string.h>
#include <helpers/CompanionClientRef.h>

// Sequence number of the first history entry. 0 means "nothing delivered" and "not stored".
static const uint32_t COMPANION_FIRST_HISTORY_SEQ = 1;

// Cursor for a new client: one before the oldest stored entry, so that it gets all of them.
// `next_seq` is the number of the next entry to be stored, `count` how many are stored.
inline uint32_t companionHistoryStart(uint32_t next_seq, uint32_t count) {
  return next_seq > count ? next_seq - count - 1 : 0;
}

// After a broadcast of entry `seq`: counts it as delivered for the clients that got it. Not for a client that
// still has older entries to fetch: the cursor would skip those. It gets this entry again at its next sync.
// `seq` 0 (not stored) moves nothing.
// `delivered(const char* id)` tells whether the client with this id did.
template <class Cursor, class Delivered>
void companionHistoryAdvance(Cursor* cursors, int n, uint32_t seq, Delivered delivered) {
  for (int i = 0; i < n; i++) {
    if (seq != 0 && cursors[i].last_delivered_seq == seq - 1 && delivered(cursors[i].client_id)) cursors[i].last_delivered_seq = seq;
  }
}

// Place to reuse when all `n` cursors (at least 1) are taken: of the clients that are not connected the
// one furthest behind. If all are connected, the one furthest behind of all.
// `connected(const char* id)` tells whether a client with this id is connected now.
template <class Cursor, class IsConnected>
int companionHistoryEvict(const Cursor* cursors, int n, IsConnected connected) {
  int slot = 0;
  bool slot_connected = connected(cursors[0].client_id);
  for (int i = 1; i < n; i++) {
    bool c = connected(cursors[i].client_id);
    if (c != slot_connected ? !c : cursors[i].last_delivered_seq < cursors[slot].last_delivered_seq) {
      slot = i;
      slot_connected = c;
    }
  }
  return slot;
}

// Index of the cursor of client `id`, made if there is none yet. `n` of `max` places are in use.
// Call it for every sync, also with an empty history: without a cursor the client would get the next message
// live and again at its next sync.
template <class Cursor, class IsConnected>
int companionHistoryCursor(Cursor* cursors, int& n, int max, const char* id, uint32_t next_seq, uint32_t count,
                           IsConnected connected) {
  for (int i = 0; i < n; i++)
    if (strcmp(cursors[i].client_id, id) == 0) return i;
  // Every browser running the web client keeps its own cursor, so the table can fill up. The client that loses
  // its place starts from the oldest kept message.
  int slot = n < max ? n++ : companionHistoryEvict(cursors, n, connected);
  const size_t size = sizeof(cursors[slot].client_id);
  strncpy(cursors[slot].client_id, id, size - 1);
  cursors[slot].client_id[size - 1] = 0;
  cursors[slot].last_delivered_seq = companionHistoryStart(next_seq, count);
  return slot;
}

// Messages that were sent to a browser as the answer to a sync request, one per connection. Writing to a browser only
// puts the frame in its queue. That it arrived shows when the browser asks for the next one. If the connection is lost
// before that, the message is sent again. N is at least the number of browser targets.
template <int N>
class CompanionQueuedSyncs {
  struct Entry {
    CompanionClientRef who;   // conn 0: free
    uint32_t seq;
  };
  Entry _entries[N];

public:
  CompanionQueuedSyncs() : _entries() { }

  // An entry of an older connection on the same target is replaced.
  void put(const CompanionClientRef& who, uint32_t seq) {
    if (who.conn == 0) return;
    Entry* place = nullptr;
    for (int i = 0; i < N; i++) {
      Entry& e = _entries[i];
      if (e.who.conn != 0 && e.who.target == who.target) {
        place = &e;
        break;
      }
      if (e.who.conn == 0 && !place) place = &e;
    }
    if (!place) return;
    place->who = who;
    place->seq = seq;
  }

  // Number of the message this connection was sent last, 0 if none. Forgets it, and also that of an older connection
  // on the same target.
  uint32_t take(const CompanionClientRef& who) {
    for (int i = 0; i < N; i++) {
      Entry& e = _entries[i];
      if (e.who.conn == 0 || e.who.target != who.target) continue;
      const bool same = e.who.conn == who.conn;
      e.who.conn = 0;
      return same ? e.seq : 0;
    }
    return 0;
  }
};
