#include "WebSocketCompanionServer.h"
#include "SocketSendNow.h"
#ifdef WITH_COMPANION_WEB
#include "WebSocketSlots.h"
#endif
#include <Arduino.h>
#include <errno.h>
#include <mbedtls/sha1.h>
#include <string.h>

#ifndef WS_FRAME_DEBUG
#define WS_FRAME_DEBUG 0
#endif

#define WS_MAGIC               "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

// Browser opens http://device:8765 — short info page (plain WebSocket endpoint).
static const char WS_HTTP_INFO_PAGE[] =
  "HTTP/1.1 200 OK\r\n"
  "Content-Type: text/html; charset=utf-8\r\n"
  "Connection: close\r\n"
  "\r\n"
  "<!DOCTYPE html><html><head><meta charset=utf-8><title>meshcomod WebSocket</title></head><body>"
  "<h1>meshcomod WebSocket</h1><p>Plain WebSocket endpoint. Use the meshcomod client with "
  "<code>ws://</code> to this host and port.</p></body></html>";

#define COMP_STATE_IDLE        0
#define COMP_STATE_HDR_FOUND   1
#define COMP_STATE_LEN1_FOUND  2
#define COMP_STATE_LEN2_FOUND  3

#define WS_STATE_HEADER_0      0
#define WS_STATE_HEADER_1      1
#define WS_STATE_LEN_EXT       2
#define WS_STATE_MASK          3
#define WS_STATE_PAYLOAD       4

static const char BASE64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static void base64Encode20(const uint8_t* in, char* out) {
  for (int i = 0; i < 20; i += 3) {
    uint32_t v = in[i] << 16;
    if (i + 1 < 20) v |= in[i + 1] << 8;
    if (i + 2 < 20) v |= in[i + 2];
    out[0] = BASE64[(v >> 18) & 63];
    out[1] = BASE64[(v >> 12) & 63];
    out[2] = (i + 1 < 20) ? BASE64[(v >> 6) & 63] : '=';
    out[3] = (i + 2 < 20) ? BASE64[v & 63] : '=';
    out += 4;
  }
  *out = '\0';
}

// The Sec-WebSocket-Accept value for a key of at most 128 characters.
static void acceptValue(const char* key, size_t key_len, char* b64) {
  char concat[128 + sizeof(WS_MAGIC)];
  memcpy(concat, key, key_len);
  memcpy(concat + key_len, WS_MAGIC, sizeof(WS_MAGIC) - 1);
  size_t concat_len = key_len + sizeof(WS_MAGIC) - 1;
  uint8_t hash[20];
  mbedtls_sha1((const unsigned char*)concat, concat_len, hash);
  base64Encode20(hash, b64);
}

static const char WS_UPGRADE_REPLY[] =
  "HTTP/1.1 101 Switching Protocols\r\n"
  "Upgrade: websocket\r\n"
  "Connection: Upgrade\r\n"
  "Sec-WebSocket-Accept: ";

// connected() of the core decides by errno after a recv() of 0 bytes, but lwIP leaves errno as it is while data
// waits. An error left there by another socket would then end a healthy connection.
#ifdef WITH_COMPANION_WEB
static bool stillConnected(WiFiClient& client) {
  errno = 0;
  return client.connected();
}
#else   // a macro, so that these builds keep exactly the code they had
#define stillConnected(client) (client).connected()
#endif

WebSocketCompanionServer::WebSocketCompanionServer()
  : _server(WiFiServer()), _port(0), _listening(false), _poll_start_idx(0), _next_conn_id(1) {
  for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) {
    _clients[i].in_use = false;
    _clients[i].accept_ms = 0;
    _clients[i].conn_id = 0;
    _clients[i].handshake_done = false;
#ifndef WITH_COMPANION_WEB
    _clients[i].handshake_len = 0;
#endif
    _clients[i].ws_state = WS_STATE_HEADER_0;
    _clients[i].comp_state = COMP_STATE_IDLE;
  }
}

