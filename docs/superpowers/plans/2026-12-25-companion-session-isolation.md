# Companion Session Isolation (PR 1 of 5) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Clients that use the companion at the same time no longer take each other's replies, stop each other's contact lists, or miss the first message after a boot.

**Architecture:** Every connection gets an id, so a reply can be tied to the connection that asked. The bookkeeping (who waits for which reply, who is loading contacts, which client id belongs to which slot) moves from single variables in `MyMesh` into small headers without Arduino code, which run in the native tests. `MyMesh` and `MultiTransportCompanionInterface` only call them.

**Tech Stack:** C++17, Arduino ESP32 core 2.0.17, PlatformIO, googletest (`env:native`).

**Spec:** `docs/superpowers/specs/2026-12-25-companion-web-client-design.md`, sections 2.1 and 4.4.

## The five plans

Each PR gets its own plan. A plan is written when the PR before it is done, because it builds on names from that PR.

| PR | Branch | Plan |
|---|---|---|
| 1 | `Fix/companion-session-isolation` | this file |
| 2 | `Feat/companion-web-socket` | after PR 1 |
| 3 | `Feat/companion-web-server` | after PR 2 |
| 4 | `Feat/companion-web-page` | after PR 3 |
| 5 | `Feat/companion-web-envs` | after PR 4 |

## Global Constraints

- Applies to all companion builds, including nRF52 and single-transport ones. No build flag.
- The wire protocol does not change: same command codes, frame layouts, and `FIRMWARE_VER_CODE` 27.
- Static RAM may grow by at most 1,536 bytes and flash by at most 4 KB on `heltec_v4_companion_radio_usb_tcp`. Baseline at `ef995686`: 111,612 bytes and 1,639,105 bytes.
- New headers include only standard C++ headers. No `Arduino.h`, no heap allocation.
- Branch `Fix/companion-session-isolation`. Conventional commits, imperative, subject under 72 characters. No em or en dashes. No co-author trailers or generated footers.
- Do not push and do not open a PR without the user's yes. PRs only to `origin` (Elektr0Vodka/meshcomod).
- Never run two `pio` commands in the same project folder at once. Work only on `G:`. Set `PYTHONUTF8=1` for builds.
- `pio test -e native_kiss_modem` fails on this machine with `0xC0000139`, on `main` too. It is not part of the checks here.
- Do not claim hardware results.

## Review Focus

- A phone on Bluetooth drops and returns while a reply is on its way: no crash, the reply is not given to another client. (Task 2)
- One client waits for a login and another for a status from the same repeater: each gets its own kind of reply, and a status reply is never shown as "login failed". (Task 2)
- A client disconnects in the middle of its contact list and another takes its slot: the new client gets no contacts it did not ask for. (Task 3)
- The touch screen logs in to a room while a client is connected: the screen still gets its result. (Task 2)
- A browser or phone with its own client id is replaced in the slot by an old app: both keep their own protocol version. (Task 1)

## Agents

The session that runs this plan coordinates. Model and effort follow the skill each task needs.

| Work | Model | Effort | Why |
|---|---|---|---|
| Task 1, build | Opus | medium | Connection lifetimes across four transports |
| Task 2, build | Opus | high | Most changes in `MyMesh`, order of matching matters |
| Task 3, build | Opus | medium | Timing and fairness in the main loop |
| Task 4, build | Sonnet | medium | Small, fully described by its tests |
| Task 5, changelog, builds, size | Sonnet | low | Follows fixed steps |
| Review of tasks 1 and 3 | Opus | medium | Needs to reason about disconnects |
| Review of task 2 | Opus | high | A mistake sends replies to the wrong client |
| Review of task 4 | Sonnet | medium | Small change |
| Final review of the branch | Opus | high | Looks across all tasks |

## File Structure

| File | Responsibility |
|---|---|
| Create `src/helpers/CompanionClientRef.h` | A reply target plus the id of its connection |
| Create `src/helpers/CompanionClientIds.h` | Client id per slot, cleared when the connection changes |
| Create `examples/companion_radio/CompanionPendingReplies.h` | Who waits for which remote reply |
| Create `examples/companion_radio/CompanionContactLists.h` | Contact lists in progress, one per client |
| Create `examples/companion_radio/CompanionHistoryCursor.h` | First sequence number and start position |
| Create `examples/companion_radio/CompanionProtoTable.h` | Protocol version per client id, with reuse of old entries |
| Modify `src/helpers/BaseSerialInterface.h` | Three new virtual methods with safe defaults |
| Modify `src/helpers/esp32/{TCP,WebSocket}CompanionServer.*` | Connection ids |
| Modify `src/helpers/esp32/MultiTransportCompanionInterface.*` | Uses the ids |
| Modify `examples/companion_radio/MyMesh.{h,cpp}` | Uses the tables |

