#pragma once

// What is seen of the batting practice: which picture shows which of its parts where, and in which order they are drawn. LITBUS_WIN32.exe
// 0x59d330 and what it calls, 0x598be0, 0x59d6f0 and what it calls. Plain numbers; tasks/litbus_practice.cpp makes pictures of them.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

// One picture. The numbers are those of the exe's picture (cImage).
struct Sprite {
    int picture = 0;  // which file, 0 = none is open
    int key = 0;      // +0x24: whose parts it shows, see partsOf()
    int serial = 0;   // counts up with each opening
    int light = 0;    // +0x49c: the curve of the day's light, 1 or 2; 0 = none
    bool smooth = false;  // +0x4cf, +0x489
    bool shown = false;   // +0x668
    // The four places that are added up: +0x30 (0x50, 0xb8), +0x100, +0x1d0, +0x2a0. [2] lifts it off the ground.
    std::array<float, 4> x{}, y{};
    float anchorX = 0, anchorY = 0;  // +0x470
    int depth = 0;                   // +0x478: 0 = its place's
    float width = 0, height = 0;     // +0x440, +0x44c
    float u = 0, v = 0, w = 0, h = 0;  // +0x450
    int cells = 0;                     // counts up when they are set
    uint32_t rgb = 0xffffff;         // +0x460
    uint8_t alpha = 255;             // +0x463
    bool mirrored = false;           // +0x4cb
    bool squeezed = false;           // +0x1440: a shadow, a round one pressed flat; see 0x59bd50
    int first = 0;                   // +0x1760: added to the parts of its film
    // Its film: addresses in the exe, +0x1764, +0x176c, +0x1770; +0x1762: it is gone at its end. `films` counts up when it is
    // set or stopped.
    uint32_t parts = 0, next = 0, again = 0;
    bool goesAtEnd = false;
    int films = 0;
    // What moves by itself: a slide of so many frames to a place, and how it comes and goes (0x59c020). Counts up.
    int slides = 0, slideX = 0, slideY = 0, fades = 0;
    bool comes = false;
};

class Scene {
public:
    Scene(Field& field, const ExeImage& exe) : f_(field), exe_(exe) {}

    // The slots are called by their offsets in the task: 0xc68 to 0x1048.
    Sprite& at(int offset) { return sprites_[static_cast<size_t>(offset - kFirst) / 4]; }
    const Sprite& at(int offset) const { return sprites_[static_cast<size_t>(offset - kFirst) / 4]; }
    static constexpr int kFirst = 0xc68, kEnd = 0x100c;

    void setUp();     // 0x59d250, 0x59d330 and the pictures 0x595f20 opens
    // One picture of the screen, after Field::stepCurtain(). What has to be drawn, in order, is in `drawn` then.
    void step();

    // What 0x598be0 draws, one after another. `clip`: to no part of the screen, to the box the pitcher is seen in, the field's, the map's.
    enum class Clip : uint8_t { None, Pitch, Field, Map };
    struct Drawn {
        int offset;
        Clip clip;
        Sprite sprite;    // as it was then: some are drawn more than once
        int alpha = 255;  // 0x45a0a0's
    };
    std::vector<Drawn> drawn;
    size_t speechAt = 0;  // what is said comes before this one
    // The rectangle of a clip on the screen: left, top, width, height.
    std::array<int, 4> rectangle(Clip clip) const;

    // The guide's hand and what it says: 0x5a8af0, 0x5a8c30.
    void showGuide(int slot, int cell);
    void hideGuide(int slot);

    int screenWidth = 1280, screenHeight = 720;  // +0x9ac, +0x9b0

    // +0x5a38 to +0x5a4c: the plate with the speed, the runs in a row.
    int speed = -1, speedCount = 0;
    bool speedShown = false;
    int combo = 0, comboCount = 0;
    bool comboShown = false;
    float farness = 0;                               // +0xc84

    // Where a point of the field lies on its picture, and how far above the ground: +0x5a0c, +0x5a10, +0x5a14, +0x5a18, +0x5a1c.
    struct Spot {
        float x = 0, y = 0, depth = 0, height = 0, shade = 0;
    };
    static Spot fromAbove(int x, int height, int z, int ground);         // 0x5aac60
    static Spot fromBehind(float x, float height, float z, float other, bool cut = false);  // 0x5aa0e0, 0x5aa6a0, 0x5aad10

private:
    void make(int offset, int key);                  // 0x59be40
    void place(int offset, float x, float y);        // 0x4533f0
    void placeWhole(int offset, float x, float y);   // 0x452c10
    void lift(int offset, float height);             // 0x59bad0: cut to whole numbers
    void cell(int offset, int which);                // 0x59bc60
    void part(Sprite& sprite, uint32_t address);     // 0x454600
    void play(int offset, int film);                 // 0x59bcb0: again and again
    void playOnce(int offset, int film);             // 0x45ec00
    void playOnceAndGo(int offset, int film);        // 0x59bfa0
    void stop(int offset);                           // 0x59bff0
    void ballFilm(int offset, int which);            // 0x59bd10
    void squeeze(int offset);                        // a shadow of the ball
    uint32_t filmOf(int key, int film) const;        // 0x59b100
    static uint32_t partsOf(int key);

    void setUpBalls();    // 0x59da80, 0x5a1160, 0x5a14f0, 0x5a3dd0
    void setUpFigures();  // 0x59f000, 0x59f7e0, 0x5a4800
    void setUpBoard();    // 0x5a1bb0, 0x5a35e0
    void stepPitch();     // 0x59de80
    void stepSecond();    // 0x5a1970
    void stepExtras();    // 0x5a4030
    void stepPlayer();    // 0x59f220
    void stepCatcher();   // 0x5a0f50
    void stepFigure(int who);  // 0x5a55a0
    void stepShade();     // 0x59ed60
    void stepBoard();     // 0x5a2e40
    void stepMap();       // 0x5a3a40
    void drawSpeed();     // 0x5982b0
    void drawCombo();     // 0x5987f0
    void draw(int offset, Clip clip);
    void sort(int offset);       // 0x598160
    void drawSorted(Clip clip);
    int effect(int slot, int key, bool film);

    Field& f_;
    const ExeImage& exe_;
    std::array<Sprite, (kEnd - kFirst) / 4> sprites_;
    std::vector<std::vector<int>> rows_;  // +0x12cc
};

}  // namespace nyan::luca::practice
