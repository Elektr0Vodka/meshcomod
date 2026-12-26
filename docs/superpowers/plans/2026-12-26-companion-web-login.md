# Companion Web Login (PR 3 of 5) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Port 80 answers with a login, sessions and tickets, so that a browser can open the WebSocket of PR 2.

**Architecture:** agessaman's `CompanionWebServer` is ported without its WebSocket, Ethernet, MQTT and Wi-Fi setup parts. The HTTP library answers on its own task. It only touches the login state of PR 2, under the gate's mutex, and a copy of the node name. The main loop opens and closes the listener, and OTA closes it first.

**Tech Stack:** C++17, Arduino ESP32 2.0.17, ESPAsyncWebServer 3.10.3 (already used for OTA), SPIFFS, googletest.

**Spec:** `docs/superpowers/specs/2026-12-25-companion-web-client-design.md`, sections 5, 7 and 11.

**Source:** agessaman/MeshCore `observer-firmware-dev` at `28a57bb2`, copy in `G:/mcw/agess`: `CompanionWebServer.{h,cpp}`, `CompanionWebPassword.h`, `test/test_companion_web_auth/password.cpp`. Read only.

## Global Constraints

- Only in builds with `WITH_COMPANION_WEB`. Other envs do not change in size or behavior.
- Routes: `GET /`, `POST /api/login`, `POST /api/logout`, `GET /api/session`, `POST /api/ws-ticket`. JSON fields, error names, status codes, cookie flags and limits stay as in his code, because the page depends on them.
- Host check 421, Origin check on every POST 403, lockout 5 s after 5 failures doubling to 300 s, 4 sessions, 4 tickets of 30 s.
- The listener binds to the Wi-Fi client address only, never to the address of an access point.
- The HTTP task never calls the mesh, the client table, Serial or a WebSocket. It never keeps the mutex while it sends or writes to flash.
- Password: 12 characters from `ABCDEFGHJKLMNPQRSTUVWXYZ23456789`, file `/web_auth` on SPIFFS. No login when it cannot be read.
- `web.password`, `set web.enabled` from the mesh: never. Reading or changing the password: only over USB and Bluetooth.
- New envs only, nothing released. HTTP only, for trusted networks.
- No em or en dashes, no co-author trailers or footers. Conventional commits. PRs only to Elektr0Vodka/meshcomod.
- Work only on `G:`. No hardware claims.

## Review Focus

- A login while `web.password reset` runs over USB: the old password must not leave a live session behind. (Task 2)
- A large or endless request body on `/api/login`: refused without filling the memory. (Task 2)
- Wi-Fi drops and comes back with another address: the listener follows, and the Host check uses the new one. (Task 2)
- `ota start` while a browser is loading the page: port 80 is free when the OTA page opens, or the command says it failed. (Task 3)
- SPIFFS is full or the power fails while the password is saved: the old password or a new one works after the restart, never an empty one. (Task 1)

## Agents

| Work | Model | Effort | Why |
|---|---|---|---|
| Task 1, password file and commands | Sonnet | high | Security rules, but a clear source and tests |
| Task 2, HTTP server | Opus | medium | Two tasks share state |
| Task 3, OTA and port 80 | Opus | medium | Order of events, linker wrap, vendored file |
| Task 4, builds and docs | Sonnet | low | Fixed steps |
| Review of task 1 | Sonnet | high | |
| Review of tasks 2 and 3 | Opus | high | Locks, lifetimes, security |
| Final review | Opus | high | |

---

### Task 1: Password file and commands

**Files:**
- Create: `examples/companion_radio/CompanionWebPassword.h`, `examples/companion_radio/CompanionWebCommands.h`
- Test: `test/test_companion_web_password/test_main.cpp` (his `password.cpp`, plus the cases below)

```cpp
// CompanionWebPassword.h: his class without clearOtherFiles. load(), save(), value(), announce().
// CompanionWebCommands.h, no Arduino code:
enum class WebCommand : uint8_t { None, GetPassword, SetPassword, ResetPassword, GetEnabled, SetEnabled, GetStatus, Invalid };
struct WebCommandParsed { WebCommand cmd; const char* arg; bool on; };
WebCommandParsed parseWebCommand(const char* text);
bool webCommandAllowed(WebCommand cmd, CliOrigin origin);  // the three password commands only for Usb and Ble
```

- `set web.password` takes 8 to 64 bytes and keeps blanks inside. Blanks at the end cannot survive the command path, so a password that starts or ends with one is refused with a text that says so.
- `set web.enabled` takes `0` and `1`.
- There are two command paths, and both must answer: the Meshcomod chat (`handleMeshcomodCommand`) and the local console, command 66 (`handleCommand` in the shared CLI path). The page console uses the second. `get ws.auth` and `set ws.auth` from PR 2 belong in both too. The origin is passed along on both.
- A command that is not allowed answers `ERR: only over USB or Bluetooth`, and never whether a password exists.
- The reply to `get web.password` and the command `set web.password` are never written to a log or kept in a message history. Check what `handleMeshcomodCommand` stores for the Meshcomod chat, and leave these two out.

