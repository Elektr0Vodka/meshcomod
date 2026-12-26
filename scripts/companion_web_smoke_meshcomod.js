// Ported from agessaman/MeshCore (https://github.com/agessaman/MeshCore), observer-firmware-dev 28a57bb2, MIT License.
"use strict";

// What the page does differently on meshcomod. Needs its own mock, so that it can run beside
// companion_web_smoke.js:
//   python scripts/companion_web_mock.py --port 8081 --ws-port 8766 --interval 1
// Every case starts from a fresh page. BROWSER_CHANNEL works as in companion_web_smoke.js.
// A second argument runs only the cases with that text in their name.
const assert = require("node:assert/strict");
const {chromium} = require("playwright-core");
const url = process.argv[2] || "http://127.0.0.1:8081";

const meshcomod = "4d455348434d" + "00".repeat(26);

// The commands MyMesh::handleCommand and the V4 board answer, without secret reads.
const suggested = [
  "ver", "board", "get freq", "get mac", "get wifi.status", "get wifi.ip", "set wifi.pwd ",
  "set wifi.clear", "wifi.apply", "set pin ", "get snmp.status", "set snmp.community ",
  "get web.status", "get web.enabled", "set web.enabled 0", "set web.enabled 1", "get ws.auth",
  "filter", "filter help", "filter on", "filter off", "filter reset", "filter stats",
  "filter stats malformed", "filter stats age", "filter stats path", "filter stats sender",
  "filter stats text", "filter malformed on", "filter malformed off", "filter age ",
  "filter path list", "filter path add ", "filter path remove ", "filter sender list",
  "filter sender add ", "filter sender remove ", "filter text list", "filter text add ",
  "filter text remove ", "reboot", "poweroff", "shutdown",
  "get name", "set name ", "get radio", "set radio ", "get tx", "set tx ", "get af", "set af ",
  "get dutycycle", "set dutycycle ", "get cad", "set cad on", "set cad off",
  "get radio.rxgain", "set radio.rxgain on", "set radio.rxgain off", "get rxdelay", "set rxdelay ",
  "get multi.acks", "set multi.acks ", "get path.hash.mode", "set path.hash.mode 0",
  "set path.hash.mode 1", "set path.hash.mode 2", "get wifi.ssid", "set wifi.ssid ",
  "get wifi.enabled", "set wifi.enabled 0", "set wifi.enabled 1", "get tz.offset", "set tz.offset ",
  "get snmp", "set snmp on", "set snmp off"
];
const frontEnd = ["get radio.fem.rxgain", "set radio.fem.rxgain on", "set radio.fem.rxgain off"];

// Record the frames, and let a case change what the radio sends before the page sees it.
function tap() {
  window.sent = [];
  window.got = [];
  window.unsolicited = [];
  let asked = false;
  window.WebSocket = class extends WebSocket {
    constructor(...args) {
      super(...args);
      this.addEventListener("message", event => {
        if (event.rewritten) return;
        const data = new Uint8Array(event.data);
        if ([7, 8, 16, 17].includes(data[0]) && !asked) window.unsolicited.push(data[0]);
        if (data[0] < 128) asked = false;
        window.got.push(data[0]);
        const next = window.rewrite?.(data);
        if (next === undefined) return;
        event.stopImmediatePropagation();
        // false drops the frame.
        if (next === false) return;
        const copy = new MessageEvent("message", {data:next.buffer});
        copy.rewritten = true;
        this.dispatchEvent(copy);
      });
    }
    send(data) {
      asked = data[0] === 10;
      window.sent.push([...data]);
      super.send(data);
    }
  };
}

const connected = page => page.getByText("Connected", {exact:true}).waitFor();
async function login(page) {
  await page.addInitScript(tap);
  await page.goto(url);
  await page.fill("#password", "meshcore");
  await page.press("#password", "Enter");
  await connected(page);
}
const localLines = page => page.evaluate(() => window.sent.filter(data => data[0] === 66)
  .map(data => new TextDecoder().decode(Uint8Array.from(data.slice(1)))));
async function run(page, line) {
  await page.fill("#localCommand", line);
  await page.press("#localCommand", "Enter");
}
// What happens outside the page, see Mock.control. Resolves with the connected client ids.
async function radio(order = {}) {
  const response = await fetch(url + "/mock", {method:"POST", body:JSON.stringify(order)});
  return (await response.json()).clients;
}
const until = async (check, what) => {
  for (const end = Date.now() + 8000; !await check();) {
    if (Date.now() > end) throw Error("Timed out: " + what);
    await new Promise(resolve => setTimeout(resolve, 50));
  }
};
const status = (page, text) => page.locator("#status").filter({hasText:text}).waitFor();
const chat = (page, name) => page.click("#threads strong:text-is('" + name + "')");
const bubble = (page, text) => page.locator("#log .message").filter({hasText:text});
const elsewhere = page => page.locator("#elsewhere").getByText("Open in another tab", {exact:true}).waitFor();
// Make one long timer of the page short, so that a case does not have to wait for it.
const shorten = (page, from, to) => page.addInitScript(([from, to]) => {
  const timer = window.setTimeout;
  window.setTimeout = (fn, ms, ...args) => timer(fn, ms === from ? to : ms, ...args);
}, [from, to]);
const blockStorage = page => page.addInitScript(() => {
  for (const name of ["localStorage", "indexedDB"]) Object.defineProperty(window, name, {
    get() { throw new DOMException("Blocked", "SecurityError"); }
  });
});

