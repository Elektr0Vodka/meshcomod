#include "helpers/NtpClockSync.h"

#include <gtest/gtest.h>

static const uint32_t kRestored = 1772323200UL;   // RTC_TIME_MIN in ESP32Board.h
static const uint32_t kReal = 1798243200UL;

// The bug: a restored time above the floor was taken for an NTP sync.
TEST(NtpClockSync, RestoredTimeIsNotASync) {
  NtpClockSync s;
  EXPECT_FALSE(s.takeSync(kRestored));
  EXPECT_FALSE(s.synced());

  s.onSntpSync();
  EXPECT_TRUE(s.takeSync(kReal));
  EXPECT_TRUE(s.synced());
}

TEST(NtpClockSync, EachSyncIsTakenOnce) {
  NtpClockSync s;
  s.onSntpSync();
  EXPECT_TRUE(s.takeSync(kReal));
  EXPECT_FALSE(s.takeSync(kReal + 1));

  s.onSntpSync();
  EXPECT_TRUE(s.takeSync(kReal + 3600));
  EXPECT_FALSE(s.takeSync(kReal + 3601));
}

TEST(NtpClockSync, SyncsThatPileUpCountAsOne) {
  NtpClockSync s;
  s.onSntpSync();
  s.onSntpSync();
  EXPECT_TRUE(s.takeSync(kReal));
  EXPECT_FALSE(s.takeSync(kReal));
}

TEST(NtpClockSync, ImplausibleTimeIsDroppedUntilTheNextSync) {
  NtpClockSync s;
  s.onSntpSync();
  EXPECT_FALSE(s.takeSync(0));
  EXPECT_FALSE(s.synced());
  EXPECT_FALSE(s.takeSync(kReal));   // needs a new sync, not just a later look

  s.onSntpSync();
  EXPECT_TRUE(s.takeSync(kReal));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
