// The history page. Text from the store is set with textContent or dataset only, and an address is never a link.
// A visit's id is valid for one epoch of the store's file; on "stale" the list is read again.
import { send, onPush, cut, SEARCH_MAX } from './js/bridge.js';
import { glyph } from './js/controls.js';
import { clockText } from './js/time.js';
import { pointMenu, closePoint, menuOpen } from './js/menu.js';
import { readable, siteTile } from './js/tile.js';

const UNDO_MS = 10000;
const NOTE_MS = 10000;
const NEAR_END_PX = 240;

const $ = (id) => document.getElementById(id);
// Hosts in one icon request: ten of the largest icons fit the reply's budget.
const ICON_ASK = 10;
const list = $('list');
const scroller = $('scroll');
const field = $('q');
const footer = $('count');
const empty = $('empty');
const note = $('note');
const noteText = $('note-text');
const undoButton = $('undo');
const clearButton = $('clear');
const ro = $('ro');
const newer = $('newer');

// The arrow of a button that opens a list.
const DOWN = 'M1.5 3.2 5 6.8 8.5 3.2';
const DAY_S = 86400;

// generation changes on each reset, so late answers for an older list are dropped.
let searching = false;
let generation = 0;
let cursor = null;
let finished = false;
let loading = false;
let shown = 0;
// Whether a search found more than the browser gives.
let more = false;
let total = 0;
// The epoch of the ids in the list.
let epoch = 0;
let lastDay = '';
let searchText = '';
// The second the list begins before when the user went to a day; 0 for the newest visit.
let startAt = 0;

// Removals the user can still undo, oldest first.
const waiting = [];
// Removals not answered yet. Their rows stay hidden, also after a reload.
const pending = [];

function node(tag, cls, text) {
  const n = document.createElement(tag);
  if (cls) n.className = cls;
  if (text !== undefined) n.textContent = text;
  return n;
}

function hostOf(url) {
  try {
    const u = new URL(url);
    return u.host || url;
  } catch {
    return url;
  }
}

function pathOf(url) {
  try {
    const u = new URL(url);
    return u.host ? readable(`${u.pathname}${u.search}`) : '';
  } catch {
    return '';
  }
}

function startOfDay(ms) {
  const d = new Date(ms);
  return new Date(d.getFullYear(), d.getMonth(), d.getDate()).getTime();
}

function dayLabel(sec) {
  const days = Math.round((startOfDay(Date.now()) - startOfDay(sec * 1000)) / 86400000);
  if (days === 0) return 'Today';
  if (days === 1) return 'Yesterday';
  return new Date(sec * 1000).toLocaleDateString(undefined, { weekday: 'long', day: 'numeric', month: 'long', year: 'numeric' });
}

// A day's heading, which opens the list of days.
function dayHead(sec) {
  const head = node('h2', 'dayh');
  head.dataset.time = String(sec);
  const b = node('button', 'dayb');
  b.type = 'button';
  b.setAttribute('aria-haspopup', 'menu');
  b.append(node('span', null, dayLabel(sec)), glyph(DOWN, 10, 9));
  b.addEventListener('click', (e) => showDays(e, b, sec));
  head.addEventListener('contextmenu', (e) => showDays(e, b, sec));
  head.append(b);
  return head;
}

// The start of the day n days ago, in seconds.
function daysAgo(n) {
  const d = new Date(Date.now());
  return new Date(d.getFullYear(), d.getMonth(), d.getDate() - n).getTime() / 1000;
}

function showDays(e, opener, sec) {
  const to = (label, n, hint) => ({ label, hint: hint ?? new Date(daysAgo(n) * 1000).toLocaleDateString(undefined, { day: 'numeric', month: 'short' }), act: `day${n}`, run: () => goToDay(n) });
  const names = [2, 3, 4, 5, 6].map((n) => to(new Date(daysAgo(n) * 1000).toLocaleDateString(undefined, { weekday: 'long' }), n));
  const day = startOfDay(sec * 1000) / 1000;
  pointMenu(e, opener, [
    [to('Today', 0), to('Yesterday', 1), ...names],
    [to('A week ago', 7), to('Two weeks ago', 14), to('A month ago', 30), to('Three months ago', 91)],
    searching ? [] : [{ label: 'Remove this day', act: 'remove', run: () => removeSpan(opener, 'The visits of this day were removed.', day, startOfDay((day + DAY_S * 1.5) * 1000) / 1000) }],
  ]);
}

