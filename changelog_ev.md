# Changelog: Elektr0Vodka fork

What this fork ([Elektr0Vodka/meshcomod](https://github.com/Elektr0Vodka/meshcomod)) changes on top of upstream [ALLFATHER-BV/meshcomod](https://github.com/ALLFATHER-BV/meshcomod). Upstream changes pulled in by a sync are not repeated here; see [`RELEASES.md`](RELEASES.md) for those.

Newest first. Each entry names the PR that landed it.

## How to keep this up to date

- Add an entry under **Unreleased** in the same PR as the change.
- Group by `Added`, `Changed`, `Fixed`, `Removed`, `CI and build`, `Docs`.
- Note hardware test status for firmware changes (built only, or verified on which board).
- When syncing upstream, record the upstream version under **Upstream syncs** and nothing else.
- To list fork-only commits: `git log --oneline --no-merges upstream/main..main`

## Unreleased

### Added

- **Clock and date on the home screen** (#39): the `ui-new` home screen (Heltec V3 and V4 OLED, T-Echo, T114 and the other `ui-new` boards) can show the time and date, ported from MeshCore 1.19 (meshcore-dev/MeshCore#3966) onto the fork's screen, so the `MQTT n/m up`, BLE pin and IP lines stay. Turn it on with `set ui.show_clock 1`, set the offset from UTC with `set tz.offset <hours>` (-12 to +14, a fixed offset without daylight saving). Both are new prefs bytes appended after the CAD byte, so older prefs files load with the clock off (or the board's `UI_SHOW_CLOCK` default, on for the T114 and ThinkNode M8 as upstream) and UTC. `tz.offset` used to answer `Error: unsupported` in the companion. On a 128x64 OLED the message count and date share the top line; until the clock is set it shows `--:--`. Builds, not tested on hardware.
- **MQTT observer uplink (`_mqtt` envs)** (#37): new `heltec_v4_companion_radio_usb_tcp_mqtt`, `heltec_v4_r8_companion_radio_usb_tcp_mqtt`, `Xiao_S3_WIO_companion_radio_usb_tcp_mqtt` and `Heltec_v3_companion_radio_usb_tcp_mqtt` envs send every packet the radio hears or sends to MQTT brokers (letsmesh analyzers, DutchMeshCore collectors, MeshMapper and about 40 more presets; 6 configurable slots, up to 5 connected), while USB, TCP, WebSocket and BLE, SNMP, manifest OTA, full capture and the receive filter all stay. The uplink is Dutch-MeshCore's Companion Observer code (`dmc-observer-dev`), vendored by `scripts/vendor_dmc_observer.sh` with four small local patches ([`docs/dmc_observer_vendor.md`](docs/dmc_observer_vendor.md)); about 550 of its native tests come along. Fresh installs use DMC's defaults (`dutchmeshcore-1`, `dutchmeshcore-2`, `meshcore-analyzer-eu`, timezone Europe/Amsterdam); `mqtt.iata` has to be set. The companion keeps Wi-Fi: settings stay in NVS, and only on the first boot of an `_mqtt` image an SSID left in `/mqtt.json` by a DMC firmware is adopted, when the companion has none. BLE stays a toggle: on the Heltec V3 (no PSRAM) BLE running at boot leaves one broker slot instead of two, and turning BLE on while the brokers hold its memory (or, on the V3, next to two connected slots) is refused with a reply and an OLED message that say so. PSRAM boards put the mesh object and the TLS buffers in PSRAM. The V3 build uses DMC's measured settings: 150 contacts, reduced-TLS mbedTLS archives (4 KiB outbound record, mirrored to this repo's `mbedtls-4k` pre-release and checked against pinned hashes) and an 8 KiB AsyncTCP stack; contacts beyond 150 are kept on flash (see Fixed), and `ota update` may need the slots set to `none` first. SNMP gains `.3.1.0` to `.3.3.0` on these builds, and the V4/V3 OLED shows `MQTT n/m up`. Setup in [`docs/companion_mqtt.md`](docs/companion_mqtt.md). Builds, not tested on hardware.
- **Full capture for observer apps** (#29): opt-in command `0xE0` makes the companion also push (`0xC0`) the frames it normally drops: valid frames of 174 to 255 bytes that do not fit the `0x88` RX log push, frames received with a CRC or header error (kept by the RadioLib wrapper, two slots), and on ESP32 a count of frames lost to a full receive queue. Frames that do not fit one 176-byte push are split in two. RAM-only setting, cleared on reboot and when no app is connected. Nothing extra is transmitted. Wire format in [`docs/companion_protocol.md`](docs/companion_protocol.md#10-full-capture-meshcomod); the encoder has native tests (`test_full_capture`). RTFM-EV reads it (Elektr0Vodka/RTFM-EV#366). Builds (Heltec V3 `usb_tcp`, RAK4631 USB), not tested on hardware.
- **Thirteen more nRF52 companion boards** (#23): the existing upstream BLE and USB companion envs for the LilyGo T-Echo Lite (with and without shell), RAK4631, RAK3401, Seeed SenseCAP T1000-E, Heltec T114, T1, T096 and MeshPocket, Elecrow ThinkNode M1 and M8, B&Q Nano G2 Ultra, the nRF52840 Pro Micro DIY board and Keepteen LT1 join the release list (28 envs, `.uf2` + DFU `.zip` each). Single-transport like the other nRF52 boards. All build with at least 31% flash free. Builds, not tested on hardware.
- **Eight more multi-transport companion boards (experimental)** (#18): `usb_tcp` envs (USB + TCP + WebSocket + BLE, SNMP, manifest OTA) for the Heltec Vision Master E290 and T190, Heltec RC32, LilyGo T-Beam 1W, Meshnology W12, Station G2, Station G3 (ESP32-S3) and Elecrow ThinkNode M9, all added to the release list. All are 16 MB ESP32-S3 boards and reuse the display driver of their stock companion builds. The T-Beam 1W and both Stations default to the 4 MB partition layout, so their envs select `default_16MB.csv`. The ThinkNode M9 `variant.h` macro `DONE` (unused) is renamed `PIN_CHARGE_DONE` because it broke the SNMP library's parser enum. Builds, not tested on hardware.
- **Six more multi-transport companion boards (experimental)** (#15): `usb_tcp` envs (USB + TCP + WebSocket + BLE, SNMP, manifest OTA) for the Heltec Wireless Tracker V2, Heltec Vision Master E213, Seeed Xiao S3, RAK3112, LilyGo T-ETH Elite and LilyGo T-Beam S3 Supreme, all added to the release list. Each is an ESP32-S3 with at least 8 MB flash on its existing partition table and reuses the display driver of the board's stock companion builds (RAK3112 and T-ETH Elite are headless). The T-ETH Elite build runs over Wi-Fi; its Ethernet port is not used, as upstream has no Ethernet companion for it either. Marked experimental in the README: nobody working on the fork owns these boards, so beyond building, nothing board specific (display, buttons, battery, free heap) has been checked. Builds, not tested on hardware.
- **Seeed Wio Tracker L1 / L1 Pro companions** (#14): the existing upstream `WioTrackerL1_companion_radio_ble` and `WioTrackerL1_companion_radio_usb` envs are now in the release list, so the fork builds and releases them (`.uf2` + DFU `.zip`). The nRF52840 has no Wi-Fi, so these are single-transport (BLE or USB) with no TCP, SNMP or manifest OTA. The CAD toggle and receive filter build in. Builds, not tested on hardware.
- **LilyGo T-Echo companions** (#16): the existing upstream `LilyGo_T-Echo_companion_radio_ble` and `LilyGo_T-Echo_companion_radio_usb` envs are now in the release list (`.uf2` + DFU `.zip`). Like the Wio Tracker L1 this is an nRF52840 without Wi-Fi, so the builds are single-transport (BLE or USB) with no TCP, SNMP or manifest OTA. The e-ink ui-new UI, CAD toggle and receive filter build in. The T-Echo Lite is not included. Builds, not tested on hardware.
- **LilyGo T-Echo Card companions** (#16): `LilyGo_T-Echo_Card_companion_radio_ble` and `_usb` join the release list, single-transport like the T-Echo, with the ui-tiny UI and its CAD page. Builds, not tested on hardware.

### Changed

- **UI code moved to MeshCore's new layout** (#36): MeshCore `dev` moved the companion UIs to `src/helpers/ui/companion-{new,orig,tiny}`, moved `NodePrefs.h` to `src/helpers/CompanionNodePrefs.h`, and creates `ui_task` in each board's `target.cpp`. The fork's own UI code and binary prefs struct now live at those paths, unchanged in behavior. `main.cpp` hands the UI its serial interface with `ui_task.setSerial()`. The repeater TCP and room multitransport screens move to `src/helpers/ui/repeater-tcp` and `src/helpers/ui/room-mt`, because MeshCore replaced the per-example repeater and room UIs with one shared `server/UITask`, which the stock repeater and room builds now use. The Heltec V4 GPS standby pin (#34) and the touch GPS baud setting moved onto MeshCore's new `NmeaGpsDriver` (`setStandbyPin`, `setBaudRate`). Builds, not tested on hardware.
- **Chip features behind the board** (#28): the device MAC, the `bootloader` reboot into download mode, the SNMP memory figures and the `ota status` progress now come from new `MainBoard` methods (`getDeviceMac`, `canRebootToBootloader` / `rebootToBootloader`, `getMemStats`, `getHttpOtaProgress`) with "not available" defaults. The ESP32 code, including the S2/S3/C3-only force-download register, moves into `ESP32Board.cpp`, so the companion `MyMesh.cpp` and SNMP agent no longer carry chip `#if` guards for these. New boards and chips get a working build by default; a chip that can do more overrides the method. Replies are unchanged, except two: `bootloader` on non-ESP32 boards now says `not supported on this chip` like the classic ESP32 does, and `mac` on nRF52 boards now shows the BLE address (from FICR) instead of `n/a`. Builds (S3, classic ESP32, C6, nRF52), not tested on hardware.

### CI and build

- **`_mqtt` envs in the release list and PR check** (#37): the four `_mqtt` envs release with their boards (63 release envs), and the PR check also builds `Heltec_v3_companion_radio_usb_tcp_mqtt`. For `*_mqtt` envs `build.sh` fetches and verifies the reduced-TLS archives from the `mbedtls-4k` pre-release. Side finding: the `-D CONFIG_MBEDTLS_*` flags in the `usb_tcp` envs cannot change the precompiled mbedTLS (the framework ships it with 16 KiB in and out buffers), so they do nothing; the `usb_tcp` images are left as they are for now.
- **One board list: `companion_boards.ini`** (#27): the released companion boards now live in one fork-owned file, one section per board (name, MCU, display, envs, status, PR-check envs). `scripts/companion_boards.py` derives the `build.sh` release list, the PR build matrix and the README device table from it, and a new Companion Boards Check workflow fails when the README table is stale, an env is listed twice or has no `[env:...]` section. Adding a board is now one ini section plus `python3 scripts/companion_boards.py readme --write`. The env list and PR matrix are unchanged by the move (same 59 release envs in the same order, same 5 PR envs).
- **Companion releases build without debug logging** (#26): the companion release workflow now sets `DISABLE_DEBUG=1`, as the repeater release already did. Before, released envs that enable `BLE_DEBUG_LOGGING` or `MESH_DEBUG` in their ini (several nRF52 BLE boards, e.g. the Wio Tracker L1) shipped with it on. The Wio Tracker L1 BLE build drops about 2.4 KB of flash.
- **PR build check builds through `build.sh`** (#26): it now runs `build.sh build-firmware` with `DISABLE_DEBUG=1`, like the release, instead of plain `pio run`, so the flags `build.sh` adds (the manifest OTA code via `OTA_VARIANT`, the debug-flag removal) compile on every PR. Changes to `build.sh` and `scripts/` now trigger the check.
- **PR build check covers classic ESP32** (#21): `Heltec_v2_companion_radio_ble` joins the PR matrix so companion code that only builds on the S3, like the `bootloader` register write fixed in #17, is caught before merge.
- **PR build check covers nRF52** (#14): `WioTrackerL1_companion_radio_ble` joins the PR matrix so fork companion code that only builds on ESP32 is caught.

### Docs

- **README lists the ThinkNode M7** (#26): its BLE and Ethernet companions were in the release list but missing from the device table. The nRF52 board count in the README and `CI_RELEASES.md` is now 17 (T-Echo Lite with and without shell are separate builds).
- **Docs match the release flow**: `AGENTS.md` gains a "Releases in this fork" section (CI tags, PR-only changes to `main`, changelog per PR) and marks the `prebuilt/` flow as upstream legacy. `RELEASE_PROCEDURE.md`, `REPEATER_RELEASE_PROCEDURE.md` and `prebuilt/README.md` say the same at the top. The docs site home links the fork docs, and `CI_RELEASES.md` names the nRF52 `.uf2` / `.zip` assets.
- **Docs follow the new boards** (#19): README notes for flashing and building nRF52 boards, CAD toggle board examples, PR tags on changelog entries.
- **Fork changelog** (#11): this file, `changelog_ev.md`.
- **README describes the fork** (#11): an "About this fork" section with per-feature test status, a hardware test column on the device table, flashing from this fork's pre-releases, and sync steps from upstream meshcomod.
- **Dark theme for the docs site** (#11): a light/dark toggle in the header. Light is the original look; the choice is remembered per browser.

### Fixed

- **Eight fixes from MeshCore `dev`** (PR pending): picked from the unreleased `dev` branch (checked at `24dd9dcc`), not a full sync. Native tests pass and the Heltec V4 and V3 `usb_tcp` and RAK4631 BLE companions build; none of these fixes has its own unit test, and nothing was tested on hardware.
  - `sendFlood()` returns the packet to the pool when it refuses it (TRACE packet or invalid path hash size). Each refusal used to lose one packet from the pool (`033dd4e6`; its companion `path_hash_mode` clamp was already in this fork).
  - The SX1262 AGC lockup patch (register `0x8B5`) is now on for every SX1262 board instead of only those that set `SX126X_REGISTER_PATCH`. Build with `-D SX126X_REGISTER_PATCH=0` to turn it off (`5c2e3c09`).
  - Changing the radio settings at runtime restarts receive. A frequency jump of 20 MHz or more could leave an SX126x deaf until its next transmit or AGC reset (`53f60491`, `fd138227`).
  - A flood packet with 1-byte path hashes is no longer forwarded past 63 hops. The 6-bit hop count wrapped at 64 and the packet went out again as a fresh one (`fb0aab44`, `a9a9885a`).
  - The transmit budget keeps the fraction of a millisecond it used to drop on every refill, which made it refill up to about 40% slower than the duty cycle allows (`02099f85`).
  - Adverts with type 0 are ignored. That type marks the reserved anonymous slots, so each such advert could leak a contact slot (`1b2e4404`, `7cc6d913`).
  - ESP32 boards report MCU temperatures below 0 C correctly, and an unavailable reading stays NaN (`a721e9ae`).
  - Repeaters and room servers refuse `setperm` with an empty key, which deleted the first entry in the access list (`73afcffa`).
- **`ota update` rebooted instead of updating** (#40): the HTTP OTA ran on the 8 KB Arduino loop task, about 5 KB deep inside the companion command handler, and the HTTPS handshake overflowed it (`Stack canary watchpoint triggered (loopTask)`, reset reason panic), captured on a Heltec V4 with heap to spare. The download now runs on its own 16 KB task (`HTTP_OTA_TASK_STACK`) while the loop task waits, so callers still see a synchronous call; when there is no heap for that stack it runs inline as before. Raising the loop stack instead was ruled out: on the touch build that starved BLE init. Applies to every ESP32 build with HTTP OTA (companions and repeaters).
- **HTTP OTA crashed when BLE was on** (#40): before downloading, the OTA frees the BLE stack with `NimBLEDevice::deinit(true)`, which also `delete`d the server callbacks, our `SerialBLEInterface`, a member of a static object, so the companion aborted in `heap_caps_free` and rebooted before any progress line went out. Seen on a Heltec V4 with BLE on (decoded panic). The callbacks are now registered with `deleteCallbacks = false`. Applies to every ESP32 companion that uses NimBLE.
- **`ota url` with a long URL got HTTP 404** (#40): companion commands were copied into a 128-byte buffer, so `ota url` with a full OTA server image URL (134 characters for the Heltec V4) lost the end of the file name and the server answered 404. The buffer is now 320 bytes and static, so it also no longer sits on the loop task's stack during an HTTP OTA. Verified on a Heltec V4 `usb_tcp` with BLE on: with these three fixes, `ota url` with the 135-character HTTPS image URL from the OTA server downloaded, verified and rebooted into the new image.
- **Contacts beyond the table size are kept** (#37): a companion whose contact table is smaller than its contacts file (for example the Heltec V3 `_mqtt` image with 150 contacts, flashed over a `usb_tcp` node with up to 350) used to drop the extra contacts at the first save, which happens on its own after adverts. The records that do not fit now go to `/contacts3.tail` at load and back into `/contacts3` after every save, minus any contact the table holds again, so a bigger build gets them all back. Unit tested (`test_contact_tail`), not tested on hardware.
- **`set af nan` refused in the companion CLI** (#36): `set af` and `set dutycycle` checked for out-of-range values, and NaN fails every comparison, so `set af nan` was saved, and `constrain()` at boot kept it. Both now accept only values inside the range, and a stored NaN airtime factor resets to 1.0 at boot. MeshCore #3646 fixed the same thing in `CommonCLI`, which the companion does not use. Builds, not tested on hardware.
- **Forged packets no longer land in empty anon contact slots** (#32): an unused anon slot holds an all-zero public key, which derives an all-zero shared secret whatever the node's private key is. `searchPeersByHash` matched those slots for `src_hash` 0x00, so a sender in radio range could encrypt `TXT_MSG`, `PATH`, `REQ` or `RESPONSE` packets under that known key and have them accepted. The 8 empty slots also filled the 8 search results and hid real contacts whose key starts with 0x00. Contact lookups now skip empty slots. Cherry-picked from MeshCore `dev` (meshcore-dev/MeshCore#3639), which has not been released yet. Unit tested, not tested on hardware.
- **Short app frames no longer act on stale bytes** (#25): `handleCmdFrame` now checks a minimum length for the commands that read fixed payload bytes without one (channel text, remove/share/get contact by key, radio, TX power, tuning, other params, auto-add, reboot, factory reset) and answers `ERR_CODE_ILLEGAL_ARG`. A channel text frame shorter than 7 bytes used to pass a negative length to `memcpy` in `sendGroupMessage` (inherited from MeshCore 1.18.0); `sendGroupMessage` now also refuses a negative length. Builds, not tested on hardware.
- **WebSocket frames of 126 bytes or more** (#25): the WebSocket server read the 16- and 64-bit extended payload length little-endian. RFC 6455 sends it big-endian, so any client frame of 126 bytes or more broke the stream. Builds, not tested on hardware.
- **`get cad` / `set cad` in the companion CLI** (#25): both answered `Error: unsupported` although CAD has been a runtime setting since the CAD toggle. They now read and set it live, with the same syntax and replies as the repeater and room server. The tuning-params frame now applies CAD through the same `setCADEnabled` path. Builds, not tested on hardware.
- **GPS on/off survives a reboot** (#33): the saved setting was never applied at boot, because the detection probe always leaves GPS off, so `set gps 1` had to be repeated after every reboot. Non-touch companions now reapply it right after `sensors.begin()`. Touch builds already did this in `UITask::begin()`, and `PERSISTANT_GPS` boards never stop GPS, so both are left out. From upstream PR ALLFATHER-BV/meshcomod#58 by Jason Chapman, verified by the author on a Heltec V4.3 at v1.17.0.4. Builds here, not tested on hardware on this fork.
- **ESP32-C6 companions build** (#22): the C6 envs run Arduino core 3.x but inherited NimBLE-Arduino 1.4.3, which only builds against core 2.x. `esp32c6_base` now uses NimBLE-Arduino 2.3.9, and `SerialBLEInterface` implements both callback APIs (picked at compile time), so the S3 boards stay on 1.4.3. All C6 companion envs (Xiao C6, Meshimi, WHY2025 badge, T-LoRa C6, M5Stack Unit C6L) build. Builds, not tested on hardware.
- **`DISABLE_DEBUG=1` builds on nRF52** (#20): `build.sh` undefined `CFG_DEBUG`, which the nRF52 Arduino core reads unconditionally, so every nRF52 build with `DISABLE_DEBUG=1` failed. It now sets `CFG_DEBUG=0`.
- **Heltec V4 GPS gets a fix** (#34): the L76K has a standby pin (GPIO 40) separate from its power enable, and nothing drove it. The module passed the boot probe but never searched for satellites, so positions stayed at 0,0 with GPS on. `MicroNMEALocationProvider` gains an optional standby pin (asleep until `begin()`, back to sleep on `stop()`) and only the V4 passes one, so other boards that define `PIN_GPS_STANDBY` are unchanged. Ported from upstream PR ALLFATHER-BV/meshcomod#57 by Jason Chapman, which the author verified on a Heltec V4.3 at v1.17.0.4. Builds here, not tested on hardware on this fork.
- **T-Echo Card companions build again** (#16): the ui-tiny UI still took the upstream 1.18 `MultiSerialInterface*`, while meshcomod passes the board's own serial interface. It now takes `BaseSerialInterface*` like ui-new.
- **Companion builds on classic ESP32** (#17): the `bootloader` CLI command wrote the RTC force-download bit, which only the S2, S3 and C3 have, so every classic ESP32 companion (Heltec V2, T-Beam, T-LoRa and others) failed to compile. Chips without the bit now reply `bootloader: not supported on this chip`. The ESP32-C6 envs still do not build: they run Arduino core 3.x while `esp32_base` pins NimBLE-Arduino 1.4.3, which needs core 2.x.
- **Companion builds on nRF52** (#14): two pieces of upstream meshcomod companion code assumed ESP32 and broke any non-ESP32 companion build. The backup import used the ESP32 PSRAM allocator (`heap_caps_*`); it now uses the default allocator elsewhere. `ota status` read HTTP OTA progress globals that only `ESP32Board.cpp` defines; it now reports `ota: idle` on boards without HTTP OTA.
- **Docs site deploy** (#12): the Pages workflow no longer writes upstream's `docs.meshcore.nz` CNAME into `gh-pages`, and `mkdocs.yml` points at this fork (`elektr0vodka.github.io/meshcomod`) instead of `meshcore-dev`. GitHub Pages must serve the `gh-pages` branch for the mkdocs site to show; it was serving `main` `/docs` through Jekyll.

## 2026-10-16

### Added

- **Heltec Wireless Tracker companion** (#10): new `Heltec_Wireless_Tracker_companion_radio_usb_tcp` env (USB + TCP + WebSocket + BLE, SNMP, HTTP OTA) on the ui-new ST7735 screen. Added to the release list. Builds, not tested on hardware.
- **More multi-transport companion boards** (#7, released in #9): `usb_tcp` envs for Heltec V4 R8, V4 R8 TFT, V4 TFT (non-touch, ui-new) and WSL3 (headless). They use the board's default partition table, so `partSig` refuses an OTA between the touch and non-touch V4 TFT builds. Built, not tested on hardware.
- **Manifest OTA: `ota check` and `ota update`** (#6): companions read `<OTA_MANIFEST_BASE>/<OTA_VARIANT>.json` from the DutchMeshCore OTA server and decide whether a newer build exists. Numeric version compare, no downgrades, partition layout changes refused (needs a USB flash). Manifest fetched over plain HTTP so the check costs no TLS heap. Logic lives in `src/helpers/OtaManifest.h` with native unit tests. See [`docs/companion_manifest_ota.md`](docs/companion_manifest_ota.md).
- **SNMPv2c agent** (#4, #7): ported from the Dutch-MeshCore observer. Compile-flag gated (`WITH_SNMP`) and off at runtime until `set snmp on`. Enabled on V3, V4 OLED, Wireless Paper, Xiao S3 WIO and all new `usb_tcp` boards. Settings in NVS, so the NodePrefs layout is unchanged. Costs about 33 KB flash. See [`docs/companion_snmp.md`](docs/companion_snmp.md).
- **Receive filter** (#3): `filter` CLI that drops malformed group text, group text older than N minutes and floods relayed by a blocked repeater prefix, and hides text by sender or content rules (block, throttle, dose). Junk is dropped before repeating; sender and text rules only hide, so the mesh is never censored. Direct and addressed traffic is never filtered. Off by default, settings in `/cfilter.json`. Ported from the Dutch-MeshCore companion filter. See [`docs/companion_receive_filter.md`](docs/companion_receive_filter.md).

### Changed

- **SNMP OIDs aligned with the observer tier 1 layout** (#8): shared OIDs keep the observer's meaning, type and unit; values the companion lacks read `noSuchObject`. Added MCU temperature, reset reason, TX queue, flood/direct dups, RX air time (moved from `.6.5` to `.2.15`), error flags, NTP synced and lowest free heap. Companion-only values moved to `.9` (clients, contacts, channels) and `.10` (receive filter totals). Battery and temperature sampled every 30 s off the hot path.
- **`ver` reports `-dmc-filter`** (#3) on builds with the receive filter. `FIRMWARE_VERSION` itself stays plain because OTA and the flasher parse it.
- **`build.sh` bakes OTA settings** (#6): for `*companion_radio_usb_tcp*` envs it passes `OTA_VARIANT` and `OTA_MANIFEST_BASE` (default `https://ota.dutchmeshcore.nl/meshcomod/v`, override with `OTA_MANIFEST_BASE_URL`) and writes `out/<env>.partsig` via `scripts/partition_signature.py`.

### Fixed

- **`build.sh` leaked per-env flags** (#6): `PLATFORMIO_BUILD_FLAGS` is now restored after each env, so one env's `-D` flags no longer carry into the next in a multi-env build.

### Removed

- `CNAME` for GitHub Pages (#6).

### CI and build

- **Matrix companion build** (#9): one runner per board, cached PlatformIO toolchains and libdeps. Board list comes from `build.sh get-meshcomod-companion-firmwares-to-build`. The release only runs when every board built.
- **Pre-releases** (#5): `prerelease` input on manual runs, and tags with a suffix (e.g. `companion-v1.18.0.2-rc1`), publish a GitHub pre-release. Never marked latest and not served over the air. `prune-releases.sh` keeps 5 stable and 3 pre-releases separately.
- **Manual builds use the firmware line** (#3): `workflow_dispatch` reads `FIRMWARE_VERSION` from `MyMesh.h` (or an optional `version` input) instead of the branch name.

## 2026-09-10 (v1.17.0.4-DMC-EV)

Prebuilt drop: [`prebuilt/releases/companion/v1.17.0.4-DMC-EV/`](prebuilt/releases/companion/v1.17.0.4-DMC-EV/) for V4 OLED, V3, V4 TFT touch, Wireless Paper and Xiao S3 WIO. Only V4 and V3 verified on hardware.

### Added

- **Runtime CAD toggle** (#1): CAD before TX is now a persisted `cad_enabled` pref (default on) applied live without a reboot. Exposed through an optional trailing byte on `CMD_SET_TUNING_PARAMS` and `CMD_GET_TUNING_PARAMS`, backward compatible with older apps. See [`docs/companion_cad_toggle.md`](docs/companion_cad_toggle.md) and [`docs/companion_protocol.md`](docs/companion_protocol.md).
- **On-device CAD controls** (#1): dedicated CAD page in ui-new (V4, V3) and ui-tiny, a switch in the ui-touch Experimental settings, and a read-only status on the ui-orig home screen.

### Changed

- CAD enabled by default for companions.

### Fixed

- **V4 TFT touch build on Windows** (#1): partition CSV comments rewritten in ASCII, since PlatformIO reads it as cp1252 and failed on box-drawing characters.

### Docs

- Contribution conventions added to [`AGENTS.md`](AGENTS.md).

## Upstream syncs

| Date | Upstream | PR |
|------|----------|----|
| 2026-10-15 | ALLFATHER-BV/meshcomod at MeshCore v1.18.0 (companion `v1.18.0.1`) | #2 |
| 2026-11-01 | ALLFATHER-BV/meshcomod at `949627fe`, still MeshCore v1.18.0 (sync cursor reuse) | #31 |
| 2026-11-23 | MeshCore `dev` at `ae283810` (unreleased, 231 commits past v1.18.0) | #36 |
| 2026-12-03 | MeshCore v1.19.0 at `a2921870` (companion `v1.19.0.1`); ALLFATHER-BV/meshcomod had nothing new since `949627fe` | #38 |
