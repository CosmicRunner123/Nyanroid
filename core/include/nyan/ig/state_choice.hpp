#pragma once

// The choice part's own state (ops_choice.cpp): the fields its opcodes and states keep, with the
// Script.dll offsets they mirror. Owned by that part; Game holds one.
//
// Offsets are Hiver's (interpreter I = DAT_10b2b4f4, state object S = DAT_10b2b49c); the other games'
// (sp Printemps, se Ete, sa Automne) are given beside them where they differ (read in their state-7
// functions, which are Hiver's code at other offsets). The scene draw draws the menu from this state
// (ChoiceState::draw) as Hiver's FUN_10023d80 does at 0x10024612..0x100248c7 (the frame sheet with
// DrawLayerXYWH, the particles with DrawLayerXYWHAlpha; each draws only while its layer is visible). The
// whole block is skipped while the window is hidden (Interpreter::windowShown == 0, `CMP [I+0x2245], 0;
// JZ` at 0x10023fef jumps past it) and while shown == 0 (0x1002461a); otherwise, in this order:
//  - if shown == 2 and blink is odd, the frame sheet's row 1 (source (0, 0x4a), 0x38b x 0x4a) at the
//    hovered rectangle's top left;
//  - for each option the sheet's row 0 (source (0, 0)) at its rectangle's top left, and for each option
//    chosen before (other than the hovered one) the mark (source (0x14, 0x96), 0x48 x 0x40) at
//    (left - 0xc, top - 7);
//  - if hover != 0: the 48 particles (ChoiceParticle), then row 1 at the hovered rectangle and, if it was
//    chosen before, the mark from (0x5c, 0x96);
//  - then every option's text layer (DrawLayer).
// "Chosen before" is the config-block flag [id * 4 + option] (ops_choice.cpp chosenFlags).

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/ig/font.hpp"
#include "nyan/ig/interp_bytes.hpp"

#include "nyan/ig/state_scene.hpp"
#include "nyan/ig/state_text.hpp"

