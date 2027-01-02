// Text of LITBUS_WIN32.exe: the early layout (0x475630), its kerning (0x44b2b0) and the pass that puts names and values into a
// text (0x474d30), on made-up fonts and strings. What is expected here is what the exe's own functions gave.

#include <cstring>
#include <string>
#include <vector>

#include "check.hpp"
#include "early_text_cases.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/text_object.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

void layoutSums() {
    const TextFonts fonts = early_cases::fonts();
    constexpr uint32_t kSums[] = {0xf1e04388u, 0x6717066cu, 0x9b482be0u, 0x0d49b610u};
    for (uint32_t block = 0; block < 4; ++block) {
        uint32_t h = 2166136261u;
        for (uint32_t n = 0; n < 250; ++n) {
            const early_cases::Case c = early_cases::makeCase(block * 250 + n);
            TextLayout t(fonts, early_cases::defaults());
            t.create(c.width, c.lines, 2000, c.visible);
            t.separateName = c.separateName;
            c.settings(t);
            t.clear();
            for (const auto& p : c.parts)
                if (t.lineIndex < t.maxLines) t.layout(p.text, p.more);
            h = early_cases::sum(t, h);
        }
        CHECK_EQ(h, kSums[block]);
    }
}

void layoutPlain() {
    const TextFonts fonts = early_cases::fonts();
    TextLayout t(fonts, early_cases::defaults());
    t.create(120, 5, 100, 0);
    t.baseSize = 30;
    t.clear();
    CHECK_EQ(t.layout(u"\u3042\u3044$K7\u3046$K0\u3001\u3048\u304a", 0), 2);
    // The comma hangs in the line with half its width; the keyword's number stays with its glyph.
    CHECK_EQ(static_cast<int>(t.line(0).glyphs), 4);
    CHECK_EQ(t.glyphs(t.line(0))[2].keyword(), 7);
    CHECK_EQ(t.glyphs(t.line(0))[3].keyword(), 0);
    CHECK_EQ(static_cast<int>(t.line(1).glyphs), 2);
    // Nothing fits into a full box, and it stays as it is.
    t.create(60, 1, 100, 0);
    t.clear();
    t.layout(u"\u3042\u3044\u3046\u3048", 0);
    CHECK_EQ(t.layout(u"\u3042", 1), 1);
}

void kerning() {
    CHECK_EQ(earlyKerning(U'A', U'V', 30), earlyKerning(U'\u00c0', U'V', 30));  // an accent changes nothing
    CHECK_EQ(earlyKerning(U'a', U'.', 30), -1);
    CHECK_EQ(earlyKerning(U'.', U'a', 30), 0);
    CHECK_EQ(earlyKerning(0x436, 0x438, 28), -1);
    CHECK_EQ(earlyKerning(0x436, 0x438, 24), 0);
    CHECK_EQ(earlyKerning(0x3042, 0x3044, 30), 0);
    CHECK_EQ(earlyKerning(U'A', U'V', 29), 0);  // no size of the table
}

void widths() {
    CHECK(isFullWidthEarly(0x3042) && isFullWidthEarly(0x2015) && isFullWidthEarly(0x2212) && isFullWidthEarly(0x275b));
    CHECK(!isFullWidthEarly(0x2014) && !isFullWidthEarly(U'a') && !isFullWidthEarly(0xff71) && !isFullWidthEarly(0xff0d));
}

