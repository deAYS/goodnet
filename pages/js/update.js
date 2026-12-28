// The update row of the About section. It asks for the state when shown, after a button, and on a push.
// Text is set with textContent only.
import { send, onPush } from './bridge.js';
import { node, button } from './controls.js';

const TITLE = 'goodnet';
const CHECK = 'Check now';
const RESTART = 'Restart to update';
const FAILED = 'That did not work.';
const NOT_READY = 'The update is not ready any more.';
const PRIVATE_NOTE = 'Updates are the same in every window. Private windows do not check or restart.';

// Draws the row into box; readOnly in a private window. state: the update state of settings.get. Returns refresh.
export function mountUpdates(box, { readOnly, state }) {
  const row = node('div', 'srow');
  const body = node('div', 'sbody');
  const name = node('div', 'sn', TITLE);
  const line = node('div', 'sd');
  line.setAttribute('aria-live', 'polite');
  const last = node('div', 'snote');
  const note = node('div', 'snote');
  note.setAttribute('aria-live', 'polite');
  body.append(name, line, last, note);
  const ctl = node('div', 'ctl');
  const check = button(CHECK);
  const restart = button(RESTART, 'primary');
  restart.hidden = true;
  ctl.append(check, restart);
  row.append(body, ctl);
  box.append(row);
  check.disabled = readOnly;
  restart.disabled = readOnly;
  if (readOnly) note.textContent = PRIVATE_NOTE;

  function paint(data) {
    name.textContent = `${TITLE} ${data.version}`;
    line.textContent = data.line;
    last.textContent = data.last ? `Last checked ${data.last}.` : '';
    restart.hidden = !data.ready;
  }

  // Asks for pushes only once the row is shown.
  let watching = false;
  async function refresh() {
    if (!watching) {
      watching = true;
      send('update.watch', {});
    }
    const reply = await send('update.state', {});
    if (!reply.ok) {
      line.textContent = FAILED;
      return;
    }
    paint(reply.data);
  }

  check.addEventListener('click', async () => {
    check.disabled = true;
    const reply = await send('update.check', {});
    check.disabled = readOnly;
    note.textContent = reply.ok ? '' : FAILED;
    if (reply.ok) paint(reply.data);
  });

  restart.addEventListener('click', async () => {
    restart.disabled = true;
    const reply = await send('update.restart', {});
    restart.disabled = readOnly;
    if (reply.ok) return;
    note.textContent = NOT_READY;
    refresh();
  });

  onPush('update', () => refresh());
  if (state) paint(state);
  return { refresh };
}
