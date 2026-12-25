// The practice page: eight lessons in a small drawn browser, taught by the globe, and eight more things to look at. It
// judges the lessons itself: it asks goodnet for its state (practice.state), says which lesson is open so that its keys
// come here (practice.hold), what is done (practice.done), and when the page is left (practice.leave). The other end is
// src/content/practice_page.iyi.
import { send } from './js/bridge.js';
import { makeBrowser } from './js/practice_browser.js';
import { motion, spoken } from './js/practice_draw.js';
import { fitBench, fitList, fitWords, pageSize } from './js/practice_fit.js';
import { makeGlobe } from './js/practice_globe.js';
import { makeKeys } from './js/practice_keys.js';
import { allLessons } from './js/practice_lessons.js';
import { GROUPS } from './js/practice_more.js';
import { COUNT, lessonView, mapView, moreView } from './js/practice_views.js';

const $ = (id) => document.getElementById(id);
const main = $('practice');
const globe = makeGlobe($('globe'));

// How the globe leans in each view, in degrees.
const LEAN = { map: 0, lesson: 5, more: -7 };
const SPOT_R = { map: 190, done: 218, lesson: 98, more: 92 };
const VK = { F1: 112, F9: 120, F10: 121, Menu: 93, Esc: 27 };
const MODIFIERS = /^(Control|Shift|Alt|Meta|CapsLock|NumLock|Fn)/;
// Keys that move about in the page or press what has the focus: never a wrong answer.
const OWN_KEYS = /^(Tab|Enter|NumpadEnter|Space|Arrow|Home|End|Page|Escape|Backspace|Delete|Insert|ContextMenu|PrintScreen|ScrollLock|Pause|Audio|Media|Launch|Browser)/;
const TRIES_BEFORE_HELP = 3;
// Under this width, in the page's units, the columns stand closer together.
const SNUG = 1180;

let state = { lessons: [], layout: 'standard', labels: {} };
let lessons = [];
let more = [];
let done = [];
let keys = null;

let view = '';
let at = { size: 'wide', unit: 1, w: 1280, h: 714 };
// The view on the page: what fits it to the window, and its parts.
let shown = null;
// Counts what is played or waited for: a change of view or a key ends all that belongs to an older number.
let turn = 0;
let timer = 0;

// The open lesson: its place in the list, the step to do, and the line under the steps.
let open = 0;
let step = 0;
let ended = false;
let line = ['', ''];
let missed = 0;
let browser = null;
// Of the eight more: the one looked at, its picture, and whether the picture shows what its key does.
let seen = 0;
let picture = null;
let played = false;
const latched = new Set();
let held = '';

// ---- goodnet's side ----

async function refresh() {
  const reply = await send('practice.state', {});
  if (reply.ok) learn(reply.data);
  return reply.ok;
}

function learn(data) {
  const other = data.layout !== state.layout || JSON.stringify(data.labels) !== JSON.stringify(state.labels);
  const was = done.join();
  state = data;
  if (other || lessons.length === 0) {
    lessons = allLessons();
    more = GROUPS.flatMap(([, items]) => items);
    keys = makeKeys(state.labels);
  }
  // A private window learns nothing, so what is done here stays done until the page goes.
  done = lessons.map((l, i) => state.lessons.some((x) => x.name === l.id && x.done) || (state.private_window && done[i] === true));
  if (view === '') return;
  globe.smile(done.filter(Boolean).length / COUNT);
  if (view === 'map' && (other || done.join() !== was)) openMap();
  else if (other && view === 'lesson') openLesson(open);
  else if (other && view === 'more') openMore(seen);
}

// The lesson whose keys goodnet lets through now: the open one, while this page has the keyboard. goodnet ends it by
// itself when the page loses the keyboard, so it is asked for again each time the page gets it.
function hold(again = false) {
  const want = !document.hasFocus() || document.hidden ? '' : view === 'lesson' ? lessons[open].id : view === 'more' ? more[seen].hold ?? '' : '';
  if (want === held && !again) return;
  held = want;
  send('practice.hold', { lesson: want });
}

// ---- the views ----

