// The layout of LITBUS_WIN32.exe, the oldest version of the engine: 0x475630. Its shape is that of Kanon.exe 0x140163710
// (text_layout.cpp), but so many rules are missing or have other numbers that it stands by itself. All addresses here are
// LITBUS_WIN32.exe's; the numbers behind the fields of TextLayout are those of the other exes, the ones of this exe stand in
// the notes. Odd things (a kerning that is read once, a glyph that is subtracted too early) are the exe's own.

#include <algorithm>
#include <array>
#include <cstdlib>

#include "nyan/common/error.hpp"
#include "nyan/luca/text_layout.hpp"

namespace nyan::luca {

namespace {

#include "text_kerning_early.inc"

constexpr char16_t kSpace = 0x20, kWideSpace = 0x3000, kLowLine = 0xff3f, kDash = 0x2015, kEllipsis = 0x2026, kNote = 0x266a;
constexpr int kRubySize = 14;

constexpr bool isCyrillic(int c) { return c >= 0x410 && c <= 0x451; }
constexpr bool isLatin(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
constexpr int latinRow(int c) { return c <= 'Z' ? c - 'A' : c - 'a' + 26; }

// The font step 0x444da0 fills its table for these sizes only.
int latinKerning(int left, int right, int size) {
    if (std::find(std::begin(kEarlyPairSizes), std::end(kEarlyPairSizes), size) == std::end(kEarlyPairSizes)) return 0;
    const char letter = kEarlyPairs[latinRow(left)][latinRow(right)];
    float v = letter == '.' ? 0.0f : static_cast<float>(size) * kEarlyPairValues[letter - 'A'] / kEarlyPairDivisor;
    v = v > 0.0f ? v + 0.5f : v < 0.0f ? v - 0.5f : v;
    int pixels = static_cast<int>(v);
    for (const EarlyPairFix& fix : kEarlyPairFixes) {
        if (fix.size != size) continue;
        for (const char* p = fix.pairs; *p != 0; p += 2)
            if (p[0] == left && p[1] == right) pixels += fix.add;
    }
    return pixels;
}

}  // namespace

// 0x44b2b0. Letters with accents count as those without (0x768b08).
int earlyKerning(char32_t left, char32_t right, int size) {
    static constexpr char kAccents[] =  // U+00C0..U+00FF
        "AAAAAA.CEEEEIIIIDNOOOOO..UUUUY..aaaaaa.ceeeeiiiidnooooo.........";
    const auto plain = [](char32_t c) {
        return c >= 0xc0 && c <= 0xff && kAccents[c - 0xc0] != '.' ? static_cast<int>(kAccents[c - 0xc0]) : static_cast<int>(c);
    };
    const int l = plain(left), r = plain(right);
    if (isLatin(l) && isLatin(r)) return size < 0x100 ? latinKerning(l, r, size) : 0;
    if (isLatin(l) && !isLatin(r)) return -1;
    const bool cyrillic = l >= 0x410 && l <= 0x44f && r >= 0x410 && r <= 0x44f;
    return cyrillic && (size == 28 || size == 30 || size == 32 || size == 36) ? -1 : 0;
}

// The tables 0xa6c770 (0x42dbc0), 0xb2a490 and 0xb3a490 (0x4735f0).
int earlyCharClass(char32_t c) {
    switch (c) {
        case 0x3000: case 0x20: return kCharSpace;
        case '!': case '?': case 0xff01: case 0xff1f: case kNote: return kCharMark;
        case '$': return kCharTag;
        case 0x3010: case 0x300c: case 0x300e: case 0xff08: case 0x3008: case 0x300a: case 0x3014: case 0xff3b: case 0xff5b:
        case '(': case 0x2018: case 0x201c: return kCharOpen;
        case 0x3011: case 0x300d: case 0x300f: case 0xff09: case 0x3009: case 0x300b: case 0x3015: case 0xff3d: case 0xff5d:
        case ')': case 0x2019: case 0x201d: return kCharClose;
        case kDash: return kCharDash;
        case 0x3001: case 0x3002: case 0xff0e: case 0xff0c: return kCharStop;
        case 0x30fb: case 0xff1b: case 0xff1a: return kCharMiddleDot;
        case 0x30a1: case 0x30a3: case 0x30a5: case 0x30a7: case 0x30a9: case 0x30c3: case 0x30e3: case 0x30e5: case 0x30e7:
        case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x3063: case 0x3083: case 0x3085: case 0x3087:
            return kCharSmallKana;
        default: break;
    }
    if (c >= 0xff10 && c <= 0xff19) return kCharFullDigit;
    if ((c >= 0xff21 && c <= 0xff3a) || (c >= 0xff41 && c <= 0xff5a)) return kCharFullLetter;
    return kCharOther;
}

int earlyLineStart(char32_t c) {
    switch (c) {
        case '$': return -1;
        case 0xff5e: return 1;
        case 0x30fc: return 2;
        case 0x3005: return 3;
        case kNote: case 0xff01: case 0xff1f: case '!': case '?': return 4;
        case 0x300d: case 0xff09: case 0x300f: case 0x3011: case 0x3009: case 0x300b: case 0x309b: case 0x309c: case 0x201d:
        case 0x2019: case ')': case 0x275c: case 0x275e: case ']': case 0xff5d: return 5;
        case 0x3001: case 0x3002: case 0xff0e: case 0xff0c: case '.': return 6;
        default: return earlyCharClass(c) == kCharSmallKana ? 3 : 0;
    }
}

int earlyLineEnd(char32_t c) {
    static constexpr std::u32string_view kAll = U"\u3008\u300a\uff08\u300c\u300e\u3010(\u201c\u2018\u275b\u275d[\uff5b";
    return c != 0 && kAll.find(c) != std::u32string_view::npos ? 1 : 0;
}

namespace {

int charClassOf(int c) { return c >= 0 && c < 0x10000 ? earlyCharClass(static_cast<char32_t>(c)) : 0; }
bool isFull(int c) { return isFullWidthEarly(static_cast<char32_t>(c & 0xffff)); }

}  // namespace

class EarlyLayoutRun {
public:
    EarlyLayoutRun(TextLayout& layout, std::u16string_view text, int goesOn) : T(layout), in(text), more(goesOn) {}
    int run();

private:
    enum class Next { kLoop, kGoOn, kEnd, kFull };  // 0x476355, the next part, 0x47b382, 0x47b392

    bool begin();  // false: there is no line left
    Next top();
    void endLine(bool breakFollows, int& kept);
    Next fetch();
    Next fit();
    Next word();
    Next lineRules();
    bool searchLow(Next& next);
    bool searchHigh(Next& next);
    Next breakAnywhere();
    Next narrow();
    Next space();
    Next breaks();
    Next nameEnd();
    Next tag();
    void tab();
    void colourTag();
    void sizeTag();
    Next endRuby();
    void insertRuby(const std::array<TextGlyph, 128>& base, int bases, int total, int at, int cut, int over, int split, int& cutCount);
    Next icon();
    Next output();
    void finish();
    void place();
    void placeLine(int i, int slot, int above);
    void joinDashes(TextLine& line, int slot);
    void placeName();

    const TextFont& font(int size) const {  // 0x4454b0
        const std::vector<TextFont>& list = T.fonts_->list(TextFonts::kMain);
        const TextFont* found = &list.front();
        for (const TextFont& f : list)
            if (f.size == size) found = &f;
        return *found;
    }
    static int advance(const TextFont& f, int c) {  // 0x4477f0
        if (c == kSpace) return f.size / 2;
        const size_t glyph = static_cast<size_t>(c) < f.glyphs.size() ? f.glyphs[static_cast<size_t>(c)] : 0;
        const int a = glyph < f.advance.size() ? f.advance[glyph] : 0;
        return a != 0 ? a : f.size;
    }
    int widthOf(int c, int size) const {
        const TextFont& f = font(size);
        return (f.size / 2 + advance(f, c) * size) / f.size;
    }

    TextGlyph& g(int n) { return at(static_cast<int64_t>(T.current_->first) + n); }
    TextGlyph& at(int64_t place) {
        static thread_local TextGlyph nothing;  // the exe reads and writes whatever lies there
        if (place >= 0 && place < static_cast<int64_t>(T.pool_.size())) return T.pool_[static_cast<size_t>(place)];
        return nothing = TextGlyph{};
    }
    void put(TextGlyph& to, int c, int crop, int width, int size, int palette) const;  // 0x4842d0
    void putIcon(TextGlyph& to, int c, int sheet, int size) const;                     // 0x484390

    // 0x47e720: the level of a character that may not begin a line, 0 when the text box does not mind.
    int startLevel(int c) const {
        if (T.wrapMode == 2) return 0;
        const int level = earlyLineStart(static_cast<char32_t>(c & 0xffff));
        return level < T.kinsoku ? 0 : level;
    }
    bool minds(int c) const { return earlyLineStart(static_cast<char32_t>(c & 0xffff)) >= T.kinsoku; }
    bool endsLine(int c) const { return T.wrapMode == 2 || earlyLineEnd(static_cast<char32_t>(c)) == 0; }
    static bool isHalf(int c) { return !isFull(c) || isCyrillic(c); }

