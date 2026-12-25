// The drawn keyboard and mouse. The letters are those of the user's own keyboard (practice.state's labels, by the
// key's name in the page), so a shortcut's letter is drawn where the user finds it. A keyboard with a key between Shift
// and Z has the tall Enter that comes with it. In a small window only the keys of the step are drawn.
import { node } from './controls.js';

const SVG = document.querySelector('svg').namespaceURI;
// A key is this wide and tall, and the rows this far apart, in the bench's units. A row is 15 keys wide.
const UNIT = 644 / 15;
const GAP = 4;
const TALL = 36;
const ROW_KEYS = 15;

const US = { Backquote: '`', Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']', Backslash: '\\', Semicolon: ';', Quote: "'", Comma: ',', Period: '.', Slash: '/' };
const NAMES = {
  Escape: 'Esc', Backspace: 'Back', Tab: 'Tab', CapsLock: 'Caps', Enter: 'Enter', ShiftLeft: 'Shift', ShiftRight: 'Shift',
  ControlLeft: 'Ctrl', ControlRight: 'Ctrl', AltLeft: 'Alt', AltRight: 'Alt', MetaLeft: 'Win', MetaRight: 'Win', ContextMenu: 'Menu', Space: '',
};
const FIRST = { Ctrl: 'ControlLeft', Shift: 'ShiftLeft', Alt: 'AltLeft', Esc: 'Escape', ' ': 'Space' };

const letters = (s) => [...s].map((c) => [`Key${c}`, 1]);
const digits = [...'1234567890'].map((c) => [`Digit${c}`, 1]);
const functions = (a, b) => Array.from({ length: b - a + 1 }, (_, i) => [`F${a + i}`, 1]);
const space = (w) => [null, w];

function rowsOf(iso) {
  return [
    [['Escape', 1], space(1), ...functions(1, 4), space(0.5), ...functions(5, 8), space(0.5), ...functions(9, 12)],
    [['Backquote', 1], ...digits, ['Minus', 1], ['Equal', 1], ['Backspace', 2]],
    [['Tab', 1.5], ...letters('QWERTYUIOP'), ['BracketLeft', 1], ['BracketRight', 1], iso ? ['Enter', 1.5] : ['Backslash', 1.5]],
    [['CapsLock', 1.75], ...letters('ASDFGHJKL'), ['Semicolon', 1], ['Quote', 1], ...(iso ? [['Backslash', 1], space(1.25)] : [['Enter', 2.25]])],
    [...(iso ? [['ShiftLeft', 1.25], ['IntlBackslash', 1]] : [['ShiftLeft', 2.25]]), ...letters('ZXCVBNM'), ['Comma', 1], ['Period', 1], ['Slash', 1], ['ShiftRight', 2.75]],
    [['ControlLeft', 1.25], ['MetaLeft', 1.25], ['AltLeft', 1.25], ['Space', 6.25], ['AltRight', 1.25], ['MetaRight', 1.25], ['ContextMenu', 1.25], ['ControlRight', 1.25]],
  ];
}

function shape(name, attributes) {
  const el = document.createElementNS(SVG, name);
  for (const [k, v] of Object.entries(attributes)) el.setAttribute(k, v);
  return el;
}

// The outline of the tall Enter: 1.5 keys wide over the first row, 1.25 over the second.
function enterShape() {
  const w = 1.5 * UNIT - GAP;
  const h = 2 * TALL + GAP;
  const x = 0.25 * UNIT;
  const r = 7;
  const d = `M${r} 0H${w - r}Q${w} 0 ${w} ${r}V${h - r}Q${w} ${h} ${w - r} ${h}H${x + r}Q${x} ${h} ${x} ${h - r}V${TALL + 3}Q${x} ${TALL} ${x - 3} ${TALL}H${r}Q0 ${TALL} 0 ${TALL - r}V${r}Q0 0 ${r} 0z`;
  const svg = shape('svg', { viewBox: `0 0 ${w} ${h}`, preserveAspectRatio: 'none' });
  svg.append(shape('path', { d }));
  return svg;
}

