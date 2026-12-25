# Built-in web client for the companion: design

Status: waiting for approval. No firmware code has been written.
Checked against the code of this repo at `ef995686` and agessaman/MeshCore `observer-firmware-dev` at `28a57bb2`.

## 1. Goal

The radio serves its own web client on port 80. You open `http://<radio-ip>/`, log in, and
chat, manage contacts and channels, and change settings. It runs next to RTFM-EV on TCP 5000,
the phone app on Bluetooth, USB, and other WebSocket clients, all at the same time.

The page and the login come from agessaman's companion web client. The transports and the
message history stay ours.

Success means:

- Opening, using or closing the page never costs another client a message, a reply or its connection.
- An env without the build flag gets no web code. The only exception is the session fix PR, if question 1 is answered that way.
- OTA by upload and OTA by manifest work as they do today.

Not in the first version: his Wi-Fi setup portal, his observer settings page, HTTPS, mDNS,
a combined `_mqtt` plus web env, and boards other than the Heltec V4 and V3.

## 2. What I found

These points shape the design. All come from reading the code, not from a hardware test.

### 2.1 Problems in our code today, with or without the page

| # | Problem | Where | Effect |
|---|---|---|---|
| F1 | The first message after a boot is never returned by message sync. The history starts numbering at 0 and a new client starts at "last seen = 0", so `seq > last` skips it. A new client on a full history skips the oldest message the same way. | `MyMesh.cpp` 1101, 1195, 1206, 2491 | Hidden for clients that accept the live copy. The page only takes a live copy while a sync request is open, so it would usually lose the message. |
| F2 | Replies from remote nodes (login, status, telemetry, neighbors, path discovery, trace) and frames without a request (control data, used by the nearby scan) go to whichever client sent a command last, not to the one that asked. | `onContactResponse`, `onContactPathRecv`, `onControlDataRecv`, `onTraceRecv` | You log in to a repeater in the browser, RTFM-EV sends any command, and RTFM-EV gets the login reply. The browser times out. |
| F3 | There is one pending remote request for all clients. A new one from any client cancels it (`clearPendingReqs`). | `MyMesh.h` 356 | A request from one client makes another client's request fail. |
| F4 | `CMD_APP_START` from any client stops a contact list that is being sent to another client, which then never gets its end marker. | `MyMesh.cpp` 2812 | A phone that connects while the page loads its contacts makes the page time out. The reverse also happens. |
| F5 | A contact list keeps running after its client is gone, with up to 10 attempts, 5 ms apart, per contact. A new client on the same slot receives the rest until its own `CMD_APP_START`. On a WebSocket slot this can even land in the new handshake. | `checkSerialInterface` | About 45 ms of delay per contact. Wrong data for the new client. |
| F6 | The client id of a TCP or WebSocket slot is not cleared when the slot gets a new client. | `MultiTransportCompanionInterface::_client_ids` | A new client that sends `CMD_DEVICE_QUERY` before `CMD_APP_START` (the page does) changes the protocol version of the previous client. |
| F7 | The table with protocol versions holds 8 clients and never removes one. The default ids alone can take 7. | `setClientTargetVer`, `setClientAppName` | Every browser id takes a place for good. When it is full, a new older client is treated as a modern one and gets frames it may not understand. |

### 2.2 What the page assumes

| Assumption in his page | Ours | Solution |
|---|---|---|
| One WebSocket message is one bare frame | Port 8765 expects `<` + length in front of inbound frames. Outbound is already bare. | The framing follows the subprotocol (section 4.2). |
| Messages arrive only as an answer to `CMD_SYNC_NEXT_MESSAGE` | We also broadcast each new message live (codes 16, 17 and 27) | If a sync request is open, the page takes a live copy as its answer. Every later answer then shifts by one, which causes duplicates and can lose a message. Browser sessions do not get live copies, only the "message waiting" push (section 4.3). |
| It is the only client that empties the queue | Each client has its own position in a 128 message history | This is better for us: the page takes nothing away from others. It needs its own client id (section 4.3). |
| One tab | Several tabs are possible | Tabs number their stored messages separately in the same IndexedDB, so they overwrite each other. Only one tab per browser stays active (section 6). |
| Settings do not change behind its back | The phone can change them | `CMD_SET_OTHER_PARAMS` is a list of fields in a fixed order. The page sends everything up to the last changed field, and takes the earlier ones from memory. The page must read them again just before saving. |
| Close code 4001 means that another client owns the radio | Nobody owns the radio | 4001 only means that all browser places are taken. The text changes. |

