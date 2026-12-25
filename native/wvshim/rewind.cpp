// Rewind's record: which tabs were open when, in one file, rewind.log, owned by one worker thread (see wvshim.h for the
// calls and the events). What may be in it is decided before it comes here (src/rewind/rewind_keeper.iyi).
//
// File: a header of 16 bytes (GNREWIND, version u32, crc32c of the first 12 bytes), then blocks: u32 payload length, u32
// crc32c(payload), payload, little endian. A block is one moment and one write: u8 kind (1 changes, 2 a run of goodnet begins),
// i64 moment (ms since 1970), a run's i64 id, then records:
//   1 TAB     tab u32, window u32, flags u8, place f64, address, title (each u16 length + UTF-8): the tab as it is from now on
//   2 SAME    tab, window, flags, place: the same page in another place
//   3 TITLE   tab, title: the title of the page it shows
//   4 GONE    tab
//   5 SLEPT   from i64, until i64: the PC slept
//   6 CLOCK   by i64: the clock was set by so much, so all of this run lies that much later
//   7 MARKS   count u16, then as many u64: hashes of the addresses tabs show that are not kept
//   8 END     goodnet ended here
// A block with no record says that goodnet was still there. A record of a tab the reader does not know is no fault: its page
// was cleared while the tab was open.
//
// Reading gives stays: one tab at one address in one place, from a moment until another. All that takes something out (a clear,
// a removed address, the limits) works on the stays and writes the file anew.

#define WVSHIM_BUILD
#define NOMINMAX
#include "wvshim.h"
#include "store.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

const char MAGIC[8] = {'G', 'N', 'R', 'E', 'W', 'I', 'N', 'D'};
const uint32_t FORMAT_VERSION = 1;
const size_t HEADER_SIZE = 16;
const size_t BLOCK_HEAD = 8;
// The kind and the moment.
const uint32_t LEAST_BLOCK = 9;
const uint32_t MOST_BLOCK = 64u << 20;
const uint64_t MOST_FILE = 256ull << 20;
const int64_t OPEN_END = std::numeric_limits<int64_t>::max();
// A run that goes on in a new block of its own goes on without a gap.
const int64_t SAME_RUN_MS = 10000;
// How long the worker asks again for a file another program holds.
const int OPEN_WAITS[] = {20, 50, 100, 200, 400, 800};

enum Kind : uint8_t { CHANGES = 1, RUN = 2 };
enum Rec : uint8_t { TAB = 1, SAME = 2, TITLE = 3, GONE = 4, SLEPT = 5, CLOCK = 6, MARKS = 7, END = 8 };

#ifdef WVSHIM_TEST
std::atomic<bool> g_disk_full{false};
std::atomic<bool> g_swap_fails{false};
bool disk_full() { return g_disk_full.load(); }
bool swap_fails() { return g_swap_fails.load(); }
#else
constexpr bool disk_full() { return false; }
constexpr bool swap_fails() { return false; }
#endif

template <class T> void put(Bytes& b, T v) {
    const size_t at = b.size();
    b.resize(at + sizeof v);
    memcpy(&b[at], &v, sizeof v);
}

void put_text(Bytes& b, const char* s, size_t n) {
    put<uint16_t>(b, static_cast<uint16_t>(n));
    const size_t at = b.size();
    b.resize(at + n);
    if (n > 0) memcpy(&b[at], s, n);
}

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

