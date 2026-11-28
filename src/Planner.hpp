#pragma once
// Pure C++ (no Geode): the maths behind clearance totals, shift limits, colours and CSV export.
#include "Macro.hpp"

#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace cc {

struct InputResult {
    bool valid = false;
    int earlier = 0; // frames the input can move earlier and still survive
    int later = 0;   // frames the input can move later and still survive
    int total = 0;   // 1 (the frame it is on) + earlier + later
};

inline int clearanceTotal(int earlier, int later) { return 1 + earlier + later; }

struct Bounds {
    int64_t lo; // lowest allowed frame for the shifted input (inclusive)
    int64_t hi; // highest allowed frame for the shifted input (inclusive)
};

// An input may not cross (or land on) the neighbouring input of the same player.
inline Bounds shiftBounds(std::vector<MacroInput> const& in, size_t i) {
    Bounds b{0, std::numeric_limits<int64_t>::max()};
    for (size_t j = i; j-- > 0;) {
        if (in[j].player2 == in[i].player2) {
            b.lo = static_cast<int64_t>(in[j].frame) + 1;
            break;
        }
    }
    for (size_t j = i + 1; j < in.size(); ++j) {
        if (in[j].player2 == in[i].player2) {
            b.hi = static_cast<int64_t>(in[j].frame) - 1;
            break;
        }
    }
    return b;
}

struct RGB {
    uint8_t r, g, b;
};

// Colours sampled from the reference screenshot: rows 1..7.
inline RGB paletteColor(int idx) {
    static constexpr RGB P[7] = {
        {170, 0, 0},   // 1 red
        {168, 80, 0},  // 2 orange
        {168, 172, 4}, // 3 yellow
        {0, 170, 0},   // 4 green
        {0, 172, 176}, // 5 cyan
        {0, 96, 172},  // 6 blue
        {130, 0, 176}, // 7 purple
    };
    if (idx < 0) idx = 0;
    if (idx > 6) idx = 6;
    return P[idx];
}

// With listMax == 7 this is exactly the palette; other sizes stretch it across the rows.
inline RGB rowColor(int total, int listMax) {
    if (listMax <= 1 || total <= 1) return paletteColor(0);
    if (total >= listMax) return paletteColor(6);
    int num = (total - 1) * 6;
    int den = listMax - 1;
    int a = num / den;
    int rem = num % den;
    RGB c0 = paletteColor(a), c1 = paletteColor(a + 1);
    auto lerp = [&](uint8_t x, uint8_t y) {
        return static_cast<uint8_t>(x + (static_cast<int>(y) - static_cast<int>(x)) * rem / den);
    };
    return {lerp(c0.r, c1.r), lerp(c0.g, c1.g), lerp(c0.b, c1.b)};
}

inline std::string resultsToCsv(Macro const& m, std::vector<InputResult> const& res) {
    std::string out = "index,frame,player,type,earlier,later,total\n";
    char buf[160];
    for (size_t i = 0; i < m.inputs.size() && i < res.size(); ++i) {
        if (!res[i].valid) continue;
        auto const& in = m.inputs[i];
        std::snprintf(buf, sizeof buf, "%zu,%llu,%d,%s,%d,%d,%d\n", i,
                      static_cast<unsigned long long>(in.frame), in.player2 ? 2 : 1,
                      in.down ? "click" : "release", res[i].earlier, res[i].later, res[i].total);
        out += buf;
    }
    return out;
}

} // namespace cc