### 2.3 The password protects the page, not the radio

TCP 5000 and WebSocket 8765 take any client without a password today, and stay that way by
default. Such a client can read messages, change settings, read the Wi-Fi password
(`get wifi.pwd`), and export the private key (`CMD_EXPORT_PRIVATE_KEY`). The web password
does not change that. The docs will say so plainly.

Two rules follow:

- The web password commands must refuse TCP and WebSocket. Otherwise anyone on the LAN could read the password through port 5000.
- They must not work through the "Meshcomod" chat contact either. Its replies go into the shared history, which every client can read.

## 3. Approaches

### WebSocket side

| | Approach | For | Against |
|---|---|---|---|
| **A (recommended)** | Teach our server on 8765 the subprotocol and the ticket | One WebSocket server, one client table, one place for reply routing. Existing clients follow the same path as now. | We write the frame checks ourselves. |
| B | Add his `SerialWebSocketInterface` as a second server on port 80 | 8765 is not touched | Built for a single client, runs on another task, and adds a second client table and second set of queues. Routing, history and OTA would all need to know about both. |
| C | Merge his branch | None for this goal | Brings in his observer and his exclusive session. You ruled this out. |

### Port 80 and OTA

| | Approach | For | Against |
|---|---|---|---|
| **A (recommended)** | Hand over: the web client stops before OTA takes port 80 | The OTA code stays as it is and gets the memory back | The page is gone until the reboot |
| B | Share one server and add `/update` to it | The page stays up | The upload page has no login today. Sharing puts it on the web client's address, or forces us to change ElegantOTA. |

## 4. WebSocket on 8765

### 4.1 Handshake

| Request | `ws.auth open` (default) | `ws.auth ticket` |
|---|---|---|
| No `meshcore-companion-v1` offered | Accepted, exactly as today | 401 |
| `meshcore-companion-v1` offered, with valid Host, Origin and ticket | 101, subprotocol returned | 101, subprotocol returned |
| `meshcore-companion-v1` offered, anything wrong or missing | 401 | 401 |
| Plain HTTP GET | Info page, as today | Info page, as today |

- The path is `/companion?t=<ticket>`. The ticket is checked last and works once.
- A client that offers the subprotocol never falls back to the open path.
- `ws.auth` is the opt-in setting. It is stored in NVS and can only be changed over USB or Bluetooth.
- With `ws.auth ticket`, the meshcomod web app and Home Assistant can no longer use 8765. TCP 5000 stays open, because RTFM-EV needs it. `tcp off` is no solution: it also stops the WebSocket server.
- The setting only exists in web builds.

### 4.2 Framing for browser sessions

- One binary message is one frame of 1 to 176 bytes. Split messages are put back together.
- Close codes: 1002 protocol error, 1003 text or empty message, 1009 too long, 1013 cannot keep up, 4001 no free browser place.
- Ping is answered with pong, and close with close. Our server ignores both today.
- TCP keepalive (10 s, 3 probes) removes a browser that disappeared, after about 40 s.
- Existing clients keep the current parser.

### 4.3 Working next to other clients

