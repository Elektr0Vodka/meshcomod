#pragma once

#include <stdint.h>
#include <helpers/CompanionClientRef.h>

enum class PendingKind : uint8_t { None, Login, Status, Telemetry, Binary, PathDiscovery, Trace };

// Remote requests that wait for a reply, and which client asked. Each client waits for one at a time.
// `node` is the first 4 bytes of the public key of the remote node.
template <int N>
class CompanionPendingReplies {
  struct Entry {
    CompanionClientRef who;
    PendingKind kind;
    uint32_t node;
    uint32_t tag;
    uint32_t set_at;
  };
  Entry _entries[N];   // the first _count are in use, oldest first
  int _count;

  void removeAt(int idx) {
    _count--;
    for (int i = idx; i < _count; i++) _entries[i] = _entries[i + 1];
  }

  int takeAll(PendingKind kind, uint32_t node, CompanionClientRef* who, int max) {
    int n = 0;
    for (int i = 0; i < _count && n < max; ) {
      if (_entries[i].kind == kind && _entries[i].node == node) {
        who[n++] = _entries[i].who;
        removeAt(i);
      } else {
        i++;
      }
    }
    return n;
  }

public:
  CompanionPendingReplies() : _entries(), _count(0) { }

  // One entry per target: replaces whatever this target waited for. If the table is
  // full, reuses the entry that was set the longest time ago.
  // `now` is a millisecond clock that may roll over. Login and Status need it, see dropOldNodeMatches().
  void set(const CompanionClientRef& who, PendingKind kind, uint32_t node, uint32_t tag, uint32_t now = 0) {
    for (int i = 0; i < _count; i++) {
      if (_entries[i].who.target == who.target) {
        removeAt(i);
        break;
      }
    }
    if (_count == N) removeAt(0);
    Entry& e = _entries[_count++];
    e.who = who;
    e.kind = kind;
    e.node = node;
    e.tag = tag;
    e.set_at = now;
  }

  // Forget Login and Status requests that wait longer than `max_age`. Both can match on node alone, so an
  // unanswered one would take a reply meant for another client. The other kinds always need the tag and can stay.
  void dropOldNodeMatches(uint32_t now, uint32_t max_age) {
    for (int i = 0; i < _count; ) {
      const Entry& e = _entries[i];
      bool by_node = e.kind == PendingKind::Login || e.kind == PendingKind::Status;
      if (by_node && (uint32_t)(now - e.set_at) > max_age) {
        removeAt(i);
      } else {
        i++;
      }
    }
  }

  // Login, Status, Telemetry or Binary reply from `node`. Fills `who`, removes the entries, returns how many.
  // Clients that do not fit in `max` keep waiting. `kind` is None when nothing matches.
  int takeResponse(uint32_t node, uint32_t tag, bool has_payload, PendingKind& kind, CompanionClientRef* who, int max) {
    kind = PendingKind::None;
    if (max <= 0) return 0;

    // An exact match goes first, so a status reply is not taken for the answer to a login.
    // A login reply has the clock of the repeater in place of the tag. In a very small window that can
    // equal the tag another client waits for, and then that client gets the login reply.
    if (has_payload) {
      for (int i = 0; i < _count; i++) {
        const Entry& e = _entries[i];
        bool by_tag = e.kind == PendingKind::Status || e.kind == PendingKind::Telemetry || e.kind == PendingKind::Binary;
        if (by_tag && e.node == node && e.tag == tag) {
          kind = e.kind;
          who[0] = e.who;
          removeAt(i);
          return 1;
        }
      }
    }

    // A login belongs to the radio, so every client waiting for this node may know the result.
    int n = takeAll(PendingKind::Login, node, who, max);
    if (n > 0) {
      kind = PendingKind::Login;
      return n;
    }

    // Old repeaters do not return the tag of a status request.
    if (has_payload) {
      n = takeAll(PendingKind::Status, node, who, max);
      if (n > 0) kind = PendingKind::Status;
    }
    return n;
  }

  // Exact match on kind and tag (path discovery, trace).
  bool takeByTag(PendingKind kind, uint32_t tag, CompanionClientRef& who) {
    for (int i = 0; i < _count; i++) {
      if (_entries[i].kind == kind && _entries[i].tag == tag) {
        who = _entries[i].who;
        removeAt(i);
        return true;
      }
    }
    return false;
  }
};
