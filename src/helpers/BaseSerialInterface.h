#pragma once

#include <Arduino.h>

#define MAX_FRAME_SIZE  176   // +4 for transport codes (region scoping)

class BaseSerialInterface {
protected:
  BaseSerialInterface() { }

public:
  virtual void enable() = 0;
  virtual void disable() = 0;
  virtual bool isEnabled() const = 0;

  virtual bool isConnected() const = 0;
  virtual void loop() {};

  virtual bool isWriteBusy() const = 0;
  virtual size_t writeFrame(const uint8_t src[], size_t len) = 0;
  // The same for a frame of a long answer: returns 0 instead of dropping an older frame from a full queue.
  virtual size_t writeFrameOrRefuse(const uint8_t src[], size_t len) { return writeFrame(src, len); }
  // Unsolicited push to all connections (multi-transport: USB + all TCP). Default: same as writeFrame.
  virtual size_t writeFrameToAll(const uint8_t src[], size_t len) { return writeFrame(src, len); }
  // The same for a small push that must also get through while a client loads a lot of data (confirmations, "message waiting").
  virtual size_t writeSmallPushToAll(const uint8_t src[], size_t len) { return writeFrameToAll(src, len); }
  virtual size_t checkRecvFrame(uint8_t dest[]) = 0;

  // TCP only (multi-transport): enable/disable TCP server; no-op for single transport.
  virtual void enableTcp() { }
  virtual void disableTcp() { }
  virtual bool isTcpEnabled() const { return true; }

  // WebSocket only (multi-transport): report if WebSocket server is running, port, and client count; no-op for single transport.
  virtual bool isWsStarted() const { return false; }
  virtual uint16_t getWsPort() const { return 0; }
  virtual int getWsConnectedCount() const { return 0; }
  /** Multi-transport: poll WebSocket accept/handshake; no-op for single-transport builds. */
  virtual void tickWebSocketHandshake() { }

  // Browsers of the built-in web client (multi-transport, WITH_COMPANION_WEB). `id` as from getCurrentClientId().
  virtual bool isBrowserTarget(int target) const { (void)target; return false; }
  virtual bool isBrowserClientId(const char* id) const { (void)id; return false; }
  /** On: the WebSocket takes only browsers with a ticket, and the connected other WebSocket clients are closed. */
  virtual void setRequireTicket(bool on) { (void)on; }

  // BLE only (multi-transport with BLE): enable/disable BLE; no-op when BLE not available.
  virtual void enableBle() { }
  virtual void disableBle() { }
  virtual bool isBleEnabled() const { return false; }
  virtual bool hasBleCapability() const { return false; }
  /** If BLE connected, write peer address as "XX:XX:XX:XX:XX:XX" into buf and return true; else buf[0]='\0' and return false. */
  virtual bool getBlePeerAddress(char* buf, size_t len) const { if (buf && len > 0) buf[0] = '\0'; return false; }

  // OTA prep/restore hooks for transports that can reclaim memory before HTTPS starts.
  virtual void prepareForHttpOta() { }
  virtual void restoreAfterHttpOta() { }

  /** True if the current control path is Wi-Fi-based (TCP/WS companion or SerialWifi client), for HTTP OTA gating. */
  virtual bool isHttpOtaWifiControlSession() const { return false; }

  // Per-client history: identity of the connection that sent the last frame (set before handleCmdFrame).
  virtual void setCurrentClientId(const char* id) { (void)id; }
  virtual void getCurrentClientId(char* dest, size_t max_len) const {
    if (dest && max_len > 0) dest[0] = '\0';
  }

  // Multi-transport: reply target for current response (USB/BLE/TCP/WS index). Used so contact-list
  // CONTACT/END go to the same client that got START even if checkRecvFrame overwrites target.
  virtual int getReplyTarget() const { return -1; }
  virtual void setReplyTarget(int target) { (void)target; }

  // Id of the connection now on this target, 0 = not connected. A new connection gets a new id,
  // so a late reply is not sent to the next client in the same slot. Single transport: always 1.
  virtual uint32_t getConnectionId(int target) const { (void)target; return 1; }
  /** Like isWriteBusy(), but only for the transport of this target. */
  virtual bool isWriteBusyFor(int target) const { (void)target; return isWriteBusy(); }
  /** True if the send queue of this target also empties while the main loop waits (TCP, WebSocket). */
  virtual bool drainsByItself(int target) const { (void)target; return false; }
  /** True if a connected client has this id (the one getCurrentClientId() reports for it). */
  virtual bool isClientIdConnected(const char* id) const { (void)id; return true; }
  /** Right after writeFrameToAll(): true if the client with this id is connected and got that frame.
   *  `all_ok`: writeFrameToAll() reported success, all that a single transport needs to know. */
  virtual bool gotLastBroadcast(const char* id, bool all_ok) const { return all_ok && isClientIdConnected(id); }

  /** If false, writeFrameToAll may only reach the reply-target client; callers must not advance all sync cursors after a push. */
  virtual bool companionUnsolicitedPushesBroadcastToAll() const { return true; }
};