void filling() {
    TextFill f;
    f.rules = TextRules::littleBusters();
    f.variable = [](int n, int l) { return std::u16string(l != 0 ? u"V" : u"v") + static_cast<char16_t>(u'0' + n); };
    f.name = [](int n) { return std::u16string(u"N") + static_cast<char16_t>(u'0' + n); };
    f.variableValue = [](int n) { return n - 20; };
    f.value = [](std::u16string_view e) { return static_cast<int>(e.size()); };
    const auto fill = [&](std::u16string_view s) { return fillText(s, f); };
    CHECK(fill(u"`Someone@\u300cText\u300d") == u"$tSomeone@\u300cText\u300d");
    CHECK(fill(u"``Someone@x") == u"$tSomeone@x");
    CHECK(fill(u"`3Someone@x") == u"$tN3Someone@x");
    CHECK(fill(u"a@b") == u"a@b");
    CHECK(fill(u"~#x") == u"N3x");
    CHECK(fill(u"$t4 $t") == u"$tN4 $t");
    CHECK(fill(u"$3 $(4) $(5,1) $(9) $(x") == u"v3 v4 V5  $(x");
    CHECK(fill(u"$v17,$V8,$v(1+(2)),$n") == u"-3,\uff0d\uff11\uff12,5,$n");
    f.nameColour = 0x0a1b2c;
    CHECK(fill(u"`Someone@x") == u"$t$C[0a1b2c]Someone@$C[]x");
    f.nameInBrackets = true;
    CHECK(fill(u"`Someone@x") == u"$t$C[a0a0a0]\u3010$C[]Someone$C[a0a0a0]\u3011$C[]@$C[]x");
    CHECK(fill(u"`3Someone@x") == u"$t$C[a0a0a0]\u3010$C[]N3$C[a0a0a0]\u3011$C[]$dx");
    f.nameBeside = false;
    f.nameColour = 0;
    CHECK(fill(u"`Someone$dx") == u"\u3010Someone$C[a0a0a0]\u3011$C[]$dx");
}

void fontFiles() {
    const Bytes file = early_cases::fontFile(20);
    const TextFont f = TextFont::read(ByteSpan(file.data(), file.size()), 3, FontInfo::Form::Early);
    CHECK_EQ(static_cast<int>(f.size), 20);
    CHECK_EQ(static_cast<int>(f.cell), 21);
    CHECK_EQ(static_cast<int>(f.columns), 0);                                // the picture gives them
    CHECK_EQ(static_cast<int>(f.advance[f.glyphs[u'W']]), 21);               // never more than one wider than the size
}

// 0x4d3680, 0x4d3a80: half a frame for each step of the setting and each character, a quarter in English; spaces take no time.
void typing() {
    const TextFonts fonts = early_cases::fonts();
    TextLayout t(fonts, early_cases::defaults());
    t.create(900, 5, 100, 0);
    t.clear();
    t.layout(u"\u4e01\u3000\u4e02$n\u4e03\u4e04", 0);
    const auto alpha = [&](int line, int glyph) { return static_cast<int>(t.glyphs(t.line(line))[glyph].colour >> 24); };
    TextReveal r;
    r.rules = TextRules::littleBusters();
    r.setting = 4;
    r.start(t, 0, 2, -1, -1);
    CHECK_EQ(r.speed(), 32);
    CHECK_EQ(r.lineTime(), 4);
    CHECK_EQ(alpha(0, 0), 0);
    r.step(1);
    CHECK_EQ(alpha(0, 0), 255 / 32);
    r.step(1);
    CHECK_EQ(alpha(0, 0), 17 * 255 / 32);
    r.step(1), r.step(1);
    CHECK_EQ(alpha(0, 0), 255);
    CHECK_EQ(alpha(0, 2), 255);  // the line's time is over
    CHECK_EQ(alpha(1, 0), 0);
    CHECK(r.finish(true));
    CHECK_EQ(alpha(1, 1), 255);
    CHECK(!r.finish(true));
    r.language = kTextEnglish;
    r.start(t, 0, 2, -1, -1);
    CHECK_EQ(r.speed(), 16);
    r.start(t, 0, 2, -1, 32);  // one that a script gives is not halved
    CHECK_EQ(r.speed(), 32);
    r.start(t, 0, 2, -1, 0);
    CHECK_EQ(alpha(1, 1), 255);
}

