#pragma once

// Fonts as the text layout sees them, and the layout itself: a string with tags in, lines of placed glyphs out.
// Nothing here draws. The class follows the exes' cText (Kanon.exe vtable 0x14048d100): the names are ours, the number
// behind a field is its offset there, so that the notes, the exe and this file can be read side by side.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/luca/font_info.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/text_tags.hpp"

namespace nyan::luca {

struct Texture;  // draw.hpp

// The languages as the exes number them.
enum TextLanguage : int {
    kTextDefaultLanguage = -1,  // the game's current one
    kTextJapanese = 0,
    kTextEnglish = 1,
    kTextChinese = 2,
};

// One size of a font: the numbers of its info file (font_info.hpp reads the file).
struct TextFont {
    int id = 0;                   // the file's id in its pack
    int size = 0;                 // pixels of the em
    std::vector<uint16_t> glyphs; // character -> glyph, 0 = none; 65536 entries
    std::vector<int16_t> bearing;  // by glyph: how far to the right it is drawn; only KOUSAI_TOSHI.exe uses it
    std::vector<int16_t> advance;  // by glyph
    std::vector<int16_t> shift;    // by glyph: how far below the line's top it is drawn
    bool sixteenths = false;       // the three above are in sixteenths of a pixel: KOUSAI_TOSHI.exe
    bool vertical = false;        // +0x1c (CARTAGRA.exe): from the list of vertical fonts
    int cell = 0;                 // +0xc: the glyphs' pictures lie in cells of this size,
    int columns = 0;              // +0x50138: so many beside each other
    const Texture* sheet = nullptr;  // +0x50020: their picture; FontStore sets it, none while it is not loaded

    // A whole info file, as Kanon.exe 0x1400f1710 / CARTAGRA.exe 0x140149740 read it. Throws nyan::Error on bad data.
    // Early: the form of LITBUS_WIN32.exe 0x4456a0; `columns` is 0 until the picture is there.
    static TextFont read(ByteSpan info, int id, FontInfo::Form form = FontInfo::Form::Plain);
    bool early = false;           // spaces are half as wide as the size
    mutable bool wanted = false;  // a text has asked for it: FontStore::frame() sees to its picture

    // How wide a glyph is: one without a number is as wide as the size (KOUSAI_TOSHI.exe 0x14012c840 drops what is no whole pixel).
    int advanceOfGlyph(size_t glyph) const {
        const int a = glyph < advance.size() ? advance[glyph] : 0;
        return a == 0 ? size : sixteenths ? a / 16 : a;
    }
    // Kanon.exe 0x1400fac80. `language` (not -1 here) decides how wide a space is, unless `space` says it.
    int advanceOf(char32_t ch, int language, int space = 0) const;
};

// Pixels to take away between two characters (Kanon.exe 0x1401023a0, CARTAGRA.exe 0x14015b930).
struct Kerning {
    // The game draws at 1920x1080: kana are kerned at another set of sizes then (Kanon.exe 0x1400efa90).
    bool wide = false;
    TextRules rules;

    // `vertical`: the font of the left one is a vertical one (CARTAGRA.exe).
    int operator()(char32_t left, char32_t right, int size, int language, bool vertical = false) const;
};

// The fonts of a game, by the kind of file they came from. Each list holds one entry per size.
class TextFonts {
public:
    enum List { kMain, kPatch, kVertical, kChinese, kChinesePatch, kTraditional, kTraditionalPatch, kLists };

    // The list for an info file, by its name in a *__INFO.PAK: "info", "patch_info", "zc_info" or "zcpatch_info" and the
    // size. `vertical`: the pack lies in the folder for vertical text, font_*_v, which only CARTAGRA.exe looks for.
    // kLists for any other name. (Kanon.exe 0x1400ec570, CARTAGRA.exe 0x140143900.)
    static List listOf(std::string_view entry, bool vertical = false);