- [ ] **Step 1: Write the failing tests:** his password tests; a save that fails at each step (temp file, backup, rename) leaves a loadable password; every origin with every command; lengths 7, 8, 64 and 65; a password with a blank at the end.
- [ ] **Step 2: Run.** Expected: FAIL, headers missing.
- [ ] **Step 3: Implement.** Run again. Expected: PASS.
- [ ] **Step 4: Commit** `feat(companion): store the web password and parse its commands`

---

### Task 2: The HTTP server

**Files:**
- Create: `examples/companion_radio/CompanionWebServer.{h,cpp}`
- Modify: `examples/companion_radio/main.cpp`, `examples/companion_radio/MyMesh.cpp`, `variants/heltec_v4/platformio.ini` (library, if the env does not have it yet)
- Test: `test/test_companion_web_auth/test_main.cpp`

```cpp
class CompanionWebServer {              // owns the listener; login state and mutex are those of the gate from PR 2
public:
  void begin(const char* version);     // loads or creates the password
  void loop(const char* node_name, uint32_t sta_address, bool ws_running);  // once a second at most, opens and closes
  bool handleCommand(const WebCommandParsed& c, char* reply, size_t size);
  void suspend();                       // closes the listener and its connections, for OTA
  void resume();
  bool listening() const;
};
```

- Port his request handling as it is, with our gate and without the parts named above. `GET /` answers with a short text page until PR 4.
- `ws_running` false: `/api/ws-ticket` and `/api/session` answer 503 `ws_unavailable`, as in his code.
- Body limit: 512 bytes for a POST, more answers 413 and closes. Check how the library handles a form body before it calls the handler, and limit it there.
- At most 4 HTTP connections at once. More are closed at once. Response headers: `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`.
- Saving the password after the first login writes to flash. The HTTP task only sets a flag, and `loop` writes.
- A new password closes every session and every browser socket at once, through `revoked`.
- The password is printed on USB at every start until the first login, once per start. This is the only place that prints it without being asked.
- `web.enabled` in NVS, default 1. Turning it off ends all sessions, closes the browser sockets and the listener. `get web.status`: on or off, address, browsers, free heap, largest block, lowest heap.
- Memory: the listener opens only when the policy of `RadioStartPolicy.h` still leaves room for Bluetooth to start, as for Wi-Fi. Otherwise `web.status` says why.

- [ ] **Step 1: Write the failing tests** for what runs without Arduino: login during a password change, `web.enabled` off with live tickets, the order of expiry and revoke.
- [ ] **Step 2: Implement.** Run. Expected: PASS.
- [ ] **Step 3: Build** `heltec_v4_companion_radio_usb_tcp_web`. Note flash and static RAM.
- [ ] **Step 4: Commit** `feat(companion): add the web login on port 80`

---

### Task 3: Updates and port 80

**Files:**
- Modify: `src/helpers/ESP32TcpBindReuse.cpp` (guard also `WITH_COMPANION_WEB`), `scripts/dmc_observer_patches/` (so a refresh keeps the change), `src/helpers/ESP32Board.cpp`, `examples/companion_radio/MyMesh.cpp`, `src/helpers/esp32/MultiTransportCompanionInterface.cpp`, `variants/heltec_v4/platformio.ini`, `platformio.ini`

- `ota start`: `suspend()` first, then `startOTAUpdate`. If port 80 cannot be opened, the answer is `ERR: port 80 is busy, try again in a minute`, and the web server resumes. Without `WITH_COMPANION_WEB` nothing changes there.
- `ota update` and `ota url`: `suspend()` in `prepareForHttpOta`, `resume()` in `restoreAfterHttpOta`.
- The env gets the source file and `-Wl,--wrap=tcp_bind`. An env with the flag of PR 2 and MQTT must not get either twice.
- Run `scripts/vendor_dmc_observer.sh` in its check mode, or apply the patches to a clean copy, and prove that the vendored file comes out the same.

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build** the web env, `heltec_v4_companion_radio_usb_tcp` and `heltec_v4_companion_radio_usb_tcp_mqtt`. The second and third keep their size.
- [ ] **Step 3: Check the wrap** in the web env's map file: `__wrap_tcp_bind` is used.
- [ ] **Step 4: Commit** `fix(ota): free port 80 before an update starts`

---

### Task 4: Changelog and builds

- [ ] **Step 1:** `changelog_ev.md`: the login, the commands, trusted networks only, credit, test status.
- [ ] **Step 2:** Full native suite. Builds: web env, V4 usb_tcp, V4 mqtt, V3 usb_tcp. Table against `main`.
- [ ] **Step 3: Commit** `docs: add the web login to the changelog`

## To check on hardware

- Free heap and largest block with the web env on a V4: idle, with one and two browsers, with Bluetooth connected.
- Password on USB at the first start, gone after the first login. `get web.password` refused over TCP and in the browser.
- Lockout after 5 wrong passwords. Logout closes the page in another tab.
- Router off and on, another address. `ota start` with the page open.
