// The text part: the text line (op 00) and its state-3 loops, the message id (0c), backlog-only lines
// (3f), the window's visibility (40), the icon flash (35), the click wait (54, state 0x12), the window
// type (b6), the page clear (4c), the page window fade (4d, state 0x29 / 0x28), the message window's
// buttons and the backlog store. Traced in all four Script.dlls (private notes innocentgrey-trace/op_00,
// op_0c, op_3f, op_40, op_35, op_54, op_b6, op_4c, op_4d, vm.md) and re-read in the disassembly.
//
// Addresses are Hiver's (sh) unless a game is named: sp Printemps, se Ete, sa Automne. I = the
// interpreter (sh DAT_10b2b4f4), S = the state object (sh DAT_10b2b49c).
//
// Hiver is emulated as installed (GOG): its fan patch (d3d9.dll, "flowers_engine_fixes") replaces op 00's
// handler (d3d9 0x1001d900), detours AppendTextA (d3d9 0x1001d780: the column counter I+0x2218 zeroed before
// every call, so Hiver's text never wraps on its own and its lines break at '＄' only; the name colour; the
// page text transposed into rows), and its memory_patcher sets the ADV loop's line step to 0x20. The
// localisers' caves and in-place edits (sp/se/sa .patch sections) change the pens of Printemps, Ete and
// Automne. Message text layout: private notes innocentgrey-trace/draw-text-layout.md, re-read here in every
// game's loops, redraws and caves.

#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/screens.hpp"

#include "nyan/common/error.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

namespace nyan::ig {

namespace {

using states::Run;

// --- Per-game constants -----------------------------------------------------------------------------

struct Rect {
    int l, t, r, b;
};
struct Cell {
    int x, y, w, h;
};

// The 13 hit rectangles at I+0x24c8 (se I+0x24a4, sa I+0x24c4), SetRect'd by the interpreter ctor (sh
// 1001be58..1001bfb4, se 10018846..100189a2, sa 10018c48..10018da4): identical in the three games.
constexpr Rect kButtons13[13] = {{562, 701, 577, 719},   {589, 701, 634, 719},   {646, 701, 714, 719},
                                 {726, 701, 756, 719},   {768, 701, 808, 719},   {820, 701, 858, 719},
                                 {870, 701, 904, 719},   {916, 701, 944, 719},   {956, 701, 984, 719},
                                 {996, 701, 1032, 719},  {1044, 701, 1084, 719}, {1096, 701, 1150, 719},
                                 {1162, 701, 1195, 719}};
// Printemps' 12 at I+0x2634 (sp 10018d37..10018e76).
constexpr Rect kButtons12[12] = {{608, 701, 624, 716},   {635, 701, 680, 717},   {692, 701, 760, 717},
                                 {772, 701, 802, 717},   {814, 701, 854, 717},   {866, 701, 904, 717},
                                 {916, 701, 952, 717},   {956, 701, 996, 717},   {996, 701, 1032, 717},
                                 {1044, 701, 1084, 717}, {1096, 701, 1150, 717}, {1162, 701, 1195, 717}};
// The highlight cells in the button strip (source x, y, w, h): sh I+0x2328 + 16i (SetRect from 1001bd3e,
// 1001bd51..1001be3b), the same values in se at I+0x2304 (1001872c..) and sa at I+0x2324 (10018b2e..); sp
// I+0x24b4 + 16i (10018c31, 10018c44..10018d1a).
constexpr Cell kCells13[13] = {{0, 20, 15, 18},   {27, 20, 45, 18},  {84, 20, 68, 18},  {164, 20, 30, 18},
                               {206, 20, 40, 18}, {258, 20, 38, 18}, {308, 20, 34, 18}, {354, 20, 28, 18},
                               {394, 20, 28, 18}, {434, 20, 36, 18}, {482, 20, 40, 18}, {534, 20, 54, 18},
                               {600, 20, 33, 18}};
constexpr Cell kCells12[12] = {{8, 20, 15, 15},   {35, 20, 45, 16},  {92, 20, 68, 16},  {172, 20, 30, 16},
                               {214, 20, 40, 16}, {266, 20, 38, 16}, {316, 20, 28, 16}, {356, 20, 28, 16},
                               {396, 20, 36, 16}, {444, 20, 40, 16}, {496, 20, 54, 16}, {562, 20, 33, 16}};

struct Consts {
    // Strings Script.dll hard-codes (file names stay out of the source: read from the player's DLL). Wide:
    // the ADV window image, the page window image format ("%d" = the window type), the button-bar strip,
    // the wait-cursor strip, the icon / card sheet, Hiver's window frame, the save-slot format ("%02d");
    // ASCII: the click sound's name (sh FUN_1001b840 1001bac0 / 1001bb07 / 1001bb4e / 1001bb95 / 1001bc64,
    // FUN_10023590 10023692..100236a4, FUN_10030fb0 10030fdd, FUN_10025600 100258d4; the others alike).
    uint32_t advWindowPath, pageWindowFmt, buttonBarPath, cursorStripPath, cardSheetPath, framePath, quickSlotFmt,
        clickSeName;
    uint32_t textSpeedTable;  // int[11] {0,0,5,10,15,20,30,50,60,80,100} (tables.md 11)
    uint32_t lilyTable;       // int[9] {0x20,0x40,0x60,0x70,0x8f,0x9f,0xbf,0xdf,0xff}
    int buttons;              // 13, sp 12
    const Rect* rects;
    const Cell* cells;
    int quickSaveButton, quickLoadButton;  // sp 7 / 8, others 8 / 9
    int advWrap;              // the ADV loop's column limit (ESI): sp/se/sa 0x38; sh 0x2a, as installed 0x20
                              // (the fan patch's memory_patcher; never reached: its detour zeroes the column)
    bool rubyNarrowsWrap;     // se/sa: ESI = 0x2a after a ruby in the same call (sa 10024ff4, se 10024671)
    int pageWrap;             // the page loop's limit: sp/se/sa 0x38, sh 0x2a (sp 10024ca6, se 10025006,
                              // sa 100257c6, sh 10029ac6)
    bool kinsokuQuotes;       // sa/sh also hold 0x8168 and 0x8174 back (sa FUN_10024730, sh FUN_10028a30)
    bool fanPatch;            // Hiver as installed
    bool fastNameTest;        // the ADV loop's fast path stores a '＃' name (se/sa/sh; sp 10023cfb has no test)
    bool fastNullTest;        // ... and tests for no text (sa 100248d3, sh 10028bd3; se and sp do not)
    bool instantRubyReset;    // the ADV loop's instant trigger runs the ruby reset (sa 10024b74, sh 10028e74)
    bool slotEffects;         // sp: the FUN_10020bc0 loop at line ends (op_00.md Differences)
    int mode0Width;           // op b6 mode-0 text layer, D3D9Font: sp/se/sa 0x384, sh 0x280
    int pagePenX, pagePenY;   // op b6 mode 1 / op 4c: sp (0xa, 0x1a), se/sa (0x1a, 0x1a), sh (0x4b0, 0x30)
    int nameHeight;           // the name layer 0xfa x 0x24 (sh ctor 1001c1f6 / 1001c20f; the fan patch's
                              // memory_patcher 0x30, draw-scene.md 3.14); sp/se/sa 0xfa x 0x32 (sp 100190a0 /
                              // 100190b9, se 10018be4 / 10018bfd, sa 10018fe6 / 10018fff)
    uint32_t quickSaveHold;   // the card's hold: sp/se 1200 ms (0x1b4e81b5 >> 7), sa/sh 800 (0x51eb851f >> 8)
    bool quickSaveStamp;      // phase 1 stamps the time (se/sa/sh); sp's button 7 stamps it instead
    bool quickLoadCard;       // the quick-load card animation (sa 1002124b.., sh 10024d87..)
    // The page redraw (sh FUN_1002f250, sp FUN_1002a180, se FUN_1002a560, sa FUN_1002acf0): its pen start and
    // column limit. Printemps' is the unlocalised vertical code: pen (0x4b0, 0) (1002a1c3 / 1002a1cd) and
    // `CMP [+0x202c],0x2a` (1002a30d), unlike its page loop (0x38, 10024ca6); se / sa (0x1a, 0x1a) and 0x38
    // (se 1002a5a3 / 1002a5ad / 1002a6fd, sa 1002ad33 / 1002ad3d / 1002ae8d); sh (0x4b0, 0x30) and 0x2a
    // (1002f293 / 1002f29d / 1002f3ed).
    int redrawPenX, redrawPenY, redrawWrap;
    // The gauge sheet the ctor loads into I+0x2784 (wide; sh 1001bbdc, sp 10018a7f, se 100185ca, sa 100189cc).
    uint32_t gaugePath;
    // The LOGFONT faces the ctor copies with wsprintfW (wide; draw-font.md 4.2): Text, Page, RubyH, RubyV,
    // Panel. Hiver's own (sh 1001c125, 1001c2d5, 1001c313, 1001c34e, 1001c3e1); the localisers' L"Overlock
    // Mod" in their .add sections (sp 10018f80, 1001917f, 100191bd, 100191f8 (still Hiver's vertical face),
    // 10019291; se 10018b13, 10018cc3, 10018d01, 10018d3c, 10018dd1; sa 10018f15, 100190c5, 10019103,
    // 1001913e, 100191d1). Then SaveSlot, the save and load screens' (load / save ctor: sh 1000caff / 10017cfc;
    // the localisers' pushes sp 1000c08a / 100152ac, se 1000c39a / 100149ac, sa 1000c5ca / 10014d9c).
    uint32_t faces[6];
    // The ADV loop's line steps (draw-text-layout.md 5.2): the draw-all pass's wrap and '＄' (sp `ADD [y],0x1a`
    // 10024254; se cave 10a53012 from 100246f4; sa cave 10a54000 from 10024ea8; sh `ADD [y],ESI` 100291a8),
    // the per-step wrap (sp cave 104b4000 from 100244af; se 10a5301e from 1002494e; sa 10a54012 from 10025106;
    // sh `ADD [y],ESI` 10029406) and the per-step '＄' (sp `ADD [y],0x38` 10024413 and se `ADD [y],ESI`
    // 100248b8 with ESI 0x38 from 1002480f, both left by the localiser; sa cave 10a5401e from 1002506c; sh
    // `ADD [y],ESI` 1002936c). Hiver's ESI is 0x2a in its file, made 0x20 by the fan patch's memory_patcher at
    // all four `MOV ESI,0x2a` of the loop (Script.dll+0x29085, +0x29121, +0x292c3, +0x292f4).
    int advPitchAll, advPitchStepWrap, advPitchStepDollar;
    // The name pens: the ADV loop's sub-state 0 (sh 10028f2b (0x10, 6); sp 10023fd8, se 10024478, sa 10024c2b
    // `MOV EBP,0x0`: (0, 6)), op 1c's backlog-name redraw (sh 1002f61e (0x10, 6); sp 1002a54e, se 1002a92e,
    // sa 1002b0be (0, 6)) and the load redraw (sh 1002f769 / 1002f773 (0x10, 8); sp 1002a699 / 1002a6a3 and
    // se 1002aa79 / 1002aa83 (0, 8); sa 1002b209 / 1002b213 (0, 6)). The message redraw's is (0x10, 6) in all
    // four (sh 1002ef43 / 1002ef48, sp 10029e73 / 10029e78, se 1002a253 / 1002a258, sa 1002a9e3 / 1002a9e8).
    int namePenX, backlogNamePenX, loadNamePenX, loadNamePenY;
    // The message redraws' (op 1c, the menu, the load) column limit and line step: sp/se/sa EBP 0x38 (sp
    // 10029f8e / 1002a7a2, se 1002a36e / 1002ab82, sa 1002aafe / 1002b312) and 0x1a in caves (sp 104b4012 /
    // 104b401e, se 10a5302a / 10a53036, sa 10a5402a / 10a54036); sh EBP 0x2a for both (1002f05e / 1002f872;
    // `ADD [y],EBP` 1002f199 / 1002f9ab), which the fan patch leaves as it is.
    int redrawAdvWrap, redrawAdvPitch;
};

Consts consts(Volume v) {
    switch (v) {
    case Volume::Printemps:
        return {0x10064c98, 0x10064f1c, 0x10064cec, 0x10064d78, 0x10064d1c, 0x10064cbc, 0x10063b08, 0x100637f8,
                0x1006dd84, 0x1006dfa0, 12, kButtons12, kCells12, 7, 8, 0x38, false, 0x38, false, false,
                false, false, false, true, 0x384, 0xa, 0x1a, 0x32, 1200, false, false, 0x4b0, 0, 0x2a,
                0x10064d4c, {0x104b5000, 0x104b5030, 0x104b5000, 0x10064e1c, 0x104b5000, 0x104b5030},
                0x1a, 0x1a, 0x38, 0, 0, 0, 8, 0x38, 0x1a};
    case Volume::Ete:
        return {0x10068ccc, 0x10068f24, 0x10068d20, 0x10068dac, 0x10068d50, 0x10068cf0, 0x10067c4c, 0x10067908,
                0x10071dbc, 0x10071fd8, 13, kButtons13, kCells13, 8, 9, 0x38, true, 0x38, false, false,
                true, false, false, false, 0x384, 0x1a, 0x1a, 0x32, 1200, true, false, 0x1a, 0x1a, 0x38,
                0x10068d80, {0x10a54000, 0x10a54030, 0x10a54000, 0x10a54030, 0x10a54000, 0x10a54000},
                0x1a, 0x1a, 0x38, 0, 0, 0, 8, 0x38, 0x1a};
    case Volume::Automne:
        return {0x10069c3c, 0x10069e94, 0x10069c90, 0x10069d1c, 0x10069cc0, 0x10069c60, 0x10068bc0, 0x1006887c,
                0x10072e84, 0x100730a0, 13, kButtons13, kCells13, 8, 9, 0x38, true, 0x38, true, false,
                true, true, true, false, 0x384, 0x1a, 0x1a, 0x32, 800, true, true, 0x1a, 0x1a, 0x38,
                0x10069cf0, {0x10a55000, 0x10a55000, 0x10a55000, 0x10a55000, 0x10a55000, 0x10a55030},
                0x1a, 0x1a, 0x1a, 0, 0, 0, 6, 0x38, 0x1a};
    case Volume::Hiver:
        break;
    }
    return {0x100701a0, 0x10070398, 0x100701f4, 0x10070280, 0x10070224, 0x100701c4, 0x1006ecac, 0x1006e908,
            0x10079148, 0x10079174, 13, kButtons13, kCells13, 8, 9, 0x20, false, 0x2a, true, true,
            true, true, true, false, 0x280, 0x4b0, 0x30, 0x30, 800, true, true, 0x4b0, 0x30, 0x2a,
            0x10070254, {0x1006e2a8, 0x100702f8, 0x1006e2a8, 0x100702f8, 0x1006e2a8, 0x1006dd34},
            0x20, 0x20, 0x20, 0x10, 0x10, 0x10, 8, 0x2a, 0x2a};
}

const Consts& K(const Game& g) {
    static const Consts table[4] = {consts(Volume::Printemps), consts(Volume::Ete), consts(Volume::Automne),
                                    consts(Volume::Hiver)};
    return table[static_cast<int>(g.volume())];
}

// The bar's records as the PC holds them (interp_bytes.hpp InterpBar): the constructor's SetRects (the tables above)
// until an overrun stores into them (op 48's alpha / end-alpha stores of slots 189..255, Printemps' from 77; the byte
// view keeps those bytes, Interpreter::bytes), then the view's bytes. The draws read the source cell (x, y, w, h)
// and the destination's left / top (sh 10025802 / 1002580a / 10025811, 1002457f..100245fa, 100254da..1002555d), the
// hit test the hit rectangle (1002561c PtInRect).
bool barTouched(Game& g) {
    const InterpBar b = interpBar(g.volume());
    const auto& m = g.interp().bytes;
    auto it = m.lower_bound(b.cells);
    return it != m.end() && it->first < b.hit + 16u * static_cast<uint32_t>(b.count);
}
int32_t barDword(Game& g, uint32_t off) { return static_cast<int32_t>(readInterpDword(g, off, "the bar's records")); }
Cell barCell(Game& g, int k) {
    if (!barTouched(g)) return K(g).cells[k];
    const uint32_t at = interpBar(g.volume()).cells + 16u * static_cast<uint32_t>(k);
    return Cell{barDword(g, at), barDword(g, at + 4), barDword(g, at + 8), barDword(g, at + 12)};
}
Rect barDest(Game& g, int k) {  // left, top (the record's right / bottom are zeros no code reads)
    if (!barTouched(g)) return Rect{K(g).rects[k].l, K(g).rects[k].t, 0, 0};
    const uint32_t at = interpBar(g.volume()).dest + 16u * static_cast<uint32_t>(k);
    return Rect{barDword(g, at), barDword(g, at + 4), 0, 0};
}
Rect barHit(Game& g, int k) {
    if (!barTouched(g)) return K(g).rects[k];
    const uint32_t at = interpBar(g.volume()).hit + 16u * static_cast<uint32_t>(k);
    return Rect{barDword(g, at), barDword(g, at + 4), barDword(g, at + 8), barDword(g, at + 12)};
}

// --- Config block (save/config.dat; the same offsets below +0xd4 in all four games) -----------------

constexpr size_t kSkipUnread = 3;   // byte (sh 0x1007afbb)
constexpr size_t kTextSpeed = 4;    // dword (sh 0x1007afbc), default 50
constexpr size_t kAutoSpeed = 8;    // dword (sh 0x1007afc0), default 50
constexpr size_t kOpacity = 0xc8;   // dword (sh 0x1007b080): window opacity percent, default 60
constexpr size_t kVoiceCut = 0xcd;  // byte (sh 0x1007b085): stop the voice at a click, default 1
constexpr size_t kSkipWaits = 0xd0; // byte (sh 0x1007b088): end waits and fades at once

int32_t cfg32(Game& g, size_t off) { return static_cast<int32_t>(readLE32(&g.config()[off])); }
uint8_t cfg8(Game& g, size_t off) { return g.config()[off]; }

// --- Small helpers -----------------------------------------------------------------------------------

uint8_t byteAt(const std::string& s, int64_t i) {
    return i >= 0 && static_cast<size_t>(i) < s.size() ? static_cast<uint8_t>(s[static_cast<size_t>(i)]) : 0;
}
// The big-endian pair the loops compare ('＃' 81 94, '＄' 81 90): MOVZX word, then swapped.
uint32_t pairAt(const std::string& s, int64_t i) { return (uint32_t{byteAt(s, i)} << 8) | byteAt(s, i + 1); }
int32_t cstrlen(const std::string& s) {
    const size_t n = s.find('\0');
    return static_cast<int32_t>(n == std::string::npos ? s.size() : n);
}
std::string cstr(const std::string& s) { return s.substr(0, static_cast<size_t>(cstrlen(s))); }

// a * k / d as the DLL computes it: a 32-bit IMUL (wrapping) and a signed magic-number divide.
int32_t mulDiv(int32_t a, int32_t k, int32_t d) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(k)) / d;
}

// A Windows format string from the DLL with one integer ("%d" or "%02d").
std::string format1(std::string fmt, int value) {
    if (auto p = fmt.find("%02d"); p != std::string::npos) {
        std::string n = std::to_string(value);
        if (value >= 0 && n.size() < 2) n = "0" + n;
        return fmt.replace(p, 4, n);
    }
    if (auto p = fmt.find("%d"); p != std::string::npos) return fmt.replace(p, 2, std::to_string(value));
    return fmt;
}

// The text-speed delay: dword [table + 4 * ((100 - speed) / 10)] (sh 10029482..1002949e; the DLL does
// not bound the index, so it is read from the player's DLL as it would be).
uint32_t unitDelay(Game& g) {
    const int32_t idx = static_cast<int32_t>(100u - static_cast<uint32_t>(cfg32(g, kTextSpeed))) / 10;
    const uint32_t va = K(g).textSpeedTable + 4u * static_cast<uint32_t>(idx);
    // As the run has left it (globals.hpp liveImageDword: a store of the script's into the table included).
    if (g.files().scriptDll())
        if (auto value = liveImageDword(g, va)) return *value;
    static constexpr uint32_t kTable[11] = {0, 0, 5, 10, 15, 20, 30, 50, 60, 80, 100};
    return idx >= 0 && idx < 11 ? kTable[idx] : 0;
}

