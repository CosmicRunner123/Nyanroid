#pragma once

// The menu over the batting practice of LITBUS_WIN32.exe: two rows of seven faces and things the camera can follow, and two buttons at
// their right. The parts of 0x596980 and 0x598be0 that only count; tasks/litbus_practice.cpp has its pictures and the input.

#include <array>
#include <functional>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

constexpr int kAbilityKinds = 7;

class Menu {
public:
    static constexpr int kButtons = 16, kRow = 7, kHold = 14, kEnd = 15;
    static constexpr int kDisc = 11, kFree = 13;

    struct Area {
        float x = -1, y = -1, w = 0, h = 0;
        bool there() const { return 0.0f <= x; }
        bool holds(float px, float py) const { return x <= px && px < x + w && y <= py && py < y + h; }
    };
    // A part of the two pictures the buttons are cut from.
    struct Cell {
        int u = 0, v = 0;
    };
    struct Look {
        bool shown = false;
        bool active = false;  // it can be chosen
        Cell plain, lit;
    };

    explicit Menu(const ExeImage& exe);  // the tables at 0x76a0d0, 0x76a110
    Menu() = default;

    void reset();             // in 0x5956c0
    void dim(const Field& field);  // in 0x5a6e80: 0x59bb50 marks the grey buttons with 4
    void open() { current = kEnd; }

    // From one button to the next that is there; `there` is 0x462880 of a button's picture.
    using There = std::function<bool(int)>;
    void left(const There& there);
    void right(const There& there);
    bool upOrDown(const There& there);  // false: from one of the two buttons it does nothing

    // The one under the cursor is what the camera follows now, 0x59797f on. False: nothing any more.
    bool choose(Field& field);

    Look look(int button, const Field& field) const;
    // 0x59ab00: how strongly the lit half shines. `since`: 1/60 s since the cursor came, `left`: still to go when it was chosen.
    static int glow(int since, int left);

    int current = 0;                    // +0x1290: -1 none
    bool second = false;                // +0x1294: the row it was in last
    std::array<int, 17> marks{};        // +0x5a58: 1 = the camera follows it

private:
    std::array<int, kRow * 2> rows_{}, figures_{};
};

}  // namespace nyan::luca::practice
