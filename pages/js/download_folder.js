// The Download folder row: the folder files go to, a button that opens the Windows folder dialog (the app does, and
// answers when it is closed), and one that goes back to the usual Downloads folder. Every line is written with textContent.
import { send } from './bridge.js';
import { node, button } from './controls.js';

const NAME = 'downloads_folder';
// What stands for the path when Windows does not say where the Downloads folder is.
const USUAL = 'Your Downloads folder';
// Why a folder was not taken, by the code of the refusal.
const REFUSED = {
  gone: 'That folder is not there. Nothing was changed.',
  locked: 'goodnet may not save files in that folder. Nothing was changed.',
  long: 'The path of that folder is too long. Nothing was changed.',
  busy: 'Another file dialog is open. Close it first.',
};
const NOT_SAVED = 'This change was not saved.';
// What a download does while the folder is not there: gone is a folder whose drive is there, away one whose drive is not.
const MISSING = {
  gone: 'This folder is not there now. The next download makes it again.',
  away: 'This folder is not there now, so downloads do not finish. Connect its drive or choose another folder.',
};

// Mounts the row's buttons in ctl and the path after the description. changed() runs after an answer and resolves when
// the page has read the settings again. Returns show(folder, chosen) for the folder the app gives ({ path, state }) and
// whether it is another than the usual one, and line() for the line under the row.
export function mountDownloadFolder(ctl, desc, { readOnly, changed }) {
  const path = node('div', 'spath');
  const head = node('span', 'phead');
  const tail = node('span', 'ptail');
  path.append(head, tail);
  desc.after(path);
  let waiting = false;
  let problem = '';
  let state = '';

  // One question at a time. The buttons are not disabled meanwhile, so the focus stays on the one pressed.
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

  // The path is one text in two parts: the last folder, and what is before it, which is cut first when there is no room.
  function show(folder, chosen) {
    const text = folder?.path || USUAL;
    const cut = text.replace(/\\+$/, '').lastIndexOf('\\');
    head.textContent = cut > 0 ? text.slice(0, cut) : '';
    tail.textContent = cut > 0 ? text.slice(cut) : text;
    path.title = text;
    state = folder?.state ?? '';
    // The button that goes away hands its focus to the one that stays.
    if (!chosen && document.activeElement === usual) choose.focus();
    usual.hidden = !chosen;
  }

  return { show, line: () => problem || (MISSING[state] ?? '') };
}