void WebSocketCompanionServer::begin(uint16_t port) {
  _port = port;
  _listening = true;
  _server.begin(port);
  Serial.printf("[WS] listening port=%u (plain)\n", (unsigned)port);
}

#ifdef WITH_COMPANION_WEB
// Closes the connection, or only frees the place after the socket was copied to another one.
static void closeHandshake(WSHandshake& h) {
  h.client.stop();
  h.in_use = false;
}
#endif

void WebSocketCompanionServer::stop() {
  _listening = false;
  _server.stop();
  for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) {
    if (_clients[i].in_use) {
      _clients[i].client.stop();
      _clients[i].in_use = false;
    }
  }
#ifdef WITH_COMPANION_WEB
  for (WSHandshake& h : _handshakes) closeHandshake(h);
  for (WSBrowserState& b : _browsers) dropBrowser(b);
#endif
}

void WebSocketCompanionServer::pauseListen() {
  if (!_listening) return;
  _server.stop();
  _listening = false;
}

void WebSocketCompanionServer::resumeListen() {
  if (_listening || _port == 0) return;
  _server.begin(_port);
  _listening = true;
  Serial.printf("[WS] listen resumed port=%u (plain)\n", (unsigned)_port);
}

#ifndef WITH_COMPANION_WEB   // the web build has its own, below
void WebSocketCompanionServer::acceptNewClients() {
  if (!_listening) return;
  while (_server.hasClient()) {
    WiFiClient incoming = _server.accept();
    if (!incoming) continue;
    int slot = -1;
    for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) {
      if (!_clients[i].in_use) {
        slot = i;
        break;
      }
    }
    // No free slot: evict the oldest existing client so a fresh connect can
    // recover from stuck slots (half-closed sockets where connected() still
    // reports true). Without this, every new connect is accept()ed then
    // immediately stop()ed, producing SYN/SYN+ACK/ACK/FIN-ACK with zero data.
    if (slot < 0) {
      uint32_t now = millis();
      uint32_t oldest_age = 0;
      for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) {
        uint32_t age = now - _clients[i].accept_ms;
        if (slot < 0 || age > oldest_age) {
          slot = i;
          oldest_age = age;
        }
      }
      _clients[slot].client.stop();
      _clients[slot].in_use = false;
    }
    _clients[slot].client = incoming;
    _clients[slot].in_use = true;
    _clients[slot].accept_ms = millis();
    _clients[slot].conn_id = _next_conn_id++;
    _clients[slot].stall.clear();
    if (_next_conn_id == 0) _next_conn_id = 1;   // 0 means not connected
    _clients[slot].handshake_done = false;
    _clients[slot].handshake_len = 0;
    _clients[slot].ws_state = WS_STATE_HEADER_0;
    _clients[slot].comp_state = COMP_STATE_IDLE;
  }
}
#endif

void WebSocketCompanionServer::pruneDisconnected() {
  uint32_t now = millis();
  for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) {
    if (!_clients[i].in_use) continue;
    bool stale_handshake = !_clients[i].handshake_done &&
                           (now - _clients[i].accept_ms) > WS_HANDSHAKE_TIMEOUT_MS;
    if (!stillConnected(_clients[i].client) || stale_handshake) {
      _clients[i].client.stop();
      _clients[i].in_use = false;
    } else if (_clients[i].stall.running() && !hasRoom(i) && _clients[i].stall.expired(millis())) {
      disconnectClient(i);
    }
  }
}

bool WebSocketCompanionServer::sendNow(int idx, const uint8_t* buf, size_t len, FrameKind kind) {
  int fd = _clients[idx].client.fd();
  return sendSocketFrame(buf, len, kind, _clients[idx].stall, millis(),
                         [fd]() { return socketHasRoom(fd); },
                         [fd](const uint8_t* b, size_t n) { return socketSendNow(fd, b, n); },
                         [this, idx]() { disconnectClient(idx); });
}

