#include "helpers/SerialCliRouting.h"
#include "helpers/WifiCredentialText.h"
#include "helpers/WifiDisconnectReason.h"

#include <gtest/gtest.h>
#include <string>

// ---- credential text ----------------------------------------------------------

static std::string unquoted(const char* in) {
  char buf[160];
  snprintf(buf, sizeof(buf), "%s", in);
  return WifiCredentialText::unquoteInPlace(buf);
}

TEST(WifiCredentialText, KeepsSpacesAndPunctuationInsideAValue) {
  EXPECT_EQ("Fritz!Box 7530 low", unquoted("Fritz!Box 7530 low"));
  EXPECT_EQ("Fritz!Box 7530 low", unquoted("\"Fritz!Box 7530 low\""));
  EXPECT_EQ("a  b\tc", unquoted("a  b\tc"));
  EXPECT_EQ("p@ss w\"rd'#;=\\<>", unquoted("p@ss w\"rd'#;=\\<>"));
}

TEST(WifiCredentialText, TrimsOutsideQuotesOnly) {
  EXPECT_EQ("net", unquoted("  net \r\n"));
  EXPECT_EQ(" net ", unquoted("  \" net \"  "));
  EXPECT_EQ(" net ", unquoted("' net '"));
  EXPECT_EQ("", unquoted("\"\""));
}

TEST(WifiCredentialText, LeavesUnmatchedQuotesAlone) {
  EXPECT_EQ("\"abc", unquoted("\"abc"));
  EXPECT_EQ("abc'", unquoted("abc'"));
  EXPECT_EQ("\"abc'", unquoted("\"abc'"));
  EXPECT_EQ("\"", unquoted("\""));
}

TEST(WifiCredentialText, AcceptsMaximumLengths) {
  const std::string ssid32(32, 's'), ssid33(33, 's');
  const std::string pwd63(63, 'p'), pwd64(64, 'p');
  EXPECT_TRUE(WifiCredentialText::ssidFits(ssid32.c_str()));
  EXPECT_FALSE(WifiCredentialText::ssidFits(ssid33.c_str()));
  EXPECT_TRUE(WifiCredentialText::pwdFits(pwd63.c_str()));
  EXPECT_FALSE(WifiCredentialText::pwdFits(pwd64.c_str()));
  EXPECT_FALSE(WifiCredentialText::ssidFits(nullptr));
  EXPECT_FALSE(WifiCredentialText::pwdFits(nullptr));
}

// ---- serial CLI routing -------------------------------------------------------

using SerialCliRouting::Byte;
using SerialCliRouting::classify;
using SerialCliRouting::continuesLine;
using SerialCliRouting::isLiteralAngle;

static const uint32_t kTyping = 100;     // ms since the previous byte of the line
static const uint32_t kLater = 5000;     // the user stopped, something else is sending

// A line typed or delivered in pieces: the next byte is often a space, digit or
// '!', which the binary frame reader would silently drop.
TEST(SerialCliRouting, KeepsAPendingCommandLine) {
  EXPECT_TRUE(continuesLine("s", 'e', kTyping));
  EXPECT_TRUE(continuesLine("set", ' ', kTyping));
  EXPECT_TRUE(continuesLine("set wifi.ssid Fritz", '!', kTyping));
  EXPECT_TRUE(continuesLine("set wifi.pwd ", '7', kLater));
  EXPECT_TRUE(continuesLine("set wifi.pwd 1234", '\r', kTyping));
  EXPECT_TRUE(continuesLine("get", ' ', kTyping));
  EXPECT_TRUE(continuesLine("wifi.status", '\n', kTyping));
}

TEST(SerialCliRouting, LeavesBinaryTrafficToTheFrameReader) {
  EXPECT_FALSE(continuesLine("", '7', kTyping));
  EXPECT_FALSE(continuesLine("Q", '7', kTyping));
  EXPECT_FALSE(continuesLine("sx", ' ', kTyping));
  EXPECT_FALSE(continuesLine("set name x", '<', kTyping));
  EXPECT_FALSE(continuesLine("s", '<', kTyping));
}

TEST(SerialCliRouting, AngleBracketIsPartOfAWifiValue) {
  EXPECT_TRUE(isLiteralAngle("set wifi.pwd ab", kTyping));
  EXPECT_TRUE(isLiteralAngle("set wifi.ssid ", kTyping));
  EXPECT_TRUE(continuesLine("set wifi.pwd ab", '<', kTyping));
  EXPECT_EQ(Byte::Append, classify("set wifi.pwd ab", '<', kTyping));
  EXPECT_FALSE(isLiteralAngle("set wifi.pwd", kTyping));
  EXPECT_FALSE(isLiteralAngle("set name ", kTyping));
  EXPECT_FALSE(isLiteralAngle("", kTyping));
}

