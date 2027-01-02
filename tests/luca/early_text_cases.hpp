// Made-up fonts, strings and settings for the layout of LITBUS_WIN32.exe. The exe's own function was run on the same
// cases; it gives the sums that early_text_tests.cpp expects.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "nyan/luca/text_layout.hpp"
#include "nyan/luca/text_tags.hpp"

namespace early_cases {

using namespace nyan;
using namespace nyan::luca;

// A font with letters of three widths, one of them wider than allowed, signs and square Japanese characters.
inline Bytes fontFile(int size) {
    Bytes out;
    const auto u16 = [&](size_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xff));
        out.push_back(static_cast<uint8_t>(v >> 8));
    };
    std::vector<uint16_t> map(0x10000);
    Bytes numbers{0, 0, 0};
    const auto add = [&](int first, int last, const std::function<int(int)>& width) {
        for (int c = first; c <= last; ++c) {
            map[static_cast<size_t>(c)] = static_cast<uint16_t>(numbers.size() / 3);
            numbers.push_back(static_cast<uint8_t>(c % 3));
            numbers.push_back(static_cast<uint8_t>(width(c)));
            numbers.push_back(static_cast<uint8_t>(c % 5));
        }
    };
    add(0x21, 0x7e, [&](int c) { return c == 'W' ? size + 3 : c % 4 == 0 ? size / 3 : size / 2; });
    const auto square = [&](int) { return size; };
    for (auto [first, last] : {std::pair{0x2014, 0x2026}, {0x2460, 0x2469}, {0x3001, 0x3011}, {0x3041, 0x30fe}, {0x4e00, 0x4e1f}, {0xff01, 0xff5e}}) add(first, last, square);
    u16(static_cast<size_t>(size));
    u16(static_cast<size_t>(size + 1));
    u16(numbers.size() / 3);
    out.insert(out.end(), numbers.begin(), numbers.end());
    for (uint16_t g : map) u16(g);
    return out;
}

inline TextFonts fonts() {
    TextFonts f;
    f.kern.rules = TextRules::littleBusters();
    f.language = 0;
    for (int size : {30, 28, 20, 14}) {
        const Bytes file = fontFile(size);
        f.list(TextFonts::kMain).push_back(TextFont::read(ByteSpan(file.data(), file.size()), size, FontInfo::Form::Early));
    }
    return f;
}

inline TextDefaults defaults() {
    TextDefaults d;
    d.rules = TextRules::littleBusters();
    d.rubySize = d.rubyPitch = d.rubyHeight = 14;
    return d;
}

class Numbers {
public:
    explicit Numbers(uint32_t seed) : state_(seed * 2654435761u + 1) {}
    int operator()(int below) {
        state_ = state_ * 1664525u + 1013904223u;
        return static_cast<int>((state_ >> 8) % static_cast<uint32_t>(below));
    }

private:
    uint32_t state_;
};

struct Part {
    std::u16string text;
    int more = 0;
};
struct Case {
    int width = 0, lines = 0, visible = 0;
    bool separateName = false;
    std::function<void(TextLayout&)> settings;  // before clear()
    std::vector<Part> parts;
};

