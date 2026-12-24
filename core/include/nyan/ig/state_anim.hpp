#pragma once

// The anim part's own state (ops_anim.cpp): the fields its opcodes and states keep, with the
// Script.dll offsets they mirror. Owned by that part; Game holds one.
//
// The sprite tweens (ops 72..75, bf, c0) move the scene's ten sprite slots (SceneState::slots); the
// animated sprites (ops b0, b1) are a separate table of ten entries drawn from the sprite-sheet layer.
// Both are run by the scene draw on the clock (Hiver FUN_10023d80 calls FUN_10027260 first and
// FUN_1002a070 per active sprite); ops_scene.cpp's draw calls tweenFrame() and animate().
// "I+" is the interpreter (Hiver DAT_10b2b4f4), "G+" the state object (Hiver DAT_10b2b49c).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/ig/draw.hpp"

namespace nyan::ig {

class Game;

// One sprite slot's tween. Hiver / Automne offsets (+ 4*slot for dwords, + slot for bytes); Printemps
// keeps the same block 0x30c bytes later (x0 at I+0x2188) with its bytes at I+0x20a8 (running),
// +0x2104 (armed), +0x2250 (mode); Ete keeps it 4 bytes earlier (x0 at I+0x1e78, running +0x1d9a,
// armed +0x1df4, mode +0x1f40). Op 72 fills the start, op 73 the end, op 74 starts, the scene draw's
// FUN_10027260 interpolates, op 75 / c0 / the natural finish commit the end into SceneState::rect (and
// Printemps' line ends call op 75's per-slot finish for every slot that does not loop: finishSlot). Op 0c's
// fast-forward stop restarts the looping ones at their natural size (SceneState::placeAfterLineStop).
struct SlotTween {
    uint8_t running = 0;    // I+0x1d9e
    uint8_t armed = 0;      // I+0x1df8: op 72 arms, op 74 / bf start every armed slot
    uint8_t mode = 0;       // I+0x1f44: the curve (0 log, 1 sine, 2 cosine, 3 linear, 4 hop, 5 swing)
    int32_t halfWidth = 0;  // I+0x1dd0: the layer's width / 2 at op 72 (x is the unscaled centre)
    int32_t elapsed = 0;    // I+0x1da8: now - start, stored each frame
    int32_t loop = 0;       // I+0x1e04: non-zero repeats forever
    int32_t repeat = 0;     // I+0x1e2c: extra runs after the first
    int32_t angle = 0;      // I+0x1e54: degrees reached at the end (the curved modes)
    int32_t x0 = 0, y0 = 0, w0 = 0, h0 = 0, a0 = 0;  // I+0x1e7c, 0x1ea4, 0x1ecc, 0x1ef4, 0x1f1c
    int32_t x1 = 0, y1 = 0, w1 = 0, h1 = 0, a1 = 0;  // I+0x1f50, 0x1f78, 0x1fa0, 0x1fc8, 0x1ff0
    int32_t duration = 0;   // I+0x2018: ms, a signed divisor
    // This frame's values (the draw of a running slot): x is already left (X - halfWidth).
    int32_t x = 0, y = 0, w = 0, h = 0, alpha = 0;  // I+0x2040, 0x2068, 0x2090, 0x20b8, 0x20e0
    uint32_t start = 0;     // I+0x2108: timeGetTime at op 74 / bf, and at each restart
};

// One animated sprite (op b1). G+ offsets for Hiver and Automne; Printemps 0x54 lower (type G+0x1748,
// active G+0x186c, timer G+0x18ac), Ete 0x48 lower (type G+0x1754, active G+0x1878, timer G+0x18b8).
struct AnimatedSprite {
    uint8_t type = 0;      // G+0x179c
    int16_t x = 0, y = 0, w = 0, h = 0;      // G+0x17a6, 0x17ba, 0x17ce, 0x17e2 (destination)
    int16_t sx = 0, sy = 0, sw = 0, sh = 0;  // G+0x17f6, 0x180a, 0x181e, 0x1832 (in the sheet)
    uint32_t frameTime = 0;  // G+0x1848: ms per frame (frame-step types) or the whole time (tweening)
    int32_t alpha = 0;       // G+0x1870
    uint32_t loop = 0;       // G+0x1898
    uint8_t active = 0;      // G+0x18c0
    uint8_t phase = 0;       // G+0x18cb
    int32_t counter = 0;     // G+0x18d8
    uint32_t timer = 0;      // G+0x1900
    // Whether the timer holds the animator's timeGetTime (restart), a value of Nyanroid's own clock, not the PC's;
    // else the reset's zero, as on the PC.
    bool timerClock = false;
    // The timer's bytes a script stored through S's byte view (bit k: byte k; ops_scene.cpp stateByte) since the
    // animator's last timeGetTime store: those bytes are the PC's exactly, and a time the animator measures from such
    // a timer is B (it reads timeGetTime against a number that is not one of its own).
    uint8_t timerStored = 0;
    // Interpreter words (I+, + 2*i): the centre and a second rectangle some types draw themselves.
    // Centre: I+0x22b0, 0x22c4 (sp +0x243c / 0x2450, se +0x228c / 0x22a0, sa +0x22ac / 0x22c0).
    int16_t centreX = 0, centreY = 0;
    // Second rectangle: I+0x22d8, 0x22ec, 0x2300, 0x2314 (sp +0x2464 / 0x2478 / 0x248c / 0x24a0,
    // se +0x22b4 / 0x22c8 / 0x22dc / 0x22f0, sa +0x22d4 / 0x22e8 / 0x22fc / 0x2310).
    int16_t x2 = 0, y2 = 0, w2 = 0, h2 = 0;

    // The animator's `timer = timeGetTime()`.
    void restart(uint32_t now) {
        timer = now;
        timerClock = true;
        timerStored = 0;
    }
};

struct AnimState {
    std::array<SlotTween, 10> tween;
    // Printemps' op 73 sizes its end from the layer of the slot named by the last op 72 (that op's
    // header copy, byte DAT_104a6f77; 0 before any op 72).
    uint8_t lastFromSlot = 0;
    std::array<AnimatedSprite, 10> sprite;

    // --- Called by the scene draw (ops_scene.cpp) ---
    // The tween frame (Hiver FUN_10027260, sp FUN_100224b0, se FUN_100227d0, sa FUN_10022f60).
    void tweenFrame(Game& game);
    // Smooth motion's note of slot `slot`'s draw this frame, after tweenFrame (draw.hpp Track): its run of the tween
    // (or, at rest, its place), and where the curve is before its rounding to whole degrees and pixels.
    Track slotTrack(const Game& game, int slot) const;
    // One animated sprite's frame (Hiver FUN_1002a070, sp FUN_10025230, se FUN_100255d0, sa
    // FUN_10025d60), before the scene draw draws it.
    void animate(Game& game, int index);
    // Op 75's per-slot finish (Hiver FUN_10025070, se FUN_10020da0, sa FUN_10021520, sp FUN_10020bc0).
    void finishSlot(Game& game, int slot);

    // FUN_1001cf00's ten-slot loop (Hiver 1001d211..1001d344; sa FUN_10019cf0, se FUN_100198f0 and sp
    // FUN_10019db0 at their offsets): every tween field and every animated-sprite field, with the sprites'
    // interpreter words, zeroed. The interpreter reset runs it (Registry::reset) and so does
    // back-to-previous-choice (with the other parts' shares of FUN_1001cf00).
    void reset();
};

}  // namespace nyan::ig
