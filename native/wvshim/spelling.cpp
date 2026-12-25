// The words Windows' own spell checker offers for a misspelled one (wv_spelling). Nothing leaves the PC and
// nothing is written: the checker only looks the word up.
#define WVSHIM_BUILD
#include "wvshim.h"

#include <windows.h>
#include <spellcheck.h>
#include <wrl.h>

#include <algorithm>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

const size_t WORD_UNITS = 64;
const size_t LANGUAGES = 4;

void add_language(std::vector<std::wstring>& all, const std::wstring& name) {
    if (name.empty() || all.size() >= LANGUAGES || std::find(all.begin(), all.end(), name) != all.end()) return;
    all.push_back(name);
}

// The languages the user writes: the display languages of Windows in their order, then the keyboards'.
std::vector<std::wstring> languages() {
    std::vector<std::wstring> all;
    wchar_t names[512] = {};
    ULONG count = 0, room = 512;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names, &room)) {
        for (const wchar_t* p = names; *p; p += wcslen(p) + 1) add_language(all, p);
    }
    HKL keyboards[16];
    int n = GetKeyboardLayoutList(16, keyboards);
    for (int i = 0; i < n; i++) {
        wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
        LCID id = MAKELCID(LOWORD(reinterpret_cast<UINT_PTR>(keyboards[i])), SORT_DEFAULT);
        if (LCIDToLocaleName(id, name, LOCALE_NAME_MAX_LENGTH, 0) > 0) add_language(all, name);
    }
    return all;
}

// The spell checkers of those languages, made at the first call and kept, as making one reads its dictionary.
// The calling thread is always the window's.
const std::vector<ComPtr<ISpellChecker>>& checkers() {
    static std::vector<ComPtr<ISpellChecker>> all;
    static bool made = false;
    if (made) return all;
    made = true;
    ComPtr<ISpellCheckerFactory> factory;
    if (FAILED(CoCreateInstance(__uuidof(SpellCheckerFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)))) return all;
    for (const std::wstring& name : languages()) {
        BOOL known = FALSE;
        ComPtr<ISpellChecker> checker;
        if (FAILED(factory->IsSupported(name.c_str(), &known)) || !known) continue;
        if (SUCCEEDED(factory->CreateSpellChecker(name.c_str(), &checker)) && checker) all.push_back(checker);
    }
    return all;
}

// The words a checker offers for the word, best first; none when the word is right in its language.
std::vector<std::wstring> offers(ISpellChecker* checker, const std::wstring& word) {
    std::vector<std::wstring> found;
    ComPtr<IEnumSpellingError> errors;
    ComPtr<ISpellingError> first;
    if (FAILED(checker->Check(word.c_str(), &errors)) || !errors || errors->Next(&first) != S_OK) return found;
    ComPtr<IEnumString> list;
    if (FAILED(checker->Suggest(word.c_str(), &list)) || !list) return found;
    LPOLESTR s = nullptr;
    while (found.size() < 8 && list->Next(1, &s, nullptr) == S_OK && s) {
        if (word != s) found.push_back(s);
        CoTaskMemFree(s);
        s = nullptr;
    }
    return found;
}

std::wstring lower(std::wstring s) {
    CharLowerBuffW(&s[0], static_cast<DWORD>(s.size()));
    return s;
}

// How many letters are added, left out, changed or swapped with the next between two words.
size_t distance(const std::wstring& a, const std::wstring& b) {
    std::vector<std::vector<size_t>> d(a.size() + 1, std::vector<size_t>(b.size() + 1));
    for (size_t i = 0; i <= a.size(); i++) d[i][0] = i;
    for (size_t j = 0; j <= b.size(); j++) d[0][j] = j;
    for (size_t i = 1; i <= a.size(); i++) {
        for (size_t j = 1; j <= b.size(); j++) {
            size_t change = a[i - 1] == b[j - 1] ? 0 : 1;
            d[i][j] = (std::min)({d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + change});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) d[i][j] = (std::min)(d[i][j], d[i - 2][j - 2] + 1);
        }
    }
    return d[a.size()][b.size()];
}

struct Offer {
    std::wstring word, plain;
    size_t far_off;
    bool first_language;
};

}  // namespace

int32_t wv_spelling(const uint16_t* word, int32_t most, uint16_t* out, int32_t capacity) {
    if (!word || !out || capacity <= 0) return E_INVALIDARG;
    out[0] = 0;
    std::wstring text = reinterpret_cast<const wchar_t*>(word);
    if (text.empty() || text.size() > WORD_UNITS || most <= 0) return 0;
    std::vector<Offer> all;
    std::wstring small_text = lower(text);
    bool first = true;
    for (const ComPtr<ISpellChecker>& checker : checkers()) {
        for (const std::wstring& w : offers(checker.Get(), text)) {
            Offer o;
            o.word = w;
            o.plain = lower(w);
            o.first_language = first;
            if (std::any_of(all.begin(), all.end(), [&o](const Offer& x) { return x.plain == o.plain; })) continue;
            o.far_off = distance(small_text, o.plain);
            all.push_back(o);
        }
        first = false;
    }
    std::stable_sort(all.begin(), all.end(), [](const Offer& a, const Offer& b) { return a.far_off < b.far_off; });
    // Another language's word is only a guess at what was meant, so it has to be as near as the nearest.
    size_t nearest = all.empty() ? 0 : all[0].far_off;
    all.erase(std::remove_if(all.begin(), all.end(), [nearest](const Offer& o) { return !o.first_language && o.far_off > nearest; }), all.end());
    if (all.size() > static_cast<size_t>(most)) all.resize(static_cast<size_t>(most));
    std::wstring lines;
    for (const Offer& o : all) lines += lines.empty() ? o.word : L"\n" + o.word;
    if (lines.size() + 1 > static_cast<size_t>(capacity)) return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    memcpy(out, lines.c_str(), (lines.size() + 1) * sizeof(wchar_t));
    return static_cast<int32_t>(lines.size());
}
