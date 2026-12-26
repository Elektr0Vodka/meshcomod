#include <gtest/gtest.h>

#include <string>

// Decides whether Wi-Fi and BLE may start on an ESP32 companion, and what the user is
// told when one may not. Pure functions, so they run on `native`.
#include "../../src/helpers/esp32/RadioStartPolicy.h"

using namespace RadioStartPolicy;

namespace {

const Limits kLimits = {50 * 1024, 20 * 1024};
const Heap kPlenty = {120 * 1024, 80 * 1024};

WifiInputs wifiWithNetwork(Heap heap) {
  WifiInputs in;
  in.radio_enabled = true;
  in.has_network = true;
  in.driver_ready = false;
  in.check_memory = true;
  in.heap = heap;
  return in;
}

BleInputs bleWanted(Heap heap) {
  BleInputs in;
  in.wanted = true;
  in.last_start_hung = false;
  in.check_memory = true;
  in.heap = heap;
  return in;
}

}  // namespace

// ---- memory check -------------------------------------------------------------

TEST(RadioStart, EnoughMemoryStartsBoth) {
  EXPECT_EQ(Reason::Running, decideWifi(wifiWithNetwork(kPlenty), kLimits));
  EXPECT_EQ(Reason::Running, decideBle(bleWanted(kPlenty), kLimits));
}

TEST(RadioStart, ExactlyAtTheLimitsStarts) {
  const Heap at = {kLimits.min_free, kLimits.min_block};
  EXPECT_EQ(Reason::Running, decideWifi(wifiWithNetwork(at), kLimits));
  EXPECT_EQ(Reason::Running, decideBle(bleWanted(at), kLimits));
}

TEST(RadioStart, TooLittleFreeHeapRefusesEither) {
  const Heap low = {kLimits.min_free - 1, kLimits.min_block};
  EXPECT_EQ(Reason::LowMemory, decideWifi(wifiWithNetwork(low), kLimits));
  EXPECT_EQ(Reason::LowMemory, decideBle(bleWanted(low), kLimits));
}

TEST(RadioStart, EnoughFreeHeapInSmallPiecesRefusesEither) {
  const Heap split = {200 * 1024, kLimits.min_block - 1};
  EXPECT_EQ(Reason::LowMemory, decideWifi(wifiWithNetwork(split), kLimits));
  EXPECT_EQ(Reason::LowMemory, decideBle(bleWanted(split), kLimits));
}

TEST(RadioStart, BoardsWithoutTheMemoryCheckKeepBothRadios) {
  // PSRAM boards: started without a check before, and still are.
  const Heap low = {10 * 1024, 4 * 1024};
  WifiInputs wifi = wifiWithNetwork(low);
  wifi.check_memory = false;
  BleInputs ble = bleWanted(low);
  ble.check_memory = false;
  EXPECT_EQ(Reason::Running, decideWifi(wifi, kLimits));
  EXPECT_EQ(Reason::Running, decideBle(ble, kLimits));
}

TEST(RadioStart, RunningWifiDriverNeedsNoNewMemory) {
  WifiInputs in = wifiWithNetwork({10 * 1024, 4 * 1024});
  in.driver_ready = wifiDriverReady(true, false);
  EXPECT_EQ(Reason::Running, decideWifi(in, kLimits));
}

TEST(RadioStart, StoppedWifiDriverIsCheckedAgain) {
  // Wi-Fi off gives the memory back, and BLE may have taken it since.
  WifiInputs in = wifiWithNetwork({10 * 1024, 4 * 1024});
  in.driver_ready = wifiDriverReady(false, false);
  EXPECT_EQ(Reason::LowMemory, decideWifi(in, kLimits));
}

TEST(RadioStart, ReinitMayTakeBackTheMemoryItJustReleased) {
  WifiInputs in = wifiWithNetwork({10 * 1024, 4 * 1024});
  in.driver_ready = wifiDriverReady(false, true);
  EXPECT_EQ(Reason::Running, decideWifi(in, kLimits));
}

// ---- the default limits against a Heltec Wireless Tracker V1 -------------------
// Heap measured on the board with Wi-Fi saved, BLE on and no client connected.

namespace measured {
const Heap kAfterWifi = {90788, 81908};      // where the BLE start is decided
const uint32_t kBleCost = 90788 - 41024;
const uint32_t kWifiCost = 142400 - 90788;
const uint32_t kTakenLater = 41024 - 32748;  // Wi-Fi association and the servers
const uint32_t kOldQueue = 42480;            // 240 more queue entries: the board that froze
const uint32_t kMargin = 16 * 1024;          // boards and settings differ, so stay clear of both
}  // namespace measured

