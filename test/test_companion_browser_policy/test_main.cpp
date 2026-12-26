#include <gtest/gtest.h>
#include <set>
#include <string>
#include "../../examples/companion_radio/CompanionBrowserPolicy.h"

static const CliOrigin ORIGINS[] = {CliOrigin::Usb, CliOrigin::Ble, CliOrigin::Tcp, CliOrigin::WebSocket,
                                    CliOrigin::Browser, CliOrigin::Screen};

TEST(BrowserPolicy, OnlyMessagesAreNoBroadcastForABrowser) {
  const std::set<int> messages = {7, 8, 16, 17, 27};
  for (int code = 0; code < 256; code++) EXPECT_EQ(messages.count(code) == 0, browserGetsBroadcast((uint8_t)code)) << code;
}

TEST(BrowserPolicy, OnlyUsbAndBluetoothMayChangeWebSecurity) {
  EXPECT_TRUE(mayChangeWebSecurity(CliOrigin::Usb));
  EXPECT_TRUE(mayChangeWebSecurity(CliOrigin::Ble));
  EXPECT_FALSE(mayChangeWebSecurity(CliOrigin::Tcp));
  EXPECT_FALSE(mayChangeWebSecurity(CliOrigin::WebSocket));
  EXPECT_FALSE(mayChangeWebSecurity(CliOrigin::Browser));
  EXPECT_FALSE(mayChangeWebSecurity(CliOrigin::Screen));
}

TEST(BrowserPolicy, OriginOfATarget) {
  EXPECT_EQ(CliOrigin::Usb, cliOriginOf(REPLY_TARGET_USB, false));
  EXPECT_EQ(CliOrigin::Ble, cliOriginOf(REPLY_TARGET_BLE, false));
  EXPECT_EQ(CliOrigin::Tcp, cliOriginOf(0, false));
  EXPECT_EQ(CliOrigin::Tcp, cliOriginOf(2, false));
  EXPECT_EQ(CliOrigin::WebSocket, cliOriginOf(REPLY_TARGET_WS_0, false));
  EXPECT_EQ(CliOrigin::Browser, cliOriginOf(REPLY_TARGET_WS_0 + 2, true));
  EXPECT_EQ(CliOrigin::Tcp, cliOriginOf(-100, false));   // unknown: may change nothing
}

// Runs one command on a radio with this setting. Returns the reply, "-" if it is not ours.
struct WsAuth {
  bool ticket = false, can_save = true;
  int saved = 0;
  std::string run(const char* command, CliOrigin origin) {
    const char* reply = nullptr;
    const bool ours = wsAuthCommand(command, origin, [this]() { return ticket; },
                                    [this](bool on) {
                                      if (!can_save) return false;
                                      saved++;
                                      ticket = on;
                                      return true;
                                    }, reply);
    return ours ? reply : "-";
  }
};

TEST(WsAuthCommand, EveryLocalClientMayRead) {
  for (CliOrigin o : ORIGINS) {
    WsAuth a;
    EXPECT_EQ("> open", a.run("get ws.auth", o));
    a.ticket = true;
    EXPECT_EQ("> ticket", a.run("get ws.auth", o));
    EXPECT_EQ(0, a.saved);
  }
}
TEST(WsAuthCommand, OnlyUsbAndBluetoothMaySet) {
  for (CliOrigin o : ORIGINS) {
    WsAuth a;
    const bool may = o == CliOrigin::Usb || o == CliOrigin::Ble;
    const std::string want = may ? "OK" : "ERR: only over USB or Bluetooth";
    EXPECT_EQ(want, a.run("set ws.auth ticket", o));
    EXPECT_EQ(may, a.ticket);
    a.ticket = true;
    EXPECT_EQ(want, a.run("set ws.auth open", o));
    EXPECT_EQ(!may, a.ticket);
    EXPECT_EQ(may ? 2 : 0, a.saved);
  }
}
TEST(WsAuthCommand, TakesWhatAPhoneKeyboardMakesOfIt) {
  WsAuth a;
  EXPECT_EQ("OK", a.run("Set  WS.auth  Ticket ", CliOrigin::Ble));
  EXPECT_TRUE(a.ticket);
  EXPECT_EQ("> ticket", a.run("Get ws.auth ", CliOrigin::Ble));
}
TEST(WsAuthCommand, RefusesOtherValuesAndFailedWrites) {
  WsAuth a;
  for (const char* c : {"set ws.auth", "set ws.auth ", "set ws.auth tickets", "set ws.auth openx", "set ws.auth ticket x",
                        "set ws.auth 1"})
    EXPECT_EQ("ERR: use open or ticket", a.run(c, CliOrigin::Usb)) << c;
  a.can_save = false;
  EXPECT_EQ("ERR: could not be saved", a.run("set ws.auth ticket", CliOrigin::Usb));
  EXPECT_FALSE(a.ticket);
}
TEST(WsAuthCommand, LeavesOtherCommandsAlone) {
  WsAuth a;
  for (const char* c : {"", "get", "set", "get ws", "get ws.authx", "set ws.authority open", "getws.auth", "get wifi.ip",
                        "ws.auth", "forget ws.auth"})
    EXPECT_EQ("-", a.run(c, CliOrigin::Usb)) << c;
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
