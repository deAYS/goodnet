// What the rows of the History and Bookmarks pages share: the tile before a site, and its address in readable letters.
//
// The letter tile of a row with no icon: the first letter of its text (a host without its www. part,
// or a bookmark's title or address), on a colour that is the same for the same text. Leading spaces and
// invisible characters are skipped, so the letter is one a reader can see; the text of a row is never
// set as HTML.
export function letterTile(text) {
  const el = document.createElement('span');
  el.className = `fav c${colourOf(text)}`;
  el.textContent = letterOf(text);
  el.setAttribute('aria-hidden', 'true');
  return el;
}

// The icon of a row whose site has a kept one: the 16 px image of its data address, which is taken
// only when it is a PNG data address; any other value gives the letter tile.
export function siteTile(text, src) {
  if (typeof src !== 'string' || !src.startsWith('data:image/png;base64,')) return letterTile(text);
  const img = document.createElement('img');
  img.className = 'fav';
  img.width = 16;
  img.height = 16;
  img.alt = '';
  img.addEventListener('load', () => plateWhenLost(img), { once: true });
  img.src = src;
  return img;
}

// A logo that hardly stands off the page (a black one on a dark page) gets a plate of the other tone, as the new
// tab's tiles do (src/frame/site_icon.iyi).
function plateWhenLost(img) {
  const ground = groundOf();
  const side = 16;
  const canvas = document.createElement('canvas');
  canvas.width = side;
  canvas.height = side;
  const g = canvas.getContext('2d', { willReadFrequently: true });
  g.drawImage(img, 0, 0, side, side);
  const px = g.getImageData(0, 0, side, side).data;
  let solid = 0;
  let off = 0;
  for (let i = 0; i < px.length; i += 4) {
    if (px[i + 3] < 128) continue;
    solid++;
    if (contrast([px[i], px[i + 1], px[i + 2]], ground) >= 1.6) off++;
  }
  if (solid > 0 && off < solid * 0.15) img.classList.add(luminance(ground) < 0.18 ? 'on-light' : 'on-dark');
}

// The colour the page is painted with, as [r, g, b].
function groundOf() {
  for (const el of [document.body, document.documentElement]) {
    const c = getComputedStyle(el).backgroundColor.match(/[\d.]+/g)?.map(Number);
    if (c && c.length >= 3 && c[3] !== 0) return c;
  }
  return matchMedia('(prefers-color-scheme: dark)').matches ? [0, 0, 0] : [255, 255, 255];
}

function luminance([r, g, b]) {
  const lin = (v) => (v <= 10 ? v / 255 / 12.92 : ((v / 255 + 0.055) / 1.055) ** 2.4);
  return lin(r) * 0.2126 + lin(g) * 0.7152 + lin(b) * 0.0722;
}

function contrast(a, b) {
  const x = luminance(a) + 0.05;
  const y = luminance(b) + 0.05;
  return x > y ? x / y : y / x;
}

// Letters outside ASCII are escaped in an address (%C5%9F for ş); a row shows them as the address box does: whole, and
// only those that do not turn the text around.
export function readable(text) {
  return text.replace(/(?:%[89a-f][0-9a-f])+/gi, (run) => {
    try {
      const letters = decodeURIComponent(run);
      return /^[\p{L}\p{N}]+$/u.test(letters) && !/[\p{Script=Hebrew}\p{Script=Arabic}\p{Script=Syriac}\p{Script=Thaana}\p{Script=Nko}]/u.test(letters) ? letters : run;
    } catch {
      return run;
    }
  });
}

function letterOf(text) {
  const visible = text.replace(/^[\s\p{Cc}\p{Cf}]+/u, '').replace(/^www\./i, '');
  const first = [...visible][0] ?? '';
  return first.toUpperCase() || '?';
}

function colourOf(text) {
  let sum = 0;
  for (let i = 0; i < text.length; i++) sum += text.charCodeAt(i);
  return sum % 6;
}