// The auto-mode wait: (100 - auto speed) * 30 ms, computed as ((c << 4) - c) * 2 (sh 10029607..10029623)
// and compared unsigned (JBE keeps waiting).
bool autoElapsed(Game& g, const Stamp& since) {
    const uint32_t limit = (100u - static_cast<uint32_t>(cfg32(g, kAutoSpeed))) * 30u;
    return g.now() - stampTime(g, since, "the auto mode's wait (I+0x22ac)") > limit;
}

// FUN_10028b40 (sp FUN_10023c90, se FUN_100240a0, sa FUN_10024840; EDX = I): with Ctrl down, 1 if
// "skip unread" is set or the line was read; the input is cleared whenever Ctrl is down.
bool ctrlSkip(Game& g) {
    if (!g.input().ctrl) return false;
    const bool result = cfg8(g, kSkipUnread) != 0 || g.readFlag(g.interp().messageId) != 0;
    g.clearInput();
    return result;
}

// The kinsoku test FUN_10028a30 (EAX = the unit): the SJIS codes that may not start a row.
bool kinsoku(const Consts& c, uint32_t code) {
    static constexpr uint16_t kCodes[] = {0x8141, 0x8142, 0x8149, 0x816a, 0x8176, 0x8178, 0x8199, 0x81f4, 0x8148,
                                          0x829f, 0x82a1, 0x82a3, 0x82a5, 0x82a7, 0x82e1, 0x82e3, 0x82e5, 0x82c1,
                                          0x8340, 0x8342, 0x8344, 0x8346, 0x8348, 0x8383, 0x8385, 0x8387, 0x8362};
    for (uint16_t k : kCodes)
        if (code == k) return true;
    return c.kinsokuQuotes && (code == 0x8168 || code == 0x8174);
}

// The voice object (0x10b2b4e4; sp 0x104a71a0, se 0x10a42644, sa 0x10a436e8): the auto waits test that it
// exists (sh 10029539, 10029eaa, 10026ecb) before asking FUN_10015fb0 (sp FUN_10013b80, se FUN_10013c30, sa
// FUN_10013e20) whether it finished; an object whose file did not open never finishes.
bool voiceObject(Game& g) { return g.sound.voiceObjectExists(); }
bool voiceFinished(Game& g) { return g.sound.voiceFinished(g); }
// FUN_10015f90 + FUN_10001000 + global = 0 (sp FUN_10013b60 / FUN_100017f0). SoundState::stopVoice does
// nothing without a voice object, so the DLL's "if the object exists" tests are folded into it.
void stopVoice(Game& g) { g.sound.stopVoice(g); }

