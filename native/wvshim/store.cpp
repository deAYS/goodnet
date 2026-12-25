// The history log: one append-only file, history.log, owned by one worker thread, with the
// indexes in memory (see wvshim.h for the calls and the events).
//
// File: a header of 16 bytes (GNLOG001, version u32, crc32c of the first 12 bytes), then
// records: u32 payload length, u8 type, payload, u32 crc32c(type + payload), little endian.
//   1 URL      id, visits, typed, last visit (s), host, address, title (each u16 length + UTF-8).
//              The first record of an id makes the address; a later one only changes its title.
//   2 VISIT    address id, time (s), transition, source, from address id (0 for none).
//   3 VISIT0   the same bytes, written by compaction; the counters of the URL record stand.
//   4 DOWNLOAD id, then the row; the last record of an id wins. A row starts with the time the
//              download began, as i64 ms (the rest is the caller's).
//   5 REMOVE   address id: replay drops the address and its visits.
//   6 IMPORT   a VISIT (its 14 bytes, source 2), then the 16-byte import key and the source label
//              (u16 length + UTF-8). Format 2 only. Counted as a visit, and its key is kept.
//   7 IMPORT0  the same bytes, written by compaction; the counters of the URL record stand.
//
// Memory: each address is one 40-byte row. Its text is in one UTF-8 arena: the address, the
// title, then both lowercased when that changes them. The two prefix indexes are flat: sorted
// keys that are spans of the arena, and for each key a run of row ids. The rows and the arena
// are address space reserved once and committed as they fill, so they never move, and another
// thread may read what is already in them while the worker adds more.
//
// Groups (one rule list; the suggestion ranker follows it): the typed text and the address and
// title are lowercased first. 2: the text, without a leading http:// or https:// (which must
// be the address's scheme) and without a leading www., is a prefix of the address's host (with
// its port, without its www.), or the text itself is a prefix of the host with its www.
// 3: the text starts at a word start in the title (words are runs of letters and digits) or in
// the address after its scheme (words end at / . ? & = - _). 4: the text is anywhere in the
// address, from 3 characters. Rows sort by group, frecency, then the lower id.

#define WVSHIM_BUILD
#define NOMINMAX
#include "wvshim.h"
#include "store.h"

#include <windows.h>
#include <aclapi.h>
#include <bcrypt.h>
#include <nmmintrin.h>
#include <psapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifndef PF_SSE4_2_INSTRUCTIONS_AVAILABLE
#define PF_SSE4_2_INSTRUCTIONS_AVAILABLE 38
#endif

namespace {

using Bytes = std::vector<uint8_t>;

const char MAGIC[8] = {'G', 'N', 'L', 'O', 'G', '0', '0', '1'};
// Format 2 adds the IMPORT records. Format 1 logs still open; a compaction writes format 2.
const uint32_t FORMAT_VERSION = 2;
const uint32_t FORMAT_VERSION_1 = 1;
const size_t IMPORT_KEY_BYTES = 16;
const size_t IMPORT_LABEL_UNITS = 128;
const size_t IMPORT_TEXT_UNITS = 256;
const size_t HEADER_SIZE = 16;
const uint32_t MAX_RECORD = 16u << 20;
const size_t MAX_URL_BYTES = 8192;
const size_t MAX_TITLE_UNITS = 512;
const double HALF_LIFE_SEC = 30.0 * 86400.0;
const uint32_t SCORE_DAYS = 90;
// The host has not said how long history is kept: nothing goes for its age.
const int32_t KEEP_UNTOLD = -1;
const int64_t FLUSH_MS = 5000;
const int64_t SCHEDULE_AFTER_OPEN_MS = 60000;
const int64_t DAY_MS = 86400000;
const int64_t MIN_SCHEDULE_VISITS = 525000;
const int64_t CAP_VISITS = 500000;
const uint64_t BIG_FILE = 64ull << 20;
const size_t SUGGEST_ROWS = 8;
const size_t RECENT_ROWS = 10;
const size_t TOP_ROWS = 64;
// The most rows of a history search and of a page of visits.
const size_t HISTORY_ROWS = 100;
const size_t MAX_EXTRA = 64;
const size_t DELTA_REBUILD = 20000;
// Rows are kept by id, so an id further than this past the highest so far is a bad record
// rather than a request for gigabytes.
const uint32_t ID_GAP = 1u << 20;
// Compaction keeps ids. Where the ids it keeps jump by more than this, it writes the removal of
// an id between them, so a file it writes never has a gap a reopen refuses.
const uint32_t ID_STEP = ID_GAP / 2;
const size_t IO_BLOCK = 4u << 20;
const uint32_t NONE = 0xFFFFFFFFu;
const uint32_t TOMB = 0xFFFFFFFFu;
const size_t MAX_ROWS = size_t(1) << 26;
const size_t MAX_TEXT = size_t(2) << 30;
const size_t MAX_DOWNLOAD_BYTES = size_t(1) << 30;

enum RecType : uint8_t { REC_URL = 1, REC_VISIT = 2, REC_VISIT0 = 3, REC_DOWNLOAD = 4, REC_REMOVE = 5, REC_IMPORT = 6, REC_IMPORT0 = 7 };

// A visit record of any kind: the ones that count (VISIT, IMPORT) and the ones compaction wrote.
bool is_visit_type(uint8_t t) { return t == REC_VISIT || t == REC_VISIT0 || t == REC_IMPORT || t == REC_IMPORT0; }
// The records that carry an import key: the bytes are the visit's 14, the 16-byte key and the label.
bool is_import_type(uint8_t t) { return t == REC_IMPORT || t == REC_IMPORT0; }

// The key of an imported visit: the first 16 bytes of the SHA-256 of its source text.
struct ImportKey {
    uint8_t b[IMPORT_KEY_BYTES];
    bool operator==(const ImportKey& o) const { return memcmp(b, o.b, IMPORT_KEY_BYTES) == 0; }
};
struct ImportKeyHash {
    size_t operator()(const ImportKey& k) const {
        uint64_t h;
        memcpy(&h, k.b, 8);
        return static_cast<size_t>(h);
    }
};

BCRYPT_ALG_HANDLE open_sha256() {
    BCRYPT_ALG_HANDLE alg = nullptr;
    return BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 ? alg : nullptr;
}

// The first 16 bytes of the SHA-256 of text, into out.
void sha256_16(const std::string& text, uint8_t* out) {
    static BCRYPT_ALG_HANDLE alg = open_sha256();
    uint8_t full[32] = {0};
    if (alg) BCryptHash(alg, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(text.data())), static_cast<ULONG>(text.size()), full, sizeof full);
    memcpy(out, full, IMPORT_KEY_BYTES);
}

// What one import batch added and skipped.
struct ImportCounts {
    uint32_t added = 0, skipped = 0;
};

// ---- Test seams (test builds only) ----

#ifdef WVSHIM_TEST
std::atomic<int64_t> g_fake_now{0};
std::atomic<int64_t> g_ahead_ms{0};
std::atomic<int32_t> g_stall_ms{0};
std::atomic<int32_t> g_abandon{0};
std::atomic<int32_t> g_replace_fail{0};
std::atomic<bool> g_acl_fail{false};
std::atomic<bool> g_disk_full{false};
std::atomic<bool> g_scan{false};
std::atomic<HANDLE> g_scanned{nullptr};

int64_t fake_now() { return g_fake_now.load(); }
int64_t ahead_ms() { return g_ahead_ms.load(); }
int32_t stall_ms() { return g_stall_ms.load(); }
bool acl_fail() { return g_acl_fail.load(); }
// While on, every write of records fails as a full disk does.
bool disk_full() { return g_disk_full.load(); }
// True once, when the tests asked the store to stop at this stage.
bool abandon_at(int32_t stage) {
    int32_t want = stage;
    return g_abandon.compare_exchange_strong(want, 0);
}
int32_t replace_fail() { return g_replace_fail.exchange(0); }
// Holds the log as a virus scanner does, once, when the tests asked for it: others may read,
// write, rename and delete it, but an open that shares nothing fails until it is let go.
void scan_log(const std::wstring& path) {
    if (!g_scan.exchange(false)) return;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) g_scanned = h;
}
#else
constexpr int64_t fake_now() { return 0; }
constexpr int64_t ahead_ms() { return 0; }
constexpr int32_t stall_ms() { return 0; }
constexpr bool acl_fail() { return false; }
constexpr bool disk_full() { return false; }
constexpr bool abandon_at(int32_t) { return false; }
constexpr int32_t replace_fail() { return 0; }
inline void scan_log(const std::wstring&) {}
#endif

// ---- CRC-32C ----

uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
uint16_t rd16(const uint8_t* p) { uint16_t v; memcpy(&v, p, 2); return v; }

// An import record's payload: the visit's 14 bytes, the key, the label's length and the label.
bool import_payload_ok(const uint8_t* p, uint32_t len) { return len >= 32 && len == 32u + rd16(p + 30); }

struct CrcTable {
    uint32_t t[8][256];
    CrcTable() {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0x82F63B78u : c >> 1;
            t[0][i] = c;
        }
        for (uint32_t i = 0; i < 256; ++i) {
            for (int k = 1; k < 8; ++k) t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 255];
        }
    }
};
const CrcTable CRC_TABLE;

uint32_t crc32c_table(const uint8_t* p, size_t n) {
    const auto& T = CRC_TABLE.t;
    uint32_t crc = 0xFFFFFFFFu;
    while (n >= 8) {
        uint32_t a = rd32(p) ^ crc;
        uint32_t b = rd32(p + 4);
        crc = T[7][a & 255] ^ T[6][(a >> 8) & 255] ^ T[5][(a >> 16) & 255] ^ T[4][a >> 24] ^
              T[3][b & 255] ^ T[2][(b >> 8) & 255] ^ T[1][(b >> 16) & 255] ^ T[0][b >> 24];
        p += 8;
        n -= 8;
    }
    while (n--) crc = T[0][(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

uint32_t crc32c_sse42(const uint8_t* p, size_t n) {
    uint64_t crc = 0xFFFFFFFFu;
    while (n >= 8) {
        uint64_t v;
        memcpy(&v, p, 8);
        crc = _mm_crc32_u64(crc, v);
        p += 8;
        n -= 8;
    }
    uint32_t c = static_cast<uint32_t>(crc);
    if (n >= 4) {
        uint32_t v;
        memcpy(&v, p, 4);
        c = _mm_crc32_u32(c, v);
        p += 4;
        n -= 4;
    }
    if (n >= 2) {
        uint16_t v;
        memcpy(&v, p, 2);
        c = _mm_crc32_u16(c, v);
        p += 2;
        n -= 2;
    }
    if (n) c = _mm_crc32_u8(c, *p);
    return ~c;
}

// SSE4.2 has an instruction for CRC-32C; the table serves processors without it.
const bool HAS_SSE42 = IsProcessorFeaturePresent(PF_SSE4_2_INSTRUCTIONS_AVAILABLE) != 0;

uint32_t crc32c(const uint8_t* p, size_t n) { return HAS_SSE42 ? crc32c_sse42(p, n) : crc32c_table(p, n); }

// Up to 8 bytes as a number, zero-filled.
uint64_t load_tail(const uint8_t* p, size_t n) {
    uint64_t v = 0;
    if (n >= 4) {
        uint32_t a, b;
        memcpy(&a, p, 4);
        memcpy(&b, p + n - 4, 4);
        v = a | (static_cast<uint64_t>(b) << ((n - 4) * 8));
    } else {
        for (size_t i = 0; i < n; ++i) v |= static_cast<uint64_t>(p[i]) << (i * 8);
    }
    return v;
}

uint64_t hash_bytes(const char* s, size_t n) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s);
    uint64_t h = 0x9E3779B97F4A7C15ull ^ (n * 0xC2B2AE3D27D4EB4Full);
    while (n >= 8) {
        uint64_t v;
        memcpy(&v, p, 8);
        h ^= v * 0x87C37B91114253D5ull;
        h = ((h << 31) | (h >> 33)) * 0x4CF5AD432745937Full;
        p += 8;
        n -= 8;
    }
    uint64_t v = load_tail(p, n);
    h ^= v * 0x87C37B91114253D5ull;
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    h *= 0xC4CEB9FE1A85EC53ull;
    h ^= h >> 33;
    return h;
}

// ---- Writing records ----

void put8(Bytes& b, uint8_t v) { b.push_back(v); }
void put_bytes(Bytes& b, const void* p, size_t n) {
    if (n == 0) return;
    size_t at = b.size();
    b.resize(at + n);
    memcpy(&b[at], p, n);
}
void put16(Bytes& b, uint16_t v) { put_bytes(b, &v, 2); }
void put32(Bytes& b, uint32_t v) { put_bytes(b, &v, 4); }

size_t rec_begin(Bytes& b, uint8_t type) {
    size_t at = b.size();
    put32(b, 0);
    put8(b, type);
    return at;
}

void rec_end(Bytes& b, size_t at) {
    uint32_t len = static_cast<uint32_t>(b.size() - at - 5);
    memcpy(&b[at], &len, 4);
    put32(b, crc32c(&b[at + 4], b.size() - at - 4));
}

void put_header(Bytes& b, uint32_t version = FORMAT_VERSION) {
    put_bytes(b, MAGIC, 8);
    put32(b, version);
    put32(b, crc32c(&b[b.size() - 12], 12));
}

void rec_url(Bytes& b, uint32_t id, uint32_t visits, uint32_t typed, uint32_t last,
             std::string_view host, std::string_view url, std::string_view title) {
    size_t at = rec_begin(b, REC_URL);
    put32(b, id);
    put32(b, visits);
    put32(b, typed);
    put32(b, last);
    put16(b, static_cast<uint16_t>(host.size()));
    put16(b, static_cast<uint16_t>(url.size()));
    put16(b, static_cast<uint16_t>(title.size()));
    put_bytes(b, host.data(), host.size());
    put_bytes(b, url.data(), url.size());
    put_bytes(b, title.data(), title.size());
    rec_end(b, at);
}

void rec_visit(Bytes& b, uint8_t type, uint32_t id, uint32_t time, uint8_t transition, uint8_t source, uint32_t from) {
    size_t at = rec_begin(b, type);
    put32(b, id);
    put32(b, time);
    put8(b, transition);
    put8(b, source);
    put32(b, from);
    rec_end(b, at);
}

// An imported visit: the visit's bytes with source 2, then the key and the label.
void rec_import(Bytes& b, uint8_t type, uint32_t id, uint32_t time, uint8_t transition, const uint8_t* key, std::string_view label) {
    size_t at = rec_begin(b, type);
    put32(b, id);
    put32(b, time);
    put8(b, transition);
    put8(b, 2);
    put32(b, 0);
    put_bytes(b, key, IMPORT_KEY_BYTES);
    put16(b, static_cast<uint16_t>(label.size()));
    put_bytes(b, label.data(), label.size());
    rec_end(b, at);
}

void rec_remove(Bytes& b, uint32_t id) {
    size_t at = rec_begin(b, REC_REMOVE);
    put32(b, id);
    rec_end(b, at);
}

void rec_download(Bytes& b, uint32_t id, const uint8_t* row, size_t n) {
    size_t at = rec_begin(b, REC_DOWNLOAD);
    put32(b, id);
    put_bytes(b, row, n);
    rec_end(b, at);
}

// ---- Reading records ----

enum WalkEnd { WALK_OK, WALK_TORN, WALK_BAD };

bool all_zero(const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (p[i] != 0) return false;
    }
    return true;
}

// Calls on_rec(type, payload, length) for each good record from the header's end. A record
// that is cut short, or whose sum is wrong and that ends the file, is torn, and so is a rest of
// the file that is all zeros (where a crash can leave the last write); any other wrong record
// is bad, and so is one on_rec refuses. good_end is where the last good record ends.
template <class F>
WalkEnd walk(const uint8_t* d, size_t n, size_t& good_end, F&& on_rec) {
    size_t at = HEADER_SIZE;
    good_end = at;
    while (at < n) {
        if (n - at < 9) return WALK_TORN;
        uint32_t len = rd32(d + at);
        size_t end = at + 9 + static_cast<size_t>(len);
        if (len > MAX_RECORD) return all_zero(d + at, n - at) ? WALK_TORN : WALK_BAD;
        if (end > n) return WALK_TORN;
        if (crc32c(d + at + 4, 1 + static_cast<size_t>(len)) != rd32(d + end - 4)) {
            return end == n || all_zero(d + at, n - at) ? WALK_TORN : WALK_BAD;
        }
        if (!on_rec(d[at + 4], d + at + 5, len)) return WALK_BAD;
        at = end;
        good_end = at;
    }
    return WALK_OK;
}

// The records of bytes already checked, from `at`; on_rec returning false stops the walk.
template <class F>
bool walk_known(const uint8_t* d, size_t n, size_t at, F&& on_rec) {
    while (at + 9 <= n) {
        uint32_t len = rd32(d + at);
        size_t end = at + 9 + static_cast<size_t>(len);
        if (end > n) return true;
        if (!on_rec(d[at + 4], d + at + 5, len)) return false;
        at = end;
    }
    return true;
}

enum HeaderState { HEADER_GOOD, HEADER_SHORT, HEADER_BAD };

// A header of format 1 or of format 2 is good; the format 1 log is read as it is.
HeaderState check_header(const uint8_t* d, size_t n) {
    for (uint32_t version : {FORMAT_VERSION_1, FORMAT_VERSION}) {
        Bytes want;
        put_header(want, version);
        if (n < HEADER_SIZE) {
            if (memcmp(d, want.data(), n) == 0) return HEADER_SHORT;
        } else if (memcmp(d, want.data(), HEADER_SIZE) == 0) {
            return HEADER_GOOD;
        }
    }
    return HEADER_BAD;
}

