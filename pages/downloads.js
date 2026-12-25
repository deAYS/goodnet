// The downloads page: the rows of this window grouped by day, the agents' group last, a search, and
// the actions on each row. The browser sends the rows with the first answer and again as they change
// (at most four times a second). The browser decides which buttons and menu items a row has; this page
// sends the row's id and the action's name only. Text from the browser is set with textContent only.
//
// A push updates the rows in place: a row keeps its element for its id, its text and progress are
// set only where they changed, and the element that has keyboard focus keeps it. A row whose buttons
// or menu change is rebuilt, and its focus goes back to the same action.
//
// A row has the focus with Tab and the arrows; a click picks it, with Ctrl or Shift several. Enter or a double click
// opens its file, Delete takes the picked rows off the list, Ctrl+C copies the file (its address when there is none), and
// a right click, the menu key or Shift+F10 opens its menu. A finished file can be dragged out of its row.
import { send, onPush, cut, SEARCH_MAX } from './js/bridge.js';
import { pointMenu } from './js/menu.js';

const AGENT_HEADING = 'Agent files, this session';
const NOTE_MS = 10000;
// Why an action was not done: by the code of the refusal, else by the action.
const REFUSED = {
  gone: 'That file is not there any more.',
  row: 'That download is not in the list any more.',
};
const NOT_DONE = {
  open: 'That file could not be opened.',
  run_anyway: 'That file could not be opened.',
  show: 'Its folder could not be opened.',
  review: 'The security check could not be shown.',
  pause: 'That download could not be paused.',
  resume: 'That download could not go on.',
  cancel: 'That download could not be cancelled.',
  retry: 'That download could not start again.',
  copy_link: 'The link could not be copied.',
  remove: 'That could not be taken off the list.',
  page: 'Its page could not be opened.',
  recycle: 'The file could not be moved. It may be in use in another program.',
  undo_bin: 'The file could not be brought back. Look in the Recycle Bin.',
  copy_file: 'The file could not be copied.',
};
// A retry is a new download, with a row of its own, or nothing: the browser gives its address up after 10 seconds.
const RETRY_MS = 11000;
const TRYING = 'Trying again…';
const NOTHING_CAME = 'Nothing came. The file may be gone from there, or there is no connection.';
const LABELS = {
  open: 'Open',
  run_anyway: 'Run anyway',
  show: 'Show in folder',
  review: 'Review',
  pause: 'Pause',
  resume: 'Resume',
  cancel: 'Cancel',
  retry: 'Retry',
  undo_bin: 'Undo',
};
// What the keys of a row do, by the action, as its menu shows them.
const HINTS = { open: 'Enter', copy_file: 'Ctrl+C', remove: 'Del' };

const $ = (id) => document.getElementById(id);
const list = $('list');
const field = $('q');
const empty = $('empty');
const more = $('more');
const ro = $('ro');
const note = $('note');
const noteText = $('note-text');
const undoButton = $('undo');

// The rows as the browser last sent them, by id.
const current = new Map();
// The row elements by id, and the heading elements by key ('agent' or 'day:<n>'): each is kept for as
// long as its row or heading is shown.
const rowEls = new Map();
const headEls = new Map();
// The picked rows, by id, and the row a pick with Shift goes on from.
const picked = new Set();
let pickFrom = 0;
let generation = 0;
let searchText = '';
let noteTimer = 0;
// The retry that waits for its download: the newest row there was when it was asked for, and its timer.
let retry = null;

function node(tag, cls, text) {
  const n = document.createElement(tag);
  if (cls) n.className = cls;
  if (text !== undefined) n.textContent = text;
  return n;
}

// Sets a text only where it changed, so an unchanged node is not touched.
function setText(el, text) {
  if (el && el.textContent !== text) el.textContent = text;
}

function button(name, primary, onClick) {
  const b = node('button', primary ? 'btn sm primary' : 'btn sm', LABELS[name]);
  b.type = 'button';
  b.dataset.act = name;
  b.addEventListener('click', (e) => {
    e.stopPropagation();
    onClick();
  });
  return b;
}

