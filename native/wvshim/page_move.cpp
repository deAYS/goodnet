// The page on the move (wvshim.h, wv_move_*): while its place changes, the page's frame is shown by DirectComposition over the
// window, as a live picture, together with a picture of how it looked before. Windows itself moves both, at the display's rate,
// whatever this thread does; the site is laid out once, unseen, under the old picture. A video plays on over that picture and
// grows or shrinks on the way to the place the new layout has for it. The old picture takes a while to come and to be looked
// through: it can be asked for on another thread before the move is (wv_move_ready), as a key goes down.
#define WVSHIM_BUILD
#include "wvshim.h"
#include "page_parts.h"
#include "store.h"

#include <windows.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

struct Place {
    int x = 0, y = 0, w = 0, h = 0, r = 0;
    // The upper corners, which may be square (WV_SQUARE_*).
    int left = 0, right = 0;
    // How wide the card's edge round it is.
    int edge = 1;
    static Place read(const int32_t* p) {
        int r = p[4] & 0xFFF;
        return {p[0], p[1], p[2], p[3], r, p[4] & WV_SQUARE_LEFT ? 0 : r, p[4] & WV_SQUARE_RIGHT ? 0 : r};
    }
    // How far the card's edge stands round it.
    int rim() const { return r > 0 ? edge : 0; }
};

// What the pages that move in one window are shown by: Windows gives a window one picture over its children, so two pages on
// their way at once hang in the same one, and what is said of both comes on the screen together.
struct Scene {
    HWND top = nullptr;
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDCompositionDevice> dc;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> root;
};
std::map<HWND, std::weak_ptr<Scene>> scenes;

HRESULT scene_of(HWND top, IUnknown* device, std::shared_ptr<Scene>& out) {
    out = scenes[top].lock();
    if (out) return S_OK;
    auto s = std::make_shared<Scene>();
    s->top = top;
    ComPtr<IDXGIDevice> dxgi;
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&dxgi));
    if (SUCCEEDED(hr)) hr = device->QueryInterface(IID_PPV_ARGS(&s->d3d));
    if (FAILED(hr)) return hr;
    s->d3d->GetImmediateContext(&s->ctx);
    hr = DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&s->dc));
    if (SUCCEEDED(hr)) hr = s->dc->CreateTargetForHwnd(top, TRUE, &s->target);
    if (SUCCEEDED(hr)) hr = s->dc->CreateVisual(&s->root);
    if (SUCCEEDED(hr)) hr = s->target->SetRoot(s->root.Get());
    if (FAILED(hr)) return hr;
    scenes[top] = s;
    out = s;
    return S_OK;
}

// The toolbar the card hangs from, in one colour with it (wv_move_begin): its colour, from where to where along the card's top
// it goes now and at the end, how far it reaches down to the card, and the curve left of the card, with where that is cut.
struct Cap {
    bool there = false;
    uint32_t rgb = 0;
    int left0 = 0, right0 = 0, left1 = 0, right1 = 0, room = 0, foot = 0, bar = 0;
};

// How far the move is after the share t of its time: cubic-bezier(.2, .2, .2, 1), as the bars go (Ease::Soft).
const double X1 = 0.2, Y1 = 0.2, X2 = 0.2, Y2 = 1.0;
double bez(double a, double b, double s) { return ((1 + 3 * a - 3 * b) * s + (3 * b - 6 * a)) * s * s + 3 * a * s; }
double slope(double a, double b, double s) { return (3 * (1 + 3 * a - 3 * b) * s + 2 * (3 * b - 6 * a)) * s + 3 * a; }
double eased(double t) {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    double lo = 0, hi = 1;
    for (int i = 0; i < 40; i++) {
        double s = (lo + hi) / 2;
        (bez(X1, X2, s) < t ? lo : hi) = s;
    }
    return bez(Y1, Y2, (lo + hi) / 2);
}

double clock_s() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

// The time as a page has it (Date.now()).
double unix_ms() {
    FILETIME t;
    GetSystemTimePreciseAsFileTime(&t);
    return static_cast<double>((static_cast<uint64_t>(t.dwHighDateTime) << 32 | t.dwLowDateTime) / 10) / 1000 - 11644473600000.0;
}

LARGE_INTEGER ticks(double s) {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    t.QuadPart = static_cast<LONGLONG>(s * static_cast<double>(f.QuadPart));
    return t;
}

bool like(uint32_t a, uint32_t b, int by) {
    for (int k = 0; k < 24; k += 8)
        if (std::abs(static_cast<int>((a >> k) & 255) - static_cast<int>((b >> k) & 255)) > by) return false;
    return true;
}

// What goes on beside a page whose picture ends at an edge, for each of its rows: the page's ground; the row's own colour where a
// header, or another part of the page in one colour, reaches the edge; or a picture, where one does. A line of text or a thin
// line that is cut off there ends, on the ground.
class Beside {
public:
    uint32_t ground = 0;

    // The picture is w wide, its columns 0 to end; left: beside its left edge.
    Beside(const uint32_t* px, int w, int h, int end, bool left, int dpi) : px_(px), w_(w), end_(end), left_(left), colour_(h), picture_(h) {
        // A row is calm when its outermost pixels are of one colour. The one most calm rows have is the ground.
        std::vector<bool> calm(h), other(h);
        std::unordered_map<uint32_t, int> many;
        int deep = (std::min)(MulDiv(12, dpi, 96), end), most = 0;
        ground = at(h / 2, 0);
        for (int y = 0; y < h; y++) {
            int d = 1;
            while (d < deep && like(at(y, d), at(y, 0), 3)) d++;
            calm[y] = d >= deep;
            if (calm[y] && ++many[at(y, 0)] > most) most = many[at(y, 0)], ground = at(y, 0);
        }
        for (int y = 0, next; y < h; y = next) {
            next = y + 1;
            while (calm[y] && next < h && calm[next] && like(at(next, 0), at(next - 1, 0), 3)) next++;
            bool plain = calm[y] && (like(at(y, 0), ground, 3) || own(y, next, MulDiv(8, dpi, 96)));
            for (int i = y; i < next; i++) colour_[i] = plain ? at(i, 0) : ground, other[i] = !plain;
        }
        for (int y = 0, next; y < h; y = next + 1) {
            next = y;
            while (next < h && other[next]) next++;
            if (next - y >= MulDiv(32, dpi, 96)) std::fill(picture_.begin() + y, picture_.begin() + next, true);
        }
    }

    // `wide` pixels of it. A picture goes on in a mirror and is soon only its colours there; clear: without the mirror, which
    // is then to be under this.
    std::vector<uint32_t> band(int wide, bool clear) const {
        int h = static_cast<int>(colour_.size());
        std::vector<uint32_t> b(static_cast<size_t>(wide) * h);
        for (int y = 0; y < h && wide > 0; y++) {
            if (!picture_[y]) {
                std::fill_n(b.data() + static_cast<size_t>(y) * wide, wide, colour_[y] | 0xFF000000);
                continue;
            }
            int end = y;
            while (end < h && picture_[end]) end++;
            soften(b, wide, y, end, clear);
            y = end - 1;
        }
        return b;
    }

private:
    const uint32_t* px_;
    int w_, end_;
    bool left_;
    std::vector<uint32_t> colour_;
    std::vector<bool> picture_;

    uint32_t at(int y, int d) const { return px_[static_cast<size_t>(y) * w_ + (left_ ? d : end_ - 1 - d)]; }

    // The rows y0 to y1 of the band: the mirror, and over it, stronger with every pixel away from the edge, the averages of its
    // squares, each going over into the next.
    void soften(std::vector<uint32_t>& b, int wide, int y0, int y1, bool clear) const {
        const int side = 32, sharp = 48;
        int cols = wide / side + 2, rows = (y1 - y0) / side + 2;
        std::vector<std::array<float, 3>> mean(static_cast<size_t>(cols) * rows);
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols; c++) {
                float sum[3] = {}, n = 0;
                for (int i = 0; i < 64; i++) {
                    uint32_t p = at((std::clamp)(y0 + (r * 2 - 1) * side / 2 + i / 8 * side / 4, y0, y1 - 1), (std::clamp)((c * 2 - 1) * side / 2 + i % 8 * side / 4, 0, end_ - 1));
                    for (int k = 0; k < 3; k++) sum[k] += static_cast<float>(p >> k * 8 & 255);
                    n++;
                }
                for (int k = 0; k < 3; k++) mean[static_cast<size_t>(r) * cols + c][k] = sum[k] / n;
            }
        for (int y = y0; y < y1; y++)
            for (int d = 0; d < wide; d++) {
                int r = (y - y0) / side, c = d / side;
                float fy = static_cast<float>((y - y0) % side) / side, fx = static_cast<float>(d % side) / side, t = (std::min)(1.0f, (d + 0.5f) / sharp);
                float a = t * t * (3 - 2 * t);
                uint32_t p = at(y, (std::min)(d, end_ - 1)), v = clear ? static_cast<uint32_t>(a * 255 + 0.5f) << 24 : 0xFF000000;
                const auto* m = &mean[static_cast<size_t>(r) * cols + c];
                for (int k = 0; k < 3; k++) {
                    float soft = (m[0][k] * (1 - fx) + m[1][k] * fx) * (1 - fy) + (m[cols][k] * (1 - fx) + m[cols + 1][k] * fx) * fy;
                    v |= static_cast<uint32_t>(soft * a + (clear ? 0 : static_cast<float>(p >> k * 8 & 255) * (1 - a)) + 0.5f) << k * 8;
                }
                b[static_cast<size_t>(y) * wide + (left_ ? wide - 1 - d : d)] = v;
            }
    }

    // Whether the rows y0 to y1 are a part of the page in one colour: much of what is between its two edges has it.
    bool own(int y0, int y1, int least) const {
        int64_t same = 0, all = 0;
        for (int y = y0; y < y1; y += (std::max)(1, (y1 - y0) / 16))
            for (int d = 0; d < end_; d += 4, all++) same += like(at(y, d), at(y, 0), 8);
        return y1 - y0 >= least ? same * 10 > all * 4 : same * 10 > all * 9;
    }
};

