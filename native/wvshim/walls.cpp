// The new tab's wallpapers: the ready ones, painted here from a few numbers (no picture files), the blur of any of them,
// and the reading of the user's own picture. Any thread; nothing here touches WebView2.
#define WVSHIM_BUILD
#include "wvshim.h"

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

struct Rgb { float r, g, b; };

constexpr Rgb rgb(uint32_t v) {
    return {static_cast<float>((v >> 16) & 255), static_cast<float>((v >> 8) & 255), static_cast<float>(v & 255)};
}

Rgb mix(const Rgb& a, const Rgb& b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

float unit(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

// A soft spot of light: its centre, its reach across and down (shares of the picture), its colour and its strength.
struct Spot { float x, y, rx, ry; uint32_t colour; float strength; };

// A line of hills: where it is down the picture, how high its waves are, how many there are, its phase, how rough it is
// (0 smooth dunes, 1 mountains), and its colour at the crest and below.
struct Ridge { float y, height, waves, phase, rough; uint32_t crest, foot; };

struct Wall {
    uint32_t sky[4];
    std::vector<Spot> spots;
    std::vector<Ridge> ridges;
    bool curtains;
};

const std::vector<Wall>& walls() {
    static const std::vector<Wall> all = {
        // Dunes
        {{0xf4b98a, 0xeb9a7b, 0xd57f80, 0xb96b84},
         {{0.72f, 0.24f, 0.50f, 0.62f, 0xffd9a0, 0.75f}, {0.72f, 0.24f, 0.075f, 0.12f, 0xfff3d6, 0.95f}},
         {{0.56f, 0.035f, 1.3f, 0.4f, 0.0f, 0xcf7480, 0xa95a78}, {0.66f, 0.045f, 1.0f, 2.3f, 0.0f, 0xa9577a, 0x7d4470},
          {0.78f, 0.050f, 0.8f, 4.1f, 0.0f, 0x7c446f, 0x563460}, {0.90f, 0.045f, 1.1f, 5.6f, 0.0f, 0x54325c, 0x33233f}},
         false},
        // Fjord
        {{0xd8e9e3, 0xb4d5d4, 0x8fbfc6, 0x79adba},
         {{0.30f, 0.22f, 0.55f, 0.50f, 0xfbf6e3, 0.65f}},
         {{0.46f, 0.085f, 1.4f, 0.9f, 1.0f, 0x7fb0bd, 0x74a7b5}, {0.56f, 0.095f, 1.1f, 3.0f, 1.0f, 0x568ca3, 0x4a7f97},
          {0.68f, 0.090f, 1.3f, 5.2f, 1.0f, 0x33667f, 0x295a73}, {0.84f, 0.070f, 1.0f, 7.7f, 0.9f, 0x1b435b, 0x123044}},
         false},
        // Aurora
        {{0x071120, 0x0a1a2d, 0x0f2538, 0x12293a},
         {{0.20f, 0.95f, 0.60f, 0.40f, 0x16384a, 0.55f}},
         {{0.83f, 0.050f, 1.5f, 1.2f, 1.0f, 0x0b1826, 0x08131f}, {0.92f, 0.040f, 1.2f, 4.4f, 1.0f, 0x060e18, 0x050b13}},
         true},
        // Moss
        {{0xe9ecd2, 0xd3dcb4, 0xbccb9a, 0xaabd8b},
         {{0.78f, 0.16f, 0.50f, 0.50f, 0xfffbe6, 0.65f}},
         {{0.50f, 0.045f, 1.2f, 0.7f, 0.35f, 0x9fb584, 0x8ca676}, {0.61f, 0.050f, 1.0f, 2.8f, 0.35f, 0x7a9869, 0x68875c},
          {0.74f, 0.050f, 1.3f, 4.9f, 0.35f, 0x55774f, 0x456643}, {0.88f, 0.045f, 0.9f, 6.6f, 0.35f, 0x34543c, 0x223a2b}},
         false},
        // Peony
        {{0xefb0bf, 0xdc93ac, 0xb8739a, 0x85517f},
         {{0.80f, 0.14f, 0.45f, 0.55f, 0xffe3e4, 0.80f}, {0.22f, 0.42f, 0.42f, 0.46f, 0xf59fa8, 0.55f},
          {0.05f, 1.00f, 0.60f, 0.55f, 0x472347, 0.85f}, {0.92f, 0.92f, 0.45f, 0.45f, 0x7c4a8c, 0.60f}},
         {}, false},
        // Ink
        {{0x343845, 0x292c37, 0x1f212a, 0x17181e},
         {{0.72f, 0.18f, 0.50f, 0.55f, 0x566080, 0.60f}, {0.15f, 0.70f, 0.50f, 0.50f, 0x2f3a4d, 0.60f},
          {0.60f, 0.95f, 0.50f, 0.35f, 0x3a3148, 0.45f}},
         {}, false},
    };
    return all;
}

float edge_of(const Ridge& r, float u) {
    float x = u * r.waves * 6.2832f + r.phase;
    float smooth = std::sin(x) * 0.62f + std::sin(x * 1.83f + r.phase) * 0.28f;
    float rough = 0.0f, step = 0.5f, f = 1.0f;
    for (int i = 0; i < 5; i++) {
        // Straight slopes between peaks, each octave half as high.
        float p = x * f * 0.31831f + r.phase * static_cast<float>(i + 1) * 1.37f;
        rough += (std::fabs(2.0f * (p - std::floor(p)) - 1.0f) * 2.0f - 1.0f) * step;
        step *= 0.5f;
        f *= 2.13f;
    }
    return r.y - r.height * (smooth * (1.0f - r.rough) + rough * r.rough);
}

// Light that hangs in folds: green low, blue and violet above it.
Rgb curtains(Rgb c, float u, float v) {
    struct Fold { float y, sway, waves, phase; uint32_t colour; float strength; };
    static const Fold folds[] = {{0.50f, 0.075f, 1.15f, 0.6f, 0x35c994, 0.78f}, {0.41f, 0.085f, 0.90f, 2.4f, 0x4c9be8, 0.50f}, {0.33f, 0.090f, 1.30f, 4.2f, 0x8c6be0, 0.42f}};
    for (const Fold& f : folds) {
        float low = f.y + f.sway * std::sin(u * f.waves * 6.2832f + f.phase) + 0.02f * std::sin(u * 21.0f + f.phase * 3.0f);
        float d = low - v;
        // A quick end below, a long fade above.
        float k = d < 0.0f ? std::exp(d * 34.0f) : std::exp(-d * 5.4f);
        float rays = 0.78f + 0.22f * std::sin(u * 74.0f + 9.0f * std::sin(u * 5.0f + f.phase));
        float sides = 0.45f + 0.55f * std::sin(u * 3.1416f);
        c = mix(c, rgb(f.colour), unit(k * rays * sides * f.strength));
    }
    return c;
}

void paint_rows(const Wall& wall, int w, int h, int from, int to, uint32_t* out) {
    std::vector<float> edges(wall.ridges.size() * static_cast<size_t>(w));
    for (size_t i = 0; i < wall.ridges.size(); i++) {
        for (int x = 0; x < w; x++) edges[i * w + x] = edge_of(wall.ridges[i], (x + 0.5f) / w);
    }
    for (int y = from; y < to; y++) {
        float v = (y + 0.5f) / h;
        float t = v * 3.0f;
        int s = t >= 2.0f ? 2 : static_cast<int>(t);
        Rgb sky = mix(rgb(wall.sky[s]), rgb(wall.sky[s + 1]), t - s);
        for (int x = 0; x < w; x++) {
            float u = (x + 0.5f) / w;
            Rgb c = sky;
            for (const Spot& p : wall.spots) {
                float dx = (u - p.x) / p.rx, dy = (v - p.y) / p.ry;
                c = mix(c, rgb(p.colour), p.strength * std::exp(-(dx * dx + dy * dy) * 2.4f));
            }
            if (wall.curtains) c = curtains(c, u, v);
            for (size_t i = 0; i < wall.ridges.size(); i++) {
                const Ridge& r = wall.ridges[i];
                float under = (v - edges[i * w + x]) * h;
                if (under <= -1.0f) continue;
                c = mix(c, mix(rgb(r.crest), rgb(r.foot), unit(under / (h * 0.16f))), unit((under + 1.0f) * 0.5f));
            }
            // A grain of less than one step of a colour, so the long fades show no bands.
            uint32_t n = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
            n = (n ^ (n >> 13)) * 1274126177u;
            float grain = static_cast<float>((n ^ (n >> 16)) & 1023) / 1023.0f;
            auto byte = [grain](float f) { return static_cast<uint32_t>(std::clamp(f + grain, 0.0f, 255.0f)); };
            out[static_cast<size_t>(y) * w + x] = 0xFF000000u | (byte(c.r) << 16) | (byte(c.g) << 8) | byte(c.b);
        }
    }
}

// Runs work(from, to) over 0 to n in up to four threads.
template <class F> void in_parts(int n, F work) {
    int parts = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 4);
    std::vector<std::thread> threads;
    for (int i = 1; i < parts; i++) threads.emplace_back(work, n * i / parts, n * (i + 1) / parts);
    work(0, n / parts);
    for (std::thread& t : threads) t.join();
}

// The mean over 2 * r + 1 pixels, their opacity too, along n premultiplied pixels, step apart, the ends repeated.
void box(const uint32_t* in, uint32_t* out, int n, int step, int r) {
    auto at = [in, n, step](int i) { return in[static_cast<size_t>(std::clamp(i, 0, n - 1)) * step]; };
    uint32_t o = 0, a = 0, b = 0, c = 0;
    for (int i = -r; i <= r; i++) {
        uint32_t p = at(i);
        o += p >> 24; a += (p >> 16) & 255; b += (p >> 8) & 255; c += p & 255;
    }
    uint32_t size = static_cast<uint32_t>(2 * r + 1), half = size / 2;
    for (int i = 0; i < n; i++) {
        out[static_cast<size_t>(i) * step] = (((o + half) / size) << 24) | (((a + half) / size) << 16) | (((b + half) / size) << 8) | ((c + half) / size);
        uint32_t p = at(i - r), q = at(i + r + 1);
        o += (q >> 24) - (p >> 24);
        a += ((q >> 16) & 255) - ((p >> 16) & 255);
        b += ((q >> 8) & 255) - ((p >> 8) & 255);
        c += (q & 255) - (p & 255);
    }
}

// How the picture has to be turned, from the note a camera leaves in the file (1 when there is none).
WICBitmapTransformOptions turn_of(IWICBitmapFrameDecode* frame) {
    ComPtr<IWICMetadataQueryReader> reader;
    if (FAILED(frame->GetMetadataQueryReader(&reader))) return WICBitmapTransformRotate0;
    PROPVARIANT v;
    PropVariantInit(&v);
    WICBitmapTransformOptions turn = WICBitmapTransformRotate0;
    if (SUCCEEDED(reader->GetMetadataByName(L"/app1/ifd/{ushort=274}", &v)) && v.vt == VT_UI2) {
        switch (v.uiVal) {
            case 2: turn = WICBitmapTransformFlipHorizontal; break;
            case 3: turn = WICBitmapTransformRotate180; break;
            case 4: turn = WICBitmapTransformFlipVertical; break;
            case 5: turn = static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal); break;
            case 6: turn = WICBitmapTransformRotate90; break;
            case 7: turn = static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal); break;
            case 8: turn = WICBitmapTransformRotate270; break;
        }
    }
    PropVariantClear(&v);
    return turn;
}

