#pragma once
#include <string>

// Gives a page another volume (wv_view_set_volume): only the documents of a view that is not at 100 % get it.
// Above 100 % the sound is taken from the element (captureStream), made louder and limited. No page can reach ear.
inline const wchar_t VOLUME_SCRIPT[] = LR"js(((percent, early, ear) => {
'use strict';
const win = window, apply = Reflect.apply, own = Object.getOwnPropertyDescriptor, define = Object.defineProperty;
const Media = win.HTMLMediaElement, Proto = Media && Media.prototype, Node = win.AudioNode, Ctx = win.AudioContext;
if (!Proto || !Node || !Ctx) return null;
const get = (C, k) => { const d = C && own(C.prototype, k); return d && d.get; };
const doc = document, listen = EventTarget.prototype.addEventListener, later = win.setTimeout;
const volume = own(Proto, 'volume'), paused = get(Media, 'paused'), muted = get(Media, 'muted'), ready = get(Media, 'readyState');
const source = get(Media, 'srcObject'), sink = get(Media, 'sinkId'), capture = Proto.captureStream;
const all = Document.prototype.querySelectorAll, within = DocumentFragment.prototype.querySelectorAll, shadow = get(Element, 'shadowRoot');
const contextOf = get(Node, 'context'), outputs = get(Node, 'numberOfOutputs'), endOf = get(win.BaseAudioContext, 'destination');
const live = get(Ctx, 'baseLatency'), stateOf = get(win.BaseAudioContext, 'state'), join = Node.prototype.connect, part = Node.prototype.disconnect;
const { GainNode, DynamicsCompressorNode, WaveShaperNode, AnalyserNode, MediaStream, MediaStreamAudioSourceNode, AudioDestinationNode } = win;
const Taken = win.MediaElementAudioSourceNode, takenFrom = get(Taken, 'mediaElement');
// A volume of its own instead of 0: silent, but another value for each the page sets, so each change still fires an event.
const AS_IS = 1e-6;
// An element's volume is heard 5 to 40 ms after it was set. COME is early and GO late, so the two overlap.
const COME = 0.01, GO = 0.028, QUICK = 0.006;
let k = 1, on = false, knows = !!early;

// Louder than the element can be.

// The compressor holds from half a dB under full scale; lower down a loud page would get quieter as the user turns it up.
// BACK undoes its make-up gain (fixed by the standard, power -0.6); KNEE rounds off sudden peaks below 1.
const EDGE = -0.5, RATIO = 20, BACK = Math.pow(10, 0.6 * (EDGE - EDGE / RATIO) / 20), KNEE = 0.93;
const bend = new Float32Array(4097);
for (let i = 0; i < 4097; i++) { const x = (i - 2048) / 2048 * 4, a = Math.abs(x); bend[i] = (a <= KNEE ? a : KNEE + 0.06 * Math.tanh((a - KNEE) / 0.06)) * Math.sign(x); }
// The first and last node of a limiter. The compressor takes two channels at most, so with more only the curve is used.
const limiter = c => {
  const soft = new WaveShaperNode(c, { curve: bend }), less = new GainNode(c, { gain: 0.25 });
  apply(join, less, [soft]);
  if (apply(endOf, c, []).channelCount > 2) return [less, soft];
  const hold = new DynamicsCompressorNode(c, { threshold: EDGE, knee: 0, ratio: RATIO, attack: 0.001, release: 0.12 }), back = new GainNode(c, { gain: BACK });
  apply(join, hold, [back]);
  apply(join, back, [less]);
  return [hold, soft];
};
// after: seconds until it begins. pace: seconds until two thirds of the way are done.
const slide = (param, c, to, after = 0, pace = 0.012) => { param.cancelScheduledValues(c.currentTime); param.setTargetAtTime(to, c.currentTime + after, pace); };
// The loudest sample heard: the last 43 ms for an element, 0.7 s for a graph.
const loud = ear => { const n = ear.fftSize, b = n > 2048 ? long : short; ear.getFloatTimeDomainData(b); let p = 0; for (let i = 0; i < n; i++) { const a = Math.abs(b[i]); if (a > p) p = a; } return p; };
const short = new Float32Array(2048), long = new Float32Array(32768);

