#pragma once

// The text part's own state (ops_text.cpp): the fields its opcodes and states keep, with the
// Script.dll offsets they mirror. Owned by that part; Game holds one.
//
// Offsets are Hiver's (I = the interpreter DAT_10b2b4f4, S = the state object DAT_10b2b49c); the
// other games' are given where they differ: sp Printemps, se Ete, sa Automne. The text layers are D3D9Font
// layers (font.hpp's TextLayer) made, set up and cleared where the DLL does it, and the text loops, the
// redraws and the choice options draw on them through AppendTextA (appendText below) at the DLL's pens,
// with each game's own pitches, wraps and leftovers, the localisers' caves (Printemps, Ete, Automne) and
// Hiver's fan-patch detours (private notes innocentgrey-trace/draw-text-layout.md). This state also keeps
// the bytes each line put on the message layer, how many of them have been drawn and where the DLL started
// a new row.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/ig/font.hpp"
#include "nyan/ig/state_scene.hpp"
#include "nyan/ig/late.hpp"

namespace nyan::ig {

class Game;

// The LOGFONTs the interpreter's constructor fills (Hiver FUN_1001b840 1001c0cd..1001c3f3; sp 10018f8c..,
// se 10018abb.., sa 10018ebd..; draw-font.md 4.2), by the field Script.dll passes to "SetFont":
enum class LogFont : uint8_t {
    Text,    // I+0x27c0 (sp +0x2918, se +0x2798, sa +0x27b8), -26: the mode-0 message, the name, the options
    Page,    // I+0x281c (sp +0x2974, se +0x27f4, sa +0x2814), -24: the mode-1 page layer
    RubyH,   // I+0x8, -12: the ruby layers of window type 0
    RubyV,   // I+0x64, -12: the ruby layers of window type 1 (Printemps: any non-zero type)
    Panel,   // I+0x1528 (sp +0x16fc, se +0x1524), -18: op 62's layer
    // The save and load screens' slot text (sh load screen +0x1e8, 1000cb05; save screen 10017cfc..), -16, weight
    // 0x190. Not the interpreter's: each screen object holds its own.
    SaveSlot,
};
// What D3D9Font's SetFont (0x10001810) takes from that LOGFONT: lfHeight, lfItalic (0 in all) and the face
// (read from the player's Script.dll), with the charset D3D9Font itself passes to CreateFontW (0x80 in
// Hiver; 0 in Printemps, Ete and Automne, the localiser's edit at 0x10001876).
FontRequest logFont(const Game& game, LogFont which);
// The same as a constructor after Initialize copies it (the save / load screens' SaveSlot, the backlog's RubyH):
// the face from the DLL's string as the run has left it (the older games' .add is writable: Game::liveFace).
FontRequest liveLogFont(const Game& game, LogFont which);

// A D3D9Font layer as the text code makes it (CreateLayer(L"D3D9Font", 0, 0, w, h) in buffering mode 3,
// FillRectLayer(layer, NULL, 0), +0x24(x, y), +0x3c(1), "SetFont"(font)): shared with the choice and misc
// parts (ops_text.cpp). No *Alpha export is ever called on a text layer (draw-scene.md 1): it draws at
// D3D9Layer's initial alpha 0xff.
std::shared_ptr<TextLayer> makeTextLayer(Game& game, int width, int height, LogFont font);
// The same with the LOGFONT a screen's constructor copied (its face from the DLL's string as the run left it:
// Game::liveFace).
std::shared_ptr<TextLayer> makeTextLayer(Game& game, int width, int height, const FontRequest& font);

// The interpreter constructor's interface layers (the window, its frame, the bar, the card sheet, the gauge, the
// cursor strip, the message and name text layers), which Nyanroid makes at Initialize or on the first frame: made now
// if they are not yet (op 9c / op 48 replace or destroy them as the PC's constructed ones).
void ensureTextInterface(Game& game);

// AppendTextA (Hiver FUN_100088f0, Printemps FUN_100085d0, Ete FUN_100084a0, Automne FUN_10008680; the same
// code in all four): `text` up to its first NUL (the loops pass a 2-byte unit) converted from Shift-JIS
// (appendTextWide: a conversion that throws ends the game, one that reads unsettled stack bytes is the error and
// state 6) and, when there is a layer, "SetTextPos"(x, y), "SetShadowColor"(0x10101), "SetTextColor"
// (colour), "AddText", "GetTextPos" (FUN_100089b0); (x, y) become the pen it returns. In Hiver as installed
// it goes through the fan patch's detour (d3d9 FUN_1001d780): the column I+0x2218 zeroed, the name layer's
// colour made 0x5b85, the font's vertical flag cleared, and while the window type is 1 the call drawn at
// (y + 2, 50 + 32 * ((1200 - x) / 42)) with (x, drawn end x - 2) returned and the drawn end kept for the
// page spinner (TextState::fanPenX / fanPenY). The text and choice parts' every AddText goes through here.
// `picture`: for the interpreter's font slots (the name and message layers, the option layers), the picture D3D9Layer
// op 9c may have put in the slot in place of the font layer (`layer` then null; TextState::messagePicture): the
// worker's five commands go to D3D9Layer's command function (L:0x100020c0), which knows none of them and returns 0
// (L:0x1000247c): nothing is drawn and the pen comes back as (x, y), as for no layer; the fan patch's detour reads
// [layer + 0x150] past the picture's malloc(0xcc) block (B).
void appendText(Game& game, const std::shared_ptr<TextLayer>& layer, uint32_t colour, int32_t& x, int32_t& y,
                std::string_view text, const Layer* picture = nullptr);

// What one text line put on the message layer: the bytes AppendTextA was given two at a time, how many
// of them have been drawn, and where the DLL moved the pen to a new row (after a '＄' 81 90 pair or an
// automatic wrap). A line of a mode-1 page starts on a new row too (the line end moves the pen).
struct TextLine {
    std::string text;            // the DLL's buffer (NUL-padded as it copied it); drawn up to its first NUL
    uint32_t shown = 0;          // bytes [0, shown) were drawn (follows TextState::index; '<' / ruby bytes included)
    std::vector<uint32_t> rows;  // byte offsets where a new row starts (in drawing order)
    // Every line of a mode-1 page after the first starts on a new row (the page loop's line end and op 0c's
    // redraw move the pen); an ADV line starts at the layer origin (sub-state 0 resets the pen).
};

// A ruby (furigana) FUN_100239a0 made (Nyanroid's record; TextState::rubyWords holds what the DLL keeps): 20 slots
// at I+0xc0 (positions I+0x110 / +0x114), counter I+5.
// The layer is CreateLayer(L"D3D9Font", 0, 0, len * 12, 12) in window type 0 (font RubyH) or (12, len *
// 12) in type 1 (RubyV) (sh 10023ab0..10023c95); none for an empty ruby. The ruby is drawn on the slot's
// layer two bytes per AppendTextA from pen (0, 0) in colour 0 (10023c98..10023ce9).
struct RubyLayer {
    std::string text;      // the ruby buffer's strlen bytes: those between the second '<' and '>' (0x80 or more run on)
    uint32_t line = 0;     // the TextState::page entry it belongs to
    uint32_t baseBegin = 0;  // the base text: from after the first '<' ...
    uint32_t baseEnd = 0;    // ... to the second '<'
    uint8_t slot = 0;      // I+5 when it was made
    std::shared_ptr<TextLayer> layer;  // I+0xc0 + 4 * slot
    // Its position I+0x110 / +0x114 + 8 * slot, from the pen anchors (TextState::rubyAnchor*): type 0
    // (x_r, anchor I+2), type 1 (anchor I+2 + 0x18, x_r + 0xe), x_r = (s16)(((s16)I+6 - (s16)I+0) >> 1) -
    // (len / 2) * 6 + I+0 (sh 10023a57..10023a75, 10023ab6..10023ad3, 10023bad..10023bc1). The window draw adds
    // (0x154, 0x23c) in type 0.
    int32_t x = 0, y = 0;
};

// One backlog entry: three parallel arrays of 0x100-byte slots in S (text S+0x192c, name S+0x1192c,
// voice S+0x2192c; sp S+0x18d8 / +0x118d8 / +0x218d8, se S+0x18e4 / +0x118e4 / +0x218e4). Each array is
// 0x10000 bytes (256 slots) though only 250 are used. The bytes are kept as the DLL copied them. The
// interpreter reset clears all 256 slots and the count (Hiver FUN_1000bd70 1000bdde..1000be3c).
struct BacklogEntry {
    // The text slot's bytes, trailing zeros dropped: byte 3 + 1 bytes of the line (the fan patch in Hiver: strcpy_s
    // of its <= 255-byte copy), the pick's strcat_s line, or what a variable store or another line's overrun (a
    // count past 255 or a long name, ops_text.cpp backlogWrite) put there. Read it up to its first NUL.
    std::string text;
    // The name slot's bytes, trailing zeros dropped: the speaker name as the line copied it (memset, then strlen + 1
    // bytes of I+0x624, sh 1001f1b8..1001f231), or what a variable store (Game::writeVar on the backlog block) put
    // over it. Read it as the DLL does, up to its first NUL (readName on the name column), not as a whole string.
    std::string name;
    // The voice slot's bytes, trailing zeros dropped: the 0x80 bytes of the voice name I+0x277 (sp 0x100 of I+0x2cf)
    // as the line copied them, or what an op 12 / 9c with a slot byte below -1 (storeName) or a variable store put
    // over them.
    std::string voice;
};

struct TextState {
    // --- Called by other parts (keep these declarations; implement them in ops_text.cpp) ---
    // TextClear on the message and name layers (op 1c's window redraw uses it). Nyanroid's version also
    // runs the ruby reset FUN_10023d20 first, as every DLL site that clears both layers does.
    void clearWindow(Game& game);
    // The message window's buttons (Hiver FUN_10025600), called by the text state, the choice state
    // (7) and the click wait (0x12).
    void windowButtons(Game& game);
    // Their twin for the search state (Hiver FUN_10025c00).
    void searchWindowButtons(Game& game);

