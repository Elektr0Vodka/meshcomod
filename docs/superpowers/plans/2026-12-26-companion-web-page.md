# Companion Web Page (PR 4 of 5) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The web page of the companion: chat, contacts, channels, repeater console and settings, adapted to meshcomod and tested in a real browser against a simulated radio.

**Architecture:** The page, its generator, the simulated radio and the browser test come from agessaman. They are first ported unchanged, so that his tests prove the port, and then changed step by step. The page is one gzipped file in flash. Tasks 1 to 3 need no firmware. Task 4 connects the page to the build and needs PR 2 and PR 3 on `main`.

**Tech Stack:** Plain JavaScript, HTML and CSS without a framework, Python 3 for the generator and the simulated radio, Node with playwright-core for the browser test.

**Spec:** `docs/superpowers/specs/2026-12-25-companion-web-client-design.md` (on `Fix/companion-session-isolation`), sections 2.2, 5.1, 5.4, 6 and 8.

**Source:** agessaman/MeshCore `observer-firmware-dev` at `28a57bb2`, copy in `G:/mcw/agess`. Read only: never push or open anything there.

## Global Constraints

- Page budget: 65,536 bytes gzipped (zopfli 0.4.3), checked by the generator. His page is 60,204 bytes.
- One flag, `WITH_COMPANION_WEB`, decides if the page is built. Other envs get nothing.
- No external files, fonts, scripts or requests to other hosts. Text from the radio is only set with `textContent` or values, never as HTML.
- Hide what our firmware does not support instead of showing it broken.
- Every ported file names agessaman, the repository and the commit. The page credits agessaman in Settings. `license.txt` is not touched.
- Texts in the page: plain English, short. No em or en dashes in new text, comments, commits or docs.
- Branch `Feat/companion-web-page`. Conventional commits, imperative, subject under 72 characters. No co-author trailers or generated footers. PRs only to Elektr0Vodka/meshcomod.
- Work only on `G:`. Only the companion.
- Do not claim hardware results.

## Review Focus

- A second tab of the same browser must not write to the same message store as the first. (Task 3)
- The phone changes a setting while the page is open: saving another setting in the page does not undo it. (Task 3)
- An update started from another client: the page shows it, does not time out, and comes back by itself. (Task 3)
- A node, channel or message with HTML in its name shows as plain text. (Task 2)
- A private browser window, where localStorage or IndexedDB can fail: the page still connects and chats. (Task 3)

## Agents

| Work | Model | Effort | Why |
|---|---|---|---|
| Task 1, port | Sonnet | medium | Mostly copying, his tests are the check |
| Task 2, our features | Sonnet | high | Many small places, must match the firmware |
| Task 3, several clients | Opus | medium | Order of events, tabs and reconnects |
| Task 4, build and CI | Sonnet | medium | Fixed steps |
| Review of tasks 1, 2 and 4 | Sonnet | high | Compare with the source and the firmware |
| Review of task 3 | Opus | medium | Races |
| Final review of the branch | Opus | high | Looks across all tasks |

---

### Task 1: Port the page and its tests unchanged

**Files:**
- Create from his: `webui/companion/{index.html,app.js,protocol.js,history.js,settings.js,console.js,admin.js,style.css}`, `scripts/{generate_companion_web.py,web_asset_strip.py,companion_web_mock.py,companion_web_smoke.js,companion_protocol_test.js,companion_history_test.js}`
- Modify: `.gitignore` (the generated `examples/companion_radio/CompanionWebUiAsset.h`)

**Changes allowed in this task:** the credit lines; in the generator the flag name `WITH_COMPANION_WEB` and no Wi-Fi setup page; in the browser test `playwright-core` with the installed Chrome or Edge (`channel`), chosen by an environment variable, and no Wi-Fi setup cases. If his mock cannot run on Windows, fix that too.

- [ ] **Step 1:** Copy the files, commit them with only the credit lines: `feat(companion): port the web page from agessaman`. This keeps his state visible in the history.
- [ ] **Step 2:** Make the allowed changes.
- [ ] **Step 3:** Run `python scripts/generate_companion_web.py --check`. Expected: about 60,204 bytes gzipped, under the budget.
- [ ] **Step 4:** Run both unit tests with Node. Expected: PASS.
- [ ] **Step 5:** Start the simulated radio, run the browser test. Expected: PASS. If a case fails, find out whether it also fails with his unchanged files before changing anything.
- [ ] **Step 6: Commit** `build(companion): generate and test the web page here`

---

### Task 2: What our firmware has and has not

**Files:** Modify `index.html`, `app.js`, `settings.js`, `console.js`, `admin.js`, `companion_web_mock.py`, `companion_web_smoke.js`, `companion_protocol_test.js`

