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

// Whose rules the text code follows: they changed between the builds of the engine. In the order the exes were linked.
enum class TextRules : uint8_t {
    kKanon,          // Kanon.exe
    kSummerPockets,  // SummerPocketsRB.exe, a month later. Only its tables can be read. They differ in one thing, U+00A0 is
                     // a space and may not begin a line; that its code does the rest as Kanon.exe is not checked in
                     // SummerPocketsRB.exe.
    kCartagra,       // CARTAGRA.exe, a year later. Each place in the code says what it does differently.
};

// The class of a character (Kanon.exe table 0x140f47d80, filled by 0x1400184e0). Classes 8 and 9 are asked for by the
// code but no character has them.
enum CharClass : int {
    kCharOther = 0,
    kCharSpace = 1,
    kCharMark = 3,          // ! ? and the note, which CARTAGRA.exe has taken out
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

// CARTAGRA.exe has its table at 0x140fe38f0, SummerPocketsRB.exe the strings it is made of from 0x1406e5338 on.
int charClass(char32_t c, TextRules rules = TextRules::kKanon);

// True for characters drawn half as wide as a Japanese one: everything Shift-JIS writes with one byte, Latin letters
// with accents, the ligatures and U+FE63 (Kanon.exe table 0x140583b20).
bool isHalfWidth(char32_t c);

// Full-width digits and letters (Kanon.exe 0x140175310).
bool isFullAlnum(char32_t c);

// How strongly a character refuses to begin a line: 1 (wave dash) to 6 (comma, full stop), 0 = it may; -1 for the tag
// mark (Kanon.exe table 0x14107e170, CARTAGRA.exe 0x141182f10, made of the strings at 0x1406e8550 in SummerPocketsRB.exe).
// A text box ignores the levels below its own setting.
int lineStartLevel(char32_t c, TextRules rules = TextRules::kKanon);

// 1 for characters that may not end a line (Kanon.exe table 0x14108e170).
int lineEndLevel(char32_t c);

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
    // Only in CARTAGRA.exe (0x1400cf4e0 on the tables at cText +0x730): the text for "{name}", empty when there is none;
    // the braces stay then. Nothing in the exe was seen to put a table there.
    std::function<std::u16string(std::u16string_view name)> named;
    int language = 0;             // cText +0x3a4
    uint32_t nameColour = 0;      // cText +0x5c, 0xRRGGBB: put around a name; 0 = none
    bool nameInBrackets = false;  // cText +0x29f: put a name into lenticular brackets
    TextRules rules = TextRules::kKanon;  // CARTAGRA.exe takes the two names behind U+FF0A in `language`, not in language 0
};

// The pass before the layout (Kanon.exe 0x140173dc0 for UTF-16, 0x140172580 for UTF-8):
//   $nnn, $(nnn), $(nnn,l)   string variable nnn, in language l
//   $v(...), $V(...)         the value of an expression as %d or %D; a digit behind the letter: that NumberForm
//   U+FF0A U+FF21, U+FF22    string variable 1, 2; both characters stay
//   @name@                   gets its colour or its brackets
// Everything else stays as it is. The exe's buffer holds 4096 characters; the rest of a longer text is lost.
std::u16string fillText(std::u16string_view text, const TextFill& fill);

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
