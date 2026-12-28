// The custom accent's picker: a saturation and brightness square, a hue slider and a hex field.
// A drag only previews; the colour is saved on release, after an arrow key, and on Enter or blur in the field.

const HEX = /^#?([0-9a-f]{6}|[0-9a-f]{3})$/i;
const STEP = 1;
const BIG_STEP = 10;
const COALESCE_MS = 150;
// Just short of 360, which would be 0 and put the knob at the left end.
const HUE_END = 359.9;
const BAD = 'Enter a colour such as #5b8def.';
const FAILED = 'That colour was not saved.';
const ADJUSTED = 'Adjusted a little so it stays readable.';
const SQUARE_LABEL = 'Saturation and brightness';
const HUE_LABEL = 'Hue';
const FIELD_LABEL = 'Hex colour';
const SQUARE_KEYS = { ArrowLeft: ['s', -1], ArrowRight: ['s', 1], ArrowUp: ['v', 1], ArrowDown: ['v', -1] };
const HUE_KEYS = { ArrowLeft: -1, ArrowDown: -1, ArrowRight: 1, ArrowUp: 1 };

function node(tag, cls, text) {
  const n = document.createElement(tag);
  if (cls) n.className = cls;
  if (text !== undefined) n.textContent = text;
  return n;
}

function clamp01(v) {
  return Math.min(1, Math.max(0, v));
}

// A field's text as #rrggbb, with or without #, three digits or six; else null.
function parseHex(text) {
  const m = HEX.exec(text.trim());
  if (!m) return null;
  let digits = m[1].toLowerCase();
  if (digits.length === 3) digits = digits.split('').map((c) => c + c).join('');
  return `#${digits}`;
}

// A #rrggbb colour as hue in degrees, saturation and brightness (0 to 1).
function hexToHsv(hex) {
  const n = parseInt(hex.slice(1), 16);
  const r = ((n >> 16) & 255) / 255;
  const g = ((n >> 8) & 255) / 255;
  const b = (n & 255) / 255;
  const max = Math.max(r, g, b);
  const d = max - Math.min(r, g, b);
  let h = 0;
  if (d) {
    if (max === r) h = ((g - b) / d) % 6;
    else if (max === g) h = (b - r) / d + 2;
    else h = (r - g) / d + 4;
    h = (h * 60 + 360) % 360;
  }
  return { h, s: max ? d / max : 0, v: max };
}

function hsvToHex({ h, s, v }) {
  const c = v * s;
  const x = c * (1 - Math.abs(((h / 60) % 2) - 1));
  const m = v - c;
  const sector = Math.floor((h % 360) / 60);
  const [r, g, b] = [[c, x, 0], [x, c, 0], [0, c, x], [0, x, c], [x, 0, c], [c, 0, x]][sector];
  const part = (k) => Math.round((k + m) * 255).toString(16).padStart(2, '0');
  return `#${part(r)}${part(g)}${part(b)}`;
}

