#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace nyan::cs2 {

enum class TextSize : int8_t { Smaller = -2, Small = -1, Normal = 0, Large = 1, Larger = 2 };

// A run of message text sharing one style. `text` is UTF-8 and may contain '\n'.
struct TextSpan {
    std::string text;
    TextSize size = TextSize::Normal;
    uint32_t color = 0;  // 0xAARRGGBB; 0 = the window's default color
    // `\f<n>` sets the size outright in pixels (px >= 0); `\f+<n>` / `\f-<n>` move it from the
    // size level by dpx pixels.
    int16_t px = -1;
    int16_t dpx = 0;
    // `\p` / `\pl` left (0), `\pc` centred (1), `\pr` right (2): how the text from here on sits in
    // each line (cs2.exe 0x695640, glyph codes 1-3).
    uint8_t align = 0;
    // The `[...]` word group the text belongs to (-1: none). The layout keeps a group on one line
    // (cs2.exe 0x694ec0); groups are numbered through a page.
    int16_t group = -1;
    // `\t<b|i...>;` (the 2.6.1.90 engines): the glyphs are asked of the font in bold (weight 700,
    // else 400) and / or italic (Yukikoi 0x5e82b0: LOGFONT lfWeight / lfItalic, then GDI's glyph).
    bool bold = false, italic = false;
    // Ruby: the reading of a `[base/reading]` group, drawn small over its base (glyph type 2 of
    // amakanoPlus.exe 0x676c60; cs2.exe 0x692a60, YukikoiMelt.exe 0x5e9b30 the same). Its size and
    // colour are the ruby ones: `size` / `px` the ruby size level or pixels (`\fr<n>`), `color` the
    // `\cr<n>` colour (0: the layout's ruby colour); dpx is 0.
    bool ruby = false;
    // How many control codes stand right before the text: `\p?`, `\r`, `\@` and `\wr` are items of
    // the engine's text without a width (codes 1-3, 8, 7, 9 of cs2.exe 0x6937a0), which its line loop
    // measures like characters (0x695640).
    uint8_t codes = 0;
    // The reveal clock where the text starts: `\w<n>` sets it to n characters' time (`\wr`: 0; -1:
    // it runs on), then `\wf<n>` adds n to it. Not saved: a loaded message is whole.
    int32_t clockAt = -1;
    uint32_t clockAdd = 0;
};

// A message line with CatSystem2 markup resolved into styled spans.
struct MessageText {
    std::vector<TextSpan> spans;
    // `\@` at the end: the next message is appended instead of replacing this one.
    bool continues = false;
    // The style the text ends in (`tail.text` is empty) and the `\cd` default colour: a line joined
    // to this one in the same string goes on from them.
    TextSpan tail;
    uint32_t defaultColor = 0;
    // The ruby style the text ends in (`\fr`, `\cr`, and the ruby size each size level brings):
    // a joined line goes on from it. `tail.ruby`: the text ends inside a group's reading.
    TextSize rubyLevel = TextSize::Normal;
    int16_t rubyPx = -1;
    uint32_t rubyColor = 0;
    // Word group ids used: groupBase (the first, the page's count before this line) up to groups.
    int16_t groupBase = 0;
    int16_t groups = 0;
    // The numbers the text gives its window's script, `\id<key>:<value>;` (sengokux.exe 0x540250: a
    // map, the first value of a key kept), which it reads with the string's `strid`.
    std::map<int32_t, int32_t> ids;
    int32_t id(int32_t key) const {
        const auto it = ids.find(key);
        return it == ids.end() ? 0 : it->second;  // 0x540cc0: 0 without it
    }

    // The text without its ruby.
    std::string plain() const;
    // The same with each reading after its base, marked as Unicode's interlinear annotations
    // (U+FFF9 base U+FFFA reading U+FFFB): how the backlog keeps a message (splitRuby takes it apart).
    std::string annotated() const;
    // Number of displayable characters (UTF-8 code points, newlines included), ruby left out: the
    // reveal counts the base glyphs, and a reading shows with its base (amakanoPlus.exe 0x67a290
    // gives each ruby glyph a base glyph's time).
    size_t length() const;
    bool empty() const { return spans.empty(); }
    // When each character from index `from` on shows, in frames after the text was set (cs2.exe
    // 0x694430 = grisaia.exe 0x5495a0): strframe x clock / 10, the clock going on by `frame` (the
    // layout's) at each character (its own step for U+3002, +0x80, and its switch to give spaces none,
    // +0x84, are `frame` again and 0: amakanoPlus.exe 0x6fbf10 sets both steps, 0x6fcaf0 the switch,
    // which no layout word changes); line breaks take no time and wait
    // for none (0 here). `\w<n>` sets it to frame x n x 10 /
    // strframe (0x6937a0), so a line after `\w0` shows along with the text's start.
    std::vector<uint32_t> dueTimes(size_t from, int32_t frame, int32_t strframeTenths) const;
    // Appends another message's spans (used for `\@` continuations).
    void append(const MessageText& other);
};

// A reading over `count` characters of a text from `at` on (code points).
struct RubySpan {
    size_t at = 0, count = 0;
    std::string text;
};
// The base text of an annotated one, its readings added to `ruby`.
std::string splitRuby(const std::string& annotated, std::vector<RubySpan>& ruby);

// Parses message markup as cs2.exe's escape reader does (0x6937a0; numbers 0x694770: decimal or
// 0x hex, one `;` after them taken with them):
//   \n newline            \fn/\fs/\fss/\fl/\fll, \f<n> pixels, \f+<n> / \f-<n>    \c<n> colour
//   \@ continue message   \w<n> / \wf<n> / \wr reveal timing (dueTimes)   \r (nothing)
//   \pl \pc \pr alignment \s full-width space and newline   \cd<n> default colour
//   \_ a space                 \' \\ and other escapes: the character   \$<n>; character code n
//   \t<b|i...>; bold / italic (`styles`: the 2.6.1.90 engines; older ones draw the `t`)
//   [word groups] (brackets removed; a `[` inside a group and a `]` outside one are drawn); ` kept
//   [base/reading] ruby: a `/` in a group starts its reading (spans with `ruby`)
//   \id<key>:<value>; a number for the window's script (`ids`)   \i the indent's mark (nothing drawn)
//   \fr<n> ruby size (bare: the normal one)   \cr<n> ruby colour (bare: the layout's)
// `raw` is Shift-JIS (escapes are only recognised outside double-byte characters), or UTF-8 if
// `utf8` (translated lines). `after`: the text this line is joined to in one string (the lines up to
// a click): parsing goes on in its style. `styles`: the engine's escape reader has `\t`.
MessageText parseMessage(std::string_view raw, bool utf8 = false, const MessageText* after = nullptr, bool styles = false);

// The text of a message line as the log keeps it (cs2.exe 0x72fd50, the same code in every exe read):
// with `escapes` (startup.xml's GAME/log/escape) only `\@` and `\r` are left out, a `\r\n` whole, so
// its sizes, colours, alignment and readings show there too; else every code goes, and a line break
// with them (`\[` and `\\` stay).
std::string logText(std::string_view raw, bool utf8, bool escapes);

// Cleans a speaker name or other short label (same escapes, styling dropped).
std::string cleanLabel(std::string_view raw, bool utf8 = false);

}  // namespace nyan::cs2
