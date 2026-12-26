#pragma once

// A timeline of changes to pictures (class task::cSiglusDraw, LUNARiA.exe vtable 0x14049f068, 0x58 bytes, 0x14035cae0 to
// 0x140360bbf): things that begin after a while and take so long, each with its own easing, all by the clock and not by frames.
// LUNARiA.exe's title and its task Particle use it; the other three exes don't have it. The names of the kinds are the exe's own (it
// can write the list of its events into its log: 0x140360820, only for its developers, not here).

#include <cstdint>
#include <functional>
#include <vector>

#include "nyan/luca/image_list.hpp"

namespace nyan::luca {

struct Services;
class Image;
class SiglusParticle;

class SiglusDraw {
public:
    enum Easing { Linear = 0, SlowBegin = 1, SlowEnd = 2 };
    // `from` of an event: from what it is at its first step.
    static constexpr int kFromNow = 0x7fffffff;
    // centreX, centreY of an event: the middle of the picture's canvas.
    static constexpr int kMiddle = 0x7fffffff;

    enum Kind {
        Any = 0,      // has(), remove() ...: of any kind
        Deleted = 1,  // goes with the next step
        Call = 2,     // EVE_FUNCTION: calls a function in every step until it says false
        Open = 3,     // EVE_OPEN: opens picture `from`, then calls the function once
        // Once, from `from` to `to`; they are over then.
        DrawStart = 5, DrawEnd = 6, Close = 7, SysBlink = 8, Bright = 9, Dark = 0xa, ColorRate = 0xb, Transparent = 0xc,
        // Image::place[1] and [2]. RotateX is a turn about the y axis (Image::turn[1]) and RotateY one about x (exe).
        MoveX = 0xd, MoveX2 = 0xe, MoveY = 0xf, MoveY2 = 0x10, RotateX = 0x11, RotateY = 0x12, RotateZ = 0x13, ScaleX = 0x14, ScaleY = 0x15,
        Sepia = 0x16, Pat = 0x17,
        Parts = 0x18, Value = 0x19,  // the exe's list has no names for these two; Value changes nothing but Event::value
        // Again and again from `from`.
        LoopBright = 0x1c, LoopTransparent = 0x1d, LoopRotateX = 0x1e, LoopRotateY = 0x1f, LoopRotateZ = 0x20,
        LoopSepia = 0x21,  // does nothing (exe)
        LoopScaleX = 0x22, LoopScaleY = 0x23, LoopPat = 0x24, LoopParts = 0x25, LoopValue = 0x26,
        // To `to` and back, again and again.
        TurnBright = 0x29, TurnDark = 0x2a, TurnColorRate = 0x2b, TurnTransparent = 0x2c, TurnMoveX = 0x2d, TurnMoveX2 = 0x2e,
        TurnMoveY = 0x2f, TurnMoveY2 = 0x30, TurnRotateX = 0x31, TurnRotateY = 0x32, TurnRotateZ = 0x33, TurnScaleX = 0x34,
        TurnScaleY = 0x35, TurnSepia = 0x36, TurnPat = 0x37, TurnParts = 0x38, TurnValue = 0x39,
    };
    // Whose the event is (+0x48).
    enum Target { None = 0, Picture = 1, Particles = 2 };
    // Whether the picture is shown when the event begins and what becomes of it at the end (+0x90).
    enum Ends { Stays = 0, Shows = 1, Hides = 2, ShowsAndHides = 3, Drops = 4, ShowsAndDrops = 5, HidesAndEnds = 6 };

    // A part of a sheet and where it is put (12 bytes).
    struct Part {
        int16_t x = 0, y = 0;              // Image::place[2]
        int16_t u = 0, v = 0, w = 0, h = 0;  // Image::setSource
    };

    // One thing on it (0xa0 bytes, _SIGLUSEVENT).
    struct Event {
        std::function<bool(const Event& event, int now, bool finish)> call;  // false: it is over
        PicturePointer<Image> image;  // +0x40
        SiglusParticle* particles = nullptr;  // +0x40, too: with Particles; has to live as long as the event
        int target = None;            // +0x48
        int kind = 0;                 // +0x50
        int number = 0;               // +0x54: to tell it from others of its kind (find, moveToEnd); -1 where nobody gives one
        int from = 0, to = 0;         // +0x58
        int length = 0;               // +0x60: milliseconds
        int64_t start = 0;            // +0x68: on the timeline
        int easing = Linear;          // +0x70
        // +0x74. Rotate*, Scale*: the point. Pat: the sheet's columns and rows. ColorRate: the colour (0xbbggrr) in the first.
        int centreX = 0, centreY = 0;
        int value = 0;                // +0x7c: what it was last; 0 with the kinds that have no whole number
        const Part* parts = nullptr;  // +0x88: Parts; belongs to the caller
        int ends = Stays;             // +0x90
        // +0x4c, +0x80, +0x98: 0, read by nobody.
    };

    explicit SiglusDraw(Services& services) : services_(services) {}  // 0x14035cb20
    virtual ~SiglusDraw() = default;                                  // slot 0, 0x14035ccd0

    // ---- putting something on it

    // The end of the timeline's own adders, with `delay` from now. The event's start is counted here. 0x14035dd60.
    void add(Event event, int64_t delay);
    // Calls it in every step until it says false, from the first one on whatever `delay` says. 0x14035df10.
    void addCall(std::function<bool(const Event& event, int now, bool finish)> call, int length, int64_t delay = 0);
    // The picture is `from` strong at once. 0x14035e090.
    void addAlpha(const ImageList& list, Image& image, int from, int to, int length, int64_t delay, Easing easing);
    // From one and a half times the size to the picture's own in three seconds, about its middle: across and up.
    // 0x14035e160, 0x14035e230.
    void addShrinkX(const ImageList& list, Image& image);
    void addShrinkY(const ImageList& list, Image& image);
    // The white over the crowd goes from one strength to the other in 2000 ms; it has the first at once. 0x14035dfe0.
    void addBright(SiglusParticle& particles, int from, int to);