// The voice name I+0x277 (sp I+0x2cf, 0x80 bytes, sp 0x100; tables in op_00.md E and op_3f.md) is the sound
// part's: op 27 writes it there. The backlog copies its 0x80 (sp 0x100) bytes whole, a byte loop to 0x80 (sh
// 1001f255..1001f27b), bytes after a NUL included: SoundState::names from the buffer's size on (the voice buffer
// follows the BGM name's), trailing zeros dropped.
std::string voiceNameBytes(const Game& g) {
    const size_t size = g.volume() == Volume::Printemps ? 0x100 : 0x80;
    std::string out(reinterpret_cast<const char*>(g.sound.names.data() + size), size);
    while (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}
// `memset(I+0x277, 0, 0x80)` (sp 0x100) at every line end (sh 10028cae, 100295a0, 100296f3, 1001f3e6, ...).
void clearVoiceName(Game& g) { g.sound.clearVoiceName(g); }
// Window button 2's test `CMP byte [I+0x277],0` (sh 100257a5, sp 1002102b).
bool hasVoiceName(const Game& g) { return !g.sound.voiceNameField(g).empty(); }

// Printemps' line-end loop (op 00 1001bf34..1001bf54, the ADV loop 10023d1f.., 100245fb.., 100246ee..,
// 100247e4.., the page loop's fast-forward 10024936..): for i = 0..9, when dword I+0x2110 + 4i is 0,
// FUN_10020bc0(i) with EDI = I. I+0x2110 is sp's tween loop flag (Hiver I+0x1e04, the block 0x30c bytes
// later) and FUN_10020bc0 is sp's op-75 per-slot finish: AnimState::finishSlot.
void finishSlotEffects(Game& g) {
    for (int i = 0; i < 10; ++i)
        if (g.anim.tween[static_cast<size_t>(i)].loop == 0) g.anim.finishSlot(g, i);
}

// FUN_10023d20 (sp FUN_1001fc40, se FUN_1001fd30, sa FUN_100203d0): DestroyLayer the 20 ruby layers
// I+0xc0 that are not 0, zero their positions I+0x110 / +0x114, bytes I+4 / I+5 = 0. A layer a 21st..60th ruby
// stored in a position dword (rubyDword) is zeroed with no DestroyLayer: Himorogi keeps it, but nothing draws it.
void rubyReset(TextState& t) {
    t.rubies.clear();
    for (TextState::RubyWord& w : t.rubyWords) w = TextState::RubyWord{};
    t.rubyOpen = 0;
    t.rubyCount = 0;
}

// --- The ruby arrays past their end ----------------------------------------------------------------------
// I+5 is a byte with no bound, and slot k's layer is the dword I+0xc0 + 4 k, its position I+0x110 + 8 k and
// I+0x114 + 8 k (the builder's MOVs at sh 10023a7b..10023c95, the draws 1002420e..1002424b / 10024525..1002456b; the
// same in sp / se / sa). So slot 20's layer is slot 0's x, slot 21's slot 0's y, ... slot 59's slot 19's y; from slot
// 60 on (I+0x1b0) the dwords lie on the interpreter's other fields, the same offsets in all four games: the replay byte
// and the three bytes after it, op b2's movie number, the scene, sound and window bytes, the sound names, the map flags
// and on (a layer up to I+0x4bc for slot 255, a position up to I+0x90f). They are read and stored through the byte
// view (interp_bytes.hpp), so a ruby's number lands on whatever lies there (exact on the members it keeps, else the
// view's class). A ruby layer's pointer there is B: every dword a layer reaches (I+0x1b0..0x4bf) holds a byte code
// reads later (the replay byte, the movie number, the scene and sound bytes, the sound names, the map flags), which
// then reads the layer's heap address (interpPointerStop; testStop3_port checks the four games).
uint32_t rubyDwordAt(int i) { return 0xc0u + 4u * static_cast<uint32_t>(i); }
std::string rubyDwordName(int i) {
    char at[16];
    std::snprintf(at, sizeof at, "%x", static_cast<unsigned>(rubyDwordAt(i)));
    return std::string("I+0x") + at;
}
// The dword I+0xc0 + 4 i.
struct RubyDword {
    bool known = true;                 // false: a byte the view does not know (`why`, with its class)
    int32_t value = 0;                 // a number
    std::shared_ptr<TextLayer> layer;  // or a ruby layer's pointer
    uint32_t bits = 0, unknown = 0;    // !known: the bytes it knows, and the mask of those it does not
    std::string why;
    bool zero() const { return known && value == 0 && !layer; }
};
RubyDword rubyDword(Game& g, int i) {
    const TextState& t = g.text;
    if (i < 60) return {true, t.rubyWords[static_cast<size_t>(i)].value, t.rubyWords[static_cast<size_t>(i)].layer};
    const uint32_t off = rubyDwordAt(i);
    RubyDword d;
    std::string whyB, whyC;
    for (uint32_t k = 0; k < 4; ++k) {
        const InterpByte b = interpByte(g, off + k);
        if (b.known) {
            d.bits |= uint32_t{b.value} << (8 * k);
        } else {
            d.unknown |= 0xffu << (8 * k);
            std::string& why = b.cls == 'C' ? whyC : whyB;
            if (why.empty()) why = b.why;
        }
    }
    if (d.unknown != 0) {
        d.known = false;
        d.why = whyB.empty() ? whyC : whyB;  // a B byte leaves the outcome unknown whatever the C bytes hold
        return d;
    }
    d.value = static_cast<int32_t>(d.bits);
    return d;
}
// The store of slot i's dword: a number (layer null) or a ruby layer's pointer. Past slot 59 through the byte view
// (`what` names the store; a stop is the error and state 6 with its class).
void setRubyDword(Game& g, int i, int32_t value, std::shared_ptr<TextLayer> layer, const char* what) {
    TextState& t = g.text;
    if (i < 60) {
        t.rubyWords[static_cast<size_t>(i)] = TextState::RubyWord{layer ? 0 : value, std::move(layer)};
        return;
    }
    const uint32_t off = rubyDwordAt(i);
    const std::string store = "ruby slot dword " + rubyDwordName(i) + " (" + what + ")";
    if (layer) {
        // B (interpPointerStop names the byte): the PC stores the layer's heap address and runs on; the field's code
        // later reads it. (C over a dword with no such byte, which no layer slot reaches.)
        fail(g.where() + ": " + store + ": the PC stores the layer's heap address over " + interpPointerStop(g, off));
    }
    const auto v = static_cast<uint32_t>(value);
    storeInterpBytes(g, off, {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
                              static_cast<uint8_t>(v >> 24)}, store);
}
// A number in a dword the DLL takes for a layer, read at +off: DestroyLayer reads [p + 4] (Himorogi 0x100085b6) and
// DrawLayerXY [p + 0x40] (0x10005be2). Where nothing maps wherever the DLLs and the heap lie (0..0xffff and from
// 0x7fff0000 up: FLOWERS.exe is not large-address-aware, status doc 11b) the read faults in the frame thread, which
// nothing catches. The positions are 16-bit values (x_r, I+2 and their + 0x18 / + 0xe), so every one faults.
bool rubyNumberFaults(int32_t value, uint32_t off) {
    const uint32_t a = static_cast<uint32_t>(value) + off;
    return a < 0x10000 || a >= 0x7fff0000;
}
// Whether some value of a dword whose bytes `unknown` are not known (any value each) and the others `bits` holds no
// fault at +off: a value in [0x10000 - off, 0x7fff0000 - off) (rubyNumberFaults).
bool someValueReadable(uint32_t bits, uint32_t unknown, uint32_t off) {
    const uint64_t lo = 0x10000u - off, hi = 0x7fff0000u - off;
    // Byte by byte from the top: a prefix whose every completion lies inside [lo, hi) has one; one wholly outside has
    // none; else its next byte decides.
    auto any = [&](auto&& self, int k, uint64_t prefix) -> bool {
        if (k < 0) return prefix >= lo && prefix < hi;
        const uint64_t span = uint64_t{1} << (8 * k);
        auto tryByte = [&](uint64_t b) {
            const uint64_t p = prefix | (b << (8 * k));
            if (p + span <= lo || p >= hi) return false;
            if (p >= lo && p + span <= hi) return true;
            return self(self, k - 1, p);
        };
        if ((unknown >> (8 * k)) & 0xff) {
            for (uint64_t b = 0; b < 256; ++b)
                if (tryByte(b)) return true;
            return false;
        }
        return tryByte((bits >> (8 * k)) & 0xff);
    };
    return any(any, 3, 0);
}
// The dword the window draw or the builder's DestroyLayer takes for slot k's layer, read at +off: its layer, or null
// for 0. A number: A where the read faults ([p + off] unmapped wherever the game runs; `fault` names it), else B (the
// read finds whatever lies there). A byte the view does not know: A when a known byte is not 0 and every value the
// dword may then hold faults; else the error with the byte's class (zero or not, the PC's dword decides).
std::shared_ptr<TextLayer> rubyLayerAt(Game& g, int k, uint32_t off, const std::string& user, const char* fault) {
    const RubyDword d = rubyDword(g, k);
    if (!d.known) {
        if (d.bits != 0 && !someValueReadable(d.bits, d.unknown, off)) {
            g.crash(user + " ruby slot " + std::to_string(k) + ", whose layer dword " + rubyDwordName(k) + " holds no "
                    "readable address whatever its unknown bytes hold: " + fault + ", an access violation: the game "
                    "ends");
        }
        fail(g.where() + ": " + user + " ruby slot " + std::to_string(k) + "'s layer dword " + rubyDwordName(k) + ": " +
             d.why);
    }
    if (d.layer || d.value == 0) return d.layer;
    // Slot k's layer dword is slot (k - 20) / 2's x or y for k in 20..59 (a 21st ruby after a first one at an x that is
    // not 0), else another field's bytes.
    if (rubyNumberFaults(d.value, off)) {
        g.crash(user + " ruby slot " + std::to_string(k) + ", whose layer dword " + rubyDwordName(k) +
                " holds the number " + std::to_string(d.value) + ": " + fault + ", an access violation: the game ends");
    }
    fail(g.where() + ": " + user + " ruby slot " + std::to_string(k) + ", whose layer dword " + rubyDwordName(k) +
         " holds the number " + std::to_string(d.value) + " (B: " + fault + " finds whatever lies there)");
}

// "TextClear" on the message and the name layer (layer +0x60 (L"TextClear", 0, 0), FUN_1003e280): every
// texel the layer's text colour at alpha 0 (D3D9Font 1000160b..1000164f); and what Nyanroid keeps of the text
// put on it.
void textClearMessage(TextState& t) {
    t.page.clear();
    if (t.message) t.message->clear();
}
void textClearName(TextState& t) {
    t.nameShown.clear();
    if (t.nameLayer) t.nameLayer->clear();
}

TextLine& currentLine(TextState& t) {
    if (t.page.empty()) t.page.push_back(TextLine{});
    return t.page.back();
}

// The unit the loops hand AppendTextA (sh 10029264..100292bc): text[i] and text[i + 1] copied into a zeroed
// 4-byte buffer, which AppendTextA takes as a C string (strlen: two bytes, one, or none at a NUL). No
// lead-byte test: a double-byte character at an odd offset is split between two units.
std::string unitAt(const std::string& s, int64_t i) {
    const char a = static_cast<char>(byteAt(s, i)), b = static_cast<char>(byteAt(s, i + 1));
    if (a == '\0') return {};
    if (b == '\0') return std::string(1, a);
    return std::string{a, b};
}

// One AppendTextA of the unit of `text` at `at` on the message layer I+0x278c at the pen I+0x2224 / +0x2228 in
// the colour I+0x2234 (always 0), the pen taking the result (sh 100292fe..10029349 and every like site).
void drawUnit(Game& g, const std::string& text, TextLine& line, int32_t at) {
    TextState& t = g.text;
    appendText(g, t.message, static_cast<uint32_t>(t.colour), t.penX.raw(), t.penY.raw(), unitAt(text, at),
               &t.messagePicture);
    t.penX.markStored();  // AppendTextA's GetTextPos stores both (whatever the layer)
    t.penY.markStored();
    line.shown = std::max<uint32_t>(line.shown, static_cast<uint32_t>(std::max(at + 2, 0)));
}
void newRow(TextLine& line, int32_t at) { line.rows.push_back(static_cast<uint32_t>(std::max(at, 0))); }

// A name drawn whole on the name layer I+0x2780 from (x, y): column, index, pen and colour I+0x2234 = 0,
// I+0x221c = strlen, then two bytes per AppendTextA while index <= strlen (a do-while: an empty name still
// makes one empty call). The ADV loop's sub-state 0 (sh 10028f2b..10028ffe), the message redraw (1002ef43..
// 1002f012), the backlog-name redraw (1002f612..1002f70b), the load redraw (1002f75d..1002f813); the same in
// sp/se/sa at their own pens (Consts). The name buffer is zero past its end (malloc'd and zeroed).
void drawName(Game& g, const std::string& name, int32_t x, int32_t y) {
    TextState& t = g.text;
    t.column = 0;
    t.index = 0;
    t.penX = x;
    t.penY = y;
    t.colour = 0;
    t.length = cstrlen(name);
    do {
        appendText(g, t.nameLayer, static_cast<uint32_t>(t.colour), t.penX.raw(), t.penY.raw(),
                   unitAt(name, t.index), &t.namePicture);
        t.penX.markStored();
        t.penY.markStored();
        t.index += 2;
        t.column += 2;
    } while (t.index <= t.length);
    t.nameShown = cstr(name);
}

// The ruby builder FUN_100239a0 (sp FUN_1001f8c0, se FUN_1001f9b0, sa FUN_10020050; ESI = I, ECX = text +
// index, arg = the index as a byte): strlen(ECX) bytes copied into a zeroed 0x100-byte local (100239c9..
// 10023a06), the ruby copied from it up to '>' with a byte counter (10023a0e..10023a42, the counter then
// counts the '>' too); the layer in slot I+5 destroyed (10023a77..10023aaa); for window type 1 (sa
// 10020166, sh 10023ab0) a 0xc x len * 12 layer, for type 0 (10023ba6) len * 12 x 0xc, none when the ruby
// is empty (TEST EDI,EDI 10023ae9 / 10023bd3) or for any other type; sp tests only for zero (1001f9d0), so
// any non-zero type takes the type-1 branch. The ruby is drawn two bytes per AppendTextA whether or not a
// layer was made (10023c98..10023ce9); I+5 += 1, I+4 = 0. Returns byte(arg) + byte(counter) (10023ceb..
// 10023cfb), which the callers truncate to a byte (sh 10029115 MOVZX ECX,AL): the index after '>'.
// I+5 is a byte and the slot arrays hold 20 (I+0xc0); a 21st ruby before a reset reads and writes past them
// (rubyDword above; no shipped line has more than one ruby, op_00.md Data check). The caller has stored the pen
// anchor I+6 (TextState::rubyAnchor6) first.
// The four builders are the same code. Their locals lie one after the other in the 0x198-byte frame (after
// the two pushes): the ruby (0x80 bytes at ESP+0x18), the copy (0x100 bytes at ESP+0x98), 4 spare bytes and
// the stack cookie (ESP+0x19c, checked at the return); `buf` holds the first three as the DLL lays them out.
uint32_t buildRuby(Game& g, TextState& t, const std::string& text, int32_t at) {
    std::array<uint8_t, 0x184> buf{};  // [0, 0x80) the ruby, [0x80, 0x180) the copy, [0x180, 0x184) spare
    const size_t from = static_cast<size_t>(std::clamp<int32_t>(at, 0, static_cast<int32_t>(text.size())));
    size_t n = 0;  // strlen(ECX) (100239b8..100239c9): the line's heap copy ends in a NUL
    while (from + n < text.size() && text[from + n] != '\0') ++n;
    // The copy up to the cookie; a copy of more than 0x104 bytes runs on over it (the check at the end, where the
    // DLL makes it).
    for (size_t i = 0; i < std::min<size_t>(n, 0x104); ++i) buf[0x80 + i] = static_cast<uint8_t>(text[from + i]);
    // The ruby byte by byte (10023a0e..10023a40): the write pointer runs on while the counter is a byte, so a
    // ruby of 0x80 bytes or more runs on over the copy's start (behind the counter, as in the DLL).
    uint8_t counter = 0;
    size_t w = 0;
    if (buf[0x80] != '>') {
        do {
            buf[w++] = buf[0x80 + counter];
            counter = static_cast<uint8_t>(counter + 1);
            // No '>' in the 256 bytes: the counter wraps and the write pointer (ECX) runs on up the stack (only
            // the copy's own bytes are written, so no '>' ever appears, and the counter lies below the ruby)
            // until it reaches memory it cannot write: an access violation at the byte store (sh 0x10023a26, sp
            // 0x1001f946, se 0x1001fa36, sa 0x100200d6) in the frame thread, which nothing catches. A: the
            // process ends for every such ruby.
            if (counter == 0)
                g.crash("a ruby has no '>' within 256 bytes: the ruby builder's byte store (sh 0x10023a26) runs off "
                        "the stack, an access violation: the game ends");
        } while (buf[0x80 + counter] != '>');
    }
    const uint8_t len = static_cast<uint8_t>(counter + 1);  // 10023a42: the '>' counted
    // strlen of the ruby buffer (10023a46..10023a5e): a ruby of 0x80 bytes or more runs on into the copy.
    // Guess: past the copy lie the 4 spare bytes (stack garbage unless a copy of 0x101..0x104 bytes reached
    // them) and the random cookie; the walk stops there (only a ruby line of 0x100 bytes or more gets there).
    size_t rlen = 0;
    while (rlen < buf.size() && buf[rlen] != 0) ++rlen;
    const std::string ruby(reinterpret_cast<const char*>(buf.data()), rlen);
    const uint8_t slot = t.rubyCount;
    // x_r (10023a57..10023a75): 16-bit arithmetic on the anchors, len / 2 a signed halving of strlen.
    const int32_t rubyLen = static_cast<int32_t>(ruby.size());
    const int16_t xr = static_cast<int16_t>(
        static_cast<int16_t>((static_cast<int16_t>(t.rubyAnchor6) - static_cast<int16_t>(t.rubyAnchor0)) >> 1) +
        static_cast<int16_t>(rubyLen / 2) * -6 + static_cast<int16_t>(t.rubyAnchor0));
    // DestroyLayer of the dword I+0xc0 + 4 I+5 when it is not 0, and that dword zeroed (10023a77..10023aaa: the two
    // words at ESI + 2 slot + 0x60). Slots 20 and up take it from past the layer array (rubyDword): a number there is
    // DestroyLayer's [p + 4] read (A where it faults, in the frame thread, which nothing catches; else B).
    const int s = slot;
    if (rubyLayerAt(g, s, 4, "the ruby builder's DestroyLayer of", "DestroyLayer (Himorogi 0x100085b6) reads [p + 4]"))
        setRubyDword(g, s, 0, nullptr, "the layer zeroed");
    t.rubies.erase(std::remove_if(t.rubies.begin(), t.rubies.end(), [slot](const RubyLayer& r) { return r.slot == slot; }),
                   t.rubies.end());
    const uint8_t mode = t.windowType;
    const bool vertical = g.volume() == Volume::Printemps ? mode != 0 : mode == 1;
    std::shared_ptr<TextLayer> slotLayer;  // [I+0xc0 + 4 I+5] after the builder: null when none was made
    if (vertical || mode == 0) {
        RubyLayer layer;
        layer.text = ruby;
        layer.line = t.page.empty() ? 0 : static_cast<uint32_t>(t.page.size() - 1);
        layer.baseBegin = t.rubyBase;
        layer.baseEnd = static_cast<uint32_t>(std::max(at - 1, 0));
        layer.slot = slot;
        if (vertical) {
            // 10023ab0..10023b9e: position (I+2 + 0x18, x_r + 0xe), y stored first; a 12 x len * 12 layer with
            // LogFont::RubyV.
            layer.x = static_cast<int16_t>(t.rubyAnchor2) + 0x18;
            layer.y = xr + 0xe;
            setRubyDword(g, 21 + 2 * s, layer.y, nullptr, "the ruby's y");
            setRubyDword(g, 20 + 2 * s, layer.x, nullptr, "the ruby's x");
            if (rubyLen * 12 >= 1) layer.layer = makeTextLayer(g, 0xc, rubyLen * 12, LogFont::RubyV);
        } else {
            // 10023ba6..10023c95: position (x_r, I+2); a len * 12 x 12 layer with LogFont::RubyH.
            layer.x = xr;
            layer.y = static_cast<int16_t>(t.rubyAnchor2);
            setRubyDword(g, 20 + 2 * s, layer.x, nullptr, "the ruby's x");
            setRubyDword(g, 21 + 2 * s, layer.y, nullptr, "the ruby's y");
            if (rubyLen * 12 >= 1) layer.layer = makeTextLayer(g, rubyLen * 12, 0xc, LogFont::RubyH);
        }
        // An empty ruby makes no layer (TEST EDI,EDI 10023ae9 / 10023bd3): 0 is stored, its position all the same.
        setRubyDword(g, s, 0, layer.layer, "the ruby's layer");
        slotLayer = layer.layer;
        t.rubies.push_back(std::move(layer));
    }
    // 10023c98..10023ce9: for i < strlen(ruby), step 2, AppendTextA(the ruby's bytes i, i + 1 (the copy is zero
    // past the ruby), the slot's layer, colour 0, the local pen from (0, 0)). In Hiver as installed these go
    // through the detour too (the column zeroed; transposed in window type 1).
    int32_t rx = 0, ry = 0;
    for (int32_t i = 0; i < rubyLen; i += 2) appendText(g, slotLayer, 0, rx, ry, unitAt(ruby, i));
    t.rubyCount = static_cast<uint8_t>(t.rubyCount + 1);
    t.rubyOpen = 0;
    // The cookie check at the return (sh CALL 0x100513ff at 0x10023d0c, sp 0x1001fc2a, se 0x1001fd1c, sa
    // 0x100203bc): the copy (strlen bytes, no NUL) reaches the cookie (ESP+0x194 before the pushes, copy offset
    // 0x104) when it is longer than 0x104 bytes, and a mismatch is __report_gsfailure: SetUnhandledExceptionFilter
    // (NULL), UnhandledExceptionFilter, TerminateProcess(0xc0000409). Only Hiver as installed can hold such a line
    // (the fan patch's lengths are strlen-based); none has a ruby.
    if (n >= 0x108) {
        // A: the whole cookie is replaced by text bytes (non-zero), equal to the random cookie only by a 2^-32
        // chance (from 0x109 bytes the return address is overwritten too).
        g.crash("the ruby builder's copy of " + std::to_string(n) +
                " bytes overwrites its stack cookie: __report_gsfailure (sh 0x10023d0c) ends the game");
    }
    if (n > 0x104) {
        // B: a stack value. 0x105..0x107 bytes replace only the cookie's low 1..3 bytes; the DLL runs on when they
        // happen to equal the random cookie's (1 in 256 for one byte), and ends otherwise. Nyanroid cannot know.
        fail(g.where() + ": the ruby builder's copy of " + std::to_string(n) +
             " bytes overwrites part of its stack cookie (B: the outcome depends on the cookie's random bytes)");
    }
    return (static_cast<uint32_t>(static_cast<uint8_t>(at)) + len) & 0xff;
}

// The '<' handling at the top of a unit (sh 10029264..10029296; the page loop 10029c24..10029c56): the first
// '<' stores the pen's low words as the ruby anchors, I+0 = x and I+2 = y - 12 in the ADV loop and its
// redraws, I+2 = x and I+0 = y - 12 (a 16-bit SUB) in the page loop and its redraw; both step over the
// bracket and count it in I+4.
void rubyBracket(TextState& t, const std::string& text, bool page) {
    if (byteAt(text, t.index) != '<') return;
    if (t.rubyOpen == 0) {
        t.rubyBase = static_cast<uint32_t>(t.index + 1);
        const auto x = static_cast<uint16_t>(t.penX);
        const auto y = static_cast<uint16_t>(static_cast<uint16_t>(t.penY) - 0xc);
        t.rubyAnchor0 = page ? y : x;
        t.rubyAnchor2 = page ? x : y;
    }
    ++t.index;
    t.rubyOpen = static_cast<uint8_t>(t.rubyOpen + 1);
}

// The second '<' (sh 100292d4..100292f9; the page loop 10029c94..10029cb4): I+6 = the pen's low word (the ADV
// loop x, the page loop y), then the ruby builder; I+4 = 0. Returns the index after '>'.
int32_t rubyAt(Game& g, const std::string& text, bool page) {
    TextState& t = g.text;
    t.rubyAnchor6 = static_cast<uint16_t>(page ? t.penY : t.penX);
    return static_cast<int32_t>(buildRuby(g, t, text, t.index));
}

// The wait cursor FUN_10025270 (sp FUN_10020cc0, se FUN_10020fa0, sa FUN_10021720) and its twin the
// spinner FUN_100252e0 (sp FUN_10020d30, se FUN_10021010, sa FUN_10021790; Hiver as installed the fan patch's
// "DrawSpinner" d3d9 FUN_1001d870): a frame step after more than 50 ms (unsigned), 29 frames, then
// DrawLayerXYWHAlpha(frame, the cursor strip, dst (x, y, 0x20, 0x20) src ((s8)frame * 0x20, 0, 0x20, 0x20),
// 0xff) (sh 100252d3 / 1002534d; draw-scene.md 4.2). The fixed cursor at (0x424, 0x294) in all four; the
// spinner at the pen + (-3, 0x15) (sh 1002533d / 10025347), + (5, 0) (sp 10020d8d / 10020d97, se 1002106d /
// 10021077, sa 100217ed / 100217f7: the localisers' in-place edit, inferred there), and in Hiver as
// installed at the fan patch's saved end pen (d3d9 0x10040db0 / 0x10040db4; FUN_10025270 is not hooked).
enum class Cursor : uint8_t { Fixed, Spinner };
void waitCursor(Game& g, Cursor kind) {
    TextState& t = g.text;
    if (g.now() - t.cursorStamp > 0x32) {
        t.cursorFrame = static_cast<uint8_t>(t.cursorFrame + 1);
        if (static_cast<int8_t>(t.cursorFrame) > 0x1c) t.cursorFrame = 0;
        t.cursorStamp = g.now();
    }
    int32_t x = 0x424, y = 0x294;
    if (kind == Cursor::Spinner) {
        if (K(g).fanPatch) {
            x = t.fanPenX;
            y = t.fanPenY;
        } else if (g.volume() == Volume::Hiver) {
            x = t.penX - 3;
            y = t.penY + 0x15;
        } else {
            x = t.penX + 5;
            y = t.penY;
        }
    }
    drawLayerXYWHAlpha(g, t.cursorStrip, x, y, 0x20, 0x20, static_cast<int8_t>(t.cursorFrame) * 0x20, 0, 0x20, 0x20,
                       0xff);
}

// One backlog line: op 00 (sh 1001f0b9..1001f27b) and op 3f (1001f551..1001f760). When the count is at
// least 250 (signed JL), 249 entries move down one and the count drops by one; then slot `count` gets the
// text, the name (strlen + 1 of I+0x624 if any) and 0x80 bytes of the voice name (sp 0x100).
//
// The slot is wherever the count puts it, with no bound: each store addresses S + column + (count SHL 8) + i, the
// count read anew from S+0x1928 (sh 1001f15e..1001f27b: memset the text slot, the text bytes, memset the name slot,
// the name bytes, memset the voice slot, the voice bytes). The count is any int32 a variable store (Game::writeVar on
// the backlog block) or a save puts there, so the stores go through G's name block's view of S (setNameByte, the text
// column 0x30000 below the background name, 32-bit arithmetic as the PC's): a count of 0..255 the three slots, one
// past 255 the next column's lines, the background name, the slot names, the variables and the tables, and further
// S's other fields (stateByte), exact; past S the heap's memory (B, thrown), at the first byte the PC writes there. A
// slot that covers the count itself (count -1, or a name / voice slot that wraps there) starts 0xfc bytes below it,
// on the animated sprites: its memset, its address taken once, zeroes the count on the way, and the stores after it
// read the count anew (0), as the PC's do.
// A name of 0x100 bytes or more runs on into the next line's name slot (the 255th's into the voice column), as the
// PC's copy does.
//
// Hiver as installed (`fanPatch`: op 00 is the fan patch's d3d9 0x1001d900, op 3f is not) stores differently
// (d3d9 0x1001da55..0x1001db95): the same shift (MOVSD copies, 0x1001da65..0x1001dad3), then the three memsets
// (text, name, voice) one after the other, then strcpy_s(slot, 0x100, source) for the text (its <= 255-byte copy),
// the name if I+0x624 is not NULL, and the voice name I+0x277 (up to its NUL, so the bytes after it are not copied),
// each slot from the count read anew. strcpy_s copies up to the source's NUL; a source of 0x100 bytes or more fills
// the slot and then takes the CRT's invalid-parameter end (ERANGE): the fan patch imports the UCRT's strcpy_s and
// sets no handler (no _set_invalid_parameter_handler in it; Script.dll's and Himorogi's own CRTs are other
// copies), so _invoke_watson ends the process. A (the UCRT's default end: inferred). Only a name taken from a
// fast-forwarded line that runs on past its field (scriptCstr), or a voice name with no NUL in 0x100 bytes, gets
// there.
void backlogWrite(Game& g, const std::string& textBytes, bool fanPatchStore) {
    TextState& t = g.text;
    if (t.backlogCount >= 0xfa) {
        for (int k = 0; k < 249; ++k) t.backlog[k] = t.backlog[k + 1];
        --t.backlogCount;  // DEC (1001f156, d3d9 0x1001dad3): >= 0xfa, so it never wraps
    }
    auto slot = [&](uint32_t column) {
        return (static_cast<uint32_t>(t.backlogCount) << 8) + column - 0x30000u;  // SHL 8, LEA (1001f169..1001f16c)
    };
    auto clearSlot = [&](uint32_t column) {  // memset(slot, 0, 0x100): its address taken once
        const uint32_t at = slot(column);
        for (uint32_t i = 0; i < 0x100; ++i) setNameByte(g, at + i, 0);
    };
    if (fanPatchStore) {
        auto strcpyS = [&](uint32_t column, const std::string& source, const char* where) {
            const uint32_t at = slot(column);  // the destination pushed for this call
            for (uint32_t i = 0;; ++i) {
                const uint8_t c = i < source.size() ? static_cast<uint8_t>(source[i]) : uint8_t{0};
                setNameByte(g, at + i, c);
                if (c == 0) return;
                if (i + 1 == 0x100) {
                    g.crash(std::string("the fan patch's strcpy_s of the backlog line's ") + where +
                            " (d3d9 0x1001d900's store) runs past the slot's 0x100 bytes: the CRT's invalid-parameter "
                            "end: the game ends");
                }
            }
        };
        clearSlot(0);        // 0x1001dadf..0x1001daf1
        clearSlot(0x10000);  // 0x1001daf6..0x1001db0e
        clearSlot(0x20000);  // 0x1001db13..0x1001db2b
        strcpyS(0, cstr(textBytes), "text");                                // 0x1001db30..0x1001db4d
        if (t.name) strcpyS(0x10000, cstr(*t.name), "name");                // 0x1001db4f..0x1001db73
        strcpyS(0x20000, g.sound.voiceName(g), "voice name");               // 0x1001db78..0x1001db95
        return;
    }
    clearSlot(0);  // 1001f164..1001f176
    for (size_t i = 0; i < textBytes.size(); ++i)  // 1001f190..1001f1b6
        setNameByte(g, slot(0) + static_cast<uint32_t>(i), static_cast<uint8_t>(textBytes[i]));
    clearSlot(0x10000);  // 1001f1b8..1001f1d0
    if (t.name) {        // I+0x624 not NULL (1001f1de): strlen + 1 bytes, the NUL included (1001f1e2..1001f231)
        const std::string name = cstr(*t.name);
        for (size_t i = 0; i <= name.size(); ++i)
            setNameByte(g, slot(0x10000) + static_cast<uint32_t>(i),
                        i < name.size() ? static_cast<uint8_t>(name[i]) : uint8_t{0});
    }
    clearSlot(0x20000);  // 1001f233..1001f24b
    const std::string voice = voiceNameBytes(g);  // 0x80 bytes (sp 0x100), the trailing zeros as the memset left them
    for (size_t i = 0; i < voice.size(); ++i)     // 1001f260..1001f27b
        setNameByte(g, slot(0x20000) + static_cast<uint32_t>(i), static_cast<uint8_t>(voice[i]));
}

// The fan patch's copies of the line (d3d9 0x1001d9f2..0x1001da15): at most 255 bytes, one less when byte
// 254 is a lead byte for IsDBCSLeadByte. Guess: IsDBCSLeadByte follows the ANSI code page of the player's
// Windows, a setting outside the binaries; a single-byte code page (no lead bytes) is taken. It only matters
// for a line of 255 bytes or more, and no shipped line is longer than 236 bytes (op_00.md Data check).
std::string fanPatchCopy(const std::string& s) { return s.substr(0, 255); }

// --- The line end, as each path of the loops does it ----------------------------------------------------

// The '＃' name line (sh 10028eb5..10028f10, the fast paths 10028beb..10028c52, op 00 1001f298..1001f314):
// I+0x624 = malloc(n) zeroed with the n - 2 bytes after the pair.
void storeName(TextState& t, const std::string& text) {
    const int32_t n = cstrlen(text);
    t.name = n - 2 > 0 ? text.substr(2, static_cast<size_t>(n - 2)) : std::string();
}

// strlen on the loaded script from the instruction's string (the loader puts a NUL after the script's last
// byte, so the walk ends there at the latest).
std::string scriptCstr(Game& g, const Instruction& ins) {
    const Bytes& script = g.interp().script;
    size_t end = std::min<size_t>(ins.stringOffset, script.size());
    const size_t begin = end;
    while (end < script.size() && script[end] != 0) ++end;
    return std::string(reinterpret_cast<const char*>(script.data()) + begin, end - begin);
}

// --- The ADV loop: sh FUN_10028b90 (sp FUN_10023ce0, se FUN_100240f0, sa FUN_10024890) -------------------

// The loops' reads of the line through the pointer the state switch hands them, I+0x21f0 (sh 1000ad48 / 1000ad66; sp
// +0x2004, se +0x21e8, sa +0x21ec): NULL while no op 00 has run in the session (the constructor's zero) or after an
// overrun's zeros over it (the byte view, interp_bytes.cpp: TextState::hasText false). The read of byte `at` is then
// an access violation at that address in the frame thread, which nothing catches: A where no placement maps it (the
// first 64 KiB, or from 0x7fff0000 up), else B (the line's index is past it: whether that page is mapped the binaries
// do not settle). Nothing else of the loops reads the pointer.
void lineRead(Game& g, int32_t at, const char* where) {
    if (g.text.hasText) return;
    const uint32_t a = static_cast<uint32_t>(at);
    char hexA[16];
    std::snprintf(hexA, sizeof hexA, "%x", a);
    if (a < kUserLow || a >= kUserEnd) {
        g.crash(std::string(where) + " reads the line through a NULL pointer (address 0x" + hexA +
                "), an access violation: the game ends");
    }
    fail(g.where() + ": " + where + " reads the line through a NULL pointer at address 0x" + hexA + " (B: whether "
         "that page is mapped the binaries do not settle)");
}

void advFastForward(Game& g) {
    // sh 10028baf..10028d1f: run while the fast-forward flag is set (the line is finished undrawn).
    const Consts& c = K(g);
    TextState& t = g.text;
    g.clearInput();
    if (c.fastNullTest && !t.hasText) {
        g.setState(Run);  // 10028d09
        return;
    }
    if (c.fastNameTest) lineRead(g, 0, "the ADV loop's fast-forward strlen (sh 10028be0, se 10024138)");
    if (c.fastNameTest && pairAt(t.line, 0) == 0x8194) {
        storeName(t, t.line);
        g.setState(Run);  // 10029736: the sub-state is not reset
        return;
    }
    if (c.slotEffects) finishSlotEffects(g);  // sp 10023d1f..10023d39
    g.setReadFlag(g.interp().messageId, 1);     // 10028c5d
    t.name.reset();
    t.byte1f0 = 0;
    if (cfg8(g, kVoiceCut) == 1) stopVoice(g);  // 10028c83..10028ca8
    clearVoiceName(g);                          // 10028cae memset 0x80
    rubyReset(t);
    textClearMessage(t);
    textClearName(t);
    t.sub = 0;
    t.cursorFrame = 0;
    g.setState(Run);  // 10028d0f
}

// The checks before the sub-state switch, the same in both loops (sh 10028d22..10028e74 and
// 10029864..1002999b). False when the frame ends here.
bool loopPreamble(Game& g, bool adv) {
    const Consts& c = K(g);
    TextState& t = g.text;
    Interpreter& in = g.interp();
    // Skip mode stops at an unread line unless "skip unread" is set (10028d22..10028d41): the skip byte against 1
    // (`CMP [I+0x27b9],1`: sh 10028d2a / 1002986c, sp 10023dd6 / 10024a4d, se 1002427b / 10024dac, sa 10024a2a /
    // 1002556c), then stored 0.
    if (cfg8(g, kSkipUnread) == 0 && in.skip == 1 && g.readFlag(in.messageId) == 0) in.skip = 0;
    // The right button (or Space) hides the window (10028d53..10028d7f) ...
    if (in.windowShown == 1 && g.input().right) {  // CMP AL,1
        g.clearInput();
        in.windowShown = 0;
        return false;
    }
    // ... and while hidden a left / right click or the wheel down shows it again, nothing else runs.
    if (in.windowShown == 0) {  // TEST AL,AL (any other value: neither)
        if (!g.input().left && !g.input().right && g.input().wheel >= 0) return false;
        g.clearInput();
        in.windowShown = 1;
        return false;
    }
    t.windowButtons(g);  // 10028de5 (its return value is not used)
    const int8_t s = static_cast<int8_t>(t.sub);
    if (s >= 1) {
        // The wheel up opens the backlog (10028df8..10028e16).
        if (g.input().wheel > 0) {
            g.clearInput();
            g.setReturnState(g.state());
            g.setState(states::Backlog);
            return false;
        }
        // While typing: a click, Ctrl (FUN_10028b40), the wheel down, skip (FUN_1001e4a0) or text speed
        // 100 draws the rest of the line at once (10028e29..10028e74).
        if (s <= 2 && (g.input().left || ctrlSkip(g) || g.input().wheel < 0 || g.skipping() ||
                       cfg32(g, kTextSpeed) == 100)) {
            g.clearInput();
            t.instant = true;
            t.sub = 1;
            if (adv && c.instantRubyReset) rubyReset(t);  // sh 10028e74, sa 10024b74 (not sp, se)
        }
    }
    return true;
}

// Sub-state 0 (sh 10028e90): a '＃' line stores the name and ends; otherwise the pending name is drawn whole
// on the name layer, the counters and the pen reset and the backlog count goes up.
void advStart(Game& g) {
    TextState& t = g.text;
    lineRead(g, 0, "the ADV loop's sub-state 0 (sh 10028ea0)");
    if (pairAt(t.line, 0) == 0x8194) {
        storeName(t, t.line);
        t.sub = 0;
        g.setState(Run);  // 10028f10
        return;
    }
    // 10028f2b..10028ffe: the name at (0x10, 6) (sp/se/sa (0, 6)).
    if (t.name) drawName(g, *t.name, K(g).namePenX, 6);
    t.column = 0;  // 10029004..1002902e: column, index, x, y, colour, strlen
    t.index = 0;
    t.penX = 0;
    t.penY = 0;
    t.colour = 0;
    t.length = cstrlen(t.line);
    t.cursorFrame = 0;
    t.instant = false;
    t.countBacklogLine();  // 10029045 (I+4, the ruby bracket count, is not reset here)
    t.page.push_back(TextLine{t.line, 0, {}});
    t.sub = 1;  // 1002904b
}

// The end of the typing: both timers, sub-state 3, the cursor (sh 10029426..10029471).
void advTyped(Game& g) {
    TextState& t = g.text;
    t.lineEndStart = g.now();
    t.autoStart = g.now();
    t.sub = 3;
    t.cursorFrame = 0;
    // 0x10b2b4f8..0x10b2b507 and 0x10b2b4a3 are cleared too (10029455..10029469); nothing else in the DLL
    // references them: a store of the script's there lasts until here (globals.cpp).
    clearTypedGlobals(g);
    t.cursorStamp = g.now();  // 0x10b2b508
}

// The ADV loop's new row: y += the path's step, x = 0, column = 0 (sh 100291a8..100291b4, 1002936c..10029378,
// 10029406..10029412; sp/se/sa through their caves, Consts::advPitch*).
void advNewRow(TextState& t, TextLine& line, int32_t pitch) {
    newRow(line, t.index);
    t.penY += pitch;
    t.penX = 0;
    t.column = 0;
}

// The rest of the line in one call (sh 1002906a..100291e2; sp 10024125..1002428f, se 100245ba..1002472e, sa
// 10024d6a..10024ee2): column, index, pen and I+4 reset, and the line drawn again from its first byte over
// what is shown. The column limit (ESI) is set once before the loop, so the post-ruby limit of se / sa holds
// for the rest of the pass.
void advInstant(Game& g) {
    const Consts& c = K(g);
    TextState& t = g.text;
    const std::string& text = t.line;
    TextLine& line = currentLine(t);
    t.column = 0;
    t.index = 0;
    t.penX = 0;
    t.penY = 0;
    t.rubyOpen = 0;
    lineRead(g, 0, "the ADV loop's instant pass (sh 10029096)");
    line.shown = 0;
    line.rows.clear();
    int32_t limit = c.advWrap;  // ESI (sh 10029085; sp compares with 0x38 directly, 100241d5)
    do {
        rubyBracket(t, text, false);
        bool wrapTest = true;
        if (t.rubyOpen <= 1) {
            drawUnit(g, text, line, t.index);
            t.index += 2;
            t.column += 2;
            if (pairAt(text, t.index) == 0x8190) {  // '＄' (10029238..1002925f): straight to the new row
                t.index += 2;
                advNewRow(t, line, c.advPitchAll);
                wrapTest = false;
            }
        } else if (t.rubyOpen == 2) {
            t.index = rubyAt(g, text, false);
            if (c.rubyNarrowsWrap) limit = 0x2a;
        }
        if (wrapTest && t.column > limit) {  // 10029126
            if (kinsoku(c, pairAt(text, t.index))) {
                drawUnit(g, text, line, t.index);
                t.index += 2;
            }
            advNewRow(t, line, c.advPitchAll);
        }
    } while (t.index <= t.length);
    t.instant = false;
    advTyped(g);
}

// Sub-state 1 (sh 1002905e): one unit, then the delay.
void advType(Game& g) {
    const Consts& c = K(g);
    TextState& t = g.text;
    if (t.instant) {
        advInstant(g);
        return;
    }
    lineRead(g, t.index, "the ADV loop's sub-state 1 (sh 1002926a)");
    const std::string& text = t.line;
    TextLine& line = currentLine(t);
    int32_t limit = c.advWrap;  // ESI (sh 100292c3, sa 10024fc3; sp's 1002442c)
    rubyBracket(t, text, false);
    if (t.rubyOpen <= 1) {
        drawUnit(g, text, line, t.index);
        t.index += 2;
        t.column += 2;
        if (pairAt(text, t.index) == 0x8190) {  // 10029361..1002937e
            t.index += 2;
            advNewRow(t, line, c.advPitchStepDollar);
        }
    } else if (t.rubyOpen == 2) {
        t.index = rubyAt(g, text, false);  // 100292d4..100292f9
        if (c.rubyNarrowsWrap) limit = 0x2a;
    }
    if (t.column > limit) {  // 10029384..10029412
        if (kinsoku(c, pairAt(text, t.index))) {
            drawUnit(g, text, line, t.index);
            t.index += 2;
        }
        advNewRow(t, line, c.advPitchStepWrap);
    }
    if (t.index > t.length) {  // 10029418: note '>', so an even-length line draws one more (empty) unit
        advTyped(g);
        return;
    }
    if (unitDelay(g) != 0) {  // 10029482..100294b7
        t.unitStart = g.now();
        t.sub = 2;
    } else {
        t.sub = 1;  // the next unit next frame
    }
}

// The common tail of the line ends (sh 10029708..10029736).
void advFinish(Game& g) {
    TextState& t = g.text;
    rubyReset(t);
    textClearMessage(t);  // FUN_1003e280 on +0x278c
    textClearName(t);     // and on +0x2780
    t.cursorFrame = 0;
    t.sub = 0;
    g.setState(Run);
}

// Sub-state 3 (sh 1002951e): the end-of-line wait.
void advEndWait(Game& g) {
    const Consts& c = K(g);
    TextState& t = g.text;
    Interpreter& in = g.interp();
    // The auto byte against 0 (`CMP [I+0x27ba],BL`, BL zero: sh 1002951e, sp 100245c7, se 10024a66, sa 1002521e).
    if (in.autoMode != 0 && !ctrlSkip(g)) {
        if (voiceObject(g)) {
            if (voiceFinished(g)) {  // 10029545..100295f2: the voice ended
                if (c.slotEffects) finishSlotEffects(g);
                g.setReadFlag(in.messageId, 1);
                t.name.reset();
                t.byte1f0 = 0;
                stopVoice(g);
                clearVoiceName(g);
                rubyReset(t);
                textClearMessage(t);
                textClearName(t);
                t.sub = 0;
                t.cursorFrame = 0;
                g.setState(Run);  // 100295e2
            }
            return;  // 100295f5: the voice is still playing
        }
        if (!autoElapsed(g, t.autoStart)) return;  // 10029601..10029623
        if (c.slotEffects) finishSlotEffects(g);
        g.setReadFlag(in.messageId, 1);  // 10029629
        t.name.reset();
        t.byte1f0 = 0;
        if (voiceObject(g)) {  // 10029655 (never here: the object was tested above)
            stopVoice(g);
            clearVoiceName(g);
        }
        advFinish(g);
        return;
    }
    waitCursor(g, Cursor::Fixed);  // 10029668
    if (!g.input().left && !ctrlSkip(g) && g.input().wheel >= 0 && !g.skipping()) return;
    g.clearInput();  // 10029697
    if (c.slotEffects) finishSlotEffects(g);
    g.setReadFlag(in.messageId, 1);
    t.name.reset();
    t.byte1f0 = 0;
    if (cfg8(g, kVoiceCut) == 1) stopVoice(g);  // 100296c8..100296ed
    clearVoiceName(g);                          // 100296f3
    advFinish(g);
}

void advLoop(Game& g) {
    TextState& t = g.text;
    if (g.interp().fastForward) {
        advFastForward(g);
        return;
    }
    if (!loopPreamble(g, true)) return;
    switch (static_cast<int8_t>(t.sub)) {  // MOVSX; CMP 3; JA (10028e79)
    case 0: advStart(g); return;
    case 1: advType(g); return;
    case 2:
        // 100294ca..1002950b: back to 1 once the unit delay has passed (JC: unsigned).
        if (g.now() - stampTime(g, t.unitStart, "the unit delay (I+0x22a4)") < unitDelay(g)) return;
        t.unitStart = g.now();
        t.sub = 1;
        return;
    case 3: advEndWait(g); return;
    default: return;
    }
}

// --- The page loop: sh FUN_10029760 (sp FUN_100248e0, se FUN_10024ca0, sa FUN_10025460) -----------------
// Window type 1. Same shape as the ADV loop except: no '＃' test, no name, the pen is not reset at a line
// start, each line counts in I+0x628, the line end ends with the pen on a new row and keeps the text,
// the instant draw continues from the current index, the end test is index >= length, and there is no
// zero-delay shortcut (every unit goes through sub-state 2).

void pageFastForward(Game& g) {
    // sh 1002977f..10029854
    const Consts& c = K(g);
    TextState& t = g.text;
    g.clearInput();
    if (c.slotEffects) finishSlotEffects(g);  // sp 10024923..10024942
    g.setReadFlag(g.interp().messageId, 1);
    t.name.reset();
    t.byte1f0 = 0;
    if (cfg8(g, kVoiceCut) == 1) stopVoice(g);
    clearVoiceName(g);
    rubyReset(t);
    textClearMessage(t);
    textClearName(t);
    t.sub = 0;  // 1002a01f
    t.cursorFrame = 0;
    g.setState(Run);
}

void pageTyped(Game& g) {
    TextState& t = g.text;
    t.lineEndStart = g.now();
    t.autoStart = g.now();
    t.sub = 3;
}

// Where the page loop moves the pen (draw-text-layout.md 6; re-read in each game's loop and caves).
enum class PageStep : uint8_t {
    AllDollar,     // '＄' in the draw-all pass (it skips the wrap test)
    AllWrap,       // the draw-all pass's wrap
    StepDollar,    // '＄' in the per-step path (the wrap test follows, with the column 0)
    StepWrap,      // the per-step wrap
    LineEnd,       // the line end after a click, Ctrl, skip or the auto timer
    LineEndVoice,  // the line end when the voice finished in auto mode
};

// The pen moves of the page loop (window type 1) by game. Returns false where Automne's conditional caves
// leave the pen as it is.
// - Hiver (FUN_10029760): every break and line end x -= 0x2a, y = 0x30 (ESI) (10029b53 / 10029b5a,
//   10029d2c / 10029d33, 10029dd2 / 10029dd9, 10029f0c / 10029f1f, 1002a00e / 1002a015): the next column of
//   the vertical page; as installed the fan patch's AppendTextA detour draws column k as row k.
// - Printemps (FUN_100248e0): the draw-all wrap and '＄' y += 0x1a (ESI, 10024d33) and the cave x = 0xa
//   (104b4039 from 10024d39); the per-step wrap the same (10024fb0, cave 104b402a from 10024fb6); the per-step
//   '＄' x += 0x1a, y = 0 (10024f0b / 10024f11: a leftover; no shipped line has a '＄'); the line end y +=
//   0x22 (100250e5 / 100251e5) and the cave x = 0xa (104b4048 / 104b4057).
// - Ete (FUN_10024ca0): every break x = 0x1a, y += 0x1a (caves 10a53058 from 10025093, 10a530b0 from
//   1002526c, 10a53042 from 10025312); the line end x = 0x1a, y += 0x30 (cave 10a5306e from 1002554e, also the
//   auto timer's path), but when the voice finished in auto mode x -= 0x2a, y = 0x30 (1002544c / 1002545f, a
//   leftover of the vertical code).
// - Automne (FUN_10025460): the draw-all '＄' and both wraps through the caves 10a54084 / 10a54094, which break
//   (x = 0x1a, y += 0x1a) only while strlen > index; the per-step '＄' always (cave 10a5406e from 10025a2c);
//   the line end y += 0x22, x = 0x1a (10025c0c / 10025c1f, 10025d0e / 10025d15).
bool pageBreak(Game& g, PageStep step) {
    TextState& t = g.text;
    const bool lineEnd = step == PageStep::LineEnd || step == PageStep::LineEndVoice;
    switch (g.volume()) {
    case Volume::Printemps:
        if (lineEnd) {
            t.penY += 0x22;
            t.penX = 0xa;
        } else if (step == PageStep::StepDollar) {
            t.penX += 0x1a;
            t.penY = 0;
        } else {
            t.penY += 0x1a;
            t.penX = 0xa;
        }
        return true;
    case Volume::Ete:
        if (step == PageStep::LineEndVoice) {
            t.penX -= 0x2a;
            t.penY = 0x30;
        } else {
            t.penX = 0x1a;
            t.penY += lineEnd ? 0x30 : 0x1a;
        }
        return true;
    case Volume::Automne:
        if (lineEnd) {
            t.penY += 0x22;
            t.penX = 0x1a;
            return true;
        }
        if (step != PageStep::StepDollar && !(t.length > t.index)) return false;
        t.penX = 0x1a;
        t.penY += 0x1a;
        return true;
    case Volume::Hiver: break;
    }
    t.penX -= 0x2a;
    t.penY = 0x30;
    return true;
}

// The wrap test of the page loop (sh 10029ac6 / 10029d45): over the limit, a held-back character is drawn
// on this row first, and the pen moves to a new row unless that character ended the line (JGE 10029b51 /
// 10029dd0); then the column is 0.
void pageWrap(Game& g, TextLine& line, const std::string& text, PageStep step) {
    const Consts& c = K(g);
    TextState& t = g.text;
    if (t.column <= c.pageWrap) return;
    bool move = true;
    if (kinsoku(c, pairAt(text, t.index))) {
        drawUnit(g, text, line, t.index);
        t.index += 2;
        move = t.index < t.length;
    }
    if (move && pageBreak(g, step)) newRow(line, t.index);
    t.column = 0;
}

void pageType(Game& g) {
    TextState& t = g.text;
    lineRead(g, t.index, "the page loop's sub-state 1 (sh 10029a36 / 10029c2a)");
    const std::string& text = t.line;
    TextLine& line = currentLine(t);
    if (t.instant) {
        // sh 10029a20..10029b8e: from the current index to the end in one call.
        for (;;) {
            rubyBracket(t, text, true);
            bool wrapTest = true;
            if (t.rubyOpen < 2) {
                drawUnit(g, text, line, t.index);
                t.index += 2;
                t.column += 2;
                if (pairAt(text, t.index) == 0x8190) {  // 10029c0a..10029c1f
                    t.index += 2;
                    if (pageBreak(g, PageStep::AllDollar)) newRow(line, t.index);
                    t.column = 0;
                    wrapTest = false;
                }
            } else if (t.rubyOpen == 2) {
                t.index = rubyAt(g, text, true);
            }
            if (wrapTest) pageWrap(g, line, text, PageStep::AllWrap);
            if (t.length <= t.index) {
                pageTyped(g);
                t.instant = false;
                return;
            }
        }
    }
    rubyBracket(t, text, true);
    if (t.rubyOpen < 2) {
        drawUnit(g, text, line, t.index);
        t.index += 2;
        t.column += 2;
        if (pairAt(text, t.index) == 0x8190) {  // 10029d21..10029d3f
            t.index += 2;
            if (pageBreak(g, PageStep::StepDollar)) newRow(line, t.index);
            t.column = 0;
        }
    } else if (t.rubyOpen == 2) {
        t.index = rubyAt(g, text, true);
    }
    pageWrap(g, line, text, PageStep::StepWrap);  // 10029d45..10029de5
    if (t.length <= t.index) {
        pageTyped(g);
        return;
    }
    t.unitStart = g.now();  // 10029e0f: sub-state 2 even when the delay is 0
    t.sub = 2;
}

// The page loop's line end (sh 10029f07..10029f29, 1002a00e..1002a031): the pen to the next row
// (pageBreak), sub-state 0, state 2. The text stays on the page.
void pageFinish(Game& g, PageStep step) {
    TextState& t = g.text;
    pageBreak(g, step);
    t.sub = 0;
    t.cursorFrame = 0;
    g.setState(Run);
}

void pageEndWait(Game& g) {
    TextState& t = g.text;
    Interpreter& in = g.interp();
    // The auto byte against 0 (`CMP [I+0x27ba],BL`, BL zero: sh 10029e8f, sp 1002506c, se 100253cf, sa 10025b8f).
    if (in.autoMode == 0 || ctrlSkip(g)) {
        // FUN_100252e0 (10029f8d; in Hiver as installed the fan patch's "DrawSpinner" detour d3d9 FUN_1001d870,
        // the same frame step: draw-scene.md 3.14).
        waitCursor(g, Cursor::Spinner);
        if (!g.input().left && !ctrlSkip(g) && g.input().wheel >= 0 && !g.skipping()) return;
        g.clearInput();
        g.setReadFlag(in.messageId, 1);
        if (cfg8(g, kVoiceCut) == 1) stopVoice(g);  // 10029fdf
        clearVoiceName(g);                          // 10029ff9
        pageFinish(g, PageStep::LineEnd);
        return;
    }
    if (voiceObject(g)) {
        if (voiceFinished(g)) {  // 10029ec3..10029f3c
            g.setReadFlag(in.messageId, 1);
            stopVoice(g);
            clearVoiceName(g);
            pageFinish(g, PageStep::LineEndVoice);
        }
        return;
    }
    if (!autoElapsed(g, t.autoStart)) return;
    g.setReadFlag(in.messageId, 1);
    if (voiceObject(g)) {
        stopVoice(g);
        clearVoiceName(g);
    }
    pageFinish(g, PageStep::LineEnd);
}

void pageLoop(Game& g) {
    TextState& t = g.text;
    if (g.interp().fastForward) {
        pageFastForward(g);
        return;
    }
    if (!loopPreamble(g, false)) return;
    switch (static_cast<int8_t>(t.sub)) {
    case 0:
        // sh 100299b1..100299f2: column, index, colour, strlen; the backlog count and I+0x628 go up.
        t.column = 0;
        t.index = 0;
        t.colour = 0;
        lineRead(g, 0, "the page loop's sub-state 0 strlen (sh 100299e0)");
        t.length = cstrlen(t.line);
        t.cursorFrame = 0;
        t.instant = false;
        t.countBacklogLine();
        ++t.pageLines;  // sp I+0x7fc (10024be6)
        t.page.push_back(TextLine{t.line, 0, {}});
        t.sub = 1;
        return;
    case 1: pageType(g); return;
    case 2:
        // sh 10029e4c..10029e8a (the only reader of the speed table in this loop).
        if (g.now() - stampTime(g, t.unitStart, "the unit delay (I+0x22a4)") < unitDelay(g)) return;
        t.unitStart = g.now();
        t.sub = 1;
        return;
    case 3: pageEndWait(g); return;
    default: return;
    }
}

// --- The scene draw's message-window block (sh FUN_10023d80 10023ffc..10024ff2; draw-scene.md 3.6..3.11) --

// The gauge frame I+0x4fa from script variable 100 (S+0x3213c) against the nine thresholds (sh
// 10024303..1002433d, sp 10020170.., se 10020350.., sa 100209f0..), in window type 0 only.
void gaugeFrame(Game& g) {
    TextState& t = g.text;
    const Consts& c = K(g);
    const int32_t value = g.var(100);
    static constexpr int32_t kLily[9] = {0x20, 0x40, 0x60, 0x70, 0x8f, 0x9f, 0xbf, 0xdf, 0xff};
    for (uint32_t i = 0; i < 9; ++i) {
        // The thresholds, read from the player's DLL (tables.md 11); signed JLE (10024311..1002431e).
        int32_t limit = kLily[i];
        if (g.files().scriptDll())
            if (auto v = liveImageDword(g, c.lilyTable + 4 * i)) limit = static_cast<int32_t>(*v);
        if (value <= limit) {
            t.lilyFrame = static_cast<uint16_t>(i);
            break;
        }
    }
    if (g.volume() == Volume::Hiver && value >= 0xff) t.lilyFrame = 8;  // 10024329..10024336
}

// Op 35's icon (sh 10024342..10024471): while I+0x4fc is set, its 300 / 500 / 300 ms alpha step, then, if
// I+0x4fc is still 1 or 2, DrawLayerXYWHAlpha(frame, the card sheet, dst (0x46e, 0x1a9, 0x78, 0x74) src
// (0x78 for 1, 0 for 2, 0x32, 0x78, 0x74), I+0x504).
void iconStepAndDraw(Game& g) {
    TextState& t = g.text;
    if (t.iconVariant == 0) return;
    const uint32_t now = g.now();
    // Phases 0, 1 and 2 read the start (the code's MOVSX: any other phase reads nothing).
    const int8_t phase = static_cast<int8_t>(t.iconPhase);
    const uint32_t start = phase >= 0 && phase <= 2 ? stampTime(g, t.iconStart, "op 35's icon (I+0x500)") : 0u;
    switch (phase) {
    case 0: {  // 100243e6: fade in over 300 ms
        const int32_t a = mulDiv(static_cast<int32_t>(now - start), 0xff, 300);
        t.iconAlpha = a;
        if (a >= 0xff) {
            t.iconAlpha = 0xff;
            t.iconPhase = 1;
            t.iconStart = now;
        }
        break;
    }
    case 1:  // 100243b6: hold 500 ms
        if (mulDiv(static_cast<int32_t>(now - start), 0xff, 500) >= 0xff) {
            t.iconPhase = 2;
            t.iconStart = now;
        }
        break;
    case 2: {  // 10024368: fade out over 300 ms
        const int32_t a = mulDiv(static_cast<int32_t>(start - now), 0xff, 300) + 0xff;
        t.iconAlpha = a;
        if (a <= 0) {
            t.iconAlpha = 0;
            t.iconPhase = 0;
            t.iconVariant = 0;
        }
        break;
    }
    default: break;
    }
    if (t.iconVariant != 1 && t.iconVariant != 2) return;
    drawLayerXYWHAlpha(g, t.cardSheet, 0x46e, 0x1a9, 0x78, 0x74, t.iconVariant == 1 ? 0x78 : 0, 0x32, 0x78, 0x74,
                       t.iconAlpha);
}

// DrawLayerXY (Himorogi 0x10005bd0) on a text layer: its CreateLayer size, alpha 0xff (no *Alpha call ever
// reaches a text layer), always visible (+0x3c(1) where it is made, never 0). Hiver as installed: the fan
// patch's DrawLayerXY detour (d3d9 FUN_1001dcf0, draw-scene.md 3.14) draws the message layer I+0x278c asked
// at (0x154, 0x23c) at (0x16d, 0x232) and the name layer I+0x2780 asked at (0xfa, 0x236) at (0xe1, 0x22c);
// every other call (the rubies, the page at (0, 0)) as asked. `picture`: the picture op 9c may have put in the slot
// (TextState::messagePicture / namePicture) in place of the font layer: DrawLayerXY draws it as any layer, only while
// shown (Himorogi 0x10005be2), and the detour compares the dword's pointer, so it moves the picture as it would the
// font layer.
void drawTextXY(Game& g, const std::shared_ptr<TextLayer>& layer, int32_t x, int32_t y, const Layer* picture = nullptr) {
    const bool isPicture = !layer && picture && picture->exists;
    if (!layer && !isPicture) return;  // DrawLayerXY's NULL test (Himorogi 0x10005bde)
    const TextState& t = g.text;
    if (K(g).fanPatch) {
        const bool message = isPicture ? picture == &t.messagePicture : layer == t.message;
        const bool name = isPicture ? picture == &t.namePicture : layer == t.nameLayer;
        if (message && x == 0x154 && y == 0x23c) {
            x = 0x16d;
            y = 0x232;
        } else if (name && x == 0xfa && y == 0x236) {
            x = 0xe1;
            y = 0x22c;
        }
    }
    if (isPicture) {
        drawLayerXY(g, *picture, x, y);
        return;
    }
    g.drawLayer(layer->source(), x, y, layer->width(), layer->height(), 0, 0, layer->width(), layer->height(), 0xff);
}

// The ruby layers 0..I+5 inclusive (`k < I+5 + 1`, sh 1002420e..1002424b / 10024525..1002456b; the same in sp / se
// / sa): DrawLayerXY of each dword I+0xc0 + 4 k that is not 0 at (I+0x110 + 8 k, I+0x114 + 8 k) plus the offset.
// Slot I+5 is the next one, so 20 rubies already draw slot 20 (rubyDword). A number taken for a layer is DrawLayerXY's
// +0x40 read (Himorogi 0x10005be2): A where it faults in the frame thread, which nothing catches (20 rubies after a
// first at an x that is not 0, 21 after one at a y that is not 0, ...; the same draw comes every frame the window
// shows, so the first frame after the builder), else B.
void drawRubies(Game& g, int32_t ox, int32_t oy) {
    const TextState& t = g.text;
    for (int k = 0; k <= t.rubyCount; ++k) {
        const std::shared_ptr<TextLayer> layer =
            rubyLayerAt(g, k, 0x40, "the window draws", "DrawLayerXY (Himorogi 0x10005be2) reads [p + 0x40]");
        if (!layer) continue;
        const RubyDword x = rubyDword(g, 20 + 2 * k), y = rubyDword(g, 21 + 2 * k);
        for (const RubyDword* d : {&x, &y}) {
            if (!d->known) {
                fail(g.where() + ": the window draws ruby slot " + std::to_string(k) + " at its position dword " +
                     rubyDwordName(d == &x ? 20 + 2 * k : 21 + 2 * k) + ": " + d->why);
            }
        }
        // A position dword holding a layer's pointer (a later ruby's, from 0x10000 up to 0x7ffeffff) puts the layer
        // at x or y 0x10000 or more, off the 0x500 x 0x2d0 frame: nothing shows.
        if (x.layer || y.layer) continue;
        drawTextXY(g, layer, static_cast<int32_t>(static_cast<uint32_t>(x.value) + static_cast<uint32_t>(ox)),
                   static_cast<int32_t>(static_cast<uint32_t>(y.value) + static_cast<uint32_t>(oy)));
    }
}

// The skip / auto indicators (sh 1002457d..1002460f; type 2 100240a5 / 100240f3; sp 1002041a / 10020468):
// DrawLayerXYWH(frame, the bar, button 4's (5's) destination and size, its source one row down (y + 0x14)),
// each only while its byte is 1 (`CMP [I+0x27b9],1` / `CMP [I+0x27ba],1`: sh 10024576 / 100245c4, type 2 10024060 /
// 100240aa, the search bar 100249eb..100249f1 / 100249f5 and 10024a02 / 10024a4b; sp 100203d5 / 10020423; se
// 100205b5 / 10020603, type 2 10020070 / 100200ba; sa 10020c55 / 10020ca3, type 2 10020710 / 1002075a).
void indicators(Game& g) {
    TextState& t = g.text;
    const Interpreter& in = g.interp();
    for (int k : {3, 4}) {
        if ((k == 3 ? in.skip : in.autoMode) != 1) continue;
        const Cell cell = barCell(g, k);
        const Rect r = barDest(g, k);
        drawLayerXYWH(g, t.bar, r.l, r.t, cell.w, cell.h, cell.x, cell.y + 0x14, cell.w, cell.h);
    }
}

// Hiver's 13 bar sprites (FUN_100254b0, from 100242fe and the search bar 100249dc): DrawLayerXYWHAlpha(frame,
// the bar, dst (destination k, w, h) src (source x, 0, w, h), 0xff) for k = 0..12; the destination records
// I+0x23f8 are the hit rectangles' corners and the source records I+0x2328 are kCells13 (draw-scene.md 3.6), as the
// byte view holds them (barCell / barDest).
// The state-7 branch reads the same fields.
void barSprites(Game& g) {
    TextState& t = g.text;
    for (int k = 0; k < 13; ++k) {
        const Cell cell = barCell(g, k);
        const Rect r = barDest(g, k);
        drawLayerXYWHAlpha(g, t.bar, r.l, r.t, cell.w, cell.h, cell.x, 0, cell.w, cell.h, 0xff);
    }
}

// The card animation (sh 10024aee..10024d2a for the quick save, 10024d87..10024fa4 for the quick load):
// 2 grows over 300 ms, 3 holds, 4 shrinks over 300 ms. Returns true when it ended this frame.
bool cardStep(Game& g, uint8_t& phase, Stamp& start, std::array<int32_t, 5>& card, uint32_t hold) {
    const uint32_t now = g.now();
    // Phases 2, 3 and 4 read the start (the code's DEC; CMP 3; JA: any other phase reads nothing).
    if (phase < 2 || phase > 4) return false;
    const uint32_t since = stampTime(g, start, "the card's start time (sh I+0x2248 / I+0x2264)");
    const int32_t dt = static_cast<int32_t>(now - since);
    switch (phase) {
    case 2: {
        const int32_t a = mulDiv(dt, 0xff, 300), x = mulDiv(dt, 0x6f, 300), y = mulDiv(dt, 0x2e, 300),
                      w = mulDiv(dt, 0xde, 300);
        card = {a, x, y, w, y};
        if (a >= 0xff) {
            card = {0xff, 0x6f, 0x2e, 0xde, 0x2e};
            start = now;
            phase = 3;
        }
        return false;
    }
    case 3:
        if (mulDiv(dt, 0xff, static_cast<int32_t>(hold)) >= 0xff) {
            card[0] = 0xff;
            start = now;
            phase = 4;
        }
        return false;
    case 4: {
        const int32_t a = 0xff - mulDiv(dt, 0xff, 300), x = 0x6f - mulDiv(dt, 0x6f, 300),
                      y = 0x2e - mulDiv(dt, 0x2e, 300), w = 0xde - mulDiv(dt, 0xde, 300);
        card = {a, x, y, w, y};
        if (a <= 0) {
            card = {0, 0, 0, 0, 0};
            phase = 0;
            return true;
        }
        return false;
    }
    default: return false;
    }
}

// The interpreter ctor's interface layers (sh FUN_1001b840: the ADV window 1001bac0, the window frame 1001bb07,
// the button bar 1001bb4e, the icon / card sheet 1001bb95, the gauge 1001bbe2, the wait-cursor strip 1001bc64,
// each a 32 x 32 D3D9Layer given its picture; the mode-0 text layer 1001c150..1001c1dd and the name layer
// 1001c1f6..1001c26d, both at (4, 4) with the text LOGFONT). Initialize makes the state object (0x1000bfe4),
// whose constructor FUN_1000a370 makes the interpreter (1000a838; sp 1000a05d, se 1000a2ff, sa 1000a4df), so they
// exist before the first frame.
void loadInterface(Game& g) {
    TextState& t = g.text;
    const Consts& c = K(g);
    auto image = [&](Layer& layer, uint32_t va) {
        createLayer(layer, 0x20, 0x20);
        const std::string path = g.dllWideString(va);
        if (!path.empty()) loadImageLayer(g, layer, path);  // (a made-up DLL holds no name)
    };
    image(t.window, c.advWindowPath);
    image(t.windowFrame, c.framePath);
    image(t.bar, c.buttonBarPath);
    image(t.cardSheet, c.cardSheetPath);
    image(t.gauge, c.gaugePath);
    image(t.cursorStrip, c.cursorStripPath);
    t.message = makeTextLayer(g, c.mode0Width, 0xc8, LogFont::Text);
    t.nameLayer = makeTextLayer(g, 0xfa, c.nameHeight, LogFont::Text);
    t.interfaceLoaded = true;
}

// --- The window buttons ----------------------------------------------------------------------------------

bool inRect(const Rect& r, int x, int y) { return x >= r.l && x < r.r && y >= r.t && y < r.b; }  // PtInRect

// The save-slot check FUN_10030fb0 (sp FUN_1002b9a0, se FUN_1002bd90, sa FUN_1002bf20): swprintf of the
// DLL's slot format with 0 (10030fdb..10030fe9), OpenStream(.., 1) and CloseStream; true when it opened.
bool quickSlotExists(Game& g) {
    const std::string fmt = g.dllWideString(K(g).quickSlotFmt);
    return !fmt.empty() && g.exists(format1(fmt, 0));
}

// The click sound before every button but 2 (sh 10025884..10025918, sp 10021108..1002119c, se 10021401..
// 10021495, sa 10021b81..10021c15): the system SE object stopped and freed, a new one loaded with the DLL's
// name (FUN_10015bd0, ECX = sh 0x1006e908), Play(0), the config SE volume (config + 0x10): the sound part's
// SoundState::playSystemSe, the same sequence.
void clickSound(Game& g) { g.sound.playSystemSe(g, g.dllString(K(g).clickSeName)); }

// The actions after the click (sh 1002591d..1002592a, table 0x10025bb4; the search twin 10025e71..10025e7e,
// table 0x100260f0, the same but where noted; sp table 0x100213ac (12), se 0x100216ec, sa 0x10021e74).
// `search` selects FUN_10025c00's differences. Cases 3 and 8..13 return 1 and the others 0; no caller
// reads it.
void buttonAction(Game& g, int b, bool search) {
    const Consts& c = K(g);
    TextState& t = g.text;
    Interpreter& in = g.interp();
    const Volume v = g.volume();
    const bool sp = v == Volume::Printemps;
    const bool sh = v == Volume::Hiver;
    auto open = [&](uint8_t state) {
        g.setReturnState(g.state());
        g.setState(state);
    };
    switch (b) {
    case 1: in.windowShown = 0; return;  // 10025931
    case 2:
        // 10025941..1002594c (sp 100211c5): when I+0x277 is not empty, FUN_10025360 (EAX = I) plays the voice
        // name again: the sound part's SoundState::replayVoice.
        if (hasVoiceName(g)) g.sound.replayVoice(g);
        return;
    case 3: open(states::Backlog); return;
    case 4:
    case 5: {
        const bool skipButton = b == 4;
        if (sh && (search || g.state() == states::Choice)) {
            // Hiver toggles in the choice state (10025966..) and always in the search state (10025ec0..): the byte
            // set to (byte == 0) (`CMP [I+0x27b9],0; SETZ`: 1002597f / 10025eca, auto 100259c4 / 10025efd).
            if (skipButton) {
                in.skip = in.skip == 0 ? 1 : 0;
                in.autoMode = 0;
            } else {
                in.skip = 0;
                in.autoMode = in.autoMode == 0 ? 1 : 0;
            }
        } else if (skipButton) {
            in.skip = 1;
            in.autoMode = 0;
        } else {
            in.autoMode = 1;
            in.skip = 0;
        }
        t.modeIndicator = 0;  // 1002599f..100259ac (sp 10021208, se 10021501, sa 10021c81)
        t.modeIndicatorStart = g.now();
        return;
    }
    case 6:
        // 100259ed..10025a36: the input cleared, the voice stopped (not in sp: 10021234..1002125b),
        // fast-forward on.
        g.clearInput();
        if (!sp) stopVoice(g);
        in.fastForward = true;
        return;
    default: break;
    }
    // From here the numbering differs: sp has no button 7 "back to the previous choice".
    const int n = sp && b >= 7 ? b + 1 : b;
    switch (n) {
    case 7:
        // 10025a46..10025a6a: the voice stopped, FUN_10032390 (se FUN_1002d160, sa FUN_1002d2f0).
        stopVoice(g);
        if (search) {
            // FUN_10025c00 10025f91..10025fa1: also I+0x2245 = 1, I+0x1f1 = 1 and the search's "active" byte
            // I+0x17a3 = 0 (MiscState::search, the misc part's field).
            in.windowShown = 1;
            t.windowVisible = 1;
            g.misc.search.active = 0;
        }
        g.choice.backToPreviousChoice(g);
        return;
    case 8:
        // Quick save (sh 10025a78..10025ae8; sp's button 7, 1002126b..100212e7): the card cleared,
        // GetFrameImage (sh 10025a96: this frame's finished image is kept, draw-scene.md 3.12), the thumbnail
        // layer I+0x27a8 destroyed and made again 0x8e x 0x50 (FUN_1003e240) and filled, S+0x419 = the state,
        // I+0x2246 = 1. The state does not change: the scene draw runs the save and the card (drawCards()):
        // screens.hpp quickSave (save_data.cpp) draws the frame layer (this frame's image, which the frame's end
        // reloads it with, unless a later GetFrameImage has replaced it: Game::frameLayerCapture) into the 0x8e x
        // 0x50 thumbnail (the renderer's Game::thumbnail) and writes save/savedata00.dat and save/config.dat.
        t.quickSaveCard = {0, 0, 0, 0, 0};
        g.getFrameImage();
        // DestroyLayer(I+0x27a8) (sh 10025a9c..10025ab0, sp 1002128f.., se 100215dc.., sa 10021d5c..): a menu of five
        // options or more keeps its fifth option's layer there (ChoiceState::layers[4]), or op 9c's slot 25 a picture
        // (ChoiceOptionLayer::picture), which goes. The new thumbnail takes the slot (ChoiceOptionLayer::thumbnail),
        // filled with 0 (every pixel transparent), so the menu's draw of it adds nothing, and the save's draw later in
        // this frame destroys it (quickSave). Not when the window is hidden (Hiver's click wait with buttons, after
        // button 1): the scene draw skips the window block and the save with it, so the thumbnail stays in the slot
        // while the script runs on, where op 9c / op 48's slot 25 or a menu's fifth option can replace it.
        g.choice.layers[4].destroy();
        g.choice.layers[4].thumbnail = true;
        g.setReturnState(g.state());
        t.quickSavePhase = 1;
        if (sp) t.quickSaveStart = g.now();  // sp 1002131e: +0x205c
        return;
    case 9:
        // Quick load (sh 10025af8..10025b24, sa 10021db8.., se 10021638.., sp 100212f7..): what state 0x1c
        // (FUN_10030850) starts from; the state is the quick-load menu's.
        if (c.quickLoadCard) {
            t.quickLoadPhase = 1;
            t.quickLoadStart.zero();  // 10025aff (EDI = 0)
        } else {
            t.quickLoadFlag = 1;  // sp +0x271a, se +0x259a
        }
        t.quickLoadStep = 0;
        t.quickLoadA = 0;
        t.quickLoadB.zero();  // 10025b12 (sa 10021dd2)
        open(states::QuickLoad);
        return;
    case 10: open(states::Save); return;
    case 11:
        in.openedInGame = 1;  // I+0x27b8 (sp +0x2914, se +0x2794, sa +0x27b4)
        open(states::Load);
        return;
    case 12:
        in.openedInGame = 1;
        open(states::Config);
        return;
    case 13: open(states::ExitMenu); return;
    default: return;
    }
}

// The disabling rules, in the DLL's order (sh 1002564c..10025800; the search twin 10025c4c..): the button `h`
// (1-based, the game's own numbering) as FUN_10025600 leaves it, 0 when disabled. `before` is the hover of the
// frame before (I+0x227d).
uint8_t enabledButton(Game& g, uint8_t h, uint8_t before, bool search) {
    const Consts& c = K(g);
    TextState& t = g.text;
    Interpreter& in = g.interp();
    const Volume v = g.volume();
    const bool sh = v == Volume::Hiver;
    const bool sp = v == Volume::Printemps;
    const uint8_t state = g.state();
    if (sh && !search && state != states::Choice && g.input().ctrl) h = 0;
    if (before != h && h == c.quickLoadButton && !quickSlotExists(g)) h = 0;
    if (in.replay == 0) {
        if (state == states::Choice && h == 6) h = 0;
    } else {
        const bool menu = sp ? (h >= 7 && h <= 10) : (h >= 8 && h <= 11);
        if (menu || h == 6) h = 0;
    }
    if (search) {
        if (h == c.quickSaveButton && t.quickSavePhase != 0) h = 0;
        if (h == 1 || h == 6) h = 0;
    } else {
        if (sh && t.windowType == 2 && h == 1) h = 0;
        if (!sh || state != states::Choice) {
            // Each byte against 0 (sh 10025703 / 1002571c; sp 10020fa0 / 10020fb9; se 10021281 / 1002129a; sa
            // 10021a01 / 10021a1a).
            if (h == 4 && in.skip != 0) h = 0;
            if (h == 5 && in.autoMode != 0) h = 0;
        }
        if (h == c.quickSaveButton && t.quickSavePhase != 0) h = 0;
        if (h == 6) {
            if (in.fastForward) h = 0;
            if (h == 6 && cfg8(g, kSkipUnread) == 0 && g.readFlag(in.messageId) == 0) h = 0;
        }
        if (!sp && h == 7 && in.choiceDepth == 0) h = 0;
    }
    if (h == 2 && !hasVoiceName(g)) h = 0;  // 1002579d..100257ae (sp 10021023..10021034)
    return h;
}

// FUN_10025600 and its twin FUN_10025c00 (`search`).
void buttons(Game& g, bool search) {
    const Consts& c = K(g);
    TextState& t = g.text;
    Interpreter& in = g.interp();
    t.hoveredBefore = t.hovered;  // 10025608
    t.hovered = 0;
    for (int i = 0; i < c.buttons; ++i) {  // 1002561c..1002564a
        if (inRect(barHit(g, i), g.input().x, g.input().y)) {
            t.hovered = static_cast<uint8_t>(i + 1);
            break;
        }
    }
    uint8_t& h = t.hovered;
    h = enabledButton(g, h, t.hoveredBefore, search);
    // The highlight (10025801..10025827; the search twin 10025d7b; sp 100210ab, se 100213a4, sa 10021b24), not
    // over a lit skip / auto button: DrawLayerXYWH(frame, the bar, dst (destination h, w, h) src (source record
    // h: row 1, y 0x14)), with the bar's stored alpha (draw-scene.md 4.1).
    // Each byte against 0 (sh 100257bf / 100257cd, the search twin 10025d13 / 10025d21; sp 10021045 / 10021053; se
    // 1002133e / 1002134c; sa 10021abe / 10021acc).
    if (h != 0 && !(in.skip != 0 && h == 4) && !(in.autoMode != 0 && h == 5)) {
        const Cell cell = barCell(g, h - 1);
        const Rect r = barDest(g, h - 1);
        drawLayerXYWH(g, t.bar, r.l, r.t, cell.w, cell.h, cell.x, cell.y, cell.w, cell.h);
    }
    if (h != 0 && g.input().left) {
        g.clearInput();  // 1002584f..10025872
        if (h != 2) clickSound(g);
        buttonAction(g, h, search);
        return;
    }
    // Nyanroid's: the button the host presses for the player (TextState::hostButton, host.hpp), taken as a click on
    // it: the same rules, the input cleared, the click sound and the action. In Printemps, which has no button 7,
    // actions 8..13 are buttons 7..12. No highlight: the pointer is not on it.
    if (t.hostButton == 0) return;
    const uint8_t action = t.hostButton;
    const bool titlePick = t.hostTitlePick;
    t.hostButton = 0;
    t.hostButtonWaits = false;
    t.hostTitlePick = false;
    const uint8_t b = g.volume() == Volume::Printemps && action >= 8 ? static_cast<uint8_t>(action - 1) : action;
    if (b == 0 || b > c.buttons || enabledButton(g, b, b, search) != b) return;
    g.clearInput();
    if (b != 2) clickSound(g);
    // The exit menu this opens is to pick "Return to Title" (its constructor takes the flag over).
    if (action == 13 && titlePick) g.boot.exitMenuHostPick = true;
    buttonAction(g, b, search);
}

// --- The click wait, state 0x12: sh FUN_10026dc0 (sp FUN_10022090, se FUN_100223b0, sa FUN_10022b40) ----

void clickWaitFrame(Game& g) {
    TextState& t = g.text;
    Interpreter& in = g.interp();
    const bool sh = g.volume() == Volume::Hiver;
    if (sh && in.fastForward) {  // 10026dcb..10026e02 (Hiver only)
        g.clearInput();
        in.waitSub = 0;
        g.setState(Run);
        return;
    }
    if (in.waitSub == 0) {  // 10026f75..10026fb6
        g.clearInput();
        t.cursorFrame = 0;
        in.waitSub = 1;
        t.lineEndStart = g.now();
        t.autoStart = g.now();
    } else if (in.waitSub == 1) {
        if (t.clickWaitMode != 0) {
            waitCursor(g, Cursor::Fixed);  // 10026e4f
            if (sh && t.clickWaitMode == 2) {
                t.windowButtons(g);  // 10026e5e
                if (g.input().wheel > 0) {
                    g.clearInput();
                    g.setReturnState(g.state());
                    g.setState(states::Backlog);
                    return;
                }
            }
        }
        // 10026e8e..10026eb9: click / Enter, Ctrl, the wheel down or skip mode (the byte against 1: sh 10026eb2,
        // sp 10022103, se 10022423, sa 10022bb3) end the wait.
        if (g.input().left || g.input().ctrl || g.input().wheel < 0 || in.skip == 1) {
            g.clearInput();
            in.waitSub = 2;
            return;
        }
        if (in.autoMode != 0) {  // against BL, zero: sh 10026ebf, sp 10022110, se 10022430, sa 10022bc0
            if (!voiceObject(g)) {
                if (autoElapsed(g, t.autoStart)) in.waitSub = 2;  // input not cleared
            } else if (voiceFinished(g)) {
                stopVoice(g);
                in.waitSub = 2;
            }
        }
    } else if (in.waitSub == 2) {  // 10026e2c
        in.waitSub = 0;
        g.setState(Run);
    }
}

// --- The page window fade: sh FUN_100306c0 (sp FUN_1002ad10, se FUN_1002b0f0, sa FUN_1002b880) ---------

void fadeFrame(Game& g) {
    TextState& t = g.text;
    Interpreter& in = g.interp();
    // In sub-state 0 of either direction the DLL divides by I+0x62c (sh DIV 0x10030781 / 0x10030802; sp
    // 0x1002add1 / 0x1002ae52 by I+0x800, se 0x1002b1b1 / 0x1002b232 by I+0x628, sa 0x1002b941 / 0x1002b9c2), with
    // no branch around it: a duration of 0 is a divide fault (#DE) in the frame thread, which nothing catches.
    // A: the process ends.
    if (t.fadeSub == 0 && (t.fadeDirection == 0 || t.fadeDirection == 1) && t.fadeDuration == 0)
        g.crash("op 4d's fade divides by a duration of 0 (sh DIV at 0x10030781 / 0x10030802), a divide fault: "
                "the game ends");
    auto progress = [&](int32_t full) -> uint32_t {
        // timeGetTime() - I+0x22a0, IMUL EAX,EDI (32-bit), XOR EDX,EDX, DIV [I+0x62c] (unsigned)
        const uint32_t start = stampTime(g, in.waitStart, "op 4d's fade (I+0x22a0)");
        return (static_cast<uint32_t>(g.now() - start) * static_cast<uint32_t>(full)) / t.fadeDuration;
    };
    auto cut = [&] {
        return g.input().ctrl || cfg8(g, kSkipWaits) != 0 || g.input().wheel < 0 || g.skipping();
    };
    if (t.fadeDirection == 0) {
        if (t.fadeSub == 0) {  // 1003074f..100307c3: fade out
            const int32_t full = mulDiv(cfg32(g, kOpacity), 0xff, 100);
            t.fadeFull = full;
            const int32_t a = static_cast<int32_t>(static_cast<uint32_t>(full) - progress(full));
            t.fadeAlpha = a;
            if (a <= 0 || cut()) {
                t.fadeAlpha = 0;
                t.fadeSub = 1;
            }
        } else if (t.fadeSub == 1) {  // 100306e5..100306fb: hidden; I+0x63d stays set
            t.windowVisiblePending = 0;
            t.windowVisible = 0;
            g.setState(Run);
        }
        return;
    }
    if (t.fadeDirection == 1) {
        if (t.fadeSub == 0) {  // 100307d0..1003083b: fade in
            const int32_t full = mulDiv(cfg32(g, kOpacity), 0xff, 100);
            t.fadeFull = full;
            const int32_t a = static_cast<int32_t>(progress(full));
            t.fadeAlpha = a;
            if (a >= full || cut()) {
                t.fadeAlpha = full;
                t.fadeSub = 1;
            }
        } else if (t.fadeSub == 1) {  // 1003071e..10030744
            t.fadeActive = 0;
            t.windowVisiblePending = 1;
            t.windowVisible = 1;
            g.setState(Run);
        }
    }
    // Any other direction matches neither branch: the state never goes back to 2 (as in the DLL).
}

// The mode-0 and mode-1 text layers as op b6, FUN_1001cf00 and the rebuild create them: mode 0 0x280 x 200
// (sp/se/sa 0x384 x 200) at (4, 4) with the text LOGFONT, mode 1 0x500 x 0x2d0 at (0, 0) with the page LOGFONT
// (sh 10023787..10023856 / 10023632..1002375b, 1001cf11..1001cfd2, 1002e744..1002e8e1 with the shared
// "SetFont" at 1002e910).
std::shared_ptr<TextLayer> mode0Layer(Game& g) { return makeTextLayer(g, K(g).mode0Width, 0xc8, LogFont::Text); }
std::shared_ptr<TextLayer> mode1Layer(Game& g) { return makeTextLayer(g, 0x500, 0x2d0, LogFont::Page); }

// Lays a whole line out on the current TextLine as the message redraws do (sh FUN_1002eef0 1002f018..1002f1b7,
// FUN_1002f720 1002f857..1002f9c9; sp FUN_10029e20 / FUN_1002a650, se FUN_1002a200 / FUN_1002aa30, sa
// FUN_1002a990 / FUN_1002b1c0): column, index, pen and I+4 reset, then the ADV loop's steps in one pass with
// the redraws' own column limit and line step (EBP; Consts::redrawAdv*) for both '＄' and the wrap, and no
// post-ruby limit. Ends when index > length.
void layOutAdv(Game& g, const std::string& text) {
    const Consts& c = K(g);
    TextState& t = g.text;
    TextLine& line = currentLine(t);
    t.column = 0;
    t.index = 0;
    t.penX = 0;
    t.penY = 0;
    t.rubyOpen = 0;
    t.length = cstrlen(text);
    do {
        rubyBracket(t, text, false);
        bool wrapTest = true;
        if (t.rubyOpen < 2) {
            drawUnit(g, text, line, t.index);
            t.index += 2;
            t.column += 2;
            if (pairAt(text, t.index) == 0x8190) {  // 1002f218..1002f243: to the new row
                t.index += 2;
                advNewRow(t, line, c.redrawAdvPitch);
                wrapTest = false;
            }
        } else if (t.rubyOpen == 2) {
            t.index = rubyAt(g, text, false);
        }
        if (wrapTest && t.column > c.redrawAdvWrap) {  // 1002f112
            if (kinsoku(c, pairAt(text, t.index))) {
                drawUnit(g, text, line, t.index);
                t.index += 2;
            }
            advNewRow(t, line, c.redrawAdvPitch);  // 1002f199..1002f1a5
        }
    } while (t.index <= t.length);
}

// Where the page redraw moves the pen (draw-text-layout.md 6.2; re-read in each game's function).
enum class RedrawStep : uint8_t {
    Break,         // '＄' and the plain wrap
    KinsokuBreak,  // the wrap after a held-back character, while text remains
    LineEnd,       // between two lines (not after the last)
};

// The page redraw's pen moves by game:
// - Hiver FUN_1002f250: x -= 0x2a, y = 0x30 for all (1002f4b0 / 1002f4b7, 1002f563 / 1002f56a, 1002f59b /
//   1002f5a2).
// - Printemps FUN_1002a180, not localised: x -= 0x2a, y = 0 for all (1002a3d0 / 1002a3d7, 1002a487 /
//   1002a494, 1002a4a2 / 1002a4ab, 1002a4d6 / 1002a4dd). The '＄' and line-end stores write EBX, which is 0
//   there: zeroed at 1002a192, and zeroed again after each of its two other uses, the '<' anchors (1002a265)
//   and the wrap test's index (1002a4b7); the ruby builder and AppendTextA preserve it. With the horizontal
//   font every segment starts 0x2a left of where the last one ended.
// - Ete FUN_1002a560: a break x = 0x1a, y += 0x1a (cave 10a53084 from 1002a873), the kinsoku break x -= 0x2a,
//   y = 0x30 (1002a7c0 / 1002a7c7), the line end x = 0x1a, y += 0x30 (cave 10a5309a from 1002a8ab).
// - Automne FUN_1002acf0: a break y += 0x1a, x = 0x1a (1002b003 / 1002b00a), the kinsoku break x -= 0x2a,
//   y = 0x30 (1002af50 / 1002af57), the line end y += 0x22, x = 0x1a (1002b03b / 1002b042).
void redrawBreak(Game& g, RedrawStep step) {
    TextState& t = g.text;
    switch (g.volume()) {
    case Volume::Printemps:
        t.penX -= 0x2a;
        t.penY = 0;
        return;
    case Volume::Ete:
    case Volume::Automne:
        if (step == RedrawStep::KinsokuBreak) {
            t.penX -= 0x2a;
            t.penY = 0x30;
        } else if (step == RedrawStep::Break) {
            t.penX = 0x1a;
            t.penY += 0x1a;
        } else {
            t.penX = 0x1a;
            t.penY += g.volume() == Volume::Ete ? 0x30 : 0x22;
        }
        return;
    case Volume::Hiver: break;
    }
    t.penX -= 0x2a;
    t.penY = 0x30;
}

}  // namespace