const wait = (ms) => new Promise((ready) => { setTimeout(ready, motion() === 'off' ? Math.min(ms, 90) : ms); });

function say(text) {
  const live = $('live');
  live.textContent = '';
  setTimeout(() => { live.textContent = text; }, 40);
}

function show(name, next, focus) {
  clearTimeout(timer);
  turn++;
  view = name;
  shown = next;
  keys.liftAll();
  latched.clear();
  $('back').hidden = name === 'map';
  $('back-text').textContent = name === 'more' ? 'The first eight' : 'All eight';
  main.dataset.view = name;
  footer();
  next.el.classList.remove('in');
  main.replaceChildren(next.el);
  scrollTo(0, 0);
  globe.lean(LEAN[name]);
  globe.smile(done.filter(Boolean).length / COUNT);
  if (name !== 'map') globe.places(false, done, () => []);
  fit(false);
  next.el.classList.add('in');
  document.body.classList.add('quiet');
  focus?.focus({ preventScroll: true });
  hold();
}

// Everything takes its place for the window as it is; snap: the globe too, at once.
function fit(snap = true) {
  at = pageSize();
  document.body.dataset.size = at.size;
  document.body.classList.toggle('snug', at.w < SNUG);
  shown?.fit();
  document.body.classList.toggle('low', document.documentElement.scrollHeight > innerHeight + 1);
  const spot = main.querySelector('.spot');
  if (!spot) return;
  // The box as it is laid out: the view still rises into its place.
  const box = spot.getBoundingClientRect();
  const all = view === 'map' && done.every(Boolean);
  const most = SPOT_R[all ? 'done' : view] * at.unit;
  globe.go(box.left + scrollX + box.width / 2, box.top + scrollY + box.height / 2, Math.max(8, Math.min(most, box.width / 2, box.height / 2)), snap);
}

function openMap() {
  const next = done.findIndex((d) => !d);
  const v = mapView(lessons, done, {
    open: openLesson,
    hover(i) {
      if (view !== 'map') return;
      globe.hot(i);
      globe.face(i, 0.55);
      globe.lean(i < 0 ? 0 : i < COUNT / 2 ? -4 : 4);
    },
    go: () => (next < 0 ? leave() : openLesson(next)),
    more: () => openMore(0),
  });
  const rings = [...v.el.querySelectorAll('.ring')];
  const ends = () => (at.size !== 'wide' ? [] : rings.map((r, i) => {
    const b = r.getBoundingClientRect();
    return { x: i < COUNT / 2 ? b.right + 18 * at.unit : b.left - 18 * at.unit, y: b.top + b.height / 2, reach: 34 * at.unit };
  }));
  show('map', { el: v.el, fit() {} }, v.main);
  globe.face(-1);
  globe.places(!done.every(Boolean), done, ends);
}

function openLesson(i) {
  open = i;
  step = 0;
  ended = false;
  missed = 0;
  line = ['', ''];
  const l = lessons[i];
  browser = makeBrowser(state.layout);
  l.start?.(browser.m);
  const v = lessonView(l, browser.el, keys.el, { show: () => (ended ? openLesson(open) : showMe()), next: goOn, place: () => go(l.place[0]) });
  v.fit = () => {
    fitWords(at, v.words);
    const few = fitBench(at, v.bench, browser.el, keys.el);
    if (few !== v.few) {
      v.few = few;
      hint();
    }
    browser.place();
  };
  show('lesson', v, v.head);
  globe.face(i);
  browser.draw();
  drawSteps();
  if (l.later) {
    const mine = turn;
    timer = setTimeout(() => {
      if (mine !== turn && step > 0) return;
      l.later(browser.m);
      browser.draw();
    }, motion() === 'off' ? 0 : 650);
  }
  say(`${l.body} ${spokenStep()}`);
  // The user may have changed to another keyboard since.
  refresh();
}

const nextOne = () => {
  for (let k = 1; k < COUNT; k++) if (!done[(open + k) % COUNT]) return (open + k) % COUNT;
  return -1;
};

function goOn() {
  const n = nextOne();
  if (n < 0) openMap();
  else openLesson(n);
}

function spokenStep() {
  const s = lessons[open].steps[step];
  return spoken(s.say);
}

