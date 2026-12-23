// Has the web client connect to the node that serves it: makes that node its most recent connection,
// then presses Reconnect once. bin/patch-cardputer-zero-web.py puts this in the page.
const url = location.origin;

function remember(state) {
  state.savedConnections ??= [];
  let node = state.savedConnections.find(
    (c) => c.type === "http" && c.url?.replace(/\/+$/, "") === url,
  );
  if (!node) {
    const id = crypto.getRandomValues(new Uint32Array(1))[0] >>> 1;
    node = {
      id,
      type: "http",
      name: location.hostname,
      url,
      createdAt: Date.now(),
      isDefault: false,
    };
    state.savedConnections.push(node);
  }
  node.url = url;
  node.lastConnectedAt = Date.now();
  node.status = "disconnected";
  delete node.pending;
  delete node.error;
  delete node.errorKind;
}

// The client keeps its state as JSON in idb-keyval's default database.
function save() {
  return new Promise((resolve, reject) => {
    const open = indexedDB.open("keyval-store");
    open.onupgradeneeded = () => open.result.createObjectStore("keyval");
    open.onerror = () => reject(open.error);
    open.onsuccess = () => {
      const db = open.result;
      const tx = db.transaction("keyval", "readwrite");
      const store = tx.objectStore("keyval");
      const read = store.get("meshtastic-device-store");
      read.onsuccess = () => {
        const saved = read.result ? JSON.parse(read.result) : { state: {} };
        remember(saved.state);
        store.put(JSON.stringify(saved), "meshtastic-device-store");
      };
      tx.oncomplete = () => resolve(db.close());
      tx.onabort = tx.onerror = () => reject(tx.error);
    };
  });
}

let pressed = false;
globalThis.connectToThisNode = (recent, reconnect) => {
  // The client checks the node first, and that result would overwrite the status of a connect already under way.
  if (
    pressed ||
    recent?.url !== url ||
    !["online", "error"].includes(recent.status)
  )
    return;
  pressed = true;
  setTimeout(reconnect);
};

try {
  await save();
  localStorage.setItem("meshtastic.welcomeDismissed", "1");
} catch (e) {
  console.warn("Could not set up the connection to this node", e);
}
await import("@CLIENT@");
