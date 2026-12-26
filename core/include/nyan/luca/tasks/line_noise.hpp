#pragma once

// A picture of the scene whose lines slip sideways and settle (class task::cLineNoise, CARTAGRA.exe vtable 0x140511190, object
// 0x141885950, constructor 0x140020050): every line of the picture at group 0, place 1 is drawn on its own, shifted by chance, less
// and less until the time is over. Only CARTAGRA.exe has it.

#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class LineNoise : public ImageLinkedTask {
public:
    explicit LineNoise(Engine& engine);

    // 38: the place, then i16 width in pixels (200), i16 milliseconds (500). 0x1403cb5b0
    void startFromScript(ScriptVm& script) override;
    void main() override;               // 12: 0x1403cb610
    void draw(DrawStep step) override;  // 18: 0x1403cb6c0
    // 53: cTask's own again (0x14005d860). A state that comes back neither begins nor ends it, though its place comes back.
    bool rebuild() override { return false; }

    // How far a line is shifted. `random`: the generator's number, not used while width is 0. In 0x1403cb6c0.
    static float shift(int width, int frames, double passed, int random);

private:
    int frames_ = 0;          // +0xd98
    int width_ = 0;           // +0xd9c: of the range the lines are shifted in
    double began_ = 0.0;      // +0xda0: MotionFrame::time
    RandomGenerator random_;  // +0xdac
};

}  // namespace nyan::luca
