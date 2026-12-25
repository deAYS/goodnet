#pragma once
#include <string>

// The script that tells the host which colour a person sees at the top edge of a page (wv_watch_top). It runs in
// the page and in the frames right under it, and looks only when something may have changed it: the page appears or has
// loaded, is scrolled, is clicked, goes to another address, gets another theme or size, or an element seen up there ends
// a transition. A look comes right after a frame was painted, so it finds the page laid out and makes it do no layout of
// its own; a page nobody sees gets no frames and no looks. A colour is told once two looks in a row agree on it: what
// shows for less than a moment is never told.
//
// Every function and getter it calls is taken before a script of the page can put its own there (as paper_script does), and what
// it counts by index has nothing above it where the page could have a setter.
//
// A message is the prefix, the token, a colon and one of these, colours as rrggbbaa (what is not aa shows the colour under
// the page):
//   C<colour>             the page's top edge
//   c<colour>             the same where a picture is up there, whose colours no script may read: what stands in for them
//   F<w>x<h>:<colour>     a frame of w x h CSS px covers it; the colour is what stands in for the frame's own
//   D<w>x<h>:<colour>     the top edge of a frame's document that is w x h
//   S                     it looks the same to the script: the host may look at the screen again
//   V1, V0                a video plays in the page (its light may fall on the top edge), or none does any more
inline const wchar_t TOP_PREFIX[] = L"goodnet-top:";

inline const wchar_t TOP_SCRIPT[] = LR"js((() => {
'use strict';
const win = window, w = win.chrome && win.chrome.webview, tag = TAG, once = ONCE;
// A document that is there already has no way to the host any more (key_script), and answers all the same.
if (!(w || once) || (win !== win.top && win.parent !== win.top)) return;
const framed = win !== win.top;
const post = w && w.postMessage.bind(w), apply = Reflect.apply, own = Object.getOwnPropertyDescriptor, define = Object.defineProperty;
const get = (C, k) => { const d = C && own(C.prototype, k); return d && d.get; };
const doc = document, later = setTimeout, frame = requestAnimationFrame, style = getComputedStyle, media = win.matchMedia;
const Doc = Document.prototype, El = Element.prototype;
const at = Doc.elementsFromPoint, all = Doc.querySelectorAll, head = get(Document, 'head'), body = get(Document, 'body');
const root = get(Document, 'documentElement'), state = get(Document, 'readyState'), hidden = get(Document, 'hidden');
const full = get(Document, 'fullscreenElement'), name = get(Element, 'localName'), attr = El.getAttribute;
const type = get(Document, 'contentType'), shadow = get(Element, 'shadowRoot'), within = win.ShadowRoot && ShadowRoot.prototype.elementsFromPoint;
const shown = El.checkVisibility, wide = get(Element, 'clientWidth'), high = get(Element, 'clientHeight');
const value = CSSStyleDeclaration.prototype.getPropertyValue, exec = RegExp.prototype.exec, supports = CSS.supports.bind(CSS);
const slice = String.prototype.slice, code = String.prototype.charCodeAt, has = String.prototype.includes, hex = Number.prototype.toString;
const round = Math.round, num = parseFloat, whole = parseInt, target = get(Event, 'target'), kept = get(PageTransitionEvent, 'persisted');
const still = get(HTMLMediaElement, 'paused');
const matches = get(MediaQueryList, 'matches'), room = own(win, 'innerWidth').get, tall = own(win, 'innerHeight').get, down = own(win, 'scrollY').get;
const Sheet = win.OffscreenCanvas, context = Sheet && Sheet.prototype.getContext;
const Pen = win.OffscreenCanvasRenderingContext2D, ink = Pen && own(Pen.prototype, 'fillStyle').set;
const clear = Pen && Pen.prototype.clearRect, fill = Pen && Pen.prototype.fillRect, read = Pen && Pen.prototype.getImageData;
const bytes = get(ImageData, 'data'), Watch = MutationObserver, watch = Watch.prototype.observe;

