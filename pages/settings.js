// The settings page. The rows come from the schema that settings.get answers, and every change goes
// through settings.set. The page keeps no copy of a value beyond its controls, and nothing it types
// in the search field is stored. Text is set with textContent only.
import { send } from './js/bridge.js';
import { node, button, choice, moveFocus, toggle } from './js/controls.js';
import { searchForm } from './js/search_form.js';
import { mountExtensions } from './js/extensions.js';
import { mountBlocker } from './js/blocker.js';
import { mountImport } from './js/import.js';
import { mountDefaultBrowser } from './js/default_browser.js';
import { mountUpdates } from './js/update.js';
import { mountCustomColour } from './js/custom_colour.js';
import { mountDownloadFolder } from './js/download_folder.js';
import { mountShortcuts } from './js/shortcuts.js';
import { mountSiteList } from './js/site_list.js';

const LABELS = {
  theme: { system: 'Follow Windows', light: 'Light', dark: 'Dark' },
  layout: { standard: 'Above', compact: 'One row', vertical: 'Sidebar' },
  tab_style: { soft: 'Soft', float: 'Float', pill: 'Pill', quiet: 'Quiet' },
  'tabs.roundness': { sharp: 'Sharp', soft: 'Soft', round: 'Round' },
  'tabs.density': { compact: 'Compact', normal: 'Normal', roomy: 'Roomy' },
  'tabs.close_button': { style: 'Same as the style', always: 'Always', hover: 'On hover', active: 'Active tab only' },
  'tabs.width': { fit: 'Fit', fixed: 'Fixed' },
  'tabs.shift_click': { peek: 'Peek', window: 'New window' },
  motion: { system: 'Follow Windows', full: 'Full', reduced: 'Reduced', off: 'Off' },
  font: { default: 'Default' },
  search_engine: { duckduckgo: 'DuckDuckGo', google: 'Google', bing: 'Bing', brave: 'Brave', startpage: 'Startpage', ecosia: 'Ecosia', custom: 'Custom' },
  keep_history: { '90d': '90 days', '1y': '1 year', forever: 'Forever', off: 'Off' },
  'tabs.unload': { smart: 'Smart', '15m': 'After 15 minutes', '30m': 'After 30 minutes', '1h': 'After 1 hour', '3h': 'After 3 hours', '12h': 'After 12 hours', never: 'Never' },
  sign_in_popups: { popup: 'Small window', tab: 'Tab' },
  'appearance.theme': { graphite: 'Graphite', midnight: 'Midnight', mocha: 'Mocha', fern: 'Fern', rose: 'Rosé', sand: 'Sand' },
  'appearance.accent': { goodnet: 'goodnet', green: 'Green', blue: 'Blue', teal: 'Teal', violet: 'Violet', pink: 'Pink', orange: 'Orange', amber: 'Amber', red: 'Red', windows: 'Windows', custom: 'Custom' },
  'appearance.material': { solid: 'Solid', mica: 'Mica', acrylic: 'Acrylic' },
  'appearance.page_frames': { auto: 'Automatic', full: 'Full', half: 'Half' },
  'new_tab.background': { globe: 'Globe', plain: 'Plain', gradient: 'Gradient', dunes: 'Dunes', fjord: 'Fjord', aurora: 'Aurora', moss: 'Moss', peony: 'Peony', ink: 'Ink', picture: 'Your picture' },
  'new_tab.shortcuts': { shown: 'Shown', hidden: 'Hidden' },
  'new_tab.shortcut_rows': { 1: 'One row', 2: 'Two rows' },
};
// The cards of a section, each a title and the settings in it, in the order they are drawn. A setting that no card
// names goes into the section's last card. A section that is not here is one card.
const CARDS = {
  Appearance: [
    ['Colours', ['theme', 'appearance.theme', 'appearance.accent', 'appearance.material', 'appearance.material_behind', 'appearance.site_toolbar']],
    ['Tabs', ['layout', 'tab_style', 'tabs.roundness', 'tabs.density', 'tabs.width', 'tabs.close_button', 'tabs.shift_click']],
    ['Toolbar', ['toolbar.home', 'toolbar.reload', 'toolbar.bookmarks', 'toolbar.downloads', 'toolbar.extensions', 'toolbar.command_bar']],
    ['Text and movement', ['font', 'ui_size', 'motion', 'appearance.opening', 'appearance.page_frames', 'pages.rest_covered', 'pip_on_switch']],
  ],
  Start: [
    ['', ['continue_where_left_off']],
    ['New tab', ['new_tab.background', 'new_tab.picture', 'new_tab.fade', 'new_tab.dim', 'new_tab.blur', 'new_tab.daily', 'new_tab.shortcuts', 'new_tab.shortcut_rows', 'new_tab.address_focus']],
  ],
};
// The name of a setting under its card's title, where its full name would say the title again.
const NAMES = {
  theme: 'Mode',
  'appearance.theme': 'Theme',
  'appearance.accent': 'Accent',
  'appearance.material_behind': 'Keep it behind other windows',
  layout: 'Where tabs go',
  tab_style: 'Style',
  'tabs.roundness': 'Corners',
  'tabs.density': 'Spacing',
  'tabs.width': 'Width',
  'toolbar.home': 'Home',
  'toolbar.reload': 'Reload',
  'toolbar.bookmarks': 'Bookmark star',
  'toolbar.downloads': 'Downloads',
  'toolbar.extensions': 'Puzzle button',
  'toolbar.command_bar': 'Command bar',
  ui_size: 'Text size',
  'new_tab.background': 'Background',
  'new_tab.picture': 'Your pictures',
  'new_tab.fade': 'Dim',
  'new_tab.dim': 'Dim',
  'new_tab.blur': 'Blur',
  'new_tab.daily': 'A new one every day',
  'new_tab.shortcuts': 'Shortcuts',
  'new_tab.shortcut_rows': 'Shortcut rows',
  'new_tab.address_focus': 'Start in the address box',
};
// The settings whose control says it all: their description shows only in a search, which may have found them by it.
const SELF_TOLD = ['theme', 'appearance.theme', 'appearance.accent', 'layout', 'tab_style', 'tabs.roundness', 'tabs.density',
  'tabs.close_button', 'toolbar.home', 'toolbar.reload', 'toolbar.extensions', 'toolbar.bookmarks', 'font', 'ui_size', 'motion',
  'new_tab.background', 'new_tab.fade', 'new_tab.dim', 'new_tab.blur', 'new_tab.shortcuts', 'new_tab.shortcut_rows', 'keep_history'];