#ifndef WITH_COMPANION_WEB   // the web build has readHandshake(), below
bool WebSocketCompanionServer::doHandshake(int idx) {
  WSClientState* c = &_clients[idx];
  WiFiClient* cl = &c->client;
  while (cl->available() && c->handshake_len < WS_HANDSHAKE_MAX_LEN - 1) {
    char ch = (char)cl->read();
    c->handshake_buf[c->handshake_len++] = ch;
    c->handshake_buf[c->handshake_len] = '\0';
    if (c->handshake_len >= 4 &&
        c->handshake_buf[c->handshake_len - 4] == '\r' &&
        c->handshake_buf[c->handshake_len - 3] == '\n' &&
        c->handshake_buf[c->handshake_len - 2] == '\r' &&
        c->handshake_buf[c->handshake_len - 1] == '\n') {
      const char* key_hdr = "Sec-WebSocket-Key:";
      char* buf = c->handshake_buf;
      for (size_t i = 0; i + 20 < c->handshake_len; i++) {
        if (strncasecmp(buf + i, key_hdr, 18) == 0) {
          char* key_start = buf + i + 18;
          while (*key_start == ' ' || *key_start == '\t') key_start++;
          char* key_end = key_start;
          while (*key_end && *key_end != '\r' && *key_end != '\n') key_end++;
          size_t key_len = key_end - key_start;
          if (key_len == 0 || key_len > 128) break;

          char b64[32];
          acceptValue(key_start, key_len, b64);

          char reply[160];
          int reply_len = snprintf(reply, sizeof(reply), "%s%s\r\n\r\n", WS_UPGRADE_REPLY, b64);
          if (!sendNow(idx, (const uint8_t*)reply, reply_len, FrameKind::Reply)) return false;

          c->handshake_done = true;
          c->ws_state = WS_STATE_HEADER_0;
          c->comp_state = COMP_STATE_IDLE;
          return true;
        }
      }
      (void)sendNow(idx, (const uint8_t*)WS_HTTP_INFO_PAGE, strlen(WS_HTTP_INFO_PAGE), FrameKind::Reply);
      c->client.stop();
      c->in_use = false;
      return false;
    }
  }
  if (c->handshake_len >= WS_HANDSHAKE_MAX_LEN - 1) {
    c->client.stop();
    c->in_use = false;
    return false;
  }
  return false;
}
#endif

void WebSocketCompanionServer::tickHandshake() {
  acceptNewClients();
  pruneDisconnected();
#ifdef WITH_COMPANION_WEB
  tickBrowsers();
#endif
}

