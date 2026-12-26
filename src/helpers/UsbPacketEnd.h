#pragma once

#include <Arduino.h>

// Ends a USB transfer after a full packet, on ESP32 boards whose Serial is the built-in
// USB serial/JTAG port (HWCDC).
//
// A host waits for a packet shorter than 64 bytes before it hands the data over. When the
// last packet of a frame is full, an empty packet has to follow. The Arduino core never
// sends one (2.0.17, hw_cdc_isr_handler), so the frame stayed on the host until the next
// data. The core has no call for it either: write() refuses an empty buffer, and flush()
// blocks and only empties the ring buffer.
//
// USB_PACKET_END is set only for that port. The ESP32-C6 has the same port and core code, but it
// was not built or tested here and is left out. TinyUSB ends its transfers itself, and on a
// UART there is nothing to end. A native test sets it to supply its own port.
#if !defined(USB_PACKET_END) && defined(ESP32) && \
    (CONFIG_IDF_TARGET_ESP32S3 || CONFIG_IDF_TARGET_ESP32C3) && \
    ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
#define USB_PACKET_END 1
#endif

#if USB_PACKET_END

// True for the built-in USB port, false for a UART on the same board.
bool usbNeedsPacketEnd(const Stream& serial);

// Sends the empty packet if everything before it has left, else returns false: try again
// later. Never waits. Call from the loop task, see the .cpp for why.
bool usbTryEndPacket();

// When the FIFO has been read and the ring buffer is empty, the core's interrupt handler
// switches its "FIFO empty" interrupt off. Every write switches it on again. So this
// interrupt off and a free FIFO mean that all data is out and the host has it. It needs
// no lock and no access to the core's ring buffer.
inline bool usbPacketEndDue(bool fifo_empty_irq_on, bool fifo_free) {
  return !fifo_empty_irq_on && fifo_free;
}

#endif