// Whether a scrollbar s wide stands there that has no ground of its own: a long thumb of one colour with the page's on both sides.
bool bare_scrollbar(const uint32_t* px, int w, int h, int s) {
    int run = 0;
    for (int y = 0; y < h && run <= 2 * s; y++) {
        const uint32_t* p = px + static_cast<size_t>(y + 1) * w - s;
        bool on = !like(p[s / 2], p[s - 1], 12) && like(p[0], p[s - 1], 3) && (run == 0 || like(p[s / 2], p[s / 2 - w], 3));
        run = on ? run + 1 : 0;
    }
    return run > 2 * s;
}

// A window as Windows shows it now, or its part from the upper left corner to w, h: into px, which goes when this does.
struct Print {
    HDC mem = nullptr;
    HBITMAP bm = nullptr;
    HGDIOBJ old = nullptr;
    uint32_t* px = nullptr;
    HRESULT hr = E_PENDING;
    // How long it took Windows: some 10 ms.
    double took = 0;

    Print() = default;
    Print(const Print&) = delete;
    Print& operator=(const Print&) = delete;
    ~Print() {
        if (mem) SelectObject(mem, old);
        if (bm) DeleteObject(bm);
        if (mem) DeleteDC(mem);
    }

    void take(HWND window, int w, int h) {
        HDC screen = GetDC(nullptr);
        mem = CreateCompatibleDC(screen);
        ReleaseDC(nullptr, screen);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        bm = CreateDIBSection(mem, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bm) {
            hr = E_OUTOFMEMORY;
            return;
        }
        old = SelectObject(mem, bm);
        double begun = clock_s();
        hr = PrintWindow(window, mem, PW_RENDERFULLCONTENT) ? S_OK : E_FAIL;
        GdiFlush();
        took = clock_s() - begun;
        px = static_cast<uint32_t*>(bits);
    }
};

// The page as it looks now, what was found in it, and what goes on beside it (Beside) where the wider place would show nothing. All
// this is work for the processor and a wait for Windows, and nothing here belongs to a thread.
struct Picture {
    HWND frame = nullptr;
    Place from, to;
    int dpi = 96;
    // When it was taken, how long that took Windows, and what came of it.
    double at = 0, took = 0;
    HRESULT hr = E_PENDING;
    int w = 0, h = 0;
    uint32_t* px = nullptr;
    int middle = 0, bar_w = 0, pad_left = 0, pad_right = 0, pad_bottom = 0;
    std::vector<page_parts::Part> parts;
    // The bands left and right of it, their see-through kind for a page that gets narrower, and the colour of the ground.
    std::vector<uint32_t> lb, rb, bb, left_clear, right_clear;
    uint32_t left_ground = 0, right_ground = 0;

    Picture(HWND f, const Place& a, const Place& b, int d) : frame(f), from(a), to(b), dpi(d), w(a.w), h(a.h) {}
    Picture(const Picture&) = delete;
    Picture& operator=(const Picture&) = delete;

    // Whether it is of the page as it is now, for this move.
    bool fits(HWND f, const Place& a, const Place& b, int d) const {
        return f == frame && a.w == from.w && a.h == from.h && a.r == from.r && a.left == from.left && a.right == from.right && b.w == to.w && b.h == to.h && d == dpi;
    }

    void take() {
        at = clock_s();
        print.take(frame, w, h);
        px = print.px;
        took = print.took;
        if (SUCCEEDED(print.hr)) study();
        hr = print.hr;
    }

    // What goes on below the page between the columns x0 and x1: the colour most of its last rows have there. The page's ground
    // may be another higher up, as beside a video that shines on it.
    uint32_t foot(int x0, int x1) const {
        std::unordered_map<uint32_t, int> many;
        uint32_t rgb = 0;
        int most = 0;
        for (int y = (std::max)(0, h - 4); y < h; y++)
            for (int x = (std::max)(0, x0); x < (std::min)(x1, w); x++) {
                uint32_t c = px[static_cast<size_t>(y) * w + x];
                if (++many[c & 0xF8F8F8] > most) most = many[c & 0xF8F8F8], rgb = c;
            }
        return rgb;
    }

private:
    Print print;

    void look();

    void study() {
        // What the round corners cut off is taken from beside them.
        int radius = from.r;
        for (int y = 0; y < radius && y < h / 2; y++) {
            double dy = radius - (y + 0.5);
            int in = (std::min)(w / 2, static_cast<int>(std::ceil(radius - std::sqrt(static_cast<double>(radius) * radius - dy * dy))) + 2);
            for (bool upper : {true, false}) {
                uint32_t* row = px + static_cast<size_t>(upper ? y : h - 1 - y) * w;
                if (!upper || from.left > 0) std::fill(row, row + in, row[in]);
                if (!upper || from.right > 0) std::fill(row + w - in, row + w, row[w - 1 - in]);
            }
        }
        look();
        int grow = to.w - from.w, core = w - bar_w;
        parts = page_parts::find(px, w, h, core, grow, middle != 0, dpi);
        pad_left = (middle || !parts.empty()) && grow > 0 ? grow - grow / 2 + 1 : 0;
        pad_right = bar_w + (grow > 0 ? (middle && parts.empty() ? grow - grow / 2 + 1 : grow) : 0);
        pad_bottom = (std::max)(0, to.h - from.h);
        Beside l(px, w, h, core, true, dpi), r(px, w, h, core, false, dpi);
        lb = l.band(pad_left, false);
        rb = r.band(pad_right, false);
        uint32_t under = foot(0, core) | 0xFF000000;
        bb.assign(static_cast<size_t>(pad_left + core + pad_right) * pad_bottom, under);
        left_ground = l.ground;
        right_ground = r.ground;
        if (grow >= 0) return;
        for (bool left : {true, false}) {
            std::vector<uint32_t>& b = left ? left_clear : right_clear;
            b = (left ? l : r).band(-grow, true);
            b.resize(static_cast<size_t>(-grow) * (h + pad_bottom), under);
        }
    }
};

// Finds the scrollbar and whether the page's content stands in its middle: rows all over the page begin and end with the same
// ground, as wide on the left as on the right.
void Picture::look() {
    middle = 0;
    bar_w = 0;
    if (to.w == from.w) return;
    int s = MulDiv(15, dpi, 96);
    const int rows = 60;
    if (w < 8 * s || h < rows) return;
    int same = 0, other = 0;
    for (int i = 0; i < rows; i++) {
        const uint32_t* p = px + static_cast<size_t>(h * (2 * i + 1) / (2 * rows)) * w;
        if (like(p[w - 1], p[w - s + 1], 2)) same++;
        if (!like(p[w - 1], p[w - s - 2], 2)) other++;
    }
    if ((same > rows * 8 / 10 && other > rows / 2) || bare_scrollbar(px, w, h, s)) bar_w = s;
    int end = w - bar_w;
    // How much ground each row has on its left and on its right; none for one with other ground at its two ends.
    std::vector<std::pair<int, int>> ground;
    for (int i = 0; i < rows; i++) {
        const uint32_t* p = px + static_cast<size_t>(h * (2 * i + 1) / (2 * rows)) * w;
        if (!like(p[0], p[end - 1], 4)) {
            ground.push_back({0, 0});
            continue;
        }
        int l = 0, r = end - 1;
        while (l < end && like(p[l], p[0], 6)) l++;
        if (l == end) continue;
        while (r > l && like(p[r], p[0], 6)) r--;
        ground.push_back({l, end - 1 - r});
    }
    if (ground.size() < static_cast<size_t>(rows / 6)) return;
    std::sort(ground.begin(), ground.end());
    // The column begins where most rows do, but for a few that go across the page (a header). It ends where the longest of the
    // others does: lines of text end anywhere.
    int l = ground[ground.size() / 5].first, r = w;
    for (auto& g : ground)
        if (g.first >= l - 2) r = (std::min)(r, g.second);
    int least = (std::max)(MulDiv(48, dpi, 96), (from.w - to.w) / 2);
    middle = (std::min)(l, r) >= least && std::abs(l - r) <= MulDiv(40, dpi, 96) + l / 10 ? 1 : 0;
}

// A picture asked for ahead of the move (wv_move_ready). Its thread keeps it by itself: whoever asked may be gone when it is done.
struct Ready {
    std::shared_ptr<Picture> picture;
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~Ready() { CloseHandle(done); }
};
// The last two of each page: while the newer is still being taken, the older one will do.
std::vector<std::shared_ptr<Ready>> ready;
// One that is older shows the page as it was, not as it is.
const double READY_S = 0.6;