size_t WebSocketCompanionServer::pollRecvFrame(uint8_t dest[], int* client_index_out) {
  tickHandshake();

  int start = _poll_start_idx;
  if (start < 0 || start >= WS_ALL_CLIENTS) start = 0;

  for (int off = 0; off < WS_ALL_CLIENTS; off++) {
    int idx = (start + off) % WS_ALL_CLIENTS;
#ifdef WITH_COMPANION_WEB
    if (isBrowser(idx)) {
      size_t len = pollBrowser(_browsers[idx - WS_COMPANION_MAX_CLIENTS], dest);
      if (len == 0) continue;
      if (client_index_out) *client_index_out = idx;
      _poll_start_idx = (idx + 1) % WS_ALL_CLIENTS;
      return len;
    }
#endif
    if (!_clients[idx].in_use || !stillConnected(_clients[idx].client)) continue;
    WSClientState* c = &_clients[idx];

#ifndef WITH_COMPANION_WEB
    if (!c->handshake_done) {
      doHandshake(idx);
      continue;
    }
#endif

    WiFiClient* cl = &c->client;
    while (cl->available()) {
      if (c->ws_state == WS_STATE_HEADER_0) {
        uint8_t b = (uint8_t)cl->read();
        c->ws_opcode = b & 0x0F;
        c->ws_state = WS_STATE_HEADER_1;
        continue;
      }
      if (c->ws_state == WS_STATE_HEADER_1) {
        uint8_t b = (uint8_t)cl->read();
        uint8_t len7 = b & 0x7F;
        c->ws_payload_len = len7;
        c->ws_payload_read = 0;
        if (len7 == 126) {
          c->ws_state = WS_STATE_LEN_EXT;
          continue;
        }
        if (len7 == 127) {
          c->ws_state = WS_STATE_LEN_EXT;
          c->ws_payload_len = 0;
          continue;
        }
        c->ws_state = WS_STATE_MASK;
        continue;
      }
      if (c->ws_state == WS_STATE_LEN_EXT) {
        // RFC 6455 extended payload lengths are in network byte order (big-endian).
        if (c->ws_payload_len == 126) {
          if (cl->available() < 2) break;
          uint8_t hi = (uint8_t)cl->read();
          uint8_t lo = (uint8_t)cl->read();
          c->ws_payload_len = ((uint16_t)hi << 8) | (uint16_t)lo;
        } else {
          if (cl->available() < 8) break;
          c->ws_payload_len = 0;
          for (int i = 0; i < 8; i++)
            c->ws_payload_len = (c->ws_payload_len << 8) | (uint8_t)cl->read();
        }
        c->ws_state = WS_STATE_MASK;
        continue;
      }
      if (c->ws_state == WS_STATE_MASK) {
        if (cl->available() < 4) break;
        for (int i = 0; i < 4; i++) c->ws_mask[i] = (uint8_t)cl->read();
        c->ws_state = WS_STATE_PAYLOAD;
        continue;
      }

      if (c->ws_payload_read >= c->ws_payload_len) {
        c->ws_state = WS_STATE_HEADER_0;
        continue;
      }
      uint8_t b = (uint8_t)cl->read() ^ c->ws_mask[c->ws_payload_read % 4];
      c->ws_payload_read++;

      if (c->ws_opcode != 0x02) continue;

      switch (c->comp_state) {
        case COMP_STATE_IDLE:
          if (b == '<') c->comp_state = COMP_STATE_HDR_FOUND;
          break;
        case COMP_STATE_HDR_FOUND:
          c->comp_frame_len = (uint16_t)b;
          c->comp_state = COMP_STATE_LEN1_FOUND;
          break;
        case COMP_STATE_LEN1_FOUND:
          c->comp_frame_len |= ((uint16_t)b) << 8;
          c->comp_rx_len = 0;
          c->comp_state = (c->comp_frame_len > 0) ? COMP_STATE_LEN2_FOUND : COMP_STATE_IDLE;
          break;
        default:
          if (c->comp_rx_len < MAX_FRAME_SIZE) c->comp_rx_buf[c->comp_rx_len] = b;
          c->comp_rx_len++;
          if (c->comp_rx_len >= c->comp_frame_len) {
            size_t copy_len = c->comp_frame_len;
            if (copy_len > MAX_FRAME_SIZE) copy_len = MAX_FRAME_SIZE;
            memcpy(dest, c->comp_rx_buf, copy_len);
            c->comp_state = COMP_STATE_IDLE;
            if (client_index_out) *client_index_out = idx;
            _poll_start_idx = (idx + 1) % WS_ALL_CLIENTS;
            return copy_len;
          }
          break;
      }
    }
  }
  _poll_start_idx = (start + 1) % WS_ALL_CLIENTS;
  return 0;
}