namespace nyan::ig {

class Game;

// One option as ops 1c/1d fill it.
struct ChoiceOption {
    // I+0x1b2f + i*0x80 (sp +0x1d03, se +0x1b2b): the 0x80-byte slot's bytes, trailing zeros dropped, as op 1d
    // leaves them (byte 2 of them, no NUL added; the slot zeroed first), a longer text's tail included, which runs
    // into the next slot (or past the fourth). The menu reads them with strlen from the slot on (optionText in
    // ops_choice.cpp), through the next slots and the fields after them.
    std::string text;
    // I+0x1d30 + 4i (sp +0x1f04, se +0x1d2c): the jump target, an offset from the start of the script.
    uint32_t target = 0;
    // I+0x2144 + i (sp +0x1f58, se +0x213c, sa +0x2140): op 1d's byte 2. Nothing in the four DLLs reads
    // it (op_1c.md); kept for saves.
    uint8_t length = 0;
};

// An option rectangle (Win32 RECT, SetRect): hit-tested with PtInRect (left/top inside, right/bottom out).
struct ChoiceRect {
    int left = 0, top = 0, right = 0, bottom = 0;
};

// One option's text layer (I+0x2798 + 4i; sp +0x28f4, se +0x2774, sa +0x2794): CreateLayer(L"D3D9Font"
// in buffering mode 3, L"Utaki" in 1..2, 0, 0, 0x38c, height), FillRectLayer(layer, 0, 0), placed with
// layer fn+0x24, hidden with fn+0x3c(0), SetFont with the interpreter's font (I+0x27c0; sp +0x2918, se
// +0x2798, sa +0x27b8; LogFont::Text), SetTextPos(textX, 0), then the text drawn two bytes per AppendTextA
// (Hiver FUN_100088f0, hooked by the fan patch; sa FUN_10008680, se FUN_100084a0, sp FUN_100085d0;
// appendText in state_text.hpp) from (textX, 0) in `colour`. The scene draw draws it with DrawLayer, at its
// position and size.
struct ChoiceOptionLayer {
    std::shared_ptr<TextLayer> layer;  // null: none; 0x38c x optionLayerHeight() (ops_choice.cpp)
    int x = 0, y = 0;           // fn+0x24: (rect.left, rect.top + 0x17)
    bool visible = false;       // fn+0x3c (D3D9Layer +0x88)
    uint32_t colour = 0;        // I+0x216c + 4i (sp +0x1f80, se +0x2164, sa +0x2168): 0xff0080 if chosen before, else 0
    // The pen (I+0x214c / +0x2150 + 8i; sp +0x1f60, se +0x2144, sa +0x2148): x starts at 0x1c6 or 0x1ba - 24 *
    // (len / 4) (SetTextPos's x), y at 0; AppendTextA leaves it at the end of the text.
    int textX = 0, textY = 0;
    std::string text;           // the bytes drawn: the slot's strlen (through the next slots when it has no NUL)
    // What else the slot may hold: a picture D3D9Layer op 9c put there (its slots 21..24, and 25 / 26 for layers[4]
    // / [5]; ops_scene.cpp's layer run: CreateLayer(L"D3D9Layer", 0, 0, 32, 32), the picture loaded, hidden), `layer`
    // then null (op 48 there leaves neither: NULL). The menu's readers treat it as any layer (every one tests the
    // pointer first): its four DestroyLayer's and the quick save's destroy it, its CreateLayer's for options 1..6
    // store over it (the picture is left allocated: no effect), its show / draw / SetTextPos / AppendTextA go to it
    // as they would to a font layer (D3D9Layer ignores the font commands: appendText).
    Layer picture;
    // layers[4] only (I+0x27a8): the slot holds the quick save's thumbnail layer, the 0x8e x 0x50 D3D9Layer filled
    // with 0 that window button 8 makes (the quick save draws the frame layer into it, Game::frameLayerCapture), until
    // the quick save destroys it. It normally lives from the button to the scene draw of the same frame; in Hiver's
    // click wait with buttons (op 54 byte 3 = 2) the buttons run while button 1 has hidden the window, whose block
    // (the quick save with it) the scene draw skips, so it can outlive frames in which ops run: op 9c / op 48 on slot
    // 25 destroy it, and a menu of five options or more stores its fifth layer over it (left allocated).
    bool thumbnail = false;
    // The font layer's alpha (D3D9Layer +0x90): CreateLayer's 0xff; DrawLayerXYWHAlpha stores its low byte when it
    // draws (D3D9Font keeps D3D9Layer's +0x44, draw-font.md: only +0x04, +0x10, +0x5c and +0x60 are its own), which
    // only reaches a font layer in the sprite sheet's or the flash layer's dword (layers[6] / [7]); every DrawLayer
    // of it draws with it.
    uint8_t alpha = 0xff;
    // DestroyLayer of what the slot holds but a picture: the font layer or the thumbnail, and what Nyanroid keeps of
    // the font layer object (its position, visible flag and text). The pen and colour are the menu's arrays (I+0x214c
    // / 0x216c), not the layer's: they stay.
    void dropFont() {
        layer.reset();
        thumbnail = false;
        alpha = 0xff;
        x = y = 0;
        visible = false;
        text.clear();
    }
    // DestroyLayer of the slot (`if (p) DestroyLayer(p); p = 0`), whatever it holds.
    void destroy() {
        dropFont();
        picture.reset();
    }
};

// One of the 48 particles the hovered option shows (Hiver globals 0x10b2afe0.., sa 0x10a431e8..,
// se 0x10a42168.., sp 0x104a6cd8..; read by the scene draw at 0x1002473a..0x100247e8): drawn from
// the particle layer (I+0x2790) with DrawLayerXYWHAlpha(frame, layer, rect.left + x - size/2 + 0x10,
// rect.top + y - size/2 + 0x10, size, size, kind * 33, 0, 32, 32, (int)(sin(phase * pi / 180) * 255.0))
// where rect is the hovered option's, size/2 a signed division (CDQ; SUB; SAR, 0x1002475f) and 255.0 the
// double at 0x10070bf8.
struct ChoiceParticle {
    uint16_t kind = 0;   // 0x10b2b3f8 + 2i (0..7): the source frame
    int16_t x = 0;       // 0x10b2b230 + 2i
    int16_t y = 0;       // 0x10b2b2f0 + 2i
    int16_t size = 0;    // 0x10b2afe0 + 2i: grows by 1 per step up to 0x20
    int16_t phase = 0;   // 0x10b2b080 + 2i: degrees; re-rolled at 180
    int16_t step = 0;    // 0x10b2b1b8 + 2i: 4 - kind / 2
};

// One slot of the choice-snapshot stack (se/sa/sh; 64 slots: S+0x423b4 holds 0x40 dwords): what the
// snapshot (Hiver FUN_10031050) copies and back-to-previous-choice (FUN_10032390) copies back, the
// interpreter's, this part's and the scene, text and sound parts' fields. Hiver S offsets, + slot * the
// stride given; Automne the same except the last table (it has no loop-flag table before it); Ete every
// table 0x48 lower (S+0x4236c, S+0x5a46c, S+0x5c46c, S+0x6db2c, S+0x75b2c, S+0x75f2c, S+0x75f6c;
// FUN_1002be30). The names, texts and the speaker name are the 0x80-byte buffers' bytes, trailing zeros dropped (the
// snapshot copies whole buffers; a speaker name of 0x80 bytes or more runs on into the next slot's).
struct ChoiceSnapshot {
    bool taken = false;                // (Nyanroid's: the slot was written)
    uint32_t resume = 0;               // S+0x423b4 + 4s: I+0x21ec - base (the op 1c's own position)
    std::string scriptName;            // S+0x5a4b4 + 0x80s: S+0x31eac (0x80 bytes copied)
    std::array<int32_t, 256> vars{};   // S+0x5c4b4 + 0x400s: the 256 variables (S+0x31fac)
    std::array<std::string, 4> texts;  // S+0x6db74 + 0x200s: the four 0x80-byte slots I+0x1b2f..
    std::array<uint32_t, 4> targets{}; // S+0x75b74 + 0x10s: I+0x1d30.. (the lengths I+0x2144.. are not kept)
    uint8_t id = 0;                    // S+0x75f74 + s: I+0x1b2e
    uint8_t count = 0;                 // S+0x75fb4 + s: I+0x1d40
    uint8_t byteB8 = 0;                // S+0xc87b74 + s (sa S+0xc87af4, se S+0xc87aac): I+0x1e6 (op b8's byte)
    // The scene part's (SceneState):
    std::string background;                // S+0x424b4 + 0x80s: the background name S+0x3192c
    std::string extraName;                 // S+0x584b4 + 0x80s: the extra name S+0x31f2c
    std::array<std::string, 10> slotName;  // S+0x444b4 + 0x80(10s + i): S+0x319ac + 0x80i
    uint8_t colourKind = 0;                // S+0x6c4b4 + s: I+0x1ea (the colour I+0x1ec is not kept)
    std::array<int32_t, 10> slotX{};       // S+0x6c4f4 + 0x28s: I+0x1d44 + 4i
    std::array<int32_t, 10> slotY{};       // S+0x6cef4 + 0x28s: I+0x1d6c + 4i
    std::array<uint8_t, 10> slotScale{};   // S+0x6d8f4 + 10s: I+0x1d94 + i
    std::array<SlotRect, 10> rect{};       // S+0xc760f4 + 0x28s (eight arrays 0xa00 apart): S+0x1634..0x174c
    std::array<int32_t, 10> snapshotMark{};  // the ninth array, S+0xc7b0f4 + 0x28s: S+0x1774 + 4i
    // The text part's (TextState):
    int32_t backlogCount = 0;                // S+0x75ff4 + 4s: S+0x1928
    std::array<BacklogEntry, 256> backlog{};  // S+0x760f4 / +0x4760f4 / +0x8760f4 + 0x10000s: the three columns
    std::string speakerName;                 // S+0xc85b74 + 0x80s: I+0x624's string ("" when it is NULL)
    std::string currentLine;                 // S+0xc81b74 + 0x100s: I+0x524's 0x100 bytes (TextState::lineBuffer)
    bool lineKnown = true;                   // (Nyanroid's) TextState::lineKnown when the snapshot was taken
    // The sound part's (SoundState::names):
    std::array<uint8_t, 0x80> bgmName{};    // S+0xc7baf4 + 0x80s: I+0x1f7
    std::array<uint8_t, 0x100> seNames{};   // S+0xc7daf4 + 0x80(2s + i): I+0x2f7 + 0x80i
    std::array<uint8_t, 2> seLoop{};        // S+0xc81af4 + 2s + i: I+0x3f7 + i (Hiver only)
};

// The interpreter's run of bytes from the option texts to the end of the ten-slot tween block, which op 1d's
// overrunning text and fifth target and op 13's slot bytes outside 0..9 store into and the menu's strlen of an
// option reads on through (all four DLLs index it with no bound). Hiver and Automne: the texts I+0x1b2f, one
// byte no code names (I+0x1d2f), the targets I+0x1d30, the count I+0x1d40, three such bytes, op 13's x / y /
// scale I+0x1d44 / 0x1d6c / 0x1d94, then the tweens (AnimState): running I+0x1d9e, elapsed 0x1da8, half width
// 0x1dd0, armed 0x1df8, two such bytes, loop .. a0 0x1e04.., mode 0x1f44, two such bytes, x1 .. start
// 0x1f50..0x212f (save-format.md 4.1). Ete the same 4 lower. Printemps: the texts I+0x1d03, one byte, the targets
// I+0x1f04, the count I+0x1f14, one byte, op 13's x / y as words I+0x1f16 / 0x1f2a and scale 0x1f3e, to 0x1f47;
// its tween block is a second run, I+0x20a8..0x243b (running, two such bytes, elapsed 0x20b4, half width 0x20dc,
// armed 0x2104, two such bytes, loop .. a0 0x2110.., mode 0x2250, two such bytes, x1 .. start 0x225c..; sp op 48
// 1001dbac..1001dc34, the scene reset 1001a1d7..), past fields Nyanroid does not keep as bytes. The unnamed bytes
// are never written but by these overruns and never read but by these strlens: the interpreter is a `new` with no
// memset (sp 0x2a00, se 0x2880, sa 0x28a0, sh 0x28a8 bytes), so until a store reaches one it holds the heap's byte.
struct OptionWindow {
    uint32_t texts, targets, count;  // I offsets
    uint32_t x, y, scale;            // op 13's arrays
    uint32_t xyStride;               // 4 (dwords), Printemps 2 (words)
    uint32_t end;                    // the first byte past the run
    std::array<uint32_t, 8> pads;    // the unnamed bytes (0: none)
};
const OptionWindow& optionWindow(Volume volume);
// I + offset, inside the run. B (thrown: the error and state 6): outside it (fields Nyanroid does not keep as these
// bytes, or the interpreter's pointers), or an unnamed byte no store has reached (the heap's).
uint8_t optionWindowByte(Game& game, uint32_t offset);
void setOptionWindowByte(Game& game, uint32_t offset, uint8_t value);
// Whether I + offset lies on a field of the run above (the byte view, interp_bytes.cpp, hands such bytes here).
bool optionWindowHolds(Game& game, uint32_t offset);
// The interpreter constructor's two menu pictures (the frame and particle sheets), which Nyanroid makes on the first
// frame: made now if they are not yet (op 9c / op 48 replace or destroy them as the PC's constructed ones).
void loadMenuSheets(Game& game);
// What option i's layer dword holds besides a font layer: ChoiceOptionLayer::picture for i < 6, the sprite sheet and
// the flash layer (SceneState::sheet / flash) for 6 / 7.
Layer& optionPicture(Game& game, int i);

// The menu's fields after them, which op 1d's length store (I+0x2144 + count) and the menu's arrays indexed by an
// option number from 4 on (pens, colours, rectangles, I+0x214c + 8i / 0x216c + 4i / 0x217c + 0x10i) reach: from the
// lengths (Hiver I+0x2144, Automne 0x2140, Ete 0x213c, Printemps 0x1f58; the same layout from there in all four,
// read at each game's offsets): lengths +0..3, hover +4, lastHover +5, blink +6, one byte no code names +7, the
// four pens +8..0x27, the four colours +0x28..0x37, the four rectangles +0x38..0x77, 0x20 bytes no code names
// +0x78..0x97, a word only the scene reset writes (zero; Hiver 0x1001d04c, sa 0x10019e3c, se 0x10019a3c, sp
// 0x1001a012) +0x98, then Hiver two unnamed bytes, the others the fast-forward flag (sa +0x21da) and one unnamed
// byte, +0x9a..0x9b. The unnamed bytes hold the heap's byte (the interpreter is a `new` with no memset) until a
// store reaches one. Outside them (below the lengths, and from +0x9c: the script buffer, base, pc and resume pointers,
// then the interpreter's other fields, then past the interpreter) the byte view's (interp_bytes.hpp), which places
// each byte on what lies there. Reads and stores at I + offset; an unwritten unnamed byte or a byte the view cannot
// place is thrown (the error and state 6) with its class.
uint8_t choiceMenuByte(Game& game, uint32_t offset);
// (`how`: the byte view's InterpStore for a byte outside the menu's fields: op 1d's length store is an opcode's, whose
// store into the pc dword the step loop's store of its return replaces.)
void setChoiceMenuByte(Game& game, uint32_t offset, uint8_t value, InterpStore how = InterpStore::Plain);
uint32_t choiceMenuFields(Volume volume);  // the lengths' I offset

struct ChoiceState {
    // --- Called by other parts (keep these declarations; implement them in ops_choice.cpp) ---
    // Where the first option of the choice on screen is (frame coordinates), for nyan-cli's playall
    // driver. False when no option is shown.
    bool firstOptionCentre(const Game& game, int& x, int& y) const;
    // The choice snapshot (se/sa/sh FUN_10031050), taken by op 1b and op 5d.
    // (Read in the DLLs: op 1b in all three, op 5d in Hiver only, 0x10023022; Ete's and Automne's op 5d
    // have no call to it.)
    void snapshot(Game& game);
    // Window button 7: back to the previous choice (se/sa/sh FUN_10032390).
    void backToPreviousChoice(Game& game);
    // Whether the menu's sub-state 2 calls the window buttons (Hiver 0x1002787b..0x100278a1): always in Printemps;
    // in the others not at depth 0 while snapshot slot 0 holds the title's first script (the game's first menu).
    // The host's window-button presses and its resume points ask it (host.hpp).
    bool buttonsCalled(Game& game) const;

