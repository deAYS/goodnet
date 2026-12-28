// The form a search compares: lower case, no accents, every Turkish i as i. Same as wv_search_form in store.cpp.
export function searchForm(text) {
  return text.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toLowerCase().replaceAll('\u0131', 'i');
}
