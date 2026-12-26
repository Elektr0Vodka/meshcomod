# Companion Web Socket (PR 2 of 5) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The WebSocket server on 8765 can also serve browser sessions: with a one time ticket, places of their own, and sending that never holds up the radio.

**Architecture:** All rules (what a request may do, which place it gets, how frames are checked, what is queued or dropped) live in small headers without Arduino code and run in the native tests. `WebSocketCompanionServer` only connects them to sockets. Login state sits behind a small interface, so the server knows nothing about HTTP. The page and the login routes come in PR 3 and 4: until then no ticket can be issued, so every browser handshake ends in 401.

**Tech Stack:** C++17, Arduino ESP32 core 2.0.17, PlatformIO, googletest (`env:native`).

**Spec:** `docs/superpowers/specs/2026-12-25-companion-web-client-design.md`, sections 2.2, 4.1 to 4.3, 5.1, 7 and 9.

**Source:** agessaman/MeshCore `observer-firmware-dev` at `28a57bb2`, copy in `G:/mcw/agess`. Read only: never push or open anything there.

## Global Constraints

- One flag: `WITH_COMPANION_WEB=1`, set only in new envs. Without it nothing changes: no new setting, command, table size or behavior.
- Existing clients keep working without a ticket by default (`ws.auth open`), also in web builds.
- Pure headers include only standard C++ headers. No `Arduino.h`, no heap allocation.
- `heltec_v4_companion_radio_usb_tcp` may differ from `main` by at most 64 bytes of static RAM and 512 bytes of flash. `FIRMWARE_VER_CODE` stays 27.
- Ported files name agessaman, the repository and the commit in their header. `license.txt` is not touched.
- Branch `Feat/companion-web-socket`. Conventional commits, imperative, subject under 72 characters. No em or en dashes. No co-author trailers or generated footers. PRs only to Elektr0Vodka/meshcomod.
- Never two `pio` commands in the same project folder at once. Work only on `G:`. Set `PYTHONUTF8=1`.
- Only the companion. No repeater, room server or sensor work.
- Do not claim hardware results.

## Review Focus

- A message arrives while the page is connected but has not synced: the page gets it at its next sync, because a browser never counts as having received the live copy. (Task 5)
- A laptop goes to sleep with the page open: the radio keeps serving the other clients without a pause, and the place is free again after about 40 s. (Task 4)
- The page opens while both other WebSocket places are in use: nobody is disconnected. (Task 4)
- The connection drops while a message is waiting to be sent to the page: the page gets that message after it reconnects. (Task 5)
- The page loads 350 contacts over slow Wi-Fi: the list pauses and goes on, the session is not closed for a full queue. (Task 5)
- An old client sends a subprotocol header we do not know: it is accepted as today, not refused. (Task 2)

## Agents

| Work | Model | Effort | Why |
|---|---|---|---|
| Task 1, build | Sonnet | medium | Port with a small, tested change |
| Task 2 and 3, build | Sonnet | high | Pure logic, but exact rules |
| Task 4, build | Opus | high | Sockets, timing, two parsers in one server |
| Task 5, build | Opus | medium | Reply paths in `MyMesh` |
| Task 6, builds and changelog | Sonnet | low | Fixed steps |
| Review of tasks 1 to 3 | Opus | medium | Login and input from the network |
| Review of tasks 4 and 5 | Opus | high | A mistake costs other clients messages |
| Final review of the branch | Opus | high | Looks across all tasks |

## File Structure

| File | Responsibility |
|---|---|
| Create `examples/companion_radio/CompanionWebAuth.h` | Port. Sessions, tickets, lockout, sockets per session |
| Create `examples/companion_radio/CompanionWebRequest.h` | Port. Host and Origin checks |
| Create `src/helpers/esp32/WebSocketHandshake.h` | Parses an HTTP request, decides what it may do |
| Create `src/helpers/esp32/WebSocketFrames.h` | Checks and joins the frames of a browser |
| Create `src/helpers/esp32/WebSocketSendQueue.h` | What waits, what is dropped, when to close |
| Create `src/helpers/esp32/WebSocketSlots.h` | Which place a connection gets |
| Create `src/helpers/esp32/WebSocketBrowserGate.h` | Interface between the server and the login |
| Modify `src/helpers/esp32/WebSocketCompanionServer.{h,cpp}` | Uses them |
| Modify `src/helpers/esp32/MultiTransportCompanionInterface.{h,cpp}` | Browser places, pacing, OTA |
| Modify `src/helpers/BaseSerialInterface.h` | Two virtual methods with safe defaults |
| Modify `examples/companion_radio/MyMesh.{h,cpp}` | Mesh object in PSRAM, live copies, table sizes, private key, `ws.auth` |
| Modify `variants/heltec_v4/platformio.ini`, `companion_boards.ini` | New env, compiled by CI, not released |