// What a row's element is made of, for its id: the tile, the text block and the actions.
function rowParts(r) {
  const dm = node('div', 'dm');
  dm.append(node('div', r.state === 'moved' ? 'dn strike' : 'dn', r.name));
  dm.append(node('div', 'dmeta', r.line));
  if (r.progress >= 0) {
    const bar = node('div', 'prog');
    bar.setAttribute('role', 'progressbar');
    bar.setAttribute('aria-label', r.name);
    bar.setAttribute('aria-valuenow', String(Math.round(r.progress / 10)));
    const fill = node('i');
    fill.style.width = `${r.progress / 10}%`;
    bar.append(fill);
    dm.append(bar);
  }
  if (r.warn) {
    const line = node('div', 'wl');
    line.append(node('span', 'wi', '!'), node('span', null, r.note));
    if (!r.secure) line.append(node('span', 'chip', 'Not secure'));
    dm.append(line);
  } else if (r.note) {
    dm.append(node('div', 'dnote', r.note));
  }
  const acts = node('div', 'da');
  r.buttons.forEach((name, i) => {
    const primary = r.warn && name === 'show' && i === 0;
    const b = button(name, primary, () => act(r.id, name));
    b.setAttribute('aria-label', `${LABELS[name]}: ${r.name}`);
    acts.append(b);
  });
  if (r.menu.length > 0) {
    const more = node('button', 'more', '…');
    more.type = 'button';
    more.dataset.act = 'more';
    more.setAttribute('aria-label', `More for ${r.name}`);
    more.setAttribute('aria-haspopup', 'menu');
    more.addEventListener('click', (e) => {
      e.stopPropagation();
      showMenu(e, r.id, more);
    });
    acts.append(more);
  }
  const tile = node('span', 'fic', r.tile);
  tile.setAttribute('aria-hidden', 'true');
  return [tile, dm, acts];
}

// What decides a row's structure: a change of it rebuilds the row, any other change is text only.
function signature(r) {
  return JSON.stringify([r.name, r.state === 'moved', r.buttons, r.menu, r.warn, r.secure, r.note, r.progress >= 0]);
}

// Rebuilds a row's contents. The focus goes back to the same action, or to the row when that is gone.
function rebuildRow(row, r) {
  const active = document.activeElement;
  const had = active && active !== row && row.contains(active) ? active : null;
  const key = had ? had.dataset.act || '' : '';
  row.replaceChildren(...rowParts(r));
  row.draggable = r.menu.some((g) => g.some((i) => i.act === 'copy_file'));
  if (key) (row.querySelector(`[data-act="${key}"]`) ?? row).focus({ preventScroll: true });
}

// Brings a row's element up to date with the row the browser sent: in place when only text or
// progress changed.
function updateRow(row, r) {
  const sig = signature(r);
  row.setAttribute('aria-label', r.name);
  if (row.dataset.sig !== sig) {
    row.dataset.sig = sig;
    rebuildRow(row, r);
    return;
  }
  setText(row.querySelector('.fic'), r.tile);
  setText(row.querySelector('.dn'), r.name);
  setText(row.querySelector('.dmeta'), r.line);
  const fill = row.querySelector('.prog > i');
  if (fill) {
    const width = `${r.progress / 10}%`;
    if (fill.style.width !== width) fill.style.width = width;
    fill.parentElement.setAttribute('aria-valuenow', String(Math.round(r.progress / 10)));
  }
}

function makeRow(r) {
  const row = node('div', 'drow');
  row.dataset.id = String(r.id);
  row.setAttribute('role', 'group');
  row.tabIndex = 0;
  return row;
}

function idOf(row) {
  return Number(row.dataset.id);
}

function rowsShown() {
  return [...list.querySelectorAll('.drow')];
}

function showPicks() {
  for (const [id, row] of rowEls) {
    const on = picked.has(id);
    row.classList.toggle('picked', on);
    row.setAttribute('aria-current', String(on));
  }
}

function pickOnly(id) {
  picked.clear();
  if (id) picked.add(id);
  pickFrom = id;
  showPicks();
}

// The rows from the last pick to this one.
function pickTo(id) {
  const ids = rowsShown().map(idOf);
  const a = Math.max(0, ids.indexOf(pickFrom));
  const b = ids.indexOf(id);
  picked.clear();
  for (const x of ids.slice(Math.min(a, b), Math.max(a, b) + 1)) picked.add(x);
  showPicks();
}

// What an act on the row id means: the picked rows when it is one of them, else that row alone.
function meant(id) {
  return picked.has(id) ? rowsShown().map(idOf).filter((x) => picked.has(x)) : [id];
}

function can(id, name) {
  return current.get(id)?.menu.some((g) => g.some((i) => i.act === name)) ?? false;
}

// The element of a heading, reused for its key while it is shown.
function headingFor(key, text) {
  let h = headEls.get(key);
  if (!h) {
    h = node('h2', 'dgrp', text);
    headEls.set(key, h);
  } else {
    setText(h, text);
  }
  return h;
}

