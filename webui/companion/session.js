"use strict";

// The radio keeps a place in its message history for each client id.
function createClientId(storage = () => localStorage) {
  let kept;
  return () => {
    let id;
    try { id = storage().getItem("clientId"); } catch {}
    if (/^web-[0-9a-f]{16}$/.test(id)) return id;
    kept ??= "web-" + Array.from(crypto.getRandomValues(new Uint8Array(8)), b => b.toString(16).padStart(2, "0")).join("");
    try { storage().setItem("clientId", kept); } catch {}
    return kept;
  };
}

if (typeof module !== "undefined") module.exports = {createClientId};
