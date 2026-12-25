#pragma once

// Pieces of script that "Hide this part" (hide_script.h) and "What is new here?" (news_script.h) are both put together from. Each is
// part of one function: what it defines is for what comes after it there, and the page sees nothing of it.

// Names: what a person wrote of a class or an id (plain), words made alike (soft), what a site calls a part somebody paid for.
inline const wchar_t PAGE_NAMES[] =
LR"js(
  // ---- Names ----

  // What a tool made for one build (css-1x2y3z, Box_wide__3xYz1, x1i10hfl) comes out of a name; numbers become '#'. "" when
  // nothing is left that a person could have written.
  const EMPTY = new Set(['css', 'sc', 'jsx', 'jss', 'svelte', 'emotion', 'styled', 'tss', 'module', 'mui', 'ng', 'c', 'v', '#', '']);
  const known = new Map();
  const word = (p) => {
    if (/^\d+$/.test(p)) return '#';
    const m = /^([a-z]{3,}|[A-Z][a-z]{2,}(?:[A-Z][a-z]+)*)\d{1,2}$/.exec(p);
    if (m && /[aeiouy]/i.test(m[1])) return m[1] + '#';
    if (/\d/.test(p)) return '';
    if (p.length >= 4 && !/[aeiouy]/i.test(p)) return '';
    const humps = p.match(/[A-Z]+[a-z]*|[a-z]+/g) || [];
    if (p.length >= 4 && humps.length > 1 && p.length / humps.length < 2.7) return '';
    return p;
  };
  const SHORT = /^(ad|ads|nav|top|row|col|box|bar|btn|map|tag|faq|cta|toc|app|hub|tab|tip|img|pop|web|new|hot|buy|cv|tv|qa|li)$/i;
  const plain = (t) => {
    let s = known.get(t);
    if (s !== undefined) return s;
    const parts = t.length > 80 ? [] : t.split(/[-_:./|\s]+/).map(word).filter((p) => p !== '');
    s = parts.every((p) => EMPTY.has(p.toLowerCase())) || (parts.length === 1 && parts[0].length < 4 && !SHORT.test(parts[0])) ? '' : parts.join('-').toLowerCase();
    if (known.size > 4000) known.clear();
    known.set(t, s);
    return s;
  };
  const soft = (s, n = 90) => s.slice(0, 400).normalize('NFKC').toLowerCase().replace(/\d+/g, '#').replace(/[^\p{L}\p{M}#]+/gu, ' ').trim().slice(0, n);

  // What a site calls a part somebody paid for: such an entry of a list is known by that, not by its title.
  const PAID = new RegExp('^(ads?|adverts?|advertisements?|advertorial|sponsored( by .*)?|sponsor|promoted( by .*)?|promo|paid( partnership| post)?|anzeige|gesponsert|werbung|reklam|sponsorlu|' +
    'sponsoris(\u00e9|\u00e9e|\u00e9s)|publicit\u00e9|annonce|patrocinado|publicidad|anuncio|promocionado|sponsorizzato|annuncio|pubblicit\u00e0|gesponsord|advertentie|promowane|reklama|sponsorowane|' +
    'annons|sponsrad|sponset|annonse|sponsoreret|mainos|\u0440\u0435\u043a\u043b\u0430\u043c\u0430|\u0440\u0435\u043a\u043b\u0430\u043c[\u0430\u044b]|\u043f\u0440\u043e\u043c\u043e|\u5e83\u544a|\u30d7\u30ed\u30e2\u30fc\u30b7\u30e7\u30f3|\u30b9\u30dd\u30f3\u30b5\u30fc|\u5e7f\u544a|\u8d5e\u52a9|\u63a8\u5e7f|\u5ee3\u544a|\u8d0a\u52a9|\uad11\uace0|\uc2a4\ud3f0\uc11c|\u0625\u0639\u0644\u0627\u0646|\u0645\u0645\u0648\u0644|\u0645\u064f\u0645\u0648\u064e\u0651\u0644)$', 'u');
  const PAID_NAME = /(^|-)(ad|ads|adslot|adunit|advert|adverts|advertisement|sponsored|sponsor|promoted|promo)(-|$)/;

)js";

// Elements: what a heading is, the tag, the parent through a shadow tree, the text.
inline const wchar_t PAGE_TAGS[] =
LR"js(
  const HEADS = 'h1,h2,h3,h4,h5,h6,[role="heading"],legend,caption,summary';
  const tagOf = (e) => e.localName;
  const up = (e) => e.parentElement || (e.getRootNode() instanceof ShadowRoot ? e.getRootNode().host : null);
  const text = (e) => e.textContent || '';
)js";

