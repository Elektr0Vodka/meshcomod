#pragma once

#include <stdint.h>
#include <helpers/CompanionClientRef.h>

// Write attempts per pass, so that a buffer that is full for a moment does not cost a pass.
static const int COMPANION_LIST_WRITE_ATTEMPTS = 10;
// After this many failed passes in a row, go on without what the client does not take. Without a limit, a single
// transport that cannot see its client leave would hold up the mesh for as long as nobody connects.
static const uint8_t COMPANION_LIST_MAX_FAILED_PASSES = 3;

// A contact list that is being sent to one client.
template <class Iter>
struct CompanionContactList {
  bool active;             // set to false when the list is finished
  uint8_t failed_passes;   // passes in a row in which the client took nothing, stops at the limit
  bool own_contact_done;   // the Meshcomod contact had its turn, only the end frame is left
  CompanionClientRef who;
  Iter iter;
  uint32_t since;          // only contacts changed after this
  uint32_t most_recent;    // newest change seen so far, for the end frame

  // At the limit only one, until a write succeeds again.
  int writeAttempts() const {
    return failed_passes < COMPANION_LIST_MAX_FAILED_PASSES ? COMPANION_LIST_WRITE_ATTEMPTS : 1;
  }

  void resetFailures() { failed_passes = 0; }

  // Call when all attempts of a pass failed. True: send the same frame again in the next pass, false: skip it.
  bool retryAfterFailure() {
    if (failed_passes < COMPANION_LIST_MAX_FAILED_PASSES) failed_passes++;
    return failed_passes < COMPANION_LIST_MAX_FAILED_PASSES;
  }
};

// Sends the next frame of a list: a contact, or at the end our own contact and the end frame.
//   next(Iter&, uint32_t& lastmod)   steps to the next contact, false if there is none
//   send_contact()                   sends that contact, true if the client took it
//   send_own_contact()
//   send_end(uint32_t most_recent)   true if the client took it
// The send functions try writeAttempts() times.
template <class Iter, class Next, class SendContact, class SendOwnContact, class SendEnd>
void sendNextOfContactList(CompanionContactList<Iter>& list, Next next, SendContact send_contact,
                           SendOwnContact send_own_contact, SendEnd send_end) {
  const Iter before = list.iter;
  uint32_t lastmod;
  if (next(list.iter, lastmod)) {
    if (lastmod <= list.since) return;   // the 'since' filter
    if (send_contact()) {
      list.resetFailures();
    } else if (list.retryAfterFailure()) {
      list.iter = before;   // same contact again in the next pass
      return;
    }
    if (lastmod > list.most_recent) list.most_recent = lastmod;
    return;
  }

  if (!list.own_contact_done) {   // not again when only the end frame is repeated
    list.resetFailures();         // the end gets its own passes, whatever happened to the contacts
    send_own_contact();
    list.own_contact_done = true;
  }
  if (!send_end(list.most_recent) && list.retryAfterFailure()) return;
  list.active = false;
}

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
    place->own_contact_done = false;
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
