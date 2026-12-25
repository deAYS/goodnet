// The row of a list of sites: each site with a cross that takes it off, and a field that puts one on. The app keeps the
// list; every line is written with textContent.
import { node, button, glyph } from './controls.js';

const CROSS = 'M2.5 2.5l5 5m0-5-5 5';
const ADD = 'Add a site';
const EXAMPLE = 'example.com';
const NO_SITE = 'That is not the address of a site. Write it like example.com.';

// What a person writes or pastes for a site, as the app keeps it: only the host, without "www."; '' when there is none.
function siteOf(text) {
  const plain = text.trim().replace(/^[a-z][a-z0-9+.-]*:\/\//i, '');
  if (plain === '' || /\s/.test(plain)) return '';
  try {
    // A web address of any scheme is read alike; this one has letters of other scripts as the network writes them.
    const host = new URL(`ws://${plain}`).hostname.replace(/^www\./, '').replace(/\.$/, '');
    return host.includes('.') || host.startsWith('[') || host === 'localhost' ? host : '';
  } catch {
    return '';
  }
}

// Mounts the row in ctl. name is what the list is called; keep(site, on) puts a site on it or takes it off, and resolves
// to whether that was saved; changed() follows, for the line under the row. Returns show(list, off), and line().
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
    // The focus goes to the site that took this one's place, or to the field after the last.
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