// Whether somebody paid for a part.
inline const wchar_t PAGE_PAID[] =
LR"js(
  const paid = (e) => {
    if (PAID_NAME.test(plain(tagOf(e))) || [...e.classList].some((c) => PAID_NAME.test(plain(c)))) return true;
    for (const { name, value } of e.attributes) {
      if (/^(style|href|src|title|aria-label)$/.test(name)) continue;
      if ((name.startsWith('data-') || name.includes('ad')) && PAID_NAME.test(plain(name).replace(/^data-/, '')) && value !== 'false') return true;
    }
    let n = 0;
    const walk = document.createTreeWalker(e, NodeFilter.SHOW_TEXT);
    while (walk.nextNode() && ++n < 200) {
      const s = walk.currentNode.data;
      if (s.length < 60 && s.trim().length > 1 && PAID.test(soft(s, 40))) return true;
    }
    for (const x of e.querySelectorAll('[aria-label]')) if (PAID.test(soft(x.getAttribute('aria-label'), 40))) return true;
    return false;
  };

)js";

// Whether a part lies over the page.
inline const wchar_t PAGE_OVER[] =
LR"js(
  const over = (e) => {
    for (let p = e, n = 0; p && p !== document.documentElement && n < 4; p = up(p), n++) {
      const s = getComputedStyle(p).position;
      if (s === 'fixed' || s === 'sticky') return true;
    }
    return false;
  };
)js";

// What is at a point, and the box a person sees of an element.
inline const wchar_t PAGE_BOXES[] =
LR"js(
  const deepest = (x, y) => {
    let e = document.elementFromPoint(x, y);
    for (let n = 0; e?.shadowRoot && n < 10; n++) {
      const i = e.shadowRoot.elementFromPoint(x, y);
      if (!i || i === e) break;
      e = i;
    }
    return e;
  };
  const CLEAR = /^(transparent|rgba\(.*, 0\))$/;
  const paints = (e, s) => e.matches('img,video,iframe,canvas,svg,input,button,select,textarea,object,embed,hr,progress,meter') || !CLEAR.test(s.backgroundColor) || s.backgroundImage !== 'none' || s.boxShadow !== 'none' ||
    ['Top', 'Right', 'Bottom', 'Left'].some((d) => parseFloat(s['border' + d + 'Width']) > 0 && s['border' + d + 'Style'] !== 'none' && !CLEAR.test(s['border' + d + 'Color']));
  // The box a person sees of an element: its own if it paints one, else what is seen of the things in it. [left, top, right,
  // bottom], nil for nothing.
  const boxOf = (e, left) => {
    if (--left.n < 0) { const r = e.getBoundingClientRect(); return r.width > 0 && r.height > 0 ? [r.left, r.top, r.right, r.bottom] : null; }
    const s = getComputedStyle(e);
    if (s.display === 'none' || s.opacity === '0') return null;
    const r = e.getBoundingClientRect(), mine = s.display !== 'contents' && r.width > 1 && r.height > 1 ? [r.left, r.top, r.right, r.bottom] : null;
    if (mine && s.visibility === 'visible' && paints(e, s)) return mine;
    let box = null;
    const add = (b) => { if (b) box = box ? [Math.min(box[0], b[0]), Math.min(box[1], b[1]), Math.max(box[2], b[2]), Math.max(box[3], b[3])] : b; };
    for (const c of (e.shadowRoot || e).childNodes) {
      if (c.nodeType === 1) add(tagOf(c) === 'slot' ? c.assignedElements().reduce((all, x) => { const b = boxOf(x, left); return !b ? all : all ? [Math.min(all[0], b[0]), Math.min(all[1], b[1]), Math.max(all[2], b[2]), Math.max(all[3], b[3])] : b; }, null) || boxOf(c, left) : boxOf(c, left));
      else if (c.nodeType === 3 && s.visibility === 'visible' && c.data.trim()) {
        const range = document.createRange();
        range.selectNodeContents(c);
        const t = range.getBoundingClientRect();
        if (t.width > 1 && t.height > 1) add([t.left, t.top, t.right, t.bottom]);
      }
    }
    if (box && mine && s.overflow !== 'visible') box = [Math.max(box[0], mine[0]), Math.max(box[1], mine[1]), Math.min(box[2], mine[2]), Math.min(box[3], mine[3])];
    return box && box[2] - box[0] > 1 && box[3] - box[1] > 1 ? box : null;
  };
)js";

// From the page's units to pixels of the view.
inline const wchar_t PAGE_PIXELS[] =
LR"js(
  const px = ([l, t, r, b]) => {
    const v = visualViewport, k = v.scale * devicePixelRatio;
    return [(l - v.offsetLeft) * k, (t - v.offsetTop) * k, (r - l) * k, (b - t) * k].map(Math.round);
  };
)js";

// What the script tells goodnet: next() is a promise of the next of it.
inline const wchar_t PAGE_SPEAKS[] =
LR"js(
  let queue = [], wake = null;
  // moves: only the last of these counts.
  const tell = (what, moves) => {
    if (wake) { const w = wake; wake = null; w(what); return; }
    if (moves) queue = queue.filter((q) => !q.startsWith('{"at"'));
    if (queue.push(what) > 50) queue.shift();
  };
  const next = () => queue.length ? Promise.resolve(queue.shift()) : new Promise((ok) => { wake = ok; });
)js";
