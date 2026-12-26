#include <gtest/gtest.h>

#include <MeshCore.h>
#include <helpers/CompanionBattery.h>

namespace {

struct FakeBoard : public mesh::MainBoard {
  uint16_t mv = 0;
  uint16_t getBattMilliVolts() override { return mv; }
  const char* getManufacturerName() const override { return "fake"; }
  void reboot() override {}
  uint8_t getStartupReason() const override { return 0; }
};

struct FakeLpp {
  int entries = 0;
  uint8_t channel = 0;
  float volts = 0;
  void addVoltage(uint8_t ch, float v) { entries++; channel = ch; volts = v; }
};

}  // namespace

TEST(BatteryTelemetry, LeftOutWithoutAReading) {
  FakeBoard board;
  FakeLpp lpp;
  companion_battery::addVoltage(lpp, 1, board);
  EXPECT_EQ(0, lpp.entries);
}

TEST(BatteryTelemetry, ReportsTheReadingInVolts) {
  FakeBoard board;
  board.mv = 3700;
  FakeLpp lpp;
  companion_battery::addVoltage(lpp, 1, board);
  EXPECT_EQ(1, lpp.entries);
  EXPECT_EQ(1, lpp.channel);
  EXPECT_FLOAT_EQ(3.7f, lpp.volts);
}

TEST(BatteryReadingHold, NothingBeforeTheFirstReading) {
  BatteryReadingHold hold;
  EXPECT_EQ(0, hold.value());
  hold.update(0, false);
  EXPECT_EQ(0, hold.value());
}

TEST(BatteryReadingHold, KeepsTheValueThroughAFewFailedReads) {
  BatteryReadingHold hold;
  hold.update(3700, true);
  for (int i = 1; i < BatteryReadingHold::MAX_MISSES; i++) hold.update(0, false);
  EXPECT_EQ(3700, hold.value());
}

TEST(BatteryReadingHold, ExpiresWhenTheReadingStaysGone) {
  BatteryReadingHold hold;
  hold.update(3700, true);
  for (int i = 0; i < BatteryReadingHold::MAX_MISSES; i++) hold.update(0, false);
  EXPECT_EQ(0, hold.value());
}

TEST(BatteryReadingHold, AGoodReadStartsTheCountAgain) {
  BatteryReadingHold hold;
  hold.update(3700, true);
  hold.update(0, false);
  hold.update(0, false);
  hold.update(3600, true);
  hold.update(0, false);
  hold.update(0, false);
  EXPECT_EQ(3600, hold.value());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
