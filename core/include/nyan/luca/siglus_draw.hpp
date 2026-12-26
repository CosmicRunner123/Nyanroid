#pragma once

// A timeline of changes to pictures (class task::cSiglusDraw, LUNARiA.exe vtable 0x14049f068, 0x14035cb20 to 0x140360fff): things
// that begin after a while and take so long, each with its own easing, all by the clock and not by frames. LUNARiA.exe's title and
// some of its scenes use it; the other three exes don't have it.
//
// TODO: only what the title asks for is here: calls (2), alpha (0xc) and size (0x14, 0x15) of pictures. The scenes (its owner at
// LUNARiA.exe 0x1403686c0) need the other kinds of 0x14035e300 and slots 2 to 12, 15 to 26.

#include <cstdint>
#include <functional>
#include <vector>

#include "nyan/luca/image_list.hpp"

namespace nyan::luca {

struct Services;
class Image;

class SiglusDraw {
public:
    enum Easing { Linear = 0, SlowBegin = 1, SlowEnd = 2 };

    // One thing on it (0xa0 bytes, _SIGLUSEVENT).
    struct Event {
        std::function<bool(const Event& event, int now, bool finish)> call;  // false: it is over
        PicturePointer<Image> image;  // +0x40
        int kind = 0;                 // +0x50
        int from = 0, to = 0;         // +0x58
        int length = 0;               // +0x60: milliseconds
        int64_t start = 0;            // +0x68: on the timeline
        int easing = Linear;          // +0x70
        int centreX = 0, centreY = 0;  // +0x74
    };

    explicit SiglusDraw(Services& services) : services_(services) {}

    // Empty, and its time begins now. 0x14035cd40.
    void clear();
    // Calls it in every step until it says false, from the first one on whatever `delay` says. 0x14035df10.
    void addCall(std::function<bool(const Event& event, int now, bool finish)> call, int length, int64_t delay = 0);
    // The picture is `from` strong at once. 0x14035e090.
    void addAlpha(const ImageList& list, Image& image, int from, int to, int length, int64_t delay, Easing easing);
    // From one and a half times the size to the picture's own in three seconds, about its middle: across and up.
    // 0x14035e160, 0x14035e230.
    void addShrinkX(const ImageList& list, Image& image);
    void addShrinkY(const ImageList& list, Image& image);

    // Once a frame; `finish` lets everything that has an end come to it now. 0x14035f9e0.
    void step(bool finish);
    // Nothing is left. 0x1403603e0 with 0, 1.
    bool finished() const { return events_.empty(); }

    // How far a change is, whole numbers. 0x1402f2560.
    static int between(int now, int begin, int end, int from, int to, int easing);
    // Its size in thousandths about a point, at once. 0x1402e2640, 0x1402e2400, 0x1402e2520.
    static void scaleX(Image& image, int thousandths, int centreX, int centreY);
    static void scaleY(Image& image, int thousandths, int centreX, int centreY);
    static void scaleBoth(Image& image, int thousandths);  // about the middle of its canvas

private:
    enum Kind { Call = 2, Alpha = 0xc, ScaleX = 0x14, ScaleY = 0x15 };

    void add(Event event, int64_t delay);
    static void apply(const Event& event, int64_t now);
    int64_t now() const { return frames_ * 1000 / 60; }

    Services& services_;
    std::vector<Event> events_;  // +0x08
    double since_ = 0.0;         // +0x20: FrameClock::now()
    int64_t frames_ = 0;         // +0x28: 60ths of a second since then
};

}  // namespace nyan::luca