// The newest one that is of this page and this move; waits only when there is none but one under way. Else a new one.
std::shared_ptr<Picture> picture_of(HWND frame, const Place& from, const Place& to, int dpi) {
    std::vector<std::shared_ptr<Ready>> asked;
    for (auto& r : ready)
        if (r->picture->frame == frame) asked.push_back(r);
    ready.erase(std::remove_if(ready.begin(), ready.end(), [frame](const std::shared_ptr<Ready>& r) { return r->picture->frame == frame; }), ready.end());
    for (DWORD wait : {0, 100})
        for (auto r = asked.rbegin(); r != asked.rend(); ++r)
            if ((*r)->picture->fits(frame, from, to, dpi) && WaitForSingleObject((*r)->done, wait) == WAIT_OBJECT_0 &&
                SUCCEEDED((*r)->picture->hr) && clock_s() - (*r)->picture->at < READY_S)
                return (*r)->picture;
    auto p = std::make_shared<Picture>(frame, from, to, dpi);
    p->take();
    return p;
}

}  // namespace

struct wv_move {
    HWND top = nullptr, frame = nullptr;
    // The one of the window, with its device.
    std::shared_ptr<Scene> scene;
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDCompositionDevice> dc;
    // body holds the page's round corners; page, in it, is what moves: the old picture (paper, opaque, under everything, and still,
    // which fades), and the live page between the two. The scrollbar stays at the right edge, in side: bar is the picture's,
    // live_bar the live page's own. A page that gets narrower is too narrow on the way: left_ground and right_ground (Beside), and
    // where they are clear, as a picture reaches the edge, the live page in a mirror (left_end, right_end) fill what is missing.
    ComPtr<IDCompositionVisual> root, ring, body, page, paper, left_end, right_end, left_ground, right_ground, live, still, side, bar, live_bar;
    ComPtr<IDCompositionRectangleClip> ring_clip, body_clip;
    // The toolbar's part over the card's edge and behind its upper corners (cap_plain, in cap), and the curve (joint).
    ComPtr<IDCompositionVisual> cap, cap_plain, joint_box, joint;
    ComPtr<IDCompositionRectangleClip> cap_clip;
    Cap top_end;
    ComPtr<IDCompositionEffectGroup> still_fade;
    // The parts of the page that go another way than the page itself (page_parts.h), from the left: each is that part of the old
    // picture again, over it, and that part of the live page, over it, where it is looked for in the new layout. Where the next
    // part goes away from it, its last column is drawn out (more) up to there: the old picture's as the page gets wider, the
    // live one's as it gets narrower.
    struct Piece {
        page_parts::Part part;
        ComPtr<IDCompositionVisual> old_box, old, old_more, new_box, now, now_more;
        // The soft edges of the old picture's part, over the ground beside and above it, where that is not of one colour.
        ComPtr<IDCompositionVisual> left, up;
        // How far it goes from the page's left edge; beside: on the right of the video, which it goes with.
        int by = 0;
        bool beside = false;
        // Then it goes with the video's run, from b0 to b1.
        double b0 = 0, b1 = 0;
    };
    std::vector<Piece> pieces;

