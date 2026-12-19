#pragma once

// The config screen's own state (screen_config.cpp; step 6, the config agent's): state 0xc. Private notes
// innocentgrey-trace/screen-config.md. Owned by that file; Game holds one (Game::configScreen).
//
// The screen object is Hiver's 0x8c0 bytes (DAT_10b2b494, ctor FUN_10005680, dtor FUN_1000ab80) and the older
// games' 0x8b8 (sp DAT_104a714c, se DAT_10a425f8, sa DAT_10a4369c): the same up to +0x3c, then 4 lower from +0x40
// (no random ETC field) and 8 lower from Hiver's +0x2e8 (no row count). The comments give Hiver's offsets.

#include <array>
#include <cstdint>

#include "nyan/ig/state_scene.hpp"

namespace nyan::ig {

// A Win32 RECT as the object holds it (SetRect; PtInRect: left <= x < right, top <= y < bottom).
struct ConfigRect {
    int32_t left = 0, top = 0, right = 0, bottom = 0;
};

// A source position in the parts picture (x, y).
struct ConfigPoint {
    int32_t x = 0, y = 0;
};

struct ConfigScreen {
    bool exists = false;            // the global pointer is set
    uint8_t sub = 0;                // +0: the sub-state (the frame fn reads it with MOVSX)
    uint8_t clicked = 0;            // +1: a click was taken this frame (main and voice page)
    int32_t hover = 0;              // +4: the main page's control under the pointer, 5..23 (0 none)
    int32_t hoverPrev = 0;          // +8: copied into +4 first; never written after the ctor (always 0)
    int32_t slider = 0;             // +0xc: the main page's slider under the pointer, 1..6 (0 none)
    int32_t sliderPrev = 0;         // +0x10: copied into +0xc first; never written after the ctor (always 0)
    int32_t button = 0;             // +0x14: the voice page's button under the pointer (1 SETUP DEFAULT, 2 EXIT)
    int32_t buttonPrev = 0;         // +0x18: written (ctor, sub 10, the voice page's EXIT and R), never read
    int32_t voiceSlider = 0;        // +0x1c: the voice page's slider under the pointer, 1..rows
    int32_t voiceSliderPrev = 0;    // +0x20: +0x1c copied at the start of sub 0xc, never read
    int32_t test = 0;               // +0x24: the voice page's test button under the pointer, 1..rows
    int32_t testPrev = 0;           // +0x28: +0x24 copied at the start of sub 0xc, never read
    int32_t alpha = 0;              // +0x2c: the main page's marks and sliders
    int32_t voiceAlpha = 0;         // +0x30: the voice page's rows and buttons
    int32_t progress = 0;           // +0x34: a fade's progress 0..255 (not set by the ctor; sub 1 writes it first)
    uint32_t start = 0;             // +0x38: timeGetTime when the fade or flash began (not set by the ctor; sub 0)
    int32_t flash = 0;              // +0x3c: the EXIT flash's alpha
    uint32_t etcSample = 0;         // +0x40 (Hiver only): which of the three ETC samples, 0..2 (sub 10)
    int8_t selected = 0;            // +0x44 (older +0x40): the voice row whose sample played last, 0 none (sub 10)
    // +0x38 + 0x10i (older +0x34 + 0x10i): control i's RECT, i = 5..23 (0..4 unused, 11 and 12 empty).
    std::array<ConfigRect, 24> controls{};
    // +0x1c0 + 8i (older +0x1bc + 8i): control i's source in the parts picture.
    std::array<ConfigPoint, 24> sources{};
    // +0x278 + 0x10k (older +0x274 + 0x10k): main slider k's RECT, k = 1..6.
    std::array<ConfigRect, 7> sliders{};
    int32_t rows = 0;               // +0x2e8 (Hiver only): the voice page's rows, 9 or 11 (sub 10)
    // +0x2dc + 0x10j (older +0x2d4 + 0x10j): the voice page's buttons, j = 1 SETUP DEFAULT, 2 EXIT (sub 10).
    std::array<ConfigRect, 3> buttons{};
    // +0x314 + 8j (older +0x30c + 8j): their sources.
    std::array<ConfigPoint, 3> buttonSources{};
    // +0x324 + 0x10k (older +0x31c + 0x10k): row k's slider, k = 1..11 (sub 10).
    std::array<ConfigRect, 12> voiceSliders{};
    // +0x5e4 + 0x10k (older +0x5dc + 0x10k): row k's test button (sub 10).
    std::array<ConfigRect, 12> tests{};
    Layer page;    // +0x8b4 (older +0x8ac): the parts picture for the main page
    Layer voice;   // +0x8b8 (older +0x8b0): the parts picture again for the voice page
    Layer label;   // +0x8bc (older +0x8b4): Printemps' name label on the voice page (the others never make it)
};

}  // namespace nyan::ig
