// Read-only SQLite for the import: winsqlite3.dll, which Windows keeps in the system folder, loaded
// from there only. Every database is opened read-only, and the statements are the fixed ones below,
// chosen by number. The calls touch no WebView2 object and no file but the one they are given, so
// they run on any thread, as the CRX calls do.
#define WVSHIM_BUILD
#define NOMINMAX
#include "wvshim.h"
#include "sqlite_ro.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace sqlite_ro {

// The most UTF-16 units of a text field (cut, as the text statements always were), and of a blob field: the
// hex of at most 32 KB, which the favicon blob statement checks in SQL before it is read.
constexpr size_t kTextFieldMax = 1024;
constexpr size_t kBlobFieldMax = 65536;

bool statement(int32_t id, const char** sql, int* columns, bool* paged, size_t* cap) {
    *cap = kTextFieldMax;
    switch (id) {
        case WV_SQLRO_CHROMIUM_COUNTS:
            *sql = "SELECT (SELECT COUNT(*) FROM urls), (SELECT COUNT(*) FROM visits)";
            *columns = 2;
            *paged = false;
            return true;
        case WV_SQLRO_CHROMIUM_VISITS:
            *sql = "SELECT v.id, v.visit_time, u.url, u.title FROM visits AS v "
                   "JOIN urls AS u ON u.id = v.url WHERE v.id > ?1 ORDER BY v.id LIMIT ?2";
            *columns = 4;
            *paged = true;
            return true;
        case WV_SQLRO_CHROMIUM_VISITS_TYPED:
            *sql = "SELECT v.id, v.visit_time, u.url, u.title, v.transition FROM visits AS v "
                   "JOIN urls AS u ON u.id = v.url WHERE v.id > ?1 ORDER BY v.id LIMIT ?2";
            *columns = 5;
            *paged = true;
            return true;
        case WV_SQLRO_FIREFOX_COUNTS:
            *sql = "SELECT (SELECT COUNT(*) FROM moz_places), (SELECT COUNT(*) FROM moz_historyvisits)";
            *columns = 2;
            *paged = false;
            return true;
        case WV_SQLRO_FIREFOX_VISITS:
            *sql = "SELECT v.id, v.visit_date, p.url, p.title FROM moz_historyvisits AS v "
                   "JOIN moz_places AS p ON p.id = v.place_id WHERE v.id > ?1 ORDER BY v.id LIMIT ?2";
            *columns = 4;
            *paged = true;
            return true;
        case WV_SQLRO_FIREFOX_VISITS_TYPED:
            *sql = "SELECT v.id, v.visit_date, p.url, p.title, v.visit_type FROM moz_historyvisits AS v "
                   "JOIN moz_places AS p ON p.id = v.place_id WHERE v.id > ?1 ORDER BY v.id LIMIT ?2";
            *columns = 5;
            *paged = true;
            return true;
        case WV_SQLRO_FAVICON_MAPS:
            *sql = "SELECT m.rowid, m.page_url, m.icon_id FROM icon_mapping AS m "
                   "WHERE m.rowid > ?1 ORDER BY m.rowid LIMIT ?2";
            *columns = 3;
            *paged = true;
            return true;
        case WV_SQLRO_FAVICON_BITMAPS:
            *sql = "SELECT b.rowid, b.icon_id, b.width, b.height, length(b.image_data) FROM favicon_bitmaps AS b "
                   "JOIN favicons AS f ON f.id = b.icon_id WHERE b.rowid > ?1 ORDER BY b.rowid LIMIT ?2";
            *columns = 5;
            *paged = true;
            return true;
        case WV_SQLRO_FAVICON_BLOB:
            // One bitmap by its rowid, as hex; a bitmap over 32 KB gives no row.
            *sql = "SELECT hex(image_data) FROM favicon_bitmaps WHERE rowid = ?1 AND length(image_data) <= 32768 "
                   "LIMIT ?2";
            *columns = 1;
            *paged = true;
            *cap = kBlobFieldMax;
            return true;
        default:
            return false;
    }
}

}  // namespace sqlite_ro