// Whether Esc is a key of the step to do; else it leaves the page.
const escapes = () => view === 'lesson' && !ended && !!lessons[open].steps[step].press?.includes('Esc');

// The key at Leave is not drawn while it does something else.
function footer() {
  $('leave').classList.toggle('keyless', escapes());
}

function drawSteps() {
  footer();
  const n = nextOne();
  shown.draw(step, line[0], line[1], n < 0 ? '' : lessons[n].name);
  hint();
  fit(false);
}

// In a window too low for the view the page scrolls to what matters now.
function bring(el) {
  if (document.body.classList.contains('low')) el.scrollIntoView({ block: 'nearest', behavior: motion() === 'full' ? 'smooth' : 'auto' });
}

// ---- a lesson ----

const codes = (chord) => chord.map((k) => keys.codeOf(k));

// The next key to press is lit.
function hint() {
  if (view !== 'lesson') return;
  const s = ended ? null : lessons[open].steps[step];
  if (shown.few && s) keys.only(s.type ? [...new Set([...s.type]), 'Enter'].map((k) => keys.codeOf(k)) : codes(s.press ?? s.hold), !s.press && !!s.tap);
  if (!s) keys.need([]);
  else if (s.press) keys.need(codes(s.press));
  else if (s.tap) keys.need(codes(s.hold), 'left');
  else {
    const typed = browser.m.text.toLowerCase();
    keys.need([typed === s.type || (typed && !s.type.startsWith(typed)) ? 'Enter' : keys.codeOf(s.type[typed.length])]);
  }
}

function tell(text) {
  line = [text, 'no'];
  drawSteps();
  bring(shown.said);
  say(text);
}

function advance(value) {
  const l = lessons[open];
  const result = l.steps[step].run(browser.m, value);
  step++;
  missed = 0;
  line = ['', ''];
  if (step < l.steps.length) {
    browser.draw();
    drawSteps();
    say(spokenStep());
    globe.lean(8);
    if (l.steps[step].type) browser.focusField();
    else if (browser.m.over === 'peek') browser.focusCard();
    bring(browser.el);
    return;
  }
  ended = true;
  line = [result, 'ok'];
  done[open] = true;
  browser.draw();
  globe.smile(done.filter(Boolean).length / COUNT);
  globe.joy();
  globe.lean(0);
  drawSteps();
  say(`Done. ${result}`);
  shown.next.focus({ preventScroll: true });
  bring(at.size === 'small' ? shown.words : shown.next);
  send('practice.done', { lesson: l.id }).then((reply) => {
    if (reply.ok) learn(reply.data);
  });
}

const vkOf = (k) => VK[k] ?? k.charCodeAt(0);
// Whether p, a key with what is held, is the chord. With Esc, Shift may still be down from the click before it.
const isChord = (chord, p) => p.is(chord.at(-1)) && p.ctrl === chord.includes('Ctrl') && (p.shift === chord.includes('Shift') || chord.at(-1) === 'Esc') && !p.alt;
const isStep = (s, p) => isChord(s.press, p) || (!!s.also && isChord(s.also, p));
// The chord's letter with Ctrl and another count of Shift: a slip the page answers, not the engine or goodnet.
const isNear = (chord, p) => chord.includes('Ctrl') && p.is(chord.at(-1)) && p.ctrl && !p.alt;

// The keys of the open lesson, whichever step it is at: goodnet leaves them to this page, and so does the engine.
function mine(p) {
  if (view === 'more') return !!more[seen].hold && isChord(more[seen].keys, p);
  if (view !== 'lesson') return false;
  return lessons[open].steps.some((s) => s.press && (isChord(s.press, p) || isNear(s.press, p)));
}

// What a press that was not the right one gets: what is missing from it, or where to look.
function kindly(chord, p) {
  const last = chord.at(-1);
  const want = chord.slice(0, -1);
  let text = '';
  if (p.is(last)) {
    const missing = want.filter((k) => !p[k.toLowerCase()]);
    text = missing.length ? `Almost. Hold ${missing.join(' and ')} too.` : `Almost. Only ${chord.join(' ')}, and no other key.`;
  } else {
    text = `That was ${p.name}. ${chord.length > 1 ? 'The keys you need are lit.' : 'The key you need is lit.'}`;
  }
  slip(text);
}

