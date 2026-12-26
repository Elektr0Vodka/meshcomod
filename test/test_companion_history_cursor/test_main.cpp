#include <gtest/gtest.h>
#include "../../examples/companion_radio/CompanionHistoryCursor.h"

// Number of stored entries a new client gets after `added` messages, with the rule seq > cursor.
static uint32_t delivered(uint32_t added, uint32_t ring) {
  uint32_t next = COMPANION_FIRST_HISTORY_SEQ + added;
  uint32_t count = added < ring ? added : ring;
  uint32_t cursor = companionHistoryStart(next, count), n = 0;
  for (uint32_t seq = next - count; seq < next; seq++) if (seq > cursor) n++;
  return n;
}
TEST(CompanionHistoryCursor, FirstMessageAfterBootIsDelivered) { EXPECT_EQ(1u, delivered(1, 128)); }
TEST(CompanionHistoryCursor, EveryStoredMessageIsDelivered) {
  EXPECT_EQ(0u, delivered(0, 128));
  EXPECT_EQ(127u, delivered(127, 128));
  EXPECT_EQ(128u, delivered(128, 128));
  EXPECT_EQ(128u, delivered(129, 128));
  EXPECT_EQ(128u, delivered(5000, 128));
}
TEST(CompanionHistoryCursor, CursorDoesNotSkipLaterMessages) {
  EXPECT_LT(companionHistoryStart(COMPANION_FIRST_HISTORY_SEQ, 0), COMPANION_FIRST_HISTORY_SEQ);
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
