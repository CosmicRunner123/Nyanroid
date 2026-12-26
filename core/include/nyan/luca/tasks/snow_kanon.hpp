#pragma once

// The falling snow of Kanon.exe (class task::cSnow, vtable 0x1404a1ee0, object 0x1416f4080, 0x15b38 bytes, constructor 0x14001e1b0):
// 32 flakes, 24 small ones and 8 large ones, that come in within three seconds and fall for good, drawn at the task's place in the
// scene. A flake that has left the screen begins again above it. CARTAGRA.exe has a class of the same name with other flakes and
// another picture (snow_cartagra.hpp).

#include <array>
#include <cstdint>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

// One flake (0xa00 bytes from +0x1170). Its arithmetic is part of MAIN, 0x140366580.
struct SnowFlake {
    static constexpr int kSmall = 35, kLarge = 60;
    static constexpr float kComeIn = 180.0f;  // 1/60 s

    // The task's width and the screen's size: the task's is the one flakes are strewn over.
    struct Frame {
        int taskWidth, taskHeight, screenWidth, screenHeight;
        float step;       // this frame's, 1/60 s
        float elapsed;    // of the time in which they come in, this frame included; it stops once it is above kComeIn
    };

    float x = 0.0f, y = 0.0f;           // +0x00, +0x04
    float speedX = 0.0f, speedY = 0.0f;  // +0x08, +0x0c: a 1/60 s
    int size = kSmall;                  // +0x10 and +0x14
    int life = 255;                     // +0x18: its alpha; it wanes while they come in
    int fade = 255;                     // +0x1c: taken off that
    bool gone = false;                  // +0x20
    float angle = 0.0f;                 // +0x24, degrees: it sways by its sine
    float turn = 0.0f;                  // +0x28: a 1/60 s
    float from = 0.0f;                  // +0x30: where it began to fall
    RandomGenerator own;                // +0x34
    // (Not in the port: +0x2c, 1 or 2, and +0x9fc, a width in units of 640; nobody reads them.)

    // Anywhere on the screen.
    void strew(int withSize, const Frame& frame, RandomGenerator& shared);
    // One frame; the alpha it is drawn with, or a negative number: it keeps the last one. Sets `gone`.
    int fall(const Frame& frame);
    // From above the screen again.
    void again(const Frame& frame, RandomGenerator& shared);

private:
    void chooseFall(const Frame& frame, RandomGenerator& shared);
    void chooseSway(const Frame& frame);
};

class SnowKanon : public ImageLinkedTask {
public:
    explicit SnowKanon(Engine& engine);

    // (38 is the base class's: the place alone. So are 10, 29, 53, 59 and 76.)
    void main() override;                       // 12: 0x140366580
    void draw(DrawStep step) override;          // 18: 0x140367680
    void listFiles(FileList& files) override;   // 31: 0x140366570

private:
    friend struct SnowKanonProbe;  // tests

    static constexpr int kFlakes = 32;

    ImageList list_;                           // +0xe18
    std::array<Image*, kFlakes> images_{};     // +0x1070
    std::array<SnowFlake, kFlakes> flakes_;    // +0x1170
    RandomGenerator random_;                   // +0x15170
};

}  // namespace nyan::luca
