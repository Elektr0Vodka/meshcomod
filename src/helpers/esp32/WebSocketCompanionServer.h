#pragma once

#include "../BaseSerialInterface.h"
#include "../SocketFrameWrite.h"
#include <WiFi.h>
#ifdef WITH_COMPANION_WEB
#include "WebSocketBrowserGate.h"
#include "WebSocketFrames.h"
#include "WebSocketSendQueue.h"
#endif

#ifndef WS_COMPANION_MAX_CLIENTS
#define WS_COMPANION_MAX_CLIENTS  2
#endif

#ifndef WS_HANDSHAKE_MAX_LEN
#define WS_HANDSHAKE_MAX_LEN  1536
#endif

#ifndef WS_HANDSHAKE_TIMEOUT_MS
#define WS_HANDSHAKE_TIMEOUT_MS  5000
#endif

// Web builds keep separate places for browsers, after those for the other clients. No other client gets one.
#ifndef WITH_COMPANION_WEB
#define WS_BROWSER_MAX_CLIENTS  0
#elif !defined(WS_BROWSER_MAX_CLIENTS)
#define WS_BROWSER_MAX_CLIENTS  2
#endif
#define WS_ALL_CLIENTS  (WS_COMPANION_MAX_CLIENTS + WS_BROWSER_MAX_CLIENTS)

// Per-client: HTTP upgrade handshake or WebSocket mode with companion state machine (plain ws:// only).
struct WSClientState {
  mutable WiFiClient client;
  bool in_use;
  uint32_t accept_ms;
  uint32_t conn_id;    // set on accept, never 0
  StallTimer stall;    // runs while a frame could not be sent for lack of room

  bool handshake_done;
#ifndef WITH_COMPANION_WEB   // else in WSHandshake
  uint16_t handshake_len;
  char handshake_buf[WS_HANDSHAKE_MAX_LEN];
#endif

  uint8_t ws_state;
  uint8_t ws_opcode;
  uint64_t ws_payload_len;
  uint32_t ws_payload_read;
  uint8_t ws_mask[4];

  uint8_t comp_state;
  uint16_t comp_frame_len;
  uint16_t comp_rx_len;
  uint8_t comp_rx_buf[MAX_FRAME_SIZE];
};

#ifdef WITH_COMPANION_WEB
// A new connection waits here until its request shows what it is, so it pushes nobody out before that.
struct WSHandshake {
  WiFiClient client;
  bool in_use = false;
  bool waits_for_place;   // a browser, with its request complete
  uint32_t accept_ms;
  uint16_t len;
  char buf[WS_HANDSHAKE_MAX_LEN];
};

struct WSBrowserState {
  mutable WiFiClient client;
  bool in_use = false;
  bool closing;        // a close frame waits in the queue or was sent; for the callers the client is gone
  bool peer_closed;    // its close frame was read, so nothing more comes in
  uint32_t accept_ms;
  uint32_t close_ms;   // since when it is closing
  uint32_t gate_ms;    // when the gate was last asked
  uint32_t conn_id;
  StallTimer stall;    // runs while the queue makes no progress
  WsBrowserReader<MAX_FRAME_SIZE> reader;
  WsSendQueue<8, MAX_FRAME_SIZE> queue;
};
#endif

// WebSocket server for companion protocol. Same logical protocol as TCP; transport is RFC 6455 (plain WS).
class WebSocketCompanionServer {
public:
  WebSocketCompanionServer();

  void begin(uint16_t port);
  void stop();
  /** Close only the listen socket; existing WebSocket clients stay connected. */
  void pauseListen();
  /** Re-open listen socket after pauseListen(); no-op if already listening. */
  void resumeListen();

  size_t pollRecvFrame(uint8_t dest[], int* client_index_out);
  /** Accept new clients and prune disconnects; call from main loop for timely handshakes. */
  void tickHandshake();

  /** Never waits: returns 0 if the client has no room now, see FrameKind. Drops the client if only a part of the
   *  frame could be sent. */
  size_t writeToClient(int client_index, const uint8_t src[], size_t len, FrameKind kind = FrameKind::Reply);
#ifdef WITH_COMPANION_WEB
  // Browsers have the indexes from WS_COMPANION_MAX_CLIENTS. writeToClient() only puts the frame in their queue,
  // tickHandshake() and pollRecvFrame() send it. If the queue is full, writeToClient() first sends what the socket
  // takes without waiting. If that makes no room, the browser is closed.
  bool isBrowser(int client_index) const {
    return client_index >= WS_COMPANION_MAX_CLIENTS && client_index < WS_ALL_CLIENTS;
  }
  /** Null: every browser gets 401. */
  void setBrowserGate(WebSocketBrowserGate* gate) { _gate = gate; }
  /** On: only browsers with a ticket are accepted, and the connected other clients are closed. */
  void setRequireTicket(bool on);
  /** On while the main loop does not run (HTTPS update): writeToClient() tries to empty the queue of a browser. */
  void setDirectWrites(bool on) { _direct_writes = on; }
#endif

  bool isClientConnected(int client_index) const;
  // Connected and able to take a bulk frame now. A client without room for StallTimer::LIMIT_MS is dropped by the next poll.
  bool hasRoom(int client_index) const;
  int connectedCount() const;
  /** Id of the connection in this slot, new for every accepted client; 0 if not connected or handshake not done. */
  uint32_t connectionId(int client_index) const;
  void disconnectClient(int client_index);

private:
  WiFiServer _server;
  mutable WSClientState _clients[WS_COMPANION_MAX_CLIENTS];
  uint16_t _port;
  bool _listening;
  int _poll_start_idx;
  uint32_t _next_conn_id;   // keeps counting across stop() and begin()

  void acceptNewClients();
  void pruneDisconnected();
#ifndef WITH_COMPANION_WEB
  bool doHandshake(int idx);
#endif
  bool sendNow(int idx, const uint8_t* buf, size_t len, FrameKind kind);   // all of it or nothing, see SocketFrameWrite.h

#ifdef WITH_COMPANION_WEB
  WSHandshake _handshakes[2];
  WSBrowserState _browsers[WS_BROWSER_MAX_CLIENTS];
  WebSocketBrowserGate* _gate = nullptr;
  bool _require_ticket = false;
  bool _direct_writes = false;

  uint32_t nextConnId();
  void tickBrowsers();
  void readHandshake(WSHandshake& h);
  bool answerHandshake(WSHandshake& h, const WsRequest& r);   // false: ask again in the next pass
  bool placeMayGetFree();
  bool browserWaits() const;
  void startLegacy(WSHandshake& h);
  void startBrowser(WSHandshake& h, int place, uint32_t conn);
  void tickBrowser(WSBrowserState& b);
  size_t pollBrowser(WSBrowserState& b, uint8_t dest[]);
  void discardInput(WSBrowserState& b);
  size_t writeToBrowser(WSBrowserState& b, const uint8_t src[], size_t len);
  // Never waits and never drops the browser. That the socket is broken shows in its next connected().
  void flushBrowser(WSBrowserState& b);
  void closeBrowser(WSBrowserState& b, uint16_t code, const char* reason);   // starts closing, see tickBrowser()
  void dropBrowser(WSBrowserState& b);    // at once
#endif
};
