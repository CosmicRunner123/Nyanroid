#include "nyan/cs2/message_text.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

#include "nyan/common/sjis.hpp"

namespace nyan::cs2 {
namespace {

bool isLeadByte(uint8_t b) {
    return (b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC);
}

size_t utf8Length(std::string_view s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

// cs2.exe 0x694770: a number after an escape, `0x` / `0X` hex up to the first non-hex character or
// decimal digits, and one `;` right after it. Returns the characters read (0: no number).
size_t readNumber(std::string_view raw, size_t i, uint32_t& value) {
    value = 0;
    size_t j = i;
    if (j + 1 < raw.size() && raw[j] == '0' && (raw[j + 1] == 'x' || raw[j + 1] == 'X')) {
        j += 2;
        while (j < raw.size() && std::isxdigit(static_cast<unsigned char>(raw[j]))) {
            const char c = raw[j++];
            value = value * 16 + static_cast<uint32_t>(std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (c | 0x20) - 'a' + 10);
        }
    } else {
        while (j < raw.size() && std::isdigit(static_cast<unsigned char>(raw[j]))) value = value * 10 + static_cast<uint32_t>(raw[j++] - '0');
        if (j == i) return 0;
    }
    if (j < raw.size() && raw[j] == ';') ++j;
    return j - i;
}

// cs2.exe 0x6a48e0 / amakanoPE.exe 0x5911e0, the engine's string-to-number: a sign, then `0x` and hex
// digits, or decimal digits (a '.' right after them gives 0); anything else is 0.
int32_t engineNumber(std::string_view s) {
    size_t k = 0;
    bool negative = false;
    if (k < s.size() && (s[k] == '-' || s[k] == '+')) negative = s[k++] == '-';
    if (k >= s.size() || s[k] < '0' || s[k] > '9') return 0;
    int32_t v = 0;
    if (s[k] == '0' && k + 1 < s.size() && (s[k + 1] == 'x' || s[k + 1] == 'X')) {
        for (k += 2; k < s.size() && std::isxdigit(static_cast<unsigned char>(s[k])); ++k) {
            const char c = s[k];
            v = v * 16 + (std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (c | 0x20) - 'a' + 10);
        }
    } else {
        while (k < s.size() && s[k] >= '0' && s[k] <= '9') v = v * 10 + (s[k++] - '0');
        if (k < s.size() && s[k] == '.') return 0;
    }
    return negative ? -v : v;
}

}  // namespace

std::string MessageText::plain() const {
    std::string out;
    for (const auto& s : spans) {
        if (!s.ruby) out += s.text;
    }
    return out;
}

std::string MessageText::annotated() const {
    std::string out;
    size_t base = 0;  // where the group's base starts in `out`
    for (size_t i = 0; i < spans.size(); ++i) {
        const auto& s = spans[i];
        const bool same = i > 0 && s.group >= 0 && spans[i - 1].group == s.group;
        if (!same) base = out.size();
        if (s.ruby && !(same && spans[i - 1].ruby)) {
            // A reading without a base is not shown (layoutMessage).
            while (out.size() == base && i + 1 < spans.size() && spans[i + 1].ruby && spans[i + 1].group == s.group) ++i;
            if (out.size() == base) continue;
            out.insert(base, "\xEF\xBF\xB9");
            out += "\xEF\xBF\xBA";
        }
        out += s.text;
        if (s.ruby && (i + 1 == spans.size() || !spans[i + 1].ruby || spans[i + 1].group != s.group)) out += "\xEF\xBF\xBB";
    }
    return out;
}

std::string splitRuby(const std::string& annotated, std::vector<RubySpan>& ruby) {
    if (annotated.find("\xEF\xBF\xB9") == std::string::npos) return annotated;
    std::string out;
    size_t count = 0;
    bool reading = false;
    RubySpan span;
    for (size_t i = 0; i < annotated.size();) {
        const auto b = static_cast<uint8_t>(annotated[i]);
        const size_t n = std::min<size_t>(annotated.size() - i, b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1);
        const std::string_view c(annotated.data() + i, n);
        i += n;
        if (c == "\xEF\xBF\xB9") {
            span = {count, 0, {}};
        } else if (c == "\xEF\xBF\xBA") {
            span.count = count - span.at;
            reading = true;
        } else if (c == "\xEF\xBF\xBB") {
            if (reading && span.count > 0 && !span.text.empty()) ruby.push_back(span);
            reading = false;
        } else if (reading) {
            span.text += c;
        } else {
            out += c;
            ++count;
        }
    }
    return out;
}

size_t MessageText::length() const {
    size_t n = 0;
    for (const auto& s : spans) {
        if (!s.ruby) n += utf8Length(s.text);
    }
    return n;
}

std::vector<uint32_t> MessageText::dueTimes(size_t from, int32_t frame, int32_t strframeTenths) const {
    std::vector<uint32_t> due;
    const uint32_t step = static_cast<uint32_t>(std::max(0, frame)), strframe = static_cast<uint32_t>(std::max(0, strframeTenths));
    uint32_t clock = 0;
    size_t k = 0;
    for (const auto& s : spans) {
        if (s.ruby) continue;  // a reading shows with its base
        if (k >= from) {
            if (s.clockAt >= 0 && strframe > 0) clock = step * static_cast<uint32_t>(s.clockAt) * 10 / strframe;
            clock += s.clockAdd;
        }
        for (const char c : s.text) {
            if ((c & 0xC0) == 0x80) continue;
            if (k++ < from) continue;
            due.push_back(c == '\n' ? 0 : strframe * clock / 10);
            if (c != '\n') clock += step;
        }
    }
    return due;
}

void MessageText::append(const MessageText& other) {
    // The other line's groups go on from this page's: renumbered when it was parsed on its own.
    const int16_t shift = static_cast<int16_t>(groups - other.groupBase);
    const size_t from = spans.size();
    spans.insert(spans.end(), other.spans.begin(), other.spans.end());
    for (size_t k = from; k < spans.size(); ++k) {
        if (spans[k].group >= 0) spans[k].group = static_cast<int16_t>(spans[k].group + shift);
    }
    groups = static_cast<int16_t>(std::max<int>(groups, other.groups + shift));
    continues = other.continues;
    tail = other.tail;
    if (tail.group >= 0) tail.group = static_cast<int16_t>(tail.group + shift);
    defaultColor = other.defaultColor;
    rubyLevel = other.rubyLevel;
    rubyPx = other.rubyPx;
    rubyColor = other.rubyColor;
    ids.insert(other.ids.begin(), other.ids.end());  // one text to the reader: a key's first value stays
}

MessageText parseMessage(std::string_view raw, bool utf8, const MessageText* after, bool styles) {
    MessageText msg;
    const TextSpan start = after ? after->tail : TextSpan{};
    TextSize size = start.size;
    int16_t px = start.px, dpx = start.dpx;
    uint32_t color = start.color, defaultColor = after ? after->defaultColor : 0;
    uint8_t align = start.align;
    bool bold = start.bold, italic = start.italic;
    // Word groups (cs2.exe 0x696010, amakanoPE.exe 0x586970, amakanoPlus.exe 0x67a600, YukikoiMelt.exe
    // 0x5ed460: the reader in three modes, 0 outside a group, 1 in one, 2 in its reading): `[` in
    // mode 0 opens one, `/` in mode 1 starts its reading, `]` in mode 1 or 2 closes it; a group goes
    // on into a joined line that opens inside it. The reading's glyphs are ruby (type 2). The text
    // object's ruby switch (+0x6c, the layout block's slot 24) is 1 by default (amakanoPlus.exe
    // 0x6fcaf0) and nothing sets it, so the reading is always drawn as ruby, never dropped.
    int16_t group = start.group;
    bool reading = group >= 0 && start.ruby;
    // The ruby style (amakanoPlus.exe 0x677a50: +0x1d8 the ruby size, +0x1e4 the ruby colour): a size
    // level escape sets both sizes, `\f<n>` / `\f+<n>` / `\f-<n>` / a bare `\f` the text's alone.
    TextSize rubyLevel = after ? after->rubyLevel : TextSize::Normal;
    int16_t rubyPx = after ? after->rubyPx : int16_t{-1};
    uint32_t rubyColor = after ? after->rubyColor : 0;
    msg.groupBase = after ? after->groups : 0;
    int16_t nextGroup = msg.groupBase;
    std::string pending;  // Shift-JIS bytes for the current span
    uint8_t codes = start.codes;  // control codes read since the last character
    int32_t clockAt = start.clockAt;  // and the reveal clock's escapes
    uint32_t clockAdd = start.clockAdd;

    auto addCode = [&] { codes = static_cast<uint8_t>(std::min(codes + 1, 31)); };
    // Adds UTF-8 text in the current style.
    auto push = [&](std::string text) {
        if (text.empty()) return;
        // A reading's glyphs take the ruby size and colour (amakanoPlus.exe 0x676c60, mode 2).
        const TextSize sz = reading ? rubyLevel : size;
        const uint32_t col = reading ? rubyColor : color;
        const int16_t p = reading ? rubyPx : px, dp = reading ? int16_t{0} : dpx;
        const TextSpan* last = msg.spans.empty() ? nullptr : &msg.spans.back();
        if (last && codes == 0 && clockAt < 0 && clockAdd == 0 && last->size == sz && last->color == col && last->px == p && last->dpx == dp && last->align == align &&
            last->group == group && last->bold == bold && last->italic == italic && last->ruby == reading) {
            msg.spans.back().text += text;
        } else {
            msg.spans.push_back({std::move(text), sz, col, p, dp, align, group, bold, italic, reading, codes, clockAt, clockAdd});
            codes = 0, clockAt = -1, clockAdd = 0;
        }
    };
    auto flush = [&] {
        if (pending.empty()) return;
        std::string text = utf8 ? std::move(pending) : sjisToUtf8(pending);
        pending.clear();
        push(std::move(text));
    };
    // A size escape sets the size level (and drops pixel sizes); a colour escape only the colour.
    auto setSize = [&](TextSize s) {
        if (s == size && px < 0 && dpx == 0) return;
        flush();
        size = s;
        px = -1;
        dpx = 0;
    };
    // `\fn` `\fs` `\fss` `\fl` `\fll`: the level's text size and its ruby size (+0x24.. / +0x38..).
    auto setLevel = [&](TextSize s) {
        flush();
        rubyLevel = s;
        rubyPx = -1;
        setSize(s);
    };
    auto setColor = [&](uint32_t c) {
        if (c == color) return;
        flush();
        color = c;
    };
    auto setPixels = [&](int16_t abs, int16_t rel) {
        flush();
        px = abs;
        dpx = rel;
    };
    // An escape's colour is the number with red in its low byte (0x..BBGGRR): the message glyphs
    // pass its bytes low first to the font image (cs2.exe 0x697042), which writes them reversed into
    // a BGRA texture (0x691d90); the alpha byte is never used (glyph coverage is the alpha).
    auto escapeColor = [](uint32_t v) { return 0xFF000000u | (v & 0xFFu) << 16 | (v & 0xFF00u) | ((v >> 16) & 0xFFu); };
    size_t i = 0;
    auto next = [&]() -> char { return i < raw.size() ? raw[i] : '\0'; };
    while (i < raw.size()) {
        auto b = static_cast<uint8_t>(raw[i]);
        if (!utf8 && isLeadByte(b) && i + 1 < raw.size()) {
            pending.append(raw.substr(i, 2));
            i += 2;
            msg.continues = false;
            continue;
        }
        // A `[` outside a group opens one, a `]` inside one closes it; the other way round they are
        // drawn like any character.
        if ((b == '[' && group < 0) || (b == ']' && group >= 0)) {
            flush();
            group = b == '[' ? nextGroup++ : -1;
            reading = false;
            ++i;
            continue;
        }
        // A `/` in a group's base starts its reading; in its reading, or outside a group, it is drawn.
        if (b == '/' && group >= 0 && !reading) {
            flush();
            reading = true;
            ++i;
            continue;
        }
        if (b != '\\' || i + 1 >= raw.size()) {
            pending += static_cast<char>(b);
            ++i;
            if (b != ' ') msg.continues = false;
            continue;
        }

        char e = raw[i + 1];
        i += 2;
        uint32_t v = 0;
        switch (e) {
        case 'n':
        case 'N':
            pending += '\n';
            msg.continues = false;
            break;
        case '_':
            // A space. The escape reader would draw `_` itself, but the FE `str` runs the text through
            // startup.xml's SCRIPT/replace pairs first (read by 0x71d420, `r00` on, applied
            // 0x713340 in Nekopara's cs2.exe); the games that give any (Nekopara, Himawari,
            // Hatsumira, Eden) give this one, and the others never write `\_`.
            pending += ' ';
            break;
        case '@':
            // `\@` (code 7) at the message's end: the next message goes on on this page. Text after
            // it leaves the page to clear at the click as usual: Amakano 1's and REBELLIONS'
            // translations open their narration with `\fs\@` and show each line on a page of its own
            // on PC. Text, a `\n` or a double-byte character after it cancels it; spaces and the word
            // brackets don't (Hatsumira's `[\fl"Hurk!"\@]` keeps its closing bracket).
            flush();
            addCode();
            msg.continues = true;
            break;
        case '$': {
            // `\$<n>;` (cs2.exe 0x6937a0 -> 0x6948d0 / 0x6a48e0; amakanoPE.exe 0x583dc0 -> 0x584e90 /
            // 0x5911e0): what runs up to `;` (or the end) read as a number, the glyph marked as a
            // wide character, which the font draws with GetGlyphOutlineW (amakanoPE.exe 0x581b60):
            // a UTF-16 code. Amakano 1's 2025 translation: `\$39;` ', `\$8212;` —, `\$233;` é.
            // Codes below 0x20 (and surrogates) draw nothing here.
            const size_t end = raw.find(';', i);
            const int32_t code = engineNumber(raw.substr(i, end == std::string_view::npos ? std::string_view::npos : end - i));
            i = end == std::string_view::npos ? raw.size() : end + 1;
            const uint32_t u = static_cast<uint32_t>(code) & 0xFFFF;
            if (u >= 0x20 && (u < 0xD800 || u > 0xDFFF)) {
                flush();
                std::string ch;
                if (u < 0x80) {
                    ch += static_cast<char>(u);
                } else if (u < 0x800) {
                    ch += static_cast<char>(0xC0 | (u >> 6));
                    ch += static_cast<char>(0x80 | (u & 0x3F));
                } else {
                    ch += static_cast<char>(0xE0 | (u >> 12));
                    ch += static_cast<char>(0x80 | ((u >> 6) & 0x3F));
                    ch += static_cast<char>(0x80 | (u & 0x3F));
                }
                push(std::move(ch));
                msg.continues = false;
            }
            break;
        }
        case 'i':
        case 'I':
            // `\id<key>:<value>;` gives the text a number (0 for one left out) and draws nothing;
            // any other `\i` is glyph code 6, the indent's mark (sengokux.exe 0x540250; the same
            // reader from there on, grisaia.exe 0x548bc0).
            if ((next() | 0x20) == 'd') {
                ++i;
                uint32_t key = 0, value = 0;
                if (const size_t n = readNumber(raw, i, key); n > 0) {
                    i += n;
                    if (next() == ':') {
                        ++i;
                        i += readNumber(raw, i, value);
                    }
                }
                msg.ids.emplace(static_cast<int32_t>(key), static_cast<int32_t>(value));
            } else {
                flush();
                addCode();
            }
            break;
        case 's':
        case 'S':
            // A full-width space, then a line break (glyphs 0x8140 and 0).
            pending += utf8 ? "\xE3\x80\x80" : "\x81\x40";
            pending += '\n';
            break;
        case 'r':
        case 'R':
            flush();
            addCode();
            break;
        case 'p':
        case 'P': {
            // \p / \pl left, \pc centre, \pr right (glyph codes 1-3); another character is read again.
            const char k = static_cast<char>(next() | 0x20);
            flush();
            addCode();
            align = k == 'c' ? 1 : k == 'r' ? 2 : 0;
            if (k == 'c' || k == 'l' || k == 'r') ++i;
            break;
        }
        case 'w':
        case 'W': {
            // \w<n>: the reveal clock to glyph n; \wf<n>: n tenths of strframe later; \wr: from 0.
            const char k = next();
            flush();
            if (k == 'f' || k == 'F') {
                i += 1 + readNumber(raw, i + 1, v);
                clockAdd += v;
            } else if (k == 'r' || k == 'R') {
                ++i;
                clockAt = 0, clockAdd = 0;
                addCode();
            } else if (const size_t n = readNumber(raw, i, v); n > 0) {
                i += n;
                clockAt = static_cast<int32_t>(std::min<uint32_t>(v, INT32_MAX)), clockAdd = 0;
            }
            break;
        }
        case 'f':
        case 'F': {
            const char k = next();
            if (k == 'n' || k == 'N') {
                ++i;
                setLevel(TextSize::Normal);
            } else if (k == 's' || k == 'S' || k == 'l' || k == 'L') {
                ++i;
                const char k2 = next();
                const bool doubled = (k2 | 0x20) == (k | 0x20);
                if (doubled || k2 == ';') ++i;
                if (doubled && next() == ';') ++i;
                if ((k | 0x20) == 's') setLevel(doubled ? TextSize::Smaller : TextSize::Small);
                else setLevel(doubled ? TextSize::Larger : TextSize::Large);
            } else if (k == '+' || k == '-') {
                const size_t n = readNumber(raw, i + 1, v);
                if (n > 0) {
                    i += 1 + n;
                    const int16_t d = static_cast<int16_t>(k == '+' ? static_cast<int32_t>(v) : -static_cast<int32_t>(v));
                    if (px >= 0) setPixels(static_cast<int16_t>(std::max(1, px + d)), 0);
                    else setPixels(-1, static_cast<int16_t>(dpx + d));
                } else {
                    ++i;  // a sign without a number: the normal size
                    setSize(TextSize::Normal);
                }
            } else if (k == 'r' || k == 'R') {
                // `\fr<n>`: the ruby size in pixels; without a number the normal level's ruby size
                // (amakanoPlus.exe 0x677a50: +0x1d8 = n, else the block's +0x40).
                ++i;
                const size_t n = readNumber(raw, i, v);
                i += n;
                if (n == 0 && next() == ';') ++i;
                flush();
                rubyLevel = TextSize::Normal;
                rubyPx = n > 0 ? static_cast<int16_t>(std::min<uint32_t>(v, 1000)) : int16_t{-1};
            } else if (const size_t n = readNumber(raw, i, v); n > 0) {
                i += n;
                setPixels(static_cast<int16_t>(std::max<uint32_t>(1, std::min<uint32_t>(v, 1000))), 0);
            } else {
                setSize(TextSize::Normal);  // a bare \f
                if (next() == ';') ++i;
            }
            break;
        }
        case 'c':
        case 'C': {
            // \c<n> the colour, a bare \c (or one without a number) back to the default; \cd<n> the
            // default, \cr<n> the ruby colour (bare: the layout's, amakanoPlus.exe 0x677a50: +0x1e4 = n,
            // else the block's +0x20), \cs<n> the shadow colour (not drawn here).
            const char k = next();
            if (k == 'd' || k == 'D') {
                ++i;
                const size_t n = readNumber(raw, i, v);
                i += n;
                defaultColor = n > 0 ? escapeColor(v) : 0;
            } else if (k == 'r' || k == 'R') {
                ++i;
                const size_t n = readNumber(raw, i, v);
                i += n;
                if (n == 0 && next() == ';') ++i;
                flush();
                rubyColor = n > 0 ? escapeColor(v) : 0;
            } else if (k == 's' || k == 'S') {
                ++i;
                i += readNumber(raw, i, v);
            } else if (const size_t n = readNumber(raw, i, v); n > 0) {
                i += n;
                setColor(escapeColor(v));
            } else {
                if (k == ';') ++i;
                setColor(defaultColor);
            }
            break;
        }
        case 't':
        case 'T':
            if (!styles) {
                pending += e;  // Nekopara's (2.6.1.76) and Amakano 1's (2.6.1.73) readers draw it
                break;
            }
            // The text style (Yukikoi 0x5eaac0 / 0x5f0b30; Amakano 2, Cyanotype and Happiness 2 the
            // same): bold and italic cleared, then each `b` / `i` sets one, up to a `;`, which is
            // taken; another character ends the list and is read as text. Yukikoi's translation:
            // `\ti;look\t;`.
            flush();
            bold = italic = false;
            for (;;) {
                const char k = static_cast<char>(next() | 0x20);
                if (k == ';') {
                    ++i;
                    break;
                }
                if (k == 'b') bold = true;
                else if (k == 'i') italic = true;
                else break;
                ++i;
            }
            break;
        default:
            // Any other escape is the character itself (\' \\ \m \]...): cs2.exe draws it.
            pending += e;
            break;
        }
    }
    flush();
    // Drop a trailing empty run left by style changes.
    while (!msg.spans.empty() && msg.spans.back().text.empty()) msg.spans.pop_back();
    msg.tail = {std::string(), size, color, px, dpx, align, group, bold, italic, reading, codes, clockAt, clockAdd};
    msg.groups = nextGroup;
    msg.defaultColor = defaultColor;
    msg.rubyLevel = rubyLevel;
    msg.rubyPx = rubyPx;
    msg.rubyColor = rubyColor;
    return msg;
}

std::string logText(std::string_view raw, bool utf8, bool escapes) {
    std::string out;
    const auto lower = [&](size_t k) { return k < raw.size() ? static_cast<char>(raw[k] | 0x20) : '\0'; };
    // A number after a code (0x730060): a sign, decimal or 0x hex, and one `;`.
    const auto number = [&](size_t k) {
        if (k < raw.size() && (raw[k] == '+' || raw[k] == '-')) ++k;
        if (k + 1 < raw.size() && raw[k] == '0' && lower(k + 1) == 'x') {
            for (k += 2; k < raw.size() && std::isxdigit(static_cast<unsigned char>(raw[k]));) ++k;
        } else {
            while (k < raw.size() && std::isdigit(static_cast<unsigned char>(raw[k]))) ++k;
        }
        return k < raw.size() && raw[k] == ';' ? k + 1 : k;
    };
    for (size_t i = 0; i < raw.size();) {
        const auto c = static_cast<uint8_t>(raw[i]);
        if (!utf8 && ((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC)) && i + 1 < raw.size()) {
            out.append(raw.substr(i, 2));
            i += 2;
            continue;
        }
        if (c != '\\' || i + 1 >= raw.size()) {
            out += raw[i++];
            continue;
        }
        const char e = raw[i + 1] == '@' ? '@' : lower(i + 1);
        size_t end = i;  // past the code when it goes
        if (escapes) {
            if (e == '@') end = i + 2;
            else if (e == 'r') end = i + 2 < raw.size() && raw[i + 2] == '\\' && lower(i + 3) == 'n' ? i + 4 : i + 2;
        } else if (e == '@' || e == 'n') {
            end = i + 2;
        } else if (e == 'c') {
            end = number(lower(i + 2) == 'r' || lower(i + 2) == 's' ? i + 3 : i + 2);
        } else if (e == 'f') {
            const char f = lower(i + 2);
            if (f == 'r') end = number(i + 3);
            else if (f == 'n' || f == 's' || f == 'l') {
                end = f != 'n' && lower(i + 3) == f ? i + 4 : i + 3;
                if (end < raw.size() && raw[end] == ';') ++end;
            } else end = number(i + 2);
        } else if (e == 'p') {
            const char p = lower(i + 2);
            end = p == 'c' || p == 'l' || p == 'r' ? i + 3 : i + 2;
        } else if (e == 'w' || e == 'x' || e == 'y') {
            end = number(i + 2);
        }
        if (end == i) {  // it stays, its character with it (`\[`, `\\`)
            out.append(raw.substr(i, 2));
            end = i + 2;
        }
        i = end;
    }
    return out;
}

std::string cleanLabel(std::string_view raw, bool utf8) {
    return parseMessage(raw, utf8).plain();
}

}  // namespace nyan::cs2
