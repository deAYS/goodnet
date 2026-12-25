// The small browser the lessons happen in: a drawing of goodnet in the user's own layout, with four made-up tabs. It has
// one state (m) and draws all of it again after each change (draw); the tabs, the field and the open card keep their
// elements, so the focus and what moves stay. Nothing in it is a real page, and it reaches no real tab.
import { node, glyph, button } from './controls.js';
import { icon, motion } from './practice_draw.js';
import { sumOf } from './practice_sums.js';

export const PAGES = {
  mail: { title: 'Mail', letter: 'M', address: 'mail.test', head: 'Mail', lines: ['Two new letters.', 'Ada: The keys are under the green pot.', 'Library: Your book is ready to pick up.'],
    art: 'M22 26h76a8 8 0 0 1 8 8v48a8 8 0 0 1-8 8H22a8 8 0 0 1-8-8V34a8 8 0 0 1 8-8zM16 32l44 34 44-34' },
  bread: { title: 'Bread recipe', letter: 'B', address: 'kitchen.test/bread', head: 'Bread for beginners', lines: ['Mix flour, water, salt and yeast. Wait one hour.', 'Bake it for 35 minutes. Put butter on it while it is still warm.'],
    art: 'M18 62c0-24 20-34 42-34s42 10 42 34c0 6-4 9-8 9v17H26V71c-4 0-8-3-8-9zM42 44c5 4 6 9 4 15M60 41c5 4 6 9 4 15M78 44c5 4 6 9 4 15' },
  rome: { title: 'Trip to Rome', letter: 'R', address: 'trips.test/rome', head: 'Three days in Rome', lines: ['Go to the Colosseum early. It is quiet before nine.', 'Breakfast is coffee, bread and butter, at the bar.'],
    art: 'M14 92h92M20 92V44c0-6 80-14 80 2v46M20 58c26-6 54-6 80 0M32 92V78a7 7 0 0 1 14 0v14M53 92V77a7 7 0 0 1 14 0v15M74 92V78a7 7 0 0 1 14 0v14' },
  tea: { title: 'Tea shop', letter: 'T', address: 'teashop.test', head: 'Tea from six countries', lines: ['Green, black and white tea, in small bags.', 'We send it the same day.'],
    art: 'M26 48h58v18c0 14-12 24-29 24S26 80 26 66zM84 53h8a10 10 0 0 1 0 20h-9M22 98h66M44 38c-4-5 4-8 0-14M60 38c-4-5 4-8 0-14' },
};

const FIELD = { bar: 'Search tabs, bookmarks, history and commands', all: 'Find in all open tabs' };
const COMMANDS = [['New tab', 'Ctrl+T', 'plus'], ['New private window', 'Ctrl+Shift+N', 'mask'], ['Find in all tabs', 'Ctrl+Shift+F', 'find'], ['Copy page address', 'Ctrl+Shift+C', 'link'], ['Show QR code', '', 'out'], ['Practice the shortcuts', '', 'globe'], ['Pin or unpin tab', '', 'pin']];
const SHEET = [
  ['Tabs', [['New tab', 'Ctrl+T'], ['Bring back a tab', 'Ctrl+Shift+T'], ['Close tab', 'Ctrl+W'], ['Next tab', 'Ctrl+Tab'], ['Tab 1 to 8', 'Ctrl+1 to 8'], ['Last tab', 'Ctrl+9'], ['Menu of a tab', 'Shift+F10']]],
  ['Find', [['Address box', 'Ctrl+L'], ['Find anything', 'Ctrl+K'], ['Find in all tabs', 'Ctrl+Shift+F'], ['History', 'Ctrl+H'], ['Downloads', 'Ctrl+J'], ['Find on the page', 'Ctrl+F'], ['This list', 'F1']]],
  ['Page and window', [['Bookmark', 'Ctrl+D'], ['Copy clean link', 'Ctrl+Shift+C'], ['Print', 'Ctrl+P'], ['Private window', 'Ctrl+Shift+N'], ['Reload', 'Ctrl+R'], ['Zoom', 'Ctrl+Plus'], ['Full screen', 'F11']]],
];
const MENU = [['plus', 'New tab to the right'], ['reload', 'Reload'], null, ['pin', 'Pin tab'], ['mute', 'Mute tab'], ['out', 'Move tab to new window'], null, ['x', 'Close tab']];
const GLIDE = { duration: 220, easing: 'cubic-bezier(.2,.7,.2,1)' };
// The tab whose page the link of linked() leads to, and how long its card takes to grow into that tab (.mglass.kept).
export const PEEKED = 'tea';
const KEEP_MS = 230;