// Lists the visits from that day back.
function goToDay(n) {
  if (searching) {
    field.value = '';
    searchText = '';
    searching = false;
  }
  startAt = n === 0 ? 0 : daysAgo(n - 1);
  epoch = 0;
  reset();
  scroller.scrollTop = 0;
  newer.hidden = startAt === 0;
  loadMore().then(() => (list.querySelector('.hrow:not([hidden])') ?? (startAt ? newer : field)).focus({ preventScroll: true }));
}

newer.addEventListener('click', () => goToDay(0));

function makeRow(r, ep, icons) {
  const row = node('div', 'hrow');
  row.tabIndex = 0;
  row.setAttribute('role', 'link');
  row.setAttribute('aria-label', `${r.title || r.url}, ${hostOf(r.url)}`);
  row.dataset.visit = String(r.visit);
  row.dataset.url = r.url;
  row.dataset.time = String(r.time);
  row.dataset.epoch = String(ep);
  row.dataset.host = r.host || '';
  const host = hostOf(r.url);
  const path = pathOf(r.url);
  const meta = node('div', 'hm');
  meta.append(node('span', 't', r.title || r.url));
  const address = node('span', 'a');
  address.append(node('b', null, host), node('span', null, path));
  meta.append(address);
  const more = node('button', 'more', '…');
  more.type = 'button';
  more.setAttribute('aria-label', `More for ${r.title || r.url}`);
  more.setAttribute('aria-haspopup', 'menu');
  more.addEventListener('click', (e) => {
    showMenu(e, row, more);
  });
  const acts = node('div', 'hacts');
  acts.append(more);
  const kept = icons && Object.hasOwn(icons, r.host) ? icons[r.host] : undefined;
  row.append(node('span', 'ht', clockText(r.time * 1000)), siteTile(host, kept), meta, acts);
  return row;
}

// Adds rows with a heading for each new day. A row under a pending removal starts hidden.
// icons: the reply's site icons by host; missing ones are asked for afterwards.
function appendRows(rows, ep, icons) {
  const missing = new Set();
  for (const r of rows) {
    const day = startOfDay(r.time * 1000);
    if (String(day) !== lastDay) {
      lastDay = String(day);
      list.append(dayHead(r.time));
    }
    const row = makeRow(r, ep, icons);
    row.hidden = hiddenRow(row);
    list.append(row);
    if (r.host && !(icons && Object.hasOwn(icons, r.host))) missing.add(r.host);
  }
  if (missing.size > 0) fetchIcons([...missing], generation);
}

// Asks for missing icons, ICON_ASK hosts a message, and drops an answer for a list that is gone.
async function fetchIcons(hosts, gen) {
  for (let i = 0; i < hosts.length; i += ICON_ASK) {
    const chunk = hosts.slice(i, i + ICON_ASK);
    const reply = await send('history.icons', { hosts: chunk.join('\n') });
    if (gen !== generation || !reply.ok) return;
    for (const host of chunk) {
      const src = reply.data.icons && Object.hasOwn(reply.data.icons, host) ? reply.data.icons[host] : undefined;
      if (src) drawIcon(host, src);
    }
  }
}

// Puts the icon in place of the host's letter tiles.
function drawIcon(host, src) {
  for (const row of list.querySelectorAll('.hrow')) {
    if (row.dataset.host !== host) continue;
    const tile = row.querySelector('.fav');
    if (tile && tile.tagName !== 'IMG') tile.replaceWith(siteTile(host, src));
  }
}

function removeVisit(row) {
  const url = row.dataset.url;
  const time = row.dataset.time;
  const spot = { visit: Number(row.dataset.visit), url, time: Number(time), epoch: Number(row.dataset.epoch) };
  removeRows(row, 'This visit was removed.', [{ url, time }], spot, (s) => send('history.remove_visit', { visit: s.visit, url: s.url, time: s.time, epoch: s.epoch }), true);
}

