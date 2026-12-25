// Eight more things, to look at in any order and with nothing to finish: their words, and a picture for each that is
// drawn with the small browser of the lessons. play says whether the picture shows what happens (its key was pressed).
import { node } from './controls.js';
import { icon } from './practice_draw.js';
import { makeBrowser, fav, PAGES } from './practice_browser.js';

const SVG = document.querySelector('svg').namespaceURI;
// The code of the address in the picture, as goodnet draws it (src/nav/qr_code.iyi); its side is 25 squares.
const CODE = 'M0 0h7v1h-7zM8 0h1v1h-1zM10 0h1v1h-1zM13 0h4v1h-4zM18 0h7v1h-7zM0 1h1v1h-1zM6 1h1v1h-1zM9 1h1v1h-1zM11 1h3v1h-3zM18 1h1v1h-1zM24 1h1v1h-1zM0 2h1v1h-1zM2 2h3v1h-3zM6 2h1v1h-1zM9 2h1v1h-1zM12 2h1v1h-1zM14 2h2v1h-2zM18 2h1v1h-1zM20 2h3v1h-3zM24 2h1v1h-1zM0 3h1v1h-1zM2 3h3v1h-3zM6 3h1v1h-1zM8 3h1v1h-1zM10 3h6v1h-6zM18 3h1v1h-1zM20 3h3v1h-3zM24 3h1v1h-1zM0 4h1v1h-1zM2 4h3v1h-3zM6 4h1v1h-1zM8 4h1v1h-1zM10 4h1v1h-1zM13 4h1v1h-1zM15 4h2v1h-2zM18 4h1v1h-1zM20 4h3v1h-3zM24 4h1v1h-1zM0 5h1v1h-1zM6 5h1v1h-1zM8 5h1v1h-1zM14 5h1v1h-1zM18 5h1v1h-1zM24 5h1v1h-1zM0 6h7v1h-7zM8 6h1v1h-1zM10 6h1v1h-1zM12 6h1v1h-1zM14 6h1v1h-1zM16 6h1v1h-1zM18 6h7v1h-7zM8 7h1v1h-1zM10 7h1v1h-1zM12 7h1v1h-1zM14 7h1v1h-1zM0 8h1v1h-1zM4 8h1v1h-1zM6 8h3v1h-3zM10 8h3v1h-3zM15 8h1v1h-1zM17 8h5v1h-5zM24 8h1v1h-1zM1 9h4v1h-4zM7 9h1v1h-1zM10 9h4v1h-4zM15 9h1v1h-1zM20 9h2v1h-2zM23 9h1v1h-1zM1 10h2v1h-2zM4 10h7v1h-7zM14 10h9v1h-9zM0 11h2v1h-2zM4 11h1v1h-1zM7 11h1v1h-1zM11 11h1v1h-1zM20 11h1v1h-1zM22 11h2v1h-2zM0 12h3v1h-3zM5 12h2v1h-2zM8 12h5v1h-5zM14 12h2v1h-2zM17 12h3v1h-3zM21 12h4v1h-4zM0 13h1v1h-1zM3 13h1v1h-1zM5 13h1v1h-1zM8 13h2v1h-2zM12 13h1v1h-1zM14 13h4v1h-4zM20 13h1v1h-1zM23 13h1v1h-1zM2 14h3v1h-3zM6 14h1v1h-1zM8 14h1v1h-1zM10 14h2v1h-2zM13 14h3v1h-3zM19 14h4v1h-4zM2 15h4v1h-4zM8 15h1v1h-1zM10 15h3v1h-3zM14 15h2v1h-2zM17 15h1v1h-1zM19 15h2v1h-2zM22 15h2v1h-2zM0 16h2v1h-2zM5 16h5v1h-5zM12 16h1v1h-1zM16 16h7v1h-7zM8 17h4v1h-4zM13 17h2v1h-2zM16 17h1v1h-1zM20 17h1v1h-1zM0 18h7v1h-7zM8 18h2v1h-2zM11 18h3v1h-3zM16 18h1v1h-1zM18 18h1v1h-1zM20 18h1v1h-1zM0 19h1v1h-1zM6 19h1v1h-1zM9 19h3v1h-3zM16 19h1v1h-1zM20 19h5v1h-5zM0 20h1v1h-1zM2 20h3v1h-3zM6 20h1v1h-1zM8 20h1v1h-1zM12 20h1v1h-1zM16 20h7v1h-7zM0 21h1v1h-1zM2 21h3v1h-3zM6 21h1v1h-1zM9 21h1v1h-1zM11 21h1v1h-1zM13 21h1v1h-1zM17 21h3v1h-3zM22 21h3v1h-3zM0 22h1v1h-1zM2 22h3v1h-3zM6 22h1v1h-1zM10 22h4v1h-4zM15 22h1v1h-1zM17 22h2v1h-2zM21 22h1v1h-1zM23 22h1v1h-1zM0 23h1v1h-1zM6 23h1v1h-1zM10 23h3v1h-3zM15 23h1v1h-1zM17 23h1v1h-1zM19 23h5v1h-5zM0 24h7v1h-7zM8 24h1v1h-1zM12 24h1v1h-1zM15 24h1v1h-1zM17 24h1v1h-1zM22 24h3v1h-3z';
const TRACKED = '?utm_source=mail&fbclid=8f2k';
// Frame, surface and text of the colour themes, dark and light (src/frame/themes.iyi).
const LOOKS = {
  Graphite: [['#18181b', '#2a2a2f', '#ebe9e6'], ['#dcd8d1', '#eeebe6', '#2b2a28']],
  Midnight: [['#12141c', '#1f2330', '#e6e8ef'], ['#d5d9e2', '#e7eaf0', '#23262e']],
  Mocha: [['#1b1613', '#2c2420', '#ede4dc'], ['#ddd2c7', '#ece4db', '#2e2520']],
  Fern: [['#0d1f16', '#13291d', '#e6f2ea'], ['#d3e2d8', '#e4efe7', '#0d1f16']],
  Rosé: [['#1e1619', '#2e2226', '#f0e4e8'], ['#e3d4d8', '#efe5e8', '#2f2226']],
  Sand: [['#1c1a15', '#2d2a22', '#ece6d8'], ['#e0d8c6', '#ede7da', '#2d2a22']],
};
const LOOKS_SHOWN = 5;

