#pragma once

// AIR.exe's two moving scenes that the script switches on and off, task::cEvent996_LEAF (0x14179fc50, vtable 0x140499388): leaves
// that drift from the right and turn; and task::cEventScroll (0x1417a10e0, vtable 0x1404996d0): one tall picture that comes down
// slowly, which a white one can end. Both lie over the scene's pictures and come and go with the scene's next change.

#include <array>
#include <cstdint>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class Image;

// What the exe has in both classes' tables.
class AirEvent : public Task {
public:
    // ---- slots
    void beforeFibers() override;               // 1: 0x140360240
    void draw(DrawStep step) override;          // 18: 0x140360c70, 0x140361f60
    void onEnd() override;                      // 25: 0x140360010
    void resetFields() override;                // 26: 0x140360ca0
    void writeState(Bytes& out) override;       // 49: 0x140360130
    void readState(ByteReader& in) override;    // 50: 0x140360150
    void onStateRestored() override;            // 59: 0x140360000

protected:
    explicit AirEvent(Engine& engine);

    // It comes with the scene's next change. In both slots 38.
    void appear();
    // It goes with the scene's next change. 0x140361650.
    void leave();
    // MAIN stays until it was asked to go and is out of sight.
    void stay();
    bool quiet() const;  // the script runs without showing anything

    Engine& engine_;
    ImageList list_;
    bool ready_ = false;  // +0xdf8: MAIN has made the pictures
    // (+0xdf9: whether a run mode was on when the script started it; nothing reads it.)
    int32_t shown_ = 0;   // +0xdfc: the command's operand, 0 = it isn't there. It is what a state keeps
};

class Event996Leaf : public AirEvent {
public:
    explicit Event996Leaf(Engine& engine);  // 0x14001e2c0

    void prepareDraw() override;                      // 3: 0x140360780
    void main() override;                             // 12: 0x140360330
    void listFiles(FileList& files) override;         // 31: 0x140360120
    void startFromScript(ScriptVm& script) override;  // 38: 0x140360070
    bool rebuild() override;                          // 53: 0x1403601a0

    // A leaf's part of the sheet, which has 32 to a row, two units of the count each.
    static std::array<float, 2> cell(float count);

private:
    struct Leaf {
        float x = 0.0f, y = 0.0f;
        int32_t speedX = 0, speedY = 0;  // pixels in 1/60 s
        float count = 0.0f;
        int32_t unused = 0;
        int32_t turns = 0;  // the count goes round within the last 64 below 64 times this
    };
    static constexpr int kLeaves = 30;

    // The C runtime's rand(), with a seed that nothing in the exe sets.
    int32_t random();
    void place(Image& image, const Leaf& leaf) const;

    std::array<Image*, kLeaves> images_{};  // +0xe00
    std::array<Leaf, kLeaves> leaves_{};    // +0xef0
    uint32_t seed_ = 1;
};

class EventScroll : public AirEvent {
public:
    explicit EventScroll(Engine& engine);  // 0x14001e3c0

    void main() override;                             // 12: 0x140361a10
    void listFiles(FileList& files) override;         // 31: 0x140361870
    void startFromScript(ScriptVm& script) override;  // 38: 0x140361770
    bool rebuild() override;                          // 53: 0x1403618a0
    void scriptCommand(ScriptVm& script) override;    // 79: 0x140361880

private:
    enum : int32_t { kGone = 0, kScrolls = 1, kWhite = 2 };  // shown_

    PicturePointer<Image> picture_;  // +0xe00
    PicturePointer<Image> white_;    // +0xe38
    // (+0xe70 = 0 when MAIN has made them; nothing reads it.)
};

}  // namespace nyan::luca
