#pragma once

// The scene part's own state (ops_scene.cpp): the fields its opcodes and states keep, with the
// Script.dll offsets they mirror. Owned by that part; Game holds one.
//
// Offsets: "I+" is the interpreter object (Hiver DAT_10b2b4f4), "G+" the state object (Hiver
// DAT_10b2b49c). Hiver's offset comes first; Automne's is the same unless named, Printemps (sp) and
// Ete (se) are named where they differ (private notes innocentgrey-trace/op_XX.md, read in all four
// Script.dlls).

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "nyan/ig/draw.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/late.hpp"

namespace nyan::ig {

class Game;

// A Himorogi layer as Script.dll's code sees it: the pointer (null or not), what LoadImageLayer put
// in it, its size, its position, its visible flag and its alpha. D3D9Layer (the class every Script.dll
// layer is in buffering mode 3; L:InitTemplate 0x10001040, draw-himorogi.md 2.2): CreateLayer(name, x, y,
// w, h) gives a w x h layer at (x, y) (+0x24, +0x30), visible (+0x88 = 1), alpha 0xff (+0x90, L:0x1000106e);
// +0x28 / +0x2c return the position and +0x34 / +0x38 the size (DrawLayer draws with them); +0x3c(layer,
// v) sets the visible flag every DrawLayer* export tests (+0x40); DrawLayerXYWHAlpha stores the alpha's
// low byte (+0x44, L:0x100014a0) before it draws, and only when it draws.
struct Layer {
    bool exists = false;     // the pointer is non-zero
    std::string image;       // the path LoadImageLayer was given ("bgimage/<name>"); "" for none
    bool loaded = false;     // the file opened and its size was read: width / height are the picture's
    int width = 0;           // +0x34 (layer+0x7c)
    int height = 0;          // +0x38 (layer+0x80)
    int32_t x = 0, y = 0;    // +0x24 / +0x28 / +0x2c (layer+0x74 / +0x78): CreateLayer's (0, 0) unless moved
    bool visible = true;     // +0x3c / +0x40 (layer+0x88)
    uint8_t alpha = 0xff;    // layer+0x90, the last DrawLayer*Alpha's
    bool filled = false;     // FillRectLayer(layer, NULL, fillColour) was called (colour layers)
    uint32_t fillColour = 0; // 0xAARRGGBB (FillRectLayer's colour is ARGB: draw-himorogi.md 4)
    // The picture's file as LoadImageLayer read it, kept only where a later reader takes the texture's texels rather
    // than drawing it (loadImageLayer's `keepFile`: op 9c's slot 25, whose picture the quick save saves; save_data.cpp
    // pictureTexels). Null elsewhere: the renderer reads the picture by its name.
    std::shared_ptr<const Bytes> file;
    // DestroyLayer: the pointer zeroed.
    void reset() { *this = Layer{}; }
    // What the layer shows, for a draw: the picture LoadImageLayer read, else the FillRectLayer colour,
    // else nothing (a created layer whose picture did not load keeps its untouched texture).
    LayerSource source() const;
};

// Himorogi's layer exports as every part calls them (implemented in ops_scene.cpp).
// CreateLayer(NULL or L"D3D9Layer", 0, 0, w, h) after the DestroyLayer every creation site does first.
void createLayer(Layer& layer, int width, int height);
// LoadImageLayer(layer, path) (Himorogi 0x10005d40): a null layer returns at once; any picture found by
// OpenStream(path, 1) resizes the layer to its size; a missing one (recorded as missing), one D3DX cannot read, and a
// .mpg / .avi name (D3D9Layer's SetImage(path, 1) takes one byte of the name's string for the file) leave an empty
// texture of size 0 x 0 (draw-layer.md 6.1). `keepFile`: the picture's bytes are kept in Layer::file.
void loadImageLayer(Game& game, Layer& layer, const std::string& path, bool keepFile = false);
// The layer run's dword k (-2..28: the slots, the scene's, the interface's and the menu's layers, ops_scene.cpp
// layerOfRun) as the tween ops reach it (ops 72 / 73 / bf / c0, ops_anim.cpp), read as it is, nothing taken out of it:
// runLayerSize, +0x34 (the width) or +0x38 (the height) of what it holds (a picture layer's image size, a D3D9Font
// layer's CreateLayer size, the quick save's thumbnail 0x8e x 0x50), 0 for NULL (the caller's JZ leaves the NULL in
// EAX); showRunLayer, +0x3c(p, 1) unless NULL; destroyRunLayer, `if (p) { DestroyLayer(p); p = 0; }` (op 48's);
// clearRunSlotName, memset(S's name buffer of slot k, 0, 0x80) (the name block's own bounds, storeName).
int32_t runLayerSize(Game& game, int k, bool height);
void showRunLayer(Game& game, int k);
void destroyRunLayer(Game& game, int k);
void clearRunSlotName(Game& game, int k, const char* site);
// FillRectLayer(layer, NULL, argb) (Himorogi 0x10006340): every texel of the texture this colour.
void fillLayer(Layer& layer, uint32_t argb);
// The layer's +0x3c(layer, v), called only on a non-null layer.
void setLayerVisible(Layer& layer, bool visible);
// The four DrawLayer* exports Script.dll imports (Himorogi 0x10005b00, 0x10005bd0, 0x10005c80, 0x10005ce0),
// with the frame layer as the target: each records the draw in the frame's list (Game::drawLayer) unless the
// layer is null or hidden. DrawLayer draws at the layer's position and size, DrawLayerXY at (x, y) with its
// size, DrawLayerXYWH with the eight numbers as given; all three with the layer's stored alpha.
// DrawLayerXYWHAlpha first stores the alpha's low byte in the layer, then draws with it.
void drawLayer(Game& game, const Layer& layer);
void drawLayerXY(Game& game, const Layer& layer, int32_t x, int32_t y);
void drawLayerXYWH(Game& game, const Layer& layer, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx,
                   int32_t sy, int32_t sw, int32_t sh);
void drawLayerXYWHAlpha(Game& game, Layer& layer, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx,
                        int32_t sy, int32_t sw, int32_t sh, int32_t alpha);
// DrawLayerXYWHAlpha of the layer run's dword 27 (the sprite sheet, I+0x27b0) or 28 (the flash layer, I+0x27b4): its
// picture (SceneState::sheet / flash) or the menu's font layer stored there (ChoiceState::layers[6] / [7]).
void drawRunXYWHAlpha(Game& game, int k, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx, int32_t sy,
                      int32_t sw, int32_t sh, int32_t alpha);
// The layer run's dword k (-2..28, ops_scene.cpp layerOfRun) as the byte view reads and stores it (interp_bytes.cpp):
// whether it is non-null (a layer, a font layer or a picture in it), and zeros stored over all of it: the pointer
// gone with no DestroyLayer (the object left allocated), every later reader meeting NULL.
bool runSlotHolds(Game& game, int k);
void clearRunSlot(Game& game, int k);

// A sprite slot's drawn rectangle: G+0x1634 / 0x165c / 0x1684 / 0x16ac (destination x, y, w, h) and
// G+0x16d4 / 0x16fc / 0x1724 / 0x174c (source x, y, w, h), + 4*slot (sp G+0x15e0..0x16f8, se
// G+0x15ec..0x1704). Written by state 4, op 14's fast-forward, op 72 (source w/h), the tween finish and
// op 48; drawn by the scene draw for a slot that is not tweening.
struct SlotRect {
    int32_t x = 0, y = 0, w = 0, h = 0;
    int32_t sx = 0, sy = 0, sw = 0, sh = 0;
};

// G's name block (SceneState's names), offsets from the background name. Read in all four DLLs: the stores of
// ops 0f / 10 / ae (background), 12 / 9c (slots, MOVSX slot, SHL 7 or 8), b4 (extra), the loader (script name,
// memset 0x80 in all four: Hiver 0x1001d6bb, sp 0x1001a39b, se 0x10019f3b, sa 0x1001a34b), the S reset's
// memsets (1000be7c..1000bead, sp 1000b4dc.., se 1000b80c..) and the variables' base (op_04.md).
struct NameBlock {
    uint32_t base;    // the background name's G offset: Hiver / Automne 0x3192c, Ete 0x318e4, Printemps 0x318d8
    uint32_t stride;  // the background, slot and extra buffers: 0x80 (Printemps 0x100)
    uint32_t slots;   // slot 0 (slot k at slots + stride * k, k a signed byte)
    uint32_t script;  // the script name (0x80 bytes in all four)
    uint32_t extra;   // the extra name
    uint32_t vars;    // the 256 variables (0x400 bytes, Game::var)
    uint32_t tables;  // the dword and the two tables after them (SceneState::tables, 0x10004 bytes)
    uint32_t end;     // the window type S+0x423b0 (sp S+0x4295c, se S+0x42368): the end of what is kept here
};
const NameBlock& nameBlock(Volume volume);
// Byte `at` of the block, `at` taken as a signed 32-bit offset: 0 <= at < end a name buffer's, a variable's
// (little-endian) or the tables'; -0x30004 <= at < 0 the backlog block before the background name (TextState's
// count, then its text, name and voice columns, all kept as the DLL's bytes), so a read running up from the voice
// column wraps into the background name as the PC's strlen does. From `end` on (G's window type, the snapshot stack
// after it) and below the backlog's count (S's fields before it): S's other fields, through their byte view
// (stateByte below). Outside S: B (the heap's memory beside the block), thrown.
uint8_t nameByte(const Game& game, uint32_t at);
void setNameByte(Game& game, uint32_t at, uint8_t value);
// The aligned dword at `at` (at % 4 == the variables' own alignment: every offset a variable index or op 48's
// rectangle store makes) as one MOV reads or stores it: the four bytes, except on a pointer field of S (the black
// fade layer), which a dword store replaces as a whole (stateByte below).
uint32_t nameDword(const Game& game, uint32_t at);
void setNameDword(Game& game, uint32_t at, uint32_t value);

// --- S's other fields as the DLL's bytes ---
//
// The state block S (Initialize's operator new: Hiver 0xc87bb4 bytes, Automne 0xc87b34, Ete 0xc87aec, Printemps
// 0x42960) outside G's name block and the backlog block: below the backlog's count (Hiver / Automne S+0..0x1927, Ete
// S+0..0x18df, Printemps S+0..0x18d3) and from G's window type on (Hiver / Automne S+0x423b0, Ete S+0x42368,
// Printemps S+0x4295c) to S's end. Each byte is a field Nyanroid keeps (its little-endian encoding as the DLL holds
// it: SceneState's, TextState's, AnimState's, ChoiceState's snapshots, the core's), or memory no field of Nyanroid's
// holds (kept here, stateMem). `sOffset` is from S's start. A byte no code has stored is the heap's (B, thrown): in
// Printemps' first kPrintempsHeapBytes only (see SceneState::stateKnown); a read of a heap address (the black fade layer's pointer) or of a
// timeGetTime value (an animated sprite's timer the animator stored) is B too. Every store lands as on the PC and
// the game runs on with it: the changed field is used by Nyanroid's code as the DLL's code uses the byte (a timer a
// script stored: its bytes exact, the animator's time measured from it B, AnimatedSprite::timerStored; a number over
// the fade layer's pointer, whole or in part: its next use, wildFadeLayerUse).
uint8_t stateByte(const Game& game, uint32_t sOffset);
// Printemps' S bytes the heap may have touched before S was made (B where no code stored them): S+0 .. 0xfff
// (SceneState::stateKnown, INFERRED); every unstored byte from here on is 0.
constexpr uint32_t kPrintempsHeapBytes = 0x1000;
void setStateByte(Game& game, uint32_t sOffset, uint8_t value);
// Whether S+sOffset (below the backlog's count, or one of the four bytes from G's window type) holds a store of the
// PC's code, not the heap's byte (SceneState::stateKnown; always in Hiver, Ete and Automne, and in Printemps from
// S+kPrintempsHeapBytes on).
bool stateSettled(const Game& game, uint32_t sOffset);
// The black fade layer's pointer a script stored, whole or in part (Game::fadeLayerWild, fadeLayerHeapBytes):
// DestroyLayer's and DrawLayerXYWHAlpha's first read of it, at the use (`site`): A where the read is no-access wherever
// the game runs for every value the pointer may hold, else B (thrown).
void wildFadeLayerUse(Game& game, bool draw, const std::string& site);
// FUN_1000bd70's stores on S's other fields (Hiver; sa FUN_1000b8d0, se FUN_1000b700, sp FUN_1000b3e0): run by
// Game::resetInterpreter. Hiver and Automne destroy the layer S+0x400 when the dword is not zero (A or B for a value a
// script stored there; no code of the game's stores one).
void resetStateFields(Game& game);
// Printemps' FUN_1000b540 (its load screen, 1000ce41): S+0..0x3bf zeroed, the layer S+0x3c0 destroyed when the dword
// is not zero (A or B for a value a script stored there), S+0x3c4 = 0.
void clearPrintempsTables(Game& game);
// Marks S+sOffset .. +len as stored (a store's bytes in Printemps' first kPrintempsHeapBytes).
void settleState(Game& game, uint32_t sOffset, uint32_t len);
// The DLL's name store: memset(block + at, 0, clear), then memcpy(block + at, bytes, size), both with no bound.
// `at` may be negative (a negative slot byte): before the background name lie the backlog's voice lines
// (S+0x2192c..0x3192b; sp S+0x218d8.., se S+0x218e4..), whose bytes TextState keeps (BacklogEntry::voice): stored
// there through setNameByte. A store reaching past `end` runs on over G's window type and the snapshot stack
// (stateByte); one reaching past S is the error and state 6 (thrown: B), nothing stored.
// Otherwise every byte lands as on the PC. `site` names the store.
void storeName(Game& game, int64_t at, uint32_t clear, const std::string& bytes, const char* site);
// The name at `at` as the DLL's readers take it (strlen, std::string's append of a char*, _stricmp): the bytes up
// to the first NUL, running on through the next buffers.
std::string readName(const Game& game, uint32_t at);
// The readers' test of the first byte (`CMP byte [name], 0`).
bool named(const Game& game, uint32_t at);

struct SceneState {
    // --- Called by other parts (keep these declarations; implement them in ops_scene.cpp) ---
    // The scene rebuild after a fast-forward or a load (Hiver FUN_1002ddc0): the BGM and SEs, background,
    // sprites, the extra sprite and the window's layers, from the staged names (not the CG layer).
    void rebuild(Game& game);

