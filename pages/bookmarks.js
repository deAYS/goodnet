// The bookmarks page. Text from a bookmark is set with textContent or value only, and only http and https addresses are
// links. A click on one asks the browser to open it.
import { send, onPush, bytes, cut, SEARCH_MAX } from './js/bridge.js';
import { glyph, picker, TICK } from './js/controls.js';
import { menuKeys, pointMenu } from './js/menu.js';
import { readable, siteTile } from './js/tile.js';

const UNDO_MS = 10000;
const SEARCH_WAIT_MS = 120;
const DRAG_START_PX = 4;
const WEB_ADDRESS = /^https?:\/\//i;
// The most bytes the browser takes of a field (src/content/messages).
const NAME_MAX = 1024;
const ADDRESS_MAX = 8192;
const TAGS_MAX = 1024;
const ALIAS_MAX = 64;
const NAME_LONG = 'That name is too long.';
// Why no export began, by the refusal's code.
const NOT_EXPORTED = {
  private: 'Export them from a normal window.',
  export: 'Another export is open. Finish it first.',
};
const ONE_EDITOR = 'Finish this one first.';
// Why a bookmark did not open, by the refusal's code.
const NOT_OPENED = {
  address: 'Only web addresses open from this page.',
  id: 'That bookmark is not there any more.',
};

const $ = (id) => document.getElementById(id);
const folders = $('folders');
const list = $('list');
const scroller = $('scroll');
const title = $('title');
const field = $('q');
const footer = $('count');
const empty = $('empty');
const more = $('more');
const note = $('note');
const noteText = $('note-text');
const undoButton = $('undo');
const importButton = $('import');
const newButton = $('new-folder');
const sources = $('sources');

const PATHS = {
  edit: 'M4 20h4L19 9l-4-4L4 16z',
  trash: 'M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13',
};

// folder is "all", "deleted" or a folder's id. generation changes on each reset, so late answers for an older list are
// dropped.
let folder = 'all';
let searchText = '';
let tree = { folders: [], all: 0, deleted: 0 };
let generation = 0;
let offset = 0;
let loading = false;
let shownRows = 0;
let total = 0;
// The open editor: its bookmark's id and its element.
let editing = null;
let aliasSeq = 0;
let focusId = '';
// The picked rows by id, and the row a pick with Shift starts from.
const picked = new Set();
let pickFrom = '';
let undoAction = null;
let undoTimer = 0;
let searchTimer = 0;
let drag = null;
let dropHover = null;

function node(tag, cls, text) {
  const n = document.createElement(tag);
  if (cls) n.className = cls;
  if (text !== undefined) n.textContent = text;
  return n;
}

function icon(name) {
  const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('aria-hidden', 'true');
  const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
  path.setAttribute('d', PATHS[name]);
  svg.append(path);
  return svg;
}

function iconButton(name, label, onClick) {
  const b = node('button', 'ib');
  b.type = 'button';
  b.setAttribute('aria-label', label);
  b.title = label;
  b.append(icon(name));
  b.addEventListener('click', (e) => {
    e.stopPropagation();
    onClick();
  });
  return b;
}

