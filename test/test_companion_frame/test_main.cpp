#include <gtest/gtest.h>
#include <string.h>
#include "../../examples/companion_radio/CompanionFrame.h"

static const int MAX = 176;   // MAX_FRAME_SIZE

struct FrameTest : ::testing::Test {
  uint8_t frame[MAX + 16];
  uint8_t data[256];
  void SetUp() override {
    memset(frame, 0xEE, sizeof(frame));
    for (int i = 0; i < 256; i++) data[i] = (uint8_t)i;
  }
  void expectUntouchedFrom(int pos) {
    for (int i = pos; i < (int)sizeof(frame); i++) EXPECT_EQ(0xEE, frame[i]) << i;
  }
};

TEST_F(FrameTest, CopiesDataThatFits) {
  EXPECT_EQ(8 + 20, appendToFrame(frame, 8, MAX, data, 20));
  EXPECT_EQ(0, memcmp(&frame[8], data, 20));
  EXPECT_EQ(0xEE, frame[7]);
  expectUntouchedFrom(28);
}
TEST_F(FrameTest, DataThatJustFitsIsNotCut) {
  EXPECT_EQ(MAX, appendToFrame(frame, 8, MAX, data, MAX - 8));
  EXPECT_EQ(0, memcmp(&frame[8], data, MAX - 8));
  expectUntouchedFrom(MAX);
}
TEST_F(FrameTest, LargestResponseIsCutToTheFrameSize) {
  EXPECT_EQ(MAX, appendToFrame(frame, 8, MAX, data, 176 - 4));   // status, telemetry
  EXPECT_EQ(0, memcmp(&frame[8], data, MAX - 8));
  expectUntouchedFrom(MAX);
  EXPECT_EQ(MAX, appendToFrame(frame, 6, MAX, data, 176 - 4));   // binary
  EXPECT_EQ(MAX, appendToFrame(frame, 2, MAX, data, 176));       // unhandled response
  EXPECT_EQ(MAX, appendToFrame(frame, 8, MAX, data, 180));       // own telemetry
  expectUntouchedFrom(MAX);
}
TEST_F(FrameTest, NothingToCopyLeavesTheFrameAlone) {
  EXPECT_EQ(8, appendToFrame(frame, 8, MAX, data, 0));
  EXPECT_EQ(8, appendToFrame(frame, 8, MAX, data, -1));
  EXPECT_EQ(MAX, appendToFrame(frame, MAX, MAX, data, 5));
  expectUntouchedFrom(0);
}

// Target that is busy for `busy` polls of 5 ms before each frame.
struct FakeAnswer {
  uint32_t now = 1000;
  int busy = 0, left = 0, sent = 0;
  bool takes = true;
  CompanionAnswerDeadline deadline{1000};

  bool frame(bool can_wait) {
    left = busy;
    return deadline.send(can_wait, [&] { return now; }, [&] { return left > 0; }, [&] { left--; now += 5; },
                         [&] { if (takes) sent++; return takes; });
  }
};
TEST(CompanionAnswerDeadline, WaitsForRoom) {
  FakeAnswer a; a.busy = 10;
  EXPECT_TRUE(a.frame(true));
  EXPECT_EQ(1050u, a.now);
}
TEST(CompanionAnswerDeadline, OneSecondForTheWholeAnswer) {
  FakeAnswer a; a.busy = 60;   // 300 ms for each frame
  EXPECT_TRUE(a.frame(true)); EXPECT_TRUE(a.frame(true)); EXPECT_TRUE(a.frame(true));
  EXPECT_FALSE(a.frame(true));
  EXPECT_EQ(2000u, a.now);
  EXPECT_EQ(3, a.sent);
}
TEST(CompanionAnswerDeadline, DoesNotWaitForAQueueThatOnlyTheLoopEmpties) {
  FakeAnswer a; a.busy = 10;
  EXPECT_TRUE(a.frame(false));
  a.takes = false;
  EXPECT_FALSE(a.frame(false));
  EXPECT_EQ(1000u, a.now);
}
TEST(CompanionAnswerDeadline, WorksAcrossTheMillisRollover) {
  FakeAnswer a; a.now = 0xFFFFFFFF - 99; a.deadline = CompanionAnswerDeadline(a.now); a.busy = 60;
  EXPECT_TRUE(a.frame(true)); EXPECT_TRUE(a.frame(true)); EXPECT_TRUE(a.frame(true));
  EXPECT_FALSE(a.frame(true));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
