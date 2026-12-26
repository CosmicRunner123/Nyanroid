#pragma once

// The misc part's own state (ops_misc.cpp): the search screen (Hiver), the notebook's data, ops 62..64,
// the movie (state 0x1a) and the staff credits, with the Script.dll offsets they mirror. Offsets are
// Hiver's interpreter I (DAT_10b2b4f4) unless a game is named; Automne's are the same, Ete's are
// Automne - 4 and Printemps' Automne + 0x1d4 for the search / op 62..64 block (op_5e.md), and per array
// below for the notebook. Owned by that part; Game holds one. Its draws (Hiver's search bar in the scene
// draw, the movie layer and the credits in the per-frame draw's screen switch) go into the frame's list.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/ig/font.hpp"
#include "nyan/ig/state_scene.hpp"
#include "nyan/ig/late.hpp"

namespace nyan::ig {

class Game;

// A Himorogi layer this part creates: CreateLayer(w, h), then an image (LoadImageLayer) or a fill
// (FillRectLayer); the scene part's Layer (state_scene.hpp), with its position, visible flag and alpha.
using MiscLayer = Layer;

struct MiscRect {
    int left = 0, top = 0, right = 0, bottom = 0;  // SetRect order
};

// The search ("investigation") screen: ops 5d..61, 8b and Hiver's state 0x25 (FUN_1002fde0). Bytes are
// uint8_t so the ops' unchecked indices (61, 5f, 64) can reach them as the DLL's do. The interpreter is
// operator new'd with no memset (Hiver 1000a81d..1000a838); its constructor zeroes only +0x17a2..+0x17a4,
// +0x17a8, +0x17e4 and the layer pointers here (Hiver 1001b993, 1001c3f5..1001c44f; sa 10018783, 100191e5..;
// se 10018393, 10018de5..; sp 1001888c, 100192a5..), and Hiver's interpreter reset some more (MiscState::reset).
// Guess: 0 for the rest at the start (heap contents, as SaveData::byte813).
struct SearchState {
    uint8_t number = 0;     // +0x1788 (sp +0x195c, se +0x1784): op 5d's byte 2; the mask and script index
    uint8_t selected = 0;   // +0x1789: the hotspot clicked (mask value - 1), op 60's table index
    uint8_t byte178a = 0;   // +0x178a: zeroed by op 5e and the exit dialog (10030578); nothing reads it
    std::array<uint8_t, 20> flags{};  // +0x178b..+0x179e: op 61 sets, op 5f tests, op 5e clears
    uint8_t hover = 0;      // +0x179f: the mask value under the pointer (the cursor draw's frame, 10024ac5)
    uint8_t byte17a0 = 0;   // +0x17a0: zeroed only
    uint8_t sub = 0;        // +0x17a1: FUN_1002fde0's sub-state (0 set-up, 2 pointer, 3..6 and 10 the dialog)
    uint8_t cursorShown = 0;  // +0x17a2: the search cursor is up (SetMouseCursor(0x66) done)
    uint8_t active = 0;     // +0x17a3: the scene draw shows the window bar and the cursor (100248c9)
    uint8_t byte17a4 = 0;   // +0x17a4: no reader
    int32_t dword17a8 = 0;  // +0x17a8: no reader (0xff after a load, 1002ee7d)
    int32_t dword17ac = 0;  // +0x17ac: no reader (0x500 after a load)
    uint8_t dialogButton = 0;   // +0x17b0: the exit dialog's button (1 yes, 2 no / right click)
    std::array<MiscRect, 3> rects{};  // +0x17b4 (unused), +0x17c4 / +0x17d4 the dialog's two buttons
    int32_t dialogAlpha = 0;    // +0x17e4: the exit dialog's fade (0..255)
    int32_t dialogSlide = 0;    // +0x17e8: its 0..0x40 slide
    MiscLayer cursor;           // +0x17ec: the cursor picture, two 70 x 56 frames (1 over a hotspot)
    // +0x17f0, +0x17f4 (sp +0x19c4 / +0x19c8, se +0x17ec / +0x17f0): never created in Hiver; Printemps', Ete's
    // and Automne's op 8b load a picture into each (and the cursor's into +0x17ec), which nothing draws.
    MiscLayer layer17f0, layer17f4;
    std::vector<uint8_t> mask;  // DAT_10a49fb8: 0xe1000 bytes, 1280 x 720: the search's .msk file