function removeAddress(row) {
  const url = row.dataset.url;
  removeRows(row, 'All visits to this address were removed.', [{ url, time: null }], null, () => send('history.remove_address', { url }), false);
}

// Every visit in a span of time, also those not listed yet, but none still to come.
function removeSpan(from, label, start, until) {
  const end = Math.min(until, Math.floor(Date.now() / 1000) + 1);
  removeRows(from, label, [{ start, end }], null, () => send('history.remove_span', { from: start, until: end }), false);
}

// The hour of a visit, as the clock has it.
function hourOf(sec) {
  const d = new Date(sec * 1000);
  const start = new Date(d.getFullYear(), d.getMonth(), d.getDate(), d.getHours()).getTime() / 1000;
  return { start, end: start + 3600, name: `${clockText(start * 1000)} to ${clockText((start + 3600) * 1000)}` };
}

// A row's menu. removing: only the removals, for the Delete key.
function showMenu(e, row, opener, removing = false) {
  // A search result is an address and stands for no single visit.
  const single = row.dataset.visit !== '0';
  const host = hostOf(row.dataset.url);
  const removals = [{ label: 'Remove all visits to this address', act: 'address', run: () => removeAddress(row) }];
  if (single) {
    removals.unshift({ label: 'Remove this visit', hint: 'Del', act: 'visit', run: () => removeVisit(row) });
    const hour = hourOf(Number(row.dataset.time));
    removals.push({ label: `Remove all from ${hour.name}`, act: 'hour', run: () => removeSpan(row, `The visits from ${hour.name} were removed.`, hour.start, hour.end) });
  }
  pointMenu(e, opener, removing ? [removals] : [
    [
      { label: 'Open in new tab', hint: 'Enter', act: 'open', run: () => openRow(row, false) },
      { label: 'Open behind this tab', hint: 'Ctrl+Enter', act: 'behind', run: () => openRow(row, true) },
    ],
    [
      { label: 'Copy link', hint: 'Ctrl+C', act: 'copy', run: () => copyLink(row) },
      ...(host && host !== searchText ? [{ label: 'More from this site', act: 'site', run: () => searchFor(host) }] : []),
    ],
    removals,
  ]);
}

async function copyLink(row) {
  const reply = await send('history.copy', { url: row.dataset.url });
  setStatus(reply.ok ? 'Link copied.' : 'The link could not be copied.');
}

function searchFor(text) {
  field.value = text;
  field.dispatchEvent(new Event('input'));
}

// A key is an address with a time (one visit), an address (all its visits), or a span of time.
function keyMatches(key, row) {
  if (key.start !== undefined) return row.dataset.visit !== '0' && Number(row.dataset.time) >= key.start && Number(row.dataset.time) < key.end;
  return key.url === row.dataset.url && (key.time === null || key.time === row.dataset.time);
}

// The rows a set of keys names that are not gone yet.
function rowsMatching(keys) {
  return [...list.querySelectorAll('.hrow')].filter((r) => r.dataset.gone !== '1' && keys.some((k) => keyMatches(k, r)));
}

// Hidden: gone, or under a pending removal.
function hiddenRow(row) {
  if (row.dataset.gone === '1') return true;
  return pending.some((e) => e.keys.some((k) => keyMatches(k, row)));
}

// Hides rows by the pending removals and tidies the day headings.
function refreshRows() {
  for (const row of list.querySelectorAll('.hrow')) row.hidden = hiddenRow(row);
  tidyDays();
}

// The row that gets the focus when one goes: the next shown one, else the one before.
function rowNear(row) {
  const all = [...list.querySelectorAll('.hrow')];
  const at = all.indexOf(row);
  return all.slice(at).find((r) => !r.hidden) ?? all.slice(0, at).findLast((r) => !r.hidden);
}