    // The catch-up placement the fast-forward paths run right after the rebuild (op 1b, all four games:
    // Hiver 0x1001eb96..0x1001ee6a, Printemps 0x1001b783.., Ete 0x1001b385.., Automne FUN_1001b7b0; the
    // same block in Hiver's op 5d 0x10022d33..0x10023008 and op 8b 0x10023200..0x100234c8, and in
    // Printemps' op 0c 0x1001c4e9..): every named slot's rectangle from its loaded layer, then the
    // background, the named slots and the extra layer shown. The caller then clears the fast-forward flag
    // itself. Op 0c in the other three games has more: placeAfterLineStop.
    void placeAfterRebuild(Game& game);

    // Op 0c's catch-up placement after the rebuild (Hiver FUN_1001f960 0x1001f9b8..0x1001fda4, Automne
    // FUN_1001c580 0x1001c5d8.., Ete FUN_1001c110 0x1001c168..): Ete, Automne and Hiver first restart the
    // tween of every named slot whose loop flag is set from the layer's natural size; then the same
    // placement and showing as placeAfterRebuild. Printemps' op 0c has only the latter.
    void placeAfterLineStop(Game& game);

    // The scene's share of FUN_1001cf00 (Hiver; Automne FUN_10019cf0, Ete FUN_100198f0, the scene stores of
    // Printemps FUN_10019db0): the background, slot, extra and flash layers destroyed and the ten scale
    // bytes cleared. Back-to-previous-choice runs it on its own (Hiver 0x100323db); the interpreter reset
    // runs it inside reset().
    void clearScene(Game& game);
    // The scene's share of the interpreter reset (Hiver FUN_1001d470 with FUN_1001cf00 and FUN_1000bd70;
    // run by Game::resetInterpreter through Registry::reset): clearScene(), the staged names and the CG
    // pan words FUN_1000bd70 clears, then FUN_1001d470's own scene bytes. It touches no core field and no
    // other part's (the anim tables are AnimState::reset's).
    void reset(Game& game);

