#pragma once

#include <stdint.h>
#include <string.h>

// What one client told about itself.
struct CompanionProtoState {
  char client_id[32];
  uint8_t target_ver;         // protocol version the app understands, 0xFF = not told
  bool prefer_live_advance;   // a live push also counts as delivered for history sync
};

// Protocol state per client id. Ids longer than client_id are cut; null is the same as "".
template <int N>
class CompanionProtoTable {
  CompanionProtoState _entries[N];   // the first _count are in use
  int _count;

  static const size_t ID_MAX = sizeof(CompanionProtoState::client_id) - 1;

  int indexOf(const char* id) const {
    for (int i = 0; i < _count; i++) {
      if (strncmp(_entries[i].client_id, id, ID_MAX) == 0) return i;
    }
    return -1;
  }

public:
  CompanionProtoTable() : _entries(), _count(0) { }

  const CompanionProtoState* find(const char* id) const {
    int i = indexOf(id ? id : "");
    return i < 0 ? nullptr : &_entries[i];
  }

  // Existing entry, else a free one, else the first entry whose client is not connected.
  // New entries start with target_ver 0xFF and prefer_live_advance false. nullptr if all are connected.
  // `connected(const char* id)` tells whether a client with this id is connected now.
  template <class IsConnected>
  CompanionProtoState* findOrAdd(const char* id, IsConnected connected) {
    if (!id) id = "";
    int i = indexOf(id);
    if (i >= 0) return &_entries[i];

    if (_count < N) {
      i = _count++;
    } else {
      for (i = 0; i < N && connected(_entries[i].client_id); i++) { }
      if (i == N) return nullptr;
    }
    CompanionProtoState& e = _entries[i];
    strncpy(e.client_id, id, ID_MAX);
    e.client_id[ID_MAX] = '\0';
    e.target_ver = 0xFF;
    e.prefer_live_advance = false;
    return &e;
  }
};
