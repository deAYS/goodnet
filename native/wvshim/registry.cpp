// Default browser registration of goodnet in HKCU, and the read of the user's choice for http and https.
// The writes reach three places only, all under HKCU\Software: Classes\goodnetHTML,
// Clients\StartMenuInternet\goodnet and the goodnet value of RegisteredApplications. Every other key
// is refused, the user's choice keys included. The read touches only the choice keys for http and https:
// UserChoiceLatest\ProgId (Windows 11) and then UserChoice.
// The calls are synchronous and touch no WebView2 object, so they run on the UI thread.
#define WVSHIM_BUILD
#define NOMINMAX
#include "wvshim.h"

#include <windows.h>

#include <string>
#include <vector>

namespace {

// The registration root: Software in production, Software\<name> under a test root.
std::wstring g_base = L"Software";
bool g_test_root = false;

const wchar_t* const kWriteTrees[] = {L"Classes\\goodnetHTML", L"Clients\\StartMenuInternet\\goodnet"};

// Whether key is root or a key under it (a whole name, not a prefix of one).
bool under(const std::wstring& key, const std::wstring& root) {
    if (key == root) return true;
    return key.size() > root.size() && key.compare(0, root.size(), root) == 0 && key[root.size()] == L'\\';
}

bool writable_key(const std::wstring& key) {
    if (key.find(L"..") != std::wstring::npos) return false;
    for (const wchar_t* root : kWriteTrees) {
        if (under(key, root)) return true;
    }
    return false;
}

bool writable_value(const std::wstring& key, const std::wstring& name) {
    return key == L"RegisteredApplications" && name == L"goodnet";
}

// The keys a scheme's choice is read from, newest first; both keep the ProgId in a value named ProgId. False
// for any scheme but http and https.
bool user_choice_keys(const std::wstring& scheme, std::vector<std::wstring>& keys) {
    if (scheme != L"http" && scheme != L"https") return false;
    const std::wstring base = L"Microsoft\\Windows\\Shell\\Associations\\UrlAssociations\\" + scheme + L"\\";
    keys = {base + L"UserChoiceLatest\\ProgId", base + L"UserChoice"};
    return true;
}

// The full path of a key given relative to the registration root.
std::wstring full_path(const std::wstring& key) {
    return key.empty() ? g_base : g_base + L"\\" + key;
}

std::wstring text(const uint16_t* s) {
    return s ? std::wstring(reinterpret_cast<const wchar_t*>(s)) : std::wstring();
}

// Writes a REG_SZ value under key, creating the key when it is not there.
int32_t set_sz(const std::wstring& key, const std::wstring& name, const std::wstring& data) {
    HKEY hk = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, full_path(key).c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) != ERROR_SUCCESS) {
        return WV_REG_FAILED;
    }
    LONG r = RegSetValueExW(hk, name.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE*>(data.c_str()),
                            static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hk);
    return r == ERROR_SUCCESS ? WV_REG_OK : WV_REG_FAILED;
}

