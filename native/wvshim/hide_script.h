#pragma once
#include <string>
#include "page_script.h"

// "Hide this part" (wv_hide_rules, wv_view_hide_call): finds the parts of a page the user does not want to see, hides them before
// they are drawn, and lets the user choose one. It runs in a world of its own that the page's scripts cannot reach, from the start of
// each document of a site that has rules, and in no other but while a part is being chosen. A rule is made here and is the host's to
// keep: the host reads nothing in it.
//
// A part is known by signs, each with a weight (WEIGH), not by a selector: names are made anew with each build of a site, places
// change with each page, texts with each day. What a tool made is cut out of names (plain), numbers become '#'. A thing is the
// part when it has enough of the signs (score, r.t); in doubt nothing is hidden. What the page may not lose stays (tooMuch).
//
// The page sees that a part has the style "display: none !important", as if a script of its own had set it, and nothing else.
//
// goodnetHide.next() gives the host what there is to tell, as JSON: {"hidden":[ids]} the rules that hide something now, {"at":[boxes]}
// where the chosen part, or the one shown for a moment, is now, {"lost":true} the chosen one is gone. Boxes are [x, y, width, height]
// in pixels of the view. The other calls answer with JSON as the bar needs it (state).
inline const wchar_t* const HIDE_SCRIPT[] = {
LR"js((() => {
  'use strict';
  if (window !== top || globalThis.goodnetHide) return;

)js",
PAGE_NAMES,
LR"js(
  // ---- What there is in a part ----

)js",
PAGE_TAGS,
LR"js(
  const QUIET = /^(class|id|style|href|src|srcset|sizes|width|height|tabindex|hidden|open|value|checked|disabled|loading|lang|dir|d|viewbox|aria-hidden|aria-expanded|aria-selected|aria-busy|aria-labelledby|aria-describedby|aria-controls|aria-modal|title|alt|datetime|slot)$/;

  const attrs = (e) => {
    const out = [];
    for (const { name, value } of e.attributes) {
      if (QUIET.test(name) || name.startsWith('on') || /^(data-reactid|data-v-|_ng|js)/.test(name)) continue;
      const v = name === 'aria-label' ? soft(value, 60) : plain(value);
      out.push(v ? `${name}=${v}` : name);
    }
    return out;
  };

  // The title a part shows: its heading, its label, or all it says when that is little.
  const titleOf = (e) => {
    const h = e.matches(HEADS) ? e : e.querySelector(HEADS);
    let t = h ? soft(text(h)) : '';
    if (!t) t = soft(e.getAttribute('aria-label') || '');
    if (!t && e.getAttribute('aria-labelledby')) {
      const l = e.getRootNode().getElementById?.(e.getAttribute('aria-labelledby').split(' ')[0]);
      if (l) t = soft(text(l));
    }
    return t;
  };

  // The words a part begins with, when they are few and stand alone, and whether they are a link.
  const leadOf = (e) => {
    const walk = document.createTreeWalker(e, NodeFilter.SHOW_TEXT);
    for (let n = 0; n < 12 && walk.nextNode(); n++) {
      const p = walk.currentNode.parentElement;
      if (!p || /^(script|style|noscript|template)$/.test(tagOf(p))) continue;
      const t = soft(walk.currentNode.data, 100);
      if (t.replace(/[# ]/g, '').length < 3) continue;
      return [t.length <= 60 ? t : '', !!p.closest('a[href]') && e.contains(p.closest('a[href]'))];
    }
    return ['', false];
  };

  const link = (href) => {
    let u;
    try { u = new URL(href, location.href); } catch { return ''; }
    if (!/^https?:$/.test(u.protocol)) return '';
    const first = u.pathname.split('/').filter(Boolean)[0] || '';
    return (u.host === location.host ? '' : u.host.replace(/\d+/g, '#')) + '/' + (plain(first) || (first ? '*' : ''));
  };
  // What is built into a part, as short words.
  const FITTED = 'a[href],form,input,iframe,video,button,img[alt]';
  const fitting = (x, id) => {
    if (id) return x.id ? 'id:' + plain(x.id) : '';
    switch (tagOf(x)) {
      case 'a': { const l = link(x.getAttribute('href')); return l && l !== '/' ? 'a:' + l : ''; }
      case 'form': return x.getAttribute('action') ? 'form:' + link(x.getAttribute('action')) : 'form';
      case 'input': return /^(hidden|checkbox|radio)$/.test(x.type) ? '' : 'in:' + x.type + ':' + plain(x.name || '');
      case 'iframe': return 'frame:' + (link(x.src || '') || plain(x.id || x.name || '').split('-').slice(0, 3).join('-'));
      case 'video': return 'video';
      case 'button': { const t = soft(text(x), 40) || soft(x.getAttribute('aria-label') || '', 40); return t ? 'b:' + t : ''; }
      case 'img': { const t = soft(x.alt, 40); return t ? 'img:' + t : ''; }
    }
    return '';
  };
  const fittings = (e) => {
    const out = new Map();
    let n = 0;
    const add = (x) => { const f = fitting(x); if (f) out.set(f, (out.get(f) || 0) + 1); };
    if (e.matches(FITTED)) add(e);
    for (const x of e.querySelectorAll(FITTED)) {
      if (++n > 200) break;
      add(x);
    }
    n = 0;
    for (const x of e.querySelectorAll('[id]')) {
      if (++n > 40) break;
      const i = plain(x.id);
      if (i) out.set('id:' + i, 1);
    }
    return out;
  };

)js",
PAGE_PAID,
LR"js(
  const LAND = { aside: 1, main: 1, nav: 1, header: 1, footer: 1, article: 1, dialog: 1 };
  const landOf = (e) => {
    for (let p = up(e); p && p !== document.body; p = up(p)) {
      if (LAND[tagOf(p)]) return tagOf(p);
      const r = p.getAttribute('role');
      if (r && /^(main|navigation|complementary|banner|contentinfo|dialog)$/.test(r)) return r;
      const i = p.id && plain(p.id);
      if (i && i === p.id.toLowerCase()) return '#' + i;
    }
    return '';
  };
)js",
PAGE_OVER,
LR"js(
  const headUp = (e) => {
    const h = e.matches(HEADS) ? e : e.querySelector(HEADS);
    let n = 0;
    for (let p = h; p && p !== e; p = p.parentElement) n++;
    return h ? n : -1;
  };
  const kindOfPage = () => location.pathname.split('/').filter(Boolean).map((p, i) => (i ? '*' : plain(p) || '*')).join('/');
  // Where a part stands, for one that has nothing else: the kind of page and the way down from the last thing with a name.
  const spotOf = (e) => {
    const way = [];
    let p = e;
    for (; p && p !== document.body; p = p.parentElement) {
      const i = p !== e && p.id && plain(p.id);
      if (i && i === p.id.toLowerCase()) { way.push('#' + i); break; }
      let n = 1;
      for (let s = p.previousElementSibling; s; s = s.previousElementSibling) if (tagOf(s) === tagOf(p)) n++;
      way.push(tagOf(p) + n);
    }
    return kindOfPage() + ' ' + way.reverse().join('>');
  };

  // ---- Signs: what a part is known by, as [kind, value, weight] ----

  const WEIGH = { I: 4, i: 6, k: 3, c: 3, a: 3, n: 3, h: 5, w: 3, W: 5, b: 4.5, m: 5, f: 4, l: 1.2, p: 1.5, u: 0.8, s: 3, d: 0.6 };
  // An element in another of its kind that says the same (tables in tables): 1 the inner one, 2 the outer, 3 between.
  const twins = (e) => {
    const n = text(e).trim().length, near = (x) => x && text(x).trim().length < 1.05 * n + 2 && text(x).trim().length > 0.95 * n - 2;
    return String((near(e.parentElement?.closest(tagOf(e))) ? 1 : 0) + (near(e.querySelector(tagOf(e))) ? 2 : 0));
  };
  const holds = (e, [kind, v], seen) => {
    switch (kind) {
      case 'I': return e.id === v;
      case 'i': return !!e.id && plain(e.id) === v;
      case 'k': return e.classList.contains(v);
      case 'c': for (const c of e.classList) if (plain(c) === v) return true; return false;
      case 'a': return attrs(e).includes(v);
      case 'n': return tagOf(e) === v;
      case 'h': return titleOf(e) === v;
      case 'w': { const t = text(e); return t.length < 400 && soft(t, 140) === v; }
      case 'W': return soft(text(e), 140) === v;
      case 'b': return leadOf(e)[0] === v;
      case 'm': return paid(e);
      case 'f': seen.f ||= fittings(e); return seen.f.has(v);
      case 'l': return landOf(e) === v;
      case 'p': return over(e);
      case 'u': return headUp(e) === +v;
      case 's': return spotOf(e) === v;
      case 'd': return twins(e) === v;
    }
    return false;
  };
  const quote = (s) => '"' + s.replace(/["\\]/g, '\\$&') + '"';
  // A selector for the elements that may have the sign themselves; "" for one that is found from inside.
  const seek = (tag, [kind, v]) => {
    switch (kind) {
      case 'I': return `${tag}[id=${quote(v)}]`;
      case 'i': return `${tag}[id]`;
      case 'k': return `${tag}.${CSS.escape(v)}`;
      case 'c': { const long = v.split(/[-#]+/).sort((a, b) => b.length - a.length)[0]; return `${tag}[class*=${quote(long)} i]`; }
      case 'a': { const n = v.indexOf('='); return `${tag}[${CSS.escape(n < 0 ? v : v.slice(0, n))}]`; }
      case 'n': return tag;
    }
    return '';
  };

  // The parts of a list that are like this one: at least three with it, side by side.
  const kinOf = (e) => {
    let x = e;
    for (let n = 0; n < 4 && x && up(x); n++) {
      const mine = [...x.classList];
      const alike = [...(x.parentNode.children || [])].filter((s) => tagOf(s) === tagOf(x) &&
        (mine.length === 0 ? s.classList.length === 0 || s === x : mine.filter((c) => s.classList.contains(c)).length * 2 >= mine.length));
      if (alike.length >= 3) return { of: x, alike };
      if (x.parentElement?.childElementCount !== 1) return null;
      x = x.parentElement;
    }
    return null;
  };
  // Whether it is one of many things side by side, of which some have another name.
  const listed = (e) => {
    for (let x = e, n = 0; n < 4 && x.parentNode; n++) {
      const all = [...x.parentNode.children], most = {};
      for (const c of all) most[tagOf(c)] = (most[tagOf(c)] || 0) + 1;
      if (Object.entries(most).some(([t, k]) => k >= 3 && !/^(hr|br|script|style|link)$/.test(t))) return true;
      if (!x.parentElement || all.length !== 1) return false;
      x = x.parentElement;
    }
    return false;
  };

  const count = (root, e, sign) => {
    const tag = tagOf(e);
    let sel = seek(tag, sign), n = 0;
    const out = (x) => !e.contains(x) && !x.contains(e);
    if (sel) {
      for (const x of root.querySelectorAll(sel)) if (out(x) && holds(x, sign, {}) && ++n > 20) break;
    } else if (sign[0] === 'h') {
      for (const x of root.querySelectorAll(HEADS)) if (out(x) && soft(text(x)) === sign[1] && ++n > 20) break;
    } else if (sign[0] === 'f') {
      const id = sign[1].startsWith('id:');
      for (const x of root.querySelectorAll(id ? '[id]' : FITTED)) if (out(x) && fitting(x, id) === sign[1] && ++n > 20) break;
    } else if (sign[0] === 'b') {
      for (const x of root.querySelectorAll(tag)) if (out(x) && leadOf(x)[0] === sign[1] && ++n > 20) break;
    }
    return n;
  };
)js",
LR"js(
  const signsOf = (root, e) => {
    const like = kinOf(e), marked = paid(e) || (!!like && paid(like.of)), kin = like || (marked && listed(e)), lead = leadOf(e);
    // One entry of a list, known by what it says; a part with a label of its own among them ("People you may know") is none.
    const head = e.matches(HEADS) ? e : e.querySelector(HEADS), linked = head && (head.closest('a[href]') || head.querySelector('a[href]'));
    const entry = !!kin && !marked && (head ? !!linked : lead[1] || !lead[0]);
    const list = [];
    const best = (kind, values, most, less = 1) => {
      const got = [...new Set(values)].map((v) => { const s = [kind, v]; return [s, 1 / (1 + count(root, e, s))]; }).sort((a, b) => b[1] - a[1]).slice(0, most);
      got.forEach(([[k, v], rare], i) => list.push([k, v, +(WEIGH[k] * less * rare / 2 ** i).toFixed(2)]));
    };
    if (e.id) {
      const p = plain(e.id);
      if (p !== e.id.toLowerCase() && !(kin && marked)) best('I', [e.id], 1);
      if (p) best('i', [p], 1);
    }
    const names = [...e.classList];
    best('c', names.map(plain).filter(Boolean), 3);
    best('k', names.filter((c) => plain(c) !== c.toLowerCase().replace(/[_:./|]+/g, '-')), 2);
    best('a', attrs(e).filter((a) => a.length < 100), 3);
    if (tagOf(e).includes('-')) best('n', [tagOf(e)], 1);
    let title = titleOf(e);
    const all = text(e);
    if (kin && marked) {
      // One of the paid entries of a list: all of them are meant, whatever they sell today.
      title = '';
      list.push(['m', '', WEIGH.m]);
    } else {
      if (title) best('h', [title], 1);
      else if (lead[0] && !entry) best('b', [lead[0]], 1, lead[0].split(' ').length > 4 || soft(document.title).includes(lead[0]) ? 0.45 : 1);
      if (entry) best('W', [soft(all, 140)], 1);
      else if (!title && all.length < 400 && soft(all, 140).length > 2) list.push(['w', soft(all, 140), soft(all, 140).split(' ').length > 9 || soft(document.title).includes(lead[0]) ? 1.2 : WEIGH.w]);
      if (marked) list.push(['m', '', 2]);
    }
    const fits = [...fittings(e)].filter(([f]) => !(kin && marked && /^(a|img):/.test(f)));
    if (entry) {
      // The address of this one entry.
      for (const x of e.querySelectorAll('a[href]')) {
        const u = new URL(x.href, location.href);
        if (u.pathname.length > 12) { list.push(['o', u.pathname.slice(0, 200), 3]); break; }
      }
    }
    const share = Math.min(fits.length, 5), label = !!title || (!!lead[0] && lead[0].split(' ').length < 5);
    fits.map(([f]) => [f, 1 / (1 + count(root, e, ['f', f]))]).sort((a, b) => b[1] - a[1]).slice(0, 5)
      .forEach(([f, rare]) => list.push(['f', f, +((label ? 3 : WEIGH.f) * rare / share).toFixed(2)]));
    const l = landOf(e);
    if (l) list.push(['l', l, WEIGH.l]);
    if (over(e)) list.push(['p', '', WEIGH.p]);
    if (twins(e) !== '0') list.push(['d', twins(e), WEIGH.d]);
    if (title && headUp(e) >= 0) list.push(['u', String(headUp(e)), WEIGH.u]);
    return { list: list.filter((s) => s[2] >= 0.05), title, kin: !!kin, marked, entry };
  };

  const ownAddress = (e, v) => [...e.querySelectorAll('a[href]')].some((a) => { try { return new URL(a.href).pathname.slice(0, 200) === v; } catch { return false; } });

  // How much of what a part is known by the element has, 0 for one it cannot be.
  const score = (r, e) => {
    if (tagOf(e) !== r.tag) return 0;
    const all = text(e).length;
    if (all > 6 * r.len + 600) return 0;
    let sum = 0, named = false;
    const seen = {};
    for (const s of r.s) {
      const has = s[0] === 'o' ? ownAddress(e, s[1]) : holds(e, s, seen);
      if (has) {
        sum += s[2];
        if ((s[0] === 'i' || s[0] === 'I' || s[0] === 'p') && s[2] >= 1.5) named = true;
      } else if (s[0] === 'm' && r.paid) return 0;
    }
    if (r.title && !named) {
      const t = titleOf(e);
      if (t && t !== r.title) return 0;
    }
    if (e.querySelectorAll(HEADS).length > 2 * r.heads + 2) return 0;
    return sum;
  };

  // ---- What must stay ----

  const DIALOG = 'dialog,[role="dialog"],[role="alertdialog"],[aria-modal="true"]';
  const lies = (e) => over(e) || e.matches(DIALOG) || !!e.querySelector(':scope > dialog');
  const long = (e) => text(e).replace(/\s+/g, ' ').trim().length;
  const bare = (e) => { let n = long(e); for (const x of gone.keys()) if (e.contains(x)) n -= long(x); return n < 3 && [...e.querySelectorAll(MEDIA)].every((m) => [...gone.keys()].some((x) => x.contains(m))); };
  const MEDIA = 'img,video,iframe,canvas,picture';
  let whole = 0, wholeAt = -1e9;
  const pageText = () => {
    if (performance.now() - wholeAt < 400) return whole;
    whole = 0;
    const walk = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
    while (walk.nextNode()) if (!/^(script|style|noscript|template)$/.test(walk.currentNode.parentElement?.localName || '')) whole += walk.currentNode.data.trim().length;
    wholeAt = performance.now();
    return whole;
  };
  // Whether the page would be gone with it. A sheet over the page is large and may go, if there is a page behind it. As long as
  // the page comes in only what is sure already.
  const tooMuch = (e) => {
    const b = document.body, MAIN = 'main,[role="main"]', SIDE = 'aside,[role="complementary"],footer,nav';
    if (!b || e === document.documentElement || e.contains(b) || (!b.contains(e) && !(e.getRootNode() instanceof ShadowRoot))) return true;
    const loading = document.readyState === 'loading', inside = loading ? 0 : long(e), things = (x) => x.querySelectorAll(MEDIA).length;
    if (lies(e)) return !loading && pageText() - inside < 60 && things(document) - things(e) < 3;
    if (e.matches(MAIN) || e.querySelector(MAIN)) return true;
    if (loading) return false;
    const main = document.querySelector(MAIN);
    if (main?.contains(e) && inside && long(main) - inside < 60 && things(main) === things(e)) return true;
    const h = [...document.querySelectorAll('h1')].filter((x) => e.contains(x) || x.getClientRects().length);
    if (h.length && h.every((x) => e.contains(x)) && !e.closest(SIDE)) return true;
    if (pageText() > 400 && inside > 0.6 * pageText()) return true;
    const r = e.getBoundingClientRect(), w = Math.min(r.right, innerWidth) - Math.max(r.left, 0), v = Math.min(r.bottom, innerHeight) - Math.max(r.top, 0);
    return w > 0 && v > 0 && w * v > 0.75 * innerWidth * innerHeight && r.height * r.width > 0.6 * document.documentElement.scrollHeight * innerWidth;
  };

  // ---- Rules at work ----

  let rules = [], peeked = 0;
  // element -> what it was, and why it is gone. held: what was playing in it.
  const gone = new Map();
  // Found, and left as the page would be gone with it: looked at again as the page grows.
  const spared = new Map();
  const HEARD = { attributes: true, attributeFilter: ['style', 'open'] };
  const again = new MutationObserver((list) => { for (const m of list) cover(m.target); });
  const cover = (e) => {
    const g = gone.get(e);
    if (!g || g.off || g.rule.id === peeked) return;
    // The page behind a dialog the engine holds in front stays dead as long as that is up.
    if (tagOf(e) === 'dialog' && e.matches(':modal')) e.close();
    if (e.style.getPropertyValue('display') === 'none' && e.style.getPropertyPriority('display') === 'important') return;
    const now = performance.now();
    if (now - g.at > 1000) { g.at = now; g.times = 0; }
    // A page that brings it back each time at once would hang with this: it wins.
    if (++g.times > 25) { g.off = true; return; }
    e.style.setProperty('display', 'none', 'important');
  };
  const hide = (e, rule, sheet, early) => {
    const was = gone.get(e);
    if (was) { was.rule = rule; return; }
    const g = { rule, sheet, early, value: e.style.getPropertyValue('display'), priority: e.style.getPropertyPriority('display'), times: 0, at: 0, off: false, held: new Set() };
    const still = (m) => { if (!m.paused) { m.pause(); g.held.add(m); } };
    g.play = (ev) => { if (gone.get(e) === g && g.rule.id !== peeked) still(ev.target); };
    gone.set(e, g);
    if (e.matches('video,audio')) still(e);
    for (const m of e.querySelectorAll('video,audio')) still(m);
    for (const d of e.querySelectorAll('dialog')) if (d.matches(':modal')) d.close();
    e.addEventListener('play', g.play, true);
    cover(e);
    again.observe(e, HEARD);
  };
  const uncover = (e, g) => {
    if (g.value) e.style.setProperty('display', g.value, g.priority); else e.style.removeProperty('display');
    if (!e.getAttribute('style')) e.removeAttribute('style');
  };
  const show = (e) => {
    const g = gone.get(e);
    if (!g) return;
    gone.delete(e);
    e.removeEventListener('play', g.play, true);
    again.disconnect();
    for (const x of gone.keys()) again.observe(x, HEARD);
    uncover(e, g);
    for (const m of g.held) m.play().catch(() => {});
  };

  // A dialog that is hidden leaves its sheet over the page, and the page held still. The sheet goes with it, and the page can be
  // scrolled and used again.
  const freed = new Map();
  const put = (e, name, value) => {
    const was = freed.get(e) || {};
    if (!(name in was)) was[name] = [e.style.getPropertyValue(name), e.style.getPropertyPriority(name)];
    freed.set(e, was);
    e.style.setProperty(name, value, 'important');
  };
  const sheets = () => {
    const out = [], full = innerWidth * innerHeight, tops = [];
    for (const x of [0.03, 0.27, 0.5, 0.73, 0.97]) for (const y of [0.04, 0.3, 0.5, 0.7, 0.96]) tops.push(deepest(x * innerWidth, y * innerHeight));
    for (const top of new Set(tops)) {
      if (!top || gone.has(top) || top === document.body || top === document.documentElement) continue;
      const r = top.getBoundingClientRect(), s = getComputedStyle(top);
      if (/^(fixed|absolute)$/.test(s.position) && r.width * r.height > 0.85 * full && !top.matches(MEDIA) && bare(top)) out.push(top);
      // Another dialog is up, and has its sheet.
      else if (top.closest(DIALOG) && !gone.has(top.closest(DIALOG))) return [];
    }
    return out;
  };
  const free = () => {
    const by = [...gone].find(([e, g]) => g.rule.lies && !g.sheet && !g.off && g.rule.id !== peeked && e.isConnected);
    if (!by || !document.body) return bind();
    for (const e of sheets()) hide(e, by[1].rule, true);
    const root = document.documentElement, body = document.body;
    const stopped = (e) => /hidden|clip/.test(getComputedStyle(e).overflowY);
    if (getComputedStyle(body).position === 'fixed') {
      const y = -parseFloat(getComputedStyle(body).top) || 0;
      put(body, 'position', 'static');
      if (y > 0) scrollTo({ top: y, behavior: 'instant' });
    }
    if ((stopped(root) || stopped(body)) && Math.max(body.scrollHeight, root.scrollHeight) > innerHeight + 4) {
      if (stopped(root)) put(root, 'overflow', 'auto');
      if (stopped(body)) put(body, 'overflow', 'visible');
    }
    for (const p of [body, ...body.children]) for (const e of p.children) {
      if (gone.has(e) || (!e.inert && e.getAttribute('aria-hidden') !== 'true') || long(e) < 200) continue;
      const was = freed.get(e) || {};
      if (e.inert) { was.inert = true; e.inert = false; }
      if (e.getAttribute('aria-hidden') === 'true') { was.quiet = true; e.removeAttribute('aria-hidden'); }
      freed.set(e, was);
    }
    locks.observe(root, { attributes: true, attributeFilter: ['class', 'style'] });
    locks.observe(body, { attributes: true, attributeFilter: ['class', 'style'] });
  };
  let freeing = 0;
  const locks = new MutationObserver(() => { if (!freeing) freeing = requestAnimationFrame(() => { freeing = 0; free(); }); });
  // As the page had it.
  const bind = () => {
    if (!freed.size) return;
    locks.disconnect();
    for (const [e, was] of freed) {
      for (const [name, v] of Object.entries(was)) {
        if (name === 'inert') e.inert = true;
        else if (name === 'quiet') e.setAttribute('aria-hidden', 'true');
        else if (v[0]) e.style.setProperty(name, v[0], v[1]);
        else e.style.removeProperty(name);
      }
      if (e.getAttribute('style') === '') e.removeAttribute('style');
    }
    freed.clear();
  };
)js",
LR"js(
  const ready = (r) => {
    const of = (kind) => r.s.filter((x) => x[0] === kind).map((x) => x[1]);
    r.fits = new Set(of('f'));
    r.lead = of('b')[0] || '';
    r.goes = of('o')[0] || '';
    r.spot = of('s')[0] || '';
    r.inner = [r.title && HEADS, r.fits.size && FITTED, [...r.fits].some((x) => x.startsWith('id:')) && '[id]', r.goes && 'a[href]'].filter(Boolean);
    r.own = [...new Set(r.s.map((x) => seek(r.tag, x)).filter(Boolean))];
    if (!r.own.length && !r.inner.length && !r.lead && !r.spot) r.own = [r.tag];
    r.owns = r.own.join(',') || ':not(*)';
    r.all = r.s.reduce((n, x) => n + x[2], 0);
    return r;
  };
  const atSpot = (v) => {
    const [way, down] = [v.slice(0, v.indexOf(' ')), v.slice(v.indexOf(' ') + 1)];
    if (way !== kindOfPage()) return null;
    let e = document.body;
    for (const part of down.split('>')) {
      if (!e) return null;
      if (part[0] === '#') { e = [...document.querySelectorAll('[id]')].find((x) => '#' + plain(x.id) === part); continue; }
      const [, tag, n] = /^(.*?)(\d+)$/.exec(part) || [];
      e = [...e.children].filter((c) => tagOf(c) === tag)[n - 1];
    }
    return e;
  };
  const each = function* (node, sel) {
    if (node.nodeType === 1 && node.matches(sel)) yield node;
    if (node.querySelectorAll) yield* node.querySelectorAll(sel);
  };
  // The elements in these nodes, and around them, that each of the rules may mean.
  const maybe = (rs, nodes) => {
    const out = new Map(rs.map((r) => [r, new Set()]));
    const own = [...new Set(rs.flatMap((r) => r.own))].join(','), inner = [...new Set(rs.flatMap((r) => r.inner))].join(',');
    const leads = rs.filter((r) => r.lead), first = new Set(leads.map((r) => r.lead[0]));
    const mine = (x) => { for (const r of rs) if (x.matches(r.owns)) out.get(r).add(x); };
    const climb = (r, x) => { for (let p = x, n = 0; p && n < 14; p = p.parentElement, n++) if (tagOf(p) === r.tag) out.get(r).add(p); };
    const inside = (x) => {
      const h = x.matches(HEADS) ? soft(text(x)) : '', f = x.matches(FITTED) ? fitting(x) : '', i = x.id ? fitting(x, true) : '', a = tagOf(x) === 'a' && x.pathname ? x.pathname.slice(0, 200) : '';
      for (const r of rs) if ((h && h === r.title) || (f && r.fits.has(f)) || (i && r.fits.has(i)) || (a && a === r.goes)) climb(r, x);
    };
    const seen = new Set();
    for (const node of nodes) {
      const e = node.nodeType === 1;
      if (e && own && node.matches(own)) mine(node);
      if (e && inner && node.matches(inner)) inside(node);
      if (!e || node.firstElementChild) {
        if (own) for (const x of node.querySelectorAll(own)) mine(x);
        if (inner) for (const x of node.querySelectorAll(inner)) inside(x);
      }
      if (leads.length) {
        const walk = document.createTreeWalker(node, NodeFilter.SHOW_TEXT);
        while (walk.nextNode()) {
          const t = walk.currentNode.data.trim();
          if (!t || t.length > 90 || !(first.has(t[0].toLowerCase()) || /^[^\p{L}]/u.test(t))) continue;
          const l = soft(t, 100);
          for (const r of leads) if (r.lead === l) climb(r, walk.currentNode.parentElement);
        }
      }
      for (let p = node.parentElement, n = 0; p && n < 10 && !seen.has(p); p = p.parentElement, n++) {
        seen.add(p);
        const g = gone.get(p);
        if (g) out.get(g.rule)?.add(p);
        if (own && p.matches(own)) mine(p);
      }
    }
    for (const r of rs) if (r.spot) { const e = atSpot(r.spot); if (e) out.get(r).add(e); }
    return out;
  };
  // Whether the page still comes in and this is where: what is in it is not all there.
  const comes = (e) => {
    if (document.readyState !== 'loading') return false;
    for (let p = e; p && p !== document.body; p = p.parentElement) if (p.nextSibling) return false;
    return true;
  };
  const judge = (r, all) => {
    const got = [];
    for (const e of all) {
      const n = score(r, e), g = gone.get(e);
      if (n >= r.t) { got.push([e, n]); if (g?.rule === r) g.early = false; }
      // Half of it is there and looks like it: nothing is drawn of it until the rest is.
      else if (!g && n >= 0.3 * r.all && comes(e)) hide(e, r, false, true);
      else if (g?.early && comes(e)) continue;
      // A page that uses its element for something else now.
      else if (g?.rule === r && !g.sheet && (g.early || n < 0.8 * r.t)) show(e);
    }
    // Of boxes in each other the one most like it.
    return got.filter(([e, n]) => !got.some(([x, m]) => x !== e && (x.contains(e) ? m > n : e.contains(x) && m >= n))).map(([e]) => e);
  };
  const find = (r, nodes) => judge(r, maybe([r], nodes).get(r));

  // The tags of the hosts around a tree, from outside in; "" for the page's own.
  const pathOf = (root) => {
    const way = [];
    for (let r = root; r instanceof ShadowRoot; r = r.host.getRootNode()) way.unshift(tagOf(r.host));
    return way.join('>');
  };
  const LOOK = { childList: true, subtree: true, characterData: true };
  const roots = new WeakSet(), waits = new Map();
  let polls = 0;
  const poll = () => {
    polls = 0;
    const now = performance.now();
    for (const [host, until] of waits) if (host.shadowRoot || now > until || !host.isConnected) { waits.delete(host); if (host.shadowRoot && host.isConnected) enter(host); }
    if (waits.size) polls = requestAnimationFrame(poll);
  };
  const enter = (host) => {
    const r = host.shadowRoot;
    // A host has its tree when its script has run.
    if (!r) { if (!waits.has(host)) waits.set(host, performance.now() + 10000); polls ||= requestAnimationFrame(poll); return; }
    if (roots.has(r)) return;
    roots.add(r);
    watch.observe(r, LOOK);
    apply([r]);
  };

  const take = (e, r) => { if (gone.has(e)) return; if (tooMuch(e)) spared.set(e, r); else { spared.delete(e); hide(e, r); } };
  // So many of a thing that was one: the site means something else by its names now.
  const found = (r, got) => { if (r.paid || got.length <= Math.max(6, 4 * r.like)) for (const e of got) take(e, r); };
  const apply = (nodes) => {
    const trees = new Map();
    for (const n of nodes) { const p = pathOf(n.getRootNode()); if (trees.has(p)) trees.get(p).push(n); else trees.set(p, [n]); }
    for (const [p, list] of trees) {
      const rs = rules.filter((r) => r.in === p);
      if (!rs.length) continue;
      for (const [e, g] of gone) if (g.early) list.push(e);
      for (const [r, all] of maybe(rs, list)) if (all.size) found(r, judge(r, all));
    }
    for (const r of rules) {
      for (const [p, list] of trees) {
        if (r.in === p || (p && !r.in.startsWith(p + '>'))) continue;
        const host = r.in.slice(p ? p.length + 1 : 0).split('>')[0];
        for (const n of list) for (const h of each(n, host)) enter(h);
      }
    }
    for (const [e, r] of spared) if (!e.isConnected || !rules.includes(r)) spared.delete(e); else take(e, r);
    settle();
  };
  let told = '';
  // Tells which rules hide something now.
  const settle = () => {
    const have = new Set();
    let held = freed.size > 0;
    for (const [e, g] of gone) {
      if (!e.isConnected) { gone.delete(e); continue; }
      if (g.off) continue;
      if (!g.sheet && !g.early) have.add(g.rule.id);
      if (g.rule.lies) held = true;
    }
    if (held) free();
    const now = JSON.stringify([...have].sort((a, b) => a - b));
    if (now !== told) { told = now; tell('{"hidden":' + now + '}'); }
  };
  const watch = new MutationObserver((list) => {
    const nodes = new Set();
    let left = false;
    for (const m of list) {
      if (m.type === 'characterData') { const h = m.target.parentElement?.closest(HEADS); if (h) nodes.add(h); continue; }
      for (const n of m.addedNodes) if (n.nodeType === 1) nodes.add(n); else if (n.nodeType === 3 && m.target.nodeType === 1 && n.data.trim()) nodes.add(m.target);
      left ||= m.removedNodes.length > 0;
    }
    const here = [...nodes].filter((n) => n.isConnected);
    if (here.length) apply(here); else if (left && gone.size) settle();
  });
  // The page is whole: what was hidden as it came in may be more than was seen then.
  document.addEventListener('DOMContentLoaded', () => { for (const [e, g] of [...gone]) if (g.early && score(g.rule, e) < g.rule.t) show(e); else { g.early = false; if (!g.sheet && tooMuch(e)) { show(e); spared.set(e, g.rule); } } if (rules.length) apply([]); });

  const setRules = (list) => {
    const old = new Map(rules.map((r) => [r.id, r]));
    rules = list.map((r) => old.get(r.id) || ready(r));
    for (const [e, g] of [...gone]) if (!rules.includes(g.rule)) show(e);
    if (rules.length) { watch.observe(document, LOOK); apply([document]); } else { watch.disconnect(); spared.clear(); settle(); }
  };

  // ---- Making a rule ----

  const make = (e) => {
    const root = e.getRootNode();
    const { list, title, kin, marked, entry } = signsOf(root, e);
    const r = { tag: tagOf(e), in: pathOf(root), s: list, title, paid: kin && marked, lies: lies(e), heads: e.querySelectorAll(HEADS).length, len: text(e).length, t: 0, like: 1 };
    const sum = (test) => r.s.reduce((n, x) => n + (test(x) ? x[2] : 0), 0);
    if (sum(() => true) < 4) r.s.push(['s', spotOf(e), WEIGH.s]);
    ready(r);
    const own = sum(() => true);
    let rival = 0;
    for (const x of maybe([r], [root]).get(r)) if (x !== e && !x.contains(e) && !e.contains(x)) { const n = score(r, x); if (n < 0.95 * own && n > rival) rival = n; }
    // Names of one build are gone with the next: what is left must do, and they alone must not.
    const passing = sum((x) => x[0] === 'k' || x[0] === 'I'), lasting = own - passing;
    const least = entry ? 0.72 * own : lasting >= 4 ? Math.max(0.55 * lasting, 1.1 * passing) : 0.5 * own;
    r.t = Math.min(0.95 * own, Math.max(least, rival + 0.35 * (own - rival)));
    if (r.paid) r.t = Math.min(own, WEIGH.m + 0.4 * (lasting - WEIGH.m));
    r.t = +(r.t - 0.005).toFixed(2);
    const got = find(r, [root]);
    r.like = got.length;
    return got.includes(e) ? r : null;
  };
  const clean = (r) => ({ id: r.id, tag: r.tag, in: r.in, s: r.s, t: r.t, title: r.title, paid: r.paid, lies: r.lies, heads: r.heads, len: r.len, like: r.like });

  // ---- Choosing a part ----
)js",
PAGE_BOXES,
LR"js(
  const LOOKS = 8;
  const alike = (a, b) => a.every((v, i) => Math.abs(v - b[i]) < LOOKS);
  const wide = (b) => (b[2] - b[0]) * (b[3] - b[1]);
  // The boxes around an element, from the smallest: of those that look the same the outermost. The first that is too much is the last.
  const stepsOf = (start) => {
    const out = [], left = { n: 6000 };
    for (let e = start; e && e !== document.body && e !== document.documentElement; e = up(e)) {
      if (/^(tbody|thead|tfoot|colgroup|slot)$/.test(tagOf(e))) continue;
      const box = boxOf(e, left);
      if (!box) continue;
      const much = tooMuch(e), last = out[out.length - 1];
      if (last && alike(last.first, box)) { if (!much) { last.e = e; last.box = box; } continue; }
      if (last && wide(box) < wide(last.box)) continue;
      out.push({ e, box, first: box, much });
      if (much) break;
    }
    return out;
  };
  const small = (e) => {
    const inner = e.closest('svg');
    let p = inner || e;
    while (p && up(p) && getComputedStyle(p).display.startsWith('inline') && !p.matches('img,video,iframe,button,input,canvas,svg')) p = up(p);
    return p;
  };
  // Which of the steps a person most likely means by a press in it.
  const likely = (steps) => {
    let best = 0, most = -1e9, boxed = false;
    const view = innerWidth * innerHeight;
    steps.forEach(({ e, box, much }, i) => {
      if (much) return;
      const w = box[2] - box[0], h = box[3] - box[1], s = getComputedStyle(e), kin = kinOf(e);
      let n = 0;
      if (/^(fixed|sticky)$/.test(s.position) || e.matches(DIALOG)) n += 8 + i / 100;
      if (/^(section|article|aside|dialog|li|iframe|form|video|nav|table)$/.test(tagOf(e)) || /^(complementary|region|navigation)$/.test(e.getAttribute('role') || '') || (tagOf(e).includes('-') && w > 120 && h > 60)) n += 3;
      if (tagOf(e) === 'iframe') n += 3;
      const heads = e.querySelectorAll(HEADS), lead = leadOf(e)[0];
      if (w > 120 && h > 50) n += lead || (heads[0] && soft(text(e), 60).startsWith(soft(text(heads[0]), 40))) ? 2 : heads.length ? 0.5 : 0;
      n -= Math.min(4, 1.5 * Math.max(0, heads.length - 1));
      if (e.matches('h1,h2,h3,h4,h5,h6,p,span,ul,ol,button,input,a,tr,td') || e.closest('h1,h2,h3,h4,h5,h6')) n -= 3;
      const ground = paints(e, s) && !e.matches('img,button,input');
      if (ground) n += 2;
      // What only holds a box a person sees, and others beside it, is none itself.
      if (boxed) n -= ground ? 1.5 : 3;
      if (ground && w > 120 && h > 60 && lead) boxed = true;
      if (kin && kin.of === e && w > 100 && h > 60) n += 3;
      if (paid(e) && listed(e)) n += 2;
      if (e.id && plain(e.id)) n += 1;
      if (e.querySelector('form,iframe,video') || e.querySelectorAll('a[href]').length > 2) n += 1;
      if (w < 60 || h < 30) n -= 3;
      if (!lies(e) && w * h > 0.45 * view) n -= 5;
      n -= 0.4 * i;
      if (n > most) { most = n; best = i; }
    });
    return best;
  };

  let now = null, follows = 0, last = '';
)js",
PAGE_PIXELS,
LR"js(
  const at = () => {
    const s = now.steps[now.i];
    s.rule ??= s.much ? false : make(s.e) || false;
    const others = s.rule ? find(s.rule, [s.e.getRootNode()]).filter((x) => x !== s.e).slice(0, 40) : [];
    return { boxes: [s.e, ...others].map((x) => boxOf(x, { n: 3000 })).filter(Boolean).map(px), s, like: others.length + 1 };
  };
  const state = () => {
    if (!now) return '{}';
    const { boxes, s, like } = at();
    last = JSON.stringify(boxes);
    return JSON.stringify({ at: boxes, less: now.i > 0 || !!under(s.e), more: now.i < now.steps.length - 1, no: s.much ? 'most' : s.rule ? '' : 'not', like, name: nameOf(s.e, s.rule) });
  };
  // The largest smaller box in an element.
  const under = (e) => {
    let got = null;
    const mine = boxOf(e, { n: 3000 });
    const look = (p, deep) => {
      for (const c of (p.shadowRoot || p).children) {
        if (getComputedStyle(c).display.startsWith('inline') && !c.matches('img,video,iframe,button,input')) continue;
        const b = boxOf(c, { n: 1000 });
        if (!b || b[2] - b[0] < 24 || b[3] - b[1] < 16) continue;
        if (mine && alike(b, mine) && deep < 8) look(c, deep + 1);
        else if (!got || wide(b) > wide(got.b)) got = { e: c, b };
      }
    };
    if (mine) look(e, 0);
    return got && got.e;
  };
  const follow = () => {
    if (!now) return;
    follows = requestAnimationFrame(follow);
    if (!now.steps[now.i].e.isConnected) { end(); tell('{"lost":true}'); return; }
    if (now.steps[now.i].rule === undefined) return;
    const boxes = at().boxes, s = JSON.stringify(boxes);
    if (s !== last) { last = s; tell('{"at":' + s + '}', true); }
  };
  const begin = (e) => {
    const steps = e ? stepsOf(small(e)) : [];
    if (!steps.length) return '{}';
    now = { steps, i: likely(steps) };
    if (!follows) follows = requestAnimationFrame(follow);
    return state();
  };
  // Pixels of the view, or below 0 for the thing that has the keys, else the middle.
  const pick = (x, y) => {
    const v = visualViewport, k = devicePixelRatio * v.scale;
    let e = null;
    if (x >= 0) e = deepest(x / k + v.offsetLeft, y / k + v.offsetTop);
    else if (document.activeElement && document.activeElement !== document.body) e = document.activeElement;
    return begin(e || deepest(innerWidth / 2, innerHeight / 2));
  };
  const step = (d) => {
    if (!now) return '{}';
    if (d < 0 && now.i === 0) { const e = under(now.steps[0].e); if (e) { const s = stepsOf(e); if (s.length) now.steps = s; } } else now.i = Math.max(0, Math.min(now.steps.length - 1, now.i + d));
    return state();
  };
  // The part before or after this one.
  const turn = (d) => {
    if (!now) return '{}';
    for (let e = now.steps[now.i].e; e && e !== document.body; e = up(e)) {
      for (let s = d > 0 ? e.nextElementSibling : e.previousElementSibling; s; s = d > 0 ? s.nextElementSibling : s.previousElementSibling) {
        const b = boxOf(s, { n: 1000 });
        if (!b || b[2] - b[0] < 40 || b[3] - b[1] < 16) continue;
        let x = s;
        // Into a wrapper that is too much by itself.
        for (let n = 0; n < 12 && tooMuch(x); n++) { const i = under(x); if (!i) break; x = i; }
        const steps = stepsOf(x);
        if (!steps.length || steps[0].much) continue;
        now = { steps, i: 0 };
        const r = steps[0].box;
        if (r[1] < 0 || r[3] > innerHeight) x.scrollIntoView({ block: r[3] - r[1] > innerHeight ? 'start' : 'nearest', behavior: 'instant' });
        return state();
      }
    }
    return state();
  };
  const end = () => { now = null; last = ''; cancelAnimationFrame(follows); follows = 0; };

  const KINDS = { iframe: 'Frame', img: 'Picture', picture: 'Picture', video: 'Video', form: 'Form', dialog: 'Dialog', nav: 'Menu', table: 'Table' };
  const nameOf = (e, r) => {
    const cut = (s) => s.replace(/\s+/g, ' ').trim().slice(0, 80);
    if (r?.paid) return 'Sponsored';
    const label = cut(e.getAttribute('aria-label') || '');
    if (label) return label;
    // The first words in it, whole when they are a heading's.
    const walk = document.createTreeWalker(e, NodeFilter.SHOW_TEXT);
    for (let n = 0; n < 40 && walk.nextNode(); n++) {
      const p = walk.currentNode.parentElement;
      if (/^(script|style|noscript|template)$/.test(p?.localName || '') || !/\p{L}{2}/u.test(walk.currentNode.data)) continue;
      return cut(text(p.closest(HEADS) || walk.currentNode)) || cut(walk.currentNode.data);
    }
    const only = e.matches(Object.keys(KINDS).join()) ? e : e.querySelector('iframe,video,img,form');
    return only ? KINDS[tagOf(only)] || '' : '';
  };
  // The rule for the part that is chosen, for goodnet to keep; the part goes when goodnet gives it back with the others.
  const keep = () => {
    if (!now) return '';
    const { rule, e } = now.steps[now.i];
    if (!rule) return '';
    const name = nameOf(e, rule);
    end();
    return JSON.stringify({ name, rule: clean(rule) });
  };

  // Shows what a rule hides for as long as the user points at its line, where it is; 0 ends it.
  let from = null;
  const peek = (id) => {
    if (id === peeked) return;
    peeked = id;
    for (const [e, g] of gone) if (g.rule.id === id) uncover(e, g); else cover(e);
    cancelAnimationFrame(follows);
    follows = 0;
    last = '';
    const mine = [...gone].filter(([, g]) => g.rule.id === id && !g.sheet).map(([e]) => e);
    if (!id || !mine.length) {
      if (from) { scrollTo({ left: from[0], top: from[1], behavior: 'instant' }); from = null; }
      settle();
      return;
    }
    from ||= [scrollX, scrollY];
    const r = mine[0].getBoundingClientRect();
    if (r.top < 0 || r.bottom > innerHeight) mine[0].scrollIntoView({ block: 'center', behavior: 'instant' });
    const run = () => {
      follows = requestAnimationFrame(run);
      const s = JSON.stringify(mine.map((e) => boxOf(e, { n: 3000 })).filter(Boolean).map(px));
      if (s !== last) { last = s; tell('{"at":' + s + '}', true); }
    };
    run();
  };

  // ---- Speaking with goodnet ----

)js",
PAGE_SPEAKS,
LR"js(
  globalThis.goodnetHide = Object.freeze({ rules: setRules, pick, step, turn, end, keep, peek, next, state });
})();)js"};