    Place from, to;
    // Where the content of a wider page stands: 0 at the same distance from its left edge, 1 in its middle.
    int middle = 0;
    // The bands beside and under the old picture, and the width of its scrollbar, which stays at the right edge.
    int pad_left = 0, pad_right = 0, pad_bottom = 0, bar_w = 0;
    // The move goes from q0 to q1 (0: from, 1: to) since `began`, for ms. Until then it goes from p0, where it was when it was told
    // (said), to q0: it goes on as it did, for the moment the host's window takes to follow. The old picture's opacity likewise.
    struct Run {
        double p0 = 0, q0 = 0, q1 = 0, said = 0, began = 0, ms = 0;
        double at(double t) const {
            if (ms <= 0) return q1;
            return t < began ? p0 + (q0 - p0) * (t - said) / (began - said) : q0 + (q1 - q0) * eased((t - began) * 1000 / ms);
        }
        double q() const { return at(clock_s()); }
    } run;
    // The video (wv_move_video): the live page's part `seen`, drawn as large as the place it has on the way from v0 to v1. That is
    // a run of its own, once the site has told another end. In the old picture its place is plain ground (hole), and what
    // stood under it, in the same column, goes down or up with its foot (below).
    struct Box {
        double x = 0, y = 0, w = 0, h = 0;
    };
    ComPtr<IDCompositionVisual> video, video_old, hole, below_ground, below;
    // A copy of it, over it while the page is drawn anew (wv_move_video_hold), and the print that is being taken for that.
    ComPtr<IDCompositionVisual> held;
    std::shared_ptr<Print> taking;
    // Whoever comes back from another thread looks at this first: the move may be over.
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);
    // How far the part of the page it stands in goes from the page's left edge.
    int video_by = 0;
    ComPtr<IDCompositionScaleTransform> video_size;
    bool has_video = false;
    Box seen, home, v0, v1;
    Run video_run;
    double o0 = 1, o1 = 1, faded = 0, fade_ms = 0;
    // Whether the frame is shown as part of the picture, and no longer itself.
    bool layered = false, cloaked = false;
    // Whether the live page is laid out for its place at the end already.
    bool laid = true;
    // How wide the live page is laid out while it is pulled (wv_move_pull), 0 otherwise.
    int pulled_w = 0;

    double opacity() const {
        double t = fade_ms <= 0 ? 1 : (clock_s() - faded) * 1000 / fade_ms;
        return t >= 1 ? o1 : o1 + (o0 - o1) * (1 - t) * (1 - t) * (1 - t);
    }

    // A value going from a to b (their places at q 0 and 1) with the move, or with another run.
    template <typename Set>
    HRESULT go(double a, double b, Set set) { return go(run, a, b, set); }
    template <typename Set>
    HRESULT go(const Run& with, double a, double b, Set set) {
        double va = a + (b - a) * with.q0, vb = a + (b - a) * with.q1, ms = with.ms;
        if (ms <= 0 || va == vb || clock_s() >= with.began + ms / 1000) {
            // Another value first: Windows takes the one a property had before its animation for no change, and the animation stays.
            set(nullptr, static_cast<float>(vb + 1));
            return set(nullptr, static_cast<float>(vb));
        }
        ComPtr<IDCompositionAnimation> an;
        HRESULT hr = dc->CreateAnimation(&an);
        // All that moves has one beginning on the clock, so what is changed on the way goes on where it is. It has the way up to the
        // beginning of the move too: before an animation begins Windows shows what the property was without it. The same for each
        // property, whenever it is said: Windows rounds the times of an animation's parts, and what stands side by side has to be
        // rounded alike, or one is a pixel or two ahead of the other for a while.
        double wait = with.began - with.said;
        if (SUCCEEDED(hr)) hr = an->SetAbsoluteBeginTime(ticks(with.said));
        if (SUCCEEDED(hr) && wait > 0) {
            double now = a + (b - a) * with.p0;
            hr = an->AddCubic(0, static_cast<float>(now), static_cast<float>((va - now) / wait), 0, 0);
        }
        if (FAILED(hr)) return hr;
        const int parts = 12;
        double s = ms / 1000;
        for (int i = 0; i < parts; i++) {
            // One cubic a part, with the curve's own values and slopes at both ends.
            double k0 = static_cast<double>(i) / parts, k1 = static_cast<double>(i + 1) / parts;
            double t0 = bez(X1, X2, k0) * s, t1 = bez(X1, X2, k1) * s, h = t1 - t0;
            double p0 = va + (vb - va) * bez(Y1, Y2, k0), p1 = va + (vb - va) * bez(Y1, Y2, k1);
            double m0 = (vb - va) * slope(Y1, Y2, k0) / (slope(X1, X2, k0) * s), m1 = (vb - va) * slope(Y1, Y2, k1) / (slope(X1, X2, k1) * s);
            hr = an->AddCubic(wait + t0, static_cast<float>(p0), static_cast<float>(m0), static_cast<float>((3 * (p1 - p0) / h - 2 * m0 - m1) / h),
                              static_cast<float>((2 * (p0 - p1) / h + m0 + m1) / (h * h)));
            if (FAILED(hr)) return hr;
        }
        hr = an->End(wait + s, static_cast<float>(vb));
        return FAILED(hr) ? hr : set(an.Get(), 0.0f);
    }

    // The clip of the card (rim false), or of its edge round it, with their corners.
    HRESULT edges(IDCompositionRectangleClip* c, bool rim) {
        int rim0 = rim ? from.rim() : 0, rim1 = rim ? to.rim() : 0;
        using R = IDCompositionRectangleClip;
        using Moving = HRESULT (STDMETHODCALLTYPE R::*)(IDCompositionAnimation*);
        using Fixed = HRESULT (STDMETHODCALLTYPE R::*)(float);
        auto put = [&](double a, double b, Moving moving, Fixed fixed) {
            return go(a, b, [&](IDCompositionAnimation* an, float v) { return an ? (c->*moving)(an) : (c->*fixed)(v); });
        };
        HRESULT hr = put(from.x - rim0, to.x - rim1, &R::SetLeft, &R::SetLeft);
        if (SUCCEEDED(hr)) hr = put(from.y - rim0, to.y - rim1, &R::SetTop, &R::SetTop);
        if (SUCCEEDED(hr)) hr = put(from.x + from.w + rim0, to.x + to.w + rim1, &R::SetRight, &R::SetRight);
        if (SUCCEEDED(hr)) hr = put(from.y + from.h + rim0, to.y + to.h + rim1, &R::SetBottom, &R::SetBottom);
        auto corner = [&](int a, int b, Moving moving, Fixed fixed) {
            if (SUCCEEDED(hr)) hr = put(a + rim0, b + rim1, moving, fixed);
        };
        int l0 = rim ? from.r : from.left, l1 = rim ? to.r : to.left, r0 = rim ? from.r : from.right, r1 = rim ? to.r : to.right;
        corner(l0, l1, &R::SetTopLeftRadiusX, &R::SetTopLeftRadiusX), corner(l0, l1, &R::SetTopLeftRadiusY, &R::SetTopLeftRadiusY);
        corner(r0, r1, &R::SetTopRightRadiusX, &R::SetTopRightRadiusX), corner(r0, r1, &R::SetTopRightRadiusY, &R::SetTopRightRadiusY);
        corner(from.r, to.r, &R::SetBottomLeftRadiusX, &R::SetBottomLeftRadiusX), corner(from.r, to.r, &R::SetBottomLeftRadiusY, &R::SetBottomLeftRadiusY);
        corner(from.r, to.r, &R::SetBottomRightRadiusX, &R::SetBottomRightRadiusX), corner(from.r, to.r, &R::SetBottomRightRadiusY, &R::SetBottomRightRadiusY);
        return hr;
    }

    HRESULT offset(IDCompositionVisual* v, double x0, double x1, double y0, double y1) {
        HRESULT hr = go(x0, x1, [&](IDCompositionAnimation* an, float to_v) { return an ? v->SetOffsetX(an) : v->SetOffsetX(to_v); });
        if (FAILED(hr)) return hr;
        return go(y0, y1, [&](IDCompositionAnimation* an, float to_v) { return an ? v->SetOffsetY(an) : v->SetOffsetY(to_v); });
    }

    // Every part where the move takes it.
    HRESULT place_all() {
        HRESULT hr = edges(ring_clip.Get(), true);
        if (SUCCEEDED(hr)) hr = edges(body_clip.Get(), false);
        if (SUCCEEDED(hr)) hr = offset(page.Get(), from.x, to.x + shift(), from.y, to.y);
        if (SUCCEEDED(hr) && side) hr = offset(side.Get(), from.x + from.w, to.x + to.w, from.y, to.y);
        for (Piece& p : pieces) {
            if (SUCCEEDED(hr) && !p.beside) hr = offset(p.old_box.Get(), 0, p.by - shift(), 0, 0);
            if (SUCCEEDED(hr)) hr = offset(p.new_box.Get(), laid ? -p.by : 0, laid ? -shift() : p.by - shift(), 0, 0);
        }
        if (SUCCEEDED(hr) && has_video) hr = offset(video_old.Get(), 0, video_by - shift(), 0, 0);
        if (SUCCEEDED(hr) && has_video) hr = place_video();
        if (SUCCEEDED(hr) && cap) hr = place_cap();
        return hr;
    }

    // Where the video stands now, in the page's own pixels.
    Box video_now() const {
        double q = video_run.q();
        return {v0.x + (v1.x - v0.x) * q, v0.y + (v1.y - v0.y) * q, v0.w + (v1.w - v0.w) * q, v0.h + (v1.h - v0.h) * q};
    }

    // The video and what goes with it on their way.
    HRESULT place_video() {
        double sx = 1 / seen.w, sy = 1 / seen.h;
        video->SetClip(D2D1_RECT_F{static_cast<float>(seen.x), static_cast<float>(seen.y), static_cast<float>(seen.x + seen.w), static_cast<float>(seen.y + seen.h)});
        IDCompositionScaleTransform* t = video_size.Get();
        IDCompositionVisual* v = video.Get();
        const Run& r = video_run;
        HRESULT hr = go(r, v0.w * sx, v1.w * sx, [&](IDCompositionAnimation* an, float to_v) { return an ? t->SetScaleX(an) : t->SetScaleX(to_v); });
        if (SUCCEEDED(hr)) hr = go(r, v0.h * sy, v1.h * sy, [&](IDCompositionAnimation* an, float to_v) { return an ? t->SetScaleY(an) : t->SetScaleY(to_v); });
        if (SUCCEEDED(hr)) hr = go(r, v0.x - seen.x * v0.w * sx, v1.x - seen.x * v1.w * sx, [&](IDCompositionAnimation* an, float to_v) { return an ? v->SetOffsetX(an) : v->SetOffsetX(to_v); });
        if (SUCCEEDED(hr)) hr = go(r, v0.y - seen.y * v0.h * sy, v1.y - seen.y * v1.h * sy, [&](IDCompositionAnimation* an, float to_v) { return an ? v->SetOffsetY(an) : v->SetOffsetY(to_v); });
        for (Piece& p : pieces) {
            if (!p.beside || FAILED(hr)) continue;
            IDCompositionVisual* o = p.old_box.Get();
            hr = go(r, p.b0, p.b1, [&](IDCompositionAnimation* an, float to_v) { return an ? o->SetOffsetX(an) : o->SetOffsetX(to_v); });
        }
        double foot = home.y + home.h;
        if (SUCCEEDED(hr) && below) hr = go(r, v0.y + v0.h - foot, v1.y + v1.h - foot, [&](IDCompositionAnimation* an, float to_v) { return an ? below->SetOffsetY(an) : below->SetOffsetY(to_v); });
        return hr;
    }

    HRESULT place_cap() {
        const Cap& e = top_end;
        int deep = (std::max)(from.r, to.r);
        IDCompositionRectangleClip* c = cap_clip.Get();
        auto put = [&](double a, double b, auto set) { return go(a, b, set); };
        HRESULT hr = put(e.left0, e.left1, [&](IDCompositionAnimation* an, float v) { return an ? c->SetLeft(an) : c->SetLeft(v); });
        if (SUCCEEDED(hr)) hr = put(e.right0, e.right1, [&](IDCompositionAnimation* an, float v) { return an ? c->SetRight(an) : c->SetRight(v); });
        if (SUCCEEDED(hr)) hr = put(from.y - e.room, to.y - e.room, [&](IDCompositionAnimation* an, float v) { return an ? c->SetTop(an) : c->SetTop(v); });
        if (SUCCEEDED(hr)) hr = put(from.y + deep, to.y + deep, [&](IDCompositionAnimation* an, float v) { return an ? c->SetBottom(an) : c->SetBottom(v); });
        if (SUCCEEDED(hr) && joint) hr = offset(joint.Get(), from.x - e.foot, to.x - e.foot, from.y - e.room, to.y - e.room);
        return hr;
    }

    // The cap in its colour.
    HRESULT paint_cap() {
        ComPtr<IDCompositionSurface> one, curve;
        HRESULT hr = surface(1, 1, &one, {{RECT{0, 0, 1, 1}, &top_end.rgb, 1}});
        if (SUCCEEDED(hr)) hr = cap_plain->SetContent(one.Get());
        if (FAILED(hr) || !joint) return hr;
        // The square but for a quarter of a circle round its lower left corner, each pixel by how much of it is outside.
        int n = top_end.foot;
        std::vector<uint32_t> px(static_cast<size_t>(n) * n);
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                int out = 0;
                for (int i = 0; i < 64; i++) {
                    double dx = x + (i % 8 + 0.5) / 8, dy = n - y - (i / 8 + 0.5) / 8;
                    if (dx * dx + dy * dy > static_cast<double>(n) * n) out++;
                }
                uint32_t a = (out * 255 + 32) / 64, v = a << 24;
                for (int k = 0; k < 24; k += 8) v |= ((top_end.rgb >> k & 255) * a + 127) / 255 << k;
                px[static_cast<size_t>(y) * n + x] = v;
            }
        hr = surface(n, n, &curve, {{RECT{0, 0, n, n}, px.data(), n}}, DXGI_ALPHA_MODE_PREMULTIPLIED);
        return FAILED(hr) ? hr : joint->SetContent(curve.Get());
    }

    // A visual on whole pixels, so nothing is soft on the way.
    HRESULT visual(ComPtr<IDCompositionVisual>& v) {
        HRESULT hr = dc->CreateVisual(&v);
        if (SUCCEEDED(hr)) hr = v->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        if (SUCCEEDED(hr)) hr = v->SetBorderMode(DCOMPOSITION_BORDER_MODE_HARD);
        return hr;
    }

    // How much further from the left edge the content stands in the last layout than in the old one.
    int shift() const { return middle ? (to.w - from.w) / 2 : 0; }

    // The content of the live page stays over the one of the old picture.
    HRESULT inner() {
        for (IDCompositionVisual* v : {paper.Get(), still.Get()}) v->SetOffsetX(static_cast<float>(-pad_left));
        if (side) {
            float w = static_cast<float>(pulled_w > 0 ? pulled_w : laid ? to.w : from.w), h = static_cast<float>((std::max)(from.h, to.h));
            live->SetClip(D2D1_RECT_F{0, 0, w - bar_w, h});
            live_bar->SetClip(D2D1_RECT_F{w - bar_w, 0, w, h});
            live_bar->SetOffsetX(-w);
        }
        place_pieces();
        if (left_end) {
            int most = from.w - to.w, w = to.w - bar_w, wide = laid ? most : 0;
            mirror(left_end.Get(), 0, wide, -shift());
            mirror(right_end.Get(), w - wide, w, w - shift());
            left_ground->SetOffsetX(static_cast<float>(-shift() - most));
            right_ground->SetOffsetX(static_cast<float>(w - shift()));
            D2D1_RECT_F all{0, 0, static_cast<float>(wide), static_cast<float>((std::max)(from.h, to.h))};
            left_ground->SetClip(all);
            right_ground->SetClip(all);
        }
        return live->SetOffsetX(static_cast<float>(laid ? -shift() : 0));
    }

    // The columns x0 to x1 of the live page in a mirror that stands at `at`: its left edge if x0 is 0, else its right one, x1.
    void mirror(IDCompositionVisual* v, int x0, int x1, int at) {
        D2D_MATRIX_3X2_F m{};
        m._11 = -1;
        m._22 = 1;
        m._31 = static_cast<float>(x0 == 0 ? at : at + x1);
        v->SetTransform(m);
        v->SetClip(D2D1_RECT_F{static_cast<float>(x0), 0, static_cast<float>(x1), static_cast<float>((std::max)(from.h, to.h))});
    }

    HRESULT surface(int w, int h, IDCompositionSurface** out, const std::vector<std::tuple<RECT, const uint32_t*, int>>& parts,
                    DXGI_ALPHA_MODE alpha = DXGI_ALPHA_MODE_IGNORE) {
        ComPtr<IDCompositionSurface> s;
        HRESULT hr = dc->CreateSurface(w, h, DXGI_FORMAT_B8G8R8A8_UNORM, alpha, &s);
        if (FAILED(hr)) return hr;
        ComPtr<ID3D11Texture2D> t;
        POINT at{};
        hr = s->BeginDraw(nullptr, IID_PPV_ARGS(&t), &at);
        if (FAILED(hr)) return hr;
        for (auto& [r, px, pitch] : parts) {
            if (r.right <= r.left || r.bottom <= r.top) continue;
            D3D11_BOX b = {static_cast<UINT>(at.x + r.left), static_cast<UINT>(at.y + r.top), 0, static_cast<UINT>(at.x + r.right), static_cast<UINT>(at.y + r.bottom), 1};
            ctx->UpdateSubresource(t.Get(), 0, &b, px, static_cast<UINT>(pitch * 4), 0);
        }
        hr = s->EndDraw();
        if (SUCCEEDED(hr)) *out = s.Detach();
        return hr;
    }

    HRESULT hold(const Print* p);
    void release();

    // The old picture and all that is made of it.
    HRESULT lay_still();
    HRESULT cut_pieces(IDCompositionSurface* px);
    template <typename Pixel>
    HRESULT soften(Piece& p, Pixel pixel);
    void place_pieces();
    HRESULT add_video(const Box& now, Box end);
    uint32_t ground_of(const Box& b) const;
    std::shared_ptr<Picture> picture;
    ComPtr<IDCompositionSurface> still_px;
    ComPtr<IUnknown> live_px;
};

