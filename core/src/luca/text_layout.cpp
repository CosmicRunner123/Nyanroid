#include "nyan/luca/text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

#include "nyan/common/error.hpp"
#include "nyan/luca/font_info.hpp"

namespace nyan::luca {

namespace {

// Cyrillic letters are treated like Latin ones wherever the code asks for a half-width character.
bool isCyrillic(char32_t c) { return c - 0x410u < 0x42u; }

// The marks behind which a space may grow more than elsewhere: ! , . : ; ?
bool isWesternStop(char16_t c) { return c < 0x40 && ((0x8c00500200000000ull >> c) & 1) != 0; }

constexpr char16_t kDash = 0x2015, kEmDash = 0x2014, kTwoDots = 0x2025, kThreeDots = 0x2026;
constexpr char16_t kSpace = 0x20, kWideSpace = 0x3000;

}  // namespace

// --- fonts ---

TextFont TextFont::read(ByteSpan info, int id, FontInfo::Form form) {
    const FontInfo file(info, form);
    TextFont font;
    font.early = form == FontInfo::Form::Early;
    font.sixteenths = form == FontInfo::Form::Sixteenths;
    font.id = id;
    font.size = file.size();
    font.cell = file.cell();
    font.columns = file.columns();
    if (font.size < 1) fail("Font info: the size is 0");
    font.glyphs.resize(0x10000);
    for (size_t c = 0; c < font.glyphs.size(); ++c) font.glyphs[c] = file.glyphIndex(static_cast<char16_t>(c));
    const size_t n = file.glyphCount();
    font.bearing.resize(n);
    font.advance.resize(n);
    font.shift.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const FontGlyph& glyph = file.glyph(static_cast<uint16_t>(i));
        font.bearing[i] = glyph.bearing;
        font.advance[i] = glyph.advance;
        font.shift[i] = glyph.shift;
    }
    return font;
}

int TextFont::advanceOf(char32_t ch, int language, int space) const {
    if (ch == U' ') {
        if (space != 0) return space;
        if (early) return size / 2;  // LITBUS_WIN32.exe 0x4477f0
        return (language & ~2) != 0 ? size * 9 / 0x21 : size * 0xf / 0x23;
    }
    return advanceOfGlyph(ch < glyphs.size() ? glyphs[ch] : 0);
}

namespace {

struct PairException {
    uint8_t left, right;
    float value;
};

#include "text_kerning.inc"

constexpr int kKana = 0x3041, kKanaCount = 0xb4;

float pairValue(char letter) {
    for (size_t i = 0; i < std::size(kPairValues); ++i)
        if (kPairLetters[i] == letter) return kPairValues[i];
    return 0.0f;
}

template <size_t N>
bool findPair(const PairException (&list)[N], int left, int right, float& value) {
    for (const PairException& e : list)
        if (e.left == left && e.right == right) {
            value = e.value;
            return true;
        }
    return false;
}

// The place of a character in the exes' table of Latin pairs (Kanon.exe 0x1406340c0); 0 = not in it. Letters with
// accents are kerned like those without, full-width letters like the narrow ones (but not full-width digits).
int latinIndex(char32_t c) {
    static constexpr char kAccents[] =  // U+00C0..U+00FF
        "AAAAAA.CEEEEIIIIDNOOOOO..UUUUY..aaaaaa.ceeeeiii.dnooooo..uuuuy.y";
    switch (c) {
        case 0x00c6: return 0x6d;
        case 0x00d7: return 0x6f;
        case 0x00e6: return 0x7d;
        case 0x00ef: return 0x8c;
        case 0x0152: return 0x6c;
        case 0x0153: return 0x7c;
        case 0x275b: return 0x8a;
        case 0x275c: return 0x8b;
        case 0xfe63: return 0x70;
        case 0xff65: return 0x6a;
        default: break;
    }
    if (c >= 0xff21 && c <= 0xff3a) c = c - 0xff21 + U'A';
    if (c >= 0xff41 && c <= 0xff5a) c = c - 0xff41 + U'a';
    if (c >= 0xff10 && c <= 0xff19) return static_cast<int>(c - 0xff10 + 0x80);
    if (c >= 0xc0 && c <= 0xff) c = kAccents[c - 0xc0] == '.' ? 0 : static_cast<char32_t>(kAccents[c - 0xc0]);
    if (c < 0x21 || c > 0x7f) return 0;
    static constexpr std::u32string_view kNone = U"\"#$&(*<=>?@[\\]^_`{|}~";
    return kNone.find(c) != std::u32string_view::npos ? 0 : static_cast<int>(c - 0x20);
}

// Kanon.exe 0x1400efa90, CARTAGRA.exe 0x140146e70 keep the pixels for these sizes only; there is no kerning at others.
// Lists, narrow and wide: Kanon.exe 0x140573b40 and 0x140573bd0; LUNARiA.exe 0x1405755c0, 0x140575650; AIR.exe 0x14056d820,
// 0x14056d8b0; SummerPocketsRB.exe 0x1407fe5f0, 0x1407fe680; LOOPERS.exe 0x1406f4820, 0x1406f48b0: all the same.
// CARTAGRA.exe 0x1405a15b0 and 0x1405a1640 have 47 besides.
bool kernedSize(int size, bool wide, bool with47) {
    static constexpr uint8_t kSizes[] = {11, 12, 14, 15, 16, 18, 19, 20, 22, 24, 25, 26, 27, 28, 29, 30, 31,
                                         32, 33, 34, 35, 36, 37, 38, 40, 42, 44, 46, 48, 52, 56, 60, 64, 72};
    static constexpr uint8_t kWideSizes[] = {11, 12, 16, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36,
                                             37, 38, 40, 41, 42, 44, 46, 48, 49, 50, 52, 56, 57, 60, 64, 72};
    if (size == 47) return with47;
    if (wide) return std::find(std::begin(kWideSizes), std::end(kWideSizes), size) != std::end(kWideSizes);
    return std::find(std::begin(kSizes), std::end(kSizes), size) != std::end(kSizes);
}

int roundAway(float v) {
    return static_cast<int8_t>(static_cast<int>(v > 0.0f ? v + 0.5f : v < 0.0f ? v - 0.5f : v));
}

int latinPair(int left, int right, int size, bool wide, const TextRules& rules) {
    // Each exe has one of the lists here whatever the screen's width is: that of the width its game is made for.
    if (!kernedSize(size, wide, rules.size47)) return 0;
    const auto place = [](int index) {
        const uint8_t* at = std::find(std::begin(kLatinIndex), std::end(kLatinIndex), index);
        return static_cast<size_t>(at - std::begin(kLatinIndex));
    };
    const size_t l = place(left), r = place(right);
    if (l >= std::size(kLatinIndex) || r >= std::size(kLatinIndex)) return 0;
    float value = pairValue(kLatinPairs[kLatinRow[l]][r]);
    if (size == 33) findPair(kLatin33, left, right, value);
    if (size == 34) findPair(kLatin34, left, right, value);
    if (rules.laterPairs) findPair(kLatinNew, left, right, value);
    if (rules.ownKana) findPair(kLatinKousai, left, right, value);
    return roundAway(static_cast<float>(size) * value / 36.0f);
}

// A pair with a value never loses all of it by rounding.
int kanaPair(int left, int right, int size, bool wide, const TextRules& rules) {
    // The exes' table has 96 sizes to a pair. Other sizes below 256 read on in the pairs behind it, and those below 1 (a
    // size tag cut short makes them) in the pairs before it.
    const int count = rules.commaPairs ? kKanaCount + 2 : kKanaCount;
    if (size > 0xff) return 0;
    if (size < 1 || size > 0x60) {
        const int pairs = size < 1 ? -((0x60 - size) / 0x60) : (size - 1) / 0x60;
        const int at = left * count + right + pairs;
        if (at < 0 || at >= count * count) return 0;
        size -= pairs * 0x60;
        left = at / count;
        right = at % count;
    }
    if (!kernedSize(size, wide, rules.size47)) return 0;
    float value = 0.0f;
    if (rules.ownKana) {
        value = kKousaiValues[std::string_view(kKousaiLetters).find(kKousaiPairs[kKousaiRow[left]][right])];
    } else {
        value = pairValue(kKanaPairs[kKanaRow[left]][right]);
        if (size == 15) findPair(kKana15, left, right, value);
        if (rules.laterPairs) findPair(kKanaNew, left, right, value);
    }
    const int pixels = roundAway(static_cast<float>(size) * value / 35.0f);
    if (pixels != 0 || value == 0.0f) return pixels;
    return value > 0.0f ? 1 : -1;
}

}  // namespace

int Kerning::operator()(char32_t left, char32_t right, int size, int language, bool vertical) const {
    if (rules.early) return earlyKerning(left, right, size);
    const auto kana = [&](char32_t c) {
        if (c - 0x3041u < 0xb4) return static_cast<int>(c) - kKana;
        return rules.commaPairs && c == 0x3001 ? kKanaCount : rules.commaPairs && c == 0x3002 ? kKanaCount + 1 : -1;
    };
    // CARTAGRA.exe: below each other only two kana move, and by the character below alone.
    if (vertical && right - 0x3064u < 2) return static_cast<int>(static_cast<float>(size * 2) / 42.0f + 0.45f);
    if (!vertical && kana(left) >= 0 && kana(right) >= 0) return kanaPair(kana(left), kana(right), size, wide, rules);

    constexpr char32_t kLongDash = 0x2015, kShortDash = 0xfe63;
    const auto latin = [&](char32_t l, char32_t r) {
        const int a = latinIndex(l), b = latinIndex(r);
        return a != 0 && b != 0 ? latinPair(a, b, size, wide, rules) : 0;
    };
    const double d = size;
    if (left == kLongDash && right != kLongDash) return static_cast<int>(0.5 - (d + d) / 35.0) + latin(kShortDash, right);
    if (right == kLongDash && left != kLongDash) return static_cast<int>(0.5 - d / 35.0) + latin(left, kShortDash);
    if (rules.emDashUnkerned && !vertical && left == 0x2014 && right == 0x2014) return 0;
    int more = 0;
    for (char32_t* c : {&left, &right})
        if (*c == 0x2013 || *c == 0x2014) {
            *c = kShortDash;
            more = vertical ? 0 : static_cast<int>(static_cast<float>(-size) / 35.0f - 0.5f);
        }
    if (vertical) language = kTextDefaultLanguage;
    if (language == kTextEnglish) {
        if (right == U'!') return static_cast<int>(d * (left == U'!' ? 3.0 : 1.0) / 35.0 + 0.5);
        if (left == U'!' && right == U'?') return static_cast<int>((d + d) / 35.0 + 0.5);
    }
    if (latinIndex(left) != 0 && latinIndex(right) != 0) return latin(left, right) + more;
    const auto letter = [](char32_t c) { return (c >= U'A' && c <= U'Z') || (c >= U'a' && c <= U'z'); };
    if (letter(left) && !letter(right) && right != U'-') return -1;
    if (language != rules.chinese()) return 0;

    if ((left == U'!' && right == U'?') || (left == 0x61f && right == U'!')) return static_cast<int>((d + d) / 35.0 + 0.5);
    const int l = charClass(left, rules), r = charClass(right, rules);
    if (l == kCharMark || right != U'!') {
        if (left == U'?' && !isHalfWidth(right) &&
            !(r == kCharMark || r == kCharOpen || r == kCharClose || r == kCharStop || r == kCharMiddleDot))
            return -static_cast<int>((d + d) / 35.0 + 0.5);
        if (l == kCharClose && right == 0xff1f) return static_cast<int>(d * 6.0 / 35.0 + 0.5);
        if (isHalfWidth(left) || !isHalfWidth(right) || left == 0x30fb) return 0;
        if (rules.quotesUnkerned && (left == 0x275d || left == 0x275b)) return 0;
    }
    return -static_cast<int>(d / 35.0 + 0.5);
}

TextFonts::List TextFonts::listOf(std::string_view entry, bool vertical) {
    const auto named = [&](std::string_view with) {
        for (size_t i = 0; i < with.size(); ++i)
            if (i >= entry.size() || (entry[i] >= 'A' && entry[i] <= 'Z' ? entry[i] + 32 : entry[i]) != with[i]) return false;
        return entry.size() > with.size() && entry[with.size()] >= '0' && entry[with.size()] <= '9';
    };
    if (named("info")) return vertical ? kVertical : kMain;
    if (named("patch_info")) return kPatch;
    if (named("zc_info")) return kChinese;
    return named("zcpatch_info") ? kChinesePatch : kLists;
}

// Kanon.exe 0x140103470 sorts the lists.
void TextFonts::add(List list, TextFont font) {
    std::vector<TextFont>& to = lists_[list];
    font.vertical = list == kVertical;
    to.insert(std::upper_bound(to.begin(), to.end(), font, [](const TextFont& a, const TextFont& b) { return a.size > b.size; }),
              std::move(font));
}

const TextFont* TextFonts::find(int family, int size, int ch, int lang) const {
    const TextFont* const font = look(family, size, ch, lang);
    if (font) font->wanted = true;
    return font;
}

const TextFont* TextFonts::look(int family, int size, int ch, int lang) const {
    if (lang == kTextDefaultLanguage) lang = language;
    if (kern.rules.early) {  // LITBUS_WIN32.exe 0x4454b0: that size or the first one
        const std::vector<TextFont>& list = lists_[kMain];
        for (const TextFont& f : list)
            if (f.size == size) return &f;
        return list.empty() ? nullptr : &list.front();
    }
    const auto has = [&](const TextFont& f) {
        const uint16_t c = static_cast<uint16_t>(ch);
        return c == u' ' || f.glyphs[c] != 0;
    };
    // The same size, else the next smaller one, else the largest.
    const auto nearest = [&](const std::vector<TextFont>& list) -> const TextFont* {
        for (const TextFont& f : list)
            if (f.size == size) return &f;
        for (const TextFont& f : list)
            if (f.size <= size) return &f;
        return list.empty() ? nullptr : &list.front();
    };
    const int written = kern.rules.asOfThree(lang);
    const bool chinese = written >= kTextChinese && (kern.rules.fiveLanguages || written == kTextChinese);
    const bool traditional = chinese && written != kTextChinese;  // planetarian_SnowGlobe.exe 0x1400f4d40
    if (family == 1 && !chinese && !lists_[kVertical].empty()) {
        const std::vector<TextFont>& list = lists_[kVertical];
        const TextFont* found = &list.front();
        for (const TextFont& f : list)
            if (f.size <= size) {
                found = &f;
                break;
            }
        if (ch < 1 || found->glyphs[static_cast<uint16_t>(ch)] != 0) return found;
    }
    for (const TextFont& f : lists_[traditional ? kTraditionalPatch : chinese ? kChinesePatch : kPatch])
        if (f.size == size && has(f)) return &f;
    if (chinese)
        if (const TextFont* f = nearest(lists_[traditional ? kTraditional : kChinese])) return f;
    return nearest(lists_[kMain]);
}

// --- one call of the layout ---

// Kanon.exe 0x140163710. The exe does all of it in one function of 50,000 bytes; here it is cut into steps that share
// this object. The order of the steps, and what is left as it was between them, is the exe's.
class TextLayoutRun {
public:
    TextLayoutRun(TextLayout& layout, std::u16string_view text, int more)
        : T(layout), rules(layout.defaults_.rules), in(text), text(text), more(more) {}
    int run();

private:
    // Where a step leads: on with the next step, back to the top of the loop, back to the check whether the character
    // fits, on to the tags, or out of the loop: because the string ended, or because the box is full.
    enum class Next { kGoOn, kLoop, kFitAgain, kTextEnd, kEnd };

    TextLayout& T;
    const TextRules rules;
    TextReader in;
    std::u16string_view text;
    int more;

    int entryLanguage = 0;
    int firstLine = 0;        // the line this call began on
    int start0 = 0;           // how many glyphs of that line are not to be moved any more
    int start1 = 0;           // how many it held
    int startAtEntry = 0;     // start0 before the first character was read
    std::vector<TextGlyph> rubyBase;
    int rubyInserted = 0;     // the ruby characters insertRuby() put before the base (of its last part)
    bool lineStart = false;   // nothing has been put on this line yet
    bool afterName = false;   // $d has just ended the name: an opening bracket follows
    int openIndex = 0;        // the opening bracket at the start of a line, + 1
    bool lineDone = false;    // something was written
    int height = 0;           // of the lines above
    int heightStart = 0;

    char16_t ch = 0, prev = 0, after = 0;  // the character, the one before it, the next one that is not a tag
    size_t charStart = 0;     // where ch was read
    int cls = 0;              // class of ch
    bool half = false;        // ch is a half-width or Cyrillic letter
    bool fullAlnum = false;   // ch is a full-width letter or digit
    int width = 0;            // of ch on the screen
    int16_t widthFound = 0;   // the same before marks were narrowed
    int need = 0;             // the room ch needs at the end of a line
    int crop = 0;             // columns to leave out at its left
    int spacing = 0;          // room after ch
    int lastSpacing = 0;
    int slack = 0;            // letter spacing that may stick out of the line

    bool charTaken = false;   // ch is a dash of $e, whose tag has been read (dashTagWraps)
    int taken = 0;            // characters this call has put into lines (for quoteOnlyFirst)
    int digitGroup = 0;       // vertical text of CARTAGRA.exe: 1 a digit (or mark) alone, 2 one of a group side by side

    bool wordMark = false;    // a tab marked the start of a word that stays together
    size_t wordMarkPos = 0;   // +0x2f0
    int wordMarkCount = 0;    // +0x2f8

    // --- helpers ---
    TextLine& cur() { return *T.current_; }
    bool breakNext() const { return in.at() == u'\r' || in.at() == u'\n' || in.startsWith(u"$d"); }
    TextGlyph& g(int n);
    const TextFont& fontFor(int size, int c, int language) const;
    const TextFont& crushFont() const {
        return fontFor(T.size, -1, rules.crushInTextLanguage ? T.language : kTextDefaultLanguage);
    }
    const TextFont& fontFor(int size, int c) const { return fontFor(size, c, T.language); }
    int written() const { return rules.asOfThree(T.language); }  // the language, for the rules of writing
    int classOf(char32_t c) const { return charClass(c, rules); }
    // Both Chinese languages of planetarian_SnowGlobe.exe; 3 alone is treated like neither where the others ask for 2.
    bool chineseText() const { return written() == kTextChinese || (rules.fiveLanguages && written() == 3); }
    bool isStopMark(char16_t c) const { return charClass(c) == kCharClose || (written() != 3 && charClass(c) == kCharStop); }
    // Dashes that are drawn as one line.
    bool isDash(char16_t c) const { return c == kDash || (rules.emDashJoins && c == kEmDash); }
    bool isSpace(char16_t c) const { return c == kSpace || (rules.noBreakSpaceGives && c == 0xa0); }
    // Kanon.exe 0x1400fac80, CARTAGRA.exe 0x140153a80. A text without a language has the game's spaces.
    int advanceOf(const TextFont& font, char32_t c) const {
        const int language = T.language == kTextDefaultLanguage ? T.fonts_->language : T.language;
        return font.advanceOf(rules.noBreakSpace && c == 0xa0 ? U' ' : c, rules.asOfThree(language));
    }
    int startLevel(char32_t c) const;   // 0x140175340
    int endLevel(char32_t c) const;     // 0x1401752e0
    void setGlyph(TextGlyph& to, char16_t c, int crop, int width, int family, int size, int spacing) const;
    static void setIcon(TextGlyph& to, char16_t index, int slot, const TextIcons& icons, int size, int spacing);
    void addSqueeze(char16_t c, int glyph, int amount, int fullWidth);
    bool isComma(char16_t c) const { return !rules.commaIsStop && (c == 0x3001 || c == 0xff0c); }
    void clearSqueeze();
    void squeeze(int amount, int allowance);
    void trimTail();
    void advancePool(int glyphs);
    bool rubyClosed() const;
    int room() const { return slack + T.limit + T.squeezeTotal_; }
    bool canSqueeze(int excess) const;
    void takeBack(bool withKern = true);