uint32_t crc32c(const uint8_t* p, size_t n) {
    static const CrcTable table;
    const auto& T = table.t;
    uint32_t crc = 0xFFFFFFFFu;
    while (n >= 8) {
        uint32_t a, b;
        memcpy(&a, p, 4);
        memcpy(&b, p + 4, 4);
        a ^= crc;
        crc = T[7][a & 255] ^ T[6][(a >> 8) & 255] ^ T[5][(a >> 16) & 255] ^ T[4][a >> 24] ^
              T[3][b & 255] ^ T[2][(b >> 8) & 255] ^ T[1][(b >> 16) & 255] ^ T[0][b >> 24];
        p += 8;
        n -= 8;
    }
    while (n--) crc = T[0][(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

// Reads a payload piece by piece; `ok` goes false at its end.
struct Reader {
    const uint8_t* p;
    size_t n;
    size_t at = 0;
    bool ok = true;

    template <class T> T get() {
        T v{};
        if (!ok || n - at < sizeof v) {
            ok = false;
            return v;
        }
        memcpy(&v, p + at, sizeof v);
        at += sizeof v;
        return v;
    }
    // Where a text stands in the payload, and its length.
    std::pair<size_t, uint32_t> text() {
        const uint16_t len = get<uint16_t>();
        if (!ok || n - at < len) {
            ok = false;
            return {0, 0};
        }
        const size_t from = at;
        at += len;
        return {from, len};
    }
    bool more() const { return ok && at < n; }
};

struct Text {
    uint32_t at = 0, len = 0;
};

struct Stay {
    int64_t from = 0, to = 0;
    double place = 0;
    int32_t tab = 0, window = 0, run = 0, flags = 0;
    Text url, title;
};

struct Run {
    int64_t id = 0, from = 0, to = 0;
    bool ended = false;
};

struct Nap {
    int64_t from = 0, to = 0;
    int32_t run = 0;
};

// What a file says, its texts being places in `text`.
struct Week {
    Bytes text;
    std::vector<Run> runs;
    std::vector<Stay> stays;
    std::vector<Nap> naps;
    std::vector<uint64_t> marks;
    // The end of the last whole block, and whether something before it could not be read.
    size_t good = 0;
    bool damaged = false;
    bool fits = false;

    std::string_view of(const Text& t) const { return {reinterpret_cast<const char*>(text.data()) + t.at, t.len}; }
};

class Decoder {
  public:
    explicit Decoder(Week& w) : w_(w) {}

    void run() {
        const uint8_t* d = w_.text.data();
        const size_t n = w_.text.size();
        size_t at = HEADER_SIZE;
        w_.good = at;
        while (at < n) {
            const size_t next = block_end(d, n, at);
            if (next != 0 && block(at + BLOCK_HEAD, next - at - BLOCK_HEAD)) {
                at = next;
                w_.good = at;
                continue;
            }
            // A block that is cut off or damaged: the next one that begins a run can be read by itself.
            const size_t again = next_run(d, n, at + 1);
            if (again == 0) break;
            w_.damaged = true;
            at = again;
        }
    }

    // The live run's tabs stay open; those of any other end with it.
    void finish(bool live) {
        if (!live) close_all(last_);
        if (!w_.runs.empty() && (w_.runs.back().to < last_ || !live)) w_.runs.back().to = last_;
    }

  private:
    static size_t block_end(const uint8_t* d, size_t n, size_t at) {
        if (n - at < BLOCK_HEAD + LEAST_BLOCK) return 0;
        uint32_t len, crc;
        memcpy(&len, d + at, 4);
        memcpy(&crc, d + at + 4, 4);
        if (len < LEAST_BLOCK || len > MOST_BLOCK || n - at - BLOCK_HEAD < len) return 0;
        const uint8_t kind = d[at + BLOCK_HEAD];
        if (kind != CHANGES && kind != RUN) return 0;
        if (crc32c(d + at + BLOCK_HEAD, len) != crc) return 0;
        return at + BLOCK_HEAD + len;
    }

    static size_t next_run(const uint8_t* d, size_t n, size_t at) {
        for (; at + BLOCK_HEAD + LEAST_BLOCK <= n; ++at) {
            if (d[at + BLOCK_HEAD] == RUN && block_end(d, n, at) != 0) return at;
        }
        return 0;
    }

    // The records of one block. False for one this version cannot make sense of.
    bool block(size_t at, size_t len) {
        Reader r{w_.text.data() + at, len};
        const uint8_t kind = r.get<uint8_t>();
        const int64_t now = r.get<int64_t>();
        if (kind == RUN) {
            const int64_t id = r.get<int64_t>();
            if (!r.ok) return false;
            begin_run(id, now);
        } else if (w_.runs.empty()) {
            return false;
        }
        // A clock that went back without a word: nothing lies before what was said already.
        const int64_t t = std::max(now, last_);
        last_ = t;
        while (r.more()) {
            const uint8_t type = r.get<uint8_t>();
            switch (type) {
            case TAB: {
                Stay s;
                head(r, s);
                const auto url = r.text();
                const auto title = r.text();
                if (!r.ok) return false;
                s.url = {static_cast<uint32_t>(at + url.first), url.second};
                s.title = {static_cast<uint32_t>(at + title.first), title.second};
                close(s.tab, t);
                open(s, t);
                break;
            }
            case SAME: {
                Stay s;
                head(r, s);
                if (!r.ok) return false;
                const auto it = open_.find(s.tab);
                if (it == open_.end()) break;
                s.url = w_.stays[it->second].url;
                s.title = w_.stays[it->second].title;
                close(s.tab, t);
                open(s, t);
                break;
            }
            case TITLE: {
                const int32_t tab = r.get<int32_t>();
                const auto title = r.text();
                if (!r.ok) return false;
                const auto it = open_.find(tab);
                if (it != open_.end()) w_.stays[it->second].title = {static_cast<uint32_t>(at + title.first), title.second};
                break;
            }
            case GONE: {
                const int32_t tab = r.get<int32_t>();
                if (!r.ok) return false;
                close(tab, t);
                break;
            }
            case SLEPT: {
                Nap nap;
                nap.from = r.get<int64_t>();
                nap.to = r.get<int64_t>();
                nap.run = static_cast<int32_t>(w_.runs.size()) - 1;
                if (!r.ok) return false;
                if (nap.to > nap.from) w_.naps.push_back(nap);
                break;
            }
            case CLOCK: {
                const int64_t by = r.get<int64_t>();
                if (!r.ok) return false;
                shift(by);
                break;
            }
            case MARKS: {
                const uint16_t n = r.get<uint16_t>();
                std::vector<uint64_t> marks;
                for (uint16_t i = 0; i < n && r.ok; ++i) marks.push_back(r.get<uint64_t>());
                if (!r.ok) return false;
                w_.marks = std::move(marks);
                break;
            }
            case END:
                close_all(t);
                w_.runs.back().ended = true;
                w_.runs.back().to = t;
                break;
            default:
                return false;
            }
        }
        return r.ok;
    }

    static void head(Reader& r, Stay& s) {
        s.tab = r.get<int32_t>();
        s.window = r.get<int32_t>();
        s.flags = r.get<uint8_t>();
        s.place = r.get<double>();
    }

    void open(Stay s, int64_t t) {
        s.from = t;
        s.to = OPEN_END;
        s.run = static_cast<int32_t>(w_.runs.size()) - 1;
        open_[s.tab] = w_.stays.size();
        w_.stays.push_back(s);
    }

    void close(int32_t tab, int64_t t) {
        const auto it = open_.find(tab);
        if (it == open_.end()) return;
        w_.stays[it->second].to = t;
        open_.erase(it);
    }

    void close_all(int64_t t) {
        for (const auto& o : open_) w_.stays[o.second].to = t;
        open_.clear();
    }

    void begin_run(int64_t id, int64_t t) {
        if (!w_.runs.empty()) {
            Run& was = w_.runs.back();
            const bool goes_on = was.id == id && t >= last_ && t - last_ < SAME_RUN_MS;
            const int64_t end = goes_on ? t : std::min(last_, t);
            close_all(end);
            if (!was.ended || was.to > end) was.to = end;
            // The clock was set back between two runs: what the later one says of a time counts.
            if (last_ > t) {
                for (Stay& s : w_.stays) {
                    s.from = std::min(s.from, t);
                    s.to = std::min(s.to, t);
                }
                for (Nap& p : w_.naps) {
                    p.from = std::min(p.from, t);
                    p.to = std::min(p.to, t);
                }
                for (Run& r : w_.runs) {
                    r.from = std::min(r.from, t);
                    r.to = std::min(r.to, t);
                }
            }
        }
        last_ = t;
        w_.runs.push_back(Run{id, t, t, false});
    }

    void shift(int64_t by) {
        const int32_t run = static_cast<int32_t>(w_.runs.size()) - 1;
        for (Stay& s : w_.stays) {
            if (s.run != run) continue;
            s.from += by;
            if (s.to != OPEN_END) s.to += by;
        }
        for (Nap& p : w_.naps) {
            if (p.run != run) continue;
            p.from += by;
            p.to += by;
        }
        w_.runs.back().from += by;
        w_.runs.back().to += by;
        last_ += by;
        // Moved back, it may lie over the end of the run before it.
        const int64_t t = w_.runs.back().from;
        for (Stay& s : w_.stays) {
            if (s.run == run) continue;
            s.from = std::min(s.from, t);
            s.to = std::min(s.to, t);
        }
        for (int32_t i = 0; i < run; ++i) {
            w_.runs[i].from = std::min(w_.runs[i].from, t);
            w_.runs[i].to = std::min(w_.runs[i].to, t);
        }
    }

    Week& w_;
    std::unordered_map<int32_t, size_t> open_;
    int64_t last_ = std::numeric_limits<int64_t>::min() / 2;
};

void put_header(Bytes& b) {
    b.insert(b.end(), MAGIC, MAGIC + 8);
    put<uint32_t>(b, FORMAT_VERSION);
    put<uint32_t>(b, crc32c(b.data(), 12));
}

bool header_ok(const Bytes& b) {
    if (b.size() < HEADER_SIZE) return false;
    Bytes want;
    put_header(want);
    return memcmp(b.data(), want.data(), HEADER_SIZE) == 0;
}

// The week a file's bytes hold; `fits` is false for a file of another version or of something else.
Week decode(Bytes bytes, bool live) {
    Week w;
    w.text = std::move(bytes);
    w.fits = header_ok(w.text);
    if (!w.fits) return w;
    Decoder d(w);
    d.run();
    d.finish(live);
    return w;
}

void seal(Bytes& out, const Bytes& payload) {
    put<uint32_t>(out, static_cast<uint32_t>(payload.size()));
    put<uint32_t>(out, crc32c(payload.data(), payload.size()));
    out.insert(out.end(), payload.begin(), payload.end());
}

void put_tab(Bytes& b, int32_t tab, int32_t window, int32_t flags, double place, std::string_view url, std::string_view title) {
    put<uint8_t>(b, TAB);
    put<int32_t>(b, tab);
    put<int32_t>(b, window);
    put<uint8_t>(b, static_cast<uint8_t>(flags));
    put<double>(b, place);
    put_text(b, url.data(), url.size());
    put_text(b, title.data(), title.size());
}

void put_marks(Bytes& b, const std::vector<uint64_t>& marks) {
    const size_t n = std::min<size_t>(marks.size(), 65535);
    put<uint8_t>(b, MARKS);
    put<uint16_t>(b, static_cast<uint16_t>(n));
    for (size_t i = 0; i < n; ++i) put<uint64_t>(b, marks[i]);
}

// The file that says what the week says and nothing else: no change that is over by the next moment, no text no stay has.
// live: the last run goes on, so its open tabs stay open.
Bytes encode(const Week& w, bool live) {
    Bytes out;
    put_header(out);
    std::vector<std::vector<const Stay*>> of_run(w.runs.size());
    for (const Stay& s : w.stays) {
        if (s.to > s.from && s.run >= 0 && static_cast<size_t>(s.run) < of_run.size()) of_run[s.run].push_back(&s);
    }
    for (size_t i = 0; i < w.runs.size(); ++i) {
        const Run& run = w.runs[i];
        const bool goes_on = live && i + 1 == w.runs.size();
        const auto& stays = of_run[i];
        std::vector<const Nap*> naps;
        for (const Nap& p : w.naps) {
            if (p.run == static_cast<int32_t>(i) && p.to > p.from) naps.push_back(&p);
        }
        if (stays.empty() && naps.empty() && run.to <= run.from && !goes_on) continue;
        // Moment, then: what goes (0), what is there from then on (1), the PC slept (2).
        struct Change {
            int64_t at;
            int what;
            const Stay* stay;
            const Nap* nap;
        };
        std::vector<Change> changes;
        std::unordered_map<int32_t, std::vector<int64_t>> begins;
        for (const Stay* s : stays) begins[s->tab].push_back(s->from);
        for (auto& b : begins) std::sort(b.second.begin(), b.second.end());
        for (const Stay* s : stays) {
            changes.push_back({s->from, 1, s, nullptr});
            // The tab's next stay ends this one.
            const auto& from = begins[s->tab];
            if (s->to != OPEN_END && !std::binary_search(from.begin(), from.end(), s->to)) changes.push_back({s->to, 0, s, nullptr});
        }
        for (const Nap* p : naps) changes.push_back({p->to, 2, nullptr, p});
        std::stable_sort(changes.begin(), changes.end(), [](const Change& a, const Change& b) { return a.at != b.at ? a.at < b.at : a.what < b.what; });
        Bytes block;
        int64_t at = run.from;
        put<uint8_t>(block, RUN);
        put<int64_t>(block, at);
        put<int64_t>(block, run.id);
        if (i + 1 == w.runs.size() && !w.marks.empty()) put_marks(block, w.marks);
        for (const Change& c : changes) {
            const int64_t t = std::max(c.at, run.from);
            if (t != at) {
                seal(out, block);
                block.clear();
                at = t;
                put<uint8_t>(block, CHANGES);
                put<int64_t>(block, at);
            }
            if (c.what == 0) {
                put<uint8_t>(block, GONE);
                put<int32_t>(block, c.stay->tab);
            } else if (c.what == 1) {
                put_tab(block, c.stay->tab, c.stay->window, c.stay->flags, c.stay->place, w.of(c.stay->url), w.of(c.stay->title));
            } else {
                put<uint8_t>(block, SLEPT);
                put<int64_t>(block, c.nap->from);
                put<int64_t>(block, c.nap->to);
            }
        }
        if (run.to > at) {
            seal(out, block);
            block.clear();
            put<uint8_t>(block, CHANGES);
            put<int64_t>(block, run.to);
        }
        if (!goes_on) put<uint8_t>(block, END);
        seal(out, block);
    }
    return out;
}

// Takes [a, b) out of the week, b being at most now: what was open in it is cut, and a page a tab came to in it goes for all of
// its stay. A run that lies on both sides becomes two of one id.
void take_out(Week& w, int64_t a, int64_t b, bool live) {
    std::vector<Stay> stays;
    std::vector<Nap> naps;
    std::vector<Run> runs;
    std::vector<std::pair<int32_t, int32_t>> parts(w.runs.size(), {-1, -1});
    for (size_t i = 0; i < w.runs.size(); ++i) {
        const Run& r = w.runs[i];
        const bool goes_on = live && i + 1 == w.runs.size();
        if (r.from < a) {
            parts[i].first = static_cast<int32_t>(runs.size());
            Run before = r;
            if (r.to >= a) {
                before.to = a;
                before.ended = true;
            }
            runs.push_back(before);
        }
        if (r.to > b || goes_on) {
            parts[i].second = static_cast<int32_t>(runs.size());
            Run after = r;
            after.from = std::max(r.from, b);
            after.to = std::max(r.to, after.from);
            runs.push_back(after);
        }
    }
    for (const Stay& s : w.stays) {
        const auto part = parts[s.run];
        if (s.from < a && part.first >= 0) {
            Stay before = s;
            before.to = std::min(s.to, a);
            before.run = part.first;
            stays.push_back(before);
        }
        const bool came_in_it = s.from >= a && s.from < b;
        if (s.to > b && !came_in_it && part.second >= 0) {
            Stay after = s;
            after.from = std::max(s.from, b);
            after.run = part.second;
            stays.push_back(after);
        }
    }
    for (const Nap& p : w.naps) {
        const auto part = parts[p.run];
        if (p.from < a && part.first >= 0) naps.push_back({p.from, std::min(p.to, a), part.first});
        if (p.to > b && part.second >= 0) naps.push_back({std::max(p.from, b), p.to, part.second});
    }
    w.runs = std::move(runs);
    w.stays = std::move(stays);
    w.naps = std::move(naps);
}

// What lies before keep_from goes; what is open then begins with it.
void drop_before(Week& w, int64_t keep_from) {
    for (Stay& s : w.stays) s.from = std::max(s.from, std::min(keep_from, s.to));
    for (Nap& p : w.naps) p.from = std::max(p.from, std::min(keep_from, p.to));
    for (Run& r : w.runs) r.from = std::max(r.from, std::min(keep_from, r.to));
}

bool anything_before(const Week& w, int64_t t) {
    for (const Run& r : w.runs) {
        if (r.from < t) return true;
    }
    return false;
}

struct Item {
    enum What { Block, Read, Clear, Forget, Tidy, Wipe, Close } what = Block;
    Bytes bytes;
    int32_t request = 0;
    int64_t from = 0, to = 0, now = 0;
    std::string url;
};

struct Log : std::enable_shared_from_this<Log> {
    std::wstring path, fresh;
    wv_rewind_fn cb = nullptr;
    void* user = nullptr;
    HWND poster = nullptr;
    std::thread worker;
    std::atomic<bool> detached{false};
    std::mutex mu;
    std::condition_variable cv, answered;
    std::deque<Item> q;
    std::map<int32_t, Bytes> answers;
    std::vector<uint64_t> marks;
    uint64_t most = 0, enough = 0;

    // The worker's own.
    HANDLE file = INVALID_HANDLE_VALUE;
    uint64_t good = 0;
    bool live = false;
    // Another program holds the file: this run keeps nothing.
    bool shut_out = false;
    // A block could not be written: the ones after it mean nothing until a run begins anew.
    bool lost = false;
    std::atomic<int64_t> s_bytes{0};
    std::atomic<int32_t> s_writes{0}, s_rewrites{0}, s_read_us{0};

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

    void run() {
        begin();
        for (;;) {
            Item it;
            {
                std::unique_lock<std::mutex> lk(mu);
                cv.wait(lk, [&] { return !q.empty(); });
                it = std::move(q.front());
                q.pop_front();
            }
            if (it.what == Item::Close) break;
            handle(it);
        }
        let_go();
    }

    void let_go() {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
    }

    // Looks at the file an earlier run left: one of another version, or none of goodnet's, goes, and one with a damaged
    // part is written anew without it.
    void begin() {
        DeleteFileW(fresh.c_str());
        const DWORD err = open_file(false);
        if (err != ERROR_SUCCESS && err != ERROR_FILE_NOT_FOUND) {
            shut_out = true;
            post(WV_REWIND_OPENED, 0, 1);
            return;
        }
        if (file != INVALID_HANDLE_VALUE) {
            Bytes bytes;
            const bool got = read_all(bytes);
            Week w = decode(std::move(bytes), false);
            if (!got || !w.fits) {
                empty();
            } else {
                good = w.good;
                // What stands after the last whole block is of a write that was cut off; it may hold a part of an address.
                if (w.damaged) write_anew(w);
                else if (good < w.text.size()) cut_at(file, good);
            }
            std::lock_guard<std::mutex> lk(mu);
            marks = w.marks;
        }
        s_bytes = static_cast<int64_t>(good);
        post(WV_REWIND_OPENED, 0, 0);
    }

    DWORD open_file(bool make) {
        if (file != INVALID_HANDLE_VALUE) return ERROR_SUCCESS;
        DWORD err = ERROR_SUCCESS;
        for (size_t i = 0;; ++i) {
            file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, make ? OPEN_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE) return ERROR_SUCCESS;
            err = GetLastError();
            if (err == ERROR_PATH_NOT_FOUND) err = ERROR_FILE_NOT_FOUND;
            if (err == ERROR_FILE_NOT_FOUND || i >= sizeof OPEN_WAITS / sizeof OPEN_WAITS[0]) return err;
            Sleep(OPEN_WAITS[i]);
        }
    }

    bool read_all(Bytes& out) {
        out.clear();
        if (file == INVALID_HANDLE_VALUE) return true;
        LARGE_INTEGER size;
        if (!GetFileSizeEx(file, &size) || static_cast<uint64_t>(size.QuadPart) > MOST_FILE) return false;
        out.resize(static_cast<size_t>(size.QuadPart));
        size_t at = 0;
        while (at < out.size()) {
            OVERLAPPED ov{};
            ov.Offset = static_cast<DWORD>(at);
            DWORD got = 0;
            if (!ReadFile(file, out.data() + at, static_cast<DWORD>(out.size() - at), &got, &ov) || got == 0) return false;
            at += got;
        }
        return true;
    }

    static bool write_at(HANDLE h, uint64_t offset, const Bytes& b) {
        if (disk_full()) return false;
        size_t at = 0;
        while (at < b.size()) {
            OVERLAPPED ov{};
            ov.Offset = static_cast<DWORD>((offset + at) & 0xFFFFFFFFu);
            ov.OffsetHigh = static_cast<DWORD>((offset + at) >> 32);
            DWORD put = 0;
            if (!WriteFile(h, b.data() + at, static_cast<DWORD>(b.size() - at), &put, &ov) || put == 0) return false;
            at += put;
        }
        return true;
    }

    static bool cut_at(HANDLE h, uint64_t size) {
        LARGE_INTEGER to;
        to.QuadPart = static_cast<LONGLONG>(size);
        return SetFilePointerEx(h, to, nullptr, FILE_BEGIN) && SetEndOfFile(h);
    }

    bool empty() {
        good = 0;
        s_bytes = 0;
        if (file == INVALID_HANDLE_VALUE) return true;
        return cut_at(file, 0) && FlushFileBuffers(file);
    }

    // Puts the week in the place of the file. The new file is whole and on the disk before it takes the old one's name;
    // where another program does not let it, the old one is emptied and written again, for what was cleared may not stay.
    bool write_anew(const Week& w) {
        const Bytes bytes = encode(w, live);
        s_rewrites += 1;
        bool swapped = false;
        HANDLE h = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            const bool written = write_at(h, 0, bytes) && FlushFileBuffers(h);
            CloseHandle(h);
            if (written && !swap_fails()) {
                let_go();
                for (int i = 0; i < 6 && !swapped; ++i) {
                    if (i > 0) Sleep(OPEN_WAITS[i - 1]);
                    swapped = MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
                }
            }
            if (!swapped) DeleteFileW(fresh.c_str());
        }
        if (open_file(false) != ERROR_SUCCESS) {
            shut_out = !swapped;
            return swapped;
        }
        if (!swapped) {
            if (!empty()) return false;
            if (!write_at(file, 0, bytes) || !FlushFileBuffers(file)) {
                // Nothing is left that should have gone, and nothing else either.
                empty();
                tell_lost();
                return true;
            }
        }
        good = bytes.size();
        s_bytes = static_cast<int64_t>(good);
        return true;
    }

    void tell_lost() {
        if (!lost) post(WV_REWIND_LOST, 0, 0);
        lost = true;
    }

    void append(const Bytes& block, bool begins) {
        if (shut_out || (!begins && (lost || !live))) return;
        if (file == INVALID_HANDLE_VALUE && open_file(true) != ERROR_SUCCESS) {
            tell_lost();
            return;
        }
        Bytes head;
        if (good < HEADER_SIZE) {
            good = 0;
            put_header(head);
        }
        head.insert(head.end(), block.begin(), block.end());
        if (!write_at(file, good, head) || !FlushFileBuffers(file)) {
            cut_at(file, good);
            tell_lost();
            return;
        }
        good += head.size();
        lost = false;
        if (begins) live = true;
        s_writes += 1;
        s_bytes = static_cast<int64_t>(good);
        if (good > most) shrink();
    }

    bool load(Week& w, bool goes_on) {
        Bytes bytes;
        if (shut_out || !read_all(bytes)) return false;
        bytes.resize(std::min<size_t>(bytes.size(), static_cast<size_t>(good)));
        if (bytes.empty()) {
            put_header(bytes);
        }
        w = decode(std::move(bytes), goes_on);
        return w.fits;
    }

    // Over the limit: the oldest go until the file is well under it, so that this is seldom.
    void shrink() {
        Week w;
        if (!load(w, live)) return;
        Bytes all = encode(w, live);
        while (all.size() > enough && !w.runs.empty()) {
            int64_t first = OPEN_END, last = 0;
            for (const Run& r : w.runs) {
                if (r.to <= r.from) continue;
                first = std::min(first, r.from);
                last = std::max(last, r.to);
            }
            if (first >= last) break;
            drop_before(w, first + std::max<int64_t>(1, (last - first) / 8));
            all = encode(w, live);
        }
        write_anew(w);
    }

    void handle(Item& it) {
        switch (it.what) {
        case Item::Block: {
            // Those that wait behind it go with it, in one write.
            {
                std::lock_guard<std::mutex> lk(mu);
                while (!q.empty() && q.front().what == Item::Block && q.front().request == 0) {
                    it.bytes.insert(it.bytes.end(), q.front().bytes.begin(), q.front().bytes.end());
                    q.pop_front();
                }
            }
            append(it.bytes, it.request != 0);
            break;
        }
        case Item::Read:
            read(it);
            break;
        case Item::Clear: {
            bool ok = true;
            Week w;
            if (shut_out) {
                ok = false;
            } else if (load(w, live)) {
                take_out(w, it.from, std::min(it.to, it.now), live);
                ok = write_anew(w);
            } else {
                ok = empty();
            }
            post(WV_REWIND_DONE, it.request, ok ? 1 : 0);
            break;
        }
        case Item::Forget: {
            // Those that wait behind it go with it, in one write.
            std::unordered_set<std::string> urls{it.url};
            std::vector<int32_t> requests{it.request};
            {
                std::lock_guard<std::mutex> lk(mu);
                while (!q.empty() && q.front().what == Item::Forget) {
                    urls.insert(q.front().url);
                    requests.push_back(q.front().request);
                    q.pop_front();
                }
            }
            bool ok = true;
            Week w;
            if (shut_out) {
                ok = false;
            } else if (load(w, live)) {
                const size_t was = w.stays.size();
                w.stays.erase(std::remove_if(w.stays.begin(), w.stays.end(), [&](const Stay& s) { return urls.count(std::string(w.of(s.url))) != 0; }), w.stays.end());
                if (w.stays.size() != was) ok = write_anew(w);
            } else {
                ok = empty();
            }
            for (int32_t r : requests) post(WV_REWIND_DONE, r, ok ? 1 : 0);
            break;
        }
        case Item::Tidy: {
            Week w;
            if (load(w, live) && anything_before(w, it.from)) {
                drop_before(w, it.from);
                write_anew(w);
            }
            if (good > most) shrink();
            break;
        }
        case Item::Wipe: {
            let_go();
            DeleteFileW(fresh.c_str());
            bool ok = DeleteFileW(path.c_str()) != 0 || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND;
            if (!ok && open_file(false) == ERROR_SUCCESS) ok = empty();
            good = 0;
            live = false;
            lost = false;
            s_bytes = 0;
            post(WV_REWIND_DONE, it.request, ok ? 1 : 0);
            break;
        }
        case Item::Close:
            break;
        }
    }

    // The packed week (wvshim.h).
    void read(const Item& it) {
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        Week w;
        const bool ok = load(w, live);
        Bytes out;
        std::vector<Stay> stays;
        stays.reserve(w.stays.size());
        for (Stay s : w.stays) {
            s.to = std::min(s.to, it.now);
            if (s.to > s.from) stays.push_back(s);
        }
        std::vector<std::pair<int64_t, int32_t>> steps;
        steps.reserve(stays.size() * 2);
        for (const Stay& s : stays) {
            steps.push_back({s.from, 1});
            steps.push_back({s.to, -1});
        }
        std::sort(steps.begin(), steps.end());
        std::vector<std::pair<int64_t, int32_t>> line;
        int32_t count = 0;
        for (size_t i = 0; i < steps.size();) {
            const int64_t t = steps[i].first;
            for (; i < steps.size() && steps[i].first == t; ++i) count += steps[i].second;
            if (line.empty() || line.back().second != count) line.push_back({t, count});
        }
        for (Run& r : w.runs) r.to = std::min(r.to, it.now);
        if (live && !w.runs.empty()) w.runs.back().to = it.now;
        put<uint32_t>(out, ok ? 1u : 0u);
        put<uint32_t>(out, static_cast<uint32_t>(w.runs.size()));
        put<uint32_t>(out, static_cast<uint32_t>(w.naps.size()));
        put<uint32_t>(out, static_cast<uint32_t>(line.size()));
        put<uint32_t>(out, static_cast<uint32_t>(stays.size()));
        put<uint32_t>(out, static_cast<uint32_t>(w.text.size()));
        out.reserve(out.size() + w.runs.size() * 24 + w.naps.size() * 16 + line.size() * 16 + stays.size() * 56 + w.text.size());
        for (const Run& r : w.runs) {
            put<int64_t>(out, r.id);
            put<int64_t>(out, r.from);
            put<int64_t>(out, r.to);
        }
        for (const Nap& p : w.naps) {
            put<int64_t>(out, p.from);
            put<int64_t>(out, std::min(p.to, it.now));
        }
        for (const auto& s : line) {
            put<int64_t>(out, s.first);
            put<int64_t>(out, s.second);
        }
        for (const Stay& s : stays) {
            put<int64_t>(out, s.from);
            put<int64_t>(out, s.to);
            put<double>(out, s.place);
            put<int32_t>(out, s.tab);
            put<int32_t>(out, s.window);
            put<int32_t>(out, s.run);
            put<int32_t>(out, s.flags);
            put<uint32_t>(out, s.url.at);
            put<uint32_t>(out, s.url.len);
            put<uint32_t>(out, s.title.at);
            put<uint32_t>(out, s.title.len);
        }
        out.insert(out.end(), w.text.begin(), w.text.end());
        const int32_t n = static_cast<int32_t>(stays.size());
        {
            std::lock_guard<std::mutex> lk(mu);
            answers[it.request] = std::move(out);
        }
        answered.notify_all();
        QueryPerformanceCounter(&b);
        s_read_us = static_cast<int32_t>((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart);
        post(WV_REWIND_WEEK, it.request, n);
    }
};

std::shared_ptr<Log> g_log;
// The block being made, by the one thread that makes them.
Bytes g_block;
bool g_begins = false;

}  // namespace

extern "C" {

int32_t wv_rewind_open(const uint16_t* file, int64_t most, wv_rewind_fn cb, void* user) {
    if (!file || !cb || most < 1024) return E_INVALIDARG;
    if (g_log) wv_rewind_close(5000);
    HWND poster = nullptr;
    const HRESULT hr = store_thread_setup(&poster);
    if (FAILED(hr)) return hr;
    auto s = std::make_shared<Log>();
    s->path = reinterpret_cast<const wchar_t*>(file);
    s->fresh = s->path + L".new";
    s->most = static_cast<uint64_t>(most);
    s->enough = s->most / 4 * 3;
    s->cb = cb;
    s->user = user;
    s->poster = poster;
    g_log = s;
    s->worker = std::thread([s] { s->run(); });
    return S_OK;
}

void wv_rewind_begin(int64_t at_ms, int64_t run) {
    g_block.clear();
    g_begins = run != 0;
    put<uint8_t>(g_block, g_begins ? RUN : CHANGES);
    put<int64_t>(g_block, at_ms);
    if (g_begins) put<int64_t>(g_block, run);
}

int32_t wv_rewind_tab(int32_t tab, int32_t window, int32_t flags, double place, const char* url, int32_t url_len, const char* title, int32_t title_len) {
    if (!url || url_len < 1 || url_len > 65535 || title_len < 0 || title_len > 65535) return E_INVALIDARG;
    put_tab(g_block, tab, window, flags, place, {url, static_cast<size_t>(url_len)}, {title ? title : "", title ? static_cast<size_t>(title_len) : 0});
    return S_OK;
}

void wv_rewind_same(int32_t tab, int32_t window, int32_t flags, double place) {
    put<uint8_t>(g_block, SAME);
    put<int32_t>(g_block, tab);
    put<int32_t>(g_block, window);
    put<uint8_t>(g_block, static_cast<uint8_t>(flags));
    put<double>(g_block, place);
}

int32_t wv_rewind_title(int32_t tab, const char* title, int32_t title_len) {
    if (title_len < 0 || title_len > 65535 || (title_len > 0 && !title)) return E_INVALIDARG;
    put<uint8_t>(g_block, TITLE);
    put<int32_t>(g_block, tab);
    put_text(g_block, title, static_cast<size_t>(title_len));
    return S_OK;
}

void wv_rewind_gone(int32_t tab) {
    put<uint8_t>(g_block, GONE);
    put<int32_t>(g_block, tab);
}

void wv_rewind_slept(int64_t from_ms, int64_t to_ms) {
    put<uint8_t>(g_block, SLEPT);
    put<int64_t>(g_block, from_ms);
    put<int64_t>(g_block, to_ms);
}

void wv_rewind_clock(int64_t by_ms) {
    put<uint8_t>(g_block, CLOCK);
    put<int64_t>(g_block, by_ms);
}

void wv_rewind_marks(const uint64_t* marks, int32_t count) {
    put_marks(g_block, std::vector<uint64_t>(marks, marks + (marks && count > 0 ? count : 0)));
}

void wv_rewind_stop(void) { put<uint8_t>(g_block, END); }

int32_t wv_rewind_write(void) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    if (g_block.empty()) return E_UNEXPECTED;
    Item it;
    it.what = Item::Block;
    seal(it.bytes, g_block);
    it.request = g_begins ? 1 : 0;
    g_block.clear();
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_rewind_read(int32_t request, int64_t now_ms) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.what = Item::Read;
    it.request = request;
    it.now = now_ms;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_rewind_week(int32_t request, const uint8_t** data, int32_t* length) {
    auto s = g_log;
    if (!s || !data || !length) return E_INVALIDARG;
    std::lock_guard<std::mutex> lk(s->mu);
    const auto it = s->answers.find(request);
    if (it == s->answers.end()) return E_BOUNDS;
    *data = it->second.data();
    *length = static_cast<int32_t>(it->second.size());
    return S_OK;
}

int32_t wv_rewind_wait(int32_t request, int32_t wait_ms) {
    auto s = g_log;
    if (!s) return 0;
    std::unique_lock<std::mutex> lk(s->mu);
    return s->answered.wait_for(lk, std::chrono::milliseconds(wait_ms), [&] { return s->answers.count(request) != 0; }) ? 1 : 0;
}

void wv_rewind_free(int32_t request) {
    auto s = g_log;
    if (!s) return;
    std::lock_guard<std::mutex> lk(s->mu);
    s->answers.erase(request);
}

uint64_t wv_rewind_hash(const char* url, int32_t url_len) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (int32_t i = 0; url && i < url_len; ++i) h = (h ^ static_cast<uint8_t>(url[i])) * 0x100000001b3ull;
    h ^= h >> 32;
    return h == 0 ? 1 : h;
}

int32_t wv_rewind_marked(uint64_t* out, int32_t capacity) {
    auto s = g_log;
    if (!s) return 0;
    std::lock_guard<std::mutex> lk(s->mu);
    const int32_t n = std::min<int32_t>(capacity, static_cast<int32_t>(s->marks.size()));
    for (int32_t i = 0; i < n; ++i) out[i] = s->marks[i];
    return n;
}

int32_t wv_rewind_clear(int32_t request, int64_t from_ms, int64_t to_ms, int64_t now_ms) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.what = Item::Clear;
    it.request = request;
    it.from = from_ms;
    it.to = to_ms;
    it.now = now_ms;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_rewind_forget(int32_t request, const char* url, int32_t url_len) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    if (!url || url_len < 1) return E_INVALIDARG;
    Item it;
    it.what = Item::Forget;
    it.request = request;
    it.url.assign(url, static_cast<size_t>(url_len));
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_rewind_tidy(int64_t keep_from_ms) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.what = Item::Tidy;
    it.from = keep_from_ms;
    s->enqueue(std::move(it));
    return S_OK;
}