// Hides the rows at once and sends the removal after UNDO_MS unless it is undone. attempt(spot) sends it.
// visit: one visit, asked again once after a stale answer.
function removeRows(from, label, keys, spot, attempt, visit) {
  const live = rowsMatching(keys).filter((r) => !r.hidden);
  if (live.length === 0) return;
  const entry = { keys, label, spot, attempt, visit, state: 'waiting', timer: 0 };
  entry.timer = setTimeout(() => commit(entry), UNDO_MS);
  waiting.push(entry);
  pending.push(entry);
  send('history.hold', named(entry));
  refreshRows();
  refreshNote();
  const first = () => list.querySelector('.hrow:not([hidden])');
  const near = from.isConnected && from.classList.contains('hrow') ? rowNear(from) : first();
  (near ?? field).focus();
  // A whole day that goes makes room for the visits before it.
  if (nearEnd()) loadMore().then(() => near ?? first()?.focus({ preventScroll: true }));
}

// What a removal takes, as the messages name it.
function named(entry) {
  const [{ url, time, start, end }] = entry.keys;
  if (start !== undefined) return { url: '', time: start, until: end };
  return time === null ? { url } : { url, time: Number(time) };
}

function drop(from, entry) {
  const at = from.indexOf(entry);
  if (at !== -1) from.splice(at, 1);
}

// The id of the entry's visit in the list as it is now; null when it is not there any more.
function freshSpot(entry) {
  const [key] = entry.keys;
  const row = [...list.querySelectorAll('.hrow')].find((r) => r.dataset.gone !== '1' && r.dataset.url === key.url && r.dataset.time === key.time);
  if (!row) return null;
  return { visit: Number(row.dataset.visit), url: key.url, time: Number(key.time), epoch: Number(row.dataset.epoch) };
}

// One removal at a time: each rewrites the store and moves the others' ids.
let queue = Promise.resolve();
function inOrder(task) {
  const done = queue.then(task);
  queue = done.catch(() => {});
  return done;
}

// Sends one removal. When stale it reads the list again and asks once more; a list not read through counts as failed.
async function sendRemoval(entry) {
  let reply = await entry.attempt(entry.spot);
  if (!reply.ok && reply.code === 'stale' && entry.visit) {
    const complete = await reloadList();
    const again = complete ? freshSpot(entry) : undefined;
    if (again === undefined) return { ok: false, code: 'stale' };
    // Not in the list any more, so there is nothing to remove.
    if (again === null) return { ok: true };
    entry.spot = again;
    reply = await entry.attempt(again);
  }
  return reply;
}

async function commit(entry) {
  if (entry.state !== 'waiting') return;
  entry.state = 'sent';
  clearTimeout(entry.timer);
  drop(waiting, entry);
  refreshNote();
  const reply = await inOrder(() => sendRemoval(entry));
  send('history.let_go', named(entry));
  drop(pending, entry);
  if (reply.ok) {
    for (const row of rowsMatching(entry.keys)) row.dataset.gone = '1';
  }
  refreshRows();
  // How many went is not known here.
  if (reply.ok && entry.keys[0].start !== undefined && !searching) await reloadList();
  if (!reply.ok) setStatus('That could not be removed. The list was not changed.');
}

function undo(entry) {
  if (entry.state !== 'waiting') return;
  entry.state = 'undone';
  send('history.let_go', named(entry));
  clearTimeout(entry.timer);
  drop(waiting, entry);
  drop(pending, entry);
  refreshRows();
  refreshNote();
  rowsMatching(entry.keys)[0]?.focus();
}

// Shows the newest waiting removal with Undo, or nothing.
function refreshNote() {
  const last = waiting[waiting.length - 1];
  if (!last) {
    note.hidden = true;
    return;
  }
  undoButton.hidden = false;
  setStatus(last.label, true);
}

// A removal's note stays as long as the removal. Any other goes after a while, and a waiting removal shows again.
let noteTimer = 0;
function setStatus(text, withUndo = false) {
  noteText.textContent = text;
  undoButton.hidden = !withUndo;
  note.hidden = false;
  clearTimeout(noteTimer);
  if (!withUndo) noteTimer = setTimeout(refreshNote, NOTE_MS);
}

// A day's heading shows only with a visible row.
function tidyDays() {
  let heading = null;
  let any = false;
  for (const el of [...list.children]) {
    if (el.classList.contains('dayh')) {
      if (heading) heading.hidden = !any;
      heading = el;
      any = false;
    } else if (!el.hidden) {
      any = true;
    }
  }
  if (heading) heading.hidden = !any;
}