    // --- Also for other parts (see the comments in ops_text.cpp) ---
    // The message-window redraw op 1c, the choice screen and FUN_1002e950 call (Hiver FUN_1002eef0, sp
    // FUN_10029e20, se FUN_1002a200, sa FUN_1002a990): ruby reset, TextClear both layers, the pending
    // name, then I+0x524 drawn whole. No sub-state change.
    void redrawMessage(Game& game);
    // Op 1c's backlog-name redraw (Hiver FUN_1002f5f0, sp FUN_1002a520, se FUN_1002a900, sa FUN_1002b090).
    void redrawBacklogName(Game& game);
    // The page redraw (Hiver FUN_1002f250, se FUN_1002a560, sa FUN_1002acf0, sp FUN_1002a180): the last
    // I+0x628 backlog lines laid out again on the mode-1 page; ends in text sub-state 3.
    void redrawPage(Game& game);
    // The ADV redraw a load uses (Hiver FUN_1002f720): the name and I+0x524 whole; ends in sub-state 3.
    void redrawLine(Game& game);
    // A load into an op-54 wait (Hiver FUN_1002eeb0): wait sub-state 1, mode 2, both timers now.
    void resumeClickWait(Game& game);
    // The text share of FUN_1001cf00 (Hiver; Ete FUN_100198f0, Automne FUN_10019cf0, the text stores of
    // Printemps FUN_10019db0): window type 0, a fresh mode-0 text layer, the ruby layers, the speaker name
    // freed, both layers cleared, the page counter. Back-to-previous-choice runs it on its own.
    void clearScene(Game& game);
    // The text part's share of the interpreter reset (Hiver FUN_1001d470 with FUN_1001cf00 / FUN_1000bd70;
    // run by Game::resetInterpreter through Registry::reset): clearScene(), the backlog (FUN_1000bd70), then
    // FUN_1001d470's window, fade, icon and card bytes. (The voice name is the sound part's, the
    // interpreter's core bytes the core's.)
    void reset(Game& game);
    // The window-layer half of the rebuild after a fast-forward or a load (Hiver FUN_1002ddc0
    // 1002e63a..1002e91e): the window image and the text layer for the current window type.
    void rebuildWindowLayers(Game& game);
    // Hiver's new game (FUN_1001d380): the mode-0 window image and the window frame loaded again.
    void reloadWindowImages(Game& game);
    // The scene draw's message-window block (Hiver FUN_10023d80 10023ffc..10024612; sp FUN_1001fca0
    // 1001ff0f.., se FUN_1001fd90, sa FUN_10020430; draw-scene.md 3.6, 3.7): while I+0x1f1 is set, the window
    // by type with its name, message and ruby layers, the scene's extra picture (type 0) and the skip / auto
    // indicators. The scene draw calls it while the window is shown (I+0x2245).
    void drawWindow(Game& game);
    // The quick-save card and the quick-load card or dialog after the choice menu and the search bar
    // (Hiver 10024aee..10024ff2; draw-scene.md 3.10, 3.11, 8.6), with their animation on the clock.
    void drawCards(Game& game);
    // Pieces of the bar other draws share (draw-scene.md 3.6 item 3, 3.7, 3.9): Hiver's 13 bar sprites
    // (FUN_100254b0) and the skip / auto indicators (each only while its byte is 1).
    void drawBarSprites(Game& game);
    void drawIndicators(Game& game);

