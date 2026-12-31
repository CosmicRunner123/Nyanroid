// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>

namespace nyan::luca {

// A game's own numbers of its languages. planetarian_SnowGlobe.exe 0x140095e50 has five: 2 = French, 3 = Simplified and
// 4 = Traditional Chinese.
enum class Language { Japanese = 0, English = 1, Chinese = 2, French = 2, SimplifiedChinese = 3, TraditionalChinese = 4 };

// Room for what there is once per language: as many as the game with the most of them has. The languages a game hasn't got
// stay empty; how many a script, a save or the settings hold is asked of the game (GameFiles, Dialect, OptionsRules).
inline constexpr size_t kMostLanguages = 5;

}  // namespace nyan::luca
