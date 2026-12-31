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

// SummerPocketsRB.exe, whose constructors can't be read: CARTAGRA.exe's switches (guess). The message window is LUNARiA.exe's. fitted:
// the English numbers, PC screenshots, to the pixel; they are LUNARiA.exe's. guess: that the Japanese and Chinese ones are too.
void summerPockets(Style& s) {
    cartagra(s);
    s.letterSpacing = {1, 0, 1};
    s.lettersPerLine = {27, 30, 30};
    s.textWidth = {1260, 1260, 1260};  // fitted: more than 1224, where a first line ends, less than 1289
    s.lineSpacing = {26, 14, 26};
    s.textLines = {3, 4, 3};
    s.nameFromBottom = {325, 335, 325};
    s.windowTop = {755, 745, 755};
    s.windowX = {397, 397, 397};
    s.windowY = {869, 850, 869};
    s.commaKeep = 35;                  // guess: as Kanon.exe, LUNARiA.exe and AIR.exe; the same in textDefaultsFor()
    s.jumpsTo = 1;                     // guess: Kanon.exe's, whose dialogs' texts it has
    s.box = {0xffaa9100, 0xffaa9100, 0xffaa9100, 0xffaa9100};  // the window's first tint (message_look_kanon.cpp), for the options' sample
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

// HarmoniaFHD.exe 0x1402d4380, 0x1402d6660, run in private/tools/luca/emu.
void harmonia(Style& s) {
    s.textSize = {46, 44, 46};
    s.lettersPerLine = {30, 30, 30};
    s.textWidth = {1410, 1410, 1410};
    s.lineSpacing = {21, 21, 21};
    s.nameFromBottom = {405, 405, 405};
    s.windowTop = {675, 675, 675};
    s.windowX = {255, 255, 255};
    s.windowY = {845, 826, 845};
    s.value338 = 528;
    s.rubySize = s.rubyHeight = 20;
    s.rubyPitch = 21;
    s.pageTextSize = {46, 44, 46};
    s.pageLetterSpacing = {1, 0, 1};
    s.pageTextWidth = {1550, 1562, 1550};
    s.pageTextHeight = {761, 824, 761};
    s.pageLineSpacing = {19, 21, 19};
    s.afterMark = 0;
    s.closeKeep = 66;
    s.commaKeep = 66;  // there is only the one before it
    s.jumpsTo = 2;
    s.value2612 = false;
    s.value2616 = true;
    s.loadF = {true, false, true};
    s.value2948[0][1] = 44;
    s.value2948[1][1] = 0;
    s.value2948[2][1] = 1562;
    s.value2948[3][1] = 824;
    s.value2948[4][1] = 21;
}

// planetarian_SnowGlobe.exe 0x1402faa00, 0x1402fc970, run in the same way.
void snowGlobe(Style& s) {
    s.textSize = {30, 28, 28, 30, 30};
    s.letterSpacing = {1, 0, 0, 1, 1};
    s.lettersPerLine = {30, 28, 28, 0, 0};
    s.textWidth = {930, 930, 930, 930, 930};
    s.lineSpacing = {19, 11, 11, 19, 19};
    s.textLines = {3, 4, 4, 3, 3};
    s.nameFromBottom = {175, 181, 185, 175, 175};
    s.windowTop = {545, 539, 539, 545, 545};
    s.windowX = {175, 175, 175, 175, 175};
    s.windowY = {574, 559, 559, 574, 574};
    s.value340 = {3, 0, 0, 3, 3};
    s.rubySize = s.rubyHeight = 15;
    s.rubyPitch = 17;
    s.pageTextSize = {30, 28, 28, 30, 30};
    s.pageLetterSpacing = {1, 0, 0, 1, 1};
    s.pageTextWidth = {1022, 1022, 1022, 1022, 1022};
    s.pageTextHeight = {569, 583, 583, 569, 569};
    s.pageLineSpacing = {19, 9, 9, 19, 19};
    s.value434 = {0, 0, 0, 0, 0};
    s.afterMark = 0;
    s.jumpsTo = 2;
    s.pageShade = 0xa0000000;
    s.value2611 = true;
    s.value2612 = false;
    s.value2948[0] = {34, 30, 30, 34, 34};
    s.value2948[1] = {1, 0, 0, 1, 1};
    s.value2948[2] = {1189, 1189, 1189, 1189, 1189};
    s.value2948[3] = {645, 615, 615, 645, 645};
    s.value2948[4] = {13, 9, 9, 13, 13};
}

// KOUSAI_TOSHI.exe 0x140331130, 0x140333710, run in the same way.
void kousaiToshi(Style& s) {
    cartagra(s);
    s.letterSpacing = {2, 0, 1};
    s.lettersPerLine = {29, 30, 30};
    s.textWidth = {1331, 1331, 1331};
    s.lineSpacing = {26, 11, 26};
    s.nameFromBottom = {348, 358, 348};
    s.windowTop = {732, 722, 732};
    s.windowX = {398, 398, 398};
    s.windowY = {858, 849, 858};
    s.pageLetterSpacing = {2, 0, 2};
    s.pageTextWidth = {1517, 1517, 1517};
    s.pageTextHeight = {828, 987, 828};
    s.pageLineSpacing = {26, 21, 26};
    s.jumpsTo = 2;
    s.pageShade = 0xc8141414;
    s.loadF = {true, true, true};
    s.saveFadeFrames = 30;
    s.value2948[2] = {1189, 1189, 1189};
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
        case LucaGame::KousaiToshi: kousaiToshi(s); break;
        case LucaGame::Cartagra: cartagra(s); break;
        case LucaGame::Loopers: loopers(s); break;
        case LucaGame::Lunaria: lunaria(s); break;
        case LucaGame::SnowGlobe: snowGlobe(s); break;
        case LucaGame::Air: air(s); break;
        case LucaGame::LittleBusters: littleBusters(s); break;
        case LucaGame::Harmonia: harmonia(s); break;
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