Create the branch first: `git switch -c Fix/companion-session-isolation Feat/companion-web-client`. It carries the design and this plan.

---

### Task 1: Connection ids and client ids per connection (F6)

**Files:**
- Create: `src/helpers/CompanionClientRef.h`, `src/helpers/CompanionClientIds.h`
- Modify: `src/helpers/BaseSerialInterface.h`, `src/helpers/esp32/TCPCompanionServer.{h,cpp}`, `src/helpers/esp32/WebSocketCompanionServer.{h,cpp}`, `src/helpers/esp32/MultiTransportCompanionInterface.{h,cpp}`
- Test: `test/test_companion_client_ids/test_main.cpp`

**Interfaces, produced:**

```cpp
// CompanionClientRef.h
struct CompanionClientRef {
  int target;      // same values as BaseSerialInterface::getReplyTarget()
  uint32_t conn;   // connection id, 0 = not connected
};
inline bool sameClient(const CompanionClientRef& a, const CompanionClientRef& b); // both fields equal

// CompanionClientIds.h
template <int SLOTS, int ID_SIZE> class CompanionClientIds {
public:
  void touch(int slot, uint32_t conn);              // clears the id if conn differs from the last one seen
  void set(int slot, const char* id);               // null or "" clears; cuts to ID_SIZE - 1
  const char* get(int slot, uint32_t conn) const;   // "" if unset, slot is invalid, or conn differs
};

// BaseSerialInterface.h, virtual, with defaults for single-transport builds
virtual uint32_t getConnectionId(int target) const { (void)target; return 1; }
virtual bool isWriteBusyFor(int target) const { (void)target; return isWriteBusy(); }
virtual bool isClientIdConnected(const char* id) const { (void)id; return true; }

// TCPCompanionServer and WebSocketCompanionServer
uint32_t connectionId(int client_index) const;      // 0 if not connected (WebSocket: or handshake not done)
```

- [ ] **Step 1: Write the failing test**

```cpp
#include <gtest/gtest.h>
#include "../../src/helpers/CompanionClientIds.h"
#include "../../src/helpers/CompanionClientRef.h"

using Ids = CompanionClientIds<3, 8>;

TEST(CompanionClientIds, NewConnectionStartsWithoutId) {
  Ids ids;
  ids.touch(1, 10); ids.set(1, "phone");
  EXPECT_STREQ("phone", ids.get(1, 10));
  ids.touch(1, 11);
  EXPECT_STREQ("", ids.get(1, 11));
}
TEST(CompanionClientIds, SameConnectionKeepsId) {
  Ids ids;
  ids.touch(0, 5); ids.set(0, "a"); ids.touch(0, 5);
  EXPECT_STREQ("a", ids.get(0, 5));
}
TEST(CompanionClientIds, OldIdIsNotReportedBeforeFirstFrameOfNewConnection) {
  Ids ids;
  ids.touch(0, 5); ids.set(0, "a");
  EXPECT_STREQ("", ids.get(0, 6));
}
TEST(CompanionClientIds, SlotsAreSeparateAndBoundsAreChecked) {
  Ids ids;
  ids.touch(0, 1); ids.touch(1, 1);
  ids.set(0, "a"); ids.set(1, "b"); ids.set(3, "x"); ids.set(-1, "x");
  EXPECT_STREQ("a", ids.get(0, 1));
  EXPECT_STREQ("b", ids.get(1, 1));
  EXPECT_STREQ("", ids.get(3, 1));
  EXPECT_STREQ("", ids.get(-1, 1));
}
TEST(CompanionClientIds, LongIdIsCutAndNullClears) {
  Ids ids;
  ids.touch(0, 1); ids.set(0, "123456789");
  EXPECT_STREQ("1234567", ids.get(0, 1));
  ids.set(0, nullptr);
  EXPECT_STREQ("", ids.get(0, 1));
}
TEST(CompanionClientRef, NeedsSameTargetAndConnection) {
  EXPECT_TRUE(sameClient({2, 7}, {2, 7}));
  EXPECT_FALSE(sameClient({2, 7}, {2, 8}));
  EXPECT_FALSE(sameClient({2, 7}, {3, 7}));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
```

- [ ] **Step 2: See it fail**

Run: `pio test -e native -f test_companion_client_ids`
Expected: compile error, `CompanionClientIds.h: No such file`

