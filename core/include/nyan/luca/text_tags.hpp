#pragma once

// What a character is to the Luca System text code, and how a string with tags in it is read: the character tables the
// exe builds when it starts, its string reader, the numbers it prints, and the pass that fills in names and values
// before a string is laid out (text_layout.hpp).

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

enum class LucaGame;  // exe_image.hpp

// What the exes' text code does differently, one field for each change. A field left alone is as in Kanon.exe; the comment
// says what CARTAGRA.exe does and names its place. Which game has which, and those of LUNARiA.exe and AIR.exe, stand in
// text_tags.cpp; of SummerPocketsRB.exe and LOOPERS.exe only what their data and the sizes of their functions show is known.
struct TextRules {
    // planetarian_SnowGlobe.exe has five languages: 2 is French and 3 and 4 are the Chinese ones, which the others number 2 and 3.
    // Its text code (0x14016ce30, 0x1400fe830, 0x1400ff1b0) treats French as it does English; only in the kerning (0x140107010)
    // French has no rules of its own.
    bool fiveLanguages = false;
    // The language as the other exes number it.
    int asOfThree(int language) const { return !fiveLanguages || language < 2 ? language : language - 1; }
    // What $lang(z) means.
    int chinese() const { return fiveLanguages ? 3 : 2; }

    // --- characters ---
    // U+00A0 is a space: class 1, as wide as one, and it may not begin a line (tables 0x140fe38f0 and 0x141182f10).
    bool noBreakSpace = false;
    // U+266A counts among ! and ?.
    bool noteIsMark = true;

    // --- kerning (0x14015b930) ---
    // The comma and the full stop are kerned next to kana (0x1401597d0).
    bool commaPairs = false;
    // Seven pairs of Latin letters and six of kana that were added or changed (0x140153ce0, 0x1401597d0).
    bool laterPairs = false;
    // KOUSAI_TOSHI.exe: another table for kana, and three Latin pairs more (0x1401325f0, 0x14012cb00).
    bool ownKana = false;
    // Size 47 is in the lists.
    bool size47 = false;
    // Nothing between two U+2014, as between two U+2015.
    bool emDashUnkerned = false;
    // Nothing between U+275B, U+275D and a narrow character in Chinese.
    bool quotesUnkerned = false;

