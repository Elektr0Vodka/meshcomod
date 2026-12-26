#include "TCPCompanionServer.h"
#include "SocketSendNow.h"
#include "StillConnected.h"

#define RECV_STATE_IDLE        0
#define RECV_STATE_HDR_FOUND   1
#define RECV_STATE_LEN1_FOUND  2
#define RECV_STATE_LEN2_FOUND  3

TCPCompanionServer::TCPCompanionServer() : _server(WiFiServer()), _port(0), _poll_start_idx(0), _next_conn_id(1) {
  for (int i = 0; i < TCP_COMPANION_MAX_CLIENTS; i++) {
    _clients[i].state = RECV_STATE_IDLE;
    _clients[i].in_use = false;
    _clients[i].conn_id = 0;
  }
}

void TCPCompanionServer::begin(uint16_t port) {
  _port = port;
  _server.begin(port);
}

void TCPCompanionServer::stop() {
  _server.stop();
  for (int i = 0; i < TCP_COMPANION_MAX_CLIENTS; i++) {
    if (_clients[i].in_use) {
      _clients[i].client.stop();
      _clients[i].in_use = false;
    }
  }
}

void TCPCompanionServer::acceptNewClients() {
  while (_server.hasClient()) {
    WiFiClient incoming = _server.accept();
    if (!stillConnected(incoming)) continue;
    int slot = -1;
    for (int i = 0; i < TCP_COMPANION_MAX_CLIENTS; i++) {
      if (!_clients[i].in_use) {
        slot = i;
        break;
      }
    }
    if (slot >= 0) {
      _clients[slot].client = incoming;
      _clients[slot].in_use = true;
      _clients[slot].conn_id = _next_conn_id++;
      _clients[slot].stall.clear();
      if (_next_conn_id == 0) _next_conn_id = 1;   // 0 means not connected
      _clients[slot].state = RECV_STATE_IDLE;
      _clients[slot].rx_len = 0;
    } else {
      incoming.stop();
    }
  }
}

void TCPCompanionServer::pruneDisconnected() {
  for (int i = 0; i < TCP_COMPANION_MAX_CLIENTS; i++) {
    if (_clients[i].in_use && !stillConnected(_clients[i].client)) {
      _clients[i].client.stop();
      _clients[i].in_use = false;
      _clients[i].state = RECV_STATE_IDLE;
    } else if (_clients[i].in_use && _clients[i].stall.running() && !hasRoom(i) && _clients[i].stall.expired(millis())) {
      disconnectClient(i);
    }
  }
}

void TCPCompanionServer::disconnectClient(int client_index) {
  if (client_index >= 0 && client_index < TCP_COMPANION_MAX_CLIENTS && _clients[client_index].in_use) {
    _clients[client_index].client.stop();
    _clients[client_index].in_use = false;
    _clients[client_index].state = RECV_STATE_IDLE;
  }
}

bool TCPCompanionServer::isClientConnected(int client_index) const {
  if (client_index < 0 || client_index >= TCP_COMPANION_MAX_CLIENTS) return false;
  return _clients[client_index].in_use && stillConnected(_clients[client_index].client);
}

uint32_t TCPCompanionServer::connectionId(int client_index) const {
  return isClientConnected(client_index) ? _clients[client_index].conn_id : 0;
}

int TCPCompanionServer::connectedCount() const {
  int n = 0;
  for (int i = 0; i < TCP_COMPANION_MAX_CLIENTS; i++) {
    if (_clients[i].in_use && stillConnected(_clients[i].client)) n++;
  }
  return n;
}

size_t TCPCompanionServer::pollRecvFrame(uint8_t dest[], int* client_index_out) {
  acceptNewClients();
  pruneDisconnected();

  // Fair polling across active TCP clients: rotate the first slot we inspect
  // so one busy client cannot starve other connected clients.
  int start = _poll_start_idx;
  if (start < 0 || start >= TCP_COMPANION_MAX_CLIENTS) start = 0;

  for (int off = 0; off < TCP_COMPANION_MAX_CLIENTS; off++) {
    int idx = (start + off) % TCP_COMPANION_MAX_CLIENTS;
    if (!_clients[idx].in_use || !stillConnected(_clients[idx].client)) continue;
    TCPClientState* c = &_clients[idx];
    WiFiClient* cl = &c->client;

    while (cl->available()) {
      int b = cl->read();
      if (b < 0) break;

      switch (c->state) {
        case RECV_STATE_IDLE:
          if (b == '<') c->state = RECV_STATE_HDR_FOUND;
          break;
        case RECV_STATE_HDR_FOUND:
          c->frame_len = (uint8_t)b;
          c->state = RECV_STATE_LEN1_FOUND;
          break;
        case RECV_STATE_LEN1_FOUND:
          c->frame_len |= ((uint16_t)b) << 8;
          c->rx_len = 0;
          c->state = (c->frame_len > 0) ? RECV_STATE_LEN2_FOUND : RECV_STATE_IDLE;
          break;
        default:
          if (c->rx_len < MAX_FRAME_SIZE) c->rx_buf[c->rx_len] = (uint8_t)b;
          c->rx_len++;
          if (c->rx_len >= c->frame_len) {
            size_t copy_len = c->frame_len;
            if (copy_len > MAX_FRAME_SIZE) copy_len = MAX_FRAME_SIZE;
            memcpy(dest, c->rx_buf, copy_len);
            c->state = RECV_STATE_IDLE;
            if (client_index_out) *client_index_out = idx;
            _poll_start_idx = (idx + 1) % TCP_COMPANION_MAX_CLIENTS;
            return copy_len;
          }
          break;
      }
    }
  }
  _poll_start_idx = (start + 1) % TCP_COMPANION_MAX_CLIENTS;
  return 0;
}

size_t TCPCompanionServer::writeToClient(int client_index, const uint8_t src[], size_t len, FrameKind kind) {
  if (client_index < 0 || client_index >= TCP_COMPANION_MAX_CLIENTS || len > MAX_FRAME_SIZE) return 0;
  if (!_clients[client_index].in_use || !stillConnected(_clients[client_index].client)) return 0;

  uint8_t pkt[3 + MAX_FRAME_SIZE];
  pkt[0] = '>';
  pkt[1] = (len & 0xFF);
  pkt[2] = (len >> 8);
  memcpy(&pkt[3], src, len);
  // 0 if there is no room, so that the caller can try again (e.g. contact list).
  int fd = _clients[client_index].client.fd();
  bool ok = sendSocketFrame(pkt, 3 + len, kind, _clients[client_index].stall, millis(),
                            [fd]() { return socketHasRoom(fd); },
                            [fd](const uint8_t* buf, size_t n) { return socketSendNow(fd, buf, n); },
                            [this, client_index]() { disconnectClient(client_index); });
  return ok ? len : 0;
}

bool TCPCompanionServer::hasRoom(int client_index) const {
  if (!isClientConnected(client_index)) return false;
  bool room = socketHasRoom(_clients[client_index].client.fd());
  if (room) _clients[client_index].stall.clear();
  else _clients[client_index].stall.noRoom(millis());
  return room;
}