- **Places.** Web builds have 2 places for browsers and keep the 2 for other WebSocket clients. A new connection waits in a separate handshake place until its type is known, so opening the page cannot push out Home Assistant. Other WebSocket clients keep today's rule (the oldest makes room). A third browser gets 4001 and keeps retrying.
- **Client id.** The page sends its own id in `CMD_APP_START` (`web-` plus 16 hex digits, kept in localStorage). That gives it its own place in the history after a reconnect, whatever slot it lands on.
- **Default ids.** The table of default ids gets entries for the browser places. They count only until the page sends its own id.
- **History table.** It holds 8 clients, and 16 in web builds. When full, the one furthest behind is dropped and starts again at the oldest stored message. The page already filters duplicates.
- **Live copies.** Browser sessions do not get codes 7, 8, 16, 17 and 27 as a broadcast. All other pushes stay.
- **Slow browsers.** A blocked `WiFiClient::write` can wait 10 s, and some callers retry it 10 times. The whole main loop stands still meanwhile. Browser sessions therefore get a send queue of 8 frames and never block. RX log pushes are dropped when the queue is half full. Contact lists wait while the queue is more than half full, so a long list cannot overflow it. If another reply does not fit, the session closes with 1013 and the page reconnects.
- **Slow other clients.** A TCP or other WebSocket client that disappears can still block the loop, and with it the page, as it does today. Changing that touches every env, so it is not part of this work.
- **Private key.** `CMD_EXPORT_PRIVATE_KEY` and `CMD_IMPORT_PRIVATE_KEY` answer "disabled" to browser sessions. His build removes both commands for everyone. Ours keeps them for the other transports.

### 4.4 Session fixes (F1 to F7)

- F1: number from 1, and start a new client at one before the oldest stored message.
- F2, F3: one pending request per client instead of one for the whole radio, with kind, match key and connection number. A new request only replaces the same client's previous one, as today, so the table cannot fill up and needs no expiry. The login from the touch screen gets its own entry. A reply for a client that has left is dropped.
- F2, same node: login and status replies carry no usable tag, only the node. If two clients wait for the same node, both get the reply. That is correct, because a login belongs to the radio, not to the client.
- F2, trace: trace results (`onTraceRecv`) also go to the last sender today. They become a fifth request kind, matched on the trace tag.
- F2, no match: frames that nobody asked for (control data, raw data, unknown responses, foreign traces) go to all clients. Today only the last sender gets them.
- F4, F5: one contact list per client, sent in turns. A list is only a position, a filter and a timestamp, so this costs about 20 bytes per client. A phone and the page can load contacts at the same time, and `CMD_APP_START` only stops the client's own list. A list stops when its client leaves.
- F6: clear the id when a slot gets a new client.
- F7: when the table is full, replace the entry of a client that is not connected.

Answering "busy" to the second client was the simpler option. I dropped it because the phone's
list only succeeds today because `CMD_APP_START` cancels the running one. With "busy", a phone
that connects at the wrong moment would get an error it does not get today.

Stays shared between all clients, and is documented: the session flood scope (`CMD_SET_FLOOD_SCOPE`)
and message signing. Messages sent by one client do not show up in the others, as today.

## 5. HTTP server and login on port 80

### 5.1 Routes

Same API as his: `GET /`, `POST /api/login`, `POST /api/logout`, `GET /api/session`,
`POST /api/ws-ticket`. The page then needs no changes for login.

We keep his Host check (IP or Wi-Fi hostname, otherwise 421), his Origin check on every POST
(403), his cookie flags, the lockout (5 s after 5 failures, doubling to 300 s), 4 sessions
and 4 tickets of 30 s. One change: his login code ties one socket to a session, ours must
handle one per browser place. Logout, expiry and a new password close all sockets of the
sessions they end.

The library handles HTTP on its own task and our WebSocket runs on the main loop. Login
state gets a mutex, and the HTTP side never touches the mesh or the client table.

### 5.2 Password

12 random characters on first boot, stored in `/web_auth` on SPIFFS with his safe write.
It is printed on USB at every boot until the first login. If the file cannot be read, login
stays off. A factory reset creates a new password.

### 5.3 Commands

| Command | Where it works |
|---|---|
| `get web.password`, `set web.password <8-64 chars>`, `web.password reset` | USB and Bluetooth only |
| `get ws.auth` | Any local client |
| `set ws.auth open`, `set ws.auth ticket` | USB and Bluetooth only |
| `get web.enabled`, `set web.enabled 0`, `set web.enabled 1` | Any local client |
| `get web.status` (on or off, address, browsers, free heap, largest block, lowest heap) | Any local client |