    // Puts a font into its list. The exes keep every list sorted by size, the largest first (Kanon.exe 0x140103470).
    void add(List list, TextFont font);
    const std::vector<TextFont>& list(List which) const { return lists_[which]; }
    std::vector<TextFont>& list(List which) { return lists_[which]; }

    // The language "-1" stands for.
    int language = kTextJapanese;
    Kerning kern;

    // Kanon.exe 0x1400f0ca0, CARTAGRA.exe 0x140148640: the font of this size that has the character (ch < 0: any), else
    // the next smaller one, else the largest. nullptr only when there is no font at all.
    const TextFont* find(int family, int size, int ch, int language) const;

private:
    const TextFont* look(int family, int size, int ch, int language) const;

    std::array<std::vector<TextFont>, kLists> lists_;
};

// The same of LITBUS_WIN32.exe (0x44b2b0; text_layout_early.cpp): Latin letters by a table, everything else by simple rules.
int earlyKerning(char32_t left, char32_t right, int size);
// Its tables of characters: what one is, and how strongly it refuses to begin or end a line (0x42dbc0, 0x4735f0).
int earlyCharClass(char32_t c);
int earlyLineStart(char32_t c);
int earlyLineEnd(char32_t c);

// A placed character. Field order and types are those of the exes (0x1c bytes), which makes comparing them easy.
struct TextGlyph {
    uint32_t colour = 0;   // 0xAABBGGRR
    char16_t ch = 0;
    int16_t x = 0;         // from the line's left edge
    int16_t y = 0;         // +8
    int16_t gap = 0;       // extra room before it (tab stops, justifying)
    int16_t width = 0;     // on the screen
    int16_t height = 0;
    int8_t crop = 0;       // columns left out at the left of the glyph's cell
    uint8_t srcWidth = 0;  // columns taken from the cell
    int8_t source = 0;     // > 0: icon font + 1; < 0: -family
    int8_t spacing = 0;    // room after it
    int8_t kern = 0;       // taken away after it
    int8_t raise = 0;      // $S's third number; kRaiseTop, kRaiseMiddle
    uint8_t size = 0;
    uint8_t marks = 0;     // bits 0-5 palette entry, kKeep, kWordStart
    uint8_t style = 0;     // kItalic, kNoSpaceAfter, ...
    int8_t ruby = 0;       // not 0: a ruby character
    uint8_t underline = 0; // $L
    uint8_t unused = 0;

