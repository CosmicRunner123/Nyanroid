// Characters, tags and the layout of text, with a font that is made up here. What the layout cases expect is what the
// function of the exe gives for the same font and string.

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/text_layout.hpp"
#include "nyan/luca/text_tags.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

// ---- a font ----

// The info file of a font that has the Latin letters and signs, kana, a few kanji and the full-width signs. Letters are
// half as wide as the font is high, capitals two thirds, signs and "i" a third; everything Japanese is square.
Bytes fontFile(int size) {
    constexpr int kColumns = 16;
    Bytes out;
    const auto u16 = [&](size_t v) {
        out.push_back(static_cast<uint8_t>(v & 0xff));
        out.push_back(static_cast<uint8_t>(v >> 8));
    };
    std::vector<uint16_t> map(0x10000);
    Bytes numbers{0, 0, 0};  // of glyph 0, which no character has
    const auto add = [&](int first, int last, const std::function<int(char16_t)>& width, int shift) {
        for (int c = first; c <= last; ++c) {
            map[static_cast<size_t>(c)] = static_cast<uint16_t>(numbers.size() / 3);
            numbers.push_back(0);
            numbers.push_back(static_cast<uint8_t>(width(static_cast<char16_t>(c))));
            numbers.push_back(static_cast<uint8_t>(shift));
        }
    };
    add(0x21, 0x7e,
        [&](char16_t c) {
            if (c >= u'A' && c <= u'Z') return size * 2 / 3;
            if ((c >= u'a' && c <= u'z' && c != u'i') || (c >= u'0' && c <= u'9')) return size / 2;
            return size / 3;
        },
        0);
    const auto square = [&](char16_t) { return size; };
    add(0x2014, 0x2026, square, 1);
    add(0x3001, 0x3011, square, 1);
    add(0x3041, 0x30fe, square, 1);
    add(0x4e00, 0x4e1f, square, 1);
    add(0xff01, 0xff5e, square, 1);
    u16(static_cast<size_t>(size));
    u16(static_cast<size_t>(size + 2));
    u16(kColumns);
    u16(numbers.size() / 3);
    out.insert(out.end(), numbers.begin(), numbers.end());
    for (uint16_t g : map) u16(g);
    return out;
}

// None of these sizes is one the exes kern, except 24.
constexpr int kSizes[] = {10, 17, 21, 24};

TextFonts madeUpFonts() {
    TextFonts fonts;
    for (int size : kSizes) {
        const Bytes file = fontFile(size);
        fonts.add(TextFonts::kMain, TextFont::read(ByteSpan(file.data(), file.size()), size));
    }
    return fonts;
}

// ---- layouts ----

// A line as text: every character with its place, "^" in front of ruby.
std::u16string lineText(const TextGlyph* glyphs, int count) {
    std::u16string out;
    for (int i = 0; i < count; ++i) {
        if (i) out += u' ';
        if (glyphs[i].ruby) out += u'^';
        out += glyphs[i].ch == u' ' ? u'_' : glyphs[i].ch;
        for (char c : std::to_string(glyphs[i].x)) out += static_cast<char16_t>(c);
    }
    return out;
}

struct Expected {
    int y, width;
    std::u16string glyphs;
};

struct Case {
    const char* what;
    LucaGame game;  // whose rules and whose exe the lines come from
    int language;
    int width;
    std::function<void(TextLayout&)> options;
    std::vector<std::u16string> texts;  // the second goes on behind the first
    std::vector<Expected> lines;
};

constexpr int kMaxLines = 4, kCapacity = 300;

TextDefaults defaultsOf(const Case& c) {
    TextDefaults d;
    d.rules = textRulesFor(c.game);
    d.rubySize = 10;
    d.rubyPitch = 12;
    d.rubyHeight = 10;
    if (c.game == LucaGame::Cartagra) d.commaKeep = 50;
    return d;
}

void prepare(TextLayout& t, const Case& c) {
    t.create(c.width, kMaxLines, kCapacity, 0);
    t.baseSize = 21;
    t.language = c.language;
    if (c.options) c.options(t);
}

