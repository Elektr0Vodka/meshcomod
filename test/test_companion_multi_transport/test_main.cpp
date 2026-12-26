// The real MultiTransportCompanionInterface of a web build, without Bluetooth, on fake sockets (test/mocks/WiFi.h).
// All fake sockets share one listen queue, so only the WebSocket server is started.

#include <gtest/gtest.h>
#include <Arduino.h>
#include <stdio.h>
#include <string>

static struct {
  void printf(const char*, ...) {}
} Serial;
static struct {
  unsigned getFreeHeap() { return 0; }
  unsigned getMaxAllocHeap() { return 0; }
} ESP;

#define WITH_COMPANION_WEB 1
#include "../../src/helpers/CompanionOtaLine.h"
#include "../../src/helpers/ArduinoSerialInterface.cpp"
#include "../../src/helpers/esp32/TCPCompanionServer.cpp"
#include "../../src/helpers/esp32/WebSocketCompanionServer.cpp"
#include "../../src/helpers/esp32/MultiTransportCompanionInterface.cpp"

using Socket = std::shared_ptr<FakeSocket>;
using std::string;

static const string KEY = "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n";
static const string OTHER_CLIENT = "GET / HTTP/1.1\r\nHost: radio:8765\r\n" + KEY + "\r\n";
static const string BROWSER = "GET /companion?t=0123456789abcdef0123456789abcdef HTTP/1.1\r\nHost: radio:8765\r\n"
                              "Origin: http://radio\r\n" + KEY + "Sec-WebSocket-Protocol: meshcore-companion-v1\r\n\r\n";
static const int WS0 = REPLY_TARGET_WS_0, WEB0 = REPLY_TARGET_WS_0 + WS_COMPANION_MAX_CLIENTS, WEB1 = WEB0 + 1;

// A short binary message, as a client sends it and as the server does.
static string masked(const string& payload) {
  return string{(char)0x82, (char)(0x80 | payload.size()), 0, 0, 0, 0} + payload;
}
static string sent(const string& payload) { return string{(char)0x82, (char)payload.size()} + payload; }

struct OpenGate : WebSocketBrowserGate {
  bool admit(const WsRequest&, uint32_t) override { return true; }
  bool revoked(uint32_t) override { return false; }
  void closed(uint32_t) override {}
};

struct MultiTransportTest : ::testing::Test {
  OpenGate gate;
  Stream usb;
  MultiTransportCompanionInterface serial;

  void SetUp() override {
    errno = 0;
    g_mock_millis = 100000;
    FakeSocket::listenQueue().clear();
    serial.begin(usb, 0, 8765);
    serial.setBroadcastResponses(true);
    serial.setBrowserGate(&gate);
    serial.enable();
    serial.startTcpServer(true);
  }
  string pass() {
    uint8_t buf[MAX_FRAME_SIZE];
    const size_t len = serial.checkRecvFrame(buf);
    return string((const char*)buf, len);
  }
  Socket connect(const string& request) {
    static int next_fd = 3;
    Socket s = std::make_shared<FakeSocket>();
    s->in = request;
    FakeSocket::byFd()[next_fd] = s;
    FakeSocket::listenQueue().push_back(next_fd++);
    pass();
    EXPECT_EQ(0u, s->out.find("HTTP/1.1 101 "));
    s->out.clear();
    return s;
  }
  size_t broadcast(const string& frame) {
    return serial.writeFrameToAll((const uint8_t*)frame.data(), frame.size());
  }
  string idOf(int target) {
    char id[32];
    serial.setReplyTarget(target);
    serial.getCurrentClientId(id, sizeof(id));
    return id;
  }
};