// The row whose control is the "Choose picture" button, which asks the app for the file dialog.
const PICTURE = 'new_tab.picture';
// The row whose control clears what Rewind keeps.
const REWIND = 'rewind';
const REWIND_CLEARED = 'Cleared. Rewind begins anew.';
const REWIND_FAILED = 'It could not be cleared. Close goodnet and open it again, then try once more.';
// The settings that change the colours the Appearance section draws: after one of them the colours are read again.
const LOOK = ['theme', 'appearance.theme', 'appearance.accent'];
// The rows whose control is a grid of tiles or swatches, which takes the row's full width.
const LOOK_WIDE = ['appearance.theme', 'appearance.accent'];
// The colours of the Appearance section from settings.get: the families (frame, surface, text for the mode the
// windows show) and the accents (focus colour, brand colour). Set by build, and again after a change of look.
let appearance = null;
// The folder files go to now, from settings.get: its path and whether it is there.
let downloads = null;
// A line under a section's heading, for the section that holds data.
const SECTION_NOTES = {
  Privacy: 'Your history, bookmarks and saved passwords stay on this PC. History and bookmarks are not encrypted: anyone who can use your Windows account can read them. Microsoft Defender SmartScreen, a part of the page engine, checks the addresses you open and the files you download with Microsoft.',
};
// The section whose rows are drawn by js/extensions.js, not from the schema.
const EXTENSIONS = 'Extensions';
// The section that also holds the Block ads and trackers row, drawn by js/blocker.js.
const PRIVACY = 'Privacy';
// The section whose rows are drawn by js/import.js, and the section that also holds the Default browser row (js/default_browser.js).
const IMPORT = 'Import';
const START = 'Start';
// The section that lists the shortcuts, drawn by js/shortcuts.js.
const KEYBOARD = 'Keyboard';
// The section whose update row is drawn by js/update.js.
const ABOUT = 'About';
const UNITS = { ui_size: ' px', default_zoom: '%', 'new_tab.dim': '%', 'new_tab.fade': '%' };
const STEPS = { ui_size: 1, default_zoom: 10, 'new_tab.dim': 5, 'new_tab.fade': 5, 'new_tab.blur': 4 };
// The window material: the choices other than Solid need Windows 11 (the page is told by the app).
const MATERIAL = 'appearance.material';
const BACKGROUND = 'new_tab.background';
const FAINT = ['globe', 'gradient'];
const NO_WALL = [...FAINT, 'plain'];
// The rows that do something only with some values of another setting: they show with those, and in a search.
const SHOWS_WITH = {
  'new_tab.fade': [BACKGROUND, (b) => FAINT.includes(b)],
  'new_tab.dim': [BACKGROUND, (b) => !NO_WALL.includes(b)],
  'new_tab.blur': [BACKGROUND, (b) => !NO_WALL.includes(b)],
  'new_tab.daily': [BACKGROUND, (b) => !NO_WALL.includes(b)],
  'appearance.material_behind': [MATERIAL, (m) => m !== 'solid'],
  'tabs.keep_loaded': ['tabs.unload', (u) => u !== 'never'],
};
const NEXT_START = 'Applies at next start';
const NEEDS_WIN11 = 'Needs Windows 11';
const NO_TRANSPARENCY = 'Windows has transparency effects switched off, so Mica and Acrylic look like Solid.';
// The custom accent's colour, which the picker under the accent swatches sets.
const CUSTOM_COLOUR = 'appearance.accent_custom';
const RESTART = 'Restart goodnet to apply';
const NOT_HERE = 'Not available here yet.';
const NOT_SAVED = 'This change was not saved.';
// What the buttons of the picture row and the reset row say once they are done.
const PICTURE_ADDED = 'Added. The new tab shows it now.';
const PICTURE_REFUSED = { busy: 'Another file dialog is open. Close it first.' };
const PICTURE_NOT_NOW = 'A picture cannot be added now.';
const RESET_DONE = 'The settings are back to their defaults.';
// Pill's tabs are always capsules, so the corners setting does nothing there.
const PILL_CORNERS = 'No effect in the Pill style.';
// The sidebar's tabs have one look and fill its width, so these settings change nothing on them. (The Soft style still
// draws the idle address box without a fill, in every layout.)
const SIDEBAR = 'vertical';
const NOT_IN_SIDEBAR = ['tab_style', 'tabs.width'];
const SIDEBAR_NOTE = 'Has no effect on tabs in a sidebar.';
// The settings that the lines of other rows depend on.
const NOTED_BY = ['layout', 'tab_style'];
// The row that puts every setting back to its default: its button asks first.
const RESET = 'reset_settings';
// The choice of the search engine, and the row drawn by js/download_folder.js, whose value is empty for the usual folder.
const ENGINE = 'search_engine';
const FOLDER = 'downloads_folder';
const RESET_ASK = 'Put every setting back to its default? Your tabs, history and bookmarks stay.';