    // --- The text window's layers (op b6 FUN_10023590, the interpreter ctor FUN_1001b840) ---
    uint8_t windowType = 0;  // S+0x423b0 (sp S+0x4295c, se S+0x42368): 0 ADV, 1 full-screen page, 2 none
    // Picture layers (32 x 32 D3D9Layers given a picture by LoadImageLayer; draw-text-layout.md 4):
    Layer window;       // I+0x2770 (sp +0x28cc, se +0x274c, sa +0x276c): the ADV or page window (op b6)
    Layer windowFrame;  // I+0x2774 (sp +0x28d0, se +0x2750, sa +0x2770): the frame, drawn at (0, 0x1a4) 0x500 x 0x12c
    Layer bar;          // I+0x2778 (sp +0x28d4, se +0x2754, sa +0x2774): the button bar sheet (rows y 0, 0x14, 0x28)
    Layer cardSheet;    // I+0x277c (sp +0x28d8, se +0x2758, sa +0x2778): op 35's icon, the quick save / load cards
    Layer gauge;        // I+0x2784 (sp +0x28e0, se +0x2760, sa +0x2780): the gauge, nine 0x54 x 0x68 frames
    Layer cursorStrip;  // I+0x2788 (sp +0x28e4, se +0x2764, sa +0x2784): the 29-frame wait cursor strip
    // D3D9Font layers (null: none). The message layer: mode 0 0x280 x 200 (sp/se/sa 0x384 x 200) at (4, 4)
    // with LogFont::Text, mode 1 0x500 x 0x2d0 at (0, 0) with LogFont::Page; the name layer 0xfa x 0x24 (Hiver
    // as installed 0xfa x 0x30, the fan patch's memory_patcher; sp/se/sa 0xfa x 0x32) with LogFont::Text.
    std::shared_ptr<TextLayer> message;  // I+0x278c (sp +0x28e8, se +0x2768, sa +0x2788)
    std::shared_ptr<TextLayer> nameLayer;  // I+0x2780 (sp +0x28dc, se +0x275c, sa +0x277c)
    // What else those two dwords may hold: a picture D3D9Layer op 9c put there (its slots 18 and 15 of the layer run,
    // ops_scene.cpp: DestroyLayer of the font layer, then CreateLayer(L"D3D9Layer", 0, 0, 32, 32), the picture loaded,
    // hidden), the font field then null; neither: NULL (op 48 on those slots; op b6's type 2 for the message layer).
    // Every reader in the four DLLs does what it does on any layer: DestroyLayer where the DLL makes the font layer
    // again (the message layer: the scene clear, op b6, the rebuild; the name layer is made only by the constructor,
    // so its picture stays), the font commands (TextClear, SetTextPos, AddText ...) go to D3D9Layer's command
    // function, which ignores them, AppendTextA as appendText says, DrawLayerXY draws it only while shown (drawTextXY).
    // The text part's own +0x3c(1) calls on these dwords follow a CreateLayer; op bf on the run's slot 15 / 18 (armed
    // by op 72 there: sh 1002127f..10021290) shows the picture (ops_scene.cpp showRunLayer). Every reader tests the
    // pointer for NULL first but the fan patch's AppendTextA detour (A).
    Layer messagePicture;  // I+0x278c (exists: the slot holds this picture)
    Layer namePicture;     // I+0x2780
    bool interfaceLoaded = false;  // (Nyanroid's: the ctor's layers were made, at Initialize)

