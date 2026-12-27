// Text of LITBUS_WIN32.exe: the early layout (0x475630), its kerning (0x44b2b0) and the pass that puts names and values into a
// text (0x474d30), on made-up fonts and strings. What is expected here is what the exe's own functions gave.

#include <string>

#include "check.hpp"
#include "early_text_cases.hpp"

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
    CHECK_EQ(t.layout(u"\u3042\u3044$K(7)\u3046$K0\u3001\u3048\u304a", 0), 2);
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
    const TextFont f = TextFont::read(ByteSpan(file.data(), file.size()), 3, true);
    CHECK_EQ(static_cast<int>(f.size), 20);
    CHECK_EQ(static_cast<int>(f.cell), 21);
    CHECK_EQ(static_cast<int>(f.columns), 0);                                // the picture gives them
    CHECK_EQ(static_cast<int>(f.advance[f.glyphs[u'W']]), 21);               // never more than one wider than the size
}

}  // namespace

void earlyTextTests() {
    fontFiles();
    widths();
    kerning();
    layoutPlain();
    layoutSums();
    filling();
}

}  // namespace luca_tests