// ---- Text, in UTF-8 ----

std::string utf8_of(const wchar_t* w, size_t n) {
    std::string s;
    if (n == 0) return s;
    bool ascii = true;
    for (size_t i = 0; i < n; ++i) {
        if (w[i] >= 128) {
            ascii = false;
            break;
        }
    }
    if (ascii) {
        s.resize(n);
        for (size_t i = 0; i < n; ++i) s[i] = static_cast<char>(w[i]);
        return s;
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
    if (len <= 0) return s;
    s.resize(static_cast<size_t>(len));
    WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(n), &s[0], len, nullptr, nullptr);
    return s;
}

// The text as a u16 count of UTF-16 units, then the units.
void put_wide(Bytes& b, std::string_view s) {
    bool ascii = true;
    for (char c : s) {
        if (static_cast<unsigned char>(c) >= 128) {
            ascii = false;
            break;
        }
    }
    if (ascii) {
        size_t n = std::min<size_t>(s.size(), 65535);
        put16(b, static_cast<uint16_t>(n));
        size_t at = b.size();
        b.resize(at + n * 2);
        for (size_t i = 0; i < n; ++i) {
            uint16_t u = static_cast<unsigned char>(s[i]);
            memcpy(&b[at + i * 2], &u, 2);
        }
        return;
    }
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(std::max(n, 0)), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0], n);
    size_t units = std::min<size_t>(w.size(), 65535);
    put16(b, static_cast<uint16_t>(units));
    put_bytes(b, w.data(), units * 2);
}

// Scratch space for lowercasing, so a busy loop makes no allocation per string.
struct FoldBuffers {
    std::wstring in, out;
    std::string bytes;
};

// Lowercases text as LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE) does. False when
// that changes nothing; else the lowercased text is in fb.bytes (at most 65535 bytes).
bool fold_utf8(std::string_view s, FoldBuffers& fb) {
    bool ascii = true, upper = false;
    for (char ch : s) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 128) {
            ascii = false;
            break;
        }
        if (c >= 'A' && c <= 'Z') upper = true;
    }
    if (ascii) {
        if (!upper) return false;
        fb.bytes.assign(s.data(), s.size());
        for (char& c : fb.bytes) {
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        }
        return true;
    }
    int wn = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (wn <= 0) return false;
    fb.in.resize(static_cast<size_t>(wn));
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &fb.in[0], wn);
    int ln = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, fb.in.data(), wn, nullptr, 0, nullptr, nullptr, 0);
    if (ln <= 0) return false;
    fb.out.resize(static_cast<size_t>(ln));
    LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, fb.in.data(), wn, &fb.out[0], ln, nullptr, nullptr, 0);
    int bn = WideCharToMultiByte(CP_UTF8, 0, fb.out.data(), ln, nullptr, 0, nullptr, nullptr);
    if (bn <= 0) return false;
    fb.bytes.resize(static_cast<size_t>(bn));
    WideCharToMultiByte(CP_UTF8, 0, fb.out.data(), ln, &fb.bytes[0], bn, nullptr, nullptr);
    if (fb.bytes.size() > 65535) {
        size_t cut = 65535;
        while (cut > 0 && (static_cast<unsigned char>(fb.bytes[cut]) & 0xC0) == 0x80) --cut;
        fb.bytes.resize(cut);
    }
    return std::string_view(fb.bytes) != s;
}

std::string folded(std::string_view s) {
    FoldBuffers fb;
    return fold_utf8(s, fb) ? fb.bytes : std::string(s);
}

// The form in which the searches of the history and bookmarks pages compare: lower case without the marks over and under
// the letters, and every Turkish i the same one. The text is lowercased already when low is true.
std::string search_form(std::string_view s, bool low) {
    std::string t = low ? std::string(s) : folded(s);
    bool ascii = std::all_of(t.begin(), t.end(), [](char c) { return static_cast<unsigned char>(c) < 128; });
    if (ascii || t.empty()) return t;
    int wn = MultiByteToWideChar(CP_UTF8, 0, t.data(), static_cast<int>(t.size()), nullptr, 0);
    if (wn <= 0) return t;
    std::wstring in(static_cast<size_t>(wn), 0);
    MultiByteToWideChar(CP_UTF8, 0, t.data(), static_cast<int>(t.size()), &in[0], wn);
    int cn = FoldStringW(MAP_COMPOSITE, in.data(), wn, nullptr, 0);
    if (cn <= 0) return t;
    std::wstring parts(static_cast<size_t>(cn), 0);
    FoldStringW(MAP_COMPOSITE, in.data(), wn, &parts[0], cn);
    std::wstring out;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i] >= 0x0300 && parts[i] <= 0x036F) continue;
        // The capital i with a dot has no lower case of its own: its letter is a capital still.
        wchar_t c = parts[i] == 0x0131 ? L'i' : parts[i];
        out += c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + 32) : c;
    }
    int bn = WideCharToMultiByte(CP_UTF8, 0, out.data(), static_cast<int>(out.size()), nullptr, 0, nullptr, nullptr);
    if (bn <= 0) return t;
    std::string bytes(static_cast<size_t>(bn), 0);
    WideCharToMultiByte(CP_UTF8, 0, out.data(), static_cast<int>(out.size()), &bytes[0], bn, nullptr, nullptr);
    return bytes;
}

bool is_ascii(std::string_view s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 128; });
}

// The code point at i, which moves past it; a broken sequence is one byte of U+FFFD.
uint32_t next_cp(std::string_view s, size_t& i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        ++i;
        return c;
    }
    size_t n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (n == 1 || i + n > s.size()) {
        ++i;
        return 0xFFFD;
    }
    uint32_t cp = c & (0xFF >> (n + 1));
    for (size_t k = 1; k < n; ++k) {
        unsigned char d = static_cast<unsigned char>(s[i + k]);
        if ((d & 0xC0) != 0x80) {
            ++i;
            return 0xFFFD;
        }
        cp = (cp << 6) | (d & 0x3F);
    }
    i += n;
    return cp;
}

// The code point that ends at i.
uint32_t prev_cp(std::string_view s, size_t i) {
    size_t b = i - 1;
    while (b > 0 && i - b < 4 && (static_cast<unsigned char>(s[b]) & 0xC0) == 0x80) --b;
    size_t at = b;
    return next_cp(s, at);
}

bool is_alnum(uint32_t c) {
    if (c < 128) return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (c >= 0x10000 || (c >= 0xD800 && c < 0xE000)) return false;
    return IsCharAlphaNumericW(static_cast<wchar_t>(c)) != 0;
}

bool is_separator(char c) {
    return c == '/' || c == '.' || c == '?' || c == '&' || c == '=' || c == '-' || c == '_';
}

bool starts(std::string_view s, std::string_view prefix) {
    return s.size() >= prefix.size() && memcmp(s.data(), prefix.data(), prefix.size()) == 0;
}

// Where needle is in hay from `from`, or npos.
size_t find_at(std::string_view hay, std::string_view needle, size_t from) {
    if (needle.empty() || hay.size() < needle.size()) return std::string_view::npos;
    const char* base = hay.data();
    const char* last = base + hay.size() - needle.size();
    const char* p = base + from;
    while (p <= last) {
        p = static_cast<const char*>(memchr(p, needle[0], static_cast<size_t>(last - p) + 1));
        if (!p) break;
        if (memcmp(p + 1, needle.data() + 1, needle.size() - 1) == 0) return static_cast<size_t>(p - base);
        ++p;
    }
    return std::string_view::npos;
}

// Whether t is in h[0, len). It reads up to 16 bytes past the end, so limit must be at least
// 32 bytes further; else it does it byte by byte.
bool contains(const char* h, size_t len, std::string_view t, const char* limit) {
    const size_t n = t.size();
    if (n == 0 || len < n) return false;
    if (n < 3 || h + len + 32 > limit) return find_at(std::string_view(h, len), t, 0) != std::string_view::npos;
    // Positions whose first and last bytes match, 16 at a time, are checked in full.
    const __m128i first = _mm_set1_epi8(t[0]);
    const __m128i last = _mm_set1_epi8(t[n - 1]);
    const size_t end = len - n + 1;
    for (size_t i = 0; i < end; i += 16) {
        __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(h + i));
        __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(h + i + n - 1));
        uint32_t mask = static_cast<uint32_t>(_mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi8(a, first), _mm_cmpeq_epi8(b, last))));
        if (end - i < 16) mask &= (1u << (end - i)) - 1;
        while (mask != 0) {
            unsigned long bit;
            _BitScanForward(&bit, mask);
            if (memcmp(h + i + bit + 1, t.data() + 1, n - 2) == 0) return true;
            mask &= mask - 1;
        }
    }
    return false;
}

size_t chars_of(std::string_view s) {
    size_t n = 0;
    for (char c : s) {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++n;
    }
    return n;
}

// ---- Memory ----

// A growing array whose items never move: address space is reserved once and committed as it
// fills (committed pages come zeroed), so another thread may read what is already there.
template <class T>
class Pages {
public:
    Pages() = default;
    Pages(const Pages&) = delete;
    Pages& operator=(const Pages&) = delete;
    ~Pages() {
        if (base_) VirtualFree(base_, 0, MEM_RELEASE);
    }

    bool reserve(size_t max_items) {
        for (size_t want = max_items; want >= 4096; want /= 8) {
            size_t bytes = (want * sizeof(T) + 0xFFFF) & ~size_t(0xFFFF);
            void* p = VirtualAlloc(nullptr, bytes, MEM_RESERVE, PAGE_READWRITE);
            if (p) {
                base_ = static_cast<T*>(p);
                reserved_ = bytes;
                cap_ = bytes / sizeof(T);
                return true;
            }
        }
        return false;
    }

    // n more items, zeroed; null when the reserve or the memory is used up. A little more is
    // committed than used where the reserve allows, so a reader may look a few bytes ahead.
    T* grow(size_t n) {
        if (!base_ || n > cap_ - size_) return nullptr;
        size_t want = (size_ + n) * sizeof(T) + 64;
        if (want > committed_ && committed_ < reserved_) {
            const size_t step = 256u << 10;
            size_t to = std::min(reserved_, (want + step - 1) / step * step);
            if (!VirtualAlloc(reinterpret_cast<char*>(base_) + committed_, to - committed_, MEM_COMMIT, PAGE_READWRITE)) return nullptr;
            committed_ = to;
        }
        T* p = base_ + size_;
        size_ += n;
        return p;
    }

    T* data() const { return base_; }
    size_t size() const { return size_; }
    size_t bytes() const { return committed_; }
    T& operator[](size_t i) const { return base_[i]; }

private:
    T* base_ = nullptr;
    size_t size_ = 0, cap_ = 0, committed_ = 0, reserved_ = 0;
};

struct Span {
    uint32_t at;
    uint32_t len;
};

enum : uint8_t { ROW_ALIVE = 1, ROW_WWW = 2, ROW_LOWER = 4, ROW_DELTA = 8 };

// One address. Its text at `text`: the address, the title, and with ROW_LOWER both of them
// lowercased (else they are their own lowercase).
struct Url {
    uint32_t text;
    uint16_t url_len, title_len;
    uint16_t lurl_len, ltitle_len;
    uint16_t auth_end;   // the host and port end here, in the lowercased address
    uint8_t scheme_end;  // 7 or 8 for http:// and https://, else 0
    uint8_t flags;
    uint32_t host;
    uint32_t visits, typed, last;
    // The weight of each counted visit times 2^((time - epoch) / half-life), so all addresses
    // share one decay factor at a query.
    double score;
};
static_assert(sizeof(Url) == 40, "an address row is 40 bytes");

uint32_t lower_at(const Url& u) { return u.text + ((u.flags & ROW_LOWER) ? uint32_t(u.url_len) + u.title_len : 0u); }
uint32_t no_www(const Url& u) { return u.scheme_end + ((u.flags & ROW_WWW) ? 4u : 0u); }

struct RowText {
    std::string_view url, title, lurl, ltitle;
};

RowText text_of(const Url& u, const char* text) {
    RowText r;
    r.url = std::string_view(text + u.text, u.url_len);
    r.title = std::string_view(text + u.text + u.url_len, u.title_len);
    uint32_t l = lower_at(u);
    r.lurl = std::string_view(text + l, u.lurl_len);
    r.ltitle = std::string_view(text + l + u.lurl_len, u.ltitle_len);
    return r;
}

// The scheme, host end and www. of a lowercased address.
void set_parts(Url& u, std::string_view l) {
    u.scheme_end = 0;
    u.auth_end = 0;
    u.flags = static_cast<uint8_t>(u.flags & ~ROW_WWW);
    if (starts(l, "http://")) u.scheme_end = 7;
    else if (starts(l, "https://")) u.scheme_end = 8;
    if (u.scheme_end == 0) return;
    size_t e = l.find_first_of("/?#", u.scheme_end);
    u.auth_end = static_cast<uint16_t>(e == std::string_view::npos ? l.size() : e);
    if (l.compare(u.scheme_end, 4, "www.") == 0 && u.scheme_end + 4u <= u.auth_end) u.flags |= ROW_WWW;
}

// The host without its www. and port, as a span of the arena.
Span host_span(const Url& u, const char* text) {
    uint32_t l = lower_at(u);
    if (u.scheme_end == 0) return {l, 0};
    uint32_t from = no_www(u);
    std::string_view h(text + l + from, u.auth_end - from);
    if (!h.empty() && h[0] == '[') {
        size_t e = h.find(']');
        if (e != std::string_view::npos) h = h.substr(0, e + 1);
    } else {
        size_t c = h.find(':');
        if (c != std::string_view::npos) h = h.substr(0, c);
    }
    return {l + from, static_cast<uint32_t>(h.size())};
}

bool word_start_in_title(std::string_view lt, std::string_view t) {
    for (size_t i = find_at(lt, t, 0); i != std::string_view::npos; i = find_at(lt, t, i + 1)) {
        if (i == 0 || !is_alnum(prev_cp(lt, i))) return true;
    }
    return false;
}

bool word_start_in_url(std::string_view l, size_t from, std::string_view t) {
    for (size_t i = find_at(l, t, from); i != std::string_view::npos; i = find_at(l, t, i + 1)) {
        if (i == from || is_separator(l[i - 1])) return true;
    }
    return false;
}

int group_of(std::string_view t, size_t chars, std::string_view l, std::string_view lt, const Url& u) {
    if (t.empty()) return 0;
    if (u.scheme_end != 0) {
        std::string_view rest = t;
        bool scheme_ok = true;
        if (starts(rest, "http://")) {
            rest.remove_prefix(7);
            scheme_ok = u.scheme_end == 7;
        } else if (starts(rest, "https://")) {
            rest.remove_prefix(8);
            scheme_ok = u.scheme_end == 8;
        }
        if (scheme_ok && !rest.empty()) {
            std::string_view full = l.substr(u.scheme_end, u.auth_end - u.scheme_end);
            std::string_view bare = l.substr(no_www(u), u.auth_end - no_www(u));
            std::string_view rest2 = rest;
            if (starts(rest2, "www.")) rest2.remove_prefix(4);
            if ((!rest2.empty() && starts(bare, rest2)) || starts(full, rest)) return 2;
            // A whole address typed with its scheme is compared as a whole, path included.
            if (rest.size() != t.size() && starts(l, t)) return 2;
        }
    }
    if (word_start_in_title(lt, t)) return 3;
    if (word_start_in_url(l, u.scheme_end, t)) return 3;
    if (chars >= 3 && find_at(l, t, 0) != std::string_view::npos) return 4;
    return 0;
}

// The first 16 bytes of a key, kept beside it so most keys compare without reading the arena.
struct Head {
    uint64_t a, b;
    bool operator==(const Head& o) const { return a == o.a && b == o.b; }
};

Head head_of(const char* s, size_t len) {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(s);
    if (len >= 16) {
        Head h;
        memcpy(&h.a, p, 8);
        memcpy(&h.b, p + 8, 8);
        return h;
    }
    if (len >= 8) {
        Head h;
        memcpy(&h.a, p, 8);
        h.b = load_tail(p + 8, len - 8);
        return h;
    }
    return {load_tail(p, len), 0};
}

// Whether key k (with head kh) is the text s.
bool same_key(const char* text, const Span& k, const Head& kh, const char* s, uint32_t len, const Head& h) {
    return k.len == len && kh == h && (len <= 16 || memcmp(text + k.at + 16, s + 16, len - 16) == 0);
}

// Sorted keys (spans of the arena) with the ids that have them: post[start[k], start[k + 1]).
struct Index {
    std::vector<Span> keys;
    std::vector<uint32_t> start;
    std::vector<uint32_t> post;

    size_t bytes() const { return keys.capacity() * sizeof(Span) + (start.capacity() + post.capacity()) * 4; }

    // The first slot whose key is not below prefix.
    size_t lower(const char* text, std::string_view prefix) const {
        size_t lo = 0, hi = keys.size();
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            const Span& k = keys[mid];
            std::string_view key(text + k.at, k.len);
            if (key < prefix) lo = mid + 1;
            else hi = mid;
        }
        return lo;
    }
};

// Builds an Index with one open-addressing table of the distinct keys: each row's keys are
// counted once, then only the distinct keys are sorted, and the ids go in by a prefix sum.
class IndexBuilder {
public:
    explicit IndexBuilder(const char* text) : text_(text) {}