None of them work from the mesh. `web.enabled` is stored in NVS and works without a reboot.
Turning it off closes the browser sessions and the port 80 listener, and leaves 8765 alone.
If TCP is off, there is no WebSocket, and the page says so.

The USB text console and Bluetooth reach the same command function, so the caller is passed
along explicitly. The last reply target is not reliable for this. On a board with a
display the Bluetooth PIN is random after every boot, unless you set one. Without a detected
display it is `123456`, so the docs advise setting a PIN there.

### 5.4 OTA

| Event | What the web client does |
|---|---|
| `ota start` (upload) | Closes the port 80 listener before `startOTAUpdate` opens its own. Stays closed until the reboot. The WebSocket stays up, so the page can show the answer. |
| `ota update`, `ota url` | Closes the listener in `prepareForHttpOta` to free memory. Comes back in `restoreAfterHttpOta` if the update fails. |
| Short Wi-Fi drop | Nothing. The listeners stay open today and keep working after the reconnect. |
| Wi-Fi turned off, or fully restarted after several failed attempts | Listener closes and opens again together with the TCP and WebSocket servers. |

During `ota update` only the client that started it stays connected, as today. If RTFM-EV starts
it, the page loses its connection and shows "Offline" until the radio is back. If the page starts
it, RTFM-EV and Bluetooth are disconnected.

- Port 80 can be refused for a while after closing, because old connections linger. `ESP32TcpBindReuse.cpp` solves that, but only compiles in `_mqtt` builds. Web builds need the same source file and linker option. Its guard gets widened through the vendor patches, so a refresh of the observer code keeps the change.
- `ota start` reports "Started" even when port 80 is refused. In web builds it checks first and reports an error.
- During `ota update` the main loop waits for the download, so the page gets no answers. Our progress lines (`0x8C` with tag 0) come from a separate task. For a browser they must be sent directly, because the queue is not emptied meanwhile. The page ignores them today. We add an "Updating" notice that also pauses its 10 s timeout.
- `ota update` still has to start from TCP or WebSocket. From the page that is the "Meshcomod" chat.

## 6. The page

### 6.1 Commands

I compared all command handlers in both versions of `MyMesh.cpp`. Our protocol version is
27 and his is 14, so every version check in the page passes. We have every command number
the page uses.

| Page feature | On our firmware |
|---|---|
| Start, contacts, channels, chat, advert, statistics, repeater console, reboot, factory reset | Works |
| Repeater and room login, status, neighbors, ACL, remote telemetry, path discovery, nearby scan | Works next to other clients once F2 and F3 are fixed |
| Tuning | Works. We add a CAD byte that the page ignores, and saving leaves CAD alone. |
| Radio frequency | Works from 300 MHz (his from 150 MHz). The page limit is adjusted. |
| Advert path | We do not store paths with 2 or 3 byte hashes. The page then shows no path, or an older 1 byte path. |
| Session flood scope | Works, but applies to all clients. The page says so. |
| Observer panel | Removed. It talks to his CLI. |
| Wi-Fi setup page | Not ported |
| Local console, suggestions | List reduced to what we support. Removed: `memory`, `stats-radio-diag`, `gps`, `fan`, `ble.name`, `adc.multiplier`, most `ui.*`, `int.thresh`, `agc.reset.interval`, `txdelay`, `direct.txdelay`, `radio.fem.txgain`, `buzzer` and `web.password` (also its button). `radio.fem.rxgain` only on the V4. Added: `snmp`, `wifi.apply`, receive filter, `web.status`. |
| "Meshcomod" contact | Shown as a chat. Edit, favorite and remove are hidden, because it is not a stored contact. |

### 6.2 Other changes to the page

- Sends its client id.
- One active tab per browser, through BroadcastChannel. A second tab shows "Open in another tab" with a button to take over.
- Reads the settings again before saving them.
- New texts for 4001, OTA and password help.
- Credits agessaman in the page source and in Settings.

### 6.3 Size

I ran his generator: **60,204 bytes gzipped of the allowed 65,536**. That leaves 5.2 KiB.
The observer editor is a large part of `settings.js` (12.2 KB gzipped on its own), so
removing it makes room for our changes. The build check stays at 64 KiB.