// Appends one line per REG_SZ value of key and of the keys under it, each "key TAB name TAB data LF".
void dump_key(HKEY hk, const std::wstring& rel, std::wstring& out) {
    for (DWORD i = 0;; ++i) {
        wchar_t name[512];
        BYTE data[8192];
        DWORD name_len = 512, type = 0, data_len = sizeof(data);
        if (RegEnumValueW(hk, i, name, &name_len, nullptr, &type, data, &data_len) != ERROR_SUCCESS) break;
        if (type != REG_SZ) continue;
        std::wstring value(reinterpret_cast<const wchar_t*>(data), data_len / sizeof(wchar_t));
        while (!value.empty() && value.back() == L'\0') value.pop_back();
        out += rel + L"\t" + std::wstring(name, name_len) + L"\t" + value + L"\n";
    }
    for (DWORD i = 0;; ++i) {
        wchar_t name[512];
        DWORD name_len = 512;
        if (RegEnumKeyExW(hk, i, name, &name_len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        std::wstring sub(name, name_len);
        HKEY child = nullptr;
        if (RegOpenKeyExW(hk, sub.c_str(), 0, KEY_READ, &child) != ERROR_SUCCESS) continue;
        dump_key(child, rel.empty() ? sub : rel + L"\\" + sub, out);
        RegCloseKey(child);
    }
}

}  // namespace

WV_API int32_t wv_reg_set(const uint16_t* key, const uint16_t* name, const uint16_t* data) {
    if (!key || !name || !data) return WV_REG_REFUSED;
    std::wstring k = text(key), n = text(name);
    if (!writable_key(k) && !writable_value(k, n)) return WV_REG_REFUSED;
    return set_sz(k, n, text(data));
}

WV_API int32_t wv_reg_remove_tree(const uint16_t* key) {
    if (!key) return WV_REG_REFUSED;
    std::wstring k = text(key);
    if (!writable_key(k)) return WV_REG_REFUSED;
    LONG r = RegDeleteTreeW(HKEY_CURRENT_USER, full_path(k).c_str());
    return (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) ? WV_REG_OK : WV_REG_FAILED;
}

WV_API int32_t wv_reg_remove_value(const uint16_t* key, const uint16_t* name) {
    if (!key || !name) return WV_REG_REFUSED;
    std::wstring k = text(key), n = text(name);
    if (!writable_value(k, n)) return WV_REG_REFUSED;
    HKEY hk = nullptr;
    LONG open = RegOpenKeyExW(HKEY_CURRENT_USER, full_path(k).c_str(), 0, KEY_SET_VALUE, &hk);
    if (open == ERROR_FILE_NOT_FOUND || open == ERROR_PATH_NOT_FOUND) return WV_REG_OK;
    if (open != ERROR_SUCCESS) return WV_REG_FAILED;
    LONG r = RegDeleteValueW(hk, n.c_str());
    RegCloseKey(hk);
    return (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) ? WV_REG_OK : WV_REG_FAILED;
}

// Reads the ProgId value of key into out; WV_REG_MISSING when the key or the value is not there.
int32_t read_progid(const std::wstring& key, uint16_t* out, size_t capacity, size_t* length) {
    DWORD bytes = 0;
    LONG r = RegGetValueW(HKEY_CURRENT_USER, full_path(key).c_str(), L"ProgId", RRF_RT_REG_SZ, nullptr, nullptr, &bytes);
    if (r == ERROR_FILE_NOT_FOUND || r == ERROR_PATH_NOT_FOUND) return WV_REG_MISSING;
    if (r != ERROR_SUCCESS) return WV_REG_FAILED;
    std::vector<wchar_t> buf(bytes / sizeof(wchar_t) + 1, L'\0');
    r = RegGetValueW(HKEY_CURRENT_USER, full_path(key).c_str(), L"ProgId", RRF_RT_REG_SZ, nullptr, buf.data(), &bytes);
    if (r != ERROR_SUCCESS) return WV_REG_FAILED;
    size_t units = wcsnlen(buf.data(), buf.size());
    if (units + 1 > capacity) return WV_REG_FAILED;
    for (size_t i = 0; i < units; ++i) out[i] = static_cast<uint16_t>(buf[i]);
    out[units] = 0;
    *length = units;
    return WV_REG_OK;
}

WV_API int32_t wv_reg_user_choice(const uint16_t* scheme, uint16_t* out, size_t capacity, size_t* length) {
    if (!scheme || !out || !length) return WV_REG_REFUSED;
    std::vector<std::wstring> keys;
    if (!user_choice_keys(text(scheme), keys)) return WV_REG_REFUSED;
    *length = 0;
    for (const std::wstring& key : keys) {
        int32_t r = read_progid(key, out, capacity, length);
        if (r != WV_REG_MISSING) return r;
    }
    return WV_REG_MISSING;
}

#ifdef WVSHIM_TEST
// Test roots are Software\goodnet-test-<name>; any other name is refused, and so is a drop with no test root.
WV_API int32_t wv_test_registry_root(const uint16_t* name) {
    std::wstring n = text(name);
    const std::wstring prefix = L"goodnet-test-";
    if (n.size() <= prefix.size() || n.compare(0, prefix.size(), prefix) != 0) return WV_REG_REFUSED;
    if (n.find_first_of(L"\\/:*?\"<>|.") != std::wstring::npos) return WV_REG_REFUSED;
    g_base = L"Software\\" + n;
    g_test_root = true;
    return WV_REG_OK;
}

WV_API int32_t wv_test_registry_drop(void) {
    if (!g_test_root) return WV_REG_REFUSED;
    LONG r = RegDeleteTreeW(HKEY_CURRENT_USER, g_base.c_str());
    g_base = L"Software";
    g_test_root = false;
    return (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) ? WV_REG_OK : WV_REG_FAILED;
}

WV_API int32_t wv_test_registry_write(const uint16_t* key, const uint16_t* name, const uint16_t* data) {
    if (!g_test_root || !key || !name || !data) return WV_REG_REFUSED;
    return set_sz(text(key), text(name), text(data));
}

WV_API int32_t wv_test_registry_dump(uint16_t* out, size_t capacity) {
    if (!g_test_root || !out) return -1;
    std::wstring lines;
    HKEY hk = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, g_base.c_str(), 0, KEY_READ, &hk) == ERROR_SUCCESS) {
        dump_key(hk, L"", lines);
        RegCloseKey(hk);
    }
    if (lines.size() + 1 > capacity) return -1;
    for (size_t i = 0; i < lines.size(); ++i) out[i] = static_cast<uint16_t>(lines[i]);
    out[lines.size()] = 0;
    return static_cast<int32_t>(lines.size());
}
#endif