- [ ] **Step 3: Write the two headers and the three `BaseSerialInterface` defaults**

- [ ] **Step 4: See it pass**

Run: `pio test -e native -f test_companion_client_ids`
Expected: 6 tests pass

- [ ] **Step 5: Give TCP and WebSocket connections an id**

Add `uint32_t conn_id` to `TCPClientState` and `WSClientState`. Set it in `acceptNewClients()` from a counter in the server that starts at 1 and skips 0 when it wraps. `connectionId()` follows the signature above. In `WebSocketCompanionServer::writeToClient`, return 0 when `handshake_done` is false, so frames cannot land in a handshake.

- [ ] **Step 6: Use the ids in `MultiTransportCompanionInterface`**

- `getConnectionId(target)`: USB always 1; TCP and WebSocket from their server, 0 if that server is not started; BLE a counter `_ble_conn`, 0 if BLE is off or not connected.
- `_ble_conn`: in `checkRecvFrame`, before anything is polled, add 1 when `_ble.isConnected()` changes from false to true.
- Replace `_client_ids` by `CompanionClientIds<2 + TCP_COMPANION_MAX_CLIENTS + WS_COMPANION_MAX_CLIENTS, 32>`. Make `_clientIdSlot(int target)` take the target.
- In `checkRecvFrame`, call `touch(slot, getConnectionId(target))` each time a frame is returned.
- Move the default ids into one helper `static void defaultClientId(int target, char* dest, size_t max_len)` that writes `usb`, `ble`, `tcp<n>` or `ws<n>` with `snprintf`. The table of names ends at `ws1` and goes away.
- `isWriteBusyFor(target)`: BLE asks `_ble`, USB asks `_usb`, everything else is false.
- `isClientIdConnected(id)`: true if a connected target has this id, as its own or as its default id.

- [ ] **Step 7: Build and commit**

Run: `PYTHONUTF8=1 pio run -e heltec_v4_companion_radio_usb_tcp`
Expected: `SUCCESS`

```bash
git add src/helpers test/test_companion_client_ids
git commit -m "fix(companion): tie client ids to their connection"
```

---

### Task 2: One pending remote request per client (F2, F3)

**Files:**
- Create: `examples/companion_radio/CompanionPendingReplies.h`
- Modify: `examples/companion_radio/MyMesh.h` (355-420, 589, 796-799), `examples/companion_radio/MyMesh.cpp` (`onContactResponse`, `onContactPathRecv`, `onControlDataRecv`, `onRawDataRecv`, `onTraceRecv`, constructor, the handlers of `CMD_SEND_LOGIN`, `CMD_SEND_ANON_REQ`, `CMD_SEND_STATUS_REQ`, `CMD_SEND_PATH_DISCOVERY_REQ`, `CMD_SEND_TELEMETRY_REQ`, `CMD_SEND_BINARY_REQ`, `CMD_SEND_TRACE_PATH`)
- Test: `test/test_companion_pending_replies/test_main.cpp`

**Interfaces:**
- Consumes: `CompanionClientRef`, `sameClient`, `getConnectionId` from Task 1.
- Produces:

```cpp
enum class PendingKind : uint8_t { None, Login, Status, Telemetry, Binary, PathDiscovery, Trace };

template <int N> class CompanionPendingReplies {
public:
  // One entry per target: replaces whatever this target waited for. If the table is
  // full, reuses the entry that was set the longest time ago.
  void set(const CompanionClientRef& who, PendingKind kind, uint32_t node, uint32_t tag);
  // Login, Status, Telemetry or Binary reply from `node`. Fills `who`, removes the entries, returns how many.
  int takeResponse(uint32_t node, uint32_t tag, bool has_payload, PendingKind& kind, CompanionClientRef* who, int max);
  // Exact match on kind and tag (path discovery, trace).
  bool takeByTag(PendingKind kind, uint32_t tag, CompanionClientRef& who);
};

// MyMesh.h
static const int COMPANION_MAX_SESSIONS = 10;       // USB, BLE, 3 TCP, 4 WebSocket, touch screen
static const int COMPANION_TARGET_UI = -100;        // touch screen, not a transport
CompanionPendingReplies<COMPANION_MAX_SESSIONS> _pending;
CompanionPendingReplies<COMPANION_MAX_SESSIONS> _pending_traces;
CompanionClientRef currentClient() const;           // { getReplyTarget(), getConnectionId(getReplyTarget()) }
size_t writeFrameToClient(const CompanionClientRef& who, const uint8_t* frame, size_t len);
```