// What the exe draws for one character of 30 pixels at 100, 50 and for a keyword, offsets from there (0x47f360).
void lineDrawing() {
    Canvas canvas(1280, 720, DrawRules::kanon());
    Services services;
    services.game = LucaGame::LittleBusters;
    services.width = 1280, services.height = 720;
    services.canvas = &canvas;
    Options options;
    options.windowTransparency = 0;
    services.options = &options;
    Texture sheet;
    sheet.id = 7, sheet.width = sheet.height = 1024, sheet.format = kFormatAlpha;
    TextFonts fonts = early_cases::fonts();
    for (const TextFont& f : fonts.list(TextFonts::kMain)) const_cast<TextFont&>(f).sheet = &sheet, const_cast<TextFont&>(f).columns = 1024 / f.cell;
    FontStore store(services);
    store.defaults = early_cases::defaults();
    store.use(fonts);
    services.fonts = &store;

    struct Mark {
        float x, y;
        uint32_t color;
        bool operator==(const Mark&) const = default;
    };
    const auto drawn = [&](std::u16string_view text, int8_t style, int alpha) {
        canvas.beginPass(nullptr);
        Text t(services);
        t.create(900, 5, 100);
        t.baseSize = 30;
        t.clear();
        t.setRawText(text);
        t.setStyle(style, 0xff102030);
        TextLine& l = t.line(0);
        l.x = 100, l.top = 50.0f;
        t.drawLine(l, alpha, false);
        canvas.flushGlyphs();
        canvas.endPass();
        std::vector<Mark> out;
        for (const DrawPass& pass : canvas.takePasses())
            for (const DrawCommand& c : pass.commands) {
                if (c.kind != DrawCommand::Kind::Draw) continue;
                for (uint32_t i = 0; i < c.count; ++i) {
                    if (c.pair == kPairFill) {
                        FillVertex v;
                        std::memcpy(&v, pass.vertices.data() + c.offset, sizeof v);
                        out.push_back({v.x - 100, v.y - 50, v.color});
                    } else {
                        TextureVertex v;
                        std::memcpy(&v, pass.vertices.data() + c.offset + i * 4 * sizeof v, sizeof v);
                        out.push_back({v.x - 100, v.y - 50, v.color});
                    }
                }
            }
        return out;
    };
    const uint32_t weak = 0x17102030, dark = 0x45102030;
    CHECK(drawn(u"\u4e02", Text::kShadow, 200) ==
          (std::vector<Mark>{{3, 3, weak}, {2, 3, dark}, {1, 2, dark}, {4, 2, weak}, {2, 4, weak}, {4, 4, weak}, {2, 0, dark}, {-1, 2, dark}, {-2, 2, dark}, {0, -1, dark}, {2, 2, 0x41102030}, {0, 0, 0xc8ffffff}}));
    CHECK_EQ(drawn(u"\u4e02", Text::kOutline, 200).size(), 25u);
    CHECK_EQ(drawn(u"\u4e02", Text::kGlow, 200).size(), 9u);
    CHECK(drawn(u"\u4e02", 0, 200) == (std::vector<Mark>{{0, 0, 0xc8ffffff}}));
    // A keyword is underlined when the player wants that, and glows while it is selected.
    CHECK_EQ(drawn(u"$K7\u4e02$K0", 0, 200).size(), 1u);
    store.keywords.marked = true;
    CHECK(drawn(u"$K7\u4e02$K0", 0, 200) == (std::vector<Mark>{{0, 0, 0xc8ffffff}, {0.5f, 30.5f, 0xc8ffffff}}));
    store.keywords.chosen = 7, store.keywords.glow = 200, store.keywords.colour = 0xff50ffff;
    const std::vector<Mark> glowing = drawn(u"$K7\u4e02$K0", 0, 200);
    CHECK_EQ(glowing.size(), 19u);
    CHECK(glowing.size() > 16 && glowing[0] == (Mark{-1, 0, 0xc850ffff}) && glowing[16] == (Mark{-1, 30, 0x9c50ffff}));
}

}  // namespace

void earlyTextTests() {
    fontFiles();
    widths();
    kerning();
    layoutPlain();
    layoutSums();
    filling();
    typing();
    lineDrawing();
}

}  // namespace luca_tests
