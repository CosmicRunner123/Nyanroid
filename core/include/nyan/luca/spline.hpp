#pragma once

#include <cstdint>
#include <vector>

#include "nyan/luca/image_motion.hpp"

namespace nyan::luca {

// SPLINE: a picture (or a layer) goes along a curve through given places. No script of the games uses it, but the
// command is there (screen.md chapter 18).

// One entry of a list of SPLINE_SET, as the script has it. The list ends with an entry of 0 frames.
struct SplineEntry {
    int16_t frames = 0;
    int16_t x = 0, y = 0;  // script pixels
};

// The path (+0x5d0 of a picture or layer, 0x48 bytes).
class SplinePath {
public:
    enum State { Ended = -1, Off = 0, Once = 1, Again = 2 };

    // One place of the path with the curve that leads there from the one before (0x34 bytes).
    struct Key {
        int32_t time = 0;
        float x = 0.0f, y = 0.0f;
        float ax = 0.0f, bx = 0.0f, cx = 0.0f, dx = 0.0f;  // +0x10
        float ay = 0.0f, by = 0.0f, cy = 0.0f, dy = 0.0f;  // +0x24
    };

    // What the exe converts the entries with: the screen's size and the script's (variables 30001 and 30002).
    struct Scale {
        int width = 1280, height = 720;
        int scriptWidth = 1280, scriptHeight = 720;
    };

    // No path; it stands at x, y. Kanon.exe 0x140159570, CARTAGRA.exe 0x1401b62c0.
    void reset(float atX = 0.0f, float atY = 0.0f);
    // Takes a list and starts. loop 0: once, from startX, startY; above 0: again and again, the places as they are;
    // below 0: again and again, moved by the list's last place in script pixels (exe).
    // Kanon.exe 0x140123a20, CARTAGRA.exe 0x14017f600.
    void set(const std::vector<SplineEntry>& list, int loop, float startX, float startY, const Scale& scale);
    // One frame. False: there is none. When a path that runs once is over, x and y are its end and the state is Ended.
    // Kanon.exe 0x140159fa0, CARTAGRA.exe 0x1401b6bd0.
    bool step(const MotionFrame& frame);

    int state = Off;            // +0x00
    // +0x04: the number of the list it was set from (Kanon.exe 0x140123a20 writes it; reset() leaves it). Script::showPictureRest()
    // asks whether a record's path runs already.
    int list = 0;
    float x = 0.0f, y = 0.0f;   // +0x08: where it is now
    const std::vector<Key>& keys() const { return keys_; }

private:
    void add(int time, float px, float py);
    void startOnce();   // Kanon.exe 0x140159700, CARTAGRA.exe 0x1401b6410
    void startAgain();  // Kanon.exe 0x140159ad0, CARTAGRA.exe 0x1401b67a0
    void curve(size_t before, size_t from, size_t to, size_t after);
    void begin();

    float elapsed_ = 0.0f;               // +0x18
    float next_ = 0.0f;                  // +0x1c: when the present segment ends
    float start_ = 0.0f;                 // +0x20: and when it began
    float total_ = 0.0f;                 // +0x24
    int segment_ = 0;                    // +0x28
    float endX_ = 0.0f, endY_ = 0.0f;    // +0x2c
    bool sameY_ = true, sameX_ = true;   // +0x34, +0x35: every place has the start's y, x
    std::vector<Key> keys_;              // +0x38
};

}  // namespace nyan::luca