const std::vector<Case>& cases() {
    constexpr LucaGame kK = LucaGame::Kanon, kC = LucaGame::Cartagra, kU = LucaGame::Lunaria, kA = LucaGame::Air;
    static const std::vector<Case> list = {
        {"one line", kK, kTextJapanese, 100, {}, {u"あいう"},
         {{0, 63, u"あ0 い21 う42"}}},
        {"a full line", kK, kTextJapanese, 90, {}, {u"あいうえおか"},
         {{0, 90, u"あ0 い23 う46 え69"}, {25, 42, u"お0 か21"}}},
        {"letter and line spacing", kK, kTextJapanese, 90,
         [](TextLayout& t) { t.baseSpacing = 1; t.lineSpacing = 9; },
         {u"あいうえおか"},
         {{0, 90, u"あ0 い23 う46 え69"}, {30, 43, u"お0 か22"}}},
        {"a full stop may not begin a line", kK, kTextJapanese, 84, {}, {u"あいうえ。お"},
         {{0, 63, u"あ0 い21 う42"}, {25, 63, u"え0 。21 お42"}}},
        {"a small kana may not begin a line", kK, kTextJapanese, 84, {}, {u"あいうちょお"},
         {{0, 63, u"あ0 い21 う42"}, {25, 63, u"ち0 ょ21 お42"}}},
        {"an opening bracket may not end a line", kK, kTextJapanese, 84, {}, {u"あいう「え」"},
         {{0, 63, u"あ0 い21 う42"}, {25, 41, u"「0 え10 」31"}}},
        {"brackets that meet", kK, kTextJapanese, 200, {}, {u"「あ」「い」、う。"},
         {{0, 141, u"「0 あ10 」31 「52 い62 」83 、93 う110 。131"}}},
        {"a comma gives way", kK, kTextJapanese, 100, {}, {u"あ、い、う。え"},
         {{0, 99, u"あ0 、19 い35 、54 う70 。89"}, {25, 21, u"え0"}}},
        {"words", kK, kTextEnglish, 120, {}, {u"one two three four"},
         {{0, 66, u"o0 n10 e20 _31 t36 w46 o56"}, {25, 96, u"t0 h10 r20 e30 e40 _51 f56 o66 u76 r86"}}},
        {"a word that is too long", kK, kTextEnglish, 60, {}, {u"oneandtwo"},
         {{0, 60, u"o0 n10 e20 a30 n40 d50"}, {25, 30, u"t0 w10 o20"}}},
        {"a space after a mark", kK, kTextJapanese, 200, {}, {u"あ！い？「う"},
         {{0, 136, u"あ0 ！21 _42 い52 ？73 「94 う115"}}},
        {"new lines", kK, kTextJapanese, 200, {}, {u"あ$nい\nう\r\nえ"},
         {{0, 21, u"あ0"}, {25, 21, u"い0"}, {50, 21, u"う0"}, {75, 21, u"え0"}}},
        {"right, centre", kK, kTextJapanese, 100, {}, {u"$A2あ$n$A1い"},
         {{0, 100, u"あ79"}, {25, 21, u"い0"}}},
        {"sizes", kK, kTextJapanese, 200, {}, {u"あ$S(10)いう$S()え"},
         {{0, 62, u"あ0 い21 う31 え41"}}},
        {"a size that no font has", kK, kTextJapanese, 200, {}, {u"$S(20)あA$S(40)い"},
         {{0, 74, u"あ0 A20 い34"}}},
        {"tab stops", kK, kTextJapanese, 200, {}, {u"あ$I0{60}い$I1{120}う"},
         {{0, 141, u"あ0 ＿21 い80 ＿101 う120"}}},
        {"ruby narrower than its base", kK, kTextJapanese, 200, {}, {u"あ$[一二$/か$]い"},
         {{0, 84, u"あ0 ^か37 一21 二42 い63"}}},
        {"ruby wider than its base", kK, kTextJapanese, 200, {}, {u"あ$[一$/かきくけこ$]い"},
         {{0, 63, u"あ0 ^か3 ^き15 ^く27 ^け39 ^こ51 一21 い42"}}},
        {"ruby at the end of a line", kK, kTextJapanese, 84, {}, {u"あいう$[一二$/かきくけ$]え"},
         {{0, 84, u"あ0 い21 う42 ^か60 ^き72 一63"}, {25, 42, u"^く0 ^け12 二0 え21"}}},
        {"a name in its own line", kK, kTextJapanese, 200,
         [](TextLayout& t) { t.separateName = true; },
         {u"@あい@「うえ」"},
         {{0, 62, u"「0 う10 え31 」52"}}},
        {"a name in the text", kK, kTextJapanese, 200,
         [](TextLayout& t) { t.nameBeside = false; t.nameWidth = 70; },
         {u"@あ@「いうえおかきくけ」"},
         {{0, 185, u"あ49 「70 い80 う101 え122 お143 か164"}, {25, 143, u"き70 く91 け112 」133"}}},
        {"more text", kK, kTextJapanese, 90, {}, {u"あいう", u"えお"},
         {{0, 63, u"あ0 い21 う42"}, {25, 42, u"え0 お21"}}},
        {"more lines than the box has", kK, kTextJapanese, 42, {}, {u"あいうえおかきくけこさ"},
         {{0, 42, u"あ0 い21"}, {25, 42, u"う0 え21"}, {50, 42, u"お0 か21"}, {75, 42, u"き0 く21"}}},
        {"kerning", kK, kTextEnglish, 200, [](TextLayout& t) { t.baseSize = 24; }, {u"AVATo"},
         {{0, 61, u"A0 V12 A24 T36 o49"}}},
        {"CARTAGRA.exe: a full line", kC, kTextJapanese, 90, {}, {u"あい、うえ。おか"},
         {{0, 80, u"あ0 い21 、42 う59"}, {25, 84, u"え0 。21 お42 か63"}}},
        {"CARTAGRA.exe: words", kC, kTextEnglish, 120, {}, {u"one two, three four"},
         {{0, 73, u"o0 n10 e20 _31 t36 w46 o56 ,66"}, {25, 96, u"t0 h10 r20 e30 e40 _51 f56 o66 u76 r86"}}},
        {"CARTAGRA.exe: italic", kC, kTextEnglish, 200, {}, {u"one $s(i)two$s() six"},
         {{0, 99, u"o0 n10 e20 _31 t36 w46 o56 _67 s72 i82 x89"}}},
        {"CARTAGRA.exe: ruby", kC, kTextJapanese, 84, {}, {u"あ$[一二三$/かきくけこ$]え"},
         {{0, 84, u"あ0 ^か23 ^き35 ^く47 ^け59 ^こ71 一21 二42 三63"}, {25, 21, u"え0"}}},
        {"CARTAGRA.exe: dashes", kC, kTextEnglish, 200, {}, {u"a\u2014\u2014b"},
         {{0, 64, u"a0 \u201411 \u201432 b54"}}},
        {"LUNARiA.exe: a no-break space ends a word", kU, kTextEnglish, 120, {}, {u"one two\u00a0three four"},
         {{0, 66, u"o0 n10 e20 _31 t36 w46 o56"}, {25, 96, u"t0 h10 r20 e30 e40 _51 f56 o66 u76 r86"}}},
        {"AIR.exe: a no-break space ends a word", kA, kTextEnglish, 120, {}, {u"one two\u00a0three four"},
         {{0, 66, u"o0 n10 e20 _31 t36 w46 o56"}, {25, 96, u"t0 h10 r20 e30 e40 _51 f56 o66 u76 r86"}}},
        {"LUNARiA.exe: the space a line begins with", kU, kTextJapanese, 70, {}, {u"。\u3000！\u3000"},
         {{0, 70, u"。0 　22 ！49"}, {25, 70, u""}}},
        {"AIR.exe: the space a line begins with", kA, kTextJapanese, 70, {}, {u"。\u3000！\u3000"},
         {{0, 70, u"。0 　22 ！49"}, {25, 70, u""}}},
        {"LUNARiA.exe: a closing mark at the end of a line", kU, kTextJapanese, 60, {}, {u"。い。、"},
         {{0, 60, u"。0 い20 。40 、50"}}},
        {"AIR.exe: a closing mark at the end of a line", kA, kTextJapanese, 60, {}, {u"。い。、"},
         {{0, 60, u"。0 い20 。40 、50"}}},
        {"LUNARiA.exe: the tag of the dash", kU, kTextJapanese, 100, {}, {u"あいうえ$eお"},
         {{0, 84, u"あ0 い21 う42 え63"}, {25, 21, u"お0"}}},
        {"AIR.exe: the tag of the dash", kA, kTextJapanese, 100, {}, {u"あいうえ$eお"},
         {{0, 84, u"あ0 い21 う42 え63"}, {25, 21, u"お0"}}},
        {"LUNARiA.exe: the tag of the narrow space", kU, kTextJapanese, 100, {}, {u"あ$\u00a0い$ う"},
         {{0, 73, u"あ0 \u00a021 い26 _47 う52"}}},
        {"AIR.exe: the tag of the narrow space", kA, kTextJapanese, 100, {}, {u"あ$\u00a0い$ う"},
         {{0, 73, u"あ0 \u00a021 い26 _47 う52"}}},
        {"LUNARiA.exe: a quote inside a line", kU, kTextJapanese, 90,
         [](TextLayout& t) { t.indentAfterQuote = true; }, {u"あ「いうえおか」"},
         {{0, 90, u"あ0 「23 い46 う69"}, {25, 73, u"え0 お21 か42 」63"}}},
        {"AIR.exe: a quote inside a line", kA, kTextJapanese, 90,
         [](TextLayout& t) { t.indentAfterQuote = true; }, {u"あ「いうえおか」"},
         {{0, 90, u"あ0 「23 い46 う69"}, {25, 73, u"え0 お21 か42 」63"}}},
        {"LUNARiA.exe: the note", kU, kTextJapanese, 200, {}, {u"あ\u266aい"},
         {{0, 73, u"あ0 \u266a21 _42 い52"}}},
        {"LUNARiA.exe: a comma and kana", kU, kTextJapanese, 200, [](TextLayout& t) { t.baseSize = 24; }, {u"の、し。"},
         {{0, 80, u"の0 、24 し44 。68"}}},
        {"AIR.exe: a comma and kana", kA, kTextJapanese, 200, [](TextLayout& t) { t.baseSize = 24; }, {u"の、し。"},
         {{0, 77, u"の0 、23 し43 。65"}}},
    };
    return list;
}