The branch starts from `main`. Tasks 1 to 3 only add files and can run before PR 1 is merged. Merge `main` with PR 1 before task 4.

---

### Task 1: Login state and request checks (port)

**Files:**
- Create: `examples/companion_radio/CompanionWebAuth.h`, `examples/companion_radio/CompanionWebRequest.h`
- Test: `test/test_companion_web_auth/test_main.cpp` (from his file, without the Wi-Fi setup and password cases)

**Interfaces, produced:**

```cpp
class CompanionWebAuth {   // as his, except the socket part
public:
  static constexpr int MaxSockets = 2;
  bool bindSocket(const Token& owner, uint32_t conn);    // false if owner is no session or all places are taken
  void refreshSocket(uint32_t now, uint32_t conn);       // activity: keeps the owner's session alive
  bool socketRevoked(uint32_t conn) const;               // true if conn is bound and its session is gone
  void releaseSocket(uint32_t conn);
};
namespace CompanionWebRequest {
  // As his, without mDNS and Ethernet. Returns 0, 401, 403 or 421.
  int check(const char* host, const char* ip, const char* hostname, unsigned port, unsigned httpPort,
            bool post, bool upgrade, const char* origin, const char* protocol);
}
```

`conn` is `connectionId()` of our server: never 0 and never reused, so it takes the place of his generation.

- [ ] **Step 1: Bring over his test cases that apply, and add these**

```cpp
TEST(WebAuthSockets, LogoutClosesEverySocketOfThatSessionOnly) {
  // Two logins, a and b. bindSocket(a, 11), bindSocket(b, 12), then logout(a).
  EXPECT_TRUE(auth.socketRevoked(11));
  EXPECT_FALSE(auth.socketRevoked(12));
}
TEST(WebAuthSockets, ResetRevokesAllAndReleaseFreesThePlace) {
  // One login a. bindSocket(a, 11) and bindSocket(a, 12), so both places are taken.
  EXPECT_FALSE(auth.bindSocket(a, 13));
  auth.releaseSocket(11);
  EXPECT_TRUE(auth.bindSocket(a, 13));
  auth.reset();
  EXPECT_TRUE(auth.socketRevoked(12));
  EXPECT_TRUE(auth.socketRevoked(13));
}
TEST(WebAuthSockets, OpenSocketKeepsItsSessionForMoreThanADay) {
  // refresh every hour for 25 h: session still Ok; stop refreshing for 24 h: Denied
}
TEST(WebAuthTickets, TicketWorksOnceAndNotAfter30Seconds) {
  EXPECT_TRUE(auth.consume(now, ticket, owner));
  EXPECT_FALSE(auth.consume(now, ticket, owner));
  // new ticket, now + 30000
  EXPECT_FALSE(auth.consume(now + 30000, ticket2, owner));
}
TEST(WebRequest, HostAndOrigin) {
  using CompanionWebRequest::check;
  const char* P = "meshcore-companion-v1";
  EXPECT_EQ(0,   check("192.168.1.5:8765", "192.168.1.5", "radio", 8765, 80, false, true, "http://192.168.1.5", P));
  EXPECT_EQ(0,   check("RADIO:8765", "192.168.1.5", "radio", 8765, 80, false, true, "http://radio", P));
  EXPECT_EQ(421, check("evil.example:8765", "192.168.1.5", "radio", 8765, 80, false, true, "http://evil.example", P));
  EXPECT_EQ(401, check("192.168.1.5:8765", "192.168.1.5", "radio", 8765, 80, false, true, "http://evil.example", P));
  EXPECT_EQ(401, check("192.168.1.5:8765", "192.168.1.5", "radio", 8765, 80, false, true, "null", P));
  EXPECT_EQ(403, check("192.168.1.5", "192.168.1.5", "radio", 80, 80, true, false, nullptr, nullptr));
}
```