    // --- lines ---
    // U+2014 is a dash that joins the one before it, as U+2015 is everywhere.
    bool emDashJoins = false;
    // The no-break space takes part wherever a space is widened, narrowed or dropped.
    bool noBreakSpaceGives = false;
    // U+275B and U+275C are an opening and a closing bracket for the depth of quotes.
    bool plainQuotesNest = false;
    // Only a bracket at a line's start or behind a name sets the indent of a quote; with the second field any bracket of
    // full-screen text does; with the third it must also be the first character of the string.
    bool quoteOnlyAtStart = false;
    bool quoteInFullScreen = false;
    bool quoteOnlyFirst = false;
    // A closing bracket is counted when it is put into the line, not whenever it is read.
    bool quoteClosesOnOutput = false;
    // HarmoniaFHD.exe 0x14015fb10, 0x14016bfa0: a comma gives way like any other mark, and as much as a full stop, and is
    // as wide as one; elsewhere it has 0.85 of its size.
    bool commaIsStop = false;
    // HarmoniaFHD.exe 0x14015fb10: the sum of what a line can give counts what a space behind ! or ? keeps, not what it gives.
    bool totalCountsKept = false;
    // KOUSAI_TOSHI.exe 0x1401a0490: brackets have widths of their own where they are cut, and the last character of a
    // line counts as a place where the line can be drawn apart.
    bool ownBrackets = false, lastGlyphCounts = false, firstDashCounts = false;
    // There a line is spread to the room it had when it was filled, not to the text's width.
    bool spreadsToOwnRoom = false;
    bool minusInAlign = false;  // there $A(...) may have a minus before its third number
    // There too: a text that goes on behind ! or ? gets its space in Chinese as well, and a closing mark at the end of a
    // line needs half its own width, not half the size of the letters, and only marks as wide as the letters give way.
    bool spaceInChineseToo = false, markNeedsHalfWidth = false;
    // A comma that is the only one to give way gives way with the others.
    bool loneCommaGives = false;
    // A wrapped line that got no character is gone on with, even when it has a width.
    bool emptyLineIsReused = false;
    // A string that goes on behind ! or ?: no space is due when a new line begins with it.
    bool noSpaceOnNewLine = false;
    // A string that goes on behind a narrowed stop gives it its width back too, and by the numbers for stops.
    bool stopsWidenAgain = false;
    // A space that stands where a line was broken, though one was due behind a mark there, is left out.
    bool spaceAfterBreakDropped = false;
    // The space a line begins with is not widened with the others.
    bool firstSpaceKept = false;
    // How much of an opening bracket is cut off goes by the font of the text's language, not of the game's.
    bool crushInTextLanguage = false;
    // A closing mark in front of U+FF1F keeps more of its width.
    bool roomBeforeQuestion = false;
    // English: no space behind a mark when "*" follows.
    bool noSpaceBeforeStar = false;
    // What follows a mark gives way unless it is a space; elsewhere only when it is one.
    bool afterMarkGives = false;
    // A closing mark at the end is halved when it is as wide as the font has it, not as wide as its size.
    bool endMarkByFont = false;
    // A string that goes on begins where the last line was placed to end.
    bool goesOnAtPlacedEnd = false;
    // A line is in the language the call began with, not in the one $lang left.
    bool lineLanguageAtStart = false;
    // A line that is too long is measured with its indent.
    bool overWithIndent = false;
    // What the call before placed stays where it is when the line is spread.
    bool placedStays = false;
    // Vertical text (TextLayout::family 1): a bracket that begins a line does not give way.
    bool firstBracketKept = false;
    // Vertical text: digits stand side by side, and U+FF08 keeps its height at the start of a line.
    bool vertical = false;

    // --- tags ---
    // $I0 and $I1 need no brace behind the digit.
    bool tabDigitAlone = false;
    // $I{MAX-n} may be written with U+FE63.
    bool tabSmallMinus = false;
    // The dash of $e goes to the next line when it does not fit.
    bool dashTagWraps = false;
    // "$" and U+00A0 is the narrow space "$ " is.
    bool spaceTagNoBreak = false;
    // Names and values: U+FF0A takes the name in the text's language, not in language 0; {name} is looked up.
    bool namesByLanguage = false;
    bool namedTexts = false;

    // --- the text's appearing ---
    // A speed given to TextReveal::start() also holds for the lines of nextLine().
    bool speedIsKept = false;

    // --- LITBUS_WIN32.exe ---
    // The oldest layout (text_layout_early.cpp), with character tables, kerning and tags of its own: none of the fields above
    // but the reader's belongs to it.
    bool early = false;

    static TextRules kanon();
    static TextRules harmonia();
    static TextRules cartagra();
    static TextRules snowGlobe();
    static TextRules kousaiToshi();
    static TextRules lunaria();
    static TextRules air();
    static TextRules summerPockets();
    static TextRules loopers();
    static TextRules littleBusters();
};
TextRules textRulesFor(LucaGame game);

// The class of a character (Kanon.exe table 0x140f47d80, filled by 0x1400184e0; the brackets < and > are added when the game
// starts, in cApp's slot 39: 0x1402b6a40, CARTAGRA.exe 0x14031a9a0, LUNARiA.exe 0x1402dfb80, AIR.exe 0x1402b5fe0). Classes 8 and 9 are asked for by the
// code but no character has them.
enum CharClass : int {
    kCharOther = 0,
    kCharSpace = 1,
    kCharMark = 3,          // ! ? and the note, see TextRules::noteIsMark
    kCharTag = 5,           // $
    kCharOpen = 6,          // opening brackets
    kCharClose = 7,         // closing brackets
    kCharDash = 10,         // long vowel mark, dash, wave
    kCharStop = 11,         // comma and full stop
    kCharSmallKana = 12,
    kCharFullDigit = 13,
    kCharMiddleDot = 14,    // middle dot, colon, semicolon
    kCharFullLetter = 15,
};