void testCharacters() {
    CHECK_EQ(charClass(u' '), kCharSpace);
    CHECK_EQ(charClass(0x3000), kCharSpace);
    CHECK_EQ(charClass(u'!'), kCharMark);
    CHECK_EQ(charClass(0xff1f), kCharMark);
    CHECK_EQ(charClass(u'$'), kCharTag);
    CHECK_EQ(charClass(0x300c), kCharOpen);
    CHECK_EQ(charClass(0x300d), kCharClose);
    CHECK_EQ(charClass(0xff3d), kCharClose);
    CHECK_EQ(charClass(0x2015), kCharDash);
    CHECK_EQ(charClass(0x3002), kCharStop);
    CHECK_EQ(charClass(u'.'), kCharOther);
    CHECK_EQ(charClass(u'<'), kCharOpen);
    CHECK_EQ(charClass(u'>'), kCharClose);
    CHECK_EQ(charClass(0x3083), kCharSmallKana);
    CHECK_EQ(charClass(0xff15), kCharFullDigit);
    CHECK_EQ(charClass(0x30fb), kCharMiddleDot);
    CHECK_EQ(charClass(0xff34), kCharFullLetter);
    CHECK_EQ(charClass(0x4e00), kCharOther);
    CHECK_EQ(charClass(0x1f600), kCharOther);
    // where the games differ
    CHECK_EQ(charClass(0xa0), kCharOther);
    CHECK_EQ(charClass(0xa0, TextRules::summerPockets()), kCharSpace);
    CHECK_EQ(charClass(0xa0, TextRules::cartagra()), kCharSpace);
    CHECK_EQ(charClass(0xa0, TextRules::lunaria()), kCharSpace);
    CHECK_EQ(charClass(0xa0, TextRules::air()), kCharSpace);
    CHECK_EQ(charClass(0xa0, TextRules::loopers()), kCharOther);
    CHECK_EQ(charClass(0x266a), kCharMark);
    CHECK_EQ(charClass(0x266a, TextRules::summerPockets()), kCharMark);
    CHECK_EQ(charClass(0x266a, TextRules::cartagra()), kCharOther);
    CHECK_EQ(charClass(0x266a, TextRules::lunaria()), kCharMark);
    CHECK_EQ(charClass(0x266a, TextRules::air()), kCharMark);
    CHECK_EQ(charClass(0x266a, TextRules::loopers()), kCharMark);
    CHECK_EQ(lineStartLevel(0xa0), 0);
    CHECK_EQ(lineStartLevel(0xa0, TextRules::summerPockets()), 5);
    CHECK_EQ(lineStartLevel(0xa0, TextRules::cartagra()), 5);

    CHECK_EQ(lineStartLevel(0xff5e), 1);
    CHECK_EQ(lineStartLevel(0x30fc), 2);
    CHECK_EQ(lineStartLevel(0x3083), 3);
    CHECK_EQ(lineStartLevel(0x308e), 0);  // small, but free to begin a line
    CHECK_EQ(lineStartLevel(u'?'), 4);
    CHECK_EQ(lineStartLevel(0x300d), 5);
    CHECK_EQ(lineStartLevel(0xff3d), 0);
    CHECK_EQ(lineStartLevel(0x3002), 6);
    CHECK_EQ(lineStartLevel(u'$'), -1);
    CHECK_EQ(lineEndLevel(0x300c), 1);
    CHECK_EQ(lineEndLevel(0x3014), 0);
    CHECK_EQ(lineEndLevel(0x300d), 0);

    CHECK(isHalfWidth(u'a') && isHalfWidth(u' ') && isHalfWidth(0xe9) && isHalfWidth(0x153) && isHalfWidth(0xff71));
    CHECK(!isHalfWidth(0) && !isHalfWidth(0xd7) && !isHalfWidth(0x3042) && !isHalfWidth(0xff21) && !isHalfWidth(0x410));
    CHECK(isFullAlnum(0xff10) && isFullAlnum(0xff21) && isFullAlnum(0xff5a) && !isFullAlnum(0xff20) && !isFullAlnum(u'A'));
    CHECK(isKanaOrKanji(0x3042) && isKanaOrKanji(0x30fc) == false && isKanaOrKanji(0x4e00) && isKanaOrKanji(0x410));
    CHECK(!isKanaOrKanji(0x3001) && !isKanaOrKanji(0xff21) && !isKanaOrKanji(u'a'));
}

