// The clock time of a moment in the local time zone, in 24 hours as HH:mm. Every page shows times
// with this helper, so none of them follows the locale's 12-hour form.
export function clockText(ms) {
  const d = new Date(ms);
  return `${String(d.getHours()).padStart(2, '0')}:${String(d.getMinutes()).padStart(2, '0')}`;
}
