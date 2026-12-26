#include <gtest/gtest.h>
#include <string>
#include <helpers/SendQueueRoom.h>

// 'L' is an RX log frame, anything else an important one.
static int evict(const std::string& queue, bool new_is_low, bool may_drop_oldest) {
  return frameToEvict((int)queue.size(), new_is_low, may_drop_oldest, [&](int i) { return queue[i] == 'L'; });
}

TEST(BleSendQueue, OldestRxLogFrameMakesRoom) {
  EXPECT_EQ(2, evict("MMLML", false, true));
  EXPECT_EQ(2, evict("MMLML", false, false));
}
TEST(BleSendQueue, NewRxLogFrameIsRefused) {
  EXPECT_EQ(-1, evict("MMLM", true, true));
}
TEST(BleSendQueue, ReplyDropsTheOldestFrame) {
  EXPECT_EQ(0, evict("MMMM", false, true));
}
TEST(BleSendQueue, FrameOfALongAnswerIsRefusedInstead) {
  EXPECT_EQ(-1, evict("MMMM", false, false));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