// Without a print that is ready it is the video of the old picture.
HRESULT wv_move::hold(const Print* p) {
    bool now = p && SUCCEEDED(p->hr);
    const Box& b = now ? seen : home;
    int x = static_cast<int>(b.x), y = static_cast<int>(b.y), w = static_cast<int>(b.w), h = static_cast<int>(b.h), all = now ? x + w : picture->w;
    if (!now && (x < 0 || y < 0 || x + w > picture->w || y + h > picture->h)) return E_FAIL;
    ComPtr<IDCompositionSurface> one;
    HRESULT hr = surface(w, h, &one, {{RECT{0, 0, w, h}, (now ? p->px : picture->px) + static_cast<size_t>(y) * all + x, all}});
    if (SUCCEEDED(hr)) hr = visual(held);
    if (SUCCEEDED(hr)) hr = held->SetContent(one.Get());
    if (FAILED(hr)) return hr;
    held->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR);
    D2D_MATRIX_3X2_F m{};
    m._11 = static_cast<float>(seen.w / w);
    m._22 = static_cast<float>(seen.h / h);
    m._31 = static_cast<float>(seen.x);
    m._32 = static_cast<float>(seen.y);
    held->SetTransform(m);
    // In it, so it goes and grows with it.
    video->AddVisual(held.Get(), TRUE, nullptr);
    return dc->Commit();
}

// Seen with the next commit.
void wv_move::release() {
    taking.reset();
    if (held) video->RemoveVisual(held.Get());
    held.Reset();
}

HRESULT wv_move::cut_pieces(IDCompositionSurface* px) {
    IDCompositionVisual* under = nullptr;
    for (Piece& p : pieces) {
        HRESULT hr = S_OK;
        for (auto v : {std::ref(p.old_box), std::ref(p.old), std::ref(p.old_more), std::ref(p.new_box), std::ref(p.now), std::ref(p.now_more)})
            if (SUCCEEDED(hr)) hr = visual(v.get());
        if (SUCCEEDED(hr)) hr = p.old->SetContent(px);
        if (SUCCEEDED(hr)) hr = p.old_more->SetContent(px);
        if (FAILED(hr)) return hr;
        p.old_box->AddVisual(p.old.Get(), FALSE, nullptr);
        p.old_box->AddVisual(p.old_more.Get(), TRUE, p.old.Get());
        p.new_box->AddVisual(p.now.Get(), FALSE, nullptr);
        p.new_box->AddVisual(p.now_more.Get(), TRUE, p.now.Get());
        still->AddVisual(p.old_box.Get(), under != nullptr, under);
        under = p.old_box.Get();
    }
    return S_OK;
}

// The soft edges of a piece: the ground at its left, for a piece that goes over the one before it, and the ground above it, which
// go from nothing to what `pixel` gives for them.
template <typename Pixel>
HRESULT wv_move::soften(Piece& p, Pixel pixel) {
    int grow = to.w - from.w, core = from.w - bar_w;
    int x0 = p.part.x0 > 0 ? p.part.x0 : -pad_left, x1 = p.part.x1 < core ? p.part.x1 + (std::max)(0, grow) : core + pad_right;
    int wide = grow < 0 ? p.part.left : 0;
    auto edge = [&](ComPtr<IDCompositionVisual>& v, int left, int top, int right, int bottom) {
        int w = right - left, h = bottom - top;
        if (w <= 0 || h <= 0) return S_OK;
        std::vector<uint32_t> b(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                float a = 1;
                if (wide > 0 && left + x < p.part.x0 + wide) a *= (left + x - p.part.x0 + 0.5f) / wide;
                if (top + y < p.part.y0) a *= (top + y - p.part.y0 + p.part.up + 0.5f) / p.part.up;
                uint32_t c = pixel(p.part.x1 < core ? (std::min)(left + x, p.part.x1 - 1) : left + x, top + y), o = static_cast<uint32_t>(a * 255 + 0.5f) << 24;
                for (int k = 0; k < 24; k += 8) o |= static_cast<uint32_t>(static_cast<float>(c >> k & 255) * a + 0.5f) << k;
                b[static_cast<size_t>(y) * w + x] = o;
            }
        ComPtr<IDCompositionSurface> s;
        HRESULT hr = surface(w, h, &s, {{RECT{0, 0, w, h}, b.data(), w}}, DXGI_ALPHA_MODE_PREMULTIPLIED);
        if (SUCCEEDED(hr)) hr = visual(v);
        if (SUCCEEDED(hr)) hr = v->SetContent(s.Get());
        if (FAILED(hr)) return hr;
        // still stands pad_left to the left of the page.
        v->SetOffsetX(static_cast<float>(left + pad_left));
        v->SetOffsetY(static_cast<float>(top));
        return p.old_box->AddVisual(v.Get(), TRUE, p.old_more.Get());
    };
    HRESULT hr = edge(p.left, p.part.x0, p.part.y0, p.part.x0 + wide, p.part.y1);
    return FAILED(hr) ? hr : edge(p.up, x0, p.part.y0 - p.part.up, x1, p.part.y0);
}

// What each piece shows of the old picture, whose own columns begin at pad_left, and of the live page.
void wv_move::place_pieces() {
    int grow = to.w - from.w, wide = std::abs(grow) + 1;
    // The columns x0 to x1, down to the foot of a page that gets taller; and the last of them, `wide` times.
    auto cut = [&](Piece& p, IDCompositionVisual* v, IDCompositionVisual* more, int x0, int x1, bool drawn_out) {
        float y0 = static_cast<float>(p.part.y0), y1 = static_cast<float>(p.part.y1 < from.h ? p.part.y1 : (std::max)(from.h, to.h)), last = static_cast<float>(x1 - 1);
        v->SetClip(D2D1_RECT_F{static_cast<float>(x0), y0, static_cast<float>(x1), y1});
        D2D_MATRIX_3X2_F m{};
        m._11 = static_cast<float>(wide);
        m._22 = 1;
        m._31 = last + 1 - last * m._11;
        more->SetTransform(m);
        more->SetClip(D2D1_RECT_F{last, y0, drawn_out ? last + 1 : last, y1});
    };
    for (size_t i = 0; i < pieces.size(); i++) {
        Piece& p = pieces[i];
        bool first = p.part.x0 == 0, end = p.part.x1 == from.w - bar_w;
        int x0 = p.part.x0 + pad_left, x1 = p.part.x1 + pad_left;
        cut(p, p.old.Get(), p.old_more.Get(), first ? 0 : x0 + (p.left ? p.part.left : 0), end ? x1 + pad_right : x1, !end && grow > 0);
        int next = laid && !end ? pieces[i + 1].by : 0, by = laid ? p.by : 0;
        cut(p, p.now.Get(), p.now_more.Get(), first ? 0 : p.part.x0 + by, end ? (laid ? to.w : from.w) - bar_w : p.part.x1 + next, !end && laid && grow < 0);
    }
}

