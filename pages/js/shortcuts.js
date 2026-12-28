// The Keyboard section. The browser sends the list (src/app/key_list), so the page names no key itself.
// Text is set with textContent only.
import { send } from './bridge.js';
import { node, button } from './controls.js';
import { searchForm } from './search_form.js';

// "Ctrl+1 to 8" keeps the word between its keys; in "Ctrl++" the last plus is a key.
function keysOf(text) {
  const box = node('span', 'keys');
  const parts = text === 'Ctrl++' ? ['Ctrl', '+'] : text.split(' ').flatMap((w) => w.split('+'));
  for (const part of parts) box.append(part === 'to' ? node('span', 'kor', part) : node('kbd', null, part));
  return box;
}

// Draws the lines into box. Returns the cards, so the page can hide empty ones, and filter for the settings search.
export function mountShortcuts(box, lines, { readOnly, head }) {
  // A private window has no practice page.
  if (!readOnly) head.append(button('Practice these', '', () => send('settings.practice', {})));
  const cards = [];
  const rows = [];
  let last = null;
  for (const line of lines) {
    if (last?.name !== line.group) {
      last = { name: line.group, title: node('h3', 'ctitle', line.group), el: node('dl', 'card') };
      box.append(last.title, last.el);
      cards.push(last);
    }
    const row = node('div', 'srow krow');
    const keys = node('dd', 'ctl');
    line.keys.forEach((k, i) => {
      if (i > 0) keys.append(node('span', 'kor', 'or'));
      keys.append(keysOf(k));
    });
    row.append(node('dt', 'sn', line.name), keys);
    last.el.append(row);
    rows.push({ row, haystack: searchForm(['shortcut keyboard keys', line.group, line.name, ...line.keys, ...line.words].join(' ')) });
  }
  return {
    cards,
    filter(ws) {
      let shown = 0;
      for (const r of rows) {
        r.row.hidden = !ws.every((w) => r.haystack.includes(w));
        if (!r.row.hidden) shown++;
      }
      return shown;
    },
  };
}
