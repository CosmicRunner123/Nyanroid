#include "nyan/luca/text_tags.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>

#include "nyan/common/sjis.hpp"
#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

namespace {

// The strings Kanon.exe 0x1400184e0 (classes, from 0x140489f78 on) and 0x140161b80 (line rules, 0x140489f98,
// 0x14048a000 and 0x14048cfb0 to 0x14048d030) fill their tables from, written as character codes.
struct Members {
    int8_t value;
    std::u16string_view chars;
};

constexpr Members kClasses[] = {
    {kCharSpace, u" \u3000"},
    {kCharMark, u"!?\u061f\u266a\uff01\uff1f"},
    {kCharTag, u"$"},
    {kCharOpen, u"(<\u2018\u201c\u3008\u300a\u300c\u300e\u3010\u3014\uff08\uff3b\uff5b"},
    {kCharClose, u")>\u2019\u201d\u3009\u300b\u300d\u300f\u3011\u3015\uff09\uff3d\uff5d"},
    {kCharDash, u"\u2015\u30fc\uff5e"},
    {kCharStop, u"\u3001\u3002\uff0c\uff0e"},
    {kCharSmallKana,
     u"\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087\u308e"
     u"\u30a1\u30a3\u30a5\u30a7\u30a9\u30c3\u30e3\u30e5\u30e7\u30ee\u30f5\u30f6"},
    {kCharMiddleDot, u"\u30fb\uff1a\uff1b"},
};

constexpr Members kLineStart[] = {
    {-1, u"$"},
    {1, u"\uff5e"},
    {2, u"\u30fc"},
    {3,
     u"\u3005\u3041\u3043\u3045\u3047\u3049\u3063\u3083\u3085\u3087"
     u"\u30a1\u30a3\u30a5\u30a7\u30a9\u30c3\u30e3\u30e5\u30e7"},
    {4, u"!?\u061f\u266a\uff01\uff1f"},
    {5,
     u")>]\u2019\u201d\u226b\u275c\u275e\u3009\u300b\u300d\u300f\u3011\u309b\u309c\uff09\uff5d"},
    {6, u",.\u3001\u3002\uff0c\uff0e"},
};

constexpr std::u16string_view kLineEnd =
    u"(<[\u2018\u201c\u226a\u275b\u275d\u3008\u300a\u300c\u300e\u3010\uff08\uff5b";

struct Tables {
    std::array<int8_t, 0x10000> cls{}, start{}, end{};

    Tables() {
        for (const Members& m : kClasses)
            for (char16_t c : m.chars) cls[c] = m.value;
        for (int c = 0xff10; c <= 0xff19; ++c) cls[c] = kCharFullDigit;
        for (int c = 0xff21; c <= 0xff3a; ++c) cls[c] = kCharFullLetter;
        for (int c = 0xff41; c <= 0xff5a; ++c) cls[c] = kCharFullLetter;
        for (const Members& m : kLineStart)
            for (char16_t c : m.chars) start[c] = m.value;
        for (char16_t c : kLineEnd) end[c] = 1;
    }
};

const Tables& tables() {
    static const Tables t;
    return t;
}

// The characters with a two-byte Shift-JIS code above 0x829A. The exe's table (0x1404e7db0) ends with lead byte 0xEA, so
// IBM's extra kanji are not in it; where a sign has two codes the later one counts, which puts nine mathematical signs
// into NEC's row 13; and four quotation marks have been given codes of their own (0x8492 to 0x8495).
constexpr std::u16string_view kMovedSigns = u"\u221a\u2220\u2229\u222a\u222b\u2235\u2252\u2261\u22a5\u275b\u275c\u275d\u275e";

struct KanaKanji {
    std::array<bool, 0x10000> has{};
    std::array<bool, 0x10000> full{};  // any code of two bytes