TEST(MeasuredHeap, BleStartsNextToWifiWithRoomToSpare) {
  Heap heap = measured::kAfterWifi;
  heap.free_bytes -= measured::kMargin;
  EXPECT_EQ(Reason::Running, decideBle(bleWanted(heap), bleLimits(false)));
}

TEST(MeasuredHeap, BleIsRefusedWhereTheBoardFroze) {
  Heap heap = measured::kAfterWifi;
  heap.free_bytes += measured::kMargin - measured::kOldQueue;
  heap.largest_block -= measured::kOldQueue;
  EXPECT_EQ(Reason::LowMemory, decideBle(bleWanted(heap), bleLimits(false)));
}

TEST(MeasuredHeap, BleNeedsLessOnceWifiIsConnected) {
  // The memory for the connection is already gone then, so asking for it twice would
  // keep BLE off after a failed update with clients connected.
  const uint32_t connected = measured::kAfterWifi.free_bytes - measured::kTakenLater;
  const Heap with_clients = {connected - measured::kMargin, 60 * 1024};
  const Heap froze = {connected - measured::kOldQueue + measured::kMargin, 30 * 1024};
  EXPECT_EQ(Reason::Running, decideBle(bleWanted(with_clients), bleLimits(true)));
  EXPECT_EQ(Reason::LowMemory, decideBle(bleWanted(with_clients), bleLimits(false)));
  EXPECT_EQ(Reason::LowMemory, decideBle(bleWanted(froze), bleLimits(true)));
}

TEST(MeasuredHeap, WifiStartsNextToBleButNotWhereItFailed) {
  const uint32_t with_ble = 142400 - measured::kBleCost;
  const Heap now = {with_ble - measured::kMargin, 60 * 1024};
  const Heap failed = {with_ble - measured::kOldQueue + measured::kMargin, 30 * 1024};
  EXPECT_EQ(Reason::Running, decideWifi(wifiWithNetwork(now), kWifiLimits));
  EXPECT_EQ(Reason::LowMemory, decideWifi(wifiWithNetwork(failed), kWifiLimits));
}

TEST(MeasuredHeap, AStartAtTheLimitLeavesMemoryToRunOn) {
  const uint32_t least = 8 * 1024;
  EXPECT_GE(bleLimits(false).min_free, measured::kBleCost + measured::kTakenLater + least);
  EXPECT_GE(bleLimits(true).min_free, measured::kBleCost + least);
  EXPECT_GE(kWifiLimits.min_free, measured::kWifiCost + measured::kTakenLater + least);
}

// ---- what the user asked for --------------------------------------------------

TEST(RadioStart, NoNetworkMeansBleOnly) {
  WifiInputs wifi = wifiWithNetwork(kPlenty);
  wifi.has_network = false;
  EXPECT_EQ(Reason::NoNetwork, decideWifi(wifi, kLimits));
  EXPECT_EQ(Reason::Running, decideBle(bleWanted(kPlenty), kLimits));
}

TEST(RadioStart, SwitchedOffStaysOffWhateverTheMemory) {
  WifiInputs wifi = wifiWithNetwork(kPlenty);
  wifi.radio_enabled = false;
  BleInputs ble = bleWanted(kPlenty);
  ble.wanted = false;
  EXPECT_EQ(Reason::Off, decideWifi(wifi, kLimits));
  EXPECT_EQ(Reason::Off, decideBle(ble, kLimits));
}

TEST(RadioStart, OffIsReportedBeforeTheHangAndTheMemory) {
  BleInputs ble = bleWanted({0, 0});
  ble.wanted = false;
  ble.last_start_hung = true;
  EXPECT_EQ(Reason::Off, decideBle(ble, kLimits));
}

// ---- hang marker --------------------------------------------------------------

TEST(BleHangMarker, HungStartSkipsBleWithAReason) {
  BleInputs ble = bleWanted(kPlenty);
  ble.last_start_hung = true;
  EXPECT_EQ(Reason::LastStartHung, decideBle(ble, kLimits));
}

TEST(BleHangMarker, SkipsEvenWithoutTheMemoryCheck) {
  BleInputs ble = bleWanted(kPlenty);
  ble.check_memory = false;
  ble.last_start_hung = true;
  EXPECT_EQ(Reason::LastStartHung, decideBle(ble, kLimits));
}

TEST(BleHangMarker, CountsOnlyAfterACrashReset) {
  EXPECT_TRUE(lastBleStartHung(kBleStartMarker, true));
  // Reset button or power cycle in the middle of a BLE start: try again.
  EXPECT_FALSE(lastBleStartHung(kBleStartMarker, false));
}

