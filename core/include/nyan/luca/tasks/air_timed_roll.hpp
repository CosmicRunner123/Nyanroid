#pragma once

// What AIR.exe's two end rolls of numbered steps share, task::cEndRoll900 and task::cEndRoll995: they show the scenario's own
// pictures one after the other, by a counter that says when the next step is due. The exe has the functions named here in both
// classes' tables.

#include <cstdint>
#include <initializer_list>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class AirTimedRoll : public Task {
public:
    // ---- slots
    void draw(DrawStep step) override;  // 18: 0x14035ec10
    void onEnd() override;              // 25: 0x14035ece0
    void resetFields() override;        // 26: 0x14035ed30
    bool rebuild() override;            // 53: 0x1401b69f0
    void scriptCommand(ScriptVm& script) override;  // 79: 0x14035c8c0

protected:
    static constexpr int32_t kOver = -1;

    explicit AirTimedRoll(Engine& engine);

    // The script stands still and shows no window while it runs (variable 26003). Both slots 38.
    void startRoll(ScriptVm& script);
    void listPictures(FileList& files, std::initializer_list<int> pictures);

    // MAIN's parts: both have them written out.
    void begin();       // the voices go, and the dialog has closed
    void emptyScene();  // every group of pictures
    void playMusic(int id, int mode, float volume);
    // The end: when the screen stands still, everything black at once, and the script goes on.
    void finish(bool endsMessage);

    bool screenOpens();
    void draw(int frames, int kind = -1);  // DRAW
    void load(int index, int picture, int x = 0, int y = 0);
    void initPictures(std::initializer_list<int> pictures);
    void allBlack(int frames);  // groups 0 and 4 empty, 65001 in place of everything

    // Slot 1's parts.
    bool coverRuns();
    bool cancelled();  // the player ends it at once
    bool decided();    // the same with Decide or a tap, where the text before it was read or the options allow it
    void darken();     // black within a second, and the music goes

    Engine& engine_;
    // +0x1058: the TASK command's operand, which pictures it takes.
    int32_t kind_ = 0;
    // +0x10f8: black over everything, once the player ends it. (Another fader, +0x1060, is only ever reset; +0x105d keeps
    // whether a run mode was on, which nothing reads.)
    Fader<int> cover_;
    int moveFrames_ = 0;  // +0x10f0
    float wait_ = 0.0f;   // +0x1188: until the next step
    // The step is holdsScript (+0xddc): below 0 = over.
};

}  // namespace nyan::luca