function updateFooter() {
  if (searching) {
    footer.textContent = shown === 0 ? '' : `${more ? 'The newest ' : ''}${shown} ${shown === 1 ? 'match' : 'matches'} for "${searchText}"`;
  } else if (startAt) {
    footer.textContent = shown === 0 ? '' : `${shown.toLocaleString()} visits, from ${dayLabel(startAt - 1)} back`;
  } else if (finished) {
    footer.textContent = shown === 0 ? '' : `${shown.toLocaleString()} ${shown === 1 ? 'visit' : 'visits'}`;
  } else {
    footer.textContent = `The newest ${shown.toLocaleString()} of ${total.toLocaleString()} visits`;
  }
}

function nearEnd() {
  return scroller.scrollTop + scroller.clientHeight >= scroller.scrollHeight - NEAR_END_PX;
}

// Adds the next page of visits. 'stale' when the store was rewritten since, false when no rows came.
async function fetchPage() {
  loading = true;
  const gen = generation;
  // A list that begins at a day has no earlier page to give the epoch.
  if (startAt && !epoch) {
    const now = await send('history.page', {});
    if (gen !== generation) return false;
    if (now.ok) epoch = now.data.epoch;
  }
  const from = cursor ?? { time: startAt, visit: 0 };
  const fields = from.time > 0 && epoch > 0 ? { before_time: from.time, before_visit: from.visit, epoch } : {};
  const reply = await send('history.page', fields);
  if (gen !== generation) return false;
  loading = false;
  if (!reply.ok) {
    if (reply.code === 'stale') return 'stale';
    finished = true;
    setStatus('The history could not be read.');
    updateFooter();
    return false;
  }
  const data = reply.data;
  if (data.private) {
    ro.hidden = false;
    clearButton.hidden = true;
    finished = true;
    updateFooter();
    return false;
  }
  epoch = data.epoch;
  appendRows(data.rows, data.epoch, data.icons);
  tidyDays();
  shown += data.rows.length;
  if (data.rows.length > 0) {
    const last = data.rows[data.rows.length - 1];
    cursor = { time: last.time, visit: last.visit };
  }
  finished = !data.more;
  total = data.total;
  sayEmpty(data.off);
  empty.hidden = shown > 0;
  updateFooter();
  return true;
}

function sayEmpty(off) {
  empty.textContent = startAt ? 'No visits are kept from that far back.' : off ? 'History is off. Keep history in Settings, Privacy, turns it on.' : 'No history yet.';
}

async function loadMore() {
  if (searching || loading || finished) return;
  const got = await fetchPage();
  if (got === 'stale') {
    await reloadList();
    return;
  }
  if (got && nearEnd()) await loadMore();
}

// The reload in progress, if any: a second stale answer waits for it.
let reading = null;

// Reads as many rows again as there were and restores the scroll. Resolves to whether all of them came.
function reloadList() {
  if (!reading) {
    reading = readAgain().finally(() => {
      reading = null;
    });
  }
  return reading;
}

async function readAgain() {
  const top = scroller.scrollTop;
  const had = document.activeElement?.closest('.hrow');
  const want = Math.max(shown, 1);
  reset();
  let complete = true;
  if (searching) {
    await runSearch(searchText);
  } else {
    let stale = 0;
    while (!finished && shown < want) {
      const got = await fetchPage();
      if (got === 'stale') {
        if (++stale > 2) {
          complete = false;
          break;
        }
        reset();
      } else if (!got) {
        complete = false;
        break;
      }
    }
  }
  scroller.scrollTop = top;
  // New elements: the focus goes to the row of the same visit.
  if (had) rowsMatching([{ url: had.dataset.url, time: had.dataset.time }])[0]?.focus({ preventScroll: true });
  return complete;
}

function reset() {
  generation++;
  closePoint();
  list.replaceChildren();
  lastDay = '';
  cursor = null;
  finished = false;
  loading = false;
  shown = 0;
  total = 0;
  if (startAt) epoch = 0;
  empty.hidden = true;
}