    // --- Also for other parts (added by the choice part) ---
    // The scene draw's choice block (Hiver FUN_10023d80 0x10024612..0x100248c7; sp 100204df..10020715, se
    // 100206bb..100208e8, sa 10020d5b..10020f88; draw-scene.md 3.8), called while the window is shown.
    void draw(Game& game);
    // The menu rebuilt in sub-state 2 after a restore (Hiver FUN_1002e950, sa FUN_1002a5e0, se
    // FUN_10029e50, sp FUN_10029a70; the same code): called by back-to-previous-choice (Hiver 0x10033276),
    // by the load screen for a saved state 7 (Hiver 0x1000dddd, sa 0x1000d3cd, se 0x1000d19d, sp
    // 0x1000ce8e) and by the quick load (Hiver 0x10030f50, sa 0x1002bed8, se 0x1002bd48, sp 0x1002b95f).
    void restoreMenu(Game& game);
    // The choice fields the scene reset clears (Hiver FUN_1001cf00 0x1001d002..0x1001d059: the texts, targets,
    // lengths, id, count, hover, sub-state and shown flag): the choice part's share of the interpreter reset
    // (Registry::reset) and of back-to-previous-choice's FUN_1001cf00. (Printemps' reset clears only three
    // option slots; its hook in registerChoice keeps the fourth.)
    void reset();