void testReader() {
    TextReader in(u"ab$C(12)-7x");
    CHECK_EQ(in.at(), u'a');
    CHECK_EQ(in.at(3), u'C');
    CHECK_EQ(in.at(99), u'\0');
    CHECK_EQ(in.take(), u'a');
    CHECK_EQ(in.take(), u'b');
    CHECK_EQ(in.taken(1), u'b');
    CHECK_EQ(in.taken(2), u'a');
    CHECK_EQ(in.taken(3), u'\0');
    in.back();
    CHECK_EQ(in.at(), u'b');
    in.skip();
    CHECK(in.startsWith(u"$C") && !in.startsWith(u"$S"));
    CHECK(!in.accept(u"$S") && in.accept(u"$C("));
    CHECK_EQ(in.number(5), 12);
    CHECK_EQ(in.next(), u')');
    CHECK_EQ(in.number(5), -7);
    CHECK_EQ(in.number(5), 5);
    CHECK_EQ(in.next(), u'x');
    CHECK(in.atEnd());
    CHECK_EQ(in.next(), u'\0');
    in.seek(0);
    CHECK(in.find(u'('));
    CHECK_EQ(in.pos(), 4u);
    CHECK(!in.find(u"12x") && in.atEnd());
    CHECK_EQ(TextReader(u"ff80zz").hexNumber(), 0xff80u);
    CHECK_EQ(TextReader(u"2.5").real(), 2.5f);
}