struct Com {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Com() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

const UINT PICTURE_SIDE_MAX = 16384;

}  // namespace

int32_t wv_wallpaper(int32_t which, int32_t w, int32_t h, uint32_t* out) {
    if (!out || which < 0 || which >= static_cast<int32_t>(walls().size()) || w < 1 || h < 1 || w > 4096 || h > 4096) return E_INVALIDARG;
    const Wall& wall = walls()[static_cast<size_t>(which)];
    in_parts(h, [&wall, w, h, out](int from, int to) { paint_rows(wall, w, h, from, to, out); });
    return 0;
}

int32_t wv_image_blur(uint32_t* pixels, int32_t w, int32_t h, int32_t radius) {
    if (!pixels || w < 1 || h < 1 || radius < 0 || radius > 512) return E_INVALIDARG;
    // Three means in a row are near enough to a true soft blur.
    int r = radius / 2;
    if (r < 1) return 0;
    std::vector<uint32_t> other(static_cast<size_t>(w) * h);
    for (int pass = 0; pass < 3; pass++) {
        in_parts(h, [&, w, r](int from, int to) { for (int y = from; y < to; y++) box(pixels + static_cast<size_t>(y) * w, other.data() + static_cast<size_t>(y) * w, w, 1, r); });
        in_parts(w, [&, w, h, r](int from, int to) { for (int x = from; x < to; x++) box(other.data() + x, pixels + x, h, w, r); });
    }
    return 0;
}

