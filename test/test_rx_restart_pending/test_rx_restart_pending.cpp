#include <gtest/gtest.h>
#include <cstring>

#include "Dispatcher.cpp"

namespace {

enum class State { Idle, Rx, Tx };

// Follows the RadioLibWrapper states: recvRaw() restarts Rx, a retune drops to idle.
class FakeRadio : public mesh::Radio {
public:
  State state = State::Idle;
  bool rx_works = true;
  bool tx_works = true;
  bool tx_done = false;

  void retune() { state = State::Idle; tx_done = false; }

  int recvRaw(uint8_t*, int) override {
    if (state != State::Rx && rx_works) state = State::Rx;
    return 0;
  }
  uint32_t getEstAirtimeFor(int) override { return 100; }
  float packetScore(float, int) override { return 1.0f; }
  bool startSendRaw(const uint8_t*, int) override {
    state = tx_works ? State::Tx : State::Idle;
    return tx_works;
  }
  bool isSendComplete() override { return state == State::Tx && tx_done; }
  void onSendFinished() override { state = State::Idle; tx_done = false; }
  bool isInRecvMode() const override { return state == State::Rx; }
  bool isIdle() const override { return state == State::Idle; }
};

class FakeClock : public mesh::MillisecondClock {
public:
  unsigned long now = 1000;
  unsigned long getMillis() override { return now; }
};

// Holds at most one outbound packet.
class OnePacketManager : public mesh::PacketManager {
public:
  mesh::Packet* queued = nullptr;
  mesh::Packet* allocNew() override { return nullptr; }
  void free(mesh::Packet*) override {}
  void queueOutbound(mesh::Packet* p, uint8_t, uint32_t) override { queued = p; }
  mesh::Packet* getNextOutbound(uint32_t) override { auto p = queued; queued = nullptr; return p; }
  int getOutboundCount(uint32_t) const override { return queued ? 1 : 0; }
  int getOutboundTotal() const override { return queued ? 1 : 0; }
  int getFreeCount() const override { return 16; }
  mesh::Packet* getOutboundByIdx(int) override { return nullptr; }
  mesh::Packet* removeOutboundByIdx(int) override { return nullptr; }
  void queueInbound(mesh::Packet*, uint32_t) override {}
  mesh::Packet* getNextInbound(uint32_t) override { return nullptr; }
};

class TestDispatcher : public mesh::Dispatcher {
public:
  TestDispatcher(mesh::Radio& r, mesh::MillisecondClock& ms, mesh::PacketManager& mgr) : Dispatcher(r, ms, mgr) {}
  mesh::DispatcherAction onRecvPacket(mesh::Packet*) override { return ACTION_RELEASE; }
};

struct Fixture {
  FakeRadio radio;
  FakeClock clock;
  OnePacketManager mgr;
  TestDispatcher node{radio, clock, mgr};
  mesh::Packet pkt;

  Fixture() {
    pkt.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
    pkt.path_len = 0;
    memset(pkt.payload, 0x11, 4);
    pkt.payload_len = 4;
    node.begin();
    pass();   // first pass starts Rx
  }
  void pass(unsigned long ms = 10) { clock.now += ms; node.loop(); }
};

}  // namespace

TEST(RxRestartPending, SleepIsAllowedWhileReceiving) {
  Fixture fx;
  ASSERT_TRUE(fx.radio.isInRecvMode());
  EXPECT_FALSE(fx.node.isRxRestartPending());
}

TEST(RxRestartPending, RetuneAfterTheLoopKeepsTheNodeAwakeForOnePass) {
  Fixture fx;
  fx.radio.retune();
  EXPECT_TRUE(fx.node.isRxRestartPending());
  fx.pass();
  EXPECT_TRUE(fx.radio.isInRecvMode());
  EXPECT_FALSE(fx.node.isRxRestartPending());
}

TEST(RxRestartPending, SleepIsAllowedDuringATransmit) {
  Fixture fx;
  fx.mgr.queued = &fx.pkt;
  fx.pass();
  ASSERT_EQ(State::Tx, fx.radio.state);
  EXPECT_FALSE(fx.node.isRxRestartPending());
}

TEST(RxRestartPending, RetuneDuringATransmitKeepsTheNodeAwakeUntilRxIsBack) {
  Fixture fx;
  fx.mgr.queued = &fx.pkt;
  fx.pass();
  ASSERT_EQ(State::Tx, fx.radio.state);

  fx.radio.retune();   // aborts the transmit, the dispatcher still waits for it
  fx.pass();
  EXPECT_FALSE(fx.radio.isInRecvMode());
  EXPECT_TRUE(fx.node.isRxRestartPending());

  fx.pass(200);        // the transmit times out and Rx restarts
  EXPECT_TRUE(fx.radio.isInRecvMode());
  EXPECT_FALSE(fx.node.isRxRestartPending());
}

TEST(RxRestartPending, FailedTransmitStartKeepsTheNodeAwake) {
  Fixture fx;
  fx.radio.tx_works = false;
  fx.mgr.queued = &fx.pkt;
  fx.pass();
  ASSERT_EQ(State::Idle, fx.radio.state);
  EXPECT_TRUE(fx.node.isRxRestartPending());
  fx.pass();
  EXPECT_FALSE(fx.node.isRxRestartPending());
}

TEST(RxRestartPending, DeadRadioStopsKeepingTheNodeAwakeAndRecovers) {
  Fixture fx;
  fx.radio.rx_works = false;
  fx.radio.retune();
  fx.pass();
  EXPECT_TRUE(fx.node.isRxRestartPending());
  fx.pass(8001);
  EXPECT_FALSE(fx.node.isRxRestartPending());

  fx.radio.rx_works = true;   // the retry after a wake up works again
  fx.pass(30000);
  EXPECT_TRUE(fx.radio.isInRecvMode());
  fx.pass();
  fx.radio.retune();
  EXPECT_TRUE(fx.node.isRxRestartPending());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