std::u16string plain(int32_t v) { return numberText(v, NumberForm::kPlain); }

void testNumbers() {
    CHECK(plain(0) == u"0");
    CHECK(plain(-120) == u"-120");
    CHECK(plain(INT32_MIN) == u"-2147483648");
    CHECK(numberText(305, NumberForm::kFullWidth) == u"３０５");
    CHECK(numberText(305, NumberForm::kKanjiDigits) == u"三〇五");
    CHECK(numberText(305, NumberForm::kKanji) == u"三百五");
    CHECK(numberText(10, NumberForm::kKanji) == u"十");
    CHECK(numberText(12000, NumberForm::kKanji) == u"一万二千");
    CHECK(numberText(0, NumberForm::kKanji).empty());
}

void testFilling() {
    TextFill fill;
    fill.language = kTextEnglish;
    fill.variable = [](int n, int language) { return u"<" + plain(n) + u"," + plain(language) + u">"; };
    fill.value = [](std::u16string_view e) { return static_cast<int32_t>(e.size()) * 100; };
    CHECK(fillText(u"a$12b$(7)c$(7,2)d", fill) == u"a<12,1>b<7,1>c<7,2>d");
    CHECK(fillText(u"$v(a+b)$V(a)$v3(ab)", fill) == u"300１００二百");
    CHECK(fillText(u"$v((a)b)x", fill) == u"400x");
    CHECK(fillText(u"＊Ａ＊Ｃ", fill) == u"＊<1,0>Ａ＊Ｃ");
    CHECK(fillText(u"$S(3)a$n$[b$/c$]$$", fill) == u"$S(3)a$n$[b$/c$]$$");
    CHECK(fillText(u"@a@b", fill) == u"@a@b");
    CHECK(fillText(u"{a}", fill) == u"{a}");
    fill.nameColour = 0xff8000;
    CHECK(fillText(u"@a@b", fill) == u"@$C(255,128,0)a@$C[]b");
    fill.nameInBrackets = true;
    CHECK(fillText(u"@a@b", fill) == u"@【a】@$C[]b");
    CHECK(fillText(u"@a$db", fill) == u"@【a】$db");
    fill = {};
    CHECK(fillText(u"a$(1)b$v(1)", fill) == u"ab0");
    fill.rules = TextRules::cartagra();
    fill.language = kTextChinese;
    fill.variable = [](int, int language) { return plain(language); };
    fill.named = [](std::u16string_view name) { return name == u"who" ? u"me" : u""; };
    CHECK(fillText(u"{who}, {what}, ＊Ｂ", fill) == u"me, {what}, ＊2Ｂ");
    // LUNARiA.exe and AIR.exe: the name is the language's too, but nothing is looked up
    for (const TextRules& rules : {TextRules::lunaria(), TextRules::air()}) {
        fill.rules = rules;
        CHECK(fillText(u"{who}, {what}, ＊Ｂ", fill) == u"{who}, {what}, ＊2Ｂ");
    }
    CHECK_EQ(fillText(std::u16string(5000, u'a'), fill).size(), 4096u);
}