    void expect(size_t rows, size_t keys_per_row) { occ_.reserve(rows * (keys_per_row + 1)); }

    void row(uint32_t id) {
        row_ = id;
        occ_.push_back(id | ROW_MARK);
    }

    void add(uint32_t at, uint32_t len) {
        if (len == 0) return;
        uint32_t k = key_of(at, len);
        if (last_[k] == row_) return;
        last_[k] = row_;
        ++count_[k];
        occ_.push_back(k);
    }

    void finish(Index& out) {
        const size_t n = keys_.size();
        std::vector<uint64_t>().swap(slots_);
        std::vector<Head>().swap(heads_);
        std::vector<uint32_t>().swap(last_);
        // The first 8 bytes, big-endian, sort most keys without reading the arena again.
        std::vector<std::pair<uint64_t, uint32_t>> order(n);
        for (uint32_t k = 0; k < n; ++k) {
            const Span& s = keys_[k];
            uint64_t v = 0;
            for (uint32_t i = 0; i < 8; ++i) v = (v << 8) | (i < s.len ? static_cast<unsigned char>(text_[s.at + i]) : 0u);
            order[k] = {v, k};
        }
        const char* text = text_;
        const std::vector<Span>& keys = keys_;
        std::sort(order.begin(), order.end(), [text, &keys](const auto& a, const auto& b) {
            if (a.first != b.first) return a.first < b.first;
            const Span& x = keys[a.second];
            const Span& y = keys[b.second];
            return std::string_view(text + x.at, x.len) < std::string_view(text + y.at, y.len);
        });
        std::vector<uint32_t> rank(n);
        out.keys.resize(n);
        for (uint32_t r = 0; r < n; ++r) {
            rank[order[r].second] = r;
            out.keys[r] = keys_[order[r].second];
        }
        std::vector<std::pair<uint64_t, uint32_t>>().swap(order);
        std::vector<Span>().swap(keys_);
        out.start.assign(n + 1, 0);
        for (uint32_t k = 0; k < n; ++k) out.start[rank[k] + 1] = count_[k];
        for (size_t r = 0; r < n; ++r) out.start[r + 1] += out.start[r];
        std::vector<uint32_t>().swap(count_);
        out.post.resize(out.start[n]);
        std::vector<uint32_t> pos(out.start.begin(), out.start.end() - 1);
        uint32_t row = 0;
        for (uint32_t x : occ_) {
            if (x & ROW_MARK) row = x & ~ROW_MARK;
            else out.post[pos[rank[x]]++] = row;
        }
        std::vector<uint32_t>().swap(occ_);
    }

private:
    static const uint32_t ROW_MARK = 0x80000000u;

    // Each slot holds a key's hash above its number + 1.
    uint32_t key_of(uint32_t at, uint32_t len) {
        if ((keys_.size() + 1) * 2 > slots_.size()) grow();
        uint32_t h = static_cast<uint32_t>(hash_bytes(text_ + at, len));
        Head head = head_of(text_ + at, len);
        size_t mask = slots_.size() - 1;
        size_t i = h & mask;
        while (slots_[i] != 0) {
            uint64_t slot = slots_[i];
            if (static_cast<uint32_t>(slot >> 32) == h) {
                uint32_t k = static_cast<uint32_t>(slot) - 1;
                const Span& key = keys_[k];
                if (same_key(text_, key, heads_[k], text_ + at, len, head)) return k;
            }
            i = (i + 1) & mask;
        }
        uint32_t k = static_cast<uint32_t>(keys_.size());
        keys_.push_back({at, len});
        heads_.push_back(head);
        count_.push_back(0);
        last_.push_back(0);
        slots_[i] = (static_cast<uint64_t>(h) << 32) | (k + 1);
        return k;
    }

    void grow() {
        std::vector<uint64_t> old;
        old.swap(slots_);
        size_t size = old.empty() ? 4096 : old.size() * 2;
        slots_.assign(size, 0);
        size_t mask = size - 1;
        for (uint64_t slot : old) {
            if (slot == 0) continue;
            size_t i = static_cast<uint32_t>(slot >> 32) & mask;
            while (slots_[i] != 0) i = (i + 1) & mask;
            slots_[i] = slot;
        }
    }

    const char* text_;
    uint32_t row_ = 0;
    std::vector<uint64_t> slots_;
    std::vector<Span> keys_;
    std::vector<Head> heads_;
    std::vector<uint32_t> count_, last_, occ_;
};

// The keys of one row: its host with and without www., and the words of its title and of its
// address after the scheme. Address words of digits only are left out (there are many, and
// rarely typed); a text that starts with a digit is matched by a scan instead.
void index_row(const Url& u, uint32_t id, const char* text, IndexBuilder& hosts, IndexBuilder& words) {
    hosts.row(id);
    words.row(id);
    const uint32_t l = lower_at(u);
    if (u.scheme_end != 0) {
        uint32_t bare = no_www(u);
        hosts.add(l + bare, u.auth_end - bare);
        if (bare != u.scheme_end) hosts.add(l + u.scheme_end, u.auth_end - u.scheme_end);
    }
    const uint32_t lt = l + u.lurl_len;
    std::string_view title(text + lt, u.ltitle_len);
    // Moves i past one code point; whether it is a letter or digit.
    auto alnum_at = [&title](size_t& i) {
        unsigned char c = static_cast<unsigned char>(title[i]);
        if (c < 0x80) {
            ++i;
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        }
        return is_alnum(next_cp(title, i));
    };
    size_t i = 0;
    while (i < title.size()) {
        size_t s = i;
        if (!alnum_at(i)) continue;
        size_t e = i;
        while (i < title.size()) {
            size_t at = i;
            if (!alnum_at(i)) {
                i = at;
                break;
            }
            e = i;
        }
        words.add(lt + static_cast<uint32_t>(s), static_cast<uint32_t>(e - s));
    }
    std::string_view url(text + l, u.lurl_len);
    i = u.scheme_end;
    while (i < url.size()) {
        while (i < url.size() && is_separator(url[i])) ++i;
        size_t s = i;
        bool digits = true;
        while (i < url.size() && !is_separator(url[i])) {
            if (url[i] < '0' || url[i] > '9') digits = false;
            ++i;
        }
        if (i > s && !digits) words.add(l + static_cast<uint32_t>(s), static_cast<uint32_t>(i - s));
    }
}

// The indexes of rows[0, n); false when stop was set meanwhile.
bool build_indexes(const Url* rows, size_t n, const char* text, Index& hosts, Index& words, const std::atomic<bool>* stop) {
    IndexBuilder hb(text), wb(text);
    hb.expect(n, 2);
    wb.expect(n, 10);
    for (size_t k = 0; k < n; ++k) {
        if ((k & 4095) == 0 && stop && stop->load()) return false;
        if (rows[k].flags & ROW_ALIVE) index_row(rows[k], static_cast<uint32_t>(k + 1), text, hb, wb);
    }
    hb.finish(hosts);
    if (stop && stop->load()) return false;
    wb.finish(words);
    return true;
}

// Hosts without www. and port, each once, with the visits of all their addresses.
struct Hosts {
    std::vector<Span> names;
    std::vector<Head> heads;
    std::vector<int64_t> sums;
    std::vector<uint64_t> slots;  // a name's hash above its number + 1

    uint32_t intern(const char* text, Span s) {
        if ((names.size() + 1) * 2 > slots.size()) grow();
        const char* p = text + s.at;
        uint32_t h = static_cast<uint32_t>(hash_bytes(p, s.len));
        Head head = head_of(p, s.len);
        size_t mask = slots.size() - 1;
        size_t i = h & mask;
        while (slots[i] != 0) {
            uint64_t slot = slots[i];
            uint32_t k = static_cast<uint32_t>(slot) - 1;
            if (static_cast<uint32_t>(slot >> 32) == h && same_key(text, names[k], heads[k], p, s.len, head)) return k;
            i = (i + 1) & mask;
        }
        uint32_t k = static_cast<uint32_t>(names.size());
        names.push_back(s);
        heads.push_back(head);
        sums.push_back(0);
        slots[i] = (static_cast<uint64_t>(h) << 32) | (k + 1);
        return k;
    }

    void grow() {
        std::vector<uint64_t> old;
        old.swap(slots);
        size_t size = old.empty() ? 1024 : old.size() * 2;
        slots.assign(size, 0);
        size_t mask = size - 1;
        for (uint64_t slot : old) {
            if (slot == 0) continue;
            size_t i = static_cast<uint32_t>(slot >> 32) & mask;
            while (slots[i] != 0) i = (i + 1) & mask;
            slots[i] = slot;
        }
    }

    size_t bytes() const {
        return names.capacity() * sizeof(Span) + heads.capacity() * sizeof(Head) + sums.capacity() * 8 + slots.capacity() * 8;
    }
};

struct Mem {
    Pages<Url> rows;  // the address with id n is rows[n - 1]
    Pages<char> text;
    Pages<uint8_t> download_bytes;
    std::vector<Span> downloads;  // by id; at is NONE for none
    size_t download_count = 0;
    std::vector<uint32_t> table;  // address hash: id, 0 for empty, TOMB for removed
    size_t table_used = 0;
    Hosts hosts;
    Index host_index, word_index;
    std::vector<uint32_t> delta;  // addresses added or changed since the indexes were built
    std::vector<uint32_t> mark;
    uint32_t serial = 0;
    uint64_t visit_records = 0, old_visits = 0;
    uint64_t live_removes = 0;  // REMOVE records that removed an address
    size_t alive = 0;
    double epoch = 0;  // seconds
    FoldBuffers fold_url, fold_title;
    // The import keys of the imported visits in the log (format 2): a visit with a key here is
    // not imported again.
    std::unordered_set<ImportKey, ImportKeyHash> import_keys;

    bool init() {
        return rows.reserve(MAX_ROWS) && text.reserve(MAX_TEXT) && download_bytes.reserve(MAX_DOWNLOAD_BYTES);
    }

    void remember_key(const uint8_t* key) {
        ImportKey k;
        memcpy(k.b, key, IMPORT_KEY_BYTES);
        import_keys.insert(k);
    }

    bool has_key(const ImportKey& k) const { return import_keys.count(k) != 0; }

    size_t bytes() const {
        return rows.bytes() + text.bytes() + download_bytes.bytes() + downloads.capacity() * sizeof(Span) +
               table.capacity() * 4 + hosts.bytes() + host_index.bytes() + word_index.bytes() +
               (delta.capacity() + mark.capacity()) * 4;
    }

    Url& row(uint32_t id) const { return rows[id - 1]; }
    bool alive_id(uint32_t id) const { return id != 0 && id <= rows.size() && (rows[id - 1].flags & ROW_ALIVE); }
    RowText text_of_row(const Url& u) const { return text_of(u, text.data()); }

    // Puts the address and title (and their lowercase when it differs) in the arena.
    bool set_text(Url& u, std::string_view url, std::string_view title) {
        bool lu = fold_utf8(url, fold_url);
        bool lt = fold_utf8(title, fold_title);
        bool lower = lu || lt;
        std::string_view lurl = lu ? std::string_view(fold_url.bytes) : url;
        std::string_view ltitle = lt ? std::string_view(fold_title.bytes) : title;
        size_t need = url.size() + title.size() + (lower ? lurl.size() + ltitle.size() : 0);
        char* p = text.grow(need);
        if (!p) return false;
        uint32_t at = static_cast<uint32_t>(p - text.data());
        memcpy(p, url.data(), url.size());
        memcpy(p + url.size(), title.data(), title.size());
        if (lower) {
            memcpy(p + url.size() + title.size(), lurl.data(), lurl.size());
            memcpy(p + url.size() + title.size() + lurl.size(), ltitle.data(), ltitle.size());
        }
        u.text = at;
        u.url_len = static_cast<uint16_t>(url.size());
        u.title_len = static_cast<uint16_t>(title.size());
        u.lurl_len = static_cast<uint16_t>(lurl.size());
        u.ltitle_len = static_cast<uint16_t>(ltitle.size());
        u.flags = static_cast<uint8_t>(lower ? (u.flags | ROW_LOWER) : (u.flags & ~ROW_LOWER));
        return true;
    }

    // A new address: its text, parts and host. False when memory is used up.
    bool make(Url& u, std::string_view url, std::string_view title) {
        u = Url{};
        if (!set_text(u, url, title)) return false;
        set_parts(u, text_of_row(u).lurl);
        u.host = hosts.intern(text.data(), host_span(u, text.data()));
        u.flags |= ROW_ALIVE;
        ++alive;
        return true;
    }

    bool retitle(Url& u, std::string_view title) {
        std::string_view url = text_of_row(u).url;
        return set_text(u, url, title);
    }

    // Takes an address out (its row stays, as ids are never reused).
    void drop(uint32_t id) {
        Url& u = row(id);
        if (!(u.flags & ROW_ALIVE)) return;
        hosts.sums[u.host] -= u.visits;
        if (!table.empty()) table_erase(id);
        u = Url{};
        --alive;
    }

    void to_delta(uint32_t id) {
        Url& u = row(id);
        if (u.flags & ROW_DELTA) return;
        u.flags |= ROW_DELTA;
        delta.push_back(id);
    }

    // ---- The address hash ----

    uint32_t find(std::string_view url) const {
        if (table.empty()) return 0;
        size_t mask = table.size() - 1;
        size_t i = hash_bytes(url.data(), url.size()) & mask;
        while (table[i] != 0) {
            uint32_t id = table[i];
            if (id != TOMB) {
                const Url& u = row(id);
                if (u.url_len == url.size() && memcmp(text.data() + u.text, url.data(), url.size()) == 0) return id;
            }
            i = (i + 1) & mask;
        }
        return 0;
    }

    void table_put(uint32_t id) {
        size_t mask = table.size() - 1;
        const Url& u = row(id);
        size_t i = hash_bytes(text.data() + u.text, u.url_len) & mask;
        while (table[i] != 0 && table[i] != TOMB) i = (i + 1) & mask;
        if (table[i] == 0) ++table_used;
        table[i] = id;
    }

    void table_rebuild() {
        size_t size = 1024;
        while (size < alive * 2 + 16) size <<= 1;
        std::vector<uint32_t>().swap(table);
        table.assign(size, 0);
        table_used = 0;
        for (uint32_t id = 1; id <= rows.size(); ++id) {
            if (rows[id - 1].flags & ROW_ALIVE) table_put(id);
        }
    }

    void table_insert(uint32_t id) {
        if (table.empty() || (table_used + 1) * 2 > table.size()) {
            table_rebuild();
            return;
        }
        table_put(id);
    }

    void table_erase(uint32_t id) {
        size_t mask = table.size() - 1;
        const Url& u = row(id);
        size_t i = hash_bytes(text.data() + u.text, u.url_len) & mask;
        while (table[i] != 0) {
            if (table[i] == id) {
                table[i] = TOMB;
                return;
            }
            i = (i + 1) & mask;
        }
    }

    // ---- Replay ----

    // Grows the rows to id; false for an id too far past the last.
    bool reach(uint32_t id) {
        if (id <= rows.size()) return true;
        if (id - rows.size() > ID_GAP) return false;
        return rows.grow(id - rows.size()) != nullptr;
    }

    bool apply_url(const uint8_t* p, uint32_t len) {
        if (len < 22) return false;
        uint32_t id = rd32(p);
        uint16_t hl = rd16(p + 16), ul = rd16(p + 18), tl = rd16(p + 20);
        if (id == 0 || 22u + hl + ul + tl != len) return false;
        std::string_view url(reinterpret_cast<const char*>(p) + 22 + hl, ul);
        std::string_view title(url.data() + ul, tl);
        if (alive_id(id)) {
            Url& u = row(id);
            if (text_of_row(u).title == title) return true;
            return retitle(u, title);
        }
        if (!reach(id)) return false;
        Url& u = row(id);
        if (!make(u, url, title)) return false;
        u.visits = rd32(p + 4);
        u.typed = rd32(p + 8);
        u.last = rd32(p + 12);
        hosts.sums[u.host] += u.visits;
        return true;
    }

    bool apply_download(const uint8_t* p, uint32_t len) {
        if (len < 4) return false;
        uint32_t id = rd32(p);
        if (id >= downloads.size()) {
            if (id - downloads.size() > ID_GAP) return false;
            downloads.resize(static_cast<size_t>(id) + 1, Span{NONE, 0});
        }
        uint8_t* b = download_bytes.grow(len - 4);
        if (!b) return false;
        memcpy(b, p + 4, len - 4);
        if (downloads[id].at == NONE) ++download_count;
        downloads[id] = {static_cast<uint32_t>(b - download_bytes.data()), len - 4};
        return true;
    }

    // Applies the records of a file to this (empty) memory; good_end is where the good
    // records end.
    WalkEnd replay(const uint8_t* d, size_t n, double now_sec, size_t& good_end) {
        const double cutoff = now_sec - SCORE_DAYS * 86400.0;
        epoch = now_sec;
        return walk(d, n, good_end, [&](uint8_t type, const uint8_t* p, uint32_t len) -> bool {
            switch (type) {
            case REC_URL: return apply_url(p, len);
            case REC_VISIT:
            case REC_VISIT0:
            case REC_IMPORT:
            case REC_IMPORT0: {
                if (len < 14) return false;
                if (is_import_type(type) && !import_payload_ok(p, len)) return false;
                uint32_t id = rd32(p);
                if (!alive_id(id)) return true;
                if (is_import_type(type)) remember_key(p + 14);
                Url& u = row(id);
                uint32_t t = rd32(p + 4);
                bool typed = p[8] == 1;
                ++visit_records;
                if (t < cutoff) ++old_visits;
                if (type == REC_VISIT || type == REC_IMPORT) {
                    ++u.visits;
                    if (typed) ++u.typed;
                    if (t > u.last) u.last = t;
                    ++hosts.sums[u.host];
                }
                if (t >= cutoff) u.score += (typed ? 2.0 : 1.0) * std::exp2((t - epoch) / HALF_LIFE_SEC);
                return true;
            }
            case REC_DOWNLOAD: return apply_download(p, len);
            case REC_REMOVE: {
                if (len < 4) return false;
                uint32_t id = rd32(p);
                if (id == 0) return true;
                if (!reach(id)) return false;
                if (!alive_id(id)) return true;
                drop(id);
                ++live_removes;
                return true;
            }
            default:
                return true;
            }
        });
    }
};