    KanaKanji() {
        std::string utf8, back;
        for (int c = 0x80; c < 0x10000; ++c) {
            if (c >= 0xd800 && c < 0xe000) continue;
            utf8.clear();
            if (c < 0x800) {
                utf8.push_back(static_cast<char>(0xc0 | (c >> 6)));
            } else {
                utf8.push_back(static_cast<char>(0xe0 | (c >> 12)));
                utf8.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3f)));
            }
            utf8.push_back(static_cast<char>(0x80 | (c & 0x3f)));
            back = utf8ToSjis(utf8);
            if (back.size() != 2) continue;
            const int code = (static_cast<uint8_t>(back[0]) << 8) | static_cast<uint8_t>(back[1]);
            has[static_cast<size_t>(c)] = code > 0x829a && code < 0xeb00;
            full[static_cast<size_t>(c)] = code < 0xeb00;
        }
        for (char16_t c : kMovedSigns) has[c] = full[c] = true;
        // The table of LITBUS_WIN32.exe has the signs of the old standard where Windows has others.
        for (char16_t c : {0x00a2, 0x00a3, 0x00ac, 0x2016, 0x2212}) full[c] = true;
        for (char16_t c : {0x2225, 0xff0d, 0xffe0, 0xffe1, 0xffe2}) full[c] = false;
    }
};

const KanaKanji& twoBytes() {
    static const auto set = std::make_unique<const KanaKanji>();
    return *set;
}

bool isDigit(char16_t c) { return c >= u'0' && c <= u'9'; }

}  // namespace

// Kanon.exe 0x140163710 (layout), 0x1401023a0 (kerning), 0x140173dc0 (names and values), 0x140249a30 (reveal).
TextRules TextRules::kanon() { return {}; }

// HarmoniaFHD.exe 0x14015fb10 (layout), 0x1400fe5e0 (kerning), 0x140170130 (names and values), 0x140240340 (reveal).
TextRules TextRules::harmonia() {
    TextRules r;
    r.commaIsStop = r.totalCountsKept = r.spaceInChineseToo = r.markNeedsHalfWidth = true;
    return r;
}

// CARTAGRA.exe 0x1401c1590 (layout), 0x14015b930 (kerning), 0x1401d2520 (names and values), 0x1402ace10 (reveal).
TextRules TextRules::cartagra() {
    TextRules r;
    r.noBreakSpace = r.commaPairs = r.laterPairs = r.size47 = r.emDashUnkerned = r.quotesUnkerned = true;
    r.noteIsMark = false;
    r.emDashJoins = r.noBreakSpaceGives = r.plainQuotesNest = r.quoteOnlyAtStart = r.quoteInFullScreen = r.quoteOnlyFirst = true;
    r.quoteClosesOnOutput = true;
    r.loneCommaGives = r.emptyLineIsReused = r.noSpaceOnNewLine = r.stopsWidenAgain = r.spaceAfterBreakDropped = true;
    r.firstSpaceKept = r.roomBeforeQuestion = r.noSpaceBeforeStar = r.afterMarkGives = r.endMarkByFont = true;
    r.goesOnAtPlacedEnd = r.lineLanguageAtStart = r.overWithIndent = r.placedStays = r.vertical = r.firstBracketKept = true;
    r.tabDigitAlone = r.tabSmallMinus = r.dashTagWraps = r.namesByLanguage = r.namedTexts = true;
    r.speedIsKept = r.crushInTextLanguage = true;
    return r;
}

// planetarian_SnowGlobe.exe 0x14016ce30 (layout), 0x140107010 (kerning), 0x14017e8d0 (names and values), 0x140253630 (reveal).
TextRules TextRules::snowGlobe() {
    TextRules r = cartagra();
    r.fiveLanguages = r.noteIsMark = true;
    r.size47 = r.quotesUnkerned = r.vertical = false;
    return r;
}

// KOUSAI_TOSHI.exe 0x1401a0490 (layout), 0x140139230 (kerning), 0x1401b26c0 (names and values), 0x140285250 (reveal).
TextRules TextRules::kousaiToshi() {
    TextRules r = cartagra();
    r.ownKana = r.ownBrackets = r.lastGlyphCounts = r.firstDashCounts = r.minusInAlign = r.spreadsToOwnRoom = true;
    r.vertical = false;
    return r;
}

