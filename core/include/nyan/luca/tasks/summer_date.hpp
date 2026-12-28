#pragma once

// SummerPocketsRB.exe's new day (task::DateEyeCatch, and task::DateEyeCatchMK, the same in black): the scene is veiled in
// one colour, a strip of it opens again from the right, lights glimmer in the strip, and the date is written on it letter by letter. The
// code can't be read.
//   Data: the pictures. Each letter lies where it belongs on the screen; "July" and "August" leave room for one digit or two.
//   fitted: the digits' places: in the middle of that room, on the letters' line.
//   guess: the times, and the frame's way: its picture is as much wider than the screen as its closed end is long.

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
    void onStart() override;
    void main() override;
    void draw(DrawStep step) override;
    void onSleep() override { over_ = true; }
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
    bool tapped();

    Engine& engine_;
    Kind kind_;
    ImageList list_;
    std::vector<Letter> letters_;
    bool over_ = false;
    int veil_ = 0, veilWidth_ = 0;  // what is closed before the frame comes: its alpha, up to where
};

}  // namespace nyan::luca