## 7. Memory

### 7.1 Measured today, without the web client

Clean builds of `ef995686`. "Static RAM" is what PlatformIO reports.

| Env | Flash used | Flash slot | Static RAM |
|---|---|---|---|
| `heltec_v4_companion_radio_usb_tcp` | 1,639,105 bytes | 6,553,600 (25.0%) | 111,612 bytes |
| `Heltec_v3_companion_radio_usb_tcp` | 1,640,921 bytes | 3,342,336 (49.1%) | 111,632 bytes |

Free heap and largest free block at run time are **not measured**. That needs a radio.
Flash is no concern on either board. Internal RAM is.

### 7.2 Estimate for the web client

| Item | Kind | V4 | V3 |
|---|---|---|---|
| Page | Flash | about 60 KB | about 60 KB |
| Server, login, WebSocket code | Flash | 25 to 40 KB | 25 to 40 KB |
| Browser places with receive and send buffers | Static RAM | about 7 KB (2) | about 3.5 KB (1) |
| Login state, pending replies | Static RAM | about 1 KB | about 1 KB |
| AsyncTCP task, stack set to 8 KB (16 KB by default) | Heap | about 8 KB | about 8 KB |
| HTTP server and routes | Heap | 2 to 4 KB | 2 to 4 KB |
| Open page load (short peak) | Heap | up to about 15 KB | up to about 15 KB |

That is about 20 KB of internal RAM permanently on the V4 and 16 KB on the V3, plus the peak.
These are estimates from the buffer sizes. PR 2 and PR 3 replace them with measurements.

- **V4:** has PSRAM. The mesh object (37,336 bytes of static RAM) can move there, as our `_mqtt` builds already do. That more than pays for the web client.
- **V3:** has no PSRAM, so everything has to come from the remaining heap. An earlier report in this repo shows 35 KB of free heap being too little for an HTTPS update (`docs/COMPANION_OTA_MEMORY_ROOT_CAUSE.md`). The V3 env is therefore only released if it passes the limit in question 4.

### 7.3 Sockets

The network stack allows 16 sockets. The worst case is about 13: 3 listeners, 3 TCP clients,
2 other WebSocket clients, 2 browsers, 1 pending handshake and 2 HTTP requests. SNMP takes
one more when it is on. HTTP answers use `Connection: close`.

## 8. Files

**Port as is** (only include paths and the build flag name change)

- `webui/companion/`: `history.js`, `console.js`, `admin.js`, `style.css`
- `CompanionWebPassword.h`
- `scripts/web_asset_strip.py`

**Port and adapt**

- `webui/companion/`: `index.html`, `app.js`, `protocol.js`, `settings.js`
- `CompanionWebAuth.h`: several sockets instead of one
- `CompanionWebRequest.h`: without Ethernet and mDNS
- `CompanionWebServer.*`: port 80 only, our commands, OTA hand over
- `scripts/generate_companion_web.py`: our flag, without the setup page
- `scripts/companion_web_mock.py`, `companion_web_smoke.js`: several clients, our differences
- `CompanionConsole.h`: only the parsing of the password commands
- `companion_protocol_test.js`, `companion_history_test.js`
- `test_companion_web_auth/test_main.cpp` and `password.cpp`. The cases in `test_companion_ws` are rewritten for our server.

**Skip**

- `wifi-setup.html`, `CompanionWifiSetup.*`, `wifi_setup.cpp`, `companion_wifi_setup_test.js`
- `TcpListenerPorts.h`, and his additions to `NetworkPolicy.h`: we have fixed ports and only Wi-Fi
- `SerialWebSocketInterface.*`, `CompanionPeerFrames.h`: written for one client
- `test_companion_session`, `test_companion_peer`, `test_companion_broadcast`: they test his interface classes, which we do not use
- `COMPANION_EXCLUSIVE_SESSION`, `COMPANION_DISABLE_TCP`, everything for the observer and Ethernet

**New**

- `src/helpers/esp32/WebSocketHandshake.h`, `WebSocketFrames.h`, `WebSocketSlots.h`: plain logic without Arduino, so it can be tested on a PC
- `examples/companion_radio/CompanionPendingReplies.h`, `CompanionHistoryCursor.h`
- `docs/companion_web.md`

