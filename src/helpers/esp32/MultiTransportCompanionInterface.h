#pragma once

#include "../BaseSerialInterface.h"
#include "../ArduinoSerialInterface.h"
#include "../CompanionClientIds.h"
#include "../CompanionConnectionCounter.h"
#include "../CompanionTargets.h"
#include "TCPCompanionServer.h"
#include "WebSocketCompanionServer.h"
#ifdef BLE_PIN_CODE
#include "SerialBLEInterface.h"
#include "RadioStartPolicy.h"
#endif

#ifndef TCP_COMPANION_DEFAULT_PORT
#define TCP_COMPANION_DEFAULT_PORT  5000
#endif

// Implements BaseSerialInterface for simultaneous USB + TCP companion connections.
// One shared protocol handler; responses go to originating client, optionally broadcast to all.
class MultiTransportCompanionInterface : public BaseSerialInterface {
public:
  MultiTransportCompanionInterface();

  // USB uses Serial (or other Stream). TCP and optional WebSocket ports stored; call startTcpServer() after WiFi.begin().
  void begin(Stream& usb_serial, uint16_t tcp_port = TCP_COMPANION_DEFAULT_PORT, uint16_t ws_port = 0);
  // Pass wifi_connected so the WebSocket server starts only after Wi-Fi has an address.
  void startTcpServer(bool wifi_connected = true);  // idempotent; no-op if TCP disabled
  void stopTcpServer();   // stop TCP server and disconnect clients; prevents startTcpServer until enableTcp()

#ifdef BLE_PIN_CODE
  // Boot-time BLE start; call after begin() once the_mesh is ready. Skipped when the
  // previous start hung, and with check_memory (boards without PSRAM only) when too little
  // is free. isBleEnabled() is false then and RadioStart::bleReason() says why.
  void beginBle(const char* prefix, char* name, uint32_t pin_code, bool check_memory = false);
  // Store the BLE name/pin WITHOUT bringing the stack up. Used at boot when the
  // heap guard defers co-initialising BLE alongside Wi-Fi: the params are kept so
  // a later enableBle() can lazily bring BLE up live (no reboot).
  void prepareBle(const char* prefix, char* name, uint32_t pin_code);
  // Live start. When refused, BLE stays off and the saved setting stays as it was.
  void enableBle() override;
  void disableBle() override;
  bool isBleEnabled() const override { return _ble_enabled; }
  // A companion app has sent a frame on USB, so text there would mix with the protocol.
  bool isUsbClientSeen() const { return _usb.isConnected(); }
  bool hasBleCapability() const override { return true; }
  bool getBlePeerAddress(char* buf, size_t len) const override;
#ifdef WITH_MQTT_BRIDGE
  // Extra condition for a live BLE start, set by the MQTT glue (broker slot budget
  // on boards without PSRAM). Null means none.
  static void setBleStartGuard(bool (*guard)()) { s_ble_start_guard = guard; }
#endif
#endif

  void enableTcp() override;
  void disableTcp() override;
  bool isTcpEnabled() const override { return _tcp_enabled; }
  bool isWsStarted() const override { return _ws_started; }
  uint16_t getWsPort() const override { return _ws_port; }
  int getWsConnectedCount() const override { return _ws.connectedCount(); }
  int getTcpConnectedCount() const { return _tcp.connectedCount(); }
  /** Accept WebSocket clients / handshakes; call from main loop. */
  void tickWebSocketHandshake() override;

  void setBroadcastResponses(bool enable) { _broadcast = enable; }

#ifdef WITH_COMPANION_WEB
  /** Null: no browser is let in. */
  void setBrowserGate(WebSocketBrowserGate* gate) { _ws.setBrowserGate(gate); }
  void setRequireTicket(bool on) override { _ws.setRequireTicket(on); }
  /** `prepare` runs at the end of prepareForHttpOta(), `restore` at the end of restoreAfterHttpOta(). */
  void setHttpOtaHooks(void (*prepare)(), void (*restore)()) {
    _ota_prepare_hook = prepare;
    _ota_restore_hook = restore;
  }
  bool isBrowserTarget(int target) const override { return Targets::isBrowser(target); }
  bool isBrowserClientId(const char* id) const override { return Targets::isBrowserId(id); }
#endif

