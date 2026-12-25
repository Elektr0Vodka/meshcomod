#include <gtest/gtest.h>
#include "../../examples/companion_radio/CompanionPendingReplies.h"

using Pending = CompanionPendingReplies<3>;
static const CompanionClientRef RTFM{0, 1}, WEB{100, 2}, PHONE{-2, 3};
static const uint32_t NODE = 0xAABBCCDD, OTHER = 0x11223344;

struct PendingTest : ::testing::Test {
  Pending p; PendingKind kind = PendingKind::None; CompanionClientRef who[3];
  int take(uint32_t node, uint32_t tag, bool payload = true) { return p.takeResponse(node, tag, payload, kind, who, 3); }
};

TEST_F(PendingTest, ReplyGoesToTheClientThatAsked) {
  p.set(WEB, PendingKind::Binary, NODE, 7);
  p.set(RTFM, PendingKind::Binary, OTHER, 8);
  ASSERT_EQ(1, take(NODE, 7));
  EXPECT_TRUE(sameClient(WEB, who[0]));
  EXPECT_EQ(PendingKind::Binary, kind);
  EXPECT_EQ(0, take(NODE, 7));
  EXPECT_EQ(1, take(OTHER, 8));
}
TEST_F(PendingTest, NewRequestOnlyReplacesTheSameClientsRequest) {
  p.set(WEB, PendingKind::Telemetry, NODE, 1);
  p.set(RTFM, PendingKind::Telemetry, NODE, 2);
  p.set(RTFM, PendingKind::Telemetry, NODE, 3);
  EXPECT_EQ(0, take(NODE, 2));
  EXPECT_EQ(1, take(NODE, 1));
  EXPECT_EQ(1, take(NODE, 3));
}
TEST_F(PendingTest, StatusReplyIsNotTakenForALogin) {
  p.set(WEB, PendingKind::Login, NODE, 0);
  p.set(RTFM, PendingKind::Status, NODE, 5);
  ASSERT_EQ(1, take(NODE, 5));
  EXPECT_EQ(PendingKind::Status, kind);
  EXPECT_TRUE(sameClient(RTFM, who[0]));
  ASSERT_EQ(1, take(NODE, 99, false));
  EXPECT_EQ(PendingKind::Login, kind);
}
TEST_F(PendingTest, LoginReplyReachesEveryClientLoggingInToThatNode) {
  p.set(WEB, PendingKind::Login, NODE, 0);
  p.set(RTFM, PendingKind::Login, NODE, 0);
  p.set(PHONE, PendingKind::Login, OTHER, 0);
  EXPECT_EQ(2, take(NODE, 1234));
  EXPECT_EQ(0, take(NODE, 1234));
  EXPECT_EQ(1, take(OTHER, 1234));
}
TEST_F(PendingTest, StatusWithoutTagStillMatchesByNode) {
  p.set(WEB, PendingKind::Status, NODE, 5);
  EXPECT_EQ(0, take(NODE, 77, false));
  EXPECT_EQ(1, take(NODE, 77));
}
TEST_F(PendingTest, SameTagFromAnotherNodeDoesNotMatch) {
  p.set(WEB, PendingKind::Binary, NODE, 7);
  EXPECT_EQ(0, take(OTHER, 7));
}
TEST_F(PendingTest, NewConnectionOnTheSameTargetReplacesTheOldRequest) {
  p.set({0, 1}, PendingKind::Binary, NODE, 1);
  p.set({0, 9}, PendingKind::Binary, NODE, 2);
  EXPECT_EQ(0, take(NODE, 1));
  ASSERT_EQ(1, take(NODE, 2));
  EXPECT_EQ(9u, who[0].conn);
}
TEST_F(PendingTest, FullTableDropsTheOldestRequest) {
  p.set({0, 1}, PendingKind::Binary, NODE, 1);
  p.set({1, 1}, PendingKind::Binary, NODE, 2);
  p.set({2, 1}, PendingKind::Binary, NODE, 3);
  p.set({3, 1}, PendingKind::Binary, NODE, 4);
  EXPECT_EQ(0, take(NODE, 1));
  EXPECT_EQ(1, take(NODE, 4));
}
TEST_F(PendingTest, TakeByTagNeedsKindAndTag) {
  CompanionClientRef r{};
  p.set(WEB, PendingKind::Trace, 0, 42);
  EXPECT_FALSE(p.takeByTag(PendingKind::PathDiscovery, 42, r));
  EXPECT_FALSE(p.takeByTag(PendingKind::Trace, 41, r));
  EXPECT_TRUE(p.takeByTag(PendingKind::Trace, 42, r));
  EXPECT_TRUE(sameClient(WEB, r));
  EXPECT_FALSE(p.takeByTag(PendingKind::Trace, 42, r));
}
TEST_F(PendingTest, ClientsThatDoNotFitKeepWaiting) {
  p.set(WEB, PendingKind::Login, NODE, 0);
  p.set(RTFM, PendingKind::Login, NODE, 0);
  p.set(PHONE, PendingKind::Login, NODE, 0);
  ASSERT_EQ(2, p.takeResponse(NODE, 1, true, kind, who, 2));
  EXPECT_TRUE(sameClient(WEB, who[0]));
  EXPECT_TRUE(sameClient(RTFM, who[1]));
  ASSERT_EQ(1, take(NODE, 1));
  EXPECT_TRUE(sameClient(PHONE, who[0]));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