    void addSqueeze(int total, int amount);
    void clearSqueeze() { T.squeeze_.clear(), T.squeezeTotal_ = 0; }
    void squeeze(int amount);   // 0x47c220
    void trimTail();            // 0x47c470
    void halveLast(bool stops);
    void widenSpaces();
    void advancePool(int glyphs) {
        T.next_ = static_cast<size_t>(std::max<int64_t>(0, static_cast<int64_t>(T.next_) + glyphs));
        if (T.next_ >= static_cast<size_t>(T.capacity_)) T.next_ = 0;
    }
    void startAt(TextLine& line) {
        line.first = T.next_;
        line.placed = true;
        line.family = static_cast<uint16_t>(T.family);
    }
    int wrapSlot(int slot) const { return slot >= T.maxLines ? slot - T.maxLines : slot; }
    TextLine& lineAt(int slot) { return T.lines_[static_cast<size_t>(slot)]; }
    int narrowedBy() const { return T.fullHeightInset == 0 ? T.baseSize / 2 : T.fullHeightInset; }
    void takeBack(int glyphs, bool sizes);
    void again();
    void carryBack(int marks);
    bool rubyAtStart() const { return T.rubyState_ == 0 || (T.rubyState_ == 1 && T.count == T.rubyFirst_); }
    void mainGlyphs();
    void lineFacts(TextLine& line, int align);