`node` is the first 4 bytes of the remote public key, copied with `memcpy`. Match order in `takeResponse`, which matters:

1. `has_payload` and an entry of kind Status, Telemetry or Binary with this node **and** this tag: only that one.
2. Login entries for this node: all of them. A login belongs to the radio, so every waiting client may know it succeeded.
3. `has_payload` and Status entries for this node: all of them. This is for old repeaters that do not return the tag.
4. Otherwise 0.

Traces have their own table, so a trace does not cancel a login or status request, as today.

- [ ] **Step 1: Write the failing test**

```cpp
#include <gtest/gtest.h>
#include "../../examples/companion_radio/CompanionPendingReplies.h"

using Pending = CompanionPendingReplies<3>;
static const CompanionClientRef RTFM{0, 1}, WEB{100, 2}, PHONE{-2, 3};
static const uint32_t NODE = 0xAABBCCDD, OTHER = 0x11223344;

struct PendingTest : ::testing::Test {
  Pending p; PendingKind kind = PendingKind::None; CompanionClientRef who[3];
  int take(uint32_t node, uint32_t tag, bool payload = true) { return p.takeResponse(node, tag, payload, kind, who, 3); }
};

TEST_F(PendingTest, ReplyGoesToTheClientThatAsked) {
  p.set(WEB, PendingKind::Binary, NODE, 7);
  p.set(RTFM, PendingKind::Binary, OTHER, 8);
  ASSERT_EQ(1, take(NODE, 7));
  EXPECT_TRUE(sameClient(WEB, who[0]));
  EXPECT_EQ(PendingKind::Binary, kind);
  EXPECT_EQ(0, take(NODE, 7));
  EXPECT_EQ(1, take(OTHER, 8));
}
TEST_F(PendingTest, NewRequestOnlyReplacesTheSameClientsRequest) {
  p.set(WEB, PendingKind::Telemetry, NODE, 1);
  p.set(RTFM, PendingKind::Telemetry, NODE, 2);
  p.set(RTFM, PendingKind::Telemetry, NODE, 3);
  EXPECT_EQ(0, take(NODE, 2));
  EXPECT_EQ(1, take(NODE, 1));
  EXPECT_EQ(1, take(NODE, 3));
}
TEST_F(PendingTest, StatusReplyIsNotTakenForALogin) {
  p.set(WEB, PendingKind::Login, NODE, 0);
  p.set(RTFM, PendingKind::Status, NODE, 5);
  ASSERT_EQ(1, take(NODE, 5));
  EXPECT_EQ(PendingKind::Status, kind);
  EXPECT_TRUE(sameClient(RTFM, who[0]));
  ASSERT_EQ(1, take(NODE, 99, false));
  EXPECT_EQ(PendingKind::Login, kind);
}
TEST_F(PendingTest, LoginReplyReachesEveryClientLoggingInToThatNode) {
  p.set(WEB, PendingKind::Login, NODE, 0);
  p.set(RTFM, PendingKind::Login, NODE, 0);
  p.set(PHONE, PendingKind::Login, OTHER, 0);
  EXPECT_EQ(2, take(NODE, 1234));
  EXPECT_EQ(0, take(NODE, 1234));
  EXPECT_EQ(1, take(OTHER, 1234));
}
TEST_F(PendingTest, StatusWithoutTagStillMatchesByNode) {
  p.set(WEB, PendingKind::Status, NODE, 5);
  EXPECT_EQ(0, take(NODE, 77, false));
  EXPECT_EQ(1, take(NODE, 77));
}
TEST_F(PendingTest, SameTagFromAnotherNodeDoesNotMatch) {
  p.set(WEB, PendingKind::Binary, NODE, 7);
  EXPECT_EQ(0, take(OTHER, 7));
}
TEST_F(PendingTest, NewConnectionOnTheSameTargetReplacesTheOldRequest) {
  p.set({0, 1}, PendingKind::Binary, NODE, 1);
  p.set({0, 9}, PendingKind::Binary, NODE, 2);
  EXPECT_EQ(0, take(NODE, 1));
  ASSERT_EQ(1, take(NODE, 2));
  EXPECT_EQ(9u, who[0].conn);
}
TEST_F(PendingTest, FullTableDropsTheOldestRequest) {
  p.set({0, 1}, PendingKind::Binary, NODE, 1);
  p.set({1, 1}, PendingKind::Binary, NODE, 2);
  p.set({2, 1}, PendingKind::Binary, NODE, 3);
  p.set({3, 1}, PendingKind::Binary, NODE, 4);
  EXPECT_EQ(0, take(NODE, 1));
  EXPECT_EQ(1, take(NODE, 4));
}
TEST_F(PendingTest, TakeByTagNeedsKindAndTag) {
  CompanionClientRef r{};
  p.set(WEB, PendingKind::Trace, 0, 42);
  EXPECT_FALSE(p.takeByTag(PendingKind::PathDiscovery, 42, r));
  EXPECT_FALSE(p.takeByTag(PendingKind::Trace, 41, r));
  EXPECT_TRUE(p.takeByTag(PendingKind::Trace, 42, r));
  EXPECT_TRUE(sameClient(WEB, r));
  EXPECT_FALSE(p.takeByTag(PendingKind::Trace, 42, r));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
```

