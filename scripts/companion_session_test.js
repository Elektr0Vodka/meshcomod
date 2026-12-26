"use strict";

// The client id, without a browser.
const assert = require("node:assert/strict");
const {createClientId} = require("../webui/companion/session.js");

function testClientId() {
  const store = value => ({value, getItem() { return this.value; }, setItem(key, next) {
    assert.equal(key, "clientId");
    this.value = next;
  }});
  for (const bad of [null, "", "web-", "web-0123456789ABCDEF", "web-0123456789abcde", "web-0123456789abcdef0", "Web"]) {
    const storage = store(bad), id = createClientId(() => storage);
    assert.match(id(), /^web-[0-9a-f]{16}$/);
    assert.equal(storage.value, id());
  }
  const kept = "web-0123456789abcdef";
  assert.equal(createClientId(() => store(kept))(), kept);
  assert.notEqual(createClientId(() => store(null))(), createClientId(() => store(null))());
  // Blocked storage, and storage that can be read but is full: one id for the life of the page.
  for (const broken of [() => { throw Error("blocked"); },
      () => ({getItem:() => null, setItem() { throw Error("full"); }})]) {
    const id = createClientId(broken), first = id();
    assert.match(first, /^web-[0-9a-f]{16}$/);
    assert.equal(id(), first);
  }
  // Another tab may have stored an id since.
  const shared = store(null), id = createClientId(() => shared);
  id();
  shared.value = kept;
  assert.equal(id(), kept);
}

testClientId();
console.log("Companion session tests passed");