    // --- The staged names (set by ops 0f, 10, 12, 9c, ae, b4; loaded by state 4 and the rebuild) ---
    // G's name block, one run of memory from the background name to the tables after the variables (the
    // layout per game in NameBlock below). Each buffer is kept as the bytes it holds, trailing zeros dropped
    // (so a name may hold a NUL, and a buffer whose bytes run to its end has no NUL and reads on into the next
    // one): the DLL stores into them with memset + memcpy and no bound, so a long name's tail lands in the next
    // buffer, the variables or the tables, and reads them with strlen. Read them through readName / named, not
    // as strings; setNameByte / storeName write them as the DLL's stores do.
    // The background / event-CG name: G+0x3192c, 0x80 bytes (sp G+0x318d8 0x100, se G+0x318e4).
    std::string background;
    // The ten slot names: G+0x319ac + 0x80*i (sp G+0x319d8 + 0x100*i, se G+0x31964).
    std::array<std::string, 10> slotName;
    // The current script's name: G+0x31eac, 0x80 bytes in all four (sp G+0x323d8, se G+0x31e64), right after
    // slot 9. The script loader (Game::loadScript) stores it; saves and snapshots copy it.
    std::string scriptName;
    // The extra picture's name: G+0x31f2c (sp G+0x32458 0x100, se G+0x31ee4).
    std::string extraName;
    // After the 256 variables (which Game::var keeps): the dword G+0x323ac and two tables of 0x80 x 0x100 bytes
    // G+0x323b0..0x423af (sp G+0x32958.., se G+0x32364..), which the S reset zeroes (Hiver FUN_1000bd70
    // 1000bd94, 1000be3e..1000be7a; sp 1000b3fe / 1000b49e.., se 1000b724 / 1000b7ce..) and no code reads
    // otherwise (no other reference in any of the four DLLs). Op 9c with slot byte 27 names the sprite-sheet
    // layer I+0x27b0 there (G+0x319ac + 27*0x80 = G+0x3272c, se G+0x326e4, sp G+0x319d8 + 27*0x100 =
    // G+0x334d8), and ops 12 / 9c with slot bytes from 20 (sp 12) up store their names into it.
    std::vector<uint8_t> tables = std::vector<uint8_t>(0x10004, 0);