- [ ] **Step 2: See it fail**

Run: `pio test -e native -f test_companion_pending_replies`
Expected: compile error, header not found

- [ ] **Step 3: Write `CompanionPendingReplies.h`**

- [ ] **Step 4: See it pass**

Run: `pio test -e native -f test_companion_pending_replies`
Expected: 9 tests pass

- [ ] **Step 5: Record requests in `MyMesh`**

Replace `clearPendingReqs()` plus the assignment in each of the six request handlers by one `_pending.set(currentClient(), kind, node, tag)`. Login has tag 0, anonymous requests have kind `Binary`. The `CMD_SEND_LOGIN` answer keeps the node prefix at `out_frame[2]`. `CMD_SEND_TRACE_PATH` calls `_pending_traces.set(currentClient(), PendingKind::Trace, 0, tag)` after `sendDirect`. `uiSendAdminLogin` uses the client `{COMPANION_TARGET_UI, 1}`. Remove the five `pending_*` members, `clearPendingReqs()`, and the lines `pending_status = 0` and `pending_telemetry = 0` in the two touch screen functions: the touch screen check at the top of `onContactResponse` already runs first and matches on the tag.

- [ ] **Step 6: Deliver replies in `MyMesh`**

- `writeFrameToClient`: returns 0 for `COMPANION_TARGET_UI`, and when `getConnectionId(who.target) != who.conn`. Otherwise it sets the reply target, writes, and puts the previous reply target back.
- `onContactResponse`: after the touch screen check, call `takeResponse` with `has_payload = len > 4`, build the same frame per kind as today, and send it to every returned client. Login still calls `startConnection` and `_ui->onAdminLoginResult` once, whoever asked.
- A matched reply whose client has left is dropped. It must not fall through to the "unhandled" branch.
- `onContactPathRecv`: `takeByTag(PathDiscovery, tag, who)`, then `writeFrameToClient`.
- `onTraceRecv`: `writeFrameToClient` if `_pending_traces` has the tag, else `writeFrameToAll`.
- `onControlDataRecv`, `onRawDataRecv` and the unhandled branch of `onContactResponse`: `writeFrameToAll`.

- [ ] **Step 7: Build and check that nothing old is left**

Run: `grep -nE "pending_(login|status|telemetry|discovery|req)\b|clearPendingReqs" examples/companion_radio/MyMesh.*`
Expected: only `_ui_pending_status` lines

Run: `PYTHONUTF8=1 pio run -e heltec_v4_companion_radio_usb_tcp`
Expected: `SUCCESS`

- [ ] **Step 8: Commit**

```bash
git add examples/companion_radio test/test_companion_pending_replies
git commit -m "fix(companion): send remote replies to the client that asked"
```

---

### Task 3: One contact list per client (F4, F5)

**Files:**
- Create: `examples/companion_radio/CompanionContactLists.h`
- Modify: `examples/companion_radio/MyMesh.h` (821-827), `examples/companion_radio/MyMesh.cpp` (constructor, `CMD_APP_START`, `CMD_GET_CONTACTS`, `checkSerialInterface`)
- Test: `test/test_companion_contact_lists/test_main.cpp`

**Interfaces:**
- Consumes: `CompanionClientRef`, `getConnectionId`, `isWriteBusyFor` (Task 1); `COMPANION_MAX_SESSIONS`, `currentClient()` (Task 2).
- Produces:

```cpp
template <class Iter> struct CompanionContactList {
  bool active; CompanionClientRef who; Iter iter; uint32_t since; uint32_t most_recent;
};
template <class Iter, int N> class CompanionContactLists {
public:
  // false if this connection already has a list, or the table is full. A list left by an
  // older connection on the same target is replaced.
  bool start(const CompanionClientRef& who, const Iter& iter, uint32_t since);
  void cancel(int target);
  // Next list to serve, in turns. Ends lists where alive(who) is false, skips lists where
  // ready(who) is false. nullptr if there is nothing to do.
  template <class Alive, class Ready> CompanionContactList<Iter>* next(Alive alive, Ready ready);
};
```