TEST_F(MultiTransportTest, KnowsItsBrowsers) {
  Socket other = connect(OTHER_CLIENT), web = connect(BROWSER);
  EXPECT_FALSE(serial.isBrowserTarget(REPLY_TARGET_USB));
  EXPECT_FALSE(serial.isBrowserTarget(WS0));
  EXPECT_TRUE(serial.isBrowserTarget(WEB0));
  web->in = masked("hi");
  EXPECT_EQ("hi", pass());
  EXPECT_EQ(WEB0, serial.getReplyTarget());
  serial.setCurrentClientId("same");
  other->in = masked(string("<\x02\0hi", 5));
  EXPECT_EQ("hi", pass());
  EXPECT_EQ(WS0, serial.getReplyTarget());
  serial.setCurrentClientId("same");
  EXPECT_TRUE(serial.isBrowserClientId(idOf(WEB0).c_str()));
  EXPECT_TRUE(serial.isClientIdConnected(idOf(WEB0).c_str()));
  EXPECT_FALSE(serial.isBrowserClientId(idOf(WS0).c_str()));
  EXPECT_EQ("same", idOf(WS0));
}

TEST_F(MultiTransportTest, ABrowserGetsNoLiveCopyOfAMessage) {
  Socket other = connect(OTHER_CLIENT), web = connect(BROWSER);
  for (const char* message : {"\x07m", "\x08m", "\x10m", "\x11m", "\x1Bm"}) {
    EXPECT_EQ(2u, broadcast(message));
    pass();
    EXPECT_EQ(sent(message), other->out);
    EXPECT_EQ("", web->out);
    EXPECT_TRUE(serial.gotLastBroadcast("ws0", true));
    EXPECT_FALSE(serial.gotLastBroadcast(idOf(WEB0).c_str(), true));
    other->out.clear();
  }
  const uint8_t waiting[] = {0x83};
  EXPECT_EQ(1u, serial.writeSmallPushToAll(waiting, 1));
  pass();
  EXPECT_EQ(sent("\x83"), web->out);
}

TEST_F(MultiTransportTest, AReplyToABrowserMayBeAMessage) {
  Socket web = connect(BROWSER);
  serial.setReplyTarget(WEB0);
  EXPECT_EQ(2u, serial.writeFrame((const uint8_t*)"\x10m", 2));
  pass();
  EXPECT_EQ(sent("\x10m"), web->out);
}

TEST_F(MultiTransportTest, ABrowserIsBusyWithAHalfFullQueue) {
  Socket web = connect(BROWSER);
  serial.setReplyTarget(WEB0);
  web->room = 0;
  for (int i = 0; i < 5; i++) {
    EXPECT_FALSE(serial.isWriteBusyFor(WEB0)) << i;
    serial.writeFrame((const uint8_t*)"a", 1);
  }
  EXPECT_TRUE(serial.isWriteBusyFor(WEB0));
  EXPECT_FALSE(serial.isWriteBusyFor(WEB1));
}

TEST_F(MultiTransportTest, TheTicketRuleReachesTheServer) {
  Socket other = connect(OTHER_CLIENT), web = connect(BROWSER);
  serial.setRequireTicket(true);
  EXPECT_TRUE(other->closed);
  EXPECT_FALSE(web->closed);
}

// --- HTTP OTA ---

static const string NOTICE = sent(string("\x8C\0\0\0\0\0", 6) + "OTA: started by another client");

TEST(CompanionOtaLine, IsCutAtTheEndOfAFrame) {
  uint8_t frame[MAX_FRAME_SIZE];
  EXPECT_EQ((size_t)MAX_FRAME_SIZE, companionOtaLineFrame(string(300, 'x').c_str(), frame));
  EXPECT_EQ('x', frame[MAX_FRAME_SIZE - 1]);
  EXPECT_EQ(6u, companionOtaLineFrame("", frame));
}

TEST(CompanionOtaLine, AResponseFromTheMeshCannotLookLikeOne) {
  const auto passes = [](const string& data) {
    return mayForwardResponse((const uint8_t*)data.data(), data.size());
  };
  EXPECT_FALSE(passes(string("\0\0\0\0", 4) + "OTA: rebooting"));
  EXPECT_FALSE(passes(string("\0\0\0\0", 4)));
  for (size_t len = 0; len < 4; len++) EXPECT_FALSE(passes(string(len, '\x01'))) << len;   // no whole tag
  // Any other tag passes, with or without data.
  EXPECT_TRUE(passes("\x01\x02\x03\x04"));
  for (int i = 0; i < 4; i++) {
    string data(20, '\0');
    data[i] = '\x80';
    EXPECT_TRUE(passes(data)) << i;
  }
}

