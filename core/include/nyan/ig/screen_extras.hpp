#pragma once

// The extras screens' own state (screen_extras.cpp; step 6, the extras agent's): the extras menu (0x1e), the CG
// view (0x1f) and the four-panel comic (StateKind::Comic: Hiver 0x24, the others 0x22). Private notes
// innocentgrey-trace/screen-extras-a.md. Owned by that file; Game holds one (Game::extras).
// Offsets are the objects' fields, Hiver's first, then Printemps / Ete / Automne where they differ.

#include <array>
#include <cstdint>

#include "nyan/ig/state_scene.hpp"

namespace nyan::ig {

// A Windows RECT as SetRect fills it. PtInRect: left and top inside, right and bottom outside.
struct ExtrasRect {
    int32_t left = 0, top = 0, right = 0, bottom = 0;
    bool contains(int32_t x, int32_t y) const { return x >= left && x < right && y >= top && y < bottom; }
};

// A source position in a hover sheet.
struct ExtrasPoint {
    int32_t x = 0, y = 0;
};

// The extras menu (state 0x1e): sh DAT_10b2b518 (0x100 bytes, ctor FUN_100383e0), sp DAT_104a71d4, se DAT_10a42678,
// sa DAT_10a4371c (0xe8 bytes; ctors sp FUN_1002f840, se FUN_10033090, sa FUN_100335a0).
struct ExtrasMenu {
    bool exists = false;
    int8_t sub = 0;            // +0x00: the sub-state
    int32_t hover = 0;         // +0x0c: the hovered item 1..n (enabled ones only), 0 none
    int32_t hoverPrev = 0;     // +0x10: the last frame's +0x0c (written, never read)
    int32_t exitHover = 0;     // +0x14: EXIT hovered
    int32_t exitHoverPrev = 0; // +0x18 (written, never read)
    uint8_t unused1c = 0;      // +0x1c
    uint8_t unused1d = 1;      // +0x1d: the ctor's 1, never read
    uint8_t unused1e = 1;      // +0x1e
    uint8_t click = 0;         // +0x1f: a left click latched this frame
    int32_t fadeCopy = 0;      // +0x20: the fade's alpha again
    int32_t pulse = 0;         // +0x24: the pressed EXIT's alpha
    int32_t fade = 0;          // +0x28: the fade value
    uint32_t time = 0;         // +0x2c: the fade or pulse start (timeGetTime)
    std::array<uint8_t, 6> enable{};       // +0x30: item i's enable byte at +0x2f + i (5 items, sh 6)
    std::array<ExtrasRect, 6> items{};     // +0x58: item i at +0x48 + 0x10 * i
    std::array<ExtrasPoint, 6> sources{};  // hover-sheet source of item i (sh +0xb0 + 8 * i, others +0xa0 + 8 * i)
    ExtrasRect exit;                       // sh +0xe8, others +0xd0
    Layer sheet;                           // sh +0xf8, others +0xe0: the hover sheet
};

// The CG view (state 0x1f): sh DAT_10b2b510, sp DAT_104a71cc, se DAT_10a42670, sa DAT_10a43714 (0x32c bytes; ctors
// sh FUN_10034f70, sp FUN_1002d4e0, se FUN_1002fe70, sa FUN_10030250).
struct CgView {
    bool exists = false;
    int8_t sub = 0;             // +0x00
    int32_t cellHover = 0;      // +0x04: the hovered cell 1..10 (locked ones too), 0 none
    int32_t cellPrev = 0;       // +0x08: sp/se/sa only (written, never read)
    int32_t titleHover = 0;     // +0x0c: RETURN TITLE hovered or chosen
    int32_t titlePrev = 0;      // +0x10
    int32_t pageHover = 0;      // +0x14: the hovered page button 1..5 (sp/se/sa 1..9), 0 none or the current page
    int32_t pagePrev = 0;       // +0x18
    int32_t exitHover = 0;      // +0x1c: EXIT hovered or chosen (a right click sets it)
    int32_t exitPrev = 0;       // +0x20
    uint8_t unused24 = 0, unused25 = 0;  // +0x24, +0x25: zeroed by the ctor
    int8_t page = 1;            // +0x26: 1..5
    int32_t scroll = 0;         // +0x28: the picture's scroll offset
    uint8_t scrollMode = 0;     // +0x2c: 1 wider than 1280, 2 taller than 720, 0 neither
    uint8_t click = 0;          // +0x2d: a left click latched this frame
    int32_t pictureWidth = 0x500;   // +0x30
    int32_t pictureHeight = 0x2d0;  // +0x34
    int8_t variant = 0;         // +0x38: the next variant to try, 0..10
    int32_t pictureAlpha = 0;   // +0x3c: the full-screen picture's alpha (not clamped)
    std::array<uint8_t, 10> cellSeen{};      // +0x40: cell has a seen variant on this page
    std::array<uint8_t, 100> variantSeen{};  // +0x4a: per cell and variant (written, not read)
    int32_t pulse = 0;          // +0xb0
    int32_t unusedB4 = 0, unusedB8 = 0;      // +0xb4, +0xb8
    int32_t fade = 0;           // +0xbc
    uint32_t time = 0;          // +0xc0: the fade, pulse or close start
    std::array<ExtrasRect, 10> cells{};      // +0xc4
    ExtrasRect title;                        // +0x164: RETURN TITLE
    std::array<ExtrasPoint, 5> digits{};     // +0x22c: page-digit sources (written, never read)
    // +0x274: the page buttons. sh tests 5; sp/se/sa test 9, and nothing writes the last 4 (obj+0x2c4..+0x303): heap
    // bytes in the DLL, taken as zero here (cgInput's guess).
    std::array<ExtrasRect, 9> pages{};
    ExtrasRect exit;                         // +0x304
    uint32_t viewTimer = 0;     // +0x314: the viewing sub-state's 300 ms input clear
    Layer sheet;                // +0x318: buttons, page digits and the cell placeholder
    Layer thumbs;               // +0x31c: the page's thumbnails
    Layer thumbsLit;            // +0x320: the same, highlighted
    Layer picture;              // +0x324: the full-screen picture
    Layer black;                // +0x328: 1280 x 720 black under it
};

// The four-panel comic (StateKind::Comic): sh DAT_10b2b528 (0x708 bytes, ctor FUN_1003c910), sp DAT_104a71d8 and se
// DAT_10a4267c (0xf0, ctors inline at 1000af54 / 1000b243), sa DAT_10a43720 (0x408, ctor FUN_10034af0). The fields
// from +0x1c on sit 8 bytes further in sa/sh: sp/se offsets in brackets.
struct ComicView {
    bool exists = false;
    int8_t sub = 0;             // +0x00
    int32_t titleHover = 0;     // +0x04: the hovered comic title 1..n, 0 none or the one shown
    int32_t titlePrev = 0;      // +0x08: sp/se/sa only (written, never read)
    int32_t button = 0;         // +0x0c: 1 RETURN TITLE, 2 back, 3 next
    int32_t buttonPrev = 0;     // +0x10
    int32_t exitHover = 0;      // +0x14: EXIT hovered or chosen (a right click sets it)
    int32_t exitPrev = 0;       // +0x18
    int32_t spot = 0;           // +0x1c: sa/sh: the hovered voice hotspot 1..n, 0 none
    int32_t spotPrev = 0;       // +0x20: sa only (written, never read); sp/se zero their +0x20
    int8_t comic = 0;           // +0x25 [+0x1d]: the comic shown, 0 none
    int8_t panel = 0;           // +0x26 [+0x1e]: 0..3
    uint8_t click = 0;          // +0x27 [+0x1f]: a left click latched this frame
    int32_t unused28 = 0;       // sa/sh +0x28: zeroed by the ctor
    int32_t pulse = 0;          // +0x2c [+0x24]
    int32_t fade = 0;           // +0x30 [+0x28]
    uint32_t time = 0;          // +0x34 [+0x2c]
    std::array<ExtrasRect, 4> titles{};      // +0x38 [+0x30]: 4 (sp/se 3)
    std::array<ExtrasRect, 3> buttons{};     // +0x78 [+0x60]
    ExtrasRect exit;                         // sh +0x6f0, sa +0x3f0 [+0xd8]
    Layer sheet;                             // sh +0x700, sa +0x400 [+0xe8]
    Layer panels;                            // sh +0x704, sa +0x404 [+0xec]: the comic's four panels
};

struct ExtrasScreens {
    ExtrasMenu menu;
    CgView cg;
    ComicView comic;
};

}  // namespace nyan::ig
