#pragma once

// One of the questions the message window, the script and the sounds ask about skipping: does the player want to go on now?
// The marks it looks at belong to the message window and the script; whoever asks fills them in.

#include "nyan/luca/image_motion.hpp"

namespace nyan::luca {

// The addresses are Kanon.exe's.
struct GoOnMoment {
    bool forbidden = false;     // variable 26013 of the main script context isn't 0
    bool finishNow = false;     // 0x140583b14: the message is to be finished whatever forbids it
    bool windowHidden = false;  // 0x140593b2c isn't 0
    // The script task, and whether it has something on: Task::startedWithParents() of Script; the context's mark at +0x2c
    // or startedWithParents() of ClearSave; Task::hasFocus() of Script.
    bool scriptStarted = false;
    bool scriptShows = false;
    bool scriptHasFocus = false;
    bool scriptWaits = false;  // 0x1414dffe8 isn't 0: for time or a sound
    bool windowWaits = false;  // 0x14111977c isn't 0: a wait of the message window runs
    // Something counts from 0 up to its end (0x141159610, 0x141159638 set, 0 <= 0x141159628 < 0x141159624): only the action
    // NextWholeMessage goes on then.
    bool countRuns = false;
    bool nextWholeMessage = false;  // Keys::isPressed(Action::NextWholeMessage)
    bool goOn = false;              // Keys::isPressed(Action::GoOn)
    bool tapped = false;            // Pointers::tapped(0)
    bool ctrlPressed = false;       // Keys::isPressed(bit(Key::Ctrl))
    bool ctrlIsOff = false;         // 0x141075710 or 0x141075711 isn't 0: Ctrl means something else now
    bool lineMaySkip = false;       // 0x140583aaf
    int swipe = 0;                  // 0x140593b34: 0 = the finger doesn't skip or rewind
    float skipAmount = 0.0f;        // 0x140f5e7f8: how far it went
};

struct GoOnAnswer {
    bool goesOn = false;
    // A key, a tap or a swipe did it, not Ctrl alone: the message window's mark 0x140593b38 goes from 1 to 2.
    bool decided = false;
};

// Kanon.exe 0x140094cc0, CARTAGRA.exe 0x1400ecc20, LUNARiA.exe 0x1400948e0, AIR.exe 0x140094fa0.
GoOnAnswer asksToGoOn(const GoOnMoment& moment);

// The sign that waits for the player at the end of a message goes away: at once full, it stands for 4 frames and fades in 4.
// Nothing happens to one that isn't there or still waits before it appears. Kanon.exe 0x140095ce0 (its fader is
// 0x140522230), LUNARiA.exe 0x140095a70, AIR.exe 0x140096360, CARTAGRA.exe 0x1400ede60.
void fadeWaitingSign(Fader<int>& sign, const MotionRules& rules);

}  // namespace nyan::luca