    // --- S's bytes no field of Nyanroid's holds (stateByte) ---
    // S+0 up to the backlog's count, then the four bytes from G's window type (index end + k): the bytes of the
    // memory spans (the tables FUN_1000bd70 zeroes, the dwords and words only the constructor and the resets store,
    // the gaps no code names, the overlay arrays' entries past the 16 slots); a field's bytes are its own.
    std::vector<uint8_t> stateMem;
    // Whether each of those bytes, field or memory, holds what the PC's code stored (1) or still the heap's (0).
    // From the binaries: Initialize's operator new (sh PUSH 0xc87bb4 1000bfd2 -> 10051419; sp PUSH 0x42960 1000b642
    // -> 10046cbf) is the VS2008 CRT's _malloc (sh 10057d50, sp 1004d5f3, se 10050dd0, sa 10052050), which with
    // __active_heap 1 (the only value stored there: __heap_init, sh 1005ae69) calls HeapAlloc(_crtheap, 0, size): no
    // HEAP_ZERO_MEMORY, no memset after; _crtheap is the DLL's own growable heap, HeapCreate(0, 0x1000, 0) (sh
    // __heap_init 1005ae40, called with mtflag 1 from 10052125; sp 100506f0, se 10053ec0, sa 10055142).
    // INFERRED (Windows' heap, not the binaries: the HeapCreate / HeapAlloc / VirtualAlloc documentation and the heap's
    // known design): a growable heap serves a request past its virtual-memory threshold (0x7f000 bytes on x86) from
    // its own fresh VirtualAlloc'd pages, which are zero-filled; a smaller one from the heap's segments: the first
    // free block that fits, else the segment's last free block, extended by committing the pages it lacks (the
    // request rounded up to pages; fresh commits are zero-filled).
    // Hiver, Ete and Automne: always 1. Their S is one block of over 12 MiB: every byte the constructor does not
    // store is 0.
    // Printemps (S 0x42960 bytes, from the segment). What the DLL's heap holds before Initialize's operator new
    // (1000b642), read in sp: the CRT's start-up only (__CRT_INIT@12 100479bb; DllMain FUN_100085c0 returns 1):
    // __heap_init 100506f0 (HeapCreate), __mtinit 1004e255 (_calloc_crt 1 x 0x214, the thread data),
    // ___crtGetEnvironmentStringsA 1005056d (_malloc_crt, the environment's copy), __ioinit 1004ff98 (0x20 x 0x40),
    // __setargv 100504b2, __setenvp 1005023a (the array, each string, then _free of the environment's copy), then
    // __cinit 1004edda: __onexitinit 10047705 (0x20 x 4), __initmbctable 1004ddb9 -> __setmbcp 1004dc1f (0x220, kept:
    // the static info's code page 0 is never the ANSI one), __initstdio 100568ab (0x200 x 4), the C++ initializers
    // 1005fe00..1005fe44 (critical sections and atexit only). Himorogi's InitializeScripter (H:10009af0) loads the
    // module (H:FUN_10009470: the library and its exports) and calls Initialize at once; Initialize (1000b5c0) calls
    // only other modules' functions before the new (SHGetSpecialFolderPathW, OpenStream / CloseStream, GetFrameSize)
    // and FUN_10008470 (.data). So the one block freed before S is the environment's copy, which the strings
    // allocated after it fence in and which is smaller than S unless the environment is 0x42960 bytes or more,
    // or a thread's data (0x214, __CRT_INIT reason 3 -> __freeptd 1004e1e7) should a thread started by another
    // module after the load end before Initialize. S is then cut from the segment's last free block: the bytes of it
    // already committed (never handed out: zero but for that free block's list links, S+0..7), then the pages
    // committed for S (zero), the extension's block header left where the old commit ended. Every commit is its
    // request rounded up to pages, so the free tail an extension leaves is under the commit: under a page when the
    // last extension before S was for a block of at most a page (0x214, 0x800, 0x80, 0x220, 0x800, argv, each
    // environment string under 4 KiB), or for the environment's copy, which its strings then follow in as many
    // bytes from the same tail. So from S+kPrintempsHeapBytes (0x1000) on every byte
    // no code stored is 0 (stateKnown 1, as in the other games); below it a byte the constructor (sp FUN_10009e40)
    // and Initialize (1000b683) do not store is the heap's (stateKnown 0, B) until a store reaches it (the interpreter
    // reset, FUN_1000b540, the restore, a script's store; the return state's first store: Game::returnStateStored).
    // Not modelled (INFERRED away): an environment of 0x42960 bytes or more; an environment string of 4 KiB or more,
    // or the low-fragmentation heap's segments, ending the commit further in; a thread's data freed into the tail.
    // Outside S, the CG view's last four page rectangles stay a chosen zero (screen_extras.cpp cgInput): a small block
    // made in play, which may reuse freed memory.
    std::vector<uint8_t> stateKnown;
    // The constructor's share (Game's constructor, after the volume is known): the sizes and Printemps' settled bytes.
    void constructState(Volume volume);