- [ ] **Step 1: Write the failing test**

```cpp
#include <gtest/gtest.h>
#include "../../examples/companion_radio/CompanionContactLists.h"

using Lists = CompanionContactLists<int, 2>;
static const CompanionClientRef PHONE{-2, 1}, WEB{100, 5}, RTFM{0, 9};
static auto yes = [](const CompanionClientRef&) { return true; };

TEST(CompanionContactLists, TwoClientsTakeTurns) {
  Lists l;
  ASSERT_TRUE(l.start(PHONE, 0, 0));
  ASSERT_TRUE(l.start(WEB, 0, 50));
  auto* a = l.next(yes, yes); auto* b = l.next(yes, yes); auto* c = l.next(yes, yes);
  ASSERT_TRUE(a && b && c);
  EXPECT_NE(a, b);
  EXPECT_EQ(a, c);
  EXPECT_EQ(50u, (a->who.target == WEB.target ? a : b)->since);
}
TEST(CompanionContactLists, SecondRequestFromTheSameConnectionIsRefused) {
  Lists l;
  EXPECT_TRUE(l.start(WEB, 0, 0));
  EXPECT_FALSE(l.start(WEB, 0, 0));
}
TEST(CompanionContactLists, NewConnectionReplacesTheOldListOnThatTarget) {
  Lists l;
  l.start({0, 1}, 77, 0);
  EXPECT_TRUE(l.start({0, 2}, 0, 0));
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_EQ(2u, a->who.conn);
  EXPECT_EQ(0, a->iter);
  EXPECT_EQ(a, l.next(yes, yes));
}
TEST(CompanionContactLists, CancelOnlyStopsThatClient) {
  Lists l;
  l.start(PHONE, 0, 0); l.start(WEB, 0, 0);
  l.cancel(PHONE.target);
  auto* a = l.next(yes, yes);
  ASSERT_TRUE(a);
  EXPECT_EQ(WEB.target, a->who.target);
}
TEST(CompanionContactLists, ListOfAClientThatLeftEnds) {
  Lists l;
  l.start(PHONE, 0, 0);
  EXPECT_EQ(nullptr, l.next([](const CompanionClientRef&) { return false; }, yes));
  EXPECT_EQ(nullptr, l.next(yes, yes));
}
TEST(CompanionContactLists, BusyClientDoesNotHoldUpTheOther) {
  Lists l;
  l.start(PHONE, 0, 0); l.start(WEB, 0, 0);
  auto ready = [](const CompanionClientRef& w) { return w.target != PHONE.target; };
  for (int i = 0; i < 3; i++) {
    auto* a = l.next(yes, ready);
    ASSERT_TRUE(a);
    EXPECT_EQ(WEB.target, a->who.target);
  }
  l.cancel(WEB.target);
  EXPECT_EQ(nullptr, l.next(yes, ready));
  EXPECT_NE(nullptr, l.next(yes, yes));
}
TEST(CompanionContactLists, FullTableRefusesAndFinishedListFreesItsPlace) {
  Lists l;
  l.start(PHONE, 0, 0); l.start(WEB, 0, 0);
  EXPECT_FALSE(l.start(RTFM, 0, 0));
  l.next(yes, yes)->active = false;
  EXPECT_TRUE(l.start(RTFM, 0, 0));
}

int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
```

- [ ] **Step 2: See it fail**

Run: `pio test -e native -f test_companion_contact_lists`
Expected: compile error, header not found

- [ ] **Step 3: Write `CompanionContactLists.h`**

- [ ] **Step 4: See it pass**

Run: `pio test -e native -f test_companion_contact_lists`
Expected: 7 tests pass

- [ ] **Step 5: Use it in `MyMesh`**

- Member `CompanionContactLists<ContactsIterator, COMPANION_MAX_SESSIONS> _contact_lists`. It replaces `_iter`, `_iter_filter_since`, `_most_recent_lastmod`, `_contact_send_index`, `_contact_list_reply_target` and `_iter_started`.
- `CMD_APP_START`: `_contact_lists.cancel(_serial->getReplyTarget())`.
- `CMD_GET_CONTACTS`: call `start` first. On false answer `ERR_CODE_BAD_STATE`, as today. On true send `RESP_CODE_CONTACTS_START`.
- `checkSerialInterface`: still at most one contact per pass, and only when no command was handled. `alive` compares `getConnectionId` with `who.conn`, `ready` is `!isWriteBusyFor(who.target)`.
- Save the reply target before sending and put it back afterwards. Keep the 10 attempts with `delay(5)`, but stop them once the client is gone.
- The order stays the same: contacts, the Meshcomod contact, then `RESP_CODE_END_OF_CONTACTS` with `most_recent`. Then set `active = false`.