TEST(BleHangMarker, IgnoresAClearedMarkerAndPowerOnGarbage) {
  EXPECT_FALSE(lastBleStartHung(0, true));
  EXPECT_FALSE(lastBleStartHung(0xFFFFFFFFu, true));
  EXPECT_FALSE(lastBleStartHung(kBleStartMarker ^ 1u, true));
}

// ---- saved preference ---------------------------------------------------------

TEST(SavedBlePreference, RefusalNeverChangesIt) {
  const Reason refusals[] = {Reason::Off, Reason::NoNetwork, Reason::LowMemory,
                             Reason::LastStartHung, Reason::StartFailed};
  for (Reason r : refusals) {
    EXPECT_TRUE(savedBlePreference(true, r)) << (int)r;
    EXPECT_FALSE(savedBlePreference(false, r)) << (int)r;
  }
}

TEST(SavedBlePreference, StartedBleIsRememberedAsOn) {
  EXPECT_TRUE(savedBlePreference(false, Reason::Running));
  EXPECT_TRUE(savedBlePreference(true, Reason::Running));
}

// ---- retries ------------------------------------------------------------------

TEST(WifiRetry, WaitsBetweenAttempts) {
  EXPECT_FALSE(wifiRetryDue(Reason::LowMemory, 0, kWifiRetryMs - 1));
  EXPECT_TRUE(wifiRetryDue(Reason::LowMemory, 0, kWifiRetryMs));
}

TEST(WifiRetry, LowMemoryKeepsChecking) {
  EXPECT_TRUE(wifiRetryDue(Reason::LowMemory, 200, kWifiRetryMs));
}

TEST(WifiRetry, FailingDriverIsLeftAloneAfterAFewAttempts) {
  EXPECT_TRUE(wifiRetryDue(Reason::StartFailed, kWifiMaxDriverFailures - 1, kWifiRetryMs));
  EXPECT_FALSE(wifiRetryDue(Reason::StartFailed, kWifiMaxDriverFailures, kWifiRetryMs));
  EXPECT_FALSE(wifiRetryDue(Reason::StartFailed, kWifiMaxDriverFailures, 0xFFFFFFFFu));
}

// ---- texts --------------------------------------------------------------------

TEST(ReasonText, EveryReasonHasItsOwnText) {
  const Reason all[] = {Reason::Running,   Reason::Off,           Reason::NoNetwork,
                        Reason::LowMemory, Reason::LastStartHung, Reason::StartFailed};
  for (Reason a : all) {
    EXPECT_FALSE(std::string(statusText(a)).empty());
    for (Reason b : all) {
      if (a != b) EXPECT_STRNE(statusText(a), statusText(b));
    }
  }
  EXPECT_STREQ("on", statusText(Reason::Running));
  EXPECT_STREQ("off", statusText(Reason::Off));
  EXPECT_STREQ("off, not enough memory", statusText(Reason::LowMemory));
}

TEST(ReasonText, ScreenLinesFitA128PixelDisplay) {
  const Reason all[] = {Reason::Running,   Reason::Off,           Reason::NoNetwork,
                        Reason::LowMemory, Reason::LastStartHung, Reason::StartFailed};
  for (Reason r : all) EXPECT_LE(std::string(screenText(r)).size(), 21u) << screenText(r);
}

TEST(ReasonText, OnlyRefusalsNeedExplaining) {
  EXPECT_FALSE(isRefusal(Reason::Running));
  EXPECT_FALSE(isRefusal(Reason::Off));
  EXPECT_FALSE(isRefusal(Reason::NoNetwork));
  EXPECT_TRUE(isRefusal(Reason::LowMemory));
  EXPECT_TRUE(isRefusal(Reason::LastStartHung));
  EXPECT_TRUE(isRefusal(Reason::StartFailed));
}

TEST(ReasonText, RefusalsSayWhatHelps) {
  for (Reason r : {Reason::LowMemory, Reason::LastStartHung, Reason::StartFailed}) {
    EXPECT_FALSE(std::string(bleHelp(r)).empty());
    EXPECT_FALSE(std::string(wifiHelp(r)).empty());
  }
  // Wi-Fi off gives its memory back at once, so BLE needs no reboot after it.
  EXPECT_STREQ("To use BLE instead of Wi-Fi: wifi off, then ble on.", bleHelp(Reason::LowMemory));
  EXPECT_STREQ("", bleHelp(Reason::Running));
  EXPECT_STREQ("", wifiHelp(Reason::Running));
}

// ---- reboot after a dead link -------------------------------------------------

namespace {
DeadLinkInputs deadLink() {
  DeadLinkInputs in;
  in.radio_enabled = true;
  in.has_network = true;
  in.was_usable = true;
  in.down_since_ms = 5000;
  in.now_ms = 5000 + kDeadLinkRebootMs;
  return in;
}
}  // namespace