// ---- Files and the folder ----

bool is_folder(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

uint64_t file_size_of(HANDLE h) {
    LARGE_INTEGER s;
    if (!GetFileSizeEx(h, &s)) return 0;
    return static_cast<uint64_t>(s.QuadPart);
}

bool write_at(HANDLE h, uint64_t offset, const void* data, size_t n) {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    while (n > 0) {
        OVERLAPPED ov{};
        ov.Offset = static_cast<DWORD>(offset & 0xFFFFFFFFu);
        ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
        DWORD want = static_cast<DWORD>(std::min<size_t>(n, IO_BLOCK));
        DWORD put = 0;
        if (!WriteFile(h, p, want, &put, &ov) || put == 0) return false;
        p += put;
        n -= put;
        offset += put;
    }
    return true;
}

bool cut_at(HANDLE h, uint64_t size) {
    LARGE_INTEGER to;
    to.QuadPart = static_cast<LONGLONG>(size);
    return SetFilePointerEx(h, to, nullptr, FILE_BEGIN) && SetEndOfFile(h);
}

// A read-only view of the first `size` bytes of an open file.
struct View {
    HANDLE map = nullptr;
    const uint8_t* data = nullptr;

    bool open(HANDLE file, uint64_t size) {
        map = CreateFileMappingW(file, nullptr, PAGE_READONLY, static_cast<DWORD>(size >> 32), static_cast<DWORD>(size), nullptr);
        if (!map) return false;
        data = static_cast<const uint8_t*>(MapViewOfFile(map, FILE_MAP_READ, 0, 0, static_cast<SIZE_T>(size)));
        if (!data) close();
        return data != nullptr;
    }

    void close() {
        if (data) UnmapViewOfFile(data);
        if (map) CloseHandle(map);
        data = nullptr;
        map = nullptr;
    }

    ~View() { close(); }
};

// The user's SID, as a buffer.
bool user_sid(Bytes& buf) {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    DWORD n = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &n);
    buf.resize(n);
    bool ok = n > 0 && GetTokenInformation(tok, TokenUser, buf.data(), n, &n) != 0;
    CloseHandle(tok);
    return ok;
}

// Whether the access list of path is one entry, the user's, with full access. The folder's is
// protected and inherited by what is in it; a file's is the folder's, inherited.
bool acl_private(const std::wstring& path, PSID sid, bool folder) {
    PSECURITY_DESCRIPTOR sd = nullptr;
    PACL dacl = nullptr;
    if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, &dacl, nullptr, &sd) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD rev = 0;
    ACL_SIZE_INFORMATION info{};
    if (dacl && GetSecurityDescriptorControl(sd, &control, &rev) && ((control & SE_DACL_PROTECTED) != 0) == folder &&
        GetAclInformation(dacl, &info, sizeof info, AclSizeInformation) && info.AceCount == 1) {
        void* ace = nullptr;
        if (GetAce(dacl, 0, &ace) && ace) {
            auto* a = static_cast<ACCESS_ALLOWED_ACE*>(ace);
            const BYTE both = OBJECT_INHERIT_ACE | CONTAINER_INHERIT_ACE;
            bool flags_ok = folder ? (a->Header.AceFlags & both) == both && (a->Header.AceFlags & INHERIT_ONLY_ACE) == 0
                                   : (a->Header.AceFlags & INHERITED_ACE) != 0;
            ok = a->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && flags_ok && a->Mask == FILE_ALL_ACCESS &&
                 EqualSid(reinterpret_cast<PSID>(&a->SidStart), sid);
        }
    }
    LocalFree(sd);
    return ok;
}

// Makes the folder private, then each of files that is there inherit only from it.
bool make_private(const std::wstring& folder, const std::vector<std::wstring>& files) {
    if (acl_fail()) return false;
    Bytes buf;
    if (!user_sid(buf)) return false;
    PSID sid = reinterpret_cast<TOKEN_USER*>(buf.data())->User.Sid;
    if (!acl_private(folder, sid, true)) {
        EXPLICIT_ACCESSW ea{};
        ea.grfAccessPermissions = FILE_ALL_ACCESS;
        ea.grfAccessMode = SET_ACCESS;
        ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
        ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
        ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
        ea.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid);
        PACL acl = nullptr;
        if (SetEntriesInAclW(1, &ea, nullptr, &acl) != ERROR_SUCCESS) return false;
        DWORD r = SetNamedSecurityInfoW(const_cast<LPWSTR>(folder.c_str()), SE_FILE_OBJECT,
                                        DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, acl, nullptr);
        LocalFree(acl);
        if (r != ERROR_SUCCESS || !acl_private(folder, sid, true)) return false;
    }
    for (const std::wstring& f : files) {
        if (!exists(f) || acl_private(f, sid, false)) continue;
        ACL empty;
        if (!InitializeAcl(&empty, sizeof empty, ACL_REVISION)) return false;
        DWORD r = SetNamedSecurityInfoW(const_cast<LPWSTR>(f.c_str()), SE_FILE_OBJECT,
                                        DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, &empty, nullptr);
        if (r != ERROR_SUCCESS || !acl_private(f, sid, false)) return false;
    }
    return true;
}

// A file time as ms since 1970; below 0 for the time 0, which a file system without times gives.
int64_t unix_ms(const FILETIME& ft) {
    uint64_t t = (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return (static_cast<int64_t>(t) - 116444736000000000ll) / 10000ll;
}

int64_t real_now_ms() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    return unix_ms(ft);
}

int64_t wall_ms() {
    int64_t f = fake_now();
    return f != 0 ? f : real_now_ms();
}

int64_t tick_ms() { return static_cast<int64_t>(GetTickCount64()) + ahead_ms(); }

using Clock = std::chrono::steady_clock;

int32_t micros_since(const Clock::time_point& t0) {
    return static_cast<int32_t>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0).count());
}

// ---- The store ----

struct CompactParams {
    int32_t request = 0;
    int64_t keep_after_ms = 0, clear_from_ms = 0, clear_to_ms = 0;
    int32_t what = 0;
    int32_t max_visits = 0;
    int64_t now_ms = 0;
    // One visit to drop: its place in the file, its address and its second (drop_at -1: none).
    int64_t drop_at = -1;
    uint32_t drop_id = 0, drop_time = 0;
    // The file epoch drop_at is from (0: not checked); a queued drop from an older epoch is stale.
    uint32_t drop_epoch = 0;
};

// What the compaction thread works from, and what it found.
struct CompactJob {
    CompactParams params;
    HANDLE source = nullptr;
    uint64_t source_size = 0;
    std::wstring new_path;
    std::vector<Url> rows;  // the rows as they were when it began
    std::vector<Span> downloads;
    const char* text = nullptr;
    const uint8_t* download_bytes = nullptr;
    double epoch = 0;

    struct Cleared {
        uint32_t id, visits, typed, last;
        double score;
    };
    bool ok = false;
    uint64_t new_size = 0;
    uint64_t kept_visits = 0;
    std::vector<uint32_t> dropped;  // ascending
    std::vector<uint32_t> dropped_downloads;
    // What a clear took out: visits in its range, and addresses left with none.
    uint32_t clear_visits = 0;
    uint32_t clear_addresses = 0;
    std::vector<Cleared> cleared;   // addresses that keep some visits after a clear
};

struct BuiltIndex {
    Index hosts, words;
};

struct ClearCounts {
    int32_t visits = 0, addresses = 0, downloads = 0;
};

struct Item {
    enum Kind { Visit, Title, Query, Remove, Download, Downloads, Compact, Idle, Keep, Close, CompactDone, IndexDone, Visits, RemoveVisit, Import, ImportEnd } kind = Visit;
    int32_t request = 0;
    std::string url, title, from;  // Visit, Title, Remove; UTF-8
    std::string text, extra;       // Query; UTF-8, extra newline-joined
    std::vector<uint8_t> row;      // Download: its row; request is its id
    int64_t time_ms = 0;           // Visit: when; Query: now
    int32_t transition = 0, source = 0;
    int32_t mode = 0;
    bool idle = false;
    bool urgent = false;           // Download: flushed to disk at once
    int32_t days = 0;              // Keep
    bool has_cursor = false;       // Visits: below the cursor (cursor_sec, cursor_off) or from the top
    int64_t cursor_sec = 0, cursor_off = 0;
    int32_t limit = 0;             // Visits: rows wanted
    int64_t visit_off = 0, visit_sec = 0;  // RemoveVisit: the record's place and its second
    uint32_t epoch = 0;            // RemoveVisit: the file epoch the place is from (0: not checked)
    CompactParams compact;
    std::shared_ptr<BuiltIndex> index;
};

struct Cand {
    int group;
    double frec;
    uint32_t id;
};

bool better(const Cand& a, const Cand& b) {
    if (a.group != b.group) return a.group < b.group;
    if (a.frec != b.frec) return a.frec > b.frec;
    return a.id < b.id;
}

bool newer(const Cand& a, const Cand& b) {
    if (a.frec != b.frec) return a.frec > b.frec;
    return a.id < b.id;
}

// The best `limit` candidates, in order.
struct Top {
    size_t limit;
    bool (*less)(const Cand&, const Cand&);
    size_t n = 0;
    Cand c[HISTORY_ROWS];

    void push(const Cand& x) {
        if (n == limit && !less(x, c[n - 1])) return;
        size_t i = n < limit ? n++ : limit - 1;
        while (i > 0 && less(x, c[i - 1])) {
            c[i] = c[i - 1];
            --i;
        }
        c[i] = x;
    }
};

struct SideVisits {
    uint32_t visits = 0, typed = 0, last = 0;
    double score = 0;
};

struct Store : std::enable_shared_from_this<Store> {
    std::wstring folder, main_path, new_path, bak_path, bad_path, clear_path;
    wv_store_fn cb = nullptr;
    void* user = nullptr;
    HWND poster = nullptr;
    std::atomic<bool> detached{false};

    std::thread worker;
    std::mutex mu;
    std::condition_variable cv;
    std::deque<Item> q;
    std::atomic<int32_t> latest_query{0};

    std::mutex results_mu;
    std::map<int32_t, Bytes> results;
    // What each finished clear removed, until the host reads it.
    std::mutex counts_mu;
    std::map<int32_t, ClearCounts> counts;
    // What each finished import added and skipped, until the host reads it.
    std::map<int32_t, ImportCounts> imports;

    // Worker only.
    Mem m;
    HANDLE file = INVALID_HANDLE_VALUE;
    uint64_t file_size = 0;
    // Goes up on every rewrite of the file: the places of visits are only good within one epoch.
    uint32_t file_epoch = 1;
    bool memory_only = false;
    bool write_ok = true;
    bool dirty = false;
    bool noted_full = false;
    bool dead = false;
    bool closing = false;
    bool idle = false;
    bool cleanup_pending = false;
    int64_t last_flush = 0;
    int64_t opened_tick = 0;
    int64_t last_scheduled_ms = 0;
    // When the next scheduled check is due (wall clock): a day after the last check that ran.
    int64_t next_check_ms = 0;
    int32_t keep_days = KEEP_UNTOLD;  // 0: no limit; with none, or untold, nothing goes for its age
    uint32_t work = 0;
    Bytes wbuf;
    // The records of the import batch being built (kept apart from wbuf, which live visits clear).
    Bytes ibuf;
    // The batch being built by imports: what it has added and skipped so far.
    uint32_t import_added = 0, import_skipped = 0;

    bool compacting = false;
    // Whether the compaction that ended last did its work.
    bool last_ok = false;
    Bytes side;
    std::vector<uint32_t> touched;
    std::vector<uint8_t> touched_flag;
    uint64_t side_visits = 0;
    CompactParams running;
    std::deque<CompactParams> waiting;
    std::thread compactor;
    std::atomic<bool> cancel{false};
    Clock::time_point compact_start;
    std::shared_ptr<CompactJob> job;

    bool building = false;
    uint32_t build_rows = 0;
    std::vector<uint32_t> changed_in_build;
    std::thread indexer;
    std::atomic<bool> stop_index{false};

    std::atomic<int32_t> s_urls{0}, s_visits{0}, s_downloads{0}, s_compactions{0}, s_open_us{0}, s_compaction_us{0};
    std::atomic<int32_t> s_read_us{0}, s_replay_us{0}, s_table_us{0}, s_index_us{0}, s_stopped{0}, s_index_builds{0};
    std::atomic<int64_t> s_file{0}, s_store_bytes{0};

    void post(int32_t kind, int32_t request, int32_t value) {
        auto self = shared_from_this();
        auto* fn = new std::function<void()>([self, kind, request, value] {
            if (!self->detached.load() && self->cb) self->cb(self->user, kind, request, value);
        });
        if (!PostMessageW(poster, WM_WV_CALL, 0, reinterpret_cast<LPARAM>(fn))) delete fn;
    }

    void enqueue(Item it) {
        {
            std::lock_guard<std::mutex> lk(mu);
            q.push_back(std::move(it));
        }
        cv.notify_one();
    }

    void publish_stats() {
        s_urls = static_cast<int32_t>(m.alive);
        s_visits = static_cast<int32_t>(m.visit_records);
        s_downloads = static_cast<int32_t>(m.download_count);
        s_file = static_cast<int64_t>(file_size);
        s_store_bytes = static_cast<int64_t>(m.bytes() + wbuf.capacity() + side.capacity() + touched.capacity() * 4 + touched_flag.capacity());
    }

    // ---- The worker's life ----

    void run() {
        do_open();
        for (;;) {
            Item it;
            bool have = false;
            const int64_t due = next_due_tick();
            {
                std::unique_lock<std::mutex> lk(mu);
                auto ready = [&] { return !q.empty(); };
                if (due < 0) cv.wait(lk, ready);
                else cv.wait_for(lk, std::chrono::milliseconds(std::max<int64_t>(0, due - tick_ms())), ready);
                if (!q.empty()) {
                    it = std::move(q.front());
                    q.pop_front();
                    have = true;
                }
            }
            if (dead) break;
            if (have && !handle(it)) break;
            if (dead) break;
            tick();
        }
        shutdown();
    }

    bool handle(Item& it) {
        switch (it.kind) {
        case Item::Visit: do_visit(it); break;
        case Item::Import: do_import(it); break;
        case Item::ImportEnd: do_import_end(it); break;
        case Item::Title: do_title(it); break;
        case Item::Query: do_query(it); break;
        case Item::Remove: do_remove(it); break;
        case Item::Visits: do_visits(it); break;
        case Item::RemoveVisit: do_remove_visit(it); break;
        case Item::Download: do_download(it); break;
        case Item::Downloads: do_downloads(it); break;
        case Item::Compact: request_compaction(it.compact); break;
        case Item::Idle:
            idle = it.idle;
            tick();
            break;
        case Item::Keep:
            keep_days = it.days;
            tick();
            break;
        case Item::Close: return false;
        case Item::CompactDone: finish_compaction(); break;
        case Item::IndexDone: finish_index(it); break;
        }
        return true;
    }

    void tick() {
        if (dirty && file != INVALID_HANDLE_VALUE && tick_ms() - last_flush >= FLUSH_MS) flush();
        maybe_schedule();
    }

    // The tick of the next flush or scheduled check that no item will announce, or -1 when none
    // is due. Mirrors the conditions tick() checks, so a wait ends exactly when tick() acts.
    int64_t next_due_tick() const {
        int64_t due = -1;
        auto at = [&](int64_t when) {
            if (due < 0 || when < due) due = when;
        };
        if (dirty && file != INVALID_HANDLE_VALUE) at(last_flush + FLUSH_MS);
        if (idle && !compacting && waiting.empty() && writing()) {
            if (tick_ms() < opened_tick + SCHEDULE_AFTER_OPEN_MS) at(opened_tick + SCHEDULE_AFTER_OPEN_MS);
            else at(tick_ms() + std::max<int64_t>(0, next_check_ms - wall_ms()));
        }
        return due;
    }

    void flush() {
        if (file != INVALID_HANDLE_VALUE) FlushFileBuffers(file);
        dirty = false;
        last_flush = tick_ms();
    }

    void stop_indexer() {
        stop_index = true;
        if (indexer.joinable()) indexer.join();
        building = false;
    }

    // What a quit spends at most on clears that were still waiting.
    static constexpr int SHUTDOWN_CLEAR_MS = 1500;
    // How often a marker that will not go is tried, and the pause between two tries.
    static constexpr int MARKER_TRIES = 5;
    static constexpr int MARKER_PAUSE_MS = 20;
    // The pauses between the tries of a log another program holds, 500 ms in all.
    static constexpr int OPEN_PAUSES_MS[] = {10, 20, 40, 80, 150, 200};

