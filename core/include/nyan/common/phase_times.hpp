#pragma once

#include <cstdint>

namespace nyan {

// Where a game's frames spend the main thread's time, for measuring. Off unless NYAN_TIMES=<n> is set
// in the environment (Android: `adb shell setprop debug.nyan.times <n>` before the app starts): then,
// every n frames drawn, a line on stderr (Android: the log, tag "nyanroid") gives each phase's mean
// CPU time a frame, the whole frame's mean and worst, the worst frame's phases, and the longest any
// frame took by the clock (with its waits for other threads). A phase inside
// another counts for itself alone, so the phases add up to the frame. Other threads are not counted.
class PhaseTimes {
public:
    enum Phase { Step, Emote, Load, Look, Draw, Pose, Picture, Count };

    static bool on();
    static void frameDone(uint64_t frame);  // a picture was drawn: the frame's phases are complete

    class Scope {
    public:
        explicit Scope(Phase p);
        ~Scope();
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        int outer_ = -1;  // the phase this one stands in; -2: not measured
    };
};

}  // namespace nyan
