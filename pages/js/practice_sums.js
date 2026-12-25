// The sums the drawn command bar answers: + - * / and brackets, with a point or a comma before the decimals.
export function sumOf(text) {
  const s = text.replace(/\s+/g, '').replace(/,/g, '.').replace(/[×x]/g, '*').replace(/÷/g, '/');
  if (!/^[\d.+\-*/()]+$/.test(s) || !/[\d)][+\-*/][\d(.+-]/.test(s)) return null;
  let at = 0;
  let good = true;

  function value() {
    if (s[at] === '-') {
      at++;
      return -value();
    }
    if (s[at] === '+') {
      at++;
      return value();
    }
    if (s[at] === '(') {
      at++;
      const v = sum();
      if (s[at] !== ')') good = false;
      at++;
      return v;
    }
    const m = /^(\d+\.?\d*|\.\d+)/.exec(s.slice(at));
    if (!m) {
      good = false;
      return 0;
    }
    at += m[0].length;
    return Number(m[0]);
  }

  function product() {
    let v = value();
    while (good && (s[at] === '*' || s[at] === '/')) {
      const times = s[at] === '*';
      at++;
      v = times ? v * value() : v / value();
    }
    return v;
  }

  function sum() {
    let v = product();
    while (good && (s[at] === '+' || s[at] === '-')) {
      const plus = s[at] === '+';
      at++;
      v = plus ? v + product() : v - product();
    }
    return v;
  }

  const v = sum();
  return good && at === s.length && Number.isFinite(v) ? Number(v.toFixed(6)) : null;
}