function slip(text) {
  missed++;
  tell(missed >= TRIES_BEFORE_HELP ? `${text} Show me does it for you.` : text);
}

// A click on what the step asks for, with the keys held on the real or the drawn keyboard.
function tapped(s, el, e) {
  turn++;
  const drawn = [...latched].map((c) => keys.labelOf(c));
  const down = ['Ctrl', 'Shift', 'Alt'].filter((k) => e[`${k.toLowerCase()}Key`] || drawn.includes(k));
  dropLatched();
  const missing = (s.hold ?? []).filter((k) => !down.includes(k));
  if (missing.length) slip(`Almost. Hold ${missing.join(' and ')} while you click.`);
  else if (s.hold && down.length > s.hold.length) slip(`Almost. Only ${s.hold.join(' ')}, and no other key.`);
  else advance(el.dataset.does);
}

function dropLatched() {
  for (const c of latched) light(c, false);
  latched.clear();
}

// One whole press, on the real or the drawn keyboard.
function press(p) {
  if (view === 'more') {
    if (mine(p)) again();
    return;
  }
  if (view !== 'lesson' || ended) return;
  const s = lessons[open].steps[step];
  if (s.press) {
    if (isStep(s, p)) advance();
    else if (!p.own) kindly(s.press, p);
  } else if (s.tap) {
    if (!p.own) slip(`That was ${p.name}. Hold ${s.hold.join(' ')}, and click.`);
  } else if (p.enter) {
    enter(s);
  }
}

function enter(s) {
  const value = browser.m.text;
  const why = value.trim() ? s.ready?.(browser.m, value) : `Type ${s.type} first.`;
  if (why) tell(why);
  else advance(value);
}

// Plays the rest of the lesson for someone who would rather look, or cannot press the keys.
async function showMe() {
  const mine = ++turn;
  let chord = [];
  const letGo = () => {
    for (const c of chord) light(c, false);
    keys.button('');
    chord = [];
  };
  // Whether a key or a press has ended it: the keys it holds come up.
  const gone = () => {
    if (mine === turn) return false;
    letGo();
    return true;
  };
  line = ['', ''];
  drawSteps();
  while (!ended) {
    const s = lessons[open].steps[step];
    if (!s.type) {
      chord = codes(s.press ?? s.hold);
      for (const c of chord) {
        light(c, true);
        await wait(260);
        if (gone()) return;
      }
      if (!s.press) keys.button('left');
      await wait(160);
      if (gone()) return;
      advance();
      await wait(120);
      letGo();
    } else {
      browser.m.text = '';
      for (const letter of s.type) {
        const c = keys.codeOf(letter);
        light(c, true);
        browser.m.text += letter;
        browser.draw();
        hint();
        await wait(130);
        light(c, false);
        if (gone()) return;
      }
      await wait(450);
      if (gone()) return;
      light('Enter', true);
      await wait(160);
      light('Enter', false);
      if (gone()) return;
      advance(browser.m.text);
    }
    await wait(600);
    if (gone()) return;
  }
}

function light(code, on) {
  if (!on) keys.lift(code);
  else if (keys.press(code)) globe.nudge(keys.where(code));
}

// ---- the eight more ----

function openMore(i) {
  seen = i;
  played = false;
  const v = moreView(GROUPS, { see, again, place: go });
  v.fit = () => {
    v.stack(seen, at.size === 'small');
    if (!picture) return;
    fitBench(at, v.show, picture.el, null);
    fitList(at, v.list, v.show, v.spot);
    picture.place?.();
  };
  picture = null;
  show('more', v, v.buttons[i]);
  globe.face(-1);
  look();
}

function see(i) {
  if (seen === i || view !== 'more') return;
  seen = i;
  played = false;
  look();
  hold();
}

function draw() {
  const x = more[seen];
  picture = x.pic(state.layout, played);
  shown.show.replaceChildren(picture.el);
  fitBench(at, shown.show, picture.el, null);
  picture.draw?.();
}