const $ = (id) => document.getElementById(id);
const field = $('q');
const hint = $('hint');
const ro = $('ro');
const empty = $('empty');
const emptyText = $('empty-text');
const navBox = $('sections');
const listBox = $('rows');
const scroller = listBox.closest('.smain');

const items = [];
const groups = [];
// The section the address names, and the one shown when the address names none.
const DEFAULT_SLUG = 'appearance';
// The address of a section that is part of another one now.
const MOVED = { 'sign-in-popups': 'privacy' };
let current = null;

// The section's name in the address: lower case, spaces as dashes (Sign-in popups is sign-in-popups).
function slugOf(name) {
  return name.toLowerCase().replaceAll(' ', '-');
}

function choiceLabel(key, choice) {
  const map = LABELS[key];
  return map && map[choice] !== undefined ? map[choice] : choice;
}

function clamp(s, v) {
  return Math.min(s.max, Math.max(s.min, v));
}

// A card of a section: its title, when it has one, and the box its rows go into.
function makeCard(box, title) {
  const card = { title: title ? node('h3', 'ctitle', title) : null, el: node('div', 'card') };
  if (card.title) box.append(card.title);
  box.append(card.el);
  return card;
}

// The settings of a section by the card they go into, in the cards' order.
function sortedIntoCards(name, rows) {
  const plan = (CARDS[name] ?? [['', []]]).map(([title, keys]) => ({ title, rows: keys.map((k) => rows.find((s) => s.key === k)).filter(Boolean) }));
  const named = plan.flatMap((c) => c.rows);
  plan.at(-1).rows.push(...rows.filter((s) => !named.includes(s)));
  return plan;
}