// Media elements.

const recs = new WeakMap(), list = new Set();
let room = null, entry = null, clock = 0, idle = 0;
const studio = () => {
  if (!room) {
    try { room = new Ctx(); } catch (e) { return null; }
    const [first, last] = limiter(room);
    entry = first;
    apply(join, last, [apply(endOf, room, [])]);
    apply(listen, room, ['statechange', () => { watch(); }]);
  }
  if (apply(stateOf, room, []) === 'suspended') room.resume().catch(() => {});
  return room;
};
const runs = () => !!room && apply(stateOf, room, []) === 'running';
const put = (el, v) => { if (apply(volume.get, el, []) !== v) apply(volume.set, el, [v]); };
const plays = el => !apply(paused, el, []) && apply(ready, el, []) >= 2;
const wanted = r => r.own ? r.page : r.page * k;
// Sets the volume of the element itself and the gain of what was taken from it.
const place = r => {
  const el = r.ref.deref();
  if (!el) { drop(r); list.delete(r); return; }
  const want = wanted(r);
  if (want > 1 && !r.lift) lift(r, el);
  else if (want <= 1 && r.lift) drop(r);
  const l = r.lift;
  if (l && l.on) {
    const to = apply(muted, el, []) ? 0 : want;
    if (l.came) slide(l.gain.gain, room, to); else slide(l.gain.gain, room, to, COME, QUICK);
    l.came = true;
    put(el, r.page * AS_IS);
  } else put(el, want === 0 && r.page > 0 ? r.page * AS_IS : Math.min(1, want));
};
const fall = r => {
  const l = r.lift;
  if (!l || !l.on) return;
  l.on = l.came = false;
  slide(l.gain.gain, room, 0, GO);
  const el = r.ref.deref();
  if (el) put(el, Math.min(1, wanted(r)));
};
const drop = (r, now) => {
  const l = r.lift;
  if (!l) return;
  fall(r);
  r.lift = null;
  // Stopped only once the element is heard again, or there would be a gap.
  // But before it is taken again: the engine gives an element's sound to one stream only.
  const end = r.old = () => { if (r.old !== end) return; r.old = null; for (const t of l.stream.getTracks()) t.stop(); if (l.node) l.node.disconnect(); l.gain.disconnect(); };
  if (now) end(); else later(end, 150);
};
const lift = (r, el) => {
  if (r.why || !plays(el)) return;
  if (sink && apply(sink, el, [])) { r.why = 16; return; }
  if (!capture || !studio()) { r.why = 16; return; }
  if (r.old) r.old();
  let s;
  const given = source && apply(source, el, []);
  try {
    // The tracks of a given stream belong to the page: only copies are used and stopped.
    if (given instanceof MediaStream) s = new MediaStream(given.getAudioTracks().map(t => t.clone()));
    else s = apply(capture, el, []);
  // The engine refuses sound of another origin (8) or protected media (16).
  } catch (e) { r.why = e.name === 'SecurityError' ? 8 : 16; return; }
  const l = { stream: s, node: null, track: null, gain: new GainNode(room, { gain: 0 }), ear: new AnalyserNode(room, { fftSize: 2048 }), on: false, came: false, zeros: 0 };
  r.lift = l;
  apply(join, l.gain, [entry]);
  const take = () => {
    if (r.lift !== l) return;
    for (const t of s.getVideoTracks()) if (t.readyState === 'live') t.stop();
    if (l.track && l.track.readyState === 'live') return;
    const t = s.getAudioTracks().find(t => t.readyState === 'live');
    if (!t) return;
    if (l.node) l.node.disconnect();
    l.track = t;
    l.node = new MediaStreamAudioSourceNode(room, { mediaStream: new MediaStream([t]) });
    apply(join, l.node, [l.gain]);
    apply(join, l.node, [l.ear]);
    apply(listen, t, ['ended', () => { if (l.track === t) fall(r); }]);
  };
  take();
  apply(listen, s, ['addtrack', take]);
  tick();
};
// Whether the taken sound arrives and goes on. The element is silenced only then, and is itself again when it stops.
const watch = () => {
  let lifts = 0;
  for (const r of list) {
    const l = r.lift, el = r.ref.deref();
    if (!l) continue;
    if (!el) { drop(r); list.delete(r); continue; }
    lifts++;
    const p = l.node && runs() ? loud(l.ear) : 0;
    if (!l.on) { if (p > 0 && l.track.readyState === 'live') { l.on = true; l.zeros = 0; place(r); } continue; }
)js"
LR"js(    if (!runs() || l.track.readyState !== 'live') { fall(r); continue; }
    if (sink && apply(sink, el, [])) { r.why = 16; drop(r); continue; }
    if (p > 0 || !plays(el)) l.zeros = 0;
    else if (++l.zeros > 10) fall(r);
  }
  // Closes a context that nothing uses any more.
  if (lifts) idle = 0;
  else if (room && ++idle > 10) { const c = room; room = entry = null; idle = 0; c.close().catch(() => {}); }
  return lifts;
};
const beat = () => {
  clock = 0;
  watch();
  if (!room) return;
  let near = false;
  if (runs()) for (const r of list) { const el = r.lift && !r.lift.on && r.ref.deref(); if (el && plays(el)) near = true; }
  clock = later(beat, near ? 40 : 300);
};
const tick = () => { if (!clock) clock = later(beat, 20); };

