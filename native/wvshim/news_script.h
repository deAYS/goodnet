#pragma once
#include "page_script.h"

// "What is new here?" (wv_view_news_call): marks the texts of a page the user comes back to, and finds on a later visit what was added
// or changed since. It runs in a world of its own that the page's scripts cannot reach, after the page has loaded, and in no page
// but those the user has marked. It changes nothing in the page and leaves nothing there.
//
// A mark is what is left of one text (a paragraph, a cell, an entry's title): 17 letters made of it with a number of this page's own
// (salt), out of which the text cannot be had again: one hash of the text, one of it with every number alike, one of the place it has
// (the names around it), five that alike texts share, and flags. Times, counters, ads, what stands around the page's main part
// and what lies over it are left out before (words, aside, runs).
//
// What is not among the marks is new, wherever it stands, so what only moved is not. Of those, one that stands where a mark is gone
// is the changed one when it is much like it, or alone in its place; when only numbers differ it counts if they are prices, versions
// or part of a sentence. A place that has something else on each visit, or changes by itself while the page is open, is noise.
// In doubt nothing is told: a wrong line costs more than a missed one. So a text that is in the place of another, and not alike, counts
// only where a visit has shown that the place keeps its text (still): a saying, a tip and who is here are others on the first day too.
//
// All that is kept is one JSON object, made here and the host's to keep, which reads only "at" in it (since when). States of a mark:
// known, fresh (told or to be told, and not yet seen), seen (in this visit). A visit goes on while the user is back within GAP; the
// next one begins with what was seen being known, if the user was there for HERE seconds of the last one. So a glance eats
// nothing, and what was never in view stays new, for TRIES visits at most.
//
// goodnetNews.next() gives the host what there is to tell, as JSON: {"news":{n, fresh, changed, most, pages, since, cur, name, back}},
// {"at":[[x, y, width, height, dark, current], …]} the places in view, in pixels of it, {"keep":{…}} what is to be kept.
inline const wchar_t* const NEWS_SCRIPT[] = {
LR"js((() => {
  'use strict';
  if (window !== top || globalThis.goodnetNews) return;
)js",
PAGE_NAMES,
PAGE_TAGS,
PAGE_PAID,
PAGE_BOXES,
PAGE_PIXELS,
LR"js(
  // ---- Marks ----

  const GAP = 30 * 60000, HERE = 15, TRIES = 3;
  // Marks kept whole, marks of which only the hash is, and leaves of a place that can be noise.
  const WHOLE = 700, BARE = 4000, FEW = 6;
  const LEN = 17, FULL = 5;
  const ABC = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
  const letters = (n, len) => { let s = ''; for (; len > 0; len--) { s += ABC[n & 63]; n >>>= 6; } return s; };
  let salt = 0;
  const hash = (s, seed) => {
    let a = 0xdeadbeef ^ seed ^ salt, b = 0x41c6ce57 ^ seed;
    for (let i = 0; i < s.length; i++) { const c = s.charCodeAt(i); a = Math.imul(a ^ c, 2654435761); b = Math.imul(b ^ c, 1597334677); }
    a = Math.imul(a ^ (a >>> 16), 2246822507) ^ Math.imul(b ^ (b >>> 13), 3266489909);
    return a >>> 0;
  };
  // Five letters of which alike texts share most: for each of five orders the first of all the pieces of five characters.
  const sketch = (s) => {
    const least = [4294967295, 4294967295, 4294967295, 4294967295, 4294967295];
    for (let i = 0; i + 5 <= s.length || i === 0; i++) {
      let h = salt;
      for (let k = 0; k < 5; k++) h = Math.imul(h ^ s.charCodeAt(i + k), 2654435761);
      h ^= h >>> 15;
      for (let k = 0; k < 5; k++) { const v = Math.imul(h ^ (k * 0x9e3779b1), 0x85ebca6b + k * 0x3c6ef372) >>> 0; if (v < least[k]) least[k] = v; }
    }
    return least.map((v) => ABC[(v ^ (v >>> 11)) & 63]).join('');
  };
  const SMALL = 1, PRICED = 2, PROSE = 4, CHANGED = 8;
  const KNOWN = 0, FRESH = 1, SEEN = 2;
  const flagsOf = (m) => ABC.indexOf(m[16]);
  const stateOf = (m) => flagsOf(m) >> 4;
  const withState = (m, s, changed) => m.slice(0, 16) + ABC[(flagsOf(m) & 7) | (changed ? CHANGED : 0) | (s << 4)];
  const list = (s, n) => { const out = []; for (let i = 0; i + n <= s.length; i += n) out.push(s.slice(i, i + n)); return out; };

  // ---- Words ----

  const quoted = (s) => s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  // "3 hours ago", "yesterday", "12 December 2025" in the page's language, the user's and English, as this engine writes them.
  const [AGO, DATE] = (() => {
    const ago = new Set(), names = new Set();
    for (const lang of new Set([document.documentElement.lang || 'en', ...navigator.languages.slice(0, 2), 'en'])) {
      try {
        for (const style of ['long', 'short', 'narrow']) for (const numeric of ['auto', 'always']) {
          const f = new Intl.RelativeTimeFormat(lang, { style, numeric });
          for (const unit of ['second', 'minute', 'hour', 'day', 'week', 'month', 'year']) for (const n of [0, -1, -2, -5, -21, 2, 5]) ago.add(f.format(n, unit).toLowerCase());
        }
        for (const style of ['long', 'short']) {
          for (let m = 0; m < 12; m++) {
            const d = new Date(2024, m, 15);
            names.add(d.toLocaleDateString(lang, { month: style }).toLowerCase()).add(d.toLocaleDateString(lang, { month: style, day: 'numeric' }).toLowerCase().replace(/[\d.\s]+|\bde\b/g, ''));
          }
          for (let d = 1; d < 8; d++) names.add(new Date(2024, 0, d).toLocaleDateString(lang, { weekday: style }).toLowerCase());
        }
      } catch {}
    }
    const any = (set) => [...set].filter((s) => /\p{L}{2}/u.test(s)).sort((a, b) => b.length - a.length).map((s) => quoted(s.replace(/\.$/, '')).replace(/\d+/g, '\\d+').replace(/\s+/g, '\\s*'));
    const month = `(?:${any(names).join('|')})\\.?`;
    return [
      new RegExp(`(?<![\\p{L}\\d])(?:an?|one|few|a few|about|over|less than a)?\\s*(?:${any(ago).join('|')}|(?:an?|one|a few) (?:second|minute|hour|day|week|month|year)s? ago|just now)(?![\\p{L}\\d])`, 'giu'),
      new RegExp(`(?:\\d{4}\\s?[\u5e74\ub144]\\s?)?\\d{1,2}\\s?[\u6708\uc6d4](?:\\s?\\d{1,2}\\s?[\u65e5\uc77c])?|\\d{4}-\\d\\d-\\d\\d(?:[t ]\\d\\d:\\d\\d(?::\\d\\d)?z?)?|(?<!\\d)\\d{1,2}[./]\\d{1,2}[./]\\d{2,4}(?!\\d)|(?<!\\d)\\d{1,2}:\\d\\d(?::\\d\\d)?(?:\\s?[ap]\\.?m\\.?)?(?!\\d)|(?<![\\p{L}\\d])(?:\\d{1,2}(?:st|nd|rd|th)?[.\\s]*(?:de\\s+)?)?(?:${month}[,\\s]*)+(?:de\\s+)?(?:\\d{1,2}(?:st|nd|rd|th)?(?!\\d))?[,\\s]*(?:(?:19|20)\\d\\d)?(?![\\p{L}\\d])`, 'giu'),
    ];
  })();
  // Whether a date is the one of today, or of the day before or after: "valid as of 12 December".
  let days = null;
  const near = (s) => {
    if (!days) days = [-1, 0, 1].map((n) => {
      const d = new Date(time() + n * 86400000), names = new Set();
      for (const lang of new Set([document.documentElement.lang || 'en', 'en'])) try { for (const month of ['long', 'short']) names.add(d.toLocaleDateString(lang, { month, day: 'numeric' }).toLowerCase().replace(/[\d.\s]+/g, '')); } catch {}
      return [d.getDate(), d.getMonth() + 1, [...names].filter((x) => x.length > 1)];
    });
    const n = (s.match(/\d+/g) || []).map(Number);
    return days.some(([d, m, names]) => n.includes(d) && (n.includes(m) || names.some((x) => s.includes(x))));
  };
  const NUM = "(?:no|\\d[\\d.,' \\u00a0\\u202f]*\\s?[km]?)\\+?";
  const NOUN = 'views?|reads?|likes?|dislikes?|(?:up|down)?votes?|points?|pts|comments?|repl(?:y|ies)|answers?|posts?|messages?|topics?|threads?|members?|guests?|users?|online|visitors?|followers?|subscribers?|shares?|downloads?|installs?|' +
    'stars?|forks?|watch(?:ing|ers)|reactions?|ratings?|reviews?|plays?|listeners?|people|readers?|sold|aufrufe|antwort(?:en)?|kommentare?|beitr(?:ag|\u00e4ge)|stimmen?|mitglieder|vues?|r\u00e9ponses?|commentaires?|membres?|vistas?|' +
    'respuestas?|comentarios?|votos?|miembros?|risposte|commenti|visualizzazioni|respostas?|coment\u00e1rios?|weergaven|reacties|odpowiedzi|komentarzy|yan\u0131t|yorum|cevap|be\u011feni|g\u00f6r\u00fcnt\u00fcleme|' +
    '\u043f\u0440\u043e\u0441\u043c\u043e\u0442\u0440\\p{L}*|\u043e\u0442\u0432\u0435\u0442\\p{L}*|\u043a\u043e\u043c\u043c\u0435\u043d\u0442\u0430\u0440\\p{L}*|\u0433\u043e\u043b\u043e\u0441\\p{L}*';
  const COUNT = new RegExp(`(?<![\\p{L}\\d])(?:${NUM}\\s*(?:${NOUN})|(?:${NOUN})\\s*[:(]?\\s*${NUM})(?![\\p{L}\\d])`, 'giu');
  const COUNTS = new RegExp(`^\\W*(?:(?:${NOUN})|last .*|rank|pos|position|place|platz|rang|week|#|no\\.?)\\W*$`, 'iu');
  const COIN = '\\p{Sc}|\\b(?:usd|eur|gbp|chf|jpy|inr|rub|pln|czk|sek|nok|dkk|huf|tl|brl|cad|aud|cny|krw|kr|z\u0142|k\u010d|euros?|dollars?|pounds?|cents?|francs?|lira|yen)\\b';
  const PRICE = new RegExp(`(?:${COIN})\\.?\\s?-?\\d|\\d[\\d.,' \\u00a0\\u202f]*\\s?(?:,-\\s?)?(?:${COIN})`, 'iu');
  // A number like 3.90 that is all a text says, or nearly.
  const BARELY = /^[^\d%]{0,12}\d{1,3}(?:[.,' ]\d{3})*[.,]\d\d[^\d%]{0,6}$/u;
  const VERSION = /\bv\.?\s?\d+(\.\d+)*\b|\b(version|release|build|update|patch)\s+v?\d+(\.\d+)*\b|\b\d+\.\d+\.\d+\b/iu;
  // From one time to another: when something is open.
  const HOURS = /\d{1,2}(?:[:.]\d\d)?\s?(?:[ap]\.?m\.?)?\s?(?:[-\u2013\u2014]|to|bis|\u00e0)\s?\d{1,2}(?:[:.]\d\d|\s?[ap]\.?m\b)/i;
  const wordsIn = (s) => { const m = s.match(/[\p{L}\p{M}\d]+/gu); const wide = (s.match(/[\p{Script=Han}\p{Script=Hiragana}\p{Script=Katakana}\p{Script=Thai}]/gu) || []).length; return (m ? m.length : 0) + (wide >> 1); };
  const LONG = 10, ALONE = /(?<![\p{L}\d])\d[\d.,]*(?!\p{L}{2})/gu;

  // A sentence about today: the number in it is that of the day ("today it is 6 degrees outside").
  const TODAY = new RegExp(`(?<!\\p{L})(?:today|now|currently|at the moment|this (?:morning|week|month)|heute|jetzt|aktuell|derzeit|aujourd.hui|hoy|oggi|hoje|vandaag|dziś|dzisiaj|bugün|сегодня)(?!\\p{L})`, 'iu');
  const daily = (s) => s.replace(/.+?(?:[.!?…](?=\s|$)|$)/gu, (t) => TODAY.test(t) && !PRICE.test(t) && !VERSION.test(t) && !HOURS.test(t) ? t.replace(ALONE, '#') : t);

  // What is said by the text nodes of one leaf: the words that count, and what its numbers are.
  const said = (e, nodes) => {
    let out = '', flags = 0, dated = false;
    const bare = BARELY.test(nodes.map((n) => n.data).join('').replace(/\s+/g, ' ').trim());
    for (const n of nodes) {
      let s = n.data.replace(/\s+/g, ' ').toLowerCase();
      if (/[^\x00-\x7f]/.test(s)) s = s.normalize('NFKC');
      const own = n.parentNode !== e, digits = /\d/.test(s);
      const n0 = wordsIn(s);
      if (n0 >= 16 || (n0 >= LONG && /[.!?\u2026\u3002\uff01\uff1f]/.test(s))) {
        flags |= PROSE;
        s = daily(s.replace(DATE, (d) => { if (near(d)) return ' '; dated ||= /\d/.test(d); return d; })).replace(AGO, ' ');
      } else {
        if (own && n.parentNode.closest?.('time,relative-time')) continue;
        const open = HOURS.test(s);
        s = (open ? s : s.replace(AGO, ' ').replace(DATE, ' ')).replace(COUNT, ' ');
        if (digits) {
          if (open || bare || PRICE.test(s) || VERSION.test(s)) flags |= PRICED;
          // A number that stands for itself is a counter; one in the middle of a sentence is part of it.
          else if (own && (n.parentNode.closest('sup') || !beside(n, e))) s = s.replace(/(?<![\p{L}\d])\d[\d.,]*\s?[km]?\b/gu, '#');
        }
      }
      out += ' ' + s;
    }
    out = out.replace(/[^\p{L}\p{M}\d\p{Sc}%#.,]+/gu, ' ').replace(/[.,]+(?!\d)|(?<!\d)[.,]+/g, ' ').replace(/\s+/g, ' ').trim();
    return [out, flags, dated];
  };
  const beside = (n, e) => {
    let x = n;
    while (x.parentNode !== e && x.parentNode) x = x.parentNode;
    for (const s of [x.previousSibling, x.nextSibling]) if (s?.nodeType === 3 && wordsIn(s.data) >= 2) return true;
    return false;
  };
)js",
LR"js(
  // ---- The texts of the page ----

  const INLINE = new Set('a abbr acronym b bdi bdo big br cite code data del dfn em font i img ins kbd label mark nobr output picture q rb rp rt ruby s samp small span strike strong sub sup time tt u var wbr'.split(' '));
  const SKIP = new Set('script style noscript template head title meta link iframe frame object embed video audio canvas svg button input select textarea option datalist dialog nav map area progress meter marquee'.split(' '));
  const BLOCKS = 'div,p,ul,ol,li,dl,table,h1,h2,h3,h4,h5,h6,article,section,pre,blockquote,figure,details,address,main';
  const FLOW = new Set('p h1 h2 h3 h4 h5 h6 ul ol dl dt dd pre blockquote table tbody thead figure figcaption hr br details summary address'.split(' '));
  const ROLES = /^(navigation|banner|contentinfo|complementary|search|dialog|alertdialog|menu|menubar|toolbar|tablist|status|timer|marquee|progressbar|tooltip|alert)$/;
  // Names of parts that are something else on each visit, or not what one comes back for.
  const NOISE = new RegExp('(^|-)(ads?|adverts?|advertisements?|sponsor(ed|s)?|promo(ted|tion)?|cookies?|consent|gdpr|newsletter|subscribe|related|recommend(ed|ations?)?|suggest(ed|ions?)|trending|popular|most-(read|viewed|popular)|(also|you-(may|might))-(also-)?like|' +
    'read-(more|next)|up-next|shar(e|ing)|social|breadcrumbs?|crumbs|paginat(ion|or)|pager|page-nav|pagenav|side-?bar|widgets?|online|whos-online|visitors?|counters?|countdown|clock|weather|ticker|greeting|quote-of(-the-day)?|qotd|random|tip-of(-the-day)?|totd|captcha|toast|snackbar|skeleton|spinner|' +
    'site-(header|footer|nav)|page-(header|footer)|footer|navbar|nav-?menu|masthead|top-?bar)(-|$)');
  const noisy = new Map();
  const named = (e) => {
    const k = (e.getAttribute('class') || '') + ' ' + e.id;
    if (k === ' ') return false;
    let v = noisy.get(k);
    if (v === undefined) { v = k.split(/\s+/).some((c) => c && NOISE.test(c.replace(/([a-z])([A-Z])/g, '$1-$2').replace(/[_:./]+/g, '-').toLowerCase())); noisy.set(k, v); }
    return v;
  };
  let whole = 1;
  const small = (e) => text(e).length < 0.4 * whole && !e.querySelector('h1');
  // Whether an element with all in it is left out.
  const aside = (e, t) => {
    if (SKIP.has(t)) return true;
    const role = e.getAttribute('role');
    if (role && ROLES.test(role)) return true;
    if (e.isContentEditable && e.getAttribute('contenteditable') !== null) return true;
    if (t === 'aside') return !e.closest('article') || e.querySelectorAll('a[href]').length > 2;
    if (t === 'footer') return !e.closest('article');
    if (t === 'header') return !e.closest('article,section,main,[role="main"]');
    return (e.getAttribute('aria-hidden') === 'true' || named(e)) && small(e);
  };

  const rootOf = () => {
    const mains = [...document.querySelectorAll('main,[role="main"]')].filter((m) => m.checkVisibility());
    const b = document.body;
    if (mains.length === 1 && text(mains[0]).length > 0.25 * whole) return mains[0];
    return b;
  };
  const nameOf = (() => {
    const got = new Map();
    return (e) => {
      const k = tagOf(e) + '.' + (e.getAttribute('class') || '');
      let v = got.get(k);
      if (v === undefined) { v = tagOf(e) + '.' + [...e.classList].map(plain).filter(Boolean).sort().slice(0, 3).join('.'); got.set(k, v); }
      const i = e.id && plain(e.id);
      return i && !/#/.test(i) ? v + '#' + i : v;
    };
  })();

  // Whether an element holds another, through shadow trees.
  const holds = (e, x) => { for (; x; x = x.getRootNode().host) if (e.contains(x)) return true; return false; };
  const trees = new WeakSet();
  let root = null;
  const LISTS = /^(table|tbody|thead|ul|ol|dl|body|main)$/;
  // Every leaf: a run of text no box cuts, with its mark.
  const scan = () => {
    const leaves = [], b = document.body;
    if (!b) return leaves;
    whole = Math.max(1, [...b.querySelectorAll('script,style,noscript,template')].reduce((n, e) => n - text(e).length, text(b).length));
    root = rootOf();
    let said0 = null;
    const add = (e, run, trail, cell) => {
      let [words, flags, dated] = said(e, run);
      const count = (words.match(/\p{L}/gu) || []).length;
      let priced = flags & PRICED || (cell && counted(e));
      const digits = /(?<![\p{L}\d])[\d#]/u.test(words);
      const few = wordsIn(words.replace(ALONE, ' '));
      // A number that stands alone is that of the words before it in its entry: 3.90 for the tea is another than 3.90 for the cake.
      if (few === 0 && digits && priced && said0) {
        // The box it stands in with something else; a number over a text of its own is no price of what came before.
        let c = cell ? e.closest('tr') : up(e);
        while (c && c !== root && !cell && c.children.length === 1) c = up(c);
        if (c && c !== root && !LISTS.test(tagOf(c)) && holds(c, said0.e) && text(c).length < 400) words = said0.words + ' ' + words;
        // The first one in a row says which row it is.
        else if (cell) priced = flags & PRICED;
      } else if (few > 0) said0 = { e, words };
      const mark = letters(hash(words, 1), 5) + letters(hash(words.replace(ALONE, '#'), 2), 3) + letters(hash(trail.join('>'), 3), 3) + sketch(words) + ABC[(priced ? PRICED : 0) | (flags & PROSE) | (digits && few <= 3 ? SMALL : 0)];
      // One that says nothing by itself (a date, a counter) goes with what is around it.
      leaves.push({ e, run, mark, key: mark.slice(0, FULL), slot: mark.slice(8, 11), count, mute: count < 2 && !(digits && priced), few, dated, cell: cell && !PRICE.test(text(e)), lines: linesOf(e, run) });
    };
    // What the lines of a text are known by, where it has some: they may have stood each in a box of its own before.
    const linesOf = (e, run) => {
      const cuts = run.length > 1 && run.length < 40 ? [...e.querySelectorAll('br')].slice(0, 40) : [], out = [[]];
      if (!cuts.length) return null;
      run.forEach((n, i) => {
        if (i && cuts.some((c) => run[i - 1].compareDocumentPosition(c) & 4 && c.compareDocumentPosition(n) & 4)) out.push([]);
        out[out.length - 1].push(n);
      });
      return out.length > 1 ? out.map((l) => said(e, l)[0]).filter((l) => wordsIn(l) > 1).map((l) => letters(hash(l, 1), 5)) : null;
    };
    const gather = (e, run) => {
      for (const n of e.childNodes) {
        if (n.nodeType === 3) { if (n.data.trim()) run.push(n); } else if (n.nodeType === 1 && !SKIP.has(tagOf(n)) && n.getAttribute('aria-hidden') !== 'true') gather(n, run);
      }
    };
    const visit = (e, trail, cell) => {
      let run = [];
      const here = [...trail.slice(-3), nameOf(e)];
      const flush = () => { if (run.length) add(e, run, boxes ? [...here, '+'] : cell ? [...here, e.cellIndex] : here, cell && !boxes); run = []; };
      const boxes = !!e.querySelector(BLOCKS);
      let kids = (e.shadowRoot || e).childNodes;
      if (e.shadowRoot && !trees.has(e.shadowRoot)) { trees.add(e.shadowRoot); watch.observe(e.shadowRoot, LOOK); }
      if (tagOf(e) === 'slot') { const a = e.assignedNodes({ flatten: true }); if (a.length) kids = a; }
      for (const n of kids) {
        if (n.nodeType === 3) { if (n.data.trim()) run.push(n); continue; }
        if (n.nodeType !== 1) continue;
        const t = tagOf(n);
        if (aside(n, t)) { if (!INLINE.has(t) && t !== 'svg' && t !== 'button') flush(); continue; }
        if (INLINE.has(t) && !n.shadowRoot && !(n.firstElementChild && n.querySelector(BLOCKS))) {
          if (t === 'img') picture(n, here); else gather(n, run);
          continue;
        }
        flush();
        visit(n, here, t === 'td');
      }
      flush();
    };
    // A picture that stands for itself, as in a comic: by its words or its name.
    const picture = (n, trail) => {
      if (Math.max(n.width, +n.getAttribute('width')) < 200 || Math.max(n.height, +n.getAttribute('height')) < 150) return;
      let s = n.alt.trim().length > 2 ? n.alt : '';
      if (!s) try { s = new URL(n.currentSrc || n.src, location.href).pathname.split('/').slice(-2).join('/'); } catch { return; }
      const mark = letters(hash('img ' + s.toLowerCase(), 1), 5) + letters(hash('img ' + s.toLowerCase(), 2), 3) + letters(hash(trail.join('>') + '>img', 3), 3) + sketch(s) + ABC[0];
      leaves.push({ e: n, run: [n], mark, key: mark.slice(0, FULL), slot: mark.slice(8, 11), count: 20, mute: false, few: 1 });
    };
    if (!aside(root, 'div')) visit(root, [], false);
    return leaves;
  };
  // Whether the number in a cell of a table is one that counts: its column has a heading, and that is none of a counter.
  const counted = (e) => {
    const td = e.closest('td'), table = td?.closest('table');
    const th = table?.rows[0]?.cells[td.cellIndex];
    return !!th && tagOf(th) === 'th' && !COUNTS.test(text(th).trim()) && /\p{L}{2}/u.test(text(th));
  };

)js",
LR"js(
  // ---- Old and new ----

  let kept = null;
  // Not told, as they came while the user was reading.
  const held = new Set();
  // Elements whose text the page has put another one in by itself, and how often.
  const turns = new WeakMap();

  // Gives each leaf its state against the marks there are: s KNOWN, FRESH or SEEN, or -1 for one that goes with the others around it.
  // early: the first look at a document.
  const compare = (leaves, early) => {
    const old = list(kept.marks, LEN).map((m, i) => ({ m, i, key: m.slice(0, FULL), soft: m.slice(5, 8), slot: m.slice(8, 11), alike: m.slice(11, 16), f: flagsOf(m), s: stateOf(m) }));
    const byKey = new Map(), lost = new Map(list(kept.lost, LEN).map((m) => [m.slice(0, FULL), m])), bare = new Set(list(kept.more, 4));
    for (const o of old) { const g = byKey.get(o.key); if (g) g.push(o); else byKey.set(o.key, [o]); }
    const one = (k) => times.get(k) === 1 && byKey.get(k)?.length === 1;
    const times = new Map(), sayers = leaves.filter((x) => !x.mute);
    for (const x of leaves) times.set(x.key, (times.get(x.key) || 0) + 1);
    // Elements that hold something that is not known.
    const mixed = new Set();
    for (const x of sayers) if (!byKey.get(x.key)?.some((o) => o.s === KNOWN)) for (let p = x.e; p && !mixed.has(p); p = up(p)) mixed.add(p);
    const many = new Map(), row = (x) => many.get(x.slot) > FEW;
    for (const x of sayers) many.set(x.slot, (many.get(x.slot) || 0) + 1);
    sayers.forEach((x, i) => {
      const g = byKey.get(x.key);
      if (!g) return;
      const at = (o) => [-3, -2, -1, 1, 2, 3].reduce((n, d) => { const y = sayers[i + d]; return n + (y && old[o.i + d]?.key === y.key ? (one(y.key) ? 4 : 1 / Math.abs(d)) : 0); }, 0);
      x.o = g.length === 1 ? g[0] : g.reduce((a, o) => at(o) > at(a) ? o : a);
      // By itself such a text tells nothing: it stands in one entry with something that is there once, or goes with what is around it.
      const near = [-3, -2, -1, 1, 2, 3].filter((d) => { const y = sayers[i + d]; const o = old[x.o.i + d]; return y && one(y.key) && o?.key === y.key && o.s === KNOWN; });
      if (one(x.key)) x.loose = x.few <= 3 && !near.length;
      else x.loose = !near.some((d) => { let c = x.e; while (c && !holds(c, sayers[i + d].e)) c = up(c); return c && !mixed.has(c); });
    });
    let known = 0, much = 0;
    for (const x of leaves) {
      const g = byKey.get(x.key), l = g ? null : lost.get(x.key);
      x.s = undefined;
      much += x.count;
      if (x.mute) x.s = -1;
      else if (g) {
        const fresh = g.find((o) => o.s !== KNOWN);
        if (fresh && !g.some((o) => o.s === KNOWN)) { x.s = fresh.s; x.changed = !!(fresh.f & CHANGED); }
        else x.s = x.loose ? -1 : KNOWN;
      } else if (l) { x.s = stateOf(l); x.changed = !!(flagsOf(l) & CHANGED); }
      else if (bare.has(x.key.slice(0, 4))) { x.bare = true; if (row(x)) x.s = KNOWN; }
      if (x.s === undefined && x.lines?.length > 1 && x.lines.every((k) => byKey.has(k) || bare.has(k.slice(0, 4)))) x.s = KNOWN;
      // Of a very long page the short ones are not kept.
      if (x.s === undefined && !x.bare && kept.big && x.few <= 3) x.s = -1;
      if (x.s === KNOWN || x.bare || (x.s === -1 && g)) known += x.count;
    }
    // Places that keep their text: one that did so before, or that has others like it that are as they were.
    const stood = new Map(), still = new Set(list(kept.still || '', 3));
    for (const x of sayers) if (x.o) stood.set(x.slot, (stood.get(x.slot) || 0) + 1);
    const stands = (x) => still.has(x.slot) || stood.get(x.slot) > 1;
    const here = new Set(leaves.map((x) => x.key)), used = new Set();
    const taken = new Set(leaves.map((x) => x.o));
    const gone = (o) => o && (!here.has(o.key) || (!taken.has(o) && byKey.get(o.key).length > times.get(o.key))), anchors = new Set(leaves.filter((x) => x.s >= 0 && x.o).map((x) => x.o));
    // What is not among the marks, run by run between things that are.
    for (let i = 0; i < leaves.length; i++) {
      if (leaves[i].s !== undefined) continue;
      let from = i - 1, to = i;
      while (from >= 0 && !(leaves[from].s >= 0 && leaves[from].o)) from--;
      while (to < leaves.length && !(leaves[to].s >= 0 && leaves[to].o)) to++;
      const were = [];
      const walk = (k, d) => { for (let n = 0; n < 60 && old[k] && !anchors.has(old[k]); n++, k += d) if (gone(old[k]) && !were.includes(old[k])) were.push(old[k]); };
      if (from >= 0) walk(leaves[from].o.i + 1, 1);
      if (to < leaves.length) walk(leaves[to].o.i - 1, -1);
      if (from < 0 && to >= leaves.length) were.push(...old.filter(gone));
      const run = leaves.slice(Math.max(0, from), to).filter((x) => x.s === undefined);
      const places = (x, k) => [letters(hash((leaves[from]?.key || '') + k, 4), 4), letters(hash((leaves[to]?.key || '') + (k - run.length), 5), 4)];
      const take = (x, test, act) => { if (x.s !== undefined) return; const o = were.find((w) => !used.has(w) && test(w)); if (o) { used.add(o); act(o); } };
      const flags = (x) => ABC.indexOf(x.mark[16]), shares = (x, o) => [...x.mark.slice(11, 16)].filter((c, k) => c === o.alike[k]).length;
      const changed = (x) => (o) => { x.s = FRESH; x.changed = true; x.was = o; };
      for (const x of run) take(x, (o) => o.soft === x.mark.slice(5, 8), (o) => { if (flags(x) & (PRICED | PROSE)) changed(x)(o); else { x.s = KNOWN; x.was = o; } });
      for (const x of run) take(x, (o) => x.few > 3 && !(o.f & SMALL) && shares(x, o) > 2, changed(x));
      for (const x of run) if (flags(x) & SMALL && !(flags(x) & PRICED)) take(x, (o) => o.f & SMALL && o.slot === x.slot, (o) => { x.s = KNOWN; x.was = o; });
      for (const x of run) {
        const mine = run.filter((y) => y.s === undefined && !y.was && y.slot === x.slot).length, theirs = were.filter((o) => !used.has(o) && o.slot === x.slot).length;
        if (mine === theirs && mine <= 2) take(x, (o) => o.slot === x.slot, (o) => { if (x.few < 7 || shares(x, o) > 1) changed(x)(o); else x.was = o; });
      }
      // In the place of another that it is not like, or with a number of its own, where nobody knows yet whether that place keeps its
      // text; and beside such a one, who said it.
      const left = run.filter((x) => x.s === undefined && !x.was), rest = were.filter((o) => !used.has(o)).sort((a, b) => a.i - b.i);
      if (left.length === rest.length && left.length < 3) left.forEach((x, k) => { x.after = rest[k]; });
      const unproven = (x) => early && (x.was || x.after) && x.s !== KNOWN && !(flags(x) & PRICED) && x.run[0].nodeType === 3 && !stands(x);
      for (const x of run) if (unproven(x)) x.doubt = x.few > 6 && shares(x, x.was || x.after) < 3 || (!x.dated && (x.was || x.after).soft === x.mark.slice(5, 8)) || !(flags(x) & PROSE) && (x.few > 4 && !shares(x, x.was || x.after) || x.run.some((n) => /\d/.test(n.data)));
      run.forEach((x, k) => { if (unproven(x) && !x.doubt && x.few <= 3) x.unsure = [run[k - 1], run[k + 1]].some((y) => { const c = y?.doubt && up(y.e); return c && c !== root && holds(c, x.e); }); });
      // One that was there before and went in between is no news, unless it took the place of another.
      for (const x of run) if (x.s === undefined) { x.s = x.bare ? KNOWN : FRESH; x.changed = false; }
      run.forEach((x, k) => { x.now = x.s === FRESH; if (!row(x) && (x.was || were.length >= run.length)) x.places = places(x, k); });
      i = to;
    }
    // A counter that stands alone, on a page where all else has moved; and the same words with another number, where there are no more of
    // them than there were.
    for (const x of leaves) {
      const soft = x.mark.slice(5, 11), f = ABC.indexOf(x.mark[16]);
      if (x.now && x.few > 3 && /\d/.test(x.run.map((n) => n.data).join('')) && !(f & (PRICED | PROSE))) {
        const were = old.filter((o) => o.soft + o.slot === soft).length;
        if (were && sayers.filter((y) => y.mark.slice(5, 11) === soft).length <= were) { x.s = KNOWN; x.now = false; }
      }
      if (x.now && f & SMALL && !(f & PRICED) && sayers.filter((y) => y.mark.slice(5, 11) === soft).length === 1 && old.some((o) => gone(o) && !used.has(o) && o.soft + o.slot === soft)) { x.s = KNOWN; x.now = false; }
    }
    quiet(leaves, old, here, early, sayers.filter((x) => x.s <= 0 || x.o).length > 0.3 * sayers.length);
    return { known, much, old, gone: old.filter((o) => !here.has(o.key) && !used.has(o)) };
  };

  // Places that are something else each time: few of them alike, and all of them other than the last time.
  const quiet = (leaves, old, here, early, same) => {
    const mine = new Map(), theirs = new Map(), met = new Map();
    const meet = (k, all) => { met.set(k, met.has(k) && k.length > 3 ? null : all); };
    for (const x of leaves) if (!x.mute) { const g = mine.get(x.slot); if (g) g.push(x); else mine.set(x.slot, [x]); }
    for (const o of old) theirs.set(o.slot, (theirs.get(o.slot) || 0) + 1);
    // A column of a table in which every number is another now is one of readings, and none of prices that somebody set.
    for (const g of mine.values()) if (g.length > 2 && g[0].cell && g.filter((x) => x.was || x.noise).length > 0.8 * g.length) for (const x of g) if (x.s > 0) { x.s = KNOWN; x.noise = true; }
    // By the names of the place, and by what is around it.
    for (const [slot, g] of mine) if (g.length <= FEW && theirs.has(slot) && theirs.get(slot) <= FEW && g.every((x) => x.was || x.now)) meet(slot, g);
    for (const x of leaves) if (x.places && (x.was || x.now)) for (const k of x.places) meet(k, [x]);
    if (early && same) {
      if (begun) for (const k of Object.keys(kept.noise)) if (!met.get(k)) { kept.noise[k] -= 3; if (kept.noise[k] <= 0) delete kept.noise[k]; }
      for (const [k, g] of met) if (g) kept.noise[k] = Math.min(9, (kept.noise[k] || 0) + 1);
    }
    for (const [k, g] of met) if (g && (kept.noise[k] || 0) >= (g.some((x) => ABC.indexOf(x.mark[16]) & PRICED) ? 4 : 2)) for (const x of g) if (x.s > 0) { x.s = KNOWN; x.noise = true; }
    for (const x of leaves) if ((x.doubt || x.unsure) && x.s === FRESH) x.s = KNOWN;
    if (early && same) {
      const other = new Set(leaves.filter((x) => x.was || x.now).map((x) => x.slot));
      kept.still = [...new Set([...leaves.filter((x) => x.o).map((x) => x.slot), ...list(kept.still || '', 3)])].filter((k) => !other.has(k)).slice(0, 300).join('');
    }
    const all = Object.entries(kept.noise);
    if (all.length > 120) kept.noise = Object.fromEntries(all.sort((a, b) => b[1] - a[1]).slice(0, 80));
    for (const x of leaves) if (x.s === FRESH && (turns.get(x.e) > 1 || x.run.some((n) => turns.get(n.parentNode) > 1))) { kept.noise[x.slot] = 9; x.s = KNOWN; }
  };
)js",
LR"js(
  // ---- Parts, as a person sees them ----

  // An entry of its own, not one more paragraph.
  const entry = (e) => {
    const t = tagOf(e);
    if (FLOW.has(t) || INLINE.has(t)) return false;
    if (t === 'article' || t === 'tr') return true;
    if (e.querySelector(HEADS)) return true;
    const links = [...e.querySelectorAll('a[href]')].reduce((n, a) => n + text(a).trim().length, 0), all = text(e).trim().length;
    if (t === 'li') return links > 0.4 * all || e.querySelectorAll('p,div').length > 1;
    return e.classList.length > 0 || !!e.id || t.includes('-');
  };
  const kin = (a, b) => tagOf(a) === tagOf(b) && (a.classList.length === 0 ? b.classList.length === 0 : [...a.classList].some((c) => b.classList.contains(c)) || nameOf(a).replace(/#.*/, '') === nameOf(b).replace(/#.*/, ''));
  // How the row of a table is built: an entry can have two that are not alike.
  const built = (e) => tagOf(e) === 'tr' ? [...e.cells].map((c) => c.colSpan).join() : '';
  const partsOf = (leaves) => {
    const has = new Map();
    for (const x of leaves) {
      if (x.s < 0) continue;
      for (let p = x.e; p; p = up(p)) {
        const r = has.get(p) || { old: 0, now: 0 };
        if (x.s === KNOWN) r.old++; else r.now++;
        has.set(p, r);
        if (p === root) break;
      }
    }
    const units = [], seen = new Set();
    leaves.forEach((x, i) => {
      if (!(x.s > 0) || seen.has(x)) return;
      let e = x.e;
      if (e === root || has.get(e).old) { units.push({ e, loose: [x], at: i, to: i }); return; }
      for (let p = up(e); p && p !== root && p !== document.body && !has.get(p)?.old; p = up(p)) e = p;
      const mine = leaves.filter((y) => y.s && holds(e, y.e));
      mine.forEach((y) => seen.add(y));
      units.push({ e, at: i, to: leaves.lastIndexOf(mine[mine.length - 1]) });
    });
    // One that is a list of entries is each of them.
    const split = (u) => {
      if (u.loose) return [u];
      let e = u.e;
      for (;;) {
        const kids = [...(e.shadowRoot || e).children].filter((c) => has.get(c)?.now), items = kids.filter(entry);
        if (kids.length === 1 && !FLOW.has(tagOf(kids[0]))) { e = kids[0]; continue; }
        if (kids.length === 1 && /^(ul|ol|table|tbody)$/.test(tagOf(kids[0]))) { e = kids[0]; continue; }
        const share = items.reduce((n, c) => n + text(c).length, 0);
        if (items.length < 2 || !items.every((c) => kin(c, items[0])) || share < 0.7 * text(e).length) return [u];
        return items.flatMap((c) => { return split({ e: c, at: leaves.findIndex((y) => holds(c, y.e)), to: leaves.findLastIndex((y) => holds(c, y.e)) }); });
      }
    };
    const parts = [];
    let last = null;
    for (const u of units.flatMap(split)) {
      // Paragraphs one after another are one part; a heading begins the next.
      const level = /^h[1-6]$/.test(tagOf(u.e)) ? +tagOf(u.e)[1] : tagOf(u.e) === 'dt' ? 7 : 0, rows = built(u.e);
      const flows = u.loose || !entry(u.e);
      let near = last && up(last.last) === up(u.e);
      if (near) for (let k = last.to + 1; k < u.at; k++) if (leaves[k].s === KNOWN) near = false;
      if (near && last.flows && flows && !u.loose && !(level && last.level && level <= last.level) && !(level && !last.level)) {
        last.els.push(u.e); last.last = u.e; last.to = u.to; last.flows = flows; last.level ||= level;
        continue;
      }
      if (near && rows && last.rows && !last.rows.includes(rows)) { last.els.push(u.e); last.last = u.e; last.to = u.to; last.rows.push(rows); continue; }
      last = { els: [u.e], loose: u.loose, last: u.e, at: u.at, to: u.to, flows, level, rows: rows ? [rows] : null };
      parts.push(last);
    }
    const out = [], rows = new Set();
    for (const p of parts) {
      p.leaves = leaves.slice(p.at, p.to + 1).filter((x) => x.s > 0 && (p.loose ? p.loose.includes(x) : p.els.some((e) => holds(e, x.e))));
      if (!p.leaves.length) continue;
      if (p.els.length === 1 && !p.loose) p.els[0] = row(p.els[0]);
      if (rows.has(p.els[0]) && !p.loose) { const q = out.find((o) => o.els[0] === p.els[0]); q.leaves.push(...p.leaves); continue; }
      rows.add(p.els[0]);
      p.changed = p.leaves.reduce((n, x) => n + (x.changed ? x.count + 1 : -x.count), 0) > 0;
      out.push(p);
    }
    return out;
  };
  // The row a cell or a word in it is part of: what stands beside it and is no higher.
  const row = (e) => {
    const tr = e.closest('tr');
    if (tr && root.contains(tr) && !tr.querySelector('table') && tr.cells.length > 1) return tr;
    const high = e.getBoundingClientRect().height;
    let out = e;
    for (let p = up(e), n = 0; p && p !== root && p !== document.body && n < 5; p = up(p), n++) {
      const r = p.getBoundingClientRect();
      if (r.height > 1.5 * high + 8) break;
      out = p;
    }
    return out;
  };
  const shows = (p) => p.leaves.some((x) => x.e.checkVisibility({ visibilityProperty: true, opacityProperty: true }));
  const lies = (e) => { for (let p = e; p && p !== document.documentElement; p = up(p)) if (/^(fixed|sticky)$/.test(getComputedStyle(p).position)) return true; return false; };
  // An ad, or something that lies over the page.
  const none = (p) => {
    if (lies(p.els[0])) return true;
    for (let e = p.els[0], n = 0; e && e !== root && n < 3; e = up(e), n++) if (text(e).length < 0.3 * whole && paid(e)) return true;
    return p.leaves.reduce((n, x) => n + x.count, 0) < 3 && !p.leaves.some((x) => ABC.indexOf(x.mark[16]) & PRICED);
  };

  // ---- A visit ----

  let parts = [], most = false, begun = false, silent = false, other = false, cur = -1, there = false, gliding = true;
  let ended = false, ahead = 0, looks = 0, began = 0, acted = -1e9, scrolled = -1e9, whenHere = 0, pages = 0;
  const time = () => Date.now() + ahead;

  // The address without the number of its page in a thread or a list, and that number: as page_of in src/store/page_news.iyi.
  const PAGE = /[/-](?:page|pages|seite|pagina|sayfa|strona|pag)[-_/]?(\d{1,6})(?=[/.]|$)/i, ASKS = /^(page|pg|paged|pagenum|pageno|page_no|seite|pagina|sayfa|strona|cpage|start|st|offset)$/i;
  const pageOf = (href) => {
    const u = new URL(href, location.href);
    let n = 1, path = u.pathname.replace(PAGE, (all, d) => { n = +d; return ''; }).replace(/\/+$/, ''), asks = [];
    for (const [k, v] of u.searchParams) if (ASKS.test(k) && /^\d{1,7}$/.test(v)) n = +v; else asks.push(k + '=' + v);
    return [u.host + path, asks, n];
  };
  // The last page that this one has links to.
  const topPage = () => {
    const [mine, asks, n] = pageOf(location.href);
    let most = n;
    for (const a of document.querySelectorAll('a[href*="' + CSS.escape(location.pathname.split(/[/.]/).filter(Boolean)[0] || '') + '"],a[href^="?"],link[rel="next"]')) {
      let p; try { p = pageOf(a.getAttribute('href')); } catch { continue; }
      if (p[0] === mine && p[2] > most && p[2] < 1e6 && p[1].filter((x) => !asks.includes(x)).length < 2) most = p[2];
    }
    return [n, most];
  };

  // Notes which page of a thread this is, and how many more there are than at the last visit.
  const paged = (ends) => {
    const [n, top] = topPage();
    if (!kept.pages.includes(n)) kept.pages = [...kept.pages, n].slice(-60);
    if (kept.first) kept.top = Math.max(kept.top, top);
    // Only of one that was the last page, and where what is new stands at the end.
    pages = ends && n === kept.top && top < 1000 ? top - n : 0;
  };
  // What was seen in the last visit is known now, if it was one.
  const fold = () => {
    begun = true;
    const read = kept.here >= HERE || kept.first, came = kept.here > 0;
    kept.here = 0;
    held.clear();
    // A glance eats nothing; where there was nothing to eat, it is the day to count from.
    if (!read) {
      if (came && !kept.lost && list(kept.marks, LEN).every((m) => stateOf(m) === KNOWN)) kept.at = kept.load;
      return;
    }
    kept.first = false;
    let left = false;
    const all = kept.tries + 1 >= TRIES;
    const turn = (m) => { const s = stateOf(m); if (s === SEEN || (s === FRESH && all)) return withState(m, KNOWN); if (s === FRESH) left = true; return m; };
    kept.marks = list(kept.marks, LEN).map(turn).join('');
    const lost = list(kept.lost, LEN).map(turn);
    kept.more = (lost.filter((m) => stateOf(m) === KNOWN).map((m) => m.slice(0, 4)).join('') + kept.more).slice(0, 4 * BARE);
    kept.lost = lost.filter((m) => stateOf(m) !== KNOWN).join('');
    kept.top = Math.max(kept.top, ...kept.pages);
    if (left) kept.tries++; else { kept.tries = 0; kept.at = kept.load; }
  };

  // The marks become those of the page as it is now, with their states; what is no longer there stays known for a while.
  const store = (leaves, old) => {
    const here = new Set(leaves.map((x) => x.key)), said = leaves.filter((x) => !x.mute);
    const missing = old.filter((o) => !here.has(o.key));
    const lost = new Map(list(kept.lost, LEN).filter((m) => !here.has(m.slice(0, FULL))).map((m) => [m.slice(0, FULL), m]));
    for (const o of missing) if (o.s !== KNOWN && !(o.f & SMALL)) lost.set(o.key, o.m);
    let marks = said.map((x) => withState(x.mark, Math.max(0, x.s), x.changed)), rest = [];
    if (marks.length > WHOLE) {
      // Of a long page the beginning, the end and what is new are kept whole.
      const half = WHOLE >> 1, keep = (m, i) => i < half || i >= marks.length - half || stateOf(m) !== KNOWN;
      rest = marks.filter((m, i) => !keep(m, i) && !(said.length > WHOLE + BARE && said[i].few <= 3)).map((m) => m.slice(0, 4));
      marks = marks.filter(keep).slice(0, 2 * WHOLE);
    }
    const bare = new Set([...rest, ...missing.filter((o) => o.s === KNOWN).map((o) => o.m.slice(0, 4)), ...list(kept.more, 4)]);
    kept.marks = marks.join('');
    kept.more = [...bare].slice(0, BARE).join('');
    kept.lost = [...lost.values()].slice(-200).join('');
    kept.big = said.length > WHOLE + BARE;
  };

  let made = '';
  const keep = () => { if (!kept || other) return; const s = JSON.stringify(kept); if (s !== made) { made = s; tell('{"keep":' + s + '}'); } };

  // Looks at the page as it is, and tells what is new in it.
  const look = () => {
    if (!kept || !document.body) return;
    const t0 = performance.now(), early = looks === 0, leaves = scan();
    if (!leaves.some((x) => !x.mute)) { if (early) wait(600); return; }
    if (kept.first && !kept.marks) { store(leaves.map((x) => (x.s = x.mute ? -1 : KNOWN, x)), []); kept.size = leaves.reduce((n, x) => n + x.count, 0); looks++; paged(false); keep(); tellNews(); return; }
    // Not all there yet: an app that fetches what it shows.
    if (early && !kept.first && leaves.reduce((n, x) => n + x.count, 0) < 0.25 * kept.size && performance.now() - began < 6000) { wait(600); return; }
    const was = compare(leaves, early);
    // A sign-in, an error or a check in the page's place: nothing is learned from it.
    if (early && was.much < 0.25 * kept.size && was.known < 0.1 * was.much) { other = true; parts = []; tellNews(); return; }
    other = false;
    const now = performance.now(), late = !early && now - began > 10000;
    const quietly = silent || (late && now - acted < 5000), arrived = late && there && now - scrolled > 4000;
    if (kept.first) { for (const x of leaves) if (x.s > 0 && (there || quietly)) x.s = KNOWN; }
    if (quietly) for (const x of leaves) if (x.now || (silent && x.s > 0)) x.s = KNOWN;
    // What fills the end of a list: older things that came up as others went, or as the user scrolled on.
    const lastly = new Map(), tail = [];
    leaves.forEach((x, i) => { if (x.s === KNOWN && !x.mute) lastly.set(x.slot, i); });
    leaves.forEach((x, i) => { if (x.now && x.s === FRESH && (tail.length || lastly.get(x.slot) < i)) tail.push(x); });
    if (tail.length) {
      let fills = !early && !kept.closed && now - scrolled < 4000;
      if (early && was.gone.length) {
        // As many of the kind went as came, and not only from the beginning, as in a list that moves on.
        const came = new Map(), went = new Map(), begins = new Set(), left = new Set(was.gone);
        for (const x of tail) if (lastly.has(x.slot)) came.set(x.slot, (came.get(x.slot) || 0) + 1);
        for (const o of was.old) if (!left.has(o)) begins.add(o.slot); else if (begins.has(o.slot)) went.set(o.slot, (went.get(o.slot) || 0) + 1);
        fills = [...came].every(([slot, n]) => (went.get(slot) || 0) >= 0.6 * n);
      }
      if (fills) for (const x of tail) x.s = KNOWN;
      // It went on after its end was thought to be seen.
      if (!early && ended && now - scrolled < 8000) kept.closed = ended = false;
    }
    if (kept.big) for (let i = 0, n = 0; i <= leaves.length; i++) if (leaves[i]?.now) n++; else { if (n > 60) for (let k = i - 1; k >= i - n && k >= 0; k--) if (leaves[k].now) leaves[k].s = KNOWN; if (leaves[i]?.s === KNOWN) n = 0; }
    if (arrived) for (const x of leaves) if (x.now && x.s === FRESH) held.add(x.key);
    const all = partsOf(leaves);
    for (const p of all) if (none(p)) for (const x of p.leaves) x.s = KNOWN;
    const news = all.filter((p) => p.leaves[0].s !== KNOWN);
    const sayers = leaves.filter((x) => !x.mute && x.s >= 0), fresh = sayers.filter((x) => x.s > 0), sum = (a) => a.reduce((n, x) => n + x.count, 0);
    most = news.length > 2 && fresh.length > 0.5 * sayers.length && sum(fresh) > 0.8 * sum(sayers);
    if (early || leaves.some((x) => x.now)) kept.load = time();
    const before = leaves.findIndex((x) => x.s > 0), old = leaves.filter((x) => x.s === KNOWN && !x.mute).length;
    paged(before < 0 || leaves.filter((x, i) => i > before && x.s === KNOWN && !x.mute).length < 0.2 * old);
    kept.size = Math.max(was.much, 0.5 * kept.size | 0);
    store(leaves, was.old);
    const mine = parts[cur]?.els[0];
    parts = news.filter((p) => p.leaves.some((x) => !held.has(x.key)) && shows(p)).slice(0, 300);
    unseen = news;
    cur = mine ? parts.findIndex((p) => p.els[0] === mine) : -1;
    looks++;
    cost = performance.now() - t0;
    keep();
    tellNews();
    run();
  };
  let unseen = [], cost = 0, spoken = '';
  const nameOfPart = (p) => p ? (p.loose ? p.loose[0].run.map((n) => n.data).join('') : text(p.els[0])).replace(/\s+/g, ' ').trim().slice(0, 90) : '';
  const state = () => JSON.stringify({ n: most ? 0 : parts.length, fresh: parts.filter((p) => !p.changed).length, changed: parts.filter((p) => p.changed).length, most, pages, since: kept?.at || 0, cur, name: nameOfPart(parts[cur]), back: looks > 0 && !kept?.first && !other });
  const tellNews = () => { const s = state(); if (s !== spoken) { spoken = s; tell('{"news":' + s + '}'); } };
)js",
LR"js(
  // ---- When ----

  // The page is looked at once it has loaded and has been still for a moment, at the latest after a few seconds, and again when it has
  // changed.
  const STILL = 700, LATEST = 4500, LOOK = { childList: true, subtree: true, characterData: true, characterDataOldValue: true };
  let timer = 0, due = 0;
  const wait = (ms) => { clearTimeout(timer); timer = setTimeout(() => { timer = 0; due = 0; look(); }, ms); };
  const soon = () => {
    if (!kept || document.readyState !== 'complete' && performance.now() < 8000) return;
    const now = performance.now();
    due ||= now + (looks ? 2000 : LATEST);
    wait(Math.max(0, Math.min(Math.max(STILL, 12 * cost), due - now)));
  };
  const watch = new MutationObserver((all) => {
    let real = false;
    for (const m of all) {
      const e = m.type === 'characterData' ? m.target.parentElement : m.target;
      if (!e || !e.isConnected || (root && !root.contains(e) && !e.contains(root) && !(e.getRootNode() instanceof ShadowRoot))) continue;
      real = true;
      if (document.readyState !== 'complete' || performance.now() - acted < 3000) continue;
      const out = m.type === 'characterData' ? m.oldValue : [...m.removedNodes].map(text).join('');
      const into = m.type === 'characterData' ? m.target.data : [...m.addedNodes].map(text).join('');
      // The same box with other words in it.
      if (out.trim().length < 3 || into.trim().length < 3 || out === into) continue;
      turns.set(e, (turns.get(e) || 0) + 1);
      for (const c of e.children) turns.set(c, turns.get(e));
    }
    if (real) soon();
  });

  let seenTimer = 0, last = 0;
  // Notes what stood in view for two seconds while the user was there, and how long that was.
  const sees = () => {
    const now = performance.now(), dt = Math.min(1000, now - last);
    last = now;
    if (!there || !kept) return;
    const before = kept.here;
    kept.here = +(kept.here + dt / 1000).toFixed(1);
    kept.last = time();
    let news = false;
    for (const p of unseen) {
      if (p.seen) continue;
      const b = placeOf(p);
      const v = b ? Math.min(b[3], innerHeight) - Math.max(b[1], 0) : 0;
      p.for = v > Math.min(0.6 * (b ? b[3] - b[1] : 1), 0.4 * innerHeight) ? (p.for || 0) + dt : 0;
      if (p.for < 2000) continue;
      p.seen = news = true;
      const keys = new Set(p.leaves.map((x) => x.key));
      kept.marks = list(kept.marks, LEN).map((m) => stateOf(m) === FRESH && keys.has(m.slice(0, FULL)) ? withState(m, SEEN, flagsOf(m) & CHANGED) : m).join('');
    }
    const el = document.scrollingElement;
    if (el && looks && el.scrollTop + innerHeight > el.scrollHeight - 80 && now - scrolled > 1500) { if (!ended) { ended = kept.closed = true; news = true; } }
    if (news || (before < HERE && kept.here >= HERE) || Math.floor(before / 20) !== Math.floor(kept.here / 20)) keep();
  };
  const onScroll = () => { scrolled = performance.now(); };
  const onAct = (e) => { if (e.isTrusted && (e.type !== 'keydown' || e.key === 'Enter')) acted = performance.now(); };
  const HEAR = { capture: true, passive: true };

  // ---- Where ----

  // The place of a part in the view, cut by what it scrolls in: [left, top, right, bottom], null for one that is not to be seen.
  const placeOf = (p) => {
    let b = null;
    const add = (r) => { if (r && r[2] - r[0] > 1 && r[3] - r[1] > 1) b = b ? [Math.min(b[0], r[0]), Math.min(b[1], r[1]), Math.max(b[2], r[2]), Math.max(b[3], r[3])] : [...r]; };
    if (p.loose) {
      for (const x of p.loose) for (const n of x.run) if (n.isConnected) { const r = document.createRange(); r.selectNodeContents(n); const t = r.getBoundingClientRect(); add([t.left, t.top, t.right, t.bottom]); }
    } else for (const e of p.els) {
      if (!e.isConnected) continue;
      const r = e.getBoundingClientRect();
      // The words, where the element is wider than what it shows.
      if (!r.width || !r.height) add(boxOf(e, { n: 300 })); else add(r.top < 2 * innerHeight && r.bottom > -innerHeight ? inner(p, e, r) : [r.left, r.top, r.right, r.bottom]);
    }
    if (!b) return null;
    const l = p.els[0], list0 = tagOf(l) === 'li' ? up(l) : null;
    if (list0 && !p.loose) {
      p.bullet ??= (() => { const s = getComputedStyle(l); return s.display === 'list-item' && s.listStyleType !== 'none' && s.listStylePosition === 'outside'; })();
      if (p.bullet) b[0] = Math.min(b[0], Math.max(list0.getBoundingClientRect().left, b[0] - 24));
    }
    for (let e = up(p.els[0]); e && e !== document.body && e !== document.documentElement; e = up(e)) {
      if (e.scrollHeight <= e.clientHeight + 1 && e.scrollWidth <= e.clientWidth + 1) continue;
      if (getComputedStyle(e).overflowY === 'visible') continue;
      const r = e.getBoundingClientRect();
      b = [Math.max(b[0], r.left), Math.max(b[1], r.top), Math.min(b[2], r.right), Math.min(b[3], r.bottom)];
    }
    return b[2] - b[0] > 1 && b[3] - b[1] > 1 ? b : null;
  };
  // How far in from its element a part's own box begins, looked up now and then as it does not change by scrolling.
  const inner = (p, e, r) => {
    p.in ||= new Map();
    let d = p.in.get(e);
    if (!d || d.w !== r.width || d.h !== r.height) {
      const b = boxOf(e, { n: 400 });
      d = { w: r.width, h: r.height, d: b ? [b[0] - r.left, b[1] - r.top, b[2] - r.right, b[3] - r.bottom] : [0, 0, 0, 0] };
      p.in.set(e, d);
    }
    return [r.left + d.d[0], r.top + d.d[1], r.right + d.d[2], r.bottom + d.d[3]];
  };
  // Without what lies over it at its top and its foot, as a bar that stays there does.
  const bare = (p, b) => {
    const x = Math.min(innerWidth - 2, Math.max(1, b[0] + Math.min(12, (b[2] - b[0]) / 2)));
    const mine = (y) => { const e = deepest(x, y); return !e || p.els.some((q) => holds(q, e) || holds(e, q)) || !lies(e); };
    let top = Math.max(b[1], 0), foot = Math.min(b[3], innerHeight);
    for (let n = 0; n < 24 && top < foot && !mine(top + 1); n++) top += 8;
    for (let n = 0; n < 16 && foot > top && !mine(foot - 2); n++) foot -= 8;
    return foot - top > 3 ? [b[0], top === Math.max(b[1], 0) ? b[1] : top, b[2], foot === Math.min(b[3], innerHeight) ? b[3] : foot] : null;
  };
  const dark = (p) => {
    p.dark ??= (() => { const m = /rgba?\((\d+), (\d+), (\d+)/.exec(getComputedStyle(p.leaves[0].e).color); return m && (0.3 * m[1] + 0.59 * m[2] + 0.11 * m[3]) > 140 ? 1 : 0; })();
    return p.dark;
  };
  let follows = 0, places = '[]';
  const follow = () => {
    follows = requestAnimationFrame(follow);
    if (parts.some((p) => !p.els[0].isConnected)) { soon(); }
    const out = [];
    if (!most) parts.forEach((p, i) => {
      if (out.length >= 60) return;
      if (p.els[0].getBoundingClientRect().top > innerHeight + 200 || p.els[p.els.length - 1].getBoundingClientRect().bottom < -200) return;
      let b = placeOf(p);
      if (!b || b[3] < 0 || b[1] > innerHeight) return;
      b = bare(p, b);
      if (b) out.push([...px(b), dark(p), i === cur ? 1 : 0]);
    });
    const s = JSON.stringify(out);
    if (s !== places) { places = s; tell('{"at":' + s + '}', true); }
  };
  const run = () => {
    if (parts.length && !most) { if (!follows) follow(); return; }
    cancelAnimationFrame(follows);
    follows = 0;
    if (!parts.length && places !== '[]') { places = '[]'; tell('{"at":[]}', true); }
  };

  // ---- From one to the next ----

  let glide = 0;
  const to = (p) => {
    const e = p.loose ? p.loose[0].run[0].parentElement : p.els[0], b = placeOf(p) || [0, 0, 0, 0];
    const boxes = [];
    for (let x = up(e); x; x = up(x)) if (x.scrollHeight > x.clientHeight + 1 && (x === document.scrollingElement || /auto|scroll/.test(getComputedStyle(x).overflowY))) boxes.push([x, x.scrollTop]);
    if (!boxes.some(([x]) => x === document.scrollingElement) && document.scrollingElement) boxes.push([document.scrollingElement, document.scrollingElement.scrollTop]);
    const high = b[3] - b[1], at = high > 0.7 * innerHeight ? Math.min(96, 0.15 * innerHeight) : 0.24 * innerHeight;
    if (b[1] >= 60 && b[3] <= innerHeight - 24 && b[3] > b[1]) return;
    e.scrollIntoView({ block: 'start', behavior: 'instant' });
    const now = placeOf(p), main = boxes[0];
    if (now) main[0].scrollTo({ top: main[0].scrollTop + now[1] - at, behavior: 'instant' });
    if (!gliding) return;
    // From far away it comes the last bit of the way.
    const ends = boxes.map(([x, from]) => { const end = x.scrollTop, far = Math.max(-220, Math.min(220, from - end)); x.scrollTo({ top: end + far, behavior: 'instant' }); return [x, end, far]; });
    const t0 = performance.now();
    cancelAnimationFrame(glide);
    const step = () => {
      const k = Math.min(1, (performance.now() - t0) / 220), rest = (1 - k) ** 3;
      for (const [x, end, far] of ends) x.scrollTo({ top: end + far * rest, behavior: 'instant' });
      if (k < 1) glide = requestAnimationFrame(step);
    };
    step();
  };
  const go = (d, glides) => {
    gliding = !!glides;
    if (!parts.length || most) return state();
    if (cur < 0) {
      // The first press: down goes to the first part that is not above the view, up to the last one above it.
      const tops = parts.map((p) => placeOf(p)?.[1] ?? -1e9);
      const down = tops.findIndex((y) => y > -20), above = tops.findLastIndex((y) => y < -20);
      cur = d > 0 ? Math.max(0, down) : above < 0 ? parts.length - 1 : above;
    } else cur = (cur + d + parts.length) % parts.length;
    to(parts[cur]);
    spoken = state();
    return spoken;
  };

  // ---- Speaking with goodnet ----
)js",
PAGE_SPEAKS,
LR"js(
  // The user is at the page, or away from it. Back after a long while, it is another visit.
  const here = (on, now) => {
    if (now) ahead = now - Date.now();
    if (!!on === there) return;
    there = !!on;
    if (there && kept) {
      if (time() - kept.last > GAP && looks) { fold(); looks = 1; for (const p of unseen) p.seen = false; look(); }
      kept.last = time();
      last = performance.now();
    } else { if (timer) { clearTimeout(timer); timer = due = 0; look(); } keep(); }
    run();
  };
  // Begins: with what is kept of this page, or null to mark it now. on: the user is there. glide: moves softly.
  // moved: the page came by itself in the place of the one before, which may stand there for a while yet.
  const begin = (had, now, on, glides, moved) => {
    stop();
    ahead = now ? now - Date.now() : 0;
    gliding = !!glides;
    kept = had || { v: 1, salt: crypto.getRandomValues(new Uint32Array(1))[0], at: time(), load: time(), last: time(), here: 0, tries: 0, first: true, marks: '', more: '', lost: '', still: '', noise: {}, closed: false, big: false, size: 0, pages: [], top: 0 };
    salt = kept.salt; days = null;
    begun = false; silent = false; other = false; most = false; pages = 0;
    looks = 0; ended = false; cur = -1; parts = []; unseen = []; spoken = ''; made = ''; places = '[]'; began = performance.now();
    held.clear();
    if (had && time() - kept.last > GAP) fold();
    const [n] = pageOf(location.href).slice(2);
    // A page of the thread that was there and was never read: what is in it is not known, and not new either.
    if (had && kept.pages.length && !kept.pages.includes(n) && n <= kept.top) silent = true;
    there = !!on;
    if (there) kept.last = time();
    last = performance.now();
    watch.observe(document, LOOK);
    for (const k of ['pointerdown', 'keydown']) addEventListener(k, onAct, HEAR);
    addEventListener('scroll', onScroll, HEAR);
    addEventListener('load', soon, { once: true });
    seenTimer = setInterval(sees, 500);
    if (!had) look(); else if (!moved) soon();
    late = setTimeout(soon, moved ? 4000 : 8200);
    return kept.marks || had ? state() : '';
  };
    let late = 0;
  const stop = () => {
    watch.disconnect();
    clearInterval(seenTimer); clearTimeout(timer); clearTimeout(late);
    cancelAnimationFrame(follows); cancelAnimationFrame(glide);
    follows = timer = due = 0;
    for (const k of ['pointerdown', 'keydown']) removeEventListener(k, onAct, HEAR);
    removeEventListener('scroll', onScroll, HEAR);
    removeEventListener('load', soon);
    kept = null; parts = []; unseen = [];
  };
  globalThis.goodnetNews = Object.freeze({ begin, here, go, stop, state, next });
})();)js"};
