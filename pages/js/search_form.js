// A text in the form in which a search compares: lower case, without the marks of the letters, and every Turkish i as i.
// The history and bookmarks searches compare in the same form (wv_search_form in native/wvshim/store.cpp).
export function searchForm(text) {
  return text.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase().replaceAll('\u0131', 'i');
}
