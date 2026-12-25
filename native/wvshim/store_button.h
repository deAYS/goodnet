#pragma once

// goodnet's own button in place of the Chrome Web Store's (wv_store_watch). The script runs in a world of its own, which
// the page's scripts cannot reach, from the start of every document of the store: the store's button is never shown, and
// ours stands where it is, on every page of an item and through the store's own changes of page. What the button says
// comes from goodnet (goodnetStore.set, see src/extensions/store_face.iyi); what the script tells goodnet
// (goodnetStore.next) is one of "found:<ID>", "missing:<ID>", "press:<ID>" and "unclear:<ID>".
//
// The page is taken for hostile (tests/app/store_hostile_test.iyi):
// - It cannot learn what is installed. Our button is in a closed shadow tree of a plain span: a page can define an element
//   of its own name, and is then given even a closed tree. The button and its note have one place and size whatever they
//   say, their words are no text a page could search for, their font is the system's (a page can give any other name a
//   font of its own that loads for single letters), and the engine's measure of the largest text painted, which a page may
//   read, is always the whole button: the shadows below stretch the words to its edges, and the note is smaller.
// - It cannot press it, nor have the user press it unseen. A press counts when the engine says it is the user's
//   (isTrusted) and the button is whole, under nothing, changed by no effect of the page and at its size, and did not come
//   under the mouse only a moment before. Any other press of the user's is told as an unclear one: goodnet then does only
//   what asks in a card of its own first.
// - It cannot choose the extension: goodnet compares the ID told with the address it knows itself.
//
// The store's button is found beside the item's title by the name its place has in the store's templates, else by the
// word "Chrome" on it: that word is not there in every language (the German button has none). The server sends the button
// disabled and without its own name, and the store's scripts change that later, so neither says anything early on. An item
// whose page has no such place is told as missing, and goodnet shows its bar.
const wchar_t STORE_SCRIPT[] = LR"JS((() => {
  'use strict';
  if (window !== top || location.hostname !== 'chromewebstore.google.com' || globalThis.goodnetStore) return;
  const LATE = 3000, WAIT = 400, REST = 100;
  const SPOT = '[jsaction*="wQO0od"]', NAMED = 'button[jsname="wQO0od"]';
  const THEME = 'Themes do not work in goodnet.';
  const CLOSED = 'The store may not offer this one here.';

  const itemId = () => {
    const m = /^\/detail\/(?:[^/]+\/)?([a-p]{32})(?:\/(?!error\b)[a-z-]+)?\/?$/.exec(location.pathname);
    return m ? m[1] : '';
  };

  const queue = [];
  let wake = null;
  const tell = (what) => {
    if (!wake) { queue.push(what); return; }
    const answer = wake;
    wake = null;
    answer(what);
  };

  const hide = new CSSStyleSheet();
  hide.replaceSync(`section:has(h1) ${SPOT} > :not([data-goodnet-button]), section:has(h1) ${NAMED}, button[data-goodnet-away] { display: none !important; }`);
  const cover = () => {
    if (!document.adoptedStyleSheets.includes(hide)) document.adoptedStyleSheets = [...document.adoptedStyleSheets, hide];
  };
  const uncover = () => {
    document.adoptedStyleSheets = document.adoptedStyleSheets.filter((s) => s !== hide);
  };

  const look = new CSSStyleSheet();
  look.replaceSync(`
    :host { all: initial !important; display: inline-flex !important; flex: none !important; justify-content: flex-end !important;
      width: 200px !important; height: 40px !important; position: relative !important; contain: size layout style !important; }
    :host([hidden]) { display: none !important; }
    button { all: unset; box-sizing: border-box; display: block; position: relative; overflow: hidden; width: 200px; height: 40px;
      border: 1px solid transparent; border-radius: 20px; font: 600 14px/38px system-ui; text-align: center;
      white-space: nowrap; direction: ltr; user-select: none; cursor: pointer; background: var(--fill); color: #fff;
      transition: background-color .15s ease-out, color .15s ease-out, border-color .15s ease-out, opacity .15s ease-out; }
    button::before { content: attr(data-words); position: relative; text-shadow: -200px -40px rgb(0 0 0 / .004), 200px 40px rgb(0 0 0 / .004); }
    button::after { content: ''; position: absolute; inset: -1px; background: currentColor; opacity: 0; transition: opacity .15s ease-out; }
    button:hover::after { opacity: .08; }
    button:active::after { opacity: .14; }
    button:focus-visible { outline: 2px solid var(--fill); outline-offset: 2px; }
    i { position: absolute; inset: -1px; background: #fff; opacity: .26; transform: scaleX(0); transform-origin: left; transition: transform .2s ease-out; }
    .quiet button { background: #fff; color: var(--fill); border-color: #747775; }
    .busy button { cursor: default; }
    .no button { background: #e4e5e8; color: #5f6368; cursor: default; }
    .busy button::after, .no button::after { display: none; }
    .wait { visibility: hidden; }
    p { position: absolute; top: 46px; left: 0; margin: 0; width: 200px; pointer-events: none;
      font: 400 13px/18px system-ui; color: #444746; text-align: center; }
    p::before { content: attr(data-words); }
    p.good { color: #146c2e; }
    p.bad { color: #b3261e; }
    @media (prefers-reduced-motion: reduce) { button, button::after, i { transition: none; } }
    @media (forced-colors: active) { button { border-color: ButtonText; } i { background: Highlight; } }
  `);

  // Ours, by the store's place or button each stands for.
  const placed = new Map();
  const eye = new IntersectionObserver((list) => {
    for (const e of list) for (const ours of placed.values()) if (ours.button === e.target) ours.seen = e.isVisible && e.intersectionRatio > .98;
  }, { threshold: [0, .5, .98, 1], trackVisibility: true, delay: 100 });
  let id = '', state = null, told = '', since = 0, timer = 0, late = 0, settled = false;

  const faceOf = (theirs) => {
    if (state && state.look !== 'main') return state;
    const room = theirs.closest('section');
    if (room && room.querySelector('a[href*="category/themes"]')) return { look: 'no', words: 'Add to goodnet', note: THEME };
    const button = theirs.matches('button') ? theirs : theirs.querySelector('button');
    if (button && button.disabled && settled && state && !state.note) return { ...state, note: CLOSED };
    return state;
  };

  // What the engine's look at the button leaves out: a mask and a zoom of the page's.
  const plain = (node) => {
    if (node.currentCSSZoom < .8) return false;
    for (let e = node; e; e = e.assignedSlot || e.parentElement || e.getRootNode().host) if (getComputedStyle(e).maskImage !== 'none') return false;
    return true;
  };

  const draw = (theirs, ours) => {
    const face = faceOf(theirs);
    const { box, button, fill, note } = ours;
    if (!face) { box.className = 'wait'; return; }
    box.className = face.look;
    button.dataset.words = face.words;
    button.setAttribute('aria-label', face.words);
    button.setAttribute('aria-disabled', face.look === 'no' || face.look === 'busy' ? 'true' : 'false');
    button.setAttribute('aria-busy', face.look === 'busy' ? 'true' : 'false');
    fill.style.transform = `scaleX(${face.look === 'busy' ? (face.percent || 0) / 100 : 0})`;
    if ((note.dataset.words || '') !== (face.note || '')) note.dataset.words = face.note || '';
    note.className = face.tone || '';
  };

  const make = (theirs) => {
    const host = document.createElement('span');
    host.setAttribute('data-goodnet-button', '');
    const root = host.attachShadow({ mode: 'closed' });
    root.adoptedStyleSheets = [look];
    const box = document.createElement('div');
    const button = document.createElement('button');
    const fill = document.createElement('i');
    const note = document.createElement('p');
    button.type = 'button';
    note.id = 'note';
    note.setAttribute('role', 'status');
    button.setAttribute('aria-describedby', 'note');
    button.append(fill);
    box.append(button, note);
    // The store's colour, when white words can be read on it.
    const paint = getComputedStyle(theirs.querySelector('button') || theirs).backgroundColor;
    const [, r, g, b] = /^rgb\((\d+), (\d+), (\d+)\)$/.exec(paint) || [];
    box.style.setProperty('--fill', r * .3 + g * .59 + b * .11 < 130 ? paint : '#0b57d0');
    root.append(box);
    const ours = { host, box, button, fill, note, seen: false };
    let came = 0, rested = true;
    button.addEventListener('pointerenter', (e) => { came = e.timeStamp; });
    button.addEventListener('pointerdown', (e) => { rested = e.pointerType !== 'mouse' || e.timeStamp - came >= REST; });
    button.addEventListener('click', (e) => {
      if (!e.isTrusted || !id) return;
      const fair = ours.seen && rested && plain(host);
      rested = true;
      const face = faceOf(theirs);
      if (face && (face.look === 'main' || face.look === 'quiet')) tell((fair ? 'press:' : 'unclear:') + id);
    });
    eye.observe(button);
    return ours;
  };

  const theirPlaces = () => {
    const found = [];
    for (const title of document.querySelectorAll('section h1')) {
      const room = title.closest('section');
      let all = [...room.querySelectorAll(SPOT)];
      if (!all.length) all = [...room.querySelectorAll(NAMED)];
      if (!all.length) all = [...room.querySelectorAll('button')].filter((b) => /chrome/i.test(b.textContent));
      for (const b of all) if (!found.includes(b)) found.push(b);
    }
    return found;
  };

  let settle = 0;
  const redraw = () => {
    for (const [theirs, ours] of placed) draw(theirs, ours);
  };

  const later = (ms) => {
    clearTimeout(timer);
    timer = setTimeout(update, ms);
  };

  function update() {
    const now = performance.now();
    const at = itemId();
    if (at !== id) {
      id = at;
      state = null;
      told = '';
      since = now;
      settled = false;
      clearTimeout(late);
      clearTimeout(settle);
      settle = setTimeout(() => { settled = true; redraw(); }, 2 * LATE);
      // goodnet has not said yet what is known of it: ours shows a moment later in any case.
      if (id) late = setTimeout(() => { if (!state) set({ id, look: 'main', words: 'Add to goodnet' }); }, WAIT);
    }
    const found = id ? theirPlaces() : [];
    for (const [theirs, ours] of placed) {
      if (found.includes(theirs)) continue;
      eye.unobserve(ours.button);
      ours.host.remove();
      placed.delete(theirs);
    }
    if (!id) return;
    cover();
    for (const theirs of found) {
      let ours = placed.get(theirs);
      if (!ours) {
        ours = make(theirs);
        placed.set(theirs, ours);
        draw(theirs, ours);
      }
      if (theirs.matches(SPOT)) {
        if (theirs.firstChild !== ours.host) theirs.prepend(ours.host);
        continue;
      }
      if (!theirs.hasAttribute('data-goodnet-away')) theirs.setAttribute('data-goodnet-away', '');
      if (theirs.previousSibling !== ours.host) theirs.before(ours.host);
    }
    if (found.length) {
      since = now;
      if (told !== 'found') { told = 'found'; tell('found:' + id); }
    } else if (told !== 'missing') {
      if (document.readyState === 'complete' && now - since >= LATE) {
        told = 'missing';
        uncover();
        tell('missing:' + id);
      } else later(document.readyState === 'complete' ? LATE - (now - since) + 10 : 500);
    }
  }

  function set(face) {
    if (face.id !== id) update();
    if (face.id !== id) return;
    state = face;
    redraw();
  }

  Object.defineProperty(globalThis, 'goodnetStore', {
    value: Object.freeze({
      set,
      next: () => (queue.length ? Promise.resolve(queue.shift()) : new Promise((answer) => { if (wake) wake(''); wake = answer; })),
    }),
  });
  cover();
  new MutationObserver((list) => {
    update();
    if (settled && list.some((m) => m.attributeName === 'disabled')) redraw();
  }).observe(document, { childList: true, subtree: true, attributes: true, attributeFilter: ['disabled', 'jsaction', 'jsname'] });
  if (globalThis.navigation) navigation.addEventListener('currententrychange', update);
  addEventListener('popstate', update);
  addEventListener('pageshow', update);
  update();
})())JS";
