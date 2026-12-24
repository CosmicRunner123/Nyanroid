#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>

namespace nyan::render {

// The time each refresh of the display stands for. The host calls Session::frame once per refresh, but not at the same
// moment of each: the system wakes it a little sooner or later, by up to some milliseconds. Pacing by the call's own time
// puts that into the motion: a game frame is shown for 2 refreshes, then 4, where 3 and 3 were due, and a mix between two
// frames is a mix of the wrong moment. So the calls are taken for what they are, late looks at an even beat: the clock
// steps by whole refresh periods and follows the calls' times slowly. It never leaves the real time by more than a part
// of a refresh, so nothing runs faster or slower for it. The constants are fitted (tests/pacing_tests.cpp).
class DisplayClock {
public:
    using Time = std::chrono::steady_clock::time_point;

    void start(Time now) {
        *this = DisplayClock{};
        last_ = now;
    }
    // A refresh, drawn from `now` on: the seconds of game time since the last one.
    double advance(Time now) {
        const double raw = std::chrono::duration<double>(now - last_).count();
        last_ = now;
        ahead_ -= raw;
        measure(raw);
        // Another refresh rate (another monitor, a display that slows down when little moves): the beat is found again.
        if (locked_ && (std::abs(average(beat_) - beat_) > 0.03 * beat_ || quantile(0.5) > 1.6 * beat_)) locked_ = false;
        double step = 0;
        if (raw > 0.25) {
            // A stall (the app was away, a slow load): the real time, from here on.
            locked_ = false;
            step = -ahead_;
        } else if (!locked_) {
            step = -ahead_;
            // (Only a beat is followed: calls without one keep their own times. On a display that is refreshed whenever a
            // picture is ready, pictures that take nearly the same time look like one, and are shown by their average.)
            if (count_ == samples_.size() && steady()) {
                beat_ = average(period());
                locked_ = true;
                missed_ = 0;
            }
        } else {
            // How many refreshes went by: a call is late rather than early, so one is missed only when it is well past.
            const double behind = -ahead_;
            const double n = std::max(1.0, std::floor(behind / beat_ + 0.35));
            const double error = behind - n * beat_;
            if (std::abs(error) < 0.7 * beat_) {
                missed_ = std::max(0, missed_ - 1);
                step = n * beat_ + 0.08 * error;
                // The beat itself, from the same error. (A missed refresh's says less.)
                if (n == 1) beat_ += 0.002 * error;
            } else {
                step = behind;
                // No beat any more: it is measured again.
                if (++missed_ >= 3) locked_ = false, count_ = next_ = 0;
            }
        }
        step = std::max(step, 0.0);
        ahead_ += step;
        return step;
    }
    // The display's refresh period in seconds: the beat the clock follows, before that the median of the last calls'
    // intervals; 0 until enough were seen.
    double period() const {
        if (locked_) return beat_;
        if (count_ < 8) return 0.0;
        return quantile(0.5);
    }

private:
    void measure(double interval) {
        if (!(interval > 0.0) || interval > 0.25) return;
        samples_[next_] = interval;
        next_ = (next_ + 1) % samples_.size();
        count_ = std::min(count_ + 1, samples_.size());
    }
    double quantile(double q) const {
        std::array<double, 31> sorted = samples_;
        std::sort(sorted.begin(), sorted.begin() + static_cast<long>(count_));
        return sorted[static_cast<size_t>(q * static_cast<double>(count_ - 1) + 0.5)];
    }
    // The last calls' whole time over the refreshes in it, by a beat that is about right: each call's lateness but the
    // first's and the last's cancels out. (A call more than half a refresh late counts two, the one after it none.)
    double average(double beat) const {
        double time = 0, refreshes = 0;
        for (size_t i = 0; i < count_; ++i) {
            time += samples_[i];
            refreshes += std::round(samples_[i] / beat);
        }
        return time / refreshes;
    }
    bool steady() const {
        // Late looks at an even beat average out to it; pictures that take now one refresh and now two do not.
        const double middle = quantile(0.5);
        return quantile(0.75) - quantile(0.25) < 0.5 * middle && std::abs(average(middle) - middle) < 0.1 * middle;
    }

    Time last_{};
    double ahead_ = 0;  // the clock less the last call's time
    bool locked_ = false;
    double beat_ = 0;
    int missed_ = 0;
    std::array<double, 31> samples_{};
    size_t count_ = 0, next_ = 0;
};

// The game frames due with `behind` seconds waiting, `step` of them since the last refresh (DisplayClock::advance). On a
// display whose rate is a whole multiple of the game's, or nearly (120 Hz for 60 frames a second, 164.9 for 55), every
// frame is due `each` refreshes after the one before it, and for minutes on end within a hair of a refresh: there the
// frame keeps its beat until the time has moved a quarter of a refresh away, instead of falling now on one side and now
// on the other. `sinceFrame` counts the refreshes since the last frame was due and is kept by the caller.
inline int framesDue(double behind, double step, double framePeriod, double refreshPeriod, int& sinceFrame) {
    int due = std::max(0, static_cast<int>(behind / framePeriod));
    // (A missed refresh counts too: the frames that were due on it are owed now.)
    const int refreshes = refreshPeriod > 0 ? static_cast<int>(std::clamp(std::round(step / refreshPeriod), 1.0, 1000.0)) : 1;
    sinceFrame += refreshes;
    if (refreshPeriod > 0) {
        const int each = static_cast<int>(std::min(std::round(framePeriod / refreshPeriod), 1000.0));
        if (each >= 1 && std::abs(each * refreshPeriod / framePeriod - 1) < 0.01) {
            const double slack = 0.25 * refreshPeriod;
            const int least = std::max(0, static_cast<int>(std::floor((behind - slack) / framePeriod)));
            const int most = std::max(least, static_cast<int>(std::floor((behind + slack) / framePeriod)));
            due = std::clamp(sinceFrame / each, least, most);
            if (due > 0) sinceFrame = refreshes > 1 ? std::max(0, sinceFrame - due * each) : 0;
            return due;
        }
    }
    if (due > 0) sinceFrame = 0;
    return due;
}

}  // namespace nyan::render