    static constexpr int8_t kRaiseTop = 0x7e, kRaiseMiddle = 0x7f;
    static constexpr uint8_t kPalette = 0x3f, kKeep = 0x40, kBreak = 0x80;
    static constexpr uint8_t kItalic = 1, kNoSpaceAfter = 2;
    // The number of the keyword the glyph belongs to ($K of LITBUS_WIN32.exe, its glyph +0xe); 0 = none. The bytes are free there.
    int keyword() const { return static_cast<int16_t>(underline | unused << 8); }
    void setKeyword(int number) { underline = static_cast<uint8_t>(number), unused = static_cast<uint8_t>(number >> 8); }
    static constexpr uint8_t kSideways = 4;  // vertical text: one of a group of digits that stands upright in one cell
};
static_assert(sizeof(TextGlyph) == 0x1c);

// Pictures that stand for characters (cText +0x330): a run of character codes drawn from a sheet instead of a font.
struct TextIcons {
    bool loaded = false;    // +0x330: there is a picture
    const Texture* picture = nullptr;  // what Text draws; the layout only asks for `loaded`
    int16_t width = 0;      // +0x350: of a cell
    int16_t height = 0;     // +0x358
    uint16_t first = 0;     // +0x360: the first character code
    int16_t count = 0;      // +0x368
    int8_t outlined = 0;    // +0x370: drawn with the text's outline or shadow
    int8_t coloured = 0;    // +0x374: drawn in the text's colour
};

// One line of text (0xd8 bytes in the exe).
struct TextLine {
    uint16_t family = 0;        // +0
    int16_t mainGlyphs = 0;     // +2: without ruby
    int16_t glyphs = 0;         // +4
    int16_t width = 0;          // +6
    int16_t height = 0;         // +8
    int16_t boxWidth = 0;       // +0xa
    int16_t forcedWidth = 0;    // +0xc
    int16_t x = 0;              // +0xe: where the line stands on the screen, written by the drawing of the box
    float top = 0.0f;           // +0x10: the same; `y` comes on top of it
    int y = 0;                  // +0x14
    int16_t ownShadow = -1;     // +0x1a: styles 2 and 4: how much of the shadow is taken away, -1 = the setting
    int8_t align = 0;           // +0x1c
    bool rubyFull = false;      // +0x1d: ruby adds its whole height to the line; set by the owner (the message log)
    int8_t above = 0;           // +0x1e: room above the text, contained in height; the message log's, never set back
    uint8_t rubyHalf = 0;       // +0x1f: ... or half of it
    bool partStart = false;     // +0x20: $w, see TextReveal
    bool fullScreen = false;    // +0x21: cText +0x381
    bool nameBeside = false;    // +0x22: cText +0x293
    int8_t spacing = 0;         // +0x23
    int8_t rubyHeight = 0;      // +0x24
    int8_t language = 0;        // +0x25
    int8_t smallAt = 0;         // LITBUS_WIN32.exe +0x41: where the smaller characters of the line stand: 0 bottom, 1 top, 2 middle
    int8_t underlineOffset = 0; // +0x26: moves the lines of $L up or down
    uint8_t lowLineBlank = 1;   // +0x27: cText +0x39d
    std::array<int32_t, 4> user{};  // +0x28: its owner's numbers (the log: voice, entry, read before)
    uint8_t alpha = 0xff;       // +0x3b: written while a text appears, never read by the drawing
    std::array<uint32_t, 4> corners{0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};  // +0x3c: a gradient over each
                                // character: top left, top right, bottom left, bottom right
    const uint32_t* palette = nullptr;  // +0x50: colours for TextGlyph::kPalette, from cText +0x1b8
    uint32_t tint = 0;          // +0x58: a colour laid over everything, as strong as its alpha
    int8_t style = 0;           // +0xbc (CARTAGRA.exe +0xcc): what is drawn behind the characters, see Text
    uint32_t styleColour = 0;   // +0xc0 (+0xd0): of the outline or shadow
    const TextFont* font = nullptr;    // +0x68: the font when the caller gave one
    const TextFont* verticalFont = nullptr;  // +0x70 in CARTAGRA.exe, whose fields behind it all stand 0x10 later
    const TextFont* rubyFont = nullptr;      // +0x78 there
    std::array<TextIcons, 4> icons{};  // +0x70 to +0xb7
    size_t first = 0;           // +0xc8: where its glyphs begin in TextLayout::pool()
    bool placed = false;        // +0xc8 is set
};

// What a new text box takes over from the game's settings object (Kanon.exe 0x141640150, CARTAGRA.exe 0x1417bf2a0, class
// cDefine; the values here are Kanon.exe's), and which exe's rules it follows.
struct TextDefaults {
    TextRules rules;
    int rubySize = 12;
    int rubyPitch = 14;
    int rubyHeight = 12;
    int closeKeep = 75;       // see TextLayout
    int commaKeep = 35;
    bool markSpaces = false;
    int underlineOffset = -2;  // 0x1416404a8: moves the lines of $L up or down, for the drawing
    std::array<std::u16string, kMostLanguages> noSpaceBefore;  // by language: characters before which ! and ? get no space
};

// cText's layout. Fill in the options, call create() once and layout() for every string; lines() then holds the lines.
class TextLayout {
public:
    explicit TextLayout(const TextFonts& fonts, TextDefaults defaults = {}) : fonts_(&fonts), defaults_(std::move(defaults)) {}