- [ ] **Step 2: Run** `pio test -e native -f test_companion_web_auth`. Expected: does not compile, the headers are missing.
- [ ] **Step 3: Port both headers.** Replace `_owner`, `_generation` and `_bound` by an array of `MaxSockets` entries `{ uint32_t conn; Token owner; }`, `conn` 0 meaning free. Everything else stays as he wrote it.
- [ ] **Step 4: Run the test again.** Expected: PASS.
- [ ] **Step 5: Commit** `feat(companion): port the web login state from agessaman`

---

### Task 2: Handshake rules

**Files:**
- Create: `src/helpers/esp32/WebSocketHandshake.h`
- Test: `test/test_websocket_handshake/test_main.cpp`

**Interfaces, produced:**

```cpp
struct WsRequest {
  bool complete;            // the empty line was found
  bool valid;               // GET, HTTP/1.1, no header repeated that must be unique
  bool upgrade;             // has a Sec-WebSocket-Key
  bool offers_browser;      // some Sec-WebSocket-Protocol value contains meshcore-companion-v1
  bool exact_protocol;      // exactly one such header with exactly that value
  char key[129], version[4], host[64], origin[80], ticket[33];
};
void wsParseRequest(const char* text, size_t len, WsRequest& out);

enum class WsVerdict : uint8_t { InfoPage, Legacy, Browser, Unauthorized };
// `gate_ok` is called at most once, and only when everything else is right.
template <class Gate> WsVerdict wsDecide(const WsRequest& r, bool require_ticket, bool web_build, Gate gate_ok);
```

A value that does not fit its field counts as missing, so a cut value can never pass a check. `ticket` is only filled for the path `/companion?t=<32 hex digits>`.

- [ ] **Step 1: Write the failing tests**, one per row, with the request texts of a current Chrome, Firefox and Home Assistant client:

| Request | `require_ticket` false | true |
|---|---|---|
| Plain GET | InfoPage | InfoPage |
| Upgrade, no protocol header | Legacy | Unauthorized |
| Upgrade, unknown protocol `chat` | Legacy | Unauthorized |
| Upgrade, `meshcore-companion-v1`, all right, gate yes | Browser | Browser |
| Same, gate no | Unauthorized | Unauthorized |
| Same, no Origin, no Host, version 8, no ticket, wrong path, ticket of 31 characters | Unauthorized, gate not called | Unauthorized, gate not called |
| `meshcore-companion-v1, chat`, or the header twice | Unauthorized, gate not called | Unauthorized, gate not called |
| `web_build` false, any upgrade | Legacy | Legacy |

Also: header names in any case, spaces and tabs after the colon, two Host headers (`valid` false, Unauthorized for a browser), a request cut at every length (never `complete`, no read past `len`), and a 1535 byte request.

- [ ] **Step 2: Run** `pio test -e native -f test_websocket_handshake`. Expected: does not compile.
- [ ] **Step 3: Implement.** A request that is not `valid` but does not offer the browser protocol keeps today's outcome: Legacy if it has a key, else InfoPage.
- [ ] **Step 4: Run again.** Expected: PASS.
- [ ] **Step 5: Commit** `feat(companion): decide what a WebSocket request may do`

---

### Task 3: Frames, send queue and places

**Files:**
- Create: `src/helpers/esp32/WebSocketFrames.h`, `WebSocketSendQueue.h`, `WebSocketSlots.h`
- Test: `test/test_websocket_browser/test_main.cpp`

**Interfaces, produced:**