namespace {

constexpr int kOk = 0;
constexpr int kRow = 100;
constexpr int kDone = 101;
constexpr int kTypeInteger = 1;
constexpr int kOpenReadOnly = 0x00000001;
constexpr int kOpenReadWrite = 0x00000002;
constexpr int kOpenCreate = 0x00000004;
constexpr int kOpenUri = 0x00000040;
constexpr int kDbConfigNoCheckpointOnClose = 1006;
constexpr int kProgressEvery = 10000;
constexpr int kMaxRows = 1000;
constexpr ULONGLONG kDeadlineMs = 15000;
constexpr wchar_t kDllName[] = L"\\winsqlite3.dll";

struct Api {
    int (*open_v2)(const char*, sqlite3**, int, const char*) = nullptr;
    int (*close_v2)(sqlite3*) = nullptr;
    int (*prepare_v2)(sqlite3*, const char*, int, sqlite3_stmt**, const char**) = nullptr;
    int (*step)(sqlite3_stmt*) = nullptr;
    int (*finalize)(sqlite3_stmt*) = nullptr;
    int (*bind_int64)(sqlite3_stmt*, int, long long) = nullptr;
    int (*column_type)(sqlite3_stmt*, int) = nullptr;
    long long (*column_int64)(sqlite3_stmt*, int) = nullptr;
    const void* (*column_text16)(sqlite3_stmt*, int) = nullptr;
    int (*column_bytes16)(sqlite3_stmt*, int) = nullptr;
    void (*progress_handler)(sqlite3*, int, int (*)(void*), void*) = nullptr;
    int (*exec)(sqlite3*, const char*, void*, void*, char**) = nullptr;
    int (*db_config)(sqlite3*, int, int, void*) = nullptr;
};

std::mutex g_mutex;
HMODULE g_module = nullptr;
bool g_tried = false;
bool g_override = false;
std::wstring g_dir;
Api g_api;

std::wstring Wide(const uint16_t* text) {
    return std::wstring(reinterpret_cast<const wchar_t*>(text));
}

std::string Utf8(const std::wstring& text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], n, nullptr, nullptr);
    return out;
}

// A file: URI of a path. Only the characters SQLite reads as URI syntax, and control characters, are
// escaped.
std::string FileUri(const std::wstring& path) {
    std::string out = "file:///";
    for (char c : Utf8(path)) {
        unsigned char u = static_cast<unsigned char>(c);
        if (c == '\\') {
            out += '/';
        } else if (c == '%' || c == '?' || c == '#' || u < 0x21) {
            char hex[4];
            snprintf(hex, sizeof hex, "%%%02X", u);
            out += hex;
        } else {
            out += c;
        }
    }
    return out;
}

template <typename Fn>
bool Resolve(HMODULE module, const char* name, Fn& out) {
    FARPROC p = GetProcAddress(module, name);
    if (!p) return false;
    out = reinterpret_cast<Fn>(p);
    return true;
}

// Loads the DLL and its functions once. Caller holds g_mutex. False when the DLL or one of the
// functions is missing; the next call tries again only after a test seam resets the loader.
bool LoadLocked() {
    if (g_module) return true;
    if (g_tried) return false;
    g_tried = true;
    std::wstring dir = g_dir;
    if (!g_override) {
        std::vector<wchar_t> system(MAX_PATH);
        UINT n = GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
        if (n == 0 || n >= system.size()) return false;
        dir.assign(system.data(), n);
    }
    std::wstring path = dir + kDllName;
    HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    Api api;
    bool ok = Resolve(module, "sqlite3_open_v2", api.open_v2) && Resolve(module, "sqlite3_close_v2", api.close_v2) &&
              Resolve(module, "sqlite3_prepare_v2", api.prepare_v2) && Resolve(module, "sqlite3_step", api.step) &&
              Resolve(module, "sqlite3_finalize", api.finalize) && Resolve(module, "sqlite3_bind_int64", api.bind_int64) &&
              Resolve(module, "sqlite3_column_type", api.column_type) && Resolve(module, "sqlite3_column_int64", api.column_int64) &&
              Resolve(module, "sqlite3_column_text16", api.column_text16) && Resolve(module, "sqlite3_column_bytes16", api.column_bytes16) &&
              Resolve(module, "sqlite3_progress_handler", api.progress_handler) && Resolve(module, "sqlite3_exec", api.exec) &&
              Resolve(module, "sqlite3_db_config", api.db_config);
    if (!ok) {
        FreeLibrary(module);
        return false;
    }
    g_module = module;
    g_api = api;
    return true;
}

bool Acquire(Api* api) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!LoadLocked()) return false;
    *api = g_api;
    return true;
}

// Opens path read-only. A database with no -wal or -journal beside it is opened immutable, which
// reads it without locks; otherwise, or when that open fails, it is opened as it is.
bool OpenRead(const Api& a, const std::wstring& path, sqlite3** db) {
    bool sidecar = GetFileAttributesW((path + L"-wal").c_str()) != INVALID_FILE_ATTRIBUTES ||
                   GetFileAttributesW((path + L"-journal").c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!sidecar) {
        std::string uri = FileUri(path) + "?mode=ro&immutable=1";
        if (a.open_v2(uri.c_str(), db, kOpenReadOnly | kOpenUri, nullptr) == kOk) return true;
        if (*db) a.close_v2(*db);
        *db = nullptr;
    }
    return a.open_v2(Utf8(path).c_str(), db, kOpenReadOnly, nullptr) == kOk;
}

int Interrupt(void* deadline) {
    return GetTickCount64() > *static_cast<ULONGLONG*>(deadline) ? 1 : 0;
}

