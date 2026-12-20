#include "nyan/cs2/scene_text.hpp"

#include <algorithm>

#include "nyan/common/file_source.hpp"
#include "nyan/common/sjis.hpp"
#include "nyan/cs2/message_text.hpp"

namespace nyan::cs2 {
namespace {

// "FF-encoded" integer: bytes are summed while they are 0xFF.
uint32_t readFFInt(ByteReader& r) {
    uint32_t v = 0;
    for (uint8_t c;;) {
        c = r.u8();
        v += c;
        if (c != 0xFF) return v;
    }
}

std::string readFFString(ByteReader& r) {
    uint32_t n = readFFInt(r);
    auto s = r.span(n);
    return std::string(s.begin(), s.end());
}

bool endsWithContinue(std::string_view s) {
    return s.size() >= 2 && s.substr(s.size() - 2) == "\\@";
}

// Table text as scene markup: 0x1F (and a stray newline) become `\n` (a message's parts are
// joined in localizeScene).
std::string toMarkup(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c == '\x1F' || c == '\n') out += "\\n";
        else if (c != '\r') out += c;
    }
    return out;
}

// For comparing a scene's own text with a table entry: markup line breaks, no `\@`.
std::string comparable(std::string s) {
    for (size_t p; (p = s.find("\\@")) != std::string::npos;) s.erase(p, 2);
    return s;
}

// Offset of a choice line's prompt ("<id> <scene> <prompt>", after any `if (...)` conditions; the id
// may be a variable, see ScenePlayer::chooseOption), or npos if the command is not a choice entry.
size_t choicePromptOffset(std::string_view text) {
    size_t i = 0;
    auto skipSpace = [&] {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    };
    for (;;) {
        skipSpace();
        if (text.substr(i, 2) != "if") break;
        size_t open = text.find_first_not_of(" \t", i + 2);
        if (open == std::string_view::npos || text[open] != '(') break;
        int depth = 0;
        size_t close = open;
        for (; close < text.size(); ++close) {
            if (text[close] == '(') ++depth;
            else if (text[close] == ')' && --depth == 0) break;
        }
        if (close >= text.size()) return std::string_view::npos;
        i = close + 1;
    }
    for (int token = 0; token < 2; ++token) {
        while (i < text.size() && text[i] != ' ' && text[i] != '\t') ++i;
        skipSpace();
    }
    return i < text.size() ? i : std::string_view::npos;
}

}  // namespace

SceneTranslations SceneTranslations::parse(ByteSpan file) {
    ByteReader r(file, "CSTL");
    if (r.fixedString(4) != "CSTL") fail("Not a scene translation (.cstl) file");
    r.skip(4);
    SceneTranslations t;
    uint32_t langs = readFFInt(r);
    for (uint32_t i = 0; i < langs; ++i) t.languages.push_back(readFFString(r));
    uint32_t count = readFFInt(r);
    t.entries.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        std::vector<Text> e;
        e.reserve(langs);
        for (uint32_t l = 0; l < langs; ++l) {
            Text x;
            x.name = readFFString(r);
            x.text = readFFString(r);
            e.push_back(std::move(x));
        }
        t.entries.push_back(std::move(e));
    }
    return t;
}

int SceneTranslations::languageIndex(std::string_view prefix) const {
    for (size_t i = 0; i < languages.size(); ++i) {
        if (toLowerAscii(languages[i]) == toLowerAscii(std::string(prefix))) return static_cast<int>(i);
    }
    return -1;
}

