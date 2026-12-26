#include <gtest/gtest.h>

#include <deque>
#include <vector>

// Runs the real ArduinoSerialInterface against a model of the ESP32-S3 USB serial/JTAG
// port: the interrupt handler of Arduino core 2.0.17 and a host that hands data over only
// after a packet shorter than 64 bytes.
#define USB_PACKET_END 1
#include "../../src/helpers/UsbPacketEnd.h"
#include "../../src/helpers/ArduinoSerialInterface.cpp"

namespace {

using Bytes = std::vector<uint8_t>;

class FakeUsb : public Stream {
  std::deque<uint8_t> _ring;
  Bytes _fifo;
  bool _fifo_free = true;     // false from "write done" until the host has read
  bool _irq_on = true;
  bool _irq_raw = true;
  Bytes _transfer;            // at the host, waiting for a short packet
  std::deque<uint8_t> _rx;

  void commit() { _fifo_free = false; }

  void isr() {                // hw_cdc_isr_handler, the FIFO empty part
    if (!_irq_on || !_irq_raw) return;
    if (!_fifo_free) { _irq_raw = false; return; }
    _irq_on = false;
    if (_ring.empty()) return;
    _irq_raw = false;
    while (!_ring.empty() && _fifo.size() < 64) {
      _fifo.push_back(_ring.front());
      _ring.pop_front();
    }
    commit();
    _irq_on = true;
  }

public:
  bool is_usb = true;
  int polls_after_write = 0;  // how often the host reads between two writes
  Bytes delivered;            // what the program on the host sees
  int empty_packets = 0;
  int tries = 0;

  using Print::write;
  size_t write(const uint8_t* data, size_t len) override {   // HWCDC::write
    _ring.insert(_ring.end(), data, data + len);
    if (_fifo_free) commit();
    _irq_on = true;
    isr();
    for (int i = 0; i < polls_after_write; i++) hostReads();
    return len;
  }
  int available() override { return (int)_rx.size(); }
  int read() override {
    int c = _rx.front();
    _rx.pop_front();
    return c;
  }

  void hostReads() {
    if (_fifo_free) return;
    if (_fifo.empty()) empty_packets++;
    _transfer.insert(_transfer.end(), _fifo.begin(), _fifo.end());
    if (_fifo.size() < 64) {
      delivered.insert(delivered.end(), _transfer.begin(), _transfer.end());
      _transfer.clear();
    }
    _fifo.clear();
    _fifo_free = true;
    _irq_raw = true;
    isr();
  }
  void hostReadsAll() { for (int i = 0; i < 20; i++) hostReads(); }

  void hostSends(const Bytes& data) { _rx.insert(_rx.end(), data.begin(), data.end()); }

  bool tryEndPacket() {
    tries++;
    if (!usbPacketEndDue(_irq_on, _fifo_free)) return false;
    EXPECT_TRUE(_ring.empty());   // nothing may be overtaken or cut in two
    EXPECT_TRUE(_fifo.empty());
    commit();
    return true;
  }
};

FakeUsb* g_usb = nullptr;

struct Port {
  FakeUsb usb;
  ArduinoSerialInterface serial;
  uint8_t rx[MAX_FRAME_SIZE];

  explicit Port(bool is_usb = true) {
    g_usb = &usb;
    usb.is_usb = is_usb;
    serial.begin(usb);
    serial.enable();
    usb.hostReadsAll();
  }
  void clientSpeaks() {
    usb.hostSends({'<', 1, 0, 0x16});
    EXPECT_EQ(1u, serial.checkRecvFrame(rx));
  }
  void loop() { EXPECT_EQ(0u, serial.checkRecvFrame(rx)); }
};

Bytes payload(size_t len) {
  Bytes p(len);
  for (size_t i = 0; i < len; i++) p[i] = (uint8_t)(i * 7 + len);
  return p;
}

void addFrame(Bytes& to, const Bytes& p) {
  to.push_back('>');
  to.push_back((uint8_t)(p.size() & 0xFF));
  to.push_back((uint8_t)(p.size() >> 8));
  to.insert(to.end(), p.begin(), p.end());
}

}  // namespace