// The menu of a row, opened by its button or on the row: its items come from the browser's list for the row. With several
// rows picked it has what can be done with all of them.
function showMenu(e, id, opener) {
  const r = current.get(id);
  if (!r) return;
  if (!picked.has(id)) pickOnly(id);
  const ids = meant(id);
  if (ids.length > 1) {
    const files = ids.filter((x) => can(x, 'recycle'));
    const rows = ids.filter((x) => can(x, 'remove'));
    pointMenu(e, opener, [
      files.length ? [{ label: `Move ${files.length === 1 ? '1 file' : `${files.length} files`} to Recycle Bin`, act: 'recycle', run: () => recycleAll(files) }] : [],
      rows.length ? [{ label: `Remove ${rows.length} from list`, hint: HINTS.remove, act: 'remove', run: () => removeRows(rows) }] : [],
    ]);
    return;
  }
  pointMenu(e, opener, r.menu.map((g) => g.map((i) => ({ ...i, hint: HINTS[i.act], run: () => (i.act === 'remove' ? removeRows([id]) : act(id, i.act)) }))));
}

async function recycleAll(ids) {
  for (const id of ids) {
    if (!(await act(id, 'recycle'))) return;
  }
}

// The rows leave the list, and the focus goes to the next one there is.
async function removeRows(ids) {
  const going = ids.filter((id) => can(id, 'remove'));
  if (going.length === 0) return;
  const all = rowsShown();
  const last = all.findLastIndex((row) => going.includes(idOf(row)));
  const near = all.slice(last + 1)[0] ?? all.slice(0, last).findLast((row) => !going.includes(idOf(row)));
  const reply = await send('downloads.remove', { rows: going.join() });
  if (!reply.ok) {
    setStatus(REFUSED[reply.code] ?? NOT_DONE.remove);
    return;
  }
  pickOnly(0);
  setStatus(going.length === 1 ? 'Removed from the list' : `${going.length} removed from the list`, true);
  (near ?? field).focus({ preventScroll: true });
}

// Draws the rows the browser sent, in place. The day headings come from the rows; the agents' group
// is last.
function render(data) {
  ro.hidden = !data.private;
  current.clear();
  const want = [];
  const usedHeads = new Set();
  let lastDay = null;
  let agentShown = false;
  for (const r of data.rows) {
    current.set(r.id, r);
    if (r.agent) {
      if (!agentShown) {
        agentShown = true;
        usedHeads.add('agent');
        want.push(headingFor('agent', AGENT_HEADING));
      }
    } else if (r.day !== lastDay) {
      lastDay = r.day;
      const key = `day:${r.day}`;
      usedHeads.add(key);
      want.push(headingFor(key, r.day_text));
    }
    let row = rowEls.get(r.id);
    if (!row) {
      row = makeRow(r);
      rowEls.set(r.id, row);
    }
    updateRow(row, r);
    want.push(row);
  }
  for (const id of [...rowEls.keys()]) {
    if (!current.has(id)) {
      rowEls.delete(id);
      picked.delete(id);
    }
  }
  for (const key of [...headEls.keys()]) {
    if (!usedHeads.has(key)) headEls.delete(key);
  }
  const keep = new Set(want);
  for (const child of [...list.children]) {
    if (!keep.has(child)) child.remove();
  }
  // The elements are put in their order. An element that moves loses focus, so the focused one is
  // given it back.
  const focused = document.activeElement;
  let cur = list.firstElementChild;
  for (const el of want) {
    if (el === cur) {
      cur = cur.nextElementSibling;
    } else {
      list.insertBefore(el, cur);
    }
  }
  if (focused && focused !== document.body && focused.isConnected && document.activeElement !== focused) {
    focused.focus({ preventScroll: true });
  }
  showPicks();
  empty.textContent = searchText ? `No downloads match "${searchText}".` : 'No downloads yet. Files you download show here.';
  empty.hidden = data.rows.length > 0;
  setText(more, `The newest ${data.rows.length} of ${data.total} are shown. Search finds the others.`);
  more.hidden = data.rows.length === 0 || data.total <= data.rows.length;
  if (retry && newestRow() > retry.after) endRetry();
}

function newestRow() {
  return Math.max(0, ...current.keys());
}

function startRetry(after) {
  endRetry();
  setStatus(TRYING);
  const search = searchText;
  retry = {
    after,
    timer: setTimeout(() => {
      endRetry();
      // A search made meanwhile may leave the new row out.
      if (search === searchText) setStatus(NOTHING_CAME);
    }, RETRY_MS),
  };
}

function endRetry() {
  if (!retry) return;
  clearTimeout(retry.timer);
  retry = null;
  if (noteText.textContent === TRYING) note.hidden = true;
}