function svg(box, d) {
  const el = document.createElementNS(SVG, 'svg');
  el.setAttribute('viewBox', box);
  const p = document.createElementNS(SVG, 'path');
  p.setAttribute('d', d);
  el.append(p);
  return el;
}

// A small browser with the state given; extra goes over it.
function small(layout, state, extra = []) {
  const b = makeBrowser(layout);
  Object.assign(b.m, { tabs: ['mail', 'bread', 'rome'], on: 'bread', pins: ['mail'] }, state);
  b.draw();
  b.el.append(...extra);
  return b;
}

function float(cls, ...children) {
  const el = node('div', `float ${cls}`);
  el.append(...children);
  return el;
}

function tornOff() {
  const near = small('standard', { tabs: ['mail', 'tea'], on: 'tea' });
  const own = small('standard', { tabs: ['rome'], on: 'rome', pins: [] });
  near.el.classList.add('w-near');
  own.el.classList.add('w-own');
  const way = svg('0 0 200 120', 'M4 22C70 10 130 40 150 92');
  way.classList.add('way');
  const desk = node('div', 'desk');
  desk.append(near.el, way, own.el);
  return { el: desk };
}

function secret() {
  const words = node('div', 'secret');
  words.append(icon('mask', 40), node('b', null, 'Private window'), 'What you do here is not kept.');
  const w = small('standard', { tabs: ['mail'], on: 'mail', pins: [], address: 'Search or enter address', alias: { title: 'Private', letter: '' }, content: [words] });
  w.tab('mail').querySelector('.fv').replaceWith(icon('mask', 15));
  w.el.classList.add('w-private', 'in');
  return w.el;
}

function settings(layout, head, content) {
  const box = node('div', 'sheet');
  box.append(node('h3', null, head), content);
  return small(layout, { tabs: ['mail'], on: 'mail', pins: [], address: 'goodnet://settings', alias: { title: 'Settings', letter: 'S' }, content: [box] });
}

