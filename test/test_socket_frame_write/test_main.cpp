#include <gtest/gtest.h>
#include <helpers/SocketFrameWrite.h>

// Socket as lwIP has it on the ESP32: writable only with more than half of its send buffer free.
struct FakeSocket {
  size_t free_bytes = 5760;
  int sends = 0;
  bool dropped = false;
  StallTimer stall;

  bool send(size_t len, FrameKind kind, uint32_t now = 0) {
    static const uint8_t frame[200] = {};
    return sendSocketFrame(frame, len, kind, stall, now,
        [this] { return free_bytes > 2880; },
        [this](const uint8_t*, size_t n) {
          sends++;
          if (n > free_bytes) n = free_bytes;
          free_bytes -= n;
          return n;
        },
        [this] { dropped = true; });
  }
  void fillWithBulk() { while (send(150, FrameKind::Bulk)) { } }
};

TEST(SocketFrameWrite, BulkStopsWhileThereIsAReserve) {
  FakeSocket s;
  s.fillWithBulk();
  EXPECT_GT(s.free_bytes, 2600u);
  EXPECT_LE(s.free_bytes, 2880u);
  EXPECT_FALSE(s.dropped);
}
TEST(SocketFrameWrite, ReplyGoesOutWhileAListFillsTheSocket) {
  FakeSocket s;
  s.fillWithBulk();
  EXPECT_TRUE(s.send(10, FrameKind::Reply));
  EXPECT_TRUE(s.send(179, FrameKind::Reply));
  EXPECT_FALSE(s.send(10, FrameKind::Bulk));
  EXPECT_FALSE(s.dropped);
}
TEST(SocketFrameWrite, ReplyThatTheSocketDoesNotTakeLeavesTheClient) {
  FakeSocket s;
  s.free_bytes = 0;
  EXPECT_FALSE(s.send(10, FrameKind::Reply));
  EXPECT_EQ(1, s.sends);
  EXPECT_FALSE(s.dropped);
}
TEST(SocketFrameWrite, ClientIsDroppedAfterAPartOfAFrame) {
  FakeSocket s;
  s.free_bytes = 3;
  EXPECT_FALSE(s.send(10, FrameKind::Reply));
  EXPECT_TRUE(s.dropped);
}
// What happens when a client sends commands and reads no replies while its list has filled the socket.
TEST(SocketFrameWrite, ReplyThatOnlyPartlyFitsTheReserveClosesTheClient) {
  FakeSocket s;
  s.free_bytes = 2880;
  int replies = 0;
  while (s.send(179, FrameKind::Reply)) replies++;   // the largest TCP frame
  EXPECT_EQ(16, replies);
  EXPECT_EQ(0u, s.free_bytes);   // took 16 of 179 bytes
  EXPECT_TRUE(s.dropped);
}
TEST(SocketFrameWrite, ReplyAfterAnExactlyFullReserveIsOnlyRefused) {
  FakeSocket s;
  s.free_bytes = 2880;
  int replies = 0;
  while (s.send(10, FrameKind::Reply)) replies++;
  EXPECT_EQ(288, replies);
  EXPECT_FALSE(s.dropped);
  EXPECT_TRUE(s.stall.running());   // the client is closed when it stays like this
}
TEST(SocketFrameWrite, OnlyRealRoomStopsTheStallTimer) {
  FakeSocket s;
  s.fillWithBulk();               // the refused frame starts the timer at 0
  EXPECT_TRUE(s.stall.running());
  EXPECT_TRUE(s.send(10, FrameKind::Reply, 1000));
  EXPECT_TRUE(s.stall.expired(StallTimer::LIMIT_MS));
  s.free_bytes = 5760;
  EXPECT_TRUE(s.send(10, FrameKind::Reply, 2000));
  EXPECT_FALSE(s.stall.running());
}
TEST(SocketFrameWrite, ReplyWithoutRoomStartsTheStallTimer) {
  FakeSocket s;
  s.free_bytes = 1000;
  EXPECT_TRUE(s.send(10, FrameKind::Reply, 500));
  EXPECT_FALSE(s.stall.expired(499 + StallTimer::LIMIT_MS));
  EXPECT_TRUE(s.stall.expired(500 + StallTimer::LIMIT_MS));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