const RGB = /^rgba?\((\d+), (\d+), (\d+)(?:, ([\d.]+))?\)$/;
let pen = null;
// A colour of the page's style as red, green, blue (0 to 255) and opacity; any the engine knows, through a pixel.
const colour = s => {
  const m = apply(exec, RGB, [s]);
  if (m) return [+m[1], +m[2], +m[3], m[4] === undefined ? 1 : +m[4]];
  if (!Pen || !supports('color', s)) return null;
  if (!pen) pen = apply(context, new Sheet(1, 1), ['2d', { willReadFrequently: true }]);
  apply(clear, pen, [0, 0, 1, 1]);
  apply(ink, pen, [s]);
  apply(fill, pen, [0, 0, 1, 1]);
  const d = apply(bytes, apply(read, pen, [0, 0, 1, 1]), []);
  return [d[0], d[1], d[2], d[3] / 255];
};
// What stands between the brackets of a gradient, cut at its commas.
const parts = s => {
  const out = [];
  let deep = 0, from = 0, n = 0;
  for (let i = 0; i <= s.length; i++) {
    const c = i < s.length ? apply(code, s, [i]) : 44;
    if (c === 40) deep++;
    else if (c === 41) deep--;
    else if (c === 44 && deep === 0) { define(out, n++, { __proto__: null, value: apply(slice, s, [from, i]) }); from = i + (apply(code, s, [i + 1]) === 32 ? 2 : 1); }
  }
  return out;
};
const LINEAR = /^linear-gradient\((.*)\)$/, STOP = /^(.*?)(?: (-?[\d.]+)%)?(?: -?[\d.]+%)?$/, ANGLE = /^(-?[\d.]+)deg$/;
// The colour of a gradient's first layer at the top edge, across (0 to 1) of the way along it; null for one that is
// not read (a radial one, stops in px): it counts as a picture.
const gradient = (s, across) => {
  const m = apply(exec, LINEAR, [s]);
  if (!m) return null;
  const p = parts(m[1]), a = apply(exec, ANGLE, [p[0]]);
  let from = 1, spot = 0;
  if (a) {
    const r = +a[1] * Math.PI / 180, dx = Math.sin(r), dy = -Math.cos(r);
    spot = 0.5 + ((across - 0.5) * dx - 0.5 * dy) / (Math.abs(dx) + Math.abs(dy));
  } else if (p[0] === 'to top') spot = 1;
  else if (p[0] === 'to right') spot = across;
  else if (p[0] === 'to left') spot = 1 - across;
  else if (apply(has, p[0], ['to '])) spot = 0.5;
  else from = 0;
  const n = p.length - from;
  let before = null;
  for (let i = 0; i < n; i++) {
    const q = apply(exec, STOP, [p[from + i]]), c = q && colour(q[1]);
    if (!c) return null;
    const place = q[2] === undefined ? i / (n - 1) : q[2] / 100;
    if (place >= spot || i === n - 1) {
      if (!before || place <= spot) return c;
      const k = (spot - before[1]) / (place - before[1]), b = before[0], o = [0, 0, 0, 0];
      for (let j = 0; j < 4; j++) o[j] = b[j] + (c[j] - b[j]) * k;
      return o;
    }
    before = [c, place];
  }
  return null;
};

