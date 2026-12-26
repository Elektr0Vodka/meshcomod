#include <gtest/gtest.h>
#include <helpers/StallTimer.h>

static const uint32_t LIMIT = StallTimer::LIMIT_MS;

TEST(StallTimer, ExpiresAfterTheLimitWithoutRoom) {
  StallTimer t;
  EXPECT_FALSE(t.running());
  EXPECT_FALSE(t.expired(LIMIT * 9));
  t.noRoom(1000);
  EXPECT_TRUE(t.running());
  EXPECT_FALSE(t.expired(1000 + LIMIT - 1));
  EXPECT_TRUE(t.expired(1000 + LIMIT));
}
TEST(StallTimer, KeepsAClientThatIsOutOfReachForAMoment) {
  StallTimer t;
  t.noRoom(1000);
  EXPECT_FALSE(t.expired(1000 + 3000 + 6000));   // the first two times TCP sends again
}
TEST(StallTimer, MeasuresFromTheFirstRefusal) {
  StallTimer t;
  t.noRoom(1000);
  t.noRoom(1000 + LIMIT - 1);
  EXPECT_TRUE(t.expired(1000 + LIMIT));
}
TEST(StallTimer, RoomStartsItAgain) {
  StallTimer t;
  t.noRoom(1000);
  t.clear();
  EXPECT_FALSE(t.running());
  EXPECT_FALSE(t.expired(1000 + LIMIT));
  t.noRoom(9000);
  EXPECT_FALSE(t.expired(9000 + LIMIT - 1));
  EXPECT_TRUE(t.expired(9000 + LIMIT));
}
TEST(StallTimer, WorksAcrossTheMillisRollover) {
  StallTimer t;
  const uint32_t start = 0xFFFFFFFF - 99;   // rolls over after 100 ms
  t.noRoom(start);
  EXPECT_FALSE(t.expired(0));
  EXPECT_FALSE(t.expired(start + LIMIT - 1));
  EXPECT_TRUE(t.expired(start + LIMIT));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
