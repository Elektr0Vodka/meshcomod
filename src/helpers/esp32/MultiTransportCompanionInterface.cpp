#include "MultiTransportCompanionInterface.h"
#include <helpers/RepeaterTcpOtaEmit.h>
#include "RadioStart.h"
#include "WifiRuntimeStore.h"   // persist BLE on/off (ble_en) across reboots
#ifdef WITH_COMPANION_WEB
#include "../CompanionOtaLine.h"
#include "../../../examples/companion_radio/CompanionBrowserPolicy.h"
#endif
#include <string.h>

MultiTransportCompanionInterface::MultiTransportCompanionInterface()
  : _tcp_port(0), _ws_port(0), _tcp_started(false), _ws_started(false), _tcp_enabled(true), _isEnabled(false), _broadcast(false), _last_reply_target(REPLY_TARGET_USB), _ota_tcp_suspended(false), _ota_ws_suspended(false), _ota_ws_listen_paused(false)
#ifdef BLE_PIN_CODE
  , _ble_begun(false), _ble_enabled(false), _ota_ble_released(false), _ble_pin_code(0)
#endif
{
#ifdef BLE_PIN_CODE
  _ble_prefix[0] = '\0';
  _ble_name[0] = '\0';
#endif
}

void MultiTransportCompanionInterface::begin(Stream& usb_serial, uint16_t tcp_port, uint16_t ws_port) {
  _usb.begin(usb_serial);
  _tcp_port = tcp_port;
  _ws_port = ws_port;
  _last_reply_target = REPLY_TARGET_USB;
}

void MultiTransportCompanionInterface::startTcpServer(bool wifi_connected) {
  if (_tcp_enabled && !_tcp_started && _tcp_port != 0) {
    _tcp.begin(_tcp_port);
    _tcp_started = true;
  }
  // Plain WebSocket: start only when Wi-Fi has an address (caller defers TCP/WS start after splash).
  if (_tcp_enabled && !_ws_started && _ws_port != 0 && wifi_connected) {
    _ws.begin(_ws_port);
    _ws_started = true;
  }
}

void MultiTransportCompanionInterface::tickWebSocketHandshake() {
  if (_ws_started) _ws.tickHandshake();
}

void MultiTransportCompanionInterface::stopTcpServer() {
  if (_ws_started) {
    _ws.stop();
    _ws_started = false;
  }
  if (_tcp_started) {
    _tcp.stop();
    _tcp_started = false;
  }
  _tcp_enabled = false;
}

void MultiTransportCompanionInterface::enableTcp() {
  _tcp_enabled = true;
}

void MultiTransportCompanionInterface::disableTcp() {
  stopTcpServer();
}

#ifdef BLE_PIN_CODE
void MultiTransportCompanionInterface::prepareBle(const char* prefix, char* name, uint32_t pin_code) {
  if (prefix) {
    strncpy(_ble_prefix, prefix, sizeof(_ble_prefix) - 1);
    _ble_prefix[sizeof(_ble_prefix) - 1] = '\0';
  } else {
    _ble_prefix[0] = '\0';
  }
  if (name) {
    strncpy(_ble_name, name, sizeof(_ble_name) - 1);
    _ble_name[sizeof(_ble_name) - 1] = '\0';
  } else {
    _ble_name[0] = '\0';
  }
  _ble_pin_code = pin_code;
}

// The only place that brings the NimBLE stack up. Prefix and PIN come from prepareBle().
RadioStartPolicy::Reason MultiTransportCompanionInterface::launchBle(char* name, bool at_boot,
                                                                     bool check_memory) {
  using RadioStartPolicy::Reason;
  RadioStartPolicy::BleInputs in;
  in.wanted = true;
  in.last_start_hung = at_boot && RadioStart::lastBleStartHung();
  in.check_memory = check_memory;
  in.heap = RadioStart::heapNow();
  const Reason reason = RadioStartPolicy::decideBle(in, RadioStart::bleLimitsNow());
  RadioStart::setBleReason(reason);
  if (reason != Reason::Running) {
    Serial.printf("[ble] %s (free=%u block=%u)\n", RadioStartPolicy::statusText(reason),
                  (unsigned)in.heap.free_bytes, (unsigned)in.heap.largest_block);
    return reason;
  }
  RadioStart::BleStartWatch watch;
  _ble.begin(_ble_prefix, name, _ble_pin_code);
  _ble_begun = true;
  _ble_enabled = true;
  _ble.enable();
  return reason;
}