function build(data) {
  const readOnly = data.private_window === true;
  ro.hidden = !readOnly;
  appearance = data.appearance ?? null;
  downloads = data.downloads ?? null;
  for (const name of data.sections) {
    const link = node('button', 'ni', name);
    link.type = 'button';
    const box = node('section', 'group');
    box.dataset.section = name;
    const head = node('div', 'shead');
    head.append(node('h2', 'sgroup', name));
    box.append(head);
    if (SECTION_NOTES[name]) box.append(node('p', 'group-note', SECTION_NOTES[name]));
    const group = { name, slug: slugOf(name), button: link, box, cards: [], items: [], ext: null, blocker: null, imp: null, browser: null, upd: null, keys: null };
    if (name === EXTENSIONS) group.ext = mountExtensions(box, { readOnly, head, words: data.extension_words ?? [] });
    else if (name === IMPORT) group.imp = mountImport(box, { readOnly, head });
    else if (name === KEYBOARD) {
      group.keys = mountShortcuts(box, data.shortcuts ?? [], { readOnly, head });
      group.cards = group.keys.cards;
    }
    else {
      for (const part of sortedIntoCards(name, data.schema.filter((s) => s.section === name))) {
        const card = makeCard(box, part.title);
        // The rows that other scripts draw come first in the section.
        if (group.cards.length === 0) {
          if (name === PRIVACY) group.blocker = mountBlocker(card.el, { readOnly });
          if (name === START) group.browser = mountDefaultBrowser(card.el, { readOnly });
          if (name === ABOUT) group.upd = mountUpdates(card.el, { readOnly, state: data.update });
        }
        for (const s of part.rows) {
          const item = makeItem(s, data.values[s.key], readOnly, data.values);
          group.items.push(item);
          items.push(item);
          card.el.append(item.row);
        }
        group.cards.push(card);
      }
    }
    link.addEventListener('click', () => choose(group));
    navBox.append(link);
    listBox.append(box);
    groups.push(group);
  }
  paintLook();
}

function makeItem(s, value, readOnly, values) {
  const item = {
    s,
    label: NAMES[s.key] ?? s.name,
    value,
    changed: false,
    failed: false,
    said: '',
    visible: true,
    locked: s.later || s.by_card || (readOnly && s.private_read_only),
    haystack: searchForm([s.name, NAMES[s.key] ?? '', s.description, ...s.keywords, ...(s.choices ?? []).map((c) => choiceLabel(s.key, c))].join(' ')),
    row: node('div', 'srow'),
    name: node('div', 'sn'),
    desc: node('div', 'sd', s.description),
    note: node('div', 'snote'),
    ctl: node('div', 'ctl'),
  };
  item.name.textContent = item.label;
  item.row.dataset.key = s.key;
  item.note.setAttribute('aria-live', 'polite');
  if (LOOK_WIDE.includes(s.key) || s.kind === 'sites') item.row.classList.add('wide');
  const body = node('div', 'sbody');
  body.append(item.name, item.desc, item.note);
  item.row.append(body, item.ctl);
  buildControl(item, readOnly, values);
  show(item);
  refresh(item);
  return item;
}
function buildControl(item, readOnly, values) {
  const s = item.s;
  if (s.key === 'appearance.theme') {
    buildLooks(item);
  } else if (s.key === 'appearance.accent') {
    buildAccents(item);
  } else if (s.key === PICTURE) {
    buildPicture(item, readOnly);
  } else if (s.key === REWIND) {
    buildRewind(item, readOnly);
  } else if (s.key === FOLDER) {
    item.folder = mountDownloadFolder(item.ctl, item.desc, { readOnly, changed: refreshShown });
  } else if (s.key === RESET) {
    buildReset(item, readOnly);
  } else if (s.kind === 'choice') {
    const options = s.choices
      // An own search engine can be chosen once it was made, in the search engine card.
      .filter((c) => !(s.key === ENGINE && c === 'custom' && !values.custom_search && item.value !== 'custom'))
      .map((c) => ({ value: c, label: choiceLabel(s.key, c), off: s.key === MATERIAL && c !== 'solid' && appearance !== null && !appearance.material_supported }));
    item.choice = choice(s.name, options, (value) => commit(item, value));
    item.ctl.append(item.choice.el);
  } else if (s.kind === 'number') {
    const step = STEPS[s.key] || 1;
    item.minus = node('button', 'step', '−');
    item.minus.type = 'button';
    item.minus.setAttribute('aria-label', 'Decrease');
    item.shown = node('span', 'val');
    item.plus = node('button', 'step', '+');
    item.plus.type = 'button';
    item.plus.setAttribute('aria-label', 'Increase');
    item.reset = button('Reset', 'plain');
    item.minus.addEventListener('click', () => commit(item, clamp(s, item.value - step)));
    item.plus.addEventListener('click', () => commit(item, clamp(s, item.value + step)));
    item.reset.addEventListener('click', () => commit(item, s.default));
    const stepper = node('span', 'stp');
    stepper.append(item.minus, item.shown, item.plus);
    item.ctl.append(item.reset, stepper);
  } else if (s.kind === 'flag') {
    item.switch = toggle(s.name, (on) => commit(item, on));
    item.ctl.append(item.switch);
  } else if (s.kind === 'sites') {
    item.sites = mountSiteList(item.ctl, s.name, {
      keep: async (site, on) => {
        forgetSaid();
        const reply = await send('settings.keep_site', { site, on });
        item.failed = !reply.ok;
        if (reply.ok) item.value = reply.data.value;
        show(item);
        return reply.ok;
      },
      changed: () => refresh(item),
    });
  } else if (s.kind === 'text') {
    item.input = node('input', 'text');
    item.input.type = 'text';
    item.input.setAttribute('aria-label', s.name);
    item.input.addEventListener('change', () => commit(item, item.input.value));
    item.ctl.append(item.input);
  }
}