- Remove the observer panel, editor, detection and its console commands.
- Console suggestions: only commands that `handleMeshcomodCommand` in `examples/companion_radio/MyMesh.cpp`, the local command path behind `cmd.localCli`, and the shared CLI really answer. Removed for sure: `memory`, `stats-radio-diag`, `gps ...`, `fan`, `ble.name`, `adc.multiplier`, the `ui.*` keys, `int.thresh`, `agc.reset.interval`, `txdelay`, `direct.txdelay`, `radio.fem.txgain`, `buzzer`, and `web.password` with its button. Added: `snmp`, `wifi.apply`, the receive filter, `web.status`, `web.enabled`. `radio.fem.rxgain` only when the radio reports a board that has it. Write in the report which source line answers each command that stays.
- These removals are for the local radio. The console for a remote repeater keeps its own list, because that repeater runs other firmware.
- Frequency from 300 MHz for the local radio.
- The stored contact "Meshcomod" (public key starts with `4D4553 48434D`) is a chat only: no edit, favorite, remove, path or telemetry buttons.
- Settings: the session flood scope says "Applies to every app connected to this radio."
- Login help: "Run `get web.password` over USB or Bluetooth to see it." Settings: "Page based on the companion web client by agessaman (MIT)." with the repository name as text.
- No battery reading (0 mV) shows no battery, instead of 0 V.
- The mock answers like our firmware: protocol version 27, live messages (codes 16 and 17) are never sent to a browser, unknown commands answer as ours do, the Meshcomod contact is in the list.

- [ ] **Step 1:** Change the browser test and unit tests first, one case per point above, plus names with `<img src=x onerror=...>` for a node, a contact, a channel and a message. Run. Expected: the new cases fail.
- [ ] **Step 2:** Change the page and the mock.
- [ ] **Step 3:** Run all tests and the size check. Expected: PASS, and the size goes down.
- [ ] **Step 4: Commit** in at least two commits: removals, and additions.

---

### Task 3: One of several clients

**Files:** Create `webui/companion/session.js` (client id and active tab). Modify `app.js`, `settings.js`, `protocol.js`, `index.html`, the generator's asset list, the mock and the tests

- **Client id.** `web-` plus 16 lowercase hex digits from `crypto.getRandomValues`, kept in localStorage under `clientId`. A bad or missing value is replaced. If storage fails, the id lives as long as the page. `CMD_APP_START` carries it: byte 1 is its length, then the id, then the app name `MeshCore Web`. Check that this name does not match `appPrefersLiveAdvance` in the firmware.
- **One active tab.** A `BroadcastChannel` named after the radio's host. A new tab asks, an active one answers within 300 ms. The new tab then shows "Open in another tab" with the button "Use here", which makes the other tab close its socket and show the same text. Two tabs that open at the same moment: the one with the lower random number wins. Without `BroadcastChannel` the page works as one tab.
- **Read before save.** `saveOther` first asks the radio for its current values (`CMD_APP_START` reply), then changes only the edited fields. If a field that the user edited was changed by another client meanwhile, the user's value wins.
- **4001:** "All browser places on this radio are in use. Trying again every 15 s." **1013** and other closes: reconnect as today. **1008:** back to the login.
- **Update notice.** Frames `0x8C` with tag 0 (byte 1 is 0, bytes 2 to 5 are 0) are update lines. Show "Updating the radio" with the last line, and pause the 10 s request timeout until a frame other than an update line arrives or the socket closes. After the close: "The radio is restarting", and reconnect.
- **Messages.** The same message can arrive again after a reconnect, and the page must not show it twice. Check how `history.js` tells them apart, and that two different messages with the same text and time from different senders both stay.

- [ ] **Step 1:** Extend the mock: two browser places, 4001 for a third, a second client that changes settings, an update that is started from outside, a message that is sent again after a reconnect.
- [ ] **Step 2:** Write the failing browser cases: every point above, two browsers with their own history, a browser with storage switched off.
- [ ] **Step 3:** Implement. Run all tests and the size check. Expected: PASS.
- [ ] **Step 4: Commit** per point.

---

### Task 4: Build, CI, docs (after PR 2 and PR 3 are on `main`)

- [ ] **Step 1:** Merge `main`. Add the generator to `extra_scripts` of `heltec_v4_companion_radio_usb_tcp_web` and let the server of PR 3 send the page (gzip, ETag, no inline exceptions beyond its own policy header).
- [ ] **Step 2:** CI: run the generator check, the unit tests and the browser test when `webui/`, the scripts or the server change. Pin the versions of playwright-core, zopfli and cryptography.
- [ ] **Step 3:** Build the web env and `heltec_v4_companion_radio_usb_tcp`. The second one must not change in size.
- [ ] **Step 4:** `changelog_ev.md` with credit to agessaman and the test status. Commit.
