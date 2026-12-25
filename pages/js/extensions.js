// The Extensions section of the settings page. One row per installed extension, as in the extensions menu: its icon, its
// name, a pin and a switch. A press on the row opens what one needs less often: its version and memory, what of it does
// not work in goodnet, Options, Check for updates and Remove…, which asks first. The heading has Check for updates and
// Add extension…. The list comes from extensions.list and again when the browser pushes a change; a row that is there
// stays and takes what changed. The switch and the pin show their new state at once, and go back with a line in the row
// when the browser could not do it. Every name, version, message and address is written with textContent or value. A
// private window draws the same list with every control off.
import { send, onPush } from './bridge.js';
import { node, button, toggle, glyph } from './controls.js';

const SECTION_NOTE = 'From the Chrome Web Store. goodnet checks each one before it is added.';
const FOOT_NOTE = 'Extensions do not run in private windows.';
const NONE_NOTE = 'No extensions yet. Press Add to goodnet on a page of the Chrome Web Store, or add one here by its link.';
const PLACEHOLDER = 'Store link or 32-letter ID';
const FAILED = 'That did not work.';
const NOT_ON = 'It could not be turned on.';
const NOT_OFF = 'It could not be turned off.';
const NOT_PINNED = 'Its pin could not be changed.';
const NOT_REMOVED = 'It could not be removed.';
const REMOVE_NOTE = 'Its files are deleted from goodnet, and its pin goes with it.';
const CHECKING_ALL = 'Checking for updates…';
const CHECKING = 'Checking…';
const NO_CHECK = 'Could not check just now.';
const OPENED = 'The options page opened in a tab.';
const PIN = 'M6 2.5h4l-.5 4L12 9H4l2.5-2.5zM8 9v4.5';
const CHEVRON = 'm3 4.6 3 3 3-3';