TEST(DeadLinkReboot, DueAfterFifteenMinutes) {
  EXPECT_EQ(15u * 60u * 1000u, kDeadLinkRebootMs);
  DeadLinkInputs in = deadLink();
  EXPECT_TRUE(deadLinkRebootDue(in));
  in.now_ms--;
  EXPECT_FALSE(deadLinkRebootDue(in));
}

TEST(DeadLinkReboot, StillDueWhenTheDriverHasGivenUp) {
  // The retries have stopped for good, so the reboot is the only way back.
  EXPECT_FALSE(wifiRetryDue(Reason::StartFailed, kWifiMaxDriverFailures, kDeadLinkRebootMs));
  EXPECT_TRUE(deadLinkRebootDue(deadLink()));
}

TEST(DeadLinkReboot, NeverForAWifiThatDidNotWorkThisSession) {
  DeadLinkInputs in = deadLink();
  in.was_usable = false;
  EXPECT_FALSE(deadLinkRebootDue(in));
}

TEST(DeadLinkReboot, NeverWithWifiOffWithoutANetworkOrWithTheLinkUp) {
  DeadLinkInputs off = deadLink();
  off.radio_enabled = false;
  EXPECT_FALSE(deadLinkRebootDue(off));
  DeadLinkInputs none = deadLink();
  none.has_network = false;
  EXPECT_FALSE(deadLinkRebootDue(none));
  DeadLinkInputs up = deadLink();
  up.down_since_ms = 0;
  EXPECT_FALSE(deadLinkRebootDue(up));
}

TEST(DeadLinkReboot, CountsAcrossTheMillisWrap) {
  DeadLinkInputs in = deadLink();
  in.down_since_ms = 0xFFFFFFF0u;
  in.now_ms = in.down_since_ms + kDeadLinkRebootMs;
  EXPECT_TRUE(deadLinkRebootDue(in));
  in.now_ms--;
  EXPECT_FALSE(deadLinkRebootDue(in));
}

// The web server must leave BLE its room, or `ble on` hangs later.
TEST(WebServerStart, LeavesRoomForBleThatIsOff) {
  const Limits ble{60000, 30000};
  const uint32_t own = WEB_SERVER_BYTES + WEB_SERVER_TASK_BYTES;
  EXPECT_TRUE(webFits({own + 60000, 30000}, false, false, ble));
  EXPECT_FALSE(webFits({own + 59999, 30000}, false, false, ble));
  EXPECT_FALSE(webFits({own + 60000, 29999}, false, false, ble));
}

TEST(WebServerStart, NeedsLessOnceBleIsUp) {
  const Limits ble{60000, 30000};
  const uint32_t need = WEB_SERVER_BYTES + WEB_SERVER_TASK_BYTES + WEB_START_MIN_LEFT;
  EXPECT_TRUE(webFits({need, WEB_SERVER_TASK_BYTES}, true, false, ble));
  EXPECT_FALSE(webFits({need - 1, WEB_SERVER_TASK_BYTES}, true, false, ble));
  EXPECT_FALSE(webFits({need, WEB_SERVER_TASK_BYTES - 1}, true, false, ble));
}

TEST(WebServerStart, DoesNotCountTheTaskTwiceWhenItOpensAgain) {
  const Limits ble{60000, 30000};
  EXPECT_TRUE(webFits({WEB_SERVER_BYTES + 60000, 30000}, false, true, ble));
  EXPECT_FALSE(webFits({WEB_SERVER_BYTES + 60000, 30000}, false, false, ble));
}

// The name must not keep the server from opening again, or BLE from starting.
TEST(WebServerStart, TheLocalNameLeavesRoomForBoth) {
  const Limits ble{60000, 30000};
  const uint32_t need = LOCAL_NAME_BYTES + WEB_SERVER_BYTES;
  EXPECT_TRUE(localNameFits({need + 60000, LOCAL_NAME_BYTES + 30000}, false, ble));
  EXPECT_FALSE(localNameFits({need + 59999, LOCAL_NAME_BYTES + 30000}, false, ble));
  EXPECT_FALSE(localNameFits({need + 60000, LOCAL_NAME_BYTES + 29999}, false, ble));
  EXPECT_TRUE(localNameFits({need + WEB_START_MIN_LEFT, LOCAL_NAME_BYTES + WEB_SERVER_TASK_BYTES}, true, ble));
  EXPECT_FALSE(localNameFits({need + WEB_START_MIN_LEFT - 1, LOCAL_NAME_BYTES + WEB_SERVER_TASK_BYTES}, true, ble));
  EXPECT_FALSE(localNameFits({LOCAL_NAME_BYTES - 1, LOCAL_NAME_BYTES - 1}, true, ble));   // no wrap
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