    void begin();
    Next top();
    int endLine(bool breakFollows);
    bool halveLast();
    void widenSpaces();
    void halveOpening(TextGlyph& glyph) const;
    Next newLine(int kept);
    Next fetch();
    void closeQuote();
    bool overflows(int limit) const;
    bool wordOverflows(int limit) const;
    void growWidth();
    Next firstCheck();
    Next fit();
    void takeWordBack();
    bool searchLow(Next& next);
    bool searchHigh(int level);
    Next breakAnywhere();
    void narrowMarks();
    void crushOpening();
    Next spacesAndLines();
    Next lineBreak(char16_t other);
    Next afterMark();
    int spaceAfterMark() const;
    void groupDigits();
    Next nameMark();
    Next tag();
    Next tabTag();
    void colourTag();
    void sizeTag();
    void alignTag();
    int spaceTagWidth() const { return T.size * 8 / 33; }
    int bracketNumber();
    Next output();
    void putIcon(char16_t index, int slot);
    Next iconTag();
    Next endRuby();
    bool rubyMark(int i) const;
    void spreadRuby(float x, float extra);
    int splitRubyBase(int& keep, int& end);
    int cutRuby(int end, int keep, int slash, bool perCharacter);
    void moveRubyX(int baseWidth);
    int insertRuby(int bases, int keep, int part, int cutAt, int cut, int baseWidth);
    void squeezeSpace(char16_t space);
    void finish(bool textEnd);
    int slotOf(int line) const;
    TextGlyph& glyphOf(const TextLine& line, int n);
    void measureLines();
    void placeLine(TextLine& line, int index, int above);
    void joinDashes(TextLine& line, int placed);
    void placeNameLine();
};

// A glyph of the current line by number. The pool has room behind the line for what may still be added; a number below
// the line's first glyph reaches into the line before, as in the exe.
TextGlyph& TextLayoutRun::g(int n) {
    static thread_local TextGlyph nothing;
    const int64_t i = static_cast<int64_t>(cur().first) + n;
    if (i < 0) return nothing = TextGlyph{};
    if (static_cast<size_t>(i) >= T.pool_.size()) fail("text line longer than its glyph store");
    return T.pool_[static_cast<size_t>(i)];
}

const TextFont& TextLayoutRun::fontFor(int size, int c, int language) const {
    const TextFont* f = T.font ? T.font : T.fonts_->find(T.family, size, c, language);
    if (!f) fail("no font for the text layout");
    return *f;
}

int TextLayoutRun::startLevel(char32_t c) const {
    if (T.wrapMode == 2) return 0;
    const int level = lineStartLevel(c, rules);
    return level < T.kinsoku ? 0 : level;
}

int TextLayoutRun::endLevel(char32_t c) const { return T.wrapMode == 2 ? 0 : lineEndLevel(c, rules); }

// Kanon.exe 0x14017b240.
void TextLayoutRun::setGlyph(TextGlyph& to, char16_t c, int cropBy, int w, int family, int size, int gap) const {
    const TextFont* f = T.font ? T.font : T.fonts_->find(family, size, c, T.language);
    if (!f) fail("no font for the text layout");
    to.ch = c;
    to.crop = static_cast<int8_t>(cropBy);
    to.width = static_cast<int16_t>(w);
    to.source = static_cast<int8_t>(family >= 1 ? -family : 0);
    to.size = static_cast<uint8_t>(size);
    to.spacing = static_cast<int8_t>(gap);
    // the size, unless that is negative; KOUSAI_TOSHI.exe 0x1401bc280 takes the cell of the font's picture without its rim
    to.height = static_cast<int16_t>((f->size / 2 + size * (f->sixteenths ? f->cell - 1 : f->size)) / f->size);
    to.srcWidth = static_cast<uint8_t>((f->size / 2 + static_cast<int16_t>(w) * f->size) / size);
    to.gap = 0;
    to.kern = 0;
    to.raise = 0;
    to.ruby = 0;
    to.underline = 0;
    to.style &= static_cast<uint8_t>(~TextGlyph::kItalic);
    to.marks = static_cast<uint8_t>(T.palette & TextGlyph::kPalette);
}

// Kanon.exe 0x14017b330. The crop and the source width stay as they were.
void TextLayoutRun::setIcon(TextGlyph& to, char16_t index, int slot, const TextIcons& icons, int size, int gap) {
    to.marks &= TextGlyph::kPalette;
    to.style &= static_cast<uint8_t>(~TextGlyph::kItalic);
    to.ch = index;
    to.source = static_cast<int8_t>(slot + 1);
    to.height = static_cast<int16_t>(size);
    to.size = static_cast<uint8_t>(size);
    to.kern = 0;
    to.raise = 0;
    to.width = static_cast<int16_t>(icons.height ? icons.width * size / icons.height : 0);
    to.spacing = static_cast<int8_t>(gap);
    to.gap = 0;
    to.ruby = 0;
    to.underline = 0;
}

// Kanon.exe 0x140175640.
void TextLayoutRun::addSqueeze(char16_t c, int glyph, int amount, int fullWidth) {
    const bool comma = isComma(c);
    T.squeeze_.push_back({static_cast<int16_t>(glyph), static_cast<int16_t>(amount), static_cast<int16_t>(fullWidth), comma});
    T.squeezeTotal_ += amount;
    if (comma) T.commaTotal_ += amount;
}

// Kanon.exe 0x140175700.
void TextLayoutRun::clearSqueeze() {
    T.squeeze_.clear();
    T.squeezeTotal_ = 0;
    T.commaTotal_ = 0;
}

// Kanon.exe 0x14016fac0, CARTAGRA.exe 0x1401ce1b0: makes brackets, stops, dots and spaces narrower, a pixel of each in
// turn, until the line is short enough or nothing is left to give. Commas only give way in a round in which something
// else did too; in CARTAGRA.exe also when there is nothing but one comma.
void TextLayoutRun::squeeze(int amount, int allowance) {
    if (T.justify == 0 || T.squeeze_.empty()) return;
    if (amount == 0) {
        amount = T.x - T.limit;
        if (T.squeezeTotal_ < 1 || amount - allowance > T.squeezeTotal_ || T.x <= T.limit) return;
    } else {
        amount = std::min(amount, T.squeezeTotal_);
    }
    // A glyph that has no column left to give starts again at 255, and the exe can go on like that without end.
    for (int rounds = 0; amount > 0; ++rounds) {
        if (rounds > 4096) fail("text layout: a line cannot be made short enough");
        bool any = false;
        for (int pass = 1; pass >= 0; --pass) {
            for (const TextLayout::Squeeze& e : T.squeeze_) {
                if (amount < 1) break;
                if (pass != 0 && e.comma && !(rules.loneCommaGives && T.squeeze_.size() < 2)) continue;
                if (e.glyph >= T.count) continue;
                TextGlyph& glyph = g(e.glyph);
                if (glyph.width <= e.width - e.amount) continue;
                const int old = glyph.width;
                const int fontSize = fontFor(T.size, -1).size;
                if (((glyph.ch - 0x20) & 0xff7f) == 0) {
                    --glyph.width;
                } else {
                    const int c = classOf(glyph.ch);
                    if (c == kCharMiddleDot || (written() == 3 && c == kCharStop)) {
                        // a dot gives a column at each side, and only while that is not too much
                        float step = static_cast<float>(glyph.size) / static_cast<float>(fontSize);
                        step += step;
                        if (static_cast<float>(amount) < step) continue;
                        glyph.crop = static_cast<int8_t>(glyph.crop + 1);
                        glyph.srcWidth = static_cast<uint8_t>(glyph.srcWidth - 2);
                        glyph.width = static_cast<int16_t>(glyph.size * glyph.srcWidth / fontSize);
                    } else {
                        if ((c == kCharClose || c == kCharStop) && !isHalfWidth(glyph.ch) && e.glyph == T.count - 1) continue;
                        if (c == kCharOpen && !isHalfWidth(glyph.ch)) glyph.crop = static_cast<int8_t>(glyph.crop + 1);
                        glyph.srcWidth = static_cast<uint8_t>(glyph.srcWidth - 1);
                        glyph.width = static_cast<int16_t>(glyph.srcWidth * glyph.size / fontFor(glyph.size, -1).size);
                    }
                }
                const int less = old - glyph.width;
                T.squeezeTotal_ -= less;
                amount -= less;
                T.x -= less;
                any = true;
            }
            if (!any) return;
        }
    }
}

// Kanon.exe 0x14016fe60: spaces at the end of a line do not count, and a closing mark there is only half as wide.
void TextLayoutRun::trimTail() {
    if (T.count < 1) return;
    if (T.trimTail) {
        while (T.count != 0) {
            const TextGlyph& last = g(T.count - 1);
            if (last.ch != kWideSpace && last.ch != kSpace) break;
            --T.count;
            T.x -= last.spacing + last.width;
        }
    }
    if (T.justify == 0) return;
    TextGlyph& last = g(T.count - 1);
    const int c = classOf(last.ch);
    if ((c != kCharClose && c != kCharStop) || isHalfWidth(last.ch) || last.width != last.size) return;
    if (rules.fiveLanguages && written() == 3 && c == kCharStop) return;  // planetarian_SnowGlobe.exe 0x14017a000
    last.width = static_cast<int16_t>(last.size >> 1);
    last.srcWidth = static_cast<uint8_t>(fontFor(last.size, last.ch).size / 2);
    T.x -= last.size >> 1;
}

void TextLayoutRun::advancePool(int glyphs) {
    T.next_ = static_cast<size_t>(static_cast<int64_t>(T.next_) + glyphs);
    if (T.next_ >= static_cast<size_t>(T.capacity_)) T.next_ = 0;
}

// True where the end of a line may fall: outside a ruby group, or before its first character.
bool TextLayoutRun::rubyClosed() const {
    return T.rubyState_ == 0 || T.justify < 0 || T.noRuby || (T.rubyState_ == 1 && T.count == T.rubyFirst_);
}

// Whether the marks of the line can take up `excess` pixels without looking crushed.
bool TextLayoutRun::canSqueeze(int excess) const {
    const size_t n = T.squeeze_.size();
    if (n == 0) return false;
    if (n == 1) return excess < T.baseSize / 2;
    return static_cast<uint64_t>(static_cast<int64_t>(excess)) / n <=
               static_cast<uint64_t>(static_cast<int64_t>(T.baseSize / 2)) &&
           excess < T.baseSize;
}

// Gives the last glyph back to the string.
void TextLayoutRun::takeBack(bool withKern) {
    --T.count;
    in.back();
    const TextGlyph& last = g(T.count);
    T.x -= last.width + last.spacing - (withKern ? last.kern : 0);
}

// --- the start ---

void TextLayoutRun::begin() {
    entryLanguage = T.language;
    firstLine = T.lineIndex;
    T.limit = T.width;
    if (T.size == 0) T.size = T.baseSize;
    T.palette = T.basePalette;
    T.spacing = T.baseSpacing;
    T.markSpace = 0;
    if (T.fullScreen) T.nameState = 0;
    T.carry_ = 0;
    T.rubyCarry_ = 0;
    T.rubyState_ = 0;
    T.rubyCount_ = 0;
    T.rubyWhole_ = false;
    T.lastTab_ = 0;
    T.markKept_ = false;
    clearSqueeze();

    if (T.current_ && T.current_ == &T.nameLine && more != 0) {
        // the call before ended inside the name's own line
        T.slot = T.ringStart + T.lineIndex;
        if (T.slot >= T.maxLines) T.slot -= T.maxLines;
        T.count = 0;
        T.newLine = -1;
        advancePool(T.current_->glyphs);
    } else {
        if (T.lineCount < 1 || more == 0) {
            lineStart = true;
            T.lineIndex = T.lineCount;
            T.slot = T.ringStart + T.lineCount;
            if (T.slot >= T.maxLines) T.slot -= T.maxLines;
            T.count = 0;
            T.x = 0;
            T.colour = T.baseColour;
            if (T.nameState == 0) {
                if (T.lineCount == 0)
                    for (TextLine& l : T.lines_) l.height = static_cast<int16_t>(T.baseSize);
                else
                    T.lines_[static_cast<size_t>(T.slot)].height = static_cast<int16_t>(T.baseSize);
                more = 0;
            }
            firstLine = T.lineCount;
            if (T.slot > 0 && T.wrapped) {
                // a line that ended just because it was full and got nothing on the next one: go on there
                const TextLine& before = T.lines_[static_cast<size_t>(T.slot - 1)];
                if ((rules.emptyLineIsReused && before.glyphs == 0) || (before.forcedWidth ? before.forcedWidth : before.width) == 0) {
                    --T.slot;
                    firstLine = --T.lineIndex;
                }
            }
            T.wrapped = false;
            T.lineIndent = 0;
            T.tabIndent = 0;
            T.quoteX = 0;
            if (T.indent != 0) T.tabIndent = T.lineIndent = T.x = T.indent;
            if (T.current_) advancePool(T.current_->glyphs);
            T.heightFrom = T.fullHeight != 0 ? firstLine : 0;
            T.wrap = false;
            T.raise = 0;
        } else {
            TextGlyph& last = g(T.count - 1);
            const char16_t c = last.ch;
            const int cClass = classOf(c);
            start0 = start1 = T.count;
            if (T.newLine == 0 && !T.wrap && T.limit <= T.baseSize / 2 + T.x) {
                T.wrap = true;
            } else {
                if (cClass == kCharMark && T.afterMark == 0 && more != -2 && c != 0x266a && T.nameState != 1 &&
                    (rules.spaceInChineseToo || !chineseText()) && !(rules.noSpaceOnNewLine && T.newLine != 0))
                    T.markSpace = (last.style & TextGlyph::kNoSpaceAfter) ? -1 : 1;
                if (!T.wrap && T.newLine == 0 && (isStopMark(c) || isSpace(c) || c == kWideSpace) && !isHalfWidth(c) &&
                    more != -2 && (last.width == last.size >> 1 || (rules.stopsWidenAgain && cClass == kCharStop))) {
                    // the mark that ended the text so far gets its full width back
                    const int full = last.size, old = last.width;
                    int keep = full >> 1;
                    if (rules.stopsWidenAgain && cClass == kCharStop)
                        keep = full * (isComma(c) ? T.commaKeep : T.closeKeep) / 100;
                    last.width = static_cast<int16_t>(full);
                    last.srcWidth = static_cast<uint8_t>(fontFor(full, c).size);
                    T.x += rules.stopsWidenAgain ? full - old : keep;
                    addSqueeze(c, T.count - 1, full - keep, full);
                    start0 = start1 - 1;
                }
            }
            const bool lineBreakNext = !text.empty() && text[0] == u'\n';
            if (written() == kTextJapanese || chineseText()) {
                if (T.limit - (T.baseSize + T.spacing) * 2 - T.spacing <= T.x) {
                    if (lineBreakNext) T.wrap = false;
                    else if (T.newLine == 0) T.wrap = true;
                }
            } else if (written() == kTextEnglish && T.limit - (T.spacing + T.baseSize) * 3 < T.x && T.newLine == 0 &&
                       !lineBreakNext) {
                T.wrap = true;
            }
            if (T.x == 0) T.markSpace = 0;
        }
        T.current_ = &T.lines_[static_cast<size_t>(T.slot)];
        if (T.partPending) cur().partStart = true;
        cur().family = static_cast<uint16_t>(T.family);
        cur().font = T.font;
        cur().verticalFont = T.verticalFont;
        cur().rubyFont = T.rubyFont;
        if (more == 0) {
            cur().align = T.align;
            T.lineAlign = -1;
            T.rubyAlign = -1;
        }
    }

    if (T.lineCount != 0 && T.newLineEachTime) T.newLine = 1;
    if (!cur().placed) {
        cur().placed = true;
        cur().first = T.next_;
        cur().family = static_cast<uint16_t>(T.family);
        g(0) = TextGlyph{};
    }
    T.marks = 0;
    if (T.count != 0) {
        const int c = classOf(g(T.count - 1).ch);
        if (c == kCharOpen) T.marks = 1;
        if (written() != 3 && c == kCharStop) T.marks = 2;
    }
    wordMark = false;

    for (int i = T.heightFrom; i < T.slot; ++i) {
        int k = T.ringStart + i;
        if (k >= T.maxLines) k -= T.maxLines;
        const TextLine& l = T.lines_[static_cast<size_t>(k)];
        height += l.height + l.spacing;
    }
    if (T.size == 0) T.size = T.baseSize;
    T.palette = T.basePalette;
    if (T.fullHeight != 0 && T.fullHeight - T.baseSize < T.baseSize + height)
        T.limit = T.width - (T.fullHeightInset < 0 ? T.baseSize / 2 : T.fullHeightInset);
    heightStart = height;

    const bool nameFirst = T.lineIndex == firstLine && in.startsWith(u"@");
    if (more == 0 || T.fullScreen) {
        T.nameState = 0;
        if (nameFirst) {
            if (T.count != 0) T.newLine = 1;
            in.skip();
            if (!T.skipName) {
                if (T.separateName && !T.fullScreen) {
                    T.resetLine(T.nameLine);
                    T.current_ = &T.nameLine;
                    cur().placed = true;
                    cur().first = T.next_;
                    cur().family = static_cast<uint16_t>(T.family);
                    cur().height = static_cast<int16_t>(T.baseSize);
                    cur().align = 0;
                    cur().font = T.font;
                    cur().verticalFont = T.verticalFont;
                    cur().rubyFont = T.rubyFont;
                }
                T.nameState = 1;
            } else {
                if (in.find(u'@')) in.skip();
                T.nameState = 2;
            }
            T.x = T.indent;
        }
    } else if (nameFirst) {
        // going on with the text of the same speaker: the name is not written again
        in.skip();
        while (!in.atEnd()) {
            if (in.accept(u"@") || in.startsWith(u"\u300c")) break;
            in.skip();
        }
    }
    T.stopped = false;
    T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    T.roomOf[static_cast<size_t>(T.slot)] = T.limit;
}

// --- the end of a line ---

