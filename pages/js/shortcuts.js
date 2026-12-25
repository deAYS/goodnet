// The Keyboard section: every shortcut in plain words with its keys, a card for each group. The browser sends the
// list (src/app/key_list, the one the card of F1 shows), so the page names no key itself. Every text is written with
// textContent.
import { send } from './bridge.js';
import { node, button } from './controls.js';
import { searchForm } from './search_form.js';

// "Ctrl+Shift+T" as its keys, and "Ctrl+1 to 8" with the word between two of them; the plus of "Ctrl++" is a key.
function keysOf(text) {
  const box = node('span', 'keys');
  const parts = text === 'Ctrl++' ? ['Ctrl', '+'] : text.split(' ').flatMap((w) => w.split('+'));
  for (const part of parts) box.append(part === 'to' ? node('span', 'kor', part) : node('kbd', null, part));
  return box;
}

// Draws the lines into box, after the section's heading. Returns the cards, for the page to hide the empty ones, and
// what the settings search asks: filter shows the lines with every word and says how many there are.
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
