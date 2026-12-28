#pragma once

// SummerPocketsRB.exe's new day (task::DateEyeCatch, and task::DateEyeCatchMK, the same in black). The code can't be read.
//   Data: the pictures: a ground of one colour with a strip that is open, and the letters. Each letter lies where it belongs on the
//         screen; "July" and "August" leave room for one digit or two, and the digits are in a sheet.
//   fitted: the digits' places: in the middle of that room, on the letters' line.
//   guess: what happens is CARTAGRA.exe's, which has the first of the two classes, too (date_eye_catch.hpp).
//   Not known, and left out: the film of lights that belongs to each ground, and whether the ground moves (it is wider than the screen).

#include <array>
#include <string_view>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class SummerDate : public Task {
public:
    enum class Kind { White, Black };
    SummerDate(Engine& engine, Kind kind);

    void startFromScript(ScriptVm& script) override;
    void listFiles(FileList& files) override;
    void main() override;
    void draw(DrawStep step) override;
    bool rebuild() override {
        end();
        return false;
    }

    // What the date is written with, in the order it is: pictures that know their place, and digits of the sheet of digits.
    struct Letter {
        int picture = 0;
        int digit = -1;     // of the sheet
        int x = 0, y = 0;   // for a digit
    };
    // `date` is "MMDD"; nothing for any other text.
    static std::vector<Letter> lettersOf(std::string_view date, Kind kind);

private:
    bool goesOn();

    Engine& engine_;
    Kind kind_;
    ImageList list_;
    std::vector<Letter> letters_;
};

}  // namespace nyan::luca