const heard = e => {
  const r = recs.get(e.currentTarget);
  if (!r || !on) return;
  if (e.type === 'emptied') { r.why = 0; drop(r, true); }
  place(r);
};
// Hides a volume event from the page when its own volume did not change.
const quiet = e => {
  const r = recs.get(e.target);
  if (!r || !on) return;
  const m = apply(muted, e.target, []);
  if (r.page === r.told && m === r.toldMuted) e.stopImmediatePropagation();
  r.told = r.page;
  r.toldMuted = m;
};
const meet = el => {
  let r = recs.get(el);
  if (r) return r;
  const v = apply(volume.get, el, []);
  r = { ref: new WeakRef(el), page: v, told: v, toldMuted: apply(muted, el, []), own: false, why: 0, lift: null, old: null };
  recs.set(el, r);
  list.add(r);
  for (const n of ['playing', 'emptied', 'volumechange']) apply(listen, el, [n, heard]);
  place(r);
  return r;
};
const met = e => { if (on && e.target instanceof Media) meet(e.target); };
const roots = new WeakSet();
const attend = root => {
  if (roots.has(root)) return;
  roots.add(root);
  for (const n of ['loadstart', 'loadedmetadata', 'play', 'playing']) apply(listen, root, [n, met, true]);
  apply(listen, root, ['volumechange', quiet, true]);
};
// The elements that are there, those in open shadow roots too.
const look = root => {
  const q = root === doc ? all : within;
  for (const el of apply(q, root, ['video,audio'])) meet(el);
  for (const el of apply(q, root, ['*'])) { const s = shadow && apply(shadow, el, []); if (s) { attend(s); look(s); } }
};
)js"
LR"js(
// Web Audio.

