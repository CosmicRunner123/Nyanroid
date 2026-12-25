#pragma once

namespace nyan::luca {

// Where the engine's time comes from: a clock that only goes forward, in milliseconds with fractions (the exe divides
// QueryPerformanceCounter by its frequency / 1000, Kanon.exe 0x140287a50). A test puts its own in.
class TimeSource {
public:
    virtual ~TimeSource() = default;
    virtual double milliseconds() = 0;
    virtual void sleep(int milliseconds) = 0;
};

// The system's steady clock.
class SystemTime final : public TimeSource {
public:
    double milliseconds() override;
    void sleep(int milliseconds) override;
};

// A stopwatch that is given the time (0x28 bytes in the exe; its class reads the clock itself at every use).
class Timer {
public:
    // Starts at `elapsed` milliseconds (Kanon.exe 0x14005be60).
    void restart(double now, double elapsed = 0.0) {
        start_ = now - elapsed;
        stopped_ = false;
    }
    void stop() { stopped_ = true; }
    bool stopped() const { return stopped_; }
    // A stopped one reads 0.
    double elapsed(double now) const { return stopped_ ? 0.0 : now - start_; }

private:
    double start_ = 0.0;
    bool stopped_ = true;
};

// The clock every movement and wait of the engine runs on (Kanon.exe's object 0x14170b0d0, CARTAGRA.exe 0x14189c250).
// It counts units of 1/60 s, whatever the display's rate: one frame is 1 unit at 60 Hz and half a unit at 120 Hz.
// A frame that comes late counts for the time that has passed, so movements keep their speed; one that took longer than
// 15 units counts as a single frame, and the time is dropped (loading doesn't skip over a movement).
class FrameClock {
public:
    // Kanon.exe 0x14001b100, 0x140264b60: starts at 0 with a display of 60 Hz.
    explicit FrameClock(TimeSource& time);

    // The display's rate, frames per second; 59 counts as 60, and so does anything below 1 (which the exe would divide
    // by). Kanon.exe 0x1402a75a0, CARTAGRA.exe 0x14030bff0.
    void setRefreshRate(int hertz);
    int refreshRate() const { return refreshRate_; }

    // Ends a frame. Called right after the picture has been handed to the display, which waits for its turn; while the
    // window is minimised nothing waits there, so this does (up to one frame, a millisecond at a time).
    // Kanon.exe 0x1402a7610, CARTAGRA.exe 0x14030c060.
    void step(bool minimised = false);

    // The frame being done now is long on purpose (a load, a menu that opens): the next step() counts one frame.
    // Kanon.exe 0x14170b100.
    void countNextAsOne() { nextIsOne_ = true; }

    // Units since the start; what movements and WAIT compare with (Kanon.exe 0x14170b1d8).
    double counter() const { return counter_; }
    // The units this frame counts for (0x14170b1e0), and before the rule for long frames (0x14170b1e8).
    double units() const { return units_; }
    double rawUnits() const { return rawUnits_; }
    // A frame's units and milliseconds at the display's rate (0x14170b120, 0x14170b118).
    double unitsPerFrame() const { return unitsPerFrame_; }
    double millisecondsPerFrame() const { return millisecondsPerFrame_; }
    // Real time of the frame in milliseconds since the start, without the time that was dropped (0x14170b1b0).
    double now() const { return now_; }
    // Real time between the last two frames (0x14170b1f0).
    double frameMilliseconds() const { return frameMilliseconds_; }
    // Real time since the last step() (the lap timer 0x14170b168).
    double sinceStep() const { return time_.milliseconds() - lap_; }

    TimeSource& time() const { return time_; }

private:
    double read() const { return time_.milliseconds() - start_ - dropped_; }

    TimeSource& time_;
    double start_ = 0.0;
    double lap_ = 0.0;
    int refreshRate_ = 60;
    double millisecondsPerFrame_ = 0.0;
    double unitsPerFrame_ = 1.0;
    double now_ = 0.0;
    double previous_ = 0.0;
    double dropped_ = 0.0;
    double counter_ = 0.0;
    double units_ = 0.0;
    double rawUnits_ = 0.0;
    double frameMilliseconds_ = 0.0;
    bool nextIsOne_ = false;
};

}  // namespace nyan::luca