    // --- What ops 5f, 61 and 64 reach with their unchecked indices (ops_misc.cpp, readWindow / writeWindow) ---
    // The interpreter bytes +0x170b..+0x188a (Ete -4, Printemps +0x1d4) that no code but op 61 writes and only
    // ops 5f / 64 read (padding and unused space between the fields above and PanelState's): index off - 0x170b.
    std::array<uint8_t, 0x180> loose{};
    // Which of them a store has reached (op 61's, or an overrun's through the byte view): the others hold the heap's
    // bytes (B to read, ops_misc.cpp searchReachByte).
    std::array<bool, 0x180> looseStored{};
    // Op 61's bytes in the layer-pointer dwords of the reach: 0 = op 62's +0x1784 (PanelState::layer; below op
    // 61's reach, so never written: ops 5f / 64 only read it), 1 = +0x17ec (cursor), 2 = +0x17f0, 3 = +0x17f4.
    // `written` has bit k for each byte k op 61 stored since the DLL last assigned the pointer; `value` holds
    // those bytes. A pointer so changed is not a layer: the DLL faults where it next uses it (DestroyLayer, the
    // cursor draw), which Nyanroid diagnoses there (pointerUsable).
    struct WildPointer {
        uint32_t value = 0;
        uint8_t written = 0;
    };
    std::array<WildPointer, 4> wild{};
    // The mask read overran its buffer into the engine's object pointers (loadMask): B, the engine's globals are
    // overwritten and what the frame does with them is not settled; the search state stops every time it runs from
    // then on.
    bool maskFault = false;
};

// The notebook's data (ops 5b, 66..6b, 6e, 78, 79, 7b..7d, b9). None of it is written by any shipped script. Its
// screen (state 9) is never entered in any of the four games (ops_misc.cpp's notebook block): only Printemps'
// save file reads it (FUN_100176e0; loaded back by FUN_10017ed0). It lives in the interpreter object, made once
// at Initialize and never freed or cleared before exit, so it lasts through new games and loads.
// Guess: it starts at 0. The interpreter is a `new` with no memset (sp 0x2a00, se 0x2880, sa 0x28a0, sh 0x28a8
// bytes), and neither its constructor (sp FUN_10018760, se FUN_10018240, sa FUN_10018630, sh FUN_1001b840) nor
// the interpreter reset (sp FUN_10019db0, se FUN_10019d60, sa FUN_1001a160, sh FUN_1001d470) writes these
// bytes, except mapFlags[215] in Hiver (I+0x4d0, 1001c4a9) and mapFlags[217] in the others (sp I+0x6a8
// 10019359, se 10018e99, sa 10019299), set to 0: on the PC the rest holds whatever the heap held.
struct NotebookState {
    // People tab: one byte per id. Hiver / Automne +0x640.., Ete +0x63c.., Printemps +0x814...
    std::array<uint8_t, 256> name{};      // +0x640 (op 66): non-zero = the name row is shown
    std::array<uint8_t, 256> portrait{};  // +0x740 (op 67): 0 = the blank portrait, else the id's
    std::array<uint8_t, 256> sex{};       // +0x840 (op 68): a strip row (y 0xe2 of the open entry)
    std::array<uint8_t, 256> job{};       // +0x940 (op 69): a strip row (y 0x10c)
    std::array<uint8_t, 256> relation{};  // +0xa40 (op 6a): a strip row (y 0x136)
    std::array<uint8_t, 256> variant{};   // +0xb40 (op 6b): the second number of the entry's .tx text
    std::array<uint8_t, 256> list{};      // +0xc40 (op 66): the ids in the order they were added
    uint8_t count = 0;                    // +0xd40: entries in `list` (u8, wraps)
    std::array<uint8_t, 256> isNew{};     // +0xd41: the "new" badge (ops 66, 67, 69, 6a, 6b set it)
    // Proof tab. Hiver / Automne +0xe41.., Ete +0xe3d.., Printemps +0x1015...
    std::array<uint8_t, 256> proofVariant{};  // +0xe41 (op 6e): the second number of the item's .tx text
    std::array<uint8_t, 256> proofList{};     // +0xf41 (op 6e)
    uint8_t proofCount = 0;                   // +0x1041
    std::array<uint8_t, 256> proof2{};        // +0x1042 (op 7b): a cell (48 rows a column)
    std::array<uint8_t, 256> acquisition{};   // +0x1142 (op 7c): a strip row (y 0xe2)
    std::array<uint8_t, 256> category{};      // +0x1242 (op 7d): a strip row (y 0x10c)
    std::array<uint8_t, 256> proofNew{};      // +0x1342 (op 6e)
    uint8_t correlation = 0;   // +0x1442 (op 78; sp +0x1616, se +0x143e): the chart picture's number
    uint8_t relationship = 0;  // +0x1443 (op 79): the second chart's number, 0 = that tab is off
    // Diary (op b9), one contiguous block as in the DLL: day D[0..99] at +0x1444, title T[0..99] at +0x14a8
    // (= diary[100..199]), the counter at +0x150c (= diary[200]) (sp +0x1618 / +0x167c / +0x16e0, se +0x1440 /
    // +0x14a4 / +0x1508). The op does not bound the counter: its stores past it reach the interpreter's next bytes,
    // through the byte view (ops_misc.cpp op b9).
    std::array<uint8_t, 0xc9> diary{};
    // Map tab (op 5b): 256 bytes at +0x3f9 (sp +0x5cf, se/sa +0x3f7); entries 1..20 unlock map points.
    // Hiver's entry 255 is I+0x4f8, Interpreter::creditsEnding (op 3a's byte), so it is not kept here.
    std::array<uint8_t, 256> mapFlags{};
};

// Ops 62..64: a removed feature (no script uses them; their states have no case).
struct PanelState {
    // +0x1784 (sp +0x1958, se +0x1780): op 62's 438 x 208 D3D9Font layer at (0, 0), its "SetFont" the
    // interpreter's LOGFONT I+0x1528 (LogFont::Panel). Nothing draws it.
    std::shared_ptr<TextLayer> layer;
    bool layerShown = false;   // its fn+0x3c(1)
    int32_t dword17fc = 0;     // +0x17fc, zeroed by op 62
    int32_t dword1800 = 0;     // +0x1800, zeroed by op 62
    uint8_t count = 0;         // +0x1804: op 62's byte 2
    uint8_t value = 0;         // +0x1805: op 63's byte 2
    uint8_t byte1806 = 0;      // +0x1806: zeroed by ops 62 and 63
    std::array<uint8_t, 5> results{};  // +0x1807..+0x180b: op 64's array (only the constructor writes it)
    uint8_t byte181b = 0;      // +0x181b, zeroed by op 62
};

// The movie (op b2; state 0x1a, FUN_10011980). The 0x10-byte object DAT_10b2b4c8 lives while the state is
// 0x1a (sp DAT_104a7184, se DAT_10a42628, sa DAT_10a436cc).
struct MovieState {
    int32_t number = 0;      // I+0x1b4: op b2's movie number (dword at +4, plus 1); 1 the opening. Printemps'
                             // movie end in replay mode (FUN_1000f720) zeroes it.
    bool exists = false;     // the object
    uint8_t sub = 0;         // object byte 0: 0 load, 1 play, 2 playing, 3 end, 4 back to the script
    uint32_t duration = 0;   // object +4: GetDuration (the front end may fill it; nothing reads it)
    uint32_t position = 0;   // object +8: GetPosition (likewise)
    MiscLayer layer;         // object +0xc: the "Movie" layer (CreateLayer 32 x 32; SetImage gives it the
                             // picture's size, loadMovieLayer), filled 0, with the .mpg
    bool shown = false;      // the layer's fn+0x3c: 0 when loaded, 1 when it plays (DrawLayer skips it until then)
    bool playing = false;    // "Play" called and no "Stop" yet
    bool complete = false;   // "IsComplete": set by MiscState::movieFinished
    uint32_t graphDuration = 0;  // what the layer's "GetDuration" returns: the front end's, from SetImage's graph
};

// LoadImageLayer with a movie (op b2's sub-state 0, Hiver's movie view's sub-state 10): Movie.dll's SetImage.
// The file is opened (a missing one is recorded) and, when its graph would connect (a .mpg holding an MPEG-1
// sequence header), the layer takes the decoder's picture size, (w + 15) & ~15 x (h + 3) & ~3; otherwise it
// keeps its CreateLayer size (32 x 32, transparent once filled 0). ops_misc.cpp.
void loadMovieLayer(Game& g, MiscLayer& layer, const std::string& path);
// The interpreter byte at Hiver offset `off` (Automne the same, Ete 4 lower, Printemps 0x1d4 higher) of ops 5f / 61 /
// 64's reach, +0x170b..+0x188a (ops_misc.cpp readWindow): its value, or why it is not known (B: a live layer
// pointer's byte, a byte no store has reached; C: an offset outside the reach). The byte view reads it for those
// offsets (interp_bytes.hpp) and stores through setSearchReachByte (op 61's store).
struct SearchReachByte {
    bool known = false;
    uint8_t value = 0;
    char cls = 'B';
    std::string why;
};
SearchReachByte searchReachByte(Game& g, int off);
void setSearchReachByte(Game& g, int off, uint8_t value);
// The first MPEG-1 sequence header's horizontal and vertical size in the file's first 64 KiB.
bool mpegSequenceSize(const RandomAccessFile& file, int& width, int& height);

// The staff credits (op b3; Hiver states 0x28 / 0x2a, the others 0x27 / 0x29). One object at a time
// (DAT_10b2b4e8 / DAT_10b2b4ec), created when the state is entered and freed when it is left.
enum class CreditsKind : uint8_t {
    None,
    Pages,          // sp/se/sa 0x27, se/sa 0x29, sh 0x2a: a background, pages faded in and out, a white veil
    HiverRoll,      // sh 0x28 (FUN_10016530): six backgrounds, four scrolling rolls, an end picture
    PrintempsRoll,  // sp 0x29 (FUN_100149c0): one background, five scrolling rolls, an end picture
};

// The paged credits' 0x24-byte object (sh 0x2a FUN_10017570; draw FUN_100174e0: DrawLayer(base), then
// page and white at (0, 0) 1280 x 720 with their alphas).
struct CreditsPages {
    int8_t sub = 0;        // byte 0: 0 white layer, 1 start, 2 pages, 3 hold, 4 fade out, 5 end
    int8_t phase = 0;      // byte 1: 0 load the background, 1 unveil it, 2 pages, 3 veil it again
    int8_t pagePhase = 0;  // byte 2: 0 load a page, 1 fade in, 2 hold, 3 fade out
    int8_t page = 0;       // byte 3: the page (its file is page + 1)
    int8_t base = 0;       // byte 4: the background number (the format's %02d)
    uint32_t t0 = 0;       // +0xc
    int32_t whiteAlpha = 0xff;  // +0x10: the white veil's alpha
    int32_t pageAlpha = 0;      // +0x14
    MiscLayer baseLayer;   // +0x18
    MiscLayer pageLayer;   // +0x1c
    MiscLayer white;       // +0x20: 1280 x 720 filled 0xffffffff
};

// Hiver's rolling credits, the 0x84-byte object of state 0x28 (draw FUN_10016120).
struct CreditsHiverRoll {
    int8_t sub = 0;    // byte 0: 0 load, 1 rolls and BGM, 2 timeline, 3 veil, 4 wait, 5 end
    int8_t step = 0;   // byte 1: the timeline step of FUN_10016ad0 (0..0x18)
    int8_t byte2 = 0;  // byte 2: cleared, never read
    int8_t roll = 0;   // byte 3: the rolls on screen (the draw moves it on, 0..3)
    int8_t base = 1;   // byte 4: the background drawn (1..6)
    int32_t rolling = 0;          // +8: 1 once the first veil is gone (the roll positions run)
    uint32_t t0 = 0;              // +0xc
    int32_t whiteAlpha = 0xff;    // +0x10
    int32_t endAlpha = 0;         // +0x1c: the end picture's alpha
    uint32_t stamp20 = 0;         // +0x20: stamped, never read
    int32_t dword24 = 0;          // +0x24: zeroed, never read
    std::array<int32_t, 4> rollPos{};     // +0x2c..+0x38: pixels scrolled (0..0xad0)
    std::array<float, 4> rollAt{};        // (Nyanroid's: rollPos before its division dropped the fraction, for smooth motion)
    std::array<uint32_t, 4> rollStart{};  // +0x40..+0x4c
    std::array<MiscLayer, 6> bases;       // +0x54..+0x68
    std::array<MiscLayer, 4> rolls;       // +0x6c..+0x78 (0x23c wide, drawn at x 0x44)
    MiscLayer endPicture;                 // +0x7c
    MiscLayer white;                      // +0x80
};

// Printemps' rolling credits, the 0x64-byte object of state 0x29 (draw FUN_10014470).
struct CreditsPrintempsRoll {
    int8_t sub = 0;      // byte 0: 0 load, 1 fade in, 2 roll, 10..14 the ending, 15 end
    int8_t roll = 0;     // byte 1: the rolls on screen (the draw moves it on, 0..5)
    int8_t variant = 0;  // byte 2: op b3's byte 3 (I+0x2719), never read
    int32_t dword4 = 0;  // +4
    uint32_t t0 = 0;     // +8
    std::array<uint32_t, 4> rollStart{};  // +0xc..+0x18: rolls 2..5
    int32_t baseAlpha = 0;   // +0x20
    int32_t whiteAlpha = 0;  // +0x24
    int32_t endAlpha = 0;    // +0x28
    std::array<int32_t, 5> rollPos{};     // +0x2c..+0x3c
    std::array<float, 5> rollAt{};        // (Nyanroid's: as CreditsHiverRoll::rollAt)
    MiscLayer baseLayer;     // +0x40
    MiscLayer endPicture;    // +0x44
    MiscLayer white;         // +0x48
    std::array<MiscLayer, 5> rolls;       // +0x50..+0x60 (0x118 wide, drawn at x 0xfa)
};

struct CreditsState {
    Late<uint8_t> variant;  // (late: only op b3 stores it) I+0x25bd (sp +0x2719, se +0x2599, sa +0x25b9): op b3's byte 3
    CreditsKind kind = CreditsKind::None;  // the object that exists (None: none)
    uint8_t stateValue = 0;                // the state it belongs to
    CreditsPages pages;
    CreditsHiverRoll hiver;
    CreditsPrintempsRoll printemps;
};

struct MiscState {
    SearchState search;
    NotebookState notebook;
    PanelState panel;
    MovieState movie;
    // Hiver's movie view (state 0x22; the view object DAT_10b2b51c's movie layer +0x114, screen-extras-b.md 3)
    // plays the same kind of Movie.dll layer: screen_views.cpp keeps it here, with MovieState's meanings, so that
    // the front end's player and movieFinished reach it (liveMovie). `exists` is the view object's (made by its
    // ctor, the whole struct reset by its dtor); `layer` is +0x114 (createLayer, loadImageLayer with the .mpg,
    // reset at DestroyLayer); `playing` from "Play" to "Stop"; `shown` its +0x3c; `complete` IsComplete; `position`
    // GetPosition. `sub` and `number` are not read by the player.
    MovieState viewMovie;
    CreditsState credits;