function look() {
  const x = more[seen];
  clearTimeout(timer);
  picture = null;
  shown.draw(seen, x);
  shown.fit();
  draw();
  fit(true);
  if (x.keys || x.plays) {
    timer = setTimeout(() => {
      if (view !== 'more' || more[seen] !== x || played) return;
      played = true;
      draw();
    }, 900);
  }
  globe.nudge(0.66);
  say(`${x.name}. ${x.text} ${x.where ? spoken(x.where) : ''}`);
}

// Its key, or Try it: the picture shows again what happens.
function again() {
  clearTimeout(timer);
  const x = more[seen];
  if (played && x.id !== 'fold') {
    played = false;
    draw();
    timer = setTimeout(() => {
      if (view !== 'more' || more[seen] !== x) return;
      played = true;
      draw();
    }, 260);
  } else {
    played = !played;
    draw();
  }
  globe.nudge(0.66);
  say(`${x.name}. Done.`);
}

async function go(place) {
  const reply = await send('practice.go', { place });
  if (!reply.ok) say('Settings did not open.');
}

// ---- leaving ----

async function leave() {
  if (view === 'left') return;
  const from = view;
  turn++;
  clearTimeout(timer);
  view = 'left';
  hold();
  document.body.classList.add('left');
  if (motion() === 'full' && state.globe !== false) await globe.home();
  else if (motion() !== 'off') await wait(120);
  const reply = await send('practice.leave', {});
  if (reply.ok) await wait(2000);
  // The page is still here: goodnet could not take it away.
  document.body.classList.remove('left');
  view = from;
  location.reload();
}

// What is drawn now is on the screen: the engine tells of the page's first paint once it was shown, which is late in a
// fresh engine, and two frames later so is all that was drawn since.
async function onScreen() {
  await new Promise((shown) => { new PerformanceObserver((_, o) => { o.disconnect(); shown(); }).observe({ type: 'paint', buffered: true }); });
  await new Promise((drawn) => { requestAnimationFrame(() => requestAnimationFrame(drawn)); });
}

// ---- keys and presses ----

function pressOf(e) {
  return {
    ctrl: e.ctrlKey, shift: e.shiftKey, alt: e.altKey || e.metaKey,
    is: (k) => e.keyCode === vkOf(k),
    enter: e.code === 'Enter' || e.code === 'NumpadEnter',
    own: OWN_KEYS.test(e.code) || MODIFIERS.test(e.code) || e.code === '',
    name: keys.labelOf(e.code),
  };
}

function moveIn(list, by) {
  const i = list.indexOf(document.activeElement);
  list[(i + by + list.length) % list.length].focus();
}

addEventListener('keydown', (e) => {
  if (e.isComposing || view === 'left') return;
  if (e.code === 'Escape' && !escapes()) {
    e.preventDefault();
    if (!e.repeat) leave();
    return;
  }
  if (view === '') return;
  document.body.classList.remove('quiet');
  const p = pressOf(e);
  if (mine(p)) e.preventDefault();
  if (!e.repeat) light(e.code, true);
  const by = { ArrowDown: 1, ArrowUp: -1 }[e.code];
  if (by && !p.ctrl && !p.shift && !p.alt) {
    const list = view === 'more' ? shown.buttons : browser?.m.over === 'menu' && view === 'lesson' ? [...browser.el.querySelectorAll('[role="menuitem"]')] : [];
    if (list.includes(document.activeElement)) {
      e.preventDefault();
      moveIn(list, by);
    }
  }
  if (e.repeat) return;
  if (MODIFIERS.test(e.code)) {
    // The key is held to click with: what to click on comes into view.
    if (view === 'lesson' && !ended && lessons[open].steps[step].hold) bring(browser.el);
    return;
  }
  if (p.enter && e.target.id !== 'mi') return;
  if (p.enter) e.preventDefault();
  if (view === 'lesson') turn++;
  press(p);
});

addEventListener('keyup', (e) => {
  light(e.code, false);
  // Windows tells of one Shift only when both were down.
  if (e.key === 'Shift') for (const c of ['ShiftLeft', 'ShiftRight']) light(c, false);
  if (e.key === 'Control') for (const c of ['ControlLeft', 'ControlRight']) light(c, false);
});

