// The sizes of the practice page. Everything on it is measured in units (--e) that grow with the interface text size, and
// a little more in a large window, so the page keeps its proportions. In a smaller window the parts shrink by what they
// are: words never, the small browser a little, and the keyboard until only the keys of the step are left.
const WIDE = 1000;
const TWO_COLUMNS = 740;
const FULL_W = 1280;
const FULL_H = 714;
const LARGEST = 1.4;
// The small browser and the keyboard at their own size, the room over and under them, and between them.
const BROWSER_W = 772;
const BROWSER_H = 344;
const BROWSER_LEAST = 292;
const BOARD_H = 231;
const BENCH_GAP = 22;
const TOP = 32;
const FOOT = 72;
const FEW_H = 46;
// Under these shares of its size the browser's text, and the letters on the keys, are too small to read.
const BROWSER_SMALLEST = 0.86;
const BOARD_SMALLEST = 0.72;
// What the words under a picture of the eight more need, and the globe beside them at most.
const TELL_H = 168;
const TELL_GAP = 32;
const GLOBE_MOST = 184;
// The globe over the words of a lesson, at most and at least, and the room under it.
const HEAD_MOST = 196;
const HEAD_LEAST = 44;
const HEAD_GAP = 28;
// A line of the list of eight.
const LINE_MOST = 42;
const LINE_LEAST = 32;
// Under this width, in its own units, the small browser leaves out what has no room.
const NARROW = 620;

const clamp = (v, a, b) => Math.max(a, Math.min(b, v));

// Sets --k on the page and tells the size: wide, mid or small, and the window in units.
export function pageSize() {
  const root = document.documentElement;
  const one = (parseFloat(getComputedStyle(root).getPropertyValue('--ui-size')) || 15) / 15;
  const w = innerWidth / one;
  const h = innerHeight / one;
  const k = w >= FULL_W && h >= FULL_H ? Math.min(LARGEST, w / FULL_W, h / FULL_H) : 1;
  root.style.setProperty('--k', k);
  const size = w / k >= WIDE ? 'wide' : w / k >= TWO_COLUMNS ? 'mid' : 'small';
  return { size, unit: one * k, w: w / k, h: h / k };
}

// The globe over the words of a lesson takes the room the words leave.
export function fitWords(at, words) {
  const spot = words.querySelector('.spot');
  if (at.size === 'small') {
    spot.style.width = spot.style.height = '';
    return;
  }
  let rest = HEAD_GAP * at.unit + parseFloat(getComputedStyle(words).paddingTop);
  for (const el of words.children) {
    if (el === spot) continue;
    const css = getComputedStyle(el);
    rest += el.offsetHeight + (el.classList.contains('acts') ? 0 : parseFloat(css.marginTop) + parseFloat(css.marginBottom));
  }
  spot.style.width = spot.style.height = `${clamp(at.h - TOP - FOOT - rest / at.unit, HEAD_LEAST, HEAD_MOST) * at.unit}px`;
}

// The list of eight and the globe beside its words stay over the foot of the page.
export function fitList(at, list, show, spot) {
  const lines = list.querySelectorAll('.mi').length;
  const heads = [...list.children].filter((e) => !e.matches('.mi, .detail')).reduce((n, e) => n + e.offsetHeight + parseFloat(getComputedStyle(e).marginTop) + parseFloat(getComputedStyle(e).marginBottom), 0);
  const line = clamp((at.h - TOP - FOOT - heads / at.unit) / lines, LINE_LEAST, LINE_MOST);
  list.style.setProperty('--line', at.size === 'small' ? LINE_MOST : line);
  const side = clamp(at.h - TOP - FOOT - show.offsetHeight / at.unit - TELL_GAP, HEAD_LEAST, GLOBE_MOST);
  spot.style.setProperty('--side', at.size === 'wide' ? side : HEAD_LEAST);
}

// Fits the small browser el, and the keyboard hands when there is one, into the bench at the page size at.
export function fitBench(at, bench, el, hands) {
  const width = bench.clientWidth / at.unit;
  const room = at.h - TOP - FOOT;
  const share = hands ? BROWSER_LEAST + BENCH_GAP + BOARD_SMALLEST * BOARD_H : BROWSER_LEAST + TELL_H;
  const s = at.size === 'small' ? clamp(width / 560, 0.86, 1) : clamp(Math.min(width / BROWSER_W, room / share), BROWSER_SMALLEST, 1);
  const least = BROWSER_LEAST * s;
  const board = clamp((room - least - BENCH_GAP) / BOARD_H, 0, width / BROWSER_W);
  const few = !!hands && (at.size !== 'wide' || board < BOARD_SMALLEST);
  const under = hands ? BENCH_GAP + (few ? FEW_H : board * BOARD_H) : TELL_H;
  const tallest = BROWSER_H * Math.max(s, Math.min(1.06, width / BROWSER_W));
  el.style.setProperty('--s', s);
  el.style.height = `${(at.size === 'small' ? least : clamp(room - under, least, tallest)) * at.unit}px`;
  el.classList.toggle('narrow', width / s < NARROW);
  if (!hands) return few;
  hands.classList.toggle('strip', few);
  hands.style.setProperty('--kw', width / BROWSER_W);
  hands.style.setProperty('--kh', board);
  return few;
}