export const isAddress = (text) => /^[^\s]+\.[a-z]{2,}(\/\S*)?$/i.test(text.trim());

// text with the part that matches q bold (or marked), as nodes.
function matched(text, q, tag = 'b') {
  const at = q ? text.toLowerCase().indexOf(q.toLowerCase()) : -1;
  if (at < 0) return [text];
  return [text.slice(0, at), node(tag, null, text.slice(at, at + q.length)), text.slice(at + q.length)];
}

export function fav(id, letter) {
  return node('span', `fv ${PAGES[id] ? `f-${id}` : 'f-plain'}`, letter ?? PAGES[id].letter);
}

// The page of a tab: its words and its picture.
export function paper(id, mark = '') {
  const p = PAGES[id];
  const words = node('div', 'tx');
  words.append(node('h3', null, p.head));
  for (const line of p.lines) {
    const el = node('p');
    el.append(...matched(line, mark, 'mark'));
    words.append(el);
  }
  const art = node('div', 'art');
  art.append(glyph(p.art, 120, 120));
  return [words, art];
}

// The page about bread with a link in it.
export function linked() {
  const [words, art] = paper('bread');
  const link = node('button', 'ln', 'hot tea');
  link.type = 'button';
  link.setAttribute('role', 'link');
  const line = node('p', null, 'It goes well with ');
  line.append(link, '.');
  words.lastChild.replaceWith(line);
  return [words, art];
}

// What the command bar finds, best first; one row that searches the web when it finds nothing.
export function found(tabs, text) {
  const q = text.trim();
  if (!q) return [];
  const sum = sumOf(q);
  if (sum !== null) {
    const words = node('span');
    words.append(`${q} = `, node('b', null, sum.toLocaleString('en-US')));
    return [{ icon: icon('sum', 15), words, end: 'Answer', sum }];
  }
  const l = q.toLowerCase();
  const rows = [];
  const add = (row, title) => {
    row.words = node('span');
    row.words.append(...matched(title, q));
    rows.push(row);
  };
  for (const id of tabs) if (PAGES[id].title.toLowerCase().includes(l)) add({ icon: fav(id), end: 'Open tab', tab: id }, PAGES[id].title);
  for (const [name, title, end] of [['book', 'Bread rolls in 20 minutes', 'Bookmark'], ['clock', 'Why does bread rise?', 'History']]) if (title.toLowerCase().includes(l)) add({ icon: icon(name, 15), end }, title);
  for (const [title, keys, name] of COMMANDS) if (title.toLowerCase().includes(l)) add({ icon: icon(name, 15), end: keys || 'Command' }, title);
  if (rows.length) return rows.slice(0, 4);
  const words = node('span');
  words.append('Search the web for ', node('b', null, q));
  return [{ icon: icon('find', 15), words, end: 'Search' }];
}

// Every open tab that has the text, with the sentence it stands in.
export function inTabs(tabs, text) {
  const q = text.trim();
  if (q.length < 2) return [];
  const rows = [];
  for (const id of tabs) {
    for (const line of PAGES[id].lines) {
      const at = line.toLowerCase().indexOf(q.toLowerCase());
      if (at < 0) continue;
      const from = line.lastIndexOf('. ', at);
      const words = node('span');
      words.append(...matched(line.slice(from < 0 ? 0 : from + 2), q));
      rows.push({ icon: fav(id), words, end: PAGES[id].title, tab: id });
      break;
    }
  }
  return rows;
}