  void enable() override;
  void disable() override;
  bool isEnabled() const override { return _isEnabled; }
  void prepareForHttpOta() override;
  void restoreAfterHttpOta() override;
  bool isHttpOtaWifiControlSession() const override;
  bool isConnected() const override;
  bool isWriteBusy() const override;
  size_t writeFrame(const uint8_t src[], size_t len) override;
#ifdef BLE_PIN_CODE
  size_t writeFrameOrRefuse(const uint8_t src[], size_t len) override {
    return _last_reply_target == REPLY_TARGET_BLE && _ble_begun && _ble_enabled ? _ble.writeFrameOrRefuse(src, len)
                                                                                : writeFrame(src, len);
  }
#endif
  size_t writeFrameToAll(const uint8_t src[], size_t len) override { return _writeToAll(src, len, FrameKind::Bulk); }
  size_t writeSmallPushToAll(const uint8_t src[], size_t len) override { return _writeToAll(src, len, FrameKind::Reply); }
  bool companionUnsolicitedPushesBroadcastToAll() const override { return _broadcast; }
  size_t checkRecvFrame(uint8_t dest[]) override;

  void setCurrentClientId(const char* id) override;
  void getCurrentClientId(char* dest, size_t max_len) const override;

  int getReplyTarget() const override { return _last_reply_target; }
  void setReplyTarget(int target) override { _last_reply_target = target; }

  uint32_t getConnectionId(int target) const override;
  bool isWriteBusyFor(int target) const override;
  // TCP and WebSocket, but not browsers: the main loop empties their queue.
  bool drainsByItself(int target) const override { return target >= 0 && !Targets::isBrowser(target); }
  bool isClientIdConnected(const char* id) const override;
  bool gotLastBroadcast(const char* id, bool all_ok) const override;

private:
  using Targets = CompanionTargets<TCP_COMPANION_MAX_CLIENTS, WS_COMPANION_MAX_CLIENTS, WS_BROWSER_MAX_CLIENTS>;
  // Id the client set on its current connection, else the default id of the target.
  void _clientIdFor(int target, char* dest, size_t max_len) const;
  bool _isConnectedAs(int target, const char* id) const;
  void _onFrameFrom(int target);
  size_t _writeToAll(const uint8_t src[], size_t len, FrameKind kind);
#ifdef BLE_PIN_CODE
  bool _bleConnected() const { return _ble_begun && _ble_enabled && _ble.isConnected(); }
  void _trackBleConnection();
  RadioStartPolicy::Reason launchBle(char* name, bool at_boot, bool check_memory);
#endif
#ifdef WITH_COMPANION_WEB
  void (*_ota_prepare_hook)() = nullptr;
  void (*_ota_restore_hook)() = nullptr;
#endif
  static const size_t _max_client_id_len = 32;

  ArduinoSerialInterface _usb;
  TCPCompanionServer _tcp;
  WebSocketCompanionServer _ws;
  uint16_t _tcp_port;
  uint16_t _ws_port;
  bool _tcp_started;
  bool _ws_started;
  bool _tcp_enabled;   // if false, startTcpServer() no-ops until enableTcp()
  bool _isEnabled;
  bool _broadcast;           // if true, also send responses to all other clients
  int _last_reply_target;    // REPLY_TARGET_USB, REPLY_TARGET_BLE, TCP index, or REPLY_TARGET_WS_0 + ws index
  bool _ota_tcp_suspended;
  bool _ota_ws_suspended;
  bool _ota_ws_listen_paused;
#ifdef BLE_PIN_CODE
  SerialBLEInterface _ble;
  bool _ble_begun;    // the NimBLE stack is up
#if defined(BLE_PIN_CODE) && defined(WITH_MQTT_BRIDGE)
  static bool (*s_ble_start_guard)();
#endif
  bool _ble_enabled;  // user has BLE on (toggle via UI)
  bool _ota_ble_released;
  char _ble_prefix[24];
  char _ble_name[48];
  uint32_t _ble_pin_code;
  CompanionConnectionCounter _ble_conn;   // see _trackBleConnection()
#endif
  CompanionClientIds<Targets::SLOTS, _max_client_id_len> _client_ids;
  uint32_t _got_broadcast = 0;   // bit per slot whose client took the last writeFrameToAll(), never set for browsers
};