bool usbNeedsPacketEnd(const Stream& serial) { return static_cast<const FakeUsb&>(serial).is_usb; }
bool usbTryEndPacket() { return g_usb->tryEndPacket(); }

TEST(UsbPacketEnd, SelfInfoOf64BytesArrivesWithoutTheNextReply) {
  Port port;
  port.clientSpeaks();
  port.usb.polls_after_write = 2;   // the header leaves in a packet of its own
  const Bytes p = payload(64);
  port.serial.writeFrame(p.data(), p.size());
  port.usb.hostReadsAll();
  EXPECT_EQ(3u, port.usb.delivered.size());   // the stall as measured on the board

  port.loop();
  port.usb.hostReadsAll();
  Bytes want;
  addFrame(want, p);
  EXPECT_EQ(want, port.usb.delivered);
}

TEST(UsbPacketEnd, EveryFrameSizeArrivesUnchanged) {
  for (int polls = 0; polls <= 4; polls++) {
    for (size_t len = 1; len <= MAX_FRAME_SIZE; len++) {
      Port port;
      port.clientSpeaks();
      port.usb.polls_after_write = polls;
      const Bytes p = payload(len);
      EXPECT_EQ(len, port.serial.writeFrame(p.data(), len));
      for (int i = 0; i < 10; i++) { port.loop(); port.usb.hostReads(); }
      Bytes want;
      addFrame(want, p);
      ASSERT_EQ(want, port.usb.delivered) << "len " << len << " polls " << polls;
    }
  }
}

TEST(UsbPacketEnd, FramesInARowStayInOrder) {
  Port port;
  port.clientSpeaks();
  port.usb.polls_after_write = 1;
  Bytes want;
  for (size_t len : {61, 64, 125, 128, 1}) {
    const Bytes p = payload(len);
    port.serial.writeFrame(p.data(), len);
    port.loop();
    addFrame(want, p);
  }
  for (int i = 0; i < 20; i++) { port.loop(); port.usb.hostReads(); }
  EXPECT_EQ(want, port.usb.delivered);
}

TEST(UsbPacketEnd, WaitsForAHostThatDoesNotReadAndIsNotLost) {
  Port port;
  port.clientSpeaks();
  port.usb.polls_after_write = 2;
  const Bytes p = payload(64);
  port.serial.writeFrame(p.data(), p.size());
  for (int i = 0; i < 1000; i++) port.loop();   // host has not read the last packet yet
  EXPECT_EQ(3u, port.usb.delivered.size());

  for (int i = 0; i < 5; i++) { port.usb.hostReads(); port.loop(); }
  EXPECT_EQ(67u, port.usb.delivered.size());
}

TEST(UsbPacketEnd, SendsNothingMoreWhenIdle) {
  Port port;
  port.clientSpeaks();
  const Bytes p = payload(64);
  port.serial.writeFrame(p.data(), p.size());
  for (int i = 0; i < 10; i++) { port.loop(); port.usb.hostReads(); }
  const int packets = port.usb.empty_packets, tries = port.usb.tries;
  EXPECT_GT(tries, 0);
  for (int i = 0; i < 100; i++) { port.loop(); port.usb.hostReads(); }
  EXPECT_EQ(packets, port.usb.empty_packets);
  EXPECT_EQ(tries, port.usb.tries);
}

TEST(UsbPacketEnd, LeavesAnotherSerialPortAlone) {
  Port port(false);
  port.clientSpeaks();
  const Bytes p = payload(64);
  port.serial.writeFrame(p.data(), p.size());
  for (int i = 0; i < 10; i++) port.loop();
  EXPECT_EQ(0, port.usb.tries);
}

TEST(UsbPacketEnd, NothingBeforeAClientHasSpoken) {
  Port port;
  const Bytes p = payload(64);
  EXPECT_EQ(0u, port.serial.writeFrame(p.data(), p.size()));
  for (int i = 0; i < 10; i++) port.loop();
  EXPECT_EQ(0, port.usb.tries);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