function hostOf(url) {
  const m = /^[a-z]+:\/\/([^/?#]+)/i.exec(url);
  return m ? m[1] : url;
}

function pathOf(url) {
  const m = /^[a-z]+:\/\/[^/?#]+(.*)$/i.exec(url);
  return m ? readable(m[1]) : '';
}

function setStatus(text, withUndo) {
  noteText.textContent = text;
  undoButton.hidden = !withUndo;
  note.hidden = false;
  clearTimeout(undoTimer);
  undoTimer = setTimeout(() => {
    note.hidden = true;
    undoAction = null;
  }, UNDO_MS);
}

// run undoes what was done to the bookmark or folder id.
function showUndo(text, id, run) {
  undoAction = { id, run };
  setStatus(text, true);
}

undoButton.addEventListener('click', async () => {
  const action = undoAction;
  undoAction = null;
  note.hidden = true;
  clearTimeout(undoTimer);
  if (!action) return;
  const reply = await action.run();
  if (!reply.ok) setStatus('That could not be undone.');
  focusId = action.id;
  reload();
});

// The folder list: All bookmarks, the folders (first Bookmarks itself), Recently deleted.
function renderFolders() {
  const had = folders.contains(document.activeElement) ? document.activeElement.dataset.folder : '';
  folders.replaceChildren();
  folders.append(folderButton('all', 'All bookmarks', tree.all, 0, false));
  folders.append(node('div', 'fsep'));
  for (const f of tree.folders) folders.append(folderButton(f.id, f.title, f.count, f.depth, true));
  folders.append(node('div', 'fsep'));
  folders.append(folderButton('deleted', 'Recently deleted', tree.deleted, 0, false));
  if (had) (folderEl(had) ?? folderEl(folder))?.focus({ preventScroll: true });
}

function folderButton(id, name, count, depth, dropTarget) {
  const b = node('button', 'fi');
  b.type = 'button';
  b.dataset.folder = id;
  b.dataset.depth = String(depth);
  if (dropTarget) b.dataset.drop = '1';
  b.setAttribute('aria-current', id === folder && searchText === '' ? 'true' : 'false');
  b.append(node('span', 'fl', name), node('span', 'n', count.toLocaleString()));
  b.addEventListener('click', () => select(id));
  if (dropTarget) b.addEventListener('contextmenu', (e) => folderMenu(e, b, { id, title: name, count, parent: parentOf(id) }));
  return b;
}

// The folder that holds this one: the last one before it that is a level up.
function parentOf(id) {
  const at = tree.folders.findIndex((f) => f.id === id);
  return tree.folders.slice(0, at).findLast((f) => f.depth === tree.folders[at].depth - 1)?.id ?? '1';
}

// The menu of a folder on the left. The top one cannot be renamed or moved.
function folderMenu(e, el, r) {
  pointMenu(e, el, [
    [{ label: 'Open', hint: 'Enter', act: 'open', run: () => select(r.id) }, ...openAllItem(r)],
    r.id === '1' ? [] : [{ label: 'Edit', act: 'edit', run: () => openFolderEditor(null, r) }],
    r.id === '1' ? [] : [{ label: 'Delete', act: 'delete', run: () => removeFolder(r) }],
  ]);
}

function openAllItem(r) {
  if (r.count === 0) return [];
  return [{ label: `Open ${r.count === 1 ? 'its bookmark' : `all ${r.count.toLocaleString()}`} behind this tab`, act: 'all', run: () => openMany({ folder: r.id }) }];
}

async function removeFolder(r) {
  await removeRow(r);
  await loadTree();
  if (reorderable() && !tree.folders.some((f) => f.id === folder)) select('all');
  else reload();
}

function folderEl(id) {
  return [...folders.querySelectorAll('.fi')].find((b) => b.dataset.folder === id);
}

function titleFor(id) {
  if (id === 'all') return 'All bookmarks';
  if (id === 'deleted') return 'Recently deleted';
  const f = tree.folders.find((x) => x.id === id);
  return f ? f.title : 'Bookmarks';
}

function setTitle() {
  newButton.hidden = searchText !== '' || folder === 'deleted';
  if (searchText !== '') {
    title.textContent = `Search: ${searchText}`;
  } else {
    title.textContent = titleFor(folder);
  }
}

// Whether the rows can be ordered: a folder's own rows, not a search and not Recently deleted.
function reorderable() {
  return searchText === '' && folder !== 'all' && folder !== 'deleted';
}

async function loadTree() {
  const reply = await send('bookmarks.tree', {});
  if (!reply.ok) {
    setStatus('The folders could not be read.');
    return;
  }
  tree = reply.data;
  // The shown folder may have been deleted in another window.
  if (reorderable() && !tree.folders.some((f) => f.id === folder)) folder = 'all';
  renderFolders();
}

function select(id) {
  folder = id;
  searchText = '';
  field.value = '';
  renderFolders();
  setTitle();
  resetList();
  loadList();
}

function resetList() {
  generation++;
  offset = 0;
  loading = false;
  shownRows = 0;
  total = 0;
  editing = null;
  endPicks();
  list.replaceChildren();
  empty.hidden = true;
  more.hidden = true;
}

// The rows of the folder, the search or Recently deleted, from one row on.
function fetchRows(from) {
  return send('bookmarks.list', { folder: searchText !== '' ? 'all' : folder, text: searchText, offset: from });
}

// The next page of the list, below the rows there are.
async function loadList() {
  if (loading) return;
  loading = true;
  const gen = generation;
  const reply = await fetchRows(offset);
  if (gen !== generation) return;
  loading = false;
  if (!reply.ok) {
    setStatus('The bookmarks could not be read.');
    return;
  }
  const data = reply.data;
  list.append(...data.rows.map((r) => rowEl(r, data.icons)));
  offset = data.next;
  shownRows += data.rows.length;
  total = data.total;
  more.hidden = !data.more;
  listed();
}

// Updates the lines round the list and focuses the row that was promised the focus.
function listed() {
  empty.textContent = emptyText();
  empty.hidden = shownRows > 0;
  const some = shownRows < total ? `${shownRows.toLocaleString()} of ` : '';
  footer.textContent = total === 0 ? '' : `${some}${total.toLocaleString()} ${total === 1 ? 'item' : 'items'}`;
  if (focusId) {
    list.querySelector(`[data-id="${focusId}"]`)?.focus({ preventScroll: editing !== null });
    focusId = '';
  }
}

function emptyText() {
  if (searchText !== '') return `No bookmarks match "${searchText}".`;
  if (folder === 'deleted') return 'Nothing is in Recently deleted.';
  if (folder === 'all') return 'No bookmarks yet. The star beside the address adds a page, and Import brings bookmarks from another browser.';
  return 'This folder is empty.';
}

// Reads the folders and as many rows as before again. The old rows stay until the new ones are here;
// then the scroll, the focus and an open editor are put back.
async function reload() {
  const gen = ++generation;
  const top = scroller.scrollTop;
  await loadTree();
  if (gen !== generation) return;
  setTitle();
  const want = Math.max(shownRows, 1);
  const rows = [];
  let last = null;
  let from = 0;
  do {
    const reply = await fetchRows(from);
    if (gen !== generation) return;
    if (!reply.ok) {
      loading = false;
      setStatus('The bookmarks could not be read.');
      return;
    }
    last = reply.data;
    rows.push(...last.rows.map((r) => rowEl(r, last.icons)));
    from = last.next;
  } while (last.more && rows.length < want);
  loading = false;
  const active = document.activeElement;
  if (!focusId && active?.closest('.brow') && list.contains(active)) focusId = active.closest('.brow').dataset.id;
  if (editing) {
    const at = rows.findIndex((el) => el.dataset.id === editing.id);
    if (at !== -1) rows[at] = editing.el;
    else rows.splice([...list.children].indexOf(editing.el), 0, editing.el);
  }
  list.replaceChildren(...rows);
  for (const id of [...picked]) if (!rows.some((el) => el.dataset.id === id)) picked.delete(id);
  showPicks();
  if (editing?.el.contains(active)) active.focus({ preventScroll: true });
  offset = from;
  shownRows = rows.length;
  total = last.total;
  more.hidden = !last.more;
  scroller.scrollTop = top;
  listed();
}

// Takes a row out of the list; the focus goes to the next one, else to the one before.
function dropRow(id) {
  const el = list.querySelector(`[data-id="${id}"]`) ?? (editing?.id === id ? editing.el : null);
  if (!el) return;
  const near = el.nextElementSibling ?? el.previousElementSibling;
  const had = el.contains(document.activeElement);
  if (editing?.el === el) editing = null;
  if (picked.delete(id)) showPicks();
  el.remove();
  generation++;
  loading = false;
  offset = Math.max(0, offset - 1);
  shownRows--;
  total--;
  listed();
  if (had) (near ?? field).focus();
}

// One row, a bookmark or a folder. icons holds the reply's site icons by host.
function rowEl(r, icons) {
  const deleted = r.deleted === true;
  const isFolder = r.kind === 'folder';
  const el = node('div', 'brow');
  el.dataset.id = r.id;
  el.dataset.kind = r.kind;
  el.dataset.parent = r.parent || '';
  el.dataset.position = String(r.position);
  el.tabIndex = 0;
  el.setAttribute('role', 'listitem');

  const grip = node('span', 'grip');
  grip.setAttribute('aria-hidden', 'true');
  if (deleted || !reorderable()) grip.classList.add('off');
  grip.dataset.grip = '1';

  const label = r.title || r.shown || '';
  const kept = icons && Object.hasOwn(icons, r.host) ? icons[r.host] : undefined;
  const fav = siteTile(isFolder ? label : hostOf(r.shown) || label, kept);
  const pick = node('button', 'pickup');
  pick.type = 'button';
  pick.tabIndex = -1;
  pick.setAttribute('aria-label', `Pick ${label}`);
  pick.setAttribute('aria-pressed', 'false');
  pick.append(fav, glyph(TICK, 10, 18));
  pick.addEventListener('click', (e) => {
    if (e.shiftKey) pickTo(r.id);
    else togglePick(r.id);
  });

  const meta = node('div', 'bm2');
  meta.append(node('span', 'bn', label));
  const sub = node('span', 'ba');
  if (isFolder) {
    sub.textContent = `${r.count} ${r.count === 1 ? 'bookmark' : 'bookmarks'}`;
  } else if (WEB_ADDRESS.test(r.url)) {
    const a = node('a', null, hostOf(r.shown));
    a.href = r.url;
    a.rel = 'noreferrer';
    // The row opens it, not the link.
    a.addEventListener('click', (e) => e.preventDefault());
    a.tabIndex = -1;
    sub.append(a, document.createTextNode(pathOf(r.shown)));
  } else {
    sub.textContent = r.shown;
  }
  meta.append(sub);

  el.append(grip, deleted ? fav : pick, meta);
  if (isFolder) el.append(node('span', 'chip', 'Folder'));
  if (searchText !== '' || folder === 'all' || deleted) el.append(node('span', 'chip', r.folder));
  for (const t of r.tags || []) el.append(node('span', 'chip', t));
  if (r.alias) el.append(node('span', 'alias', r.alias));

  const acts = node('span', deleted ? 'bacts stay' : 'bacts');
  if (deleted) {
    acts.append(restoreButton(r));
  } else {
    acts.append(iconButton('edit', `Edit ${label}`, () => edit()));
    acts.append(iconButton('trash', `Delete ${label}`, () => removeRow(r)));
  }
  el.append(acts);

  const act = async (behind = false) => {
    if (deleted) return;
    if (isFolder) {
      select(r.id);
      return;
    }
    const reply = await send('bookmarks.open', { item: r.id, background: behind });
    if (!reply.ok) setStatus(NOT_OPENED[reply.code] ?? 'That could not be opened.');
  };
  const edit = () => (isFolder ? openFolderEditor(el, r) : openEditor(el, r));
  const copy = async () => {
    const reply = await send('bookmarks.copy', { item: r.id });
    setStatus(reply.ok ? 'Link copied.' : 'The link could not be copied.');
  };
  el.addEventListener('contextmenu', (e) => {
    if (e.target.closest('input')) return;
    if (deleted) pointMenu(e, el, [[{ label: 'Restore', act: 'restore', run: () => restoreRow(r) }]]);
    else if (picked.size > 1 && picked.has(r.id)) {
      const links = pickedLinks();
      pointMenu(e, el, [
        links.length > 0 ? [{ label: `Open ${links.length} behind this tab`, act: 'behind', run: openPicked }] : [],
        [{ label: `Delete ${picked.size} picked`, hint: 'Del', act: 'delete', run: removePicked }, { label: 'Pick none', hint: 'Esc', act: 'none', run: endPicks }],
      ]);
    } else {
      const open = { label: isFolder ? 'Open' : 'Open in new tab', hint: 'Enter', act: 'open', run: () => act() };
      pointMenu(e, el, [
        isFolder ? [open, ...openAllItem(r)] : [open, { label: 'Open behind this tab', hint: 'Ctrl+Enter', act: 'behind', run: () => act(true) }],
        isFolder ? [] : [{ label: 'Copy link', hint: 'Ctrl+C', act: 'copy', run: copy }],
        [{ label: 'Edit', hint: 'F2', act: 'edit', run: edit }, { label: 'Pick', hint: 'Space', act: 'pick', run: () => togglePick(r.id) }],
        [{ label: 'Delete', hint: 'Del', act: 'delete', run: () => removeRow(r) }],
      ]);
    }
  });
  // The middle button opens it behind this tab and must not start the engine's scroll mode.
  el.addEventListener('mousedown', (e) => {
    if (e.button === 1) e.preventDefault();
  });
  el.addEventListener('auxclick', (e) => {
    if (e.button !== 1) return;
    e.preventDefault();
    if (!isFolder) act(true);
  });
  el.addEventListener('click', (e) => {
    if (e.target.closest('button')) return;
    if (!deleted && e.shiftKey) pickTo(r.id);
    else if (!deleted && (e.ctrlKey || picked.size > 0)) togglePick(r.id);
    // The end of a text selection is no press on the row.
    else if (String(getSelection()) === '') act();
  });
  el.addEventListener('keydown', (e) => {
    if (e.target !== el || e.altKey) return;
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      const next = e.key === 'ArrowDown' ? el.nextElementSibling : el.previousElementSibling;
      e.preventDefault();
      if (!next) return;
      if (e.shiftKey && !deleted) {
        if (picked.size === 0) togglePick(r.id);
        pickTo(next.dataset.id);
      }
      next.focus();
    } else if (e.key === 'Enter') {
      act(e.ctrlKey || e.shiftKey);
    } else if (e.key === 'F2' && !deleted) {
      edit();
    } else if (e.key === 'c' && e.ctrlKey && !deleted && !isFolder && String(getSelection()) === '') {
      copy();
    } else if (e.key === ' ' && !deleted) {
      e.preventDefault();
      togglePick(r.id);
    } else if (e.key === 'a' && e.ctrlKey && !deleted) {
      e.preventDefault();
      for (const row of list.querySelectorAll('.brow')) picked.add(row.dataset.id);
      showPicks();
    } else if (e.key === 'Escape') {
      endPicks();
    } else if (e.key === 'Delete' && !deleted) {
      if (picked.size > 0) removePicked();
      else removeRow(r);
    }
  });
  return el;
}

function restoreButton(r) {
  const b = node('button', 'btn sm', 'Restore');
  b.type = 'button';
  b.setAttribute('aria-label', `Restore ${r.title || r.shown}`);
  b.addEventListener('click', (e) => {
    e.stopPropagation();
    restoreRow(r);
  });
  return b;
}

async function removeRow(r) {
  const reply = await send('bookmarks.remove', { item: r.id });
  if (!reply.ok) {
    setStatus('That could not be deleted.');
    return;
  }
  showUndo(`Deleted "${reply.data.title}".`, r.id, () => send('bookmarks.undo_remove', { item: r.id }));
  dropRow(r.id);
  loadTree();
}

async function restoreRow(r) {
  const reply = await send('bookmarks.restore', { item: r.id });
  if (!reply.ok) {
    setStatus('That could not be restored.');
    return;
  }
  showUndo(`Restored to ${reply.data.folder}.`, r.id, () => send('bookmarks.undo_restore', { item: r.id }));
  dropRow(r.id);
  loadTree();
}

// One editor at a time, so no typing is lost: opening another goes to the open one and says so.
function editorOpen() {
  if (!editing) return false;
  const line = editing.el.querySelector('.err');
  line.textContent = ONE_EDITOR;
  line.classList.add('warn');
  editing.el.addEventListener('input', () => {
    if (line.textContent === ONE_EDITOR) line.textContent = '';
  }, { once: true });
  editing.el.scrollIntoView({ block: 'nearest' });
  editing.el.querySelector('input').focus({ preventScroll: true });
  return true;
}

// The editor in place of the row. Done waits until the alias can be used.
function openEditor(el, r) {
  if (editorOpen()) return;
  const ed = node('div', 'edit');
  editing = { id: r.id, el: ed };
  const name = input(r.title, 'Name');
  // The shown address leaves out a user name and password; they are kept unless the field is changed.
  const address = input(r.shown, 'Address');
  const edited = () => (address.value.trim() === r.shown.trim() ? r.url : address.value.trim());
  const folderSelect = folderPicker(r.parent);
  const tagsField = input((r.tags || []).join(', '), 'Tags');
  const aliasField = input(r.alias || '', 'Alias');
  aliasField.spellcheck = false;
  const line = node('div', 'err');
  line.setAttribute('aria-live', 'polite');
  const done = node('button', 'btn primary', 'Done');
  done.type = 'button';
  const remove = node('button', 'btn', 'Remove');
  remove.type = 'button';
  const actions = node('div', 'eact');
  actions.append(remove, done);
  ed.append(
    node('span', 'lb', 'Name'), name,
    node('span', 'lb', 'Address'), address,
    node('span', 'lb', 'Folder'), folderSelect.el,
    node('span', 'lb', 'Tags'), tagsField,
    node('span', 'lb', 'Alias'), aliasField,
    line, actions,
  );
  el.replaceWith(ed);
  name.focus();
  name.select();

  const close = () => {
    editing = null;
    focusId = r.id;
    reload();
  };
  let blocked = false;

  const check = async () => {
    const seq = ++aliasSeq;
    // A longer text breaks the same rules as its start, so it may be cut for the check.
    const reply = await send('bookmarks.check_alias', { item: r.id, alias: cut(aliasField.value.trim(), ALIAS_MAX), url: cut(edited(), ADDRESS_MAX) });
    if (seq !== aliasSeq || !ed.isConnected) return;
    if (!reply.ok) return;
    blocked = reply.data.problem === true;
    aliasField.classList.toggle('bad', blocked);
    line.textContent = reply.data.message;
    line.classList.toggle('warn', blocked);
    done.disabled = blocked;
  };
  aliasField.addEventListener('input', check);

  done.addEventListener('click', async () => {
    if (blocked) return;
    const long = tooLong(name.value, edited(), tagsField.value);
    if (long) {
      line.textContent = long;
      line.classList.add('warn');
      return;
    }
    const reply = await send('bookmarks.update', {
      item: r.id,
      title: name.value,
      url: edited(),
      folder: folderSelect.el.dataset.value,
      tags: tagsField.value,
      alias: aliasField.value.trim(),
    });
    if (!reply.ok) {
      line.textContent = reply.code === 'address' ? 'That is not a whole web address.' : 'That could not be saved. The bookmark was not changed.';
      line.classList.add('warn');
      return;
    }
    if (reply.data.saved !== true) {
      line.textContent = reply.data.message;
      line.classList.add('warn');
      return;
    }
    close();
  });

  remove.addEventListener('click', () => removeRow(r));

  editorKeys(ed, done, close);
  if (r.alias) check();
}

// Which field is too long for the browser, as a line, or ''.
function tooLong(title, url, tags) {
  if (bytes(title) > NAME_MAX) return NAME_LONG;
  if (bytes(url) > ADDRESS_MAX) return 'That address is too long.';
  return bytes(tags) > TAGS_MAX ? 'Those tags are too long.' : '';
}

// Enter in an editor is its Done, Escape closes it.
function editorKeys(ed, done, close) {
  ed.addEventListener('keydown', (e) => {
    // The list of folders has its own keys.
    if (e.target.closest('.pop')) return;
    if (e.key === 'Escape') {
      e.preventDefault();
      close();
    } else if (e.key === 'Enter' && e.target.tagName === 'INPUT') {
      e.preventDefault();
      done.click();
    }
  });
}

// The editor of a folder. Without a row it makes a new one in the shown folder.
function openFolderEditor(el, r) {
  if (editorOpen()) return;
  const ed = node('div', 'edit');
  editing = { id: r ? r.id : '', el: ed };
  const name = input(r ? r.title : '', 'Name');
  name.placeholder = 'New folder';
  const where = folderPicker(r ? r.parent : folder === 'all' ? '1' : folder);
  const line = node('div', 'err');
  line.setAttribute('aria-live', 'polite');
  const done = node('button', 'btn primary', 'Done');
  done.type = 'button';
  const cancel = node('button', 'btn', 'Cancel');
  cancel.type = 'button';
  const actions = node('div', 'eact');
  actions.append(cancel, done);
  ed.append(node('span', 'lb', 'Name'), name, node('span', 'lb', 'Folder'), where.el, line, actions);
  if (el) el.replaceWith(ed);
  else list.prepend(ed);
  empty.hidden = true;
  if (!el) scroller.scrollTop = 0;
  name.focus();
  name.select();

  const say = (text) => {
    line.textContent = text;
    line.classList.add('warn');
  };
  const close = () => {
    editing = null;
    if (r) focusId = r.id;
    else newButton.focus();
    reload();
  };
  cancel.addEventListener('click', close);
  done.addEventListener('click', async () => {
    const title = name.value.trim() || (r ? '' : 'New folder');
    if (title === '' || bytes(title) > NAME_MAX) {
      say(title === '' ? 'A folder needs a name.' : NAME_LONG);
      return;
    }
    done.disabled = true;
    const at = where.el.dataset.value;
    const reply = r
      ? await send('bookmarks.update', { item: r.id, title, url: '', folder: at, tags: '', alias: '' })
      : await send('bookmarks.new_folder', { title, folder: at });
    done.disabled = false;
    if (!reply.ok) say(reply.code === 'place' ? 'A folder cannot go that deep.' : 'That could not be saved.');
    else if (r && reply.data.saved !== true) say(reply.data.message);
    else if (r) close();
    else {
      // Shows the new folder where it went, with the focus on its row if it was read.
      editing = null;
      focusId = reply.data.item;
      select(at);
      await loadTree();
    }
  });
  editorKeys(ed, done, close);
}

newButton.addEventListener('click', () => openFolderEditor(null, null));

function input(value, label) {
  const i = node('input', 'text');
  i.type = 'text';
  i.value = value;
  i.setAttribute('aria-label', label);
  i.autocomplete = 'off';
  return i;
}

// The editor's folder choice, indented by depth.
function folderPicker(current) {
  const root = { id: '1', title: 'Bookmarks', depth: 0 };
  const all = [root, ...tree.folders.filter((f) => f.id !== '1')];
  const s = picker('Folder', all.map((f) => ({ value: f.id, label: `${'\u2003'.repeat(f.depth)}${f.title}` })), (id) => s.show(id), true);
  s.show(current);
  return s;
}

// Ctrl and a press, Space, or a press on the icon picks a row; Shift picks all from the last one.
// While rows are picked, a plain press picks too.
const picksBar = $('picks');

function togglePick(id) {
  if (!picked.delete(id)) picked.add(id);
  pickFrom = id;
  showPicks();
}

function pickTo(id) {
  const ids = [...list.querySelectorAll('.brow')].map((el) => el.dataset.id);
  const to = ids.indexOf(id);
  const from = picked.size > 0 ? ids.indexOf(pickFrom) : to;
  const last = from === -1 ? to : from;
  for (const one of ids.slice(Math.min(last, to), Math.max(last, to) + 1)) picked.add(one);
  if (from === -1 || from === to) pickFrom = id;
  getSelection().removeAllRanges();
  showPicks();
}

function showPicks() {
  for (const el of list.querySelectorAll('.brow')) {
    const on = picked.has(el.dataset.id);
    el.classList.toggle('picked', on);
    el.querySelector('.pickup')?.setAttribute('aria-pressed', on ? 'true' : 'false');
  }
  list.classList.toggle('picking', picked.size > 0);
  const was = picksBar.hidden;
  picksBar.hidden = picked.size === 0;
  if (picked.size === 0) return;
  $('picks-text').textContent = `${picked.size.toLocaleString()} picked`;
  const links = pickedLinks().length;
  $('picks-open').hidden = links === 0;
  $('picks-open').textContent = `Open ${links.toLocaleString()}`;
  if (!was) return;
  const root = { id: '1', title: 'Bookmarks', depth: 0 };
  const all = [root, ...tree.folders.filter((f) => f.id !== '1')];
  const move = picker('Move to', all.map((f) => ({ value: f.id, label: `${'\u2003'.repeat(f.depth)}${f.title}` })), movePicked, true);
  move.show('Move to…');
  $('picks-move').replaceChildren(move.el);
}

function endPicks() {
  if (picked.size === 0) return;
  picked.clear();
  showPicks();
}

// The picked rows in list order, in parts, as a message has a size limit.
function pickedParts() {
  const ids = [...list.querySelectorAll('.brow')].map((el) => el.dataset.id).filter((id) => picked.has(id));
  const parts = [];
  for (let i = 0; i < ids.length; i += 300) parts.push(ids.slice(i, i + 300).join(','));
  return parts;
}

async function eachPart(type, parts, fields) {
  let count = 0;
  for (const items of parts) {
    const reply = await send(type, { items, ...fields });
    if (!reply.ok) return { ok: false, count };
    count += reply.data.count;
  }
  return { ok: true, count };
}

async function removePicked() {
  const parts = pickedParts();
  const rows = [...list.querySelectorAll('.brow')];
  const end = rows.findLastIndex((el) => picked.has(el.dataset.id));
  const near = rows.slice(end + 1)[0] ?? rows.findLast((el) => !picked.has(el.dataset.id));
  const done = await eachPart('bookmarks.remove_many', parts, {});
  endPicks();
  if (!done.ok) setStatus('Not all of them could be deleted.');
  else showUndo(`Deleted ${things(done.count)}.`, near?.dataset.id ?? '', () => eachPart('bookmarks.undo_remove_many', parts.reverse(), {}));
  focusId = near?.dataset.id ?? '';
  await reload();
  if (!near) field.focus();
}

// Moves the picked rows into a folder, before the row before there or to its end.
async function movePicked(to, before = '') {
  const parts = pickedParts();
  const asked = parts.reduce((n, items) => n + items.split(',').length, 0);
  const done = await eachPart('bookmarks.place_many', parts, { folder: to, before });
  endPicks();
  if (!done.ok) setStatus('Not all of them could be moved.');
  else if (done.count === 0) setStatus(movedLine(0, asked, titleFor(to)));
  else showUndo(movedLine(done.count, asked - done.count, titleFor(to)), '', () => undoMoves(parts));
  reload();
}

function undoMoves(parts) {
  return eachPart('bookmarks.undo_place_many', [...parts].reverse(), {});
}

// The ids of the picked bookmarks, without folders.
function pickedLinks() {
  return [...list.querySelectorAll('.brow')].filter((el) => el.dataset.kind !== 'folder' && picked.has(el.dataset.id)).map((el) => el.dataset.id);
}

async function openPicked() {
  if (await openMany({ items: pickedLinks().slice(0, 300).join(',') })) endPicks();
}

async function openMany(what) {
  const reply = await send('bookmarks.open_many', what);
  if (!reply.ok) {
    setStatus('They could not be opened.');
    return false;
  }
  const { count, opened } = reply.data;
  setStatus(opened ? `Opened ${count} ${count === 1 ? 'tab' : 'tabs'} behind this one.` : `That would be ${count.toLocaleString()} tabs. Pick 30 or fewer to open them at once.`);
  return opened;
}

// What a move did. stayed: folders that cannot go there (into themselves, or too deep).
function movedLine(moved, stayed, name) {
  const left = stayed > 0 ? `${things(stayed)} cannot go there and stayed.` : '';
  return moved > 0 ? `Moved ${things(moved)} to ${name}. ${left}`.trim() : left;
}

function things(n) {
  return `${n.toLocaleString()} ${n === 1 ? 'item' : 'items'}`;
}

$('picks-open').addEventListener('click', openPicked);
$('picks-delete').addEventListener('click', removePicked);
$('picks-end').addEventListener('click', endPicks);
picksBar.addEventListener('keydown', (e) => {
  if (e.key === 'Escape' && !e.target.closest('.pop')) endPicks();
});

// A drag starts after DRAG_START_PX and takes the other picked rows along. On a row it drops before or after it,
// on a folder at its end.
list.addEventListener('pointerdown', (e) => {
  const row = e.target.closest('.brow');
  if (e.button !== 0 || !row || folder === 'deleted' || e.ctrlKey || e.shiftKey || e.target.closest('.bacts')) return;
  drag = { row, id: row.dataset.id, x: e.clientX, y: e.clientY, active: false };
});
// Or the engine would drag the row's link.
list.addEventListener('dragstart', (e) => {
  if (e.target.closest?.('.brow')) e.preventDefault();
});

const dragNote = node('div', 'dragnote');

function startDrag() {
  drag.active = true;
  drag.many = picked.size > 1 && picked.has(drag.id);
  getSelection().removeAllRanges();
  for (const el of list.querySelectorAll('.brow')) if (drag.many ? picked.has(el.dataset.id) : el === drag.row) el.classList.add('dragging');
  dragNote.textContent = drag.many ? things(picked.size) : drag.row.querySelector('.bn').textContent;
  document.body.append(dragNote);
  document.body.classList.add('moving');
}

function endDrag() {
  drag = null;
  setHover(null);
  dragNote.remove();
  document.body.classList.remove('moving');
  for (const el of list.querySelectorAll('.dragging')) el.classList.remove('dragging');
}

// Scrolls the list while a drag is held at its edge.
function scrollDrag(y) {
  const r = scroller.getBoundingClientRect();
  if (y < r.top + 32) scroller.scrollTop -= 14;
  else if (y > r.bottom - 32) scroller.scrollTop += 14;
}

document.addEventListener('pointermove', (e) => {
  if (!drag) return;
  if (!drag.active) {
    if (Math.abs(e.clientX - drag.x) < DRAG_START_PX && Math.abs(e.clientY - drag.y) < DRAG_START_PX) return;
    startDrag();
  }
  dragNote.style.left = `${Math.min(e.clientX + 14, innerWidth - dragNote.offsetWidth - 6)}px`;
  dragNote.style.top = `${Math.min(e.clientY + 12, innerHeight - dragNote.offsetHeight - 6)}px`;
  scrollDrag(e.clientY);
  setHover(targetAt(e.clientX, e.clientY));
});

document.addEventListener('pointerup', (e) => {
  if (!drag) return;
  const was = drag;
  const target = was.active ? targetAt(e.clientX, e.clientY) : null;
  endDrag();
  if (!was.active) return;
  // Eats the click that ends a drag.
  const eat = (x) => {
    x.preventDefault();
    x.stopImmediatePropagation();
  };
  document.addEventListener('click', eat, { capture: true, once: true });
  setTimeout(() => document.removeEventListener('click', eat, true), 0);
  if (target) moveRow(was.id, target, was.many);
});
document.addEventListener('pointercancel', () => {
  if (drag) endDrag();
});
document.addEventListener('keydown', (e) => {
  if (!drag?.active || e.key !== 'Escape') return;
  e.preventDefault();
  e.stopPropagation();
  endDrag();
}, true);

function inside(el, x, y) {
  const r = el.getBoundingClientRect();
  return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

// What is under the pointer: a folder (on the left or in the list) or a row.
function targetAt(x, y) {
  for (const el of folders.querySelectorAll('[data-drop]')) {
    if (inside(el, x, y)) return { kind: 'folder', folder: el.dataset.folder, el };
  }
  for (const el of list.querySelectorAll('.brow')) {
    if (el.classList.contains('dragging') || !inside(el, x, y)) continue;
    if (el.dataset.kind === 'folder') return { kind: 'folder', folder: el.dataset.id, el };
    if (!reorderable()) return null;
    const r = el.getBoundingClientRect();
    return { kind: 'row', el, before: y < r.top + r.height / 2 };
  }
  return null;
}

function setHover(target) {
  if (dropHover) {
    dropHover.el.classList.remove('drop-before', 'drop-after', 'drop-into');
  }
  dropHover = null;
  if (!target) return;
  if (target.kind === 'folder') {
    target.el.classList.add('drop-into');
  } else {
    target.el.classList.add(target.before ? 'drop-before' : 'drop-after');
  }
  dropHover = target;
}

async function moveRow(id, target, many) {
  let dest;
  let before = '';
  if (target.kind === 'folder') {
    dest = target.folder;
  } else {
    if (!reorderable()) return;
    dest = folder;
    const el = target.el;
    if (target.before) {
      before = el.dataset.id;
    } else {
      let next = el.nextElementSibling;
      while (many && next && picked.has(next.dataset.id)) next = next.nextElementSibling;
      before = next && next.classList.contains('brow') ? next.dataset.id : '';
    }
    if (before === id) return;
  }
  if (many) {
    movePicked(dest, before);
    return;
  }
  const from = list.querySelector(`[data-id="${id}"]`)?.dataset.parent;
  if (target.kind === 'folder' && from === dest) return;
  const reply = await send('bookmarks.place', { item: id, folder: dest, before });
  if (!reply.ok) {
    setStatus('That could not be moved.');
    return;
  }
  if (from !== dest) showUndo(movedLine(1, 0, titleFor(dest)), id, () => undoMoves([id]));
  focusId = id;
  reload();
}

// Alt+Up and Alt+Down move the focused row by one place in its folder.
list.addEventListener('keydown', async (e) => {
  if (!e.altKey || (e.key !== 'ArrowUp' && e.key !== 'ArrowDown')) return;
  const row = e.target.closest('.brow');
  if (!row || !reorderable()) return;
  e.preventDefault();
  const reply = await send('bookmarks.shift', { item: row.dataset.id, step: e.key === 'ArrowUp' ? -1 : 1 });
  if (!reply.ok) return;
  focusId = row.dataset.id;
  reload();
});

// Searches a moment after the last key; an empty text shows the folder again.
field.addEventListener('input', () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(() => {
    const text = cut(field.value.trim(), SEARCH_MAX);
    if (text === searchText) return;
    searchText = text;
    renderFolders();
    setTitle();
    resetList();
    loadList();
  }, SEARCH_WAIT_MS);
});

scroller.addEventListener('scroll', () => {
  if (more.hidden || loading) return;
  if (scroller.scrollTop + scroller.clientHeight >= scroller.scrollHeight - 160) loadList();
});
more.addEventListener('click', () => loadList());

// The import: an HTML file, or a browser profile that was found.
importButton.addEventListener('click', async (e) => {
  e.stopPropagation();
  if (!sources.hidden) {
    closeSources();
    return;
  }
  const reply = await send('bookmarks.sources', {});
  if (!reply.ok) return;
  sources.replaceChildren();
  reply.data.names.forEach((name, i) => {
    const b = node('button', null, name);
    b.type = 'button';
    b.setAttribute('role', 'menuitem');
    b.addEventListener('click', async () => {
      closeSources();
      const started = await send('bookmarks.import', { source: i });
      if (!started.ok) setStatus(started.code === 'private' ? 'Import them in a normal window.' : 'The import could not start.');
    });
    sources.append(b);
  });
  sources.hidden = false;
  importButton.setAttribute('aria-expanded', 'true');
  sources.querySelector('button')?.focus();
});

$('export').addEventListener('click', async () => {
  const reply = await send('bookmarks.export', {});
  if (!reply.ok) setStatus(NOT_EXPORTED[reply.code] ?? 'The bookmarks could not be exported.');
});

function closeSources() {
  sources.hidden = true;
  importButton.setAttribute('aria-expanded', 'false');
}

document.addEventListener('click', closeSources);
menuKeys(sources, () => importButton, closeSources);

// The list may have changed in another window meanwhile.
document.addEventListener('visibilitychange', () => {
  if (!document.hidden) reload();
});

// An import ends later than it was asked for, and one from Settings brings bookmarks too.
onPush('bookmarks', () => reload());
send('bookmarks.watch', {});
reload();
