#include <gtest/gtest.h>
#include <string>
#include "../../examples/companion_radio/CompanionProtoTable.h"

static auto all = [](const char*) { return true; };
static auto none = [](const char*) { return false; };

TEST(CompanionProtoTable, KeepsVersionPerClient) {
  CompanionProtoTable<2> t;
  t.findOrAdd("tcp0", all)->target_ver = 1;
  EXPECT_EQ(0xFF, t.findOrAdd("web-1", all)->target_ver);
  EXPECT_EQ(1, t.findOrAdd("tcp0", all)->target_ver);
  EXPECT_EQ(nullptr, t.find("ble"));
}
TEST(CompanionProtoTable, FullTableReusesADisconnectedClient) {
  CompanionProtoTable<2> t;
  t.findOrAdd("a", all)->target_ver = 1;
  auto* b = t.findOrAdd("b", all);
  b->target_ver = 2; b->prefer_live_advance = true;
  auto* c = t.findOrAdd("c", [](const char* id) { return std::string(id) != "b"; });
  ASSERT_TRUE(c);
  EXPECT_EQ(0xFF, c->target_ver);
  EXPECT_FALSE(c->prefer_live_advance);
  EXPECT_EQ(nullptr, t.find("b"));
  EXPECT_EQ(1, t.find("a")->target_ver);
}
TEST(CompanionProtoTable, NeverDropsAConnectedClient) {
  CompanionProtoTable<1> t;
  t.findOrAdd("a", all);
  EXPECT_EQ(nullptr, t.findOrAdd("b", all));
  EXPECT_NE(nullptr, t.find("a"));
}
TEST(CompanionProtoTable, NullAndEmptyIdAreTheSame) {
  CompanionProtoTable<2> t;
  EXPECT_EQ(t.findOrAdd(nullptr, none), t.findOrAdd("", none));
}
TEST(CompanionProtoTable, LongIdIsFoundAgainAfterBeingCut) {
  CompanionProtoTable<2> t;
  const std::string id(40, 'x');
  auto* e = t.findOrAdd(id.c_str(), all);
  EXPECT_EQ(31u, std::string(e->client_id).size());
  EXPECT_EQ(e, t.findOrAdd(id.c_str(), all));
  EXPECT_EQ(e, t.find(id.substr(0, 31).c_str()));
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