TextLayoutRun::Next TextLayoutRun::top() {
    if (T.newLine != 0 && T.wrapped) {
        // the line was full just where the text asks for a new one: one break is enough
        T.newLine = 0;
        T.wrapped = false;
        T.lineIndent = T.nameState != 1 ? T.indent : 0;
        T.tabIndent = 0;
    }
    if (!breakNext() && T.newLineLater) {
        T.newLine = 1;
        T.newLineLater = false;
    }
    if ((T.newLine == 0 && !T.wrap) || (in.atEnd() && T.rubyCarry_ == 0)) {
        if (T.x != std::abs(T.lineIndent)) lineStart = false;
        return Next::kGoOn;
    }
    if (T.newLine != 0) lineStart = true;
    charTaken = false;
    T.x += g(T.count - 1).kern;
    T.stopped = false;
    if (T.wrap && ((in.at() == u'\n' && in.at(1) == 0) || (in.startsWith(u"$d") && in.at(2) == 0))) {
        T.wrap = false;
        T.newLine = 1;
        return Next::kEnd;
    }
    const bool breakFollows = breakNext(), spaceDue = T.markSpace != 0;
    int kept = 0;
    if (T.newLine >= 0 || T.wrap) kept = endLine(breakFollows);
    const Next next = newLine(kept);
    if (next == Next::kGoOn && rules.spaceAfterBreakDropped && spaceDue && classOf(in.at()) == kCharSpace) in.next();
    return next;
}

// A closing mark of full width at the end of a line becomes half as wide.
bool TextLayoutRun::halveLast() {
    TextGlyph& last = g(T.count - 1);
    if (!isStopMark(last.ch) || isHalfWidth(last.ch) || isFullAlnum(last.ch)) return false;
    if (last.width != last.srcWidth || last.width == 0) return false;
    const int old = last.width, half2 = last.size >> 1;
    last.width = static_cast<int16_t>(half2);
    last.srcWidth = static_cast<uint8_t>(fontFor(last.size, last.ch).size / 2);
    T.x += half2 - old;
    return true;
}

// Closes the line that is being filled and says how many glyphs of the pool it keeps.
int TextLayoutRun::endLine(bool breakFollows) {
    T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    T.roomOf[static_cast<size_t>(T.slot)] = T.limit;
    if (wordMark && T.wrap) {
        // everything behind the tab goes to the next line together, unless that is too much
        in.forgetAll();
        in.seek(wordMarkPos);
        int sum = 0;
        for (int n = T.count - wordMarkCount; n != 0 && T.count >= 0; --n) {
            --T.count;
            sum += g(T.count).width;
            T.x -= g(T.count).width;
        }
        if (T.size * 3 < sum) T.wrap = false;
    }
    T.markSpace = 0;
    T.marks = 0;
    int kept = T.count;
    if (kept < 1) {
        if (T.emptyLineHeight != 0) cur().height = static_cast<int16_t>(T.emptyLineHeight);
    } else {
        trimTail();
        const char16_t c = g(T.count - 1).ch;
        if (!T.wrap) {
            if (T.limit < T.x) squeeze(0, slack);
            else halveLast();
        } else {
            if (isSpace(c)) {
                --T.count;
                T.x -= g(T.count).width;
                for (size_t i = T.squeeze_.size(); i-- > 0;) {
                    if (T.squeeze_[i].glyph != T.count) continue;
                    T.squeezeTotal_ -= g(T.count).width - T.squeeze_[i].amount;
                    T.squeeze_.erase(T.squeeze_.begin() + static_cast<std::ptrdiff_t>(i));
                    break;
                }
            }
            // an opening bracket may not stay behind, nor a closing one before a small kana that goes
            const auto carryOne = [&] {
                ++T.carry_;
                --T.count;
                --kept;
                T.x -= g(T.count).width;
            };
            if (classOf(c) == kCharOpen && !isHalfWidth(c) && T.count > 0) carryOne();
            if (T.count > 1 && classOf(g(T.count - 2).ch) == kCharClose && startLevel(c) == 3) carryOne();
            int sum = 0;
            for (int k = 0; k < T.carry_; ++k)
                if (k <= T.count) sum += g(T.count - k).width;
            const int w = T.x - sum;
            if (w < T.limit) {
                if (!breakFollows && T.carry_ == 0) widenSpaces();
            } else if (T.limit < w) {
                if (halveLast() && !T.squeeze_.empty() && T.squeeze_.back().glyph == T.count - 1) {
                    T.squeezeTotal_ -= g(T.count - 1).width - T.squeeze_.back().amount;
                    T.squeeze_.pop_back();
                }
                squeeze(0, slack);
            }
        }
    }
    clearSqueeze();
    T.glyphTotal += T.count;
    TextLine& l = cur();
    if (!T.wrap || breakFollows) l.align = static_cast<int8_t>(T.lineAlign < 0 ? T.align : T.lineAlign);
    else l.align = T.wrappedAlign;
    l.mainGlyphs = static_cast<int16_t>(T.count);
    if (T.justify != 0) {
        l.mainGlyphs = 0;
        for (int i = 0; i < T.count; ++i)
            if (g(i).ruby == 0) ++l.mainGlyphs;
    }
    l.glyphs = static_cast<int16_t>(T.count);
    l.fullScreen = T.fullScreen;
    l.nameBeside = T.nameBeside;
    l.spacing = static_cast<int8_t>(T.lineSpacing);
    l.rubyHeight = static_cast<int8_t>(T.rubyHeight);
    if (T.paletteColours != nullptr) l.palette = T.paletteColours;
    l.lowLineBlank = T.lowLineBlank;
    return kept;
}

// The last line's spaces, commas and full stops grow until the line is full, if there are enough of them. In English
// those behind a stop grow first.
void TextLayoutRun::widenSpaces() {
    int left = T.limit - T.x;
    std::vector<int> list;
    int total = 0, sum = 0;
    char16_t last = 0;
    const auto afterMarkSpace = [&](char16_t before) {
        return written() == kTextJapanese && before != 0 && classOf(before) == kCharMark;
    };
    for (int i = 0; i < T.count - 1; ++i) {
        if (T.lineIndex == firstLine && i < start0) continue;
        const TextGlyph& glyph = g(i);
        if (sum < -T.lineIndent) {  // the name in front of the text
            sum += glyph.width;
            continue;
        }
        const char16_t c = glyph.ch;
        if (isSpace(c) || (c >= 0x3000 && c <= 0x3002)) {
            int most = T.size * 0x2b / 0x23;
            if (isSpace(c)) {
                if (written() != kTextEnglish || isWesternStop(last))
                    most = afterMarkSpace(last) ? T.size * 0x5a / 100 : T.size * 0x4b / 100;
                else
                    most = (T.size * 0x1c + 0x32) / 100;
            }
            if (written() == kTextChinese) most = T.size * 0x14 / 0x23;
            total += most * T.size / fontFor(T.size, c).size - glyph.width;
            list.push_back(i);
        }
        last = c;
    }
    if (T.x + total < T.limit || list.empty()) return;

    if (rules.firstSpaceKept && list.front() == 0) {
        list.erase(list.begin());
        if (list.empty()) return;
    }
    const auto widen = [&](TextGlyph& glyph) {
        ++T.x;
        glyph.srcWidth = static_cast<uint8_t>(glyph.srcWidth + 1);
        glyph.width = static_cast<int16_t>(glyph.srcWidth * glyph.size / fontFor(T.size, glyph.ch).size);
        --left;
        --total;
    };
    if (written() == kTextEnglish) {
        for (bool any = true; any;) {
            if (left < 1 || total < 1) return;
            if (T.limit <= T.x) break;
            any = false;
            for (int i : list) {
                if (!isWesternStop(i > 0 ? g(i - 1).ch : u'\0')) continue;
                TextGlyph& glyph = g(i);
                const int most = isSpace(glyph.ch) ? (T.size * 0x1c + 0x32) / 100 : T.size * 0x2b / 0x23;
                if (glyph.srcWidth < most) {
                    widen(glyph);
                    any = true;
                }
                if (T.limit <= T.x) break;
            }
        }
    }
    if (left < 1) return;
    while (total > 0 && T.x < T.limit) {
        bool any = false;
        size_t k = 0;
        do {
            const int i = list[k];
            TextGlyph& glyph = g(i);
            int most = T.size * 0x2b / 0x23;
            if (isSpace(glyph.ch))
                most = afterMarkSpace(i > 0 ? g(i - 1).ch : u'\0') ? T.size * 0x5a / 100 : (T.size * 0x1c + 0x28) / 100;
            if (glyph.srcWidth < most) {
                widen(glyph);
                any = true;
            }
        } while (T.x < T.limit && ++k < list.size());
        if (!any || left < 1) break;
    }
}

// An opening bracket at the start of a line loses its empty left half.
void TextLayoutRun::halveOpening(TextGlyph& glyph) const {
    if (charClass(glyph.ch) != kCharOpen || glyph.width != glyph.size) return;
    if (glyph.ch == 0x300a) {
        glyph.crop = static_cast<int8_t>(glyph.width * 0x16 / 0x34);
        glyph.width = static_cast<int16_t>(glyph.width * 0x1e / 0x34);
        glyph.srcWidth = static_cast<uint8_t>(glyph.width);
    } else if (rules.ownBrackets && (glyph.ch == 0x300c || glyph.ch == 0x300e || glyph.ch == 0xff08)) {
        const bool round = glyph.ch == 0xff08;
        glyph.crop = static_cast<int8_t>(glyph.width * (round ? 0x1e : 0x1c) / 0x30);
        glyph.width = static_cast<int16_t>(glyph.width * (round ? 0x12 : 0x14) / 0x30);
        glyph.srcWidth = static_cast<uint8_t>(glyph.width);
    } else {
        glyph.width = static_cast<int16_t>(glyph.width / 2);
        glyph.srcWidth = static_cast<uint8_t>(glyph.srcWidth >> 1);
        glyph.crop = static_cast<int8_t>(glyph.width);
    }
}

// Begins the next line, with the glyphs that the one before gave up in front.
TextLayoutRun::Next TextLayoutRun::newLine(int kept) {
    const bool nameLine = T.current_ == &T.nameLine;
    if (!nameLine) {
        if (T.wrapMode == 1) {
            if (T.newLine >= 0 && T.lineCount < T.maxLines) ++T.lineCount;
            T.stopped = true;
            return Next::kEnd;
        }
        if (++T.slot >= T.maxLines) T.slot -= T.maxLines;
        ++T.lineIndex;
        if (T.newLine >= 0 && T.lineCount < T.maxLines) ++T.lineCount;
        lineDone = true;
        height += cur().height + T.lineSpacing;
        if (T.maxLines <= T.lineIndex) {
            if (!T.scrolls) return Next::kEnd;
            T.dropFirstLine();
            ++T.lineCount;
            T.lineIndex = T.maxLines - 1;
            T.slot = T.ringStart + T.maxLines - 1;
            if (T.slot >= T.maxLines) T.slot -= T.maxLines;
        }
    }
    T.count = 0;
    T.rubyFirst_ = 0;
    T.wrapped = T.wrap;
    if (T.tabIndent == 0) {
        T.lineIndent = T.nameState != 1 ? T.indent : 0;
    } else if (T.nameState == 1) {
        T.lineIndent = 0;
    } else {
        T.lineIndent = T.tabIndent;
        T.startX[static_cast<size_t>(T.slot)] = T.tabIndent;
    }
    if (T.quoteX != 0) T.lineIndent = T.quoteX;
    T.x = T.lineIndent;
    T.rubyX_ = T.lineIndent;
    T.newLine = 0;
    T.wrap = false;
    T.lineAlign = -1;
    T.lastTab_ = 0;
    TextLine& finished = cur();
    advancePool(kept);
    T.current_ = &T.lines_[static_cast<size_t>(T.slot)];
    cur().placed = true;
    cur().first = T.next_;
    cur().family = static_cast<uint16_t>(T.family);
    cur().font = T.font;
    cur().verticalFont = T.verticalFont;
    cur().rubyFont = T.rubyFont;
    prev = 0;
    cur().height = static_cast<int16_t>(T.size);

    if (T.carry_ > 0) {
        int sum = 0;
        do {
            TextGlyph& glyph = g(T.count);
            halveOpening(glyph);
            if (glyph.ruby == 0) {
                if (T.x == 0 && classOf(glyph.ch) == kCharSpace) {
                    --T.carry_;  // as the exe does it, the glyph stays the next one to look at
                    continue;
                }
                T.x += glyph.width;
                sum += glyph.width;
                cur().height = std::max(cur().height, static_cast<int16_t>(glyph.size));
                --T.carry_;
            }
            ++cur().glyphs;
            ++T.count;
        } while (T.carry_ != 0);
        // what was left behind may have been a short word: then the line is not stretched
        if (T.baseSize * 3 < sum && finished.align == T.wrappedAlign) finished.align = T.align;
    }
    T.carry_ = 0;
    while (T.rubyCarry_ > 0) {
        TextGlyph& glyph = g(T.count);
        halveOpening(glyph);
        if (glyph.ruby == 0) T.x += glyph.spacing - glyph.kern + glyph.width;
        cur().height = std::max(cur().height, static_cast<int16_t>(glyph.size));
        --T.rubyCarry_;
        ++cur().glyphs;
        ++T.count;
    }
    T.rubyCarry_ = 0;
    g(T.count) = TextGlyph{};

    if (T.fullHeight != 0 && T.fullHeight - T.size < T.lineSpacing + T.size + height)
        T.limit = T.width - (T.fullHeightInset < 0 ? T.baseSize / 2 : T.fullHeightInset);
    if (T.wrapMode > 1) --T.wrapMode;
    slack = 0;
    return Next::kGoOn;
}

// --- a character ---

TextLayoutRun::Next TextLayoutRun::fetch() {
    if (ch != 0) prev = ch;
    charStart = in.pos();
    ch = in.next();
    if (ch == 0) return Next::kTextEnd;
    cls = classOf(ch);
    if (T.dropLeadingSpaces && !T.scrolls && cls == kCharSpace && T.x == std::abs(T.lineIndent)) return Next::kLoop;

    const TextFont& font = fontFor(T.size, ch);
    const TextFont& measure = T.family == 1 && T.font && T.verticalFont ? *T.verticalFont : font;
    width = (static_cast<int8_t>(advanceOf(measure, ch)) * T.size + font.size / 2) / fontFor(T.size, -1).size;
    if (isSpace(ch) && T.spaceWidth != 0)
        width = static_cast<int>((static_cast<uint32_t>(width) & 0xffff0000u) | static_cast<uint16_t>(T.spaceWidth));
    spacing = lastSpacing = T.size * T.spacing / T.baseSize;
    crop = 0;
    fullAlnum = cls == kCharFullLetter || cls == kCharFullDigit;
    if (isComma(ch)) width = static_cast<int>(static_cast<float>(T.size) * 0.85f);

    if (cls == kCharOpen || (rules.plainQuotesNest && ch == 0x275b)) {
        if (T.openDepth == 0) T.openSlot = T.slot;
        ++T.openDepth;
        if (T.indentAfterQuote && (!rules.quoteOnlyAtStart || T.x == 0 || T.nameState != 0 || (rules.quoteInFullScreen && T.fullScreen))) {
            if (T.quoteDepth == 0 && (!rules.quoteOnlyFirst || taken == 0)) {
                T.quoteChar = ch;
                T.quoteDepth = 1;
                T.tabIndent = T.x + (ch == 0x275b ? static_cast<int16_t>(width) : T.size / 2);
            } else if (ch == T.quoteChar) {
                ++T.quoteDepth;
            }
        }
    }
    if (!rules.quoteClosesOnOutput) closeQuote();
    widthFound = static_cast<int16_t>(width);
    half = (isHalfWidth(ch) && cls != kCharMark) || isCyrillic(ch);

    // the next character that is not part of a tag
    after = in.at();
    if (after == u'$') {
        in.next();
        while (!in.atEnd()) {
            const char16_t t = in.next();
            if ((t >= u'0' && t <= u'9') || (t >= u'A' && t <= u'Z') || (t >= u'a' && t <= u'z')) continue;
            if (t == u'(') {
                in.find(u')');
                in.skip();
            }
            after = in.next();
            if (after != u'$') break;
        }
    }
    in.seek(charStart);

    const bool bracket = cls >= kCharOpen && cls <= 9;
    if ((cls == kCharStop || (bracket && !half) || ch == 0x301c || ch == 0xff5e || ch == kThreeDots || ch == u'"' ||
         ch == u'\'' || ch == u')' || ch == u']' || ch == u'}' || (ch >= 0x275b && ch <= 0x275e)) &&
        T.markSpace != 2)
        T.markSpace = 0;
    if (T.markSpaces && T.icons[0].first <= after && ch < T.icons[0].count + T.icons[0].first) T.markSpace = 0;

    need = static_cast<int16_t>(width);
    if ((cls == kCharClose || (written() != 3 && cls == kCharStop)) && !half)
        need = (rules.markNeedsHalfWidth ? static_cast<int16_t>(width) : T.size) / 2;
    if (ch == u'$') need = 0;
    else if ((isDash(ch) || ch == kTwoDots || ch == kThreeDots) && after == ch) spacing = 0;
    growWidth();
    return firstCheck();
}

// Kanon.exe counts a closing bracket whenever it reads one, so also when it reads it again on the next line;
// CARTAGRA.exe when the bracket is put into the line.
void TextLayoutRun::closeQuote() {
    if (cls != kCharClose && !(rules.plainQuotesNest && ch == 0x275c)) return;
    if (T.openDepth > 0 && --T.openDepth == 0 && T.quoteIndent && T.quoteX != 0 && T.openSlot != T.slot)
        T.lineIndent = T.quoteX;
    if (T.indentAfterQuote && T.quoteDepth != 0 && ch == T.quoteChar + 1 && --T.quoteDepth == 0) T.tabIndent = T.indent;
}

// True when what comes next goes beyond `limit` and the marks of the line can't take it up.
bool TextLayoutRun::overflows(int limit) const {
    const int end = T.x + need;
    if (!rubyClosed() || end <= limit) return false;
    return !(end <= limit + T.squeezeTotal_ && canSqueeze(end - limit));
}

bool TextLayoutRun::wordOverflows(int limit) const {
    return rubyClosed() && T.x + need >= limit + T.squeezeTotal_ && T.wrapMode != 1 && (half || fullAlnum) &&
           !(cls >= kCharOpen && cls <= 9);
}

// While the lines are still above the height that makes them shorter, a character that fits into the full width only
// moves that height down by a line.
void TextLayoutRun::growWidth() {
    if (!T.growHeight || T.fullHeight <= 0 || T.limit == T.width) return;
    if (!wordOverflows(T.limit) && !overflows(T.limit)) return;
    if (wordOverflows(T.width) || overflows(T.width)) return;
    T.limit = T.width;
    T.fullHeight += T.lineSpacing + T.size;
}

TextLayoutRun::Next TextLayoutRun::firstCheck() {
    const int end = T.x + need;
    if (!rubyClosed() || end <= T.limit) return Next::kGoOn;
    if (end < T.limit + T.squeezeTotal_ && canSqueeze(end - T.limit)) return Next::kGoOn;
    const bool dash = isDash(ch) && T.count > 0 && g(T.count - 1).ch == ch;
    if (T.wrapMode == 1) {
        T.stopped = true;
    } else if (!dash && !half && cls != kCharFullDigit && !fullAlnum && startLevel(ch) < T.kinsoku && endLevel(prev) == 0) {
        T.wrap = true;
        return Next::kLoop;
    }
    return Next::kGoOn;
}