- [ ] **Step 6: Build and commit**

Run: `PYTHONUTF8=1 pio run -e heltec_v4_companion_radio_usb_tcp`
Expected: `SUCCESS`

```bash
git add examples/companion_radio test/test_companion_contact_lists
git commit -m "fix(companion): keep a separate contact list per client"
```

---

### Task 4: History start and protocol table (F1, F7)

**Files:**
- Create: `examples/companion_radio/CompanionHistoryCursor.h`, `examples/companion_radio/CompanionProtoTable.h`
- Modify: `examples/companion_radio/MyMesh.h` (869-881), `examples/companion_radio/MyMesh.cpp` (1181-1184, 1249-1300, 2491)
- Test: `test/test_companion_history_cursor/test_main.cpp`, `test/test_companion_proto_table/test_main.cpp`

**Interfaces:**
- Consumes: `isClientIdConnected` (Task 1).
- Produces:

```cpp
// CompanionHistoryCursor.h
static const uint32_t COMPANION_FIRST_HISTORY_SEQ = 1;  // 0 means "nothing delivered" and "not stored"
inline uint32_t companionHistoryStart(uint32_t next_seq, uint32_t count);  // one before the oldest stored entry

// CompanionProtoTable.h
struct CompanionProtoState { char client_id[32]; uint8_t target_ver; bool prefer_live_advance; };
template <int N> class CompanionProtoTable {
public:
  const CompanionProtoState* find(const char* id) const;
  // Existing entry, else a free one, else the first entry whose client is not connected.
  // New entries start with target_ver 0xFF and prefer_live_advance false. nullptr if all are connected.
  template <class IsConnected> CompanionProtoState* findOrAdd(const char* id, IsConnected connected);
};
```

- [ ] **Step 1: Write the failing tests**

```cpp
// test_companion_history_cursor/test_main.cpp
#include <gtest/gtest.h>
#include "../../examples/companion_radio/CompanionHistoryCursor.h"

// Number of stored entries a new client gets after `added` messages, with the rule seq > cursor.
static uint32_t delivered(uint32_t added, uint32_t ring) {
  uint32_t next = COMPANION_FIRST_HISTORY_SEQ + added;
  uint32_t count = added < ring ? added : ring;
  uint32_t cursor = companionHistoryStart(next, count), n = 0;
  for (uint32_t seq = next - count; seq < next; seq++) if (seq > cursor) n++;
  return n;
}
TEST(CompanionHistoryCursor, FirstMessageAfterBootIsDelivered) { EXPECT_EQ(1u, delivered(1, 128)); }
TEST(CompanionHistoryCursor, EveryStoredMessageIsDelivered) {
  EXPECT_EQ(0u, delivered(0, 128));
  EXPECT_EQ(127u, delivered(127, 128));
  EXPECT_EQ(128u, delivered(128, 128));
  EXPECT_EQ(128u, delivered(129, 128));
  EXPECT_EQ(128u, delivered(5000, 128));
}
TEST(CompanionHistoryCursor, CursorDoesNotSkipLaterMessages) {
  EXPECT_LT(companionHistoryStart(COMPANION_FIRST_HISTORY_SEQ, 0), COMPANION_FIRST_HISTORY_SEQ);
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
```