// LUNARiA.exe 0x14015f120 (layout), 0x1400fd390 (kerning), 0x14016fd00 (names and values), 0x140240990 (reveal).
TextRules TextRules::lunaria() {
    TextRules r;
    r.noBreakSpace = r.noBreakSpaceGives = r.firstSpaceKept = r.endMarkByFont = r.lineLanguageAtStart = true;
    r.dashTagWraps = r.quoteOnlyAtStart = r.spaceTagNoBreak = r.afterMarkGives = r.firstBracketKept = true;
    r.namesByLanguage = true;
    return r;
}

// AIR.exe 0x140164be0 (layout), 0x140101330 (kerning), 0x140174a10 (names and values), 0x1402496d0 (reveal).
TextRules TextRules::air() {
    TextRules r = lunaria();
    r.commaPairs = true;
    return r;
}

// Data: U+00A0 and U+266A stand in its character strings (0x1406e5340 on), and its size list for wide screens has no 47
// (0x1407fe680). Sizes of its functions: the one for kana pairs has CARTAGRA.exe's exact length, that for Latin pairs lies
// between AIR.exe's and CARTAGRA.exe's, the layout has CARTAGRA.exe's stack frame, and the kerning is too short for
// vertical text; the one that lets a text appear (0x140294da0) has Kanon.exe's 1621 bytes, without CARTAGRA.exe's further fields.
// guess: everything else is as in CARTAGRA.exe (not checked in SummerPocketsRB.exe).
TextRules TextRules::summerPockets() {
    TextRules r = cartagra();
    r.noteIsMark = true;
    r.size47 = r.vertical = r.speedIsKept = false;
    return r;
}

// Data: its character strings (0x140412c78 on) are Kanon.exe's, without U+00A0. Its functions for kerning and Latin pairs
// have Kanon.exe's lengths; those for kana pairs (5902 bytes) and for the layout (46301) are shorter than in any readable exe, so it
// may lack something all of them have.
// guess: everything else is as in Kanon.exe (not checked in LOOPERS.exe).
TextRules TextRules::loopers() { return kanon(); }

// LITBUS_WIN32.exe 0x475630 (layout), 0x44b2b0 (kerning), 0x474d30 (names and values), 0x4d3680 (reveal).
TextRules TextRules::littleBusters() {
    TextRules r;
    r.early = true;
    return r;
}

TextRules textRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::LittleBusters: return TextRules::littleBusters();
        case LucaGame::KousaiToshi: return TextRules::kousaiToshi();
        case LucaGame::Cartagra: return TextRules::cartagra();
        case LucaGame::Lunaria: return TextRules::lunaria();
        case LucaGame::SnowGlobe: return TextRules::snowGlobe();
        case LucaGame::Air: return TextRules::air();
        case LucaGame::SummerPocketsRB: return TextRules::summerPockets();
        case LucaGame::Loopers: return TextRules::loopers();
        case LucaGame::Harmonia: return TextRules::harmonia();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return TextRules::kanon();
}

int charClass(char32_t c, const TextRules& rules) {
    if (c == 0xa0 && rules.noBreakSpace) return kCharSpace;
    if (c == 0x266a && !rules.noteIsMark) return kCharOther;
    return c < 0x10000 ? tables().cls[c] : 0;
}
int lineStartLevel(char32_t c, const TextRules& rules) {
    if (c == 0xa0 && rules.noBreakSpace) return 5;
    if (c == 0x301f && rules.ownKana) return 5;  // KOUSAI_TOSHI.exe 0x14019df40
    return c < 0x10000 ? tables().start[c] : 0;
}
int lineEndLevel(char32_t c, const TextRules& rules) {
    if (c == 0x301d && rules.ownKana) return 1;  // KOUSAI_TOSHI.exe 0x14019df40
    return c < 0x10000 ? tables().end[c] : 0;
}