    // --- The line (op 00, op 3f) and the speaker ---
    bool hasText = false;     // I+0x21f0 is non-null (sp +0x2004, se +0x21e8, sa +0x21ec)
    std::string line;         // I+0x21f0: the heap copy (byte 3 bytes + NUL; Hiver's fan patch strlen + 1)
    std::string currentLine;  // I+0x524 (sp +0x6f8, se +0x520): the line up to its NUL, at most 0x100 bytes
    // The buffer's bytes past currentLine's NUL (index currentLine.size() + 1 on; the entries before are not used), as
    // op 00's memset(0x100) before its copy (sh 1001f06a, sa 1001bcca, se 1001b85a, sp 1001bc6a; Hiver's op 3f
    // 1001f4fb), a restore's copy of the blob's 0x100 bytes (sh 1001b1bb..1001b1d9, sp 1001835a..10018379), back to
    // the previous choice's copy of the snapshot's (0x1003313f..0x10033147) or an overrun's store (the byte view,
    // interp_bytes.hpp) left them. The save writers and the snapshot copy all 0x100 bytes.
    std::array<uint8_t, 0x100> lineTail{};
    // The buffer holds known bytes: op 00, op 3f, a restore or a snapshot of a known one has filled it. Before, its
    // 0x100 bytes are the heap's (the interpreter is a `new` with no memset, and neither the constructor nor the
    // reset stores them): the byte view reads them as B.
    bool lineKnown = false;
    // The 0x100 bytes (currentLine, its NUL, lineTail), and their store back (currentLine to the first NUL).
    std::array<uint8_t, 0x100> lineBuffer() const;
    void setLineBuffer(const std::array<uint8_t, 0x100>& bytes);
    // Op 00's (op 3f's) memset and copy: the line, zeros after it.
    void setLine(std::string text);
    std::optional<std::string> name;  // I+0x624 (sp +0x7f8, se +0x620): the name a '＃' line set
    // The voice name I+0x277 (sp +0x2cf, 0x100 bytes; others 0x80) that op 27 writes, the backlog copies,
    // window button 2 tests and replays and every line end clears, is the sound part's (SoundState::names):
    // this part reads it with SoundState::voiceNameField and clears it with SoundState::clearVoiceName.
    uint8_t byte1f0 = 0;      // I+0x1f0 (sp +0x1c8): cleared at every line end; nothing in the DLLs sets it