size_t WebSocketCompanionServer::writeToClient(int client_index, const uint8_t src[], size_t len, FrameKind kind) {
#ifdef WITH_COMPANION_WEB
  if (isBrowser(client_index))
    return isClientConnected(client_index)
             ? writeToBrowser(_browsers[client_index - WS_COMPANION_MAX_CLIENTS], src, len) : 0;
#endif
  if (client_index < 0 || client_index >= WS_COMPANION_MAX_CLIENTS || len > MAX_FRAME_SIZE) return 0;
  if (!_clients[client_index].in_use || !stillConnected(_clients[client_index].client)) return 0;
  if (!_clients[client_index].handshake_done) return 0;   // a frame here would corrupt the HTTP upgrade

  uint8_t pkt[4 + MAX_FRAME_SIZE];
  size_t hdr_len;
  pkt[0] = 0x82;
  if (len < 126) {
    pkt[1] = (uint8_t)len;
    hdr_len = 2;
  } else {
    pkt[1] = 126;
    pkt[2] = (len >> 8) & 0xFF;
    pkt[3] = len & 0xFF;
    hdr_len = 4;
  }
  memcpy(&pkt[hdr_len], src, len);
  if (!sendNow(client_index, pkt, hdr_len + len, kind)) {
#if WS_FRAME_DEBUG
    Serial.printf("WS frame client=%d code=%u len=%u written=0\n", client_index, (unsigned)(len ? src[0] : 0), (unsigned)len);
#endif
    return 0;
  }
#if WS_FRAME_DEBUG
  Serial.printf("WS frame client=%d code=%u len=%u written=%u\n", client_index, (unsigned)(len ? src[0] : 0), (unsigned)len, (unsigned)len);
#endif
  return len;
}

bool WebSocketCompanionServer::isClientConnected(int client_index) const {
#ifdef WITH_COMPANION_WEB
  if (isBrowser(client_index)) {
    const WSBrowserState& b = _browsers[client_index - WS_COMPANION_MAX_CLIENTS];
    return b.in_use && !b.closing && stillConnected(b.client);
  }
#endif
  if (client_index < 0 || client_index >= WS_COMPANION_MAX_CLIENTS) return false;
  const WSClientState* c = &_clients[client_index];
  return c->in_use && stillConnected(c->client) && c->handshake_done;
}

bool WebSocketCompanionServer::hasRoom(int client_index) const {
  if (!isClientConnected(client_index)) return false;
#ifdef WITH_COMPANION_WEB
  if (isBrowser(client_index)) return !_browsers[client_index - WS_COMPANION_MAX_CLIENTS].queue.nearlyFull();
#endif
  bool room = socketHasRoom(_clients[client_index].client.fd());
  if (room) _clients[client_index].stall.clear();
  else _clients[client_index].stall.noRoom(millis());
  return room;
}

uint32_t WebSocketCompanionServer::connectionId(int client_index) const {
  if (!isClientConnected(client_index)) return 0;
#ifdef WITH_COMPANION_WEB
  if (isBrowser(client_index)) return _browsers[client_index - WS_COMPANION_MAX_CLIENTS].conn_id;
#endif
  return _clients[client_index].conn_id;
}

int WebSocketCompanionServer::connectedCount() const {
  int n = 0;
  for (int i = 0; i < WS_ALL_CLIENTS; i++) {
    if (isClientConnected(i)) n++;
  }
  return n;
}

void WebSocketCompanionServer::disconnectClient(int client_index) {
#ifdef WITH_COMPANION_WEB
  if (isBrowser(client_index)) dropBrowser(_browsers[client_index - WS_COMPANION_MAX_CLIENTS]);
#endif
  if (client_index >= 0 && client_index < WS_COMPANION_MAX_CLIENTS && _clients[client_index].in_use) {
    _clients[client_index].client.stop();
    _clients[client_index].in_use = false;
  }
}

#ifdef WITH_COMPANION_WEB
// --- Browsers, and the handshake of every client in web builds ---

#define WS_BROWSER_CLOSE_MS         2000   // for sending the close frame and for the answer to it, together
#define WS_BROWSER_PLACE_WAIT_MS    3000   // how long a new browser waits for one that is leaving
#define WS_BROWSER_GATE_MS          1000
#define WS_BROWSER_DIRECT_WRITE_MS   120
#define WS_BROWSER_READ_MAX         2048   // bytes per pass, so that one browser cannot hold up the main loop

static const char WS_UNAUTHORIZED_REPLY[] =
  "HTTP/1.1 401 Unauthorized\r\n"
  "Content-Length: 0\r\n"
  "Connection: close\r\n"
  "\r\n";