    // --- what the owner sets, with cText's defaults (Kanon.exe 0x140161e30, 0x140162440) ---
    int kinsoku = 1;                 // +0x30: line-start levels below this are ignored
    int maxTakenBack = 0;            // +0x34: how wide a word may be to go to the next line whole, 0 = three characters
    int width = 0;                   // +0x38
    int maxLines = 0;                // +0x3c
    int boxLines = 0;                // +0x40
    int rightWidth = 0;              // +0x4c: for right-aligned lines, the width they end at
    uint32_t baseColour = 0xffffffff;  // +0x54
    uint32_t nameColour = 0;         // +0x5c: 0xRRGGBB, 0 = as the text
    int lineSpacing = 4;             // +0x74
    int family = 0;                  // +0x78: 1 = vertical, 2 = the linked fonts
    int baseSize = 35;               // +0x7c
    int baseSpacing = 0;             // +0x84
    int closeKeep = 75;              // +0x8c: percent a full stop keeps when a line is squeezed
    int commaKeep = 35;              // +0x90: the same for a comma
    const TextFont* font = nullptr;  // +0x168: use this font only
    // CARTAGRA.exe has two more (its +0x168 and +0x170): with `family` 1 and `font` set, the widths come from
    // verticalFont, and ruby is written in rubyFont.
    const TextFont* verticalFont = nullptr;
    const TextFont* rubyFont = nullptr;
    const uint32_t* paletteColours = nullptr;  // +0x1b8: what the entries of `basePalette` and $C mean; kept by its owner
    int basePalette = 0;             // +0x1c4
    int rubySize = 12;               // +0x1e0
    int rubyPitch = 14;              // +0x1e4
    int rubyOverhang = 0;            // +0x1e8
    int rubyHeight = 12;             // +0x1ec
    uint32_t rubyColour = 0;         // +0x1f0: alpha 0 = as the text
    int8_t align = 4;                // +0x206
    int8_t wrappedAlign = 3;         // +0x207: of a line that ended because it was full
    bool newLineEachTime = false;    // +0x25e
    bool trimTail = true;            // +0x25f: spaces at the end of a line do not count
    bool skipWideSpaces = false;     // +0x260
    int8_t dropLowLines = 0;         // +0x261: with lowLineBlank, U+FF3F is left out: 1 always, 2 in full-screen text
    int justify = 1;                 // +0x28c: marks may give way; below 0: tags of that kind are off
    bool alphaColours = false;       // +0x290
    bool noCentreTag = false;        // +0x291: $A1 is ignored
    bool noSizeTag = false;          // +0x292: $S is ignored
    bool nameBeside = true;          // +0x293
    bool skipName = false;           // +0x294
    bool indentAfterQuote = false;   // +0x295
    bool newLineTagIsSpace = false;  // +0x29e: $d
    bool nameInBrackets = false;     // +0x29f
    bool nameGap = false;            // +0x2de
    bool tabKeepsWords = false;      // +0x2e0
    float tabScale = 0.0f;           // +0x308
    int indent = 0;                  // +0x320
    int nameWidth = 0;               // +0x324
    int nameColumn = 0;              // +0x328
    int emptyLineHeight = 0;         // +0x32c
    std::array<TextIcons, 4> icons{};  // +0x330 to +0x377
    bool markSpaces = false;         // +0x37c
    int8_t afterMark = 0;            // +0x37d: 0 a space follows ! and ? unless one is there, 2 never
    bool noNewLines = false;         // +0x380
    bool fullScreen = false;         // +0x381: the text covers the screen instead of a window: names stay in the text
    bool scrolls = false;            // +0x382
    bool quoteIndent = false;        // +0x384
    bool noRuby = false;             // +0x385
    int wrapMode = 0;                // +0x388: $j; 1 = one line only, 2 = no line rules, -1 ...
    bool dropLeadingSpaces = true;   // +0x38e
    int fullHeight = 0;              // +0x390: below this height lines are shorter by ...
    int fullHeightInset = -1;        // +0x394
    bool growHeight = false;         // +0x39c
    bool lowLineBlank = true;        // +0x39d: U+FF3F only takes room, it is not drawn
    int spaceWidth = 0;              // +0x3a0
    int language = kTextDefaultLanguage;  // +0x3a4
    bool partPending = false;        // +0x3a9: a $w that ended the text before belongs to the next line
    int8_t underlineOffset = 0;      // +0x558: for the lines of $L

