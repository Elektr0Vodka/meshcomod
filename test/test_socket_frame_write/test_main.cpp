#include <gtest/gtest.h>
#include <helpers/SocketFrameWrite.h>

static const uint8_t FRAME[] = {'>', 2, 0, 7, 8};
static int calls, drops;

static bool sendWithRoomFor(size_t room) {
  calls = drops = 0;
  return sendWholeFrame(FRAME, sizeof(FRAME),
                        [&](const uint8_t*, size_t len) { calls++; return len < room ? len : room; },
                        [] { drops++; });
}
TEST(SocketFrameWrite, WholeFrameIsSentAtOnce) {
  EXPECT_TRUE(sendWithRoomFor(100));
  EXPECT_EQ(1, calls);
  EXPECT_EQ(0, drops);
}
TEST(SocketFrameWrite, ClientWithoutRoomStaysConnected) {
  EXPECT_FALSE(sendWithRoomFor(0));
  EXPECT_EQ(1, calls);   // no waiting here
  EXPECT_EQ(0, drops);
}
TEST(SocketFrameWrite, ClientIsDroppedAfterAPartOfAFrame) {
  EXPECT_FALSE(sendWithRoomFor(3));
  EXPECT_EQ(1, calls);
  EXPECT_EQ(1, drops);
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