    // --- The text loop (state 3) ---
    uint8_t sub = 0;          // I+0x2214 (sp +0x2028, se +0x220c, sa +0x2210): 0 start, 1 type, 2 unit delay, 3 end wait
    // (Late, late.hpp: neither the constructor nor the reset stores these; the loops, the redraws and the ops do.)
    Late<int32_t> column;     // I+0x2218 (sp +0x202c, se +0x2210, sa +0x2214): bytes on the current row
    Late<int32_t> length;     // I+0x221c (sp +0x2030, se +0x2214, sa +0x2218): strlen of the line
    Late<int32_t> index;      // I+0x2220 (sp +0x2034, se +0x2218, sa +0x221c): the next byte to draw
    Late<int32_t> colour;     // I+0x2234 (sp +0x2048, se +0x222c, sa +0x2230): AppendTextA's colour (always 0)
    // I+0x227e (sp +0x2076, se +0x225a, sa +0x227a): draw the rest at once. A byte: the loops store 0 / 1 and test it
    // against 0 (sh 1002905e / 10029a1f `CMP [I+0x227e],BL`, BL = 0), so an overrun's other value reads as set.
    Late<uint8_t> instant;
    // The name's pen as the ADV loop's start and the message redraw set it before drawing the name (sh 10028f6b /
    // 1002ef53: I+0x222c = x, I+0x2230 = y, I+0x2238 = 0; sp +0x2040 / 0x2044 / 0x204c, se 0x2224 / 0x2228 / 0x2230,
    // sa 0x2228 / 0x222c / 0x2234), only while a name is pending; nothing reads them.
    Late<int32_t> namePenX0, namePenY0, nameZero;
    uint8_t rubyOpen = 0;     // I+4: '<' seen on this line (0, 1, 2)
    uint8_t rubyCount = 0;    // I+5: ruby layers made
    uint32_t rubyBase = 0;    // (Nyanroid's: the byte after the first '<', for RubyLayer::baseBegin)
    // The pen anchors the ruby position is made from (u16): I+0 and I+2, the pen at the first '<' (the ADV
    // loop and its redraws: x and y - 12; the page loop and its redraw: y - 12 and x), and I+6, the pen at the
    // second '<' (ADV: x; page: y) (sh 10029270..1002928c, 10029a43..10029a59, 100292db / 10029c9b).
    // I+0 / I+2 the constructor zeroes (sh 1001c384 / 1001c389); I+6 only the second '<' stores (late.hpp: the
    // heap's bytes before; the builder reads it only after that '<').
    uint16_t rubyAnchor0 = 0, rubyAnchor2 = 0;
    Late<uint16_t> rubyAnchor6;
    Stamp unitStart;          // I+0x22a4 (sp +0x209c, se +0x2280, sa +0x22a0): the last unit's time
    Stamp lineEndStart;         // I+0x22a8 (sp +0x20a0, se +0x2284, sa +0x22a4): set at the line end and by op 54
    Stamp autoStart;          // I+0x22ac (sp +0x20a4, se +0x2288, sa +0x22a8): the auto-mode timer's start
    int32_t pageLines = 0;    // I+0x628 (sp +0x7fc, se +0x624): lines on the current mode-1 page
    // The pen I+0x2224 / +0x2228 (sp +0x2038 / +0x203c, se +0x221c / +0x2220, sa +0x2220 / +0x2224): set by op
    // b6, op 4c, the loops' line starts and breaks and the redraws, and moved by every AppendTextA of the
    // message and name layers. The page spinner is drawn from it. Nothing else resets it (not the scene
    // reset, the rebuild or the interpreter reset: sh's writers are the loops, the redraws, ops b6, 4c, 0c).
    Late<int32_t> penX, penY;  // (late)
    // Hiver as installed: the drawn end pen of the last AppendTextA in window type 1, which the fan patch's
    // AppendTextA detour saves (d3d9 0x10040db0 / 0x10040db4, FUN_1001d780) and its "DrawSpinner" detour
    // (FUN_1001d870) draws the page spinner at: appendText sets it.
    int fanPenX = 0, fanPenY = 0;

