#include "nyan/luca/frame_clock.hpp"

#include <chrono>
#include <cmath>
#include <thread>

namespace nyan::luca {

namespace {

// Units per second (Kanon.exe 0x14170b104, written at 0x140264b60).
constexpr int kUnitsPerSecond = 60;
// Milliseconds in a unit: 16.666666 as a float, widened (Kanon.exe 0x1404a5558).
constexpr double kMillisecondsPerUnit = static_cast<double>(16.666666f);

}  // namespace

double SystemTime::milliseconds() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

void SystemTime::sleep(int milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }

FrameClock::FrameClock(TimeSource& time, Steps steps) : time_(time), steps_(steps) {
    start_ = lap_ = time_.milliseconds();
    setRefreshRate(kUnitsPerSecond);
}

void FrameClock::setRefreshRate(int hertz) {
    if ((hertz == 59 && steps_ == Steps::Parts) || hertz < 1) hertz = 60;
    refreshRate_ = hertz;
    millisecondsPerFrame_ = static_cast<double>(1000.0f / static_cast<float>(hertz));
    unitsPerFrame_ = steps_ == Steps::Whole ? 1.0 : static_cast<double>(kUnitsPerSecond) / static_cast<double>(hertz);
}

// In LITBUS_WIN32.exe 0x507970, 0x50852d to 0x5088d0. Here 0 milliseconds are the clock's start, as in the exe.
void FrameClock::stepWhole(bool minimised) {
    const float period = 1000.0f / static_cast<float>(refreshRate_);
    const int64_t before = whole_;
    const auto look = [this] { whole_ = static_cast<int64_t>(read()); };
    look();
    if (minimised) {
        while (static_cast<float>(whole_ - before) < period) {
            time_.sleep(1);
            look();
        }
    }
    now_ = static_cast<double>(whole_);
    lap_ = time_.milliseconds();

    if (whole_ < lastFrame_ || lastFrame_ == 0) lastFrame_ = static_cast<int64_t>(static_cast<float>(whole_) - period);
    frameMilliseconds_ = static_cast<double>(whole_ - lastFrame_);
    frames_ += static_cast<int>(static_cast<double>(static_cast<float>(whole_ - lastFrame_) / period) + 0.5);
    lastFrame_ = whole_;
    const double each = static_cast<double>(refreshRate_) / 60.0;
    if (nextUpdate_ == 0.0) nextUpdate_ = each;
    const bool atOnce = nextIsDue_;
    nextIsDue_ = false;
    if (atOnce) {
        nextUpdate_ = 0.0;
        frames_ = 0;
    }
    due_ = refreshRate_ == 60 || static_cast<int>(nextUpdate_) <= frames_ || atOnce;
    if (!due_) return;

    nextUpdate_ += each;
    if (const int whole = static_cast<int>(nextUpdate_); whole < frames_) {
        frames_ -= whole;
        nextUpdate_ -= static_cast<double>(whole);
    }
    // The step is measured from the last frame, whether that one moved things on or not (exe).
    const int64_t from = whole_ < before || before == 0 ? static_cast<int64_t>(static_cast<float>(whole_) - 16.666666f) : before;
    int units = static_cast<int>(static_cast<float>(whole_ - from) / 16.666666f + 0.75f);
    if (nextIsOne_) {
        nextIsOne_ = false;
        units = 1;
    }
    if (units == 0) units = 1;
    units_ = rawUnits_ = static_cast<double>(units);
    counter_ += units_;
}

void FrameClock::step(bool minimised) {
    if (steps_ == Steps::Whole) return stepWhole(minimised);
    previous_ = now_;
    now_ = read();
    while (minimised && now_ - previous_ < millisecondsPerFrame_) {
        time_.sleep(1);
        now_ = read();
    }
    if (previous_ > now_ || previous_ == 0.0) previous_ = now_ - millisecondsPerFrame_;
    double from = previous_;
    frameMilliseconds_ = now_ - from;
    double units = frameMilliseconds_ / kMillisecondsPerUnit;
    // Within 1 % of a frame: whole frames.
    if (std::fabs(frameMilliseconds_ - millisecondsPerFrame_) < millisecondsPerFrame_ * 0.01) {
        units = std::ceil(units / unitsPerFrame_ - 0.15) * unitsPerFrame_;
    }
    rawUnits_ = units;
    if (nextIsOne_) {
        rawUnits_ = units = unitsPerFrame_;
        nextIsOne_ = false;
        from = previous_ = 0.0;
    }
    units_ = units;
    if (units > 15.0) {
        dropped_ += (now_ - from) - kMillisecondsPerUnit;
        now_ = kMillisecondsPerUnit + from;
        units_ = units = unitsPerFrame_;
    }
    if (units == 0.0) units_ = units = unitsPerFrame_;
    counter_ += units;
    // After (nearly) a frame or more the counter goes to a whole number of frames.
    if (unitsPerFrame_ - units < 0.05) counter_ = std::round(counter_ / unitsPerFrame_) * unitsPerFrame_;
    lap_ = time_.milliseconds();
}

}  // namespace nyan::luca
