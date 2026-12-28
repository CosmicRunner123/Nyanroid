#include "nyan/luca/style.hpp"

#include <algorithm>

#include "nyan/luca/thumbnail.hpp"

namespace nyan::luca {

namespace {

// What the four constructors compute in a loop (Kanon.exe 0x1402f3070, at its end). The values are those the loop leaves
// in every exe's object: twenty steps around the colour circle, once bright and once at 80 percent.
constexpr std::array<uint32_t, 20> kBright{
    0xff46ffff, 0xff58ffd4, 0xff6affa9, 0xff7cff7d, 0xff8eff52, 0xffbafc5e, 0xffdceb62, 0xfffad867, 0xffffbc62, 0xffffb181,
    0xffffa89d, 0xffff9fb9, 0xffff96d5, 0xfff690ff, 0xffd18fff, 0xffad8dff, 0xff8e8eff, 0xff7caaff, 0xff6ac7ff, 0xff58e3ff};

// LITBUS_WIN32.exe 0x513180 mixes its colours itself, each the brightest of its hue; these came out of that function. Lists 0 and 1, and
// list 2.
constexpr std::array<uint32_t, 20> kLitbusLight{
    0xff50ffff, 0xff62ffe3, 0xff74ffc7, 0xff86ffaa, 0xff98ff8e, 0xffc0ff96, 0xffdff495, 0xfffbe492, 0xffffc382, 0xffffb89e,
    0xffffafb6, 0xffffa6cf, 0xffffa4e7, 0xffee94ff, 0xffce92ff, 0xffae91ff, 0xff9898ff, 0xff86b2ff, 0xff74ccff, 0xff62e5ff};
constexpr std::array<uint32_t, 20> kLitbusStrong{
    0xff46ffff, 0xff58ffd4, 0xff6affa9, 0xff7cff7d, 0xff8eff52, 0xffb8ff59, 0xffd9f45b, 0xfff8e45c, 0xffffc355, 0xffffb577,
    0xffffaa97, 0xffff9eb6, 0xffff92d5, 0xfff28cff, 0xffca89ff, 0xffa585ff, 0xff8c8cff, 0xff7ba9ff, 0xff69c6ff, 0xff58e2ff};

// Kanon.exe 0x1402f3070: (byte * 80) / 100 for each of the three, the alpha stays.
constexpr uint32_t atEighty(uint32_t color) {
    uint32_t out = color & 0xff000000u;
    for (int shift = 0; shift < 24; shift += 8) out |= ((color >> shift & 0xffu) * 80u / 100u) << shift;
    return out;
}

// What is the same in all games made for 1920 x 1080 (CARTAGRA.exe, LUNARiA.exe).
void large(Style& s) {
    s.textSize = {44, 42, 44};
    s.windowX = {396, 396, 396};
    s.value338 = 504;
    s.rubySize = s.rubyHeight = 20;
    s.rubyPitch = 22;
    s.pageTextSize = {44, 42, 44};
}

// CARTAGRA.exe 0x140355d30, 0x140357c50.
void cartagra(Style& s) {
    large(s);
    s.lettersPerLine = {27, 30, 30};
    s.textWidth = {1132, 1132, 1132};
    s.lineSpacing = {24, 10, 24};
    s.textLines = {3, 4, 3};
    s.nameFromBottom = {236, 236, 236};
    s.windowTop = {844, 844, 844};
    s.windowY = {832, 813, 832};
    s.commaKeep = 50;
    s.pageLetterSpacing = {1, 0, 1};
    s.pageTextWidth = {921, 1408, 1408};
    s.pageTextHeight = {1644, 874, 860};
    s.pageLineSpacing = {36, 22, 24};
    s.afterMark = 0;
    s.pageShade = 0xb4141414;
    s.value2612 = false;
    s.closeKeepsState = true;
    s.loadF = {true, false, true};
    s.value2948[2] = {944, 944, 944};
}

// LUNARiA.exe 0x1402de920, 0x1402e0e70.
void lunaria(Style& s) {
    large(s);
    s.letterSpacing = {2, 0, 1};
    s.lettersPerLine = {29, 30, 30};
    s.textWidth = {1334, 1334, 1334};
    s.lineSpacing = {26, 14, 26};
    s.textLines = {3, 4, 3};
    s.nameFromBottom = {325, 335, 325};
    s.windowTop = {755, 745, 755};
    s.windowX = {397, 397, 397};
    s.windowY = {869, 850, 869};
    s.pageTextWidth = {1484, 1484, 1484};
    s.pageTextHeight = {737, 807, 737};
    s.pageLineSpacing = {19, 9, 19};
    s.jumpsTo = 2;
    s.value2612 = false;
}

// SummerPocketsRB.exe, whose constructors can't be read: CARTAGRA.exe's switches (guess), and the window's sizes fitted to the picture
// of an English message that the exe has put into a save, a sixth of the screen's size.
void summerPockets(Style& s) {
    cartagra(s);
    s.letterSpacing = {1, 0, 1};
    s.lettersPerLine = {27, 30, 30};
    s.textWidth = {1260, 1260, 1260};  // fitted: more than 1194, less than 1289, where that message's first line breaks
    s.lineSpacing = {20, 13, 20};      // fitted: 55 from line to line in English
    s.textLines = {3, 3, 3};           // guess: Kanon.exe's
    s.nameFromBottom = {345, 345, 345};  // Data: as high as the window's pictures
    s.windowTop = {735, 735, 735};
    s.windowX = {396, 396, 396};       // fitted
    s.windowY = {850, 850, 850};       // fitted
    s.jumpsTo = 1;                     // guess: Kanon.exe's, whose dialogs' texts it has
    s.box = {0xffae8f00, 0xffae8f00, 0xffae8f00, 0xffae8f00};  // the window's first tint (message_look_kanon.cpp), for the options' sample
}

// LOOPERS.exe, whose constructors can't be read: LUNARiA.exe's (guess), and the window's place fitted to the inside of its pictures.
void loopers(Style& s) {
    lunaria(s);
    s.textWidth = {1240, 1240, 1240};
    s.lineSpacing = {26, 23, 26};  // fitted: 64 from line to line in the English picture of the game's own manual
    s.nameFromBottom = {350, 350, 350};  // Data: as high as the pictures
    s.windowTop = {730, 730, 730};
    s.windowX = {480, 480, 480};
    // fitted: the name stands in the middle of the pictures' small box (750 to 815), and three lines in the large one (815 to 1053).
    // The English one is fitted to that picture.
    s.windowY = {841, 841, 841};
    s.box = {0xff000000, 0xff000000, 0xff000000, 0xff000000};  // Data: the pictures are black
}

// AIR.exe 0x1402f1e50, 0x1402f3f30: Kanon.exe's but for these.
void air(Style& s) {
    s.windowTop = {536, 536, 480};
    s.jumpsTo = 3;
    s.saveFadeFrames = 60;
}

// LITBUS_WIN32.exe 0x42b730, 0x513180, 0x513c40: what the script goes by. A jump always shows its dialog there (0x4c1a30).
// The two values of a kind are for Japanese and English; the third language isn't there.
void littleBusters(Style& s) {
    s.textSize = {30, 28, 28};          // 0xf5e8c8
    s.letterSpacing = {0, 0, 0};
    s.textWidth = {900, 900, 900};      // 0xf5e8d0; 0xf5e8d4 is 33
    s.lineSpacing = {13, 15, 15};       // 0xf5e8d8
    s.textLines = {3, 3, 3};            // 0xf5e8e0
    s.windowTop = {520, 520, 520};      // 0xf5e8e4: 518, until the message window takes its height less 200 for it (0x546930)
    s.pageTextSize = s.textSize;
    s.pageLetterSpacing = {0, 0, 0};
    s.pageTextWidth = {1050, 1050, 1050};   // 0xf5e8e8
    s.pageTextHeight = {654, 654, 654};     // 0xf5e8ec
    s.pageLineSpacing = {9, 11, 11};        // 0xf5e8f0
    s.voiceVolumes = 15;                    // 0xf5e8f8
    s.closeKeepsFaces = true;  // its records have five groups of pictures and no faces (0x4bc830)
    s.jumpsTo = 1;
    s.pageShade = 0xb41e0f00;
    s.jumpWithoutDialog = false;
}

}  // namespace

uint32_t Style::readColor(int choice, int set) const {
    // Kanon.exe 0x1402f4700
    const int at = choice < 20 ? std::max(choice, 0) : 0;
    return readColors.at(static_cast<size_t>(set))[static_cast<size_t>(at)];
}

Style styleFor(LucaGame game) {
    Style s;  // Kanon.exe 0x1402f3070, 0x1402f5110 over 0x14008c1f0
    switch (game) {
        case LucaGame::SummerPocketsRB: summerPockets(s); break;
        case LucaGame::Cartagra: cartagra(s); break;
        case LucaGame::Loopers: loopers(s); break;
        case LucaGame::Lunaria: lunaria(s); break;
        case LucaGame::Air: air(s); break;
        case LucaGame::LittleBusters: littleBusters(s); break;
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    s.guide = guideStyleFor(game);
    const ThumbnailRules thumbnail = thumbnailRulesFor(game);
    s.thumbnailWidth = thumbnail.width;
    s.thumbnailHeight = thumbnail.height;
    for (size_t set = 0; set < 3; ++set) {
        s.readColors[set] = kBright;
        std::transform(kBright.begin(), kBright.end(), s.readColors[set + 3].begin(), atEighty);
    }
    if (game == LucaGame::LittleBusters) s.readColors = {kLitbusLight, kLitbusLight, kLitbusStrong};  // it has three
    return s;
}

}  // namespace nyan::luca
