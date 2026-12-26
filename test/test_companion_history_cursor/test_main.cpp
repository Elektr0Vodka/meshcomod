#include <gtest/gtest.h>
#include <string.h>
#include <algorithm>
#include <set>
#include <string>
#include "../../examples/companion_radio/CompanionHistoryCursor.h"
#include "../../src/helpers/CompanionTargets.h"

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
  Cursor c[] = {{"phone", 34}, {"web", 40}, {"old", 34}};
  companionHistoryAdvance(c, 3, 35, [](const char* id) { return strcmp(id, "old") != 0; });
  EXPECT_EQ(35u, c[0].last_delivered_seq);
  EXPECT_EQ(40u, c[1].last_delivered_seq);   // never backwards
  EXPECT_EQ(34u, c[2].last_delivered_seq);   // away: gets the message at its next sync
}
static bool everyone(const char*) { return true; }
TEST(CompanionHistoryCursor, BroadcastDoesNotSkipABacklog) {
  Cursor c[] = {{"phone", 10}};   // 11 to 15 came while it was away
  companionHistoryAdvance(c, 1, 16, everyone);
  EXPECT_EQ(10u, c[0].last_delivered_seq);
  c[0].last_delivered_seq = 16;   // it synced
  companionHistoryAdvance(c, 1, 17, everyone);
  EXPECT_EQ(17u, c[0].last_delivered_seq);
}
TEST(CompanionHistoryCursor, FirstMessageAfterBootCountsAsDelivered) {
  Cursor c[2] = {};
  int n = 0;
  companionHistoryCursor(c, n, 2, "phone", COMPANION_FIRST_HISTORY_SEQ, 0, everyone);   // sync with an empty history
  companionHistoryAdvance(c, n, COMPANION_FIRST_HISTORY_SEQ, everyone);                 // the message comes live
  int slot = companionHistoryCursor(c, n, 2, "phone", COMPANION_FIRST_HISTORY_SEQ + 1, 1, everyone);
  EXPECT_EQ(1, n);
  EXPECT_EQ(COMPANION_FIRST_HISTORY_SEQ, c[slot].last_delivered_seq);
}
TEST(CompanionHistoryCursor, NewClientTakesThePlaceOfAnEvictedOne) {
  Cursor c[4];
  memcpy(c, CURSORS, sizeof(c));
  int n = 4;
  const std::string longer(40, 'x');   // longer than an id can be
  int slot = companionHistoryCursor(c, n, 4, longer.c_str(), 51, 5, [](const char* id) { return strcmp(id, "old") != 0; });
  EXPECT_EQ(2, slot);
  EXPECT_EQ(4, n);
  EXPECT_EQ(longer.substr(0, 31), c[2].client_id);
  EXPECT_EQ(45u, c[2].last_delivered_seq);
}
TEST(CompanionHistoryCursor, EntryThatWasNotStoredMovesNothing) {
  Cursor c[] = {{"phone", 0}, {"web", 0xFFFFFFFF}};
  companionHistoryAdvance(c, 2, 0, everyone);
  EXPECT_EQ(0u, c[0].last_delivered_seq);
  EXPECT_EQ(0xFFFFFFFFu, c[1].last_delivered_seq);
}
// --- browsers ---

using Targets = CompanionTargets<3, 2, 2>;
static const int TCP0 = 0, WEB0 = REPLY_TARGET_WS_0 + 2, WEB1 = REPLY_TARGET_WS_0 + 3;

// The history of a radio, with the sync rules of MyMesh. Entries are only their numbers.
struct Radio {
  Cursor cursors[16];
  int n = 0;
  uint32_t next_seq = COMPANION_FIRST_HISTORY_SEQ, count = 0;
  CompanionQueuedSyncs<4> queued;

