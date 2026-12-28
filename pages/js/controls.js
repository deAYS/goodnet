// The controls of goodnet's pages, as the engine's stock ones look like another program's.
// Labels are set with textContent only.

export function node(tag, cls, text) {
  const n = document.createElement(tag);
  if (cls) n.className = cls;
  if (text !== undefined) n.textContent = text;
  return n;
}

export function button(label, cls, onClick) {
  const b = node('button', cls ? `btn ${cls}` : 'btn', label);
  b.type = 'button';
  if (onClick) b.addEventListener('click', onClick);
  return b;
}

// Read from the page, as goodnet's scripts hold no web address (tests/content/page_lint_test).
const SVG = document.querySelector('svg').namespaceURI;

// A line drawing in a square of side units, in the text's colour.
export function glyph(path, side, size) {
  const svg = document.createElementNS(SVG, 'svg');
  svg.setAttribute('viewBox', `0 0 ${side} ${side}`);
  svg.setAttribute('width', size);
  svg.setAttribute('height', size);
  svg.setAttribute('aria-hidden', 'true');
  const p = document.createElementNS(SVG, 'path');
  p.setAttribute('d', path);
  svg.append(p);
  return svg;
}

export const TICK = 'M1.8 5.3 4 7.5 8.2 2.8';
const CHEVRON = 'm3 4.6 3 3 3-3';

// At most so many options, and letters in all, are drawn side by side.
const SEGMENTS_MAX = 4;
const LETTERS_MAX = 36;

// Arrow keys move the focus round a row of buttons; Enter and Space choose.
export function moveFocus(e, buttons) {
  const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
  const open = buttons.filter((b) => !b.disabled);
  const at = open.indexOf(document.activeElement);
  if (!step || at < 0) return;
  e.preventDefault();
  open[(at + step + open.length) % open.length].focus();
}

// One of options ([{ value, label, off }]). onPick gets the pressed value, but the control shows it only after show().
export function choice(name, options, onPick) {
  const letters = options.reduce((n, o) => n + o.label.length, 0);
  return options.length <= SEGMENTS_MAX && letters <= LETTERS_MAX ? segments(name, options, onPick) : picker(name, options, onPick);
}

function segments(name, options, onPick) {
  const el = node('div', 'choice seg');
  el.setAttribute('role', 'radiogroup');
  el.setAttribute('aria-label', name);
  const buttons = options.map((o) => {
    const b = node('button', null, o.label);
    b.type = 'button';
    b.dataset.value = o.value;
    b.setAttribute('role', 'radio');
    b.addEventListener('click', () => {
      if (el.dataset.value !== o.value) onPick(o.value);
    });
    el.append(b);
    return b;
  });
  el.addEventListener('keydown', (e) => moveFocus(e, buttons));
  return {
    el,
    show(value) {
      el.dataset.value = value;
      buttons.forEach((b) => {
        const on = b.dataset.value === value;
        b.setAttribute('aria-checked', on ? 'true' : 'false');
        b.tabIndex = on ? 0 : -1;
      });
    },
    disable(off) {
      el.classList.toggle('off', off);
      buttons.forEach((b, i) => { b.disabled = off || options[i].off === true; });
    },
  };
}

// The list's distance to the button and the window's edges, and its greatest height.
const GAP = 4;
const EDGE = 8;
const TALLEST = 340;