// An app opens the port after someone left "set wifi.pwd " unfinished. Its frame
// must reach the frame reader, or the next CR or LF byte stores a password.
TEST(SerialCliRouting, AngleBracketAfterAStalePartialLineStartsAFrame) {
  EXPECT_FALSE(continuesLine("set wifi.pwd ", '<', kLater));
  EXPECT_FALSE(continuesLine("set wifi.ssid ho", '<', kLater));
  EXPECT_EQ(Byte::FrameStart, classify("set wifi.pwd ", '<', kLater));
}

TEST(SerialCliRouting, APartialLineIsDroppedOnceItIsStale) {
  EXPECT_FALSE(SerialCliRouting::lineIsStale(kLater));
  EXPECT_TRUE(SerialCliRouting::lineIsStale(SerialCliRouting::kStaleLineMs));
  EXPECT_FALSE(continuesLine("set wifi.pwd ", '7', SerialCliRouting::kStaleLineMs));
}

// A frame is '<', length low, length high (0), payload. None of that is a
// password.
TEST(SerialCliRouting, FrameBytesInsideAWifiValueDropTheLine) {
  EXPECT_EQ(Byte::Reject, classify("set wifi.pwd <\x16", '\0', kTyping));
  EXPECT_EQ(Byte::Reject, classify("set wifi.pwd <", '\x01', kTyping));
  EXPECT_EQ(Byte::Reject, classify("set wifi.ssid home", '\t', kTyping));
  EXPECT_EQ(Byte::Append, classify("set wifi.pwd ab", ' ', kTyping));
  EXPECT_EQ(Byte::Append, classify("set wifi.pwd ab", 0xC3, kTyping));   // UTF-8 SSIDs
  EXPECT_EQ(Byte::EndOfLine, classify("set wifi.pwd ab", '\r', kTyping));
  EXPECT_EQ(Byte::EndOfLine, classify("set wifi.pwd ab", '\n', kTyping));
  EXPECT_EQ(Byte::Append, classify("set name a", '\t', kTyping));
}

// An app frame is '<', length low, length high (0). A 13 byte start frame (8 + an
// app name of 5, "mccli") has a CR as its length, so inside the '<' window it
// reads as the end of the line. The zero behind it gives it away.
TEST(SerialCliRouting, AFrameHeaderDoesNotEndAWifiValue) {
  using SerialCliRouting::isFrameHeader;
  using SerialCliRouting::mayBeFrameHeader;
  EXPECT_TRUE(mayBeFrameHeader("set wifi.pwd <"));
  EXPECT_TRUE(mayBeFrameHeader("set wifi.ssid home<"));
  EXPECT_FALSE(mayBeFrameHeader("set wifi.pwd ab"));
  EXPECT_FALSE(mayBeFrameHeader("set name a<"));
  EXPECT_FALSE(mayBeFrameHeader(""));
  EXPECT_TRUE(isFrameHeader("set wifi.pwd <", 0));
  // A password that really ends in '<': nothing, or an LF after the CR, follows.
  EXPECT_FALSE(isFrameHeader("set wifi.pwd ab<", -1));
  EXPECT_FALSE(isFrameHeader("set wifi.pwd ab<", '\n'));
  EXPECT_FALSE(isFrameHeader("set wifi.pwd ab", 0));
}

TEST(SerialCliRouting, DeleteInsideAWifiValueDropsTheLine) {
  EXPECT_EQ(Byte::Reject, classify("set wifi.pwd ab", 0x7F, kTyping));
  EXPECT_EQ(Byte::Reject, classify("set wifi.pwd ab", '\b', kTyping));
  EXPECT_EQ(Byte::Append, classify("set name ab", 0x7F, kTyping));
}

// ---- disconnect reason --------------------------------------------------------

using WifiDisconnectReason::Tracker;

static std::string reasonOf(const Tracker& t, bool connected = false, bool has_ip = false) {
  char buf[64];
  return t.format(connected, has_ip, buf, sizeof(buf)) ? buf : "";
}

static std::string afterDisconnect(uint8_t code) {
  Tracker t;
  t.onDisconnected(code);
  return reasonOf(t);
}