HRESULT wv_move::lay_still() {
    const Picture& p0 = *picture;
    int w = p0.w, h = p0.h, grow = to.w - from.w, core = w - p0.bar_w;
    middle = p0.middle;
    bar_w = p0.bar_w;
    pad_left = p0.pad_left;
    pad_right = p0.pad_right;
    pad_bottom = p0.pad_bottom;
    for (auto& part : p0.parts) {
        Piece p;
        p.part = part;
        p.by = static_cast<int>(std::round(part.at * grow));
        pieces.push_back(p);
    }
    int all = pad_left + core + pad_right, high = h + pad_bottom;
    HRESULT hr = S_OK;
    ComPtr<IDCompositionSurface> strip;
    for (bool left : {true, false}) {
        if (grow >= 0) break;
        ComPtr<IDCompositionSurface> one;
        ComPtr<IDCompositionVisual>& v = left ? left_ground : right_ground;
        if (SUCCEEDED(hr)) hr = surface(-grow, high, &one, {{RECT{0, 0, -grow, high}, (left ? p0.left_clear : p0.right_clear).data(), -grow}}, DXGI_ALPHA_MODE_PREMULTIPLIED);
        if (SUCCEEDED(hr)) hr = visual(v);
        if (SUCCEEDED(hr)) hr = v->SetContent(one.Get());
    }
    if (SUCCEEDED(hr)) hr = surface(all, high, &still_px, {{RECT{pad_left, 0, pad_left + core, h}, p0.px, w}, {RECT{0, 0, pad_left, h}, p0.lb.data(), pad_left},
                                                          {RECT{pad_left + core, 0, all, h}, p0.rb.data(), pad_right}, {RECT{0, h, all, h + pad_bottom}, p0.bb.data(), all}});
    if (SUCCEEDED(hr)) hr = paper->SetContent(still_px.Get());
    if (SUCCEEDED(hr)) hr = still->SetContent(still_px.Get());
    if (SUCCEEDED(hr)) hr = cut_pieces(still_px.Get());
    for (Piece& p : pieces)
        if (SUCCEEDED(hr) && (p.part.left > 0 || p.part.up > 0))
            hr = soften(p, [&](int x, int y) {
                if (x < 0) return x + pad_left < 0 ? p0.left_ground : p0.lb[static_cast<size_t>(y) * pad_left + x + pad_left];
                if (x < core) return p0.px[static_cast<size_t>(y) * w + x];
                return x - core < pad_right ? p0.rb[static_cast<size_t>(y) * pad_right + x - core] : p0.right_ground;
            });
    if (SUCCEEDED(hr) && bar_w > 0) {
        hr = surface(bar_w, h, &strip, {{RECT{0, 0, bar_w, h}, p0.px + core, w}});
        for (auto v : {std::ref(side), std::ref(live_bar), std::ref(bar)})
            if (SUCCEEDED(hr)) hr = visual(v.get());

        if (SUCCEEDED(hr)) hr = bar->SetContent(strip.Get());
        if (SUCCEEDED(hr)) hr = bar->SetOffsetX(static_cast<float>(-bar_w));
    }
    return hr;
}

// The colour beside the box in the old picture.
uint32_t wv_move::ground_of(const Box& b) const {
    const Picture& p = *picture;
    int y = std::clamp(static_cast<int>(b.y + b.h / 2), 0, p.h - 1), right = static_cast<int>(b.x + b.w) + 3, left = static_cast<int>(b.x) - 4;
    if (right < p.w - bar_w) return p.px[static_cast<size_t>(y) * p.w + right];
    return left >= 0 ? p.px[static_cast<size_t>(y) * p.w + left] : 0;
}

// The video stands at `now` in the old picture and will at `end` in the last layout; an end without a size is guessed: a video that
// is as wide as its column gets what the page gains, in its own shape.
HRESULT wv_move::add_video(const Box& now, Box end) {
    // The part it stands in, and the next one on its right.
    Piece *in = nullptr, *next = nullptr;
    for (Piece& p : pieces) {
        if (now.y + now.h <= p.part.y0 || now.y >= p.part.y1) continue;
        if (now.x >= p.part.x0 && now.x < p.part.x1) in = &p;
        else if (now.x + now.w <= p.part.x0 + 4 && !next) next = &p;
    }
    int grow = to.w - from.w, core = from.w - bar_w;
    if (end.w <= 0) {
        bool wide = next ? next->by - (in ? in->by : 0) == grow : now.w * 10 > core * 8;
        end = now;
        end.x += in ? in->by : shift();
        if (wide) end.w = now.w + grow, end.h = now.h * end.w / now.w;
        if (end.w < now.w / 2) return E_INVALIDARG;
    }
    home = seen = v0 = now;
    v1 = end;
    v1.x -= shift();
    // What stands on its right, down to the page's foot, goes as far as the video's own right edge.
    if (next) {
        int with = next->by, from_x = next->part.x0, by = static_cast<int>(std::round(end.x + end.w - now.x - now.w));
        for (Piece& p : pieces) {
            if (p.part.x0 < from_x - 48 || p.by != with || p.part.y1 <= now.y) continue;
            p.beside = true;
            p.by = by;
            p.b1 = by - shift();
        }
        place_pieces();
    }
    video_by = in ? in->by : shift();
    // The column under it, down to the page's foot.
    int x0 = in ? in->part.x0 : 0, x1 = in ? in->part.x1 : core;
    for (Piece& p : pieces)
        if (p.beside) x1 = (std::min)(x1, p.part.x0);
    uint32_t rgb = ground_of(now), foot_rgb = picture->foot(x0, x1);
    ComPtr<IDCompositionSurface> one, one_foot;
    HRESULT hr = surface(1, 1, &one, {{RECT{0, 0, 1, 1}, &rgb, 1}});
    if (SUCCEEDED(hr)) hr = surface(1, 1, &one_foot, {{RECT{0, 0, 1, 1}, &foot_rgb, 1}});
    if (SUCCEEDED(hr)) hr = dc->CreateScaleTransform(&video_size);
    for (auto v : {std::ref(video), std::ref(video_old), std::ref(hole), std::ref(below_ground), std::ref(below)})
        if (SUCCEEDED(hr)) hr = visual(v.get());
    if (SUCCEEDED(hr)) hr = video->SetContent(live_px.Get());
    if (SUCCEEDED(hr)) hr = below->SetContent(still_px.Get());
    if (SUCCEEDED(hr)) hr = hole->SetContent(one.Get());
    if (SUCCEEDED(hr)) hr = below_ground->SetContent(one_foot.Get());
    if (FAILED(hr)) return hr;
    video->SetBitmapInterpolationMode(DCOMPOSITION_BITMAP_INTERPOLATION_MODE_LINEAR);
    video->SetTransform(video_size.Get());
    // The old picture's columns begin at pad_left.
    int foot = static_cast<int>(std::round(now.y + now.h)), y1 = from.h + pad_bottom;
    auto fill = [&](IDCompositionVisual* v, double x, double y, double w, double h) {
        D2D_MATRIX_3X2_F m{};
        m._11 = static_cast<float>(w);
        m._22 = static_cast<float>(h);
        m._31 = static_cast<float>(x + pad_left);
        m._32 = static_cast<float>(y);
        v->SetTransform(m);
    };
    fill(hole.Get(), now.x, now.y, now.w, now.h);
    fill(below_ground.Get(), x0, foot, x1 - x0, y1 - foot);
    below->SetClip(D2D1_RECT_F{static_cast<float>(x0 + pad_left), static_cast<float>(foot), static_cast<float>(x1 + pad_left), static_cast<float>(y1)});
    video_old->AddVisual(hole.Get(), FALSE, nullptr);
    video_old->AddVisual(below_ground.Get(), TRUE, hole.Get());
    video_old->AddVisual(below.Get(), TRUE, below_ground.Get());
    // Over all other parts of the old picture but those on its right, which may go over it.
    still->AddVisual(video_old.Get(), FALSE, nullptr);
    IDCompositionVisual* under = video_old.Get();
    for (Piece& p : pieces) {
        if (!p.beside) continue;
        still->RemoveVisual(p.old_box.Get());
        still->AddVisual(p.old_box.Get(), TRUE, under);
        under = p.old_box.Get();
    }
    page->AddVisual(video.Get(), FALSE, nullptr);
    has_video = true;
    return S_OK;
}