// Raw frames to the mock, without the page's link. Takes a browser place while it runs.
// Returns the reply frames of each request.
async function ask(page, frames) {
  await page.goto(url);
  return page.evaluate(async frames => {
    await fetch("/api/login", {method:"POST", body:new URLSearchParams({password:"meshcore"})});
    const session = await (await fetch("/api/session")).json();
    const {ticket} = await (await fetch("/api/ws-ticket", {method:"POST"})).json();
    const socket = new WebSocket("ws://" + location.hostname + ":" + session.ws_port + session.ws_path +
      "?t=" + ticket, "meshcore-companion-v1");
    socket.binaryType = "arraybuffer";
    const queue = [];
    let wake;
    socket.onmessage = event => {
      const data = new Uint8Array(event.data);
      if (data[0] >= 128) return;
      queue.push([...data]);
      wake?.();
    };
    await new Promise(resolve => socket.onopen = resolve);
    const read = async () => {
      while (!queue.length) await new Promise(resolve => wake = resolve);
      return queue.shift();
    };
    const replies = [];
    for (const data of frames) {
      socket.send(Uint8Array.from(data));
      // A factory reset has no reply.
      if (data[0] === 51) continue;
      const rows = [await read()];
      // Contacts come one frame each, up to the end frame.
      if (data[0] === 4) while (rows.at(-1)[0] !== 4) rows.push(await read());
      replies.push(rows);
    }
    socket.close();
    await fetch("/api/logout", {method:"POST"});
    return replies;
  }, frames);
}
const text = value => [...Buffer.from(value)];
const cli = line => [66, ...text(line)];
const answerOf = rows => Buffer.from(rows[0].slice(1)).toString();
// The radio as it starts, with its queued messages.
const freshRadio = page => ask(page, [[51, ...text("reset")]]);
const table = page => page.evaluate(() => localCommands(window.fem).map(row => row[0]));
const answer = (page, text) => page.locator("#localTranscript").getByText(text, {exact:true}).waitFor();