int32_t wv_image_fit(const uint16_t* path, int32_t most, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h) {
    if (!path || !w || !h || most < 1 || (out && capacity < 1)) return -1;
    Com com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(reinterpret_cast<const wchar_t*>(path), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame))) {
        return -1;
    }
    UINT fw = 0, fh = 0;
    if (FAILED(frame->GetSize(&fw, &fh)) || fw == 0 || fh == 0 || fw > PICTURE_SIDE_MAX || fh > PICTURE_SIDE_MAX) return -1;
    ComPtr<IWICBitmapSource> source = frame;
    UINT longer = std::max<UINT>(fw, fh);
    bool smaller = longer > static_cast<UINT>(most);
    UINT sw = smaller ? std::max<UINT>(1, static_cast<UINT>(static_cast<uint64_t>(fw) * most / longer)) : fw;
    UINT sh = smaller ? std::max<UINT>(1, static_cast<UINT>(static_cast<uint64_t>(fh) * most / longer)) : fh;
    WICBitmapTransformOptions turn = turn_of(frame.Get());
    if (!out) {
        bool on_side = (turn & WICBitmapTransformRotate90) != 0;
        *w = static_cast<int32_t>(on_side ? sh : sw);
        *h = static_cast<int32_t>(on_side ? sw : sh);
        return static_cast<int32_t>(sw * sh);
    }
    if (smaller) {
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(factory->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(source.Get(), sw, sh, WICBitmapInterpolationModeFant))) return -1;
        source = scaler;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return -1;
    }
    source = converter;
    if (turn != WICBitmapTransformRotate0) {
        // The turner asks for rows in any order, so it gets the picture in memory.
        ComPtr<IWICBitmap> whole;
        ComPtr<IWICBitmapFlipRotator> turner;
        if (FAILED(factory->CreateBitmapFromSource(source.Get(), WICBitmapCacheOnLoad, &whole)) || FAILED(factory->CreateBitmapFlipRotator(&turner)) ||
            FAILED(turner->Initialize(whole.Get(), turn))) {
            return -1;
        }
        source = turner;
    }
    UINT pw = 0, ph = 0;
    if (FAILED(source->GetSize(&pw, &ph)) || static_cast<uint64_t>(pw) * ph > static_cast<uint64_t>(capacity)) return -1;
    if (FAILED(source->CopyPixels(nullptr, pw * 4, pw * ph * 4, reinterpret_cast<BYTE*>(out)))) return -1;
    *w = static_cast<int32_t>(pw);
    *h = static_cast<int32_t>(ph);
    return static_cast<int32_t>(pw * ph);
}