void testSplitting() {
    const auto pieces = splitText(u"@a@$C[ff0000]b$C1\r\n$[c$/d$]$n$dx$I0{MAX-10}$S(3,1)$?!$lang(e)$Z＃Ａ05\t$");
    using P = TextPiece;
    const struct { P::Kind kind; char16_t ch; size_t length; } want[] = {
        {P::kNameMark, u'@', 1}, {P::kCharacter, u'a', 1},  {P::kNameMark, u'@', 1}, {P::kTag, u'C', 10},
        {P::kCharacter, u'b', 1}, {P::kTag, u'C', 3},       {P::kLineBreak, 0, 2},   {P::kRuby, u'[', 2},
        {P::kCharacter, u'c', 1}, {P::kRuby, u'/', 2},      {P::kCharacter, u'd', 1}, {P::kRuby, u']', 2},
        {P::kLineBreak, 0, 2},    {P::kLineBreak, 0, 2},    {P::kCharacter, u'x', 1}, {P::kTag, u'I', 11},
        {P::kTag, u'S', 7},       {P::kCharacter, u'?', 2}, {P::kCharacter, u'!', 1}, {P::kTag, u'l', 8},
        {P::kUnknownTag, u'Z', 2}, {P::kIcon, 0, 4},        {P::kTab, 0, 1},          {P::kNothing, 0, 1},
    };
    size_t i = 0, end = 0;
    for (const P& p : pieces) {
        CHECK_EQ(p.begin, end);  // nothing is left out
        end = p.end;
        if (i < std::size(want)) {
            CHECK_EQ(p.kind, want[i].kind);
            if (want[i].ch) CHECK_EQ(p.ch, want[i].ch);
            if (want[i].length) CHECK_EQ(p.end - p.begin, want[i].length);
        }
        ++i;
    }
    CHECK_EQ(i, std::size(want));
}

void testFonts() {
    const Bytes file = fontFile(21);
    const TextFont font = TextFont::read(ByteSpan(file.data(), file.size()), 7);
    CHECK_EQ(font.id, 7);
    CHECK_EQ(font.size, 21);
    CHECK_EQ(font.advanceOf(u'a', 0), 10);
    CHECK_EQ(font.advanceOf(u'A', 0), 14);
    CHECK_EQ(font.advanceOf(0x3042, 0), 21);
    CHECK_EQ(font.advanceOf(0x9999, 0), 21);  // no such glyph
    CHECK_EQ(font.advanceOf(u' ', kTextJapanese), 9);
    CHECK_EQ(font.advanceOf(u' ', kTextEnglish), 5);
    CHECK_EQ(font.advanceOf(u' ', kTextEnglish, 8), 8);
    CHECK(throws([] { TextFont::read({}, 0); }));

    const TextFonts fonts = madeUpFonts();
    const auto size = [&](int wanted) { return fonts.find(0, wanted, 0x3042, kTextJapanese)->size; };
    CHECK_EQ(size(21), 21);
    CHECK_EQ(size(23), 21);
    CHECK_EQ(size(60), 24);
    CHECK_EQ(size(5), 24);  // none is small enough: the largest
    CHECK(TextFonts().find(0, 21, 0x3042, 0) == nullptr);

    TextFonts more = madeUpFonts();
    Bytes other = fontFile(21);
    more.add(TextFonts::kPatch, TextFont::read(ByteSpan(other.data(), other.size()), 100));
    CHECK_EQ(more.find(0, 21, 0x3042, 0)->id, 100);   // the patch first
    CHECK_EQ(more.find(0, 21, 0x9999, 0)->id, 21);    // if it has the character
    CHECK_EQ(more.find(0, 21, 0x3042, kTextChinese)->id, 21);

    CHECK_EQ(TextFonts::listOf("info21"), TextFonts::kMain);
    CHECK_EQ(TextFonts::listOf("INFO21V", true), TextFonts::kVertical);
    CHECK_EQ(TextFonts::listOf("patch_info21"), TextFonts::kPatch);
    CHECK_EQ(TextFonts::listOf("zc_info21"), TextFonts::kChinese);
    CHECK_EQ(TextFonts::listOf("zcpatch_info21"), TextFonts::kChinesePatch);
    CHECK_EQ(TextFonts::listOf("infosys21"), TextFonts::kLists);
    CHECK_EQ(TextFonts::listOf("info"), TextFonts::kLists);

    const Kerning older{}, newer{true, TextRules::cartagra()};
    CHECK_EQ(older(u'A', u'V', 24, kTextEnglish), 4);
    CHECK_EQ(older(u'A', u'V', 21, kTextEnglish), 0);  // not a size that is kerned
    CHECK_EQ(older(0x30fc, 0x30fc, 21, kTextJapanese), 0);
    CHECK_EQ(newer(0x2014, 0x2014, 24, kTextEnglish), 0);
    // a comma next to kana, as AIR.exe 0x140101330 and LUNARiA.exe 0x1400fd390 place it in size 24
    const Kerning air{false, TextRules::air()}, lunaria{true, TextRules::lunaria()};
    CHECK_EQ(air(0x306e, 0x3001, 24, kTextJapanese), 1);
    CHECK_EQ(air(0x3057, 0x3002, 24, kTextJapanese), 2);
    CHECK_EQ(lunaria(0x306e, 0x3001, 24, kTextJapanese), 0);
}