const cases = {
  async "observer is gone"(page) {
    await login(page);
    await page.click("[data-view=device]");
    assert.equal(await page.locator("#observer, #observerEditor").count(), 0);
    assert.doesNotMatch(await page.textContent("#sections"), /Observer/);
    assert.doesNotMatch(await page.textContent("#localQuick"), /Broker|Network status/);
    await page.fill("#localCommand", "get mqtt");
    assert(await page.isHidden("#localSuggestions"));
    assert(!(await localLines(page)).some(line => /mqtt|link\./.test(line)));
  },

  async "console suggests what the radio answers"(page) {
    await login(page);
    await page.click("[data-view=device]");
    assert.deepEqual(await localLines(page), ["get radio.fem.rxgain"]);
    await page.evaluate(() => window.fem = true);
    assert.deepEqual((await table(page)).sort(), [...suggested, ...frontEnd].sort());
    await page.fill("#localCommand", "get radio.fem");
    await page.locator("#localSuggestions").getByText("get radio.fem.rxgain", {exact:true}).waitFor();
    for (const gone of ["memory", "gps", "fan", "stats-radio", "web.password", "set ui.", "set txd",
        "set buzzer", "set adc", "set ble.name", "set int.", "set agc", "set direct"]) {
      await page.fill("#localCommand", gone);
      assert(await page.isHidden("#localSuggestions"), gone);
    }
    assert.doesNotMatch(await page.textContent("#localQuick"), /password/i);
    await run(page, "memory");
    await page.locator("#localTranscript .error").filter({hasText:"Unknown command"}).waitFor();
    await run(page, "get web.enabled");
    await answer(page, "1");
    await run(page, "filter");
    await page.locator("#localTranscript").getByText(/Filter off: Hidden/).waitFor();
    await run(page, "set web.enabled 0");
    await page.locator("#question").getByText("Turn off the web page? This page stops working. " +
      "Turn it on again from another app, or over USB or Bluetooth.", {exact:true}).waitFor();
    await page.keyboard.press("Escape");
    await run(page, "wifi.apply");
    await page.locator("#question").filter({hasText:"wifi.apply"}).waitFor();
    await page.keyboard.press("Escape");
    await page.fill("#localCommand", "set wifi.c");
    await page.press("#localCommand", "Tab");
    assert.equal(await page.inputValue("#localCommand"), "set wifi.clear");
    await page.press("#localCommand", "Enter");
    await page.locator("#question").filter({hasText:"set wifi.clear"}).waitFor();
    await page.keyboard.press("Escape");
    await run(page, "é|shutdown");
    await page.locator("#question").filter({hasText:"Power off"}).waitFor();
    await page.keyboard.press("Escape");
  },

  async "no front end gain on a board without it"(page) {
    await page.addInitScript(() => window.rewrite = data => {
      const probe = window.sent.at(-1);
      if (data[0] === 29 && new TextDecoder().decode(Uint8Array.from(probe.slice(1))) === "get radio.fem.rxgain") {
        return Uint8Array.of(29, ...new TextEncoder().encode("Unknown command"));
      }
    });
    await login(page);
    await page.click("[data-view=device]");
    await page.evaluate(() => window.fem = false);
    await page.fill("#localCommand", "get radio.fem");
    assert(await page.isHidden("#localSuggestions"));
    assert.deepEqual((await table(page)).sort(), [...suggested].sort());
  },

  async "repeater console keeps its own list"(page) {
    await login(page);
    await page.click("#threads strong:text-is('Summit')");
    await page.fill("#remotePassword", "admin");
    await page.press("#remotePassword", "Enter");
    await page.click("[data-panel=cli]");
    for (const line of ["memory", "get adc.multiplier", "set txdelay ", "set direct.txdelay ",
        "set int.thresh ", "set agc.reset.interval ", "gps sync"]) {
      await page.fill("#command", line.slice(0, -1));
      await page.locator("#suggestions b").getByText(line, {exact:true}).waitFor();
    }
    await page.selectOption("#quick", {label:"Change radio"});
    await page.fill("#command", "169.5,62.5,8,5");
    await page.click("#cliRun");
    await page.locator("#question").filter({hasText:"set radio 169.5"}).waitFor();
  },

  async "local radio starts at 300 MHz"(page) {
    await login(page);
    await page.click("[data-view=device]");
    const valid = value => page.locator("#freq").evaluate((input, value) => {
      input.value = value;
      return input.checkValidity();
    }, value);
    assert.equal(await valid("299.999"), false);
    assert.equal(await valid("300"), true);
    // Refused at once, from the quick action and typed, with or without a reply tag.
    const refused = async count => {
      await page.locator("#localTranscript .error").filter({hasText:"Check frequency"}).nth(count - 1).waitFor();
      assert.equal(await page.locator("dialog[open]").count(), 0);
    };
    await page.selectOption("#localQuick", {label:"Change radio"});
    await page.fill("#localCommand", "169.5,62.5,8,5");
    await page.click("#localCliRun");
    await refused(1);
    await page.selectOption("#localQuick", "0");
    await run(page, "set radio 169.5,62.5,8,5");
    await refused(2);
    await run(page, "xx|set radio 299.999,62.5,8,5");
    await refused(3);
    assert(!(await localLines(page)).some(line => line.includes("set radio")));
    await run(page, "set radio 300,62.5,8,5");
    await page.locator("#question").filter({hasText:"set radio 300"}).waitFor();
    await page.keyboard.press("Escape");
  },

  async "Meshcomod is a chat only"(page) {
    await login(page);
    await page.click("[data-view=contacts]");
    await page.locator("#resultCount").getByText("4 saved contacts").waitFor();
    const row = page.locator("#contact-" + meshcomod);
    assert.equal(await row.locator(".favorite").count(), 0);
    await row.locator(".summary").click();
    await page.locator("#contactsTitle").getByText("Meshcomod").waitFor();
    for (const id of ["editContact", "removeContact", "clearPath", "advertPath", "broadcastContact",
        "permit-0", "savePermissions", "telemetrySettings", "record-star-" + meshcomod]) {
      assert.equal(await page.locator("#" + id).count(), 0, id);
    }
    assert.doesNotMatch(await page.textContent("#contactInfo"), /Routing|Telemetry|Last advert/);
    await page.click("#contactChat");
    assert.equal(await page.locator("#chatActions .favorite").count(), 0);
    await page.fill("#body", "help");
    await page.press("#body", "Enter");
    await page.locator("#log .mine").getByText(/Confirmed/).waitFor();
    await page.locator("#log .message:not(.mine)").filter({hasText:"wifi scan"}).first().waitFor();
    // A second round of pushes, for the live message check below.
    await page.waitForTimeout(1500);
    assert.doesNotMatch(await page.textContent("#log"), /repeat|SNR|Direct|path/i);
    assert.equal(await page.locator("#log .path, #log .resend").count(), 0);
    assert.deepEqual(await page.evaluate(() => window.unsolicited), []);
  },

  async "Meshcomod alone is no saved contact"(page) {
    await page.addInitScript(() => window.rewrite = data => {
      // No stored contact and no advert, only the chat of the radio itself.
      if (data[0] === 3 && data[1] !== 0x4d || data[0] === 0x80 || data[0] === 0x8a) return false;
    });
    await login(page);
    await page.click("[data-view=contacts]");
    await page.locator("#noContacts").getByText("No contacts yet").waitFor();
    assert.equal(await page.textContent("#resultCount"), "0 saved contacts");
    // A query finds it, so the empty text goes. A query without a match brings its own.
    await page.fill("#contactSearch", "mesh");
    assert(await page.isHidden("#noContacts"));
    await page.fill("#contactSearch", "zzz");
    await page.locator("#noContacts").getByText("No matches").waitFor();
    await page.fill("#contactSearch", "");
    await page.click("#contact-" + meshcomod + "-chat");
    await page.locator("#title").getByText("Meshcomod").waitFor();
    assert(await page.isVisible("#compose"));
  },

  async "Meshcomod names no hop"(page) {
    await page.addInitScript(() => window.rewrite = data => {
      // River's first hop gets the first byte of the Meshcomod key.
      if (data[0] === 3 && data[1] === 1) data[36] = 0x4d;
    });
    await login(page);
    await page.click("[data-view=contacts]");
    await page.locator("#contact-" + "01".repeat(32) + " .summary").click();
    await page.locator("#contactInfo").getByText("Outbound path · Unknown · 4d → Unknown · 34").waitFor();
  },

  async "session scope covers every app"(page) {
    await login(page);
    await page.click("[data-view=device]");
    assert.match(await page.textContent("#override small"), /Applies to every app connected to this radio\./);
  },

  async "help and credit texts"(page) {
    await page.goto(url);
    assert.match((await page.textContent("#login p")).replace(/\s+/g, " "),
      /Run get web\.password over USB or Bluetooth to see it\./);
    await login(page);
    await page.click("[data-view=device]");
    const about = await page.textContent("#browser");
    assert.match(about, /Page based on the companion web client by agessaman \(MIT\)\./);
    assert.match(about, /agessaman\/MeshCore/);
    assert.equal(await page.locator("#browser a").count(), 0);
  },

  async "0 mV is no battery"(page) {
    await page.addInitScript(() => window.rewrite = data => {
      if (data[0] === 12) data.fill(0, 1, 3);
      if (data[0] === 24 && data[1] === 0) data.fill(0, 2, 4);
      if (data[0] === 0x87) data.fill(0, 8, 10);
    });
    await login(page);
    assert(await page.isHidden("#voltage"));
    await page.click("[data-view=device]");
    await page.locator("#stats dt").getByText("Uptime", {exact:true}).waitFor();
    assert.doesNotMatch(await page.textContent("#details"), /Battery/);
    assert.doesNotMatch(await page.textContent("#stats"), /Battery|Unavailable|0 V/);
    await page.click("[data-view=chats]");
    await page.click("#threads strong:text-is('Summit')");
    await page.fill("#remotePassword", "admin");
    await page.press("#remotePassword", "Enter");
    await page.click("#refreshRemote");
    await page.locator("#reportRows").getByText("Noise floor").waitFor();
    assert.doesNotMatch(await page.textContent("#reportRows"), /Battery|0\.000 V/);
  },

  async "mock answers like the firmware"(page) {
    const bytes = meshcomod.match(/../g).map(pair => parseInt(pair, 16));
    const lines = ["memory", "gps", "set txdelay 1", "get web.password", "set ws.auth ticket", "xx|get tx"];
    const [[info], [unknown], [lookup], [low], rows, ...replies] = await ask(page, [[22, 3], [200], [30, ...bytes],
      // 200 MHz, 62.5 kHz, SF8, CR5
      [11, 0x40, 0x0d, 0x03, 0, 0x24, 0xf4, 0, 0, 8, 5], [4], ...lines.map(cli)]);
    assert.equal(info[1], 27);
    assert.deepEqual(unknown, [1, 1]);
    assert.deepEqual(lookup, [1, 2]);
    assert.deepEqual(low, [1, 6]);
    const contacts = rows.filter(row => row[0] === 3).map(row => Buffer.from(row.slice(1, 33)).toString("hex"));
    assert.equal(contacts.length, rows[0][1] + 1);
    assert.equal(contacts.at(-1), meshcomod);
    assert.deepEqual(replies.map(([row]) => row[0]), lines.map(() => 29));
    assert.deepEqual(replies.map(answerOf), ["Unknown command", "Unknown command", "Error: unsupported",
      "ERR: only over USB or Bluetooth", "ERR: only over USB or Bluetooth", "xx|> 17"]);
  },

  async "the mock answers every suggested command"(page) {
    await freshRadio(page);
    const table = await page.evaluate(() => localCommands(true).map(row => row[0]));
    // A value for each suggestion that ends where one is typed. A new one without a value fails here.
    const values = {"set name ":"Trail Radio", "set radio ":"915.125,62.5,8,5", "set tx ":"20", "set af ":"1",
      "set dutycycle ":"50", "set rxdelay ":"0", "set multi.acks ":"1", "set wifi.ssid ":"Trail",
      "set wifi.pwd ":"secret-pass", "set pin ":"123456", "set tz.offset ":"1", "set snmp.community ":"public",
      "filter age ":"60", "filter path add ":"a1", "filter path remove ":"a1", "filter sender add ":"Bob",
      "filter sender remove ":"Bob", "filter text add ":"spam", "filter text remove ":"spam"};
    const lines = table.filter(line => !["reboot", "poweroff", "shutdown"].includes(line)).map(line => {
      if (!line.endsWith(" ")) return line;
      assert(line in values, "No test value for " + line);
      return line + values[line];
    });
    const replies = (await ask(page, lines.map(cli))).map(answerOf);
    assert.equal(replies[lines.indexOf("filter path add a1")], "> Filter: path A1 added");
    assert.deepEqual(lines.map((line, i) => line + " => " + replies[i])
      .filter(row => /=> (> )?(unknown|err|failed|filter: (command |syntax )?error)/i.test(row)), []);
    await freshRadio(page);
  },

  async "no path count without receptions"(page) {
    await freshRadio(page);
    await login(page);
    await page.click("#threads button:has-text('Public')");
    // Queued before this browser connected, so no radio log came with it.
    const queued = page.locator("#log .message").filter({hasText:"Radio check"});
    await queued.locator(".path").waitFor();
    assert.equal(await queued.locator(".path").textContent(), "2 hops");
  },

  async "no view says undefined, NaN or null"(page) {
    await freshRadio(page);
    await login(page);
    const clean = async where => assert.equal(await page.evaluate(() => {
      const texts = [document.body.innerText];
      for (const element of document.querySelectorAll("[title], [aria-label], [placeholder], input, textarea")) {
        texts.push(element.title, element.getAttribute("aria-label"), element.getAttribute("placeholder"),
          element.value);
      }
      return texts.join("\n").match(/.{0,40}\b(undefined|NaN|null)\b.{0,40}/g);
    }), null, where);
    const close = () => page.evaluate(() => {
      for (const dialog of document.querySelectorAll("dialog[open]")) dialog.close();
    });
    const dialog = async (opener, where) => {
      await opener.click();
      await page.locator("dialog[open]").waitFor();
      await clean(where);
      await close();
    };

    await page.click("#threads button:has-text('Public')");
    await page.fill("#body", "Walking through");
    await page.press("#body", "Enter");
    await page.locator("#log .mine").getByRole("button", {name:/^heard \d/}).waitFor();
    for (const name of await page.locator("#threads strong").allTextContents()) {
      await page.click("#threads strong:text-is('" + name + "')");
      await clean("chat " + name);
      const paths = page.locator("#log button.path");
      for (let i = 0; i < await paths.count(); i++) await dialog(paths.nth(i), "path in " + name);
      if (await page.isVisible("#chatInfo")) {
        await page.click("#chatInfo");
        await clean("info of " + name);
        await page.click("[data-view=chats]");
      }
    }

    await page.click("#threads strong:text-is('Summit')");
    await page.fill("#remotePassword", "admin");
    await page.press("#remotePassword", "Enter");
    await page.locator("#remoteTools").waitFor();
    for (const panel of await page.locator("#remotePanels button:visible").evaluateAll(
        buttons => buttons.map(button => button.dataset.panel))) {
      await page.click("[data-panel=" + panel + "]");
      await clean("repeater " + panel);
      if (panel === "cli") continue;
      await page.click("#refreshRemote");
      await page.locator("#reportTime").filter({hasText:"Updated"}).waitFor();
      await clean("repeater " + panel + " report");
    }

    // A contact row shows its record. A channel row opens the chat, its Details button the record.
    for (const [view, open] of [["contacts", "#people .summary, #heard .summary"], ["channels", "#groups button.link"]]) {
      await page.click("[data-view=" + view + "]");
      const rows = page.locator(open);
      assert(await rows.count() > 1, view);
      for (let i = 0; i < await rows.count(); i++) {
        await rows.nth(i).click();
        await clean(view + " row " + i);
      }
    }
    await page.click("[data-view=contacts]");
    await dialog(page.locator("#newContact"), "new contact");
    await page.click("[data-view=channels]");
    await dialog(page.locator("#newChannel"), "new channel");
    await page.click("[data-view=device]");
    await page.locator("#stats dt").first().waitFor();
    await clean("settings");
  },

  async "the browser has an id of its own"(page) {
    await login(page);
    const started = () => page.evaluate(() => window.sent.find(data => data[0] === 1));
    const id = await page.evaluate(() => localStorage.clientId);
    assert.match(id, /^web-[0-9a-f]{16}$/);
    assert.deepEqual(await started(), [1, 20, ...text(id + "MeshCore Web")]);
    assert.deepEqual(await radio(), [id]);
    await page.reload();
    await connected(page);
    assert.deepEqual(await radio(), [id]);
    await page.evaluate(() => localStorage.clientId = "web-<b>");
    await page.reload();
    await connected(page);
    const next = await page.evaluate(() => localStorage.clientId);
    assert.match(next, /^web-[0-9a-f]{16}$/);
    assert.notEqual(next, id);
    assert.deepEqual(await radio(), [next]);
  },

  async "storage switched off"(page) {
    await freshRadio(page);
    await blockStorage(page);
    await login(page);
    await page.locator("#volatile").waitFor();
    const [id] = await radio();
    assert.match(id, /^web-[0-9a-f]{16}$/);
    await chat(page, "River");
    await bubble(page, "Are you at the trailhead?").waitFor();
    await page.fill("#body", "Without storage");
    await page.press("#body", "Enter");
    await bubble(page, "Without storage").getByText(/Confirmed/).waitFor();
    await radio({rewind:9, close:1013});
    await status(page, "Disconnected");
    await connected(page);
    assert.deepEqual(await radio(), [id]);
    await page.waitForFunction(() => window.got.filter(code => code === 7).length === 2);
    await chat(page, "River");
    assert.equal(await bubble(page, "Are you at the trailhead?").count(), 1);
    assert.equal(await bubble(page, "Without storage").count(), 1);
  },

  async "two browsers have their own history"(page, open) {
    await freshRadio(page);
    const other = await open();
    await login(page);
    await chat(page, "River");
    await bubble(page, "Are you at the trailhead?").waitFor();
    // The first browser has read everything. The second one still gets it all.
    await login(other);
    await chat(other, "River");
    await bubble(other, "Are you at the trailhead?").waitFor();
    const ids = await Promise.all([page, other].map(page => page.evaluate(() => localStorage.clientId)));
    assert.notEqual(ids[0], ids[1]);
    assert.deepEqual(await radio(), ids.sort());
    await radio({messages:[{from:"01".repeat(6), text:"For both", time:1800000000}]});
    for (const each of [page, other]) {
      await bubble(each, "For both").waitFor();
      assert.equal(await bubble(each, "For both").count(), 1);
    }
  },

  async "a third browser waits for a place"(page, open) {
    const others = [await open(), await open()];
    await Promise.all(others.map(login));
    await shorten(page, 15000, 400);
    await page.addInitScript(tap);
    await page.goto(url);
    await page.fill("#password", "meshcore");
    await page.press("#password", "Enter");
    await page.getByText("All browser places on this radio are in use. Trying again every 15 s.", {exact:true}).waitFor();
    assert.equal((await radio()).length, 2);
    assert.equal(await others[0].textContent("#status"), "Connected");
    await others[0].click("#logout");
    await connected(page);
    assert.equal(await others[1].textContent("#status"), "Connected");
  },

  async "a slow browser reconnects, an ended session logs in"(page) {
    await login(page);
    await radio({close:1013});
    await status(page, "Disconnected. Retrying in 1 s");
    await connected(page);
    await radio({close:1008});
    await page.locator("#login").waitFor();
    await page.locator("#loginError").getByText("Your session ended. Log in again.", {exact:true}).waitFor();
    assert(await page.isHidden("main"));
    await page.fill("#password", "meshcore");
    await page.press("#password", "Enter");
    await connected(page);
    assert(await page.isHidden("#login"));
  },

  async "one active tab"(page) {
    await login(page);
    const [id] = await radio();
    const second = await page.context().newPage();
    await second.addInitScript(tap);
    await second.goto(url);
    await elsewhere(second);
    assert(await second.isHidden("#login"));
    assert(await second.isHidden("main"));
    assert.equal(await page.textContent("#status"), "Connected");

    // Messages keep coming while the tabs change places. Each one is stored once.
    const send = n => radio({messages:[{from:"01".repeat(6), text:"Switch " + n, time:1800000100 + n}]});
    let n = 0;
    for (const [to, from] of [[second, page], [page, second], [second, page]]) {
      await send(n++);
      await to.click("#elsewhere button");
      await send(n++);
      await elsewhere(from);
      await connected(to);
      assert(await from.isHidden("main"));
      assert.deepEqual(await radio(), [id]);
    }
    await chat(second, "River");
    await bubble(second, "Switch " + (n - 1)).waitFor();
    for (let i = 0; i < n; i++) assert.equal(await bubble(second, "Switch " + i).count(), 1, "Switch " + i);
    const rows = await second.evaluate(async () => {
      const [{name}] = await indexedDB.databases();
      const db = await new Promise(done => indexedDB.open(name).onsuccess = event => done(event.target.result));
      const all = await new Promise(done => db.transaction("messages").objectStore("messages").getAll()
        .onsuccess = event => done(event.target.result));
      db.close();
      return all.filter(row => row.body.startsWith("Switch ")).map(row => row.body);
    });
    assert.deepEqual(rows.sort(), Array.from({length:n}, (_, i) => "Switch " + i));
    // Reloading the active tab keeps it active.
    await second.reload();
    await connected(second);
    await elsewhere(page);
  },

  async "two tabs opened at the same moment"(page) {
    const second = await page.context().newPage();
    await Promise.all([page.goto(url), second.goto(url)]);
    const waiting = tab => tab.isVisible("#elsewhere");
    await until(async () => await waiting(page) || await waiting(second), "one tab gives way");
    assert.notEqual(await waiting(page), await waiting(second));
    const [winner, loser] = await waiting(page) ? [second, page] : [page, second];
    await login(winner);
    // A reload of the waiting tab does not change that.
    await loser.reload();
    await elsewhere(loser);
    assert.equal(await winner.textContent("#status"), "Connected");
  },

  async "without BroadcastChannel"(page) {
    await page.addInitScript(() => delete window.BroadcastChannel);
    await login(page);
    await page.reload();
    await connected(page);
  },

  async "settings of another client stay"(page, open) {
    await freshRadio(page);
    const phone = await open();
    const start = [1, ...Array(7).fill(0), ...text("Phone")];
    const other = async (...values) => (await ask(phone, [[38, ...values], start]))[1][0].slice(44, 48);
    const now = async () => (await ask(phone, [start]))[0][0].slice(44, 48);
    await login(page);
    await page.click("[data-view=device]");
    // The order is multi, policy, telemetry, manual. The radio starts with 0, 0, 1, 1.
    assert.deepEqual(await now(), [0, 0, 1, 1]);
    // An edit that is not saved yet, in another panel.
    await page.check("#multi");
    // The phone allows location and adds contacts by itself. The page then changes the policy.
    assert.deepEqual(await other(0, 0b1001), [0, 0, 0b1001, 0]);
    await page.check("#policy");
    await page.click("#identity button");
    await page.getByText("Public info saved.").waitFor();
    assert.deepEqual(await now(), [0, 1, 0b1001, 0]);
    // The page shows what the phone did, and keeps the open edit.
    assert.equal(await page.inputValue("#location"), "2");
    assert.equal(await page.isChecked("#manual"), false);
    assert(await page.isVisible("#exceptions") === false);
    assert(await page.isChecked("#multi"));
    // Both change the same field, and the phone changes one more in the same byte. The user wins.
    assert.deepEqual(await other(0, 0b101010), [0, 1, 0b101010, 0]);
    await page.selectOption("#base", "0");
    await page.click("#other button");
    await page.getByText("Preferences saved.").waitFor();
    assert.deepEqual(await now(), [1, 1, 0b101000, 0]);
    assert.equal(await page.inputValue("#environment"), "2");
    // Nothing edited, nothing written.
    const writes = () => page.evaluate(() => window.sent.filter(data => data[0] === 38).length);
    const before = await writes();
    await page.click("#adding button");
    await page.getByText("Contact settings saved.").waitFor();
    assert.equal(await writes(), before);
  },

  async "an update that fails"(page) {
    await shorten(page, 10000, 600);
    await login(page);
    await page.click("[data-view=device]");
    await radio({update:["OTA: connecting", "OTA: downloading 10%"]});
    await page.locator("#update").getByText("Updating the radio").waitFor();
    await page.locator("#update").getByText("OTA: downloading 10%", {exact:true}).waitFor();
    // One request before the next line, longer than the request timeout.
    await page.click("#refresh");
    await page.waitForTimeout(400);
    await radio({update:["OTA: downloading 60%"]});
    await page.waitForTimeout(800);
    await page.locator("#update").getByText("OTA: downloading 60%", {exact:true}).waitFor();
    assert.equal(await page.textContent("#status"), "Connected");
    await radio({resume:true});
    await page.getByText("Stats updated.").waitFor();
    assert(await page.isHidden("#update"));
    // The timeout works again.
    await page.evaluate(() => window.rewrite = data => data[0] === 12 ? false : undefined);
    await page.click("#refresh");
    await status(page, "Disconnected");
  },

  async "an update during a request"(page) {
    await shorten(page, 10000, 600);
    await login(page);
    await page.click("[data-view=device]");
    await page.evaluate(() => window.rewrite = data => data[0] === 12 ? false : undefined);
    await page.click("#refresh");
    await radio({update:["OTA: connecting"]});
    await page.waitForTimeout(900);
    assert.equal(await page.textContent("#status"), "Connected");
    // The answer is lost for good, so the timeout runs after the update.
    await radio({resume:true, messages:[{from:0, text:"River: back", time:1800000200}]});
    await status(page, "Disconnected");
  },

  async "an update that restarts the radio"(page) {
    await login(page);
    await radio({update:["OTA: verifying"]});
    await page.locator("#update").getByText("Updating the radio").waitFor();
    await radio({restart:1.5});
    await page.locator("#status").getByText("The radio is restarting", {exact:true}).waitFor();
    assert(await page.isHidden("#update"));
    // It stays that way while the radio does not answer. Its sessions are gone, so the login comes back.
    await page.waitForTimeout(500);
    assert.equal(await page.textContent("#status"), "The radio is restarting");
    await page.locator("#login").waitFor();
    await page.fill("#password", "meshcore");
    await page.press("#password", "Enter");
    await connected(page);
  },

  async "a restart without a close"(page) {
    await shorten(page, 10000, 600);
    await login(page);
    // esp_restart() ends the connection without a word, right after a last push.
    await radio({update:["OTA: rebooting"]});
    await page.locator("#status").getByText("The radio is restarting", {exact:true}).waitFor();
  },

  async "a message that comes again shows once"(page) {
    await freshRadio(page);
    await login(page);
    const time = Math.floor(Date.now() / 1000);
    // The same text and time from two people, in their own chats and in one channel.
    await radio({messages:[
      {from:"01".repeat(6), text:"Same words", time}, {from:"03".repeat(6), text:"Same words", time},
      {from:0, text:"River: Same words", time}, {from:0, text:"Camp: Same words", time}]});
    const counts = async () => {
      const found = {};
      for (const name of ["River", "Camp", "Public"]) {
        await chat(page, name);
        await bubble(page, "Same words").first().waitFor();
        found[name] = await bubble(page, "Same words").count();
      }
      return found;
    };
    const once = {River:1, Camp:1, Public:2};
    assert.deepEqual(await counts(), once);
    await page.evaluate(() => window.got = []);
    // The radio lost track of what this browser has, and starts at its oldest message.
    await radio({rewind:128, close:1013});
    await status(page, "Disconnected");
    await connected(page);
    await page.waitForFunction(() => window.got.includes(10));
    const again = await page.evaluate(() => window.got.filter(code => [7, 8, 16, 17].includes(code)).length);
    assert(again >= 8, again + " messages came again");
    assert.deepEqual(await counts(), once);
    // The same after a reload, from the stored history.
    await radio({rewind:128});
    await page.reload();
    await connected(page);
    await page.waitForFunction(() => window.got.includes(10));
    assert.deepEqual(await counts(), once);
  },

  // Keep this one last: it renames the node and adds a contact and a channel.
  async "names with markup stay text"(page) {
    const bad = "<img src=x onerror=self.p=1>";
    await page.addInitScript(bad => window.rewrite = data => {
      // Replace the text of every incoming message.
      const head = data[0] === 17 ? 11 : data[0] === 16 ? 16 : 0;
      if (!head) return;
      const text = new TextEncoder().encode(data[0] === 17 ? bad + ": hi @[" + bad + "]" : bad);
      return Uint8Array.of(...data.slice(0, head), ...text);
    }, bad);
    const clean = async () => {
      assert.equal(await page.locator("img").count(), 0);
      assert.equal(await page.evaluate(() => window.p), undefined);
    };
    const shows = selector => page.locator(selector).filter({hasText:bad}).first().waitFor();
    await login(page);
    await page.click("[data-view=device]");
    await page.fill("#name", bad);
    await page.click("#identity button");
    await shows("#node");
    await run(page, "get name");
    await answer(page, bad);
    await clean();
    await page.click("[data-view=contacts]");
    await page.click("#newContact");
    await page.fill("#contactKey", "ee".repeat(32));
    await page.fill("#contactName", bad);
    await page.click("#saveContact");
    await shows("#contactsTitle");
    await page.click("[data-view=channels]");
    await page.click("#newChannel");
    await page.click("#byKey");
    await page.fill("#channelName", bad);
    await page.fill("#secret", "cd".repeat(16));
    await page.click("#saveChannel");
    await shows("#channelsTitle");
    await page.click("#channelChat");
    await page.fill("#body", bad);
    await page.press("#body", "Enter");
    await shows("#log .mine");
    await clean();
    // Everything now comes back from the radio.
    await page.reload();
    await connected(page);
    await shows("#node");
    await shows("#threads strong");
    await page.click("#threads strong:text-is('Public')");
    await shows("#log .message:not(.mine) .sender");
    await shows("#log .message:not(.mine) .mention");
    await clean();
    for (const view of ["contacts", "channels", "device"]) {
      await page.click("[data-view=" + view + "]");
      await shows("#" + view);
      await clean();
    }
  }
};