// What the button of a row said is over once another setting is changed or a button is used again.
function forgetSaid() {
  for (const item of items) {
    if (!item.said) continue;
    item.said = '';
    refresh(item);
  }
}

// The new tab picture row: one button. The app opens the file dialog, copies the picture and sets the background; its
// answer comes when the dialog is closed.
function buildPicture(item, readOnly) {
  item.pick = button('Add a picture');
  item.pick.disabled = readOnly;
  item.pick.addEventListener('click', async () => {
    forgetSaid();
    const reply = await send('settings.choose_picture', {});
    if (!reply.ok) item.said = PICTURE_REFUSED[reply.code] ?? PICTURE_NOT_NOW;
    else if (reply.data.added) item.said = PICTURE_ADDED;
    refresh(item);
    if (reply.ok) await refreshShown();
  });
  item.ctl.append(item.pick);
}

// The Rewind row: one button, whose answer comes once the file is written anew.
function buildRewind(item, readOnly) {
  item.pick = button('Clear');
  item.pick.disabled = readOnly;
  item.pick.setAttribute('aria-label', 'Clear Rewind');
  item.pick.addEventListener('click', async () => {
    forgetSaid();
    const reply = await send('settings.clear_rewind', {});
    item.said = reply.ok ? REWIND_CLEARED : REWIND_FAILED;
    refresh(item);
  });
  item.ctl.append(item.pick);
}

// The reset row: one button, which asks first. Reset puts every setting back to its default, and the values are read
// again; Cancel changes nothing.
function buildReset(item, readOnly) {
  item.open = button('Reset settings…');
  item.open.disabled = readOnly;
  item.ask = node('div', 'reset-ask');
  item.ask.hidden = true;
  item.ask.append(node('span', null, RESET_ASK));
  const yes = button('Reset', 'primary');
  const no = button('Cancel');
  item.ask.append(yes, no);
  const close = () => {
    item.ask.hidden = true;
    item.open.hidden = false;
  };
  item.ask.addEventListener('keydown', (e) => {
    if (e.key !== 'Escape') return;
    close();
    item.open.focus();
  });
  item.open.addEventListener('click', () => {
    forgetSaid();
    item.open.hidden = true;
    item.ask.hidden = false;
    no.focus();
  });
  no.addEventListener('click', () => {
    close();
    item.open.focus();
  });
  yes.addEventListener('click', async () => {
    const reply = await send('settings.reset', {});
    close();
    item.open.focus();
    item.failed = !reply.ok;
    item.said = reply.ok ? RESET_DONE : '';
    refresh(item);
    if (reply.ok) {
      await refreshShown();
      await refreshLook();
    }
  });
  item.ctl.append(item.open);
  // The question sits under the row's description, as the other rows' lines do, not beside its control.
  item.note.after(item.ask);
}

// The colour theme row: one tile per family, drawn in the family's colours, with its name under it.
function buildLooks(item) {
  item.grid = node('div', 'looks');
  item.grid.setAttribute('role', 'radiogroup');
  item.grid.setAttribute('aria-label', item.s.name);
  item.looks = item.s.choices.map((key) => {
    const button = node('button', 'look');
    button.type = 'button';
    button.setAttribute('role', 'radio');
    const pane = node('span', 'lpane');
    const sheet = node('span', 'lsheet');
    const lines = [node('span', 'lline'), node('span', 'lline s'), node('span', 'ldot')];
    sheet.append(...lines);
    pane.append(sheet);
    button.append(pane, node('span', 'lname', choiceLabel(item.s.key, key)));
    button.addEventListener('click', () => commit(item, key));
    item.grid.append(button);
    return { key, button, pane, sheet, lines };
  });
  item.grid.addEventListener('keydown', (e) => moveFocus(e, item.looks.map((l) => l.button)));
  item.ctl.append(item.grid);
}

