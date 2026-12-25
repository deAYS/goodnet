// The Import section of the settings page. It scans once per page load, the first time the section is shown, and Look
// again scans on demand. Each profile is a row with its browser's icon and a tick for its bookmarks and one for its
// history; what it has none of has no tick. The foot of the card says what is ticked and starts the import, then shows
// its progress and what came over: import.status gives those, and the browser pushes when they change. Every name,
// count and line is written with textContent. A private window draws the section with its controls off.
import { send, onPush } from './bridge.js';
import { node, button, glyph, tick, TICK } from './controls.js';

export const IMPORT_WORDS = ['import', 'bookmarks', 'history', 'chrome', 'edge', 'dia', 'brave', 'vivaldi', 'firefox', 'profiles', 'extensions'];
const LEAD = 'Bring your bookmarks and history over from another browser.';
const SAFE = 'Passwords, cookies and cards are never read, so you sign in to your sites once more. Open tabs stay where they are.';
const LOCK = 'M5.2 7V5a2.8 2.8 0 0 1 5.6 0v2M4.8 7h6.4a1.8 1.8 0 0 1 1.8 1.8v3a1.8 1.8 0 0 1-1.8 1.8H4.8A1.8 1.8 0 0 1 3 11.8v-3A1.8 1.8 0 0 1 4.8 7';
const PRIVATE_NOTE = 'Private windows do not import.';
const NONE_FOUND = 'No other browser was found on this PC.';
const FINDING = 'Looking for other browsers…';
const NOTHING = 'Nothing is ticked.';
const FAILED = 'That did not work.';
const REFUSED = {
  nothing: NOTHING,
  private: PRIVATE_NOTE,
  token: 'That profile is out of date. Look again.',
  busy: 'Still looking at the browsers. Try again in a moment.',
};
const BUSY = 'Bringing it over';
const DONE = 'All here';
const MISSED = 'Not all of it came over';
const EXTENSIONS = 'Extensions you use there';
// The least time between two reads of the status: a run changes it many times a second, and a page may only send
// so many messages (the bridge refuses the rest).
const REFRESH_MS = 100;

function count(n) {
  return n.toLocaleString('en-US');
}

function things(n, one, many) {
  return `${count(n)} ${n === 1 ? one : many}`;
}

// The browser's lines name a profile "Dia, Default" and count what was skipped; the common profile's name and a
// count of none say nothing here.
function plain(line) {
  return line.replaceAll(', Default', '').replace(' Skipped 0.', '');
}

// The icon of the row's browser, only from a PNG data address; else the first letter of its name.
function tile(name, src) {
  if (typeof src === 'string' && src.startsWith('data:image/png;base64,')) {
    const img = node('img', 'bico');
    img.width = 32;
    img.height = 32;
    img.alt = '';
    img.src = src;
    return img;
  }
  const t = node('span', 'ext', [...name][0] ?? '');
  t.setAttribute('aria-hidden', 'true');
  return t;
}