namespace {

HRESULT build(wv_move* m, IUnknown* device, uint32_t ring_rgb) {
    HRESULT hr = scene_of(m->top, device, m->scene);
    if (FAILED(hr)) return hr;
    m->d3d = m->scene->d3d;
    m->ctx = m->scene->ctx;
    m->dc = m->scene->dc;
    // The clip of the card's edge is in its visual's own units, so its plain hangs in a visual that carries it.
    ComPtr<IDCompositionVisual> edge;
    for (auto v : {std::ref(m->root), std::ref(edge), std::ref(m->ring), std::ref(m->body), std::ref(m->page), std::ref(m->paper), std::ref(m->live), std::ref(m->still)})
        if (SUCCEEDED(hr)) hr = m->visual(v.get());
    if (SUCCEEDED(hr)) hr = m->dc->CreateRectangleClip(&m->ring_clip);
    if (SUCCEEDED(hr)) hr = m->dc->CreateRectangleClip(&m->body_clip);
    if (SUCCEEDED(hr)) hr = m->dc->CreateEffectGroup(&m->still_fade);
    if (SUCCEEDED(hr)) hr = m->lay_still();
    // The card's edge is one pixel of its colour, drawn as wide as the window, that shows one pixel round the page.
    ComPtr<IDCompositionSurface> one;
    if (SUCCEEDED(hr)) hr = m->surface(1, 1, &one, {{RECT{0, 0, 1, 1}, &ring_rgb, 1}});
    if (SUCCEEDED(hr)) hr = m->ring->SetContent(one.Get());
    if (FAILED(hr)) return hr;
    RECT all;
    GetClientRect(m->top, &all);
    D2D_MATRIX_3X2_F wide{};
    wide._11 = static_cast<float>(all.right + 4);
    wide._22 = static_cast<float>(all.bottom + 4);
    m->ring->SetTransform(wide);
    edge->SetClip(m->ring_clip.Get());
    m->body->SetClip(m->body_clip.Get());
    edge->AddVisual(m->ring.Get(), FALSE, nullptr);
    m->root->AddVisual(edge.Get(), FALSE, nullptr);
    m->root->AddVisual(m->body.Get(), TRUE, edge.Get());
    if (m->top_end.there) {
        hr = m->visual(m->cap);
        if (SUCCEEDED(hr)) hr = m->visual(m->cap_plain);
        if (SUCCEEDED(hr)) hr = m->dc->CreateRectangleClip(&m->cap_clip);
        if (SUCCEEDED(hr) && m->top_end.foot > 0) hr = m->visual(m->joint_box);
        if (SUCCEEDED(hr) && m->top_end.foot > 0) hr = m->visual(m->joint);
        if (SUCCEEDED(hr)) hr = m->paint_cap();
        if (FAILED(hr)) return hr;
        m->cap_plain->SetTransform(wide);
        m->cap->SetClip(m->cap_clip.Get());
        m->cap->AddVisual(m->cap_plain.Get(), FALSE, nullptr);
        m->root->AddVisual(m->cap.Get(), TRUE, edge.Get());
        if (m->joint) {
            m->joint_box->SetClip(D2D1_RECT_F{static_cast<float>(m->top_end.bar), 0, static_cast<float>(all.right), static_cast<float>(all.bottom)});
            m->joint_box->AddVisual(m->joint.Get(), FALSE, nullptr);
            m->root->AddVisual(m->joint_box.Get(), TRUE, edge.Get());
        }
    }
    m->body->AddVisual(m->page.Get(), FALSE, nullptr);
    m->page->AddVisual(m->paper.Get(), FALSE, nullptr);
    m->page->AddVisual(m->live.Get(), TRUE, m->paper.Get());
    if (m->to.w < m->from.w)
        for (auto v : {std::ref(m->left_end), std::ref(m->right_end)}) {
            hr = m->visual(v.get());
            if (FAILED(hr)) return hr;
            m->page->AddVisual(v.get().Get(), FALSE, m->live.Get());
        }
    m->page->AddVisual(m->still.Get(), TRUE, m->live.Get());
    for (IDCompositionVisual* v : {m->left_ground.Get(), m->right_ground.Get()})
        if (v) m->page->AddVisual(v, TRUE, m->live.Get());
    // Over all of the live page and what goes on beside it, in their order.
    for (auto& p : m->pieces) m->page->AddVisual(p.new_box.Get(), FALSE, m->still.Get());
    m->still_fade->SetOpacity(1.0f);
    m->still->SetEffect(m->still_fade.Get());
    if (m->side) {
        m->bar->SetEffect(m->still_fade.Get());
        m->side->AddVisual(m->live_bar.Get(), FALSE, nullptr);
        m->side->AddVisual(m->bar.Get(), TRUE, m->live_bar.Get());
        m->body->AddVisual(m->side.Get(), TRUE, m->page.Get());
    }
    hr = m->inner();
    if (SUCCEEDED(hr)) hr = m->place_all();
    if (SUCCEEDED(hr)) hr = m->scene->root->AddVisual(m->root.Get(), FALSE, nullptr);
    if (SUCCEEDED(hr)) hr = m->dc->Commit();
    return hr;
}

void cloak(HWND h, bool on) {
    BOOL v = on;
    DwmSetWindowAttribute(h, DWMWA_CLOAK, &v, sizeof v);
}

void layer(HWND h, bool on) {
    LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
    SetWindowLongPtrW(h, GWL_EXSTYLE, on ? ex | WS_EX_LAYERED : ex & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
}

// The frame goes into the picture that moves, under the old one, and is hidden itself. (Between the layer and what is said of it
// Windows does not show a window at all, so the old picture has to be there.)
HRESULT go_live(wv_move* m) {
    HRESULT hr = m->dc->WaitForCommitCompletion();
    if (FAILED(hr)) return hr;
    layer(m->frame, true);
    m->layered = true;
    // Windows gives a child window layers only to a program whose manifest names Windows 8 or later.
    if (!SetLayeredWindowAttributes(m->frame, 0, 255, LWA_ALPHA)) return HRESULT_FROM_WIN32(GetLastError());
    ComPtr<IUnknown>& page = m->live_px;
    hr = m->dc->CreateSurfaceFromHwnd(m->frame, &page);
    if (SUCCEEDED(hr)) hr = m->live->SetContent(page.Get());
    for (IDCompositionVisual* v : {m->live_bar.Get(), m->left_end.Get(), m->right_end.Get()})
        if (SUCCEEDED(hr) && v) hr = v->SetContent(page.Get());
    for (auto& p : m->pieces)
        for (IDCompositionVisual* v : {p.now.Get(), p.now_more.Get()})
            if (SUCCEEDED(hr)) hr = v->SetContent(page.Get());
    if (SUCCEEDED(hr)) hr = m->dc->Commit();
    if (FAILED(hr)) return hr;
    cloak(m->frame, true);
    m->cloaked = true;
    return S_OK;
}

}  // namespace

extern "C" {

void wv_move_ready(void* top, void* frame, const int32_t* places) {
    HWND t = static_cast<HWND>(top), f = static_cast<HWND>(frame);
    auto of_it = [f](const std::shared_ptr<Ready>& r) { return r->picture->frame == f; };
    if (!IsWindow(t) || !IsWindow(f) || !places || places[2] <= 0 || places[3] <= 0 || places[7] <= 0 || places[8] <= 0) {
        ready.erase(std::remove_if(ready.begin(), ready.end(), of_it), ready.end());
        return;
    }
    // One of this page is under way: another at the same time would only slow both down.
    auto last = std::find_if(ready.rbegin(), ready.rend(), of_it);
    if (last != ready.rend() && WaitForSingleObject((*last)->done, 0) != WAIT_OBJECT_0) return;
    auto r = std::make_shared<Ready>();
    r->picture = std::make_shared<Picture>(f, Place::read(places), Place::read(places + 5), GetDpiForWindow(t));
    if (!r->done) return;
    try {
        std::thread([r] {
            r->picture->take();
            SetEvent(r->done);
        }).detach();
        if (std::count_if(ready.begin(), ready.end(), of_it) > 1) ready.erase(std::find_if(ready.begin(), ready.end(), of_it));
        ready.push_back(r);
    } catch (...) {
    }
}

wv_move* wv_move_begin(void* top, void* frame, void* dxgi_device, const int32_t* places, uint32_t ring_rgb, const int32_t* cap, int32_t* hr_out) {
    HWND t = static_cast<HWND>(top), f = static_cast<HWND>(frame);
    HRESULT hr = E_INVALIDARG;
    if (IsWindow(t) && IsWindow(f) && dxgi_device && places && places[2] > 0 && places[3] > 0 && places[7] > 0 && places[8] > 0) {
        auto m = new wv_move;
        m->top = t;
        m->frame = f;
        m->from = Place::read(places);
        m->to = Place::read(places + 5);
        m->from.edge = m->to.edge = (std::max)(1, static_cast<int>(ring_rgb >> 24));
        ring_rgb &= 0xFFFFFF;
        if (cap) m->top_end = {true, static_cast<uint32_t>(cap[0]) & 0xFFFFFF, cap[1], cap[2], cap[3], cap[4], cap[5], cap[6], cap[7]};
        m->picture = picture_of(f, m->from, m->to, GetDpiForWindow(t));
        hr = m->picture->hr;
        if (SUCCEEDED(hr)) hr = build(m, static_cast<IUnknown*>(dxgi_device), ring_rgb);
        if (SUCCEEDED(hr)) hr = go_live(m);
        if (hr_out) *hr_out = hr;
        if (SUCCEEDED(hr)) return m;
        wv_move_free(m);
        return nullptr;
    }
    if (hr_out) *hr_out = hr;
    return nullptr;
}

double wv_move_clock(void) { return clock_s(); }

int32_t wv_move_go(wv_move* m, int32_t there, int32_t ms, double wait_ms, double at) {
    if (!m) return E_INVALIDARG;
    double now = at > 0 ? at : clock_s(), began = ms > 0 ? now + wait_ms / 1000 : now;
    m->run = {m->run.at(now), m->run.at(began), there ? 1.0 : 0.0, now, began, static_cast<double>(ms)};
    m->video_run = m->run;
    m->v0 = m->home;
    for (auto& p : m->pieces) p.b0 = 0;
    HRESULT hr = m->place_all();
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_pull(wv_move* m, const int32_t* place, int32_t wide) {
    if (!m || !place || place[2] <= 0 || place[3] <= 0) return E_INVALIDARG;
    int edge = m->to.edge;
    m->from = m->to = Place::read(place);
    m->from.edge = m->to.edge = edge;
    m->pulled_w = wide;
    HRESULT hr = m->inner();
    return FAILED(hr) ? hr : m->place_all();
}

int32_t wv_move_show(wv_move* m) { return m ? m->dc->Commit() : E_INVALIDARG; }

int32_t wv_move_tint(wv_move* m, uint32_t rgb) {
    if (!m) return E_INVALIDARG;
    if (!m->cap || m->top_end.rgb == (rgb & 0xFFFFFF)) return S_OK;
    m->top_end.rgb = rgb & 0xFFFFFF;
    HRESULT hr = m->paint_cap();
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_still(wv_move* m, int32_t shown, int32_t ms) {
    if (!m) return E_INVALIDARG;
    m->o0 = m->opacity();
    m->o1 = shown ? 1 : 0;
    m->fade_ms = ms * std::abs(m->o1 - m->o0);
    m->faded = clock_s();
    if (m->fade_ms <= 0) {
        m->still_fade->SetOpacity(static_cast<float>(m->o1));
        return m->dc->Commit();
    }
    ComPtr<IDCompositionAnimation> an;
    HRESULT hr = m->dc->CreateAnimation(&an);
    if (FAILED(hr)) return hr;
    double s = m->fade_ms / 1000;
    // Most of it at once, so what is not where it was is hardly seen twice.
    double by = m->o1 - m->o0;
    an->AddCubic(0, static_cast<float>(m->o0), static_cast<float>(3 * by / s), static_cast<float>(-3 * by / (s * s)), static_cast<float>(by / (s * s * s)));
    an->End(s, static_cast<float>(m->o1));
    hr = m->still_fade->SetOpacity(an.Get());
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_laid(wv_move* m, int32_t there) {
    if (!m) return E_INVALIDARG;
    m->laid = there != 0;
    HRESULT hr = m->inner();
    // The old picture lies over them until the move is as good as over.
    for (auto& p : m->pieces) p.new_box->SetOffsetX(static_cast<float>(there ? -m->shift() : 0));
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_video(wv_move* m, const int32_t* now, const int32_t* end) {
    if (!m || !m->live_px || !now || now[2] <= 0 || now[3] <= 0) return E_INVALIDARG;
    auto box = [](const int32_t* p) { return p ? wv_move::Box{double(p[0]), double(p[1]), double(p[2]), double(p[3])} : wv_move::Box{}; };
    if (m->has_video) return E_UNEXPECTED;
    // A smaller page does not show the whole of it until the site has laid itself out anew: that one stays as it is in the old picture.
    if (now[0] + now[2] > m->to.w - m->bar_w || now[1] + now[3] > m->to.h) return E_INVALIDARG;
    HRESULT hr = m->add_video(box(now), box(end));
    if (FAILED(hr) || m->run.began <= 0) return hr;
    // It comes in on the way.
    m->video_run = m->run;
    hr = m->place_all();
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_print_ms(wv_move* m) { return m ? static_cast<int32_t>(std::ceil(m->picture->took * 1000)) : 0; }

int32_t wv_move_video_hold(wv_move* m, double until) {
    if (!m || !m->has_video || m->seen.x < 0 || m->seen.y < 0) return E_INVALIDARG;
    if (m->taking || m->held) return S_FALSE;
    HWND to = nullptr;
    HRESULT hr = store_thread_setup(&to);
    if (FAILED(hr)) return hr;
    auto p = std::make_shared<Print>();
    int w = static_cast<int>(m->seen.x + m->seen.w), h = static_cast<int>(m->seen.y + m->seen.h);
    try {
        auto tell = [p, m, to, there = std::weak_ptr<bool>(m->alive)](bool taken) {
            auto fn = new std::function<void()>([p, m, there, taken] {
                // Not when the other one was first, or the page has said meanwhile where the video is now.
                if (there.expired() || m->taking != p) return;
                m->hold(taken ? p.get() : nullptr);
                m->taking.reset();
            });
            if (!PostMessageW(to, WM_WV_CALL, 0, reinterpret_cast<LPARAM>(fn))) delete fn;
        };
        // One that is there only later may show the page as it is by then.
        std::thread([p, tell, w, h, until, frame = m->frame] {
            p->take(frame, w, h);
            tell(unix_ms() <= until);
        }).detach();
        std::thread([tell, until] {
            // Sleep would take up to 15 ms longer.
            HANDLE clock = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
            LARGE_INTEGER after;
            after.QuadPart = -static_cast<LONGLONG>((std::clamp)(until - unix_ms(), 0.0, 100.0) * 10000);
            if (!clock) return;
            if (SetWaitableTimer(clock, &after, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(clock, 1000);
            CloseHandle(clock);
            tell(false);
        }).detach();
    } catch (...) {
        return E_FAIL;
    }
    m->taking = p;
    return S_OK;
}

int32_t wv_move_video_seen(wv_move* m, const int32_t* now) {
    if (!m || !m->has_video || (now && (now[2] <= 0 || now[3] <= 0))) return E_INVALIDARG;
    m->release();
    if (!now) {
        // The old picture has a hole there: it is the caller's to let it go now.
        m->has_video = false;
        m->page->RemoveVisual(m->video.Get());
        return m->dc->Commit();
    }
    m->seen = {double(now[0]), double(now[1]), double(now[2]), double(now[3])};
    HRESULT hr = m->place_video();
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_video_end(wv_move* m, const int32_t* end, int32_t ms) {
    if (!m || !end || !m->has_video || end[2] <= 0 || end[3] <= 0) return E_INVALIDARG;
    // As long as the move goes on, at least.
    double left = m->run.ms - (clock_s() - m->run.began) * 1000, q = m->video_run.q();
    wv_move::Box now = m->video_now();
    m->v1 = {double(end[0]) - m->shift(), double(end[1]), double(end[2]), double(end[3])};
    m->v0 = now;
    int by = static_cast<int>(std::round(m->v1.x + m->v1.w - m->home.x - m->home.w)) + m->shift();
    for (auto& p : m->pieces) {
        if (!p.beside) continue;
        p.b0 += (p.b1 - p.b0) * q;
        p.b1 = by - m->shift();
        p.by = by;
    }
    double at = clock_s();
    m->video_run = {0, 0, 1, at, at, (std::max)(static_cast<double>(ms), left)};
    HRESULT hr = m->place_video();
    m->place_pieces();
    return FAILED(hr) ? hr : m->dc->Commit();
}

int32_t wv_move_land(wv_move* m) {
    if (!m) return E_INVALIDARG;
    cloak(m->frame, false);
    return S_OK;
}

int32_t wv_frame_mouse(void* frame, uint32_t msg, uint64_t wp, int64_t lp) {
    HWND f = static_cast<HWND>(frame);
    if (!IsWindow(f)) return 0;
    // The wheel comes with the place on the screen, a press with the one in the window.
    bool wheel = msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL;
    POINT at{static_cast<short>(lp & 0xFFFF), static_cast<short>(lp >> 16 & 0xFFFF)}, in = at;
    if (!wheel) ClientToScreen(GetAncestor(f, GA_PARENT), &at);
    HWND w = f;
    for (;;) {
        in = at;
        ScreenToClient(w, &in);
        HWND c = ChildWindowFromPointEx(w, in, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED | CWP_SKIPTRANSPARENT);
        if (!c) return 0;
        if (c == w) break;
        w = c;
    }
    if (w == f) return 0;
    // First: the engine asks Windows which window a wheel is over, and a hidden one is not found.
    cloak(f, false);
    return PostMessageW(w, msg, static_cast<WPARAM>(wp), wheel ? static_cast<LPARAM>(lp) : MAKELPARAM(in.x, in.y)) ? 1 : 0;
}

void wv_move_free(wv_move* m) {
    if (!m) return;
    if (m->cloaked) cloak(m->frame, false);
    if (m->scene) {
        // The last one takes the picture itself away.
        if (m->scene.use_count() == 1) m->scene->target->SetRoot(nullptr);
        else if (m->root) m->scene->root->RemoveVisual(m->root.Get());
        m->dc->Commit();
        if (m->scene.use_count() == 1) scenes.erase(m->top);
    }
    if (m->layered) layer(m->frame, false);
    delete m;
}

}  // extern "C"
