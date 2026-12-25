// The globe of the practice page: the wire globe of the new tab (src/frame/globe.iyi has the same lines), with a place
// for each lesson and a smile that opens with every lesson done. It is drawn on one canvas under the whole page and
// glides from view to view: the page says where it stands (go), and every value follows on a spring. It moves only at
// the Full level, and rests when nothing has happened for a while.
import { motion } from './practice_draw.js';

const RAD = Math.PI / 180;
const TILT = 0.18;
const PARALLEL = 180 / 7;
// Where each lesson is on the globe: latitude and longitude. The first half is on the left.
const PLACES = [[52, -66], [24, -54], [-7, -58], [-38, -70], [42, 64], [15, 52], [-14, 60], [-43, 72]];
const TURN = 2 * Math.PI;
// The new tab's globe: its share of the smaller side, and how far down its centre is (src/frame/new_tab.iyi).
const HOME_SHARE = 0.42;
const HOME_CENTRE = 0.47;
const LEAVE_MS = 240;
// The drift stops this long after the last key or press.
const IDLE_MS = 10000;
const DRIFT_STEP_MS = 33;
const STEP_MS = 7;

const spring = (v) => ({ v, to: v, s: 0 });
const mix = (a, b, t) => a + (b - a) * t;

export function makeGlobe(canvas) {
  // home is 0 in the lessons, and 1 as the new tab draws its globe.
  const g = { x: spring(0), y: spring(0), r: spring(1), yaw: spring(0), lean: spring(0), bob: spring(0), smile: spring(0), leads: spring(0), rate: spring(0), home: spring(0) };
  const all = Object.values(g);
  const cx = canvas.getContext('2d');
  let placed = false;
  let dots = false;
  let hot = -1;
  let done = [];
  // The ends of the lines from the places to the words beside the globe, in the window; none when there is no room.
  let anchors = () => [];
  let drift = 0;
  let last = 0;
  let drawn = 0;
  let running = 0;
  let touched = performance.now();
  let ink = '';
  let brand = '';

  const homePlace = () => ({ x: innerWidth / 2 + scrollX, y: HOME_CENTRE * innerHeight + scrollY, r: HOME_SHARE * Math.min(innerWidth, innerHeight) });

  function follow(o, k, c, dt) {
    o.s += (-k * (o.v - o.to) - c * o.s) * dt;
    o.v += o.s * dt;
  }

  function settle() {
    for (const o of all) {
      o.v = o.to;
      o.s = 0;
    }
  }

  const resting = () => all.every((o) => Math.abs(o.v - o.to) < 0.002 && Math.abs(o.s) < 0.01);

  // A point of the sphere after the turn: right, down, and towards the reader.
  function spot(lat, lon, yaw) {
    const a = lat * RAD;
    const b = lon * RAD + yaw;
    const x = Math.cos(a) * Math.sin(b);
    const y = Math.sin(a);
    const z = Math.cos(a) * Math.cos(b);
    return [x, -(y * Math.cos(TILT) - z * Math.sin(TILT)), y * Math.sin(TILT) + z * Math.cos(TILT)];
  }

  function colours() {
    const css = getComputedStyle(document.documentElement);
    ink = css.getPropertyValue('--ink').trim();
    brand = css.getPropertyValue('--smile').trim();
  }

  function stroke(colour, alpha, width) {
    cx.globalAlpha = alpha;
    cx.strokeStyle = colour;
    cx.lineWidth = width;
    cx.stroke();
    cx.globalAlpha = 1;
  }

  function draw() {
    const dpr = Math.min(3, devicePixelRatio || 1);
    const w = innerWidth;
    const h = innerHeight;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
    }
    cx.setTransform(dpr, 0, 0, dpr, 0, 0);
    cx.clearRect(0, 0, w, h);
    if (!placed) return;
    cx.lineCap = 'round';
    cx.lineJoin = 'round';
    const R = Math.max(1, g.r.v);
    const home = Math.max(0, Math.min(1, g.home.v));
    const yaw = g.yaw.v + Math.sin(drift * 0.42) * 0.16 * (1 - home);
    const lean = g.lean.v * RAD;
    const ox = g.x.v - scrollX;
    const oy = g.y.v + g.bob.v - scrollY;
    const thin = mix(Math.max(1, R / 210) * 1.15, 1.3, home);
    const at = (p) => {
      const x = p[0] * R;
      const y = p[1] * R;
      return [ox + x * Math.cos(lean) - y * Math.sin(lean), oy + x * Math.sin(lean) + y * Math.cos(lean)];
    };
    // Each run of a line at the front is clear, and at the back faint.
    const run = (pts) => {
      let from = 0;
      const front = (i) => pts[i][2] + pts[i + 1][2] > 0;
      for (let i = 1; i < pts.length; i++) {
        if (i < pts.length - 1 && front(i) === front(i - 1)) continue;
        cx.beginPath();
        let deep = 0;
        for (let k = from; k <= i; k++) {
          const [x, y] = at(pts[k]);
          if (k === from) cx.moveTo(x, y);
          else cx.lineTo(x, y);
          deep += pts[k][2];
        }
        const mean = deep / (i - from + 1);
        const near = 0.06 + 0.14 * (Math.min(3, Math.floor(mean * 4)) + 0.5) / 4;
        stroke(ink, front(i - 1) ? mix(0.2, near, home) : mix(0.055, 0.025, home), thin);
        from = i;
      }
    };
    for (let m = 0; m < 6; m++) {
      const pts = [];
      for (let i = 0; i <= 72; i++) pts.push(spot(i * 5, m * 30, yaw));
      run(pts);
    }
    for (let p = -2; p <= 2; p++) {
      const pts = [];
      for (let i = 0; i <= 72; i++) pts.push(spot(p * PARALLEL, i * 5, yaw));
      run(pts);
    }
    cx.beginPath();
    cx.arc(ox, oy, R, 0, TURN);
    stroke(ink, mix(R < 120 ? 0.62 : 0.36, 0.18, home), mix(Math.max(Math.min(2.4, R / 14), R / 95), 3, home));
    drawSmile(R, lean, at);
    if (dots) drawPlaces(R, yaw, at);
  }

  // The smile opens from its middle: from a short, nearly straight mouth to the whole smile.
  function drawSmile(R, lean, at) {
    const p = g.smile.v;
    const home = Math.max(0, Math.min(1, g.home.v));
    // At home it is the new tab's smile before its box has the keyboard, when it widens by itself.
    const half = mix(0.17 + 0.35 * p, 0.401, home) * R;
    const sag = mix(0.018 + 0.145 * p, 0.096, home) * R;
    const base = mix(0.775, 0.764, home) * R;
    const rad = (half * half + sag * sag) / (2 * sag);
    const a = Math.asin(Math.min(1, half / rad));
    const [x, y] = at([Math.max(-0.1, Math.min(0.1, g.yaw.s * 0.02)), (base - rad) / R]);
    cx.beginPath();
    cx.arc(x, y, rad, Math.PI / 2 - a + lean, Math.PI / 2 + a + lean);
    stroke(brand, mix(1, 0.64, home), mix(Math.max(Math.min(5, R / 9), R / 36), 6, home));
  }

  function drawPlaces(R, yaw, at) {
    const ends = anchors();
    PLACES.forEach(([lat, lon], i) => {
      const q = spot(lat, lon, yaw);
      if (q[2] < 0) return;
      const [x, y] = at(q);
      const here = i === hot;
      const colour = done[i] ? brand : ink;
      const end = ends[i];
      if (end && g.leads.v > 0.02) {
        const bend = i < PLACES.length / 2 ? end.x + end.reach : end.x - end.reach;
        const stop = (here ? 9 : 5) / Math.max(1, Math.hypot(x - bend, y - end.y));
        cx.beginPath();
        cx.moveTo(end.x, end.y);
        cx.lineTo(bend, end.y);
        cx.lineTo(x + (bend - x) * stop, y + (end.y - y) * stop);
        stroke(ink, (here ? 0.62 : 0.27) * Math.min(1, g.leads.v), 1.2);
      }
      const size = R > 120 ? 1 : 0.72;
      cx.beginPath();
      cx.arc(x, y, (here ? 4.5 : 3.2) * size, 0, TURN);
      cx.fillStyle = colour;
      cx.fill();
      if (!here) return;
      cx.beginPath();
      cx.arc(x, y, 9, 0, TURN);
      stroke(colour, done[i] ? 1 : 0.6, 1.3);
    });
  }

  function frame(now) {
    running = 0;
    if (motion() !== 'full') {
      settle();
      draw();
      return;
    }
    const dt = Math.min(0.05, Math.max(0, (now - last) / 1000));
    const awake = document.hasFocus() && !document.hidden && now - touched < IDLE_MS;
    g.rate.to = awake ? 1 : 0;
    const still = resting() && g.rate.v < 0.01;
    const calm = [g.x, g.y, g.r, g.yaw, g.lean, g.bob, g.smile, g.leads, g.home].every((o) => Math.abs(o.v - o.to) < 0.002 && Math.abs(o.s) < 0.01);
    if (now - last >= (calm ? DRIFT_STEP_MS : STEP_MS)) {
      last = now;
      for (let i = 0; i < 4; i++) {
        const d = dt / 4;
        for (const o of [g.x, g.y, g.r, g.leads, g.home]) follow(o, 560, 46, d);
        follow(g.yaw, 26, 8.4, d);
        follow(g.lean, 90, 13, d);
        follow(g.bob, 260, 17, d);
        follow(g.smile, 120, 18, d);
        follow(g.rate, 9, 6, d);
      }
      drift += dt * g.rate.v;
      drawn = now;
      draw();
    }
    if (!still) running = requestAnimationFrame(frame);
  }

  // Draws again now, and goes on while something moves.
  function wake() {
    if (running) return;
    last = performance.now() - 16;
    running = requestAnimationFrame(frame);
  }

  function touch() {
    touched = performance.now();
    wake();
  }

  colours();
  addEventListener('scroll', wake, { passive: true });
  addEventListener('focus', touch);

  return {
    wake,
    touch,
    // The colours or the motion level changed.
    refresh() {
      colours();
      if (motion() !== 'full') settle();
      wake();
    },
    // Stands at x, y in the page with the radius r, as the lessons draw it. snap: at once, as the page's own layout jumps.
    go(x, y, r, snap) {
      g.x.to = x;
      g.y.to = y;
      g.r.to = r;
      g.home.to = 0;
      if (snap || !placed) {
        for (const o of [g.x, g.y, g.r]) {
          o.v = o.to;
          o.s = 0;
        }
      }
      placed = true;
      wake();
    },
    lean(deg) {
      g.lean.to = deg;
      wake();
    },
    // Turns the lesson's place to the reader, as far as much says (0 to 1); -1 for the middle.
    face(i, much = 1) {
      g.yaw.to = Math.round(g.yaw.to / TURN) * TURN + (i < 0 ? 0 : -PLACES[i][1] * RAD * much);
      wake();
    },
    // A key at the left of the keyboard rolls the globe a little to the left, one at the right to the right.
    nudge(x) {
      if (motion() !== 'full') return;
      g.yaw.s += (x - 0.5) * 5.5;
      g.bob.s += 34 * Math.min(1, g.r.v / 98);
      touch();
    },
    // One whole turn and a small hop: a lesson is done.
    joy() {
      if (motion() === 'full') {
        g.yaw.to += TURN;
        g.bob.s -= 190 * Math.min(1, g.r.v / 98);
      }
      touch();
    },
    // How much of the smile there is, 0 to 1.
    smile(part, snap) {
      g.smile.to = part;
      if (snap) g.smile.v = part;
      wake();
    },
    // The places with their lines, for the view of all lessons: which are done, and where the lines end.
    places(on, isDone, ends) {
      dots = on;
      done = isDone;
      anchors = ends;
      hot = -1;
      g.leads.to = on ? 1 : 0;
      if (!on) g.leads.v = g.leads.s = 0;
      wake();
    },
    hot(i) {
      hot = i;
      wake();
    },
    // Starts as the globe of the new tab page, for the first go to bring to its place.
    fromHome() {
      const at = homePlace();
      for (const [o, v] of [[g.x, at.x], [g.y, at.y], [g.r, at.r], [g.home, 1], [g.smile, 1]]) o.v = o.to = v;
      placed = true;
      draw();
    },
    // Grows into the globe of the new tab page; resolves when it stands there.
    home() {
      const at = homePlace();
      const from = all.map((o) => o.v);
      const to = new Map([[g.x, at.x], [g.y, at.y], [g.r, at.r], [g.home, 1], [g.yaw, Math.round(g.yaw.v / (30 * RAD)) * 30 * RAD], [g.lean, 0], [g.bob, 0], [g.smile, 1], [g.leads, 0], [g.rate, 0]]);
      dots = false;
      cancelAnimationFrame(running);
      return new Promise((ready) => {
        const start = performance.now();
        const step = (now) => {
          const t = Math.min(1, Math.max(0, (now - start) / LEAVE_MS));
          const eased = 1 - (1 - t) ** 3;
          all.forEach((o, i) => { o.v = o.to = mix(from[i], to.get(o), eased); o.s = 0; });
          draw();
          if (t < 1) running = requestAnimationFrame(step);
          else ready();
        };
        running = requestAnimationFrame(step);
      });
    },
    // What the tests and the pictures read.
    look: () => ({ x: g.x.v, y: g.y.v, r: g.r.v, smile: g.smile.to, drawn, moving: running !== 0 }),
  };
}
