// The page side of the message bridge: sends one message to goodnet and resolves with its answer.
// The token is the one the shim wrote into this document (its meta tag), and the reserved fields
// are written last, so a page cannot send another type or id than it names.
const token = document.querySelector('meta[name="goodnet-token"]')?.content ?? '';
const waiting = new Map();
// The ids start at a random number in this document, so an answer to another document's message
// is never taken for one of this document's (an id is an integer from 1 to 2147483647).
let nextId = 1 + (crypto.getRandomValues(new Uint32Array(1))[0] % 1000000000);

// The most bytes of a message and of a search the browser takes (MESSAGE_MAX in src/content/bridge, and the text fields
// in src/content/messages).
const MESSAGE_MAX = 16384;
export const SEARCH_MAX = 512;
const encoder = new TextEncoder();

// How long a text is for the browser, in bytes.
export function bytes(text) {
  return encoder.encode(text).length;
}

// The start of a text that is at most max bytes long, with no half letter at its end.
export function cut(text, max) {
  if (bytes(text) <= max) return text;
  return new TextDecoder().decode(encoder.encode(text).subarray(0, max)).replace(/\uFFFD$/, '');
}

// The pushes of the browser (a page's rows that changed) have no id and go to the listeners of their name.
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

// The browser takes so many messages a second from a page: one refused for that is sent again a little later.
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

// Calls fn with the data of each push of the named kind.
export function onPush(name, fn) {
  if (!pushListeners.has(name)) pushListeners.set(name, []);
  pushListeners.get(name).push(fn);
}
