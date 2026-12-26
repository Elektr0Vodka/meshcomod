#pragma once

#include <stddef.h>
#include <stdint.h>

// Client id per slot. An id belongs to the connection that set it, so the next
// client in the same slot does not inherit it.
template <int SLOTS, int ID_SIZE>
class CompanionClientIds {
public:
  // Call for every received frame, before set(). Clears the id if the connection changed.
  void touch(int slot, uint32_t conn) {
    if (!valid(slot) || _slots[slot].conn == conn) return;
    _slots[slot].conn = conn;
    _slots[slot].id[0] = '\0';
  }

  // Sets the id for the connection last seen by touch(). Null or "" clears it.
  void set(int slot, const char* id) {
    if (!valid(slot)) return;
    size_t n = 0;
    if (id) {
      while (n < ID_SIZE - 1 && id[n]) {
        _slots[slot].id[n] = id[n];
        n++;
      }
    }
    _slots[slot].id[n] = '\0';
  }

  // "" if unset, if the slot is invalid, or if the id was set by another connection.
  const char* get(int slot, uint32_t conn) const {
    if (!valid(slot) || _slots[slot].conn != conn) return "";
    return _slots[slot].id;
  }

private:
  struct Slot {
    uint32_t conn;
    char id[ID_SIZE];
  };
  Slot _slots[SLOTS] = {};

  static bool valid(int slot) { return slot >= 0 && slot < SLOTS; }
};