void testLayouts() {
    for (const Case& c : cases()) {
        TextFonts fonts = madeUpFonts();
        fonts.kern.wide = c.game == LucaGame::Cartagra || c.game == LucaGame::Lunaria;
        fonts.kern.rules = textRulesFor(c.game);
        TextLayout t(fonts, defaultsOf(c));
        prepare(t, c);
        int count = 0;
        for (size_t i = 0; i < c.texts.size(); ++i) count = t.layout(c.texts[i], i != 0);
        const int before = failures;
        CHECK_EQ(count, static_cast<int>(c.lines.size()));
        CHECK_EQ(count, t.lineCount);
        for (size_t i = 0; i < c.lines.size() && static_cast<int>(i) < count; ++i) {
            const TextLine& line = t.line(static_cast<int>(i));
            CHECK_EQ(line.y, c.lines[i].y);
            CHECK_EQ(line.width, c.lines[i].width);
            CHECK(lineText(t.glyphs(line), line.glyphs) == c.lines[i].glyphs);
        }
        if (t.separateName) CHECK(lineText(t.glyphs(t.nameLine), t.nameLine.glyphs) == u"あ0 い21");
        if (failures != before) std::printf("  in the case \"%s\"\n", c.what);
    }
}

// What a glyph carries besides its place, and a box that cannot hold anything.
void testGlyphs() {
    const TextFonts fonts = madeUpFonts();
    TextDefaults defaults;
    defaults.rules = TextRules::cartagra();
    TextLayout t(fonts, defaults);
    t.create(300, 2, 100, 0);
    t.baseSize = 21;
    t.language = kTextJapanese;
    CHECK_EQ(t.layout(u"あ$C[ff8000]い$C(1,2,3)う$C2え$C[]$L2お$L0$s(i)か"), 1);
    const TextGlyph* g = t.glyphs(t.line(0));
    CHECK_EQ(t.line(0).glyphs, 6);
    CHECK_EQ(g[0].colour, 0xffffffffu);
    CHECK_EQ(g[1].colour, 0xff0080ffu);  // red lies in the lowest byte
    CHECK_EQ(g[2].colour, 0xff030201u);
    CHECK_EQ(g[3].marks & TextGlyph::kPalette, 2);
    CHECK_EQ(g[4].underline, 2);
    CHECK_EQ(g[5].underline, 0);
    CHECK_EQ(g[4].style & TextGlyph::kItalic, 0);
    CHECK_EQ(g[5].style & TextGlyph::kItalic, TextGlyph::kItalic);
    CHECK_EQ(t.line(0).height, 21);
    CHECK_EQ(t.lineHeight(t.line(0)), 21);
    t.clear();
    CHECK_EQ(t.lineCount, 0);
    CHECK_EQ(t.layout(u"$[一$/か$]"), 1);
    CHECK_EQ(t.lineHeight(t.line(0)), 21);  // ruby stands in the room between the lines,
    t.line(0).rubyFull = true;
    CHECK_EQ(t.lineHeight(t.line(0)), 21 + defaults.rubyHeight);  // unless the owner wants it otherwise
}