// The room that is left is not enough: finds the place where the line may end, by taking words back or by carrying the
// last glyphs over to the next line.
TextLayoutRun::Next TextLayoutRun::fit() {
    if (!rubyClosed() || T.x + need <= room() || T.wrapMode == 1 || ch == u'\n') return Next::kGoOn;
    const bool bracket = cls >= kCharOpen && cls <= 9;
    char16_t following = after;
    if ((half || fullAlnum) && !bracket) {
        takeWordBack();
        if (T.newLine != 0 || T.wrap) {
            ch = in.taken(1);
            following = in.at();
        }
    }
    const int level = startLevel(ch), levelNext = startLevel(following);
    if (level >= T.kinsoku && !(T.x + need <= room() && levelNext < T.kinsoku)) {
        const char16_t before = in.taken(1);
        if (ch == 0x3063 && !isKanaOrKanji(before)) {
            T.wrap = true;
            return Next::kLoop;
        }
        if (!(room() < T.x) && startLevel(before) == 6 && !isHalfWidth(before) && level <= 3) {
            T.wrap = true;
            return Next::kLoop;
        }
        const auto smallOrDash = [&](char16_t c) { return classOf(c) == kCharSmallKana || classOf(c) == kCharDash; };
        const bool run = (smallOrDash(ch) && (smallOrDash(following) || smallOrDash(before))) ||
                         (ch == 0x30fc && following == 0x30fc && before == 0x30fc);
        if (!run && T.slot < T.maxLines - 1) {
            Next next = Next::kLoop;
            if (level >= 1 && level <= 4) {
                if (searchLow(next)) return next;
            } else if (level == 5 || level == 6) {
                if (searchHigh(level)) return Next::kLoop;
            }
            return breakAnywhere();
        }
    }
    if (room() < T.x + need) {
        if (isDash(ch) && T.count > 0 && g(T.count - 1).ch == ch) {
            --T.count;
            T.x -= g(T.count).width;
            ++T.carry_;
        }
        const auto carryOne = [&] {
            --T.count;
            const TextGlyph& last = g(T.count);
            T.x -= last.width + last.spacing - last.kern;
            ++T.carry_;
        };
        if (endLevel(ch) > 0) carryOne();
        if (endLevel(prev) >= 1) carryOne();
        T.wrap = true;
        return Next::kLoop;
    }
    if (endLevel(ch) >= 1 || ((ch == u'!' || ch == u'?') && (following == u'!' || following == u'?'))) {
        T.wrap = true;
        return Next::kLoop;
    }
    return Next::kGoOn;
}

// Gives the letters of the last word back to the string, so that the word begins the next line; if that would leave
// too large a gap, the line is ended in the middle of the word instead.
void TextLayoutRun::takeWordBack() {
    int spare = 0, wideOnes = 0;
    for (int i = 1; i < T.count; ++i) {
        const char16_t c = g(i).ch, b = g(i - 1).ch;
        if (isSpace(c) || (c >= 0x3000 && c <= 0x3002))
            spare += T.size * (!isHalfWidth(b) && !isCyrillic(b) ? 0x18 : 0x30) / 0x12 - g(i).width;
        else if (!isHalfWidth(c) && !isCyrillic(b))
            ++wideOnes;
    }
    const int bear = spare + wideOnes * 3;
    for (int i = T.count - 1; i >= 0 && (g(i).marks & TextGlyph::kBreak) == 0; --i) {
        const char16_t c = g(i).ch;
        const char16_t b = i > 0 ? g(i - 1).ch : u'\0';
        const char16_t a = i == T.count - 1 ? ch : g(i + 1).ch;
        bool stop;
        if (c == u'.') {
            stop = classOf(b) != kCharFullDigit || classOf(a) != kCharFullDigit;
        } else if (!isHalfWidth(c) && !isFullAlnum(c)) {
            if (isCyrillic(c)) stop = false;
            else if (classOf(c) == kCharOpen || endLevel(c) != 0 || startLevel(a) != 0) stop = false;
            else stop = true;
        } else {
            stop = c == kSpace || c == u':';
        }
        if (!stop) continue;
        const int m = T.count - i;
        if (m > 0x1d) {
            T.wrap = true;
            return;
        }
        if (m < 2) return;
        int sum = 0;
        for (int n = m - 1; n > 0; --n) {
            const int x = T.x;
            takeBack();
            sum += x - T.x;
            T.italic = (g(T.count).style & TextGlyph::kItalic) != 0;
        }
        const bool big = (T.maxTakenBack == 0 ? T.size * 3 < sum : T.maxTakenBack < sum) || bear < sum;
        if (big && sum > T.squeezeTotal_) T.newLine = 2;
        else T.wrap = true;
        return;
    }
}

// The character may not begin a line, but only weakly (small kana, long vowel, ! and ?): looks for a place up to four
// characters back. False: there is none.
bool TextLayoutRun::searchLow(Next& next) {
    int small = 0, dashes = 0, low = 7, lowAt = 0, back = 0, last = startLevel(ch), r = 0;
    for (int n = 1;;) {
        const char16_t c = in.taken(n);
        r = back;
        if (c == 0 || (g(T.count - n).marks & TextGlyph::kKeep) != 0) break;
        const int level = startLevel(c);
        if (classOf(c) == kCharSmallKana) {
            if (last > 3) {
                // as in the exe, the same character is asked for each time
                int more2 = 0;
                for (int k = n + 1; k < 4; ++k) {
                    if (startLevel(c) == 0) break;
                    ++more2;
                }
                if (more2 > 1) break;
            }
            ++small;
        } else {
            r = n;
            if (level < 3) break;
            small = 0;
        }
        if (c == 0x30fc && in.taken(n + 1) == 0x30fc && in.taken(n - 1) == 0x30fc) {
            r = back;
            break;
        }
        r = n;
        if (level == 0) break;
        if (level <= low) {
            low = level;
            lowAt = n;
        }
        dashes = level == 2 ? dashes + 1 : 0;
        back = n;
        last = level;
        if (++n > 3) break;
    }
    if (dashes == 3 && startLevel(in.taken(1)) == 2 && startLevel(in.taken(2)) == 2) r = 1;
    if (dashes > 1 && startLevel(in.taken(r + 1)) != 2) {
        r = (r == dashes ? r : r - 1) - dashes;
        if (r + 1 < 2) ++r;
    } else if (small == 0 || (classOf(in.taken(r + 1)) == kCharSmallKana && (small < 2 || r < small))) {
        if (r == 3 && low < startLevel(in.taken(3))) r = lowAt;
    } else if (classOf(in.taken(r + 1)) == kCharSmallKana) {
        r += 1 - small;
        small = 1;
    } else {
        --r;
        small = 0;
    }
    while (classOf(in.taken(r)) == kCharFullDigit && classOf(in.taken(r + 1)) == kCharFullDigit) ++r;
    if (small >= 2) return false;

    int k = 0;
    for (int u = r; u > 0;) {
        ++k;
        if (g(T.count - k).ruby == 0) --u;
    }
    T.count -= k;
    while (T.count != 0 && g(T.count - 1).ruby != 0) --T.count;  // a line left with less than nothing goes on, as in the exe
    T.carry_ = k;
    T.wrap = true;
    const auto inWord = [](char16_t c) {
        return isCyrillic(c) || isFullAlnum(c) || c == 0x275b || c == 0x275c;
    };
    int sum = 0;
    const char16_t first = g(T.count).ch;
    if (isHalfWidth(first) || inWord(first)) {
        // the place is inside a word: its beginning goes along
        const int count = T.count, x = T.x, carry = T.carry_;
        for (int i = T.count - 1; i >= 0; --i) {
            const char16_t c = g(i).ch;
            if ((g(i).marks & TextGlyph::kBreak) != 0 || ((c == kSpace || !isHalfWidth(c)) && !inWord(c))) break;
            --T.count;
            ++T.carry_;
            const TextGlyph& glyph = g(T.count);
            const int d = glyph.width + glyph.spacing - glyph.kern;
            T.x -= d;
            sum += d;
        }
        if (T.carry_ > 0x1d) {
            T.count = count;
            T.x = x;
            T.carry_ = carry;
            sum = 0;
        }
    }
    if (sum >= T.size * 3) {
        T.newLine = 2;
        T.wrap = false;
    }
    next = Next::kLoop;
    return true;
}

// The same for the characters that must not begin a line at all: closing brackets, commas and full stops.
bool TextLayoutRun::searchHigh(int level) {
    int small = 0, dashes = 0, low = 7, lowAt = 0, back = 0, n = 1;
    for (char16_t last = 0;;) {
        const char16_t c = in.taken(n);
        small = classOf(c) == kCharSmallKana ? small + 1 : 0;
        const int here = startLevel(c);
        if (last != 0 && startLevel(last) < 4 && here > 3) break;
        if (here <= low) {
            low = here;
            lowAt = n;
        }
        back = n;
        if (here == 0 && !isHalfWidth(c) && !isFullAlnum(c)) break;
        dashes = here == 2 ? dashes + 1 : 0;
        ++n;
        last = c;
        if (n > 3) break;
    }
    if (!(level == 5 && back == 1)) {
        while (n < T.count) {
            const char16_t c = in.taken(n);
            if (startLevel(c) > 4 && n > 0) {
                --back;
                break;
            }
            if (isSpace(c) || c == u'-') break;
            if (!isHalfWidth(c) && !isFullAlnum(c) && startLevel(c) < 5 && c != 0x275b && c != 0x275d) break;
            ++n;
            ++back;
        }
    }
    bool check = true;
    if (dashes >= 2 && startLevel(in.taken(back + 1)) != 2) {
        const int v = back - dashes + 1;
        back -= dashes;
        if (v < 2) back = v;
    } else if (small == 0 || (classOf(in.taken(back + 1)) == kCharSmallKana && (small < 2 || back < small))) {
        if (back == 3 && low < startLevel(in.taken(3))) back = lowAt;
    } else {
        check = false;
        if (classOf(in.taken(back + 1)) == kCharSmallKana) back += 1 - small;
        else --back;
    }
    if ((check && small > 1) || back == 0) return false;

    int k = 0;
    for (int u = back; u > 0;) {
        ++k;
        if (g(T.count - k).ruby == 0) --u;
    }
    T.count -= k;
    while (T.count != 0) {
        if (g(T.count - 1).ruby == 0 && !((g(T.count - 1).marks & TextGlyph::kKeep) && (g(T.count).marks & TextGlyph::kKeep)))
            break;
        --T.count;
        ++k;
    }
    T.carry_ = k;
    while (isSpace(g(T.count).ch) && T.carry_ != 0) {
        ++T.count;
        --T.carry_;
    }
    T.wrap = true;
    return true;
}

// No good place was found. A word still goes to the next line as a whole when it has fewer than four letters.
TextLayoutRun::Next TextLayoutRun::breakAnywhere() {
    ch = in.at();
    const int c = classOf(ch);
    const auto taken = [&](int m) {
        if (m < 4) T.wrap = true;
        else T.newLine = 2;
    };
    if (((!isHalfWidth(ch) || c == kCharMark) && !isCyrillic(ch) && !fullAlnum) || (c >= kCharOpen && c <= 9)) {
        if (c == kCharFullDigit) {
            int i = T.count - 1;
            while (i >= 0 && classOf(g(i).ch) == kCharFullDigit) --i;
            if (i >= 0) {
                const int m = T.count - i - 1;
                for (int n = 0; n < m; ++n) {
                    takeBack(false);
                    T.size = g(T.count).size;
                }
                if (m > 0) taken(m);
            }
            if (T.newLine != 0 || T.wrap) {
                in.back();
                ch = in.take();
                return Next::kLoop;
            }
        }
    } else {
        for (int i = T.count - 1; i >= 0; --i) {
            const char16_t l = g(i).ch;
            bool stop;
            if (l == u'.') {
                stop = classOf(i > 0 ? g(i - 1).ch : u'\0') != kCharFullDigit || classOf(g(i + 1).ch) != kCharFullDigit;
            } else if (!isHalfWidth(l) && !isFullAlnum(l)) {
                stop = !isCyrillic(l) && classOf(l) != kCharOpen;
            } else {
                stop = l == kSpace || l == u':';
            }
            if (!stop) continue;
            const int m = T.count - i - 1;
            for (int n = 0; n < m; ++n) {
                takeBack();
                T.size = g(T.count).size;
                T.italic = (g(T.count).style & TextGlyph::kItalic) != 0;
            }
            if (m > 0) taken(m);
            break;
        }
        if (T.newLine != 0 || T.wrap) {
            in.back();
            ch = in.take();
        }
    }
    T.wrap = true;
    return Next::kLoop;
}

// --- marks and spaces ---

// An opening bracket behind another mark or at the start of a line loses its empty left half.
void TextLayoutRun::crushOpening() {
    const int fontSize = crushFont().size;
    if (ch == 0x300a) {
        width = T.size * 0x1e / 0x34;
        crop = static_cast<int8_t>(fontSize * 0x16 / 0x34);
    } else if (rules.ownBrackets && (ch == 0x300c || ch == 0x300e)) {
        width = T.size * 0x14 / 0x30;
        crop = static_cast<int8_t>(fontSize * 0x1c / 0x30);
    } else {
        width = T.size / 2;
        crop = static_cast<int8_t>(fontSize / 2);
    }
}

// Marks that meet are drawn closer together, and those that could give way later are noted for squeeze().
void TextLayoutRun::narrowMarks() {
    const int size = T.size, nextClass = classOf(after);
    const auto narrow = [&](int amount) {
        const int w = static_cast<int16_t>(width);
        addSqueeze(ch, T.count, amount, w);
    };
    const auto wide = [&] { return static_cast<int>(static_cast<int16_t>(width)); };
    crop = 0;
    const bool stop = cls == kCharClose || (written() != 3 && cls == kCharStop);
    if (stop && !half) {
        if (nextClass == kCharClose || nextClass == kCharStop || nextClass == kCharMiddleDot ||
            (cls == kCharStop && T.rubyState_ == 2))
            width = ch == 0x300b                                              ? size * 0x1e / 0x34
                    : rules.ownBrackets && (ch == 0x300d || ch == 0x300f) ? size * 0x12 / 0x30
                                                                          : size / 2;
        if (cls == kCharClose && after == 0xff01) width = size - size * 8 / 0x18;
    }
    if (T.rubyState_ == 0 && (classOf(ch) == kCharMiddleDot || (written() == 3 && classOf(ch) == kCharStop))) {
        if (T.marks == 1 && (nextClass == kCharOpen || nextClass == kCharClose)) {
            crop = static_cast<int8_t>(fontFor(size, after).size / 4);
            width = size / 2;
            T.marks = 0;
        } else {
            narrow(wide() - wide() / 2);
            T.marks = 1;
        }
        afterName = false;
    } else if (T.rubyState_ == 2 && classOf(ch) == kCharMiddleDot && nextClass != kCharMiddleDot &&
               classOf(prev) != kCharMiddleDot) {
        crop = static_cast<int8_t>((fontFor(size, after).size + 2) / 4 + (size == 0x23 ? 1 : 0));
        width = size / 2;
    } else if (cls == kCharOpen) {
        if (T.justify == 0 || half) {
        } else if (T.x == std::abs(T.lineIndent) &&
                   (T.family != 1 || !lineStart || (ch != 0x300c && ch != 0x300e && !(rules.vertical && ch == 0xff08)))) {
            crushOpening();
            openIndex = 1;
        } else {
            if (afterName) openIndex = T.count + 1;
            if (T.marks != 0 || prev == kSpace || prev == kWideSpace) crushOpening();
            if (T.nameState == 1 && ch == 0x3010) {
                width = size / 2;
                crop = static_cast<int8_t>(crushFont().size / 2);
            } else if (!afterName && wide() == size && !(rules.firstBracketKept && T.family == 1 && lineStart)) {
                narrow(wide() - wide() / 2);
            }
        }
        T.marks = 1;
    } else {
        afterName = false;
        T.marks = 0;
    }
    if (!stop) return;
    T.marks = cls == kCharStop ? 2 : 3;
    if (T.justify == 0 || wide() != (rules.markNeedsHalfWidth ? size : widthFound) || half || T.stopped) return;
    if (classOf(ch) == kCharStop && nextClass != kCharOpen && nextClass != 8 && nextClass != kCharStop &&
        nextClass != kCharMiddleDot) {
        narrow(wide() - size * (isComma(ch) ? T.commaKeep : T.closeKeep) / 100);
    } else if (nextClass != kCharOpen) {
        if (rules.roomBeforeQuestion && after == 0xff1f) {  // the question mark has room of its own at its left
            if (ch == 0x300d || ch == 0x300f) width = size * 0x4e / 100;
            else if (ch == 0xff09) width = size * 0x5a / 100;
        }
        if (T.nameState != 1 || ch != 0x3011)
            narrow(wide() - (ch == 0x300b ? size * 0x1e / 0x34 : ch == 0x300f ? size * 0x37 / 100 : size / 2));
    }
}

// Notes the space that comes next as one that can give way; the total counts what it keeps.
void TextLayoutRun::squeezeSpace(char16_t space) {
    const int total = T.squeezeTotal_, amount = T.size / 2 - T.size * 5 / 18;
    const int advance = advanceOf(fontFor(T.size, space), space);
    addSqueeze(space, T.count, amount, advance);
    T.squeezeTotal_ = total - amount + advance;
}

// Takes the character from the string. Between letters a space can give way too; a line break ends the line.
TextLayoutRun::Next TextLayoutRun::spacesAndLines() {
    if (T.justify != 0 && prev != 0 && T.rubyState_ == 0 && isSpace(ch) &&
        ((isHalfWidth(prev) && cls != kCharMark) || isCyrillic(prev))) {
        squeezeSpace(ch);
        in.takeKnown();
        return Next::kGoOn;
    }
    if (!charTaken) in.takeKnown();
    charTaken = false;
    if (ch == u'\r') return lineBreak(u'\n');
    if (ch == u'\n') return lineBreak(u'\r');
    return Next::kGoOn;
}

TextLayoutRun::Next TextLayoutRun::lineBreak(char16_t other) {
    T.newLineLater = false;
    if (!T.noNewLines && (T.count != 0 || !T.wrapped)) T.newLine = 1;
    if (in.at() == other) {
        in.skip();
        after = in.at();
    }
    if (T.scrolls && after == 0) {
        T.newLine = 1;
        return Next::kTextEnd;
    }
    T.wrapped = false;
    return Next::kLoop;
}

int TextLayoutRun::spaceAfterMark() const {
    const TextFont& font = fontFor(T.size, -1);
    return static_cast<int16_t>(font.size / 2 * T.size / font.size);
}