    // --- Op 13's placement (I+0x1d94 / 0x1d44 / 0x1d6c; sp +0x1f3e / s16 +0x1f16 / s16 +0x1f2a; se
    // +0x1d90 / 0x1d40 / 0x1d68). x is the slot's horizontal centre, y its top. Ops 74 / bf / 75 write
    // the x / y as the last committed position.
    std::array<uint8_t, 10> slotScale{};  // stored as a byte, read as a signed byte (0 and 100: unscaled)
    std::array<int32_t, 10> slotX{};
    std::array<int32_t, 10> slotY{};

    // --- Colour background (op 16) ---
    uint8_t colourKind = 0;  // I+0x1ea (sp +0x1c1): 0 picture, 1 colour (Hiver: 1 black, 2 any other)
    uint32_t colour = 0;     // I+0x1ec (sp +0x1c4): 0x00RRGGBB; state 4 adds 0xff000000 in place

    // --- Pending / current bytes that state 4's phase 2 commits (FUN_10026130 10026b44..10026b89) ---
    // I+0x1f1..0x1f4 (sp +0x1c9..0x1cc: the window's draw switch, its pending copy, the plain-background
    // byte and its pending copy) are one set of bytes in the DLL; Nyanroid keeps them once, in TextState
    // (windowVisible, windowVisiblePending, plainBg, plainBgPending), whose draw reads I+0x1f1. The scene
    // writes them there: ops 0f / 10 / 16 (I+0x1f4), state 4's commit (I+0x1f1, I+0x1f3) and state
    // 0x19's first frame (I+0x1f1, I+0x1f3 cleared).
    uint8_t byte1b8 = 0;  // I+0x1b8 = I+0x1b9 (nothing but the resets writes I+0x1b9)
    uint8_t byte1b9 = 0;
    // Late (late.hpp): no constructor or reset stores them (sh 1001b840 / 1001d470, sp 10018760 / 10019db0); op 33,
    // state 4's commit and the restore do. State 4's copy takes the pending bytes as they are, heap bytes included.
    std::array<Late<uint8_t>, 2> pair{};         // I+0x1e2 / 0x1e3 (sp +0x1ba / 0x1bb): only saves read it
    std::array<Late<uint8_t>, 2> pairPending{};  // I+0x1e4 / 0x1e5 (sp +0x1bc / 0x1bd): op 33