```cpp
enum class WsEvent : uint8_t { None, Frame, Ping, Closed, Fail };
template <int MAX_FRAME> class WsBrowserReader {
public:
  void reset();
  WsEvent feed(uint8_t b);            // one byte from the socket
  const uint8_t* data() const;        // Frame: the joined frame. Ping: the data to send back
  size_t len() const;
  uint16_t closeCode() const;         // Fail: 1002, 1003 or 1009. Closed: the code to answer with
};

enum class WsPush : uint8_t { Queued, Dropped, Overflow };
template <int FRAMES, int MAX_FRAME> class WsSendQueue {
public:
  void reset();
  WsPush push(const uint8_t* frame, size_t len);
  WsPush pushControl(uint8_t opcode, const uint8_t* data, size_t len);   // pong and close, own place
  bool nearlyFull() const;                          // more than half in use: contact lists wait
  // Hands bytes to send(const uint8_t*, size_t) -> int (sent, 0 = no room, -1 = broken).
  // Keeps the position after a short write. Returns false if broken.
  template <class Send> bool flush(Send send);
};

struct WsSlotView { bool in_use; uint32_t accept_ms; };
int wsLegacySlot(const WsSlotView* s, int n, uint32_t now);   // a free one, else the oldest
int wsBrowserSlot(const WsSlotView* s, int n);                // a free one, else -1 (close with 4001)
```

- [ ] **Step 1: Write the failing tests**

Reader:
- A masked binary frame of 1, 125, 126 and 176 bytes gives `Frame` with the same bytes. 177 bytes gives `Fail` 1009 at the length, before the data.
- Three parts (binary, continuation, continuation with FIN) give one `Frame`. A ping between the parts gives `Ping` and does not disturb the joined frame.
- `Fail` 1002: no mask, a reserved bit, an unknown opcode, a continuation without a start, a new binary frame inside a split one, a control frame that is split or longer than 125.
- `Fail` 1003: a text frame, and an empty binary message. `Fail` 1009: 64 bit length, and parts that are too long together.
- A close frame with code 1000 gives `Closed` with 1000. An empty one gives 1000. One data byte, or code 1005, gives `Fail` 1002.
- All of this again with the input cut at every byte.

Queue:
- Eight frames are `Queued`, the ninth is `Overflow`. Order and headers (`0x82`, length, no mask) are right for 125 and 126 bytes.
- `PUSH_CODE_LOG_RX_DATA` (0x88) is `Dropped` when four or more frames wait, and `Queued` below that.
- `nearlyFull()` is false at four and true at five.
- `flush` with a sender that takes 1, 3 or 200 bytes at a time gives the same stream. After 0 it goes on where it stopped. A pong goes between frames, never inside one.

Places: a free place first; the oldest legacy place with `millis()` rollover; -1 when both browser places are taken.

- [ ] **Step 2: Run** `pio test -e native -f test_websocket_browser`. Expected: does not compile.
- [ ] **Step 3: Implement the three headers.** Fixed buffers only: one frame in the reader plus 125 bytes for control data, eight frames plus one control frame in the queue.
- [ ] **Step 4: Run again.** Expected: PASS.
- [ ] **Step 5: Commit** `feat(companion): add frames, send queue and places for browsers`

---

### Task 4: Browser places in the server, and the V4 env

**Files:**
- Create: `src/helpers/esp32/WebSocketBrowserGate.h`
- Modify: `src/helpers/esp32/WebSocketCompanionServer.{h,cpp}`, `src/helpers/esp32/MultiTransportCompanionInterface.{h,cpp}`, `variants/heltec_v4/platformio.ini`, `companion_boards.ini`, `examples/companion_radio/MyMesh.h`
- Test: `test/test_companion_client_ids/test_main.cpp` (default ids of the new places)

**Interfaces, produced:**

```cpp
class WebSocketBrowserGate {          // implemented in examples/companion_radio, called from the main loop
public:
  virtual ~WebSocketBrowserGate() {}
  virtual bool admit(const WsRequest& r, uint32_t conn) = 0;   // Host, Origin, then the ticket; binds conn
  virtual bool revoked(uint32_t conn) = 0;                     // also counts as activity
  virtual void closed(uint32_t conn) = 0;
};
// WebSocketCompanionServer, web builds only
void setBrowserGate(WebSocketBrowserGate* gate);   // null: every browser gets 401
void setRequireTicket(bool on);                    // on: also closes connected legacy clients
bool isBrowser(int client_index) const;
void setDirectWrites(bool on);                     // during an HTTPS update the queue is not emptied by the loop
```

