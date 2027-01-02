// What the two ways of drawing a line of text share: text_object.cpp, and early_text_draw.cpp for LITBUS_WIN32.exe.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include "nyan/luca/text_object.hpp"

namespace nyan::luca::text_drawing {

constexpr float kUpright = std::numeric_limits<float>::quiet_NaN();

// How alpha is bent for outlines and shadows (Kanon.exe 0x140b9dac0 and 0x140b9d6c0, both filled by 0x140161b80; the exe
// leaves entry 255 alone).
struct Curves {
    std::array<float, 256> soft{}, hard{};

    Curves() {
        const float pi = 3.1415927410125732f;
        for (int i = 0; i < 255; ++i) {
            soft[static_cast<size_t>(i)] = 1.0f - std::fabs(std::sin(static_cast<float>(0xff - i - 0xc0) * pi / 126.0f));
            hard[static_cast<size_t>(i)] = 1.0f - std::fabs(std::sin(static_cast<float>(0xff - i) * pi / 510.0f));
        }
    }
};
inline const Curves& curves() {
    static const Curves c;
    return c;
}

inline uint32_t withAlpha(uint32_t color, uint32_t alpha) { return alpha << 24 | (color & 0xffffff); }
inline uint32_t dimmed(uint32_t color, uint32_t by) { return withAlpha(color, (color >> 24) * by / 0xff); }
inline uint32_t dimmedAtMost(uint32_t color, uint32_t by) { return withAlpha(color, std::min((color >> 24) * by / 0xff, 0xffu)); }
inline uint32_t colourOf(const TextLine& line, const TextGlyph& glyph) {
    const int entry = glyph.marks & TextGlyph::kPalette;
    if (entry == 0 || line.palette == nullptr) return glyph.colour;
    const uint32_t p = line.palette[entry];
    return withAlpha(p, (p >> 24) * (glyph.colour >> 24) / 0xff);
}

inline bool hasRuby(const TextGlyph* glyphs, int count) {
    return std::any_of(glyphs, glyphs + std::max(count, 0), [](const TextGlyph& g) { return g.ruby != 0; });
}

inline size_t glyphOf(const TextFont& font, char16_t c) { return c < font.glyphs.size() ? font.glyphs[c] : 0; }
inline int numberOf(const std::vector<int16_t>& numbers, size_t glyph) { return glyph < numbers.size() ? numbers[glyph] : 0; }

}  // namespace nyan::luca::text_drawing

namespace nyan::luca {

struct Text::Pen {
    TextLine& line;
    const TextGlyph* first;
    int count;      // glyphs of the line
    int index = 0;  // of the one drawn
    int alpha = 0, strength = 0;
    bool lively = true, vertical = false;
    int top = 0;
    const TextFont* font = nullptr;
    // Two digits side by side in vertical text: where the second begins, and the width of both.
    int pairX = 0, pairWidth = 0;
    // Where the character goes and what of the font's picture it is.
    float x = 0, y = 0, width = 0, height = 0, u = 0, v = 0, sourceWidth = 0, sourceHeight = 0, slant = text_drawing::kUpright;

    const TextGlyph& glyph() const { return first[index]; }
};

}  // namespace nyan::luca
