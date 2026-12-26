# Companion web client

## Overview

The radio can serve its own web client. Open `http://<radio-ip>/` in a browser on
the same network, log in, and chat, manage contacts and channels, and change
settings. There is nothing to install and nothing is loaded from the internet.

* **Board:** Heltec WiFi LoRa 32 V4 with the OLED, env
  `heltec_v4_companion_radio_usb_tcp_web`.
* **Optional:** only this build has it. It is not in the releases, so you build it
  yourself.
* **Works next to your other apps:** the phone app (Bluetooth), RTFM-EV (TCP),
  Home Assistant (WebSocket), USB and other clients stay connected while the page
  is open.
* **How many at once:** two browsers, plus the other clients (up to three on TCP,
  two other WebSocket apps, one on USB and one on Bluetooth). A third browser is
  told that there is no place. Nobody is pushed out to make room for it.

> Hardware testing note: verified to build, and the page is tested in a browser
> against a simulated radio. Nothing has been tested on hardware.

---

# First use

## 1. Flash the web build

Build it (see [supported devices](../README.md#supported-devices) for the build
setup). The build needs the Python package `zopfli==0.4.3` in the Python that
PlatformIO uses. If it is missing, the build stops and prints the command to run.

```bash
export FIRMWARE_VERSION=v1.19.0.1   # your version
sh build.sh build-firmware heltec_v4_companion_radio_usb_tcp_web
```

The files are in `out/`. On a radio that already runs meshcomod, you can upload
the app-only `.bin` with `ota start`, which keeps your settings. The
`-merged.bin` is written from `0x0` over USB and can erase settings such as the
Wi-Fi network. Back up what you cannot lose first.

`ota check` and `ota update` find no build for this env, because none is
published. Flashing a released `usb_tcp` image removes the web client.

## 2. Turn Wi-Fi on

If the radio is not on your Wi-Fi yet, open a serial terminal on USB (115200 baud)
and send:

```text
set wifi.ssid <network name>
set wifi.pwd <password>
wifi.apply
```

In the phone app you can do the same in the Meshcomod chat (`wifi set ssid`,
`wifi set pwd`, `wifi apply`).

## 3. Find the address

The OLED home screen shows the IP address. Over USB, `get wifi.ip` or
`get web.status` also show it.

## 4. Get the first password

The radio makes a random password on the first start with Wi-Fi or Bluetooth on.
Until your first login it is printed on USB at each start, twice: once at start
and again about 15 seconds later.

```text
Web password: <12 characters>
```

It is not printed once an app has used USB. Ask for it instead:

```text
get web.password
```

This works over USB, or in the Meshcomod chat over Bluetooth.

## 5. Open the page and log in

Open `http://<radio-ip>/` and enter the password. Use the IP address. The radio
also accepts its Wi-Fi host name, but no other name.

---

# What the page can do

* Chat: direct messages, channels and room servers.
* Contacts: add by public key, find nodes nearby, favorites, permissions, paths,
  remove.
* Channels: join by hashtag or shared key, share a key, remove, restore Public.
* Repeaters and rooms: log in, status, telemetry, neighbors, ACL, console.
* Settings: name and position, adverts, radio, tuning, contact settings,
  telemetry, flood scope, Bluetooth PIN, custom variables, statistics, sensors,
  clock, reboot, factory reset.
* A console for this radio, with the commands that work from a browser.

The "Meshcomod" contact is shown as "This radio". Use its chat for commands such
as `status` or `ota start`.

## What it cannot do

| Not possible | Why |
| --- | --- |
| Export or import the private key | The radio refuses it for the page. |
| Receive channel data | The radio does not send it to browsers. |
| Set up Wi-Fi on a new radio | The page needs Wi-Fi to load. There is no setup access point or setup page. |
| Read or change the web password, or `ws.auth` | Only USB and Bluetooth may. |

The page's console can change the Wi-Fi settings of a radio that is already
connected (`set wifi.ssid`, `set wifi.pwd`, `wifi.apply`). A wrong value
disconnects the page, and you then need USB or Bluetooth to fix it.

---

# Commands

Send them over USB, in the Meshcomod chat, or in the page's console. None of them
work from the mesh.

| Command | What it does | Who may use it | Default |
| --- | --- | --- | --- |
| `get web.enabled` | Shows `1` (on) or `0` (off). | USB, Bluetooth, TCP, WebSocket, page | on |
| `set web.enabled <0\|1>` | Turns the web client off or on, without a restart. | USB, Bluetooth, TCP, WebSocket, page | on |
| `get web.status` | On or off, address or why it is closed, open browsers, free memory. | USB, Bluetooth, TCP, WebSocket, page | |
| `get web.password` | Shows the password. | USB, Bluetooth | random, 12 characters |
| `set web.password <new>` | 8 to 64 bytes, no space at the start or end. Ends all web sessions. | USB, Bluetooth | |
| `web.password reset` | Makes a new random password, ends all web sessions and clears a lockout. Read it with `get web.password`. | USB, Bluetooth | |
| `get ws.auth` | Shows `open` or `ticket`. | USB, Bluetooth, TCP, WebSocket, page | `open` |
| `set ws.auth <open\|ticket>` | `ticket` closes the WebSocket for everything but logged in browsers. | USB, Bluetooth | `open` |

A factory reset also removes the web password, and the radio makes a new one.

---

# Safety

* **HTTP only.** The password, the session and your messages cross the network
  unencrypted. Use a trusted network only. Do not forward the port to the
  internet.
* **The password protects the page, not the radio.** Apps on TCP port 5000, and
  with `ws.auth open` (the default) on WebSocket port 8765, need no password.
  They can do everything such an app may do, including reading the Wi-Fi password
  and exporting or replacing the private key. With `ws.auth open` that also goes
  for any web page that a computer on your network has open.
* **`set ws.auth ticket`** closes the WebSocket for all of those. It also shuts
  out Home Assistant, the meshcomod web app and other WebSocket apps. It does not
  close TCP port 5000.
* **Bluetooth PIN.** Apps on the network can read the PIN. So "only over USB or
  Bluetooth" does not stop someone who is on your network and also near the radio.
* **`ota start` opens an update page without a password.** It is on the radio's
  own open access point and on its Wi-Fi address, and it stays open until you
  restart the radio. Restart it when you are done.
* Wrong passwords: after 5, there is a wait that doubles up to 5 minutes. Anyone
  on the network can cause that wait.

You can have 4 logins at once. A login ends after 24 hours without use, on logout
and when the radio restarts.

---

# Messages

* The radio keeps the last 128 messages in memory. They are gone after a restart
  of the radio.
* Each browser has its own place in that history, so reading in the page takes
  nothing away from your other apps. A new browser first gets everything the radio
  still has.
* The browser stores its own copy. Logging out keeps it. A different address for
  the radio counts as a new browser, with an empty copy.
* The radio remembers a limited number of clients (16). If it no longer knows your
  browser, it sends its history again. A message that you cleared can then come
  back.
* If the radio received more than 128 messages while your browser was away, the
  oldest are not there any more.
* Messages that you send from another app do not show in the page.
* Only one tab per browser uses the radio. The others say "Open in another tab"
  and have a "Use here" button.

---

# Updates while the page is open

* During an online update (`ota update`, `ota url`) the page shows "Updating the
  radio" with the last progress line. Start one from the page in the Meshcomod
  chat.
* If another app starts the update, the page says so ("OTA: started by another
  client") and reconnects when the radio is back.
* After a failed update the page shows "The update failed: ..." and the reason.
* After 3 minutes without news it says "No news from the radio for 3 minutes" and
  offers a Reconnect button.
* `ota netdiag` sends the same kind of lines, so the page shows "Updating the
  radio" until the reply arrives.
* `ota start` gives port 80 to the update page. An open page stays connected, but
  once it loses the connection it cannot log in again. The web client comes back
  after a restart.

---

# When something is wrong

| The page says | What to do |
| --- | --- |
| "Incorrect web password." | See "Forgot the password" below. |
| "Too many attempts. Try again in N seconds." | Wait, or see "Locked out" below. |
| "Web login is disabled. Check the radio's USB console." | The radio has no readable password. Send `web.password reset` over USB or Bluetooth. |
| "Your session ended. Log in again." | Log in again. This happens after a logout, a password change, `set web.enabled 0` or 24 hours without use. |
| "All browser places on this radio are in use. Trying again every 15 s." | Close the page in another browser. A browser that just disappeared can hold its place for about 40 seconds. |
| "Open in another tab" | Use that tab, or press "Use here". |
| "Disconnected. Retrying in N s..." | Check Wi-Fi and the radio. The page reconnects by itself. |
| "Waiting for the radio" or "The radio is restarting" | Wait. |
| "The radio's WebSocket listener is unavailable." | The WebSocket is off, for example after `tcp off`. Send `tcp on` in the Meshcomod chat from the phone app, or restart the radio. |
| "Could not open a WebSocket to the radio." | Press Reconnect. Check that nothing between you and the radio blocks port 8765. |
| "The radio shows its update page." | `ota start` was used. Restart the radio. |
| "Too many connection attempts. Wait 30 seconds and try again." | Wait 30 seconds. |
| "Disconnected. The login could not be ended on the radio." | The update page has port 80. The login ends when the radio restarts. |
| "Reset requested." or "Power off requested." | Turn the radio on again, or check the USB console after a reset. |
| "Browser storage unavailable. New messages only stay in this tab." | The browser blocks storage, often in a private window. |

**Locked out after wrong passwords:** wait, or send `web.password reset` over USB
or Bluetooth and read the new one with `get web.password`.

**Forgot the password:** `get web.password` over USB or Bluetooth.

**No page at all:** send `get web.status` over USB.

| Status shows | What to do |
| --- | --- |
| `web=off` | `set web.enabled 1` |
| `closed, no Wi-Fi` | Fix Wi-Fi (`get wifi.status`). |
| `closed, port 80 is busy` | The radio tries again by itself. If it stays, restart the radio. |
| `closed, not enough memory` | Restart the radio. If it stays, report the `free=` and `block=` numbers from this reply. |
| `closed for an update` | Wait for the update to end. |
| `closed, update page open until a restart` | Restart the radio. |
| an address | Open exactly that address, on the same network. |

If `ota start` answers "ERR: port 80 is busy, try again in a minute", do that.

---

# For developers

* Page source: `webui/companion/`. Radio side:
  `examples/companion_radio/CompanionWeb*`. Build flag: `WITH_COMPANION_WEB=1`.
* `scripts/generate_companion_web.py` packs the page into one gzipped header at
  build time. The header is not committed. `--check` checks it, `--emit <path>`
  writes the page for a look.
* The page must stay under 65,536 bytes gzipped (zopfli 0.4.3). It loads nothing
  from other hosts, and text from the radio is never inserted as HTML.
* `scripts/companion_web_mock.py` is a simulated radio on
  `http://127.0.0.1:8080` (web password `meshcore`, needs the Python package
  `cryptography`).
* Tests: `node scripts/companion_protocol_test.js`,
  `companion_history_test.js`, `companion_session_test.js`, and the browser tests
  `companion_web_smoke*.js` (need `playwright-core` and Chrome or Edge, each with
  its own fresh mock). `.github/workflows/companion-web.yml` shows how to run
  them. The native suites `test_companion_web_*` cover the radio side logic.
* Design: [companion web client design](superpowers/specs/2026-12-25-companion-web-client-design.md).

## Credit

The page and the login are ported from the companion web client of
[agessaman/MeshCore](https://github.com/agessaman/MeshCore), branch
`observer-firmware-dev`, commit `28a57bb2`, MIT license. We made it work as one of
several clients (own message place, one tab, settings read again before saving,
update notices), removed the observer panel and the Wi-Fi setup page, and matched
the console to this firmware.
