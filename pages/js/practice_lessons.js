// The lessons: their words, and what each step does to the small browser (practice_browser.js). A step is keys to press
// (also is another chord that does the same, click a place that would do it too), a word to type, or a place to tap with the
// mouse while the keys of hold are down; miss is said of a tap beside it. A step with press and tap is done either way. run
// changes the browser's state m, is told what was typed or tapped, and returns what to say when the lesson ends.
import { node } from './controls.js';
import { PAGES, PEEKED, paper, linked, found, inTabs, isAddress } from './practice_browser.js';

const press = (...k) => ['Press ', { k }];

function searched(text) {
  const words = node('div', 'tx');
  words.append(node('h3', null, text));
  for (const [title, place] of [[`All about ${text}`, 'encyclopedia.test'], [`${text[0].toUpperCase()}${text.slice(1)}: pictures and prices`, 'shops.test'], [`People also ask about ${text}`, 'answers.test']]) {
    const r = node('div', 'res');
    r.append(node('b', null, title), node('span', null, place));
    words.append(r);
  }
  return [words];
}

function opened(address) {
  const words = node('div', 'tx');
  words.append(node('h3', null, address), node('p', null, 'Here goodnet opens the page at this address.'));
  return [words];
}

const LESSONS = {
  address: {
    name: 'The address box', keys: ['Ctrl', 'L'], title: 'One box for everything',
    body: 'Type words to search. Type an address to open it. Both go in the same box.',
    start(m) {
      m.tabs = ['mail', 'bread', 'rome'];
      m.on = 'bread';
    },
    steps: [
      { say: [...press('Ctrl', 'L'), ' to go to the box.'], press: ['Ctrl', 'L'], click: '.mfield', run(m) { m.field = true; m.text = ''; } },
      {
        say: ['Type ', { b: 'tea' }, ' or ', { b: 'teashop.test' }, ', then ', { k: ['Enter'] }], type: 'tea',
        run(m, value) {
          const q = value.trim();
          m.field = false;
          m.text = '';
          if (isAddress(q)) {
            const shop = q.toLowerCase() === 'teashop.test';
            m.address = q;
            m.alias = shop ? { title: PAGES.tea.title, letter: PAGES.tea.letter } : { title: q, letter: q[0].toUpperCase() };
            m.content = shop ? paper('tea') : opened(q);
            return 'You typed an address, so it opened.';
          }
          m.address = `search.test/?q=${q.replace(/\s+/g, '+')}`;
          m.alias = { title: q, letter: 'S' };
          m.content = searched(q);
          return 'You typed words, so it searched.';
        },
      },
    ],
  },
  find: {
    name: 'Find anything', keys: ['Ctrl', 'K'], title: 'Find anything with one key',
    body: 'Open tabs, bookmarks, history and commands are in one list. It does sums too.',
    steps: [
      { say: press('Ctrl', 'K'), press: ['Ctrl', 'K'], also: ['Ctrl', 'Shift', 'K'], run(m) { m.over = 'bar'; m.text = ''; } },
      {
        say: ['Type ', { b: 'bread' }, ' or ', { b: '12*3.5' }, ', then ', { k: ['Enter'] }], type: 'bread',
        run(m, value) {
          const r = found(m.tabs, value)[0];
          m.over = '';
          m.text = '';
          if (r.sum !== undefined) return `The answer is ${r.sum.toLocaleString('en-US')}. Enter copies it.`;
          if (!r.tab) return 'Found. In your own goodnet this now opens.';
          m.on = r.tab;
          return `It took you to the tab ${PAGES[r.tab].title}.`;
        },
      },
    ],
  },
  reopen: {
    name: 'Bring back a closed tab', keys: ['Ctrl', 'Shift', 'T'], title: 'Bring back a closed tab',
    body: 'The tab Trip to Rome just closed. It is not lost.',
    start(m) { m.on = 'rome'; },
    // A moment after the lesson opens: the reader sees the tab go.
    later(m) {
      m.tabs = m.tabs.filter((t) => t !== 'rome');
      m.on = 'tea';
    },
    steps: [{
      say: press('Ctrl', 'Shift', 'T'), press: ['Ctrl', 'Shift', 'T'],
      run(m) {
        if (!m.tabs.includes('rome')) m.tabs.splice(2, 0, 'rome');
        m.on = 'rome';
        m.added = 'rome';
        return 'It is back, in its old place. Press again for the one before.';
      },
    }],
  },
  find_all: {
    name: 'Find in all tabs', keys: ['Ctrl', 'Shift', 'F'], title: 'Find a word in all tabs',
    body: 'You read it today, but in which tab? Look in all of them at once.',
    steps: [
      { say: press('Ctrl', 'Shift', 'F'), press: ['Ctrl', 'Shift', 'F'], run(m) { m.over = 'all'; m.text = ''; } },
      {
        say: ['Type ', { b: 'butter' }, ', then ', { k: ['Enter'] }], type: 'butter',
        ready: (m, value) => (inTabs(m.tabs, value).length ? '' : 'No open tab has this word. Try butter.'),
        run(m, value) {
          const rows = inTabs(m.tabs, value);
          m.over = '';
          m.text = '';
          m.on = rows[0].tab;
          m.mark = value.trim();
          return rows.length > 1 ? `${rows.length} tabs have it. This is the first one.` : 'One tab has it. Here it is.';
        },
      },
    ],
  },
  sidebar: {
    name: 'Fold the tabs', keys: ['Ctrl', 'S'], title: 'More room with one key',
    body: 'One key folds the tabs to their icons. The same key opens them again.',
    steps: [
      { say: [...press('Ctrl', 'S'), ' to fold the tabs.'], press: ['Ctrl', 'S'], run(m) { m.folded = true; } },
      { say: [...press('Ctrl', 'S'), ' again to open them.'], press: ['Ctrl', 'S'], run(m) { m.folded = false; return 'Folded or open, goodnet keeps it as you leave it.'; } },
    ],
  },
  peek: {
    name: 'Peek at a link', keys: ['Shift'], how: 'and a click', title: 'A quick look',
    body: 'The link opens on a card over your page, which waits as it is.',
    start(m) {
      m.tabs = ['mail', 'bread', 'rome'];
      m.on = 'bread';
      m.content = linked();
    },
    steps: [
      { say: ['Hold ', { k: ['Shift'] }, ' and click ', { b: 'hot tea' }, '.'], tap: '.ln', hold: ['Shift'], miss: 'Not there. The link has a line under it.', run(m) { m.over = 'peek'; } },
      {
        say: [...press('Esc'), ' to put it away, or click ', { b: 'Keep as tab' }, '.'], press: ['Esc'], tap: '[data-does]',
        run(m, what) {
          m.over = '';
          if (what !== 'keep') return 'It is gone, and your page is as you left it.';
          m.tabs.splice(m.tabs.indexOf(m.on) + 1, 0, PEEKED);
          m.on = PEEKED;
          m.added = PEEKED;
          m.content = null;
          return 'It is a tab now, beside the page you read.';
        },
      },
    ],
  },
  guests: {
    name: 'Guests are watching', keys: ['F9'], title: 'One key hides the names',
    body: 'Someone looks at your screen? The names and icons of your other tabs turn into plain bars.',
    steps: [
      { say: [...press('F9'), ' to hide them.'], press: ['F9'], run(m) { m.guests = true; } },
      { say: [...press('F9'), ' again to bring them back.'], press: ['F9'], click: '.mmark', run(m) { m.guests = false; return 'They are back. The page you show is always seen.'; } },
    ],
  },
  keys: {
    name: 'See every shortcut', keys: ['F1'], title: 'One key shows the rest',
    body: 'You do not have to remember any of this. F1 shows every shortcut, and the way back to this page.',
    // A place in Settings, offered when the lesson is done.
    place: ['shortcuts', 'See them in Settings'],
    steps: [{ say: press('F1'), press: ['F1'], run(m) { m.over = 'f1'; return 'If you forget all others, keep this one.'; } }],
  },
};

// The lessons, in the page's order, each with its name for goodnet as id.
export function allLessons() {
  return ['address', 'find', 'reopen', 'find_all', 'sidebar', 'peek', 'guests', 'keys'].map((id) => ({ id, ...LESSONS[id] }));
}
