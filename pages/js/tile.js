// The letter tile of a row without an icon, in a colour that depends on the text only.
// Leading spaces and invisible characters are skipped. The text of a row is never set as markup.
export function letterTile(text) {
  const el = document.createElement('span');
  el.className = `fav c${colourOf(text)}`;
  el.textContent = letterOf(text);
  el.setAttribute('aria-hidden', 'true');
  return el;
}

// A site's kept icon, only from a PNG data address; else the letter tile.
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

// An icon that hardly shows on the page gets a plate of the other tone, as in src/frame/site_icon.iyi.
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

// The page's background as [r, g, b].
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

// Shows escaped letters (%C5%9F) as the address box does, except ones that turn the text around.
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