void ensureTextInterface(Game& g) {
    if (!g.text.interfaceLoaded) loadInterface(g);
}

// --- Cross-part functions ----------------------------------------------------------------------------------

void TextState::clearWindow(Game& game) {
    // FUN_10023d20, then TextClear (FUN_1003e280 / layer +0x60) on the message layer +0x278c and the name
    // layer +0x2780, as op 1c's redraw FUN_1002eef0 and the line ends do.
    (void)game;
    rubyReset(*this);
    textClearMessage(*this);
    textClearName(*this);
}

std::array<uint8_t, 0x100> TextState::lineBuffer() const {
    std::array<uint8_t, 0x100> b = lineTail;
    const size_t n = std::min<size_t>(currentLine.size(), b.size());
    for (size_t k = 0; k < n; ++k) b[k] = static_cast<uint8_t>(currentLine[k]);
    if (n < b.size()) b[n] = 0;
    return b;
}

void TextState::setLineBuffer(const std::array<uint8_t, 0x100>& bytes) {
    size_t n = 0;
    while (n < bytes.size() && bytes[n] != 0) ++n;
    currentLine.assign(reinterpret_cast<const char*>(bytes.data()), n);
    lineTail = bytes;
    lineKnown = true;
}

void TextState::setLine(std::string text) {
    currentLine = std::move(text);
    lineTail.fill(0);
    lineKnown = true;
}

