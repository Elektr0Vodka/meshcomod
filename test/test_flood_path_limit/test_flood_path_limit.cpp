#include <gtest/gtest.h>
#include <cstring>

#include "Dispatcher.cpp"
#include "Mesh.cpp"

namespace mesh {
Identity::Identity() { memset(pub_key, 0, sizeof(pub_key)); }
bool Identity::verify(const uint8_t*, const uint8_t*, int) const { return true; }
LocalIdentity::LocalIdentity() : Identity() { memset(prv_key, 0, sizeof(prv_key)); }
void LocalIdentity::sign(uint8_t* sig, const uint8_t*, int) const { memset(sig, 0, SIGNATURE_SIZE); }
void LocalIdentity::calcSharedSecret(uint8_t* secret, const uint8_t*) const { memset(secret, 0, PUB_KEY_SIZE); }
}  // namespace mesh

namespace {

class DummyRadio : public mesh::Radio {
public:
  int recvRaw(uint8_t*, int) override { return 0; }
  uint32_t getEstAirtimeFor(int) override { return 10; }
  float packetScore(float, int) override { return 1.0f; }
  bool startSendRaw(const uint8_t*, int) override { return true; }
  bool isSendComplete() override { return true; }
  void onSendFinished() override {}
  bool isInRecvMode() const override { return true; }
};

class DummyMillisecondClock : public mesh::MillisecondClock {
public:
  unsigned long getMillis() override { return 1000; }
};

class DummyRNG : public mesh::RNG {
public:
  void random(uint8_t* dest, size_t len) override { memset(dest, 0x42, len); }
};

class DummyRTCClock : public mesh::RTCClock {
public:
  uint32_t getCurrentTime() override { return 1700000000; }
  void setCurrentTime(uint32_t) override {}
};

class DummyPacketManager : public mesh::PacketManager {
public:
  mesh::Packet* allocNew() override { return nullptr; }
  void free(mesh::Packet*) override {}
  void queueOutbound(mesh::Packet*, uint8_t, uint32_t) override {}
  mesh::Packet* getNextOutbound(uint32_t) override { return nullptr; }
  int getOutboundCount(uint32_t) const override { return 0; }
  int getOutboundTotal() const override { return 0; }
  int getFreeCount() const override { return 16; }
  mesh::Packet* getOutboundByIdx(int) override { return nullptr; }
  mesh::Packet* removeOutboundByIdx(int) override { return nullptr; }
  void queueInbound(mesh::Packet*, uint32_t) override {}
  mesh::Packet* getNextInbound(uint32_t) override { return nullptr; }
};

class DummyMeshTables : public mesh::MeshTables {
public:
  bool wasSeen(const mesh::Packet*) override { return false; }
  void markSeen(const mesh::Packet*) override {}
  void clear(const mesh::Packet*) override {}
};

class ForwardingMesh : public mesh::Mesh {
public:
  ForwardingMesh(mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng,
                 mesh::RTCClock& rtc, mesh::PacketManager& mgr, mesh::MeshTables& tables)
      : mesh::Mesh(radio, ms, rng, rtc, mgr, tables) {}
  bool allowPacketForward(const mesh::Packet*) override { return true; }
  using mesh::Mesh::onRecvPacket;
};

struct MeshFixture {
  DummyRadio radio;
  DummyMillisecondClock ms;
  DummyRNG rng;
  DummyRTCClock rtc;
  DummyPacketManager mgr;
  DummyMeshTables tables;
  ForwardingMesh node{radio, ms, rng, rtc, mgr, tables};
};

mesh::Packet makeFloodAck(uint8_t hash_size, uint8_t hops) {
  mesh::Packet pkt;
  pkt.header = ROUTE_TYPE_FLOOD | (PAYLOAD_TYPE_ACK << PH_TYPE_SHIFT);
  pkt.setPathHashSizeAndCount(hash_size, hops);
  memset(pkt.path, 0, sizeof(pkt.path));
  memset(pkt.payload, 0x11, 4);
  pkt.payload_len = 4;
  return pkt;
}

}  // namespace

TEST(FloodPathLimit, OneByteHashIsForwardedUpToTheLastCountThatFits) {
  MeshFixture fx;
  fx.node.self_id.pub_key[0] = 0x42;
  auto pkt = makeFloodAck(1, 62);
  EXPECT_NE((mesh::DispatcherAction)ACTION_RELEASE, fx.node.onRecvPacket(&pkt));
  EXPECT_EQ(63, pkt.getPathHashCount());
  EXPECT_EQ(1, pkt.getPathHashSize());
  EXPECT_EQ(0x42, pkt.path[62]);
}

TEST(FloodPathLimit, OneByteHashIsNotForwardedAt63Hops) {
  MeshFixture fx;
  auto pkt = makeFloodAck(1, 63);
  EXPECT_EQ((mesh::DispatcherAction)ACTION_RELEASE, fx.node.onRecvPacket(&pkt));
  EXPECT_EQ(63, pkt.getPathHashCount());   // the 6-bit count must not spill into the hash size bits
  EXPECT_EQ(1, pkt.getPathHashSize());
}

TEST(FloodPathLimit, TwoByteHashStopsAtTheByteLimit) {
  MeshFixture fx;
  auto ok = makeFloodAck(2, 31);
  EXPECT_NE((mesh::DispatcherAction)ACTION_RELEASE, fx.node.onRecvPacket(&ok));
  EXPECT_EQ(32, ok.getPathHashCount());

  auto full = makeFloodAck(2, 32);
  EXPECT_EQ((mesh::DispatcherAction)ACTION_RELEASE, fx.node.onRecvPacket(&full));
  EXPECT_EQ(32, full.getPathHashCount());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
