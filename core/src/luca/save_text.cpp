#include "nyan/luca/save_text.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/text_object.hpp"
#include "nyan/luca/text_tags.hpp"

namespace nyan::luca {

namespace {

bool isDigit(char16_t c) { return c >= u'0' && c <= u'9'; }

// A number with an optional sign; without a digit `missing`, and nothing is taken. Kanon.exe 0x1400c2880.
int32_t numberAt(const std::u16string& text, size_t& pos, int32_t missing) {
    size_t at = pos;
    const bool minus = at < text.size() && text[at] == u'-';
    if (minus || (at < text.size() && text[at] == u'+')) ++at;
    if (at >= text.size() || !isDigit(text[at])) return missing;
    uint32_t value = 0;
    while (at < text.size() && isDigit(text[at])) value = value * 10 + static_cast<uint32_t>(text[at++] - u'0');
    pos = at;
    return static_cast<int32_t>(minus ? 0u - value : value);
}

// Takes away what is empty at the front: line ends, spaces of both widths, "$d", "$n". Written out in CARTAGRA.exe
// 0x1403599f3 to 0x14035a672, its strings at 0x1404ef7e4 to 0x1404ef7f8 (it knows CR LF and LF CR as one, too, which
// comes to the same).
size_t emptyFront(const std::u16string& text) {
    size_t at = 0;
    while (at < text.size()) {
        const char16_t c = text[at];
        if (c == 0x3000 || c == u' ' || c == u'\r' || c == u'\n') {
            ++at;
        } else if (c == u'$' && at + 1 < text.size() && (text[at + 1] == u'd' || text[at + 1] == u'D' || text[at + 1] == u'n' || text[at + 1] == u'N')) {
            at += 2;
        } else {
            break;
        }
    }
    return at;
}

// One text with "$(n)" and "$v(...)" filled in; everything else stays as it is. The exe has it written out in the function,
// and it isn't fillText(): "$12" without brackets stays, and so do names.
void addFilled(std::u16string& out, const std::u16string& text, size_t from, Context& context, int language) {
    size_t pos = from;
    while (pos < text.size()) {
        const char16_t next = pos + 1 < text.size() ? text[pos + 1] : u'\0';
        if (text[pos] == u'$' && next == u'(') {
            pos += 2;
            const int32_t number = numberAt(text, pos, 0);
            out += context.strings.get(number, language);  // 0x14019f2a0
            while (pos < text.size() && text[pos] != u')') ++pos;
            if (pos < text.size()) ++pos;
        } else if (text[pos] == u'$' && (next == u'v' || next == u'V')) {
            pos += 2;
            int32_t form = next == u'V' ? 1 : 0;
            if (pos < text.size() && isDigit(text[pos])) form = numberAt(text, pos, form);
            if (pos >= text.size() || text[pos] != u'(') continue;
            // Up to the bracket that closes the first one; without it nothing is written and the rest stays.
            int depth = 0;
            size_t at = pos;
            bool closed = false;
            while (at < text.size() && !closed) {
                const char16_t c = text[at++];
                if (c == u'(') ++depth;
                else if (c == u')') closed = --depth <= 0;
            }
            if (!closed) continue;
            const int32_t value = context.evaluate(std::u16string_view(text).substr(pos, at - pos));  // 0x1401a48f0
            pos = at;
            // "%d" or "%D"; the other forms are known to the text box alone.
            if (form == 0 || form == 1) out += numberText(value, form == 0 ? NumberForm::kPlain : NumberForm::kFullWidth);
        } else {
            out += text[pos++];
        }
    }
}

// Which text of the block the save begins with: the one behind the last page end. Kanon.exe 0x1402f6e30 on.
int firstText(Context& context, int last) {
    if (context.variables.read(kVarNoHistory) == 0) return 0;
    int first = -1;
    for (int i = 0; i <= last; ++i) {
        // Without the marks' defaults: no byte means none of them.
        // LITBUS_WIN32.exe has no bit for the log in front of the others.
        const uint8_t byte = context.markByteBehind(context.shown.texts[static_cast<size_t>(i)]);
        const int marks = context.machine().dialect().plainTexts ? byte << 1 : byte;
        if ((marks & 4) != 0) {         // cont
            if (first == -1) first = i;
        } else if ((marks & 2) != 0) {  // wait
            if (i < last) first = i + 1;
            continue;
        }
        if ((marks & 8) != 0) break;    // finish
    }
    return std::min(std::max(first, 0), last);
}

// Room for 169 characters; those that are left out count, too. `keepsBreaks`: false counts the lines' ends, but writes none.
std::u16string plainLines(const std::vector<SaveTextLine>& lines, bool keepsBreaks) {
    constexpr int kRoom = 0xa9;
    std::u16string out;
    int count = 0;
    for (const SaveTextLine& line : lines) {
        for (const TextGlyph& glyph : line.glyphs) {
            if (++count > kRoom) break;
            if (!line.placed) continue;
            if (glyph.source == 1) out += u'\u3000';
            else if (glyph.ch != 0xff3f) out += glyph.ch;
        }
        if (line.align != 3) {  // 3: the line went on in the next one
            if (++count > kRoom) break;
            if (keepsBreaks) out += u'\n';
        }
    }
    while (!out.empty() && out.back() == u'\n') out.pop_back();
    out.resize(std::min(out.find(u'\0'), out.size()));
    return out;
}

// LITBUS_WIN32.exe 0x490ab0 and 0x514e30.
std::u16string earlySceneText(Context& context, int language, const SaveTextSources& sources) {
    const ShownBlock& shown = context.shown;
    const auto l = static_cast<size_t>(language);
    const int last = std::min(shown.index, ShownBlock::kTexts - 1);  // the exe reads on behind the 16
    std::vector<SaveTextPiece> pieces;
    if (shown.what == ShownBlock::kMessage || shown.what == ShownBlock::kLogLine || shown.what == 102) {
        // An empty text is there all the same; one that wasn't given ends it.
        for (int i = shown.what == 102 || last < 0 ? 0 : firstText(context, last); i <= last; ++i) {
            const ShownText& text = shown.texts[static_cast<size_t>(i)];
            if (!text.given()) break;
            pieces.push_back({text.text[l], -1});
        }
    } else if (shown.what == ShownBlock::kChoice || shown.what == ShownBlock::kChoiceOfTask) {
        pieces = earlyChoicePieces(shown.texts[0].text[l], [&](std::u16string_view e) { return context.evaluate(e); });
    }
    if (pieces.empty() || !sources.laidOut) return {};
    return plainLines(sources.laidOut(pieces, language), context.variables.read(kVarNoHistory) == 0);
}

}  // namespace

std::vector<SaveTextPiece> earlyChoicePieces(std::u16string_view text, const std::function<int32_t(std::u16string_view)>& evaluate) {
    std::vector<SaveTextPiece> out;
    const size_t end = text.size();
    size_t at = 0;
    while (at < end) {
        bool left = false;
        if (text[at] == u'[') {
            const size_t comma = std::min(text.find(u',', at + 1), end);
            if (comma > at + 1) left = evaluate(text.substr(at + 1, comma - at - 1)) == 0;
            const size_t close = std::min(text.find(u']', std::min(comma + 1, end)), end);
            at = std::min(close + 1, end);
        }
        const size_t from = at;
        size_t next = end;
        for (; at < end; ++at) {
            const char16_t c = text[at];
            if (c == u'$' && at + 1 < end && text[at + 1] == u'd') {
                next = at + 2;
                break;
            }
            if (c == u'\r' || c == u'\n') {  // CR LF and LF CR are one
                next = at + 1 + (at + 1 < end && text[at + 1] == (c == u'\r' ? u'\n' : u'\r') ? 1 : 0);
                break;
            }
        }
        // Behind a line's end an empty item counts, behind the last one there is none.
        if (!left && (at < end || from < end)) out.push_back({std::u16string(text.substr(from, at - from)), 0});
        at = next;
    }
    return out;
}

SaveTextRules saveTextRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Cartagra: return {true, true};
        case LucaGame::KousaiToshi: return {true, false};  // 0x1403357c0
        // guess: S as CARTAGRA.exe, whose form of a state it has (not checked in SummerPocketsRB.exe).
        case LucaGame::SummerPocketsRB: return {true, true};
        case LucaGame::LittleBusters: return {false, false, true};
        case LucaGame::Harmonia:  // 0x1402d7c60
        case LucaGame::Kanon:
        case LucaGame::Lunaria:
        case LucaGame::SnowGlobe:  // 0x1402fe100
        case LucaGame::Air:
        case LucaGame::Loopers:  // guess: as LUNARiA.exe (not checked in LOOPERS.exe)
        case LucaGame::Unknown: break;
    }
    return {};
}

