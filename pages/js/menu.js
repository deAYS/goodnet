// The menus of goodnet's own pages: the keys of a small menu that stands beside the button that opened it, and the menu of
// a row, where the pointer is.
import { moveFocus, node } from './controls.js';

// The arrow keys go through the items of a menu and round, Home and End to the ends, Escape and Tab close it and go back
// to what opened it. close() takes the menu away.
export function menuKeys(menu, opener, close) {
  menu.addEventListener('keydown', (e) => {
    const items = [...menu.querySelectorAll('button:not(:disabled)')];
    if (e.key === 'Escape' || e.key === 'Tab') {
      e.preventDefault();
      e.stopPropagation();
      // The button first: a row shows it only while the menu or the focus is there.
      opener().focus();
      close();
    } else if (e.key === 'Home' || e.key === 'End') {
      e.preventDefault();
      items.at(e.key === 'Home' ? 0 : -1)?.focus();
    } else {
      moveFocus(e, items);
      e.stopPropagation();
    }
  });
}

// Kept between the menu and the edge of the window.
const EDGE = 6;
let point = null;

// Whether the menu of a row is there.
export function menuOpen() {
  return point !== null;
}

export function closePoint() {
  if (!point) return;
  point.owner.classList.remove('open');
  point.menu.remove();
  point = null;
}

// Opens the menu of owner for a contextmenu event, or for the click of a button: groups of { label, hint, act, run }, where
// the pointer is, or on owner itself for a key. A second click on the button closes it. The engine's own menu does not show.
export function pointMenu(e, owner, groups) {
  e.preventDefault();
  e.stopPropagation();
  closePoint();
  const parts = groups.filter((g) => g.length > 0);
  if (parts.length === 0) return;
  const menu = node('div', 'mpop point');
  menu.setAttribute('role', 'menu');
  parts.forEach((group, i) => {
    if (i > 0) menu.append(node('div', 'msep'));
    for (const { label, hint, act, run } of group) {
      const b = node('button');
      b.type = 'button';
      b.dataset.act = act;
      b.setAttribute('role', 'menuitem');
      b.append(node('span', null, label));
      if (hint) b.append(node('span', 'mhint', hint));
      b.addEventListener('click', () => {
        // What the menu was for has the focus again before the action, which may take it away.
        owner.focus({ preventScroll: true });
        closePoint();
        run();
      });
      menu.append(b);
    }
  });
  menuKeys(menu, () => owner, closePoint);
  menu.addEventListener('contextmenu', (x) => x.preventDefault());
  document.body.append(menu);
  const box = owner.getBoundingClientRect();
  const x = e.button === 2 ? e.clientX : box.left + Math.min(24, box.width / 2);
  const y = e.button === 2 ? e.clientY : Math.min(box.bottom, box.top + 40);
  const { offsetWidth: w, offsetHeight: h } = menu;
  const above = y + h + EDGE > innerHeight;
  menu.style.left = `${Math.max(EDGE, Math.min(x, innerWidth - w - EDGE))}px`;
  menu.style.top = `${Math.max(EDGE, above ? Math.min(y - h, innerHeight - h - EDGE) : y)}px`;
  owner.classList.add('open');
  point = { owner, menu };
  menu.querySelector('button').focus({ preventScroll: true });
}

// A press beside the menu closes it and does nothing else: its click is not one on what lies there, nor on the button
// that opened the menu. A click by script or key has no detail, and is not of that press.
let eat = null;
document.addEventListener('pointerdown', (e) => {
  if (eat) document.removeEventListener('click', eat, true);
  eat = null;
  if (!point || point.menu.contains(e.target)) return;
  if (e.button === 0) {
    eat = (x) => {
      if (x.detail === 0) return;
      x.preventDefault();
      x.stopImmediatePropagation();
    };
    document.addEventListener('click', eat, { capture: true, once: true });
  }
  closePoint();
}, true);
document.addEventListener('scroll', closePoint, true);
window.addEventListener('resize', closePoint);
window.addEventListener('blur', closePoint);
