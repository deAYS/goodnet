#pragma once

// The part of the page script (busy_script) that tells goodnet which field the user went into and which name a sign-in was sent with
// (src/tabs/sign_in). Not in the pages of a private window or of an agent. It adds no listener when a page begins: `names` is called by
// those that are there, for a press and for typing. Once the user is in a field for a name or a password, that document gets the
// others (begin). Every function and getter is taken before a script of the page runs, so the page does not notice. No password is
// ever told: what is in such a field is only compared with the name, here.
//
// A word is `tag` + 'n' + a letter + its parts, a line each:
//   i the user is in a field for a name: turn, x, y, width, height (CSS px of the document), devicePixelRatio, where the mouse was
//     pressed (x, y; -1 for a key), 1 where the engine has filled in a password, what is in the field
//   t it has other text: turn, the text        l it was left, or it moved: turn        o the user is in another field for text
//   f a sign-in was sent: document, password field, name field (hashes of their names; 0 none, 1 no name), the name
//   s the first of two steps was sent: the name        a the user goes on in the same form, so what was sent came to nothing
//   e Enter on the lit row of the list: turn
//   k the answer to a look: its number, document, 1 the same password field is there, 2 the same field for the name, 0 neither
// The host says 'k' + number, password field, name field; 'u' + 1 as a row of its list is lit, 0 as none is; and 'f' + turn, name: that
// one is filled in as if it was typed (told). The page hears none of it (ear in wvshim.cpp).
const wchar_t NAMES_SCRIPT[] = LR"js(
 try {
  const Input = HTMLInputElement, El = Element, abs = Math.abs, isA = Function.prototype[Symbol.hasInstance], typeOf = getter('Event', 'type');
  const attr = Element.prototype.getAttribute, boxOf = Element.prototype.getBoundingClientRect, canSee = Element.prototype.checkVisibility, fits = Element.prototype.matches;
  const bx = getter('DOMRectReadOnly', 'x'), by = getter('DOMRectReadOnly', 'y'), bw = getter('DOMRectReadOnly', 'width'), bh = getter('DOMRectReadOnly', 'height');
  const val = describe(Input.prototype, 'value'), formOf = getter('HTMLInputElement', 'form'), fixed = getter('HTMLInputElement', 'readOnly'), dead = getter('HTMLInputElement', 'disabled');
  const inDoc = Document.prototype.querySelectorAll, inPart = DocumentFragment.prototype.querySelectorAll, inEl = Element.prototype.querySelectorAll, many = getter('NodeList', 'length');
  const Button = HTMLButtonElement, buttonForm = getter('HTMLButtonElement', 'form'), rootOf = Node.prototype.getRootNode, shadowOf = getter('Element', 'shadowRoot'), Shadow = ShadowRoot, nowIn = getter('Document', 'activeElement'), nowPart = getter('ShadowRoot', 'activeElement');
  const command = Document.prototype.execCommand, selectAll = Input.prototype.select, stop = Event.prototype.stopImmediatePropagation, prevent = Event.prototype.preventDefault;
  const exec = RegExp.prototype.exec, test = RegExp.prototype.test, codeAt = String.prototype.charCodeAt, slice = String.prototype.slice, indexOf = String.prototype.indexOf;
  const clock = performance.now.bind(performance), random = Math.random, scaleOf = describe(window, 'devicePixelRatio').get, doc = document;
  const mouseX = getter('MouseEvent', 'clientX'), mouseY = getter('MouseEvent', 'clientY'), button = getter('MouseEvent', 'button');
  const own = r => define(r, 'exec', { value: exec });
  const hits = (r, s) => apply(test, r, [s]);
  const USER = own(/(^|\s)username(\s|$)/i), MAIL = own(/(^|\s)email(\s|$)/i);
  const NEVER = own(/(^|\s)(cc-\S*|one-time-code|\S*-password|name|\S+-name|nickname|organization\S*|street-\S*|address-\S*|postal-code|country\S*|bday\S*|sex|url)(\s|$)/i);
  const OTHER = own(/pass|pwd|kennwort|parola|sifre|contrase|one-?time|otp|2fa|captcha|cvc|cvv|card|iban|search|query|coupon|promo|token|code|(first|last|given|family|full|sur)[-_ ]?name|(^|[^a-z])(pin|q)([^a-z]|$)/i);
  const VISIBLE = { __proto__: null, opacityProperty: true, visibilityProperty: true };
  const input = e => !!e && apply(isA, Input, [e]);
  const text = (e, k) => apply(attr, e, [k]) || '';
  const kind = e => apply(kindOf, e, []);
  const value = e => { const s = '' + apply(val.get, e, []); return s.length > 254 ? '' : s; };
  const words = e => { const k = kind(e); return k === 'text' || k === 'email' || k === 'tel'; };
  const shows = e => { if (!apply(within, e, []) || !apply(canSee, e, [VISIBLE])) return false; const r = apply(boxOf, e, []); return apply(bw, r, []) > 3 && apply(bh, r, []) > 3; };
  const hash = e => { const s = text(e, 'name'); if (!s) return 1; let h = 7; for (let i = 0; i < s.length && i < 200; i++) h = (h * 31 + apply(codeAt, s, [i])) | 0; return h === 0 || h === 1 ? 2 : h; };
  // How surely a field is one for a name: 3 the page says so, 2 for a mail address, 1 only by where it stands, 0 not.
  const rank = e => {
   if (!words(e)) return 0;
   const a = text(e, 'autocomplete');
   if (hits(USER, a)) return 3;
   if (hits(NEVER, a) || hits(OTHER, text(e, 'name') + ' ' + text(e, 'id'))) return 0;
   return hits(MAIL, a) || kind(e) === 'email' ? 2 : 1;
  };
  const inputs = root => apply(root === doc ? inDoc : apply(isA, Shadow, [root]) ? inPart : inEl, root, ['input']);
  // The fields of its form, or of the document (or shadow tree) where it has none.
  const group = e => {
   const f = apply(formOf, e, []);
   if (f) return inputs(f);
   const r = apply(rootOf, e, []);
   return inputs(apply(isA, Shadow, [r]) ? r : doc);
  };
  const passAfter = e => {
   const l = group(e), n = apply(many, l, []);
   let on = false;
   for (let i = 0; i < n; i++) { if (l[i] === e) on = true; else if (on && kind(l[i]) === 'password' && shows(l[i])) return l[i]; }
   return null;
  };
  const nameBefore = p => {
   const l = group(p), n = apply(many, l, []);
   let best = null, at = 1;
   for (let i = 0; i < n && l[i] !== p; i++) { const r = rank(l[i]); if (r >= at && shows(l[i])) { best = l[i]; at = r; } }
   return best;
  };
  const isName = e => { const r = rank(e); if (r !== 1) return r > 1; const p = passAfter(e); return !!p && nameBefore(p) === e; };
  const say = s => post(tag + 'n' + s);
  let id = 0, used = false, turn = 0, field = null, x0 = 0, y0 = 0, name = null, pass = null, sent = null, sentAt = 0, lit = false, eaten = false;
  const mine = () => { if (!id) id = 1 + ((random() * 1e9) | 0); return id; };
  const place = e => { const r = apply(boxOf, e, []); return [apply(bx, r, []), apply(by, r, []), apply(bw, r, []), apply(bh, r, [])]; };
  const moved = () => { const r = place(field); return abs(r[0] - x0) > 1 || abs(r[1] - y0) > 1; };
  const leave = () => { if (!field) return; field = null; lit = false; say('l' + turn); };
  const beat = t => { if (!field || t !== turn) return; if (!shows(field) || moved()) leave(); else later(() => beat(t), 250); };
  const guard = f => e => { try { if (e.isTrusted) f(e); } catch (x) {} };
  // The form of the button that was pressed, null for one without, undefined where nothing of the kind was.
  const pressed1 = e => {
   const p = apply(pathOf, e, []);
   for (let i = 0; i < p.length && i < 12; i++) {
    const n = p[i];
    if (!apply(isA, El, [n])) return;
    if (apply(fits, n, ['a[href]:not([href^="#"]):not([href^="javascript:" i])'])) return;
    if (input(n)) { const k = kind(n); return k === 'submit' || k === 'button' || k === 'image' ? apply(formOf, n, []) : undefined; }
    if (apply(isA, Button, [n])) return apply(buttonForm, n, []);
    if (apply(fits, n, ['[role=button],a'])) return null;
   }
  };
  const hide = e => { apply(prevent, e, []); apply(stop, e, []); };
  const begin = () => {
   if (used) return;
   used = true;
   const on = (k, f) => apply(listen, window, [k, guard(f), true]);
   on('submit', e => gone(apply(pathOf, e, [])[0]));
   on('click', e => { const f = pressed1(e); if (f !== undefined) gone(f); });
   on('blur', e => { const t = apply(pathOf, e, [])[0]; if (t === field || t === window) leave(); });
   on('scroll', () => { if (field && moved()) leave(); });
   on('resize', () => leave());
   on('keyup', e => { if (eaten && apply(key, e, []) === 'Enter') { eaten = false; hide(e); } });
  };
  // A form was sent, or something was pressed that may do that; from: its form, if it has one.
  const gone = from => {
   let p = pass && shows(pass) ? pass : name && apply(within, name, []) ? passAfter(name) : null;
   if (p) {
    const word = '' + apply(val.get, p, []), f = apply(formOf, p, []);
    if (!word || (from && f && f !== from)) return;
    const n = nameBefore(p) || (name && shows(name) ? name : null), s = n ? value(n) : '';
    if (s && s === word) { sent = null; say('a'); return; }
    sent = p; sentAt = clock();
    say('f' + mine() + '\n' + hash(p) + '\n' + (n ? hash(n) : 0) + '\n' + s);
   } else if (name && shows(name) && value(name)) say('s' + value(name));
  };
  const into = (e, mx, my) => {
   if (!input(e) || !apply(within, e, []) || apply(dead, e, [])) return;
   if (kind(e) === 'password') { begin(); pass = e; leave(); return; }
   if (!words(e)) return;
   if (apply(fixed, e, []) || !isName(e)) { leave(); say('o'); return; }
   begin();
   name = field = e;
   lit = false;
   turn++;
   const r = place(e), p = passAfter(e);
   x0 = r[0]; y0 = r[1];
   say('i' + turn + '\n' + r[0] + '\n' + r[1] + '\n' + r[2] + '\n' + r[3] + '\n' + apply(scaleOf, window, []) + '\n' + mx + '\n' + my + '\n' + (p && apply(fits, p, [':autofill']) ? 1 : 0) + '\n' + value(e));
   const t = turn;
   later(() => beat(t), 250);
  };
  const soon = f => later(() => { try { f(); } catch (x) {} }, 0);
  names = e => {
   const t = apply(typeOf, e, []), at = apply(pathOf, e, [])[0];
   if (t === 'input') {
    if (!input(at)) return;
    if (kind(at) === 'password') { begin(); pass = at; }
    else if (at === field) say('t' + turn + '\n' + value(at));
    else if (at !== name && isName(at)) { begin(); name = at; }
    return;
   }
   if (sent && clock() - sentAt > 1000) { if (shows(sent)) say('a'); sent = null; }
   if (t === 'mousedown') {
    if (apply(button, e, []) !== 0 || !input(at)) return;
    const mx = apply(mouseX, e, []), my = apply(mouseY, e, []);
    soon(() => into(at, mx, my));
   } else if (t === 'keydown' && input(at)) {
    const k = apply(key, e, []);
    if (k === 'ArrowDown') { if (words(at)) soon(() => into(at, -1, -1)); }
    else if (k === 'Enter' && (at === name || kind(at) === 'password')) { begin(); if (at !== name) pass = at; gone(null); }
   }
  };
  // Enter on a row of goodnet's list, down and held, is not the page's.
  taken = e => {
   if (!eaten && (!lit || !field) || apply(key, e, []) !== 'Enter') return false;
   hide(e);
   if (!eaten) { eaten = true; lit = false; say('e' + turn); }
   return true;
  };
  const look = (n, pk, nk) => {
   let there = 0;
   const same = k => k === pk || k === 1 || pk === 1;
   const see = (root, deep) => {
    const l = inputs(root), c = apply(many, l, []);
    for (let i = 0; i < c && there !== 1; i++) {
     const e = l[i];
     if (!shows(e)) continue;
     if (kind(e) === 'password' ? same(hash(e)) : pk !== 1 && hash(e) === pk) there = 1;
     else if (nk && rank(e) === 3 && hash(e) === nk) there = 2;
    }
    if (deep > 4) return;
    const all = apply(root === doc ? inDoc : inPart, root, ['*']), m = apply(many, all, []);
    for (let i = 0; i < m && i < 20000 && there !== 1; i++) { const r = apply(shadowOf, all[i], []); if (r) see(r, deep + 1); }
   };
   see(doc, 0);
   say('k' + n + '\n' + mine() + '\n' + there);
  };
  const focused = () => {
   let a = apply(nowIn, doc, []);
   for (let i = 0; a && i < 20; i++) { const r = apply(shadowOf, a, []), b = r && apply(nowPart, r, []); if (!b) break; a = b; }
   return a;
  };
  const fill = (t, s) => {
   const e = field;
   if (t !== turn || !e || !shows(e) || apply(fixed, e, []) || focused() !== e) return;
   field = null;
   apply(selectAll, e, []);
   let ok = false;
   try { ok = apply(command, doc, ['insertText', false, s]); } catch (x) {}
   if (!ok && value(e) !== s) {
    apply(val.set, e, [s]);
    apply(send, e, [new Ev('input', { bubbles: true, composed: true })]);
    apply(send, e, [new Ev('change', { bubbles: true })]);
   }
   say('l' + t);
  };
  // Parts of what the host says, a line each.
  const parts = s => { const l = []; let i = 0; while (l.length < 3) { const n = apply(indexOf, s, ['\n', i]); if (n < 0) break; add(l, apply(slice, s, [i, n])); i = n + 1; } add(l, apply(slice, s, [i])); return l; };
  told = s => {
   try {
    const p = parts(apply(slice, s, [1])), op = s[0];
    if (op === 'k') look(p[0], +p[1], +p[2]);
    else if (op === 'f') fill(+p[0], p[1]);
    else if (op === 'u') lit = p[0] === '1' && !!field;
   } catch (x) {}
  };
 } catch (e) {}
)js";