// All or nothing, without waiting. The buffer of a new connection is empty, so this only fails if it is gone.
static bool sendReply(WSHandshake& h, const char* text, size_t len) {
  return socketSendNow(h.client.fd(), (const uint8_t*)text, len) == len;
}

uint32_t WebSocketCompanionServer::nextConnId() {
  uint32_t id = _next_conn_id++;
  if (_next_conn_id == 0) _next_conn_id = 1;   // 0 means not connected
  return id;
}

void WebSocketCompanionServer::setRequireTicket(bool on) {
  _require_ticket = on;
  if (!on) return;
  for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) disconnectClient(i);
}

void WebSocketCompanionServer::acceptNewClients() {
  if (!_listening) return;
  for (WSHandshake& h : _handshakes) {
    // hasClient() already accepts, so it is only asked with a place free. The rest waits in the listen queue.
    if (h.in_use || !_server.hasClient()) continue;
    h.client = _server.accept();
    if (!stillConnected(h.client)) {   // already gone: do not keep its socket until this place is used again
      h.client.stop();
      continue;
    }
    h.in_use = true;
    h.waits_for_place = false;
    h.accept_ms = millis();
    h.len = 0;
  }
}

void WebSocketCompanionServer::tickBrowsers() {
  // Browsers first: one that leaves makes room for a new one.
  for (WSBrowserState& b : _browsers) {
    if (b.in_use) tickBrowser(b);
  }
  for (WSHandshake& h : _handshakes) {
    if (!h.in_use) continue;
    if (!stillConnected(h.client) || (uint32_t)(millis() - h.accept_ms) > WS_HANDSHAKE_TIMEOUT_MS) closeHandshake(h);
    else readHandshake(h);
  }
}

void WebSocketCompanionServer::readHandshake(WSHandshake& h) {
  // Stops at the empty line: what follows belongs to the parser of the client.
  auto at_end = [&h]() { return h.len >= 4 && memcmp(h.buf + h.len - 4, "\r\n\r\n", 4) == 0; };
  while (!at_end() && h.len < WS_HANDSHAKE_MAX_LEN - 1 && h.client.available()) {
    h.buf[h.len++] = (char)h.client.read();
  }
  if (at_end()) {
    WsRequest r;
    wsParseRequest(h.buf, h.len, r);
    if (r.complete && !answerHandshake(h, r)) return;
    closeHandshake(h);
  } else if (h.len >= WS_HANDSHAKE_MAX_LEN - 1) {
    closeHandshake(h);
  }
}

// When a page is reloaded, the close frame of its old connection can still be unread, behind commands that
// pollRecvFrame() hands out one by one.
bool WebSocketCompanionServer::placeMayGetFree() {
  for (WSBrowserState& b : _browsers) {
    if (b.closing || b.client.available() > 0) return true;
  }
  return false;
}

bool WebSocketCompanionServer::browserWaits() const {
  for (const WSHandshake& h : _handshakes) {
    if (h.in_use && h.waits_for_place) return true;
  }
  return false;
}

