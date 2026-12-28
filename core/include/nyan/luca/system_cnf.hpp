#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/game_files.hpp"

namespace nyan::luca {

// system.cnf, a text beside the exe with a word and its value on each line: LITBUS_WIN32.exe 0x42b8e0 reads it before anything
// else. The 64-bit exes have no such file. The values here are what the exe holds before it reads the file (0x42b730 and
// 0x513c40, its data section).
struct SystemCnf {
    enum class Platform { Vita = 0, Ps4 = 2, Windows = 3 };
    Platform platform = Platform::Windows;  // TARGET_PLATFORM, 0x801c54
    std::string company = "PROTOTYPE";      // COMPANY, 0xf5e2c4
    std::string gameName;                   // GAMENAME, 0xf5e6c4; "" = the exe's own
    int messageFontSize[2] = {30, 28};      // MSG_FONT_SIZE, 0xf5e8c8: one per language
    int selectFirstNumber = 0;              // SELECT_FIRST_NUMBER, 0xf5e924: what the first choice puts into its variable
    std::optional<int> language;            // LANG, 0x88e58c: 0 = JP, 1 = EN; none = the file doesn't say
    int maskReverse = 0;                    // MASK_REV, 0xf5e920
    int screenWidth = 1280, screenHeight = 720;  // 0x801ca8, 0x801ca4
    bool steamCloud = false;  // SAVEDATA_PATH STEAM_CLOUD, 0xf5e928: Steam keeps the saves; else a folder, which only Windows has
    bool steamDebug = false;  // STEAM_DEBUG, 0xf5e929
};

// Text of UTF-16 or UTF-8 with its mark in front, or without one in the code page the exe runs in (here only its ASCII part is
// read). Lines that begin with "//" and words the exe doesn't know are passed over; of a word that comes twice the last counts.
SystemCnf readSystemCnf(ByteSpan text);

// The folder's; the exe's own values where there is no such file, as the exe goes on without.
SystemCnf readSystemCnf(const GameFolder& folder);

}  // namespace nyan::luca