export function makeKeys(labels) {
  const iso = !!labels.IntlBackslash && labels.IntlBackslash !== labels.Backslash;
  const el = node('div', 'hands');
  el.setAttribute('aria-hidden', 'true');
  const board = node('div', 'board');
  const few = node('div', 'few');
  const where = {};
  const down = new Set();
  let wanted = [];
  let click = '';

  function labelOf(code) {
    if (code === 'AltRight' && iso) return 'Alt Gr';
    return NAMES[code] ?? labels[code] ?? US[code] ?? code.replace(/^(Key|Digit)/, '');
  }

  function key(code, width) {
    const b = node('button', 'key', labelOf(code));
    b.type = 'button';
    b.tabIndex = -1;
    b.dataset.c = code;
    if (width) b.style.setProperty('--w', width);
    return b;
  }

  rowsOf(iso).forEach((row, i) => {
    const line = node('div', i === 0 ? 'krow low' : 'krow');
    let x = 0;
    for (const [code, width] of row) {
      if (code) {
        where[code] = (x + width / 2) / ROW_KEYS;
        const k = key(code, width);
        if (iso && code === 'Enter') {
          k.classList.add('tall');
          k.replaceChildren(enterShape(), node('span', null, labelOf(code)));
        }
        line.append(k);
      } else {
        const gap = node('span');
        gap.style.setProperty('--w', width);
        line.append(gap);
      }
      x += width;
    }
    board.append(line);
  });

  const mouse = shape('svg', { class: 'mouse', viewBox: '0 0 108 178' });
  mouse.append(
    shape('rect', { class: 'body', x: 1, y: 1, width: 106, height: 176, rx: 53 }),
    shape('path', { class: 'bt', 'data-m': 'left', d: 'M50 2C22 4 2 27 2 54v18h48z' }),
    shape('path', { class: 'bt', 'data-m': 'right', d: 'M58 2c28 2 48 25 48 52v18H58z' }),
    shape('path', { class: 'seam', d: 'M54 2v70M2 74h104' }),
    shape('rect', { class: 'wheel', x: 48, y: 26, width: 12, height: 26, rx: 6 }),
  );
  el.append(board, few, mouse);

  const every = (code) => el.querySelectorAll(`.key[data-c="${CSS.escape(code)}"]`);

  // The key that types the letter or has the name; its place on an American keyboard when no key shows the letter.
  function codeOf(k) {
    if (FIRST[k]) return FIRST[k];
    if (k.length > 1) return k;
    const upper = k.toUpperCase();
    const own = Object.keys(labels).find((c) => labels[c] === upper);
    if (own) return own;
    if (/^[A-Z]$/.test(upper)) return `Key${upper}`;
    if (/^\d$/.test(k)) return `Digit${k}`;
    return Object.keys(US).find((c) => US[c] === k) ?? k;
  }

  function show() {
    for (const k of el.querySelectorAll('.key')) k.classList.toggle('need', wanted.includes(k.dataset.c));
    for (const b of el.querySelectorAll('.bt')) b.classList.toggle('need', b.dataset.m === click);
  }

  function lift(code) {
    down.delete(code);
    for (const k of every(code)) k.classList.remove('down');
  }

  // The mouse button that is down; '' for none.
  function button(name) {
    for (const b of el.querySelectorAll('.bt')) b.classList.toggle('down', b.dataset.m === name);
  }

  return {
    el,
    codeOf,
    labelOf,
    iso,
    where: (code) => where[code] ?? 0.5,
    lift,
    // Whether the key was up before.
    press(code) {
      const fresh = !down.has(code);
      down.add(code);
      for (const k of every(code)) k.classList.add('down');
      return fresh;
    },
    button,
    liftAll() {
      for (const c of [...down]) lift(c);
      button('');
    },
    // The keys to press next, and the mouse button to press while they are held.
    need(keys, withButton = '') {
      wanted = keys;
      click = withButton;
      show();
    },
    // The keys of the step, and the mouse when it is part of it, for a window that has no room for the whole keyboard.
    only(codes, withMouse) {
      few.replaceChildren(...codes.map((c) => key(c, 0)));
      el.classList.toggle('mousy', withMouse);
      for (const c of down) for (const k of every(c)) k.classList.add('down');
      show();
    },
  };
}