// The accent row: a round swatch per accent with its name as the accessible name and as the tooltip.
function buildAccents(item) {
  item.grid = node('div', 'swatches');
  item.grid.setAttribute('role', 'radiogroup');
  item.grid.setAttribute('aria-label', item.s.name);
  item.dots = item.s.choices.map((key) => {
    const name = choiceLabel(item.s.key, key);
    const button = node('button', 'dot');
    button.type = 'button';
    button.setAttribute('role', 'radio');
    button.setAttribute('aria-label', name);
    button.title = name;
    button.addEventListener('click', () => commit(item, key));
    item.grid.append(button);
    return { key, button };
  });
  item.grid.addEventListener('keydown', (e) => moveFocus(e, item.dots.map((d) => d.button)));
  item.ctl.append(item.grid);
  // The custom colour's picker opens under the swatches while Custom is chosen; a drag previews on the Custom swatch.
  item.custom = mountCustomColour(item.ctl, {
    save: saveCustom,
    preview: (hex) => {
      const dot = item.dots.find((d) => d.key === 'custom');
      if (dot) dot.button.style.background = customDot(hex);
    },
    motion: fadeMs,
  });
}

// The Custom swatch: its colour in a ring of every hue, so it does not look like one more ready colour.
function customDot(hex) {
  return `radial-gradient(circle, ${hex} 58%, transparent 61%), conic-gradient(#f00, #ff0, #0f0, #0ff, #00f, #f0f, #f00)`;
}

// Saves the custom accent's colour. The app repaints the windows, so the colours are read again.
async function saveCustom(hex) {
  const reply = await send('settings.set', { name: CUSTOM_COLOUR, value: hex });
  if (reply.ok) await refreshLook();
  return reply.ok;
}

// Paints the tiles and swatches from the colours. The page's own colours come from goodnet (the palette).
function paintLook() {
  if (!appearance) return;
  for (const item of items) {
    if (item.looks) {
      for (const look of item.looks) {
        const f = appearance.families.find((x) => x.key === look.key);
        if (!f) continue;
        look.pane.style.background = f.frame;
        look.sheet.style.background = f.surface;
        for (const line of look.lines.slice(0, 2)) line.style.background = f.text;
      }
    }
    if (item.dots) {
      for (const dot of item.dots) {
        const a = appearance.accents.find((x) => x.key === dot.key);
        if (!a) continue;
        if (dot.key === 'custom') dot.button.style.background = customDot(a.colour);
        else dot.button.style.background = a.brand === a.colour ? a.colour : `linear-gradient(135deg, ${a.colour} 50%, ${a.brand} 50%)`;
      }
    }
    if (item.custom && appearance.custom) item.custom.update(appearance.custom);
  }
}

// Reads the values again: the app may change one while the page is open (a picture chosen in its dialog sets the
// new tab's background).
async function refreshShown() {
  const reply = await send('settings.get', {});
  if (!reply.ok) return;
  downloads = reply.data.downloads ?? null;
  for (const item of items) {
    if (item.s.key in reply.data.values && !item.s.by_card) {
      item.value = reply.data.values[item.s.key];
      show(item);
    }
  }
  items.forEach((item) => refresh(item));
  filter();
}

// Reads the colours again, after a change of look or of the system's mode.
async function refreshLook() {
  const reply = await send('settings.get', {});
  if (!reply.ok || !reply.data.appearance) return;
  appearance = reply.data.appearance;
  paintLook();
}

// Draws a row's controls from its value.
function show(item) {
  const s = item.s;
  const off = item.locked;
  if (item.choice) {
    item.choice.show(String(item.value));
    item.choice.disable(off);
  }
  for (const look of [...(item.looks ?? []), ...(item.dots ?? [])]) {
    const on = look.key === item.value;
    look.button.setAttribute('aria-checked', on ? 'true' : 'false');
    look.button.tabIndex = on ? 0 : -1;
    look.button.disabled = off;
  }
  if (item.custom) item.custom.setOpen(item.value === 'custom');
  if (item.folder) item.folder.show(downloads, item.value !== '');
  if (item.shown) {
    item.shown.textContent = `${item.value}${UNITS[s.key] || ''}`;
    item.minus.disabled = off || item.value <= s.min;
    item.plus.disabled = off || item.value >= s.max;
    item.reset.hidden = off || item.value === s.default;
  }
  if (item.switch) {
    item.switch.setAttribute('aria-checked', item.value ? 'true' : 'false');
    item.switch.disabled = off;
  }
  if (item.sites) item.sites.show(item.value, off);
  if (item.input) {
    item.input.value = item.value;
    item.input.disabled = off;
  }
}

// Why a tab setting does nothing with the other tab settings as they are now, or ''. The sidebar's tabs are not
// capsules in the Pill style, so the corners count there.
function idleNote(key) {
  const now = (k) => items.find((i) => i.s.key === k)?.value;
  if (now('layout') === SIDEBAR) return NOT_IN_SIDEBAR.includes(key) ? SIDEBAR_NOTE : '';
  return key === 'tabs.roundness' && now('tab_style') === 'pill' ? PILL_CORNERS : '';
}