  static std::string id(int target, const char* own) {
    char buf[32];
    Targets::clientId(target, own, buf, sizeof(buf));
    return buf;
  }
  // A new message, which reaches every client that is not a browser.
  void message() {
    count++;
    companionHistoryAdvance(cursors, n, next_seq++, [](const char* id) { return !Targets::isBrowserId(id); });
  }
  uint32_t& cursor(const std::string& id) {
    return cursors[companionHistoryCursor(cursors, n, 16, id.c_str(), next_seq, count, everyone)].last_delivered_seq;
  }
  // One sync command. Returns the number of the message that is sent, 0 if there is none.
  uint32_t sync(const CompanionClientRef& who, const char* own) {
    uint32_t& last = cursor(id(who.target, own));
    const bool browser = Targets::isBrowser(who.target);
    if (browser) last = std::max(last, queued.take(who));
    if (last + 1 >= next_seq) return 0;
    if (!browser) return ++last;
    queued.put(who, last + 1);
    return last + 1;
  }
};

TEST(CompanionBrowserHistory, ABroadcastDoesNotMoveABrowser) {
  Radio r;
  for (int i = 0; i < 10; i++) r.message();
  const CompanionClientRef web = {WEB0, 7}, app = {TCP0, 3};
  while (r.sync(web, "web-1")) { }
  while (r.sync(app, "app")) { }
  r.message();
  EXPECT_EQ(10u, r.cursor(Radio::id(WEB0, "web-1")));
  EXPECT_EQ(11u, r.cursor(Radio::id(TCP0, "app")));
  EXPECT_EQ(11u, r.sync(web, "web-1"));
  EXPECT_EQ(0u, r.sync(app, "app"));
}
TEST(CompanionBrowserHistory, TheSameIdOfAnotherClientIsAnotherPosition) {
  Radio r;
  const CompanionClientRef web = {WEB0, 7}, app = {TCP0, 3};
  EXPECT_EQ(0u, r.sync(web, "same"));
  EXPECT_EQ(0u, r.sync(app, "same"));
  r.message();   // the app has it live
  EXPECT_EQ(1u, r.sync(web, "same"));
  r.message();
  EXPECT_EQ(2u, r.sync(web, "same"));
  EXPECT_EQ(0u, r.sync(app, "same"));
  EXPECT_EQ(2, r.n);
}
TEST(CompanionBrowserHistory, AQueuedReplyIsSentAgainOnANewConnection) {
  Radio r;
  r.message();
  r.message();
  EXPECT_EQ(1u, r.sync({WEB0, 7}, "web-1"));   // still in the queue when the connection is lost
  EXPECT_EQ(1u, r.sync({WEB0, 8}, "web-1"));
  EXPECT_EQ(2u, r.sync({WEB0, 8}, "web-1"));   // asking for the next one shows that it has the first
  EXPECT_EQ(2u, r.sync({WEB1, 9}, "web-1"));   // the same page on the other place
  EXPECT_EQ(0u, r.sync({WEB1, 9}, "web-1"));
  EXPECT_EQ(0u, r.sync({WEB1, 9}, "web-1"));
}
TEST(CompanionQueuedSyncs, BelongsToOneConnection) {
  CompanionQueuedSyncs<2> q;
  q.put({WEB0, 7}, 11);
  q.put({WEB1, 8}, 22);
  EXPECT_EQ(0u, q.take({WEB0, 9}));   // and forgets the one of 7
  EXPECT_EQ(0u, q.take({WEB0, 7}));
  EXPECT_EQ(22u, q.take({WEB1, 8}));
  EXPECT_EQ(0u, q.take({WEB1, 8}));
  q.put({WEB0, 7}, 11);
  q.put({WEB0, 9}, 12);               // replaces it
  EXPECT_EQ(12u, q.take({WEB0, 9}));
}
TEST(CompanionQueuedSyncs, NothingIsKeptWithoutAConnectionOrAPlace) {
  CompanionQueuedSyncs<1> q;
  q.put({WEB0, 0}, 11);
  EXPECT_EQ(0u, q.take({WEB0, 0}));
  q.put({WEB0, 7}, 11);
  q.put({WEB1, 8}, 22);               // table full: not kept, so the message is sent again
  EXPECT_EQ(0u, q.take({WEB1, 8}));
  EXPECT_EQ(11u, q.take({WEB0, 7}));
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
