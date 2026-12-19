#pragma once

// The extras views' own state (screen_views.cpp; step 6, the views agent's): the music view (0x20), the voice view
// (0x21), Hiver's movie view (StateKind::MovieView, 0x22), the ending view (0x23) and the ending replay. Private
// notes innocentgrey-trace/screen-extras-b.md. Owned by that file; Game holds one (Game::views).
//
// Offsets are Hiver's object offsets; the older games' are the same unless named. Each object is made by the state
// switch's enter pass and freed by its exit pass (Registry::object); `exists` is its global pointer.

#include <array>
#include <cstdint>

#include "nyan/ig/state_scene.hpp"

namespace nyan::ig {

// A Win32 RECT as SetRect fills it (PtInRect: left / top inside, right / bottom outside).
struct ViewRect {
    int32_t l = 0, t = 0, r = 0, b = 0;
};

// The music view (sh DAT_10b2b520, 0x2e8 bytes, ctor FUN_1003a9b0; sp DAT_104a71dc 0x4c8, se DAT_10a42680, sa
// DAT_10a43724).
struct MusicView {
    bool exists = false;
    int8_t sub = 0;                     // +0
    int32_t track = 0, prevTrack = 0;   // +4 / +8: hovered track 1..N (0 when none or the selected one)
    int32_t title = 0, prevTitle = 0;   // +0xc / +0x10: the title button hovered (the track loop's index + 1)
    int32_t transport = 0, prevTransport = 0;  // +0x14 / +0x18: 1 prev, 2 play / stop, 3 next
    int32_t exit = 0, prevExit = 0;     // +0x1c / +0x20: the exit button hovered
    int8_t selected = 0;                // +0x25: the selected track (Hiver can hold 0: none)
    uint8_t playing = 1;                // +0x26
    uint8_t latch = 0;                  // +0x27: the left click, consumed at the end of the main
    int32_t fade = 0;                   // +0x28
    uint32_t t = 0;                     // +0x2c
    int32_t flash = 0;                  // +0x30: not initialised by the DLL (read once before it is set: 0 here)
    std::array<ViewRect, 24> tracks{};  // +0x34 (sp room for 55)
    ViewRect titleRect;                 // +0x1c4 (sp +0x3a4)
    std::array<ViewRect, 3> transportRects{};  // +0x23c / +0x24c / +0x25c (sp +0x41c..)
    std::array<int32_t, 3> transportSrcX{};    // +0x26c / +0x274 / +0x27c (sp +0x44c..): 0, 0x60, 0xc0
    std::array<int32_t, 3> transportUnused{};  // +0x270 / +0x278 / +0x280: 0x1b4 (sp 0x178), never read
    ViewRect exitRect;                  // +0x284 (sp +0x464)
    Layer parts;                        // +0x2e4 (sp +0x4c4): the view's parts picture
};

// The voice view (sh DAT_10b2b524, 0x150 bytes, made inline at 1000b817; sp DAT_104a71e0, se DAT_10a42684, sa
// DAT_10a43728, 0x140 bytes).
struct VoiceView {
    bool exists = false;
    int8_t sub = 0;                     // +0
    int32_t hover = 0, prevHover = 0;   // +4 / +8: hovered character 1..N
    int32_t title = 0, prevTitle = 0;   // +0xc / +0x10
    int32_t exit = 0, prevExit = 0;     // +0x14 / +0x18
    int8_t played = 0;                  // +0x1c: the last character clicked
    uint8_t latch = 0;                  // +0x1d
    int32_t flash = 0;                  // +0x20: not initialised by the DLL (0 here)
    int32_t fade = 0;                   // +0x2c
    uint32_t t = 0;                     // +0x30
    std::array<ViewRect, 9> chars{};    // +0x34
    ViewRect titleRect;                 // +0xc4 (sp / se / sa +0xb4)
    ViewRect exitRect;                  // +0x13c (sp / se / sa +0x12c)
    Layer parts;                        // +0x14c (sp / se / sa +0x13c)
};

// Hiver's movie view (DAT_10b2b51c, 0x118 bytes, ctor FUN_10039710). Its movie layer (+0x114) is
// MiscState::viewMovie, so that the front end's player reaches it.
struct MovieView {
    bool exists = false;
    int8_t sub = 0;                     // +0
    int32_t hover = 0;                  // +4: hovered movie 1..2, the chosen one from the click to sub-state 0xe
    int32_t unused8 = 0;                // +8: only the ctor writes it
    int32_t title = 0, prevTitle = 0;   // +0xc / +0x10
    int32_t exit = 0, prevExit = 0;     // +0x14 / +0x18
    int32_t unused1c = 0, unused20 = 0; // +0x1c / +0x20: copied each frame, never set
    uint8_t latch = 0;                  // +0x27
    int32_t flash = 0;                  // +0x2c
    int32_t black = 0;                  // +0x30: the black layer's alpha
    int32_t fade = 0;                   // +0x34
    uint32_t t = 0;                     // +0x38
    uint32_t duration = 0;              // +0x3c: GetDuration (nothing reads it)
    uint32_t position = 0;              // +0x40: GetPosition (nothing reads it)
    std::array<ViewRect, 2> buttons{};  // +0x44 / +0x54
    ViewRect titleRect;                 // +0x84
    ViewRect exitRect;                  // +0xfc
    Layer parts;                        // +0x10c
    Layer blackLayer;                   // +0x110: 1280 x 720, opaque black
};

// The ending view (sh DAT_10b2b514, 0x168 bytes, made inline at 1000b892; sp DAT_104a71d0, se DAT_10a42674, sa
// DAT_10a43718).
struct EndingView {
    bool exists = false;
    int8_t sub = 0;                     // +0
    int8_t hover = 0, prevHover = 0;    // +1 / +2: hovered ending 1..N, locked or not (Printemps: always 0)
    int32_t title = 0, prevTitle = 0;   // +4 / +8
    int32_t exit = 0, prevExit = 0;     // +0xc / +0x10
    uint8_t latch = 0;                  // +0x17
    int32_t flash = 0;                  // +0x1c
    int32_t fade = 0;                   // +0x20
    uint32_t t = 0;                     // +0x24
    std::array<ViewRect, 10> items{};   // +0x28 (Printemps: x, y, w, h)
    ViewRect titleRect;                 // +0xd8
    ViewRect exitRect;                  // +0x150
    Layer parts;                        // +0x160
};

struct ViewScreens {
    MusicView music;
    VoiceView voice;
    MovieView movie;
    EndingView ending;
};

}  // namespace nyan::ig