TEST(WifiDisconnectReason, NamesTheCommonReasons) {
  EXPECT_EQ("network not found (201)", afterDisconnect(201));
  EXPECT_EQ("wrong password (15)", afterDisconnect(15));
  EXPECT_EQ("wrong password (204)", afterDisconnect(204));
  EXPECT_EQ("authentication failed, check password (202)", afterDisconnect(202));
  EXPECT_EQ("authentication expired (2)", afterDisconnect(2));
  EXPECT_EQ("association failed (203)", afterDisconnect(203));
  EXPECT_EQ("connection failed (205)", afterDisconnect(205));
  EXPECT_EQ("signal lost (200)", afterDisconnect(200));
}

TEST(WifiDisconnectReason, NamesTheEsp32C6ScanReasons) {
  EXPECT_EQ("network found, security not compatible (210)", afterDisconnect(210));
  EXPECT_EQ("network found, security too weak (211)", afterDisconnect(211));
  EXPECT_EQ("network found, signal too weak (212)", afterDisconnect(212));
}

TEST(WifiDisconnectReason, GivesTheNumberForTheRest) {
  EXPECT_EQ("code 67", afterDisconnect(67));
}

TEST(WifiDisconnectReason, NothingToSayBeforeTheFirstFailure) {
  Tracker t;
  EXPECT_EQ("", reasonOf(t));
  EXPECT_EQ("", reasonOf(t, true, true));
}

// Every retry calls WiFi.disconnect(), which raises ASSOC_LEAVE. It must not
// replace the reason the router gave.
TEST(WifiDisconnectReason, OurOwnDisconnectKeepsTheRealReason) {
  Tracker t;
  t.onDisconnected(201);
  t.onDisconnected(8);
  EXPECT_EQ("network not found (201)", reasonOf(t));
}

TEST(WifiDisconnectReason, AssociatedWithoutAnAddress) {
  Tracker t;
  t.onAssociated();
  EXPECT_EQ("no IP address", reasonOf(t));
  t.onDisconnected(8);
  EXPECT_EQ("no IP address", reasonOf(t));
  EXPECT_EQ("no IP address", reasonOf(t, true, false));
}

TEST(WifiDisconnectReason, ARealReasonWinsOverNoAddress) {
  Tracker t;
  t.onAssociated();
  t.onDisconnected(15);
  EXPECT_EQ("wrong password (15)", reasonOf(t));
}

TEST(WifiDisconnectReason, AWorkingLinkClearsTheReason) {
  Tracker t;
  t.onDisconnected(15);
  t.onAssociated();
  t.onGotIp();
  EXPECT_EQ("", reasonOf(t, true, true));
  t.onDisconnected(8);
  EXPECT_EQ("", reasonOf(t));
}

TEST(WifiDisconnectReason, ReportsEachChangeOnce) {
  Tracker t;
  char buf[64];
  EXPECT_FALSE(t.takeChange(buf, sizeof(buf)));
  t.onDisconnected(201);
  ASSERT_TRUE(t.takeChange(buf, sizeof(buf)));
  EXPECT_STREQ("network not found (201)", buf);
  t.onDisconnected(8);
  t.onDisconnected(201);
  EXPECT_FALSE(t.takeChange(buf, sizeof(buf)));
  t.onDisconnected(15);
  ASSERT_TRUE(t.takeChange(buf, sizeof(buf)));
  EXPECT_STREQ("wrong password (15)", buf);
}

TEST(WifiDisconnectReason, NewCredentialsForgetTheOldReason) {
  Tracker t;
  char buf[64];
  t.onDisconnected(15);
  ASSERT_TRUE(t.takeChange(buf, sizeof(buf)));
  t.reset();
  EXPECT_EQ("", reasonOf(t));
  t.onDisconnected(15);
  EXPECT_TRUE(t.takeChange(buf, sizeof(buf)));
}

// The longest status line has to stay inside one companion text frame
// (MAX_FRAME_SIZE 176 minus a 16 byte header).
TEST(WifiDisconnectReason, LongestStatusLineFitsOneFrame) {
  const std::string ssid(32, 's');
  size_t longest = 0;
  for (int code = 1; code < 256; code++) {
    const std::string r = afterDisconnect((uint8_t)code);
    if (r.size() > longest) longest = r.size();
  }
  const std::string line = "radio_enabled=1 ssid=" + ssid + " connected=1 ip=255.255.255.255 reason=" +
                           std::string(longest, 'r');
  EXPECT_LE(line.size(), 160u);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