function looks(layout) {
  const all = node('div');
  const row = node('div', 'looks');
  const mode = matchMedia('(prefers-color-scheme: dark)').matches ? 0 : 1;
  const now = getComputedStyle(document.documentElement).getPropertyValue('--surf').trim();
  const mine = Object.keys(LOOKS).find((name) => LOOKS[name][mode][1] === now);
  const names = Object.keys(LOOKS).filter((name) => name !== 'Rosé' || mine === name).slice(0, LOOKS_SHOWN);
  names.forEach((name) => {
    const [frame, surface, text] = LOOKS[name][mode];
    const look = node('div', name === mine ? 'look on' : 'look');
    const pane = node('div', 'pane');
    const leaf = node('div', 'leaf');
    pane.style.background = frame;
    leaf.style.background = surface;
    for (const part of ['long', 'short']) {
      const line = node('i', part);
      line.style.background = text;
      leaf.append(line);
    }
    pane.append(leaf);
    look.append(pane, node('span', null, name));
    row.append(look);
  });
  const line = node('div', 'pick');
  const seg = node('span', 'mseg');
  for (const [id, name] of [['standard', 'Standard'], ['compact', 'Compact'], ['vertical', 'Vertical']]) seg.append(node('span', id === layout ? 'on' : null, name));
  line.append('Layout', seg);
  all.append(row, line);
  return all;
}

function listed(rows) {
  const box = node('div', 'listed');
  for (const [letter, colour, name, about, action] of rows) {
    const r = node('div', 'lr');
    const mark = fav('', letter);
    mark.classList.add('big', `f-${colour}`);
    const words = node('span', 'lw', name);
    words.append(node('small', null, about));
    r.append(mark, words, node('span', 'lb', action));
    box.append(r);
  }
  return box;
}

export const GROUPS = [
  ['Tabs', [
    {
      id: 'pin', name: 'Pin a tab', plays: true,
      text: 'A pinned tab is small and stays first. It is there tomorrow too.', where: ['Right click on the tab, then ', { b: 'Pin tab' }, '.'],
      pic: (layout, play) => small(layout, play ? { tabs: ['mail', 'bread', 'rome', 'tea'] } : { tabs: ['bread', 'mail', 'rome', 'tea'], pins: [], aim: 'mail', over: 'menu' }),
    },
    { id: 'window', name: 'A tab in its own window', text: 'Drag a tab out of the window and let go. That is all.', where: ['Works with several screens too.'], pic: tornOff },
    {
      id: 'private', name: 'A private window', keys: ['Ctrl', 'Shift', 'N'], hold: 'private',
      text: 'It keeps no history, and forgets your sign-ins when you close it.', where: ['Sites can still see you.'],
      pic: (layout, play) => small(layout, {}, play ? [secret()] : []),
    },
  ]],
  ['Links and phone', [
    {
      id: 'link', name: 'Copy a clean link', keys: ['Ctrl', 'Shift', 'C'], hold: 'link',
      text: 'Copies the address without the parts that only follow people.', where: ['The page stays the same.'],
      pic(layout, play) {
        const note = float('tellit');
        if (play) note.append(node('b', null, 'Clean link copied'));
        else note.append('Everything after the ', node('b', null, '?'), ' only follows you');
        note.append(node('span', null, PAGES.bread.address));
        const b = small(layout, {}, [note]);
        if (!play) b.el.querySelector('.txt').append(node('span', 'tail', TRACKED));
        return b;
      },
    },
    {
      id: 'phone', name: 'Open a page on your phone', text: 'goodnet draws a code. Point the camera of your phone at it.',
      where: ['Press ', { k: ['Ctrl', 'K'] }, ' and type ', { b: 'QR' }, '.'],
      pic(layout) {
        const code = svg('-2 -2 29 29', CODE);
        code.classList.add('code');
        return small(layout, {}, [float('phone in', node('b', null, 'Open it on your phone'), node('span', null, 'Point its camera at the code.'), code, node('span', null, PAGES.bread.address))]);
      },
    },
  ]],
  ['Make it yours', [
    { id: 'colours', name: 'Colours, layout, wallpaper', text: 'Everything changes while you look, so you can just try.', place: ['colours', 'Open Appearance'], pic: (layout) => settings(layout, 'Appearance', looks(layout)) },
    {
      id: 'import', name: 'Bring your things over', text: 'Bookmarks and history come over. Passwords are never read.', place: ['import', 'Open Import'],
      pic: (layout) => settings(layout, 'Import', listed([['A', 'mail', 'Your old browser', '214 bookmarks and 9,310 visits', 'Import'], ['B', 'bread', 'Another browser', '12 bookmarks', 'Import']])),
    },
    {
      id: 'extensions', name: 'Add extensions', text: 'Open the Chrome Web Store and press Add. They work here.', where: ['The puzzle button shows them.'], place: ['extensions', 'Open Extensions'],
      pic: (layout) => settings(layout, 'Extensions', listed([['R', 'tea', 'Reader', 'Makes long pages calm', 'Add'], ['N', 'rome', 'Notes', 'Write next to a page', 'Add']])),
    },
  ]],
];