    TextLayout& T;
    TextReader in;
    int more;                 // p3
    int ch = -1;              // the character at hand
    int prev = -1;            // the one before it
    int nextCh = 0;
    int width = 0;            // of ch
    int testWidth = 0;        // what it needs at the end of a line
    int crop = 0;
    bool open = false, close = false, other8 = false, other9 = false, stop = false, mark = false, digit = false, fullAlnum = false;
    bool half = false;
    bool nameEnded = false;   // $d ended a name just now
    bool wrote = false;       // there is something to place
    int firstLine = 0;        // the first line of this call
    int firstGlyph = 0;       // ... and what stood in it before
    int justifyFrom = 0;      // the first glyph of it that is spread
    int height = 0;           // of the lines since heightFrom
    int heightBefore = 0;     // the same before this call
    int tabFrom_ = -1;        // where a run between two tabs began in the string; -1 = not in one
    int tabCount_ = 0;
};

// ---- glyphs ----

void EarlyLayoutRun::put(TextGlyph& to, int c, int cropBy, int w, int size, int palette) const {
    const TextFont& f = font(size & 0xff);
    to.ch = static_cast<char16_t>(c);
    to.width = static_cast<int16_t>(w);
    to.crop = static_cast<int8_t>(cropBy);
    to.source = 0;
    to.size = static_cast<uint8_t>(size);
    to.height = static_cast<uint8_t>((f.size / 2 + f.size * size) / f.size);
    to.srcWidth = static_cast<uint8_t>((f.size / 2 + static_cast<int16_t>(w) * f.size) / std::max(size, 1));
    to.marks = static_cast<uint8_t>(static_cast<int8_t>(palette) < 0 ? 0 : palette);
    to.ruby = 0;
    to.kern = 0;
    to.gap = 0;
    to.setKeyword(0);
}

void EarlyLayoutRun::putIcon(TextGlyph& to, int c, int sheet, int size) const {
    const TextIcons& icons = T.icons[static_cast<size_t>(sheet)];
    to.source = static_cast<int8_t>(sheet + 1);
    to.ch = static_cast<char16_t>(c);
    to.height = static_cast<uint8_t>(size);
    to.size = static_cast<uint8_t>(size);
    to.kern = 0;
    to.width = static_cast<int16_t>(icons.height != 0 ? icons.width * size / icons.height : 0);
    to.gap = 0;
    to.ruby = 0;
    to.setKeyword(0);
}

// ---- making a line narrower ----

void EarlyLayoutRun::addSqueeze(int total, int amount) {
    T.squeezeTotal_ += total;
    T.squeeze_.push_back({static_cast<int16_t>(T.count), static_cast<int16_t>(amount), 0, false});
}

// 0x47c220: takes pixels from the marks of the list, in turn, until `amount` is gone (0: until the line fits, if it can).
void EarlyLayoutRun::squeeze(int amount) {
    if (T.justify == 0) return;
    int left = std::min(amount, T.squeezeTotal_);
    if (amount == 0) {
        left = T.x - T.limit;
        if (T.squeezeTotal_ < 1 || T.squeezeTotal_ < left || T.x <= T.limit) return;
    }
    while (left > 0) {
        bool any = false;
        for (const TextLayout::Squeeze& s : T.squeeze_) {
            if (left < 1) break;
            if (s.glyph >= T.count) continue;
            TextGlyph& glyph = g(s.glyph);
            const int before = glyph.width;
            if (s.amount >= before) continue;
            const TextFont& f = font(T.size);
            const int kind = charClassOf(glyph.ch);
            // The exe narrows class 0x20 by one pixel of the line; no character has it.
            if (kind == kCharMiddleDot) {
                if (static_cast<float>(left) < static_cast<float>(glyph.size) / static_cast<float>(f.size) * 2.0f) continue;
                glyph.srcWidth = static_cast<uint8_t>(glyph.srcWidth - 2);
                glyph.crop = static_cast<int8_t>(glyph.crop + 1);
            } else {
                if (kind == kCharOpen && isFull(glyph.ch)) glyph.crop = static_cast<int8_t>(glyph.crop + 1);
                glyph.srcWidth = static_cast<uint8_t>(glyph.srcWidth - 1);
            }
            glyph.width = static_cast<int16_t>(glyph.srcWidth * glyph.size / f.size);
            const int gone = before - glyph.width;
            T.squeezeTotal_ -= gone;
            T.x -= gone;
            left -= gone;
            any = true;
        }
        if (!any) return;
    }
}

// 0x47c470: spaces at the end go, a closing bracket there keeps half its width.
void EarlyLayoutRun::trimTail() {
    if (T.count < 1) return;
    if (T.trimTail)
        while (T.count != 0 && (g(T.count - 1).ch == kWideSpace || g(T.count - 1).ch == kSpace)) T.x -= g(--T.count).width;
    if (T.justify != 0) halveLast(false);
}

void EarlyLayoutRun::halveLast(bool stops) {
    TextGlyph& last = g(T.count - 1);
    const int kind = charClassOf(last.ch);
    if (!(kind == kCharClose || (stops ? kind == kCharStop : kind == 9)) || !isFull(last.ch) || last.width != last.size) return;
    const int halfOf = last.size / 2;
    last.srcWidth = static_cast<uint8_t>(font(last.size).size / 2);
    last.width = static_cast<int16_t>(halfOf);
    T.x -= halfOf;
}

// A line that ended early gives its commas, stops and wide spaces room again (0x4769xx).
void EarlyLayoutRun::widenSpaces() {
    int room = (T.limit - T.x) / 2, wanted = 0, passed = 0;
    std::vector<int> list;
    for (int i = 0; i < T.count - 1; ++i) {
        if (T.lineIndex == firstLine && i < firstGlyph) continue;
        const TextGlyph& glyph = g(i);
        if (passed < -T.lineIndent) {
            passed += glyph.width;
        } else if (glyph.ch == kWideSpace || glyph.ch == 0x3001 || glyph.ch == 0x3002) {
            wanted += T.size * 0x18 / 0x12 * T.size / font(T.size).size - glyph.width;
            list.push_back(i);
        }
    }
    if (room < 1) return;
    while (wanted > 0 && !list.empty()) {
        bool any = false;
        for (int i : list) {
            TextGlyph& glyph = g(i);
            if (glyph.srcWidth >= T.size * 0x12 / 0x12) continue;
            ++T.x;
            ++glyph.srcWidth;
            glyph.width = static_cast<int16_t>(glyph.size * glyph.srcWidth / font(T.size).size);
            --room;
            --wanted;
            any = true;
        }
        if (!any || room < 1) break;
    }
}

// ---- the beginning ----

bool EarlyLayoutRun::begin() {
    firstLine = T.lineIndex;
    T.limit = T.width;
    if (T.size == 0) T.size = T.baseSize;
    T.palette = T.basePalette;
    T.markSpace = 0;
    if (T.fullScreen) T.nameState = 0;
    T.carry_ = T.rubyCarry_ = 0;
    T.rubyState_ = T.rubyCount_ = 0;
    T.lastTab_ = 0;
    clearSqueeze();

    if (T.current_ != nullptr && T.current_ == &T.nameLine && more != 0) {
        T.slot = wrapSlot(T.ringStart + T.lineIndex);
        T.count = 0;
        T.newLine = -1;
        advancePool(T.current_->glyphs);
        T.markSpace = 0;
    } else {
        if (T.lineCount < 1 || more == 0) {
            T.lineIndex = T.lineCount;
            T.slot = wrapSlot(T.ringStart + T.lineCount);
            T.count = 0;
            T.x = 0;
            T.colour = T.baseColour;
            if (T.nameState == 0) {
                if (T.lineCount == 0)
                    for (TextLine& l : T.lines_) l.height = static_cast<int16_t>(T.baseSize);
                else
                    lineAt(T.slot).height = static_cast<int16_t>(T.baseSize);
                more = 0;
                T.size = T.baseSize;
            }
            firstLine = T.lineCount;
            // A line that ended just because it was full and got nothing on the next one: go on there.
            if (T.slot > 0 && T.wrapped && lineAt(T.slot - 1).width == 0) {
                --T.slot;
                firstLine = --T.lineIndex;
            }
            T.wrapped = false;
            T.lineIndent = T.tabIndent = T.quoteX = 0;
            if (T.fullScreen) T.lineIndent = T.x = T.indent;
            if (T.current_ != nullptr) advancePool(T.current_->glyphs);
            T.heightFrom = T.fullHeight != 0 ? firstLine : 0;
            T.wrap = false;
        } else {
            const int last = g(T.count - 1).ch, kind = charClassOf(last);
            if (!T.wrap && T.limit <= T.baseSize / 2 + T.x) {
                T.wrap = true;
            } else {
                if (kind == kCharMark && T.afterMark == 0 && last != kNote && T.nameState != 1) T.markSpace = 1;
                if (!T.wrap && T.newLine == 0 && (kind == kCharStop || kind == kCharClose) && isFull(last) && more > 0) {
                    // It was narrowed as the end of the text.
                    TextGlyph& glyph = g(T.count - 1);
                    const int halfOf = glyph.size / 2;
                    if (glyph.width == halfOf) {
                        glyph.width = glyph.size;
                        glyph.srcWidth = static_cast<uint8_t>(font(glyph.size).size);
                        T.x += halfOf;
                        --T.count;
                        addSqueeze(halfOf, halfOf);
                        ++T.count;
                    }
                }
            }
            firstGlyph = T.count;
            if (T.newLine != 0) {
                T.slot = wrapSlot(T.ringStart + T.lineIndex);
                T.newLine = -1;
                firstGlyph = 0;
                advancePool(T.current_->glyphs);
                T.markSpace = 0;
                wrote = true;
            }
        }
        if (T.slot >= T.maxLines) return false;  // full: the exe writes behind its lines
        T.current_ = &lineAt(T.slot);
    }
    if (more == 0) {
        T.current_->align = T.align;
        T.lineAlign = -1;
        T.rubyAlign = -1;
    }
    if (T.lineCount != 0 && T.newLineEachTime) T.newLine = 1;
    if (!T.current_->placed) startAt(*T.current_);
    T.marks = 0;

    for (int i = T.heightFrom, k = T.ringStart + T.heightFrom; i < T.slot; ++i, ++k) {
        const TextLine& l = lineAt(wrapSlot(k) % std::max(T.maxLines, 1));
        height += l.height + l.spacing;
    }
    if (T.fullHeight != 0 && T.fullHeight - T.baseSize < height + T.baseSize) T.limit = T.width - narrowedBy();
    heightBefore = height;

    if (more == 0 || T.fullScreen) {
        T.nameState = 0;
        if (T.lineIndex == firstLine && in.accept(u"$t")) {
            if (T.separateName && !T.fullScreen) {
                TextLayout::resetLine(T.nameLine);
                T.nameLine.height = 28;  // 0xf5e8c8
                T.current_ = &T.nameLine;
                startAt(T.nameLine);
            }
            T.nameState = 1;
            T.x = 0;
        }
    } else if (T.lineIndex == firstLine && in.accept(u"$t")) {
        // Text that goes on: the name stands there already.
        while (!in.atEnd()) {
            if (in.accept(u"$d") || in.at() == 0x300c) break;
            in.skip();
        }
    }
    T.stopped = false;
    T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    return true;
}

// ---- the end of a line ----

void EarlyLayoutRun::mainGlyphs() {
    T.current_->mainGlyphs = static_cast<int16_t>(T.count);
    if (T.justify == 0) return;
    T.current_->mainGlyphs = 0;
    for (int i = 0; i < T.count; ++i)
        if (g(i).ruby == 0) ++T.current_->mainGlyphs;
}

void EarlyLayoutRun::lineFacts(TextLine& line, int align) {
    mainGlyphs();
    line.align = static_cast<int8_t>(align);
    line.glyphs = static_cast<int16_t>(T.count);
    line.fullScreen = T.fullScreen;
    line.nameBeside = T.nameBeside;
    line.spacing = static_cast<int8_t>(T.lineSpacing);
    line.rubyHeight = kRubySize;
    line.language = static_cast<int8_t>(T.language);
}

void EarlyLayoutRun::endLine(bool breakFollows, int& kept) {
    T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    if (tabFrom_ >= 0 && T.wrap) {
        // What stands between two tabs goes to the next line whole.
        in.forgetAll();
        int gone = 0;
        // One glyph more than there are when some of them went ahead already (0x476561).
        for (int n = T.count - tabCount_; n != 0 && T.count >= 0; --n) {
            const int w = g(--T.count).width;
            T.x -= w;
            gone += w;
        }
        in.seek(static_cast<size_t>(tabFrom_));
        if (T.size * 3 < gone) T.wrap = false;
    }
    T.markSpace = 0;
    T.marks = 0;
    kept = T.count;
    if (T.count < 1) {
        if (T.emptyLineHeight != 0) T.current_->height = static_cast<int16_t>(T.emptyLineHeight);
    } else {
        trimTail();
        const int last = g(T.count - 1).ch;
        if (!T.wrap) {
            if (T.limit < T.x) squeeze(0);
        } else {
            if (charClassOf(last) == kCharOpen && isFull(last) && T.count > 0) {
                ++T.carry_;
                --kept;
                T.x -= g(--T.count).width;
            }
            if (T.x < T.limit && !breakFollows)
                widenSpaces();
            else
                squeeze(0);
        }
    }
    clearSqueeze();
    T.glyphTotal += T.count;
    lineFacts(*T.current_, T.wrap && !breakFollows ? T.wrappedAlign : T.lineAlign < 0 ? T.align : T.lineAlign);
    if (T.paletteColours != nullptr) T.current_->palette = T.paletteColours;
}

EarlyLayoutRun::Next EarlyLayoutRun::top() {
    const auto ownIndent = [&] { return !T.fullScreen || T.nameState == 1 ? 0 : T.indent; };
    if (T.newLine != 0 && T.wrapped) {
        // The line is new already.
        T.newLine = 0;
        T.wrapped = false;
        T.lineIndent = ownIndent();
        T.tabIndent = 0;
    }
    const auto breakNext = [&] { return in.at() == u'\r' || in.at() == u'\n' || in.startsWith(u"$d"); };
    if (!breakNext() && T.newLineLater) {
        T.newLine = 1;
        T.newLineLater = false;
    }
    if ((T.newLine == 0 && !T.wrap) || in.atEnd()) return Next::kGoOn;

    T.stopped = false;
    const bool wasWrapped = T.wrap;
    if (wasWrapped && ((in.at() == u'\n' && in.at(1) == 0) || (in.startsWith(u"$d") && in.at(2) == 0))) {
        // Nothing but a new line is left.
        T.wrap = false;
        T.newLine = 1;
        return Next::kFull;
    }
    const bool breakFollows = breakNext();
    int kept = 0;
    if (T.newLine > -1 || wasWrapped) endLine(breakFollows, kept);
    if (T.current_ != &T.nameLine) {
        T.slot = wrapSlot(T.slot + 1);
        ++T.lineIndex;
        if (T.newLine > -1 && T.lineCount < T.maxLines) ++T.lineCount;
        wrote = true;
        height += T.current_->height + T.lineSpacing;
        if (T.maxLines <= T.lineIndex) {
            if (!T.scrolls) return Next::kFull;
            T.dropFirstLine();  // 0x47cf30
            ++T.lineCount;
            T.lineIndex = T.maxLines - 1;
            T.slot = wrapSlot(T.lineIndex + T.ringStart);
        }
    }
    T.count = 0;
    T.rubyFirst_ = 0;
    T.wrapped = T.wrap;
    if (T.tabIndent == 0) {
        T.lineIndent = ownIndent();
    } else {
        T.lineIndent = T.x = T.tabIndent;
        T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    }
    if (T.quoteX != 0) T.lineIndent = T.quoteX;
    T.x = T.rubyX_ = T.lineIndent;
    T.newLine = 0;
    T.wrap = false;
    T.lineAlign = -1;
    T.lastTab_ = 0;
    advancePool(kept);
    T.current_ = &lineAt(T.slot);
    startAt(*T.current_);
    T.current_->height = static_cast<int16_t>(T.size);
    // The glyphs that go to the new line lie behind the end of the old one, where the new one begins.
    for (int* carry : {&T.carry_, &T.rubyCarry_}) {
        while (*carry != 0) {
            TextGlyph& glyph = g(T.count);
            if (charClassOf(glyph.ch) == kCharOpen && glyph.width == glyph.size) {
                glyph.width /= 2;
                glyph.srcWidth >>= 1;
                glyph.crop = static_cast<int8_t>(glyph.width);
            }
            if (carry == &T.rubyCarry_ || glyph.ruby == 0) {
                T.x += glyph.width;
                T.current_->height = std::max<int16_t>(T.current_->height, glyph.size);
                --*carry;
            }
            ++T.current_->glyphs;
            ++T.count;
        }
    }
    if (T.fullHeight != 0 && T.fullHeight - T.size < T.lineSpacing + T.size + height) T.limit = T.width - narrowedBy();
    if (T.wrapMode > 1) --T.wrapMode;
    return Next::kGoOn;
}

// ---- a character, and whether it fits ----

EarlyLayoutRun::Next EarlyLayoutRun::fetch() {
    prev = ch;
    ch = in.at();
    if (ch == 0) return Next::kEnd;
    if (!T.scrolls && charClassOf(ch) == kCharSpace && T.x == std::abs(T.lineIndent)) {
        in.skip();  // a line does not begin with a space
        return Next::kLoop;
    }
    width = widthOf(ch, T.size) & 0xffff;
    crop = 0;
    const int kind = charClassOf(ch);
    open = kind == kCharOpen;
    close = kind == kCharClose;
    other8 = kind == 8;  // no character has these two
    other9 = kind == 9;
    stop = kind == kCharStop;
    mark = kind == kCharMark;
    digit = kind == kCharFullDigit;
    fullAlnum = digit || kind == kCharFullLetter;
    if (open) {
        if (T.openDepth == 0) T.openSlot = T.slot;
        ++T.openDepth;
    }
    if (close && T.openDepth > 0 && --T.openDepth == 0 && T.quoteIndent && T.quoteX != 0 && T.openSlot != T.slot) T.lineIndent = T.quoteX;
    half = (!isFull(ch) && !mark) || isCyrillic(ch);
    nextCh = in.at(1);

    static constexpr std::u32string_view kNoSpaceBefore = U"\u301c\uff5e\u2026\")]}\u275b\u275c\u275d\u275e";
    if (stop || ((close || open || other8 || other9) && !half) || kNoSpaceBefore.find(static_cast<char32_t>(ch)) != std::u32string_view::npos)
        T.markSpace = 0;
    // The first half asks the next character (0x4773f9).
    if (T.iconsTakeNoSpace && nextCh >= static_cast<int16_t>(T.icons[0].first) && ch < T.icons[0].count + static_cast<int16_t>(T.icons[0].first))
        T.markSpace = 0;
    testWidth = static_cast<int16_t>(width);
    if ((close || stop) && !half) testWidth /= 2;
    if (ch == '$') testWidth = 0;
    return Next::kGoOn;
}

EarlyLayoutRun::Next EarlyLayoutRun::fit() {
    if (!rubyAtStart()) return Next::kGoOn;
    if (T.limit < testWidth + T.x && (T.limit - T.x != T.baseSize / 2 || T.squeezeTotal_ != T.baseSize / 2)) {
        const bool dashes = ch == kDash && T.count > 0 && g(T.count - 1).ch == kDash;
        if (T.wrapMode == 1) {
            T.stopped = true;
        } else if (!dashes && !half && !digit && !fullAlnum && startLevel(ch) < T.kinsoku && endsLine(prev & 0xffff)) {
            T.wrap = true;
            return Next::kLoop;
        }
    }
    const int room = T.limit + T.squeezeTotal_, end = T.x + testWidth;
    if (end < room || T.wrapMode == 1) return Next::kGoOn;
    // Behind this the exe has a part for full-width digits (0x477a55) that only brackets reach, so it never does anything.
    if ((half || fullAlnum) && !open && !close && !other8 && !other9) word();
    return lineRules();
}

// `sizes`: the size goes back to that of the glyphs, too (0x478981, 0x4787a0).
void EarlyLayoutRun::takeBack(int glyphs, bool sizes) {
    for (; glyphs > 0; --glyphs) {
        const TextGlyph& glyph = g(--T.count);
        in.back();
        if (sizes) T.size = glyph.size;
        T.x -= glyph.width;
    }
}

// Reads the character before the ones taken back once more; it stays in its line.
void EarlyLayoutRun::again() {
    in.back();
    in.remember();
    ch = in.at();
    if (ch != 0) in.skip();
}

// 0x477603: a word goes to the next line whole, if it is not too long and what stays can be spread.
EarlyLayoutRun::Next EarlyLayoutRun::word() {
    int spaces = 0, gaps = 0;
    for (int i = 1; i < T.count; ++i) {
        const int c = g(i).ch, before = g(i - 1).ch;
        if (c == kSpace || c == kWideSpace || c == 0x3001 || c == 0x3002)
            spaces += T.size * (isHalf(before) ? 0x30 : 0x18) / 0x12 - g(i).width;
        else if (isFull(c) || !isCyrillic(before))
            ++gaps;
    }
    const int give = gaps * 3 + spaces;
    int back = 0;
    for (int i = T.count - 1; i >= 0; --i) {
        const int c = g(i).ch, before = i > 0 ? g(i - 1).ch : 0, after = i == T.count - 1 ? ch : g(i + 1).ch;
        const int kind = charClassOf(c);
        const bool ends = (c != '.' && isFull(c) && kind != kCharFullLetter && kind != kCharFullDigit && !isCyrillic(c) && kind != kCharOpen &&
                           endsLine(c)) ||
                          c == kSpace || c == '/' || c == '*' ||
                          (c == '.' && (charClassOf(before) != kCharFullDigit || charClassOf(after) != kCharFullDigit)) || c == ':';
        if (ends) {
            back = T.count - i - 1;
            break;
        }
    }
    if (back > 0) {
        int gone = 0;
        for (int i = T.count - back; i < T.count; ++i) gone += g(i).width;
        takeBack(back, false);
        const bool tooLong = gone > (T.maxTakenBack == 0 ? T.size * 3 : T.maxTakenBack) || give < gone;
        if (tooLong && T.squeezeTotal_ < gone)
            T.newLine = 2;
        else
            T.wrap = true;
    }
    if (T.newLine != 0 || T.wrap) {
        again();
        nextCh = in.at();
    }
    return Next::kGoOn;
}

// 0x477556: characters that may not begin or end a line.
EarlyLayoutRun::Next EarlyLayoutRun::lineRules() {
    const int level = startLevel(ch), nextLevel = startLevel(nextCh);
    const int room = T.limit + T.squeezeTotal_;
    if (T.kinsoku <= level && (room < T.x + testWidth || T.kinsoku <= nextLevel)) {
        const int before = in.taken(1);
        if (T.x <= room && T.wrapMode != 2 && minds(before) && earlyLineStart(static_cast<char32_t>(before)) == 6 && isFull(before)) {
            T.wrap = true;
            return Next::kLoop;
        }
        const bool threeSmall = charClassOf(ch) == kCharSmallKana && charClassOf(nextCh) == kCharSmallKana && charClassOf(before) == kCharSmallKana;
        if (!threeSmall && T.slot < T.maxLines - 1) {
            Next next = Next::kGoOn;
            if (level >= 1 && level <= 4) {
                if (searchLow(next)) return next;
            } else if (level == 5 || level == 6) {
                if (searchHigh(next)) return next;
            }
            return breakAnywhere();
        }
    }
    const bool endForbidden = T.wrapMode != 2 && earlyLineEnd(static_cast<char32_t>(ch)) > 0;
    if (room < T.x + testWidth) {
        const auto carry = [&] {
            T.x -= g(--T.count).width;
            ++T.carry_;
        };
        if (ch == kDash && T.count > 0 && g(T.count - 1).ch == kDash) carry();
        if (endForbidden) carry();
        T.wrap = true;
        return Next::kLoop;
    }
    if (endForbidden || ((ch == '!' || ch == '?') && (nextCh == '!' || nextCh == '?'))) {
        T.wrap = true;
        return Next::kLoop;
    }
    return Next::kGoOn;
}

// The last `marks` characters with the ruby among and before them go to the next line.
void EarlyLayoutRun::carryBack(int marks) {
    int n = 0;
    while (marks != 0) {
        ++n;
        if (static_cast<int64_t>(T.current_->first) + T.count - n < 0) break;
        if (g(T.count - n).ruby == 0) --marks;
    }
    T.count -= n;
    while (T.count > 0 && g(T.count - 1).ruby != 0) --T.count;
    T.carry_ = n;
}

// 0x477d.. to 0x4781..: how many of the last three characters go along with one of the levels 1 to 4. Each part of the search
// goes by the characters as they were taken from the string.
bool EarlyLayoutRun::searchLow(Next& next) {
    int n = 0, small = 0, longVowels = 0, best = 7, bestAt = 0;
    for (int k = 1; k <= 3; ++k) {
        const int c = in.taken(k);
        if (c == 0) break;
        small = charClassOf(c) == kCharSmallKana ? small + 1 : 0;
        n = k;
        const int level = earlyLineStart(static_cast<char32_t>(c));
        if (T.wrapMode == 2 || level < T.kinsoku || level == 0) break;
        if (level <= best) best = level, bestAt = k;
        longVowels = level == 2 ? longVowels + 1 : 0;
    }
    const auto taken = [&](int back) { return static_cast<int>(back == 0 ? in.at() : in.taken(-back)); };
    bool go = small < 2;
    if (longVowels < 2 || startLevel(taken(-1 - n)) == 2) {
        if (small != 0 && charClassOf(taken(-1 - n)) != kCharSmallKana) {
            --n;
            go = true;
        } else if (small > 1 && small <= n) {
            n += 1 - small;
            go = true;
        } else if (n == 3 && best < startLevel(taken(-3))) {
            n = bestAt;
        }
    } else {
        if (n != longVowels) --n;
        n += 1 - longVowels;
        if (n > 1) --n;
    }
    if (!go) return false;

    carryBack(n);
    T.wrap = true;
    next = Next::kLoop;
    // A half-width word that would be cut there goes whole.
    const int c = g(T.count).ch;
    int gone = 0;
    if (isHalf(c)) {
        for (int i = T.count - 1; i >= 0; --i) {
            const int b = g(i).ch;
            if ((b == kSpace || isFull(b)) && !isCyrillic(b)) break;
            ++T.carry_;
            const int w = g(--T.count).width;
            T.x -= w;
            gone += w;
        }
    }
    if (T.size * 3 <= gone) {
        T.newLine = 2;
        T.wrap = false;
    }
    return true;
}

// 0x4781.. and 0x478309: the same for the levels 5 and 6.
bool EarlyLayoutRun::searchHigh(Next& next) {
    const auto taken = [&](int back) { return static_cast<int>(back == 0 ? in.at() : in.taken(-back)); };
    const auto level = [&](int c) { return earlyLineStart(static_cast<char32_t>(c & 0xffff)); };
    int best = 7, n = 0, bestAt = 0, small = 0, longVowels = 0, k = 1, last = 0;
    for (;;) {
        const int c = taken(-k);
        small = charClassOf(c) == kCharSmallKana ? small + 1 : 0;
        if (last != 0 && T.wrapMode != 2 && (level(last) < T.kinsoku || level(last) < 4) && level(c) >= T.kinsoku && level(c) > 3) break;
        n = k;
        if (startLevel(c) <= best) best = startLevel(c), bestAt = k;
        if (T.wrapMode == 2 || level(c) < T.kinsoku || level(c) == 0) break;
        longVowels = level(c) == 2 ? longVowels + 1 : 0;
        ++k;
        last = c;
        if (k > 3) break;
    }
    for (; k < T.count; ++k, ++n) {
        const int c = taken(-k);
        if (c == kSpace || c == '-') break;
        if (isFull(c) && (T.wrapMode == 2 || level(c) < T.kinsoku || level(c) != 5)) break;
    }
    bool go = true;
    if (longVowels < 2 || startLevel(taken(-1 - n)) == 2) {
        if (small != 0 && charClassOf(taken(-1 - n)) != kCharSmallKana) {
            --n;
        } else if (small < 2 || n < small) {
            if (n == 3 && best < startLevel(taken(-3))) n = bestAt;
            go = small < 2;
        } else {
            n += 1 - small;
        }
    } else {
        n += 1 - longVowels;
        if (n > 1) --n;
        go = small < 2;
    }
    if (!go || n == 0) return false;
    carryBack(n);
    while (g(T.count).ch == kSpace && T.carry_ > 0) {  // the exe counts on below 0 when spaces follow; there are none then
        ++T.count;
        --T.carry_;
    }
    T.wrap = true;
    next = Next::kLoop;
    return true;
}

// 0x478591: the line ends in front of the word or the digits that stand there.
EarlyLayoutRun::Next EarlyLayoutRun::breakAnywhere() {
    const bool wasAlnum = fullAlnum;
    ch = in.at();
    const int kind = charClassOf(ch);
    int back = 0;
    bool digits = false;
    if (((isFull(ch) || kind == kCharMark) && !isCyrillic(ch) && !wasAlnum) || (kind >= kCharOpen && kind <= 9)) {
        if (kind != kCharFullDigit) {
            T.wrap = true;
            return Next::kLoop;
        }
        digits = true;
        for (int i = T.count - 1; i >= 0; --i)
            if (charClassOf(g(i).ch) != kCharFullDigit) {
                back = T.count - i - 1;
                break;
            }
    } else {
        for (int i = T.count - 1; i >= 0; --i) {
            const int c = g(i).ch, k = charClassOf(c);
            if ((c != '.' && isFull(c) && k != kCharFullLetter && k != kCharFullDigit && !isCyrillic(c) && k != kCharOpen) || c == kSpace ||
                c == '/' || c == ':' ||
                (c == '.' && (charClassOf(i > 0 ? g(i - 1).ch : 0) != kCharFullDigit || charClassOf(g(i + 1).ch) != kCharFullDigit))) {
                back = T.count - i - 1;
                break;
            }
        }
    }
    if (back > 0) {
        takeBack(back, true);
        if (back > 3)
            T.newLine = 2;
        else
            T.wrap = true;
    }
    if (T.newLine != 0 || T.wrap) {
        again();
        if (!digits) T.wrap = true;
    } else {
        T.wrap = true;
    }
    return Next::kLoop;
}

// ---- marks that give way ----

EarlyLayoutRun::Next EarlyLayoutRun::narrow() {
    if (T.newLine != 0 || T.wrap) return Next::kLoop;
    const int nextKind = charClassOf(nextCh), fontHalf = font(T.size).size / 2;
    if ((close || stop) && !half) {
        if (nextKind == kCharClose || nextKind == kCharStop || nextKind == kCharMiddleDot) width = T.size / 2 & 0xffff;
        if (close && nextCh == 0xff01) width = (T.size - T.size * 8 / 0x18) & 0xffff;
        if (close && nextKind == kCharSmallKana) width = (T.size - T.size * 4 / 0x18) & 0xffff;
    }
    if (T.rubyState_ == 0 && charClassOf(ch) == kCharMiddleDot) {
        if (T.marks == 1 && (nextKind == kCharOpen || nextKind == kCharClose)) {
            width = T.size / 2 & 0xffff;
            crop = font(T.size).size / 4;
        } else {
            addSqueeze(static_cast<int16_t>(width) / 2, static_cast<int16_t>(width) / 2);
        }
    }
    if (open) {
        const auto cut = [&] {
            width = T.size / 2 & 0xffff;
            crop = fontHalf;
        };
        if (T.justify != 0 && !half) {
            if (T.x == std::abs(T.lineIndent)) {
                if (advance(font(T.size), ch) == T.size) cut();
                justifyFrom = 1;
            } else {
                if (nameEnded) justifyFrom = T.count + 1;
                if (T.marks != 0) cut();
                if (!nameEnded && static_cast<int16_t>(width) == T.size) addSqueeze(width / 2, width / 2);
            }
        }
        T.marks = 1;
    } else {
        nameEnded = false;
        T.marks = 0;
    }
    if (stop || close) {
        T.marks = stop ? 2 : 3;
        if (T.justify != 0 && static_cast<int16_t>(width) == T.size && !half && nextKind != kCharOpen) addSqueeze(width / 2, width / 2);
    }
    if (T.justify != 0 && ch == kSpace && ((!isFull(prev) && !mark) || isCyrillic(prev)))
        addSqueeze(T.size * 5 / 0x12, T.size / 2 - T.size * 5 / 0x12);
    return Next::kGoOn;
}

// The space behind ! and ?.
EarlyLayoutRun::Next EarlyLayoutRun::space() {
    in.takeKnown();
    if (charClassOf(ch) != kCharMark) {
        if (T.markSpace != 0) {
            const TextFont& f = font(T.size);
            const int spaceWidth = f.size / 2 * T.size / f.size & 0xffff;
            if (charClassOf(ch) == kCharSpace) {
                ch = kSpace;
                T.markSpace = 0;
                width = spaceWidth;
            } else if (ch != '$') {
                ch = kSpace;
                width = spaceWidth;
                in.back();
                T.markSpace = 0;
            }
            if (T.justify != 0) addSqueeze(static_cast<int16_t>(width) / 2, static_cast<int16_t>(width) / 2);
        }
        return breaks();
    }
    if (T.afterMark != 0) return breaks();
    if (ch != kNote) {
        if (T.nameState != 1) T.markSpace = 1;
        return breaks();
    }
    if (T.count > 0) {  // the note: not behind a bracket or a space
        const int kind = charClassOf(prev);
        if (!(kind >= kCharOpen && kind <= 9 && isFull(prev)) && kind != kCharSpace) T.markSpace = 1;
    }
    return tag();
}

// 0x47965f: new lines, tabs and the end of a name.
EarlyLayoutRun::Next EarlyLayoutRun::breaks() {
    int after = nextCh;
    if (ch == '\r' || ch == '\n') {
        if (!T.noNewLines && (T.count != 0 || !T.wrapped)) T.newLine = 1;
        if (in.at() == (ch == '\r' ? u'\n' : u'\r')) {
            in.skip();
            after = in.at();
        }
    } else if (ch == '\t') {
        if (!T.tabKeepsWords) {
            T.lineAlign = 2;
        } else if (tabFrom_ < 0) {
            tabFrom_ = static_cast<int>(in.pos());
            tabCount_ = T.count;
        } else {
            tabFrom_ = -1;
        }
        return Next::kLoop;
    } else if (ch == '@') {
        return nameEnd();
    } else {
        return tag();
    }
    if (!T.scrolls || after != 0) return Next::kLoop;
    T.newLine = 1;
    return Next::kEnd;
}

EarlyLayoutRun::Next EarlyLayoutRun::nameEnd() {
    if (T.nameState != 1) return Next::kLoop;
    if (!T.nameBeside && T.language == kTextEnglish) {
        const TextFont& f = font(T.size);
        put(g(T.count), kSpace, 0, (f.size / 2 + f.size / 2 * T.size) / f.size, T.size, T.palette);
        ++T.count;
    }
    if (T.fullScreen) {
        const size_t slot = static_cast<size_t>(T.slot);
        if (!T.nameBeside) {
            T.nameCount[slot] = T.count;
            T.x += T.baseSize / 2 + std::max(0, T.nameWidth - T.x);
            T.lineIndent = T.startX[slot] = -T.x;
            clearSqueeze();
        } else {
            T.lineIndent = T.startX[slot] = 0;
            T.quoteX = 0;
        }
    }
    T.size = T.baseSize;
    T.colour = T.baseColour;
    T.palette = T.basePalette;
    T.nameGlyphs = T.count;
    T.nameState = 2;
    if (T.separateName || T.nameBeside) T.newLine = 1;
    if (T.wrapMode == -1 && T.nameBeside) T.limit -= T.baseSize / 2;
    return Next::kLoop;
}

// ---- tags ----

// $I and $I{n}: where the following lines begin. $I0{n}: up to there. $I1{n}, $I2{n}: what stood since the last one is moved to
// the middle or the right of the room.
void EarlyLayoutRun::tab() {
    T.x -= T.tabIndent;
    int form = -1;
    for (int i = 0; i < 3; ++i) {
        const char16_t head[] = {static_cast<char16_t>(u'0' + i), u'{', 0};
        if (in.startsWith(head)) {
            form = i;
            in.skip();
        }
    }
    if (in.at() == u'{') {
        in.skip();
        const int to = in.number(0);
        in.find(u'}');
        in.skip();
        if (form < 0) T.tabIndent = to;
        const int room = to - T.x;
        if (room > 0) {
            if (form <= 0) put(g(T.count++), kLowLine, 0, room, T.size, T.palette);
            if (form == 1) {
                put(g(T.count++), kLowLine, 0, room / 2, T.size, T.palette);
                g(T.lastTab_).gap = static_cast<int16_t>(room - room / 2);
            }
            if (form == 2) g(T.lastTab_).gap = static_cast<int16_t>(room);
            T.x += room;
            T.lastTab_ = T.count;
            if (form >= 0) return;
        }
    } else {
        T.tabIndent = T.x;
    }
    T.lineIndent = T.startX[static_cast<size_t>(T.slot)] = 0;
    clearSqueeze();
}

void EarlyLayoutRun::colourTag() {
    const char16_t c = in.at();
    if (c != 0) in.skip();
    if (c == u'[') {
        uint32_t value = 0;
        if (in.at() == u']') {
            T.palette = T.basePalette;
        } else {
            const uint32_t rgb = in.hexNumber();
            T.palette = 0;
            value = 0xff000000u | (rgb & 0xff) << 16 | (rgb & 0xff00) | (rgb >> 16 & 0xff);
        }
        if (!T.alphaColours) T.colour = value == 0 ? T.baseColour : value;
        in.find(u']');
        in.skip();
        return;
    }
    if (T.justify > 0) T.palette = c >= u'0' && c <= u'9' ? c - u'0' : T.basePalette;
}

void EarlyLayoutRun::sizeTag() {
    T.smallAt = 0;
    switch (in.at()) {
        case u'U': T.smallAt = 1, in.skip(); break;
        case u'D': in.skip(); break;
        case u'M': T.smallAt = 2, in.skip(); break;
        default: break;
    }
    int size = 0;
    if (in.at() == u'(') {
        in.find(u')');  // what stands between is not read
        in.skip();
    } else if (in.at() >= u'0' && in.at() <= u'9') {
        const int a = in.next(), b = in.next(), c = in.next();
        size = (a * 10 + b - 0x210) * 10 + c - 0x30;
    }
    if (size == 0) size = T.baseSize;
    if (T.justify > 0) {
        T.size = size;
        if (T.count == 0) T.current_->height = static_cast<int16_t>(size);
    }
}

EarlyLayoutRun::Next EarlyLayoutRun::tag() {
    if (T.scrolls || ch != '$') {
        if (T.stopped) return Next::kLoop;
        return icon();
    }
    in.back();
    if (!in.atEnd()) in.skip();
    ch = in.at();
    if (ch == 0) return output();
    in.skip();
    switch (ch) {
        case 'I': tab(); return Next::kLoop;
        case 'C': colourTag(); return Next::kLoop;
        case 'S': sizeTag(); return Next::kLoop;
        case 'A': {
            int n = 0;
            if (in.at() >= u'0' && in.at() <= u'9') n = in.next() - u'0';
            if (T.rubyState_ == 2) {
                T.rubyAlign = static_cast<int8_t>(n);
            } else if (n == 0 || n == 2) {
                T.lineAlign = n;
            } else if (n == 1 && !T.noCentreTag) {
                T.lineAlign = 1;
                T.x -= std::abs(T.lineIndent);
                T.nameCount[static_cast<size_t>(T.slot)] = -1;
                T.lineIndent = T.tabIndent = 0;
            }
            return Next::kLoop;
        }
        case 't':
            if (T.fullScreen) T.nameState = 1, T.x = 0;
            return Next::kLoop;
        case 'b':
            if (T.rubyState_ != 0) T.rubyWhole_ = true;
            return Next::kLoop;
        case 'n':
            if (!T.noNewLines) T.newLine = 1;
            return Next::kLoop;
        case 'd': {
            if (T.nameState == 1) T.nameState = 2, nameEnded = true;
            if (T.nameState == 0 || (T.justify != 0 && T.nameBeside)) {
                if (!T.noNewLines) T.newLine = 2;
                return Next::kLoop;
            }
            // The name ends and the text goes on beside it: behind a space, unless a bracket follows.
            T.size = T.baseSize;
            int c = in.take();
            if (c == '$' && in.accept(u"C[]")) c = in.next();
            in.back();
            if (c == '$' || (charClassOf(c) == kCharOpen && isFull(c))) return Next::kLoop;
            ch = kSpace;
            const TextFont& f = font(T.size);
            width = advance(f, kSpace) * T.size / f.size & 0xffff;
            return output();
        }
        case 'T':
            if (in.next() == u'M') ch = 0x99, width = T.size & 0xffff;
            return output();
        case 'w': T.current_->partStart = true; return Next::kLoop;
        case 'j': {
            const char16_t c = in.next();
            T.wrapMode = c == u'1' ? 1 : c == u'2' ? 2 : 0;
            return Next::kLoop;
        }
        case 'K':
            T.tagK = in.number(0);
            if (T.tagK != 0) T.tagKLast = T.tagK;
            return Next::kLoop;
        case '[':
            if (T.noRuby) return output();
            T.rubyState_ = 1;
            T.rubyFirst_ = T.count;
            T.rubyX_ = T.x;
            T.rubyCount_ = 0;
            T.rubyWhole_ = false;
            T.rubyAlign = -1;
            return Next::kLoop;
        case '/':
            if (T.rubyState_ != 0) T.rubyState_ = 2;
            return Next::kLoop;
        case ']': {
            const Next next = endRuby();
            T.rubyState_ = 0;
            return next;
        }
        default: return icon();
    }
}

// ---- ruby ----

EarlyLayoutRun::Next EarlyLayoutRun::endRuby() {
    if (T.rubyState_ != 2 || T.justify < 1 || T.noRuby) return Next::kLoop;
    const int first = T.rubyFirst_, bases = T.count - first, room = T.limit + T.squeezeTotal_;
    int at = -1, cut = 0, end = T.rubyX_;  // the base characters that stay in this line, and how wide they are
    for (int i = first; i < T.count; ++i) {
        const int next = g(i).width + end;
        if (room < next) {
            at = i - first;
            cut = end - T.rubyX_;
            while (at > 0 && startLevel(g(first + at).ch) != 0) cut -= g(first + at--).width;
            break;
        }
        end = next;
    }
    if (cut == 0) {
        const int after = in.at();
        if (startLevel(after) == 0 || static_cast<int16_t>(widthOf(after, T.size)) + end <= room) {
            T.rubyWhole_ = false;
        } else {
            at = bases - 1;
            cut = end - T.rubyX_ - g(first + at).width;
        }
    }
    if (T.rubyWhole_) cut = 0;

    std::array<TextGlyph, 128> base{};
    for (int i = 0; i < bases && i < static_cast<int>(base.size()); ++i) base[static_cast<size_t>(i)] = g(first + i);
    int total = 0;
    for (int i = 0; i < bases; ++i) total += g(first + i).width;
    int rubyWidth = 0, count = 0;
    bool parts = false;  // "_": the places where the ruby may be cut
    std::vector<TextGlyph>& ruby = T.rubyTemp_;
    for (int i = 0; i < T.rubyCount_; ++i) {
        const TextGlyph& glyph = ruby[static_cast<size_t>(i)];
        if (glyph.ch == u'_') {
            parts = true;
        } else {
            rubyWidth += glyph.width;
            ++count;
        }
    }
    const float wide = static_cast<float>(total), chars = static_cast<float>(count);
    const float pitch = wide < chars * 15.0f ? 14.0f : 15.0f;
    const auto spread = [&](float x, float step) {
        for (int i = 0; i < T.rubyCount_; ++i) {
            TextGlyph& glyph = ruby[static_cast<size_t>(i)];
            if (glyph.ch == u'_') continue;
            glyph.x = static_cast<int16_t>(static_cast<int>(x));
            x += step;
        }
    };
    int split = -1, over = 0;
    bool placed = true;
    if (T.rubyAlign == 1)
        spread(0.0f, pitch);
    else if (T.rubyAlign == 2)
        spread(static_cast<float>(total - rubyWidth), pitch);
    else if (T.rubyAlign == 4 && bases == count)
        spread(static_cast<float>((base[0].width - kRubySize) / 2), static_cast<float>(bases != 0 ? total / bases : 0));
    else if (T.rubyAlign == -1 && (wide - chars * pitch) * 0.5f + static_cast<float>(T.rubyX_) < 0.0f)
        spread(static_cast<float>(-T.rubyX_), pitch);
    else if (cut != 0 || end < T.limit || chars * pitch <= wide)
        spread((wide - chars * pitch) * 0.5f, pitch);
    else
        spread(wide - chars * pitch, pitch), placed = false;

    if (cut == 0 || !placed) {
        if (T.rubyX_ + total > T.limit && !T.rubyWhole_) squeeze(T.rubyX_ - T.limit + total);
    } else {
        const int beyond = std::max(0, end - T.limit);
        for (int i = 0; i < T.rubyCount_; ++i) {
            const TextGlyph& glyph = ruby[static_cast<size_t>(i)];
            if (glyph.ch == u'_' || T.limit + beyond > glyph.width + glyph.x + T.rubyX_) continue;
            split = i;
            if (parts) {
                int n = 0;
                for (split = 0; split < T.rubyCount_; ++split)
                    if (ruby[static_cast<size_t>(split)].ch == u'_' && at <= ++n) break;
            } else {
                while (split > 0 && startLevel(ruby[static_cast<size_t>(split)].ch) != 0) --split;
            }
            break;
        }
        if (cut > 0 && T.limit < cut + T.rubyX_) squeeze(cut + T.rubyX_ - T.limit);
        if (split >= 0) {
            static const TextGlyph kBehind{};
            const TextGlyph& glyph = split < static_cast<int>(ruby.size()) ? ruby[static_cast<size_t>(split)] : kBehind;
            over = glyph.width + glyph.x - T.limit + T.rubyX_;
        }
    }

    int cutCount = 0;
    insertRuby(base, bases, total, at, cut, over, split, cutCount);
    if (!T.rubyWhole_) {
        if (cutCount == 0) return Next::kLoop;
        T.rubyCarry_ = T.count - cutCount;
        T.count = cutCount;
    } else {
        if (end - T.baseSize + total < T.limit + T.squeezeTotal_) return Next::kLoop;
        T.rubyCarry_ = T.count - first;
        T.count = first;
        T.x -= total;
        if (T.rubyCarry_ > 3) {
            T.newLine = 1;
            return Next::kLoop;
        }
    }
    T.wrap = true;
    return Next::kLoop;
}

// The ruby goes into the line in front of its base; what belongs to the next line in front of the first base character there.
void EarlyLayoutRun::insertRuby(const std::array<TextGlyph, 128>& base, int bases, int total, int at, int cut, int over, int split,
                                int& cutCount) {
    const auto baseAt = [&](int i) { return i >= 0 && i < static_cast<int>(base.size()) ? base[static_cast<size_t>(i)] : TextGlyph{}; };
    const auto above = [&](int n) {  // the middle of base character n
        float sum = 0.0f;
        for (int i = 0; i < n; ++i) sum += static_cast<float>(baseAt(i).width);
        return static_cast<int16_t>(static_cast<int>(static_cast<float>((baseAt(n).width - kRubySize) / 2) + sum));
    };
    const std::vector<TextGlyph>& ruby = T.rubyTemp_;
    T.count = T.rubyFirst_;
    int r = 0, placed = 0, back = 0;
    for (int b = 0; b < bases; ++b) {
        if (cut != 0 && at == b) cutCount = T.count;
        for (; r < T.rubyCount_; ++r) {
            const TextGlyph& from = ruby[static_cast<size_t>(r)];
            if (from.ch == u'_') continue;
            if (split != -1 && split <= r) {
                if (T.count > 0 && split > -1 && back == 0) back = from.x - 3;
                placed = 0;
                break;
            }
            TextGlyph& to = g(T.count);
            to = from;
            to.x = static_cast<int16_t>(to.x - over);
            if (split > -1) {
                int n = 0;
                for (int i = 0; i < split; ++i)
                    if (ruby[static_cast<size_t>(i)].ch != u'_') ++n;
                if (T.rubyAlign == 4 || split == 1) {
                    to.x = above(placed);
                } else {
                    const float wide = static_cast<float>(cut), pitch = wide < static_cast<float>(n) * 15.0f ? 14.0f : 15.0f;
                    const float all = static_cast<float>(n) * pitch, rest = wide - all, x = static_cast<float>(placed) * pitch;
                    to.x = static_cast<int16_t>(static_cast<int>(wide <= all ? x + rest : rest * 0.5f + x));
                    to.ruby = static_cast<int8_t>(-at);
                }
            }
            ++T.count;
            ++placed;
        }
        if (b == at && r < T.rubyCount_) {
            const int from0 = r;
            for (; r < T.rubyCount_; ++r) {
                const TextGlyph& from = ruby[static_cast<size_t>(r)];
                if (from.ch == u'_') continue;
                TextGlyph& to = g(T.count);
                to = from;
                to.x = static_cast<int16_t>(to.x - back);
                if (split > -1 && at != 0) {
                    if (T.rubyAlign == 4 || T.rubyCount_ - from0 == 1) {
                        to.x = above(placed);
                    } else {
                        const int need = static_cast<int>(static_cast<float>(T.rubyCount_ - split) * 15.0f), rest = total - cut;
                        const float x = rest < need ? static_cast<float>(placed) * 14.0f
                                                    : static_cast<float>((rest - need) / 2) + static_cast<float>(placed) * 15.0f;
                        to.x = static_cast<int16_t>(static_cast<int>(x));
                        to.ruby = static_cast<int8_t>(to.ruby + at);
                    }
                }
                ++T.count;
                ++placed;
            }
        }
        g(T.count++) = baseAt(b);
    }
}

// ---- putting characters into the line ----

// U+FF03, a letter A to C and two digits, all full-width: a cell of one of the icon sheets.
EarlyLayoutRun::Next EarlyLayoutRun::icon() {
    if (ch != 0xff03) return output();
    const int sheet = in.at() - 0xff21;
    if (sheet < 0 || sheet > 2) {
        T.wrapped = false;
        wrote = T.written = true;
        return Next::kLoop;
    }
    in.skip();
    in.remember();
    const int tens = in.at();
    in.seek(in.pos() + 1);
    in.remember();
    const int number = in.at() + tens * 10 - 0xff10 * 11;
    in.seek(in.pos() + 1);
    TextGlyph& to = g(T.count);
    if (T.icons[static_cast<size_t>(sheet)].loaded) {
        putIcon(to, number, sheet, T.size);
        to.marks = static_cast<uint8_t>(T.palette);
    } else {
        put(to, kWideSpace, crop, width, T.size, T.palette);
    }
    to.colour = T.colour;
    T.current_->height = std::max(T.current_->height, static_cast<int16_t>(T.size));
    T.x += to.width;
    ++T.count;
    T.wrapped = false;
    wrote = T.written = true;
    return Next::kLoop;
}

EarlyLayoutRun::Next EarlyLayoutRun::output() {
    const TextIcons& icons = T.icons[0];
    const int firstIcon = static_cast<int16_t>(icons.first);
    const auto done = [&] {
        T.wrapped = false;
        wrote = T.written = true;
        return Next::kLoop;
    };
    if (ch >= firstIcon && ch < icons.count + firstIcon && T.justify > 0) {
        TextGlyph& to = g(T.count);
        if (icons.loaded) {
            putIcon(to, ch - firstIcon, 0, T.size);
            to.marks = static_cast<uint8_t>(T.palette);
        } else {
            put(to, kWideSpace, crop, static_cast<int16_t>(width), T.size, T.palette);
        }
        to.colour = T.colour;
        T.current_->height = std::max(T.current_->height, static_cast<int16_t>(T.size));
        T.x += to.width;
        ++T.count;
        return done();
    }
    const int keyword = T.justify < 1 ? 0 : T.tagK;
    if (T.rubyState_ == 2) {
        const int kern = T.justify != 0 ? earlyKerning(static_cast<char32_t>(ch), static_cast<char32_t>(nextCh), kRubySize) : 0;
        int w = static_cast<int16_t>(width) * kRubySize / T.size;
        const int own = advance(font(kRubySize), ch);
        if (own != kRubySize) w = own;
        if (T.rubyTemp_.size() <= static_cast<size_t>(T.rubyCount_)) T.rubyTemp_.resize(static_cast<size_t>(T.rubyCount_) + 1);
        TextGlyph& to = T.rubyTemp_[static_cast<size_t>(T.rubyCount_)];
        put(to, ch, crop * kRubySize / T.size, w, kRubySize, T.palette);
        to.ruby = static_cast<int8_t>(T.rubyFirst_ - T.count);
        to.kern = static_cast<int8_t>(kern);
        to.colour = T.colour;
        to.setKeyword(keyword);
        ++T.rubyCount_;
        return done();
    }
    if ((ch == kWideSpace && T.skipWideSpaces) || (ch == kLowLine && T.dropLowLines != 0)) return done();
    const int kern = T.justify != 0 ? earlyKerning(static_cast<char32_t>(ch), static_cast<char32_t>(nextCh), T.size) : 0;
    TextGlyph& to = g(T.count);
    put(to, ch, crop, static_cast<int16_t>(width), T.size, T.palette);
    to.kern = static_cast<int8_t>(kern);
    to.colour = T.colour;
    to.setKeyword(keyword);
    T.current_->height = std::max(T.current_->height, static_cast<int16_t>(T.size));
    T.x += to.width - kern;
    if (T.smallAt != 0 && T.size < T.baseSize) T.current_->smallAt = T.smallAt;
    if (T.nameState == 1) {
        if (T.size < T.baseSize) T.current_->smallAt = 2;
    } else if (open && T.count == 0 && T.quoteIndent && T.quoteX == 0) {
        T.quoteX = T.x;
    }
    ++T.count;
    return done();
}

// ---- the end: where everything stands ----

void EarlyLayoutRun::finish() {
    T.startX[static_cast<size_t>(T.slot)] = T.lineIndent;
    if (T.count > 0) {
        halveLast(true);
        squeeze(0);
    }
    if (T.slot < T.maxLines) {
        T.glyphTotal += T.count - firstGlyph;
        lineFacts(*T.current_, T.lineAlign < 0 ? T.align : T.lineAlign);
        if (T.lineIndex == T.lineCount && T.lineCount < T.maxLines) ++T.lineCount;
    }
    if (T.paletteColours != nullptr) T.current_->palette = T.paletteColours;
    if (!T.lines_.empty()) place();
    if (T.separateName && T.nameState != 0 && more == 0 && !T.fullScreen) placeName();
}

void EarlyLayoutRun::place() {
    int y = 0;
    if (firstLine > 0) {
        const TextLine& before = lineAt(wrapSlot(T.ringStart - 1 + firstLine));
        y = T.lineHeight(before) + before.y + T.lineSpacing;
    }
    for (int i = firstLine; i < T.lineCount; ++i) {
        const int slot = wrapSlot(T.ringStart + i);
        TextLine& line = lineAt(slot);
        line.width = 0;
        line.boxWidth = static_cast<int16_t>(T.width);
        for (int j = std::max(0, T.nameCount[static_cast<size_t>(slot)]); j < line.glyphs; ++j) {
            TextGlyph& glyph = at(static_cast<int64_t>(line.first) + j);
            if (glyph.ch == kDash) {
                glyph.width = glyph.size;
                glyph.srcWidth = static_cast<uint8_t>(font(T.size).size);
                glyph.crop = 0;
            }
            if (glyph.ruby == 0) line.width = static_cast<int16_t>(line.width + glyph.width - glyph.kern + glyph.gap);
        }
        line.y = y;
        y += T.lineHeight(line) + T.lineSpacing;
    }
    int above = heightBefore;
    for (int i = firstLine; i < T.lineCount; ++i) {
        const int slot = wrapSlot(T.ringStart + i);
        if (lineAt(slot).width != 0) placeLine(i, slot, above);
        above += lineAt(slot).height + lineAt(slot).spacing;
    }
}

void EarlyLayoutRun::placeLine(int i, int slot, int above) {
    TextLine& line = lineAt(slot);
    const auto glyph = [&](int n) -> TextGlyph& { return at(static_cast<int64_t>(line.first) + n); };
    const auto step = [](const TextGlyph& t) { return t.gap + (t.width - t.kern); };
    int box = T.width;
    if (T.fullHeight != 0 && T.fullHeight - T.baseSize < above + T.baseSize) box -= T.baseSize / 2;
    T.widest = std::max(T.widest, static_cast<int>(line.width));
    int wide = line.width, from = 0, room = box;
    const int start = T.startX[static_cast<size_t>(slot)], name = T.nameCount[static_cast<size_t>(slot)];
    float x = static_cast<float>(start);
    if (line.align == 2) {
        const int shown = T.boxLines == 0 ? T.lineCount : T.boxLines;
        int left = box - wide;
        // Room for the mark that waits at the end of the text.
        if (slot == T.lineCount - 1 && shown - 1 <= slot) left -= T.size;
        x = static_cast<float>(left);
        room = wide;
    } else if (name < 1) {
        if (start < 0) {
            x = -x;
            for (int at = 0; from < line.glyphs && static_cast<float>(at) < x; ++from) {
                glyph(from).x = static_cast<int16_t>(glyph(from).gap + at);
                if (glyph(from).ruby == 0) at += step(glyph(from));
            }
        } else {
            line.width = static_cast<int16_t>(line.width + start);
            wide += start;
        }
    } else {
        // Both loops take the kerning of the first glyph for every one (0x47b9xx).
        x = -x;
        const int kern = glyph(0).kern;
        int nameWide = 0;
        for (int j = 0; j < name; ++j) nameWide += glyph(j).width + glyph(j).gap - kern;
        int at = std::max(0, -(T.baseSize / 2) - nameWide - start) + 3;
        for (; from < name; ++from) {
            glyph(from).x = static_cast<int16_t>(glyph(from).gap + at);
            if (glyph(from).ruby == 0) at += glyph(from).gap + (glyph(from).width - kern);
        }
        room = static_cast<int>(static_cast<float>(box) - x);
        line.width = static_cast<int16_t>(line.width + static_cast<int16_t>(static_cast<int>(x)));
    }

    int fills = room;
    if (line.align == 3) {
        T.widest = std::max(T.widest, room);
        fills = wide;
    } else if (line.align != 4 && line.align != 0 && line.align != 1) {
        fills = wide;
    }
    float more = static_cast<float>(room - fills);
    const auto spreads = [&](int n) { return (isFull(glyph(n).ch) || glyph(n).ch == kSpace) && (i != firstLine || justifyFrom <= n); };
    int gaps = 0;
    for (int j = from; j < line.glyphs - 1; ++j) {
        if (glyph(j).ch == kEllipsis)
            while (glyph(j + 1).ch == kEllipsis) ++j;
        if (glyph(j).ch != kLowLine && spreads(j) && glyph(j).ruby == 0) ++gaps;
    }
    if (gaps != 0) more /= static_cast<float>(gaps);
    if (static_cast<float>(T.size / 2) < more) more = 0.0f;

    const auto cut = [](float v) { return static_cast<int16_t>(static_cast<int>(v)); };
    for (int j = from; j < line.glyphs; ++j) {
        TextGlyph& t = glyph(j);
        if (t.ruby < 0) {
            t.x = static_cast<int16_t>(t.x + cut(x));
            t.ruby = static_cast<int8_t>(-t.ruby);
        } else if (t.ruby == 0) {
            if (i == firstLine && j < firstGlyph) {  // stands already
                x += static_cast<float>(step(t));
                continue;
            }
            t.x = static_cast<int16_t>(cut(x) + t.gap);
            x += static_cast<float>(step(t));
            if (t.ch == kEllipsis)
                while (glyph(j + 1).ch == kEllipsis) {
                    ++j;
                    glyph(j).x = static_cast<int16_t>(cut(x) + glyph(from).gap);  // so the exe: not its own (0x47be4c)
                    x += static_cast<float>(step(glyph(j)));
                }
            if (spreads(j)) x += more;
        }
    }
    joinDashes(line, slot);
}

// Dashes beside each other become one: the soft ends of their pictures are left out where another one follows.
void EarlyLayoutRun::joinDashes(TextLine& line, int slot) {
    const auto glyph = [&](int n) -> TextGlyph& { return at(static_cast<int64_t>(line.first) + n); };
    const int fontSize = font(T.size).size;
    int run = 0;
    for (int j = 0; j < line.glyphs; ++j) {
        TextGlyph& t = glyph(j);
        if (t.ch != kDash || j < 1 || t.ruby != 0 || glyph(j - 1).ch != kDash) {
            run = 0;
            continue;
        }
        if (slot != firstLine || firstGlyph <= j) {
            TextGlyph& before = glyph(j - 1);
            if (run != 0) {
                before.crop = 1;
                before.srcWidth = static_cast<uint8_t>(fontSize - 2);
            } else if (before.width == before.size) {
                ++before.x;
                --before.width;
                before.crop = 0;
                before.srcWidth = static_cast<uint8_t>(fontSize - 1);
            }
            before.width = static_cast<int16_t>(t.x - before.x);
            t.crop = 1;
            t.srcWidth = static_cast<uint8_t>(fontSize - 1);
        }
        if (j + 1 < line.glyphs && t.width == t.size && glyph(j + 1).ch != kDash) --t.width;
        ++run;
    }
}

void EarlyLayoutRun::placeName() {
    int x = 0;
    for (int j = 0; j < T.nameLine.glyphs; ++j) {
        TextGlyph& t = at(static_cast<int64_t>(T.nameLine.first) + j);
        t.x = static_cast<int16_t>(j < 1 || t.ch != kDash || T.face == 1 ? x : x - 1);
        x += t.width - t.kern;
    }
    T.nameLine.width = static_cast<int16_t>(T.nameLine.width + x);
}

int EarlyLayoutRun::run() {
    if (T.maxLines <= T.lineCount && more == 0) return T.lineCount;
    if (!begin()) return T.lineCount;
    Next next = Next::kLoop;
    size_t passes = 0;  // a box too narrow for one character would go on without end
    while (next == Next::kLoop) {
        if (++passes > 64 * (static_cast<size_t>(T.maxLines) + 4096)) fail("text layout: the box is too narrow");
        next = top();
        if (next == Next::kGoOn) next = fetch();
        if (next == Next::kGoOn) next = fit();
        if (next == Next::kGoOn) next = narrow();
        if (next == Next::kGoOn) next = space();
    }
    if (next == Next::kFull || wrote) finish();
    return T.lineCount;
}

int TextLayout::layoutEarly(std::u16string_view text, int more) {
    if (fonts_->list(TextFonts::kMain).empty()) fail("text layout: there are no fonts");
    return EarlyLayoutRun(*this, text, more).run();
}

}  // namespace nyan::luca