void MultiTransportCompanionInterface::beginBle(const char* prefix, char* name, uint32_t pin_code,
                                                bool check_memory) {
  prepareBle(prefix, name, pin_code);
  _ota_ble_released = false;
  launchBle(name, true, check_memory && RadioStart::checksMemory());
}

#ifdef WITH_MQTT_BRIDGE
bool (*MultiTransportCompanionInterface::s_ble_start_guard)() = nullptr;
#endif

void MultiTransportCompanionInterface::enableBle() {
  if (!_ble_begun) {
    // Deferred at boot (heap guard) or toggled on from off: bring the stack up
    // now, live, from the params stashed by prepareBle()/beginBle().
    if (_ble_prefix[0] == '\0' && _ble_name[0] == '\0') return;   // no params known
    // Refuse instead of hanging inside NimBLE when Wi-Fi holds the internal RAM.
    bool check_memory = RadioStart::checksMemory();
#ifdef WITH_MQTT_BRIDGE
    // MQTT builds check on every board: the broker TLS sessions may hold that RAM. Boards
    // without PSRAM also keep to the broker slot budget the MQTT glue sets.
    check_memory = true;
    if (s_ble_start_guard != nullptr && !s_ble_start_guard()) {
      Serial.println("[ble] not started, too many MQTT slots connected");
      RadioStart::setBleReason(RadioStartPolicy::Reason::LowMemory);
      return;
    }
#endif
    char name[sizeof(_ble_name)];
    strncpy(name, _ble_name, sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
    const RadioStartPolicy::Reason reason = launchBle(name, false, check_memory);
    const bool saved = wifiConfigGetBleEnabled();
    const bool keep = RadioStartPolicy::savedBlePreference(saved, reason);
    if (keep != saved) wifiConfigSetBleEnabled(keep);   // so it survives a reboot
    return;
  }
  _ble_enabled = true;
  RadioStart::setBleReason(RadioStartPolicy::Reason::Running);
  wifiConfigSetBleEnabled(true);    // persist so it survives reboot
  _ble.enable();
}

void MultiTransportCompanionInterface::disableBle() {
  _ble_enabled = false;
  RadioStart::setBleReason(RadioStartPolicy::Reason::Off);
  wifiConfigSetBleEnabled(false);   // persist so BT stays off across reboot
  _ble.disable();                    // stop advertising + drop any connection
  _trackBleConnection();
  // NOTE: we deliberately do NOT NimBLEDevice::deinit() here. Tearing the BT
  // controller down while Wi-Fi+BLE coexistence is active crashes — the esp_coex
  // layer still holds a reference to the controller — so "off" stops advertising
  // but keeps the NimBLE host resident. Its RAM is only fully reclaimed on reboot.
}

bool MultiTransportCompanionInterface::getBlePeerAddress(char* buf, size_t len) const {
  if (!_ble_begun || !_ble_enabled) {
    if (buf && len > 0) buf[0] = '\0';
    return false;
  }
  return _ble.getConnectedPeerAddress(buf, len);
}
#endif

void MultiTransportCompanionInterface::enable() {
  _isEnabled = true;
  _usb.enable();
  _last_reply_target = REPLY_TARGET_USB;
#ifdef BLE_PIN_CODE
  if (_ble_begun && _ble_enabled)
    _ble.enable();
#endif
}

void MultiTransportCompanionInterface::disable() {
  _isEnabled = false;
  _usb.disable();
#ifdef BLE_PIN_CODE
  _ble.disable();
  _trackBleConnection();
#endif
}

void MultiTransportCompanionInterface::prepareForHttpOta() {
  _ota_tcp_suspended = false;
  _ota_ws_suspended = false;
  _ota_ws_listen_paused = false;
#ifdef WITH_COMPANION_WEB
  _ws.setDirectWrites(true);   // the main loop stands still during the update
  // The others lose their connection, or get no answers until it is over. Direct writes, so the notice leaves the
  // queue before the server stops, and a browser that does not read costs 120 ms at most.
  uint8_t notice[MAX_FRAME_SIZE];
  const size_t notice_len = companionOtaLineFrame("OTA: started by another client", notice);
  for (int i = WS_COMPANION_MAX_CLIENTS; i < WS_ALL_CLIENTS; i++)
    if (REPLY_TARGET_WS_0 + i != _last_reply_target) _ws.writeToClient(i, notice, notice_len);
#endif

  // Keep the Wi-Fi control path that issued `ota url` (TCP or WebSocket) alive so the meshcomod
  // client stays connected for progress and the final OK/reboot message. Suspend the other
  // transport plus BLE to free RAM for HTTPS/TLS.
  const bool preserve_tcp = (_last_reply_target >= 0 && _last_reply_target < REPLY_TARGET_WS_0);
  const bool preserve_ws = (_last_reply_target >= REPLY_TARGET_WS_0);

  char line[168];
  if (preserve_tcp) {
    snprintf(line, sizeof(line), "OTA: minimal companion preserve=tcp suspend=ws,ble heap=%u",
             (unsigned)ESP.getFreeHeap());
  } else if (preserve_ws) {
    snprintf(line, sizeof(line), "OTA: minimal companion preserve=ws suspend=tcp,ble heap=%u",
             (unsigned)ESP.getFreeHeap());
  } else {
    snprintf(line, sizeof(line), "OTA: minimal companion unexpected reply_target=%d heap=%u", _last_reply_target,
             (unsigned)ESP.getFreeHeap());
  }
  meshcoreRepeaterTcpOtaEmitLine(line);

  if (preserve_ws && _tcp_started) {
    _tcp.stop();
    _tcp_started = false;
    _ota_tcp_suspended = true;
    meshcoreRepeaterTcpOtaEmitLine("OTA: suspended companion TCP server");
  }
  if (preserve_tcp && _ws_started) {
    _ws.stop();
    _ws_started = false;
    _ota_ws_suspended = true;
    meshcoreRepeaterTcpOtaEmitLine("OTA: suspended companion WebSocket server");
  }
  if (preserve_ws && _ws_started) {
    _ws.pauseListen();
    _ota_ws_listen_paused = true;
    meshcoreRepeaterTcpOtaEmitLine("OTA: paused WS listen (client kept, no new connections)");
  }

#ifdef BLE_PIN_CODE
  if (_ble_begun && _ble_enabled) {
    _ble.disable();
    NimBLEDevice::deinit(true);
    _ble_begun = false;
    _ble_enabled = false;
    _ota_ble_released = true;
    _trackBleConnection();
    RadioStart::setBleReason(RadioStartPolicy::Reason::Off);   // else `ble status` says on
    meshcoreRepeaterTcpOtaEmitLine("OTA: released BLE stack");
  }
#endif

#ifdef WITH_COMPANION_WEB
  if (_ota_prepare_hook) _ota_prepare_hook();   // after the notice to the browsers
#endif

  snprintf(line, sizeof(line), "OTA: minimal companion after heap=%u max=%u", (unsigned)ESP.getFreeHeap(),
           (unsigned)ESP.getMaxAllocHeap());
  meshcoreRepeaterTcpOtaEmitLine(line);
}

bool MultiTransportCompanionInterface::isHttpOtaWifiControlSession() const {
  return _last_reply_target != REPLY_TARGET_USB && _last_reply_target != REPLY_TARGET_BLE;
}

void MultiTransportCompanionInterface::restoreAfterHttpOta() {
#ifdef WITH_COMPANION_WEB
  _ws.setDirectWrites(false);
#endif
  if (_ota_ws_listen_paused) {
    _ws.resumeListen();
    _ota_ws_listen_paused = false;
    meshcoreRepeaterTcpOtaEmitLine("OTA: resumed WebSocket listen");
  }
#ifdef BLE_PIN_CODE
  if (_ota_ble_released && _ble_prefix[0] && _ble_name[0]) {
    char ble_name[sizeof(_ble_name)];
    strncpy(ble_name, _ble_name, sizeof(ble_name) - 1);
    ble_name[sizeof(ble_name) - 1] = '\0';
    _ota_ble_released = false;
    const RadioStartPolicy::Reason reason = launchBle(ble_name, false, RadioStart::checksMemory());
    meshcoreRepeaterTcpOtaEmitLine(reason == RadioStartPolicy::Reason::Running
                                       ? "OTA: restored BLE stack"
                                       : "OTA: BLE not restored, not enough memory");
  }
#endif
  if (_ota_tcp_suspended) {
    _tcp.begin(_tcp_port);
    _tcp_started = true;
    _ota_tcp_suspended = false;
    meshcoreRepeaterTcpOtaEmitLine("OTA: restored companion TCP server");
  }
  if (_ota_ws_suspended) {
    _ws.begin(_ws_port);
    _ws_started = true;
    _ota_ws_suspended = false;
    meshcoreRepeaterTcpOtaEmitLine("OTA: restored companion WebSocket server");
  }
#ifdef WITH_COMPANION_WEB
  if (_ota_restore_hook) _ota_restore_hook();
#endif
}

bool MultiTransportCompanionInterface::isConnected() const {
  if (_usb.isConnected()) return true;
#ifdef BLE_PIN_CODE
  if (_ble_begun && _ble_enabled && _ble.isConnected()) return true;
#endif
  if (_tcp_started && _tcp.connectedCount() > 0) return true;
  if (_ws_started && _ws.connectedCount() > 0) return true;
  return false;
}

bool MultiTransportCompanionInterface::isWriteBusy() const {
  if (_usb.isWriteBusy()) return true;
#ifdef BLE_PIN_CODE
  if (_ble_begun && _ble_enabled && _ble.isWriteBusy()) return true;
#endif
  return false;
}

size_t MultiTransportCompanionInterface::checkRecvFrame(uint8_t dest[]) {
  if (!_isEnabled) return 0;

#ifdef BLE_PIN_CODE
  _trackBleConnection();
  // Drain BLE send queue every loop so PC (or any BLE client) gets pushes even when USB/TCP are polled first.
  if (_ble_begun && _ble_enabled)
    _ble.drainSendQueue();
#endif

  // Poll USB first (preserve Home Assistant / USB priority). Do not overwrite _last_reply_target
  // when caller is in the middle of a contact-list stream (handled by caller saving/restoring target).
  size_t len = _usb.checkRecvFrame(dest);
  if (len > 0) {
    _onFrameFrom(REPLY_TARGET_USB);
    return len;
  }

  // Then poll TCP clients (only after TCP server was started)
  if (_tcp_started) {
    int tcp_client = -1;
    len = _tcp.pollRecvFrame(dest, &tcp_client);
    if (len > 0) {
      _onFrameFrom(tcp_client);
      return len;
    }
  }

  // Then poll WebSocket clients
  if (_ws_started) {
    int ws_client = -1;
    len = _ws.pollRecvFrame(dest, &ws_client);
    if (len > 0) {
      _onFrameFrom(REPLY_TARGET_WS_0 + ws_client);
      return len;
    }
  }

#ifdef BLE_PIN_CODE
  if (_ble_begun && _ble_enabled) {
    len = _ble.checkRecvFrame(dest);
    // The poll can end a connection, and a client can connect and write since the check above.
    _trackBleConnection();
    if (len > 0) {
      _onFrameFrom(REPLY_TARGET_BLE);
      return len;
    }
  }
#endif

  return 0;
}

size_t MultiTransportCompanionInterface::writeFrame(const uint8_t src[], size_t len) {
  if (len > MAX_FRAME_SIZE) return 0;
  // Single-target only (command responses, sync history). Never broadcast.
  if (_last_reply_target == REPLY_TARGET_USB)
    return _usb.writeFrame(src, len);
#ifdef BLE_PIN_CODE
  if (_last_reply_target == REPLY_TARGET_BLE && _ble_begun && _ble_enabled)
    return _ble.writeFrame(src, len);
#endif
  if (_last_reply_target >= REPLY_TARGET_WS_0 && _last_reply_target < REPLY_TARGET_WS_0 + WS_ALL_CLIENTS && _ws_started)
    return _ws.writeToClient(_last_reply_target - REPLY_TARGET_WS_0, src, len);
  if (_tcp_started)
    return _tcp.writeToClient(_last_reply_target, src, len);
  return 0;
}

size_t MultiTransportCompanionInterface::_writeToAll(const uint8_t src[], size_t len, FrameKind kind) {
  if (len > MAX_FRAME_SIZE) return 0;
  if (!_broadcast)
    return writeFrame(src, len);
  bool all_ok = true;
  _got_broadcast = 0;
  auto note = [&](int target, bool ok) {
    if (ok) _got_broadcast |= 1u << Targets::slotOf(target);
    else all_ok = false;
  };
  if (_usb.isConnected()) note(REPLY_TARGET_USB, _usb.writeFrame(src, len) == len);
#ifdef BLE_PIN_CODE
  if (_bleConnected()) note(REPLY_TARGET_BLE, _ble.writeFrame(src, len) == len);
#endif
  for (int i = 0; _tcp_started && i < TCP_COMPANION_MAX_CLIENTS; i++)
    if (_tcp.isClientConnected(i)) note(i, _tcp.writeToClient(i, src, len, kind) == len);
  for (int i = 0; _ws_started && i < WS_COMPANION_MAX_CLIENTS; i++)
    if (_ws.isClientConnected(i)) note(REPLY_TARGET_WS_0 + i, _ws.writeToClient(i, src, len, kind) == len);
#ifdef WITH_COMPANION_WEB
  // A browser only has it in its queue, or not at all. It counts for nobody, see gotLastBroadcast().
  if (len > 0 && browserGetsBroadcast(src[0])) {
    for (int i = WS_COMPANION_MAX_CLIENTS; _ws_started && i < WS_ALL_CLIENTS; i++) _ws.writeToClient(i, src, len, kind);
  }
#endif
  return all_ok ? len : 0;
}

#ifdef BLE_PIN_CODE
// Gives every BLE connection its own id. Call after anything that can change the BLE state.
void MultiTransportCompanionInterface::_trackBleConnection() {
  _ble_conn.update(_bleConnected());
}
#endif

void MultiTransportCompanionInterface::_onFrameFrom(int target) {
  _last_reply_target = target;
  _client_ids.touch(Targets::slotOf(target), getConnectionId(target));
}

uint32_t MultiTransportCompanionInterface::getConnectionId(int target) const {
  if (target == REPLY_TARGET_USB) return 1;
#ifdef BLE_PIN_CODE
  if (target == REPLY_TARGET_BLE) return _ble_conn.id(_bleConnected());
#endif
  if (target >= REPLY_TARGET_WS_0)
    return _ws_started ? _ws.connectionId(target - REPLY_TARGET_WS_0) : 0;
  return _tcp_started ? _tcp.connectionId(target) : 0;
}

bool MultiTransportCompanionInterface::isWriteBusyFor(int target) const {
  if (target == REPLY_TARGET_USB) return _usb.isWriteBusy();
#ifdef BLE_PIN_CODE
  if (target == REPLY_TARGET_BLE) return _ble_begun && _ble_enabled && _ble.isWriteBusy();
#endif
  // A client that is gone is not busy.
  if (target >= REPLY_TARGET_WS_0)
    return _ws_started && _ws.isClientConnected(target - REPLY_TARGET_WS_0) && !_ws.hasRoom(target - REPLY_TARGET_WS_0);
  return _tcp_started && _tcp.isClientConnected(target) && !_tcp.hasRoom(target);
}

void MultiTransportCompanionInterface::_clientIdFor(int target, char* dest, size_t max_len) const {
  if (!dest || max_len == 0) return;
  dest[0] = '\0';
  int slot = Targets::slotOf(target);
  if (slot < 0) return;
  // If app sent client_id in CMD_APP_START, use it; otherwise use connection-based id
  // so non-custom clients (HA, MeshCore app) still get per-connection history without sending anything.
  // This looks at the connection as it is now: if the client drops while its command is
  // handled, the answer changes from its own id to the default id.
  Targets::clientId(target, _client_ids.get(slot, getConnectionId(target)), dest, max_len);
}

void MultiTransportCompanionInterface::setCurrentClientId(const char* id) {
  _client_ids.set(Targets::slotOf(_last_reply_target), id);
}

void MultiTransportCompanionInterface::getCurrentClientId(char* dest, size_t max_len) const {
  _clientIdFor(_last_reply_target, dest, max_len);
}

bool MultiTransportCompanionInterface::_isConnectedAs(int target, const char* id) const {
  if (getConnectionId(target) == 0) return false;
  char current[_max_client_id_len];
  _clientIdFor(target, current, sizeof(current));
  return strcmp(current, id) == 0;
}

bool MultiTransportCompanionInterface::isClientIdConnected(const char* id) const {
  if (!id || id[0] == '\0') return false;
  for (int slot = 0; slot < Targets::SLOTS; slot++)
    if (_isConnectedAs(Targets::targetOf(slot), id)) return true;
  return false;
}

bool MultiTransportCompanionInterface::gotLastBroadcast(const char* id, bool all_ok) const {
  (void)all_ok;   // known per client here
  if (!id || id[0] == '\0') return false;
  bool got = false;
  for (int slot = 0; slot < Targets::SLOTS; slot++) {
    const int target = Targets::targetOf(slot);
    if (Targets::isBrowser(target)) continue;   // it only has the frame in its queue, if at all
    if (!_isConnectedAs(target, id)) continue;
    if (!(_got_broadcast & (1u << slot))) return false;   // the same id twice: both must have it
    got = true;
  }
  return got;
}