// save(hex) resolves to whether it was saved, preview(hex) gets each move, motion() is the fade in ms (0: none).
// Returns setOpen(on) and update({ colour, adjusted }).
export function mountCustomColour(parent, { save, preview, motion }) {
  const panel = node('div', 'cpick');
  panel.hidden = true;
  const square = node('div', 'csq');
  square.setAttribute('role', 'slider');
  square.tabIndex = 0;
  square.setAttribute('aria-label', SQUARE_LABEL);
  const squareKnob = node('span', 'cknob');
  square.append(squareKnob);
  const hue = node('div', 'chue');
  hue.setAttribute('role', 'slider');
  hue.tabIndex = 0;
  hue.setAttribute('aria-label', HUE_LABEL);
  hue.setAttribute('aria-valuemin', '0');
  hue.setAttribute('aria-valuemax', '360');
  const hueKnob = node('span', 'cknob');
  hue.append(hueKnob);
  const row = node('div', 'cfield');
  const swatch = node('span', 'cprev');
  swatch.setAttribute('aria-hidden', 'true');
  const label = node('label', 'clabel', FIELD_LABEL);
  const field = node('input', 'text chex');
  field.type = 'text';
  field.maxLength = 7;
  field.spellcheck = false;
  field.autocomplete = 'off';
  label.append(field);
  row.append(swatch, label);
  const error = node('p', 'cerr');
  error.setAttribute('aria-live', 'polite');
  const note = node('p', 'cnote', ADJUSTED);
  note.hidden = true;
  panel.append(square, hue, row, error, note);
  parent.append(panel);

  let st = hexToHsv('#5b8def');
  let saved = null;
  let dragging = false;
  let timer = 0;
  let saving = 0;

  function colour() {
    return hsvToHex(st);
  }

  function draw() {
    const pure = hsvToHex({ h: st.h, s: 1, v: 1 });
    square.style.background = `linear-gradient(to top, #000, transparent), linear-gradient(to right, #fff, ${pure})`;
    squareKnob.style.left = `${st.s * 100}%`;
    squareKnob.style.top = `${(1 - st.v) * 100}%`;
    hueKnob.style.left = `${(st.h / 360) * 100}%`;
    const hex = colour();
    swatch.style.background = hex;
    if (document.activeElement !== field) field.value = hex;
    square.setAttribute('aria-valuetext', `Saturation ${Math.round(st.s * 100)}%, brightness ${Math.round(st.v * 100)}%`);
    hue.setAttribute('aria-valuenow', String(Math.round(st.h)));
    hue.setAttribute('aria-valuetext', `${Math.round(st.h)} degrees`);
  }

  // A grey has no hue and black no saturation, so a colour equal to the shown one leaves the sliders alone.
  function take(hex) {
    if (hex !== colour()) st = hexToHsv(hex);
    draw();
  }

  function clearError() {
    error.textContent = '';
    field.removeAttribute('aria-invalid');
  }

  function changed() {
    clearError();
    draw();
    preview(colour());
  }

  // Saves the colour now unless it is saved already. A failed save puts the last one back.
  async function commitNow() {
    clearTimeout(timer);
    timer = 0;
    const hex = colour();
    if (hex === saved) return;
    const before = saved;
    saved = hex;
    saving += 1;
    const ok = await save(hex);
    saving -= 1;
    if (!ok) {
      saved = before;
      error.textContent = FAILED;
    }
  }

  function commitSoon() {
    clearTimeout(timer);
    timer = setTimeout(commitNow, COALESCE_MS);
  }

  function pickSquare(e) {
    const r = square.getBoundingClientRect();
    st.s = clamp01((e.clientX - r.left) / r.width);
    st.v = clamp01(1 - (e.clientY - r.top) / r.height);
    changed();
  }

  function pickHue(e) {
    const r = hue.getBoundingClientRect();
    st.h = Math.min(HUE_END, clamp01((e.clientX - r.left) / r.width) * 360);
    changed();
  }

  // Moves only preview; the release saves.
  function drag(el, pick) {
    el.addEventListener('pointerdown', (e) => {
      if (e.button !== 0) return;
      e.preventDefault();
      el.setPointerCapture(e.pointerId);
      el.focus();
      dragging = true;
      pick(e);
    });
    el.addEventListener('pointermove', (e) => {
      if (dragging) pick(e);
    });
    const end = (e) => {
      if (!dragging) return;
      dragging = false;
      if (e.type === 'pointerup') pick(e);
      commitNow();
    };
    el.addEventListener('pointerup', end);
    el.addEventListener('pointercancel', end);
  }
  drag(square, pickSquare);
  drag(hue, pickHue);

  square.addEventListener('keydown', (e) => {
    const step = SQUARE_KEYS[e.key];
    if (!step) return;
    e.preventDefault();
    const [axis, dir] = step;
    st[axis] = clamp01(st[axis] + dir * (e.shiftKey ? BIG_STEP : STEP) / 100);
    changed();
    commitSoon();
  });
  hue.addEventListener('keydown', (e) => {
    const dir = HUE_KEYS[e.key];
    if (!dir) return;
    e.preventDefault();
    st.h = (st.h + dir * (e.shiftKey ? BIG_STEP : STEP) + 360) % 360;
    changed();
    commitSoon();
  });

  // Takes the field on Enter or blur. What is no colour is kept, with a line that says so.
  function applyField() {
    const hex = parseHex(field.value);
    if (!hex) {
      field.setAttribute('aria-invalid', 'true');
      error.textContent = BAD;
      return;
    }
    clearError();
    take(hex);
    preview(hex);
    commitNow();
  }
  field.addEventListener('keydown', (e) => {
    if (e.key !== 'Enter') return;
    e.preventDefault();
    applyField();
  });
  field.addEventListener('input', clearError);
  field.addEventListener('blur', applyField);

  let open = false;
  function setOpen(on) {
    if (on === open) return;
    open = on;
    for (const a of panel.getAnimations()) a.cancel();
    const ms = motion();
    if (on) {
      panel.hidden = false;
      if (ms > 0) panel.animate([{ opacity: 0, transform: 'translateY(-4px)' }, { opacity: 1, transform: 'none' }], { duration: ms, easing: 'ease-out' });
    } else if (ms > 0 && !panel.hidden) {
      const out = panel.animate([{ opacity: 1, transform: 'none' }, { opacity: 0, transform: 'translateY(-4px)' }], { duration: ms, easing: 'ease-out' });
      out.onfinish = () => {
        if (!open) panel.hidden = true;
      };
    } else {
      panel.hidden = true;
    }
  }

  // Takes the app's colour, but not during a drag, a pending key step or an own save: a late answer would undo it.
  function update({ colour: hex, adjusted }) {
    if (saving && hex !== saved) return;
    note.hidden = !adjusted;
    if (dragging || timer || document.activeElement === field) return;
    saved = hex;
    take(hex);
  }

  draw();
  return { setOpen, update };
}