void TextState::windowButtons(Game& game) { buttons(game, false); }

void TextState::searchWindowButtons(Game& game) { buttons(game, true); }

FontRequest logFont(const Game& game, LogFont which) {
    // The ctor's LOGFONTs (sh 1001c0cd (-26), 1001c282 (-24), 1001c2e9 / 1001c321 (-12), 1001c393 (-18); the
    // same heights in sp/se/sa: sp 10018f8c, 1001912c, 10019193, 100191cb, 10019243), italic 0; the face as
    // the DLL holds it. D3D9Font's CreateFontW passes its own charset (draw-font.md 4.1). SaveSlot: the save and
    // load screens' -16 (sh 1000cb05).
    static constexpr int32_t kHeights[6] = {-26, -24, -12, -12, -18, -16};
    const auto k = static_cast<size_t>(which);
    FontRequest r;
    r.height = kHeights[k];
    r.italic = false;
    r.charset = game.volume() == Volume::Hiver ? 0x80 : 0;
    r.face = game.dllWideString(K(game).faces[k]);
    return r;
}

FontRequest liveLogFont(const Game& game, LogFont which) {
    // The same LOGFONT copied by a constructor that runs after Initialize (the save / load screens', the
    // backlog's): its face from the string as the run has left it (Game::liveFace).
    FontRequest r = logFont(game, which);
    r.face = game.liveFace(K(game).faces[static_cast<size_t>(which)]);
    return r;
}