// Draws the section into box, with Look again in its heading. readOnly is true in a private window. Returns what the
// settings search asks of the section.
export function mountImport(box, { readOnly, head }) {
  const haystack = ['Import', LEAD, ...IMPORT_WORDS].join(' ').toLowerCase();
  const again = button('Look again', 'plain', () => scan());
  again.disabled = readOnly;
  head.append(again);

  const card = node('div', 'card');
  const list = node('div', 'ilist');
  const foot = node('div', 'ifoot');
  const badge = node('span', 'okdot');
  badge.append(glyph(TICK, 10, 12));
  const words = node('div', 'igrow');
  words.setAttribute('aria-live', 'polite');
  const title = node('div', 'ititle');
  const status = node('div', 'istat');
  const bar = node('div', 'ibar');
  bar.setAttribute('role', 'progressbar');
  bar.setAttribute('aria-label', BUSY);
  const fill = node('i');
  bar.append(fill);
  words.append(title, status, bar);
  const runBtn = button('Import', 'primary', () => run());
  const cancelBtn = button('Cancel', '', () => cancel());
  foot.append(badge, words, cancelBtn, runBtn);
  card.append(list, foot);

  const safe = node('p', 'isafe');
  safe.append(glyph(LOCK, 16, 15), node('span', null, SAFE));
  const reinstall = node('div');
  box.append(node('p', 'lead', LEAD), card, safe, reinstall);

  let rows = new Map();
  let running = false;
  let found = false;
  // The icons the answers to a scan had, by browser: a status has none.
  const icons = new Map();
  // A tick or another look after a run: the foot says what is ticked again, no more what came over.
  let ticked = false;

  // Draws the foot: a line, and over it a title when there is one; ok draws the round tick, part (0 to 100) the bar.
  function say(line, { over = '', ok = false, part = null } = {}) {
    title.textContent = over;
    title.hidden = over === '';
    status.textContent = line;
    badge.hidden = !ok;
    bar.hidden = part === null;
    if (part !== null) {
      fill.style.width = `${part}%`;
      bar.setAttribute('aria-valuenow', String(part));
    }
  }

  // Ticks one kind of one profile; the page's ticks follow what the browser answers.
  async function change(token, kind, on) {
    const reply = await send('import.tick', { profile: token, kind, on });
    if (!reply.ok) {
      say(REFUSED[reply.code] || FAILED);
      return;
    }
    ticked = true;
    apply(reply.data);
  }

  function profileRow(p) {
    const r = node('div', 'irow');
    const names = node('div', 'igrow');
    const name = node('div', 'sn', p.browser);
    if (p.name !== 'Default') name.append(node('span', 'ever', p.name));
    names.append(name);
    if (p.note) names.append(node('div', 'snote', p.note));
    const ticks = node('div', 'iticks');
    const sync = {};
    const make = (n, kind, one, many, on) => {
      if (n < 0) return null;
      const b = tick([node('b', null, count(n)), ` ${n === 1 ? one : many}`], on, (next) => change(p.token, kind, next));
      b.dataset.kind = kind;
      ticks.append(b);
      return b;
    };
    sync.bookmarks = make(p.bookmarks, 'bookmarks', 'bookmark', 'bookmarks', p.bookmarks_on);
    sync.history = make(p.visits, 'history', 'visit', 'visits', p.history_on);
    if (p.icon) icons.set(p.browser, p.icon);
    r.append(tile(p.browser, icons.get(p.browser)), names, ticks);
    list.append(r);
    return sync;
  }

  // Draws the profiles of a scan, one row each, in the browser's order.
  function draw(data) {
    list.replaceChildren();
    rows = new Map();
    for (const p of data.profiles) rows.set(p.token, profileRow(p));
  }

  // What is ticked: "18 bookmarks and 33,671 visits".
  function total(profiles) {
    let marks = 0;
    let visits = 0;
    for (const p of profiles) {
      if (p.bookmarks_on && p.bookmarks > 0) marks += p.bookmarks;
      if (p.history_on && p.visits > 0) visits += p.visits;
    }
    const parts = [];
    if (marks) parts.push(things(marks, 'bookmark', 'bookmarks'));
    if (visits) parts.push(things(visits, 'visit', 'visits'));
    return parts.join(' and ');
  }

  // Applies a status: the ticks, the buttons, and the foot's line, progress or summary. Another window may have scanned
  // since: the rows are then drawn again, for that scan's profiles.
  function apply(data) {
    if (found && (rows.size !== data.profiles.length || data.profiles.some((p) => !rows.has(p.token)))) draw(data);
    running = data.running === true;
    if (running) ticked = false;
    for (const p of data.profiles) {
      const sync = rows.get(p.token);
      if (!sync) continue;
      for (const [b, on] of [[sync.bookmarks, p.bookmarks_on], [sync.history, p.history_on]]) {
        if (!b) continue;
        b.setAttribute('aria-pressed', on ? 'true' : 'false');
        b.disabled = readOnly || running;
      }
    }
    const sum = total(data.profiles);
    const done = !running && !ticked && data.summary !== '';
    runBtn.hidden = running || (found && data.profiles.length === 0);
    runBtn.disabled = readOnly || !found || sum === '';
    runBtn.classList.toggle('primary', !done);
    cancelBtn.hidden = !running;
    again.disabled = readOnly || running;
    if (running) say(plain(data.line), { over: BUSY, part: data.part });
    else if (done && data.summary.startsWith('Imported')) say(plain(data.summary), { over: data.missed ? MISSED : DONE, ok: !data.missed });
    else if (done) say(plain(data.summary));
    else if (readOnly) say(PRIVATE_NOTE);
    else if (!found) say(FINDING);
    else if (data.profiles.length === 0) say(NONE_FOUND);
    else say(sum || NOTHING);
  }

  async function scan() {
    again.disabled = true;
    if (found) ticked = true;
    say(FINDING);
    const reply = await send('import.scan', {});
    if (!reply.ok) {
      again.disabled = readOnly;
      say(REFUSED[reply.code] || FAILED);
      return;
    }
    found = true;
    draw(reply.data);
    apply(reply.data);
    loadReinstall();
  }

  // Draws the extensions the browser lists after a scan: each row its name, where it is, and an Install that starts
  // its install. Nothing is drawn when the browser lists none or refuses the list.
  async function loadReinstall() {
    const reply = await send('import.reinstall', {});
    reinstall.replaceChildren();
    if (!reply.ok || reply.data.rows.length === 0) return;
    const rest = node('div', 'card');
    for (const r of reply.data.rows) {
      const row = node('div', 'irow iext');
      const b = button('Install', '', () => installRow(r.id, b));
      b.setAttribute('aria-label', `Install ${r.name}`);
      const names = node('div', 'igrow');
      names.append(node('div', 'sn', r.name), node('div', 'snote', `In ${plain(r.label)}`));
      row.append(tile(r.name), names, b);
      rest.append(row);
    }
    reinstall.append(node('h3', 'ctitle', EXTENSIONS), rest);
  }

  // Asks the browser to install one ID, as the Extensions section's Add does; the install's own steps show in its bar.
  async function installRow(id, b) {
    b.disabled = true;
    const reply = await send('import.install', { item: id });
    b.disabled = false;
    if (!reply.ok) say(REFUSED[reply.code] || FAILED);
  }

  async function run() {
    runBtn.disabled = true;
    const reply = await send('import.run', {});
    if (!reply.ok) {
      runBtn.disabled = readOnly || !found;
      say(REFUSED[reply.code] || FAILED);
      return;
    }
    ticked = false;
    apply(reply.data);
  }

  async function cancel() {
    cancelBtn.disabled = true;
    const reply = await send('import.cancel', {});
    cancelBtn.disabled = false;
    if (reply.ok) apply(reply.data);
    else say(FAILED);
  }

  // One read at a time; a change during it, or a refusal for sending too much, is followed by one more, so the last
  // state of a run is always shown.
  let reading = false;
  let more = false;
  async function refresh() {
    more = true;
    if (reading) return;
    reading = true;
    while (more) {
      more = false;
      const reply = await send('import.status', {});
      if (reply.ok) apply(reply.data);
      else if (reply.code === 'rate') more = true;
      await new Promise((done) => setTimeout(done, REFRESH_MS));
    }
    reading = false;
  }

  say(readOnly ? PRIVATE_NOTE : FINDING);
  runBtn.disabled = true;
  cancelBtn.hidden = true;
  onPush('import', () => refresh());
  // An extension that was installed is offered no more.
  onPush('extensions', () => {
    if (found) loadReinstall();
  });
  // The browser pushes only to a page that asked for it.
  send('import.watch', {});
  refresh();
  let scanned = false;

  return {
    // Called when the section is shown: the first time, it scans (a private window does not).
    shown() {
      if (readOnly || scanned) return;
      scanned = true;
      scan();
    },
    // Whether the section matches the search words (every word must be in its text), and says so.
    matches(ws) {
      return ws.every((w) => haystack.includes(w));
    },
  };
}