(async () => {
  const browser = await chromium.launch({channel:process.env.BROWSER_CHANNEL || "chrome"});
  let failed = 0;
  const only = process.argv[3];
  const chosen = Object.entries(cases).filter(([name]) => !only || name.includes(only));
  for (const [name, body] of chosen) {
    const errors = [], contexts = [];
    const watch = page => {
      page.on("pageerror", error => errors.push(error.message));
      page.setDefaultTimeout(8000);
    };
    // Each context is a browser of its own.
    const open = async () => {
      const context = await browser.newContext({viewport:{width:1280, height:800}});
      context.on("page", watch);
      contexts.push(context);
      return context.newPage();
    };
    const page = await open();
    const start = Date.now();
    try {
      await body(page, open);
      assert.deepEqual(errors, []);
      console.log("ok   " + name + " (" + ((Date.now() - start) / 1000).toFixed(1) + " s)");
    } catch (error) {
      failed++;
      console.log("FAIL " + name);
      console.log(error.stack);
      if (errors.length) console.log(errors);
    } finally {
      // Free the radio for the next case, also when this one left a dialog open or an update running.
      await radio({resume:true});
      for (const context of contexts) {
        await context.request.post(url + "/api/logout", {headers:{origin:url}}).catch(() => {});
        await context.close();
      }
    }
  }
  await browser.close();
  if (failed) {
    console.log(failed + " of " + chosen.length + " cases failed");
    process.exitCode = 1;
  } else console.log("All " + chosen.length + " cases passed.");
})();