// left: the list's left edge on the button's, for a button with room to its right.
export function picker(name, options, onPick, left = false) {
  const el = node('div', 'choice pick-one');
  const face = node('button', 'menu');
  face.type = 'button';
  face.setAttribute('aria-haspopup', 'listbox');
  face.setAttribute('aria-expanded', 'false');
  const text = node('span', 'menu-text');
  face.append(text, glyph(CHEVRON, 12, 12));
  const list = node('div', 'pop');
  list.setAttribute('role', 'listbox');
  list.setAttribute('aria-label', name);
  list.popover = 'auto';
  el.append(face, list);

  let rows = [];
  let typed = '';
  let typedAt = 0;

  function draw() {
    rows = options.map((o) => {
      const b = node('button', 'opt');
      b.type = 'button';
      b.tabIndex = -1;
      b.dataset.value = o.value;
      b.disabled = o.off === true;
      b.setAttribute('role', 'option');
      b.setAttribute('aria-selected', o.value === el.dataset.value ? 'true' : 'false');
      b.append(node('span', null, o.label), glyph(TICK, 10, 11));
      b.addEventListener('click', () => {
        list.hidePopover();
        face.focus();
        if (el.dataset.value !== o.value) onPick(o.value);
      });
      return b;
    });
    list.replaceChildren(...rows);
  }

  // Under the button, or over it when there is more room there.
  function place() {
    const at = face.getBoundingClientRect();
    const under = innerHeight - at.bottom - GAP - EDGE;
    const over = at.top - GAP - EDGE;
    list.style.minWidth = `${at.width}px`;
    list.style.maxHeight = `${Math.min(TALLEST, Math.max(under, over))}px`;
    const box = list.getBoundingClientRect();
    const up = box.height > under && over > under;
    list.style.top = `${up ? at.top - GAP - box.height : at.bottom + GAP}px`;
    const x = left ? Math.min(at.left, innerWidth - EDGE - box.width) : at.right - box.width;
    list.style.left = `${Math.max(EDGE, x)}px`;
  }

  face.addEventListener('click', () => list.togglePopover());
  face.addEventListener('keydown', (e) => {
    if (e.key !== 'ArrowDown' && e.key !== 'ArrowUp') return;
    e.preventDefault();
    list.showPopover();
  });
  list.addEventListener('beforetoggle', (e) => {
    if (e.newState === 'open') draw();
  });
  list.addEventListener('toggle', (e) => {
    const open = e.newState === 'open';
    face.setAttribute('aria-expanded', open ? 'true' : 'false');
    if (!open) return;
    place();
    const on = rows.find((b) => b.dataset.value === el.dataset.value) ?? rows[0];
    on.scrollIntoView({ block: 'nearest' });
    on.focus({ preventScroll: true });
  });
  list.addEventListener('keydown', (e) => {
    const open = rows.filter((b) => !b.disabled);
    if (e.key === 'Home' || e.key === 'End') {
      e.preventDefault();
      open.at(e.key === 'Home' ? 0 : -1).focus();
    } else if (e.key === 'Tab') {
      list.hidePopover();
    } else if (e.key.length === 1 && e.key !== ' ' && !e.ctrlKey && !e.altKey) {
      // Letters go to the next option that starts with them.
      typed = e.timeStamp - typedAt > 700 ? e.key.toLowerCase() : typed + e.key.toLowerCase();
      typedAt = e.timeStamp;
      open.find((b) => b.textContent.trimStart().toLowerCase().startsWith(typed))?.focus();
    } else {
      moveFocus(e, open);
    }
  });
  // The list does not move with the page, so it closes on a scroll or a resize.
  addEventListener('resize', () => list.matches(':popover-open') && list.hidePopover());
  document.addEventListener('scroll', (e) => {
    if (e.target !== list && list.matches(':popover-open')) list.hidePopover();
  }, { capture: true, passive: true });

  return {
    el,
    show(value) {
      el.dataset.value = value;
      const label = (options.find((o) => o.value === value)?.label ?? value).trimStart();
      text.textContent = label;
      face.setAttribute('aria-label', `${name}: ${label}`);
    },
    disable(off) {
      face.disabled = off;
    },
  };
}

// A tick: a button that is pressed while its thing is in.
export function tick(content, on, onChange) {
  const b = node('button', 'pick');
  b.type = 'button';
  b.setAttribute('aria-pressed', on ? 'true' : 'false');
  const box = node('span', 'tick');
  box.append(glyph(TICK, 10, 10));
  const label = node('span');
  label.append(...content);
  b.append(box, label);
  b.addEventListener('click', () => onChange(b.getAttribute('aria-pressed') !== 'true'));
  return b;
}

// A switch, off until its aria-checked says true.
export function toggle(name, onChange) {
  const b = node('button', 'switch');
  b.type = 'button';
  b.setAttribute('role', 'switch');
  b.setAttribute('aria-label', name);
  b.setAttribute('aria-checked', 'false');
  b.addEventListener('click', () => onChange(b.getAttribute('aria-checked') !== 'true'));
  return b;
}
