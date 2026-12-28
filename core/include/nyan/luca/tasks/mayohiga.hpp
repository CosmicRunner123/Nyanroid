#pragma once

// SummerPocketsRB.exe's first scene and the ones between its stories (task::Mayohiga): a tale told line by line over a meadow in
// the light, which a glowing ball crosses. The code can't be read. What is known:
//   Data: the meadow, the ball's five colours, and every line as a picture of the whole screen in three languages; the ball's courses,
//         plain lists behind the names of its class in the exe (0x14070a7b0 to 0x14070a950), and how such lists are read, from
//         LUNARiA.exe (0x140368460).
//   PC screenshot, of the first line: the meadow at 2.5 times its size, its point 450, 500 in the middle (less than half a step of 255
//         off), and the ball where the lists have it 12.62 s after the start, to a tenth of a pixel, in place, size and both colours.
//   guess: which lines belong to parts 5 and 6.
//   Not known, and left out: the specks that rise on that screenshot, how long a line stands and how it comes and goes, and what
//         parts 10 and 11 show behind the script's own texts.

#include <array>
#include <span>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

namespace lunaria_moves {
struct Key;  // custom_moves_lunaria_parts.hpp
}

class Engine;

class Mayohiga : public Task {
public:
    explicit Mayohiga(Engine& engine);

    void startFromScript(ScriptVm& script) override;
    void listFiles(FileList& files) override;
    void onStart() override;
    void main() override;
    void draw(DrawStep step) override;
    void onSleep() override { over_ = true; }
    bool rebuild() override {  // (as CARTAGRA.exe's DateEyeCatch: a state that is loaded begins without it)
        end();
        return false;
    }

    // The pictures of a part's lines: so many, three numbers apart.
    struct Lines {
        int first = 0, count = 0;
    };
    static Lines linesOf(int part);

    // A course: from a value to the next ones.
    using Key = lunaria_moves::Key;
    static float along(int from, std::span<const Key> keys, double ms);

    struct Ball {
        float x = 0, y = 0;                 // of its picture's corner at its own size
        float scale = 1;                    // about its middle
        std::array<float, 5> colours{};     // how strong each is, 0 to 255, drawn in this order
    };
    static Ball ballAt(double ms);

private:
    bool tapped();
    void place();

    Engine& engine_;
    ImageList list_;
    PicturePointer<Image> field_, line_;
    std::array<PicturePointer<Image>, 5> balls_;
    int part_ = 0;
    double begun_ = 0.0;
    bool over_ = false;
};

}  // namespace nyan::luca
