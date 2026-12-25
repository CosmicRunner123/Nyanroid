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

FrameClock::FrameClock(TimeSource& time) : time_(time) {
    start_ = lap_ = time_.milliseconds();
    setRefreshRate(kUnitsPerSecond);
}

void FrameClock::setRefreshRate(int hertz) {
    if (hertz == 59 || hertz < 1) hertz = 60;
    refreshRate_ = hertz;
    millisecondsPerFrame_ = static_cast<double>(1000.0f / static_cast<float>(hertz));
    unitsPerFrame_ = static_cast<double>(kUnitsPerSecond) / static_cast<double>(hertz);
}

void FrameClock::step(bool minimised) {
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
