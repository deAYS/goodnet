// The Block ads and trackers row of the Privacy section. It suggests uBlock Origin Lite. Until the extension is
// installed, a button starts the same verified install as Add extension…; once it is, the row has its switch, which
// shows its new state at once and goes back with a line when the browser could not do it. The browser holds the extension's ID; the page names none. Every line is
// written with textContent. A private window draws the row with its controls off.
import { send, onPush } from './bridge.js';
import { node, button, toggle } from './controls.js';

const TITLE = 'Block ads and trackers';
const SUGGEST = 'goodnet suggests uBlock Origin Lite, a free blocker from the Chrome Web Store.';
const ADD = 'Add uBlock Origin Lite';
const ON = 'uBlock Origin Lite blocks them.';
const OFF = 'uBlock Origin Lite is added, but turned off.';
const NOT_ON = 'It could not be turned on.';
const NOT_OFF = 'It could not be turned off.';
const PRIVATE_NOTE = 'Read-only in a private window.';
const FAILED = 'That did not work.';
// How long the row points at the bar at the top of the window, which tells the rest.
const POINT_MS = 10000;
const WORDS = ['ads', 'trackers', 'blocker', 'ublock', 'origin', 'adblock'];

// Draws the row into box, after the section's note. readOnly is true in a settings window that cannot change
// anything. Returns what the settings search asks of the row.
export function mountBlocker(box, { readOnly }) {
  const haystack = [TITLE, SUGGEST, ...WORDS].join(' ').toLowerCase();
  const row = node('div', 'srow');
  const body = node('div', 'sbody');
  const name = node('div', 'sn', TITLE);
  const desc = node('div', 'sd', SUGGEST);
  const line = node('div', 'snote');
  line.setAttribute('aria-live', 'polite');
  body.append(name, desc, line);

  const ctl = node('div', 'ctl');
  const addBtn = button(ADD);
  const sw = toggle(TITLE, (on) => turn(on));
  sw.hidden = true;
  ctl.append(addBtn, sw);
  row.append(body, ctl);
  box.append(row);

  let state = 'absent';
  let privateWindow = readOnly;
  let turning = false;

  function draw() {
    const off = privateWindow;
    addBtn.hidden = state !== 'absent';
    addBtn.disabled = off;
    sw.hidden = state === 'absent';
    sw.disabled = off;
    sw.setAttribute('aria-checked', state === 'on' ? 'true' : 'false');
    desc.textContent = state === 'on' ? ON : state === 'off' ? OFF : SUGGEST;
    line.textContent = off ? PRIVATE_NOTE : '';
  }

  async function refresh() {
    const reply = await send('blocker.state', {});
    if (!reply.ok) {
      line.textContent = FAILED;
      return;
    }
    if (turning) return;
    state = reply.data.state;
    privateWindow = privateWindow || reply.data.private_window === true;
    draw();
  }

  addBtn.addEventListener('click', async () => {
    addBtn.disabled = true;
    const reply = await send('blocker.add', {});
    addBtn.disabled = privateWindow;
    const said = reply.ok ? reply.data.line : FAILED;
    line.textContent = said;
    setTimeout(() => {
      if (line.textContent === said) draw();
    }, POINT_MS);
  });

  async function turn(on) {
    if (turning) return;
    turning = true;
    state = on ? 'on' : 'off';
    draw();
    const reply = await send('blocker.enable', { on });
    turning = false;
    if (reply.ok) return refresh();
    state = on ? 'off' : 'on';
    draw();
    line.textContent = on ? NOT_ON : NOT_OFF;
  }

  // The browser pushes this when the extensions may have changed (an install, a switch, a removal).
  onPush('extensions', () => refresh());
  refresh();

  return {
    // Shows the row for the search's words (every word must be in its text), and says whether it does.
    filter(ws) {
      const ok = ws.every((w) => haystack.includes(w));
      row.hidden = !ok;
      return ok;
    },
  };
}