// Kanon.exe 0x14008cf40 builds the table from the Shift-JIS table and a list for Latin-1 (0x14048a3b0).
bool isHalfWidth(char32_t c) {
    if (c < 0x80) return c != 0 && c != 0x7f;
    if (c < 0x100) return c >= 0xc0 && c != 0xd7 && c != 0xd8 && c != 0xde && c != 0xdf && c != 0xf7 && c != 0xf8 && c != 0xfe;
    return c == 0x152 || c == 0x153 || c == 0xfe63 || (c >= 0xff61 && c <= 0xff9f);
}

bool isFullAlnum(char32_t c) {
    return (c >= 0xff21 && c <= 0xff3a) || (c >= 0xff41 && c <= 0xff5a) || (c >= 0xff10 && c <= 0xff19);
}

bool isKanaOrKanji(char32_t c) {
    return c < 0x10000 && twoBytes().has[c];
}

bool isFullWidthEarly(char32_t c) { return c < 0x10000 && twoBytes().full[c]; }

// --- the reader ---

char16_t TextReader::next() {
    const char16_t c = at();
    if (c) ++pos_;
    return c;
}

char16_t TextReader::take() {
    undo_.push_back(static_cast<uint16_t>(pos_));
    return next();
}

void TextReader::takeKnown() {
    undo_.push_back(static_cast<uint16_t>(pos_));
    ++pos_;
}

char16_t TextReader::takeAny() {
    const char16_t c = at();
    takeKnown();
    return c;
}

void TextReader::skip() {
    if (at()) ++pos_;
}

void TextReader::back() {
    if (undo_.empty()) return;
    pos_ = undo_.back();
    undo_.pop_back();
}

char16_t TextReader::taken(int n) const {
    if (n == 0) return at();
    if (n < 0 || static_cast<size_t>(n) > undo_.size()) return 0;
    const size_t p = undo_[undo_.size() - static_cast<size_t>(n)];
    return p < text_.size() ? text_[p] : u'\0';
}

bool TextReader::startsWith(std::u16string_view s) const {
    for (size_t i = 0; i < s.size(); ++i)
        if (at(i) != s[i]) return false;
    return !s.empty();
}

bool TextReader::accept(std::u16string_view s) {
    if (!startsWith(s)) return false;
    pos_ += s.size();
    return true;
}

bool TextReader::find(char16_t c) {
    while (at()) {
        if (at() == c) return true;
        ++pos_;
    }
    return false;
}

// The exe looks for "$]" only, and does not look back: after a first character that does not go on as wanted, it starts
// again behind the second one, so "$$]" is not found.
bool TextReader::find(std::u16string_view s) {
    size_t start = pos_, p = pos_, k = 0;
    while (p < text_.size() && text_[p]) {
        if (text_[p] == s[k]) {
            if (++k == s.size()) {
                pos_ = start;
                return true;
            }
            ++p;
        } else {
            start = ++p;
            k = 0;
        }
        pos_ = p;
    }
    return false;
}

int TextReader::number(int none) {
    int sign = 1;
    if (at() == u'-') sign = -1;
    if (at() == u'-' || at() == u'+') ++pos_;
    if (!isDigit(at())) return none;
    uint32_t v = 0;
    while (isDigit(at())) v = v * 10 + (next() - u'0');
    return static_cast<int>(v * static_cast<uint32_t>(sign));
}

uint32_t TextReader::hexNumber() {
    uint32_t sign = 1, v = 0;
    if (at() == u'-') sign = 0xffffffff;
    if (at() == u'-' || at() == u'+') ++pos_;
    for (;; ++pos_) {
        const char16_t c = at();
        if (isDigit(c)) v = v * 16 + (c - u'0');
        else if (c >= u'A' && c <= u'F') v = v * 16 + (c - u'A' + 10);
        else if (c >= u'a' && c <= u'f') v = v * 16 + (c - u'a' + 10);
        else return v * sign;
    }
}

