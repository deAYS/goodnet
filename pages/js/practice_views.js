// The practice page's views as elements: all lessons round the globe, one lesson, and the eight more. They are only drawn
// here; practice.js says what a press does. Every view leaves an empty box (spot) where the globe stands.
import { node, button } from './controls.js';
import { icon, caps, rich } from './practice_draw.js';

export const COUNT = 8;

function heading(text) {
  const h = node('h1', null, text);
  h.tabIndex = -1;
  return h;
}

function ring(number, ok) {
  const r = node('span', ok ? 'ring ok' : 'ring');
  r.setAttribute('aria-hidden', 'true');
  r.append(ok ? icon('tick', 15) : String(number));
  return r;
}

// All of them, half on each side of the globe. on: open(i), hover(i or -1), go, more.
export function mapView(lessons, done, on) {
  const count = done.filter(Boolean).length;
  const all = count === COUNT;
  const el = node('section', 'view map');
  const head = node('header', 'head');
  head.append(
    heading(all ? 'That is all you need' : count ? 'Good. Which one next?' : 'Eight things to try'),
    node('p', 'lead', all ? 'Now it is your browser. Eight more things are here when you want them.' : count ? 'The globe smiles a little more each time.' : 'Ten seconds each, in any order. Nothing here touches your own tabs.'),
  );
  const round = node('div', 'round');
  const sides = [node('ol', 'places left'), node('ol', 'places right')];
  lessons.forEach((l, i) => {
    const b = node('button', 'place');
    b.type = 'button';
    b.dataset.l = l.id;
    const words = node('span', 'pw');
    words.append(node('span', 'pn', l.name), caps(l.keys));
    if (l.how) words.append(node('span', 'how', l.how));
    if (done[i]) words.append(node('span', 'sr', ', done'));
    b.append(ring(i + 1, done[i]), words);
    b.addEventListener('click', () => on.open(i));
    for (const type of ['mouseenter', 'focus']) b.addEventListener(type, () => on.hover(i));
    for (const type of ['mouseleave', 'blur']) b.addEventListener(type, () => on.hover(-1));
    const li = node('li');
    li.append(b);
    sides[i < COUNT / 2 ? 0 : 1].append(li);
  });
  round.append(sides[0], node('div', 'spot'), sides[1]);
  const acts = node('div', 'acts');
  const main = button(all ? 'Start browsing' : count ? 'Next one' : 'Start', 'primary', on.go);
  acts.append(main, button('Eight more', '', on.more));
  el.append(head, round, acts);
  return { el, main };
}

// One lesson: the words, and the bench with the small browser and the keyboard.
export function lessonView(lesson, browser, hands, on) {
  const el = node('section', 'view lesson');
  const words = node('div', 'words');
  const head = heading(lesson.title);
  const steps = node('ol', 'steps');
  const said = node('p', 'said');
  const acts = node('div', 'acts');
  const show = button('Show me', '', on.show);
  const place = lesson.place ? button(lesson.place[1], 'plain', on.place) : null;
  const next = button('', 'plain', on.next);
  acts.append(show, next);
  words.append(node('div', 'spot'), head, node('p', 'body', lesson.body), steps, said, acts);
  const bench = node('div', 'bench');
  browser.setAttribute('role', 'group');
  browser.setAttribute('aria-label', 'A small browser to practise in');
  bench.append(browser, hands);
  el.append(words, bench);

  // now is the step to do (as many as there are: the lesson is done), line what to say, and kind says how: '' for
  // nothing, 'ok' for what came of the lesson, 'no' for a key that was not the right one.
  function draw(now, line, kind, nextName) {
    const ended = now === lesson.steps.length;
    steps.replaceChildren(...lesson.steps.map((s, i) => {
      const li = node('li', i === now ? 'now' : null);
      if (i === now) li.setAttribute('aria-current', 'step');
      const t = rich(node('span', 't'), s.say);
      li.append(ring(i + 1, i < now), t);
      return li;
    }));
    said.textContent = line;
    said.className = kind === 'no' ? 'said no' : 'said';
    show.textContent = ended ? 'Again' : 'Show me';
    next.replaceChildren(nextName === '' ? 'See the globe' : ended ? 'Next' : 'Another one');
    // Beside the narrow words there is no room for its name, which is read out all the same.
    if (ended && nextName) next.append(node('span', 'nn', `: ${nextName}`));
    next.className = ended ? 'btn primary' : 'btn plain';
    if (!place) return;
    if (ended) said.after(place);
    else place.remove();
  }
  return { el, head, words, said, bench, next, draw };
}

// The eight more: a list, and beside it the picture and the words of the one that is chosen.
export function moreView(groups, on) {
  const el = node('section', 'view eight');
  const list = node('div', 'list');
  list.append(heading('Eight more'));
  const buttons = [];
  for (const [name, items] of groups) {
    list.append(node('h2', null, name));
    for (const x of items) {
      const b = node('button', 'mi');
      b.type = 'button';
      b.dataset.m = x.id;
      b.append(node('span', null, x.name));
      if (x.keys) b.append(caps(x.keys));
      const i = buttons.length;
      for (const type of ['click', 'focus']) b.addEventListener(type, () => on.see(i));
      buttons.push(b);
      list.append(b);
    }
  }
  const detail = node('div', 'detail');
  const show = node('div', 'show');
  show.setAttribute('aria-hidden', 'true');
  const tell = node('div', 'tell');
  const words = node('div', 'tw');
  const spot = node('div', 'spot');
  tell.append(words, spot);
  detail.append(show, tell);
  el.append(list, detail);

  function draw(i, x) {
    buttons.forEach((b, n) => (n === i ? b.setAttribute('aria-current', 'true') : b.removeAttribute('aria-current')));
    words.replaceChildren(node('h3', null, x.name), node('p', null, x.text));
    if (x.where) words.append(rich(node('p', 'where'), x.where));
    const acts = node('div', 'acts');
    if (x.keys) {
      const b = button('Try it', '', on.again);
      b.append(caps(x.keys));
      acts.append(b);
    } else if (x.plays) {
      acts.append(button('Show it', '', on.again));
    }
    if (x.place) acts.append(button(x.place[1], '', () => on.place(x.place[0])));
    if (acts.children.length) words.append(acts);
  }

  // In a small window the picture and the words stand under their own line of the list.
  function stack(i, small) {
    const parent = small ? list : el;
    if (small ? buttons[i].nextElementSibling === detail : detail.parentElement === el) return;
    if (small) buttons[i].after(detail);
    else parent.append(detail);
  }
  return { el, list, buttons, show, spot, draw, stack };
}