void appendText(Game& game, const std::shared_ptr<TextLayer>& layer, uint32_t colour, int32_t& x, int32_t& y,
                std::string_view text, const Layer* picture) {
    TextState& t = game.text;
    const std::string_view bytes = text.substr(0, text.find('\0'));  // std::string(ECX): strlen
    // FUN_100089b0 (sh; sp FUN_10008690, se FUN_10008560, sa FUN_10008740): out = (x, y), then with a layer
    // the five commands through layer + 0x60 (100089d3..10008a19). The string is converted first, layer or none
    // (FUN_10004070 at sh 1000894c, before the worker's null test at 100089bd; font.cpp appendTextWide).
    auto original = [&](int32_t px, int32_t py, int32_t& ox, int32_t& oy) {
        WideText wide = appendTextWide(bytes);
        // A: the uncaught "codecvt error" ends the process. B: the conversion reads stack bytes the binaries do not
        // settle (a pair code page 932 has no code for, or a lone lead byte that pairs with itself): the error and
        // state 6. The backlog page, the save slots, the choices, the names and the rubies come through here too.
        if (wide.end == WideText::End::Terminate) game.crash(wide.why + ": the game ends");
        if (wide.end == WideText::End::Unsettled)
            fail(game.where() + ": " + wide.why + " (B: the text depends on stack bytes the binaries do not settle)");
        ox = px;
        oy = py;
        // No layer, or a picture op 9c put in the slot: the five commands reach D3D9Layer's command function
        // (L:0x100020c0), which knows none of them and returns 0 without touching its arguments (L:0x1000247c), so
        // nothing is drawn and GetTextPos leaves the pen as (px, py), as for NULL.
        if (!layer) return;
        layer->setTextPos(px, py);
        layer->setShadowColor(0x10101);
        layer->setTextColor(colour);
        layer->addText(wide.text);
        layer->textPos(ox, oy);
    };
    if (!K(game).fanPatch) {
        original(x, y, x, y);
        return;
    }
    // Hiver as installed: the fan patch's detour (d3d9 FUN_1001d780). The column I+0x2218 = 0 (1001d792), the
    // backlog object's +0x17c = 0 while it exists (1001d7a5: the backlog page's column, so its text never wraps;
    // screen_backlog.cpp), the colour 0x5b85 on the name layer I+0x2780 (CMOVZ 1001d7cb), and Font+0x58 = 0
    // through [layer + 0x150] (1001d7d4; TextLayer's FontPatches::clearVertical does it at AddText).
    t.column = 0;
    if (game.backlogScreen.exists) game.backlogScreen.column = 0;
    // That read (MOV EAX,[EDX+0x150] at 1001d7ce) has no null test, unlike the original worker's TEST ESI,ESI
    // (sh 100089bd): a null layer is an access violation reading 0x150 in the frame thread, which nothing catches
    // (Himorogi's frame thread FUN_10009570 has no catch block, no module installs a filter or a vectored
    // handler). A: the process ends. A null layer gets here from the message layer in window type 2 or more
    // (op b6 destroys it and stores 0, 1002360b, and makes none) through op 0c's page redraw, or from a ruby
    // slot there (the builder stores 0 after DestroyLayer, 10023a9f, and makes none); no shipped script does that.
    // (In a Game that never ran initialize(), Nyanroid's tests, the interface layers the DLL has from the start
    // are missing: such a null draws nothing.)
    const bool isPicture = !layer && picture && picture->exists;
    if (!layer && !isPicture && t.interfaceLoaded)
        game.crash("the fan patch's AppendTextA detour reads a null layer (d3d9 0x1001d7ce reads address 0x150), "
                   "an access violation: the game ends");
    // A picture op 9c put in the slot (a D3D9Layer, InstantiationLayer's malloc(0xcc), L:0x10001170): [layer + 0x150]
    // lies 0x84 bytes past its block, the heap's next bytes, and the detour stores 0 at that dword + 0x58 (0x1001d7d4).
    // B: what lies there, and whether the store faults or lands on another block, the binaries do not settle.
    if (isPicture)
        fail(game.where() + ": the fan patch's AppendTextA detour reads [layer + 0x150] (d3d9 0x1001d7ce) of the picture "
             "op 9c put in a text layer's slot, past its 0xcc-byte block, and stores 0 at that dword + 0x58 (B: the "
             "heap's bytes there, which the binaries do not settle)");
    if (layer && layer == t.nameLayer) colour = 0x5b85;
    if (t.windowType != 1) {  // CMP byte [S+0x423b0],1 (1001d7dc)
        original(x, y, x, y);
        return;
    }
    // 1001d7e5..1001d843: drawn at (y + 2, 50 + 32 * ((1200 - x) / 42)) (IMUL 0x30c30c31, SAR 3 and the sign
    // added: a division toward zero); the drawn end kept (0x10040db0 / 0x10040db4) for the spinner; x comes
    // back unchanged and y as the drawn end x - 2, so the engine's advance down a column is the drawn advance
    // along the row.
    const int32_t xt = y + 2;
    const int32_t yt = static_cast<int32_t>(static_cast<uint32_t>((0x4b0 - x) / 0x2a) << 5) + 0x32;
    int32_t ex = 0, ey = 0;
    original(xt, yt, ex, ey);
    t.fanPenX = ex;
    t.fanPenY = ey;
    y = ex - xt + y;
}