// Copies the socket to its place if the client is accepted.
bool WebSocketCompanionServer::answerHandshake(WSHandshake& h, const WsRequest& r) {
  WsSlotView places[WS_BROWSER_MAX_CLIENTS];
  for (int i = 0; i < WS_BROWSER_MAX_CLIENTS; i++) places[i] = {_browsers[i].in_use, _browsers[i].accept_ms};
  const int place = wsBrowserSlot(places, WS_BROWSER_MAX_CLIENTS);
  // Before the gate is asked, because that uses up the ticket. Only one waits: two would take both handshake places,
  // and no other client could connect meanwhile.
  if (place < 0 && r.upgrade && r.offers_browser && (h.waits_for_place || !browserWaits()) &&
      (uint32_t)(millis() - h.accept_ms) < WS_BROWSER_PLACE_WAIT_MS && placeMayGetFree()) {
    h.waits_for_place = true;
    return false;
  }
  const uint32_t conn = place >= 0 ? nextConnId() : 0;

  const WsVerdict verdict =
    wsDecide(r, _require_ticket, true, [&]() { return _gate != nullptr && _gate->admit(r, conn); });
  if (verdict == WsVerdict::InfoPage) {
    sendReply(h, WS_HTTP_INFO_PAGE, sizeof(WS_HTTP_INFO_PAGE) - 1);
    return true;
  }
  if (verdict == WsVerdict::Unauthorized) {
    sendReply(h, WS_UNAUTHORIZED_REPLY, sizeof(WS_UNAUTHORIZED_REPLY) - 1);
    return true;
  }

  char b64[32];
  acceptValue(r.key, strlen(r.key), b64);
  char reply[224];
  if (verdict == WsVerdict::Legacy) {
    int len = snprintf(reply, sizeof(reply), "%s%s\r\n\r\n", WS_UPGRADE_REPLY, b64);
    if (sendReply(h, reply, len)) startLegacy(h);
    return true;
  }

  int len = snprintf(reply, sizeof(reply), "%s%s\r\nSec-WebSocket-Protocol: %s\r\n\r\n", WS_UPGRADE_REPLY, b64,
                     WebSocketHandshake::BrowserProtocol);
  if (place < 0) {
    // A browser cannot read why a handshake was refused, so accept it and close with a code.
    static const char busy[] = "\x88\x06\x0F\xA1" "busy";   // close, 6 bytes, 4001
    memcpy(reply + len, busy, sizeof(busy) - 1);
    sendReply(h, reply, len + sizeof(busy) - 1);
  } else if (sendReply(h, reply, len)) {
    startBrowser(h, place, conn);
  } else {
    _gate->closed(conn);
  }
  return true;
}

void WebSocketCompanionServer::startLegacy(WSHandshake& h) {
  WsSlotView places[WS_COMPANION_MAX_CLIENTS];
  for (int i = 0; i < WS_COMPANION_MAX_CLIENTS; i++) places[i] = {_clients[i].in_use, _clients[i].accept_ms};
  const int slot = wsLegacySlot(places, WS_COMPANION_MAX_CLIENTS, millis());
  disconnectClient(slot);   // the oldest, if no place is free

  WSClientState& c = _clients[slot];
  c.client = h.client;
  c.in_use = true;
  c.accept_ms = h.accept_ms;
  c.conn_id = nextConnId();
  c.stall.clear();
  c.handshake_done = true;
  c.ws_state = WS_STATE_HEADER_0;
  c.comp_state = COMP_STATE_IDLE;
}

