#include <gtest/gtest.h>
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
  a->writeSucceeded();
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

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
