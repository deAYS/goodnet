// The Default browser row. Its button registers goodnet and opens Windows' Default apps, where the user confirms.
// Text is set with textContent only.
import { send } from './bridge.js';
import { node, button } from './controls.js';

export const DEFAULT_WORDS = ['default', 'browser', 'http', 'https', 'windows'];
const TITLE = 'Default browser';
const BUTTON = 'Make goodnet the default';
const FAILED = 'That did not work.';
const PRIVATE_NOTE = 'Private windows do not change this.';

// Draws the row into box; readOnly in a private window. Returns what the settings search asks.
export function mountDefaultBrowser(box, { readOnly }) {
  const haystack = [TITLE, BUTTON, ...DEFAULT_WORDS].join(' ').toLowerCase();
  const row = node('div', 'srow');
  const body = node('div', 'sbody');
  const name = node('div', 'sn', TITLE);
  const line = node('div', 'sd');
  line.setAttribute('aria-live', 'polite');
  const note = node('div', 'snote');
  note.setAttribute('aria-live', 'polite');
  body.append(name, line, note);
  const ctl = node('div', 'ctl');
  const make = button(BUTTON);
  make.disabled = readOnly;
  ctl.append(make);
  row.append(body, ctl);
  box.append(row);
  if (readOnly) note.textContent = PRIVATE_NOTE;

  // The button's message goes once Windows gives another answer.
  async function refresh() {
    const reply = await send('default.state', {});
    const now = reply.ok ? reply.data.line : FAILED;
    if (line.textContent === now) return;
    if (line.textContent !== '' && !readOnly) note.textContent = '';
    line.textContent = now;
  }

  make.addEventListener('click', async () => {
    make.disabled = true;
    const reply = await send('default.make', {});
    make.disabled = readOnly;
    if (!reply.ok) {
      note.textContent = FAILED;
      return;
    }
    note.textContent = reply.data.line;
    refresh();
  });

  refresh();
  // The user answers in Windows' own page and comes back to this window.
  window.addEventListener('focus', refresh);

  return {
    // Shows the row if its text has every search word, and says whether it does.
    filter(ws) {
      const ok = ws.every((w) => haystack.includes(w));
      row.hidden = !ok;
      return ok;
    },
  };
}