// "Today" changes at midnight, so the days are named again.
function nameDays() {
  for (const head of list.querySelectorAll('.dayh')) {
    const label = dayLabel(Number(head.dataset.time));
    const name = head.querySelector('span');
    if (name.textContent !== label) name.textContent = label;
  }
}

let midnight = 0;
function atMidnight() {
  clearTimeout(midnight);
  const now = new Date();
  const next = new Date(now.getFullYear(), now.getMonth(), now.getDate() + 1).getTime();
  midnight = setTimeout(() => {
    nameDays();
    atMidnight();
  }, next - now.getTime() + 1000);
}

// Shown again: reads the list again when the newest visit, the count or the epoch has changed.
async function catchUp() {
  nameDays();
  atMidnight();
  if (searching || loading || reading || pending.length > 0 || menuOpen()) return;
  const gen = generation;
  const reply = await send('history.page', {});
  if (gen !== generation || menuOpen() || !reply.ok || reply.data.private) return;
  sayEmpty(reply.data.off);
  const [first] = reply.data.rows;
  const top = list.querySelector('.hrow');
  const same = first && top ? top.dataset.url === first.url && top.dataset.time === String(first.time) : !first && !top;
  if (same && reply.data.total === total && reply.data.epoch === epoch) return;
  await reloadList();
}

document.addEventListener('visibilitychange', () => {
  if (!document.hidden) catchUp();
});
atMidnight();

async function runSearch(text) {
  const gen = generation;
  const reply = await send('history.search', { text });
  if (gen !== generation) return;
  if (!reply.ok) {
    setStatus('The search could not be run.');
    return;
  }
  appendRows(reply.data.rows, epoch, reply.data.icons);
  tidyDays();
  shown = reply.data.rows.length;
  more = reply.data.more;
  finished = true;
  empty.textContent = `No history matches "${text}".`;
  empty.hidden = shown > 0;
  updateFooter();
}

field.addEventListener('input', () => {
  const text = cut(field.value.trim(), SEARCH_MAX);
  if (text === searchText) return;
  searchText = text;
  startAt = 0;
  newer.hidden = true;
  reset();
  searching = text.length > 0;
  if (searching) {
    runSearch(text);
  } else {
    loadMore();
  }
});

scroller.addEventListener('scroll', () => {
  if (nearEnd()) loadMore();
});

undoButton.addEventListener('click', () => {
  const last = waiting[waiting.length - 1];
  if (last) undo(last);
  else note.hidden = true;
});

clearButton.addEventListener('click', () => {
  send('history.clear_request', {});
});

// Opens the address of the event's row, unless it is on a button.
async function openRow(target, behind) {
  const row = target.closest('.hrow');
  if (!row || target.closest('.hacts')) return;
  const reply = await send('history.open', { url: row.dataset.url, background: behind });
  if (!reply.ok) setStatus('That address could not be opened.');
}

list.addEventListener('click', (e) => {
  // The end of a text selection is no press on the row.
  if (String(getSelection()) !== '') return;
  openRow(e.target, e.ctrlKey || e.shiftKey);
});
list.addEventListener('auxclick', (e) => {
  if (e.button === 1) openRow(e.target, true);
});
// The middle button would start the engine's scroll mode.
list.addEventListener('mousedown', (e) => {
  if (e.button === 1 && e.target.closest('.hrow')) e.preventDefault();
});
list.addEventListener('keydown', (e) => {
  if (!e.target.classList.contains('hrow')) return;
  if (e.key === 'Enter') openRow(e.target, e.ctrlKey || e.shiftKey);
  if (e.key === 'c' && e.ctrlKey && String(getSelection()) === '') copyLink(e.target);
  if (e.key !== 'Delete') return;
  if (e.target.dataset.visit !== '0') removeVisit(e.target);
  else showMenu(e, e.target, e.target, true);
});
list.addEventListener('contextmenu', (e) => {
  const row = e.target.closest('.hrow');
  if (row) showMenu(e, row, row);
});

// Clear browsing data ends some time after it was asked for, from any window.
onPush('history', () => reloadList());
send('history.watch', {});
loadMore();