    // --- Layers ---
    Layer backgroundLayer;          // I+0x273c
    Layer cgLayer;                  // I+0x2740
    std::array<Layer, 10> slots;    // I+0x2744 + 4*i
    Layer extra;                    // I+0x276c: drawn by the message window (type 0) at 0x41, 0x21f
    Layer sheet;                    // I+0x27b0
    Layer flash;                    // I+0x27b4
    // Layers op 9c stored outside the layer run, by I offset: a dword of the interpreter's that is zero and that no
    // code reads or stores after the constructor (the byte view, interp_bytes.hpp), where the PC stores the new
    // layer's pointer and runs on. A later op 9c on that slot finds the pointer and replaces the layer; op 48 on it
    // destroys it and zeroes the dword (ops_scene.cpp removeLayerAt), as does any whole zero store through the view.
    // Nothing draws them. Not reset (the interpreter reset destroys only its own layers), not saved (no save holds
    // I's bytes there).
    std::map<uint32_t, Layer> strayLayers;
    std::array<SlotRect, 10> rect;  // G+0x1634..
    // G+0x1774 + 4*slot (sp/se at their offsets, after the eight rectangle arrays): the choice snapshot sets
    // it to 0xff for every named slot and saves it with the rectangle, back-to-previous-choice restores it
    // (Hiver FUN_10031050 0x10031896.., FUN_10032390); nothing else reads or writes it.
    std::array<int32_t, 10> snapshotMark{};

