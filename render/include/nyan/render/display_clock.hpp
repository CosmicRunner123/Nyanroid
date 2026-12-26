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
//
// Where the host knows the refresh each picture will be shown at (PresentPlan), nothing is guessed: show() steps by
// exactly the time between them.
class DisplayClock {
public:
    using Time = std::chrono::steady_clock::time_point;

    void start(Time now) {
        const bool remembers = remembers_;
        *this = DisplayClock{};
        remembers_ = remembers;
        last_ = now;
    }
    // Whether the display's period is kept through missed refreshes and may be told (smooth motion). Without it the clock
    // goes by the calls alone, exactly as it did up to 0.4.1.
    void remember(bool on) {
        if (on == remembers_) return;
        remembers_ = on;
        if (planned_) planned_ = locked_ = false, count_ = next_ = 0;
        display_ = known_ = slowFor_ = 0;
    }
    // The display's period in seconds as the system states it (0: not known). It is only when the calls come steadily at
    // another rate that they are believed instead.
    void setKnownPeriod(double period) {
        if (!remembers_ || std::abs(period - known_) <= 0.001 * known_) return;
        known_ = period;
        display_ = period;
        locked_ = false;
        count_ = next_ = 0;
        slowFor_ = 0;
    }
    // A picture begun at `now` that will be on the display at `shown`, on a display of this period: the seconds of game
    // time since the last one.
    double show(Time now, Time shown, double period) {
        // (The first one's distance to the calls before it is not motion: it steps by the calls.)
        const double step = planned_ ? std::chrono::duration<double>(shown - shown_).count() : advance(now);
        planned_ = true;
        last_ = now;
        shown_ = shown;
        display_ = period;
        ahead_ = 0;
        return std::max(step, 0.0);
    }
    // A refresh, drawn from `now` on: the seconds of game time since the last one.
    double advance(Time now) {
        if (planned_) {
            // No longer told: the calls are measured from here on.
            planned_ = locked_ = false;
            count_ = next_ = 0;
            slowFor_ = 0;
        }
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
            // A beat lost to a few late pictures is taken up again as soon as the calls keep to it.
            if (remembers_ && fits(display_)) {
                beat_ = display_;
                locked_ = true;
                missed_ = 0;
            }
            // (Only a beat is followed: calls without one keep their own times. On a display that is refreshed whenever a
            // picture is ready, pictures that take nearly the same time look like one, and are shown by their average.)
            else if (count_ == samples_.size() && steady()) {
                beat_ = average(quantile(0.5));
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
        believe(raw);
        step = std::max(step, 0.0);
        ahead_ += step;
        return step;
    }
    // The display's refresh period in seconds: what show() was told; else the beat the clock follows, or the last one
    // while there is none (pictures that miss refreshes do not change the display); before the first, the median of the
    // last calls' intervals, 0 until enough were seen.
    double period() const {
        if (planned_) return display_;
        if (locked_ && (display_ == 0 || std::abs(beat_ - display_) < 0.03 * display_)) return beat_;
        if (display_ > 0) return display_;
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
    // The display's period from the beat. Calls that come faster than it, or at it, show the display's own. Slower ones
    // are pictures that miss refreshes, or a display that slowed down: at a multiple of the period it makes no difference
    // (framesDue counts the refreshes), at another rate it is the display's once it has lasted.
    void believe(double raw) {
        if (!remembers_ || !locked_) return;
        const double times = display_ > 0 ? beat_ / display_ : 1;
        if (times < 1.03) {
            // (A stated period is kept while the calls agree with it.)
            if (known_ == 0 || times < 0.97) display_ = beat_;
            slowFor_ = 0;
        } else if (std::abs(times - std::round(times)) < 0.03 * times && std::round(times) >= 2) {
            slowFor_ = 0;
        } else if ((slowFor_ += raw) > 2) {
            display_ = beat_;
            slowFor_ = 0;
        }
    }
    // Whether the last calls keep to a beat of `p`, most of them one refresh after the one before.
    bool fits(double p) const {
        constexpr size_t kCalls = 8;
        if (!(p > 0) || count_ < kCalls) return false;
        double time = 0, refreshes = 0;
        size_t single = 0;
        for (size_t i = 0; i < kCalls; ++i) {
            const double s = samples_[(next_ + samples_.size() - 1 - i) % samples_.size()];
            const double n = std::round(s / p);
            time += s;
            refreshes += n;
            single += n == 1;
        }
        return single >= 5 && std::abs(time - refreshes * p) < 0.04 * time;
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
        return refreshes > 0 ? time / refreshes : time;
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
    double display_ = 0;  // the display's period, kept while no beat is followed
    double known_ = 0;    // as the system states it
    double slowFor_ = 0;  // seconds of calls at a slower rate than it
    bool planned_ = false;
    bool remembers_ = true;
    Time shown_{};        // the last picture's time on the display (show)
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