// Japanese puts a space behind ! and ? when the sentence goes on.
TextLayoutRun::Next TextLayoutRun::afterMark() {
    if (written() != kTextChinese && written() != 3 && classOf(ch) == kCharMark) {
        const auto lower = [](char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; };
        bool none = T.markKept_ || T.afterMark == 2 || (rules.noSpaceBeforeStar && written() == kTextEnglish && after == u'*');
        if (!none && T.language >= 0 && T.language < int(kMostLanguages))
            for (char16_t c : T.defaults_.noSpaceBefore[static_cast<size_t>(T.language)])
                if (lower(c) == lower(after)) none = true;
        if (!none) {
            if (ch != 0x266a) {
                if (T.nameState != 1) T.markSpace = T.afterMark ? -1 : 1;
            } else {
                const int before = classOf(prev);
                if (T.count > 0 && (before < kCharOpen || before > 9 || isHalfWidth(prev)) && before != kCharSpace)
                    T.markSpace = T.afterMark ? -1 : 1;
            }
        }
        return Next::kGoOn;
    }
    const int mark = T.markSpace;
    if (mark == 0) return Next::kGoOn;
    if (classOf(ch) == kCharSpace) {
        ch = kSpace;
        width = spaceAfterMark();
        if (written() == kTextEnglish && after == 0x266a) width = static_cast<int16_t>(width * 10 / 16);
        T.markSpace = 0;
    } else if ((ch != u'$' || after == u'[') && classOf(ch) != kCharClose) {
        if (mark > 0 || ch == kWideSpace) {
            ch = kSpace;
            width = spaceAfterMark();
            in.back();
        }
        T.markSpace = 0;
    }
    if (mark > 0 && T.justify != 0 && ((!T.afterMark && !T.markKept_) || (rules.afterMarkGives ? !isSpace(ch) : ch == kSpace)) && ch != u'$') {
        const int w = static_cast<int16_t>(width);
        const float full = static_cast<float>(w);
        const float kept = written() == kTextJapanese                     ? full * 0.5f
                           : startAtEntry != 0 && start0 == T.count ? full / 3.0f
                                                                    : full * 0.25f;
        const int total = T.squeezeTotal_;
        addSqueeze(ch, T.count, static_cast<int>(full - kept), w);
        if (rules.totalCountsKept) T.squeezeTotal_ = static_cast<int>(static_cast<float>(total) + kept);
    }
    T.markKept_ = false;
    return Next::kGoOn;
}

// Vertical text (CARTAGRA.exe): two digits, or two of ! and ?, stand side by side in one cell. A number of any other length
// goes one below the other.
void TextLayoutRun::groupDigits() {
    const auto digit = [](char16_t c) { return c >= u'0' && c <= u'9'; };
    const size_t at = in.pos();
    if (digit(ch) && (T.count == 0 || !isHalfWidth(prev) || prev == kSpace)) {
        const char16_t a = in.next(), b = in.next();
        if (!digit(a)) digitGroup = 1;
        else if (b != 0 && !digit(b)) digitGroup = 2;
    } else if (ch == u'!' || ch == u'?') {
        const char16_t a = in.next();
        if (a == u'!' || a == u'?') digitGroup = 2;
        else if (prev == u'!') digitGroup = 1;
    } else if (digitGroup != 0 && !digit(ch)) {
        digitGroup = 0;
    }
    in.seek(at);
}

// --- tags ---

// The second "@": the name is complete.
TextLayoutRun::Next TextLayoutRun::nameMark() {
    const size_t slot = static_cast<size_t>(T.slot);
    if (T.nameState == 0) {
        if (T.fullScreen) {
            T.nameState = 1;
            T.x = 0;
        }
    } else if (T.nameState == 1) {
        if (T.fullScreen) {
            if (!T.nameBeside) {
                T.nameCount[slot] = T.count;
                T.x += std::max(0, T.nameWidth - T.baseSize / 2 - T.x) + T.baseSize / 2;
                T.lineIndent = -T.x;
                T.startX[slot] = -T.x;
                clearSqueeze();
            } else {
                T.lineIndent = 0;
                T.startX[slot] = 0;
                T.quoteX = 0;
            }
        }
        T.size = T.baseSize;
        T.colour = T.baseColour;
        T.palette = T.basePalette;
        T.nameGlyphs = T.count;
        T.nameState = 2;
        if (T.skipName) {
            T.count = 0;
            T.tabIndent = T.lineIndent = T.x = T.indent;
            return Next::kLoop;
        }
        if (T.nameWidth != 0) {
            // the text begins at a column of its own, behind the name
            if (T.x < T.nameColumn) {
                setGlyph(g(T.count), kSpace, 0, T.nameColumn - T.x, T.family, T.size, spacing);
                T.x = T.nameColumn;
                ++T.count;
            }
            if (T.nameGap && T.x + T.baseSize / 4 < T.nameWidth) {
                setGlyph(g(T.count), kSpace, 0, T.baseSize / 4, T.family, T.size, spacing);
                T.x += T.baseSize / 4;
                ++T.count;
            }
            if (T.x < T.nameWidth) {
                g(0).gap = static_cast<int16_t>(T.nameWidth - T.x);
                T.x = T.nameWidth;
            }
            T.nameCount[slot] = T.count;
            T.lineIndent = -T.x;
            T.tabIndent = T.x;
            T.startX[slot] = -T.x;
            T.roomOf[slot] = T.limit;
        }
        if (!T.separateName && !T.nameBeside) {
            const int next = classOf(after);
            if ((next != kCharOpen || isHalfWidth(after)) && next != kCharSpace && !T.fullScreen) T.markSpace = 2;
        } else {
            T.newLine = 1;
        }
        if (T.wrapMode == -1 && T.nameBeside) T.limit -= T.baseSize / 2;
    }
    ch = 0;
    return Next::kLoop;
}

// "(n)" or "n".
int TextLayoutRun::bracketNumber() {
    if (in.at() != u'(') return in.number(0);
    in.skip();
    const int n = in.number(0);
    in.find(u')');
    in.skip();
    return n;
}

// $I: moves on to a column, or makes the place reached the indent of the lines that follow.
TextLayoutRun::Next TextLayoutRun::tabTag() {
    int mode = -1;
    if (in.startsWith(rules.tabDigitAlone ? u"0" : u"0{")) {
        in.skip();
        mode = 0;
    }
    if (in.startsWith(rules.tabDigitAlone ? u"1" : u"1{")) {
        in.skip();
        mode = 1;
    }
    if (in.startsWith(u"2")) {
        in.skip();
        mode = 2;
    }
    // The branches that go back to the loop at once leave the "I" as the character before the next one, as the exe does.
    if (in.at() == u'{') {
        T.x -= T.tabIndent;
        in.skip();
        int column;
        if (in.accept(u"MAX")) {
            column = T.width;
            if (in.accept(u"-") || (rules.tabSmallMinus && in.accept(u"\uFE63"))) column -= in.number(0);
        } else {
            column = in.number(T.x);
            if (T.tabScale != 0.0f) column = static_cast<int>(static_cast<float>(column) * T.tabScale);
        }
        in.find(u'}');
        in.skip();
        if (mode == -1) T.tabIndent = column;
        const int room = column - T.x;
        if (room > 0) {
            if (mode == -1 || mode == 0) {
                setGlyph(g(T.count), 0xff3f, 0, room, T.family, T.size, T.spacing);
                ++T.count;
                T.x += room;
            }
            if (mode == 1) {
                setGlyph(g(T.count), 0xff3f, 0, room / 2, T.family, T.size, T.spacing);
                ++T.count;
                g(T.lastTab_).gap = static_cast<int16_t>(room - room / 2);
                T.x += room;
                T.lastTab_ = T.count;
                return Next::kLoop;
            }
            if (mode == 2) {
                g(T.lastTab_).gap = static_cast<int16_t>(room);
                T.x += room;
                T.lastTab_ = T.count;
                return Next::kLoop;
            }
            T.lastTab_ = T.count;
            if (mode >= 0) return Next::kLoop;
        }
    } else {
        if (mode == 2) {
            T.lastTab_ = T.count;
            return Next::kLoop;
        }
        if (T.indent != 0) {
            T.tabIndent = T.x;
            return Next::kLoop;
        }
        T.x -= T.tabIndent;
        T.tabIndent = T.x;
    }
    T.lineIndent = 0;
    T.startX[static_cast<size_t>(T.slot)] = 0;
    clearSqueeze();
    ch = 0;
    return Next::kLoop;
}