    static bool is_clear(int32_t what) {
        return (what & (WV_COMPACT_CLEAN | WV_COMPACT_CLEAR | WV_COMPACT_CLEAR_DOWNLOADS)) != 0;
    }

    // Waits for the running compaction until `until`, stops it if it is not done by then, and
    // ends it here; last_ok says whether it did its work. Its CompactDone item is dropped, as
    // nothing else may end it a second time.
    void end_running(Clock::time_point until) {
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait_until(lk, until, [&] {
                return std::any_of(q.begin(), q.end(), [](const Item& i) { return i.kind == Item::CompactDone; });
            });
        }
        cancel = true;
        finish_compaction();
        std::lock_guard<std::mutex> lk(mu);
        q.erase(std::remove_if(q.begin(), q.end(), [](const Item& i) { return i.kind == Item::CompactDone; }), q.end());
    }

    void shutdown() {
        closing = true;
        stop_indexer();
        const auto until = Clock::now() + std::chrono::milliseconds(SHUTDOWN_CLEAR_MS);
        // A removal or a clear is finished, so what was removed does not stay on disk; the
        // clears that waited behind a running compaction are short and run to their end too.
        std::vector<CompactParams> todo;
        const bool finish_running = compacting && !dead && is_clear(running.what);
        if (finish_running) todo.push_back(running);
        for (const CompactParams& p : waiting) {
            if (is_clear(p.what)) todo.push_back(p);
        }
        waiting.clear();
        // Written first, so a clear that a quit cuts short is still made at the next start,
        // before anything is read.
        const bool marked = !todo.empty() && !dead && writing();
        if (marked) save_clear_marker(todo);
        if (compacting) {
            if (finish_running) {
                end_running(until);
                if (last_ok && !dead) {
                    todo.erase(todo.begin());
                    if (marked) sync_clear_marker(todo, until);
                }
            } else {
                cancel = true;
                if (compactor.joinable()) compactor.join();
                DeleteFileW(new_path.c_str());
                compacting = false;
                // Its CompactDone is dropped too, or the first clear below would take it for its own.
                std::lock_guard<std::mutex> lk(mu);
                q.erase(std::remove_if(q.begin(), q.end(), [](const Item& i) { return i.kind == Item::CompactDone; }), q.end());
            }
        }
        if (!todo.empty()) {
            std::vector<CompactParams> left;
            for (size_t i = 0; i < todo.size(); ++i) {
                const CompactParams p = todo[i];
                if (dead || !writing() || Clock::now() >= until) {
                    left.push_back(p);
                    continue;
                }
                start_compaction(p);
                if (!compacting) {
                    left.push_back(p);
                    continue;
                }
                end_running(until);
                if (dead || !last_ok) {
                    left.push_back(p);
                    continue;
                }
                // A clear that is done is not made again: the marker lists only what is left.
                if (marked) {
                    std::vector<CompactParams> rest = left;
                    rest.insert(rest.end(), todo.begin() + static_cast<std::ptrdiff_t>(i) + 1, todo.end());
                    sync_clear_marker(rest, until);
                }
            }
            todo = left;
        }
        if (marked) sync_clear_marker(todo, until);
        if (file != INVALID_HANDLE_VALUE) {
            if (!dead) FlushFileBuffers(file);
            CloseHandle(file);
            file = INVALID_HANDLE_VALUE;
        }
    }

    // The clears still to make, kept in a file of their own: the range and what to clear, no
    // address. A range ends no later than now, however far the clear reached: what is visited
    // after this is not what the user asked to clear, and a marker that outlives its clear is
    // read again. A visit made by now is inside, as its time is rounded down to its second and
    // the end is part of the range.
    void save_clear_marker(const std::vector<CompactParams>& list) {
        const int64_t now = wall_ms();
        Bytes b;
        for (const CompactParams& p : list) {
            const int64_t to = std::min(p.clear_to_ms, now);
            put_bytes(b, &p.clear_from_ms, 8);
            put_bytes(b, &to, 8);
            put_bytes(b, &p.what, 4);
        }
        HANDLE h = CreateFileW(clear_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        write_at(h, 0, b.data(), b.size());
        FlushFileBuffers(h);
        CloseHandle(h);
    }

    // The marker holds the clears still to make: it is rewritten as each one is done, and goes
    // when none is left; no wait for that passes `until`.
    void sync_clear_marker(const std::vector<CompactParams>& list, Clock::time_point until) {
        if (dead) return;
        if (list.empty()) drop_clear_marker(until);
        else save_clear_marker(list);
    }

    // Deletes the marker. Another program that reads it (a virus scanner, a backup) can refuse
    // that for a moment, so it is tried a few times. A program that keeps it open often lets it
    // be written all the same: it is then left empty, which lists no clear.
    void drop_clear_marker(Clock::time_point until) {
        const auto pause = std::chrono::milliseconds(MARKER_PAUSE_MS);
        for (int tried = 0; tried < MARKER_TRIES; ++tried) {
            if (tried > 0) {
                if (Clock::now() + pause > until) break;
                Sleep(MARKER_PAUSE_MS);
            }
            if (DeleteFileW(clear_path.c_str())) return;
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return;
        }
        HANDLE h = CreateFileW(clear_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        FlushFileBuffers(h);
        CloseHandle(h);
    }

    // Runs the clears an earlier quit left, to their end; the marker goes when all worked. A
    // range ends no later than the marker's last write, as a marker of an older version can hold
    // an end in the year 2100. The marker is written at a quit, after the last visit, or here,
    // before the first, so that moment parts what the user asked to clear from what was visited
    // later, however often the marker is read.
    void run_clear_marker() {
        if (!exists(clear_path)) return;
        HANDLE h = CreateFileW(clear_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        Bytes b(static_cast<size_t>(std::min<uint64_t>(file_size_of(h), 4000)));
        DWORD got = 0;
        bool read = b.empty() || ReadFile(h, b.data(), static_cast<DWORD>(b.size()), &got, nullptr);
        FILETIME wrote{};
        int64_t written = GetFileTime(h, nullptr, nullptr, &wrote) ? unix_ms(wrote) : 0;
        if (written <= 0) written = wall_ms();
        CloseHandle(h);
        if (!read || got != b.size() || b.size() % 20 != 0) {
            DeleteFileW(clear_path.c_str());
            return;
        }
        if (!writing()) return;
        std::vector<CompactParams> list;
        for (size_t at = 0; at < b.size(); at += 20) {
            CompactParams p;
            memcpy(&p.clear_from_ms, &b[at], 8);
            memcpy(&p.clear_to_ms, &b[at + 8], 8);
            memcpy(&p.what, &b[at + 16], 4);
            p.clear_to_ms = std::min(p.clear_to_ms, written);
            if (is_clear(p.what)) list.push_back(p);
        }
        auto soon = [] { return Clock::now() + std::chrono::milliseconds(SHUTDOWN_CLEAR_MS); };
        while (!list.empty()) {
            const CompactParams p = list.front();
            start_compaction(p);
            if (!compacting) return;
            end_running(Clock::now() + std::chrono::hours(1));
            if (dead || !last_ok) return;
            list.erase(list.begin());
            sync_clear_marker(list, soon());
        }
        sync_clear_marker(list, soon());
    }

    // A kill, as the tests make it: the file is let go as it is.
    void die() {
        dead = true;
        cancel = true;
        stop_indexer();
        if (compactor.joinable()) compactor.join();
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            file = INVALID_HANDLE_VALUE;
        }
        compacting = false;
    }

    // ---- Open ----

    bool try_open_main(DWORD disposition) {
        file = CreateFileW(main_path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
        return file != INVALID_HANDLE_VALUE;
    }

    // Opens the log for this store alone. Another program that reads it (a virus scanner, a
    // backup) can refuse that for a moment, so it is tried again within OPEN_PAUSES_MS; any
    // other error ends it at once.
    bool open_main(DWORD disposition) {
        for (int pause : OPEN_PAUSES_MS) {
            if (try_open_main(disposition)) return true;
            const DWORD err = GetLastError();
            if (err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION && err != ERROR_ACCESS_DENIED) return false;
            Sleep(static_cast<DWORD>(pause));
        }
        return try_open_main(disposition);
    }

    void close_main() {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }

    // Makes the open file hold exactly content.
    bool fill_file(const uint8_t* data, size_t n) {
        if (!write_at(file, 0, data, n) || !cut_at(file, n)) return false;
        file_size = n;
        return true;
    }

    // Sets the file aside as .bad and starts a new one from prefix (a header when empty).
    bool set_aside(const Bytes& prefix) {
        close_main();
        if (!MoveFileExW(main_path.c_str(), bad_path.c_str(), MOVEFILE_REPLACE_EXISTING)) return false;
        Bytes header;
        const Bytes* content = &prefix;
        if (prefix.empty()) {
            put_header(header);
            content = &header;
        }
        return open_main(CREATE_NEW) && fill_file(content->data(), content->size());
    }

    void do_open() {
        auto t0 = Clock::now();
        if (!m.init()) memory_only = true;
        m.epoch = static_cast<double>(wall_ms()) / 1000.0;
        int code = open_store();
        opened_tick = tick_ms();
        cleanup_pending = m.live_removes > 0;
        publish_stats();
        s_open_us = micros_since(t0);
        last_flush = tick_ms();
        run_clear_marker();
        post(WV_STORE_OPENED, 0, code);
    }

    int open_store() {
        if (folder.empty() || memory_only) {
            memory_only = true;
            return 6;
        }
        if (!is_folder(folder)) {
            if (exists(folder)) {
                memory_only = true;
                return 6;
            }
            SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
            if (!is_folder(folder)) {
                memory_only = true;
                return 6;
            }
        }
        if (!make_private(folder, {main_path, bak_path, bad_path})) {
            memory_only = true;
            return 5;
        }
        DeleteFileW(new_path.c_str());
        if (!open_main(OPEN_ALWAYS)) {
            memory_only = true;
            return 6;
        }
        uint64_t size = file_size_of(file);
        if (size == 0) {
            Bytes h;
            put_header(h);
            if (!fill_file(h.data(), h.size())) return fail_to_memory();
            return 1;
        }
        auto t0 = Clock::now();
        View view;
        if (!view.open(file, size)) return fail_to_memory();
        s_read_us = micros_since(t0);
        HeaderState hs = check_header(view.data, static_cast<size_t>(size));
        if (hs == HEADER_SHORT) {
            view.close();
            Bytes h;
            put_header(h);
            if (!fill_file(h.data(), h.size())) return fail_to_memory();
            return 1;
        }
        if (hs == HEADER_BAD) {
            view.close();
            if (!set_aside(Bytes())) return fail_to_memory();
            return 4;
        }
        t0 = Clock::now();
        size_t good = 0;
        WalkEnd end = m.replay(view.data, static_cast<size_t>(size), static_cast<double>(wall_ms()) / 1000.0, good);
        s_replay_us = micros_since(t0);
        int code = 0;
        if (end == WALK_BAD) {
            Bytes prefix(view.data, view.data + good);
            view.close();
            if (!set_aside(prefix)) return fail_to_memory();
            code = 3;
        } else {
            // The view goes before the file can be cut.
            view.close();
            file_size = size;
            if (end == WALK_TORN) {
                code = (m.alive == 0 && m.download_count == 0 && m.visit_records == 0) ? 1 : 2;
                if (!cut_at(file, good)) return fail_to_memory();
                file_size = good;
            }
        }
        build_memory();
        return code;
    }

    void build_memory() {
        auto t0 = Clock::now();
        m.table_rebuild();
        s_table_us = micros_since(t0);
        t0 = Clock::now();
        build_indexes(m.rows.data(), m.rows.size(), m.text.data(), m.host_index, m.word_index, nullptr);
        m.delta.clear();
        s_index_us = micros_since(t0);
    }

    int fail_to_memory() {
        close_main();
        memory_only = true;
        build_memory();
        return 6;
    }

    // ---- Writes ----

    bool writing() const { return !memory_only && write_ok && file != INVALID_HANDLE_VALUE && !dead; }

    void write_records(const Bytes& buf) {
        if (compacting) side.insert(side.end(), buf.begin(), buf.end());
        if (!writing()) return;
        if (abandon_at(1)) {
            write_at(file, file_size, buf.data(), buf.size() / 2);
            die();
            return;
        }
        const bool full = disk_full();
        if (full || !write_at(file, file_size, buf.data(), buf.size())) {
            DWORD err = full ? ERROR_DISK_FULL : GetLastError();
            write_ok = false;
            cut_at(file, file_size);
            if (!noted_full && (err == ERROR_DISK_FULL || err == ERROR_HANDLE_DISK_FULL || err == ERROR_DISK_QUOTA_EXCEEDED)) {
                noted_full = true;
                post(WV_STORE_NOTE, 0, 1);
            }
            return;
        }
        file_size += buf.size();
        dirty = true;
    }

    void touch(uint32_t id) {
        if (!compacting) return;
        if (touched_flag.size() <= id) touched_flag.resize(id + 1024, 0);
        if (!touched_flag[id]) {
            touched_flag[id] = 1;
            touched.push_back(id);
        }
    }

    void changed(uint32_t id) {
        m.to_delta(id);
        if (building) changed_in_build.push_back(id);
    }

    void url_record(Bytes& buf, uint32_t id, bool with_host) {
        const Url& u = m.row(id);
        RowText r = m.text_of_row(u);
        Span h = host_span(u, m.text.data());
        std::string_view host = with_host ? std::string_view(m.text.data() + h.at, h.len) : std::string_view();
        rec_url(buf, id, 0, 0, 0, host, r.url, r.title);
    }

    void do_visit(Item& it) {
        Bytes& buf = wbuf;
        buf.clear();
        visit_into(it, buf, nullptr);
        write_records(buf);
        if (m.delta.size() > DELTA_REBUILD && !building) start_index_build();
        publish_stats();
    }

    // An imported visit: written into the batch unless its key is already in the log. The batch
    // is written by do_import_end.
    void do_import(Item& it) {
        ImportKey key;
        sha256_16(it.extra, key.b);
        if (m.has_key(key)) {
            ++import_skipped;
            return;
        }
        if (visit_into(it, ibuf, &key)) ++import_added;
        else ++import_skipped;
    }

    // Writes the batch of the imports since the last one, flushes it, and tells the host what it
    // did with the request's id.
    void do_import_end(Item& it) {
        write_records(ibuf);
        ibuf.clear();
        if (m.delta.size() > DELTA_REBUILD && !building) start_index_build();
        publish_stats();
        {
            std::lock_guard<std::mutex> lk(counts_mu);
            imports[it.request] = ImportCounts{import_added, import_skipped};
        }
        import_added = import_skipped = 0;
        post(WV_STORE_DONE, it.request, 1);
    }

    // Adds the visit of it to buf: its address (made when new) and its visit record. key, when
    // given, makes it an import record and the key is kept. False when the address cannot be made.
    bool visit_into(Item& it, Bytes& buf, const ImportKey* key) {
        uint32_t id = m.find(it.url);
        if (id == 0) {
            Url* u = m.rows.grow(1);
            if (!u) return false;
            id = static_cast<uint32_t>(m.rows.size());
            if (!m.make(*u, it.url, it.title)) {
                *u = Url{};
                return false;
            }
            m.table_insert(id);
            changed(id);
            url_record(buf, id, true);
            touch(id);
        } else if (!it.title.empty() && it.title != m.text_of_row(m.row(id)).title) {
            if (m.retitle(m.row(id), it.title)) {
                changed(id);
                url_record(buf, id, false);
                touch(id);
            }
        }
        uint32_t from = it.from.empty() ? 0 : m.find(it.from);
        uint32_t sec = static_cast<uint32_t>(it.time_ms < 0 ? 0 : it.time_ms / 1000);
        bool typed = it.transition == 1;
        if (key) {
            rec_import(buf, REC_IMPORT, id, sec, static_cast<uint8_t>(it.transition), key->b, it.text);
            m.remember_key(key->b);
        } else {
            rec_visit(buf, REC_VISIT, id, sec, static_cast<uint8_t>(it.transition), static_cast<uint8_t>(it.source), from);
        }
        touch(id);
        Url& u = m.row(id);
        ++u.visits;
        if (typed) ++u.typed;
        if (sec > u.last) u.last = sec;
        u.score += (typed ? 2.0 : 1.0) * std::exp2((sec - m.epoch) / HALF_LIFE_SEC);
        ++m.hosts.sums[u.host];
        ++m.visit_records;
        if (static_cast<int64_t>(sec) * 1000 < wall_ms() - static_cast<int64_t>(SCORE_DAYS) * DAY_MS) ++m.old_visits;
        if (compacting) ++side_visits;
        return true;
    }

    void do_title(Item& it) {
        uint32_t id = m.find(it.url);
        if (id == 0 || it.title.empty()) return;
        Url& u = m.row(id);
        if (m.text_of_row(u).title == it.title) return;
        if (!m.retitle(u, it.title)) return;
        changed(id);
        Bytes& buf = wbuf;
        buf.clear();
        url_record(buf, id, false);
        touch(id);
        write_records(buf);
        publish_stats();
    }

    void do_download(Item& it) {
        uint32_t id = static_cast<uint32_t>(it.request);
        Bytes& buf = wbuf;
        buf.clear();
        rec_download(buf, id, it.row.data(), it.row.size());
        // What replay applies: the payload, after the 5-byte head and before the 4-byte sum.
        if (!m.apply_download(buf.data() + 5, static_cast<uint32_t>(buf.size() - 9))) return;
        write_records(buf);
        if (it.urgent) flush();
        publish_stats();
    }

    // Every download row there is: u32 count, then per row u32 id, u32 length, the row.
    void do_downloads(Item& it) {
        Bytes out;
        uint32_t n = 0;
        put32(out, 0);
        for (size_t id = 0; id < m.downloads.size(); ++id) {
            const Span& sp = m.downloads[id];
            if (sp.at == NONE) continue;
            put32(out, static_cast<uint32_t>(id));
            put32(out, sp.len);
            put_bytes(out, m.download_bytes.data() + sp.at, sp.len);
            ++n;
        }
        memcpy(&out[0], &n, 4);
        {
            std::lock_guard<std::mutex> lk(results_mu);
            results[it.request] = std::move(out);
        }
        post(WV_STORE_DOWNLOADS, it.request, static_cast<int32_t>(n));
    }

    void do_remove(Item& it) {
        uint32_t id = m.find(it.url);
        if (id == 0) {
            post(WV_STORE_DONE, it.request, 0);
            return;
        }
        m.drop(id);
        Bytes& buf = wbuf;
        buf.clear();
        rec_remove(buf, id);
        touch(id);
        write_records(buf);
        ++m.live_removes;
        publish_stats();
        if (!writing()) {
            post(WV_STORE_DONE, it.request, 0);
            return;
        }
        CompactParams p;
        p.request = it.request;
        p.what = WV_COMPACT_CLEAN;
        request_compaction(p);
    }

    // The visits a page asks for, newest first: by second, then by place in the file, and below the
    // cursor when there is one. They are read from the file through a view (this thread is its only
    // writer), so no visit is kept in memory.
    void do_visits(Item& it) {
        struct Hit {
            int64_t sec;
            int64_t off;
            uint32_t id;
            uint8_t transition;
        };
        std::vector<Hit> hits;
        if (writing() && file_size > HEADER_SIZE) {
            View view;
            if (view.open(file, file_size)) {
                const uint8_t* d = view.data;
                walk_known(d, static_cast<size_t>(file_size), HEADER_SIZE, [&](uint8_t type, const uint8_t* b, uint32_t len) -> bool {
                    if (!is_visit_type(type)) return true;
                    if (len < 14) return true;
                    const uint32_t id = rd32(b);
                    if (!m.alive_id(id)) return true;
                    const int64_t sec = rd32(b + 4);
                    const int64_t off = static_cast<int64_t>(b - d) - 5;
                    if (it.has_cursor && !(sec < it.cursor_sec || (sec == it.cursor_sec && off < it.cursor_off))) return true;
                    hits.push_back({sec, off, id, b[8]});
                    return true;
                });
                view.close();
            }
        }
        const size_t take = std::min<size_t>(hits.size(), static_cast<size_t>(it.limit));
        std::partial_sort(hits.begin(), hits.begin() + take, hits.end(), [](const Hit& a, const Hit& b) {
            return a.sec != b.sec ? a.sec > b.sec : a.off > b.off;
        });
        hits.resize(take);
        Bytes out;
        put32(out, static_cast<uint32_t>(take));
        put32(out, file_epoch);
        for (const Hit& h : hits) {
            put_bytes(out, &h.off, 8);
            put_bytes(out, &h.sec, 8);
            put8(out, h.transition);
            RowText r = m.text_of_row(m.row(h.id));
            put_wide(out, r.url);
            put_wide(out, r.title);
        }
        {
            std::lock_guard<std::mutex> lk(results_mu);
            results[it.request] = std::move(out);
        }
        post(WV_STORE_VISITS, it.request, static_cast<int32_t>(take));
    }

    // Removes one visit, named by its place in the file: the record there must be a visit of this
    // address at this second, or nothing is removed. The compaction that follows leaves that visit
    // out, takes the address's counters from what is left, and deletes the backups.
    void do_remove_visit(Item& it) {
        // A place from an older epoch is stale: the file was rewritten since the page was read.
        if (it.epoch != 0 && it.epoch != file_epoch) {
            post(WV_STORE_DONE, it.request, 2);
            return;
        }
        const uint32_t id = m.find(it.url);
        bool found = false;
        if (id != 0 && writing() && it.visit_off >= HEADER_SIZE && static_cast<uint64_t>(it.visit_off) + 9 + 14 <= file_size) {
            View view;
            if (view.open(file, file_size)) {
                const uint8_t* rec = view.data + it.visit_off;
                const uint8_t* p = rec + 5;
                found = rd32(rec) >= 14 && is_visit_type(rec[4]) &&
                        rd32(p) == id && static_cast<int64_t>(rd32(p + 4)) == it.visit_sec;
                view.close();
            }
        }
        if (!found) {
            post(WV_STORE_DONE, it.request, 0);
            return;
        }
        CompactParams p;
        p.request = it.request;
        p.what = WV_COMPACT_CLEAR | WV_COMPACT_CLEAN;
        p.clear_from_ms = 1;
        p.clear_to_ms = 0;
        p.drop_at = it.visit_off;
        p.drop_id = id;
        p.drop_time = static_cast<uint32_t>(it.visit_sec);
        p.drop_epoch = it.epoch;
        request_compaction(p);
    }

    // ---- The index, rebuilt off the worker ----

    void start_index_build() {
        building = true;
        stop_index = false;
        changed_in_build.clear();
        build_rows = static_cast<uint32_t>(m.rows.size());
        auto rows = std::make_shared<std::vector<Url>>(m.rows.data(), m.rows.data() + build_rows);
        const char* text = m.text.data();
        auto self = shared_from_this();
        indexer = std::thread([self, rows, text] {
            auto built = std::make_shared<BuiltIndex>();
            Item done;
            done.kind = Item::IndexDone;
            if (build_indexes(rows->data(), rows->size(), text, built->hosts, built->words, &self->stop_index)) done.index = built;
            self->enqueue(std::move(done));
        });
    }

    void finish_index(Item& it) {
        if (indexer.joinable()) indexer.join();
        building = false;
        if (!it.index) return;
        m.host_index = std::move(it.index->hosts);
        m.word_index = std::move(it.index->words);
        // What came or changed meanwhile stays in the delta; the rest is in the new index.
        std::vector<uint32_t> keep;
        for (uint32_t id : m.delta) {
            m.row(id).flags = static_cast<uint8_t>(m.row(id).flags & ~ROW_DELTA);
            if (id > build_rows) keep.push_back(id);
        }
        keep.insert(keep.end(), changed_in_build.begin(), changed_in_build.end());
        m.delta.clear();
        for (uint32_t id : keep) {
            if (m.alive_id(id)) m.to_delta(id);
        }
        std::vector<uint32_t>().swap(changed_in_build);
        ++s_index_builds;
        publish_stats();
    }

    // ---- Queries ----

    bool cancelled(int32_t request) {
        if ((++work & 2047u) != 0 || latest_query.load() == request) return false;
        ++s_stopped;
        return true;
    }

    bool seen(uint32_t id) {
        if (m.mark[id] == m.serial) return true;
        m.mark[id] = m.serial;
        return false;
    }

    void next_serial() {
        if (m.mark.size() < m.rows.size() + 1) m.mark.resize(m.rows.size() + 1024, 0);
        if (++m.serial == 0) {
            std::fill(m.mark.begin(), m.mark.end(), 0);
            m.serial = 1;
        }
    }

    void do_query(Item& it) {
        const bool search = it.mode == 3;
        if (!search && it.request != latest_query.load()) return;
        std::string t = folded(it.text);
        double now_sec = static_cast<double>(it.time_ms) / 1000.0;
        // Every score decays by the same factor, from the store's epoch to now.
        double factor = std::exp2(-(now_sec - m.epoch) / HALF_LIFE_SEC);
        bool recent = it.mode == 1 || search;
        bool top_sites = it.mode == 2;
        Top top;
        top.limit = top_sites ? TOP_ROWS : (search ? HISTORY_ROWS : (it.mode == 1 ? RECENT_ROWS : SUGGEST_ROWS));
        top.less = recent ? newer : better;
        if (top_sites) {
            if (!collect_top(it.request, factor, top)) return;
        } else if (search) {
            collect_search(t, top);
        } else if (recent) {
            if (!collect_recent(it.request, t, top)) return;
        } else if (!t.empty()) {
            if (!collect(it.request, t, factor, top)) return;
        }

        Bytes out;
        put32(out, static_cast<uint32_t>(top.n));
        size_t extras_at = out.size();
        put32(out, 0);
        for (size_t k = 0; k < top.n; ++k) {
            const Cand& c = top.c[k];
            const Url& u = m.row(c.id);
            RowText r = m.text_of_row(u);
            put8(out, static_cast<uint8_t>(c.group));
            put8(out, 0);
            int64_t id = c.id;
            put_bytes(out, &id, 8);
            double f = u.score * factor;
            put_bytes(out, &f, 8);
            put32(out, u.visits);
            put32(out, u.typed);
            put32(out, static_cast<uint32_t>(std::max<int64_t>(0, m.hosts.sums[u.host])));
            int64_t last = static_cast<int64_t>(u.last) * 1000;
            put_bytes(out, &last, 8);
            put_wide(out, r.url);
            put_wide(out, r.title);
        }
        uint32_t extras = 0;
        std::string_view list(it.extra);
        while (!list.empty() && extras < MAX_EXTRA) {
            size_t e = list.find('\n');
            std::string_view one = list.substr(0, e);
            list = e == std::string_view::npos ? std::string_view() : list.substr(e + 1);
            if (one.empty()) continue;
            uint32_t id = m.find(one);
            double f = 0;
            uint32_t hv = 0;
            if (id != 0) {
                const Url& u = m.row(id);
                f = u.score * factor;
                hv = static_cast<uint32_t>(std::max<int64_t>(0, m.hosts.sums[u.host]));
            }
            put_bytes(out, &f, 8);
            put32(out, hv);
            put_wide(out, one);
            ++extras;
        }
        memcpy(&out[extras_at], &extras, 4);
        if (!search && it.request != latest_query.load()) return;
        {
            std::lock_guard<std::mutex> lk(results_mu);
            results[it.request] = std::move(out);
        }
        post(WV_STORE_ROWS, it.request, static_cast<int32_t>(top.n));
    }

    // Every address, by frecency, whatever the text: the candidates of the new tab's shortcuts.
    bool collect_top(int32_t request, double factor, Top& top) {
        for (uint32_t id = 1; id <= m.rows.size(); ++id) {
            const Url& u = m.row(id);
            if (!(u.flags & ROW_ALIVE)) continue;
            if (cancelled(request)) return false;
            top.push({1, u.score * factor, id});
        }
        return true;
    }

    // The addresses that hold every word of the text, in any order, in their address or title. A word of one or two
    // letters counts at the start of a word only.
    void collect_search(const std::string& t, Top& top) {
        const std::string form = search_form(t, true);
        std::vector<std::string_view> words;
        for (size_t i = 0; i < form.size();) {
            size_t e = form.find(' ', i);
            if (e == std::string::npos) e = form.size();
            if (e > i) words.push_back(std::string_view(form).substr(i, e - i));
            i = e + 1;
        }
        const size_t chars = chars_of(t);
        for (uint32_t id = 1; id <= m.rows.size(); ++id) {
            const Url& u = m.row(id);
            if (!(u.flags & ROW_ALIVE)) continue;
            RowText r = m.text_of_row(u);
            bool ok = words.empty() || group_of(t, chars, r.lurl, r.ltitle, u) > 0;
            if (!ok) {
                std::string url_form, title_form;
                std::string_view l = r.lurl, lt = r.ltitle;
                if (!is_ascii(l)) l = url_form = search_form(l, true);
                if (!is_ascii(lt)) lt = title_form = search_form(lt, true);
                ok = std::all_of(words.begin(), words.end(), [&](std::string_view w) {
                    if (chars_of(w) >= 3) return l.find(w) != std::string_view::npos || lt.find(w) != std::string_view::npos;
                    return word_start_in_title(lt, w) || word_start_in_url(l, u.scheme_end, w);
                });
            }
            if (ok) top.push({1, static_cast<double>(u.last), id});
        }
    }

    bool collect_recent(int32_t request, const std::string& t, Top& top) {
        size_t chars = chars_of(t);
        for (uint32_t id = 1; id <= m.rows.size(); ++id) {
            const Url& u = m.row(id);
            if (!(u.flags & ROW_ALIVE)) continue;
            if (cancelled(request)) return false;
            int g = 1;
            if (!t.empty()) {
                RowText r = m.text_of_row(u);
                g = group_of(t, chars, r.lurl, r.ltitle, u);
            }
            if (g > 0) top.push({g, static_cast<double>(u.last), id});
        }
        return true;
    }

    bool collect(int32_t request, const std::string& t, double factor, Top& top) {
        next_serial();
        const size_t chars = chars_of(t);
        bool plain = true;
        for (size_t i = 0; i < t.size();) {
            if (!is_alnum(next_cp(t, i))) {
                plain = false;
                break;
            }
        }
        size_t strong = 0;
        const char* text = m.text.data();
        auto consider = [&](uint32_t id, int g) {
            if (g <= 3) ++strong;
            top.push({g, m.row(id).score * factor, id});
        };
        auto check = [&](uint32_t id) {
            const Url& u = m.row(id);
            RowText r = m.text_of_row(u);
            int g = group_of(t, chars, r.lurl, r.ltitle, u);
            if (g > 0) consider(id, g);
        };
        auto from_posts = [&](const Index& index, std::string_view prefix, int fixed_group) -> bool {
            for (size_t s = index.lower(text, prefix); s < index.keys.size(); ++s) {
                const Span& k = index.keys[s];
                if (!starts(std::string_view(text + k.at, k.len), prefix)) break;
                for (uint32_t q = index.start[s]; q < index.start[s + 1]; ++q) {
                    if (cancelled(request)) return false;
                    uint32_t id = index.post[q];
                    const Url& u = m.row(id);
                    if (!(u.flags & ROW_ALIVE) || (u.flags & ROW_DELTA) || seen(id)) continue;
                    if (fixed_group > 0) consider(id, fixed_group);
                    else check(id);
                }
            }
            return true;
        };
        if (t[0] >= '0' && t[0] <= '9') {
            // Address words of digits only are not in the index.
            for (uint32_t id = 1; id <= m.rows.size(); ++id) {
                if (!(m.row(id).flags & ROW_ALIVE)) continue;
                if (cancelled(request)) return false;
                check(id);
            }
            return true;
        }
        if (plain) {
            if (!from_posts(m.host_index, t, 2)) return false;
            if (!from_posts(m.word_index, t, 3)) return false;
        } else {
            std::string_view rest(t);
            if (starts(rest, "http://")) rest.remove_prefix(7);
            else if (starts(rest, "https://")) rest.remove_prefix(8);
            std::string_view bare = rest;
            if (starts(bare, "www.")) bare.remove_prefix(4);
            if (!bare.empty() && !from_posts(m.host_index, bare, 0)) return false;
            if (!rest.empty() && rest != bare && !from_posts(m.host_index, rest, 0)) return false;
            size_t n = 0;
            for (size_t i = 0; i < t.size();) {
                if (!is_alnum(next_cp(t, i))) break;
                n = i;
            }
            if (n > 0 && !from_posts(m.word_index, std::string_view(t).substr(0, n), 0)) return false;
        }
        for (uint32_t id : m.delta) {
            if (!(m.row(id).flags & ROW_ALIVE) || seen(id)) continue;
            check(id);
        }
        if (chars >= 3 && strong < SUGGEST_ROWS) {
            const char* limit = text + m.text.bytes();
            for (uint32_t id = 1; id <= m.rows.size(); ++id) {
                const Url& u = m.row(id);
                if (!(u.flags & ROW_ALIVE)) continue;
                if (cancelled(request)) return false;
                if (!contains(text + lower_at(u), u.lurl_len, t, limit) || seen(id)) continue;
                check(id);
            }
        }
        return true;
    }

    // ---- Compaction ----

    void request_compaction(const CompactParams& p) {
        if (!writing()) {
            // A clear or a removal that nothing wrote did not happen.
            if (p.request != 0) post(WV_STORE_DONE, p.request, is_clear(p.what) ? 0 : 1);
            return;
        }
        if (compacting) {
            if (p.request != 0 || waiting.empty()) waiting.push_back(p);
            return;
        }
        start_compaction(p);
    }

    void start_compaction(const CompactParams& p) {
        running = p;
        running.now_ms = wall_ms();
        HANDLE dup = nullptr;
        if (!DuplicateHandle(GetCurrentProcess(), file, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS)) {
            if (p.request != 0) post(WV_STORE_DONE, p.request, 0);
            return;
        }
        auto j = std::make_shared<CompactJob>();
        j->params = running;
        j->source = dup;
        j->source_size = file_size;
        j->new_path = new_path;
        j->rows.assign(m.rows.data(), m.rows.data() + m.rows.size());
        j->downloads = m.downloads;
        j->text = m.text.data();
        j->download_bytes = m.download_bytes.data();
        j->epoch = m.epoch;
        job = j;
        compacting = true;
        compact_start = Clock::now();
        side.clear();
        touched.clear();
        std::fill(touched_flag.begin(), touched_flag.end(), static_cast<uint8_t>(0));
        side_visits = 0;
        cancel = false;
        auto self = shared_from_this();
        compactor = std::thread([self, j] {
            View view;
            if (view.open(j->source, j->source_size)) compact_job(*j, view.data, self->cancel);
            view.close();
            CloseHandle(j->source);
            Item done;
            done.kind = Item::CompactDone;
            self->enqueue(std::move(done));
        });
    }

    // Writes the new file from the rows as they were, the download rows and the visits of the
    // old file that stay, reading the old file through a view and writing in blocks.
    static void compact_job(CompactJob& j, const uint8_t* d, const std::atomic<bool>& cancel) {
        const CompactParams& p = j.params;
        const size_t n = static_cast<size_t>(j.source_size);
        const uint32_t N = static_cast<uint32_t>(j.rows.size());
        const uint32_t keep_after = static_cast<uint32_t>(std::max<int64_t>(0, p.keep_after_ms) / 1000);
        const bool trim = (p.what & WV_COMPACT_TRIM) != 0;
        const bool drop_old = (p.what & WV_COMPACT_DROP_ADDRESSES) != 0;
        const bool clear = (p.what & WV_COMPACT_CLEAR) != 0;
        const bool clear_downloads = (p.what & WV_COMPACT_CLEAR_DOWNLOADS) != 0;
        const double score_cutoff = static_cast<double>(p.now_ms) / 1000.0 - SCORE_DAYS * 86400.0;
        auto alive = [&](uint32_t id) { return id != 0 && id <= N && (j.rows[id - 1].flags & ROW_ALIVE); };
        // The place of a record's payload in the old file, where its record starts.
        auto at_of = [d](const uint8_t* b) -> int64_t { return static_cast<int64_t>(b - d) - 5; };
        // 0 drop, 1 keep, 2 cleared.
        auto first_rule = [&](uint32_t id, uint32_t time, int64_t off) -> int {
            if (!alive(id)) return 0;
            if (off == p.drop_at && id == p.drop_id && time == p.drop_time) return 2;
            if (trim && time < keep_after) return 0;
            if (clear) {
                int64_t ms = static_cast<int64_t>(time) * 1000;
                if (ms >= p.clear_from_ms && ms <= p.clear_to_ms) return 2;
            }
            return 1;
        };
        uint64_t records = 0;
        auto stopped = [&] { return (++records & 0xFFFF) == 0 && cancel.load(); };

        std::vector<uint32_t> cleared_visits, cleared_typed;
        if (clear) {
            cleared_visits.assign(N + 1, 0);
            cleared_typed.assign(N + 1, 0);
        }
        const bool cap = p.max_visits > 0;
        std::vector<uint32_t> times;
        uint64_t kept = 0;
        size_t good = 0;
        WalkEnd end = walk(d, n, good, [&](uint8_t type, const uint8_t* b, uint32_t len) -> bool {
            if (stopped()) return false;
            if (!is_visit_type(type)) return true;
            if (len < 14) return false;
            uint32_t id = rd32(b), time = rd32(b + 4);
            int r = first_rule(id, time, at_of(b));
            if (r == 2) {
                ++cleared_visits[id];
                if (b[8] == 1) ++cleared_typed[id];
            }
            if (r != 1) return true;
            ++kept;
            if (cap) times.push_back(time);
            return true;
        });
        if (end != WALK_OK || cancel.load()) return;
        if (clear) {
            for (uint32_t id = 1; id <= N; ++id) j.clear_visits += cleared_visits[id];
        }

        // Above the cap the oldest go: all before `cut`, and the first `at_cut` at it.
        bool capping = false;
        uint32_t cut = 0;
        uint64_t at_cut = 0;
        if (cap && kept > static_cast<uint64_t>(p.max_visits)) {
            size_t drop = static_cast<size_t>(kept - static_cast<uint64_t>(p.max_visits));
            std::nth_element(times.begin(), times.begin() + drop, times.end());
            cut = times[drop];
            size_t below = 0;
            for (uint32_t t : times) {
                if (t < cut) ++below;
            }
            at_cut = drop - below;
            capping = true;
        }
        std::vector<uint32_t>().swap(times);
        uint64_t at_cut_left = 0;
        auto kept_rule = [&](uint32_t id, uint32_t time, int64_t off) -> bool {
            if (first_rule(id, time, off) != 1) return false;
            if (capping) {
                if (time < cut) return false;
                if (time == cut && at_cut_left > 0) {
                    --at_cut_left;
                    return false;
                }
            }
            return true;
        };

        std::vector<uint32_t> kept_count, kept_last;
        std::vector<double> kept_score;
        if (clear) {
            kept_count.assign(N + 1, 0);
            kept_last.assign(N + 1, 0);
            kept_score.assign(N + 1, 0.0);
            at_cut_left = at_cut;
            bool whole = walk_known(d, n, HEADER_SIZE, [&](uint8_t type, const uint8_t* b, uint32_t) -> bool {
                if (stopped()) return false;
                if (!is_visit_type(type)) return true;
                uint32_t id = rd32(b), time = rd32(b + 4);
                if (!kept_rule(id, time, at_of(b))) return true;
                ++kept_count[id];
                if (time > kept_last[id]) kept_last[id] = time;
                if (time >= score_cutoff) kept_score[id] += (b[8] == 1 ? 2.0 : 1.0) * std::exp2((time - j.epoch) / HALF_LIFE_SEC);
                return true;
            });
            if (!whole) return;
        }

        std::vector<uint8_t> live(N + 1, 0);
        for (uint32_t id = 1; id <= N; ++id) {
            const Url& u = j.rows[id - 1];
            if (!(u.flags & ROW_ALIVE)) continue;
            bool keep = true;
            if (drop_old && u.last < keep_after) keep = false;
            if (clear && cleared_visits[id] > 0 && kept_count[id] == 0) {
                keep = false;
                ++j.clear_addresses;
            }
            live[id] = keep ? 1 : 0;
            if (!keep) j.dropped.push_back(id);
            else if (clear && cleared_visits[id] > 0) j.cleared.push_back({id, cleared_visits[id], cleared_typed[id], kept_last[id], kept_score[id]});
        }

        HANDLE h = CreateFileW(j.new_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        Bytes out;
        out.reserve(IO_BLOCK + (256u << 10));
        uint64_t written = 0;
        bool ok = true;
        auto spill = [&](bool all) {
            if (!ok || (!all && out.size() < IO_BLOCK) || out.empty()) return;
            ok = write_at(h, written, out.data(), out.size());
            written += out.size();
            out.clear();
        };
        put_header(out);
        uint32_t last_id = 0;
        for (uint32_t id = 1; id <= N && ok; ++id) {
            if (!live[id]) continue;
            while (id > last_id + ID_STEP) {
                last_id += ID_STEP;
                rec_remove(out, last_id);
            }
            last_id = id;
            const Url& u = j.rows[id - 1];
            RowText r = text_of(u, j.text);
            Span hs = host_span(u, j.text);
            uint32_t vc = u.visits, tc = u.typed, last = u.last;
            if (clear && cleared_visits[id] > 0) {
                vc = vc > cleared_visits[id] ? vc - cleared_visits[id] : 0;
                tc = tc > cleared_typed[id] ? tc - cleared_typed[id] : 0;
                last = kept_last[id];
            }
            rec_url(out, id, vc, tc, last, std::string_view(j.text + hs.at, hs.len), r.url, r.title);
            spill(false);
            if ((id & 0xFFFF) == 0 && cancel.load()) ok = false;
        }
        for (size_t id = 0; id < j.downloads.size() && ok; ++id) {
            const Span& s = j.downloads[id];
            if (s.at == NONE) continue;
            if (clear_downloads && s.len >= 8) {
                int64_t began;
                memcpy(&began, j.download_bytes + s.at, 8);
                if (began >= p.clear_from_ms && began <= p.clear_to_ms) {
                    j.dropped_downloads.push_back(static_cast<uint32_t>(id));
                    continue;
                }
            }
            rec_download(out, static_cast<uint32_t>(id), j.download_bytes + s.at, s.len);
            spill(false);
        }
        at_cut_left = at_cut;
        if (ok) {
            ok = walk_known(d, n, HEADER_SIZE, [&](uint8_t type, const uint8_t* b, uint32_t len) -> bool {
                if (stopped()) return false;
                if (!is_visit_type(type)) return true;
                uint32_t id = rd32(b), time = rd32(b + 4);
                if (!kept_rule(id, time, at_of(b)) || !live[id]) return true;
                // An imported visit keeps its key and label; the counters of its address stand.
                const bool import = is_import_type(type);
                size_t at = rec_begin(out, import ? REC_IMPORT0 : REC_VISIT0);
                put_bytes(out, b, import ? len : 14);
                rec_end(out, at);
                ++j.kept_visits;
                spill(false);
                return ok;
            });
        }
        spill(true);
        ok = ok && !cancel.load() && FlushFileBuffers(h) != 0;
        CloseHandle(h);
        if (!ok) {
            DeleteFileW(j.new_path.c_str());
            return;
        }
        j.new_size = written;
        int32_t stall = stall_ms();
        for (int32_t waited = 0; waited < stall && !cancel.load(); waited += 10) Sleep(10);
        j.ok = !cancel.load();
        if (!j.ok) DeleteFileW(j.new_path.c_str());
    }

    // Puts the new file in place of the old one, keeping the old as .bak. When ReplaceFileW
    // fails after moving the old file to .bak (ERROR_UNABLE_TO_MOVE_REPLACEMENT_2), the new
    // file takes the main name; after any other failure the main file is there again.
    bool swap_in() {
        bool swapped;
        int32_t fake = replace_fail();
        if (fake != 0) {
            if (fake == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2) MoveFileExW(main_path.c_str(), bak_path.c_str(), MOVEFILE_REPLACE_EXISTING);
            SetLastError(static_cast<DWORD>(fake));
            swapped = false;
        } else {
            swapped = ReplaceFileW(main_path.c_str(), new_path.c_str(), bak_path.c_str(), 0, nullptr, nullptr) != 0;
        }
        if (swapped) return true;
        DWORD err = GetLastError();
        if (err == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2) swapped = MoveFileExW(new_path.c_str(), main_path.c_str(), 0) != 0;
        if (!swapped && !exists(main_path)) MoveFileExW(bak_path.c_str(), main_path.c_str(), 0);
        if (!swapped) DeleteFileW(new_path.c_str());
        return swapped;
    }

    void finish_compaction() {
        if (compactor.joinable()) compactor.join();
        std::shared_ptr<CompactJob> j = job;
        job.reset();
        int32_t request = running.request;
        auto end_job = [&](bool ok) {
            last_ok = ok;
            compacting = false;
            side.clear();
            side.shrink_to_fit();
            if (request != 0) post(WV_STORE_DONE, request, ok ? 1 : 0);
            // A queued removal whose place went stale while it waited is answered stale, not run.
            while (!waiting.empty() && !dead && !closing) {
                CompactParams next = waiting.front();
                waiting.pop_front();
                if (next.drop_epoch != 0 && next.drop_epoch != file_epoch) {
                    if (next.request != 0) post(WV_STORE_DONE, next.request, 2);
                    continue;
                }
                start_compaction(next);
                break;
            }
        };
        if (!j || !j->ok) {
            DeleteFileW(new_path.c_str());
            end_job(false);
            return;
        }
        if (abandon_at(2)) {
            die();
            return;
        }
        // What was written meanwhile goes on the new file; an address the compaction dropped
        // and that was used meanwhile is made again first, as new.
        Bytes extra;
        for (uint32_t id : touched) {
            if (!std::binary_search(j->dropped.begin(), j->dropped.end(), id) || !m.alive_id(id)) continue;
            url_record(extra, id, true);
        }
        extra.insert(extra.end(), side.begin(), side.end());
        bool ok = true;
        if (!extra.empty()) {
            HANDLE h = CreateFileW(new_path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            ok = h != INVALID_HANDLE_VALUE && write_at(h, j->new_size, extra.data(), extra.size()) && FlushFileBuffers(h) != 0;
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
        if (!ok) {
            DeleteFileW(new_path.c_str());
            end_job(false);
            return;
        }
        FlushFileBuffers(file);
        close_main();
        if (abandon_at(3)) {
            MoveFileExW(new_path.c_str(), main_path.c_str(), MOVEFILE_REPLACE_EXISTING);
            die();
            return;
        }
        bool swapped = swap_in();
        if (swapped) {
            scan_log(main_path);
            ++file_epoch;
        }
        const bool clean = (running.what & (WV_COMPACT_CLEAN | WV_COMPACT_CLEAR | WV_COMPACT_CLEAR_DOWNLOADS)) != 0;
        if (swapped && clean) {
            DeleteFileW(bak_path.c_str());
            // The damaged copy goes only with what the user asked for, never with a scheduled clean.
            const bool user_asked = request != 0 || (running.what & (WV_COMPACT_CLEAR | WV_COMPACT_CLEAR_DOWNLOADS)) != 0;
            if (user_asked) DeleteFileW(bad_path.c_str());
        }
        if (swapped) apply_compaction(*j);
        if (!open_main(OPEN_EXISTING)) {
            memory_only = true;
            post(WV_STORE_NOTE, 0, 2);
            publish_stats();
            end_job(false);
            return;
        }
        file_size = file_size_of(file);
        if (!swapped) {
            publish_stats();
            end_job(false);
            return;
        }
        if (clean) cleanup_pending = false;
        dirty = false;
        last_flush = tick_ms();
        s_compaction_us = micros_since(compact_start);
        ++s_compactions;
        publish_stats();
        if (request != 0 && (running.what & (WV_COMPACT_CLEAR | WV_COMPACT_CLEAR_DOWNLOADS))) {
            std::lock_guard<std::mutex> lk(counts_mu);
            ClearCounts c;
            c.visits = static_cast<int32_t>(j->clear_visits);
            c.addresses = static_cast<int32_t>(j->clear_addresses);
            c.downloads = static_cast<int32_t>(j->dropped_downloads.size());
            counts[request] = c;
        }
        end_job(true);
    }

    // Makes memory what a reopen of the new file would give, without reading it again.
    void apply_compaction(const CompactJob& j) {
        uint64_t side_removes = 0;
        std::unordered_map<uint32_t, SideVisits> meanwhile;
        if (!j.dropped.empty() || !j.cleared.empty()) {
            walk_known(side.data(), side.size(), 0, [&](uint8_t type, const uint8_t* b, uint32_t len) -> bool {
                if (type == REC_REMOVE) ++side_removes;
                if (!is_visit_type(type) || len < 14) return true;
                SideVisits& s = meanwhile[rd32(b)];
                uint32_t t = rd32(b + 4);
                ++s.visits;
                if (b[8] == 1) ++s.typed;
                if (t > s.last) s.last = t;
                s.score += (b[8] == 1 ? 2.0 : 1.0) * std::exp2((t - m.epoch) / HALF_LIFE_SEC);
                return true;
            });
        } else {
            walk_known(side.data(), side.size(), 0, [&](uint8_t type, const uint8_t*, uint32_t) -> bool {
                if (type == REC_REMOVE) ++side_removes;
                return true;
            });
        }
        for (uint32_t id : j.dropped) {
            if (!m.alive_id(id)) continue;
            if (id < touched_flag.size() && touched_flag[id]) {
                Url& u = m.row(id);
                SideVisits s = meanwhile.count(id) ? meanwhile[id] : SideVisits();
                m.hosts.sums[u.host] += static_cast<int64_t>(s.visits) - u.visits;
                u.visits = s.visits;
                u.typed = s.typed;
                u.last = s.last;
                u.score = s.score;
            } else {
                m.drop(id);
            }
        }
        for (const CompactJob::Cleared& c : j.cleared) {
            if (!m.alive_id(c.id)) continue;
            Url& u = m.row(c.id);
            SideVisits s = meanwhile.count(c.id) ? meanwhile[c.id] : SideVisits();
            uint32_t gone = std::min(u.visits, c.visits);
            u.visits -= gone;
            u.typed -= std::min(u.typed, c.typed);
            u.last = std::max(c.last, s.last);
            u.score = c.score + s.score;
            m.hosts.sums[u.host] -= gone;
        }
        for (uint32_t id : j.dropped_downloads) {
            if (id >= m.downloads.size() || m.downloads[id].at == NONE) continue;
            // A row written again meanwhile stays.
            if (id < j.downloads.size() && (m.downloads[id].at != j.downloads[id].at || m.downloads[id].len != j.downloads[id].len)) continue;
            m.downloads[id] = Span{NONE, 0};
            --m.download_count;
        }
        m.visit_records = j.kept_visits + side_visits;
        if (running.what & WV_COMPACT_TRIM) m.old_visits = 0;
        else m.old_visits = std::min(m.old_visits, m.visit_records);
        m.live_removes = side_removes;
    }

    bool has_address_before(int64_t ms) const {
        const uint32_t before = static_cast<uint32_t>(std::max<int64_t>(0, ms) / 1000);
        const size_t n = m.rows.size();
        for (size_t i = 0; i < n; ++i) {
            const Url& u = m.rows[i];
            if ((u.flags & ROW_ALIVE) && u.last < before) return true;
        }
        return false;
    }

    void maybe_schedule() {
        if (!idle || compacting || !waiting.empty() || !writing()) return;
        if (cleanup_pending) {
            // A removal from an earlier run whose compaction did not finish.
            cleanup_pending = false;
            CompactParams p;
            p.what = WV_COMPACT_CLEAN;
            start_compaction(p);
            return;
        }
        if (tick_ms() < opened_tick + SCHEDULE_AFTER_OPEN_MS) return;
        int64_t now = wall_ms();
        if (last_scheduled_ms != 0 && now - last_scheduled_ms < DAY_MS) return;
        next_check_ms = now + DAY_MS;
        // Only a limit the host gave drops anything for its age; without one the cap alone acts.
        const bool limited = keep_days > 0;
        const int64_t keep_after = limited ? now - keep_days * DAY_MS : 0;
        // old_visits counts the visits past the score window; it says nothing for another limit.
        bool many_old = m.visit_records > 0 && m.old_visits * 5 >= m.visit_records && keep_days == static_cast<int32_t>(SCORE_DAYS);
        bool big = file_size > BIG_FILE;
        bool over = static_cast<int64_t>(m.visit_records) > MIN_SCHEDULE_VISITS;
        bool stale = limited && has_address_before(keep_after);
        if (!many_old && !big && !over && !stale) return;
        last_scheduled_ms = now;
        CompactParams p;
        p.what = (many_old ? WV_COMPACT_TRIM : 0) | (stale ? (WV_COMPACT_TRIM | WV_COMPACT_DROP_ADDRESSES | WV_COMPACT_CLEAN) : 0);
        p.keep_after_ms = keep_after;
        p.max_visits = static_cast<int32_t>(CAP_VISITS);
        start_compaction(p);
    }
};

std::shared_ptr<Store> g_store;

std::string utf8_arg(const uint16_t* p, size_t max_units = 0) {
    if (!p) return std::string();
    const wchar_t* w = reinterpret_cast<const wchar_t*>(p);
    size_t n = wcslen(w);
    if (max_units != 0 && n > max_units) {
        n = max_units;
        if (w[n - 1] >= 0xD800 && w[n - 1] < 0xDC00) --n;
    }
    return utf8_of(w, n);
}

#ifdef WVSHIM_TEST
// A seeded generator for the test store.
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 2654435769ull + 88172645463325252ull) {}
    uint64_t next() {
        s ^= s >> 12;
        s ^= s << 25;
        s ^= s >> 27;
        return s * 2685821657736338717ull;
    }
    uint32_t below(uint32_t n) { return static_cast<uint32_t>(next() % n); }
};

bool write_whole(const std::wstring& path, const Bytes& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = write_at(h, 0, data.data(), data.size());
    if (ok) ok = FlushFileBuffers(h) != 0;
    CloseHandle(h);
    return ok;
}
#endif

}  // namespace

extern "C" {

int32_t wv_store_open(const uint16_t* folder, wv_store_fn cb, void* user) {
    if (!folder || !cb) return E_INVALIDARG;
    if (g_store) wv_store_close(5000);
    HWND poster = nullptr;
    HRESULT hr = store_thread_setup(&poster);
    if (FAILED(hr)) return hr;
    auto s = std::make_shared<Store>();
    s->folder = reinterpret_cast<const wchar_t*>(folder);
    while (!s->folder.empty() && (s->folder.back() == L'\\' || s->folder.back() == L'/')) s->folder.pop_back();
    s->main_path = s->folder + L"\\history.log";
    s->new_path = s->main_path + L".new";
    s->bak_path = s->main_path + L".bak";
    s->bad_path = s->main_path + L".bad";
    s->clear_path = s->main_path + L".clear";
    s->cb = cb;
    s->user = user;
    s->poster = poster;
    g_store = s;
    s->worker = std::thread([s] { s->run(); });
    return S_OK;
}

int32_t wv_store_visit(const uint16_t* url, const uint16_t* title, int64_t time_ms, int32_t transition, int32_t source, const uint16_t* from_url) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Visit;
    it.url = utf8_arg(url);
    if (it.url.empty() || it.url.size() > MAX_URL_BYTES) return E_INVALIDARG;
    it.title = utf8_arg(title, MAX_TITLE_UNITS);
    it.from = utf8_arg(from_url);
    it.time_ms = time_ms;
    it.transition = transition;
    it.source = source;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_import(const uint16_t* url, const uint16_t* title, int64_t time_ms, int32_t transition, const uint16_t* label, const uint16_t* key_text) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Import;
    it.url = utf8_arg(url);
    if (it.url.empty() || it.url.size() > MAX_URL_BYTES) return E_INVALIDARG;
    it.title = utf8_arg(title, MAX_TITLE_UNITS);
    it.text = utf8_arg(label, IMPORT_LABEL_UNITS);
    it.extra = utf8_arg(key_text, IMPORT_TEXT_UNITS);
    if (it.extra.empty()) return E_INVALIDARG;
    it.time_ms = time_ms;
    it.transition = transition;
    it.source = 2;
    s->enqueue(std::move(it));
    return S_OK;
}

// Ends a batch of imports: they are written and flushed, and DONE comes with request.
int32_t wv_store_import_end(int32_t request) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::ImportEnd;
    it.request = request;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_import_counts(int32_t request, int32_t* added, int32_t* skipped) {
    auto s = g_store;
    if (!s || !added || !skipped) return E_INVALIDARG;
    std::lock_guard<std::mutex> lk(s->counts_mu);
    auto it = s->imports.find(request);
    if (it == s->imports.end()) return E_NOT_VALID_STATE;
    *added = static_cast<int32_t>(it->second.added);
    *skipped = static_cast<int32_t>(it->second.skipped);
    s->imports.erase(it);
    return S_OK;
}

int32_t wv_store_title(const uint16_t* url, const uint16_t* title) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Title;
    it.url = utf8_arg(url);
    it.title = utf8_arg(title, MAX_TITLE_UNITS);
    if (it.url.empty()) return E_INVALIDARG;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_query(int32_t request, const uint16_t* text, int32_t mode, int64_t now_ms, const uint16_t* extra_urls) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Query;
    it.request = request;
    it.text = utf8_arg(text);
    it.extra = utf8_arg(extra_urls);
    it.time_ms = now_ms;
    it.mode = mode;
    // A search of the history page stands beside the queries of the address box: neither ends the other.
    const bool search = mode == 3;
    if (!search) s->latest_query = request;
    {
        std::lock_guard<std::mutex> lk(s->mu);
        for (auto at = s->q.begin(); !search && at != s->q.end();) {
            if (at->kind == Item::Query && at->mode != 3) at = s->q.erase(at);
            else ++at;
        }
        s->q.push_back(std::move(it));
    }
    s->cv.notify_one();
    return S_OK;
}

int32_t wv_store_rows(int32_t request, const uint8_t** data, int32_t* length) {
    auto s = g_store;
    if (!s || !data || !length) return E_INVALIDARG;
    std::lock_guard<std::mutex> lk(s->results_mu);
    auto at = s->results.find(request);
    if (at == s->results.end()) return E_FAIL;
    *data = at->second.data();
    *length = static_cast<int32_t>(at->second.size());
    return S_OK;
}

void wv_store_free(int32_t request) {
    auto s = g_store;
    if (!s) return;
    std::lock_guard<std::mutex> lk(s->results_mu);
    s->results.erase(request);
}

int32_t wv_store_remove(int32_t request, const uint16_t* url) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Remove;
    it.request = request;
    it.url = utf8_arg(url);
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_visits(int32_t request, int32_t has_cursor, int64_t cursor_sec, int64_t cursor_offset, int32_t limit) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    if (limit < 1 || static_cast<size_t>(limit) > HISTORY_ROWS) return E_INVALIDARG;
    Item it;
    it.kind = Item::Visits;
    it.request = request;
    it.has_cursor = has_cursor != 0;
    it.cursor_sec = cursor_sec;
    it.cursor_off = cursor_offset;
    it.limit = limit;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_remove_visit(int32_t request, int64_t offset, const uint16_t* url, int64_t time_sec, int32_t epoch) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    if (epoch < 0) return E_INVALIDARG;
    Item it;
    it.kind = Item::RemoveVisit;
    it.request = request;
    it.url = utf8_arg(url);
    it.visit_off = offset;
    it.visit_sec = time_sec;
    it.epoch = static_cast<uint32_t>(epoch);
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_download(int32_t id, const uint8_t* row, int32_t length, int32_t flush) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    if (id <= 0 || !row || length < 8 || length > 4096) return E_INVALIDARG;
    Item it;
    it.kind = Item::Download;
    it.request = id;
    it.row.assign(row, row + length);
    it.urgent = flush != 0;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_downloads(int32_t request) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Downloads;
    it.request = request;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_compact(int32_t request, int64_t keep_after_ms, int64_t clear_from_ms, int64_t clear_to_ms, int32_t what, int32_t max_visits) {
    auto s = g_store;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.kind = Item::Compact;
    it.compact.request = request;
    it.compact.keep_after_ms = keep_after_ms;
    it.compact.clear_from_ms = clear_from_ms;
    it.compact.clear_to_ms = clear_to_ms;
    it.compact.what = what;
    it.compact.max_visits = max_visits;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_store_clear_counts(int32_t request, int32_t* visits, int32_t* addresses, int32_t* downloads) {
    auto s = g_store;
    if (!s || !visits || !addresses || !downloads) return E_INVALIDARG;
    std::lock_guard<std::mutex> lk(s->counts_mu);
    auto it = s->counts.find(request);
    if (it == s->counts.end()) return E_NOT_VALID_STATE;
    *visits = it->second.visits;
    *addresses = it->second.addresses;
    *downloads = it->second.downloads;
    s->counts.erase(it);
    return S_OK;
}

void wv_store_idle(int32_t idle) {
    auto s = g_store;
    if (!s) return;
    Item it;
    it.kind = Item::Idle;
    it.idle = idle != 0;
    s->enqueue(std::move(it));
}

void wv_store_keep(int32_t days) {
    auto s = g_store;
    if (!s) return;
    Item it;
    it.kind = Item::Keep;
    it.days = days < 0 ? KEEP_UNTOLD : days;
    s->enqueue(std::move(it));
}

void wv_store_close(int32_t wait_ms) {
    auto s = g_store;
    g_store.reset();
    if (!s) return;
    s->detached = true;
    Item it;
    it.kind = Item::Close;
    s->enqueue(std::move(it));
    if (!s->worker.joinable()) return;
    if (WaitForSingleObject(s->worker.native_handle(), static_cast<DWORD>(wait_ms < 0 ? 0 : wait_ms)) == WAIT_OBJECT_0) s->worker.join();
    else s->worker.detach();
}

int32_t wv_store_stats_read(wv_store_stats* out) {
    if (!out) return E_INVALIDARG;
    *out = wv_store_stats{};
    PROCESS_MEMORY_COUNTERS_EX mem{};
    mem.cb = sizeof mem;
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem), sizeof mem)) {
        out->private_bytes = static_cast<int64_t>(mem.PrivateUsage);
    }
    auto s = g_store;
    if (!s) return S_OK;
    out->urls = s->s_urls;
    out->visits = s->s_visits;
    out->downloads = s->s_downloads;
    out->compactions = s->s_compactions;
    out->file_bytes = s->s_file;
    out->store_bytes = s->s_store_bytes;
    out->last_open_us = s->s_open_us;
    out->last_compaction_us = s->s_compaction_us;
    out->open_read_us = s->s_read_us;
    out->open_replay_us = s->s_replay_us;
    out->open_table_us = s->s_table_us;
    out->open_index_us = s->s_index_us;
    out->stopped_queries = s->s_stopped;
    out->index_builds = s->s_index_builds;
    return S_OK;
}