    // LITBUS_WIN32.exe only:
    bool iconsTakeNoSpace = false;   // its +0x270 (0xf5e904): no space behind ! and ? in front of a character that is an icon
    int face = 0;                    // the setting 0x88e538: 1 (round Gothic) does not move the dashes of a name together

    // --- what the layout keeps between calls ---
    int8_t smallAt = 0;              // LITBUS_WIN32.exe +0x208: $SU, $SD, $SM
    uint32_t colour = 0xffffffff;    // +0x58
    int widest = 0;                  // +0x6c
    int size = 0;                    // +0x80: of the text now, 0 = baseSize
    int spacing = 0;                 // +0x88
    int lineCount = 0;               // +0x9c
    int glyphTotal = 0;              // +0x160
    int nameGlyphs = 0;              // +0x164
    int palette = 0;                 // +0x1c0
    int8_t rubyAlign = -1;           // +0x205
    int lineIndex = 0;               // +0x220: of the line being filled
    int slot = 0;                    // +0x224: its place in the ring of lines
    int ringStart = 0;               // +0x228
    int count = 0;                   // +0x238: glyphs in the line being filled
    int x = 0;                       // +0x23c
    int lineAlign = -1;              // +0x240: $A
    int verticalAlign = -1;          // +0x244: 1 middle, 2 bottom ($A's second number)
    int verticalLines = 0;           // +0x248: $A's third number
    int newLine = 0;                 // +0x254: 1 the line is to end, 2 end it whatever fits, -1 a name line ended
    bool newLineLater = false;       // +0x258
    bool wrap = false;               // +0x25c: the line is full
    bool wrapped = false;            // +0x25d: the line before ended because it was full
    int nameState = 0;               // +0x264: 1 inside the name, 2 behind it
    int8_t markSpace = 0;            // +0x269: a space is due after ? or !
    int marks = 0;                   // +0x26c: 1 an opening bracket came last, 2 a stop, 3 a closing one
    int limit = 0;                   // +0x274: the width lines have now
    char16_t quoteChar = 0;          // +0x298
    int16_t quoteDepth = 0;          // +0x29c
    int openDepth = 0;               // +0x2a4
    int openSlot = 0;                // +0x2a8
    int raise = 0;                   // +0x2e4
    int lineIndent = 0;              // +0x2fc
    int tabIndent = 0;               // +0x300
    int quoteX = 0;                  // +0x304
    bool italic = false;             // +0x38c
    bool stopped = false;            // +0x38d: a layout of one line is full
    int heightFrom = 0;              // +0x398
    bool written = false;            // +0x3a8
    bool rubySplit = false;          // +0x548: a ruby group was cut by the end of a line
    int tagK = 0, tagKLast = 0;      // +0x54c, +0x550: $K
    int underline = 0;               // +0x554: $L
    std::vector<int> startX;         // +0x310, by slot
    std::vector<int> roomOf;         // by slot; KOUSAI_TOSHI.exe +0x348: the line's limit when it was filled
    std::vector<int> nameCount;      // +0x318, by slot
    bool separateName = false;       // +0x178 is set: the name gets a line of its own
    TextLine nameLine;

    // Makes the box and sets some options back (Kanon.exe 0x140162440): set the others after this. `capacity` = glyphs
    // all lines hold together; 0 = as many as come (the exe takes them from one large store then, 0x140bd1700).
    void create(int boxWidth, int lines, int capacity, int visibleLines);
    // Forgets the text, keeps the options (Kanon.exe 0x140162c90).
    void clear();

