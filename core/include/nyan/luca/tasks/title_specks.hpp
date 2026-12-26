#pragma once

// The specks that drift over the background of CARTAGRA.exe's title: 550 of them (the title's +0x197c8, 0x120 bytes each), cut
// from one picture and carried by a wind that blows almost straight down. Only CARTAGRA.exe has them.

#include <array>
#include <cstdint>
#include <functional>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/random.hpp"

namespace nyan::luca {

class Canvas;
struct DrawParams;

// One of them.
struct TitleSpeck {
    // What a step needs beside the speck: the frame (FrameClock::now(), units()), the screen, the random numbers.
    struct Frame {
        double now = 0.0;    // 0x14189c330
        double units = 1.0;  // 0x14189c360
        int width = 0, height = 0;
        RandomGenerator* random = nullptr;  // 0x1418993e0
    };

    bool used = false;        // +0x01
    Fader<int> alpha;         // +0x08
    float x = 0, y = 0;       // +0x90: of its middle
    float speedX = 0, speedY = 0;            // +0x98: for each unit
    float left = 0, top = 0;                 // +0xa8: where it is drawn
    float width = 0, height = 0;             // +0xb0
    float swingX = 0, swingY = 0;            // +0xb8: which way it swings: across its path
    float sourceY = 0, sourceSize = 0, sourceX = 0;  // +0xc0: its cell of the picture
    double since = 0.0;       // +0xd0: ms
    float speed = 0;          // +0xd8: of one of full size
    float angle = 0;          // +0xdc: of its path
    int kind = 0;             // +0xe0: 0 large, 1 smaller, 2 the smallest
    float size = 0;           // +0x108: 1 = its kind's full size
    int swingTime = 0;        // +0x10c: ms
    float swing = 0;          // +0x110: pixels

    // Anywhere on the screen. `time`: ms one of full size needs for the way down; the size lies between the two, in percent.
    // 0x1403ced70.
    void place(const Frame& frame, int newKind, int time, int percentFrom, int percentTo, bool rises);
    // One frame; one that has left the screen comes in again at the top or from the right. 0x1403cf130.
    void step(const Frame& frame);
    // The colour it is drawn with now; false: not at all. 0x1403cf640, without its drawing.
    bool colour(double now, int alphaNow, uint32_t& argb) const;

private:
    void blow();
    void chooseCell();
};

class TitleSpecks {
public:
    static constexpr int kCount = 550;

    // All of them anew: in 0x140385a20. `choice` is the title's own row of random numbers (+0x15f8c).
    void place(const TitleSpeck::Frame& frame, RandomGenerator& choice);
    void step(const TitleSpeck::Frame& frame);  // in 0x14038d5b0
    void fall(int frames, const MotionRules& rules);  // in 0x140388a40
    // From how strong each one is now, whatever ran. In 0x14038aaa0.
    void fadeOut(int frames, const MotionFrame& motion, const MotionRules& rules);
    // In one batch of the picture `params` shows (made ready by the caller). In 0x14038d680, 0x14038a3c0 and 0x14038a6c0.
    void draw(Canvas& canvas, DrawParams& params, double now, const MotionFrame& motion, const MotionRules& rules);

    const TitleSpeck& operator[](int i) const { return specks_[static_cast<size_t>(i)]; }

private:
    std::array<TitleSpeck, kCount> specks_;
};

}  // namespace nyan::luca
