#include "UsbPacketEnd.h"

#if USB_PACKET_END

#include <hal/usb_serial_jtag_ll.h>

bool usbNeedsPacketEnd(const Stream& serial) {
  return &serial == static_cast<const Stream*>(&Serial);
}

// The check and the send must not be split by the core's interrupt handler: it could fill
// the FIFO in between, and "write done" on a half filled FIFO loses the rest. The handler
// runs on the core that called Serial.begin(). That is the loop task in setup(), so masking
// interrupts on this core keeps it out. A write from a task on the other core only fills
// the ring buffer meanwhile, and goes out after the empty packet.
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

bool usbTryEndPacket() {
  portENTER_CRITICAL(&s_mux);
  const bool irq_on = usb_serial_jtag_ll_get_intr_ena_status() & USB_SERIAL_JTAG_INTR_SERIAL_IN_EMPTY;
  const bool due = usbPacketEndDue(irq_on, usb_serial_jtag_ll_txfifo_writable());
  if (due) usb_serial_jtag_ll_txfifo_flush();   // "write done" on an empty FIFO: an empty packet
  portEXIT_CRITICAL(&s_mux);
  return due;
}

#endif
