"use strict";

// The page as one of several clients: other browsers, other tabs and reconnects.
// Needs its own mock, so that it can run beside the other browser tests:
//   python scripts/companion_web_mock.py --port 8082 --ws-port 8767 --interval 1
process.env.MOCK_URL ??= "http://127.0.0.1:8082";
const {
  assert, url, tap, connected, login, radio, until, status, chat, bubble, elsewhere, shorten,
  blockStorage, ask, text, freshRadio, runCases
} = require("./companion_web_smoke_common.js");

const cases = {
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

  async "grouped settings of another app stay"(page, open) {
    await freshRadio(page);
    const phone = await open();
    const word = n => [...new Uint8Array(new Uint32Array([n]).buffer)];
    const start = [1, ...Array(7).fill(0), ...text("Phone")];
    const other = async (...frames) => (await ask(phone, frames)).map(rows => rows[0]);
    const u32 = (row, i) => Buffer.from(row).readInt32LE(i);
    const saved = async (panel, message) => {
      await page.click(panel + " button.primary");
      await page.locator(panel + " output").getByText(message, {exact:true}).waitFor();
    };
    await login(page);
    await page.click("[data-view=device]");

    // Radio: the phone changes the frequency, turns on repeat and changes the path mode. The page changes SF.
    const radioFrame = (freq, bw, sf, cr, repeat) => [11, ...word(freq), ...word(bw), sf, cr, repeat];
    await other(radioFrame(918000, 62500, 8, 5, 1), [61, 0, 2]);
    await page.fill("#sf", "9");
    await page.fill("#rx", "3");  // open edit in another panel
    await saved("#radio", "Radio saved.");
    let [self, info] = await other(start, [22, 3]);
    assert.deepEqual([u32(self, 48), u32(self, 52), self[56], self[57], info[80], info[81]], [918000, 62500, 9, 5, 1, 2]);
    assert.equal(await page.inputValue("#freq"), "918");
    assert.equal(await page.inputValue("#pathMode"), "2");
    assert(await page.isChecked("#repeat"));
    assert.equal(await page.inputValue("#rx"), "3");

    // Both change SF, the phone also changes CR. The user wins, and the CR stays.
    await other(radioFrame(918000, 62500, 11, 7, 1));
    await page.fill("#sf", "10");
    await saved("#radio", "Radio saved.");
    [self] = await other(start);
    assert.deepEqual([self[56], self[57]], [10, 7]);

    // The rules hold for the merged values: the phone turns repeat on, the page picks a frequency without it.
    await other(radioFrame(918000, 62500, 11, 7, 0));
    await page.fill("#sf", "9");
    await saved("#radio", "Radio saved.");
    assert.equal(await page.isChecked("#repeat"), false);
    await other(radioFrame(918000, 62500, 10, 7, 1));
    await page.fill("#freq", "915");
    await saved("#radio", "Choose an allowed repeat frequency or turn off Client Repeat.");
    assert.equal(await page.inputValue("#freq"), "915");
    await page.fill("#freq", "918");
    // The console of another app accepts 200 MHz, this command does not.
    await other([11, ...word(918000), ...word(62500), 10, 7, 0], [66, ...text("set radio 200,62.5,10,7")]);
    await page.fill("#sf", "12");
    await saved("#radio", "Frequency (MHz) must be from 300 to 2500. The radio has 200.");
    [self] = await other(start);
    assert.deepEqual([u32(self, 48), self[56]], [200000, 10]);
    await page.fill("#freq", "869.618");
    await saved("#radio", "Radio saved.");
    [self] = await other(start);
    assert.deepEqual([u32(self, 48), self[56], self[57]], [869618, 12, 7]);

    // Tuning: the phone changes the airtime factor.
    await other([21, ...word(0), ...word(2500)]);
    await saved("#tuning", "Tuning saved.");
    let [tuning] = await other([43]);
    assert.deepEqual([u32(tuning, 1), u32(tuning, 5)], [3000, 2500]);
    assert.equal(await page.inputValue("#airtime"), "2.5");

    // Position: the phone changes the longitude and the name.
    await other([14, ...word(47500000), ...word(-100000000)], [8, ...text("Phone name")]);
    await page.fill("#lat", "40");
    await saved("#identity", "Public info saved.");
    [self] = await other(start);
    assert.deepEqual([u32(self, 36), u32(self, 40), Buffer.from(self.slice(58)).toString()], [40000000, -100000000, "Phone name"]);
    assert.equal(await page.inputValue("#lon"), "-100");
    assert.equal(await page.inputValue("#name"), "Phone name");
    assert.equal(await page.textContent("#node"), "Phone name");

    // Auto-add: the phone changes one type and the hop limit. The page changes another type.
    await other([58, 0b1100, 4]);
    await page.check("#auto4");
    await saved("#adding", "Contact settings saved.");
    let [auto] = await other([59]);
    assert.deepEqual(auto, [25, 0b11100, 4]);
    assert(await page.isChecked("#auto3"));
    assert.equal(await page.inputValue("#hops"), "3");
    await other([58, 0b11101, 4]);
    await page.fill("#hops", "");
    await saved("#adding", "Contact settings saved.");
    [auto] = await other([59]);
    assert.deepEqual(auto, [25, 0b11101, 0]);
  },

  async "nothing is saved without a fresh read"(page) {
    await freshRadio(page);
    await login(page);
    await page.click("[data-view=device]");
    const failure = "Could not read the current settings from the radio. Nothing was saved.";
    const writes = () => page.evaluate(() => window.sent.filter(data => [8, 11, 12, 14, 21, 38, 58, 61].includes(data[0])));
    // The radio refuses each read.
    await page.evaluate(() => window.rewrite = data => [5, 13, 23, 25].includes(data[0]) ? Uint8Array.of(1, 4) : undefined);
    for (const [panel, field, value] of [["#identity", "#lat", "40"], ["#radio", "#sf", "9"], ["#tuning", "#rx", "2"],
        ["#adding", "#hops", "2"]]) {
      await page.fill(field, value);
      await page.click(panel + " button.primary");
      await page.locator(panel + " output.error").getByText(failure, {exact:true}).waitFor();
      assert.equal(await page.inputValue(field), value);
    }
    await page.selectOption("#base", "0");
    await page.click("#other button.primary");
    await page.locator("#other output.error").getByText(failure, {exact:true}).waitFor();
    assert.deepEqual(await writes(), []);
    // The connection ends during the read.
    await page.evaluate(() => window.rewrite = data => data[0] === 23 ? false : undefined);
    await page.click("#tuning button.primary");
    await page.waitForFunction(() => window.sent.at(-1)[0] === 43);
    await radio({close:1013});
    await page.locator("#notice").getByText(failure, {exact:true}).waitFor();
    assert.deepEqual(await writes(), []);
  },

  async "contact settings are saved together or not at all"(page) {
    await freshRadio(page);
    await login(page);
    await page.click("[data-view=device]");
    // The radio gives its auto-add settings, but not the rest.
    await page.evaluate(() => window.rewrite = data => data[0] === 5 ? Uint8Array.of(1, 4) : undefined);
    await page.fill("#hops", "2");
    await page.click("#manual");
    await page.click("#adding button.primary");
    await page.locator("#adding output.error").getByText(
      "Could not read the current settings from the radio. Nothing was saved.", {exact:true}).waitFor();
    assert.deepEqual(await page.evaluate(() => window.sent.filter(data => [38, 58].includes(data[0]))), []);
  },

  async "a wrong value of another app stops the whole save"(page, open) {
    await freshRadio(page);
    const phone = await open();
    await login(page);
    await page.click("[data-view=device]");
    await ask(phone, [[14, ...new Uint8Array(new Int32Array([95000000, 0]).buffer)]]);
    await page.fill("#name", "New name");
    await page.fill("#lon", "7");
    await page.click("#identity button.primary");
    await page.locator("#identity output.error").getByText("Latitude must be from -90 to 90. The radio has 95.", {exact:true}).waitFor();
    assert.deepEqual(await page.evaluate(() => window.sent.filter(data => [8, 14].includes(data[0]))), []);
  },

  async "a name with outer spaces is not an edit"(page, open) {
    await freshRadio(page);
    const phone = await open();
    await ask(phone, [[8, ...text(" Spaced ")]]);
    await login(page);
    await page.click("[data-view=device]");
    await ask(phone, [[8, ...text("Phone name")]]);
    await page.fill("#lat", "41");
    await page.click("#identity button.primary");
    await page.getByText("Public info saved.").waitFor();
    assert.deepEqual(await page.evaluate(() => window.sent.filter(data => data[0] === 8)), []);
    assert.equal(await page.inputValue("#name"), "Phone name");
  },

  async "a connection that ends while saving"(page) {
    await freshRadio(page);
    const message = page.locator("#notice.error").getByText(
      "The connection ended while saving. Check the settings.", {exact:true});
    await login(page);
    // Settings that are read first, and a single value.
    for (const [panel, field, value, code] of [["#tuning", "#rx", "2", 21], ["#bluetooth", "#pin", "654321", 37]]) {
      await page.click("[data-view=device]");
      await page.fill(field, value);
      // The answer to the write never arrives.
      await page.evaluate(() => window.rewrite = data => data[0] === 0 ? false : undefined);
      await page.click(panel + " button.primary");
      await page.waitForFunction(code => window.sent.at(-1)[0] === code, code);
      await radio({close:1013});
      await message.waitFor();
      await page.evaluate(() => window.rewrite = undefined);
      await connected(page);
      assert(await message.isVisible());
      // The next action clears it.
      await page.click("[data-view=device]");
      await page.click("#refresh");
      await page.getByText("Stats updated.").waitFor();
      assert.equal(await page.textContent("#notice"), "");
    }
  },

  async "a value that the radio did not take"(page) {
    await freshRadio(page);
    await login(page);
    await page.click("[data-view=device]");
    const wrote = code => page.evaluate(code => window.sent.some(data => data[0] === code), code);
    // After the write: RX delay as firmware floats round it, and another airtime factor.
    await page.evaluate(() => window.rewrite = data => {
      if (data[0] !== 23 || !window.sent.some(sent => sent[0] === 21)) return;
      return Uint8Array.of(23, ...new Uint8Array(new Uint32Array([1999, 1000]).buffer));
    });
    await page.fill("#rx", "2");
    await page.fill("#airtime", "3");
    await page.click("#tuning button.primary");
    await page.locator("#tuning output.error").getByText(
      "The radio did not take: Airtime Factor. The page shows what the radio has.", {exact:true}).waitFor();
    assert(await wrote(21));
    assert.equal(await page.inputValue("#airtime"), "1");
    // Check boxes, a list and an optional number have a name too.
    await page.evaluate(() => window.rewrite = data => data[0] === 25 ? Uint8Array.of(25, 0, 0) :
      data[0] === 5 ? Uint8Array.from(data, (value, i) => i === 46 || i === 47 ? 0 : value) : undefined);
    await page.selectOption("#base", "2");
    await page.click("#other button.primary");
    await page.locator("#other output.error").getByText(
      "The radio did not take: Base telemetry. The page shows what the radio has.", {exact:true}).waitFor();
    await page.check("#auto0");
    await page.fill("#hops", "4");
    await page.click("#adding button.primary");
    const name = (await page.locator("#auto0").locator("..").textContent()).trim();
    await page.locator("#adding output.error").getByText(
      "The radio did not take: " + name + ", Maximum hops to auto-add. The page shows what the radio has.", {exact:true}).waitFor();
    assert.equal(await page.inputValue("#hops"), "");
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
  }
};

runCases(cases);