async function act(id, action) {
  const after = newestRow();
  const reply = await send('downloads.act', { row: id, action });
  if (reply.ok) {
    if (action === 'copy_link') setStatus('Link copied.');
    else if (action === 'copy_file') setStatus('File copied.');
    else if (action === 'retry' && newestRow() === after) startRetry(after);
  } else if (reply.code !== 'early') {
    const line = REFUSED[reply.code] ?? NOT_DONE[action];
    if (line) setStatus(line);
  }
  return reply.ok;
}

function setStatus(text, withUndo = false) {
  noteText.textContent = text;
  undoButton.hidden = !withUndo;
  note.hidden = false;
  clearTimeout(noteTimer);
  noteTimer = setTimeout(() => {
    note.hidden = true;
  }, NOTE_MS);
}

async function loadRows() {
  const gen = generation;
  const fields = searchText ? { text: searchText } : {};
  const reply = await send('downloads.page', fields);
  if (gen !== generation) return;
  if (!reply.ok) {
    setStatus('The downloads could not be read.');
    return;
  }
  render(reply.data);
}

field.addEventListener('input', () => {
  const text = cut(field.value.trim(), SEARCH_MAX);
  if (text === searchText) return;
  searchText = text;
  generation++;
  loadRows();
});

$('clear').addEventListener('click', async () => {
  const reply = await send('downloads.clear', {});
  if (!reply.ok) setStatus('The list could not be cleared.');
  else if (reply.data.count > 0) setStatus('Downloads list cleared', true);
  else setStatus(current.size > 0 ? 'Only downloads that are not finished are left. They stay.' : 'The list is empty already.');
});

undoButton.addEventListener('click', async () => {
  const reply = await send('downloads.undo_clear', {});
  note.hidden = true;
  if (!reply.ok) setStatus('The list could not be restored.');
});

$('folder').addEventListener('click', async () => {
  const reply = await send('downloads.open_folder', {});
  if (!reply.ok) setStatus('The folder could not be opened.');
});

const rowOf = (e) => e.target.closest('.drow');

list.addEventListener('click', (e) => {
  const row = rowOf(e);
  // The end of a selection of text is no press on the row.
  if (!row || e.target.closest('button') || String(getSelection()) !== '') return;
  const id = idOf(row);
  if (e.shiftKey) {
    pickTo(id);
  } else if (e.ctrlKey) {
    if (!picked.delete(id)) picked.add(id);
    pickFrom = id;
    showPicks();
  } else {
    pickOnly(id);
  }
});
list.addEventListener('dblclick', (e) => {
  const row = rowOf(e);
  if (!row || e.target.closest('button')) return;
  getSelection().removeAllRanges();
  if (can(idOf(row), 'open')) act(idOf(row), 'open');
});
list.addEventListener('contextmenu', (e) => {
  const row = rowOf(e);
  if (row) showMenu(e, idOf(row), row);
});
// The window drags the file itself, so that a folder or another program gets the file and not an address.
list.addEventListener('dragstart', (e) => {
  const row = rowOf(e);
  if (!row) return;
  e.preventDefault();
  act(idOf(row), 'drag');
});
list.addEventListener('keydown', (e) => {
  const row = rowOf(e);
  if (!row || e.target !== row || e.altKey) return;
  const id = idOf(row);
  if (e.key === 'ArrowDown' || e.key === 'ArrowUp' || e.key === 'Home' || e.key === 'End') {
    e.preventDefault();
    const all = rowsShown();
    const at = all.indexOf(row);
    const to = { ArrowDown: at + 1, ArrowUp: at - 1, Home: 0, End: all.length - 1 }[e.key];
    if (!all[to]) return;
    if (e.shiftKey) pickTo(idOf(all[to]));
    else pickOnly(idOf(all[to]));
    all[to].focus();
  } else if (e.key === 'Enter' && !e.repeat) {
    if (can(id, 'open')) act(id, 'open');
  } else if (e.key === 'Delete' && !e.repeat) {
    removeRows(meant(id));
  } else if (e.key === 'c' && e.ctrlKey && String(getSelection()) === '') {
    e.preventDefault();
    if (can(id, 'copy_file')) act(id, 'copy_file');
    else if (can(id, 'copy_link')) act(id, 'copy_link');
  } else if (e.key === 'a' && e.ctrlKey) {
    e.preventDefault();
    for (const x of rowsShown()) picked.add(idOf(x));
    showPicks();
  } else if (e.key === 'Escape') {
    pickOnly(0);
  }
});

// Leaving the page lets its watch go, so the browser does no work for it.
window.addEventListener('pagehide', () => {
  send('downloads.unwatch', {});
});

onPush('downloads', render);

loadRows();