// The line under a row's name: whether it applies at the next start, or that it is not here yet.
function refresh(item) {
  const s = item.s;
  let text = '';
  if (item.failed) text = NOT_SAVED;
  else if (item.said) text = item.said;
  else if (item.folder) text = item.folder.line();
  else if (item.sites) text = item.sites.line();
  else if (s.kind === 'object') text = '';
  else if (s.later || s.by_card) text = NOT_HERE;
  else if (s.apply === 'next') text = item.changed ? RESTART : NEXT_START;
  if (s.key === MATERIAL && appearance && !appearance.material_supported) text = text ? `${NEEDS_WIN11}. ${text}` : NEEDS_WIN11;
  else if (s.key === MATERIAL && appearance && appearance.transparency === false) text = [text, NO_TRANSPARENCY].filter(Boolean).join(' ');
  const line = [text, idleNote(s.key)].filter(Boolean).join(' ');
  // Written only when it changes: a line written again is read out again.
  if (item.note.textContent !== line) item.note.textContent = line;
}

async function commit(item, value) {
  forgetSaid();
  const reply = await send('settings.set', { name: item.s.key, value });
  item.failed = !reply.ok;
  if (reply.ok) {
    item.value = reply.data.value;
    item.changed = true;
  }
  show(item);
  refresh(item);
  if (reply.ok && NOTED_BY.includes(item.s.key)) items.forEach((other) => refresh(other));
  if (reply.ok && Object.values(SHOWS_WITH).some(([key]) => key === item.s.key)) {
    filter();
    // A background chosen here ends the daily change, so its switch is read again.
    await refreshShown();
  }
  if (reply.ok && LOOK.includes(item.s.key)) await refreshLook();
}

function words(text) {
  return searchForm(text).trim().split(/\s+/).filter(Boolean);
}

// Marks the words of the search in a text, with the text kept as text nodes and marks.
function paintText(el, text, ws) {
  el.replaceChildren();
  const lower = searchForm(text);
  const ranges = [];
  if (lower.length === text.length) {
    for (const w of ws) {
      let i = lower.indexOf(w);
      while (i !== -1) {
        ranges.push([i, i + w.length]);
        i = lower.indexOf(w, i + w.length);
      }
    }
  }
  ranges.sort((a, b) => a[0] - b[0]);
  let at = 0;
  for (const [from, to] of ranges) {
    if (from < at) continue;
    if (from > at) el.append(text.slice(at, from));
    el.append(node('mark', null, text.slice(from, to)));
    at = to;
  }
  if (at < text.length) el.append(text.slice(at));
}

function filter() {
  const typed = field.value.trim();
  const ws = words(typed);
  const searching = ws.length > 0;
  let matches = 0;
  const fits = ([key, fn]) => fn(items.find((i) => i.s.key === key)?.value);
  for (const item of items) {
    const rule = SHOWS_WITH[item.s.key];
    const ok = ws.every((w) => item.haystack.includes(w)) && (searching || !rule || fits(rule));
    item.visible = ok;
    item.row.hidden = !ok;
    if (ok) matches++;
    item.desc.hidden = !searching && SELF_TOLD.includes(item.s.key);
    paintText(item.name, item.label, ws);
    paintText(item.desc, item.s.description, ws);
  }
  let dimmed = 0;
  let sections = 0;
  for (const g of groups) {
    const extra = g.blocker && g.blocker.filter(ws) ? 1 : 0;
    const browser = g.browser && g.browser.filter(ws) ? 1 : 0;
    if (extra) sections++;
    if (browser) sections++;
    let n;
    if (g.ext) n = g.ext.matches(ws) ? 1 : 0;
    else if (g.imp) n = g.imp.matches(ws) ? 1 : 0;
    else if (g.keys) n = g.keys.filter(ws);
    else n = g.items.filter((i) => i.visible).length + extra + browser;
    if ((g.ext || g.imp || g.keys) && n) sections++;
    for (const card of g.cards) {
      const none = [...card.el.children].every((row) => row.hidden);
      card.el.hidden = none;
      if (card.title) card.title.hidden = none;
    }
    // While the search holds text, every section with a match shows; otherwise only the chosen one.
    g.box.hidden = searching ? n === 0 : g !== current;
    g.button.classList.toggle('on', !searching && g === current);
    const none = searching && n === 0;
    g.button.classList.toggle('dim', none);
    if (none) dimmed++;
  }
  const total = matches + sections;
  if (ws.length === 0 || total > 0) {
    empty.hidden = true;
  } else {
    empty.hidden = false;
    emptyText.textContent = `No setting matches "${typed}".`;
  }
  if (ws.length === 0 || total === 0) {
    hint.textContent = '';
  } else {
    const count = total === 1 ? '1 setting matches' : `${total} settings match`;
    hint.textContent = `${count} "${typed}".${dimmed ? ' Other sections have no match.' : ''}`;
  }
}