main.addEventListener('input', (e) => {
  if (e.target.id !== 'mi') return;
  browser.m.text = e.target.value;
  if (line[1] === 'no') line = ['', ''];
  browser.draw();
  drawSteps();
});

// A press on a drawn key or on the drawn mouse keeps the focus where it is. One in the small browser shows on that mouse.
main.addEventListener('mousedown', (e) => {
  if (e.target.closest('.key, .bt')) e.preventDefault();
  if (view === 'lesson' && browser.el.contains(e.target)) keys.button(['left', '', 'right'][e.button] ?? '');
});
addEventListener('mouseup', () => keys?.button(''));

// Ctrl, Shift and Alt of the drawn keyboard stay down until the next key, as one finger cannot hold them.
function pressDrawn(code) {
  if (code === 'Escape' && !escapes()) {
    leave();
    return;
  }
  turn++;
  if (/^(Control|Shift|Alt)/.test(code)) {
    if (latched.delete(code)) light(code, false);
    else {
      latched.add(code);
      light(code, true);
    }
    return;
  }
  const with_ = [...latched];
  latched.clear();
  light(code, true);
  setTimeout(() => {
    for (const c of [code, ...with_]) light(c, false);
  }, 180);
  const has = (name) => with_.some((c) => c.startsWith(name));
  const p = { ctrl: has('Control'), shift: has('Shift'), alt: has('Alt'), is: (k) => code === keys.codeOf(k), enter: code === 'Enter', own: OWN_KEYS.test(code), name: keys.labelOf(code) };
  const typing = browser?.el.querySelector('#mi');
  if (typing && !p.enter && !p.ctrl && !p.alt) {
    const label = code === 'Space' ? ' ' : keys.labelOf(code);
    if (code === 'Backspace') browser.m.text = browser.m.text.slice(0, -1);
    else if ([...label].length === 1) browser.m.text += label.toLowerCase();
    browser.draw();
    drawSteps();
    browser.focusField();
    return;
  }
  press(p);
}

main.addEventListener('click', (e) => {
  if (view !== 'lesson') return;
  const key = e.target.closest('.key');
  if (key) {
    pressDrawn(key.dataset.c);
    return;
  }
  if (ended) return;
  const s = lessons[open].steps[step];
  const at = s.tap && (e.target.closest(s.tap) ?? (s.hold ? e.target.closest('.bt[data-m="left"]') : null));
  if (at) tapped(s, at, e);
  else if (s.miss && browser.el.contains(e.target)) slip(s.miss);
  else if (s.click && e.target.closest(s.click)) tell(`A click works too. Now try the ${s.press.length > 1 ? 'keys' : 'key'}: ${s.press.join(' ')}.`);
});

main.addEventListener('contextmenu', (e) => {
  if (e.target.id !== 'mi') e.preventDefault();
});

$('leave').addEventListener('click', leave);
$('back').addEventListener('click', openMap);

addEventListener('focus', () => {
  hold(true);
  refresh();
});
addEventListener('blur', () => {
  keys?.liftAll();
  latched.clear();
  hold();
});
document.addEventListener('visibilitychange', () => hold(true));
addEventListener('resize', () => fit());

// goodnet sets the colours, the text size and the motion level on the page's root when they change, and once after the
// page has loaded.
let looks = '';
new MutationObserver(() => {
  const root = document.documentElement;
  const now = `${root.dataset.motion} ${root.style.cssText.replace(/--k:[^;]*;?/, '')}`;
  if (now === looks) return;
  looks = now;
  globe.refresh();
  if (view !== '' && view !== 'left') fit(false);
}).observe(document.documentElement, { attributes: true, attributeFilter: ['style', 'data-motion'] });

if (!(await refresh())) learn(state);
// The page may load while the new tab page still shows: it takes over with the same globe, at the same place, and goes on
// from there. A page that is not seen draws no frame.
if (motion() === 'full' && state.globe !== false) globe.fromHome();
if (!document.hidden) await Promise.race([onScreen(), new Promise((late) => { setTimeout(late, 2000); })]);
await send('practice.ready', {});
if (view === '') openMap();
