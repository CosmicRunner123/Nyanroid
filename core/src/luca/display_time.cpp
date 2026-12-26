#include "nyan/luca/display_time.hpp"

#include <algorithm>
#include <cmath>

namespace nyan::luca {

namespace {

// fitted: none of this is in the exe; the numbers only have to be large enough for the unrest of a thread's wake-ups and
// small enough that a frame is never taken for the next one.
constexpr double kFollow = 0.1;        // how much of a difference to the display's beat is taken over in one frame
constexpr double kOffBeat = 0.35;      // of a display frame: further off than that, the beat begins anew
constexpr double kTooEarly = 3.0;      // ms: an earlier frame can't have been let go by the display
constexpr double kWakeBefore = 2.0;    // ms: early enough for the display to hold the frame up itself

}  // namespace

void DisplayTime::setRefreshRate(double hertz) {
    if (!(hertz >= 1.0)) hertz = 60.0;
    period_ = 1000.0 / hertz;
}

double DisplayTime::milliseconds() {
    if (paused_) return last_;
    last_ = std::max(last_, read());
    return last_;
}

void DisplayTime::sleep(int milliseconds) {
    if (!madeUp_) return real_.sleep(milliseconds);
    place_ += milliseconds;
    if (onMadeUpSleep) onMadeUpSleep(milliseconds);
}

void DisplayTime::frameBegins() {
    if (paused_) resume();
    if (!running_) {
        beat_ = left_ = milliseconds();
        running_ = true;
        return;
    }
    // The picture of the last frame goes to the display at the first beat after the frame was done.
    const double first = std::max(1.0, std::ceil((left_ - beat_) / period_));
    double now = read();
    double due = beat_ + first * period_;
    if (madeUp_) {
        place_ = beat_ = due;
        last_ = std::max(last_, due);
        return;
    }
    if (now < due - kTooEarly) {
        const double wait = due - kWakeBefore - now;
        // Whole milliseconds, as sleep() takes them; the rest is within what is put right below.
        if (wait >= 1.0) real_.sleep(static_cast<int>(wait));
        now = read();
    }
    due = beat_ + std::max(first, std::round((now - beat_) / period_)) * period_;
    const double off = now - due;
    beat_ = std::fabs(off) <= period_ * kOffBeat ? due + off * kFollow : now;
    offset_ += beat_ - now;
    // The clock may have been read a little later than the beat it is put on.
    last_ = std::max(last_, beat_);
}

void DisplayTime::frameLeaves() { left_ = std::max(beat_, read()); }

void DisplayTime::pause() {
    if (paused_) return;
    place_ = milliseconds();
    paused_ = true;
}

void DisplayTime::dropGap() {
    if (paused_ || madeUp_ || !running_) return;
    offset_ = std::max(left_, last_) - real_.milliseconds();
    running_ = false;
}

void DisplayTime::resume() {
    if (!paused_) return;
    paused_ = false;
    if (!madeUp_) offset_ = place_ - real_.milliseconds();
    running_ = false;
}

void DisplayTime::setMadeUp(bool on) {
    if (on == madeUp_) return;
    place_ = milliseconds();
    madeUp_ = on;
    if (!on) offset_ = place_ - real_.milliseconds();
    running_ = false;
}

}  // namespace nyan::luca