const PICTURES = { img: 1, video: 1, canvas: 1, embed: 1, object: 1, iframe: 2, frame: 2 };
// The elements the last look found at the top edge.
let seen = { __proto__: null }, count = 0;
// One place of the top edge, from the front to the back: the colour so far, how much still shows through it, and whether a
// picture or a frame is what one sees there.
const look1 = (x, y, across) => {
  const o = { r: 0, g: 0, b: 0, left: 1, picture: 0, frame: null };
  const put = (c, k) => {
    const a = c[3] * k * o.left;
    o.r += c[0] * a; o.g += c[1] * a; o.b += c[2] * a; o.left -= a;
  };
  const paint = (s, k) => {
    const image = apply(value, s, ['background-image']);
    if (image !== 'none') {
      const c = apply(has, image, ['url(']) ? null : gradient(image, across);
      if (c) put(c, k);
      else if (k > 0.5) { o.picture = 1; return; }
    }
    const c = colour(apply(value, s, ['background-color']));
    if (c && c[3] > 0) put(c, k);
  };
  const layer = e => {
    const kind = PICTURES[apply(name, e, [])] || 0, s = apply(style, win, [e]);
    const plain = !kind && apply(value, s, ['background-image']) === 'none' && apply(value, s, ['background-color']) === 'rgba(0, 0, 0, 0)';
    const loose = apply(value, s, ['position']) !== 'static';
    if (plain && !loose) return;
    if (shown && !apply(shown, e, [{ checkOpacity: true, checkVisibilityCSS: true }])) return;
    const k = +apply(value, s, ['opacity']);
    if (kind) { if (k > 0.5) { o.picture = kind; o.frame = e; } return; }
    // A header often has its ground in a part of its own that lies under what is in it.
    if (loose) for (let i = 0; i < 2; i++) {
      if (o.left < 0.02 || o.picture) return;
      const q = apply(style, win, [e, i ? '::after' : '::before']);
      if (apply(value, q, ['content']) === 'none' || apply(value, q, ['position']) === 'static') continue;
      if (num(apply(value, q, ['width'])) * 2 < apply(room, win, []) || !(num(apply(value, q, ['height'])) >= y)) continue;
      paint(q, k * +apply(value, q, ['opacity']));
    }
    if (o.left > 0.02 && !o.picture) paint(s, k);
  };
  const walk = (list, stop, deep) => {
    for (let i = 0; i < list.length; i++) {
      const e = list[i];
      if (e === stop) return;
      if (count < 400) seen[count++] = e;
      const inner = deep < 4 && within && apply(shadow, e, []);
      if (inner) walk(apply(within, inner, [x, y]), e, deep + 1);
      if (o.left < 0.02 || o.picture) return;
      layer(e);
      if (o.left < 0.02 || o.picture) return;
    }
  };
  walk(apply(at, doc, [x, y]), null, 0);
  return o;
};
// The page's own ground: its root's, or its body's, which stands for the root's.
const ground = o => {
  const all = [apply(root, doc, []), apply(body, doc, [])];
  for (let i = 0; i < 2 && o.left > 0.02; i++) {
    const c = all[i] && colour(apply(value, apply(style, win, [all[i]]), ['background-color']));
    if (c && c[3] > 0) { const a = c[3] * o.left; o.r += c[0] * a; o.g += c[1] * a; o.b += c[2] * a; o.left -= a; return; }
  }
};
const byte = v => { const n = round(v), s = apply(hex, n < 0 ? 0 : n > 255 ? 255 : n, [16]); return s.length < 2 ? '0' + s : s; };
const word = o => {
  const a = 1 - o.left;
  return a < 0.02 ? '00000000' : byte(o.r / a) + byte(o.g / a) + byte(o.b / a) + byte(a > 0.98 ? 255 : a * 255);
};
// The colour the page itself names for a browser's bars.
const named = () => {
  const list = apply(all, doc, ['meta[name="theme-color" i][content]']);
  for (let i = 0; i < list.length; i++) {
    const when = apply(attr, list[i], ['media']);
    if (when && !apply(matches, media(when), [])) continue;
    const c = colour(apply(attr, list[i], ['content']));
    if (c && c[3] > 0.98) return byte(c[0]) + byte(c[1]) + byte(c[2]) + 'ff';
  }
  return null;
};
// Whether the page keeps to the colour it names: one that begins with another colour at its top does not, and its name for it says
// nothing about what is up there later. null: not known yet.
let true_name = null;
const near = (a, b) => {
  for (let i = 0; i < 6; i += 2) {
    const v = whole(apply(slice, a, [i, i + 2]), 16) - whole(apply(slice, b, [i, i + 2]), 16);
    if (v > 12 || v < -12) return false;
  }
  return true;
};
// A picture stands in one of the places, or shows through what does.
let pictured = false;
// Below the thin lines pages have at their very top: an accent, the bar of a page that loads.
const Y = 6, PLACES = [0.5, 0.27, 0.73, 0.04, 0.96];
const measure = () => {
  const width = apply(room, win, []), height = apply(tall, win, []);
  if (width < 1 || height < Y || (framed && (width < 400 || height < 200))) return '';
  // The engine's own bar over a PDF, whose viewer nobody can look into.
  if (apply(type, doc, []) === 'application/pdf') return framed ? '' : apply(matches, media('(prefers-color-scheme: dark)'), []) ? 'C3b3b3bff' : 'Cf7f7f7ff';
  const words = { __proto__: null }, times = { __proto__: null };
  let pictures = 0, frames = 0, one = null;
  seen = { __proto__: null }; count = 0;
  for (let i = 0; i < 5; i++) {
    const o = look1(round(width * PLACES[i]), Y, PLACES[i]);
    if (o.picture) { pictures++; if (o.picture === 2) { frames++; one = o.frame; } }
    // What shows through a header over a picture is not the picture's colour but the page's.
    if (!o.picture || o.left < 0.7) { ground(o); words[i] = word(o); } else words[i] = '';
  }
  pictured = pictures > 0;
  let best = '', most = 0;
  for (let i = 0; i < 5; i++) {
    times[i] = 0;
    for (let j = 0; j < 5; j++) if (words[i] === words[j]) times[i]++;
    if (times[i] > most) { most = times[i]; best = words[i]; }
  }
  if (best === '') {
    const o = { r: 0, g: 0, b: 0, left: 1 };
    ground(o);
    best = (frames < 3 && true_name !== false && named()) || word(o);
  } else if (true_name === null && best !== '00000000' && apply(down, win, []) < 8) {
    const c = named();
    if (c) true_name = near(best, c);
  }
  // Nothing painted yet: the page is still on its way.
  if (best === '00000000' && apply(state, doc, []) !== 'complete') return '';
  if (framed) return 'D' + width + 'x' + height + ':' + best;
  return frames >= 3 ? 'F' + apply(wide, one, []) + 'x' + apply(high, one, []) + ':' + best : (pictured ? 'c' : 'C') + best;
};

// Asked once, the script answers with what it sees now and stays for nothing.
if (once) { try { return measure(); } catch (e) { return ''; } }