```cpp
// test_companion_proto_table/test_main.cpp
#include <gtest/gtest.h>
#include <string>
#include "../../examples/companion_radio/CompanionProtoTable.h"

static auto all = [](const char*) { return true; };
static auto none = [](const char*) { return false; };

TEST(CompanionProtoTable, KeepsVersionPerClient) {
  CompanionProtoTable<2> t;
  t.findOrAdd("tcp0", all)->target_ver = 1;
  EXPECT_EQ(0xFF, t.findOrAdd("web-1", all)->target_ver);
  EXPECT_EQ(1, t.findOrAdd("tcp0", all)->target_ver);
  EXPECT_EQ(nullptr, t.find("ble"));
}
TEST(CompanionProtoTable, FullTableReusesADisconnectedClient) {
  CompanionProtoTable<2> t;
  t.findOrAdd("a", all)->target_ver = 1;
  auto* b = t.findOrAdd("b", all);
  b->target_ver = 2; b->prefer_live_advance = true;
  auto* c = t.findOrAdd("c", [](const char* id) { return std::string(id) != "b"; });
  ASSERT_TRUE(c);
  EXPECT_EQ(0xFF, c->target_ver);
  EXPECT_FALSE(c->prefer_live_advance);
  EXPECT_EQ(nullptr, t.find("b"));
  EXPECT_EQ(1, t.find("a")->target_ver);
}
TEST(CompanionProtoTable, NeverDropsAConnectedClient) {
  CompanionProtoTable<1> t;
  t.findOrAdd("a", all);
  EXPECT_EQ(nullptr, t.findOrAdd("b", all));
  EXPECT_NE(nullptr, t.find("a"));
}
TEST(CompanionProtoTable, NullAndEmptyIdAreTheSame) {
  CompanionProtoTable<2> t;
  EXPECT_EQ(t.findOrAdd(nullptr, none), t.findOrAdd("", none));
}
int main(int argc, char** argv) { ::testing::InitGoogleTest(&argc, argv); return RUN_ALL_TESTS(); }
```

- [ ] **Step 2: See them fail**

Run: `pio test -e native -f test_companion_history_cursor -f test_companion_proto_table`
Expected: compile errors, headers not found

- [ ] **Step 3: Write both headers**

- [ ] **Step 4: See them pass**

Run: `pio test -e native -f test_companion_history_cursor -f test_companion_proto_table`
Expected: 7 tests pass

- [ ] **Step 5: Use them in `MyMesh`**

Start `history_next_seq` at `COMPANION_FIRST_HISTORY_SEQ`, and use `companionHistoryStart(history_next_seq, history_count)` for a new client in `getNextFromHistoryForClient`. Replace `proto_clients` and `proto_num_clients` by `CompanionProtoTable<MAX_HISTORY_CLIENTS>`. `setClientTargetVer` and `setClientAppName` use `findOrAdd` with `isClientIdConnected`; the two getters use `find` and keep their current answer for unknown clients (0xFF and false).

- [ ] **Step 6: Build and commit**

Run: `PYTHONUTF8=1 pio run -e heltec_v4_companion_radio_usb_tcp`
Expected: `SUCCESS`

```bash
git add examples/companion_radio test/test_companion_history_cursor test/test_companion_proto_table
git commit -m "fix(companion): deliver the first message after a boot"
```

---

### Task 5: Changelog, full checks and size

**Files:**
- Modify: `changelog_ev.md` (Unreleased, `### Fixed`), `docs/companion_protocol.md` if it describes who receives these replies

- [ ] **Step 1: Add the changelog entry**

One entry under **Unreleased**, `### Fixed`, for all companion builds. It names: replies go to the client that asked, contact lists are separate, the first message after a boot is delivered, control data, raw data and unmatched frames now go to every client. It ends with "Native tests and builds, not tested on hardware." The PR number is added when the PR exists.

- [ ] **Step 2: Run all native tests**

Run: `pio test -e native`
Expected: all suites pass, including the five new ones

- [ ] **Step 3: Build the other kinds of companion, one after the other**

| Env | Why |
|---|---|
| `Heltec_v3_companion_radio_usb_tcp` | no PSRAM |
| `heltec_v4_companion_radio_usb_tcp_mqtt` | mesh object in PSRAM, MQTT code |
| `heltec_v4_tft_companion_radio_usb_tcp_touch` | touch screen login. Needs the short paths `PLATFORMIO_BUILD_DIR=G:/p-x/b PLATFORMIO_LIBDEPS_DIR=G:/p-x/ld` |
| `RAK_4631_companion_radio_ble` | nRF52, single transport |

Expected: `SUCCESS` for each

- [ ] **Step 4: Compare the size**

Compare the `RAM:` and `Flash:` lines of the V4 build with the baseline in Global Constraints. If it is over a limit, stop and report. Note the numbers for the PR text.

- [ ] **Step 5: Commit, then ask**

```bash
git add changelog_ev.md docs
git commit -m "docs: note the companion session fixes"
```

Report the results and ask the user before pushing or opening the PR.

## Hardware checks for the user

Not run by the agent. They go into the PR text.

1. RTFM-EV on TCP and the phone on Bluetooth. Log in to a repeater from the phone while RTFM-EV sends commands. The phone gets the answer.
2. Connect the phone while RTFM-EV loads contacts. Both get the full list.
3. Reboot, let another node send one message, then connect a client. The message arrives.
4. Turn Bluetooth on the phone off and on during a contact list. The app loads normally afterwards.
5. Touch build: log in to a room from the screen.