int32_t wv_image_unpack(const uint8_t* text, int32_t length, uint32_t* out, int32_t capacity, int32_t* w, int32_t* h) {
    if (!text || length < 4 || !w || !h || (out && capacity < 1)) return -1;
    std::vector<BYTE> bytes;
    bytes.reserve(static_cast<size_t>(length) / 4 * 3);
    uint32_t held = 0;
    int bits = 0;
    for (int32_t i = 0; i < length && text[i] != '='; i++) {
        uint8_t c = text[i];
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (v < 0) return -1;
        held = (held << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits < 8) continue;
        bits -= 8;
        bytes.push_back(static_cast<BYTE>(held >> bits));
    }
    Com com;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    UINT pw = 0, ph = 0;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) || FAILED(factory->CreateStream(&stream)) ||
        FAILED(stream->InitializeFromMemory(bytes.data(), static_cast<DWORD>(bytes.size()))) ||
        FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)) ||
        FAILED(frame->GetSize(&pw, &ph)) || pw == 0 || ph == 0 || pw > PICTURE_SIDE_MAX || ph > PICTURE_SIDE_MAX) {
        return -1;
    }
    *w = static_cast<int32_t>(pw);
    *h = static_cast<int32_t>(ph);
    int32_t count = static_cast<int32_t>(pw * ph);
    if (!out) return count;
    ComPtr<IWICFormatConverter> converter;
    if (count > capacity || FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom)) ||
        FAILED(converter->CopyPixels(nullptr, pw * 4, pw * ph * 4, reinterpret_cast<BYTE*>(out)))) {
        return -1;
    }
    return count;
}