    // --- State 4 (op 14) and state 0x1d (op 83) ---
    uint8_t phase = 0;                // I+0x223e (sp +0x2052, se +0x2236, sa +0x223a): their sub-state
    Late<uint32_t> transitionDuration;  // (late) I+0x21f8 (sp +0x200c, se +0x21f0, sa +0x21f4): op 14's ms,
                                      // op 83's ms per half flash (a signed divisor there)
    // (State 4's cross-fade is Himorogi's transition: Game::transition and its calls.)

    // --- Op ae / af / 81: the CG layer and its pan ---
    uint8_t cgShown = 0;     // I+0x229c (sp +0x2094, se +0x2278, sa +0x2298): the draw tests it
    uint16_t cgX = 0;        // G+0x426 (sp G+0x3d4, se G+0x3de): source x, drawn as a signed word
    uint16_t cgY = 0;        // G+0x428 (sp G+0x3d6, se G+0x3e0)
    int32_t cgAlpha = 0;     // G+0x42c (sp G+0x3d8, se G+0x3e4)
    int32_t panDuration = 0; // G+0x430 (sp G+0x3dc, se G+0x3e8): a signed divisor
    // x0 / y0 / x1 / y1: I+0x2284 / 0x2286 / 0x228c / 0x228e (sp +0x207c / 0x207e / 0x2084 / 0x2086,
    // se +0x2260 / 0x2262 / 0x2268 / 0x226a, sa +0x2280 / 0x2282 / 0x2288 / 0x228a).
    Late<uint16_t> panX0, panY0, panX1, panY1;  // (late: op 81's, as the header fields below)
    Stamp panStart;          // I+0x2294 (sp +0x208c, se +0x2270, sa +0x2290)
    Late<int32_t> panElapsed;  // (late) I+0x2298 (sp +0x2090, se +0x2274, sa +0x2294)
    // Header fields op 81 stores and nothing reads, not even the save writer: +3, +4, +6, +12, +14, +20.
    uint8_t panByte3 = 0;                // I+0x227f (sp +0x2077, se +0x225b, sa +0x227b)
    // (late) I+0x2280, 0x2282, 0x2288, 0x228a (sa 4, se 0x24, sp 0x208 lower)
    std::array<Late<uint16_t>, 4> panWords{};
    Late<uint32_t> panDword;             // (late) I+0x2290 (sp +0x2088, se +0x226c, sa +0x228c)

