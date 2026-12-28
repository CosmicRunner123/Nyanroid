#pragma once

// What the battles of LITBUS_WIN32.exe show, as far as it is arithmetic: the drum of things a fighter may get hold of, how it stops,
// the strips it is drawn from, and the tables of movements, cuts and pictures in the player's exe. Used by tasks/litbus_battle.hpp.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image.hpp"

namespace nyan::luca {

class ExeImage;

// ---- The drum: up to 30 things, 120 pixels each, that run by upwards. Its place is a float, its speed 16 pixels a frame at first.
namespace battle_drum {

constexpr int kThing = 120, kPlaces = 30;
constexpr float kFastest = 16.0f, kSlowest = 2.0f;

// The thing at the top.
inline int thingAt(float place) { return static_cast<int>(place) / kThing; }
// One frame of `step` sixtieths, with `count` things. In 0x572d90.
float moved(float place, float speed, int step, int count);
// How far a drum still runs when it loses an eighth of a pixel per frame from the fastest speed on. 0x572f60.
float wayToStop(float step);
// How many sixteenths of a thing it stands behind the last one's edge after that way; the two drums wait for a time worked out from it
// before they slow down. In 0x572f7b.
int sixteenths(float place, float way);
// It has waited long enough: slower. 0x573070.
float slower(float speed, int step);
// Slow enough, and near enough to an edge. 0x57325c.
bool stops(float speed, float place, int step);
// The nearest edge. 0x573290.
float edge(float place);

// One line of a thing's picture, as wide as the drum is there.
struct Line {
    int x = 0, y = 0;        // from the drum's corner
    float u = 0, v = 0;
    int width = 0;
};
// The lines of the thing at the top (`next` false) or of the one behind it, `gone` pixels of the first having run out. 0x5756b0,
// 0x5758a0.
std::vector<Line> lines(float gone, bool next);

}  // namespace battle_drum

// How much of a bar of 450 pixels is gone: `now` of `whole` (not 0). In 0x575131.
inline int battleBarGone(int now, int whole) { return 450 - now * 450 / whole; }

// ---- Tables of the exe.

// The letters that fly in when a battle begins and ends: cuts, how many, and behind which one there is a gap. 0x57aba0.
struct BattleLetters {
    struct Cut {
        int16_t u = 0, v = 0, w = 0, h = 0;
    };
    static constexpr int kGap = 30;
    std::vector<Cut> cuts;
    int gapBefore = -1;
    // Where the first one stands when all of them are in the middle.
    int left(int screenWidth) const;
};

// One place of a shaking: 800ths and 600ths of the screen, and how white it is.
struct BattleShake {
    int x = 0, y = 0, white = 0;
};

// A movement of pictures cut from a sheet.
struct BattleCuts {
    std::vector<Image::ListKey> keys;
    std::vector<Image::ListPart> parts;
};

struct BattleLook {
    std::array<BattleLetters, 4> letters;          // 0x804580, 0x804550, 0x804530, 0x804500
    std::array<BattleLetters::Cut, 15> names{};    // 0x895bd8: by person
    std::array<BattleLetters::Cut, 15> ranks{};    // 0x895b40: by place
    std::array<std::vector<BattleShake>, 3> victim;  // 0x8960d0, 0x896088, 0x896000
    std::array<std::vector<BattleShake>, 3> ground;  // 0x895fb8, 0x895f70, 0x895ee8
    std::vector<BattleShake> thing;                // 0x895cc0
    BattleCuts blow, strongBlow, sideBlow, otherSideBlow, burst;  // 0x89629c, 0x896230, 0x896190 (twice), 0x896124
    BattleCuts hearts;                             // 0x895d08
    BattleCuts broken;                             // 0x895c60
};
BattleLook readBattleLook(const ExeImage& exe);

}  // namespace nyan::luca