// CARTAGRA.exe: the no-break space, a vertical font and a ruby font of the text's own.
void testOwnFonts() {
    const TextFonts fonts = madeUpFonts();
    TextDefaults defaults;
    defaults.rules = TextRules::cartagra();
    defaults.rubySize = 10;
    TextLayout t(fonts, defaults);
    t.create(400, 2, 100, 0);
    t.baseSize = 21;
    t.language = kTextJapanese;
    t.layout(u"あ\u00a0い");
    CHECK_EQ(t.glyphs(t.line(0))[1].width, 9);  // as wide as a space, 21 * 15 / 35
    TextLayout k(fonts);
    k.create(400, 2, 100, 0);
    k.baseSize = 21;
    k.language = kTextJapanese;
    k.layout(u"あ\u00a0い");
    CHECK_EQ(k.glyphs(k.line(0))[1].width, 21);  // Kanon.exe: a character no font has

    // widths come from the vertical font, in the sizes of the text's own one
    TextFont narrow = *fonts.find(0, 21, -1, kTextJapanese);
    for (int16_t& a : narrow.advance) a = static_cast<int16_t>(a * 2 / 3);
    t.clear();
    t.family = 1;
    t.font = fonts.find(0, 21, -1, kTextJapanese);
    t.verticalFont = &narrow;
    t.layout(u"あ$[一$/か$]");
    CHECK_EQ(t.glyphs(t.line(0))[0].width, 14);
    CHECK(t.line(0).font == t.font && t.line(0).verticalFont == &narrow && t.line(0).rubyFont == nullptr);
    const auto rubyWidth = [&] {
        for (int i = 0; i < t.line(0).glyphs; ++i)
            if (t.glyphs(t.line(0))[i].ruby != 0) return static_cast<int>(t.glyphs(t.line(0))[i].width);
        return -1;
    };
    CHECK_EQ(rubyWidth(), 21);  // without a ruby font the text's own one is asked, whatever its size
    t.clear();
    t.rubyFont = fonts.find(0, 10, -1, kTextJapanese);
    t.layout(u"あ$[一$/か$]");
    CHECK_EQ(rubyWidth(), 6);   // its width is the ruby size: the base's 14 * 10 / 21
    // a vertical font without a file, as the exe has when its name is in no pack: no character
    // is wide, and those keep the place an earlier text left in their cell
    const TextFont none;
    t.clear();
    t.verticalFont = &none;
    t.layout(u"あい");
    CHECK_EQ(t.glyphs(t.line(0))[0].width, 0);
    CHECK_EQ(t.glyphs(t.line(0))[1].width, 0);
}

void testAppearing() {
    const TextFonts fonts = madeUpFonts();
    TextLayout t(fonts);
    t.create(42, 4, 100, 2);
    t.baseSize = 21;
    t.language = kTextJapanese;
    CHECK_EQ(t.layout(u"あいうえおか"), 3);
    const auto alpha = [&](int line, int glyph) { return static_cast<int>(t.glyphs(t.line(line))[glyph].colour >> 24); };

    TextReveal r;                // setting 6: 48 sixteenths, three frames for a character
    r.start(t, 0, 3, 2, -1);     // two lines fit
    CHECK(r.running() && !r.waiting() && !r.done());
    CHECK_EQ(r.speed(), 48);
    CHECK_EQ(r.lineTime(), 6);
    CHECK_EQ(alpha(0, 0), 0);
    r.step(1);
    CHECK_EQ(alpha(0, 0), 5);    // 255 / 48
    r.step(1);
    CHECK_EQ(alpha(0, 0), 90);
    r.step(1);
    r.step(1);
    CHECK_EQ(alpha(0, 0), 255);
    CHECK_EQ(alpha(0, 1), 5);
    r.step(1);
    r.step(1);                   // six frames are over
    CHECK_EQ(alpha(0, 1), 255);
    CHECK_EQ(r.line(), 1);
    CHECK_EQ(alpha(1, 0), 0);
    CHECK(r.showAll());          // the player goes on: up to the pause at once
    CHECK_EQ(alpha(1, 1), 255);
    CHECK_EQ(alpha(2, 0), 0);
    CHECK(r.waiting() && !r.done());
    r.nextLine();
    CHECK(!r.waiting() && r.running());
    for (int i = 0; i < 6; ++i) r.step(1);
    CHECK_EQ(alpha(2, 1), 255);
    CHECK(r.done());

    r.start(t, 0, 3, -1, 0);     // at once
    CHECK(r.done());
    CHECK_EQ(alpha(2, 1), 255);
    r.language = kTextEnglish;
    r.start(t, 0, 3, -1, -1);
    CHECK_EQ(r.speed(), 31);     // letters are quicker
    CHECK(r.finish(true));
    CHECK_EQ(alpha(2, 1), 255);
    CHECK(r.done() && !r.finish(true));

    // a speed given for this text: in CARTAGRA.exe the line behind a pause keeps it, elsewhere the setting counts again
    r.language = kTextJapanese;
    for (const TextRules& rules : {TextRules::cartagra(), TextRules::air(), TextRules::lunaria(), TextRules::kanon()}) {
        r.rules = rules;
        r.start(t, 0, 3, 1, 16);
        CHECK_EQ(r.speed(), 16);
        CHECK(r.showAll() && r.waiting());
        r.nextLine();
        CHECK_EQ(r.speed(), rules.speedIsKept ? 16 : 48);
    }
}

}  // namespace

void textTests() {
    testCharacters();
    testReader();
    testNumbers();
    testFilling();
    testSplitting();
    testFonts();
    testLayouts();
    testGlyphs();
    testOwnFonts();
    testAppearing();
}

}  // namespace luca_tests
