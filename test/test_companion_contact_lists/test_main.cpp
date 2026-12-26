#include <gtest/gtest.h>
#include <string>
#include <vector>
#include "../../examples/companion_radio/CompanionContactLists.h"

using Lists = CompanionContactLists<int, 2>;
static const CompanionClientRef PHONE{-2, 1}, WEB{100, 5}, RTFM{0, 9};
static auto yes = [](const CompanionClientRef&) { return true; };

TEST(CompanionContactLists, TwoClientsTakeTurns) {
  Lists l;
  ASSERT_TRUE(l.start(PHONE, 0, 0));
  ASSERT_TRUE(l.start(WEB, 0, 50));
  auto* a = l.next(yes, yes); auto* b = l.next(yes, yes); auto* c = l.next(yes, yes);
  ASSERT_TRUE(a && b && c);
  EXPECT_NE(a, b);
  EXPECT_EQ(a, c);
  EXPECT_EQ(50u, (a->who.target == WEB.target ? a : b)->since);
}
TEST(CompanionContactLists, SecondRequestFromTheSameConnectionIsRefused) {
  Lists l;
  EXPECT_TRUE(l.start(WEB, 0, 0));
  EXPECT_FALSE(l.start(WEB, 0, 0));
}
TEST(CompanionContactLists, NewConnectionReplacesTheOldListOnThatTarget) {
  Lists l;
  l.start({0, 1}, 77, 0);
  EXPECT_TRUE(l.start({0, 2}, 0, 0));
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_EQ(2u, a->who.conn);
  EXPECT_EQ(0, a->iter);
  EXPECT_EQ(a, l.next(yes, yes));
}
TEST(CompanionContactLists, CancelOnlyStopsThatClient) {
  Lists l;
  l.start(PHONE, 0, 0); l.start(WEB, 0, 0);
  l.cancel(PHONE.target);
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_EQ(WEB.target, a->who.target);
}
TEST(CompanionContactLists, ListOfAClientThatLeftEnds) {
  Lists l;
  l.start(PHONE, 0, 0);
  EXPECT_EQ(nullptr, l.next([](const CompanionClientRef&) { return false; }, yes));
  EXPECT_EQ(nullptr, l.next(yes, yes));
}
TEST(CompanionContactLists, BusyClientDoesNotHoldUpTheOther) {
  Lists l;
  l.start(PHONE, 0, 0); l.start(WEB, 0, 0);
  auto ready = [](const CompanionClientRef& w) { return w.target != PHONE.target; };
  for (int i = 0; i < 3; i++) {
    auto* a = l.next(yes, ready);
    ASSERT_TRUE(a);
    EXPECT_EQ(WEB.target, a->who.target);
  }
  l.cancel(WEB.target);
  EXPECT_EQ(nullptr, l.next(yes, ready));
  EXPECT_NE(nullptr, l.next(yes, yes));
}
TEST(CompanionContactLists, FullTableRefusesAndFinishedListFreesItsPlace) {
  Lists l;
  l.start(PHONE, 0, 0); l.start(WEB, 0, 0);
  EXPECT_FALSE(l.start(RTFM, 0, 0));
  l.next(yes, yes)->active = false;
  EXPECT_TRUE(l.start(RTFM, 0, 0));
}
TEST(CompanionContactLists, ContactIsRetriedForThreePassesAndThenSkipped) {
  Lists l;
  l.start(PHONE, 0, 0);
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_TRUE(a->retryAfterFailure());
  EXPECT_TRUE(a->retryAfterFailure());
  EXPECT_FALSE(a->retryAfterFailure());
}
TEST(CompanionContactLists, FailuresStayAtTheLimitAndThenGetOneAttempt) {
  Lists l;
  l.start(PHONE, 0, 0);
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_EQ(COMPANION_LIST_WRITE_ATTEMPTS, a->writeAttempts());
  a->retryAfterFailure(); a->retryAfterFailure();
  EXPECT_EQ(COMPANION_LIST_WRITE_ATTEMPTS, a->writeAttempts());
  for (int i = 0; i < 300; i++) {   // more than fits in the counter
    EXPECT_FALSE(a->retryAfterFailure());
    EXPECT_EQ(1, a->writeAttempts());
  }
}
TEST(CompanionContactLists, SuccessResetsTheFailures) {
  Lists l;
  l.start(PHONE, 0, 0);
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  for (int i = 0; i < 5; i++) a->retryAfterFailure();
  a->resetFailures();
  EXPECT_EQ(COMPANION_LIST_WRITE_ATTEMPTS, a->writeAttempts());
  EXPECT_TRUE(a->retryAfterFailure());
  EXPECT_TRUE(a->retryAfterFailure());
  EXPECT_FALSE(a->retryAfterFailure());
}
TEST(CompanionContactLists, NewListStartsWithoutFailuresAndOwnContact) {
  Lists l;
  l.start({0, 1}, 0, 0);
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  for (int i = 0; i < 5; i++) a->retryAfterFailure();
  a->own_contact_done = true;
  ASSERT_TRUE(l.start({0, 2}, 0, 0));
  a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_FALSE(a->own_contact_done);
  EXPECT_EQ(COMPANION_LIST_WRITE_ATTEMPTS, a->writeAttempts());
}