    // What the message and name layers hold since their last TextClear.
    std::vector<TextLine> page;     // the message layer (one line in ADV, the page in mode 1)
    // The name drawn last on the name layer (Nyanroid's record; nothing in the engine reads it). FUN_1002f5f0
    // (op 1c's backlog-name redraw) draws over what FUN_1002eef0 drew there without a TextClear: the layer
    // keeps both in its pixels, this record only the last.
    std::string nameShown;
    std::vector<RubyLayer> rubies;  // the rubies made since the reset (FUN_10023d20), one per slot
    // The DLL's ruby arrays as dwords, I+0xc0 + 4 i: [0, 20) the layers of slots 0..19, then x and y of slots 0..19
    // (I+0x110 + 8 k / +0x114 + 8 k). Slot k's layer is dword k for any k, so slots 20..59 take their layers from the
    // positions (ops_text.cpp rubyDword); a dword holds a number or a ruby layer's pointer.
    struct RubyWord {
        int32_t value = 0;                 // a position (0 with a layer)
        std::shared_ptr<TextLayer> layer;  // a layer's pointer stored here
        bool zero() const { return value == 0 && !layer; }
    };
    std::array<RubyWord, 60> rubyWords{};
    // The dwords from I+0x1b0 on (slot 60 on) lie on other fields of the interpreter, which the byte view holds
    // (interp_bytes.hpp): a ruby's number goes there through it (ops_text.cpp setRubyDword).

    // The wait cursor (FUN_10025270 / FUN_100252e0, the fan patch's "DrawSpinner" for the latter), drawn
    // from cursorStrip by the state functions: fixed at (0x424, 0x294); the page spinner at the pen + (-3,
    // 0x15) in Hiver's own code, the pen + (5, 0) in sp/se/sa, (fanPenX, fanPenY) in Hiver as installed.
    Late<uint8_t> cursorFrame;  // (late) I+0x223c (sp +0x2050, se +0x2234, sa +0x2238): 0..28, 32 x 32 cells
    uint32_t cursorStamp = 0;   // global 0x10b2b508 (sp 0x104a71c4, se 0x10a42668, sa 0x10a4370c)

