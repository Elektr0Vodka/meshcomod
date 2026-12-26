"use strict";

// The page as one of several clients: other browsers, other tabs, updates and reconnects.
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
  }
};

runCases(cases);