**Rules:**
- Indexes 0 and 1 stay the places for other WebSocket clients. Browsers get `WS_COMPANION_MAX_CLIENTS` and up, `WS_BROWSER_MAX_CLIENTS` of them (default 2). Reply targets stay `REPLY_TARGET_WS_0 + index`, and the default ids for the new places are `web0` and `web1`.
- A new connection first waits in one of two handshake places, which hold the only request buffers. That is why the places themselves need none in web builds, and why opening a page pushes nobody out. When both are busy, new connections wait in the listen queue. The 5 s limit stays.
- `Browser`: 101 with `Sec-WebSocket-Protocol: meshcore-companion-v1`. If no place is free, answer 101 and close with 4001 `busy`, because a browser cannot read the reason from a refused handshake.
- A browser socket is never written directly from a caller: `writeToClient` puts the frame in its queue and returns `len`. The poll loop empties the queues without waiting, using the helper from PR 1 (`SocketSendNow.h`). `Overflow` closes with 1013 `queue full`.
- `setDirectWrites(true)` from `prepareForHttpOta`, `false` from `restoreAfterHttpOta`. In between, a write tries to empty the queue at once, for 120 ms at most.
- `writeToAllClients` counts only legacy clients in its result.
- Keepalive for browsers: idle 10 s, interval 10 s, 3 probes. After every accepted browser, `TCP_NODELAY`.
- A revoked session closes its socket with 1008. The gate is asked once a second per browser, not on every pass.
- Without `WITH_COMPANION_WEB` the code compiles to today's server.

**Env:**

```ini
; The usb_tcp companion plus the built-in web client (docs/companion_web.md from PR 5).
[env:heltec_v4_companion_radio_usb_tcp_web]
extends = env:heltec_v4_companion_radio_usb_tcp
build_flags =
  ${env:heltec_v4_companion_radio_usb_tcp.build_flags}
  -D WITH_COMPANION_WEB=1
```

`COMPANION_MESH_IN_PSRAM` is set at the end of `MyMesh.h` for MQTT builds on boards with PSRAM. Extend that condition to `WITH_COMPANION_WEB`, and check that nothing else in the code takes the macro as a sign of an MQTT build. Add the env to `pr_check_extra`, not to the board section, so that it is not released.

**From the reviews of tasks 2 and 3, first:**
- `WebSocketHandshake.h`: the key ends at the first NUL or CR, as in today's server. A protocol header with blanks before the colon makes `valid` false and sets `offers_browser`; `Key :` stays no key. The comment on `valid` also names folded lines. Tests for each.
- `WebSocketSendQueue.h`: add `bool empty() const`. A closing browser keeps its socket until the queue is empty, for at most 2 s, so that 1008, 1013 and 4001 arrive.
- `WebSocketFrames.h`: a control frame with a 64 bit length stays 1002. Say so in a comment.
- Ask `wsDecide` only when `r.complete` is true. Read `millis()` at the moment a place is chosen.
- Close the socket when `bindSocket` fails, and call `releaseSocket` on every close.

- [ ] **Step 1: Add failing tests** for the default ids `web0` and `web1`, and that ids of legacy places do not change.
- [ ] **Step 2: Implement.** Keep the legacy parser as it is, in its own branch.
- [ ] **Step 3: Run** the native tests of tasks 2 to 4. Expected: PASS.
- [ ] **Step 4: Build** `heltec_v4_companion_radio_usb_tcp_web`, then `heltec_v4_companion_radio_usb_tcp`. Note both sizes. Run `python scripts/companion_boards.py check`. Expected: OK.
- [ ] **Step 5: Commit** `feat(companion): give browsers their own places on the WebSocket`

---

### Task 5: Browsers in the protocol code

**Files:**
- Create: `examples/companion_radio/CompanionBrowserPolicy.h`
- Modify: `src/helpers/BaseSerialInterface.h`, `src/helpers/esp32/MultiTransportCompanionInterface.{h,cpp}`, `examples/companion_radio/MyMesh.{h,cpp}`, `examples/companion_radio/main.cpp`
- Test: `test/test_companion_browser_policy/test_main.cpp`, `test/test_companion_history_cursor/`

**Interfaces, produced:**

```cpp
// BaseSerialInterface.h
virtual bool isBrowserTarget(int target) const { (void)target; return false; }
virtual bool isBrowserClientId(const char* id) const { (void)id; return false; }

// CompanionBrowserPolicy.h
bool browserGetsBroadcast(uint8_t code);     // false for 7, 8, 16, 17 and 27, true for the rest
enum class CliOrigin : uint8_t { Usb, Ble, Tcp, WebSocket, Browser, Screen };
bool mayChangeWebSecurity(CliOrigin o);      // only Usb and Ble
```