inline Case makeCase(uint32_t seed) {
    static const std::vector<std::u16string> kPieces = {
        u"\u3042", u"\u4e01", u"\u4e02\u4e03", u"\u304b\u306a", u"\u3001", u"\u3002", u"\u300c", u"\u300d", u"\uff08", u"\uff09", u"\u2026\u2026", u"\u2015\u2015", u"\uff01", u"\uff1f",
        u"!", u"?", u" ", u"\u3000", u"\u3083", u"\u3063\u3063", u"\u30fc", u"\uff5e", u"\u30fb", u"\uff11", u"\uff11\uff12", u"\uff21", u"a", u"word", u"Wandering", u"VAst", u"don't",
        u"3.14", u"x/y", u"-", u".", u",", u"\"", u"(", u")", u"\u201c", u"\u201d", u"\u2019", u"\r\n", u"\n",
        // from here on tags
        u"$n", u"$d", u"$t", u"$b", u"$C[]", u"$C[ff8040]", u"$C3", u"$S020", u"$SU014", u"$SM(12)", u"$S", u"$A1", u"$A2", u"$A0", u"$I", u"$I{60}", u"$I0{200}", u"$I1{300}", u"$I2{250}",
        u"$K(3)", u"$K0", u"$TM", u"$z", u"$$", u"$j1", u"$j2", u"\t", u"@", u"\u2460", u"\uff03\uff21\uff10\uff11", u"$[\u4e01\u4e02$/\u304b\u3093\u3058$]", u"$[\u4e01$/\u304b\u3093\u3058\u306a\u304c$]",
        u"$[\u4e01\u4e02$/\u304b_\u3093$]", u"$[\u4e01\u4e02$/$A1\u304b$]", u"$[$b\u4e01\u4e02$/\u304b\u3093$]"};
    constexpr int kPlain = 44;
    Numbers r(seed);
    Case c;
    c.width = 200 + r(800), c.lines = 2 + r(10), c.visible = r(4) != 0 ? 0 : 1 + r(3);
    c.separateName = r(5) == 0;
    struct Settings {
        int size, spacing, level, taken, justify, align, beside, indent, quote, full, scrolls, language, trim, inset, icon;
    };
    const auto one = [&](int in, int yes, int no) { return r(in) == 0 ? yes : no; };
    const Settings s{std::vector<int>{30, 28, 20, 26}[static_cast<size_t>(r(4))], r(16), r(4) == 0 ? r(7) : -1, r(4) == 0 ? 60 + r(300) : -1, one(6, 0, 1), r(4) == 0 ? r(5) : -1,
                     one(4, 0, 1), r(4) == 0 ? r(60) : 0, one(3, 1, 0), one(4, 1, 0), one(8, 1, 0), r(2), one(6, 0, 1), r(5) == 0 ? 100 + r(200) : 0, one(2, 1, 0)};
    c.settings = [s](TextLayout& t) {
        t.baseSize = s.size, t.lineSpacing = s.spacing;
        if (s.level >= 0) t.kinsoku = s.level;
        if (s.taken >= 0) t.maxTakenBack = s.taken;
        t.justify = s.justify;
        if (s.align >= 0) t.align = static_cast<int8_t>(s.align);
        t.nameBeside = s.beside != 0, t.quoteIndent = s.quote != 0, t.fullScreen = s.full != 0, t.scrolls = s.scrolls != 0, t.trimTail = s.trim != 0;
        t.indent = s.indent, t.language = static_cast<int8_t>(s.language), t.fullHeight = s.inset, t.fullHeightInset = 0;
        t.iconsTakeNoSpace = true;
        if (s.icon != 0) {
            t.icons[0].loaded = true;
            t.icons[0].width = t.icons[0].height = 32;
            t.icons[0].first = 0x2460, t.icons[0].count = 10;
        }
    };
    c.parts.resize(static_cast<size_t>(1 + r(2)));
    for (Part& p : c.parts) {
        p.more = &p == &c.parts[0] ? 0 : r(3) - 1;
        if (r(3) == 0) p.text = u"$tName@";
        if (r(5) == 0) p.text += u"\u300c";
        const bool tags = r(3) != 0;
        for (int n = r(40); n >= 0; --n) p.text += kPieces[static_cast<size_t>(r(tags && r(4) == 0 ? static_cast<int>(kPieces.size()) : kPlain))];
    }
    return c;
}

// The sum of everything that is drawn: each line's place, each glyph's character, place, width, size, colour, ...
inline uint32_t sum(const TextLayout& t, uint32_t h) {
    const auto add = [&](int v) { h = (h ^ static_cast<uint32_t>(v)) * 16777619u; };
    for (int i = 0; i < t.lineCount; ++i) {
        const TextLine& l = const_cast<TextLayout&>(t).line(i);
        add(l.y), add(l.width), add(l.height), add(l.align), add(l.smallAt);
        const TextGlyph* g = t.glyphs(l);
        for (int k = 0; g != nullptr && k < l.glyphs; ++k)
            for (int v : {static_cast<int>(g[k].ch), static_cast<int>(g[k].x), static_cast<int>(g[k].width), static_cast<int>(g[k].crop), static_cast<int>(g[k].srcWidth),
                          static_cast<int>(g[k].source), static_cast<int>(g[k].kern), static_cast<int>(g[k].size), static_cast<int>(g[k].marks), static_cast<int>(g[k].ruby),
                          static_cast<int>(g[k].colour), g[k].keyword()})
                add(v);
    }
    return h;
}

}  // namespace early_cases
