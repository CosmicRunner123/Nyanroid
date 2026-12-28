#pragma once

// SummerPocketsRB.exe's first scene and the ones between its stories (task::Mayohiga): a tale told line by line over a meadow in
// the light, which a glowing ball crosses, with specks that rise. The code can't be read. What is known:
//   Data: the meadow, the ball's five colours, the speck, and every line as a picture of the whole screen in three languages.
//   EXE:  the ball's courses, plain tables behind the names of its class (0x14070a7b0 to 0x14070a950).
//   fitted: PC screenshot, of the first line. It shows the meadow at 2.5 times its size (its point 450, 500 in the middle; the rest
//         differs by less than half a step of 255) and the ball where those tables have it 12.62 s after the start, to a tenth
//         of a pixel, in place, size and both colours. So the way an easing bends is known too.
//   guess: the specks' courses, when each line comes and goes, and which lines belong to parts 5 and 6.

#include <array>
#include <span>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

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

    // A course: from a value to the next ones, each reached at `until` (ms). 1 begins slowly, 2 ends slowly.
    struct Key {
        int until = 0, value = 0, easing = 0;
    };
    static float along(int from, std::span<const Key> keys, double ms);

    struct Ball {
        float x = 0, y = 0;                 // of its picture's corner at its own size
        float scale = 1;                    // about its middle
        std::array<float, 5> colours{};     // how strong each is, 0 to 255, drawn in this order
    };
    static Ball ballAt(double ms);

    struct Speck {
        float x = 0, y = 0;  // the middle
        float scale = 0;
    };
    static constexpr int kSpecks = 78;
    static Speck speckAt(int number, double ms);

private:
    bool scenery() const { return part_ >= 10; }  // the script goes on over it, with texts of its own
    bool tapped();
    void place();

    Engine& engine_;
    ImageList list_;
    PicturePointer<Image> field_, line_;
    std::array<PicturePointer<Image>, 5> balls_;
    std::vector<PicturePointer<Image>> specks_;
    int part_ = 0;
    double begun_ = 0.0;
    bool over_ = false;
};

}  // namespace nyan::luca