float TextReader::real() {
    float sign = 1.0f, v = 0.0f, place = 0.0f;
    if (at() == u'-') {
        sign = -1.0f;
        ++pos_;
    }
    for (;; ++pos_) {
        const char16_t c = at();
        if (place == 0.0f) {
            if (isDigit(c)) v = static_cast<float>(c - u'0') + v * 10.0f;
            else if (c == u'.') place = 10.0f;
            else break;
        } else {
            if (!isDigit(c)) break;
            v += static_cast<float>(c - u'0') / place;
            place *= 10.0f;
        }
    }
    return sign * v;
}

// --- numbers ---

namespace {

// The signs at Kanon.exe 0x1404843cc to 0x1404843dc and the digits of 0x1400305c0.
constexpr std::u16string_view kKanjiDigit = u"\u3007\u4e00\u4e8c\u4e09\u56db\u4e94\u516d\u4e03\u516b\u4e5d";

std::u16string decimal(int32_t value) {
    const std::string s = std::to_string(value);
    return std::u16string(s.begin(), s.end());
}

std::u16string kanjiDigits(int32_t value) {
    std::u16string s = decimal(value);
    for (char16_t& c : s)
        if (isDigit(c)) c = kKanjiDigit[static_cast<size_t>(c - u'0')];
    return s;
}

// Kanon.exe 0x140030970: up to four digits; a 1 in front of a sign is not written.
void addKanjiGroup(std::u16string& to, int32_t value) {
    constexpr std::pair<int32_t, char16_t> kUnits[] = {{1000, 0x5343}, {100, 0x767e}, {10, 0x5341}};
    for (const auto& [unit, sign] : kUnits) {
        if (value < unit) continue;
        if (value >= 2 * unit) to += kanjiDigits(value / unit);
        to += sign;
        value %= unit;
    }
    if (value != 0) to += kanjiDigits(value);
}

}  // namespace

std::u16string numberText(int32_t value, NumberForm form) {
    switch (form) {
        case NumberForm::kFullWidth: {  // 0x14002fea0
            std::u16string s = decimal(value);
            for (char16_t& c : s) c = static_cast<char16_t>(c + 0xfee0);
            return s;
        }
        case NumberForm::kKanjiDigits: return kanjiDigits(value);  // 0x1400305c0
        case NumberForm::kKanji: {  // 0x1400313d0
            std::u16string s;
            if (value > 99999999) {
                addKanjiGroup(s, value / 100000000);
                s += u'\u5104';
                value %= 100000000;
            }
            if (value > 9999) {
                addKanjiGroup(s, value / 10000);
                s += u'\u4e07';
                value %= 10000;
            }
            if (value != 0) addKanjiGroup(s, value);
            return s;
        }
        case NumberForm::kPlain: break;
    }
    return decimal(value);  // 0x14002f890
}

// --- filling in ---