const buses = new WeakMap(), kept = new Set();
// The end of a page's audible graph: not ours, and not one that only computes.
const ends = n => {
  if (!(n instanceof AudioDestinationNode)) return null;
  const c = apply(contextOf, n, []);
  if (c === room) return null;
  try { apply(live, c, []); } catch (e) { return null; }
  return c;
};
// before: for a node that sounds already, so it goes from its own loudness to the new one.
const bus = (c, before) => {
  let b = buses.get(c);
  if (b) return b;
  const end = apply(endOf, c, []);
  b = { c, end, first: new GainNode(c, { gain: before ? 1 : Math.min(k, 1) }), plain: new GainNode(c), safe: null, warm: false, held: false, ear: new AnalyserNode(c, { fftSize: 32768 }), nodes: [] };
  apply(join, b.first, [b.plain]);
  apply(join, b.plain, [end]);
  apply(join, b.first, [b.ear]);
  buses.set(c, b);
  kept.add(new WeakRef(b));
  level(b);
  return b;
};
// Above 100 % the sound goes through the limiter, and stays there until the page was at 100 % for a while: it is late by ms.
// A new limiter is too quiet for 0.1 s, so it takes over only after that.
const level = b => {
  if (k > 1 && !b.safe) {
    const [first, last] = limiter(b.c);
    b.safe = new GainNode(b.c, { gain: 0 });
    apply(join, b.first, [first]);
    apply(join, last, [b.safe]);
    apply(join, b.safe, [b.end]);
    later(() => { b.warm = true; level(b); }, 150);
  }
  if (k > 1 && b.warm) b.held = true;
  slide(b.first.gain, b.c, b.held ? k : Math.min(k, 1));
  slide(b.plain.gain, b.c, b.held ? 0 : 1, 0, QUICK);
  if (b.safe) slide(b.safe.gain, b.c, b.held ? 1 : 0, 0, QUICK);
};
const note = (b, node, output) => {
  b.nodes.push([new WeakRef(node), output]);
  if (b.nodes.length % 256 === 0) b.nodes = b.nodes.filter(n => n[0].deref());
};
// A node that was connected to the end before the script came.
const reroute = node => {
  const c = apply(contextOf, node, []);
  if (c === room) return;
  const end = apply(endOf, c, []);
  if (!ends(end)) return;
  const old = buses.get(c);
  if (old && (node === old.plain || node === old.safe)) return;
  for (let o = 0; o < apply(outputs, node, []); o++) {
    try { apply(part, node, [end, o, 0]); } catch (e) { continue; }
    const b = bus(c, true);
    apply(join, node, [b.first, o, 0]);
    note(b, node, o);
  }
};
// The page plays the element in a graph of its own, so the volume is set there.
const taken = el => {
  const r = meet(el);
  r.own = true;
  drop(r);
  place(r);
};

)js"
    LR"js(
// What was there before the script.

