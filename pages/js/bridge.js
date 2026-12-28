// Sends one message to goodnet and resolves with its answer. The token is the one the shim put into this document.
// type and id are written last, so a page cannot replace them.
const token = document.querySelector('meta[name="goodnet-token"]')?.content ?? '';
const waiting = new Map();
// Ids start at a random number, so an answer for another document is never taken for this one's.
let nextId = 1 + (crypto.getRandomValues(new Uint32Array(1))[0] % 1000000000);

// The most bytes the browser takes of a message (src/content/bridge) and of a search (src/content/messages).
const MESSAGE_MAX = 16384;
export const SEARCH_MAX = 512;
const encoder = new TextEncoder();

// A text's length in bytes, as the browser counts it.
export function bytes(text) {
  return encoder.encode(text).length;
}

// The start of a text in at most max bytes, without half a letter at its end.
export function cut(text, max) {
  if (bytes(text) <= max) return text;
  return new TextDecoder().decode(encoder.encode(text).subarray(0, max)).replace(/\uFFFD$/, '');
}

// Pushes of the browser have no id and go to the listeners of their name.
const pushListeners = new Map();

window.chrome.webview.addEventListener('message', (event) => {
  const reply = event.data;
  if (reply.push !== undefined) {
    for (const fn of pushListeners.get(reply.push) ?? []) fn(reply.data);
    return;
  }
  const resolve = waiting.get(reply.id);
  if (!resolve) return;
  waiting.delete(reply.id);
  resolve(reply);
});

// The browser takes only so many messages a second; one refused for that is sent again.
const RATE_WAIT_MS = 250;
const RATE_TRIES = 40;

export async function send(type, fields) {
  let reply = await post(type, fields);
  for (let i = 0; i < RATE_TRIES && !reply.ok && reply.code === 'rate'; i++) {
    await new Promise((done) => setTimeout(done, RATE_WAIT_MS));
    reply = await post(type, fields);
  }
  return reply;
}

function post(type, fields) {
  const id = nextId++;
  const text = JSON.stringify({ ...fields, type, id, token });
  // The browser refuses a longer one unread, so its answer could not name it.
  if (bytes(text) > MESSAGE_MAX) return Promise.resolve({ id, ok: false, code: 'size' });
  return new Promise((resolve) => {
    waiting.set(id, resolve);
    window.chrome.webview.postMessage(text);
  });
}

// Calls fn with the data of each push of this name.
export function onPush(name, fn) {
  if (!pushListeners.has(name)) pushListeners.set(name, []);
  pushListeners.get(name).push(fn);
}