std::vector<SaveTextLine> saveTextLines(const TextLayout& box) {
    std::vector<SaveTextLine> out;
    const size_t count = std::min(static_cast<size_t>(std::max(box.lineCount, 0)), box.ring().size());
    for (size_t i = 0; i < count; ++i) {
        const TextLine& line = box.ring()[i];
        const TextGlyph* glyphs = box.glyphs(line);
        SaveTextLine one;
        one.align = line.align;
        one.mainGlyphs = line.mainGlyphs;
        one.placed = glyphs != nullptr;
        one.glyphs.resize(static_cast<size_t>(std::max<int>(line.glyphs, 0)));
        if (glyphs != nullptr) std::copy_n(glyphs, one.glyphs.size(), one.glyphs.begin());
        out.push_back(std::move(one));
    }
    return out;
}

std::u16string savedSceneText(const SaveTextRules& rules, Context& context, int language, int current, const SaveTextSources& sources) {
    if (language < 0) language = current;
    if (language < 0 || language >= int(kMostLanguages)) language = 0;
    if (rules.early) return earlySceneText(context, language < 2 ? language : 0, sources);
    const auto l = static_cast<size_t>(language);
    const ShownBlock& shown = context.shown;
    int last = rules.endsAtJump && shown.jumpedTo >= 0 ? shown.jumpedTo : shown.index;
    last = std::min(last, ShownBlock::kTexts - 1);  // the exe reads on behind the 16
    std::u16string out;

    if (shown.what == ShownBlock::kMessage || shown.what == ShownBlock::kLogLine) {
        if (last < 0) return out;
        // (The exe sets the page's first text, +0x1cb0, to each text in turn and puts it back at the end; nothing reads it
        // meanwhile.)
        for (int i = firstText(context, last); i <= last; ++i) {
            const std::u16string& text = shown.texts[static_cast<size_t>(i)].text[l];
            const bool trims = rules.trimsFront && out.empty() && context.variables.read(kVarNoHistory) != 0;
            addFilled(out, text, trims ? emptyFront(text) : 0, context, language);
        }
        return out;
    }
    if (shown.what == ShownBlock::kChoiceOfTask) {
        if (!sources.taskLines) return out;
        return plainLines(sources.taskLines(context.taskNumber, language), true);
    }
    if (shown.what == ShownBlock::kChoice || shown.what == 102) {
        const std::u16string& text = shown.texts[0].text[l];
        if (text.empty() || !sources.choiceItems) return out;
        std::array<std::u16string, 16> items;
        const int count = std::min(sources.choiceItems(items, text), 3);
        for (int i = 0; i < count; ++i) out += items[static_cast<size_t>(i)] + u"$n";
        return out;
    }
    if (shown.what == 103) {
        for (int i = 0; i <= last; ++i) out += shown.texts[static_cast<size_t>(i)].text[l];
    }
    return out;
}

std::u16string chapterLine(const std::vector<SaveTextLine>& lines) {
    std::u16string out;
    if (lines.empty() || !lines.front().placed) return out;
    const SaveTextLine& line = lines.front();
    const size_t count = std::min(line.glyphs.size(), static_cast<size_t>(std::max(line.mainGlyphs, 0)));
    for (size_t i = 0; i < count; ++i) out += line.glyphs[i].source == 1 ? u'\u3000' : line.glyphs[i].ch;  // an icon: a wide space
    out.resize(std::min(out.find(u'\0'), out.size()));
    return out;
}

std::u16string savedChapter(const SaveTextRules& rules, Context& context, int language, Text& box) {
    box.justify = 0;  // +0x28c
    const std::u16string name = rules.early ? context.strings.held(0, language) : context.strings.get(1, language);
    if (!name.empty()) box.setText(name, -1);  // 0x1401634b0
    return chapterLine(saveTextLines(box));
}

}  // namespace nyan::luca
