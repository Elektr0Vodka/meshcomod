#include <gtest/gtest.h>
#include <string>
#include "../../src/helpers/ethernet/SerialEthernetInterface.cpp"

// Declared in the header but defined nowhere: the drivers override it. The vtable needs it here.
bool SerialEthernetInterface::isConnected() const { return false; }

// Socket that takes at most `room` bytes per write.
class FakeEthernet : public SerialEthernetInterface {
public:
  size_t room = 1000;
  std::string sent;
  bool connected = true;
  bool isConnected() const override { return connected; }
  void dropClient() override { connected = false; }
  int available() override { return 0; }
  int read() override { return -1; }
  size_t write(const uint8_t* buf, size_t size) override {
    size_t n = size < room ? size : room;
    sent.append((const char*)buf, n);
    return n;
  }
  void send(const std::string& s) { ASSERT_EQ(s.size(), writeFrame((const uint8_t*)s.data(), s.size())); }
  void poll(int times) {
    uint8_t dest[MAX_FRAME_SIZE];
    while (times-- > 0) checkRecvFrame(dest);
  }
};

static std::string framed(const std::string& s) { return std::string(">") + (char)s.size() + '\0' + s; }

TEST(EthernetSendQueue, OneWholeFramePerPoll) {
  FakeEthernet e;
  e.send("hello"); e.send("world");
  e.poll(1);
  EXPECT_EQ(framed("hello"), e.sent);
  e.poll(1);
  EXPECT_EQ(framed("hello") + framed("world"), e.sent);
}
TEST(EthernetSendQueue, RestOfAShortWriteGoesBeforeTheNextFrame) {
  FakeEthernet e;
  e.send("hello"); e.send("world");
  e.room = 2;   // cuts the header as well
  e.poll(20);
  EXPECT_EQ(framed("hello") + framed("world"), e.sent);
}
TEST(EthernetSendQueue, FrameIsKeptWhenNothingCouldBeSent) {
  FakeEthernet e;
  e.send("hello");
  e.room = 0;
  e.poll(3);
  e.room = 1000;
  e.poll(1);
  EXPECT_EQ(framed("hello"), e.sent);
}
TEST(EthernetSendQueue, NewClientDoesNotGetTheRestOfAnOldFrame) {
  FakeEthernet e;
  e.send("hello");
  e.room = 4;
  e.poll(1);
  e.onClientConnected();
  e.sent.clear();
  e.room = 1000;
  e.send("world");
  e.poll(2);
  EXPECT_EQ(framed("world"), e.sent);
}
TEST(EthernetSendQueue, EnableFinishesAFrameThatIsPartlySent) {
  FakeEthernet e;
  e.enable();
  e.send("hello"); e.send("world");
  e.room = 4;
  e.poll(1);
  e.disable(); e.enable();   // the client stays connected
  e.room = 1000;
  e.poll(3);
  EXPECT_EQ(framed("hello"), e.sent);
}
TEST(EthernetSendQueue, ClientIsDroppedAfterSecondsWithoutProgress) {
  FakeEthernet e;
  e.send("hello");
  e.room = 0;
  e.poll(1);
  g_mock_millis += StallTimer::LIMIT_MS - 1;
  e.poll(1);
  EXPECT_TRUE(e.connected);
  g_mock_millis += 1;
  e.poll(1);
  EXPECT_FALSE(e.connected);
  e.connected = true;       // next client
  e.onClientConnected();
  e.room = 1000;
  e.send("world");
  e.poll(2);
  EXPECT_EQ(framed("world"), e.sent);
}
TEST(EthernetSendQueue, SlowClientStaysConnected) {
  FakeEthernet e;
  e.send("hello");
  e.room = 1;
  for (int i = 0; i < 8; i++) {
    g_mock_millis += StallTimer::LIMIT_MS - 1;
    e.poll(1);
  }
  EXPECT_TRUE(e.connected);
  EXPECT_EQ(framed("hello"), e.sent);
}
TEST(EthernetSendQueue, LiveMessageFitsDuringALongList) {
  FakeEthernet e;
  for (int pass = 0; pass < 100; pass++) {
    e.room = pass % 2 ? 1000 : 0;
    e.poll(1);
    if (!e.isWriteBusy()) e.send("contact");
    if (pass % 10 == 9) { e.send("message"); e.send("tickle"); }
  }
}
TEST(EthernetSendQueue, BusyWhileOnlyTwoPlacesAreFree) {
  FakeEthernet e;
  for (int i = 0; i < FRAME_QUEUE_SIZE - 2; i++) {
    EXPECT_FALSE(e.isWriteBusy());
    e.send("hello");
  }
  EXPECT_TRUE(e.isWriteBusy());
  e.poll(1);
  EXPECT_FALSE(e.isWriteBusy());
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