// The section the address names: the name after the first slash, with one slash at the end allowed.
// Any other path (no name, a capital, more parts) is Appearance.
function sectionAt(pathname) {
  const path = pathname.endsWith('/') ? pathname.slice(0, -1) : pathname;
  const slug = MOVED[path.slice(1)] ?? path.slice(1);
  return groups.find((g) => g.slug === slug) || groups.find((g) => g.slug === DEFAULT_SLUG);
}

// Shows one section and puts its name in the address. The entry is replaced, so Back leaves Settings.
// Choosing a section ends the search, which shows the matches from every section.
function choose(group) {
  current = group;
  if (group.upd) group.upd.refresh();
  field.value = '';
  history.replaceState(history.state, '', `/${group.slug}`);
  scroller.scrollTop = 0;
  if (group.imp) group.imp.shown();
  filter();
  // In the narrow layout the links are a row that scrolls: the chosen one is brought into it.
  group.button.scrollIntoView({ block: 'nearest', inline: 'nearest' });
  fadeNav();
  const ms = fadeMs();
  if (ms > 0) listBox.animate([{ opacity: 0 }, { opacity: 1 }], { duration: ms, easing: 'ease-out' });
}

// The section fade follows the animation level goodnet gives its pages: Reduced is shorter, Off is none.
function fadeMs() {
  const level = document.documentElement.dataset.motion;
  if (level === 'off') return 0;
  return level === 'reduced' ? 90 : 180;
}

// The section links are a row with no bar in the narrow layout. A wheel turns its vertical movement
// sideways, a mouse drag scrolls it (a press that moves is not a click), and the edges fade while
// there is more to see. The wide layout's column does not overflow, so none of this applies there.
function navOverflows() {
  return navBox.scrollWidth > navBox.clientWidth + 1;
}

function fadeNav() {
  const over = navOverflows();
  navBox.classList.toggle('fade-start', over && navBox.scrollLeft > 1);
  navBox.classList.toggle('fade-end', over && navBox.scrollLeft < navBox.scrollWidth - navBox.clientWidth - 1);
}

navBox.addEventListener('wheel', (e) => {
  if (!navOverflows() || Math.abs(e.deltaY) <= Math.abs(e.deltaX)) return;
  e.preventDefault();
  navBox.scrollLeft += e.deltaY * (e.deltaMode === 1 ? 16 : 1);
  fadeNav();
}, { passive: false });

let navDrag = null;
let navMoved = false;
navBox.addEventListener('pointerdown', (e) => {
  navMoved = false;
  if (e.pointerType !== 'mouse' || e.button !== 0 || !navOverflows()) return;
  navDrag = { x: e.clientX, left: navBox.scrollLeft };
});
window.addEventListener('pointermove', (e) => {
  if (!navDrag) return;
  const dx = e.clientX - navDrag.x;
  if (!navMoved && Math.abs(dx) < 4) return;
  navMoved = true;
  navBox.scrollLeft = navDrag.left - dx;
  fadeNav();
});
window.addEventListener('pointerup', () => {
  navDrag = null;
});
navBox.addEventListener('click', (e) => {
  if (!navMoved) return;
  e.preventDefault();
  e.stopPropagation();
}, true);
navBox.addEventListener('scroll', fadeNav, { passive: true });
window.addEventListener('resize', () => {
  current?.button.scrollIntoView({ block: 'nearest', inline: 'nearest' });
  fadeNav();
});

field.addEventListener('input', filter);
field.addEventListener('keydown', (e) => {
  if (e.key === 'Escape' && field.value) {
    e.preventDefault();
    field.value = '';
    filter();
  }
});
$('clear').addEventListener('click', () => {
  field.value = '';
  filter();
  field.focus();
});

async function start() {
  const reply = await send('settings.get', {});
  if (!reply.ok) {
    hint.textContent = 'Settings could not be read.';
    return;
  }
  build(reply.data);
  choose(sectionAt(location.pathname));
  fadeNav();
  // The system's mode can change while the page is open, and the tiles show the mode the windows show.
  matchMedia('(prefers-color-scheme: dark)').addEventListener('change', refreshLook);
  // The picture dialog answers after the page has its reply: the values are read again when the page has focus.
  window.addEventListener('focus', refreshShown);
}

start();
