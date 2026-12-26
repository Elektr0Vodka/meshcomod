#pragma once

#include <stdint.h>
#include <helpers/CompanionClientRef.h>

// A contact list that is being sent to one client.
template <class Iter>
struct CompanionContactList {
  bool active;             // set to false when the list is finished
  uint8_t failed_passes;   // passes in a row in which the client took no contact
  CompanionClientRef who;
  Iter iter;
  uint32_t since;          // only contacts changed after this
  uint32_t most_recent;    // newest change seen so far, for the end frame
};

// The contact lists in progress, at most one per target.
template <class Iter, int N>
class CompanionContactLists {
  CompanionContactList<Iter> _lists[N];
  int _turn;   // where next() starts to look

public:
  CompanionContactLists() : _lists(), _turn(0) { }

  // false if this connection already has a list, or the table is full. A list left by an
  // older connection on the same target is replaced.
  bool start(const CompanionClientRef& who, const Iter& iter, uint32_t since) {
    CompanionContactList<Iter>* place = nullptr;
    for (int i = 0; i < N; i++) {
      CompanionContactList<Iter>& l = _lists[i];
      if (l.active && l.who.target == who.target) {
        if (sameClient(l.who, who)) return false;
        place = &l;
        break;
      }
      if (!l.active && !place) place = &l;
    }
    if (!place) return false;

    place->active = true;
    place->failed_passes = 0;
    place->who = who;
    place->iter = iter;
    place->since = since;
    place->most_recent = 0;
    return true;
  }

  void cancel(int target) {
    for (int i = 0; i < N; i++) {
      if (_lists[i].who.target == target) _lists[i].active = false;
    }
  }

  // Next list to serve, in turns. Ends lists where alive(who) is false, skips lists where
  // ready(who) is false. nullptr if there is nothing to do.
  template <class Alive, class Ready>
  CompanionContactList<Iter>* next(Alive alive, Ready ready) {
    for (int n = 0; n < N; n++) {
      int i = (_turn + n) % N;
      CompanionContactList<Iter>& l = _lists[i];
      if (!l.active) continue;
      if (!alive(l.who)) {
        l.active = false;
        continue;
      }
      if (!ready(l.who)) continue;
      _turn = (i + 1) % N;
      return &l;
    }
    return nullptr;
  }
};