// $C: (r,g,b,a), [rrggbb] or the number of a palette entry; nothing, () or [] for the text's own colour.
void TextLayoutRun::colourTag() {
    const char16_t kind = in.at();
    if (kind != u'(' && kind != u'[' && !(kind >= u'0' && kind <= u'9')) {
        T.colour = T.baseColour;
        return;
    }
    in.next();
    const auto pack = [](int a, int r, int gr, int b) {  // 0x140025ac0
        return (static_cast<uint32_t>(std::min(a, 0xff)) << 24) | (static_cast<uint32_t>(b) << 16) |
               (static_cast<uint32_t>(gr) << 8) | static_cast<uint32_t>(r);
    };
    uint32_t colour = 0;
    if (kind == u'(') {
        bool several = false;
        if (in.at() == u')') {
            T.palette = T.basePalette;
        } else {
            const int r = in.number(static_cast<uint8_t>(T.colour));
            if (in.accept(u",")) several = true;
            const int gr = in.number(static_cast<uint8_t>(T.colour >> 8));
            if (in.accept(u",")) several = true;
            const int b = in.number(static_cast<uint8_t>(T.colour >> 16));
            if (in.accept(u",")) several = true;
            colour = pack(in.number(0xff), r, gr, b);
            T.palette = 0;
        }
        if (!T.alphaColours) {
            T.colour = colour == 0 ? T.baseColour : colour;
        } else if (colour == 0 && !several) {
            T.colour = T.baseColour;
        } else {
            // only whether the text is visible counts
            const bool seen = (colour >> 24) != 0;
            if ((T.colour >> 24) != 0 && !seen) T.colour &= 0xffffff;
            else if ((T.colour >> 24) == 0 && seen) T.colour |= 0xff000000u;
        }
        in.find(u')');
        in.skip();
    } else if (kind == u'[') {
        if (in.at() == u']') {
            T.palette = T.basePalette;
        } else {
            const uint32_t rgb = in.hexNumber();
            colour = pack(0xff, (rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);
            T.palette = 0;
        }
        if (!T.alphaColours) T.colour = colour == 0 ? T.baseColour : colour;
        in.find(u']');
        in.skip();
    } else if (T.justify > 0) {
        T.palette = kind - u'0';
    }
}

// $S: size, letter spacing, vertical place, line spacing.
void TextLayoutRun::sizeTag() {
    const auto digit = [](char16_t c) { return c >= u'0' && c <= u'9'; };
    const auto digits = [&](int& to) {
        if (!digit(in.at())) return;
        to = 0;
        while (digit(in.at())) to = to * 10 + (in.next() - u'0');
    };
    T.raise = 0;
    int size = 0, gap = T.spacing;
    if (in.at() == u'U' || in.at() == u'M') T.raise = in.at() == u'U' ? TextGlyph::kRaiseTop : TextGlyph::kRaiseMiddle;
    if (in.at() == u'U' || in.at() == u'M' || in.at() == u'D') in.next();
    const bool bracket = in.at() == u'(';
    if (bracket) {
        in.skip();
        size = in.number(0);
        if (size < 0) {
            size = -size;
            T.family = 2;
        }
    } else if (digit(in.at())) {
        const int a = in.next(), b = in.next(), c = in.next();
        size = a * 100 + b * 10 + c - 0x14d0;
    }
    if (in.at() == u',') {
        in.skip();
        digits(gap);
        if (in.at() == u',') {
            in.skip();
            const bool minus = in.at() == u'-';
            if (minus) in.skip();
            digits(T.raise);
            if (minus) T.raise = -T.raise;
            if (in.at() == u',') {
                in.skip();
                digits(T.lineSpacing);
            }
        }
    }
    if (bracket) {
        in.find(u')');
        in.skip();
    }
    if (T.noSizeTag) return;
    if (size == 0) size = T.baseSize;
    if (T.justify <= 0) return;
    if (T.rubyState_ == 1) {
        T.rubySize = size;
        T.rubyPitch = gap + size;
        return;
    }
    T.size = size;
    T.spacing = gap;
    if (T.count == 0) cur().height = static_cast<int16_t>(size);
}

// $A: 0 left, 1 centre, 2 right, then the same for the height.
void TextLayoutRun::alignTag() {
    const auto digit = [&] { return in.at() >= u'0' && in.at() <= u'9'; };
    int align = 0;
    const bool bracket = in.at() == u'(';
    if (bracket) in.skip();
    if (digit()) {
        align = in.next() - u'0';
        if (in.at() == u',') {
            in.skip();
            if (digit()) {
                const char16_t c = in.next();
                if (c <= u'2') T.verticalAlign = c - u'0';
                if (in.at() == u',') {
                    in.skip();
                    if (digit() || (rules.minusInAlign && in.at() == u'-')) T.verticalLines = in.number(0);
                }
            }
        }
    }
    if (bracket && in.at() == u')') in.skip();
    if (T.rubyState_ == 2) {
        T.rubyAlign = static_cast<int8_t>(align);
    } else if (align == 0) {
        T.lineAlign = 0;
    } else if (align == 1) {
        if (T.noCentreTag) return;
        T.lineAlign = 1;
        T.x -= std::abs(T.lineIndent);
        T.nameCount[static_cast<size_t>(T.slot)] = -1;
        T.lineIndent = 0;
        T.tabIndent = 0;
    } else if (align == 2) {
        T.lineAlign = 2;
    }
}

TextLayoutRun::Next TextLayoutRun::tag() {
    if (ch == u'\t') {
        if (!T.tabKeepsWords) {
            T.lineAlign = 2;
        } else if (wordMark) {
            wordMark = false;
        } else {
            wordMark = true;
            wordMarkPos = in.pos();
            wordMarkCount = T.count;
        }
        return Next::kLoop;
    }
    if (rules.vertical && T.family == 1) groupDigits();
    if (ch == u'@') return nameMark();
    if (T.scrolls || ch != u'$') return T.stopped ? Next::kLoop : iconTag();

    in.back();
    in.next();
    ch = in.next();
    switch (ch) {
        case u'I': return tabTag();
        case u'C': colourTag(); break;
        case u'S': sizeTag(); break;
        case u'A': alignTag(); break;
        case u't':
            if (T.fullScreen) {
                T.nameState = 1;
                T.x = 0;
            }
            break;
        case u'b':
            if (T.rubyState_ != 0 && T.justify > 0) T.rubyWhole_ = true;
            break;
        case u'e': {
            float length = 2.0f;
            if (in.at() == u'(') {
                in.skip();
                length = in.real();
                in.find(u')');
                in.skip();
            }
            ch = kDash;
            width = static_cast<int>(static_cast<float>(T.baseSize) * length * 0.45f);
            if (!rules.dashTagWraps) return output();
            // treated like a character that was just read
            need = width;
            width &= 0xffff;
            charTaken = true;
            return Next::kFitAgain;
        }
        case u'n':
            if (!T.noNewLines) T.newLine = 1;
            break;
        case u'd':
            ch = 0;
            if (T.nameState == 1) {
                T.nameState = 2;
                afterName = true;
                if (T.justify == 0 || !T.nameBeside) {
                    // the text follows on the same line, behind a space unless it begins with a bracket
                    T.size = T.baseSize;
                    char16_t c = in.take();
                    if (c == u'$' && in.accept(u"C[]")) c = in.next();
                    in.back();
                    if (c == u'$' || (classOf(c) == kCharOpen && !isHalfWidth(c))) return Next::kLoop;
                    ch = kSpace;
                    width = spaceTagWidth();
                    return iconTag();
                }
            }
            if (!T.newLineTagIsSpace) {
                if (T.noNewLines) return iconTag();
                T.newLine = 2;
                return Next::kLoop;
            }
            ch = kSpace;
            width = spaceTagWidth();
            return iconTag();
        case u'T': in.next(); break;
        case u'w': cur().partStart = true; break;
        case u'W': {
            const bool bracket = in.at() == u'(';
            if (bracket) in.skip();
            int unit = 1;
            if (in.at() == u'c' || in.at() == u'C') {
                unit = T.size;
                in.skip();
            }
            const float n = in.real();
            if (bracket) {
                in.find(u')');
                in.skip();
            }
            T.limit = n == 0.0f ? T.width : static_cast<int>(static_cast<float>(unit) * n);
            break;
        }
        case u'j': {
            const char16_t c = in.next();
            T.wrapMode = c == u'1' ? 1 : c == u'2' ? 2 : 0;
            break;
        }
        case u'?': case u'!': case 0xff1f: case 0xff01: {
            // the mark without the space behind it
            T.markKept_ = true;
            T.markSpace = 0;
            const TextFont& font = fontFor(T.size, ch);
            width = ((font.size / 2 + static_cast<int8_t>(advanceOf(font, ch)) * T.size) / font.size) & 0xffff;
            after = in.at();
            in.seek(charStart);
            in.takeKnown();
            return Next::kFitAgain;
        }
        case u'K':
            T.tagK = bracketNumber();
            if (T.tagK != 0) T.tagKLast = T.tagK;
            break;
        case u'L': T.underline = in.number(0); break;
        case u'l':
            if (in.accept(u"ang(")) {
                const char16_t c = in.next();
                T.language = c == u'e' ? kTextEnglish : c == u'j' ? kTextJapanese : c == u'z' ? rules.chinese() : entryLanguage;
                if (c != u')') {
                    in.find(u')');
                    in.skip();
                }
            }
            break;
        case u's':
            T.italic = false;
            if (in.at() == u'(') {
                in.skip();
                for (char16_t c = in.next(); c != 0 && c != u')'; c = in.next())
                    if (c == u'i') T.italic = true;
            }
            break;
        case u'<': {
            const int percent = bracketNumber();
            if (T.count > 0 && isSpace(g(T.count - 1).ch)) {
                TextGlyph& last = g(T.count - 1);
                const int old = last.width;
                last.width = static_cast<int16_t>(old * percent / 100);
                T.x -= old - last.width;
            }
            break;
        }
        case 0xa0:
            if (!rules.spaceTagNoBreak) return iconTag();
            [[fallthrough]];
        case u' ':
            width = spaceTagWidth();
            return iconTag();
        case u'>': {
            const float part = static_cast<float>(bracketNumber()) / 100.0f;
            if (!isSpace(in.at())) break;
            ch = in.takeAny();
            const TextFont& font = fontFor(T.size, -1);
            width = static_cast<int>(static_cast<float>(advanceOf(font, kSpace) * T.size / font.size) * part + 0.5f);
            return iconTag();
        }
        case u'[':
            T.rubyState_ = 1;
            if (!T.noRuby && T.justify > 0) {
                T.rubyFirst_ = T.count;
                T.rubyX_ = T.x;
                T.rubyCount_ = 0;
                T.rubyAlign = -1;
                T.rubyWhole_ = false;
            }
            break;
        case u'/':
            if (T.rubyState_ != 0) T.rubyState_ = 2;
            if (T.noRuby || T.justify < 0) in.find(u"$]");
            break;
        case u']':
            if (T.rubyState_ != 0 && T.justify > 0 && !T.noRuby) return endRuby();
            T.rubyState_ = 0;
            break;
        case 0x30fb:
            width = T.size / 2;
            crop = static_cast<int8_t>(fontFor(T.size, ch).size * 0x1e / 100);
            return iconTag();
        default: return iconTag();
    }
    ch = 0;
    return Next::kLoop;
}

// --- glyphs ---

// Puts a cell of an icon sheet into the line; without a sheet, a blank as wide as a character.
void TextLayoutRun::putIcon(char16_t index, int slot) {
    TextGlyph& glyph = g(T.count);
    TextLine& l = cur();
    if (!T.icons[static_cast<size_t>(slot)].loaded) {
        setGlyph(glyph, kWideSpace, crop, static_cast<int16_t>(width), T.family, T.size, T.spacing);
    } else {
        setIcon(glyph, index, slot, T.icons[static_cast<size_t>(slot)], T.size, T.spacing);
        glyph.marks = static_cast<uint8_t>((glyph.marks & ~TextGlyph::kPalette) | (T.palette & TextGlyph::kPalette));
        l.icons = T.icons;
    }
    glyph.colour = T.colour;
    glyph.marks = static_cast<uint8_t>((glyph.marks & ~TextGlyph::kKeep) |
                                       (T.rubyState_ != 0 && T.rubyWhole_ ? TextGlyph::kKeep : 0));
    if (l.height < T.size) l.height = static_cast<int16_t>(T.size);
    T.x += glyph.width + spacing;
    ++T.count;
    T.wrapped = false;
    lineDone = true;
    T.written = true;
}

// A full-width number sign, A, B or C and two digits, all full width: cell `nn` of the first, second or third sheet.
TextLayoutRun::Next TextLayoutRun::iconTag() {
    if (rules.quoteClosesOnOutput) closeQuote();
    ++taken;
    if (ch != 0xff03) return output();
    int slot = -1;
    if (in.at() == 0xff21) slot = 0;
    if (in.at() == 0xff22) slot = 1;
    if (in.at() == 0xff23) slot = 2;
    if (slot < 0) {  // nothing is drawn for it
        T.wrapped = false;
        lineDone = true;
        T.written = true;
        return Next::kLoop;
    }
    in.skip();
    int index = 0;
    for (int i = 0; i < 2; ++i) index = index * 10 + in.take() - 0xff10;
    putIcon(static_cast<char16_t>(index), slot);
    return Next::kLoop;
}

// Puts the character into the line, or among the ruby characters.
TextLayoutRun::Next TextLayoutRun::output() {
    const TextIcons& icons = T.icons[0];
    if (icons.first <= ch && ch < icons.count + icons.first && T.justify > 0) {
        putIcon(static_cast<char16_t>(ch - icons.first), 0);
        return Next::kLoop;
    }
    const uint8_t underline = static_cast<uint8_t>(T.justify > 0 ? T.underline : 0);
    if (T.rubyState_ == 2) {
        if (!T.noRuby && T.justify > 0) {
            const int size = T.rubySize;
            const TextFont& font = T.rubyFont ? *T.rubyFont : fontFor(size, ch);
            const int kern = T.fonts_->kern(ch, after, size, T.language, font.vertical);
            int w = static_cast<int16_t>(width) * size / T.size;
            const int advance = advanceOf(font, ch);
            if (advance != size) w = advance;
            if (static_cast<size_t>(T.rubyCount_) >= T.rubyTemp_.size()) fail("too many ruby characters");
            TextGlyph& glyph = T.rubyTemp_[static_cast<size_t>(T.rubyCount_)];
            setGlyph(glyph, ch, static_cast<int8_t>(crop) * size / T.size, w, 0, size, T.spacing);
            glyph.ruby = static_cast<int8_t>(T.rubyFirst_ - T.count);
            glyph.kern = static_cast<int8_t>(kern);
            glyph.style &= 0xfb;
            glyph.colour = (T.rubyColour >> 24) != 0 ? T.rubyColour : T.colour;
            glyph.underline = underline;
            ++T.rubyCount_;
        }
    } else if (!(ch == kWideSpace && T.skipWideSpaces) &&
               !(T.lowLineBlank && ch == 0xff3f && (T.dropLowLines == 1 || (T.dropLowLines == 2 && T.fullScreen)))) {
        const int kern = T.justify != 0 ? static_cast<int8_t>(T.fonts_->kern(ch, after, T.size, T.language, fontFor(T.size, ch).vertical)) : 0;
        TextGlyph& glyph = g(T.count);
        TextLine& l = cur();
        const bool seen = (T.colour >> 24) != 0;
        setGlyph(glyph, seen ? ch : kSpace, seen ? crop : 0, static_cast<int16_t>(width), T.family, T.size, spacing);
        glyph.kern = static_cast<int8_t>(kern);
        glyph.colour = T.colour;
        if (T.rubyState_ != 0 && T.rubyWhole_) glyph.marks |= TextGlyph::kKeep;
        glyph.style &= 0xfb;
        glyph.underline = underline;
        if (l.height < T.size) l.height = static_cast<int16_t>(T.size);
        if (digitGroup == 0) {
            T.x += glyph.width - kern + spacing;
        } else {
            // side by side: the first one takes the cell, the second none
            glyph.style |= TextGlyph::kSideways;
            if (digitGroup == 1 || (T.count > 0 && (g(T.count - 1).style & TextGlyph::kSideways) != 0)) {
                glyph.width = glyph.size;
                T.x += glyph.size + spacing;
            } else {
                glyph.width = 0;
            }
        }
        glyph.raise = static_cast<int8_t>(T.raise);
        glyph.style = static_cast<uint8_t>((glyph.style & ~3) | (T.italic ? TextGlyph::kItalic : 0) |
                                           (T.markKept_ ? TextGlyph::kNoSpaceAfter : 0));
        if (T.nameState == 1) {
            if (T.size < T.baseSize) glyph.raise = TextGlyph::kRaiseMiddle;
        } else if (cls == kCharOpen && T.count == 0 && T.quoteIndent && T.quoteX == 0) {
            T.quoteX = T.x;
        }
        if (spacing != 0 && ch - 0x3041u < 0xb6) slack += spacing;
        ++T.count;
    }
    T.wrapped = false;
    lineDone = true;
    T.written = true;
    return Next::kLoop;
}

// --- ruby ---

// "_" and "/" among the ruby characters are not drawn: they say where the ruby may be cut when its base goes over the end
// of a line ("_" once per base character, "/" for a single place).
bool TextLayoutRun::rubyMark(int i) const {
    const char16_t c = T.rubyTemp_[static_cast<size_t>(i)].ch;
    return c == u'_' || c == u'/';
}

// Sets the ruby characters behind each other from `x` on.
void TextLayoutRun::spreadRuby(float x, float extra) {
    for (int i = 0; i < T.rubyCount_; ++i) {
        if (rubyMark(i)) continue;
        TextGlyph& r = T.rubyTemp_[static_cast<size_t>(i)];
        r.x = static_cast<int16_t>(static_cast<int>(x));
        x += static_cast<float>(r.width) + extra - static_cast<float>(r.kern);
    }
}

// Looks at the base ("$[base$/ruby$]") when its end is reached: how much of it fits on the line. Returns the width of
// the part that stays, 0 when all of it does; `keep` = how many characters that part has.
int TextLayoutRun::splitRubyBase(int& keep, int& end) {
    const int first = T.rubyFirst_, limit = slack + T.limit + T.squeezeTotal_;
    keep = -1;
    end = T.rubyX_;
    for (int i = first; i < T.count; ++i) {
        if (g(i).width + end <= limit) {
            end += spacing + g(i).width;
            continue;
        }
        int part = end - T.rubyX_;
        keep = i - first;
        while (keep > 0 && startLevel(g(first + keep).ch) != 0) {
            part -= g(first + keep).width;
            --keep;
        }
        if (part != 0) return part;
        break;
    }

    // All of it fits. The character behind it may still be one that must not begin a line.
    const char16_t next = in.at();
    const int half = fontFor(T.size, u']').size / 2, cell = fontFor(T.size, -1).size;
    const int advance = static_cast<int8_t>(advanceOf(fontFor(T.size, next), next));
    const int nextWidth = static_cast<int16_t>((half + advance * T.size) / cell);
    if (!T.rubyWhole_ && startLevel(next) != 0 && limit < nextWidth + end) {
        keep = T.count - first - 1;
        return end - g(first + keep).width - T.rubyX_;
    }
    if (limit < nextWidth + end) {
        TextGlyph& last = g(T.count - 1);
        const char16_t c = last.ch;
        if ((classOf(c) == kCharClose || classOf(c) == kCharStop) && !isHalfWidth(c) && last.width == last.size) {
            int less;
            if (c == 0x300b) {
                last.width = static_cast<int16_t>(last.size * 0x16 / 0x34);
                last.srcWidth = static_cast<uint8_t>(last.size * 0x16 / 0x34);
                less = last.size - last.width;
            } else if (rules.ownBrackets && (c == 0x300d || c == 0x300f || c == 0xff09)) {
                last.width = static_cast<int16_t>(last.size * (c == 0xff09 ? 0x12 : 0x14) / 0x30);
                last.srcWidth = static_cast<uint8_t>(last.width);
                less = last.size - last.width;
            } else {
                less = last.size >> 1;
                last.width = static_cast<int16_t>(less);
                last.srcWidth = static_cast<uint8_t>(fontFor(T.size, c).size / 2);
            }
            T.x -= less;
        }
    }
    if (startLevel(next) == 0) T.rubyWhole_ = false;
    return 0;
}

// "$]": puts the ruby characters above their base. In the line they come before it, with their place from the base's
// left edge as x and `ruby` counting back to it.
TextLayoutRun::Next TextLayoutRun::endRuby() {
    const int first = T.rubyFirst_, rubies = T.rubyCount_;
    int keep, end;
    int part = splitRubyBase(keep, end);
    if (T.rubyWhole_) part = 0;

    const int bases = T.count - first;
    // The exe keeps the base in a buffer of the whole call, and with "$A4" and more ruby than base characters it reads
    // what an earlier group left behind this one's.
    std::vector<TextGlyph>& base = rubyBase;
    base.resize(std::max(base.size(), static_cast<size_t>(std::max(bases, rubies)) + 1));
    for (int i = 0; i < bases; ++i) base[static_cast<size_t>(i)] = g(first + i);
    int baseWidth = 0;
    for (int i = 0; i < bases; ++i) {
        const TextGlyph& b = base[static_cast<size_t>(i)];
        baseWidth += b.size * T.spacing / T.baseSize + b.width - b.kern;
    }

    const float extra = static_cast<float>(T.rubyPitch - T.rubySize);
    int rubyWidth = 0, letters = 0, slash = 0;
    bool perCharacter = false;
    for (int i = 0; i < rubies; ++i) {
        const TextGlyph& r = T.rubyTemp_[static_cast<size_t>(i)];
        if (r.ch == u'_') {
            perCharacter = true;
        } else if (r.ch == u'/') {
            slash = i;
        } else {
            rubyWidth = static_cast<int>(static_cast<float>(r.width) + extra + static_cast<float>(rubyWidth));
            ++letters;
        }
    }
    rubyWidth = static_cast<int>(static_cast<float>(rubyWidth) - extra);

    // Where the ruby characters go.
    bool tight = false;  // the ruby is wider than its base and the line is full
    if (T.rubyAlign == 1) {
        spreadRuby(0.0f, extra);
    } else if (T.rubyAlign == 2) {
        spreadRuby(static_cast<float>(baseWidth - rubyWidth), extra);
    } else if (T.rubyAlign == 4) {
        // one above each base character, or spread over the base
        const int each = baseWidth - base[0].width - rubyWidth - T.rubySize;
        if (bases == letters || each > 0) {
            float x = static_cast<float>((base[0].width - T.rubySize) / 2);
            for (int i = 0; i < rubies; ++i) {
                if (rubyMark(i)) continue;
                T.rubyTemp_[static_cast<size_t>(i)].x = static_cast<int16_t>(static_cast<int>(x));
                const TextGlyph& b = base[static_cast<size_t>(i)];
                const int room = bases == letters ? b.size * T.spacing / T.baseSize : each / rubies;
                x += static_cast<float>(room + b.width - b.kern);
            }
        }
    } else if (T.rubyAlign == -1 && (baseWidth - rubyWidth) / 2 + T.rubyOverhang + T.rubyX_ < 0) {
        spreadRuby(static_cast<float>(-(T.rubyX_ + T.rubyOverhang)), extra);
    } else if (part != 0 || end < T.limit || rubyWidth <= baseWidth) {
        spreadRuby(static_cast<float>((baseWidth - rubyWidth) / 2), extra);
    } else {
        int left = T.rubyOverhang - rubyWidth;
        if (rubyWidth - baseWidth < T.rubyOverhang) left = (rubyWidth - baseWidth) / 2 - rubyWidth;
        spreadRuby(static_cast<float>(left + baseWidth), extra);
        tight = true;
    }

    // The ruby character that begins the next line, and how far the ones before it move to the left.
    int cutAt = -1, cut = 0;
    if ((part == 0 || tight) && !(baseWidth + T.rubyX_ <= T.limit || T.rubyWhole_)) {
        squeeze(baseWidth - T.limit + T.rubyX_, 0);
    } else {
        if (part != 0 && !tight && bases > 1) cutAt = cutRuby(end, keep, slash, perCharacter);
        if (part > 0 && T.limit < part + T.rubyX_) squeeze(part - T.limit + T.rubyX_, 0);
        if (cutAt >= 0) {
            const TextGlyph& r = T.rubyTemp_[static_cast<size_t>(cutAt)];
            cut = r.width + r.x - T.limit + T.rubyX_;
        }
    }

    if (T.limit < end) moveRubyX(baseWidth);
    const int breakAt = insertRuby(bases, keep, part, cutAt, cut, baseWidth);
    const int inserted = rubyInserted;

    if (!T.rubyWhole_) {
        if (breakAt != 0) {
            T.rubyCarry_ = T.count - breakAt;
            T.count = breakAt;
            T.wrap = true;
        }
    } else if (T.limit + slack + T.squeezeTotal_ < T.rubyX_ + baseWidth) {
        // The group stays together and goes to the next line.
        if (T.rubyAlign == -1) {
            // (the exe looks for the marks among the characters of the line, where they are gone)
            const auto mark = [&](int i) { return g(first + i).ch == u'_' || g(first + i).ch == u'/'; };
            const auto step = [&](int i) {
                const TextGlyph& r = T.rubyTemp_[static_cast<size_t>(i)];
                return static_cast<float>(r.width) + extra - static_cast<float>(r.kern);
            };
            int sum = 0;
            for (int i = 0; i < rubies; ++i)
                if (!mark(i)) sum = static_cast<int>(step(i) + static_cast<float>(sum));
            const auto place = [&](float x) {
                for (int i = 0; i < rubies; ++i) {
                    if (mark(i)) continue;
                    g(first + i).x = static_cast<int16_t>(static_cast<int>(x));
                    x += step(i);
                }
            };
            place(static_cast<float>((baseWidth - sum) / 2));
            if ((baseWidth - sum) / 2 + T.rubyOverhang < 0) place(static_cast<float>(-T.rubyOverhang));
        }
        if (classOf(g(first + inserted).ch) == kCharOpen)
            for (int i = 0; i < inserted; ++i)
                g(first + i).x = static_cast<int16_t>(g(first + i).x - (g(first + inserted).size >> 1));
        T.rubyCarry_ = T.count - first;
        T.count = first;
        for (int i = first - 1; i > 0 && endLevel(g(i).ch) != 0; --i) {
            ++T.rubyCarry_;
            --T.count;
        }
        T.x -= baseWidth;
        if (T.rubyCarry_ - inserted < 4 ||
            (slack - T.rubyX_ + T.limit + T.squeezeTotal_ < T.baseSize * 3 && written() != kTextEnglish))
            T.wrap = true;
        else
            T.newLine = 1;
    }
    g(T.count - 1).marks |= TextGlyph::kBreak;
    T.rubyState_ = 0;
    ch = 0;
    return Next::kLoop;
}

// The first ruby character that goes to the next line with the rest of the base; -1 = none.
int TextLayoutRun::cutRuby(int end, int keep, int slash, bool perCharacter) {
    const int rubies = T.rubyCount_, over = std::max(end - T.limit, 0);
    int at = -1;
    for (int i = 0; i < rubies && at < 0; ++i) {
        const TextGlyph& r = T.rubyTemp_[static_cast<size_t>(i)];
        if (!rubyMark(i) && T.limit + over <= r.width + r.x + T.rubyX_) at = i;
    }
    if (at < 0) {
        const char16_t next = in.take();
        in.back();
        if (startLevel(next) != 0)
            for (int i = 0; i < rubies - 1; ++i)
                if (!rubyMark(i)) at = i;
    }
    if (at < 0 || at >= rubies) return at;
    if (perCharacter) {
        int seen = 0;
        for (int i = 0; i < rubies; ++i)
            if (T.rubyTemp_[static_cast<size_t>(i)].ch == u'_' && ++seen >= keep) return i;
        return rubies;
    }
    if (slash != 0) return slash;
    while (at > 0 && startLevel(T.rubyTemp_[static_cast<size_t>(at)].ch) != 0) --at;
    return at;
}

// The line is stretched later: works out where the base will begin then.
void TextLayoutRun::moveRubyX(int baseWidth) {
    const int from = std::max(T.nameCount[static_cast<size_t>(T.slot)], 0);
    int gap = 0, dashes = 0, emDashes = 0;
    T.rubyX_ = 0;
    for (int i = from; i < T.rubyFirst_; ++i) {
        T.rubyX_ += gap;
        gap = 0;
        TextGlyph& glyph = g(i);
        if (glyph.ch == kDash) {
            if (dashes == 0 && glyph.width != glyph.size)
                glyph.x = static_cast<int16_t>(glyph.x + glyph.width - glyph.size);
            ++dashes;
        } else {
            dashes = 0;
        }
        if (rules.emDashJoins && glyph.ch == kEmDash) {
            const int advance = advanceOf(fontFor(T.baseSize, kEmDash), kEmDash);
            if (emDashes == 0 && glyph.width != advance)
                glyph.x = static_cast<int16_t>(glyph.x + glyph.width - advance);
            ++emDashes;
        } else {
            emDashes = 0;
        }
        if (glyph.ruby == 0) {
            T.rubyX_ += glyph.width;
            gap = glyph.gap + (glyph.spacing - glyph.kern);
        }
    }
    float share = static_cast<float>(T.limit - baseWidth - T.rubyX_);
    int gaps = 0;
    for (int i = from; i < T.count - 1; ++i) {
        if (g(i).ch == kThreeDots)
            while (g(i + 1).ch == kThreeDots) ++i;
        const char16_t c = g(i).ch;
        if ((c == 0xff3f && T.lowLineBlank) || (isHalfWidth(c) && c != kSpace)) continue;
        if (isFullAlnum(c) && isFullAlnum(g(i + 1).ch)) continue;
        if ((T.lineIndex != firstLine || openIndex <= i) && g(i).ruby == 0) ++gaps;
    }
    if (gaps != 0) share /= static_cast<float>(gaps);
    if (share <= static_cast<float>(T.size / 8) && share > 0.0f) T.rubyX_ = T.limit - baseWidth;
}

// Writes the ruby characters and the base behind each other into the line, both in two parts when the base is cut.
// Returns the number of glyphs that stay on this line, 0 = all of them.
int TextLayoutRun::insertRuby(int bases, int keep, int part, int cutAt, int cut, int baseWidth) {
    const int first = T.rubyFirst_, rubies = T.rubyCount_;
    const float pitch = static_cast<float>(T.rubyPitch);
    const auto ruby = [&](int i) -> TextGlyph& {
        if (static_cast<size_t>(i) >= T.rubyTemp_.size()) fail("too many ruby characters");
        return T.rubyTemp_[static_cast<size_t>(i)];
    };
    const auto baseAt = [&](int i) -> const TextGlyph& { return rubyBase[static_cast<size_t>(i)]; };
    // the squeeze entries of the glyphs from `from` to `to` move along
    const auto shift = [&](int from, int to, int by) {
        for (TextLayout::Squeeze& e : T.squeeze_)
            if (e.glyph >= from && e.glyph < to) e.glyph = static_cast<int16_t>(e.glyph + by);
    };
    const int gap = T.size * T.spacing / T.baseSize;
    T.count = first;
    int breakAt = 0, back = 0, inserted = 0, r = 0;
    for (int b = 0; b < bases; ++b) {
        if (part != 0 && keep == b) breakAt = T.count;
        for (; r < rubies; ++r) {
            if (rubyMark(r)) continue;
            if (cutAt != -1 && cutAt <= r) {
                if (T.count > 0 && cutAt >= 0 && back == 0) back = ruby(r).x - T.rubySize / 4;
                inserted = 0;
                break;
            }
            TextGlyph& to = g(T.count);
            to = ruby(r);
            if (cut != 0) to.x = static_cast<int16_t>(to.x - cut);
            if (cutAt >= 0) {
                if (T.rubyAlign == 4 || cutAt == 1) {
                    float x = 0.0f;
                    for (int i = 0; i < inserted; ++i) x += static_cast<float>(baseAt(i).width - baseAt(i).kern + gap);
                    to.x = static_cast<int16_t>(
                        static_cast<int>(static_cast<float>((baseAt(inserted).width - T.rubySize) / 2) + x));
                } else {
                    int letters = 0;
                    for (int i = 0; i < cutAt; ++i)
                        if (ruby(i).ch != u'_') ++letters;
                    const float width = static_cast<float>(letters) * pitch;
                    float room = static_cast<float>(part) - width;
                    if (width < static_cast<float>(T.rubyOverhang + part)) room *= 0.5f;
                    to.x = static_cast<int16_t>(static_cast<int>(room + static_cast<float>(inserted) * pitch));
                    to.ruby = static_cast<int8_t>(-keep);
                }
            }
            ++T.count;
            ++inserted;
        }
        shift(first, inserted + first, inserted);

        if (b == keep && r < rubies) {
            // the rest of the ruby belongs to the part on the next line
            const int before = inserted, start = T.count, rest = rubies - r;
            shift(r + T.count, T.count + rubies, rest);
            int letters = 0;
            for (int i = r; i < rubies; ++i)
                if (!rubyMark(i)) ++letters;
            for (int i = r; i < rubies; ++i) {
                if (rubyMark(i)) continue;
                TextGlyph& to = g(T.count);
                to = ruby(i);
                if (back != 0) to.x = static_cast<int16_t>(to.x - back);
                if (cutAt >= 0 && keep != 0) {
                    if (T.rubyAlign == 4 || rest == 1) {
                        float x = 0.0f;
                        for (int k = 0; k < inserted; ++k) x += static_cast<float>(baseAt(k).kern + baseAt(k).width);
                        to.x = static_cast<int16_t>(
                            static_cast<int>(static_cast<float>((baseAt(inserted).width - T.rubySize) / 2) + x));
                    } else {
                        const int width = static_cast<int>(static_cast<float>(letters) * pitch);
                        const float x = static_cast<float>(inserted) * pitch;
                        const int room = baseWidth - part;
                        to.x = static_cast<int16_t>(
                            T.rubyOverhang + room < width
                                ? static_cast<int>(x)
                                : static_cast<int>(static_cast<float>((room - width) / 2) + x));
                        to.ruby = static_cast<int8_t>(to.ruby + keep);
                    }
                }
                ++T.count;
                ++inserted;
            }
            r = rubies;
            shift(start + before, inserted - before + start, inserted - before);
            T.rubySplit = true;
        }

        g(T.count) = baseAt(b);
        if (T.justify != 0 && b != 0 && isSpace(baseAt(b).ch) &&
            (isHalfWidth(baseAt(b - 1).ch) || isCyrillic(baseAt(b - 1).ch)))
            squeezeSpace(baseAt(b).ch);
        ++T.count;
    }
    rubyInserted = inserted;
    return breakAt;
}

// --- the end ---

// Closes the last line and gives all new lines their places, and the glyphs theirs.
void TextLayoutRun::finish(bool textEnd) {
    if (textEnd && !lineDone) {
        if (cur().partStart) T.partPending = true;
        T.language = entryLanguage;
        return;
    }
    if (T.x != 0) T.x += g(T.count - 1).kern - lastSpacing;
    T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    T.roomOf[static_cast<size_t>(T.slot)] = T.limit;
    if (T.count > 0) {
        TextGlyph& last = g(T.count - 1);
        int full = last.size;
        if (rules.endMarkByFont) {  // the width the mark has when nothing narrowed it
            full = fontFor(last.size, last.ch).advanceOf(last.ch, rules.asOfThree(T.fonts_->language));
            if (isComma(last.ch)) full = static_cast<int>(static_cast<float>(last.size) * 0.85f);
        }
        if (isStopMark(last.ch) && !isHalfWidth(last.ch) && last.width == full) {
            last.width = static_cast<int16_t>(last.size >> 1);
            last.srcWidth = static_cast<uint8_t>(fontFor(last.size, last.ch).size / 2);
            T.x -= last.size >> 1;
            if (!T.squeeze_.empty() && T.squeeze_.back().glyph == T.count - 1) {
                T.squeezeTotal_ -= T.squeeze_.back().amount;
                T.squeeze_.pop_back();
            }
        }
        squeeze(0, slack);
    }
    T.glyphTotal += T.count - start0;
    TextLine& l = cur();
    l.mainGlyphs = static_cast<int16_t>(T.count);
    l.fullScreen = T.fullScreen;
    l.nameBeside = T.nameBeside;
    l.spacing = static_cast<int8_t>(T.lineSpacing);
    l.rubyHeight = static_cast<int8_t>(T.rubyHeight);
    if (T.paletteColours != nullptr) l.palette = T.paletteColours;
    if (T.justify != 0) {
        l.mainGlyphs = 0;
        for (int i = 0; i < T.count; ++i)
            if (g(i).ruby == 0) ++l.mainGlyphs;
    }
    l.lowLineBlank = T.lowLineBlank;
    l.glyphs = static_cast<int16_t>(T.count);
    l.align = static_cast<int8_t>(T.lineAlign < 0 ? T.align : T.lineAlign);
    if (T.lineIndex == T.lineCount && T.lineCount < T.maxLines) ++T.lineCount;

    measureLines();
    int above = heightStart;
    for (int i = firstLine; i < T.lineCount; ++i) {
        TextLine& line = T.lines_[static_cast<size_t>(slotOf(i))];
        if (line.width != 0) placeLine(line, i, above);
        above += line.height + line.spacing;
        const TextGlyph last = glyphOf(line, line.glyphs - 1);
        line.width = static_cast<int16_t>(last.width + last.x);
    }
    // (The exe takes the line by its number, not by its place in the ring.)
    if (rules.goesOnAtPlacedEnd && T.lineCount > 0) T.x = T.lines_[static_cast<size_t>(T.lineCount - 1)].width;
    if (T.separateName && T.nameState != 0 && more == 0 && !T.fullScreen) placeNameLine();
    T.language = entryLanguage;
}

int TextLayoutRun::slotOf(int line) const {
    // The exe goes round once only; a line further off than that is outside its array.
    const int k = (line + T.ringStart) % T.maxLines;
    return k < 0 ? k + T.maxLines : k;
}

TextGlyph& TextLayoutRun::glyphOf(const TextLine& line, int n) {
    static thread_local TextGlyph nothing;
    const int64_t i = static_cast<int64_t>(line.first) + n;
    if (i < 0 || !line.placed) return nothing = TextGlyph{};
    if (static_cast<size_t>(i) >= T.pool_.size()) fail("text line longer than its glyph store");
    return T.pool_[static_cast<size_t>(i)];
}

// The widths and heights. A line of dashes is drawn through, so dashes are made as wide as their cell.
void TextLayoutRun::measureLines() {
    int y = 0;
    if (firstLine > 0) {
        const TextLine& before = T.lines_[static_cast<size_t>(slotOf(firstLine - 1))];
        y = before.y + T.lineSpacing + T.lineHeight(before);
    }
    for (int i = firstLine; i < T.lineCount; ++i) {
        const size_t slot = static_cast<size_t>(slotOf(i));
        TextLine& line = T.lines_[slot];
        line.width = 0;
        line.boxWidth = static_cast<int16_t>(T.width);
        line.language = static_cast<int8_t>(rules.lineLanguageAtStart ? entryLanguage : T.language);
        line.underlineOffset = T.underlineOffset;
        int gap = 0, dashes = 0, emDashes = 0;
        for (int n = std::max(T.nameCount[slot], 0); n < line.glyphs; ++n) {
            line.width = static_cast<int16_t>(line.width + gap);
            gap = 0;
            TextGlyph& glyph = glyphOf(line, n);
            const bool stays = rules.firstDashCounts && i == firstLine && n < start0;  // placed by the call before
            if (stays) {
            } else if (glyph.ch == kDash) {
                if (dashes == 0 && glyph.width != glyph.size)
                    glyph.x = static_cast<int16_t>(glyph.x - glyph.size + glyph.width);
                const int cell = fontFor(T.size, kDash).size;
                if (glyph.width > glyph.size) {
                    glyph.srcWidth = static_cast<uint8_t>(cell - 1);
                } else {
                    glyph.width = glyph.size;
                    glyph.srcWidth = static_cast<uint8_t>(cell);
                }
                glyph.crop = 0;
                ++dashes;
            } else {
                dashes = 0;
            }
            if (stays) {
            } else if (rules.emDashJoins && glyph.ch == kEmDash) {
                const int full = advanceOf(fontFor(glyph.size, kEmDash), kEmDash);
                if (emDashes == 0 && glyph.width != full) glyph.x = static_cast<int16_t>(glyph.x + glyph.width - full);
                if (glyph.width > full) {
                    glyph.srcWidth = static_cast<uint8_t>(full - 1);
                } else {
                    glyph.width = static_cast<int16_t>(full);
                    glyph.srcWidth = static_cast<uint8_t>(full);
                }
                glyph.crop = 0;
                ++emDashes;
            } else {
                emDashes = 0;
            }
            if (glyph.ruby == 0 && glyph.width != 0) {
                line.width = static_cast<int16_t>(line.width + glyph.width);
                gap = glyph.gap + (glyph.spacing - glyph.kern);
            }
        }
        line.y = y;
        y += T.lineHeight(line) + T.lineSpacing;
    }
}

// The glyphs' places in one line: alignment, the name that hangs in front, stretching or tightening the gaps.
void TextLayoutRun::placeLine(TextLine& line, int index, int above) {
    const size_t slot = static_cast<size_t>(slotOf(index));
    const bool shorter = T.fullHeight != 0 && T.fullHeight - T.baseSize < above + T.baseSize;
    const auto step = [](const TextGlyph& glyph) { return glyph.spacing + glyph.gap + (glyph.width - glyph.kern); };
    int box = T.width;
    if (shorter) box -= T.baseSize / 2;
    if (rules.spreadsToOwnRoom) box = T.roomOf[slot];
    T.widest = std::max(T.widest, static_cast<int>(line.width));
    int w = line.width;
    const int start = T.startX[slot];
    float x = static_cast<float>(start);
    int first = 0;
    if (line.align == 2 && w < box) {
        int left;
        if (T.rightWidth == 0 || T.rightWidth <= w) {
            left = box - w;
            box = w;
            if (shorter) left -= T.fullHeightInset;
        } else {
            if (T.widest < T.rightWidth) box = T.rightWidth;
            left = box - w;
            if (shorter) left -= T.fullHeightInset;
            if (T.widest < box) T.widest = box;
        }
        w = box;
        x = static_cast<float>(left) + 0.0f;
    } else if (T.nameCount[slot] < 1 && start >= 0) {
        // in KOUSAI_TOSHI.exe an indented line that is too wide with its indent gets it twice
        const int added = rules.spreadsToOwnRoom && T.indent != 0 && T.width < start + w ? 2 * start : start;
        line.width = static_cast<int16_t>(line.width + added);
        w += added;
    } else {
        if (T.nameCount[slot] < 1) {
            for (int at = 0; first < line.glyphs && static_cast<float>(at) < -x; ++first) {
                TextGlyph& glyph = glyphOf(line, first);
                glyph.x = static_cast<int16_t>(at + glyph.gap);
                if (glyph.ruby == 0 && glyph.width != 0) at += step(glyph);
            }
        } else {
            // the name ends half a character before the text
            const int count = T.nameCount[slot];
            int sum = 0;
            for (int n = 0; n < count; ++n) sum += step(glyphOf(line, n));
            int at = -start - T.baseSize / 2 - (sum - glyphOf(line, count - 1).spacing);
            if (written() == kTextEnglish) at -= T.baseSize / 4;
            at = std::max(at, 0);
            for (int n = 0; n < count; ++n) {
                TextGlyph& glyph = glyphOf(line, n);
                glyph.x = static_cast<int16_t>(at + glyph.gap);
                if (glyph.ruby == 0 && glyph.width != 0) at += step(glyph);
            }
            first = count;
            box -= static_cast<int>(-x);
            line.width = static_cast<int16_t>(line.width + static_cast<int>(-x));
        }
        x = -x;
    }

    if (line.align == 3) T.widest = std::max(T.widest, box);
    else if (line.align == 0 || line.align == 1 || line.align == 4) w = box;
    bool over = false;
    // with overWithIndent the comparison has the indent in it, though what follows goes by the width without it
    const float beside = rules.overWithIndent ? 0.0f : x;
    if (static_cast<float>(line.width) - beside > static_cast<float>(box)) {
        TextGlyph& last = glyphOf(line, line.glyphs - 1);
        if (isStopMark(last.ch) && !isHalfWidth(last.ch) && last.width == last.size) {
            const int cut = std::min(static_cast<int>(static_cast<float>(line.width) - x - static_cast<float>(box)),
                                     last.size >> 1);
            last.width = static_cast<int16_t>(last.width - cut);
            last.srcWidth = static_cast<uint8_t>(last.srcWidth - cut * fontFor(last.size, last.ch).size / last.size);
            line.width = static_cast<int16_t>(line.width - cut);
        }
        const float full = static_cast<float>(line.width) - x;
        if (static_cast<float>(box) < static_cast<float>(line.width) - beside) {
            if (w <= box) box = static_cast<int>(static_cast<float>(box) - (full - static_cast<float>(box)));
            over = true;
        }
    }

    float share = static_cast<float>(box - w);
    int gaps = 0;
    for (int n = first; n < line.glyphs - (rules.lastGlyphCounts ? 0 : 1); ++n) {
        if (glyphOf(line, n).ch == kThreeDots)
            while (glyphOf(line, n + 1).ch == kThreeDots) ++n;
        const TextGlyph& glyph = glyphOf(line, n);
        if ((glyph.ch == 0xff3f && T.lowLineBlank) || (isHalfWidth(glyph.ch) && glyph.ch != kSpace)) continue;
        if ((isFullAlnum(glyph.ch) && isFullAlnum(glyphOf(line, n + 1).ch)) || (index == firstLine && n < openIndex) ||
            glyph.ruby != 0)
            continue;
        if (glyph.width != 0) ++gaps;
    }
    if (gaps != 0) share /= static_cast<float>(gaps);
    if ((!over && share < 0.0f) || static_cast<float>(T.size / 8) < share) share = 0.0f;

    const auto sameRun = [&](int n) {
        const char16_t c = glyphOf(line, n).ch;
        return n + 1 < line.glyphs && (isDash(c) || c == kTwoDots || c == kThreeDots) && glyphOf(line, n + 1).ch == c;
    };
    for (int n = first; n < line.glyphs; ++n) {
        TextGlyph& glyph = glyphOf(line, n);
        if (glyph.ruby < 0) {
            glyph.x = static_cast<int16_t>(glyph.x + static_cast<int>(x));
            glyph.ruby = static_cast<int8_t>(-glyph.ruby);
            continue;
        }
        if (glyph.ruby != 0) continue;
        if (glyph.width == 0) {
            glyph.x = static_cast<int16_t>(static_cast<int>(x));
            continue;
        }
        int gap = glyph.spacing;
        if (index == firstLine && n < start1 && startAtEntry != 0) {
            // placed by the call before
            if (rules.placedStays) {
                x = static_cast<float>(glyph.x + glyph.width);
                continue;
            }
            if (sameRun(n)) {
                gap = 0;
                x = static_cast<float>(static_cast<int>(x));
            }
            x += static_cast<float>(glyph.gap + (glyph.width - glyph.kern) + gap);
            continue;
        }
        glyph.x = static_cast<int16_t>(static_cast<int>(x) + glyph.gap);
        float add = share;
        if (sameRun(n)) {
            if (w == box) gap = 0;
            x = static_cast<float>(static_cast<int>(x));
            add = 0.0f;
        }
        x += static_cast<float>(glyph.width + gap + (glyph.gap - glyph.kern));
        if (glyph.ch == kThreeDots) {
            while (glyphOf(line, n + 1).ch == kThreeDots) {
                TextGlyph& dots = glyphOf(line, ++n);
                dots.x = static_cast<int16_t>(static_cast<int>(x) + glyphOf(line, first).gap);
                x += static_cast<float>(dots.width - dots.kern + dots.gap);
            }
        }
        const char16_t c = glyphOf(line, n).ch;
        if ((!isHalfWidth(c) || c == kSpace) && !(isFullAlnum(c) && isFullAlnum(glyphOf(line, n + 1).ch)) &&
            (index != firstLine || n >= openIndex))
            x += add;
    }
    joinDashes(line, index == firstLine ? start0 : 0);
}

// Dashes in a row lose the soft ends of their pictures, so that they form one line.
void TextLayoutRun::joinDashes(TextLine& line, int placed) {
    const int cut = T.baseSize > 0x23 ? 2 : 1;
    int run = 0, emRun = 0;
    for (int n = 0; n < line.glyphs; ++n) {
        TextGlyph& glyph = glyphOf(line, n);
        if (rules.emDashJoins && glyph.ch == kEmDash && n != 0 && glyph.ruby == 0 && glyphOf(line, n - 1).ch == kEmDash) {
            // the em dash loses twice as much, and stays as wide as it was
            TextGlyph& before = glyphOf(line, n - 1);
            const int full = advanceOf(fontFor(before.size, kEmDash), kEmDash);
            if (emRun != 0) {
                before.crop = static_cast<int8_t>(2 * cut);
                before.srcWidth = static_cast<uint8_t>(full - 4 * cut);
                before.width = static_cast<int16_t>(glyph.x - before.x);
            } else if (before.width == full) {
                before.crop = 0;
                before.srcWidth = static_cast<uint8_t>(full - 2 * cut);
            }
            glyph.crop = static_cast<int8_t>(2 * cut);
            glyph.srcWidth = static_cast<uint8_t>(full - 4 * cut);
            ++emRun;
            run = 0;
            continue;
        }
        emRun = 0;
        if (glyph.ch != kDash || n == 0 || glyph.ruby != 0 || glyphOf(line, n - 1).ch != kDash ||
            (rules.firstDashCounts && n < placed)) {
            // KOUSAI_TOSHI.exe 0x1401a0490 counts a dash that has no dash before it too, except at the start of a line
            const bool counts = rules.firstDashCounts && glyph.ch == kDash && n != 0 && glyph.ruby == 0 && n >= placed;
            run = counts ? run + 1 : 0;
            continue;
        }
        TextGlyph& before = glyphOf(line, n - 1);
        const int cell = fontFor(T.size, kDash).size;
        if (run != 0) {
            before.crop = static_cast<int8_t>(cut);
            before.srcWidth = static_cast<uint8_t>(cell - 2 * cut);
            before.width = static_cast<int16_t>(glyph.x - before.x);
        } else if (before.width == before.size) {
            before.x = static_cast<int16_t>(before.x + cut);
            before.width = static_cast<int16_t>(before.width - cut);
            before.crop = 0;
            before.srcWidth = static_cast<uint8_t>(cell - cut);
        }
        glyph.crop = static_cast<int8_t>(cut);
        glyph.srcWidth = static_cast<uint8_t>(cell - cut);
        if (glyph.width == glyph.size && glyphOf(line, n + 1).ch != kDash)
            glyph.width = static_cast<int16_t>(glyph.width - cut);
        ++run;
    }
}

void TextLayoutRun::placeNameLine() {
    TextLine& line = T.nameLine;
    int16_t x = 0;
    for (int n = 0; n < line.glyphs; ++n) {
        TextGlyph& glyph = glyphOf(line, n);
        glyph.x = x;
        int step = glyph.width + glyph.spacing - glyph.kern;
        if (n > 0 && isDash(glyph.ch) && glyphOf(line, n - 1).ch == glyph.ch) {
            TextGlyph& before = glyphOf(line, n - 1);
            int cell = fontFor(T.size, kDash).size;
            if (glyph.ch == kEmDash) {
                // the size is that of a glyph of the text, not of the name: a slip of the exe
                const int size = glyphOf(T.lines_[static_cast<size_t>(T.slot)], n - 1).size;
                cell = advanceOf(fontFor(size, kEmDash), kEmDash);
            }
            if (before.width == before.size) {
                before.x = static_cast<int16_t>(before.x + 1);
                before.crop = 0;
                before.srcWidth = static_cast<uint8_t>(cell - 1);
            }
            before.width = static_cast<int16_t>(glyph.x - before.x);
            before.spacing = 0;
            glyph.crop = 1;
            glyph.srcWidth = static_cast<uint8_t>(cell - 1);
            step = glyph.width - glyph.kern;
        }
        x = static_cast<int16_t>(x + step);
    }
    line.width = static_cast<int16_t>(line.width + x);
}

int TextLayoutRun::run() {
    if (T.maxLines <= T.lineCount && more == 0) return T.lineCount;
    begin();
    startAtEntry = start0;
    Next next = Next::kLoop;
    // Every pass either takes something from the string or ends a line; only a box too narrow for a single character
    // would go on without end.
    size_t passes = 0;
    while (next != Next::kEnd && next != Next::kTextEnd) {
        if (++passes > 64 * (text.size() + 64)) fail("text layout: the box is too narrow");
        next = top();
        if (next == Next::kGoOn) next = fetch();
        while (next == Next::kGoOn || next == Next::kFitAgain) {
            next = fit();
            if (next != Next::kGoOn) break;
            if (T.newLine != 0 || T.wrap) break;
            narrowMarks();
            next = spacesAndLines();
            if (next == Next::kGoOn) next = afterMark();
            if (next == Next::kGoOn) next = tag();
        }
    }
    finish(next == Next::kTextEnd);
    return T.lineCount;
}

// --- the box ---

// Kanon.exe 0x140175b10.
void TextLayout::resetLine(TextLine& line) {
    line.mainGlyphs = 0;
    line.glyphs = 0;
    line.width = 0;
    line.forcedWidth = 0;
    line.y = 0;
    line.align = 0;
    line.rubyFull = false;
    line.rubyHalf = 0;
    line.partStart = false;
    line.fullScreen = false;
    line.nameBeside = false;
    line.spacing = 0;
    line.rubyHeight = 0;
    line.smallAt = 0;
    line.user = {};
    line.corners.fill(0xffffffff);
    line.tint = 0;
    line.placed = false;
}

void TextLayout::create(int boxWidth, int lines, int capacity, int visibleLines) {
    if (lines < 0 || capacity < 0) fail("text layout: a box needs lines and glyphs");  // no lines: Text::unlink gives them back
    rubySize = defaults_.rubySize;
    rubyPitch = defaults_.rubyPitch;
    rubyHeight = defaults_.rubyHeight;
    kinsoku = 1;
    maxLines = lines;
    boxLines = visibleLines;
    width = boxWidth;
    lineSpacing = 4;
    baseSize = defaults_.rules.early ? 0x20 : 0x23;  // LITBUS_WIN32.exe 0x473c30
    closeKeep = defaults_.closeKeep;
    commaKeep = defaults_.commaKeep;
    lines_.assign(static_cast<size_t>(lines), TextLine{});
    capacity_ = capacity != 0 ? capacity : std::numeric_limits<int>::max();
    // The exe has 100 more than `capacity` and trusts that no line goes beyond them.
    pool_.assign(static_cast<size_t>(capacity) + 100, TextGlyph{});
    startX.assign(static_cast<size_t>(lines), 0);
    roomOf.assign(static_cast<size_t>(lines), 0);
    nameCount.assign(static_cast<size_t>(lines), 0);
    rubyTemp_.assign(0x100, TextGlyph{});
    clear();
    justify = 1;
    if (defaults_.rules.early) openDepth = tagK = tagKLast = 0;
    markSpaces = defaults_.markSpaces;
}

// 0x140162d40 and 0x140162dc0, which it calls.
void TextLayout::clear() {
    if (defaults_.rules.early)
        tagK = tagKLast = 0;  // LITBUS_WIN32.exe 0x474270 leaves the depth
    else
        openDepth = 0;
    heightFrom = 0;
    verticalLines = 0;
    verticalAlign = -1;
    glyphTotal = 0;
    widest = 0;
    for (TextLine& l : lines_) {
        resetLine(l);
        l.height = static_cast<int16_t>(baseSize);
    }
    std::fill(startX.begin(), startX.end(), 0);
    std::fill(roomOf.begin(), roomOf.end(), 0);
    std::fill(nameCount.begin(), nameCount.end(), 0);
    colour = baseColour;
    next_ = 0;
    lineIndex = 0;
    slot = 0;
    lineCount = 0;
    lineIndent = 0;
    tabIndent = 0;
    quoteX = 0;
    nameState = 0;
    ringStart = 0;
    size = 0;
    palette = 0;
    basePalette = 0;
    wrapped = false;
    nameGlyphs = 0;
    current_ = nullptr;
    newLine = 0;
    newLineLater = false;
    underline = 0;
    partPending = false;
    rubySplit = false;
    italic = false;
    quoteDepth = 0;
}

// Kanon.exe 0x1401708a0: the oldest line goes, the others move up.
void TextLayout::dropFirstLine() {
    if (lineCount < 1) return;
    TextLine& first = lines_[static_cast<size_t>(ringStart)];
    resetLine(first);
    first.height = static_cast<int16_t>(baseSize);
    if (++ringStart >= maxLines) ringStart -= maxLines;
    --lineIndex;
    --lineCount;
    if (--slot < 0) slot += maxLines;
    int y = 0;
    for (int i = 0; i < lineCount; ++i) {
        int k = ringStart + i;
        if (k >= maxLines) k -= maxLines;
        TextLine& l = lines_[static_cast<size_t>(k)];
        l.y = y;
        y += l.spacing + lineHeight(l);
    }
}

const TextLine& TextLayout::line(int i) const {
    if (i < 0 || i >= lineCount) fail("text layout: there is no such line");
    int k = ringStart + i;
    if (k >= maxLines) k -= maxLines;
    return lines_[static_cast<size_t>(k)];
}

int TextLayout::lineHeight(const TextLine& line) const {
    if (!line.placed || (!line.rubyFull && (line.rubyHalf == 0 || line.nameBeside))) return line.height;
    for (int i = 0; i < line.glyphs; ++i)
        if (pool_[line.first + static_cast<size_t>(i)].ruby != 0)
            return line.height + (line.rubyFull ? line.rubyHeight : line.rubyHeight / 2);
    return line.height;
}

int TextLayout::layout(std::u16string_view text, int more) {
    if (lines_.empty()) fail("text layout: create() was not called");
    // Without a size of its own the store grows with the texts. A character becomes one glyph; the rest is room for what
    // the layout keeps behind the end of a line.
    if (capacity_ == std::numeric_limits<int>::max()) {
        const size_t wanted = next_ + text.size() * 2 + 0x400;
        if (pool_.size() < wanted) pool_.resize(wanted);
    }
    if (defaults_.rules.early) return layoutEarly(text, more);
    return TextLayoutRun(*this, text, more).run();
}

// --- how a text appears ---

TextLine& TextReveal::line(int n) const {
    int i = text_->ringStart + n;
    while (i >= text_->maxLines) i -= text_->maxLines;
    return text_->lines_[static_cast<size_t>(i)];
}

namespace {
// Characters that take no time: spaces, and the full-width low line that tab stops are made of.
bool takesNoTime(char16_t c) { return c == u' ' || c == 0x3000 || c == 0xff3f; }
}  // namespace

// Kanon.exe 0x14017b1e0, CARTAGRA.exe 0x1401db510.
int TextReveal::visible(const TextLine& l) const {
    int n = 0;
    for (int i = 0; i < l.glyphs; ++i) {
        const TextGlyph& g = text_->pool_[l.first + static_cast<size_t>(i)];
        if (g.ruby == 0 && g.ch != u' ' && g.ch != 0x3000 && (l.lowLineBlank == 0 || g.ch != 0xff3f)) ++n;
    }
    return n;
}

void TextReveal::light(const TextLine& l, int glyph, int alpha) const {
    if (!l.placed || glyph < 0 || glyph >= l.glyphs || alpha < 0) return;
    uint32_t& c = text_->pool_[l.first + static_cast<size_t>(glyph)].colour;
    c = (c & 0xffffff) | static_cast<uint32_t>(alpha & 0xff) << 24;
}

void TextReveal::setAlpha(TextLine& l, uint8_t alpha) const {
    if (!l.placed) return;
    l.alpha = alpha;
    for (int i = 0; i < l.glyphs; ++i) light(l, i, alpha);
}

void TextReveal::start(TextLayout& text, int firstLine, int lines, int pauseAt, int speed) {
    text_ = &text;
    pauseAt_ = pauseAt;
    startLine_ = 0;
    line_ = 0;
    time_ = 0.0f;
    lineCount_ = lines;
    given_ = speed;
    speed_ = speed < 0 ? setting * 8 : speed;
    if (rules.asOfThree(language) == kTextEnglish) speed_ = speed_ * 65 / 100;
    first_ = firstLine;
    waiting_ = false;
    ruby_.at = -1;
    nextRuby_.at = -1;
    if (rules.early) return startEarly(firstLine, speed);
    if (skipLines != 0) {
        for (int i = firstLine; i < skipLines; ++i) {
            const TextLine& l = line(first_ + i);
            for (int k = 0; k < l.glyphs; ++k) light(l, k);
        }
        line_ = startLine_ = skipLines;
    }
    if (const TextLine& l = line(first_ + startLine_); skipGlyphs == l.glyphs) {
        // the line was complete: the next one goes on
        for (int k = 0; k < l.glyphs; ++k) light(l, k);
        ++skipLines;
        skipGlyphs = 0;
        line_ = startLine_ = skipLines;
    }
    skipGlyphs += extraGlyphs;
    if (skipGlyphs != 0) {
        const TextLine& l = line(first_ + startLine_);
        int n = 0;
        for (int k = 0; l.placed && k < skipGlyphs; ++k) {
            const size_t at = l.first + static_cast<size_t>(k);
            if (at < text_->pool_.size() && text_->pool_[at].ruby == 0 && !takesNoTime(text_->pool_[at].ch)) ++n;
            light(l, k);
        }
        time_ = static_cast<float>(n * speed_ / 16);
    }
    if (speed_ == 0) {
        int end = lineCount_;
        if (pauseAt_ >= 0 && pauseAt_ < end) {
            waiting_ = true;
            line_ = pauseAt_ - 1;
            end = pauseAt_;
        }
        int i = skipLines;
        for (; i < end; ++i) setAlpha(line(first_ + i), 0xff);
        for (; i < lineCount_; ++i) setAlpha(line(first_ + i), 0);
        return;
    }
    lineTime_ = visible(line(first_ + line_)) * speed_ / 16;
    for (int i = skipLines; i < lineCount_; ++i) {
        TextLine& l = line(first_ + i);
        if (i != skipLines) setAlpha(l, 0);
        else
            for (int k = skipGlyphs; k < l.glyphs; ++k) light(l, k, 0);
    }
}

void TextReveal::step(double frames) {
    if (!running() || waiting_) return;
    if (rules.early) return stepEarly(frames);
    TextLine& l = line(first_ + line_);
    const TextGlyph* glyphs = l.placed ? &text_->pool_[l.first] : nullptr;
    if (l.glyphs != 0 && glyphs) {
        const float speed = static_cast<float>(speed_);
        const float now = time_ * 16.0f;
        int above = -1;   // base characters passed since the waiting ruby began
        int full = 0;     // the last character that is all there
        int partly = 0;   // the one that appears
        int k = 0;        // characters that take time, so far
        for (int i = 0; i < l.glyphs; ++i, partly = full) {
            const TextGlyph& g = glyphs[i];
            if (takesNoTime(g.ch)) {
                light(l, i);
                continue;
            }
            const float begins = static_cast<float>(speed_ * k);
            if (now < begins) break;
            if (g.ruby == 0) {
                if (begins < now && nextRuby_.at >= 0 && nextRuby_.at + nextRuby_.glyph <= k && nextRuby_.bases < ++above) {
                    nextRuby_.at = -1;
                    above = -1;
                }
                ++k;
                partly = i;
                if (now < static_cast<float>(speed_ * k)) break;
                full = i;
                light(l, i);
                continue;
            }
            if (nextRuby_.at >= 0 && above == nextRuby_.bases) {
                above = -1;
                nextRuby_.at = -1;
            }
            const bool begin = (g.colour >> 24) == 0 && nextRuby_.at == -1 && (ruby_.at == -1 || ruby_.at != k);
            if (begin) {
                nextRuby_.at = k;
                nextRuby_.time = 0.0f;
                nextRuby_.glyph = i;
                nextRuby_.bases = g.ruby;
                above = 0;
            }
            for (int j = i; j < l.glyphs; ++j)
                if (glyphs[j].ruby == 0) {
                    if (begin) nextRuby_.count = j - i;
                    i = j - 1;
                    break;
                }
        }
        if (ruby_.at == -1 && nextRuby_.at >= 0) {
            ruby_ = nextRuby_;
            nextRuby_.at = -1;
        }
        if (ruby_.at >= 0 && glyphs[ruby_.glyph].ruby != 0) {
            ruby_.time = static_cast<float>(static_cast<double>(ruby_.time) + frames);
            const float count = static_cast<float>(ruby_.count), from = static_cast<float>(ruby_.glyph);
            const float there = ((ruby_.time * 16.0f) / speed) / static_cast<float>(ruby_.bases) * count;
            float whole = 0;
            const float part = std::modf(there, &whole);
            if (there < count) {
                for (int i = ruby_.glyph; static_cast<float>(i) < from + there; ++i) light(l, i);
                if (part != 0.0f) light(l, static_cast<int>(from + there), std::min(static_cast<int>(part * 255.0f), 0xff));
            } else {
                ruby_.at = -1;
                for (int i = ruby_.glyph; i < ruby_.glyph + ruby_.count; ++i) light(l, i);
            }
        }
        if ((glyphs[partly].colour >> 24) != 0xff)
            light(l, partly, static_cast<int>(std::min(255.0f, (std::fmod(now, speed) + 1.0f) * 255.0f / speed)));
    }
    time_ = static_cast<float>(static_cast<double>(time_) + frames);
    if (time_ < static_cast<float>(lineTime_)) return;
    for (int i = 0; i < l.glyphs; ++i) light(l, i);
    time_ = 0.0f;
    if (pauseAt_ >= 0 && pauseAt_ < lineCount_ && line_ == pauseAt_ - 1) {
        waiting_ = true;
        return;
    }
    ++line_;
    ruby_.at = -1;
    nextRuby_.at = -1;
    if (line_ < lineCount_) lineTime_ = visible(line(first_ + line_)) * speed_ / 16;
    else speed_ = 0;
}

bool TextReveal::finish(bool show) {
    if (rules.early && show) return finishEarly();
    if (show && text_) {
        int end = lineCount_;
        if (pauseAt_ >= 0 && pauseAt_ < end) {
            waiting_ = true;
            line_ = pauseAt_ - 1;
            end = pauseAt_;
        }
        for (int i = 0; i < end; ++i) setAlpha(line(first_ + i), 0xff);
    }
    if (waiting_ || speed_ == 0) return false;
    speed_ = 0;
    time_ = 0.0f;
    lineTime_ = 0;
    line_ = 0;
    return true;
}

bool TextReveal::showAll() {
    if (!running() || waiting_) return false;
    for (; line_ - startLine_ < pauseAt_; ++line_) setAlpha(line(first_ + line_), 0xff);
    if (lineCount_ <= line_) {
        speed_ = 0;
        time_ = 0.0f;
        lineTime_ = 0;
        line_ = 0;
        waiting_ = false;
    } else {
        --line_;
        waiting_ = true;
    }
    return true;
}

void TextReveal::nextLine() {
    ++pauseAt_;
    ++line_;
    ruby_.at = -1;
    nextRuby_.at = -1;
    speed_ = rules.speedIsKept && given_ >= 0 ? given_ : setting * 8;
    if (rules.asOfThree(language) == kTextEnglish) speed_ = speed_ * 65 / 100;
    if (lineCount_ <= line_) {
        speed_ = 0;
        waiting_ = false;
        return;
    }
    lineTime_ = visible(line(first_ + line_)) * speed_ / 16;
    time_ = 0.0f;
    waiting_ = speed_ == 0;
}

}  // namespace nyan::luca
