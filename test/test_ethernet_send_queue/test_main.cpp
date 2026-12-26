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
  bool isConnected() const override { return true; }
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

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
