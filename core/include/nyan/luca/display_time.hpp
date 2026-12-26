#pragma once

#include <functional>

#include "nyan/luca/frame_clock.hpp"

namespace nyan::luca {

// The engine's time for a program that is asked for one picture after another by its display (an app's view, a window that
// swaps its buffers) instead of waiting in a Present of its own.
//
// The exe's Present comes back at a vertical blank, so its frames are a whole number of display frames long, to a tenth of
// a millisecond, and FrameClock counts on that. The moments at which an app is asked are not that even, and when it leaves
// out a display frame (a movie of 30 pictures) it may be asked again at once, because its last picture has a free buffer to
// go to. So the times at which frames begin are put on the display's beat here, and a frame that comes too early waits for
// its turn. Between two of them the time runs like any other clock.
//
// It can also stand still (the app is in the background), or be made up, for runs that don't go by real time: then every
// frame takes exactly one frame of the display, and sleep() moves the time instead of waiting.
class DisplayTime final : public TimeSource {
public:
    explicit DisplayTime(TimeSource& real) : real_(real) {}

    // Of the display, as exactly as it is known. 60 until somebody says so.
    void setRefreshRate(double hertz);
    double refreshRate() const { return 1000.0 / period_; }

    // A frame begins: the display has taken the picture of the last one. Waits if that can't be true yet.
    void frameBegins();
    // The frame's picture is on its way to the display.
    void frameLeaves();

    void pause();
    void resume();
    bool paused() const { return paused_; }
    // Nothing has run since the last frameLeaves(), and nobody said pause() then: that time didn't pass.
    void dropGap();

    void setMadeUp(bool on);
    bool madeUp() const { return madeUp_; }

    double milliseconds() override;
    void sleep(int milliseconds) override;
    // While the time is made up, somebody who sleeps in the middle of a frame waits for something else that has to go on.
    std::function<void(int milliseconds)> onMadeUpSleep;

private:
    double read() const { return madeUp_ ? place_ : real_.milliseconds() + offset_; }

    TimeSource& real_;
    double period_ = 1000.0 / 60.0;
    double offset_ = 0.0;   // on the real clock
    double place_ = 0.0;    // paused or made up: where the time stands
    double last_ = 0.0;     // what was given out last; it never goes back
    double beat_ = 0.0;     // when the last frame began
    double left_ = 0.0;     // when it was done
    bool running_ = false;  // beat_ and left_ are those of the frame before
    bool paused_ = false;
    bool madeUp_ = false;
};

}  // namespace nyan::luca