bool localizeScene(CstScene& scene, const SceneTranslations& table, int language, int sub, CstlJoin join) {
    if (language < 0 || static_cast<size_t>(language) >= table.languages.size()) language = -1;
    if (sub < 0 || static_cast<size_t>(sub) >= table.languages.size() || sub == language) sub = -1;
    if (language < 0 && sub < 0) return false;
    auto& lines = scene.lines();

    // Which entry each name/message/choice line belongs to (-1: none). A name or message line has the
    // entry of its step, the scene's step table's index (the lines up to an input line; YukikoiMelt.exe
    // 0x689550 / 0x689790: the step and line native 1033 / 1038 is given, into 0x68a5c0 the name and
    // 0x68a6f0 the text; Nekopara cs2.exe 0x72b650 / 0x72b920 and Happiness 2's 0x639740 the
    // same), whether or not a second name or an empty message stands in it. Option k (from 0) of a choice
    // has the entry k past the last step's (YukikoiMelt.exe 0x689b80: the step count - 1 + k).
    std::vector<int32_t> entryOf(lines.size(), -1);
    std::vector<bool> firstText(lines.size(), false);  // the message's first text line
    int32_t step = 0;
    bool hasText = false;
    const int32_t steps = static_cast<int32_t>(std::count_if(lines.begin(), lines.end(), [](const CstLine& l) {
        return l.type == CstLineType::Input || l.type == CstLineType::Page;
    })) + (!lines.empty() && lines.back().type != CstLineType::Input && lines.back().type != CstLineType::Page ? 1 : 0);
    std::map<std::string, int32_t> blockPrompts;  // choice prompt -> entry, per choice block
    bool inChoices = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const CstLine& line = lines[i];
        if (line.type == CstLineType::Name || line.type == CstLineType::Message || line.type == CstLineType::Input ||
            line.type == CstLineType::Page) {
            inChoices = false;
        }
        switch (line.type) {
        case CstLineType::Name:
            entryOf[i] = step;
            break;
        case CstLineType::Message:
            entryOf[i] = step;
            firstText[i] = !hasText;
            hasText = true;
            break;
        case CstLineType::Input:
        case CstLineType::Page:
            ++step;
            hasText = false;
            break;
        case CstLineType::Command: {
            std::string_view t = line.text;
            if (t.starts_with("fselect")) {
                inChoices = true;
                blockPrompts.clear();
                break;
            }
            if (!inChoices) break;
            size_t p = choicePromptOffset(t);
            if (p == std::string_view::npos) {
                inChoices = false;
                break;
            }
            std::string prompt(t.substr(p));
            auto [it, added] = blockPrompts.emplace(prompt, steps - 1 + static_cast<int32_t>(blockPrompts.size()));
            entryOf[i] = it->second;
            break;
        }
        default:
            break;
        }
    }

    auto entryIn = [&](int32_t e, int lang) -> const SceneTranslations::Text* {
        if (e < 0 || lang < 0 || static_cast<size_t>(e) >= table.entries.size()) return nullptr;
        const auto& row = table.entries[static_cast<size_t>(e)];
        return static_cast<size_t>(lang) < row.size() ? &row[static_cast<size_t>(lang)] : nullptr;
    };
    auto entry = [&](int32_t e) { return entryIn(e, language); };
    // Each entry's message lines, and its text with the parts joined as the engine does (CstlJoin).
    std::map<int32_t, std::vector<size_t>> messageLines;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].type == CstLineType::Message && entryOf[i] >= 0) messageLines[entryOf[i]].push_back(i);
    }
    auto joined = [&](int32_t e, const std::string& text) {
        if (join == CstlJoin::Breaks) return toMarkup(text);
        const std::vector<size_t>& at = messageLines[e];
        std::string out;
        for (size_t k = 0, from = 0; from <= text.size(); ++k) {
            size_t to = text.find('\x1F', from);
            if (to == std::string::npos) to = text.size();
            const std::string part = toMarkup(std::string_view(text).substr(from, to - from));
            if (part.empty() && join == CstlJoin::Together) break;
            // A part past the message's lines is not shown by the last two kinds; it is kept here
            // (a few entries, where the numbering is not certain).
            if (k > 0 && !part.empty() && join == CstlJoin::ByLineBreaks &&
                (k >= at.size() || lines[at[k] - 1].type == CstLineType::Message)) {
                out += "\\n";
            }
            out += part;
            from = to + 1;
        }
        return out;
    };
    bool changed = false;
    if (sub >= 0) {
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].type != CstLineType::Message || !firstText[i]) continue;
            if (const auto* x = entryIn(entryOf[i], sub); x && !x->text.empty()) {
                lines[i].sub = joined(entryOf[i], x->text);
                changed = true;
            }
        }
    }
    if (language < 0) return changed;

    // A scene written in this language already: keep its own lines (they carry the authors'
    // exact markup and waits).
    {
        std::map<int32_t, std::string> own;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].type == CstLineType::Message && entryOf[i] >= 0) own[entryOf[i]] += sjisToUtf8(lines[i].text);
        }
        size_t same = 0;
        for (const auto& [e, text] : own) {
            if (const auto* x = entry(e); x && comparable(joined(e, x->text)) == comparable(text)) ++same;
        }
        if (!own.empty() && same * 2 > own.size()) return changed;
    }

    for (size_t i = 0; i < lines.size(); ++i) {
        const auto* x = entry(entryOf[i]);
        if (!x) continue;
        CstLine& line = lines[i];
        switch (line.type) {
        case CstLineType::Name:
            // The entry's name as it is, an empty one too (0x68a5c0 -> $str1001): the line then shows none.
            if (line.own.empty()) line.own = line.utf8 ? line.text : decodeGameText(line.text);
            line.text = toMarkup(x->name);
            line.utf8 = true;
            changed = true;
            break;
        case CstLineType::Message: {
            // The message's text goes in its first line; later lines (continuations) keep only
            // their `\@`, so the script still pauses where it did.
            bool cont = endsWithContinue(line.text);
            std::string text = firstText[i] ? joined(entryOf[i], x->text) : std::string();
            if (cont && !endsWithContinue(text)) text += "\\@";
            line.text = std::move(text);
            line.utf8 = true;
            changed = true;
            break;
        }
        case CstLineType::Command: {
            size_t p = choicePromptOffset(line.text);
            if (p == std::string::npos || x->text.empty()) break;
            line.text = line.text.substr(0, p) + toMarkup(x->text);
            line.utf8 = true;
            changed = true;
            break;
        }
        default:
            break;
        }
    }
    return changed;
}

}  // namespace nyan::cs2
