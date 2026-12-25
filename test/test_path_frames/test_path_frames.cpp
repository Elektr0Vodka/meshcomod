#include <gtest/gtest.h>

#include <cstring>
#include <vector>

// Paths with 1, 2 and 3 byte hashes in companion frames and UI traces. The path
// length byte is encoded (hop count in the low 6 bits, hash size - 1 in the top 2),
// so it must never be used as a byte count.
#include "../../examples/companion_radio/PathFrames.h"

namespace {

const size_t kMaxFrame = 176;  // MAX_FRAME_SIZE
const uint8_t kCode = 0x8D;
const uint8_t kGuard = 0xEE;
const uint8_t kPubKey[6] = {1, 2, 3, 4, 5, 6};

uint8_t enc(uint8_t hash_size, uint8_t hops) { return (uint8_t)(((hash_size - 1) << 6) | hops); }

struct Path {
  uint8_t len;
  uint8_t bytes[256];  // full range of a length byte, so a raw read stays in bounds
  Path(uint8_t hash_size, uint8_t hops, uint8_t first) : len(enc(hash_size, hops)) {
    memset(bytes, kGuard, sizeof(bytes));
    for (int i = 0; i < hash_size * hops && i < MAX_PATH_SIZE; i++) bytes[i] = (uint8_t)(first + i);
  }
};

struct Frame {
  uint8_t buf[600];
  Frame() { memset(buf, kGuard, sizeof(buf)); }
};

class HashSize : public ::testing::TestWithParam<int> {};

TEST_P(HashSize, HopCountIgnoresHashSize) {
  EXPECT_EQ(4, PathFrames::hopCount(enc(GetParam(), 4)));
  EXPECT_EQ(0, PathFrames::hopCount(enc(GetParam(), 0)));
}

TEST_P(HashSize, DiscoveryCarriesBothPaths) {
  const uint8_t sz = GetParam();
  Path out(sz, 4, 0x10), in(sz, 3, 0x80);
  Frame f;
  size_t n = PathFrames::encodeDiscovery(f.buf, kMaxFrame, kCode, kPubKey, out.bytes, out.len, in.bytes, in.len);
  ASSERT_EQ((size_t)(8 + 1 + 4 * sz + 1 + 3 * sz), n);
  EXPECT_EQ(kCode, f.buf[0]);
  EXPECT_EQ(0, f.buf[1]);
  EXPECT_EQ(0, memcmp(&f.buf[2], kPubKey, 6));
  EXPECT_EQ(out.len, f.buf[8]);  // apps get the encoded byte
  EXPECT_EQ(0, memcmp(&f.buf[9], out.bytes, 4 * sz));
  EXPECT_EQ(in.len, f.buf[9 + 4 * sz]);
  EXPECT_EQ(0, memcmp(&f.buf[10 + 4 * sz], in.bytes, 3 * sz));
  EXPECT_EQ(kGuard, f.buf[n]);
}

TEST_P(HashSize, DiscoveryWithoutHopsHasNoPathBytes) {
  Path none(GetParam(), 0, 0);
  Frame f;
  EXPECT_EQ(10u, PathFrames::encodeDiscovery(f.buf, kMaxFrame, kCode, kPubKey, none.bytes, none.len,
                                             none.bytes, none.len));
  EXPECT_EQ(none.len, f.buf[8]);
  EXPECT_EQ(none.len, f.buf[9]);
}

TEST_P(HashSize, LongestPathsFitTheFrame) {
  const uint8_t sz = GetParam();
  const uint8_t hops = sz == 1 ? 63 : MAX_PATH_SIZE / sz;
  Path p(sz, hops, 1);
  Frame f;
  size_t n = PathFrames::encodeDiscovery(f.buf, kMaxFrame, kCode, kPubKey, p.bytes, p.len, p.bytes, p.len);
  EXPECT_EQ((size_t)(10 + 2 * sz * hops), n);
  EXPECT_LE(n, kMaxFrame);
}

TEST_P(HashSize, DiscoveryRefusesFrameThatIsTooLong) {
  const uint8_t sz = GetParam();
  Path out(sz, 4, 0x10), in(sz, 3, 0x80);
  const size_t need = 10 + 7 * sz;
  Frame f;
  EXPECT_EQ(need, PathFrames::encodeDiscovery(f.buf, need, kCode, kPubKey, out.bytes, out.len, in.bytes, in.len));
  for (size_t max_len = 0; max_len < need; max_len++) {
    Frame g;
    EXPECT_EQ(0u, PathFrames::encodeDiscovery(g.buf, max_len, kCode, kPubKey, out.bytes, out.len, in.bytes, in.len));
    EXPECT_EQ(kGuard, g.buf[max_len]) << "wrote past " << max_len;
  }
}

TEST_P(HashSize, AdvertPathReply) {
  const uint8_t sz = GetParam();
  Path p(sz, 5, 0x20);
  const uint32_t ts = 0x11223344;
  Frame f;
  size_t n = PathFrames::encodeAdvertPath(f.buf, kMaxFrame, 22, ts, p.bytes, p.len);
  ASSERT_EQ((size_t)(6 + 5 * sz), n);
  EXPECT_EQ(22, f.buf[0]);
  EXPECT_EQ(0, memcmp(&f.buf[1], &ts, 4));
  EXPECT_EQ(p.len, f.buf[5]);
  EXPECT_EQ(0, memcmp(&f.buf[6], p.bytes, 5 * sz));
  EXPECT_EQ(kGuard, f.buf[n]);
  Frame g;
  EXPECT_EQ(0u, PathFrames::encodeAdvertPath(g.buf, n - 1, 22, ts, p.bytes, p.len));
  EXPECT_EQ(kGuard, g.buf[n - 1]);
}

TEST_P(HashSize, TraceRouteListsEveryHop) {
  const uint8_t sz = GetParam();
  Path p(sz, 4, 0x10);
  uint8_t hops[MAX_PATH_SIZE];
  uint8_t flags = 0xFF;
  uint8_t n = PathFrames::buildTraceRoute(hops, p.bytes, p.len, flags);
  const uint8_t trace_sz = 1 << flags;
  ASSERT_EQ(sz == 1 ? 1 : 2, trace_sz);
  ASSERT_EQ(4 * trace_sz, n);
  for (int h = 0; h < 4; h++) {
    EXPECT_EQ(0, memcmp(&hops[h * trace_sz], &p.bytes[h * sz], trace_sz)) << "hop " << h;
  }
}

TEST_P(HashSize, TraceRouteWithoutHopsIsEmpty) {
  Path none(GetParam(), 0, 0);
  uint8_t hops[MAX_PATH_SIZE];
  uint8_t flags;
  EXPECT_EQ(0, PathFrames::buildTraceRoute(hops, none.bytes, none.len, flags));
}

TEST_P(HashSize, LongestTraceRouteStaysInTheBuffer) {
  const uint8_t sz = GetParam();
  const uint8_t max_hops = sz == 1 ? 63 : MAX_PATH_SIZE / sz;  // 63, 32 and 21
  Path p(sz, max_hops, 1);
  uint8_t dest[MAX_PATH_SIZE + 1];
  memset(dest, kGuard, sizeof(dest));
  uint8_t flags;
  uint8_t n = PathFrames::buildTraceRoute(dest, p.bytes, p.len, flags);
  const uint8_t trace_sz = PathFrames::traceHashSize(flags);
  EXPECT_EQ(max_hops * trace_sz, n);
  EXPECT_LE(n, MAX_PATH_SIZE);
  EXPECT_EQ(0, memcmp(&dest[(max_hops - 1) * trace_sz], &p.bytes[(max_hops - 1) * sz], trace_sz));
  EXPECT_EQ(kGuard, dest[n]);
  EXPECT_EQ(kGuard, dest[MAX_PATH_SIZE]);
}

// The offset has to match what Packet writes, on every route type.
TEST_P(HashSize, PayloadOffsetMatchesPacket) {
  Path p(GetParam(), 4, 0x10);
  const uint8_t payload[] = {0xA1, 0xA2, 0xA3};
  for (uint8_t route = 0; route <= PH_ROUTE_MASK; route++) {
    mesh::Packet pkt;
    pkt.header = (PAYLOAD_TYPE_GRP_TXT << PH_TYPE_SHIFT) | route;
    pkt.transport_codes[0] = 0x0201;
    pkt.transport_codes[1] = 0;
    pkt.path_len = mesh::Packet::copyPath(pkt.path, p.bytes, p.len);
    memcpy(pkt.payload, payload, sizeof(payload));
    pkt.payload_len = sizeof(payload);
    uint8_t raw[256];
    const int len = pkt.writeTo(raw);
    ASSERT_EQ(len - (int)sizeof(payload), PathFrames::payloadOffset(raw, len)) << "route " << (int)route;
    for (int cut = 0; cut <= len - (int)sizeof(payload); cut++) {
      EXPECT_EQ(-1, PathFrames::payloadOffset(raw, cut)) << "route " << (int)route << " cut " << cut;
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Sizes, HashSize, ::testing::Values(1, 2, 3));

TEST(PathFrames, InvalidEncodingsAreRefused) {
  // reserved 4-byte size, 33 hops of 2, 22 hops of 3, and the "unknown path" marker
  const uint8_t bad[] = {0xC0, 0xC1, enc(2, 33), enc(3, 22), 0xFF};
  Path ok(1, 2, 1);
  uint8_t bytes[256] = {0};
  for (uint8_t len : bad) {
    Frame f;
    uint8_t flags;
    uint8_t hops[MAX_PATH_SIZE];
    EXPECT_EQ(0u, PathFrames::encodeDiscovery(f.buf, kMaxFrame, kCode, kPubKey, bytes, len, ok.bytes, ok.len));
    EXPECT_EQ(0u, PathFrames::encodeDiscovery(f.buf, kMaxFrame, kCode, kPubKey, ok.bytes, ok.len, bytes, len));
    EXPECT_EQ(0u, PathFrames::encodeAdvertPath(f.buf, kMaxFrame, 22, 0, bytes, len));
    EXPECT_EQ(0, PathFrames::buildTraceRoute(hops, bytes, len, flags));
  }
}

// The node compares 1 << flags bytes, so the ping has to send exactly that many.
TEST(PathFrames, PingSendsTheBytesItsFlagsAnnounce) {
  EXPECT_EQ(0, PathFrames::pingTraceFlags(0));
  EXPECT_EQ(1, PathFrames::traceHashSize(PathFrames::pingTraceFlags(0)));
  EXPECT_EQ(1, PathFrames::pingTraceFlags(1));
  EXPECT_EQ(2, PathFrames::traceHashSize(PathFrames::pingTraceFlags(1)));
  EXPECT_EQ(2, PathFrames::pingTraceFlags(2));
  EXPECT_EQ(4, PathFrames::traceHashSize(PathFrames::pingTraceFlags(2)));
  EXPECT_EQ(0, PathFrames::pingTraceFlags(3));  // unknown mode
}

TEST(PathFrames, PayloadOffsetIgnoresVersionBits) {
  const uint8_t raw[] = {0xC0 | (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD, 1, 0x10, 0xA1, 0xA2, 0xA3, 0xA4};
  EXPECT_EQ(3, PathFrames::payloadOffset(raw, sizeof(raw)));
}

TEST(PathFrames, PayloadOffsetRefusesBadPathEncoding) {
  uint8_t raw[200] = {(PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD};
  for (uint8_t len : {(uint8_t)0xC1, enc(2, 33), enc(3, 22)}) {
    raw[1] = len;
    EXPECT_EQ(-1, PathFrames::payloadOffset(raw, sizeof(raw)));
  }
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