**Rules:**
- A browser gets no live copy of a message, only the "message waiting" push. So `advanceHistoryClientsAfterV3Broadcast` must skip clients for which `isBrowserClientId` is true. Otherwise the page would lose exactly the messages that arrive while it is open.
- Web builds: `MAX_HISTORY_CLIENTS` 16. The protocol table has the same size: with browsers up to 9 clients can be connected at once, more than the 8 places of today.
- `CMD_EXPORT_PRIVATE_KEY` and `CMD_IMPORT_PRIVATE_KEY` answer `RESP_CODE_DISABLED` to a browser.
- A reply to `CMD_SYNC_NEXT_MESSAGE` for a browser is only queued when `writeFrame` returns, so it does not count as delivered yet. Remember its history number per connection, and commit it when the next `CMD_SYNC_NEXT_MESSAGE` comes in on the same connection. Forget it when the connection changes. After a lost connection the page then gets the message again, and it filters duplicates. Other clients keep today's rule.
- `CMD_SYNC_SINCE` writes all matches in one loop. For a browser that would overflow the queue, so it answers `RESP_CODE_ERR` with `ERR_CODE_UNSUPPORTED_CMD` there. Check first that his page does not use it.
- The gate reads `millis()` after it has taken the mutex, never before. An older value wraps and would log out live sessions.
- Contact lists wait while `isWriteBusyFor(target)`, which for a browser is `nearlyFull()`.
- `ws.auth`: NVS value, default open. `get ws.auth` for every local client. `set ws.auth open` and `set ws.auth ticket` only for `Usb` and `Ble`, others get `ERR: only over USB or Bluetooth`. Works at once. The origin is worked out where a command frame comes in and passed to `handleMeshcomodCommand`, never read back from the last reply target. There are two command paths, and `ws.auth` must work in both: the Meshcomod chat (`handleMeshcomodCommand`) and the local console, command 66 (`handleCommand`), which the page uses.
- The gate in `main.cpp` joins `CompanionWebRequest::check` and `CompanionWebAuth` under one mutex, because PR 3 calls the login from another task. The address is the current Wi-Fi address, the name is `WiFi.getHostname()`.

- [ ] **Step 1: Write the failing tests:** the code list above for all 256 values; the origin table for all six origins; a browser cursor that stays at 10 while broadcast 11 moves a normal client from 10 to 11, and then delivers 11 at its sync; a reply that was queued when the connection closed is delivered again to the same id on a new connection, and is not repeated on the same one. Add the missing cases to `test_companion_web_auth`: hosts `rad` and `192.0.2.1`, origin `http://rad`, and an empty hostname.
- [ ] **Step 2: Implement.**
- [ ] **Step 3: Run** all native suites of the companion. Expected: PASS.
- [ ] **Step 4: Build** the web env. Expected: SUCCESS.
- [ ] **Step 5: Commit** `feat(companion): treat browsers as their own kind of client`

---

### Task 6: Changelog, builds and size

- [ ] **Step 1:** Add under **Unreleased** in `changelog_ev.md`: what the web env can do so far, that no ticket can be issued yet, `ws.auth`, credit to agessaman, and the test status.
- [ ] **Step 2:** Run the full native suite.
- [ ] **Step 3:** Build, one after the other: `heltec_v4_companion_radio_usb_tcp_web`, `heltec_v4_companion_radio_usb_tcp`, `Heltec_v3_companion_radio_usb_tcp`, `heltec_v4_tft_companion_radio_usb_tcp_touch` (short build paths on Windows).
- [ ] **Step 4:** Table with flash and static RAM of each env against `main`. Check the limit in Global Constraints.
- [ ] **Step 5: Commit** `docs: add the browser WebSocket to the changelog`

## To check on hardware

- With the web env: the meshcomod web app, Home Assistant, RTFM-EV and the phone work as before.
- `set ws.auth ticket` over USB refuses the web app, and is refused over TCP. Back to `open`: it works again.
- A WebSocket client that offers `meshcore-companion-v1` gets 401 and disconnects nobody.
- Free heap and largest block with the web env, next to the numbers of the normal env.
