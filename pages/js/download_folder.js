// The Download folder row. The app opens the folder dialog and answers when it is closed.
import { send } from './bridge.js';
import { node, button } from './controls.js';

const NAME = 'downloads_folder';
// Shown when Windows does not say where the Downloads folder is.
const USUAL = 'Your Downloads folder';
// Why a folder was not taken, by the refusal's code.
const REFUSED = {
  gone: 'That folder is not there. Nothing was changed.',
  locked: 'goodnet may not save files in that folder. Nothing was changed.',
  long: 'The path of that folder is too long. Nothing was changed.',
  busy: 'Another file dialog is open. Close it first.',
};
const NOT_SAVED = 'This change was not saved.';
// What downloads do while the folder is missing. gone: its drive is there, away: its drive is not.
const MISSING = {
  gone: 'This folder is not there now. The next download makes it again.',
  away: 'This folder is not there now, so downloads do not finish. Connect its drive or choose another folder.',
};

// Puts the buttons in ctl and the path after desc. changed() resolves when the page has read the settings again.
// Returns show(folder, chosen), chosen for any but the usual folder, and line() for the note.
export function mountDownloadFolder(ctl, desc, { readOnly, changed }) {
  const path = node('div', 'spath');
  const head = node('span', 'phead');
  const tail = node('span', 'ptail');
  path.append(head, tail);
  desc.after(path);
  let waiting = false;
  let problem = '';
  let state = '';

  // One question at a time. The buttons stay enabled, so the focus stays on the pressed one.
  async function ask(type, fields) {
    if (waiting) return;
    waiting = true;
    const reply = await send(type, fields);
    waiting = false;
    problem = reply.ok ? '' : REFUSED[reply.code] ?? NOT_SAVED;
    await changed();
  }

  const usual = button('Use Downloads', 'plain', () => ask('settings.set', { name: NAME, value: '' }));
  const choose = button('Choose folder', '', () => ask('settings.choose_folder', {}));
  usual.disabled = readOnly;
  choose.disabled = readOnly;
  ctl.append(usual, choose);

  // The path in two parts, so the part before the last folder is cut first.
  function show(folder, chosen) {
    const text = folder?.path || USUAL;
    const cut = text.replace(/\\+$/, '').lastIndexOf('\\');
    head.textContent = cut > 0 ? text.slice(0, cut) : '';
    tail.textContent = cut > 0 ? text.slice(cut) : text;
    path.title = text;
    state = folder?.state ?? '';
    // The button that goes away hands its focus to the other one.
    if (!chosen && document.activeElement === usual) choose.focus();
    usual.hidden = !chosen;
  }

  return { show, line: () => problem || (MISSING[state] ?? '') };
}