function rowOf(r, first) {
  const el = node('div', first ? 'cr on' : 'cr');
  r.words.className = 'sn';
  el.append(r.icon, r.words, node('span', 'k', r.end));
  return el;
}

export function makeBrowser(layout) {
  const el = node('div', 'mb');
  el.dataset.layout = layout;
  const top = node('div', 'mtop');
  const strip = node('div', 'mstrip');
  const tool = node('div', 'mtool');
  const field = node('div', 'mfield');
  const body = node('div', 'mbody');
  const side = node('div', 'mside');
  const area = node('div', 'marea');
  const page = node('div', 'mpage');
  const list = node('div');
  const over = node('div');
  // The mark that guests are watching: while they are, it ends that.
  const mark = node('button', 'mmark');
  mark.type = 'button';
  mark.append(icon('guests', 14), node('span', null, 'Done'));
  mark.setAttribute('aria-label', 'Guests are watching. Done, show them again');
  tool.append(icon('back'), icon('fwd'), icon('reload'), field, icon('star'), mark, icon('dots'));
  top.append(strip, tool);
  area.append(page);
  body.append(side, area);
  el.append(top, body, list, over);
  const home = layout === 'vertical' ? side : strip;
  const plus = node('span', 'mplus');
  plus.append(icon('plus', 15));
  const tabs = new Map();
  const m = {};
  let shown = '';
  let mode = '';
  // What lies over the page while a link is peeked at: the page dimmed, and the card.
  let glass = null;

  function reset() {
    Object.assign(m, { tabs: ['mail', 'bread', 'rome', 'tea'], on: 'tea', pins: [], over: '', field: false, text: '', mark: '', content: null, address: '', alias: null, aim: '', added: '', folded: false, guests: false });
  }

  function drawTab(id) {
    let t = tabs.get(id);
    if (!t) {
      t = node('button', 'mt');
      t.type = 'button';
      t.dataset.t = id;
      tabs.set(id, t);
    }
    const alias = id === m.on ? m.alias : null;
    const title = alias ? alias.title : PAGES[id].title;
    const pinned = m.pins.includes(id);
    t.className = ['mt', id === m.on && 'on', pinned && 'pin', m.aim === id && 'aim', m.added === id && 'new'].filter(Boolean).join(' ');
    t.tabIndex = m.aim === id ? 0 : -1;
    t.setAttribute('aria-label', m.guests && id !== m.on ? 'Tab, its name is hidden' : `Tab ${title}${pinned ? ', pinned' : ''}`);
    // What it shows stays the same elements while that is the same, so that it can fade.
    if (t.lastChild?.textContent !== title) t.replaceChildren(alias ? fav('', alias.letter) : fav(id), node('span', 'ti', title));
    return t;
  }

  function drawTabs() {
    const was = new Map([...tabs].filter(([, t]) => t.isConnected).map(([id, t]) => [id, t.getBoundingClientRect()]));
    const want = [...m.tabs.map(drawTab), plus];
    if (want.length !== home.children.length || want.some((t, i) => home.children[i] !== t)) {
      const had = document.activeElement;
      home.replaceChildren(...want);
      if (home.contains(had) && had !== document.activeElement) had.focus({ preventScroll: true });
    }
    // How many tabs wide the row is, for the layout that shares it with the address.
    strip.style.setProperty('--tabs', m.tabs.length - 0.65 * m.pins.length);
    m.added = '';
    if (motion() !== 'full') return;
    // A tab that moved slides to its new place.
    for (const id of m.tabs) {
      const a = was.get(id);
      const b = tabs.get(id).getBoundingClientRect();
      if (!a || !b.width || (Math.abs(a.left - b.left) < 1 && Math.abs(a.top - b.top) < 1)) continue;
      tabs.get(id).animate([{ transform: `translate(${a.left - b.left}px, ${a.top - b.top}px)` }, { transform: 'none' }], GLIDE);
    }
  }

  function input(name, hint) {
    const i = node('input');
    i.id = 'mi';
    i.autocomplete = 'off';
    i.spellcheck = false;
    i.placeholder = hint;
    i.setAttribute('aria-label', name);
    return i;
  }

  function drawField(keep) {
    field.classList.toggle('on', m.field);
    if (!m.field) field.replaceChildren(node('span', 'txt', m.address || PAGES[m.on].address));
    else if (!keep) field.replaceChildren(input('Search or enter address', 'Search or enter address'));
    const q = m.text.trim();
    const open = m.field && q !== '';
    list.className = open ? 'float sg' : '';
    if (!open) {
      list.replaceChildren();
      return;
    }
    const words = node('span');
    words.append(isAddress(q) ? 'Open ' : 'Search the web for ', node('b', null, q));
    const rows = [{ icon: icon(isAddress(q) ? 'globe' : 'find', 15), words, end: isAddress(q) ? 'Address' : 'Search' }];
    if ('tea shop'.includes(q.toLowerCase())) rows.push({ icon: fav('tea'), words: node('span', null, 'Tea shop'), end: 'History' });
    list.replaceChildren(...rows.map((r, i) => rowOf(r, i === 0)));
  }

  function barRows() {
    const all = m.over === 'all';
    const rows = all ? inTabs(m.tabs, m.text) : found(m.tabs, m.text);
    const box = node('div', 'rows');
    if (rows.length) box.append(...rows.map((r, i) => rowOf(r, i === 0)));
    else box.append(node('div', 'hint', !all ? 'Type to find a tab, a bookmark, a page you visited or a command' : m.text.trim().length > 1 ? 'No open tab has this word. Try butter.' : 'Type a word. goodnet looks in every open tab.'));
    const foot = node('div', 'ft');
    const does = node('span');
    does.append(node('b', null, 'Enter'), ` ${rows[0]?.sum !== undefined ? 'copy' : all ? 'go to the tab' : 'open'}`);
    foot.append(does);
    if (all && rows.length) foot.append(node('span', 'count', `In ${rows.length} of ${m.tabs.length} tabs`));
    return [box, foot];
  }

  function drawCard(keep) {
    if (keep && (m.over === 'bar' || m.over === 'all')) {
      // The line with the field stays where it is: taken out and put back, it would lose the focus.
      while (over.children.length > 1) over.lastChild.remove();
      over.append(...barRows());
      return;
    }
    if (m.over === shown && m.over !== '') return;
    over.removeAttribute('role');
    over.className = m.over === '' ? '' : `float ${m.over === 'menu' ? 'cm' : m.over === 'f1' ? 'f1' : 'cb'} in`;
    if (m.over === 'bar' || m.over === 'all') {
      const line = node('div', 'in1');
      line.append(icon('find', 15), input(m.over === 'all' ? 'Find in all tabs' : FIELD.bar, FIELD[m.over]));
      over.replaceChildren(line, ...barRows());
    } else if (m.over === 'menu') {
      over.setAttribute('role', 'menu');
      over.replaceChildren(...MENU.map((row) => {
        if (!row) return node('hr');
        const b = node('button');
        b.type = 'button';
        b.setAttribute('role', 'menuitem');
        if (row[0] === 'pin') b.dataset.pin = '';
        b.append(icon(row[0], 15), row[1]);
        return b;
      }));
    } else if (m.over === 'f1') {
      const head = node('div', 'top');
      head.append(node('span', null, 'Keyboard shortcuts'), node('i', null, 'F2 practice these'));
      const cols = node('div', 'cols');
      for (const [name, rows] of SHEET) {
        const col = node('div', 'col');
        col.append(node('h4', null, name));
        for (const [what, keys] of rows) {
          const r = node('div', 'r');
          r.append(node('span', null, what), node('span', null, keys));
          col.append(r);
        }
        cols.append(col);
      }
      over.replaceChildren(head, cols);
    } else {
      over.replaceChildren();
    }
  }

  function makeGlass() {
    const dim = node('div', 'mdim');
    dim.dataset.does = 'away';
    const card = node('div', 'mpeek');
    card.tabIndex = -1;
    card.setAttribute('role', 'group');
    card.setAttribute('aria-label', `Peek, ${PAGES[PEEKED].address}`);
    const row = node('div', 'prow');
    const keep = button('Keep as tab');
    keep.className = 'pkeep';
    keep.prepend(icon('keep', 14));
    keep.dataset.does = 'keep';
    const away = button('');
    away.className = 'paway';
    away.append(icon('x', 14));
    away.setAttribute('aria-label', 'Close the peek');
    away.dataset.does = 'away';
    row.append(icon('lock', 13), node('span', 'txt', PAGES[PEEKED].address), keep, away);
    const leaf = node('div', 'mpage');
    leaf.append(...paper(PEEKED));
    card.append(row, leaf);
    glass = node('div', 'mglass');
    glass.append(dim, card);
    area.append(glass);
  }

  // The card comes up; it goes down again, or grows into the page of the tab it has become.
  function drawPeek() {
    const up = m.over === 'peek';
    page.inert = up;
    if (up && !glass) makeGlass();
    if (!glass || glass.classList.contains('up') === up) return;
    glass.inert = !up;
    if (up) {
      glass.getBoundingClientRect();
      glass.classList.add('up');
      return;
    }
    if (m.on === PEEKED && motion() === 'full') {
      const old = glass;
      glass = null;
      old.classList.add('kept');
      setTimeout(() => old.remove(), KEEP_MS);
      return;
    }
    glass.classList.remove('up');
  }

  // The list under the field and the menu of a tab stand where their field and tab are.
  function place() {
    const box = (e) => {
      const a = el.getBoundingClientRect();
      const b = e.getBoundingClientRect();
      return { x: b.left - a.left, y: b.top - a.top, w: b.width, h: b.height, all: a };
    };
    list.style.cssText = '';
    over.style.cssText = '';
    if (list.className) {
      const f = box(field);
      list.style.left = `${f.x}px`;
      list.style.top = `${f.y + f.h + 3}px`;
      list.style.width = `${Math.min(f.w, 480 * unit())}px`;
    }
    const t = m.over === 'menu' && tabs.get(m.aim);
    if (t) {
      const b = box(t);
      const menu = over.getBoundingClientRect();
      const x = layout === 'vertical' ? b.x + 0.55 * b.w : b.x + 12 * unit();
      const y = layout === 'vertical' ? b.y + 0.7 * b.h : b.y + b.h - 4 * unit();
      over.style.left = `${Math.max(8, Math.min(x, b.all.width - over.offsetWidth - 8))}px`;
      over.style.top = `${Math.max(8, Math.min(y, b.all.height - (over.offsetHeight || menu.height) - 8))}px`;
    }
  }

  // One of the drawing's units in pixels: its text is 13 of them tall.
  const unit = () => parseFloat(getComputedStyle(el).fontSize) / 13;

  function draw() {
    const now = m.field ? 'field' : m.over;
    const old = el.querySelector('#mi');
    const keep = !!old && mode === now;
    mode = now;
    el.classList.toggle('folded', m.folded);
    el.classList.toggle('guests', m.guests);
    mark.tabIndex = m.guests ? 0 : -1;
    mark.inert = !m.guests;
    drawTabs();
    drawField(keep);
    page.replaceChildren(...(m.content ?? paper(m.on, m.mark)));
    if (m.over !== 'peek') drawCard(keep);
    drawPeek();
    shown = m.over;
    const i = el.querySelector('#mi');
    if (i && i.value !== m.text) i.value = m.text;
    place();
  }

  reset();
  return {
    el,
    m,
    page,
    reset,
    draw,
    place,
    tab: (id) => tabs.get(id),
    focusCard: () => glass?.querySelector('.mpeek').focus({ preventScroll: true }),
    focusField() {
      const i = el.querySelector('#mi');
      if (!i) return;
      i.focus({ preventScroll: true });
      i.setSelectionRange(i.value.length, i.value.length);
    },
  };
}
