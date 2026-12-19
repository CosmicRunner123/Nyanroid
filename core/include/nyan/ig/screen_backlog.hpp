#pragma once

// The backlog screen's own state (screen_backlog.cpp; step 6, the backlog agent's): state 0xe. Private notes
// innocentgrey-trace/screen-backlog.md. The entries are the text part's (TextState::backlog). Owned by that file;
// Game holds one (Game::backlogScreen).
//
// The object: Hiver operator new(0x268) (global 0x10b2b490), Printemps, Ete and Automne 0x270 (sp 0x104a7148, se
// 0x10a425f4, sa 0x10a43698), whose fields from +0x170 lie 8 bytes later than Hiver's. Offsets below are Hiver's,
// then the older games' where they differ.

#include <array>
#include <cstdint>
#include <memory>

#include "nyan/ig/font.hpp"
#include "nyan/ig/state_scene.hpp"

namespace nyan::ig {

class Game;

// One of the 20 ruby slots: its D3D9Font layer (+0x64 + 4i, null for an empty ruby) and where it is drawn (+0xb4 /
// +0xb8 + 8i, frame coordinates).
struct BacklogRuby {
    std::shared_ptr<TextLayer> layer;
    int32_t x = 0, y = 0;
};

struct BacklogScreen {
    bool exists = false;  // the global pointer is set (made by the enter pass, dropped by the exit pass)

    // --- The ruby slots and the page layout's ruby fields ---
    uint16_t rubyAnchorX = 0;   // +0x0: 0x118 + the pen x at the first '<'
    uint16_t rubyAnchorY = 0;   // +0x2: 0xbb * row + the pen y + 0x21
    uint8_t rubyState = 0;      // +0x4: 0 normal, 1 base text, 2 ruby text
    uint8_t rubyCount = 0;      // +0x5: ruby layers made on this page
    uint16_t rubyBaseEnd = 0;   // +0x6: 0x118 + the pen x at the second '<'
    std::array<BacklogRuby, 20> rubies{};
    // obj+8: the rubies' LOGFONT (-12), as the constructor copied it (liveLogFont).
    FontRequest rubyFont;

    // --- The frame function's fields ---
    uint8_t sub = 0;            // +0x154: 0 set-up, 1 fade in, 2 interactive, 3 fade out, 4 leave, 5 EXIT pulse
    uint8_t byte155 = 0;        // +0x155: set 0 by sub-state 0, never read
    uint32_t start = 0;         // +0x158: timeGetTime() at the phase's start
    int32_t hovered = 0;        // +0x160: the button under the cursor, 1..5 (page up, line up, line down, page down,
                                // EXIT); 0 none
    int32_t hoveredBefore = 0;  // +0x164: copied into +0x160 at the start of sub-state 2; never written (0)
    int32_t hoveredVoice = 0;   // +0x168: the voice icon under the cursor, 1..3; 0 none
    int32_t hoveredVoiceBefore = 0;  // +0x16c: copied into +0x168 likewise; never written (0)
    int32_t fade = 0;           // +0x170 (P/E/A +0x178): the fade's progress, 0..255
    int32_t top = 0;            // +0x174 (+0x17c): the entry on the page's first row
    int32_t pressAlpha = 0;     // +0x178 (+0x180): the pressed EXIT's alpha in sub-state 5
    int32_t column = 0;         // +0x17c (+0x184): bytes since the row's start (Hiver's fan patch zeroes it)
    int32_t length = 0;         // +0x180 (+0x188): strlen of the string being laid out
    int32_t index = 0;          // +0x184 (+0x18c): the next byte of it
    uint8_t topBumped = 0;      // +0x188 (+0x190): page up hit the top and its sound played
    uint8_t bottomBumped = 0;   // +0x189 (+0x191): page down hit the bottom and its sound played
    std::array<uint8_t, 3> voiceShown{};  // +0x18a (+0x192): row k's entry has a voice (its icon is drawn)
    int32_t penX = 0, penY = 0;  // +0x1d0 / +0x1d4 (+0x1d8 / +0x1dc): AppendTextA's pen
    uint32_t colour = 0;         // +0x1d8 (+0x1e0): AppendTextA's colour

    // --- Layers ---
    Layer parts;  // +0x254 (+0x25c): the buttons' and icons' sheet
    std::array<std::shared_ptr<TextLayer>, 3> rows{};  // +0x258 (+0x260): the page's three 800 x 188 text layers
};

}  // namespace nyan::ig
