# Companion web client

## Overview

The radio can serve its own web client. Open `http://meshcomod.local/` or `http://<radio-ip>/` in a browser on
the same network, log in, and chat, manage contacts and channels, and change
settings. There is nothing to install and nothing is loaded from the internet.

* **Board:** Heltec WiFi LoRa 32 V4 with the OLED, env
  `heltec_v4_companion_radio_usb_tcp_web`.
* **Optional:** only this build has it. Every other build, such as
  `heltec_v4_companion_radio_usb_tcp`, is without it.
* **Works next to your other apps:** the phone app (Bluetooth), RTFM-EV (TCP),
  Home Assistant (WebSocket), USB and other clients stay connected while the page
  is open.
* **How many at once:** two browsers, plus the other clients (up to three on TCP,
  two other WebSocket apps, one on USB and one on Bluetooth). A third browser is
  told that there is no place. Nobody is pushed out to make room for it.

> Hardware testing note: on one Heltec V4, from Windows, the page opens, logs in and
> sends messages next to a phone on Bluetooth and RTFM-EV on TCP. The map, sorting and
> replies were tried there too. The other functions are tested in a browser against a
> simulated radio only. Phones, other browsers and
> two such radios on one network were not tried.

---

# First use

## 1. Flash the web build

Download it from a release or build it. Which file you need depends on the radio:
the one that ends in `-merged.bin` is the whole flash, written from `0x0`. The
other `.bin` files are the app only.

**From a release**