    // --- The menu (state 7, Hiver FUN_100277c0, sa FUN_100234c0, se FUN_10022d30, sp FUN_10022940) ---
    uint8_t subState = 0;  // I+0x1b2c (sp +0x1d00, se +0x1b28): 0 build, 1 show, 0x14 cursor glide,
                           // 2 hover/pick, 3 pick blink, 4 resolve
    // I+0x1b2d (sp +0x1d01, se +0x1b29): what the scene draw shows: 0 nothing, 1 the menu, 2 the menu
    // with the picked option blinking (its highlight drawn while `blink` is odd).
    uint8_t shown = 0;
    uint8_t id = 0;        // I+0x1b2e (sp +0x1d02, se +0x1b2a): op 1b's byte 2, the chosen-flag row
    uint8_t count = 0;     // I+0x1d40 (sp +0x1f14, se +0x1d3c)
    std::array<ChoiceOption, 4> options;
    // (Nyanroid's) the option window's unnamed bytes (OptionWindow::pads, in order) once a store has reached
    // them; -1 until then. No reset touches them.
    std::array<int16_t, 8> windowPads{-1, -1, -1, -1, -1, -1, -1, -1};
    // (Nyanroid's) the menu fields' unnamed bytes (choiceMenuByte: +7, +0x78..0x97, the reset's word +0x98..0x99,
    // +0x9a..0x9b in that order; Automne / Ete / Printemps' +0x9a is the fast-forward flag, not this) once stored;
    // -1 until then. The scene reset zeroes the word (reset()).
    std::array<int16_t, 37> menuPads = [] {
        std::array<int16_t, 37> a{};
        a.fill(-1);
        return a;
    }();
    uint8_t hover = 0;     // I+0x2148 (sp +0x1f5c, se +0x2140, sa +0x2144): option under the cursor, 1-based
    uint8_t lastHover = 0; // I+0x2149 (sp +0x1f5d, se +0x2141, sa +0x2145)
    uint8_t blink = 0;     // I+0x214a (sp +0x1f5e, se +0x2142, sa +0x2146): 100 ms steps of the pick blink
    // I+0x22a8 (sp +0x20a0, se +0x2284, sa +0x22a4): the DLL field TextState::lineEndStart also mirrors.
    // The text code only writes it; the blink (Hiver 0x100285a7) is its only reader, and no writer runs
    // between the pick (sub-state 2) and the blink, so the menu keeps its own copy.
    uint32_t blinkTime = 0;
    std::array<ChoiceRect, 4> rects;            // I+0x217c (sp +0x1f90, se +0x2174, sa +0x2178)
    // I+0x2798 + 4i (sp +0x28f4, se +0x2774, sa +0x2794). The menu indexes it with the option number and no bound:
    // layers[4] and [5] are I+0x27a8 / 0x27ac (sp +0x2904 / 0x2908, se +0x2784 / 0x2788, sa +0x27a4 / 0x27a8), the
    // quick save's thumbnail layer and the layer it destroys with it, which a menu of five or six options stores its
    // fifth and sixth layers into. Their colour / textX / textY are not theirs (the menu's arrays put option 4's
    // and 5's on rectangle 0 and colours 0..3: choiceMenuByte); only [0..3] use those fields. layers[6] and [7] are
    // the dwords after them, I+0x27b0 / 0x27b4 (sp +0x290c / 0x2910, se +0x278c / 0x2790, sa +0x27ac / 0x27b0): the
    // sprite sheet's and the flash layer's (SceneState::sheet / flash, the layer run's slots 27 / 28), which a menu of
    // seven or eight options stores its seventh and eighth layers into. Their `picture` is not used: what else those
    // dwords hold is SceneState::sheet / flash (optionPicture); their font layer, while one is there, is what the
    // sprite draw, the flash draw and every other user of the dword reaches (ops_scene.cpp fontSlotPicture,
    // drawRunXYWHAlpha).
    std::array<ChoiceOptionLayer, 8> layers;
    // The menu's two picture layers, loaded by the interpreter's constructor into 32 x 32 layers and hidden
    // (Hiver FUN_1001b840 0x1001bcaf / 0x1001bd0e; names read from the player's DLL at the first frame): the
    // frame sheet (I+0x2794; sp +0x28f0, se +0x2770, sa +0x2790) and the particle sheet (I+0x2790; sp +0x28ec,
    // se +0x276c, sa +0x278c). Shown (fn+0x3c(1)) in sub-state 1 and by restoreMenu, hidden in sub-state 4.
    Layer frameSheet, particleSheet;
    bool imagesLoaded = false;  // (Nyanroid's: the constructor's two loads were done)
    // The cursor glide (config + 0xce set) keeps its target and start in I+0x25f0..0x25fc (sp +0x274c..,
    // se +0x25cc.., sa +0x25ec..), the fields the quit dialog and the search's exit dialog use too: they
    // live in MiscState (glideTargetX..glideStartY). Its start time is the interpreter's shared
    // timestamp I+0x22a0 (sp +0x2098, se +0x227c, sa +0x229c; Interpreter::waitStart). MoveMouseCursor
    // is the core's (Game::moveMouseCursor).
    std::array<ChoiceParticle, 48> particles;
    uint32_t particleTime = 0;  // 0x10b2b22c (sa 0x10a43434, se 0x10a423a4, sp 0x104a6f08)
    // (The particles draw from the CRT rand, Game::rand, the one sequence the config screen shares.)
    // The hover and pick sounds go to the sound part's system SE object (SoundState::playSystemSe); the
    // pick's backlog line to TextState::backlog.

    // --- The snapshot stack (se/sa/sh); the depth is Interpreter::choiceDepth (I+0x509, se +0x505) ---
    std::vector<ChoiceSnapshot> snapshots = std::vector<ChoiceSnapshot>(64);
};

// Byte `at` of the snapshot stack (se / sa / sh), from its 64 resume offsets (Hiver / Automne S+0x423b4, Ete
// S+0x4236c) to the end of S, as the DLL's bytes: the snapshots' fields, in the tables' order (save-format.md 4.4;
// ops_choice.cpp). Past S: B, thrown. Printemps has no stack (its S ends four bytes after the window type).
uint8_t snapshotByte(const Game& game, uint32_t at);
void setSnapshotByte(Game& game, uint32_t at, uint8_t value);

}  // namespace nyan::ig