#ifdef WVSHIM_TEST

int32_t wv_store_test_fill(const uint16_t* folder, uint32_t seed, int32_t urls, int32_t visits, int32_t downloads, int64_t now_ms) {
    std::wstring dir = folder ? reinterpret_cast<const wchar_t*>(folder) : L"";
    if (dir.empty() || urls <= 0 || visits < urls) return E_INVALIDARG;
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    Rng rng(seed);
    const char* syl[] = {"ka", "to", "mi", "ra", "ne", "lo", "su", "vi", "pa", "de", "ho", "zu", "fe", "ti", "mo", "ga",
                         "bi", "ru", "sa", "no", "le", "da", "ku", "pi", "we", "jo", "ni", "ba", "re", "xo"};
    const int nsyl = 30;
    const uint32_t vocab = 20000;
    std::vector<std::string> words(vocab);
    for (uint32_t w = 0; w < vocab; ++w) {
        int n = 2 + static_cast<int>(rng.below(3));
        for (int k = 0; k < n; ++k) words[w] += syl[rng.below(nsyl)];
    }
    auto word = [&]() -> const std::string& {
        uint32_t x = rng.below(vocab);
        return words[static_cast<uint64_t>(x) * x / vocab];
    };
    const char* tlds[] = {"com", "org", "net", "io", "dev"};
    uint32_t hosts = std::max<uint32_t>(1, static_cast<uint32_t>(urls) / 8);
    std::vector<std::string> host_names(hosts);
    for (uint32_t h = 0; h < hosts; ++h) {
        host_names[h] = std::string(h % 4 == 0 ? "www." : "") + words[rng.below(vocab)] + words[rng.below(vocab)] + "." + tlds[rng.below(5)];
    }
    struct Page { std::string host, url, title; };
    std::vector<Page> pages(static_cast<size_t>(urls));
    for (int32_t i = 0; i < urls; ++i) {
        uint32_t h = rng.below(hosts);
        std::string bare = host_names[h];
        if (bare.compare(0, 4, "www.") == 0) bare.erase(0, 4);
        pages[i].host = bare;
        pages[i].url = "https://" + host_names[h] + "/" + word() + "/" + word() + "-" + std::to_string(i);
        int n = 2 + static_cast<int>(rng.below(5));
        for (int k = 0; k < n; ++k) {
            if (k) pages[i].title += ' ';
            pages[i].title += word();
        }
    }
    struct V { uint32_t time, page; uint8_t typed; };
    std::vector<V> vs(static_cast<size_t>(visits));
    const uint32_t now_sec = static_cast<uint32_t>(now_ms / 1000);
    const uint32_t d90 = 90u * 86400u, d270 = 270u * 86400u;
    for (int32_t i = 0; i < visits; ++i) {
        uint32_t page = i < urls ? static_cast<uint32_t>(i) : rng.below(static_cast<uint32_t>(urls));
        uint32_t age = rng.below(100) < 60 ? rng.below(d90) : d90 + rng.below(d270);
        vs[i] = {now_sec - age, page, static_cast<uint8_t>(rng.below(10) == 0 ? 1 : 0)};
    }
    std::stable_sort(vs.begin(), vs.end(), [](const V& a, const V& b) { return a.time < b.time; });
    Bytes out;
    out.reserve(static_cast<size_t>(urls) * 150 + static_cast<size_t>(visits) * 23 + static_cast<size_t>(downloads) * 110);
    put_header(out);
    std::vector<uint32_t> ids(static_cast<size_t>(urls), 0);
    uint32_t next_id = 1;
    int32_t every = downloads > 0 ? std::max(1, visits / downloads) : 0;
    int32_t made = 0;
    Bytes row;
    auto download = [&] {
        row.resize(80 + rng.below(40));
        for (auto& b : row) b = static_cast<uint8_t>(rng.next() >> 24);
        rec_download(out, static_cast<uint32_t>(++made), row.data(), row.size());
    };
    for (int32_t i = 0; i < visits; ++i) {
        const V& v = vs[i];
        if (ids[v.page] == 0) {
            ids[v.page] = next_id++;
            rec_url(out, ids[v.page], 0, 0, 0, pages[v.page].host, pages[v.page].url, pages[v.page].title);
        }
        rec_visit(out, REC_VISIT, ids[v.page], v.time, v.typed, 1, 0);
        if (every > 0 && made < downloads && (i + 1) % every == 0) download();
    }
    while (made < downloads) download();
    return write_whole(dir + L"\\history.log", out) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

int32_t wv_store_test_abandon(int32_t stage) { return g_abandon.exchange(stage); }

void wv_store_test_stall(int32_t ms) { g_stall_ms = ms; }

int32_t wv_store_test_group(const uint16_t* text, const uint16_t* url, const uint16_t* title) {
    std::string l = folded(utf8_arg(url));
    std::string lt = folded(utf8_arg(title));
    std::string t = folded(utf8_arg(text));
    Url u{};
    set_parts(u, l);
    return group_of(t, chars_of(t), l, lt, u);
}

void wv_store_test_acl_fail(int32_t on) { g_acl_fail = on != 0; }

void wv_store_test_disk_full(int32_t on) { g_disk_full = on != 0; }

void wv_store_test_clock(int64_t now_ms) { g_fake_now = now_ms; }

void wv_store_test_ahead(int64_t ms) { g_ahead_ms = ms; }

void wv_store_test_replace_fail(int32_t error) { g_replace_fail = error; }

void wv_store_test_scan(int32_t on) {
    g_scan = on != 0;
    if (on) return;
    if (HANDLE h = g_scanned.exchange(nullptr)) CloseHandle(h);
}

int32_t wv_store_test_scanned(void) { return g_scanned.load() ? 1 : 0; }

uint32_t wv_store_test_crc(const uint8_t* data, int32_t length, int32_t table) {
    if (!data || length < 0) return 0;
    return table ? crc32c_table(data, static_cast<size_t>(length)) : crc32c(data, static_cast<size_t>(length));
}

#endif

int32_t wv_search_form(const uint16_t* text, uint16_t* out, int32_t capacity) {
    if (!text || !out || capacity < 0) return -1;
    std::string form = search_form(utf8_arg(text), false);
    int n = MultiByteToWideChar(CP_UTF8, 0, form.data(), static_cast<int>(form.size()), nullptr, 0);
    if (n > capacity) return -1;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, form.data(), static_cast<int>(form.size()), reinterpret_cast<wchar_t*>(out), n);
    return n;
}

// A folder of goodnet's own data, made and given the user-only access list.
int32_t wv_store_secure_folder(const uint16_t* folder) {
    if (!folder) return 0;
    std::wstring f(reinterpret_cast<const wchar_t*>(folder));
    return make_private(f, {}) ? 1 : 0;
}

}  // extern "C"