// Client that takes only the frames while `room` is above 0. Contact n has lastmod times[n].
struct FakeClient {
  std::vector<uint32_t> times;
  int room = 1000;
  std::string got;
  std::vector<int> attempts;   // allowed for each frame
  uint32_t end_time = 0;

  bool take(CompanionContactList<int>& l, const std::string& what) {
    attempts.push_back(l.writeAttempts());
    if (room <= 0) return false;
    room--;
    got += what;
    return true;
  }
  void pass(CompanionContactList<int>& l) {
    int at = 0;
    sendNextOfContactList(l,
        [&](int& iter, uint32_t& lastmod) {
          if (iter >= (int)times.size()) return false;
          at = iter++;
          lastmod = times[at];
          return true;
        },
        [&] { return take(l, std::to_string(at)); },
        [&] { take(l, "M"); },
        [&](uint32_t most_recent) { end_time = most_recent; return take(l, "E"); });
  }
  void run(CompanionContactList<int>& l, int passes) { while (passes-- > 0 && l.active) pass(l); }
};
static CompanionContactList<int>& started(Lists& l, uint32_t since = 0) {
  l.start(PHONE, 0, since);
  return *l.next(yes, yes);
}

TEST(CompanionContactListFlow, ContactsThenOwnContactThenEnd) {
  Lists l; auto& a = started(l);
  FakeClient c; c.times = {5, 9, 7};
  c.run(a, 100);
  EXPECT_EQ("012ME", c.got);
  EXPECT_EQ(9u, c.end_time);
  EXPECT_FALSE(a.active);
}
TEST(CompanionContactListFlow, OnlyContactsChangedSince) {
  Lists l; auto& a = started(l, 6);
  FakeClient c; c.times = {5, 9, 6, 7};
  c.run(a, 100);
  EXPECT_EQ("13ME", c.got);
  EXPECT_EQ(9u, c.end_time);
}
TEST(CompanionContactListFlow, ContactIsSentAgainAfterAFailedPass) {
  Lists l; auto& a = started(l);
  FakeClient c; c.times = {1, 2};
  c.room = 0;
  c.run(a, 2);
  c.room = 1000;
  c.run(a, 100);
  EXPECT_EQ("01ME", c.got);
}
TEST(CompanionContactListFlow, EndIsRepeatedWithoutTheOwnContact) {
  Lists l; auto& a = started(l);
  FakeClient c;
  c.room = 1;
  c.run(a, 2);
  EXPECT_TRUE(a.active);
  c.room = 1000;
  c.run(a, 100);
  EXPECT_EQ("ME", c.got);
}
TEST(CompanionContactListFlow, EndHasItsOwnPassesAfterFailedContacts) {
  Lists l; auto& a = started(l);
  FakeClient c; c.times = {1, 2};
  c.room = 0;
  c.run(a, 4);   // contact 0 three times, contact 1 once
  c.attempts.clear();
  c.run(a, 2);
  EXPECT_EQ(std::vector<int>(3, COMPANION_LIST_WRITE_ATTEMPTS), c.attempts);   // own contact, end, end
  EXPECT_TRUE(a.active);
  c.room = 1000;
  c.run(a, 1);
  EXPECT_EQ("E", c.got);
  EXPECT_FALSE(a.active);
}
TEST(CompanionContactListFlow, ListEndsForAClientThatTakesNothing) {
  Lists l; auto& a = started(l);
  FakeClient c; c.times = {1, 2, 3};
  c.room = 0;
  c.run(a, 100);
  EXPECT_FALSE(a.active);
  EXPECT_EQ("", c.got);
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