std::shared_ptr<TextLayer> makeTextLayer(Game& game, int width, int height, LogFont font) {
    // The text, page, ruby and op 62 LOGFONTs are I's (I+0x27c0 / 0x281c / 8 / 0x64 / 0x1528): SetFont takes them as
    // the bytes hold them now (an overrun's store, interp_bytes.hpp).
    if (font == LogFont::Text || font == LogFont::Page || font == LogFont::RubyH || font == LogFont::RubyV ||
        font == LogFont::Panel) {
        const FontRequest r = interpLogFont(game, static_cast<int>(font), logFont(game, font));
        return makeTextLayer(game, width, height, r);
    }
    return makeTextLayer(game, width, height, logFont(game, font));
}

std::shared_ptr<TextLayer> makeTextLayer(Game& game, int width, int height, const FontRequest& font) {
    // CreateLayer(L"D3D9Font", 0, 0, w, h), FillRectLayer(layer, NULL, 0), +0x24, +0x3c(1), "SetFont"
    // (draw-font.md 4.3: the same sequence at all 17 sites; nothing between them draws text).
    std::shared_ptr<TextLayer> layer = game.createTextLayer(width, height);
    layer->fill(0);
    layer->setFont(font);
    return layer;
}

void TextState::drawWindow(Game& g) {
    // sh 10023ffc: nothing while I+0x1f1 is 0. Then by window type S+0x423b0 (1002401a; sp S+0x4295c tests
    // only zero, 1001ff34: any other value is the page window).
    if (windowVisible == 0) return;
    const Volume v = g.volume();
    const bool sp = v == Volume::Printemps;
    const bool sh = v == Volume::Hiver;
    // config + 0xc8 * 255 / 100 (sh 1007b080; IMUL, the signed magic 0x51eb851f >> 5).
    const int32_t opacity = mulDiv(cfg32(g, kOpacity), 0xff, 100);
    // The bar strip of the ADV and page windows: sp (0x258, 0x2bd) 0x262 x 0x14 (1002015d), se/sa/sh (0x232,
    // 0x2bd) 0x27a x 0x14 (se 1002033c, sa 100209dc, sh's page 100241fb).
    const int32_t stripX = sp ? 0x258 : 0x232, stripW = sp ? 0x262 : 0x27a;
    if (!sp && windowType == 2) {
        // Type 2 (sh 10024028..100240f5): the bar alone, its own indicators. Hiver leaves out button 1 (source
        // from x 0x14 at 0x246, 0x266 wide; 10024057); se / sa draw the whole strip (se 10020067, sa 10020707).
        if (sh)
            drawLayerXYWHAlpha(g, bar, 0x246, 0x2bd, 0x266, 0x14, 0x14, 0, 0x266, 0x14, 0xff);
        else
            drawLayerXYWHAlpha(g, bar, 0x232, 0x2bd, 0x27a, 0x14, 0, 0, 0x27a, 0x14, 0xff);
        indicators(g);
        return;
    }
    const bool page = sp ? windowType != 0 : windowType == 1;
    if (page) {
        if (fadeActive == 0) {
            // sh 100240fa..1002424b: the page window full screen at the opacity, the bar strip, the text layer at
            // (0, 0), the rubies at their own positions.
            drawLayerXYWHAlpha(g, window, 0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0, opacity);
            drawLayerXYWHAlpha(g, bar, stripX, 0x2bd, stripW, 0x14, 0, 0, stripW, 0x14, 0xff);
            drawTextXY(g, message, 0, 0, &messagePicture);
            drawRubies(g, 0, 0);
        } else {
            // Op 4d's fade (I+0x63d, 10024141 / 10024176; sp 1001ff80 / 1001ffb5): the two layers at I+0x634, no
            // text. The bar keeps that alpha for the indicators and the hover highlight. Only op 4d stores the alpha
            // with the flag; an overrun can set the flag first (a ruby position from slot 165, interp_bytes.hpp): the
            // alpha is then the heap's bytes (B).
            if (!fadeAlpha.stored()) {
                fail(g.where() + ": the page draw reads op 4d's fade alpha I+0x634 (sh 10024111), which no store has "
                     "reached yet (B: the heap's bytes, the interpreter being a `new` with no memset)");
            }
            drawLayerXYWHAlpha(g, window, 0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0, fadeAlpha);
            drawLayerXYWHAlpha(g, bar, stripX, 0x2bd, stripW, 0x14, 0, 0, stripW, 0x14, fadeAlpha);
        }
    } else if (windowType == 0) {
        // Type 0 (sh 10024271..1002456d; sp 100200a8.., se 1002028x.., sa 1002093x..).
        drawLayerXYWHAlpha(g, window, 0x3f, 0x21d, 0x47d, 0x9c, 0, 0, 0x47d, 0x9c, opacity);         // 100242c1
        drawLayerXYWHAlpha(g, windowFrame, 0, 0x1a4, 0x500, 0x12c, 0, 0, 0x500, 0x12c, 0xff);          // 100242f9
        if (sh)
            barSprites(g);  // FUN_100254b0 (100242fe)
        else
            drawLayerXYWHAlpha(g, bar, stripX, 0x2bd, stripW, 0x14, 0, 0, stripW, 0x14, 0xff);
        gaugeFrame(g);
        iconStepAndDraw(g);
        // The gauge (100244a2): frame (s16)I+0x4fa of the sheet, the stored alpha.
        drawLayerXYWH(g, gauge, 0x484, 0x1b2, 0x54, 0x68, 0, static_cast<int16_t>(lilyFrame) * 0x68, 0x54, 0x68);
        drawTextXY(g, nameLayer, 0xfa, 0x236, &namePicture);  // 100244c6
        // The message layer (100244e0): x sp 0x154 (1002033a), se 0x168 (1002051a), sa 0x17a (10020bba), sh
        // 0x154; y 0x23c.
        const int32_t messageX = v == Volume::Ete ? 0x168 : v == Volume::Automne ? 0x17a : 0x154;
        drawTextXY(g, message, messageX, 0x23c, &messagePicture);
        drawRubies(g, 0x154, 0x23c);  // 10024525: + (0x154, 0x23c) in all four
        // Op b4's picture, the scene's extra layer (1002456d; sp 100203cc, se 100205ac, sa 10020c4c).
        drawLayerXYWH(g, g.scene.extra, 0x41, 0x21f, 0xb2, 0x98, 0, 0, 0xb2, 0x98);
    } else {
        return;  // any other type: nothing (`goto 10024612`)
    }
    indicators(g);
}

void TextState::drawBarSprites(Game& game) { barSprites(game); }

void TextState::drawIndicators(Game& game) { indicators(game); }

void TextState::drawCards(Game& g) {
    const Consts& c = K(g);
    // The quick-save card (sh 10024aee..10024d76; sp 1002099f, se 10020b7e, sa 10021224): any non-zero phase,
    // stepped first, then DrawLayerXYWHAlpha(frame, the card sheet, dst (0x3a3 - x, 0x2bd - y, w, h) src (0, 0,
    // 0xde, h), alpha).
    if (quickSavePhase != 0) {
        if (quickSavePhase == 1) {
            if (g.previewing()) return;  // smooth motion's copy saves nothing: the real frame does
            // sh 10024b10: FUN_10030bd0 (sp FUN_1002b600, se FUN_1002b9e0, sa FUN_1002bb70) clears the input
            // (10030bf1..10030c0f), draws the frame layer (the latest GetFrameImage's capture) into the thumbnail
            // layer (a layer-to-layer draw, not one of the frame's: Game::frameLayerCapture), runs the save writer FUN_1001a120
            // into save slot 0 and writes save/config.dat: screens.hpp quickSave, save_data.cpp's.
            quickSave(g);
            quickSavePhase = 2;
            if (c.quickSaveStamp) quickSaveStart = g.now();
        } else {
            cardStep(g, quickSavePhase, quickSaveStart, quickSaveCard, c.quickSaveHold);
        }
        const auto& k = quickSaveCard;
        const size_t n = g.opCount();
        drawLayerXYWHAlpha(g, cardSheet, 0x3a3 - k[1], 0x2bd - k[2], k[3], k[4], 0, 0, 0xde, k[4], k[0]);
        g.track(n, {.key = trackKey(TrackedThing::Card, 0), .guarded = true});
    }
    if (c.quickLoadCard) {
        // The quick-load card (sa 1002124b.., sh 10024d87..10024ff2): the same from source y 0x17c at x 0x3cb;
        // its end sets I+0x25bf (sa +0x25bb) = 1 for state 0x1c.
        if (quickLoadPhase == 0) return;
        if (quickLoadPhase == 1) {
            quickLoadPhase = 2;  // 10024da9
            quickLoadStart = g.now();
        } else if (cardStep(g, quickLoadPhase, quickLoadStart, quickLoadCard, 800)) {
            quickLoadStep = 1;  // 10024fa4
        }
        const auto& k = quickLoadCard;
        const size_t n = g.opCount();
        drawLayerXYWHAlpha(g, cardSheet, 0x3cb - k[1], 0x2bd - k[2], k[3], k[4], 0, 0x17c, 0xde, k[4], k[0]);
        g.track(n, {.key = trackKey(TrackedThing::Card, 1), .guarded = true});
        return;
    }
    // sp / se's quick-load dialog (sp 100209e6..10020b4f, se 10020bc5..10020d2e; draw-scene.md 8.6), while sp
    // I+0x271a / se I+0x259a is set: a 0x3e x 0x3e patch of the card sheet over the screen and the box at A1;
    // in step 2 the hovered button's frame (source x 0xf0) at A1, in step 3 its pressed frame (0x145) at A2.
    if (quickLoadFlag == 0) return;
    drawLayerXYWHAlpha(g, cardSheet, 0, 0, 0x500, 0x2d0, 0x141, 0x65, 0x3e, 0x3e, quickLoadA);
    drawLayerXYWHAlpha(g, cardSheet, 0x17c, 0x104, 0x208, 0xd0, 0, 0xaa, 0x208, 0xd0, quickLoadA);
    const bool step2 = quickLoadStep == 2, step3 = quickLoadStep == 3;
    if ((step2 || step3) && (quickLoadHover == 1 || quickLoadHover == 2)) {
        const auto& r = quickLoadRects[quickLoadHover - 1u];
        const int32_t sy = quickLoadHover == 1 ? 0 : 0x30;
        if (step2) drawLayerXYWHAlpha(g, cardSheet, r[0] - 7, r[1] - 7, 0x55, 0x30, 0xf0, sy, 0x55, 0x30, quickLoadA);
        if (step3) drawLayerXYWHAlpha(g, cardSheet, r[0] - 7, r[1] - 7, 0x55, 0x30, 0x145, sy, 0x55, 0x30, quickLoadA2);
    }
}

void TextState::redrawMessage(Game& game) {
    // sh FUN_1002eef0 (EAX = I): ruby reset, TextClear both, the pending name at (0x10, 6) (all four), then
    // I+0x524 whole; I+0x223c = 0, I+0x227e = 0. The sub-state is left alone.
    rubyReset(*this);
    textClearMessage(*this);
    textClearName(*this);
    if (name) drawName(game, *name, 0x10, 6);
    colour = 0;
    cursorFrame = 0;
    instant = false;
    page.push_back(TextLine{currentLine, 0, {}});
    layOutAdv(game, currentLine);
}

void TextState::redrawBacklogName(Game& game) {
    // sh FUN_1002f5f0 (ESI = I): the name of backlog entry count - 1 (S+0x1182c + count * 0x100), when its
    // first byte is not 0, at (0x10, 6) (sp/se/sa (0, 6)) on the name layer, with no TextClear first.
    // The slot's first byte, then its strlen (1002f605, 1002f641..1002f659), at S+0x1182c + (count SHL 8) with no
    // bound (1002f5f5..1002f605): the count is any int32 (a variable store or a save), so the slot is read through
    // G's name block's view of S (nameByte: the name column 0x20000 bytes below the background name, 32-bit
    // arithmetic as the PC's). A count of 0 reads the text column's line 255, counts past 256 the voice column and
    // the name block, exact; a name with no NUL runs on into the next slot. Past what Nyanroid keeps: nameByte's stop
    // (C inside S, B outside it, thrown).
    const uint32_t at = (static_cast<uint32_t>(backlogCount) << 8) - 0x20100u;
    if (!named(game, at)) return;
    drawName(game, readName(game, at), K(game).backlogNamePenX, 6);
}

void TextState::redrawPage(Game& game) {
    // sh FUN_1002f250 (se FUN_1002a560, sa FUN_1002acf0, sp FUN_1002a180): colour 0, I+0x223c = 0,
    // I+0x227e = 0, TextClear the message layer (1002f265..1002f288), the pen to its start (1002f293 /
    // 1002f29d), then for k < I+0x628 (signed JLE 1002f2a7) backlog line count - n + k (S+0x192c + (count - n
    // + k) * 0x100, 1002f2ce..1002f2df; no bound) laid out whole with the page loop's rules (do ... while
    // index < length, 1002f584) and the page anchors for a ruby, each but the last followed by a line end
    // (1002f590..1002f5a2); then sub-state 3 and both timers (1002f5c3..1002f5db). The pen start, column limit
    // and moves are each game's own (Consts, redrawBreak): Printemps' redraw kept the vertical code its page
    // loop lost to the localiser.
    const Consts& c = K(game);
    colour = 0;
    cursorFrame = 0;
    instant = false;
    textClearMessage(*this);
    penX = c.redrawPenX;
    penY = c.redrawPenY;
    for (int32_t k = 0; k < pageLines; ++k) {
        // The slot S+0x192c + ((count - n + k) SHL 8) (SUB, ADD, SHL: 32-bit, no bound) through G's name block's view
        // of S (nameByte, the text column 0x30000 below the background name): the count is any int32 a variable store
        // or a save puts there. The PC reads its strlen (1002f2e6..1002f2f9) and then, in the layout below, at most
        // 3 bytes past the NUL (the last unit's second byte and pairAt's look-ahead after it): those strlen + 4 bytes
        // are read exactly through nameByte (its stop, C inside S or B outside it, where they run past what Nyanroid
        // keeps). The line is then padded with zeros to the slot's 0x100 bytes without a read: the layout never
        // reaches them, so a short line near the edge of what Nyanroid keeps runs on as on the PC (EXE).
        const uint32_t slot = static_cast<uint32_t>(backlogCount) - static_cast<uint32_t>(pageLines) +
                              static_cast<uint32_t>(k);
        const uint32_t at = (slot << 8) - 0x30000u;
        std::string text = readName(game, at);
        const size_t read = text.size() + 4;
        while (text.size() < read) text += static_cast<char>(nameByte(game, at + static_cast<uint32_t>(text.size())));
        if (text.size() < 0x100) text.resize(0x100, '\0');
        page.push_back(TextLine{text, 0, {}});
        TextLine& line = page.back();
        column = 0;
        index = 0;
        rubyOpen = 0;
        length = cstrlen(text);
        do {  // 1002f2e4..1002f58e: do ... while (index < length)
            rubyBracket(*this, text, true);
            bool wrapTest = true;
            if (rubyOpen < 2) {
                drawUnit(game, text, line, index);
                index += 2;
                column += 2;
                if (pairAt(text, index) == 0x8190) {  // 1002f54e..1002f563
                    index += 2;
                    newRow(line, index);
                    redrawBreak(game, RedrawStep::Break);
                    column = 0;
                    wrapTest = false;
                }
            } else if (rubyOpen == 2) {
                index = rubyAt(game, text, true);
            }
            if (wrapTest && column > c.redrawWrap) {  // 1002f3ed
                if (kinsoku(c, pairAt(text, index))) {
                    drawUnit(game, text, line, index);
                    index += 2;
                    if (index < length) {  // JGE 1002f4ae
                        newRow(line, index);
                        redrawBreak(game, RedrawStep::KinsokuBreak);
                    }
                } else {
                    newRow(line, index);
                    redrawBreak(game, RedrawStep::Break);
                }
                column = 0;
            }
        } while (index < length);
        if (k != pageLines - 1) redrawBreak(game, RedrawStep::LineEnd);  // 1002f590..1002f5a2
        column = 0;
    }
    sub = 3;
    lineEndStart = game.now();
    autoStart = game.now();
}

void TextState::redrawLine(Game& game) {
    // sh FUN_1002f720: colour 0, TextClear the name layer (1002f735..1002f74c), the name at (0x10, 8) (sp/se
    // (0, 8), sa (0, 6)), I+0x223c = 0, I+0x227e = 0, TextClear the message layer (1002f831..1002f854), I+0x524
    // whole with the ADV rules (no ruby reset first: new ruby layers take the next slots); then both timers
    // and sub-state 3 (1002f9cf..1002f9ec).
    const Consts& c = K(game);
    colour = 0;
    textClearName(*this);
    if (name) drawName(game, *name, c.loadNamePenX, c.loadNamePenY);
    cursorFrame = 0;
    instant = false;
    textClearMessage(*this);
    page.push_back(TextLine{currentLine, 0, {}});
    layOutAdv(game, currentLine);
    lineEndStart = game.now();
    autoStart = game.now();
    instant = false;
    sub = 3;
}

void TextState::resumeClickWait(Game& game) {
    // sh FUN_1002eeb0: I+0x223d = 1, I+0x1e9 = 2, I+0x22a8 = I+0x22ac = now.
    game.interp().waitSub = 1;
    clickWaitMode = 2;
    lineEndStart = game.now();
    autoStart = game.now();
}

