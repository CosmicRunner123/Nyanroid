// How LITBUS_WIN32.exe draws a line of text: 0x47f360. The same work as Kanon.exe 0x140175b90 (text_object.cpp), but older:
// no leaning characters, no gradients, two rings of outline at most, and the keywords ($K), which are underlined and may glow.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"
#include "text_drawing.hpp"

namespace nyan::luca {

using namespace text_drawing;

namespace {

bool ask(const std::function<bool()>& question) { return question && question(); }

// How alpha is bent for shadows: 0x9be2d0, filled by 0x4735f0; entry 255 stays 0.
const std::array<float, 256>& shadowCurve() {
    static const std::array<float, 256> curve = [] {
        std::array<float, 256> c{};
        for (int i = 0; i < 255; ++i)
            c[static_cast<size_t>(i)] = 1.0f - static_cast<float>(std::fabs(std::sin(static_cast<double>(static_cast<float>(63 - i) * 3.1415927410125732f / 126.0f))));
        return c;
    }();
    return curve;
}

uint32_t product(uint32_t a, uint32_t b) { return std::min(a * b / 0xff, 0xffu); }

}  // namespace

void Text::drawLineEarly(TextLine& l, int alpha, bool lively) {
    const TextGlyph* g = glyphs(l);
    const int n = l.glyphs;
    if (g == nullptr || l.width == 0 || n == 0 || alpha == 0) return;

    Pen pen{l, g, n};
    pen.alpha = alpha;
    pen.lively = lively;
    if (l.style == kOutline)
        pen.strength = static_cast<int>(static_cast<float>(alpha * alpha * alpha / 0xfe01 * alpha / 0xff) / 1.5f);
    else if (l.style == kShadow || l.style == kSoftShadow || l.style == 4)
        pen.strength = alpha / 4;
    pen.top = static_cast<int>(l.top);
    if (hasRuby(g, n)) pen.top += l.rubyFull ? l.rubyHeight : l.rubyHalf != 0 && !l.nameBeside ? l.rubyHeight / 2 : 0;

    l.icons = icons;  // (the exe asks the line's box)
    const bool marked = services_.fonts->keywords.marked;
    for (int i = 0; i < n; ++i) {
        const TextGlyph& c = g[i];
        if (c.colour >> 24 == 0) continue;
        pen.index = i;
        if (c.source != 0) {
            paintIcon(pen);
            continue;
        }
        if ((c.ch == 0x20 || c.ch == 0x3000 || c.ch == 0xff3f) && !(marked && c.keyword() != 0)) continue;
        pen.font = services_.fonts->fonts().find(0, c.size, -1, l.language);
        if (pen.font == nullptr) continue;
        placeEarly(pen);
        paintEarly(pen);
    }
}

void Text::placeEarly(Pen& p) {
    const TextLine& l = p.line;
    const TextGlyph& g = p.glyph();
    const TextFont& f = *p.font;
    const float shift = services_.fonts->sceneShift != nullptr ? *services_.fonts->sceneShift : 0.0f;
    const int index = static_cast<int>(glyphOf(f, g.ch)), em = f.size, top = l.y + p.top;
    const int cellX = f.columns != 0 ? index % f.columns * f.cell : 0, cellY = f.columns != 0 ? index / f.columns * f.cell : 0;

    p.u = static_cast<float>(cellX + static_cast<uint8_t>(g.crop));
    p.v = static_cast<float>(cellY);
    p.sourceWidth = static_cast<float>(g.srcWidth);
    p.sourceHeight = static_cast<float>(em);
    p.width = static_cast<float>(g.width);
    p.height = static_cast<float>(g.size * em) / static_cast<float>(em);
    p.x = static_cast<float>(l.x + g.x);
    p.y = static_cast<float>(numberOf(f.shift, static_cast<size_t>(index)) * g.size) / static_cast<float>(em) +
          (static_cast<float>(l.height + top) - p.height) + shift;
    if (g.ch < 0x100 && p.sourceWidth == p.width && p.width != static_cast<float>(em))
        p.sourceWidth = p.width = static_cast<float>(em - static_cast<uint8_t>(g.crop));
    if (g.ruby != 0) p.y = static_cast<float>(top - l.rubyHeight);
    if (static_cast<float>(em) < p.sourceWidth) {
        p.sourceWidth = static_cast<float>(em);
        p.width = static_cast<float>(g.size);
    }
    if (l.smallAt != 0 && p.height < static_cast<float>(l.height)) {
        if (l.smallAt == 1) p.y = static_cast<float>(top);
        if (l.smallAt == 2) p.y = static_cast<float>((l.height - static_cast<uint8_t>(g.height) + 1) / 2 + top);
    }
    // (0x8177 is the second quotation mark in Shift-JIS; the text is not.)
    if (p.index < p.count - 1 && (g.ch == 0x300c || g.ch == 0x8177) && static_cast<uint8_t>(g.height) < static_cast<uint8_t>((&g)[1].height))
        p.y = static_cast<float>(top) + shift;
}

void Text::paintEarly(const Pen& p) {
    Canvas& canvas = *services_.canvas;
    const FontStore& store = *services_.fonts;
    TextLine& l = p.line;
    const TextGlyph& g = p.glyph();
    const TextFont& f = *p.font;
    if (f.sheet == nullptr) return;
    const uint32_t alpha = static_cast<uint32_t>(p.alpha);
    const int style = l.style, size = g.size;
    uint32_t c = colourOf(l, g);

    const Canvas::Origin& origin = canvas.origin();
    const float originX = origin.task ? origin.x : 0.0f, originY = origin.task ? origin.y : 0.0f;
    const bool linear = p.width != p.sourceWidth || p.height != p.sourceHeight;
    const auto one = [&](uint32_t color, float dx, float dy) {
        canvas.glyph(f.sheet, kModeNormal, {color, color, color, color}, p.x + dx, p.y + dy, p.width, p.height, p.u, p.v, p.sourceWidth, p.sourceHeight);
    };
    // Into the picture selected before; `part` = how much of the height.
    const auto copy = [&](uint32_t color, float x, float y, float part = 1.0f) {
        const float us = canvas.uScale(), vs = canvas.vScale();
        canvas.addGlyph({color, color, color, color}, x, y, p.width, p.height * part, us * p.u, vs * p.v, us * p.sourceWidth, vs * p.sourceHeight * part);
    };

    // ---- keywords
    const KeywordLook& look = store.keywords;
    const bool keyword = look.marked && g.keyword() != 0, chosen = look.chosen != 0 && g.keyword() == look.chosen;
    float underlineX = p.x;
    const int underlineY = l.height + l.y + p.top;
    if (keyword) {
        uint32_t behind = std::min(c >> 24, 0xffu) << 24;
        if (chosen) {
            behind = withAlpha(look.colour, product(look.colour >> 24, static_cast<uint32_t>(look.glow)));
            c = look.textColour;
            if (look.glow != 0) {
                one(behind, -1, 0), one(behind, 1, 0), one(behind, 0, 1), one(behind, 0, -1);
                one(behind, -1, -1), one(behind, 1, -1), one(behind, -1, 1), one(behind, 1, 1);
                // The exe forgets to turn the place in the font's picture into texture coordinates here, and the task's place.
                const auto far = [&](float dx, float dy) {
                    canvas.addGlyph({behind, behind, behind, behind}, p.x + dx, p.y + dy, p.width, p.height, p.u, p.v, p.sourceWidth, p.sourceHeight);
                };
                far(-2, -1), far(2, -1), far(-2, 1), far(2, 1);
                far(-1, -2), far(1, -2), far(-1, 2), far(1, 2);
            }
        }
        if (chosen || style == kShadow || style == kSoftShadow) {
            const uint32_t color = withAlpha(behind, product(behind >> 24, alpha));
            const bool first = p.index == 0 || (&g)[-1].keyword() == 0, last = p.index == p.count - 1 || (&g)[1].keyword() == 0;
            const float w = static_cast<float>(g.width - g.kern + g.gap), y = static_cast<float>(underlineY);
            canvas.flushGlyphs();
            if (first)
                canvas.fillRectAtTask(p.x - 1.0f, y, w + (last ? 2.0f : 1.0f), 2.0f, color, kModeNormal);
            else if (last)
                canvas.fillRectAtTask(p.x, y, w + 1.0f, 2.0f, color, kModeNormal);
            else
                canvas.lineAtTask(p.x, y + 1.0f, w + p.x + 1.0f, y + 1.0f, color);
        }
    }

    // ---- what lies behind, and the character
    const uint32_t own = c >> 24, strength = static_cast<uint32_t>(p.strength);
    const uint32_t color = withAlpha(c, product(alpha, own));
    const auto select = [&] { return canvas.select(f.sheet, linear, kModeNormal, false); };
    const float x = p.x + originX, y = p.y + originY;
    if (style == kOutline) {
        const uint32_t o = l.styleColour;
        const uint32_t by = own == 0xff ? (o >> 24) * strength : (o >> 24) * own * strength / 0xff;
        const uint32_t near = withAlpha(o, by / 0xff & 0xff);
        if (!select()) return;
        underlineX = x;
        // Nothing of a dash behind a dash may lie on the one before it.
        const bool dash = g.ch == 0x2015 && p.index > 0 && (&g)[-1].ch == 0x2015;
        if (size > 0x17 && !ask(store.logMoves)) {
            const uint32_t far = (near >> 2 & 0x3f000000) | (o & 0xffffff);
            const float half = dash ? 0.5f : 1.0f, left = dash ? 0.0f : -2.0f;
            copy(far, x - 2, y - 2, half), copy(far, x, y - 2), copy(far, x + 2, y - 2);
            copy(far, x + left, y), copy(far, x + 2, y);
            copy(far, x + left, y + 2), copy(far, x, y + 2), copy(far, x + 2, y + 2);
            if (!dash) copy(far, x - 2, y - 1);
            copy(far, x + 2, y - 1);
            if (!dash) copy(far, x - 2, y + 1);
            copy(far, x + 2, y + 1);
            copy(far, x - 1, y - 2, half), copy(far, x + 1, y - 2);
            copy(far, x - 1, y + 2), copy(far, x + 1, y + 2);
        }
        const float left = dash ? 0.0f : -1.0f;
        copy(near, x + left, y - 1), copy(near, x, y - 1), copy(near, x + 1, y - 1);
        copy(near, x + left, y), copy(near, x + 1, y);
        copy(near, x + left, y + 1), copy(near, x, y + 1), copy(near, x + 1, y + 1);
        copy(color, x, y);
    } else if ((style == kShadow || style == 4) && !(keyword && chosen)) {
        const int setting = services_.options != nullptr ? services_.options->windowTransparency : 0;
        const int rest = 0xff - (l.ownShadow >= 0 ? l.ownShadow : std::min(setting, 0x60));
        const uint32_t glyphAlpha = g.colour >> 24;
        const float k = static_cast<float>(glyphAlpha == 0xff ? p.strength : static_cast<int>(shadowCurve()[glyphAlpha * strength / 0xff] * 255.0f * 0.25f));
        const auto keepAlpha = [&](int value) { l.styleColour = withAlpha(l.styleColour, static_cast<uint8_t>(value)); };
        keepAlpha(static_cast<int>(k / 1.65f * static_cast<float>(rest) / 111.0f));
        const bool small = size == 12 || size == 14;
        const float d = small ? 1.0f : 2.0f;
        const uint32_t s = l.styleColour, weak = withAlpha(s, static_cast<uint32_t>(static_cast<int>(static_cast<float>(s >> 24) / 2.9f)));
        const float underX = p.x + d + originX, underY = p.y + d + originY;
        if (!select()) return;
        underlineX = x;
        const auto shade = [&](uint32_t with, float dx, float dy) { copy(with, underX + dx, underY + dy); };
        shade(weak, 1, 1), shade(s, 0, 1), shade(s, -1, 0);
        shade(weak, 2, 0), shade(weak, 0, 2), shade(weak, 2, 2), shade(s, 0, -2);
        if (g.ch != 0x2015) shade(s, small ? -1 : -3, 0), shade(s, small ? -2 : -4, 0);
        shade(s, -2, -3);
        keepAlpha(5 - static_cast<uint8_t>(static_cast<int>(k * -0.5f * static_cast<float>(rest) / 105.0f)));
        shade(l.styleColour, 0, 0);
        copy(color, x, y);
    } else if (style == kSoftShadow &&
               !(p.lively && (services_.motion.hurrying || ask(store.skips) || ask(store.logMoves) || ask(store.choiceMoves)))) {
        const float rest = static_cast<float>(0xff - (services_.options != nullptr ? services_.options->windowTransparency : 0));
        const uint32_t glyphAlpha = g.colour >> 24;
        int k = p.strength;
        if (glyphAlpha != 0xff) k = static_cast<int>(static_cast<float>(glyphAlpha * strength / 0xff) / 2.5f * rest / 111.0f);
        l.styleColour = withAlpha(l.styleColour, static_cast<uint8_t>(static_cast<int>(static_cast<float>(k) / 2.5f * rest / 111.0f)));
        const uint32_t s = l.styleColour;
        const float d = size == 12 || size == 14 ? 1.0f : 2.0f, underX = p.x + d + originX, underY = p.y + d + originY;
        if (!select()) return;
        underlineX = x;
        copy(s, underX - 1, underY), copy(s, underX + 1, underY), copy(s, underX, underY - 1), copy(s, underX, underY + 1), copy(s, underX, underY);
        copy(color, x, y);
    } else if (style == kGlow) {
        const uint32_t glow = withAlpha(c, own >> 4);
        const auto ring = [&](float r) {
            for (float dy : {-r, 0.0f, r})
                for (float dx : {-r, 0.0f, r})
                    if (dx != 0.0f || dy != 0.0f) one(glow, dx, dy);
        };
        if (size > 0x1f && !ask(store.logMoves)) {
            ring(2);
            one(glow, -2, -1), one(glow, 2, -1), one(glow, -2, 1), one(glow, 2, 1);
            one(glow, -1, -2), one(glow, 1, -2), one(glow, -1, 2), one(glow, 1, 2);
        }
        ring(1);
        one(withAlpha(c, std::min(alpha * own / 0x7f8, 0xffu)), 0, 0);
    } else {
        one(color, 0, 0);
    }

    if (!keyword) return;
    // (Behind an outline or a shadow x has the task's place in it already, and gets it once more.)
    const float w = static_cast<float>(g.width - g.kern), at = static_cast<float>(underlineY + 1) - 1.0f;
    canvas.flushGlyphs();
    canvas.lineAtTask(underlineX, at, w + underlineX + 1.0f, at, withAlpha(c, product(product(own, own), alpha)));
}

// 0x47d050. Every glyph counts 16 pixels further to each side and up and down, so that the first one that is hit wins.
int Text::keywordAt(float atX, float atY) const {
    const int px = static_cast<int>(atX), py = static_cast<int>(atY);
    const int boxed = boxLines < 1 ? lineCount : boxLines;
    const int box = height != 0 ? height : (lineSpacing + baseSize) * boxed - lineSpacing;
    const int slots = static_cast<int>(ring().size());
    if (slots == 0 || maxLines == 0) return 0;
    const float scrolled = scroll.value();
    int i = static_cast<int>(scrolled), at = ringStart + i;
    while (at >= maxLines) at -= maxLines;
    // (Only here the exe forgets that the ring may have turned, 0x47d28c, and reads the height behind its end.)
    const TextLine& first = ring()[static_cast<size_t>(at)];
    const float part = scrolled - std::trunc(scrolled);
    float down = -(static_cast<float>(lineHeight(first) + first.spacing) * part) - static_cast<float>(first.y);
    for (; down < static_cast<float>(box) && i < lineCount; ++i) {
        const TextLine& line = ring()[static_cast<size_t>(at)];
        const TextGlyph* const g = glyphs(line);
        const int top = static_cast<int>(static_cast<float>(line.y) + line.top) - 16;
        for (int n = 0; g != nullptr && n < line.glyphs; ++n) {
            const int left = g[n].x + line.x - 16;
            if (left <= px && px < g[n].width + left + 32 && top <= py && py < line.height + top + 32 && g[n].keyword() != 0) return g[n].keyword();
        }
        down += static_cast<float>(lineHeight(line) + line.spacing);
        if (++at >= maxLines) at -= maxLines;
    }
    return 0;
}

}  // namespace nyan::luca