int32_t wv_rewind_wipe(int32_t request) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    Item it;
    it.what = Item::Wipe;
    it.request = request;
    s->enqueue(std::move(it));
    return S_OK;
}

void wv_rewind_close(int32_t wait_ms) {
    auto s = g_log;
    g_log.reset();
    if (!s) return;
    s->detached = true;
    Item it;
    it.what = Item::Close;
    s->enqueue(std::move(it));
    if (!s->worker.joinable()) return;
    if (WaitForSingleObject(s->worker.native_handle(), static_cast<DWORD>(wait_ms < 0 ? 0 : wait_ms)) == WAIT_OBJECT_0) s->worker.join();
    else s->worker.detach();
}

int32_t wv_rewind_stats(int64_t* bytes, int32_t* writes, int32_t* rewrites, int32_t* read_us) {
    auto s = g_log;
    if (!s) return E_NOT_VALID_STATE;
    if (bytes) *bytes = s->s_bytes;
    if (writes) *writes = s->s_writes;
    if (rewrites) *rewrites = s->s_rewrites;
    if (read_us) *read_us = s->s_read_us;
    return S_OK;
}

#ifdef WVSHIM_TEST
void wv_rewind_test_fail(int32_t disk, int32_t swap) {
    g_disk_full = disk != 0;
    g_swap_fails = swap != 0;
}
#endif

}  // extern "C"