    // Lays out a string and returns the number of lines (Kanon.exe 0x140163710, CARTAGRA.exe 0x1401c1590).
    // `more` = 0 starts on a new line below what is there, anything else goes on behind it.
    // Variables and names must have been filled in before (text_tags.hpp).
    int layout(std::u16string_view text, int more = 0);

    // Line `i` of lineCount, the oldest first.
    const TextLine& line(int i) const;
    TextLine& line(int i) { return const_cast<TextLine&>(std::as_const(*this).line(i)); }
    const std::vector<TextLine>& ring() const { return lines_; }
    // The glyphs of a line.
    const TextGlyph* glyphs(const TextLine& line) const { return line.placed ? &pool_[line.first] : nullptr; }
    int lineHeight(const TextLine& line) const;  // Kanon.exe 0x14017b0f0

private:
    friend class TextLayoutRun;
    friend class EarlyLayoutRun;  // text_layout_early.cpp
    int layoutEarly(std::u16string_view text, int more);
    friend class MessageLog;
    friend class EarlyMessageLog;  // wanted by others: it lays out its entries in one text and moves the lines into another (Kanon.exe 0x14003a740)
    friend class TextReveal;
    friend class MessageWin;  // wanted by others: 0x1401dc400 sets its name lines back with resetLine (Kanon.exe 0x140175b10)
    friend class EarlyMessageWin;
    friend class LitbusBattle;  // its pane drops its oldest line, too: LITBUS_WIN32.exe 0x47cf30

    struct Squeeze {  // Kanon.exe 0x14109e170: a glyph that may give way when the line is too long
        int16_t glyph, amount, width;
        bool comma;
    };

    static void resetLine(TextLine& line);
    void dropFirstLine();

    const TextFonts* fonts_;
    TextDefaults defaults_;
    std::vector<TextLine> lines_;            // +0x180
    std::vector<TextGlyph> pool_;            // +0x198
    int capacity_ = 0;                       // +0x1a0
    size_t next_ = 0;                        // +0x1a8: where the next line's glyphs begin
    TextLine* current_ = nullptr;            // +0x170
    std::vector<Squeeze> squeeze_;
    int squeezeTotal_ = 0;                   // +0x24c
    int commaTotal_ = 0;                     // +0x250
    int carry_ = 0;                          // +0x1cc
    int rubyCarry_ = 0;                      // +0x1d0
    std::vector<TextGlyph> rubyTemp_;        // +0x1d8
    int rubyFirst_ = 0;                      // +0x1f4
    int rubyX_ = 0;                          // +0x1f8
    int rubyState_ = 0;                      // +0x1fc
    int rubyCount_ = 0;                      // +0x200
    bool rubyWhole_ = false;                 // +0x204: $b
    int lastTab_ = 0;                        // +0x208
    bool markKept_ = false;                  // +0x37e
};

// How a text appears, character after character. The message window has three of these for the text on show (Kanon.exe at
// cMessageWin +0x41fc0, 0x68 bytes each): one for the whole text, or one for each part that begins with a "$w" line; the
// parts then appear at the same time. It changes nothing but the alpha of the glyphs. Ruby follows its base: its
// characters spread over the time the base needs.
class TextReveal {
public:
    // The player's text speed (0 = at once ... 17 = slowest) and the language on show, which start() and nextLine() use.
    int setting = 6;      // Kanon.exe 0x140514cd8, CARTAGRA.exe 0x140592968
    int language = kTextJapanese;
    TextRules rules;

    // What of the text was on show before (a message that goes on behind the last one): whole lines, characters of the line
    // after them (Kanon.exe 0x1401cd010), and characters to add to those: a name (0x1401cd000). Set before start().
    int skipLines = 0;    // +0x30
    int skipGlyphs = 0;   // +0x38
    int extraGlyphs = 0;  // +0x3c

