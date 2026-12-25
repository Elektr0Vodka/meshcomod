#include <gtest/gtest.h>
#include <string>
#include "../../src/helpers/CompanionClientIds.h"
#include "../../src/helpers/CompanionClientRef.h"
#include "../../src/helpers/MultiSerialInterface.h"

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

// Transport with one client, as USB and Ethernet have. conn 0 = no client.
struct FakeTransport : BaseSerialInterface {
  bool enabled = false, busy = false;
  uint32_t conn = 0;
  int frames = 0;
  void enable() override { enabled = true; }
  void disable() override { enabled = false; }
  bool isEnabled() const override { return enabled; }
  bool isConnected() const override { return conn != 0; }
  bool isWriteBusy() const override { return busy; }
  size_t writeFrame(const uint8_t[], size_t len) override { return len; }
  size_t checkRecvFrame(uint8_t dest[]) override {
    if (frames == 0) return 0;
    frames--;
    dest[0] = 1;
    return 1;
  }
  uint32_t getConnectionId(int) const override { return conn; }
};

struct MultiSerialTest : ::testing::Test {
  FakeTransport usb, eth;   // targets 0 and 1
  MultiSerialInterface multi;
  void SetUp() override {
    multi.addInterface(InterfaceType::USB, &usb);
    multi.addInterface(InterfaceType::Ethernet, &eth);
    multi.enable();
  }
  void receiveFrom(FakeTransport& t) {
    uint8_t buf[MAX_FRAME_SIZE];
    t.frames = 1;
    ASSERT_EQ(1u, multi.checkRecvFrame(buf));
  }
  std::string currentId() {
    char id[32];
    multi.getCurrentClientId(id, sizeof(id));
    return id;
  }
};

TEST_F(MultiSerialTest, NewClientDoesNotInheritTheClientId) {
  eth.conn = 1;
  receiveFrom(eth);
  EXPECT_EQ("eth", currentId());
  multi.setCurrentClientId("phone");
  receiveFrom(eth);
  EXPECT_EQ("phone", currentId());
  eth.conn = 2;
  EXPECT_EQ("eth", currentId());
  receiveFrom(eth);
  EXPECT_EQ("eth", currentId());
}
TEST_F(MultiSerialTest, ConnectionIdIsZeroWithoutAUsableConnection) {
  EXPECT_EQ(0u, multi.getConnectionId(1));
  eth.conn = 7;
  EXPECT_EQ(7u, multi.getConnectionId(1));
  eth.disable();
  EXPECT_EQ(0u, multi.getConnectionId(1));
  eth.enable();
  multi.disable();
  EXPECT_EQ(0u, multi.getConnectionId(1));
  multi.enable();
  multi.removeInterface(&eth);
  EXPECT_EQ(0u, multi.getConnectionId(1));
  EXPECT_EQ(0u, multi.getConnectionId(-1));
  EXPECT_EQ(0u, multi.getConnectionId(MAX_INTERFACES));
}
TEST_F(MultiSerialTest, BusyIsPerTarget) {
  usb.busy = true;
  EXPECT_TRUE(multi.isWriteBusyFor(0));
  EXPECT_FALSE(multi.isWriteBusyFor(1));
  EXPECT_FALSE(multi.isWriteBusyFor(-1));
  usb.disable();
  EXPECT_FALSE(multi.isWriteBusyFor(0));
}
TEST_F(MultiSerialTest, FindsConnectedClientsByOwnOrDefaultId) {
  EXPECT_FALSE(multi.isClientIdConnected("eth"));
  eth.conn = 1;
  EXPECT_TRUE(multi.isClientIdConnected("eth"));
  receiveFrom(eth);
  multi.setCurrentClientId("phone");
  EXPECT_TRUE(multi.isClientIdConnected("phone"));
  EXPECT_FALSE(multi.isClientIdConnected("eth"));
  EXPECT_FALSE(multi.isClientIdConnected("usb"));
  EXPECT_FALSE(multi.isClientIdConnected(""));
  EXPECT_FALSE(multi.isClientIdConnected(nullptr));
  eth.conn = 0;
  EXPECT_FALSE(multi.isClientIdConnected("phone"));
}
TEST_F(MultiSerialTest, InterfaceInAReusedSlotDoesNotInheritTheClientId) {
  eth.conn = 1;
  receiveFrom(eth);
  multi.setCurrentClientId("phone");
  multi.removeInterface(&eth);
  FakeTransport other;
  other.conn = 1;
  other.enable();
  multi.addInterface(InterfaceType::WiFi, &other);
  EXPECT_FALSE(multi.isClientIdConnected("phone"));
  EXPECT_TRUE(multi.isClientIdConnected("wifi"));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
