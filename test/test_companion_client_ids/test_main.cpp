#include <gtest/gtest.h>
#include "../../src/helpers/CompanionClientIds.h"
#include "../../src/helpers/CompanionClientRef.h"

using Ids = CompanionClientIds<3, 8>;

TEST(CompanionClientIds, NewConnectionStartsWithoutId) {
  Ids ids;
  ids.touch(1, 10); ids.set(1, "phone");
  EXPECT_STREQ("phone", ids.get(1, 10));
  ids.touch(1, 11);
  EXPECT_STREQ("", ids.get(1, 11));
}
TEST(CompanionClientIds, SameConnectionKeepsId) {
  Ids ids;
  ids.touch(0, 5); ids.set(0, "a"); ids.touch(0, 5);
  EXPECT_STREQ("a", ids.get(0, 5));
}
TEST(CompanionClientIds, OldIdIsNotReportedBeforeFirstFrameOfNewConnection) {
  Ids ids;
  ids.touch(0, 5); ids.set(0, "a");
  EXPECT_STREQ("", ids.get(0, 6));
}
TEST(CompanionClientIds, SlotsAreSeparateAndBoundsAreChecked) {
  Ids ids;
  ids.touch(0, 1); ids.touch(1, 1);
  ids.set(0, "a"); ids.set(1, "b"); ids.set(3, "x"); ids.set(-1, "x");
  EXPECT_STREQ("a", ids.get(0, 1));
  EXPECT_STREQ("b", ids.get(1, 1));
  EXPECT_STREQ("", ids.get(3, 1));
  EXPECT_STREQ("", ids.get(-1, 1));
}
TEST(CompanionClientIds, LongIdIsCutAndNullClears) {
  Ids ids;
  ids.touch(0, 1); ids.set(0, "123456789");
  EXPECT_STREQ("1234567", ids.get(0, 1));
  ids.set(0, nullptr);
  EXPECT_STREQ("", ids.get(0, 1));
}
TEST(CompanionClientRef, NeedsSameTargetAndConnection) {
  EXPECT_TRUE(sameClient({2, 7}, {2, 7}));
  EXPECT_FALSE(sameClient({2, 7}, {2, 8}));
  EXPECT_FALSE(sameClient({2, 7}, {3, 7}));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
