#pragma once

#include "../BaseSerialInterface.h"

#ifndef ETHERNET_TCP_PORT
  #define ETHERNET_TCP_PORT 5000
#endif
// define ETHERNET_RAW_LINE=1 to use raw line-based CLI instead of framed packets

class SerialEthernetInterface : public BaseSerialInterface {
  bool _isEnabled;
  uint32_t _last_progress;   // when the client last took bytes, or the queue started to fill
  uint8_t _state;
  uint16_t _frame_len;
  uint16_t _rx_len;
  uint8_t _rx_buf[MAX_FRAME_SIZE];
  uint32_t _conn_id;   // id of the current or last client, 0 = none yet

  struct Frame {
    uint8_t len;
    uint8_t buf[MAX_FRAME_SIZE];
  };

  #define FRAME_QUEUE_SIZE 4
  int send_queue_len;
  Frame send_queue[FRAME_QUEUE_SIZE];
  uint16_t _tx_sent;   // bytes of send_queue[0], with its header, that the client already has

  void clearBuffers() {
    send_queue_len = _tx_sent > 0 ? 1 : 0;   // the client is still waiting for the rest of a begun frame
    _state = 0;
    _frame_len = 0;
    _rx_len = 0;
  }

  protected:

  public:
    // A client that takes nothing for this long, with frames waiting, is dropped.
    static const uint32_t TX_STALL_MS = 5000;

    SerialEthernetInterface() {
        _isEnabled = false;
        _last_progress = 0;
        send_queue_len = 0;
        _tx_sent = 0;
        _state = 0;
        _frame_len = 0;
        _rx_len = 0;
        _conn_id = 0;
    }
    bool begin();

    // Sets the DHCP client hostname, which drivers without netif support decline.
    // Call after begin() so the interface exists, and before the link comes up so the lease carries it.
    virtual bool setHostname(const char* hostname) { (void)hostname; return false; }

    // Drivers call this for every accepted client. Gives the connection a new id.
    void onClientConnected();

    // BaseSerialInterface methods
    void enable() override;
    void disable() override;
    bool isEnabled() const override { return _isEnabled; }

    bool isConnected() const override;
    bool isWriteBusy() const override;
    uint32_t getConnectionId(int target) const override { (void)target; return isConnected() ? _conn_id : 0; }

    size_t writeFrame(const uint8_t src[], size_t len) override;
    size_t checkRecvFrame(uint8_t dest[]) override;

    virtual int available() = 0;
    virtual int read() = 0;
    // Must not wait. Returns how many bytes the client took, 0 if it has no room.
    virtual size_t write(const uint8_t *buf, size_t size) = 0;
    // Closes the connection. isConnected() is false after this.
    virtual void dropClient() = 0;
};


#if ETHERNET_DEBUG_LOGGING && ARDUINO
  #include <Arduino.h>
  #define ETHERNET_DEBUG_PRINT(F, ...) Serial.printf("ETH: " F, ##__VA_ARGS__)
  #define ETHERNET_DEBUG_PRINTLN(F, ...) Serial.printf("ETH: " F "\n", ##__VA_ARGS__)
  #define ETHERNET_DEBUG_PRINT_IP(name, ip) Serial.printf("ETH: " name ": %u.%u.%u.%u" "\n", ip[0], ip[1], ip[2], ip[3])
#else
  #define ETHERNET_DEBUG_PRINT(...) {}
  #define ETHERNET_DEBUG_PRINTLN(...) {}
  #define ETHERNET_DEBUG_PRINT_IP(...) {}
#endif