    // The search also writes I+0x1f1 / I+0x1f2 (the message window's draw switch and its pending copy):
    // Nyanroid keeps those bytes once, as TextState::windowVisible / windowVisiblePending, written there.
    // The system SE (DAT_10b2b4d4), the credits' BGM (DAT_10b2b4d0) and Automne 0x29's BGM fade are the
    // sound part's objects (SoundState::playSystemSe / playBgm / stopBgm, SoundState::bgm()).

    // The quit dialog's cursor-glide fields, which the search's exit dialog borrows (Hiver I+0x25f0..0x25fc;
    // sa +0x25ec.., se +0x25cc.., sp +0x274c..; only Hiver's search uses them here). (Himorogi's
    // SetMouseCursor / MoveMouseCursor are the core's: Game::setMouseCursor / moveMouseCursor.)
    // Late (late.hpp): no constructor or reset stores them.
    Late<int32_t> glideTargetX, glideTargetY, glideStartX, glideStartY;

    // The search state's load restore (Hiver FUN_1002ed00): the load code calls it for a saved state 0x25.
    void restoreSearch(Game& game);
    // The scene draw's search bar (Hiver only, FUN_10023d80 100248c9..10024ae5; draw-scene.md 3.9), called
    // while the window is shown: the 13 bar sprites, the skip / auto indicators and the search cursor.
    void drawSearchBar(Game& game);
    // The misc part's share of the interpreter reset (Hiver FUN_1001d470, Automne FUN_1001a160, Ete
    // FUN_10019d60, Printemps FUN_10019db0), run by Game::resetInterpreter through Registry::reset. It
    // touches no core field.
    void reset(Game& game);

    // --- Called by other parts and front ends (keep these declarations; implement them in ops_misc.cpp) ---
    // The movie layer a front end plays: op b2's (state 0x1a's object) while it exists, else the movie view's. The
    // two never live at once: each object goes in the exit pass of the frame its state is left.
    MovieState& liveMovie() { return movie.exists ? movie : viewMovie; }
    const MovieState& liveMovie() const { return movie.exists ? movie : viewMovie; }
    // Whether a movie (op b2's in state 0x1a, or the movie view's) is playing.
    bool moviePlaying() const;
    // The front end's movie decoder reached the end (Movie.dll's IsComplete turned true) of the live movie.
    void movieFinished(Game& game);
};

}  // namespace nyan::ig