TEST_F(MultiTransportTest, BrowsersHearOfAnOtaBeforeTheyAreClosed) {
  Socket other = connect(OTHER_CLIENT), a = connect(BROWSER), b = connect(BROWSER);
  serial.setReplyTarget(WEB0);
  serial.writeFrame((const uint8_t*)"first", 5);   // still in the queue
  serial.setReplyTarget(0);                        // a TCP client starts it, so the WebSocket server stops
  serial.prepareForHttpOta();
  EXPECT_EQ(sent("first") + NOTICE, a->out);
  EXPECT_EQ(NOTICE, b->out);
  EXPECT_EQ("", other->out);
  EXPECT_TRUE(a->closed && b->closed && other->closed);
  EXPECT_EQ(0, serial.getReplyTarget());
}

TEST_F(MultiTransportTest, TheBrowserThatStartsAnOtaGetsNoNotice) {
  Socket a = connect(BROWSER), b = connect(BROWSER);
  serial.setReplyTarget(WEB1);
  serial.prepareForHttpOta();
  EXPECT_EQ(NOTICE, a->out);
  EXPECT_EQ("", b->out);
  EXPECT_FALSE(a->closed || b->closed);
  EXPECT_EQ(WEB1, serial.getReplyTarget());
}

TEST_F(MultiTransportTest, ASlowBrowserHardlyDelaysAnOta) {
  Socket a = connect(BROWSER), b = connect(BROWSER);
  a->room = 0;
  serial.setReplyTarget(0);
  const uint32_t started = g_mock_millis;
  serial.prepareForHttpOta();
  EXPECT_LE(g_mock_millis - started, 120u);
  EXPECT_EQ(NOTICE, b->out);
}

// Stands in for the web login on port 80.
static struct {
  Socket browser, other;
  int suspended, resumed;
  string browser_got;
  bool others_closed;
} g_web;

TEST_F(MultiTransportTest, AnOtaClosesTheWebLoginLast) {
  g_web = {connect(BROWSER), connect(OTHER_CLIENT), 0, 0, "", false};
  serial.setHttpOtaHooks([] {
    g_web.suspended++;
    g_web.browser_got = g_web.browser->out;
    g_web.others_closed = g_web.browser->closed && g_web.other->closed;
  }, [] { g_web.resumed++; });
  serial.setReplyTarget(0);
  serial.prepareForHttpOta();
  EXPECT_EQ(1, g_web.suspended);
  EXPECT_EQ(NOTICE, g_web.browser_got);
  EXPECT_TRUE(g_web.others_closed);
  EXPECT_EQ(0, g_web.resumed);
  serial.restoreAfterHttpOta();
  EXPECT_EQ(1, g_web.resumed);
  EXPECT_EQ(1, g_web.suspended);
  g_web = {};
}

// The core looks at errno after a recv() that does not always set it, so it can hold the error of a dead browser.
TEST(TCPCompanionServer, AnErrorOfAnotherSocketDoesNotEndAClient) {
  FakeSocket::listenQueue().clear();
  Socket s = std::make_shared<FakeSocket>();
  s->in = string("<\x02\0hi<\x02\0ho", 10);
  FakeSocket::byFd()[1000] = s;
  FakeSocket::listenQueue().push_back(1000);
  TCPCompanionServer tcp;
  tcp.begin(5000);
  uint8_t buf[MAX_FRAME_SIZE];
  int from = -1;
  for (const char* want : {"hi", "ho"}) {
    errno = ENOTCONN;
    ASSERT_EQ(2u, tcp.pollRecvFrame(buf, &from));
    EXPECT_EQ(want, string((const char*)buf, 2));
    s->in += "<";   // data waits, so errno stays as it is
    errno = ENOTCONN;
    EXPECT_TRUE(tcp.isClientConnected(0));
    errno = ENOTCONN;
    EXPECT_EQ(1, tcp.connectedCount());
    errno = ENOTCONN;
    EXPECT_EQ(1u, tcp.writeToClient(0, buf, 1));
    s->in.pop_back();
  }
  s->in.clear();
  s->gone = true;
  tcp.pollRecvFrame(buf, &from);
  EXPECT_TRUE(s->closed);
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