std::u16string fillText(std::u16string_view text, const TextFill& fill) {
    if (fill.rules.early) return fillTextEarly(text, fill);
    constexpr size_t kRoom = 4096;
    std::u16string out;
    size_t pos = 0, kept = 0;  // kept: from here on nothing has been copied yet
    bool inName = false;

    const auto add = [&](std::u16string_view s) { out.append(s.substr(0, std::min(s.size(), kRoom - out.size()))); };
    const auto flush = [&] {
        add(text.substr(kept, pos - kept));
        kept = pos;
    };
    const auto digit = [&] { return pos < text.size() && isDigit(text[pos]); };
    const auto number = [&](char16_t first) {
        uint32_t n = static_cast<uint32_t>(first - u'0');
        while (digit()) n = n * 10 + static_cast<uint32_t>(text[pos++] - u'0');
        return static_cast<int>(n);
    };
    const auto variable = [&](int n, int language) {
        kept = pos;
        if (fill.variable) add(fill.variable(n, language));
    };

    while (pos < text.size()) {
        const char16_t c = text[pos];
        if (c == u'@') {
            flush();
            kept = ++pos;
            if (!inName) {
                if (fill.nameInBrackets) {
                    add(u"@\u3010");
                } else {
                    add(u"@");
                    if (fill.nameColour != 0) {
                        add(u"$C(");
                        add(decimal(static_cast<int32_t>((fill.nameColour >> 16) & 0xff)));
                        add(u",");
                        add(decimal(static_cast<int32_t>((fill.nameColour >> 8) & 0xff)));
                        add(u",");
                        add(decimal(static_cast<int32_t>(fill.nameColour & 0xff)));
                        add(u")");
                    }
                }
            } else {
                if (fill.nameInBrackets) add(u"\u3011");
                add(u"@");
                if (fill.nameColour != 0) add(u"$C[]");
            }
            inName = !inName;
            continue;
        }
        if (c == 0xff0a) {
            flush();
            ++pos;
            if (pos < text.size() && (text[pos] == 0xff21 || text[pos] == 0xff22)) {
                flush();
                variable(text[pos] - 0xff20, fill.rules.namesByLanguage ? fill.language : 0);  // the letter stays in the text
            }
            continue;
        }
        if (c == u'{' && fill.rules.namedTexts) {
            flush();
            const size_t begin = ++pos;
            const size_t end = std::min(text.find(u'}', begin), text.size());
            const std::u16string found = fill.named ? fill.named(text.substr(begin, end - begin)) : std::u16string();
            if (!found.empty()) {
                add(found);
                kept = pos = std::min(end + 1, text.size());
            }
            continue;
        }
        if (c != u'$') {
            ++pos;
            continue;
        }

        flush();
        ++pos;
        if (pos >= text.size()) break;
        const char16_t tag = text[pos++];
        if (tag == u'(') {
            if (pos >= text.size()) break;
            const char16_t first = text[pos++];
            if (!isDigit(first)) continue;  // stays as it is, and that character is passed over
            const int n = number(first);
            int language = fill.language;
            if (pos < text.size() && text[pos] == u',') {
                ++pos;
                if (pos < text.size()) {
                    const char16_t l = text[pos++];
                    if (isDigit(l)) language = l - u'0';
                }
            }
            while (pos < text.size() && text[pos++] != u')') {}
            variable(n, language);
        } else if (isDigit(tag)) {
            const int n = number(tag);
            variable(n, fill.language);
        } else if (tag == u'd') {
            kept = pos;
            if (inName && fill.nameInBrackets) add(u"\u3011");
            add(u"$d");
            inName = false;
        } else if (tag == u'V' || tag == u'v') {
            int form = tag == u'V' ? 1 : 0;
            if (digit()) form = text[pos++] - u'0';
            int32_t value = 0;
            if (pos < text.size() && text[pos] == u'(') {
                const size_t begin = ++pos;
                for (int depth = 1; pos < text.size(); ++pos) {
                    if (text[pos] == u'(') ++depth;
                    if (text[pos] == u')' && --depth == 0) break;
                }
                if (fill.value) value = fill.value(text.substr(begin, pos - begin));
                if (pos < text.size()) ++pos;
            }
            kept = pos;
            if (form <= 3) add(numberText(value, static_cast<NumberForm>(form)));
        }
    }
    flush();
    return out;
}

// --- taking a string apart ---

