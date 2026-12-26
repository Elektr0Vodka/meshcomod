// Ported from agessaman/MeshCore (https://github.com/agessaman/MeshCore), observer-firmware-dev 28a57bb2, MIT License.
"use strict";

// What the page does differently on meshcomod. Needs its own mock, so that it can run beside
// the other browser tests:
//   python scripts/companion_web_mock.py --port 8081 --ws-port 8766 --interval 1
process.env.MOCK_URL ??= "http://127.0.0.1:8081";
const {
  assert, url, connected, login, localLines, run, ask, text, cli, answerOf, freshRadio, answer,
  runCases
} = require("./companion_web_smoke_common.js");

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

const table = page => page.evaluate(() => localCommands(window.fem).map(row => row[0]));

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

runCases(cases);