    // --- Op 50 / 51: the shake (I+0x25a5.. ; sp +0x2701.., se +0x2581.., sa +0x25a1..) ---
    uint8_t shakeActive = 0;    // I+0x25a5
    uint8_t shakeRepeat = 0;    // I+0x25a6
    Stamp shakeStart{Stamp::Kind::Zero};  // (the constructor's zero) I+0x25a8
    uint32_t shakePeriod = 0;   // I+0x25ac: an unsigned divisor
    int16_t shakeAmplitude = 0; // I+0x25b0
    uint8_t shakeType = 0;      // I+0x25b2
    int32_t shakeCounter = 0;   // I+0x25b4: types 2..5 a 1/2 counter, types 6/7 an angle
    int16_t shakeOffset = 0;    // this frame's offset d (the scene draw's local): background at (-d, d)
    uint8_t stopShakeByte = 0;  // op 51's byte 4 (global 0x10b2b2e0), never read

    // --- Op 83: the flash ---
    uint8_t flashColour = 0;  // I+0x2244 (sp +0x2058, se +0x223c, sa +0x2240): 0 white, 1 red, 2 blue, 3 green
    int32_t flashAlpha = 0;   // I+0x25b8 (sp +0x2714, se +0x2594, sa +0x25b4)
    uint8_t flashOn = 0;      // I+0x25bc (sp +0x2718, se +0x2598, sa +0x25b8)

    // --- The CG gallery table (45 rows x 10 char*), read from the player's Script.dll ---
    // Row-major; the table's entry count (0 if it was not found). The seen flags for entry k are config + 0x160 + k
    // (Hiver) or + 0x15f + k (the older three).
    size_t cgTableSize(const Game& game);
    // Entry k as the DLL's code reads it now (globals.hpp liveTablePointer: a store of the script's into the table
    // is read from here on, B where it leaves the entry unsettled): its pointer (0 for NULL; 1..0xffff the callers'
    // access violation) and the name there ("" for those).
    struct CgEntry {
        uint32_t pointer = 0;
        std::string name;
    };
    CgEntry cgEntry(const Game& game, size_t k);
    uint32_t cgTableVa = 0, cgCount = 0;  // where the locator found it
    bool cgSearched = false;
};

}  // namespace nyan::ig