// Draws the section into box; its two buttons go into the heading, head. words are the words the settings search finds it by; readOnly is
// true in a private window. Returns what the settings search asks of the section.
export function mountExtensions(box, { readOnly, head, words }) {
  const haystack = ['Extensions', SECTION_NOTE, ...words].join(' ').toLowerCase();
  const status = node('p', 'estatus');
  status.setAttribute('aria-live', 'polite');
  const list = node('div', 'card');

  const addBox = node('div', 'eadd');
  addBox.hidden = true;
  const field = node('input', 'text');
  field.type = 'text';
  field.placeholder = PLACEHOLDER;
  field.setAttribute('aria-label', 'Store link or extension ID');
  field.autocomplete = 'off';
  field.spellcheck = false;
  const addLine = node('p', 'estatus');
  addLine.setAttribute('aria-live', 'polite');
  const addCancel = button('Cancel', '', () => closeAdd());
  const addGo = button('Add', 'primary', () => submitAdd());
  addBox.append(field, addCancel, addGo, addLine);

  const checkAll = button('Check for updates', 'plain', () => checkEverything());
  const add = button('Add extension…', '', () => openAdd());
  checkAll.disabled = readOnly;
  add.disabled = readOnly;
  head.append(checkAll, add);

  box.append(node('p', 'lead', SECTION_NOTE), addBox, status, list, node('p', 'gline efoot', FOOT_NOTE));

  function say(text) {
    status.textContent = text;
  }

  // The rows that are drawn, by the extension's ID.
  const rows = new Map();
  let checkingAll = false;

  function openAdd() {
    addBox.hidden = false;
    field.focus();
  }

  function closeAdd() {
    addBox.hidden = true;
    field.value = '';
    addLine.textContent = '';
  }

  async function submitAdd() {
    if (readOnly) return;
    addGo.disabled = true;
    const reply = await send('extensions.add', { entry: field.value });
    addGo.disabled = false;
    if (!reply.ok) {
      addLine.textContent = FAILED;
      return;
    }
    addLine.textContent = reply.data.line;
    if (reply.data.started) closeAdd();
  }

  field.addEventListener('keydown', (e) => {
    if (e.key === 'Enter') submitAdd();
    if (e.key === 'Escape') closeAdd();
  });

  async function checkEverything() {
    if (checkingAll) return;
    checkingAll = true;
    say(CHECKING_ALL);
    const reply = await send('extensions.check', {});
    checkingAll = false;
    say(reply.ok ? reply.data.line : NO_CHECK);
  }

  function show(items, privateWindow) {
    checkAll.disabled = readOnly || items.length === 0;
    for (const [id, row] of rows) {
      if (items.some((item) => item.id === id)) continue;
      row.el.remove();
      rows.delete(id);
    }
    list.querySelector('.enone')?.remove();
    if (items.length === 0) list.append(node('div', 'enone', NONE_NOTE));
    items.forEach((item, at) => {
      let row = rows.get(item.id);
      if (!row) {
        row = makeRow(item.id, privateWindow || readOnly);
        rows.set(item.id, row);
      }
      row.update(item);
      if (list.children[at] !== row.el) list.insertBefore(row.el, list.children[at] ?? null);
    });
  }

  function makeRow(id, off) {
    const el = node('div', 'erow');
    const top = node('div', 'etop');
    const open = node('button', 'eopen');
    open.type = 'button';
    const icon = node('span', 'ext');
    const name = node('span', 'ename');
    const arrow = node('span', 'earrow');
    arrow.append(glyph(CHEVRON, 12, 12));
    open.append(icon, name, arrow);

    const pin = node('button', 'epin');
    pin.type = 'button';
    pin.append(glyph(PIN, 16, 16));
    pin.disabled = off;
    const sw = toggle('', (on) => turn(on));
    sw.disabled = off;
    top.append(open, pin, sw);

    // What went wrong stands in the row itself, open or not.
    const trouble = node('div', 'elim warn etrouble');
    trouble.setAttribute('role', 'status');

    const more = node('div', 'emore');
    more.id = `more-${id}`;
    more.inert = true;
    open.setAttribute('aria-controls', more.id);
    open.setAttribute('aria-expanded', 'false');
    const inner = node('div', 'emore-in');
    const detail = node('div', 'edet');
    const limits = node('div', 'edet elimits');
    const told = node('div', 'edet echeck');
    told.setAttribute('aria-live', 'polite');
    const buttons = node('div', 'cbtns');
    const options = button('Options', 'plain', async () => {
      const reply = await send('extensions.options', { item: id });
      if (reply.ok) say(OPENED);
      else told.textContent = FAILED;
    });
    const check = button('Check for updates', 'plain', async () => {
      if (told.textContent === CHECKING) return;
      told.textContent = CHECKING;
      const reply = await send('extensions.check', { item: id });
      told.textContent = reply.ok ? reply.data.line : NO_CHECK;
    });
    const remove = button('Remove…', 'plain', () => askRemove());
    for (const b of [options, check, remove]) b.disabled = off;
    buttons.append(options, check, remove);

    const card = node('div', 'ecard');
    card.hidden = true;
    const question = node('p', 'ecard-title');
    const cancel = button('Cancel', '', () => {
      card.hidden = true;
      buttons.hidden = false;
      remove.focus();
    });
    const go = button('Remove', 'primary', async () => {
      go.disabled = true;
      const reply = await send('extensions.remove', { item: id });
      go.disabled = false;
      cancel.click();
      if (reply.ok) refresh();
      else trouble.textContent = NOT_REMOVED;
    });
    card.append(question, node('p', 'gline', REMOVE_NOTE), cancel, go);
    inner.append(detail, limits, told, buttons, card);
    more.append(inner);
    el.append(top, trouble, more);

    let item = null;
    // What the user asked for and the browser has not answered yet; it shows meanwhile.
    let wantOn = null;
    let wantPin = null;

    open.addEventListener('click', () => {
      const opened = !el.classList.contains('open');
      el.classList.toggle('open', opened);
      open.setAttribute('aria-expanded', String(opened));
      more.inert = !opened;
    });

    function askRemove() {
      card.hidden = false;
      buttons.hidden = true;
      cancel.focus();
    }

    async function turn(on) {
      if (wantOn !== null) return;
      wantOn = on;
      trouble.textContent = '';
      draw();
      const reply = await send('extensions.enable', { item: id, on });
      wantOn = null;
      if (reply.ok) item = { ...item, enabled: on };
      else trouble.textContent = on ? NOT_ON : NOT_OFF;
      draw();
      refresh();
    }

    pin.addEventListener('click', async () => {
      if (wantPin !== null) return;
      wantPin = !item.pinned;
      trouble.textContent = '';
      draw();
      const reply = await send('extensions.pin', { item: id, on: wantPin });
      if (reply.ok) item = { ...item, pinned: wantPin };
      else trouble.textContent = NOT_PINNED;
      wantPin = null;
      draw();
      refresh();
    });

    function draw() {
      const on = wantOn ?? item.enabled;
      const pinned = wantPin ?? item.pinned;
      el.classList.toggle('off', !on);
      name.textContent = item.name;
      if (item.icon) {
        if (icon.firstChild?.src !== item.icon) {
          const img = node('img');
          img.alt = '';
          img.src = item.icon;
          icon.replaceChildren(img);
        }
      } else icon.textContent = item.letter;
      icon.classList.toggle('pic', Boolean(item.icon));
      sw.setAttribute('aria-label', item.name);
      sw.setAttribute('aria-checked', on ? 'true' : 'false');
      pin.setAttribute('aria-pressed', pinned ? 'true' : 'false');
      pin.setAttribute('aria-label', `Pin ${item.name} to the toolbar`);
      pin.title = pinned ? 'Unpin' : 'Pin to toolbar';
      detail.textContent = item.detail;
      limits.textContent = item.note ? `${item.note}.` : '';
      options.hidden = !(item.options && on);
      question.textContent = `Remove ${item.name}?`;
    }

    return {
      el,
      update(next) {
        item = next;
        draw();
      },
    };
  }

  async function refresh() {
    const reply = await send('extensions.list', {});
    if (!reply.ok) {
      say('Extensions could not be read.');
      return;
    }
    show(reply.data.items, reply.data.private_window === true);
  }

  // The browser pushes this when the list may have changed; the page asks for the list again.
  onPush('extensions', () => refresh());
  send('extensions.watch', {});
  refresh();

  return {
    matches(ws) {
      return ws.every((w) => haystack.includes(w));
    },
  };
}
