#include <gtest/gtest.h>
#include <math.h>
#include <string.h>

#include <helpers/CompanionTelemetry.h>

namespace {

// Writes real CayenneLPP bytes for the two entry types the helpers add.
struct FakeLpp {
  uint8_t buf[255] = {0};
  uint8_t size = 0;
  const uint8_t* getBuffer() const { return buf; }
  uint8_t getSize() const { return size; }
  void put(uint8_t channel, uint8_t type, int16_t v) {
    buf[size++] = channel;
    buf[size++] = type;
    buf[size++] = (uint8_t)(v >> 8);
    buf[size++] = (uint8_t)v;
  }
  void addTemperature(uint8_t channel, float t) { put(channel, LPP_TEMPERATURE, (int16_t)(t * 10)); }
  void addVoltage(uint8_t channel, float v) { put(channel, LPP_VOLTAGE, (int16_t)(v * 100)); }
};

}  // namespace

TEST(McuTemperature, AddedOnTheGivenChannel) {
  FakeLpp lpp;
  lpp.addVoltage(1, 4.0f);
  companion_telemetry::addMcuTemperature(lpp, 1, 41.5f, 168);
  const uint8_t expected[] = {1, LPP_VOLTAGE, 0x01, 0x90, 1, LPP_TEMPERATURE, 0x01, 0x9F};
  ASSERT_EQ(sizeof(expected), (size_t)lpp.size);
  EXPECT_EQ(0, memcmp(expected, lpp.buf, sizeof(expected)));
}

// The fake writes the entry the way CayenneLPP does; the real library is not in the native env.
TEST(McuTemperature, NegativeValueDecodes) {
  FakeLpp lpp;
  companion_telemetry::addMcuTemperature(lpp, 1, -12.5f, 168);

  LPPReader reader(lpp.getBuffer(), lpp.getSize());
  uint8_t channel = 0, type = 0;
  float celsius = 0;
  ASSERT_TRUE(reader.readHeader(channel, type));
  EXPECT_EQ(1, channel);
  EXPECT_EQ(LPP_TEMPERATURE, type);
  ASSERT_TRUE(reader.readTemperature(celsius));
  EXPECT_FLOAT_EQ(-12.5f, celsius);
}

TEST(McuTemperature, SkippedWhenUnsupported) {
  FakeLpp lpp;
  companion_telemetry::addMcuTemperature(lpp, 1, NAN, 168);
  EXPECT_EQ(0, lpp.size);
}

TEST(McuTemperature, SensorTemperatureOnTheSameChannelWins) {
  FakeLpp lpp;
  lpp.addVoltage(1, 4.0f);
  lpp.addTemperature(1, 12.0f);
  companion_telemetry::addMcuTemperature(lpp, 1, 41.5f, 168);
  EXPECT_EQ(8, lpp.size);
}

TEST(McuTemperature, SensorTemperatureOnAnotherChannelDoesNotHideIt) {
  FakeLpp lpp;
  lpp.addTemperature(2, 12.0f);
  companion_telemetry::addMcuTemperature(lpp, 1, 41.5f, 168);
  EXPECT_EQ(8, lpp.size);
}

TEST(McuTemperature, SkippedWhenItWouldNotFit) {
  FakeLpp lpp;
  lpp.addVoltage(1, 4.0f);
  companion_telemetry::addMcuTemperature(lpp, 1, 41.5f, 7);
  EXPECT_EQ(4, lpp.size);
  companion_telemetry::addMcuTemperature(lpp, 1, 41.5f, 8);
  EXPECT_EQ(8, lpp.size);
}

TEST(McuTemperatureCache, NoReadingRightAfterBoot) {
  McuTemperatureCache cache;
  EXPECT_TRUE(isnan(cache.get()));
  EXPECT_FALSE(cache.due(0));
  EXPECT_FALSE(cache.due(McuTemperatureCache::FIRST_READ_MS - 1));
  EXPECT_TRUE(cache.due(McuTemperatureCache::FIRST_READ_MS));
}

TEST(McuTemperatureCache, KeepsTheValueUntilTheNextInterval) {
  McuTemperatureCache cache;
  const uint32_t t = McuTemperatureCache::FIRST_READ_MS;
  cache.store(40.0f, t);
  EXPECT_FLOAT_EQ(40.0f, cache.get());
  EXPECT_FALSE(cache.due(t + McuTemperatureCache::INTERVAL_MS - 1));
  EXPECT_TRUE(cache.due(t + McuTemperatureCache::INTERVAL_MS));
}

TEST(McuTemperatureCache, IntervalSurvivesMillisRollover) {
  McuTemperatureCache cache;
  cache.store(40.0f, 0xFFFFFFF0u);
  EXPECT_FALSE(cache.due(0x10u));
  EXPECT_TRUE(cache.due(McuTemperatureCache::INTERVAL_MS));
}

TEST(McuTemperature, FoundBehindAHumidityEntry) {
  FakeLpp lpp;
  lpp.buf[0] = 1; lpp.buf[1] = LPP_RELATIVE_HUMIDITY; lpp.buf[2] = 100;   // one data byte, as CayenneLPP writes it
  lpp.size = 3;
  lpp.addTemperature(1, 12.0f);
  companion_telemetry::addMcuTemperature(lpp, 1, 41.5f, 168);
  EXPECT_EQ(7, lpp.size);
}

TEST(LppData, HumidityIsOneByteAtHalfPercent) {
  uint8_t buf[8] = {0};
  LPPWriter writer(buf, sizeof(buf));
  ASSERT_TRUE(writer.writeData(1, LPP_RELATIVE_HUMIDITY, 45.5f));
  EXPECT_EQ(3, writer.length());
  EXPECT_EQ(91, buf[2]);
}

// A reply longer than this is dropped, by our packet builder or by the requester's 176 byte frame.
TEST(RemoteReplyLimit, DirectReply) {
  EXPECT_EQ(156, companion_telemetry::maxRemoteData(-1));
}

TEST(RemoteReplyLimit, FloodReplyShrinksWithThePath) {
  EXPECT_EQ(153, companion_telemetry::maxRemoteData(0));
  EXPECT_EQ(89, companion_telemetry::maxRemoteData(64));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