void TextState::clearScene(Game& game) {
    // sh FUN_1001cf00: window type 0 (1001cf0b), the text layer destroyed and made again for mode 0 at (4, 4)
    // with "SetFont" I+0x27c0 (1001cf11..1001cfd2; sp/se/sa 0x384 wide, 10019eff, 10019934, 10019d34), the 20
    // ruby layers destroyed and I+4 = I+5 = 0 (1001d05f..1001d08b), the speaker name freed and I+0x1f0 = 0
    // (1001d13c..1001d158), TextClear on the message and name layers (1001d15e..1001d18f), the page counter
    // I+0x628 = 0 and I+0x1f0 = 0 again (1001d366 / 1001d36c; the page counter sp 10019f94, se 10019d41, sa
    // 1001a141). (Its four heap blocks I+0x2134..0x2140 freed at 1001cfd9..1001cffb have no field here:
    // nothing in Nyanroid reads them. Its voice-name memset 1001d12f is SoundState::clearScene.)
    windowType = 0;
    messagePicture.reset();  // DestroyLayer of whatever the dword holds (1001cf11..1001cf25): a picture op 9c put there
    message = mode0Layer(game);
    rubyReset(*this);
    name.reset();
    byte1f0 = 0;
    textClearMessage(*this);
    textClearName(*this);
    pageLines = 0;
}

void TextState::reset(Game& game) {
    clearScene(game);
    // FUN_1000bd70: the window type S+0x423b0 = 0 again (1000bd82), the backlog count S+0x1928 = 0 (1000bdde;
    // sp 1000b448, se 1000b76e, sa 1000b93e) and all 256 slots of the three arrays zeroed (1000bdea..1000be3c).
    windowType = 0;
    backlogCount = 0;
    backlog.fill(BacklogEntry{});
    // FUN_1001d470 after them (1001d4bd..1001d64a).
    windowVisible = windowVisiblePending = plainBg = plainBgPending = 0;
    sub = 0;
    lilyFrame = 0;
    iconVariant = 0;
    iconAlpha = 0;
    iconPhase = 0;
    quickSavePhase = 0;
    quickSaveStart.zero();  // 1001d626
    quickSaveCard[0] = 0;
    quickLoadPhase = 0;
    quickLoadStart.zero();  // 1001d638
    quickLoadCard[0] = 0;
    // I+0x25be (1001d541; sp +0x271a 10019e0a, se +0x259a 10019dc4, sa +0x25ba 1001a1c4): Printemps' and
    // Ete's quick-load byte, which their button 9 (sp 8) sets; Automne's and Hiver's buttons never set theirs.
    quickLoadFlag = 0;
    quickLoadStep = 0;  // I+0x25bf (1001d547)
    fadeDirection = 0;  // 1001d644
    fadeActive = 0;     // 1001d64a
}

void TextState::rebuildWindowLayers(Game& game) {
    // sh FUN_1002ddc0 1002e63a..1002e91e: type 1 (1002e640): the page window image (the DLL's format with
    // MOVSX of the type, 1002e6fb..1002e719) and a 0x500 x 0x2d0 text layer (1002e744..1002e779); type 0
    // (1002e7cd): the ADV window image (1002e869) and the mode-0 text layer at (4, 4) (1002e88e..1002e8e1);
    // any other type rebuilds neither (JNZ 1002e7cf). se FUN_10029320 tests == 1 (10029b42) then == 0
    // (10029ccc), sa FUN_10029ab0 likewise (1002a2cc), with 0x384-wide mode-0 layers (sa 1002a520); sp
    // FUN_10028f80 tests only for zero (10029778): any non-zero type rebuilds the page window.
    // Each branch: DestroyLayer, a 32 x 32 layer and LoadImageLayer for the window (1002e6a0..1002e719,
    // 1002e7e3..1002e869), DestroyLayer and the text layer made again (a fresh, empty texture: what Nyanroid
    // kept of the old text goes with it).
    const Consts& c = K(game);
    const bool page = game.volume() == Volume::Printemps ? windowType != 0 : windowType == 1;
    if (page) {
        createLayer(window, 0x20, 0x20);
        loadImageLayer(game, window, format1(game.dllWideString(c.pageWindowFmt), static_cast<int8_t>(windowType)));
        messagePicture.reset();  // DestroyLayer of whatever the dword holds (1002e66e..1002e686), a picture too
        message = mode1Layer(game);
        this->page.clear();
    } else if (windowType == 0) {
        createLayer(window, 0x20, 0x20);
        loadImageLayer(game, window, game.dllWideString(c.advWindowPath));
        messagePicture.reset();  // (1002e7fb..1002e813)
        message = mode0Layer(game);
        this->page.clear();
    }
}

void TextState::reloadWindowImages(Game& game) {
    // sh FUN_1001d380: the window layer I+0x2770 from the ADV window image (1001d387..1001d3f6) and I+0x2774
    // from the window frame (1001d40a..1001d461).
    const Consts& c = K(game);
    createLayer(window, 0x20, 0x20);
    loadImageLayer(game, window, game.dllWideString(c.advWindowPath));
    createLayer(windowFrame, 0x20, 0x20);
    loadImageLayer(game, windowFrame, game.dllWideString(c.framePath));
}

// --- Opcodes and states --------------------------------------------------------------------------------------

void registerText(Registry& r, Volume v) {
    const bool sp = v == Volume::Printemps;
    const bool sh = v == Volume::Hiver;

    // 00 Text (sh FUN_1001efd0 and, as installed, the fan patch's d3d9 0x1001d900; sp FUN_1001bbd0, se
    // FUN_1001b7c0, sa FUN_1001bc30). next = pc + byte 1 + byte 3 (the fan patch: + ((strlen + 4) & ~3)),
    // which Game::next() already is.
    r.op(0x00, [sp](Game& g, const Instruction& ins) -> uint32_t {
        const Consts& c = K(g);
        TextState& t = g.text;
        Interpreter& in = g.interp();
        const std::string field = g.stringOf(ins);  // byte 3 bytes (the padded text)
        const std::string str = cstr(field);
        // The heap copy I+0x21f0: new(byte 3 + 1) zeroed, byte 3 bytes copied (1001efec..1001f065); the fan
        // patch copies strlen + 1 (0x1001da18..0x1001da28).
        t.line = c.fanPatch ? str + '\0' : field + '\0';
        t.hasText = true;
        // I+0x524: strlen bytes into the zeroed 0x100 buffer (1001f078..1001f0b0; no bound in the DLL, the
        // longest shipped line is 236 bytes).
        t.setLine(c.fanPatch ? fanPatchCopy(str) : str.substr(0, 0xff));  // (after the memset, 1001f06a)
        // The backlog slot (count not incremented here: the loop does it).
        backlogWrite(g, c.fanPatch ? fanPatchCopy(str) + '\0' : (field + '\0').substr(0, 0x100), c.fanPatch);
        const uint32_t next = Game::next(ins);
        in.resume = next;  // I+0x21ec (1001f288)
        if (!in.fastForward) {
            g.setState(states::Text);  // 1001f449
            t.sub = 0;                 // 1001f451
            return next;
        }
        // Fast-forward: the line is finished here, undrawn. The name test and its strlen read the script's own
        // bytes ([ESP+0x14] = pc + byte 1; sh 1001f294..1001f2b7, sp 1001be94.., se 1001ba84.., sa 1001bef4..;
        // the fan patch strcpy_s's them, 0x1001dbf2..0x1001dc09): past the field when it holds no NUL, up to the
        // NUL the loader puts after the script.
        const std::string own = scriptCstr(g, ins);
        if (pairAt(own, 0) == 0x8194) {  // 1001f298..1001f31e
            storeName(t, own);
            g.setState(Run);
            return next;
        }
        if (sp) {
            t.countBacklogLine();  // sp 1001bf2e: no window-type test, no page counter
            finishSlotEffects(g);  // sp 1001bf34..1001bf54
        } else {
            t.countBacklogLine();                  // 1001f335
            if (t.windowType == 1) ++t.pageLines;  // 1001f33b..1001f343
        }
        g.setReadFlag(in.messageId, 1);  // 1001f349 (the fan patch 0x1001dc31)
        t.name.reset();
        t.byte1f0 = 0;
        if (c.fanPatch) {
            // Hiver as installed (d3d9 0x1001dc0e..0x1001dcc3, the same stores up to here): where the original
            // stops the voice, `CMP byte [config + 0xcd],1; JNZ; INT3` (0x1001dc64..0x1001dc6d). The breakpoint
            // exception has no handler: no frame between it and Himorogi's frame thread registers one (the
            // dispatcher sh 1001d8f0, the step 1001d880, the state switch 1000acf0, UpdateFrame 1000c1b0, the
            // detour 0x1001d900), the thread function FUN_10009570's EH table (0x10048800) has no try block
            // and is /EHs, the CRT's thread filter (_XcptFilter) has no entry for it, and no module installs a
            // filter or a vectored handler: the game ends. Otherwise the voice is not stopped (as in the
            // original, which stops it only for 1).
            if (cfg8(g, kVoiceCut) == 1)
                g.crash("the fan patch's text command reaches its int3 (d3d9 0x1001dc6d) on a fast-forwarded line "
                        "with config + 0xcd == 1: the game ends");
        } else if (cfg8(g, kVoiceCut) == 1) {
            stopVoice(g);  // 1001f379..1001f3d4: the voice stopped and freed when config + 0xcd == 1
        }
        clearVoiceName(g);    // 1001f3e6
        rubyReset(t);         // 1001f3ef
        textClearMessage(t);  // 1001f40b
        textClearName(t);     // 1001f427
        g.setState(Run);      // 1001f437
        return next;
    });
    // Done (EXE): the handler (sh 1001efd0..1001f45a, sp 1001bbd0.., se 1001b7c0.., sa 1001bc30..), the fan
    // patch's replacement (d3d9 0x1001d900..0x1001dcee) and the loops and redraws it starts are kept store for
    // store; the fan patch's int3 on the fast-forward path (0x1001dc6d) ends the game (Game::crash: the host closes it).

    // 0c MessageId (sh FUN_1001f960, sp FUN_1001c490, se FUN_1001c110, sa FUN_1001c580): I+0x21f4 = the u32
    // at +4; a fast-forward over an unread line (skip unread off) stops here.
    r.op(0x0c, [sp](Game& g, const Instruction& ins) -> uint32_t {
        TextState& t = g.text;
        Interpreter& in = g.interp();
        const uint32_t id = g.u32(ins, 4);
        in.messageId = id;  // 1001f98c
        if (in.fastForward && cfg8(g, kSkipUnread) == 0 && g.readFlag(id) == 0) {  // 1001f97f..1001f9a5
            // FUN_1002ddc0 (1001f9b3; sp FUN_10028f80 1001c4e4, se FUN_10029320 1001c163, sa FUN_10029ab0
            // 1001c5d3): the scene's rebuild, which ends with this part's rebuildWindowLayers().
            g.scene.rebuild(g);
            // Per named slot (1001fa30..1001fd04): a looping tween restarted from the reloaded layer (not sp),
            // then the slot's rectangle; then the background, the named slots and the extra layer shown
            // (1001fd13..1001fd9c; sp 1001c4e9.., op 1b's block): the scene part's catch-up placement for op 0c.
            g.scene.placeAfterLineStop(g);
            in.fastForward = false;  // 1001fda7
            if (!sp && t.windowType != 0) {  // 1001fdae (se 1001c55e, sa 1001c9ce)
                in.windowShown = 1;  // 1001fdbe
                t.windowVisible = 1;    // 1001fdc5
                t.fadeActive = 0;       // 1001fdcc
                if (t.pageLines != 0) {
                    t.redrawPage(g);  // 1001fdd5
                    // The pen to the next column, x -= 0x2a, y = 0x30, in all three (1001fdda / 1001fde7; se
                    // 1001c58a / 1001c597 and sa 1001c9fa / 1001ca07, leftovers of the vertical page there).
                    t.penX -= 0x2a;
                    t.penY = 0x30;
                }
                t.sub = 0;  // 1001fdf5
            }
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // 3f BacklogText (sh FUN_1001f460, sp FUN_1001c080, se FUN_1001bc50, sa FUN_1001c0c0): a line that goes to
    // the backlog only. next = pc + byte 1 + byte 3.
    r.op(0x3f, [sh](Game& g, const Instruction& ins) -> uint32_t {
        TextState& t = g.text;
        const std::string field = g.stringOf(ins);
        t.line = field + '\0';  // I+0x21f0 (1001f47d..1001f4f6)
        t.hasText = true;
        if (sh) t.setLine(cstr(field).substr(0, 0xff));  // Hiver only: I+0x524, memset and copy (1001f4fb..1001f540)
        backlogWrite(g, (field + '\0').substr(0, 0x100), false);
        t.countBacklogLine();  // 1001f762
        clearVoiceName(g);     // 1001f768 (sp 0x100 bytes)
        t.name.reset();        // 1001f77b..1001f796
        g.setState(Run);       // 1001f7a1
        return Game::next(ins);
    });

    // 40 WindowVisible (sh FUN_1001fe30, sp FUN_1001c820, se FUN_1001c5e0, sa FUN_1001ca50): byte 2 == 2 clears
    // I+0x1f3 / +0x1f4; any other value goes to I+0x1f2 and I+0x1f1 as it is.
    r.op(0x40, [](Game& g, const Instruction& ins) -> uint32_t {
        TextState& t = g.text;
        const uint8_t value = g.u8(ins, 2);
        if (value == 2) {
            t.plainBg = 0;  // 1001fe50
            t.plainBgPending = 0;
        } else {
            t.windowVisiblePending = value;  // 1001fe6a
            t.windowVisible = value;         // 1001fe79
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // 35 SaveIconFlash (sh FUN_10021610, sp FUN_1001dd40, se FUN_1001db60, sa FUN_1001e220): the icon variant
    // (byte 3) and its start time; nothing under fast-forward. The fades run in the window draw (drawWindow()).
    r.op(0x35, [](Game& g, const Instruction& ins) -> uint32_t {
        TextState& t = g.text;
        if (!g.interp().fastForward) {  // 10021626
            t.iconVariant = g.u8(ins, 3);  // 10021641
            t.iconAlpha = 0;
            t.iconPhase = 0;
            t.iconStart = g.now();  // 10021653..1002165f
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // 54 ClickWait (sh FUN_100215b0, sp FUN_1001dcf0, se FUN_1001db10, sa FUN_1001e1d0).
    r.op(0x54, [sh](Game& g, const Instruction& ins) -> uint32_t {
        Interpreter& in = g.interp();
        const uint32_t next = Game::next(ins);
        if (sh) in.resume = next;              // 100215c3 (Hiver only)
        g.text.clickWaitMode = g.u8(ins, 3);   // 100215d9
        if (in.fastForward) {
            g.setState(Run);  // 100215e8
        } else {
            in.waitSub = 0;   // 100215f6
            g.setState(states::ClickWait);
        }
        return next;
    });
    r.state(states::ClickWait, clickWaitFrame);

    // b6 TextMode (sh FUN_10023590, sp FUN_1001f480, se FUN_1001f5a0, sa FUN_1001fc40): the window type, and
    // the window image and text layer made again for it, in the D3D9Font / D3D9Layer branches: GetBufferingMode()
    // (its import sh 0x1007a1ac, sp 0x1006ef38, se 0x10072f98, sa 0x10074018) is 3. All four FLOWERS.exe call
    // InitializeDesplay(hwnd, 3) (0x401be5..0x401be8, delay-load slot 0x433e00); Himorogi (the same build in all
    // four) keeps it (0x10003350), CreateFrameBuffer clamps it to 1..3 into the mode (0x100033b3..0x100033b8) that
    // GetBufferingMode returns (0x10003640); SetBufferingMode is imported by none of the EXEs and Script.dlls.
    r.op(0xb6, [sp](Game& g, const Instruction& ins) -> uint32_t {
        const Consts& c = K(g);
        TextState& t = g.text;
        const uint8_t mode = g.u8(ins, 2);
        t.windowType = mode;  // 100235d4
        t.window.reset();   // DestroyLayer I+0x2770 (100235eb)
        t.message.reset();  // DestroyLayer I+0x278c (10023605): what Nyanroid kept of its text goes with it
        t.messagePicture.reset();  // (or the picture op 9c put there)
        t.page.clear();
        const bool page = sp ? mode != 0 : mode == 1;  // sp 1001f507 tests only for zero
        if (page) {
            // 10023632..10023770: the page window image (the DLL's format with MOVSX mode), a 0x500 x 0x2d0 text
            // layer at (0, 0) with the mode-1 font I+0x281c, and the pen to the page start (10023766 / 10023770;
            // sp 1001f64e / 1001f658, se 1001f776 / 1001f780, sa 1001fe16 / 1001fe20).
            createLayer(t.window, 0x20, 0x20);
            loadImageLayer(g, t.window, format1(g.dllWideString(c.pageWindowFmt), static_cast<int8_t>(mode)));
            t.message = mode1Layer(g);
            t.penX = c.pagePenX;
            t.penY = c.pagePenY;
        } else if (mode == 0) {
            // 10023787..10023856: the ADV window image and the mode-0 text layer at (4, 4) with I+0x27c0.
            createLayer(t.window, 0x20, 0x20);
            loadImageLayer(g, t.window, g.dllWideString(c.advWindowPath));
            t.message = mode0Layer(g);
        }
        // Type 2 (and 3..255 in se/sa/sh) makes neither (10023621 / 10023781).
        g.setState(Run);  // 10023869
        return Game::next(ins);
    });

    // 4c NewPage (sh FUN_10023890, sp FUN_1001f7b0, se FUN_1001f8a0, sa FUN_1001ff40).
    r.op(0x4c, [](Game& g, const Instruction& ins) -> uint32_t {
        const Consts& c = K(g);
        TextState& t = g.text;
        t.pageLines = 0;                                    // 100238a8
        if (t.message) textClearMessage(t);                 // 100238b6..100238c5
        t.penX = c.pagePenX;                                // 100238c9
        t.penY = c.pagePenY;                                // 100238d3
        rubyReset(t);                                       // 100238dd
        g.setState(Run);                                    // 100238ea
        return Game::next(ins);
    });

    // 4d PageWindowFade (sh FUN_10023900, sp FUN_1001f820, se FUN_1001f910, sa FUN_1001ffb0): byte 3 the
    // direction, the u32 at +4 the duration; state 0x29 (sp/se/sa 0x28) runs the fade.
    r.op(0x4d, [v](Game& g, const Instruction& ins) -> uint32_t {
        TextState& t = g.text;
        t.fadeDuration = g.u32(ins, 4);   // 10023916
        t.fadeDirection = g.u8(ins, 3);   // 10023928
        t.fadeSub = 0;                    // 10023934
        t.fadeActive = 1;                 // 1002393a
        if (t.fadeDirection != 0) {
            t.fadeAlpha = 0;              // 10023948
            t.windowVisiblePending = 1;   // 1002394e
            t.windowVisible = 1;          // 10023954
        } else {
            t.fadeAlpha = mulDiv(cfg32(g, kOpacity), 0xff, 100);  // 1002395c..10023979
        }
        g.interp().waitStart = g.now();  // I+0x22a0 (sp +0x2098, se +0x227c, sa +0x229c), 1002398b
        g.setState(stateFor(v, StateKind::WindowFade));  // 10023993
        return Game::next(ins);
    });
    r.state(stateFor(v, StateKind::WindowFade), fadeFrame);

    // State 3 (sh FUN_1000acf0 case 3, 1000ad30): window type 1 runs the page loop, 0 the ADV loop, anything
    // else nothing (se 1000a7ce, sa 1000a9ae); sp (1000a4dd) runs the page loop for any non-zero type.
    r.state(states::Text, [sp](Game& g) {
        const uint8_t type = g.text.windowType;
        if (sp) {
            type != 0 ? pageLoop(g) : advLoop(g);
        } else if (type == 1) {
            pageLoop(g);
        } else if (type == 0) {
            advLoop(g);
        }
    });

    // The interpreter ctor's window layers (FUN_1001b840), made at Initialize (Game::initialize()). A Game whose
    // front end never runs initialize() (Nyanroid's own tests) gets them on its first frame's draw instead. The
    // window block itself is drawn by the scene draw (TextState::drawWindow / drawCards), the wait cursor and the
    // hover highlight by the state functions (waitCursor, buttons).
    r.init([](Game& g) {
        if (!g.text.interfaceLoaded) loadInterface(g);
    });
    r.draw([](Game& g) {
        if (!g.text.interfaceLoaded) loadInterface(g);
    });

    // The text part's share of the interpreter reset (Game::resetInterpreter).
    r.reset([](Game& g) { g.text.reset(g); });
}

}  // namespace nyan::ig
