#include <gtest/gtest.h>
#include <string>
#include "../../src/helpers/CompanionClientIds.h"
#include "../../src/helpers/CompanionClientRef.h"
#include "../../src/helpers/CompanionTargets.h"
#include "../../src/helpers/MultiSerialInterface.h"
#include "../../src/helpers/ethernet/SerialEthernetInterface.cpp"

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

// 3 TCP and 2 WebSocket places, without and with 2 places for browsers.
using Plain = CompanionTargets<3, 2, 0>;
using Web = CompanionTargets<3, 2, 2>;

template <class Targets>
static std::string defaultId(int target) {
  char id[32];
  Targets::defaultId(target, id, sizeof(id));
  return id;
}

TEST(CompanionTargets, BrowsersHaveTheirOwnDefaultIds) {
  EXPECT_EQ("web0", defaultId<Web>(REPLY_TARGET_WS_0 + 2));
  EXPECT_EQ("web1", defaultId<Web>(REPLY_TARGET_WS_0 + 3));
}
TEST(CompanionTargets, BrowserPlacesDoNotChangeTheOtherClients) {
  const struct { int target, slot; const char* id; } old[] = {
    {REPLY_TARGET_USB, 0, "usb"}, {REPLY_TARGET_BLE, 1, "ble"}, {0, 2, "tcp0"}, {1, 3, "tcp1"}, {2, 4, "tcp2"},
    {REPLY_TARGET_WS_0, 5, "ws0"}, {REPLY_TARGET_WS_0 + 1, 6, "ws1"},
  };
  for (const auto& c : old) {
    SCOPED_TRACE(c.id);
    EXPECT_EQ(c.id, defaultId<Plain>(c.target));
    EXPECT_EQ(c.id, defaultId<Web>(c.target));
    EXPECT_EQ(c.slot, Plain::slotOf(c.target));
    EXPECT_EQ(c.slot, Web::slotOf(c.target));
    EXPECT_FALSE(Web::isBrowser(c.target));
  }
}
template <class Targets>
static void expectSlotsAndTargetsMatch(int slots) {
  EXPECT_EQ(slots, int(Targets::SLOTS));
  for (int slot = 0; slot < slots; slot++) EXPECT_EQ(slot, Targets::slotOf(Targets::targetOf(slot)));
  for (int target : {-3, 3, 99, REPLY_TARGET_WS_0 + slots - 5}) EXPECT_EQ(-1, Targets::slotOf(target)) << target;
}
TEST(CompanionTargets, EverySlotHasOneTarget) {
  expectSlotsAndTargetsMatch<Plain>(7);
  expectSlotsAndTargetsMatch<Web>(9);
}
TEST(CompanionTargets, KnowsWhichTargetsAreBrowsers) {
  EXPECT_TRUE(Web::isBrowser(REPLY_TARGET_WS_0 + 2));
  EXPECT_TRUE(Web::isBrowser(REPLY_TARGET_WS_0 + 3));
  EXPECT_FALSE(Web::isBrowser(REPLY_TARGET_WS_0 + 4));
  EXPECT_FALSE(Plain::isBrowser(REPLY_TARGET_WS_0 + 2));
}