// A page has no list of its audio nodes, and queryObjects blocks it 13 ms per MB of heap. So this walks what it can reach,
// STEP ms at a time and without calling a getter; the host reads the variables of functions (d.fns) for the next step.
const keysOf = Reflect.ownKeys, namesOf = Object.keys, symbolsOf = Object.getOwnPropertySymbols, above = Reflect.getPrototypeOf;
const isList = Array.isArray, isBytes = ArrayBuffer.isView, text = Function.prototype.toString;
const now = performance.now.bind(performance), pairs = Map.prototype.entries, members = Set.prototype.values;
const STEP = 4, MOST = 150000, BATCH = 40, FIRST = 6, DRY = 200, LONG = 200, KEYS = 4000;
let hunt = null;
// An object with hundreds of thousands of names holds data: listing them takes 170 ms for a million, its symbols a tenth.
const table = x => { const t = now(); symbolsOf(x); return now() - t > 1; };
const native = f => { const t = apply(text, f, []); return t.length < 200 && t.endsWith('{ [native code] }'); };
// Whether an object has private members (#name), which the host reads too. Tells only for the first few of a class.
const closed = x => {
  let some = false;
  for (let p = above(x), i = 0; p && i < 5; p = above(p), i++) {
    const d = own(p, 'constructor'), c = d && d.value;
    if (typeof c !== 'function' || p === x) continue;
    if (!hunt.classes.has(c)) hunt.classes.set(c, /^class\b[^]*#[\w$]/.test(apply(text, c, [])) ? 0 : 9);
    const n = hunt.classes.get(c);
    if (n < 4) { hunt.classes.set(c, n + 1); some = true; }
  }
  return some;
};
// Something the page can reach: looked into soon (near) or later. n counts the functions from the same place.
const reach = (x, near, n) => {
  if (x === ear) return;
  const kind = typeof x;
  if (x === null || (kind !== 'object' && kind !== 'function') || hunt.seen.has(x)) return;
  hunt.seen.add(x);
  hunt.dry = 0;
  if (kind === 'function') {
    if (native(x)) { const d = own(x, 'name'); if (!d || !String(d.value).startsWith('bound ')) return; }
    (n.count++ < FIRST ? hunt.first : hunt.rest).push(x);
  }
  (near ? hunt.near : hunt.far).push(x);
};
const member = (x, k, near, n) => { const d = own(x, k); if (!d) return; if (d.get || d.set) { reach(d.get, near, n); reach(d.set, near, n); } else reach(d.value, near, n); };
const heardBy = (x, n) => { if (!hunt.listeners) return; const all = hunt.listeners(x); for (const type in all) for (const l of all[type]) reach(l.listener, true, n); };
const into = x => {
  const n = { count: 0 };
  if (x instanceof Node) { reroute(x); return; }
  if (x instanceof Media) meet(x);
  if (isBytes(x) || x instanceof ArrayBuffer) return;
  if (x instanceof EventTarget) heardBy(x, n);
  if (isList(x)) {
    const size = x.length;
    for (let i = 0; i < size && i < LONG; i++) member(x, i, i < 8, n);
    for (let i = Math.max(LONG, size - 20); i < size; i++) member(x, i, false, n);
    return;
  }
  if (x instanceof Map) { const it = apply(pairs, x, []); for (let i = 0; i < LONG; i++) { const e = it.next(); if (e.done) break; reach(e.value[0], i < 8, n); reach(e.value[1], i < 8, n); } }
  else if (x instanceof Set) { const it = apply(members, x, []); for (let i = 0; i < LONG; i++) { const e = it.next(); if (e.done) break; reach(e.value, i < 8, n); } }
  if (closed(x)) hunt.first.push(x);
  if (!table(x) || !table(x)) {
    const plain = namesOf(x), keys = plain.length > KEYS ? plain.slice(0, LONG) : keysOf(x);
    for (let i = 0; i < keys.length; i++) member(x, keys[i], i < LONG, n);
  }
  reach(above(x), true, n);
};
// Whether these are variables of a goodnet script (they have its tag). They are not looked into: a page may have
// replaced the functions called here and would see them.
const begins = String.prototype.startsWith;
const goodnets = list => {
  for (let i = 0; i < list.length; i++) {
    const s = list[i] && list[i].object, t = s && s !== win && own(s, 'tag');
    if (t && typeof t.value === 'string' && apply(begins, t.value, ['goodnet-'])) return true;
  }
  return false;
};
const seek = d => {
  if (d.seek === 'end') { hunt = null; return; }
  if (!hunt) {
    begin();
    hunt = { seen: new Set([win, heard, met, quiet, spoken, ...Object.keys(homes).map(k => own(homes[k], k)).flatMap(d => d ? [d.value, d.get, d.set] : [])]), near: [], far: [], first: [], rest: [], at: 0, dry: 0, classes: new Map(), listeners: d.listeners };
    // What the engine defines there itself cannot be enumerated.
    for (const k of keysOf(win).reverse()) { const p = own(win, k); if (p && p.enumerable) reach(p.value, true, { count: 0 }); }
    heardBy(win, { count: 0 });
    reach(doc, true, { count: 0 });
    let i = 0;
    for (const el of apply(all, doc, ['*'])) { if (i++ > KEYS) break; reach(el, false, { count: 0 }); }
  }
  // The first d.n are lists of function variables; the others are what those are bound to and private members.
  for (let j = 0; j < d.more.length; j++) {
    const n = { count: 0 }, list = d.more[j];
    if (j >= d.n) { reach(list, true, n); continue; }
    hunt.dry++;
    if (goodnets(list)) continue;
    for (let i = 0; i < list.length; i++) { const s = list[i] && list[i].object; if (s && s !== win) for (const k of keysOf(s)) member(s, k, true, n); }
  }
  const end = now() + STEP;
  for (let i = 1; hunt.seen.size < MOST; i++) {
    if (hunt.at > 5000) { hunt.near.splice(0, hunt.at); hunt.at = 0; }
    const x = hunt.at < hunt.near.length ? hunt.near[hunt.at++] : hunt.far.pop();
    if (!x) break;
    try { into(x); } catch (e) {}
    if (i % 8 === 0 && now() > end) break;
  }
  const full = hunt.seen.size >= MOST, more = hunt.at < hunt.near.length || hunt.far.length > 0;
  let fns = full ? [] : hunt.first.splice(0, BATCH);
  if (!fns.length && !more && !full && hunt.dry < DRY) fns = hunt.rest.splice(0, BATCH);
  if (fns.length || (more && !full)) { d.fns = fns; return; }
  hunt = null;
  knows = true;
  d.contexts = 0;
  for (const w of kept) { const b = w.deref(); if (b && b.nodes.length) d.contexts++; }
};

// The page's own calls.

const ours = {
  get volume() { const r = recs.get(this); return r ? r.page : apply(volume.get, this, []); },
  set volume(v) {
    const n = +v;
    if (!(n >= 0 && n <= 1)) { apply(volume.set, this, [n]); return; }
    apply(volume.get, this, []);
    const r = meet(this);
    r.page = n;
    place(r);
  },
  play() { try { meet(this); } catch (e) {} return apply(natives.play.value, this, arguments); },
  attachShadow() { const s = apply(natives.attachShadow.value, this, arguments); attend(s); return s; },
  connect(to) {
    const c = ends(to);
    if (!c) return apply(join, this, arguments);
    const b = bus(c), rest = arguments;
    apply(join, this, [b.first, ...Array.prototype.slice.call(rest, 1)]);
    note(b, this, rest[1] >>> 0);
    return to;
  },
  disconnect(to) {
    const c = arguments.length && ends(to), b = c && buses.get(c);
    return b ? apply(part, this, [b.first, ...Array.prototype.slice.call(arguments, 1)]) : apply(part, this, arguments);
  },
  createMediaElementSource(el) { const n = apply(natives.createMediaElementSource.value, this, arguments); taken(el); return n; },
};
const natives = { volume, play: own(Proto, 'play'), attachShadow: own(Element.prototype, 'attachShadow'), connect: own(Node.prototype, 'connect'), disconnect: own(Node.prototype, 'disconnect'), createMediaElementSource: own(Ctx.prototype, 'createMediaElementSource') };
)js"
LR"js(const homes = { volume: Proto, play: Proto, attachShadow: Element.prototype, connect: Node.prototype, disconnect: Node.prototype, createMediaElementSource: Ctx.prototype };
const maker = own(win, 'MediaElementAudioSourceNode');
// The page gets a Proxy of its own function, so it never reads goodnet's source. The traps have no prototype to replace.
const stand = (was, run) => was && new Proxy(was, { __proto__: null, apply(t, self, args) { return apply(run, self, args); } });
for (const n in natives) {
  const was = natives[n], mine = own(ours, n);
  if (was) define(ours, n, was.get ? { get: stand(was.get, mine.get), set: stand(was.set, mine.set) } : { value: stand(was.value, mine.value) });
}
const made = Taken && new Proxy(Taken, { __proto__: null, construct(t, a, n) { const node = Reflect.construct(t, a, n); try { taken(apply(takenFrom, node, [])); } catch (e) {} return node; } });
const same = (a, b) => a && b && a.value === b.value && a.get === b.get;
const begin = () => {
  if (on) return;
  on = true;
  for (const n in homes) {
    const was = natives[n], mine = own(ours, n);
    if (was) define(homes[n], n, was.get ? { get: mine.get, set: mine.set, enumerable: was.enumerable, configurable: true } : { value: mine.value, enumerable: was.enumerable, writable: was.writable, configurable: true });
  }
  if (made && maker) define(win, 'MediaElementAudioSourceNode', { value: made, enumerable: maker.enumerable, writable: maker.writable, configurable: true });
  attend(win);
  look(doc);
};
// Back at 100 % for a while: the page gets everything back as it was. Only a gain of 1 stays for nodes that are gone.
const rest = () => {
  if (!on || k !== 1) return;
  // First back from the limiter.
  let held = false;
  for (const w of kept) { const b = w.deref(); if (b && b.held) { b.held = false; level(b); held = true; } }
  if (held) { resting = later(rest, 200); return; }
  on = knows = false;
  for (const n in homes) if (natives[n] && same(own(homes[n], n), own(ours, n))) define(homes[n], n, natives[n]);
  if (made && maker && same(own(win, 'MediaElementAudioSourceNode'), { value: made })) define(win, 'MediaElementAudioSourceNode', maker);
  for (const w of kept) {
    const b = w.deref();
    if (!b) continue;
    let lost = false;
    for (const [node, o] of b.nodes) {
      const n = node.deref();
      if (!n) { lost = true; continue; }
      try { apply(part, n, [b.first, o, 0]); } catch (e) { continue; }
      apply(join, n, [b.end, o, 0]);
    }
    b.nodes = [];
    // Of what was put in, only that gain is left working.
    apply(part, b.first, []);
    if (b.safe) apply(part, b.safe, []);
    b.safe = null;
    b.warm = false;
    if (lost) { apply(join, b.first, [b.plain]); apply(join, b.first, [b.ear]); }
    else { apply(part, b.plain, []); buses.delete(b.c); kept.delete(w); }
  }
  for (const r of list) { const el = r.ref.deref(); if (el) recs.delete(el); }
  list.clear();
};
let resting = 0;
const set = p => {
  const n = p / 100;
  if (n === k && on) return;
  k = n;
  win.clearTimeout(resting);
  if (k === 1) { if (on) resting = later(rest, 5000); } else begin();
  for (const r of list) place(r);
  for (const w of kept) { const b = w.deref(); if (b) level(b); else kept.delete(w); }
};
const found = things => {
  begin();
  for (const x of things) { if (x instanceof Media) meet(x); else if (Taken && x instanceof Taken) taken(apply(takenFrom, x, [])); }
  for (const x of things) if (x instanceof Node && !(x instanceof AudioDestinationNode)) reroute(x);
  knows = true;
};
const answer = () => {
  // WV_VOLUME_*: 1 script is there, 2 something plays, 4 can be louder, 8 another site, 16 protected, 64 knows the graph.
  let bits = 1 | (knows ? 64 : 0), stuck = 0;
  for (const r of list) {
    const el = r.ref.deref();
    if (!el || r.own || !plays(el) || apply(muted, el, []) || r.page === 0) continue;
    bits |= 2;
    if (r.why) stuck |= r.why;
    else bits |= 4;
  }
  for (const w of kept) { const b = w.deref(); if (b && apply(stateOf, b.c, []) === 'running' && loud(b.ear) > 0) bits |= 6; }
  return bits | stuck;
};
const spoken = d => {
  if (d.set !== undefined) set(d.set);
  if (d.found) found(d.found);
  if (d.seek) { seek(d); return d.fns || d.contexts || 0; }
  return answer();
};
set(percent);
if (early) for (const n of ['DOMContentLoaded', 'load']) apply(listen, win, [n, () => { if (on) look(doc); }]);
return spoken;
}))js";

// The script's function in a document, as an expression; false for a document without it.
inline std::wstring volume_of(const std::wstring& ear) {
    return L"(typeof " + ear + L" === 'function' && " + ear + L"('volume'))";
}

// The script for the documents of a view. ear: how busy_script is called there; early: it runs before the page's scripts.
// A document that has it already only gets the percent.
inline std::wstring volume_script(const std::wstring& ear, int percent, bool early) {
    return L"(() => { const had = " + volume_of(ear) + L"; if (had) return had({ __proto__: null, set: " + std::to_wstring(percent) + L" }); if (had === false) return 0;"
           L" const made = " + (VOLUME_SCRIPT + (L"(" + std::to_wstring(percent) + (early ? L", true, " : L", false, ") + ear + L")")) +
           L"; return made ? " + ear + L"('volume', made)({ __proto__: null }) : 0; })()";
}

// Says something to the script in a document and gives its answer; null for a document without it.
inline std::wstring volume_word(const std::wstring& ear, const std::wstring& what) {
    return L"(() => { const v = " + volume_of(ear) + L"; return v ? v({ __proto__: null, " + what + L" }) : null; })()";
}