Credit goes in the header of every ported file, in `changelog_ev.md` and in the docs. Both
repos have the same MIT `license.txt`, and it stays as it is.

## 9. Build flag and envs

- One flag, `WITH_COMPANION_WEB=1`, set only in new envs: `heltec_v4_companion_radio_usb_tcp_web`, and later `Heltec_v3_companion_radio_usb_tcp_web`. Each extends its `usb_tcp` env.
- The V4 env appears in PR 2, in `pr_check_extra` of `companion_boards.ini`, so that CI compiles the new code. PR 4 also makes CI run on changes in `webui/`. It enters the release list in PR 5.
- The web envs pin the AsyncTCP version. It is not pinned today and currently resolves to 3.6.1.

## 10. Pull requests

| PR | Branch | Content | Tests written first |
|---|---|---|---|
| 1 | `Fix/companion-session-isolation` | F1 to F7 | History positions including the first message, two clients with crossing remote requests, two clients loading contacts at once, a client leaving mid list, slot reuse |
| 2 | `Feat/companion-web-socket` | Subprotocol, tickets, browser places, framing, send queue, `ws.auth`, V4 env | Handshake table of 4.1, frame errors, places, slow browser, two browsers plus two other clients |
| 3 | `Feat/companion-web-server` | HTTP, login, password, commands, OTA hand over | His login, request and password tests, sessions with several sockets, who may run which command |
| 4 | `Feat/companion-web-page` | Page, generator, size check, mock, browser test, CI step | Browser test with two browsers and another client, OTA state, second tab |
| 5 | `Feat/companion-web-envs` | Release list, V3 if memory allows, docs, README table | Env and README checks |

Each PR builds the web env and `heltec_v4_companion_radio_usb_tcp`, and reports the size of
the second one against `main`. Each PR gets a changelog entry with its test status.

## 11. Hardware test list

Nothing here has been run.

1. RTFM-EV on TCP, phone on Bluetooth and the page open for one hour. No disconnects. Log `get web.status` every 5 minutes.
2. Send 20 direct and 20 channel messages from another node. All 40 arrive once in all three clients.
3. The first message after a reboot arrives in the page.
4. Log in to a repeater from the page while RTFM-EV sends commands. The page gets the reply.
5. Connect the phone while the page loads contacts. Both get the full list.
6. `ota start` with the page open, then upload a build at `/update`.
7. `ota update` from the page, and from RTFM-EV with the page open. Also a failed update: the page comes back without a reboot.
8. Turn the access point off for 10 seconds, and then for 5 minutes. All clients reconnect.
9. Reboot. The page asks for the password again and keeps its history.
10. Put a laptop to sleep with the page open. RTFM-EV keeps receiving without a pause.
11. Open a third browser. It gets the "no free place" text and nobody is disconnected.
12. `set ws.auth ticket`: the page works, the meshcomod web app is refused. Back to `open`: both work.
13. `get web.password` is refused on TCP, WebSocket and the mesh, and works on USB and Bluetooth.
14. Factory reset creates a new password.

## 12. Open questions

1. **May the session fixes (PR 1) go into all companion builds?** You asked that existing envs do not change, but F1 to F7 also affect RTFM-EV and the phone today. I recommend yes, as a separate PR. The alternative is to compile them only in web builds, which leaves the problems in the other envs and gives us two versions of the same code.
2. **Is the web client on or off after flashing a web env?** I recommend on: you chose that env, and the page has a random password. SNMP is off until you turn it on, so off would match that.
3. **May the web password be read over Bluetooth?** I recommend yes, because the V4 is often used without USB. The V4 shows a random PIN on its display unless you set one. The alternative is USB only.
4. **What is the lower limit for releasing the V3 env?** My proposal, measured after test 1 with everything active: 40 KB free heap, 20 KB largest block, and a successful `ota check`.
5. **Are 2 browsers at once enough?** Each extra place costs about 3.5 KB of RAM. On the V3 I would start with 1.