    // --- The window's visibility ---
    uint8_t windowVisible = 0;         // I+0x1f1 (sp +0x1c9): the window block is drawn while non-zero
    uint8_t windowVisiblePending = 0;  // I+0x1f2 (sp +0x1ca): op 14's commit copies it to I+0x1f1
    uint8_t plainBg = 0;               // I+0x1f3 (sp +0x1cb): op 40 mode 2 clears it; no reader but saves
    uint8_t plainBgPending = 0;        // I+0x1f4 (sp +0x1cc): ops 0f / 10 write it

    // --- Op 4d: the page window fade (state 0x29, sp/se/sa 0x28) ---
    // The first four only op 4d and the fade state store (no constructor or reset store: sh 10023916 / 10023934 /
    // 10023948 / 10023979, 1003076c..1003083b): late members (the heap's bytes before, interp_bytes.hpp).
    Late<uint32_t> fadeDuration;  // I+0x62c (sp +0x800, se +0x628)
    Late<uint8_t> fadeSub;        // I+0x630 (sp +0x804, se +0x62c)
    Late<int32_t> fadeAlpha;      // I+0x634 (sp +0x808, se +0x630): the window image and menu bar's alpha
    Late<int32_t> fadeFull;       // I+0x638 (sp +0x80c, se +0x634): config window opacity * 255 / 100 (no reader)
    uint8_t fadeDirection = 0;  // I+0x63c (sp +0x810, se +0x638): 0 out, 1 in
    uint8_t fadeActive = 0;     // I+0x63d (sp +0x811, se +0x639): the page draw shows the fade, not the text

    // --- Op 35: the icon flash (drawn from cardSheet at (0x46e, 0x1a9), 0x78 x 0x74) ---
    uint8_t iconVariant = 0;    // I+0x4fc (sp +0x6d2, se +0x4fa): 1 source x 0x78, 2 source x 0, at source y 0x32
    Stamp iconStart;            // I+0x500 (sp +0x6d4, se +0x4fc)
    int32_t iconAlpha = 0;      // I+0x504 (sp +0x6d8, se +0x500)
    uint8_t iconPhase = 0;      // I+0x508 (sp +0x6dc, se +0x504): 0 in 300 ms, 1 hold 500 ms, 2 out 300 ms
    uint16_t lilyFrame = 0;     // I+0x4fa (sp +0x6d0, se +0x4f8): the gauge frame from variable 100

    // --- Op 54: the click wait (state 0x12) ---
    uint8_t clickWaitMode = 0;  // I+0x1e9 (sp +0x1c0): 0 plain, else the cursor; 2 (Hiver) buttons and backlog

