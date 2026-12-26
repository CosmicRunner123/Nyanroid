#pragma once

// The boot screens' own state (screen_boot.cpp; step 6, the boot agent's): the boot logos (state 0, then 0x2b; Hiver
// 0x2c / 0x2d), the title (1), the exit menu (0xd), the quick load (0x1c), the quit dialog (Registry::quitDialog)
// and the title restore (screens.hpp returnToTitle). Private notes innocentgrey-trace/screen-boot-title.md, vm.md
// 2.6 and 4.4. Owned by that file; Game holds one (Game::boot).

#include <array>
#include <cstdint>
#include <optional>

#include "nyan/ig/state_scene.hpp"
#include "nyan/ig/late.hpp"

namespace nyan::ig {

// A rectangle as SetRect stores it (left, top, right, bottom); PtInRect takes left/top in, right/bottom out.
struct BootRect {
    int32_t left = 0, top = 0, right = 0, bottom = 0;
};

// The boot logos (state 0: Hiver DAT_10b2b4bc, sp DAT_104a717c, se DAT_10a42620, sa DAT_10a436c4) and the older
// games' second sequence (state 0x2b: sp DAT_104a7180, se DAT_10a42624, sa DAT_10a436c8); both 0x10 bytes.
struct BootLogos {
    bool exists = false;
    uint8_t sub = 0;       // +0
    int8_t index = 1;      // +1: the picture, which is also its overlay slot
    int32_t progress = 0;  // +4
    uint32_t t = 0;        // +8
};

// Hiver's "ge" sequence (state 0x2c, DAT_10b2b4c0, 0x14 bytes) and "gf" sequence (state 0x2d, DAT_10b2b4c4, 0x10
// bytes). The two objects order their bytes differently; the meanings are the same.
struct BootSequence {
    bool exists = false;
    uint8_t sub = 0;       // 0x2c +0, 0x2d +0
    uint8_t phase = 0;     // +1, +1
    uint8_t seStep = 0;    // +2, +2: the wait for the voice
    uint8_t part = 0;      // 0x2c +3: 0 pictures 2..7 into slot 1, 1 pictures 7..13 into slot 2
    int8_t index = 1;      // 0x2c +4, 0x2d +3
    int32_t progress = 0;  // 0x2c +8, 0x2d +4
    uint32_t t = 0;        // 0x2c +0xc, 0x2d +8
};

// The title (state 1: Hiver DAT_10b2b50c 0x1ac bytes, sa DAT_10a43710, se DAT_10a4266c 0x194, sp DAT_104a71c8
// 0x1dc). Hiver offsets; screen-boot-title.md 5.2 has the others.
struct TitleScreen {
    bool exists = false;
    uint8_t sub = 0;                       // +0
    uint8_t phase = 0;                     // +1
    uint32_t t = 0;                        // +4
    int8_t count = 0;                      // +0x10 (sp: always 5)
    int32_t hover = 0;                     // +0x14 (sp +0x10): 1-based, 0 none
    int32_t progress = 0;                  // +0x1c (sp +0x18)
    uint8_t gallery = 0;                   // +0x24 (sp +0x20): GALLERY enabled
    int32_t flash = 0;                     // +0x88 (sp +0x74)
    int32_t hoverAlpha = 0;                // +0x8c (sp +0x78)
    std::array<int32_t, 6> itemAlpha{};    // +0x90 (sp +0x7c)
    std::array<uint8_t, 5> introStarted{}; // +0xe4 (se +0xd8, sp +0xb8)
    std::array<uint32_t, 5> introTime{};   // +0xec (se +0xdc, sp +0xbc)
    uint8_t menuVisible = 1;               // +0x114 (se +0xfc, sp +0xdc): the right click toggles it
    int32_t sheetAlpha = 0;                // +0x118 (se +0x100, sp +0xe0)
    std::array<BootRect, 6> rects{};       // +0x11c (se +0x104, sp +0xe4)
    int32_t sheetX = 0x500;                // +0x190 (se +0x178, sp +0x1c0)
    std::optional<float> sheetAt;          // (Nyanroid's: sheetX before its rounding while it slides, for smooth motion)
    Layer parts;                           // +0x194 (se +0x17c, sp +0x1c4)
    Layer sheet;                           // +0x198 (se +0x180, sp +0x1c8)
    Layer flower;                          // +0x19c (se +0x184, sp +0x1cc): loaded, never drawn
};

// The exit menu (state 0xd: Hiver DAT_10b2b498, sp DAT_104a7150, se DAT_10a425fc, sa DAT_10a436a0; 0x9c bytes).
struct ExitMenu {
    bool exists = false;
    uint8_t sub = 0;                  // +0
    uint8_t phase = 0;                // +1
    uint8_t glideReturn = 0;          // +2: the sub-state after the cursor glide
    uint32_t t = 0;                   // +4
    int32_t targetX = 0, targetY = 0; // +0xc / +0x10
    int32_t startX = 0, startY = 0;   // +0x14 / +0x18
    int32_t choice = 0;               // +0x1c: 1 to the title, 2 quit, 3 cancel
    int32_t previous = 0;             // +0x20: only ever 0
    int32_t confirm = 0;              // +0x24: 1 yes, 2 no
    int32_t previousConfirm = 0;      // +0x28: only ever 0
    int32_t progress = 0;             // +0x30
    int32_t boxOffset = 0;            // +0x34: 0x40 while a box opens
    int32_t boxAlpha = 0;             // +0x38
    int32_t confirmAlpha = 0;         // +0x3c
    std::array<BootRect, 3> rects{};  // +0x40 / +0x50 / +0x60
    std::array<BootRect, 2> yesNo{};  // +0x70 / +0x80
    Layer buttons;                    // +0x90
    Layer box;                        // +0x94
    Layer confirmBox;                 // +0x98
    // Nyanroid's (no DLL byte): the host's Return to Title (host.hpp) picks the first item, "Return to Title", at
    // the menu's first pointer frame, as a click on it would; the confirm box then asks the player.
    bool hostPick = false;
};

// The quit dialog (OnExit; vm.md 2.6): Hiver's globals 0x10b2b4a2 (sub-state), 0x1008ba8c / 0x1008ba8d (previous and
// chosen button), 0x10b2b4b0 (alpha), 0x10b2b4b4 (start), the rectangles 0x1008bdd8 / 0x1008bde8, the layers
// 0x10b2b4a8 / 0x10b2b4ac and the glide's time I+0x2600 (sp I+0x275c, se +0x25dc, sa +0x25fc). The glide's target
// and start are MiscState::glideTarget / glideStart (I+0x25f0..0x25fc), which the search's dialog and Printemps' and
// Ete's quick load share.
struct QuitDialog {
    uint8_t sub = 0;
    uint8_t previous = 0;
    uint8_t chosen = 0;
    int32_t alpha = 0;
    uint32_t start = 0;
    Stamp glideTime;  // I+0x2600 (the quit dialog's glide)
    std::array<BootRect, 2> rects{};
    Layer frame;    // the dialog's picture
    Layer buttons;  // its buttons' picture
};

struct BootScreens {
    BootLogos logos;        // state 0
    BootLogos second;       // state 0x2b (sp / se / sa)
    BootSequence ge;        // Hiver 0x2c
    BootSequence gf;        // Hiver 0x2d
    TitleScreen title;      // state 1
    ExitMenu exitMenu;      // state 0xd
    QuitDialog quit;
    // Printemps' and Ete's quick-load dialog: the sub-state after its cursor glide (sp I+0x271c, se I+0x259c).
    Late<uint8_t> quickLoadGlideReturn;  // (late: no constructor or reset stores it)
    // Nyanroid's: the exit menu the host's window button 13 opens is to pick "Return to Title" (ExitMenu::hostPick,
    // handed over by the menu's constructor).
    bool exitMenuHostPick = false;
};

}  // namespace nyan::ig