// The table of CARTAGRA.exe lies at 0x140fe38f0, of LUNARiA.exe at 0x140f89d60, of AIR.exe at 0x140f8eae0; of
// SummerPocketsRB.exe and LOOPERS.exe there are the strings it is made of, from 0x1406e5338 and 0x140412c78 on.
int charClass(char32_t c, const TextRules& rules = {});

// True for characters drawn half as wide as a Japanese one: everything Shift-JIS writes with one byte, Latin letters
// with accents, the ligatures and U+FE63 (Kanon.exe table 0x140583b20).
bool isHalfWidth(char32_t c);

// LITBUS_WIN32.exe asks its Shift-JIS table (0x89bf34, made by 0x42e710) itself: true for what has a code of two bytes. A
// character without any code counts as half as wide.
bool isFullWidthEarly(char32_t c);

// Full-width digits and letters (Kanon.exe 0x140175310).
bool isFullAlnum(char32_t c);

// How strongly a character refuses to begin a line: 1 (wave dash) to 6 (comma, full stop), 0 = it may; -1 for the tag
// mark (Kanon.exe table 0x14107e170, CARTAGRA.exe 0x141182f10, made of the strings at 0x1406e8550 in SummerPocketsRB.exe).
// A text box ignores the levels below its own setting.
int lineStartLevel(char32_t c, const TextRules& rules = {});

// 1 for characters that may not end a line (Kanon.exe table 0x14108e170).
int lineEndLevel(char32_t c, const TextRules& rules = {});

// True when Shift-JIS has the character with a two-byte code above 0x829A, which leaves out symbols and full-width
// digits and letters. (Kanon.exe asks its table 0x140593b60.)
bool isKanaOrKanji(char32_t c);

// The reader the text code walks a string with (Kanon.exe 0x1401614a0). It remembers where characters were taken from,
// so that the layout can give them back when a line turns out to be too long.
class TextReader {
public:
    explicit TextReader(std::u16string_view text) : text_(text) {}

    size_t pos() const { return pos_; }
    void seek(size_t pos) { pos_ = pos; }
    // The character `n` places on, 0 at and after the end.
    char16_t at(size_t n = 0) const { return pos_ + n < text_.size() ? text_[pos_ + n] : u'\0'; }
    bool atEnd() const { return at() == 0; }

    char16_t next();                      // 0x140161650: takes a character; 0 at the end
    char16_t take();                      // 0x140161670: the same, remembering the place
    void takeKnown();                     // 0x140161720: remembers the place and steps on, whatever is there
    char16_t takeAny();                   // 0x140161610: the same, returning what was there
    void remember() { undo_.push_back(static_cast<uint16_t>(pos_)); }  // the place alone
    void skip();                          // 0x1401615a0
    void back();                          // 0x1401615d0: returns to the last remembered place
    void forgetAll() { undo_.clear(); }
    // The character `n` remembered places back, 0 if there are not that many; n = 0: the one at the reader's place
    // (0x1401616b0 with a negative argument).
    char16_t taken(int n) const;

    bool startsWith(std::u16string_view s) const;  // 0x140161b00
    bool accept(std::u16string_view s);            // 0x140161b40: also steps over it
    bool find(char16_t c);                         // 0x140161510: moves to the next `c`, or to the end
    bool find(std::u16string_view s);              // 0x140161540: moves to the start of the next `s`, or to the end
    int number(int none);                          // 0x140161750
    uint32_t hexNumber();                          // 0x140161880
    float real();                                  // 0x1401619c0

private:
    std::u16string_view text_;
    size_t pos_ = 0;
    std::vector<uint16_t> undo_;
};

// --- filling in names and values ---

