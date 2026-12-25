// Guesses from the picture of a page where its parts go when the page gets wider or narrower: what stands at the right edge stays
// there, what stands in the middle goes half the way, the rest keeps its distance from the left edge. Parts are told apart by the
// empty ground between them, across which each row of pixels has one colour, so it can be drawn wider or narrower unseen.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

namespace page_parts {

// The pixels x0 to x1 of the rows y0 to y1. at: how much of the page's growth it goes away from the left edge. The first `left`
// columns and the `up` rows over it are empty ground of more than one colour, so its edge there has to be soft; 0 for a plain one.
struct Part {
    int x0, x1, y0, y1;
    double at;
    int left = 0, up = 0;
};

using Runs = std::vector<std::pair<int, int>>;

inline bool near_to(uint32_t a, uint32_t b, int by) {
    if (a == b) return true;
    for (int k = 0; k < 24; k += 8)
        if (std::abs(static_cast<int>((a >> k) & 255) - static_cast<int>((b >> k) & 255)) > by) return false;
    return true;
}

// The runs of both, those less than `gap` apart as one.
inline Runs joined(const Runs& a, const Runs& b, int gap) {
    Runs all(a.size() + b.size()), out;
    std::merge(a.begin(), a.end(), b.begin(), b.end(), all.begin());
    for (auto& r : all) {
        if (!out.empty() && r.first - out.back().second < gap) out.back().second = (std::max)(out.back().second, r.second);
        else out.push_back(r);
    }
    return out;
}

// Where the groups of a row of runs go, on a page `end` wide that grows by `grow`; s: pixels of one CSS pixel at 100 %. The runs come
// back as the groups.
inline std::vector<double> places(Runs& runs, int end, int grow, bool middle, double s) {
    int most = 0;
    for (size_t i = 1; i < runs.size(); i++) most = (std::max)(most, runs[i].first - runs[i - 1].second);
    runs = joined(runs, {}, (most + 1) / 2);
    int n = static_cast<int>(runs.size()), left = runs[0].first, right = end - runs[n - 1].second;
    auto alike = [&](int a, int b, double least) { return std::abs(a - b) <= 40 * s && (std::min)(a, b) >= least * s; };
    std::vector<double> at(n, 0.0);
    // A column in the middle of the page, or a part of one.
    if ((alike(left, right, n > 1 ? 96 : 48) && (std::min)(left, right) >= -grow / 2) || (middle && left > 48 * s)) return std::vector<double>(n, 0.5);
    if (right > 64 * s) return at;
    if (n == 1) return {left > end / 3 ? 1.0 : 0.0};
    int widest = 0, least = end;
    for (int i = 0; i < n; i++) {
        int w = runs[i].second - runs[i].first;
        least = (std::min)(least, w);
        if (w > runs[widest].second - runs[widest].first) widest = i;
    }
    int wide = runs[widest].second - runs[widest].first;
    for (int i = 0; i < n; i++) {
        // Columns of one width share what the page gains. Else the widest part takes it all, and those on its right move over.
        if (least * 10 >= wide * 9) at[i] = static_cast<double>(i) / n;
        else if (i > widest) at[i] = 1;
    }
    if (least * 10 >= wide * 9) return at;
    int before = widest ? runs[widest].first - runs[widest - 1].second : left, after = widest < n - 1 ? runs[widest + 1].first - runs[widest].second : right;
    if (alike(before, after, 48)) at[widest] = 0.5;
    else if (widest == n - 1 && before >= 96 * s && before > 2 * after) at[widest] = 1;
    return at;
}

// The parts of the page that do not go with its left edge (or, middle, with its middle), and those beside them in the same rows, from the left and from the top. px: `w` wide,
// the page's own columns 0 to end.
inline std::vector<Part> find(const uint32_t* px, int w, int h, int end, int grow, bool middle, int dpi) {
    struct Band {
        int y0, y1;
        Runs runs;
    };
    std::vector<Part> parts;
    double s = dpi / 96.0;
    int gap = static_cast<int>(12 * s), step = (std::max)(1, static_cast<int>(2 * s));
    if (end < 8 * gap || grow == 0) return parts;
    std::vector<Band> bands;
    Runs open;
    int from = 0;
    // Whether the column x has no edge from the row y0 to the row y1.
    auto even = [&](int x, int y0, int y1) {
        for (int y = y0 + 1; y <= y1; y++)
            if (!near_to(px[static_cast<size_t>(y) * w + x], px[static_cast<size_t>(y - 1) * w + x], 4)) return false;
        return true;
    };
    // What lies between two rows without anything goes together, and with what is over it when both have the same gaps. A gap is the
    // page's ground only when nothing closes it above or below: the empty inside of a box is a part of the box.
    auto close = [&](int y) {
        if (open.empty()) return;
        Runs whole;
        for (auto& r : open) {
            if (!whole.empty() && !even((whole.back().second + r.first) / 2, (std::max)(0, from - step), (std::min)(h - 1, y))) whole.back().second = r.second;
            else whole.push_back(r);
        }
        open = whole;
        if (!bands.empty()) {
            Band& b = bands.back();
            Runs both = joined(b.runs, open, gap);
            if (both.size() >= (std::max)(b.runs.size(), open.size()) && (both.size() > 1) == (b.runs.size() > 1) && (both.size() > 1) == (open.size() > 1)) {
                b.runs = both;
                b.y1 = y;
                open.clear();
                return;
            }
        }
        bands.push_back({from, y, open});
        open.clear();
    };
    Runs row;
    for (int y = 0; y < h; y += step) {
        const uint32_t* p = px + static_cast<size_t>(y) * w;
        row.clear();
        for (int x = 1; x < end; x++) {
            if (p[x] == p[x - 1] || near_to(p[x], p[x - 1], 2)) continue;
            if (!row.empty() && x - row.back().second < gap) row.back().second = x + 1;
            else row.push_back({x, x + 1});
        }
        if (row.empty()) {
            close(y);
            continue;
        }
        if (open.empty()) from = y;
        open = open.empty() ? row : joined(open, row, gap);
    }
    close(h);
    double rest = middle ? 0.5 : 0;
    for (size_t i = 0; i < bands.size(); i++) {
        Runs groups = bands[i].runs;
        std::vector<double> at = places(groups, end, grow, middle, s);
        if (std::all_of(at.begin(), at.end(), [&](double a) { return a == rest; })) continue;
        int y0 = i ? (bands[i - 1].y1 + bands[i].y0) / 2 : 0, y1 = i + 1 < bands.size() ? (bands[i].y1 + bands[i + 1].y0) / 2 : h, x = 0, left = 0;
        // The ground is of one colour when the two ends of the row over all this and its middle are, and each gap by itself.
        const uint32_t* over = px + static_cast<size_t>(y0) * w;
        bool plain = near_to(over[0], over[end - 1], 2) && near_to(over[0], over[end / 2], 2);
        int up = plain || i == 0 ? 0 : (std::min)(y0 - bands[i - 1].y1, static_cast<int>(24 * s));
        for (size_t k = 0; k < groups.size(); k++) {
            if (k + 1 < groups.size() && at[k + 1] == at[k]) continue;
            int cut = k + 1 < groups.size() ? (groups[k].second + groups[k + 1].first) / 2 : end;
            parts.push_back({x, cut, y0, y1, at[k], left, (std::max)(0, up)});
            x = cut;
            left = 0;
            if (k + 1 == groups.size()) break;
            int half = (std::min)(groups[k + 1].first - cut, static_cast<int>(48 * s));
            for (int y = y0; y < y1 && !left && half > 1; y += 8 * step)
                if (!near_to(px[static_cast<size_t>(y) * w + cut - half], px[static_cast<size_t>(y) * w + cut + half - 1], 2)) left = half;
        }
    }
    // A page in that many pieces is none this was made for.
    if (parts.size() > 64) parts.clear();
    return parts;
}

}  // namespace page_parts