void WebSocketCompanionServer::startBrowser(WSHandshake& h, int place, uint32_t conn) {
  WSBrowserState& b = _browsers[place];
  b.client = h.client;
  b.in_use = true;
  b.closing = false;
  b.peer_closed = false;
  b.accept_ms = h.accept_ms;
  b.gate_ms = millis();
  b.conn_id = conn;
  b.stall.clear();
  b.reader.reset();
  b.queue.reset();

  // A browser that disappears without a word is found after about 40 s.
  const int on = 1, idle_s = 10, interval_s = 10, probes = 3;
  b.client.setSocketOption(SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
  b.client.setSocketOption(IPPROTO_TCP, TCP_KEEPIDLE, &idle_s, sizeof(idle_s));
  b.client.setSocketOption(IPPROTO_TCP, TCP_KEEPINTVL, &interval_s, sizeof(interval_s));
  b.client.setSocketOption(IPPROTO_TCP, TCP_KEEPCNT, &probes, sizeof(probes));
  b.client.setSocketOption(IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
}

void WebSocketCompanionServer::tickBrowser(WSBrowserState& b) {
  if (!stillConnected(b.client)) {
    dropBrowser(b);
    return;
  }
  if (!b.closing && (uint32_t)(millis() - b.gate_ms) >= WS_BROWSER_GATE_MS) {
    b.gate_ms = millis();
    if (_gate == nullptr || _gate->revoked(b.conn_id)) closeBrowser(b, 1008, "session ended");
  }
  flushBrowser(b);
  if (b.closing) {
    // Input that is unread, or comes in after the socket is closed, causes a reset, and the browser could lose the
    // close frame. So read on until its own close frame. It then waits for the server to close the socket.
    discardInput(b);
    if ((b.queue.empty() && b.peer_closed) || (uint32_t)(millis() - b.close_ms) >= WS_BROWSER_CLOSE_MS) {
      dropBrowser(b);
    }
  } else if (b.stall.expired(millis())) {
    dropBrowser(b);
  }
}

void WebSocketCompanionServer::discardInput(WSBrowserState& b) {
  for (int left = WS_BROWSER_READ_MAX; left > 0 && !b.peer_closed && b.client.available(); left--) {
    const int in = b.client.read();
    if (in < 0) break;
    // After an error the reader finds no close frame any more. Then the browser closes the socket, or time runs out.
    if (b.reader.feed((uint8_t)in) == WsEvent::Closed) b.peer_closed = true;
  }
}

size_t WebSocketCompanionServer::pollBrowser(WSBrowserState& b, uint8_t dest[]) {
  for (int left = WS_BROWSER_READ_MAX; left > 0 && b.in_use && !b.closing && b.client.available(); left--) {
    const int in = b.client.read();
    if (in < 0) break;
    switch (b.reader.feed((uint8_t)in)) {
      case WsEvent::Frame:
        memcpy(dest, b.reader.data(), b.reader.len());
        return b.reader.len();
      case WsEvent::Ping:
        b.queue.pushControl(0xA, b.reader.data(), b.reader.len());
        break;
      case WsEvent::Closed:
        b.peer_closed = true;
        closeBrowser(b, b.reader.closeCode(), "");
        break;
      case WsEvent::Fail:
        closeBrowser(b, b.reader.closeCode(), "");
        break;
      case WsEvent::None:
        break;
    }
  }
  return 0;
}

size_t WebSocketCompanionServer::writeToBrowser(WSBrowserState& b, const uint8_t src[], size_t len) {
  if (len > MAX_FRAME_SIZE) return 0;
  WsPush pushed = b.queue.push(src, len);
  if (pushed == WsPush::Overflow) {   // many frames in one pass: the socket may have room for the older ones
    flushBrowser(b);
    pushed = b.queue.push(src, len);
  }
  const bool full = pushed == WsPush::Overflow;
  if (full) closeBrowser(b, 1013, "queue full");
  if (_direct_writes) {
    const uint32_t started = millis();
    flushBrowser(b);
    while (!b.queue.empty() && (uint32_t)(millis() - started) < WS_BROWSER_DIRECT_WRITE_MS) {
      delay(5);
      flushBrowser(b);
    }
  }
  // An RX log frame that the queue left out also counts as written: sending it again would not help.
  return full ? 0 : len;
}

void WebSocketCompanionServer::flushBrowser(WSBrowserState& b) {
  const int fd = b.client.fd();
  bool progress = false;
  b.queue.flush([&](const uint8_t* buf, size_t len) {
    const int sent = (int)socketSendNow(fd, buf, len);
    if (sent > 0) progress = true;
    return sent;
  });
  if (progress || b.queue.empty()) b.stall.clear();
  else b.stall.noRoom(millis());
}

void WebSocketCompanionServer::closeBrowser(WSBrowserState& b, uint16_t code, const char* reason) {
  if (b.closing) return;
  uint8_t data[32] = {(uint8_t)(code >> 8), (uint8_t)code};
  const size_t reason_len = strnlen(reason, sizeof(data) - 2);
  memcpy(data + 2, reason, reason_len);
  b.queue.pushControl(0x8, data, 2 + reason_len);
  b.closing = true;
  b.close_ms = millis();
}

void WebSocketCompanionServer::dropBrowser(WSBrowserState& b) {
  if (!b.in_use) return;
  b.client.stop();
  b.in_use = false;
  if (_gate != nullptr) _gate->closed(b.conn_id);
}
#endif   // WITH_COMPANION_WEB
