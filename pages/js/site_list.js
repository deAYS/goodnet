// A row with a list of sites, which the app keeps. Text is set with textContent only.
import { node, button, glyph } from './controls.js';

const CROSS = 'M2.5 2.5l5 5m0-5-5 5';
const ADD = 'Add a site';
const EXAMPLE = 'example.com';
const NO_SITE = 'That is not the address of a site. Write it like example.com.';

// The host of what a person types or pastes, without www., as the app keeps it; '' for none.
function siteOf(text) {
  const plain = text.trim().replace(/^[a-z][a-z0-9+.-]*:\/\//i, '');
  if (plain === '' || /\s/.test(plain)) return '';
  try {
    // Any scheme will do; the parser turns other scripts into the letters the network uses.
    const host = new URL(`ws://${plain}`).hostname.replace(/^www\./, '').replace(/\.$/, '');
    return host.includes('.') || host.startsWith('[') || host === 'localhost' ? host : '';
  } catch {
    return '';
  }
}

// keep(site, on) adds or removes a site and resolves to whether that was saved; changed() follows.
// Returns show(list, off) and line() for the note.
export function mountSiteList(ctl, name, { keep, changed }) {
  const list = node('ul', 'sites');
  list.setAttribute('aria-label', name);
  const field = node('input', 'text');
  field.type = 'text';
  field.placeholder = EXAMPLE;
  field.spellcheck = false;
  field.setAttribute('aria-label', ADD);
  const add = button('Add', '', put);
  const foot = node('div', 'site-add');
  foot.append(field, add);
  ctl.append(list, foot);
  let sites = [];
  let off = false;
  let said = '';

  async function put() {
    const site = siteOf(field.value);
    if (field.value.trim() === '') {
      field.focus();
      return;
    }
    said = '';
    if (site === '') said = NO_SITE;
    else if (sites.includes(site)) said = `${site} is on the list.`;
    else if (await keep(site, true)) field.value = '';
    changed();
    field.focus();
  }

  async function take(site, at) {
    said = '';
    await keep(site, false);
    changed();
    // The focus goes to the site that took its place, or to the field after the last.
    (list.children[Math.min(at, list.children.length - 1)]?.querySelector('button') ?? field).focus();
  }

  field.addEventListener('keydown', (e) => {
    if (e.key !== 'Enter') return;
    e.preventDefault();
    put();
  });
  field.addEventListener('input', () => {
    add.disabled = off || field.value.trim() === '';
    if (said === '') return;
    said = '';
    changed();
  });

  function show(value, locked) {
    sites = Array.isArray(value) ? value : [];
    off = locked;
    list.replaceChildren(...sites.map((site, at) => {
      const row = node('li', 'site');
      const cross = node('button', 'cross');
      cross.type = 'button';
      cross.disabled = off;
      cross.setAttribute('aria-label', `Remove ${site}`);
      cross.append(glyph(CROSS, 10, 10));
      cross.addEventListener('click', () => take(site, at));
      const text = node('span', null, site);
      text.title = site;
      row.append(text, cross);
      return row;
    }));
    list.hidden = sites.length === 0;
    field.disabled = off;
    add.disabled = off || field.value.trim() === '';
  }

  return { show, line: () => said };
}