Open the [releases](https://github.com/Elektr0Vodka/meshcomod/releases) and pick a
`companion-` release that has files for `heltec_v4_companion_radio_usb_tcp_web`.
Older releases have none. Take one of these, with `_web` in its name:

| Your radio | File |
| --- | --- |
| New, or with other firmware | `heltec_v4_companion_radio_usb_tcp_web-<version>-<hash>-merged.bin` |
| Already runs meshcomod | `heltec_v4_companion_radio_usb_tcp_web-<version>-<hash>.bin` |

You do not need the `.partsig` file or the other files with this name.

**Or build it**

See [supported devices](../README.md#supported-devices) for the build setup. The
build needs the Python package `zopfli==0.4.3` in the Python that PlatformIO uses.
If it is missing, the build stops and prints the command to run.

```bash
export FIRMWARE_VERSION=v1.19.0.1   # your version
sh build.sh build-firmware heltec_v4_companion_radio_usb_tcp_web
```

The files are in `out/`.

**A new V4, or one with other firmware, over USB**

If the radio has other firmware now, such as standard MeshCore, back up its key
first. The key is what makes it the same node to your contacts.

* Companion firmware: in the MeshCore app, open Settings, press `Export Settings`,
  choose `Select All` and confirm (see the [FAQ](faq.md), 6.7). Open the file and
  look for `"private_key"`, followed by 128 characters. **If it is not there, do
  not flash.** The `"public_key"` in the file should be the one that the app shows
  for this radio. Keep the file private: with that key, anyone can pose as your
  radio. After flashing, use `Import Settings` in the app, then check that the app
  shows the same public key.
* Repeater or room server firmware: send `get prv.key` on the USB serial console
  and keep the 128 characters of the answer (see the [FAQ](faq.md), 3.5). If there
  is no such answer, do not flash. The web client build is a companion and does not
  take `set prv.key`. You need it when you put repeater or room server firmware on
  a radio again: send `set prv.key <the 128 characters>` over USB serial and
  reboot. The reply shows the public key, so note the old one (`get public.key`)
  and compare.

Then:

1. Connect the radio over USB and open
   [flasher.meshcomod.com](https://flasher.meshcomod.com).
2. Choose **Custom firmware** and upload the `-merged.bin`. More about this:
   [flash a prebuilt](../README.md#easy--flash-a-prebuilt) and
   [black screen after flashing](../README.md#black-screen-after-flashing).
3. Continue with step 2 below.

This file is written from `0x0` and erases stored settings such as the Wi-Fi
network. Do not use it on a meshcomod radio whose settings you want to keep.

**A radio that already runs meshcomod, over Wi-Fi**

1. Send `ota start` in the Meshcomod chat. The radio answers with an address, a user name and a password, and
   opens the access point `MeshCore-OTA`, which has no password.
2. Connect to that access point, open the address and log in with that user name and password. Older firmware asks for none.
3. Upload the `.bin` **without** `-merged` in its name. The radio writes it next to
   the running firmware, restarts with it and keeps its settings.

Do not write that file over USB at a fixed address instead. After an earlier
update over Wi-Fi the radio may start from the other place, and then still runs the
old firmware.

**Later updates**

Once the web build is in a stable release, `ota check` and `ota update` on a web
build find it, see [companion manifest OTA](companion_manifest_ota.md). Before
that there is nothing for them to find. Pre-releases are never offered. A radio
with the plain `usb_tcp` build is only offered that build, and flashing it removes
the web client.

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

Try `http://meshcomod.local/`. It works on most computers and phones, on the same
network as the radio. If two radios have a web client, one of them becomes
`meshcomod-2.local`. Which one can change when a radio joins the network or
restarts, so with two radios the IP address is safer. `get web.status` shows the
name that a radio has.

The first time, the name can take about 3 seconds: the computer also asks for an
IPv6 address, which the radio does not have. If the name does not open, use the IP
address. The OLED home screen shows it. Over
USB, `get wifi.ip` or `get web.status` also show it. Guest networks and some routers
block the name, and some Android browsers do not know `.local` names.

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

Open `http://meshcomod.local/` or `http://<radio-ip>/` and enter the password. The
radio also accepts its Wi-Fi host name, but no other name. Always use the same
address: for the browser, the name and the IP address are two radios, each with its
own login and its own copy of your messages.

---

# What the page can do

* Chat: direct messages, channels and room servers. The newest message is on top.
  In a channel, "Reply" or `@` and a name tags someone, as in the MeshCore app. Tab
  takes the first name.
* Contacts: add by public key, find nodes nearby, favorites, permissions, paths,
  remove. Sorted by last heard, name or distance, favorites first. The time is the
  clock of the node, so one whose clock is ahead comes last.
* Map: your radio and the contacts that share a position, with distance and
  direction. It needs no internet. "Background from openstreetmap.org" adds
  streets and terrain, see [Safety](#safety). It is off until you turn it on. The
  link "OpenStreetMap" opens one position there, and that site then sees it.
* Channels: join by hashtag or shared key, share a key, remove, restore Public.
* Repeaters and rooms: log in, status, telemetry, neighbors, ACL, console.
* Settings: name and position, adverts, radio, tuning, contact settings,
  telemetry, flood scope, Bluetooth PIN, custom variables, statistics, sensors,
  clock, reboot, factory reset.
* A console for this radio, with the commands that work from a browser.

The contact "Meshcomod" is the radio itself. It is in the list under that name,
with "This radio" as its route. Use its chat for commands such as `status` or
`ota start`.

**The clock:** when the page connects and the radio's clock is behind, the page sets
it to the time of your computer. It never sets it back. If the clock of your
computer is ahead, the radio stays ahead too, for all your apps. So check the time
on your computer first.

**Changes in other apps:** a contact, or the name of the radio, that another app
changes shows in the page after a reconnect. Channels are read again when you open
Channels, before you send to a channel and before you change one. If another app
changed the channel, the page says so, sends nothing and keeps your text. A change
in the short moment between that check and the sending is not noticed.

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
| `get web.status` | On or off, address or why it is closed, the `.local` name, open browsers, free memory. | USB, Bluetooth, TCP, WebSocket, page | |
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
* **A name is no proof.** Any device on your network can say that it is
  `meshcomod.local` and show a login page. On a network with people you do not trust,
  do not use the page at all.
* **The password protects the page, not the radio.** Apps on TCP port 5000, and
  with `ws.auth open` (the default) on WebSocket port 8765, need no password.
  They can do everything such an app may do, including reading the Wi-Fi password
  and exporting or replacing the private key. With `ws.auth open` that also goes
  for any web page that a computer on your network has open.
* **`set ws.auth ticket`** closes the WebSocket for all of those. It also shuts
  out Home Assistant, the meshcomod web app and other WebSocket apps. It does not
  close TCP port 5000.
* **Passwords in a chat stay on the computer.** What you type in the Meshcomod
  chat, such as `wifi set pwd`, is kept in the browser's copy of your messages. Use
  the page's console for passwords. On a shared computer, use "Clear message history
  on this browser" in the settings when you are done.
* **Bluetooth PIN.** Apps on the network can read the PIN. So "only over USB or
  Bluetooth" does not stop someone who is on your network and also near the radio.
* **`ota start` opens an update page.** Its password is new after each restart, only the app that sent the command
  gets it, and that app may keep it in its messages. The login goes over plain HTTP. The page is on the radio's
  own open access point and on its Wi-Fi address, and it stays open until you
  restart the radio. Restart it when you are done.
* **The map background comes from the internet.** Your browser gets it, not the
  radio. The server of OpenStreetMap then sees your internet address, the address
  of the page, such as `http://meshcomod.local/`, and which area you look at. It does
  not get names, messages or the positions of your contacts. With the switch off,
  the page asks that server for nothing.
* Wrong passwords: after 5, there is a wait that doubles up to 5 minutes. Anyone
  on the network can cause that wait.

You can have 4 logins at once. A login ends after 24 hours without use, on logout
and when the radio restarts.

---

# Messages

* The radio keeps the last 128 messages in memory. They are gone after a restart
  of the radio.
* Each browser has its own place in that history, so reading in the page takes
  nothing away from your other apps. Only the unread count on the radio's own screen
  changes. A new browser first gets everything the radio still has.
* The browser stores its own copy. Logging out keeps it. A different address for
  the radio counts as a new browser, with an empty copy.
* The radio remembers a limited number of clients (16). If it no longer knows your
  browser, it sends its history again. A message that you cleared can then come
  back.
* If the radio received more than 128 messages while your browser was away, the
  oldest are not there any more.
* Messages that you send from another app do not show in the page.
* The radio stores only the number of a channel with a message. If another app
  changed the channel before the page got the message, it can show under the new
  channel.
* After a restart of the radio the page loads again and asks for the password. Text
  that you typed and did not send is lost.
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
| "Power off requested." | It can take 10 seconds to show. The radio is off. Turn it on again, wait until it is on your Wi-Fi, then press Reconnect. |
| "Reset requested." | It can take 10 seconds to show. The radio starts again without settings and without Wi-Fi. Set it up again over USB, see "First use". |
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
| an address | Open exactly that address, on the same network. Without `name=` the `.local` name does not work. |

If `ota start` answers "ERR: port 80 is busy, try again in a minute", do that.

---

# For developers

* Page source: `webui/companion/`. Radio side:
  `examples/companion_radio/CompanionWeb*`. Build flag: `WITH_COMPANION_WEB=1`.
* `scripts/generate_companion_web.py` packs the page into one gzipped header at
  build time. The header is not committed. `--check` checks it, `--emit <path>`
  writes the page for a look.
* The page must stay under 65,536 bytes gzipped (zopfli 0.4.3). The only
  thing from another host is the map background, as pictures and only when it is
  turned on, and text from the radio is never inserted as HTML.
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