// A number written into a text: the four forms of Kanon.exe 0x1400318e0 that texts ask for.
enum class NumberForm : uint8_t {
    kPlain = 0,        // %d
    kFullWidth = 1,    // %D: the same in full-width characters
    kKanjiDigits = 2,  // %k: one kanji per digit
    kKanji = 3,        // %K: as it is read, with the signs for ten, a hundred, ... ; nothing for 0
};
std::u16string numberText(int32_t value, NumberForm form);

// What a text box puts in place of the marks for names and values.
struct TextFill {
    // String variable `number` (Kanon.exe 0x14019f2a0). Without it nothing is written.
    std::function<std::u16string(int number, int language)> variable;
    // The value of an expression (0x1401a48f0, for UTF-8 0x1401a27c0). Without it 0.
    std::function<int32_t(std::u16string_view expression)> value;
    // With TextRules::namedTexts (CARTAGRA.exe 0x1400cf4e0 on the tables at cText +0x730): the text for "{name}", empty when
    // there is none; the braces stay then. Nothing in the exe was seen to put a table there.
    std::function<std::u16string(std::u16string_view name)> named;
    int language = 0;             // cText +0x3a4
    uint32_t nameColour = 0;      // cText +0x5c, 0xRRGGBB: put around a name; 0 = none
    bool nameInBrackets = false;  // cText +0x29f: put a name into lenticular brackets
    // LITBUS_WIN32.exe only: word `number` of its table of names (0x9c254c, filled by scripts), the variable `number` as it is
    // (0x44b740), and whether names stand beside the text (cText +0x1de).
    std::function<std::u16string(int number)> name;
    std::function<int32_t(int number)> variableValue;
    bool nameBeside = true;
    TextRules rules;
};

// The pass before the layout (Kanon.exe 0x140173dc0 for UTF-16, 0x140172580 for UTF-8):
//   $nnn, $(nnn), $(nnn,l)   string variable nnn, in language l
//   $v(...), $V(...)         the value of an expression as %d or %D; a digit behind the letter: that NumberForm
//   U+FF0A U+FF21, U+FF22    string variable 1, 2; both characters stay
//   @name@                   gets its colour or its brackets
// Everything else stays as it is. The exe's buffer holds 4096 characters; the rest of a longer text is lost.
std::u16string fillText(std::u16string_view text, const TextFill& fill);
// The same of LITBUS_WIN32.exe (0x474d30, text_fill_early.cpp), with marks of its own; fillText() calls it.
//   `name@, ``name@   "$t" and the name, with its colour or its brackets; the "@" stays
//   `5word@           name 5 of the table and the word (with brackets the word is left out)
//   ~c                name number (c - space) of the table
//   $t5               "$t" and name 5
//   $5, $(5), $(5,l)  string variable 5, in language l
//   $v7, $v(...)      the value of variable 7 or of an expression; $V in full-width digits
std::u16string fillTextEarly(std::u16string_view text, const TextFill& fill);

// --- taking a string apart ---

// One piece of a string, as the layout reads it (text_layout.cpp does it while it goes, because lines are taken back).
struct TextPiece {
    enum Kind : uint8_t {
        kCharacter,  // `ch` is drawn; it may come from a tag: "$ ", "$>(n) ", "$?", "$!", "$e", "$" U+30FB
        kIcon,       // cell `number` of icon sheet `sheet` (U+FF03, U+FF21 to U+FF23, two digits)
        kLineBreak,  // CR, LF, both, "$n"; "$d", which ends a name instead when it stands in one
        kNameMark,   // @
        kTab,
        kRuby,       // `ch` = '[' the base begins, '/' its ruby begins, ']' the end
        kTag,        // any other tag; `ch` is its letter, "l" for "$lang(x)"
        kUnknownTag, // "$" and a character that makes no tag: that character is drawn
        kNothing,    // dropped: a U+FF03 that starts no icon, "$" at the end
    };
    Kind kind = kCharacter;
    char16_t ch = 0;
    int8_t sheet = 0;
    int16_t number = 0;
    size_t begin = 0, end = 0;  // its place in the string, arguments included
};
std::vector<TextPiece> splitText(std::u16string_view text);

}  // namespace nyan::luca
