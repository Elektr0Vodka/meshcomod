#include <gtest/gtest.h>
#include <MeshCore.h>

namespace {

struct FakeBoard : public mesh::MainBoard {
  uint16_t getBattMilliVolts() override { return 0; }
  const char* getManufacturerName() const override { return "fake"; }
  void reboot() override {}
  uint8_t getStartupReason() const override { return 0; }
};

}  // namespace

TEST(BatteryReading, ZeroMeansNoBattery) {
  FakeBoard board;
  EXPECT_FALSE(board.isBattReadingValid(0));
  EXPECT_TRUE(board.isBattReadingValid(3300));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