// The arguments are read by the same calls as in text_layout.cpp's tag().
std::vector<TextPiece> splitText(std::u16string_view text) {
    TextReader in(text);
    std::vector<TextPiece> out;
    const auto bracketNumber = [&] {
        if (in.at() != u'(') {
            in.number(0);
            return;
        }
        in.skip();
        in.number(0);
        in.find(u')');
        in.skip();
    };
    const auto digits = [&] {
        while (isDigit(in.at())) in.next();
    };
    // $S's arguments
    const auto size = [&] {
        if (in.at() == u'U' || in.at() == u'M' || in.at() == u'D') in.next();
        const bool bracket = in.at() == u'(';
        if (bracket) {
            in.skip();
            in.number(0);
        } else if (isDigit(in.at())) {
            for (int i = 0; i < 3; ++i) in.next();
        }
        if (in.accept(u",")) {
            digits();
            if (in.accept(u",")) {
                in.accept(u"-");
                digits();
                if (in.accept(u",")) digits();
            }
        }
        if (bracket) {
            in.find(u')');
            in.skip();
        }
    };
    // $A's
    const auto align = [&] {
        const bool bracket = in.accept(u"(");
        if (isDigit(in.at())) {
            in.next();
            if (in.accept(u",") && isDigit(in.at())) {
                in.next();
                if (in.accept(u",") && isDigit(in.at())) in.number(0);
            }
        }
        if (bracket) in.accept(u")");
    };

    while (!in.atEnd()) {
        TextPiece piece;
        piece.begin = in.pos();
        piece.ch = in.next();
        const auto character = [&](char16_t c) {
            piece.kind = TextPiece::kCharacter;
            piece.ch = c;
        };
        // U+FF03 can begin an icon, behind a "$" as well
        const auto icon = [&] {
            if (piece.ch != 0xff03) return;
            piece.kind = TextPiece::kNothing;
            if (in.at() < 0xff21 || in.at() > 0xff23) return;
            piece.kind = TextPiece::kIcon;
            piece.sheet = static_cast<int8_t>(in.next() - 0xff21);
            int n = 0;
            for (int i = 0; i < 2; ++i) n = n * 10 + in.next() - 0xff10;
            piece.number = static_cast<int16_t>(n);
        };
        switch (piece.ch) {
            case u'\r':
            case u'\n':
                piece.kind = TextPiece::kLineBreak;
                in.accept(piece.ch == u'\r' ? u"\n" : u"\r");
                break;
            case u'\t': piece.kind = TextPiece::kTab; break;
            case u'@': piece.kind = TextPiece::kNameMark; break;
            case u'$':
                piece.kind = TextPiece::kTag;
                piece.ch = in.next();
                switch (piece.ch) {
                    case 0: piece.kind = TextPiece::kNothing; break;
                    case u'I':
                        if (in.startsWith(u"0{") || in.startsWith(u"1{") || in.at() == u'2') in.skip();
                        if (in.accept(u"{")) {
                            in.find(u'}');
                            in.skip();
                        }
                        break;
                    case u'C':
                        if (in.accept(u"(")) {
                            in.find(u')');
                            in.skip();
                        } else if (in.accept(u"[")) {
                            in.find(u']');
                            in.skip();
                        } else if (isDigit(in.at())) {
                            in.next();
                        }
                        break;
                    case u'S': size(); break;
                    case u'A': align(); break;
                    case u't': case u'b': case u'w': break;
                    case u'e':
                        if (in.accept(u"(")) {
                            in.find(u')');
                            in.skip();
                        }
                        character(0x2015);
                        break;
                    case u'n': case u'd': piece.kind = TextPiece::kLineBreak; break;
                    case u'T': case u'j': in.next(); break;
                    case u'W': {
                        const bool bracket = in.accept(u"(");
                        if (in.at() == u'c' || in.at() == u'C') in.skip();
                        in.real();
                        if (bracket) {
                            in.find(u')');
                            in.skip();
                        }
                        break;
                    }
                    case u'?': case u'!': case 0xff1f: case 0xff01: case u' ': case 0x30fb:
                        character(piece.ch);
                        break;
                    case u'K': case u'<': bracketNumber(); break;
                    case u'>':
                        bracketNumber();
                        if (in.accept(u" ")) character(u' ');
                        break;
                    case u'L': in.number(0); break;
                    case u'l':
                        if (in.accept(u"ang(") && in.next() != u')') {
                            in.find(u')');
                            in.skip();
                        }
                        break;
                    case u's':
                        if (in.accept(u"(")) {
                            in.find(u')');
                            in.skip();
                        }
                        break;
                    case u'[': case u'/': case u']': piece.kind = TextPiece::kRuby; break;
                    default:
                        piece.kind = TextPiece::kUnknownTag;
                        icon();
                }
                break;
            default: icon();
        }
        piece.end = in.pos();
        out.push_back(piece);
    }
    return out;
}

}  // namespace nyan::luca