    // ---- the slots

    // Empty, and its time begins now. Slot 1, 0x14035cd40.
    virtual void clear();
    // Something of this kind (or Any) is on it for this target. Slot 2, 0x14035ce20.
    virtual bool has(int kind, const void* target) const;
    // Takes away what is of this kind (or Any), for this target and, if given, goes to this value; it stays as it is now.
    // Returns how many. Slots 3 and 4, 0x14035d010, 0x14035ce50.
    virtual int remove(int kind, const void* target, int to);
    virtual int remove(int kind, const void* target);
    // The same, but each is put to its end first (without `to`: only those above Open). Slots 5 and 6, 0x14035d410, 0x14035d1e0.
    virtual int finish(int kind, const void* target, int to);
    virtual int finish(int kind, const void* target);
    // All that go there and back; all calls. Slots 7 and 8, 0x14035d5e0, 0x14035d790.
    virtual int removeTurns();
    virtual int removeCalls();
    // From one target to another. Slot 9, 0x14035d940.
    virtual void retarget(int kind, const void* target, const ImageList& list, Image& image);
    virtual void retarget(int kind, const void* target, SiglusParticle& particles);
    // The first of this kind for this target; number kAnyNumber: whatever it has. A copy, an empty one if there is none; or itself, nullptr
    // if there is none, until the next change of the list. Slots 10 and 11, 0x14035d980, 0x14035dbe0.
    static constexpr int kAnyNumber = 0x7fffffff;
    virtual Event copyOf(int kind, const void* target, int number = kAnyNumber) const;
    virtual Event* find(int kind, const void* target, int number = kAnyNumber);
    // It is done first, or last, of all from now on. False: there is none. Slot 12, 0x14035dc30.
    virtual bool move(int kind, const void* target, int number, bool first);

    // Once a frame; `finish` lets everything that has an end come to it now. Slot 14, 0x14035f9e0.
    virtual void step(bool finish);

    // Its time goes on by so many milliseconds; with 0 to the next hold or bar, or the end of all that end (too short by the
    // exe's own slip: it takes frames for milliseconds then). Then a frame
    // passes: only in a task's fiber, as the next two. Slot 15, 0x140360000.
    virtual void skipTime(int64_t milliseconds);
    virtual void skipFrames(int frames);           // slot 16, 0x140360250
    virtual void setTime(int64_t milliseconds);    // slot 17, 0x140360310
    // Nothing is left; onlyOnce: nothing that has an end, or, without calls, nothing beside a call. Slot 18, 0x1403603e0.
    virtual bool finished(bool onlyOnce = false, bool withoutCalls = false) const;
    // Its time is the end of everything; the next step brings it there. Slot 19, 0x140360430.
    virtual void toEnd();
    // Waits, calling this in each frame. -1: until finished(true, true). Else at most so long, and until: 1 step() was asked to
    // finish; 2 finished(true, true); 3 finished(true, false); any other: finished(). Slot 20, 0x140360500.
    virtual void wait(int64_t milliseconds, int until, const std::function<void()>& eachFrame);
    virtual void waitFor(int kind, const void* target);  // while has(). Slot 21, 0x1403606f0
    virtual void restart();                              // the time is 0. Slot 22, 0x140360760
    virtual int64_t time() const { return frames_ * 1000 / 60; }  // milliseconds. Slot 23, 0x14035cae0
    // Finishing stops at this time, and not again before so many milliseconds are over. Slot 24, 0x14035cb10.
    virtual void setHold(int64_t at, int length) { holdLength_ = length, holdAt_ = at; }
    // True: a hold is still to come. Else sets one, of 100 ms. Slot 25, 0x1403607c0.
    virtual bool holdAt(int64_t at);

    // ---- set by the owner; clear() puts them back
    int64_t barredUntil = -1;  // +0x40: step() doesn't finish before this time; -1 = none. With both and this one later: between them
    int64_t barredFrom = -1;   // +0x48: nor from this time on
    bool stopped = false;      // +0x52: step() does nothing

    // How far a change is, whole numbers. 0x1402f2560.
    static int between(int now, int begin, int end, int from, int to, int easing);
    // Its size in thousandths about a point, at once; kMiddle: about the middle of its canvas. 0x1402e2640, 0x1402e2400, 0x1402e2520.
    static void scaleX(Image& image, int thousandths, int centreX, int centreY);
    static void scaleY(Image& image, int thousandths, int centreX, int centreY);
    static void scaleBoth(Image& image, int thousandths);  // about the middle of its canvas

protected:
    // What the event does at this time. Slot 13, 0x14035e300.
    virtual void apply(Event& event, int64_t now);

private:
    static bool isFor(const Event& event, int kind, const void* target);
    static void applyToParticles(Event& event, int t);
    static void applyToImage(Event& event, Image& image, int t);
    void end(size_t index);
    void setSince();  // so that the clock agrees with frames_
    int removeIf(const std::function<bool(const Event&)>& test, bool atEnd);

    Services& services_;
    std::vector<Event> events_;  // +0x08
    double since_ = 0.0;         // +0x20: the clock, in milliseconds
    int64_t frames_ = 0;         // +0x28: 60ths of a second since then
    int64_t holdAt_ = -1;        // +0x30
    int64_t holdLength_ = 0;     // +0x38
    bool held_ = false;          // +0x50: a finishing step has stopped at the hold
    bool finishAsked_ = false;   // +0x51
};

}  // namespace nyan::luca
