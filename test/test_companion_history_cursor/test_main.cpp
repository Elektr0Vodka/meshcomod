#include <gtest/gtest.h>
#include <string.h>
#include <set>
#include <string>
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
struct Cursor { char client_id[32]; uint32_t last_delivered_seq; };
static const Cursor CURSORS[] = {{"phone", 10}, {"web", 40}, {"old", 30}, {"older", 20}};

static int evicted(std::set<std::string> connected) {
  return companionHistoryEvict(CURSORS, 4, [&](const char* id) { return connected.count(id) > 0; });
}
TEST(CompanionHistoryCursor, EvictsTheAbsentClientFurthestBehind) {
  EXPECT_EQ(3, evicted({"phone", "web"}));
  EXPECT_EQ(1, evicted({"phone", "old", "older"}));
}
TEST(CompanionHistoryCursor, EvictsTheOneFurthestBehindIfAllAreAlike) {
  EXPECT_EQ(0, evicted({}));
  EXPECT_EQ(0, evicted({"phone", "web", "old", "older"}));
}
TEST(CompanionHistoryCursor, BroadcastMovesOnlyCursorsOfClientsThatGotIt) {
  Cursor c[] = {{"phone", 10}, {"web", 40}, {"old", 30}};
  companionHistoryAdvance(c, 3, 35, [](const char* id) { return strcmp(id, "old") != 0; });
  EXPECT_EQ(35u, c[0].last_delivered_seq);
  EXPECT_EQ(40u, c[1].last_delivered_seq);   // never backwards
  EXPECT_EQ(30u, c[2].last_delivered_seq);   // away: gets the message at its next sync
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
