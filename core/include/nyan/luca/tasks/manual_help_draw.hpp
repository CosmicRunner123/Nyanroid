#pragma once

// What the help pages of the options (class task::cManualHelp) draw differently in each exe. The class itself is in
// manual_help.hpp, which includes this; the functions that read these are in manual_help_draw.cpp.

#include <cstdint>

namespace nyan::luca {

enum class LucaGame;  // exe_image.hpp

// The defaults are Kanon.exe's; AIR.exe has the same.
struct ManualHelpDrawRules {
    // Going past the first or the last item with a key hides the mouse cursor (Kanon.exe 0x14002d330, CARTAGRA.exe
    // 0x1400387a0, AIR.exe 0x14002e660; not in LUNARiA.exe 0x14002f200).
    bool wrapHidesMouse = true;
    // After a list a dark band is drawn where the row of hints stands (CARTAGRA.exe 0x140038450; the others' function is
    // empty).
    bool bandBehindHints = false;
    uint32_t band = 0x80000000;
    // The row of marks that shows which page it is (Kanon.exe 0x140300990, CARTAGRA.exe 0x140362c20, LUNARiA.exe
    // 0x1402fd7b0, AIR.exe 0x1402ff8d0).
    int marksDown = 8;                       // the whole row stands so much lower
    uint32_t marksTrack = 0x50fa9100;        // the box behind all marks
    uint32_t marksThumb = 0xfffa9100;        // the box of the page that is shown
    uint32_t marksNumberShown = 0xffffffff;  // its number
    uint32_t marksNumber = 0xffff5f00;       // the other numbers
    // The box of the page that is shown is drawn a second time when its number is (LUNARiA.exe).
    bool marksThumbTwice = false;
    // A faint ring around the box behind all, and only every tenth number a little smaller. planetarian_SnowGlobe.exe 0x14030cd40.
    bool marksRing = false;
};
// For LOOPERS.exe and SummerPocketsRB.exe the colours and places of the marks are guesses, said there.
ManualHelpDrawRules manualHelpDrawRulesFor(LucaGame game);

}  // namespace nyan::luca
