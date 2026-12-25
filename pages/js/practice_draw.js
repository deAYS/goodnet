// What the parts of the practice page share: line icons, keys as caps, and a text made of plain words, bold words and
// caps. Sizes are in the page's own units (--e, and --q in the small browser), so all of it grows with the text size.
import { node, glyph } from './controls.js';

const circle = (x, y, r) => `M${x + r} ${y}a${r} ${r} 0 1 1-${2 * r} 0 ${r} ${r} 0 0 1 ${2 * r} 0`;

const ICONS = {
  back: 'M13 8H3M7 4 3 8l4 4',
  fwd: 'M3 8h10M9 4l4 4-4 4',
  reload: 'M13 8a5 5 0 1 1-1.5-3.6M13 2.4v2.8h-2.8',
  star: 'm8 2.4 1.7 3.6 3.9.5-2.9 2.7.8 3.9L8 11.2l-3.5 1.9.8-3.9L2.4 6.5l3.9-.5z',
  puzzle: 'M3 5.6h2.8a1.6 1.6 0 1 1 3.2 0h2.4v2.6a1.6 1.6 0 1 1 0 3.2v2H3z',
  dots: 'M3.2 8h.01M8 8h.01M12.8 8h.01',
  find: `${circle(7, 7, 4.3)}M10.4 10.4l3.2 3.2`,
  plus: 'M8 3v10M3 8h10',
  x: 'm4 4 8 8M12 4l-8 8',
  tick: 'M3.4 8.4 6.6 11.6 12.8 4.8',
  pin: 'M5.5 2.5h5M6.3 2.5v4L4.5 9h7L9.7 6.5v-4M8 9v4.5',
  mute: 'M2.5 6.2h2.2L8 3.4v9.2L4.7 9.8H2.5zM10.8 6.4l3 3.2M13.8 6.4l-3 3.2',
  out: 'M9.5 2.5h4v4M13.5 2.5l-5 5M11.5 9v4.5h-9v-9H7',
  link: 'M6.6 9.4l2.8-2.8M7.2 4.6l1.5-1.5a2.9 2.9 0 0 1 4.2 4.2l-1.5 1.5M8.8 11.4l-1.5 1.5a2.9 2.9 0 0 1-4.2-4.2l1.5-1.5',
  mask: 'M2 5.5c2-.8 4-.6 6 .6 2-1.2 4-1.4 6-.6 0 3-1 5-3 5-1.4 0-2-1.2-3-1.2s-1.6 1.2-3 1.2c-2 0-3-2-3-5z',
  clock: `${circle(8, 8, 5.3)}M8 5v3.2l2 1.2`,
  book: 'M4.5 2.8h7v10.4L8 10.6l-3.5 2.6z',
  sum: 'M3.5 6h9M3.5 10h9',
  globe: `${circle(8, 8, 5.5)}M2.5 8h11M8 2.5c3 3.2 3 7.8 0 11-3-3.2-3-7.8 0-11z`,
  side: 'M2.5 3.5h11v9h-11zM6.5 3.5v9',
  lock: 'M4 7.4h8v6H4zM5.6 7.4V5.2a2.4 2.4 0 0 1 4.8 0v2.2',
  keep: 'M12 4l-7.4 7.4M6 4h6v6',
  guests: `M1.5 8C3.6 2.9 12.4 2.9 14.5 8 12.4 13.1 3.6 13.1 1.5 8z${circle(8, 8, 1.9)}M2.8 2.8l10.4 10.4`,
};

export function icon(name, size = 16) {
  const svg = glyph(ICONS[name], 16, size);
  svg.classList.add('ic', `ic-${name}`);
  svg.style.setProperty('--n', size);
  return svg;
}

// Keys side by side as they are printed on the keyboard.
export function caps(names) {
  const box = node('span', 'keys');
  for (const k of names) box.append(node('kbd', null, k));
  return box;
}

// parts: a string is plain text, { b } bold, { k } keys. Fills el and returns it.
export function rich(el, parts) {
  for (const p of parts) {
    if (typeof p === 'string') el.append(p);
    else if (p.b) el.append(node('b', null, p.b));
    else el.append(caps(p.k));
  }
  return el;
}

// The same parts as they are read out.
export const spoken = (parts) => parts.map((p) => (typeof p === 'string' ? p : p.b ?? p.k.join(' '))).join('').replace(/\s+/g, ' ').trim();

// The motion level goodnet gave the page (page_motion_script); before that, what Windows asks for.
export function motion() {
  return document.documentElement.dataset.motion ?? (matchMedia('(prefers-reduced-motion: reduce)').matches ? 'reduced' : 'full');
}