// Appends one field, cut at cap units without splitting a surrogate pair, with control characters
// turned into spaces so they cannot end a field or a row.
void AppendText(std::wstring& text, const wchar_t* s, size_t units, size_t cap) {
    size_t take = units < cap ? units : cap;
    if (take < units && take > 0 && s[take - 1] >= 0xD800 && s[take - 1] <= 0xDBFF) --take;
    for (size_t i = 0; i < take; ++i) {
        wchar_t c = s[i];
        text.push_back(c < 0x20 ? L' ' : c);
    }
}

// Runs one statement and appends its rows to text. False on any error, including the deadline.
bool Collect(const Api& a, sqlite3* db, const char* sql, int columns, bool paged, size_t cap, long long after, int limit,
             std::wstring& text, int* rows) {
    sqlite3_stmt* st = nullptr;
    if (a.prepare_v2(db, sql, -1, &st, nullptr) != kOk || !st) return false;
    bool ok = true;
    if (paged) ok = a.bind_int64(st, 1, after) == kOk && a.bind_int64(st, 2, limit) == kOk;
    int rc = ok ? a.step(st) : -1;
    while (ok && rc == kRow) {
        for (int c = 0; c < columns; ++c) {
            if (c > 0) text.push_back(0x1F);
            if (a.column_type(st, c) == kTypeInteger) {
                text += std::to_wstring(a.column_int64(st, c));
                continue;
            }
            const wchar_t* s = static_cast<const wchar_t*>(a.column_text16(st, c));
            if (s) AppendText(text, s, static_cast<size_t>(a.column_bytes16(st, c)) / 2, cap);
        }
        text.push_back(0x1E);
        ++*rows;
        rc = a.step(st);
    }
    ok = ok && rc == kDone;
    a.finalize(st);
    return ok;
}

}  // namespace

int32_t wv_sqlite_read(const uint16_t* path, int32_t statement, int64_t after, int32_t limit,
                       uint16_t* out, size_t capacity, size_t* length, int32_t* rows, int32_t* result) {
    if (!path || !out || !length || !rows || !result) return E_INVALIDARG;
    *length = 0;
    *rows = 0;
    *result = WV_SQLRO_FAILED;
    const char* sql = nullptr;
    int columns = 0;
    bool paged = false;
    size_t cap = 0;
    if (!sqlite_ro::statement(statement, &sql, &columns, &paged, &cap)) return S_OK;
    Api a;
    if (!Acquire(&a)) {
        *result = WV_SQLRO_MISSING;
        return S_OK;
    }
    std::wstring file = Wide(path);
    if (file.empty()) return S_OK;
    int lim = limit < 1 ? 1 : (limit > kMaxRows ? kMaxRows : limit);
    long long from = after < 0 ? 0 : static_cast<long long>(after);
    ULONGLONG deadline = GetTickCount64() + kDeadlineMs;
    sqlite3* db = nullptr;
    if (!OpenRead(a, file, &db)) {
        if (db) a.close_v2(db);
        return S_OK;
    }
    a.progress_handler(db, kProgressEvery, Interrupt, &deadline);
    std::wstring text;
    int count = 0;
    bool ok = Collect(a, db, sql, columns, paged, cap, from, lim, text, &count);
    a.close_v2(db);
    if (!ok) return S_OK;
    if (text.size() > capacity) {
        *result = WV_SQLRO_TOO_BIG;
        return S_OK;
    }
    if (!text.empty()) memcpy(out, text.data(), text.size() * sizeof(wchar_t));
    *length = text.size();
    *rows = count;
    *result = WV_SQLRO_OK;
    return S_OK;
}

#ifdef WVSHIM_TEST
int32_t wv_test_sqlite_make(const uint16_t* path, const uint16_t* sql, int32_t wal) {
    if (!path || !sql) return E_INVALIDARG;
    Api a;
    if (!Acquire(&a)) return E_FAIL;
    sqlite3* db = nullptr;
    if (a.open_v2(Utf8(Wide(path)).c_str(), &db, kOpenReadWrite | kOpenCreate, nullptr) != kOk) {
        if (db) a.close_v2(db);
        return E_FAIL;
    }
    bool ok = true;
    if (wal) {
        a.db_config(db, kDbConfigNoCheckpointOnClose, 1, nullptr);
        ok = a.exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr) == kOk;
    }
    ok = ok && a.exec(db, Utf8(Wide(sql)).c_str(), nullptr, nullptr, nullptr) == kOk;
    a.close_v2(db);
    return ok ? S_OK : E_FAIL;
}

void wv_test_sqlite_dll_dir(const uint16_t* dir) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_module) FreeLibrary(g_module);
    g_module = nullptr;
    g_tried = false;
    g_override = dir != nullptr;
    g_dir = dir ? Wide(dir) : std::wstring();
}

int32_t wv_test_sqlite_loaded_path(uint16_t* out, int32_t capacity) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_module) return -1;
    std::vector<wchar_t> buf(32768);
    DWORD n = GetModuleFileNameW(g_module, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0 || static_cast<int32_t>(n) + 1 > capacity) return -1;
    memcpy(out, buf.data(), (n + 1) * sizeof(wchar_t));
    return static_cast<int32_t>(n);
}
#endif
