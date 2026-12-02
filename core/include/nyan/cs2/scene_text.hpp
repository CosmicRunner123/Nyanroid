#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/cs2/cst_scene.hpp"

namespace nyan::cs2 {

// A scene's translations (.cstl, "CatScene language", next to the .cst of the same name): for
// every message of the scene, its speaker and text in each language the game ships.
struct SceneTranslations {
    struct Text {
        // UTF-8 with CatSystem2 markup. 0x1F separates the text's parts, one for each of the
        // message's lines (CstlJoin).
        std::string name, text;
    };
    std::vector<std::string> languages;    // language prefixes ("cn", "en", "jp")
    std::vector<std::vector<Text>> entries;  // [message][language]

    static SceneTranslations parse(ByteSpan file);
    // Index of a language prefix in `languages`, -1 if absent.
    int languageIndex(std::string_view prefix) const;
};

// How the engine puts a text's parts back together, by its build:
enum class CstlJoin {
    // A line break at every join: what Nyanroid does for an engine it does not know.
    Breaks,
    // Nekopara vol.3 (2.6.1.76, cs2.exe 0x72b650 / 0x72b920) and Love's Sweet Garnish (2.6.1.80,
    // 0x6f5141 / 0x6f5401): every part up to an empty one on the first line, nothing between them.
    Together,
    // Yukikoi Melt (2.6.1.90, 0x689550 / 0x689790): part k on line k, nothing added.
    ByLine,
    // Amakano 2, Cyanotype (2.6.1.90), Happiness 2 (2.6.1.92): part k on line k, a `\n` before it
    // when it is not empty and the scene line just before is a message line too (the UTF-8 reader
    // they use: 0x6c5042, 0x639622, 0x639922).
    ByLineBreaks,
};

// Replaces a scene's messages, speaker names and choice prompts with one language of its
// translation table (the replaced lines become UTF-8). Entries follow the scene's messages in
// order: a message starts at its speaker name or first text after an input wait (or at a name
// following text, which a `\@` left open) and runs to the next input wait; empty text starts none.
// Choice prompts follow in order, one entry per distinct prompt of a choice block: the option
// lines after `fselect`, whatever their id, until another kind of line or a command that is none.
// All of a message's parts go on its first line (the engines that give each line its own part only
// show it there when the line runs).
// A scene already written in that language (most messages equal its entries) is left as is.
// A replaced name line keeps its own text in `own` (for the name table).
// Returns false if the scene was left unchanged.
// `sub` >= 0 also gives each message's first text line that language's text (`CstLine::sub`).
bool localizeScene(CstScene& scene, const SceneTranslations& table, int language, int sub = -1,
                   CstlJoin join = CstlJoin::Breaks);

}  // namespace nyan::cs2