    // --- The window buttons (FUN_10025600; 13 rectangles at I+0x24c8, sp 12 at I+0x2634) ---
    uint8_t hovered = 0;        // I+0x227c (sp +0x2074, se +0x2258, sa +0x2278): 1-based, 0 none or disabled
    uint8_t hoveredBefore = 0;  // I+0x227d
    // Nyanroid's (no DLL byte): a window button the host presses for the player (host.hpp requestWindowButton), by
    // the action's number in Hiver's numbering (4 skip, 5 auto, 12 settings, 13 the exit menu). The buttons' next
    // run takes it as a click on that button would be taken, under the same rules, then clears it; `hostButtonWaits`
    // keeps it over frames in which the buttons do not run (else the host drops it after one frame).
    uint8_t hostButton = 0;
    bool hostButtonWaits = false;
    // With 13: the exit menu it opens picks "Return to Title" (BootScreens::exitMenuHostPick; host.hpp
    // hostReturnToTitle).
    bool hostTitlePick = false;
    // Buttons 4 / 5 write these two and nothing in any of the four DLLs reads them (each has those two
    // stores only).
    // Neither the constructor nor the reset stores them, so until the first button 4 / 5 they hold the heap's bytes
    // (the interpreter is a `new` with no memset): late (late.hpp). Op 9c's and op 48's slot -4 reads the start time
    // as a dword (ops_scene.cpp, through the byte view). Not reset, not saved: I's bytes outlive the reset and no save
    // holds them.
    Late<uint8_t> modeIndicator;  // I+0x2738 (sp +0x2894, se +0x2714, sa +0x2734): set to 0
    Stamp modeIndicatorStart;     // I+0x2734 (sp +0x2890, se +0x2710, sa +0x2730): timeGetTime()
    // (The click sound every button but 2 plays is the sound part's system SE object: SoundState::playSystemSe.)
    // Quick save (button 8, sp 7): the card animation in the scene draw (Hiver 10024aee).
    uint8_t quickSavePhase = 0; // I+0x2246 (sp +0x205a, se +0x223e, sa +0x2242)
    // (The thumbnail layer I+0x27a8, sp +0x2904, se +0x2784, sa +0x27a4, is ChoiceState::layers[4]; FUN_10030bd0
    // draws the frame layer into it as it stands then: Game::frameLayerCapture.)
    Stamp quickSaveStart{Stamp::Kind::Zero};  // (the constructor's zero) I+0x2248 (sp +0x205c, se +0x2240, sa +0x2244)
    std::array<int32_t, 5> quickSaveCard{};  // I+0x224c alpha, +0x2250 x, +0x2254 y, +0x2258 w, +0x225c h
    // The card's x, y, w and h have been stored (the alpha is the constructor's and the reset's): button 8 (sh
    // 10025a78..10025a8a) or the card's steps (10024b7b..).
    bool quickSaveCardSet = false;
    // Quick load (button 9, sp 8): what the button writes for state 0x1c (Hiver FUN_10030850).
    uint8_t quickLoadPhase = 0;   // I+0x2260 (sa +0x225c): the card animation (sa, sh only)
    Stamp quickLoadStart{Stamp::Kind::Zero};  // (the constructor's zero) I+0x2264 (sa +0x2260)
    std::array<int32_t, 5> quickLoadCard{};  // I+0x2268 alpha, +0x226c x, +0x2270 y, +0x2274 w, +0x2278 h
    bool quickLoadCardSet = false;  // its x, y, w and h stored (the card's steps, sh 10024e01..)
    uint8_t quickLoadFlag = 0;    // sp I+0x271a, se I+0x259a: set to 1 by the button (no animation there)
    uint8_t quickLoadStep = 0;    // I+0x25bf (sp +0x271b, se +0x259b, sa +0x25bb): state 0x1c's sub-state;
                                  // the animation's end sets it to 1 (sa, sh)
    // Late (late.hpp): no constructor or reset stores these; Automne's are only button 9's zeros (sa 10021dcc / 10021dd2).
    Late<int32_t> quickLoadA;  // I+0x25e4 (sp +0x2740, se +0x25c0, sa +0x25e0)
    // I+0x25ec (sp +0x2748, se +0x25c8): state 0x1c's timeGetTime (Hiver's fade, sp / se's dialog); Automne's +0x25e8
    // is only button 9's zero, read by nothing.
    Stamp quickLoadB;
    // sp / se's quick-load dialog (state 0x1c, sp FUN_1002aea0; draw-scene.md 8.6): the hovered button (sp
    // I+0x271d, se I+0x259d), the second alpha (sp I+0x2744, se I+0x25c4) and the two button rectangles (sp
    // I+0x2720 / +0x2730, se I+0x25a0 / +0x25b0; step 0 sets them). State 0x1c has no frame function yet.
    Late<uint8_t> quickLoadHover;  // (late, as the rest of the dialog's fields)
    Late<int32_t> quickLoadA2;
    std::array<std::array<int32_t, 4>, 2> quickLoadRects{};
    bool quickLoadRectsSet = false;  // the rectangles' first store (step 0's SetRects) has run: before it, the heap's

    // --- The backlog (S+0x1928 count; sp S+0x18d4, se S+0x18e0) ---
    // Any int32: a variable store on the backlog block (Game::writeVar) or a save puts what it likes there, and every
    // reader takes it as the PC does (32-bit wrapping arithmetic, the slot at (count SHL 8) with no bound).
    int32_t backlogCount = 0;
    // The line's INC dword [S+0x1928] (sh 1001f335, 1001f762, 10029045, the page loop's
    // 100299b1..100299f2, the choice's 10028806): it wraps.
    void countBacklogLine() { backlogCount = static_cast<int32_t>(static_cast<uint32_t>(backlogCount) + 1u); }
    std::array<BacklogEntry, 256> backlog{};
};

}  // namespace nyan::ig