    // Shows `lines` lines of `text` from `firstLine` on (Kanon.exe 0x140249a30, CARTAGRA.exe 0x1402ace10). With
    // `pauseAt` >= 0 it stops behind that many lines until nextLine(): the box holds no more. `speed` < 0 = the setting,
    // 0 = at once, else sixteenths of a frame (1/60 s) for each character.
    void start(TextLayout& text, int firstLine, int lines, int pauseAt, int speed);
    // One frame, `frames` sixtieths of a second after the last one (Kanon.exe 0x14024a090, CARTAGRA.exe 0x1402ad4b0).
    void step(double frames);
    // Ends the appearing; `show` = everything up to the pause is there at once (Kanon.exe 0x14024a7a0, CARTAGRA.exe
    // 0x1402adb40). Returns whether anything was still to come, except when it stops at the pause.
    bool finish(bool show);
    // The player goes on: everything up to the pause at once, and it stops there or is done (Kanon.exe 0x14024a9c0,
    // CARTAGRA.exe 0x1402add80). Returns false when nothing was running.
    bool showAll();
    // Behind the pause: one line more (Kanon.exe 0x14024a8b0, CARTAGRA.exe 0x1402adc50). The box scrolls meanwhile.
    void nextLine();

    // wanted by others (MessageWin, Kanon.exe 0x1401dc520 and 0x1401dc870, written out there behind finish(true)): the text is
    // let go and everything but +4 and +0x1c is 0, the pause too (+0x18 = 0, not -1).
    void forget() {
        text_ = nullptr;
        speed_ = 0, line_ = 0, time_ = 0.0f, lineTime_ = 0, lineCount_ = 0, pauseAt_ = 0, first_ = 0;
        waiting_ = false;
        skipLines = skipGlyphs = extraGlyphs = 0;
    }
    // wanted by others (MessageWin::endMessage, Kanon.exe 0x1401d7de0): +0x18 = -1, no pause any more.
    void dropPause() { pauseAt_ = -1; }

    bool running() const { return text_ != nullptr && speed_ != 0; }
    bool hasText() const { return text_ != nullptr; }  // +0x28
    bool waiting() const { return waiting_; }   // +0x20: stopped at the pause
    // Nothing left to show (Kanon.exe 0x1401dcf30 asks this of all three).
    bool done() const { return !running() && !waiting_; }

    // The rest of the object, for tests: +0, +4, +8, +0xc, +0x10, +0x14, +0x18, +0x1c.
    int speed() const { return speed_; }
    int startLine() const { return startLine_; }
    int line() const { return line_; }
    float time() const { return time_; }
    int lineTime() const { return lineTime_; }
    int lineCount() const { return lineCount_; }
    int pauseAt() const { return pauseAt_; }

private:
    struct Ruby {        // +0x40 and +0x54: the ruby that appears, and the one after it
        int at = -1;     // how many characters come before it, -1 = none
        int glyph = 0;   // its first one
        float time = 0;  // since it began
        int count = 0;   // of its characters
        int bases = 0;   // characters it stands above
    };

    void startEarly(int firstLine, int speed);  // text_reveal_early.cpp, for LITBUS_WIN32.exe
    void stepEarly(double frames);
    bool finishEarly();

    TextLine& line(int n) const;
    int visible(const TextLine& line) const;
    void setAlpha(TextLine& line, uint8_t alpha) const;
    void light(const TextLine& line, int glyph, int alpha = 0xff) const;

    TextLayout* text_ = nullptr;  // +0x28
    int speed_ = 0;               // +0: sixteenths of a frame per character, 0 = not running
    int given_ = -1;              // +4 in CARTAGRA.exe, whose next fields all stand 4 bytes later
    int startLine_ = 0;           // +4
    int line_ = 0;                // +8: the one that appears, counted from first_
    float time_ = 0;              // +0xc: frames since it began
    int lineTime_ = 0;            // +0x10: frames it needs
    int lineCount_ = 0;           // +0x14
    int pauseAt_ = -1;            // +0x18
    bool waiting_ = false;        // +0x20
    int first_ = 0;               // +0x34
    Ruby ruby_, nextRuby_;
};

}  // namespace nyan::luca
