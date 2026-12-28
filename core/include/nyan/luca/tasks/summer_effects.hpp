#pragma once

// What is known of SummerPocketsRB.exe's small effects over the scene. Its code can't be read, and no other exe has these classes: here is
// what the scripts give them and what the pictures are, and nothing else. The ones of which that doesn't tell enough are UnreadTasks.

#include <array>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

// task::BGPanLoop, BGPanLoop2 and BGPanLoopEX: a view behind everything else. The name says that it moves on and on; how is in the code,
// so it stands here where the script says it begins.
//   Data: the picture and the place it begins at. The scripts' own zooms of the same pictures are half as large again, and at that size
//         the widest of the ways they give this task is exactly from one edge of the picture to the other.
//   Not known, and left out: the way to the second place, how one round follows the other, and what 99 does.
class PanLoop : public Task {
public:
    explicit PanLoop(Engine& engine);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

private:
    Engine& engine_;
    ImageList list_;
    int picture_ = 0;
    std::array<float, 2> from_{};
};

// task::FontEffect, AOFontEffect and AOEndFontEffect: what somebody thinks or says stands somewhere on the screen. All lines of a scene
// are in one picture, one below the other; there is one for each language.
//   Data: the pictures, which line, how far from the middle, how long; for the last scene when it comes and when it goes.
//   Not known, and left out: how a line appears and goes, and the other numbers the scripts give.
class SheetLines : public Task {
public:
    enum class Kind { Thoughts, Love, Voice };
    SheetLines(Engine& engine, Kind kind);
    void startFromScript(ScriptVm& script) override;
    void main() override;
    void draw(DrawStep step) override;
    void onJump() override { end(); }

    static constexpr int kLineHeight = 72;

private:
    void add(int sheet, int line, float x, float y, double ms);  // ms below 0: until the script says so

    struct Line {
        PicturePointer<Image> picture;
        double until = -1.0;
    };
    Engine& engine_;
    Kind kind_;
    ImageList list_;
    std::vector<Line> lines_;
};

}  // namespace nyan::luca