let told = '', before = '', since = 0, tries = 0, asked = false, held = null, told_at = -1000;
const clock = performance.now.bind(performance);
// Until when it rests: on a page of very many elements a look takes some milliseconds, and so it looks less often there: one part
// in 40 of the time goes to looks at most, but for a page where they would be more than a second apart.
let rested = 0;
const look = () => {
  if (apply(hidden, doc, []) || apply(full, doc, [])) return;
  let now = '';
  const start = clock();
  try { now = measure(); } catch (e) { return; }
  const end = clock(), cost = end - start;
  rested = end + (cost > 25 ? 1000 : cost * 40);
  if (now === '' || now === told) {
    before = ''; tries = 0;
    if (now !== '' && !framed && !scrolling) post(tag + 'S');
    return;
  }
  // It has to last for a while, longer on a page that is not whole yet.
  const wait = apply(state, doc, []) === 'complete' ? 80 : 160, t = clock();
  if (now !== before) { before = now; since = t; tries++; }
  // Over a page of many colours scrolled fast it changes a few times a second at most.
  const calm = !scrolling || t - told_at > 350;
  if (calm && (t - since >= wait || tries > 6)) { told = now; told_at = t; before = ''; tries = 0; post(tag + now); return; }
  if (!scrolling || (calm && tries === 1)) later(ask, since + wait - t + 5);
};
const due = () => { frame(() => { later(() => { asked = false; look(); }, 0); }); };
const ask = () => {
  if (asked) return;
  asked = true;
  const wait = rested - clock();
  if (wait > 0) later(due, wait); else due();
};
// At most one look for a run of the same reason.
const slowly = (ms, what) => { let on = false; return () => { if (on) return; on = true; later(() => { on = false; (what || ask)(); }, ms); }; };
const soon = times => { for (let i = 0; i < times.length; i++) later(ask, times[i]); };

let scrolling = false, last = 0;
const scrolled = () => { ask(); if (clock() - last < 250) later(scrolled, 140); else { scrolling = false; later(ask, 90); later(ask, 420); } };
addEventListener('scroll', () => { last = clock(); if (!scrolling) { scrolling = true; ask(); later(scrolled, 120); } }, { capture: true, passive: true });

const changed = slowly(200), observer = new Watch(() => { changed(); });
const mind = () => {
  const b = apply(body, doc, []), h = apply(head, doc, []), r = apply(root, doc, []);
  if (b === held || !r) return;
  held = b;
  apply(watch, observer, [r, { attributes: true }]);
  if (b) apply(watch, observer, [b, { attributes: true }]);
  if (h) apply(watch, observer, [h, { childList: true, subtree: true, attributes: true, attributeFilter: ['content'] }]);
};
const loaded = () => { mind(); soon([0, 600, 2000, 4000]); };
if (apply(state, doc, []) === 'complete') loaded();
else {
  addEventListener('DOMContentLoaded', () => { mind(); soon([0, 300, 1000]); });
  addEventListener('load', loaded);
  try { new PerformanceObserver(() => { ask(); }).observe({ type: 'paint', buffered: true }); } catch (e) {}
}
addEventListener('pageshow', e => { if (apply(kept, e, [])) { told = ''; ask(); } });
let plays = false;
const videos = slowly(300, () => {
  const list = apply(all, doc, ['video']);
  let on = false;
  for (let i = 0; i < list.length && !on; i++) on = !apply(still, list[i], []) && apply(wide, list[i], []) >= 300;
  if (on !== plays) { plays = on; post(tag + (on ? 'V1' : 'V0')); }
});
if (!framed && still) for (const e of ['playing', 'pause', 'ended', 'emptied']) addEventListener(e, videos, true);
addEventListener('visibilitychange', ask, true);
addEventListener('fullscreenchange', slowly(200), true);
addEventListener('resize', slowly(200));
addEventListener('click', slowly(250), true);
addEventListener('click', slowly(1000), true);
const ended = e => { const t = apply(target, e, []); for (let i = 0; i < count; i++) if (seen[i] === t) { changed(); return; } };
addEventListener('transitionend', ended, true);
addEventListener('animationend', ended, true);
const turned = slowly(100);
try { media('(prefers-color-scheme: dark)').addEventListener('change', () => { true_name = null; turned(); }); } catch (e) {}
try { win.navigation.addEventListener('currententrychange', () => { true_name = null; mind(); soon([150, 700, 2000]); }); } catch (e) {}
})();)js";

// The script with its token; once: its answer is what it sees now, and it watches nothing.
inline std::wstring top_script(const std::wstring& nonce, bool once = false) {
    std::wstring s = TOP_SCRIPT;
    s.replace(s.find(L"TAG,"), 3, L"'" + std::wstring(TOP_PREFIX) + nonce + L":'");
    s.replace(s.find(L"ONCE;"), 4, once ? L"true" : L"false");
    return s;
}