template <class Targets>
static std::string clientId(int target, const char* own) {
  char id[32];
  Targets::clientId(target, own, id, sizeof(id));
  return id;
}
TEST(CompanionTargets, ABrowserSharesItsIdWithNoOtherClient) {
  const int web0 = REPLY_TARGET_WS_0 + 2, ws0 = REPLY_TARGET_WS_0;
  const std::string browser = clientId<Web>(web0, "same");
  EXPECT_EQ("same", clientId<Web>(ws0, "same"));
  EXPECT_NE("same", browser);
  EXPECT_EQ(browser, clientId<Web>(web0 + 1, "same"));   // the same page on the other place
  EXPECT_NE("web0", clientId<Web>(web0, ""));
  EXPECT_NE(clientId<Web>(web0, ""), clientId<Web>(web0 + 1, ""));
  EXPECT_TRUE(Web::isBrowserId(browser.c_str()));
  EXPECT_TRUE(Web::isBrowserId(clientId<Web>(web0, "").c_str()));
  EXPECT_FALSE(Web::isBrowserId("same"));
  EXPECT_FALSE(Web::isBrowserId("web0"));
  EXPECT_FALSE(Web::isBrowserId(""));
  EXPECT_FALSE(Web::isBrowserId(nullptr));
  // Another client that sends such an id does not get it.
  EXPECT_EQ("tcp1", clientId<Web>(1, browser.c_str()));
  EXPECT_EQ(31u, clientId<Web>(web0, std::string(31, 'x').c_str()).size());
}
TEST(CompanionTargets, IdsStayAsTheyAreWithoutBrowsers) {
  EXPECT_EQ("tcp1", clientId<Plain>(1, ""));
  EXPECT_EQ("\x01" "z", clientId<Plain>(1, "\x01" "z"));
  EXPECT_FALSE(Plain::isBrowserId("\x01" "z"));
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
  bool full = false;
  size_t writeFrame(const uint8_t[], size_t len) override { return full ? 0 : len; }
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

TEST_F(MultiSerialTest, FullClientDoesNotHideThatTheOtherGotTheBroadcast) {
  const uint8_t frame[] = {1};
  usb.conn = eth.conn = 1;
  eth.full = true;
  EXPECT_EQ(0u, multi.writeFrameToAll(frame, 1));
  EXPECT_TRUE(multi.gotLastBroadcast("usb", false));
  EXPECT_FALSE(multi.gotLastBroadcast("eth", false));
  eth.full = false;
  EXPECT_EQ(1u, multi.writeFrameToAll(frame, 1));
  EXPECT_TRUE(multi.gotLastBroadcast("usb", true));
  EXPECT_TRUE(multi.gotLastBroadcast("eth", true));
}
TEST_F(MultiSerialTest, AbsentClientDidNotGetTheBroadcast) {
  const uint8_t frame[] = {1};
  usb.conn = 1;
  EXPECT_EQ(1u, multi.writeFrameToAll(frame, 1));
  EXPECT_FALSE(multi.gotLastBroadcast("eth", true));
  EXPECT_FALSE(multi.gotLastBroadcast("phone", true));
  eth.conn = 1;   // connected after the broadcast
  EXPECT_FALSE(multi.gotLastBroadcast("eth", true));
}
TEST_F(MultiSerialTest, SameIdTwiceNeedsBothToGetIt) {
  const uint8_t frame[] = {1};
  usb.conn = eth.conn = 1;
  receiveFrom(usb); multi.setCurrentClientId("phone");
  receiveFrom(eth); multi.setCurrentClientId("phone");
  eth.full = true;
  multi.writeFrameToAll(frame, 1);
  EXPECT_FALSE(multi.gotLastBroadcast("phone", false));
}
TEST(BaseSerialInterface, SingleTransportGoesByTheResult) {
  FakeTransport t;
  EXPECT_TRUE(t.gotLastBroadcast("", true));
  EXPECT_FALSE(t.gotLastBroadcast("", false));
}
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

// Declared but not defined in the source, because every driver overrides it. The host linker needs a body.
bool SerialEthernetInterface::isConnected() const { return false; }

// Ethernet driver without hardware: accept() does what the drivers do in loop().
struct FakeEthernet : SerialEthernetInterface {
  bool connected = false;
  std::string sent;   // bytes written to the current client
  void accept() { sent.clear(); onClientConnected(); connected = true; }
  bool isConnected() const override { return connected; }
  int available() override { return 0; }
  int read() override { return -1; }
  void dropClient() override { }
  size_t write(const uint8_t* buf, size_t size) override { sent.append((const char*)buf, size); return size; }
};

TEST(SerialEthernetInterface, FramesForTheOldClientAreNotSentToTheNewOne) {
  FakeEthernet eth;
  uint8_t in[MAX_FRAME_SIZE];
  const uint8_t old_frame[] = {'o', 'l', 'd'}, new_frame[] = {'n', 'e', 'w'};
  eth.enable();
  eth.accept();
  ASSERT_EQ(3u, eth.writeFrame(old_frame, 3));
  ASSERT_EQ(3u, eth.writeFrame(old_frame, 3));
  eth.checkRecvFrame(in);   // sends the first one, the second stays queued
  EXPECT_EQ(std::string(">\x03\0old", 6), eth.sent);
  eth.accept();
  eth.checkRecvFrame(in);
  EXPECT_EQ("", eth.sent);
  ASSERT_EQ(3u, eth.writeFrame(new_frame, 3));
  eth.checkRecvFrame(in);
  EXPECT_EQ(std::string(">\x03\0new", 6), eth.sent);
}
TEST(SerialEthernetInterface, EveryAcceptedClientGetsANewConnectionId) {
  FakeEthernet eth;
  EXPECT_EQ(0u, eth.getConnectionId(0));
  eth.accept();
  uint32_t first = eth.getConnectionId(0);
  EXPECT_NE(0u, first);
  eth.connected = false;
  EXPECT_EQ(0u, eth.getConnectionId(0));
  eth.accept();
  EXPECT_NE(0u, eth.getConnectionId(0));
  EXPECT_NE(first, eth.getConnectionId(0));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
