// The choice part: op 1c (begin a list), op 1d (add an option), op 1b (show the menu), the choice menu
// (state 7), the choice-snapshot stack (se/sa/sh) and back to the previous choice (window button 7).
// Traced in all four Script.dlls (private notes innocentgrey-trace/op_1b.md, op_1c.md, op_1d.md, vm.md);
// addresses are Hiver's unless a game is named. The four state-7 functions (Hiver FUN_100277c0,
// Automne FUN_100234c0, Ete FUN_10022d30, Printemps FUN_10022940) are the same code apart from field
// and table offsets, global addresses (the strings, the config block), the option layer height, and
// Printemps' missing first-script test and snapshot depth: their disassemblies with offsets and
// addresses normalised differ in nothing else (re-diffed in review, 2026-12-10). The sub-state jump
// tables (Hiver 0x100289d0/0x100289b4, Automne 0x100246d0/0x100246b4, Ete 0x10023f40/0x10023f24,
// Printemps 0x10023b2c/0x10023b10, read with pe.py): 0, 1, 2, 3, 4 and 0x14 have cases, 5..0x13 the
// return; negative values are above 0x14 unsigned (`CMP 0x14; JA`) and return too.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

#include "nyan/common/error.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/interp_bytes.hpp"

namespace nyan::ig {

Layer& optionPicture(Game& g, int i) {
    if (i == 6) return g.scene.sheet;
    if (i == 7) return g.scene.flash;
    return g.choice.layers[static_cast<size_t>(i)].picture;
}

namespace {

using states::Run;

// sin(deg * pi / 180) as the menu's two callers compute it (the cursor glide, deg 90..179; the particles, deg
// 0..179): FILD, FMUL pi, FDIV 180 in the x87 unit, then the CRT's sine FUN_10066450 (sp/se/sa the same CRT
// code, and its constants and 64-entry table byte for byte: sh 0x10070c90..0x10071517, sp 0x10065540.., se
// 0x10069600.., sa 0x1006a610..). The CRT takes its SSE2 sine (0x100667d0 -> 0x100667ee..0x10066946) whenever
// __use_sse2_mathfcns [0x10b2b55c] is set (any SSE2 processor) and the MXCSR and x87 exception masks are all
// set (0x1006645c..0x10066484); the x87 precision is not tested, so the sine itself never depends on it. That
// code emulated in IEEE doubles from Script.dll's tables gives, for every degree 0..179, the correctly rounded
// sine (glibc's std::sin bit for bit). Of the values the callers can meet only three lie within an ulp of a
// truncation boundary (the glide's t = 0 and t = 60 for any distance up to 4096, the particles' 90 degrees), so
// those are pinned to the CRT's results and any sine within an ulp gives the DLL's positions and alphas.
// Guess: the x87 precision of the arguments. Windows starts each thread at 0x27f (53 bits) and Himorogi makes
// the device on the main thread before it starts the frame thread (InitializeScripter H:0x10009af0), without
// D3DCREATE_FPU_PRESERVE (H:0x10005195..0x1000519b): if the system's Direct3D runtime lowered the frame thread
// to 24 bits, the arguments and products would round to floats and a glide step could land a pixel off.
double menuSine(int deg) {
    if (deg == 90) return 1.0;
    if (deg == 30 || deg == 150) return 0x1.fffffffffffffp-2;  // the double below 0.5
    return std::sin(static_cast<double>(deg) * 3.141592653589793 / 180.0);
}

// Names the menu passes to Himorogi, Sound.dll and the backlog, read from the player's Script.dll at
// run time (virtual addresses per game). Read with pe.py and at their use sites in state 7.
struct DllNames {
    uint32_t firstScript;    // the script the title's new game loads (ASCII): the window-button and
                             // back-to-choice tests (Hiver 0x1002788f / 0x100323ab; none in Printemps)
    uint32_t hoverSe;        // ASCII SE name, hover (Hiver MOV ECX at 0x10027e09)
    uint32_t clickSe;        // ASCII SE name, pick (Hiver 0x10027ee0)
    uint32_t markOpen;       // backlog marker before the option text (Hiver 0x10028787)
    uint32_t markClose;      // and after it (Hiver 0x100287e4)
    uint32_t frameImage;     // UTF-16 picture name loaded into I+0x2794 by the interpreter's constructor
    uint32_t particleImage;  // UTF-16 picture name loaded into I+0x2790
};

const DllNames& dllNames(Volume v) {
    // Printemps: SE 0x10022f69 / 0x10023040, markers 0x100238e7 / 0x10023944, pictures FUN_10018760
    // 0x10018b56 / 0x10018bb5. Ete: 0x10022dff, 0x10023379 / 0x10023450, 0x10023cf7 / 0x10023d54,
    // FUN_10018240 0x1001869d / 0x100186fc. Automne: 0x1002358f, 0x10023b09 / 0x10023be0, 0x10024487 /
    // 0x100244e4, FUN_10018630 0x10018a9f / 0x10018afe. Hiver: as above, FUN_1001b840 0x1001bcaf / 0x1001bd0e.
    static const DllNames sp{0, 0x10064f44, 0x10064f4c, 0x10064f58, 0x10064f60, 0x10064da4, 0x10064dcc};
    static const DllNames se{0x10068f4c, 0x10068f54, 0x10068f5c, 0x10068f68, 0x10068f70, 0x10068dd8, 0x10068e00};
    static const DllNames sa{0x10069ebc, 0x10069ec4, 0x10069ecc, 0x10069ed8, 0x10069ee0, 0x10069d48, 0x10069d70};
    static const DllNames sh{0x100703c0, 0x100703c8, 0x100703d0, 0x100703dc, 0x100703e4, 0x100702ac, 0x100702d4};
    switch (v) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

// The four option rectangles (SetRect at 0x1002793b..0x100279ad; FUN_1002e950 0x1002e98a..0x1002e9fc;
// the same constants in all four games).
constexpr ChoiceRect kRects[4] = {
    {0x84, 0xba, 0x40f, 0x104}, {0xe5, 0x108, 0x470, 0x152}, {0x145, 0x156, 0x4d0, 0x1a0}, {0x24, 0x6c, 0x3af, 0xb6}};

// The option layers' height: 0x28 in Printemps, Ete and Automne (state 7 and the restore: sp 0x10029b54 /
// 0x10029b6b, se 0x10029f34 / 0x10029f4b, sa 0x1002a6c4 / 0x1002a6db); 0x1a in Hiver's file (0x100279e6 /
// 0x100279fd, FUN_1002e950 0x1002ea34 / 0x1002ea4b), which the GOG release's fan patch rewrites to 0x20
// in memory (config.json memory_patcher, "Script.dll+000279E6h" .. "+0002EA4Bh": "6A 20"). Nyanroid runs
// Hiver as installed, as its op 00 decoder does.
int optionLayerHeight(Volume v) { return v == Volume::Hiver ? 0x20 : 0x28; }

// The chosen-flag table in the config block: Hiver 0x1007b618 (config + 0x660); Printemps 0x100703b7,
// Ete 0x10074417, Automne 0x10075497 (config + 0x65f). 4 bytes a choice id: [id * 4 + option].
size_t chosenFlags(const Game& g) { return g.configOffset(0x660, 0x65f); }

// A C string's view of a byte buffer: up to its first NUL.
std::string cstr(const std::string& s) { return s.substr(0, s.find('\0')); }

// --- The option window (state_choice.hpp) as bytes ---

// A raw buffer's byte `i` (its bytes, trailing zeros dropped) and its store.
uint8_t rawByte(const std::string& s, size_t i) { return i < s.size() ? static_cast<uint8_t>(s[i]) : 0; }
void setRawByte(std::string& s, size_t i, uint8_t v) {
    if (i >= s.size()) {
        if (v == 0) return;
        s.resize(i + 1, '\0');
    }
    s[i] = static_cast<char>(v);
    while (!s.empty() && s.back() == '\0') s.pop_back();
}

// Where I + offset is kept: one of these, and byte i of it.
struct WindowRef {
    std::string* raw = nullptr;  // an option text slot
    uint8_t* u8 = nullptr;
    uint32_t* dword = nullptr;   // a dword field (int32_t fields through their unsigned view)
    int32_t* word = nullptr;     // Printemps' op 13 x / y: a word the readers sign-extend
    int16_t* pad = nullptr;      // an unnamed byte (-1: never stored)
    size_t i = 0;
};

uint32_t* asDword(int32_t& v) { return reinterpret_cast<uint32_t*>(&v); }

bool locate(Game& g, uint32_t off, WindowRef& r) {
    const OptionWindow& w = optionWindow(g.volume());
    ChoiceState& c = g.choice;
    SceneState& sc = g.scene;
    if (off < w.texts || off >= w.end) return false;
    for (size_t k = 0; k < w.pads.size(); ++k) {
        if (w.pads[k] != 0 && w.pads[k] == off) {
            r.pad = &c.windowPads[k];
            return true;
        }
    }
    auto in = [&](uint32_t at, uint32_t size, uint32_t unit) {
        if (off < at || off >= at + size) return false;
        r.i = (off - at) % unit;
        return true;
    };
    auto slot = [&](uint32_t at, uint32_t unit) { return (off - at) / unit; };
    if (in(w.texts, 0x200, 0x80)) {
        r.raw = &c.options[slot(w.texts, 0x80)].text;
    } else if (in(w.targets, 0x10, 4)) {
        r.dword = &c.options[slot(w.targets, 4)].target;
    } else if (off == w.count) {
        r.u8 = &c.count;
    } else if (in(w.x, 10 * w.xyStride, w.xyStride)) {
        int32_t& v = sc.slotX[slot(w.x, w.xyStride)];
        if (w.xyStride == 2) r.word = &v;
        else r.dword = asDword(v);
    } else if (in(w.y, 10 * w.xyStride, w.xyStride)) {
        int32_t& v = sc.slotY[slot(w.y, w.xyStride)];
        if (w.xyStride == 2) r.word = &v;
        else r.dword = asDword(v);
    } else if (in(w.scale, 10, 1)) {
        r.u8 = &sc.slotScale[slot(w.scale, 1)];
    } else {
        // The tween block (AnimState::tween): Hiver, Automne and Ete from the running bytes right after the scale
        // bytes, the elapsed values right after the running bytes; Printemps' lies apart, from I+0x20a8 (its op 48
        // 1001dbac / 1001dbb3, the scene reset's loop 1001a1d7..1001a22c: elapsed I+0x20b4 = [I+0x20dc - 0x28]), with
        // two unnamed bytes after the running bytes. The rest is laid out alike in all four.
        std::array<SlotTween, 10>& t = g.anim.tween;
        const bool sp = w.xyStride == 2;
        const uint32_t running = sp ? 0x20a8 : w.scale + 10, elapsed = running + (sp ? 12 : 10);
        const uint32_t half = elapsed + 0x28, armed = half + 0x28;
        const uint32_t first = armed + 12, mode = first + 8 * 0x28, second = mode + 12;
        if (off < running) return false;  // Printemps: the fields between its scale bytes and its tween block
        if (in(running, 10, 1)) {
            r.u8 = &t[slot(running, 1)].running;
        } else if (in(elapsed, 0x28, 4)) {
            r.dword = asDword(t[slot(elapsed, 4)].elapsed);
        } else if (in(half, 0x28, 4)) {
            r.dword = asDword(t[slot(half, 4)].halfWidth);
        } else if (in(armed, 10, 1)) {
            r.u8 = &t[slot(armed, 1)].armed;
        } else if (in(first, 8 * 0x28, 4)) {
            SlotTween& e = t[slot(first, 4) % 10];
            int32_t* f[8] = {&e.loop, &e.repeat, &e.angle, &e.x0, &e.y0, &e.w0, &e.h0, &e.a0};
            r.dword = asDword(*f[(off - first) / 0x28]);
        } else if (in(mode, 10, 1)) {
            r.u8 = &t[slot(mode, 1)].mode;
        } else if (in(second, 12 * 0x28, 4)) {
            SlotTween& e = t[slot(second, 4) % 10];
            const uint32_t k = (off - second) / 0x28;
            if (k == 11) {
                r.dword = &e.start;
            } else {
                int32_t* f[11] = {&e.x1, &e.y1, &e.w1, &e.h1, &e.a1, &e.duration, &e.x, &e.y, &e.w, &e.h, &e.alpha};
                r.dword = asDword(*f[k]);
            }
        } else {
            return false;
        }
    }
    return true;
}

std::string hexOf(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

[[noreturn]] void outsideWindow(Game& g, uint32_t off, const char* what) {
    fail(g.where() + ": " + what + " I+0x" + hexOf(off) + ", outside the interpreter fields Nyanroid keeps as bytes "
         "from the option texts on (B: other fields, pointers and the heap's bytes)");
}

// --- The menu fields after the option window (state_choice.hpp choiceMenuByte) as bytes ---


// Where I + off lies in the menu fields (menu + 0 .. 0x9b): true with `r` set, or false outside them (the byte view's,
// interp_bytes.hpp: choiceMenuByte and setChoiceMenuByte hand those offsets there).
bool locateMenu(Game& g, uint32_t off, WindowRef& r) {
    ChoiceState& c = g.choice;
    const uint32_t first = choiceMenuFields(g.volume());
    if (off < first || off - first >= 0x9c) return false;
    const uint32_t rel = off - first;
    r.i = rel % 4;
    if (rel < 4) {
        r.u8 = &c.options[rel].length;
    } else if (rel < 7) {
        uint8_t* f[3] = {&c.hover, &c.lastHover, &c.blink};
        r.u8 = f[rel - 4];
    } else if (rel == 7) {
        r.pad = &c.menuPads[0];
    } else if (rel < 0x28) {  // the pens, x then y
        ChoiceOptionLayer& l = c.layers[(rel - 8) / 8];
        r.dword = asDword((rel - 8) % 8 < 4 ? l.textX : l.textY);
    } else if (rel < 0x38) {  // the colours
        r.dword = &c.layers[(rel - 0x28) / 4].colour;
    } else if (rel < 0x78) {  // the rectangles
        ChoiceRect& q = c.rects[(rel - 0x38) / 0x10];
        int32_t* f[4] = {&q.left, &q.top, &q.right, &q.bottom};
        r.dword = asDword(*f[(rel - 0x38) % 0x10 / 4]);
    } else if (rel < 0x9a) {  // the unnamed bytes, then the reset's word
        r.pad = &c.menuPads[1 + rel - 0x78];
    } else if (rel < 0x9c) {
        // The fast-forward byte (sa +0x21da, se +0x21d6, sp +0x1ff2): Interpreter::fastForward, a byte.
        if (rel == 0x9a && g.volume() != Volume::Hiver) r.u8 = &g.interp().fastForward;
        else r.pad = &c.menuPads[35 + rel - 0x9a];
    }
    return true;
}

// The menu fields' dword at I + off (little endian), and its store: one MOV, every byte placed before any is stored
// (the byte view's storeInterpBytes, which hands the menu's own bytes to setChoiceMenuByte).
uint32_t menuDword(Game& g, uint32_t off) {
    uint32_t v = 0;
    for (uint32_t k = 0; k < 4; ++k) v |= uint32_t{choiceMenuByte(g, off + k)} << (8 * k);
    return v;
}
void setMenuDword(Game& g, uint32_t off, uint32_t v) {
    storeInterpBytes(g, off, {static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16),
                              static_cast<uint8_t>(v >> 24)},
                     "the menu's dword store");
}

// Option i's layer pointer slot, I+0x2798 + 4i: the four option layers, the quick save's pair (layers[4], [5]),
// then the sprite sheet's and the flash layer's dwords (op 9c's slots 27 / 28; I+0x27b0 / 0x27b4, sp +0x290c / 0x2910,
// se +0x278c / 0x2790, sa +0x27ac / 0x27b0): layers[6], [7], which keep the option's font layer the PC stores (and
// later reads) there, the sheet's or the flash's picture left allocated (optionPicture). From option 9 on the slot
// lies on the skip / auto bytes (I+0x27b8) and the text LOGFONT I+0x27c0 the layers' SetFont takes: B (a heap address
// stored into them, and read: the skip / auto tests, the next SetFont). Thrown: the error and state 6.
ChoiceOptionLayer& optionLayerSlot(Game& g, int i) {
    if (i < static_cast<int>(g.choice.layers.size())) return g.choice.layers[static_cast<size_t>(i)];
    fail(g.where() + ": option " + std::to_string(i + 1) + "'s layer pointer slot lies on the interpreter's bytes "
         "from I+0x27b8 on (B: a heap address stored there, which the skip / auto tests and the next SetFont read)");
}

// A byte an option text's reader reaches: the option window's (optionWindowByte), or past its run the byte view's
// (interp_bytes.hpp): option 0's backlog copy with the hover byte 0 starts 0x80 bytes before the first slot (sh
// I+0x1aaf), and a strlen with no NUL in the run goes on past it.
uint8_t optionTextByte(Game& g, uint32_t at) {
    if (optionWindowHolds(g, at)) return optionWindowByte(g, at);
    return readInterpByte(g, at, "an option text's read");
}

// The menu's strlen of option i's slot (I+0x1b2f + 0x80 * i, 0x10027af1..0x10027afb), running on through the
// next slots and fields when the slot holds no NUL.
std::string optionText(Game& g, int i) {
    const OptionWindow& w = optionWindow(g.volume());
    std::string text;
    for (uint32_t at = w.texts + 0x80 * static_cast<uint32_t>(i);; ++at) {
        const uint8_t c = optionTextByte(g, at);
        if (c == 0) return text;
        text += static_cast<char>(c);
    }
}

// --- The snapshot stack as bytes ---

// Byte `at` of the snapshot stack, from its resume offsets (Hiver / Automne S+0x423b4, Ete S+0x4236c: right after G's
// window type, the view flags and the Enter latch) to the end of S (save-format.md 4.4): the 64 resume offsets (4
// each), background names (0x80), slot names (10 x 0x80), extra names (0x80), script names (0x80), the 64 slots'
// variables (0x400 each), colour kinds (1), op 13's x and y (0x28 each) and scale bytes (10), option texts (0x200),
// targets (0x10), ids, counts, backlog counts (4), the per-slot backlogs (the text, name and voice columns of all 64
// slots, 0x10000 each), the nine rectangle arrays (x, y, w, h, sx, sy, sw, sh, the snapshot mark; 0x28 each), the BGM
// names (0x80), the SE names (0x100), in Hiver the SE loop flags (2), the current lines (0x100), the speaker names
// (0x80) and the op b8 bytes (1), which end S (its size: Hiver 0xc87bb4 at 0x1000bfd2, Automne 0xc87b34 at
// 0x1000bb22, Ete 0xc87aec at 0x1000b8f2). Each is a field ChoiceSnapshot keeps as the DLL's bytes (strings: their
// bytes, then zeros, which a strlen never reads past). S's constructor zeroes every array but the current lines and
// the speaker names (sh FUN_1000a370 1000a581..; sa FUN_1000a040, se FUN_10009e60), and those hold zeros too: S's
// fresh pages are zero-filled (SceneState::stateKnown), as Nyanroid's untaken slots hold. A store lands in the field
// and back-to-previous-choice copies it back as the DLL does. Past S: B, thrown (the heap's memory after the block,
// which the binaries do not settle). The place is returned as the field's storage: a string's byte, a raw byte or a
// little-endian dword's byte.
struct SnapshotPlace {
    std::string* str = nullptr;
    uint8_t* raw = nullptr;
    uint32_t* word = nullptr;
    size_t i = 0;  // the byte within the string / the dword
};
SnapshotPlace snapshotPlace(Game& g, uint32_t at) {
    ChoiceState& c = g.choice;
    const uint32_t start = at;
    auto take = [&](uint32_t size) {
        if (at < size * 64) return true;
        at -= size * 64;
        return false;
    };
    auto slot = [&](uint32_t size) -> ChoiceSnapshot& { return c.snapshots[at / size]; };
    auto str = [&](std::string& s, size_t i) { return SnapshotPlace{&s, nullptr, nullptr, i}; };
    auto raw = [&](uint8_t& b) { return SnapshotPlace{nullptr, &b, nullptr, 0}; };
    // (int32_t and uint32_t are each other's unsigned / signed type: the dword's bytes through either.)
    auto word = [&](auto& v, size_t i) { return SnapshotPlace{nullptr, nullptr, reinterpret_cast<uint32_t*>(&v), i}; };
    if (take(4)) return word(slot(4).resume, at % 4);
    if (take(0x80)) return str(slot(0x80).background, at % 0x80);
    if (take(0x500)) return str(slot(0x500).slotName[at % 0x500 / 0x80], at % 0x80);
    if (take(0x80)) return str(slot(0x80).extraName, at % 0x80);
    if (take(0x80)) return str(slot(0x80).scriptName, at % 0x80);
    if (take(0x400)) return word(slot(0x400).vars[at % 0x400 / 4], at % 4);
    if (take(1)) return raw(slot(1).colourKind);
    if (take(0x28)) return word(slot(0x28).slotX[at % 0x28 / 4], at % 4);
    if (take(0x28)) return word(slot(0x28).slotY[at % 0x28 / 4], at % 4);
    if (take(10)) return raw(slot(10).slotScale[at % 10]);
    if (take(0x200)) return str(slot(0x200).texts[at % 0x200 / 0x80], at % 0x80);
    if (take(0x10)) return word(slot(0x10).targets[at % 0x10 / 4], at % 4);
    if (take(1)) return raw(slot(1).id);
    if (take(1)) return raw(slot(1).count);
    if (take(4)) return word(slot(4).backlogCount, at % 4);
    for (int column = 0; column < 3; ++column) {
        if (take(0x10000)) {
            BacklogEntry& e = slot(0x10000).backlog[at % 0x10000 / 0x100];
            return str(column == 0 ? e.text : column == 1 ? e.name : e.voice, at % 0x100);
        }
    }
    for (int k = 0; k < 9; ++k) {
        if (take(0x28)) {
            ChoiceSnapshot& s = slot(0x28);
            const uint32_t i = at % 0x28 / 4;
            SlotRect& r = s.rect[i];
            int32_t* f[9] = {&r.x, &r.y, &r.w, &r.h, &r.sx, &r.sy, &r.sw, &r.sh, &s.snapshotMark[i]};
            return word(*f[k], at % 4);
        }
    }
    if (take(0x80)) return raw(slot(0x80).bgmName[at % 0x80]);
    if (take(0x100)) return raw(slot(0x100).seNames[at % 0x100]);
    if (g.volume() == Volume::Hiver && take(2)) return raw(slot(2).seLoop[at % 2]);
    if (take(0x100)) return str(slot(0x100).currentLine, at % 0x100);
    if (take(0x80)) return str(slot(0x80).speakerName, at % 0x80);
    if (take(1)) return raw(slot(1).byteB8);
    fail(g.where() + ": the snapshot stack's byte + 0x" + hexOf(start) + " lies past the end of the state block (B: "
         "the heap's memory after it)");
}

// The script names' offset in that run (Hiver S+0x5a4b4 - S+0x423b4).
constexpr uint32_t kSnapshotScriptNames = 0x100 + 0x2000 + 0x14000 + 0x2000;

// Byte `at` of the snapshot stack from the script names on (Hiver S+0x5a4b4; Ete S+0x5a46c, Automne as Hiver).
uint8_t snapshotStackByte(Game& g, uint32_t at) { return snapshotByte(g, kSnapshotScriptNames + at); }

// The script name of snapshot `slot` as the DLL's loader reads it with strlen (its argument is S+0x5a4b4 + 0x80 *
// slot itself: 0x10033231): a name of 0x80 bytes runs on into the next slot's and through the arrays after them.
std::string snapshotScriptName(Game& g, int slot) {
    std::string name;
    for (uint32_t at = 0x80 * static_cast<uint32_t>(slot);; ++at) {
        const uint8_t b = snapshotStackByte(g, at);
        if (b == 0) return name;
        name += static_cast<char>(b);
    }
}

// --- The snapshot at a slot outside the stack's 64 ---
//
// Each table of the snapshot stack, from the stack's start (Hiver / Automne S+0x423b4, Ete S+0x4236c), in
// snapshotPlace's order: slot s's entry of table T, `size` bytes, is T + s * size, with no bound in the DLL.
struct SnapshotTables {
    uint32_t resume, background, slotNames, extraName, scriptName, vars, colourKind, slotX, slotY, slotScale, texts,
        targets, id, count, backlogCount, backlog, rects, bgmName, seNames, seLoop, currentLine, speakerName, byteB8;
};
SnapshotTables snapshotTables(Volume v) {
    SnapshotTables t{};
    uint32_t at = 0;
    auto next = [&](uint32_t& field, uint32_t size) {
        field = at;
        at += size * 64;
    };
    next(t.resume, 4);
    next(t.background, 0x80);
    next(t.slotNames, 0x500);
    next(t.extraName, 0x80);
    next(t.scriptName, 0x80);
    next(t.vars, 0x400);
    next(t.colourKind, 1);
    next(t.slotX, 0x28);
    next(t.slotY, 0x28);
    next(t.slotScale, 10);
    next(t.texts, 0x200);
    next(t.targets, 0x10);
    next(t.id, 1);
    next(t.count, 1);
    next(t.backlogCount, 4);
    next(t.backlog, 3 * 0x10000);  // text, name, voice: 0x400000 apart
    next(t.rects, 9 * 0x28);       // nine arrays 0xa00 apart
    next(t.bgmName, 0x80);
    next(t.seNames, 0x100);
    t.seLoop = at;
    if (v == Volume::Hiver) at += 2 * 64;
    next(t.currentLine, 0x100);
    next(t.speakerName, 0x80);
    next(t.byteB8, 1);
    return t;
}
// The stack's start: G's window type + 4 (Hiver S+0x423b4).
int64_t snapshotStackStart(Volume v) {
    const NameBlock& b = nameBlock(v);
    return int64_t{b.base} + b.end + 4;
}

// A snapshot store or read at S + off outside S (`what` names it): no-access wherever the heap puts S (A: the game
// ends), else the heap's memory beside the block (B: which the binaries do not settle).
[[noreturn]] void snapshotPastState(const Game& g, int64_t off, const std::string& what) {
    const DllLayout& d = dllLayout(g.volume());
    const auto o = static_cast<uint32_t>(off);  // the DLL's 32-bit address arithmetic
    if (noAccessWherever(d.stateSize, o)) {
        g.crash(what + " at S + 0x" + hexOf(o) + ", no-access wherever the heap puts the state block: an access "
                "violation: the game ends");
    }
    fail(g.where() + ": " + what + " at S " + (off < 0 ? "- 0x" + hexOf(static_cast<uint32_t>(-off)) : "+ 0x" +
         hexOf(o)) + ", " + (off < 0 ? "before the start" : "past the end") + " of the state block (B: the heap's "
         "memory beside it)");
}

// Hiver FUN_10031050 (sa FUN_1002bfc0, se FUN_1002be30: the same instructions at their offsets) at a slot outside
// 0..63 (the signed byte I+0x509: 64..127 after 64 picks without going back, or any value a load's blob brings,
// save-format.md I+0x509): every store at its table's entry for that slot, which is another table's entries, S's
// other fields below the stack (a negative slot: G's tables, the backlog's columns, the name block) or past S. Each
// byte through S's byte view (stateByte / setStateByte: the fields there are the DLL's bytes), in the DLL's order,
// each source read right before its store, so a store over a source read later (a slot of -7..-5 copying the backlog
// onto its own columns and the name block, whose slot names the rectangles' test then reads) is what the PC reads.
// The first store outside S is the fault (A or B, snapshotPastState): every slot from 64 meets it at op b8's byte
// (sh 0x100316d5, S+0xc87b74 + slot), every slot from -128 to -8 at the backlog's first byte (0x1003171b); slots
// -7..-1 stay inside S and run on (a long speaker name may still run past it).
void snapshotOutside(Game& g, int slot) {
    const Volume v = g.volume();
    const NameBlock& nb = nameBlock(v);
    const DllLayout& d = dllLayout(v);
    const SnapshotTables t = snapshotTables(v);
    const int64_t w = snapshotStackStart(v);
    const Interpreter& in = g.interp();
    const ChoiceState& c = g.choice;
    const SceneState& sc = g.scene;
    const TextState& tx = g.text;
    const SoundState& so = g.sound;
    const std::string what = "the choice snapshot at slot " + std::to_string(slot) + " stores";
    auto at = [&](uint32_t table, uint32_t size, uint32_t k) { return w + table + int64_t{slot} * size + k; };
    auto check = [&](int64_t off) {
        if (off < 0 || off >= int64_t{d.stateSize}) snapshotPastState(g, off, what);
    };
    auto put = [&](int64_t off, uint8_t b) {
        check(off);
        setStateByte(g, static_cast<uint32_t>(off), b);
    };
    // One MOV of a dword (every table and S's size keep dwords aligned, so a dword lies wholly inside or outside S).
    auto putDword = [&](int64_t off, uint32_t value) {
        check(off);
        setNameDword(g, static_cast<uint32_t>(off - nb.base), value);
    };
    // A source inside S (G's name block, the backlog block, the rectangles), as it is at the read.
    auto get = [&](int64_t off) { return stateByte(g, static_cast<uint32_t>(off)); };
    auto getDword = [&](int64_t off) {
        uint32_t value = 0;
        for (uint32_t k = 0; k < 4; ++k) value |= uint32_t{get(off + k)} << (8 * k);
        return value;
    };
    const int64_t base = nb.base;
    putDword(at(t.resume, 4, 0), in.resume);  // 0x10031051..0x1003106b
    for (uint32_t i = 0; i < 0x80; ++i) {     // 0x10031070..: the background and the extra name, byte by byte
        put(at(t.background, 0x80, i), get(base + i));
        put(at(t.extraName, 0x80, i), get(base + nb.extra + i));
    }
    for (uint32_t i = 0; i < 256; ++i) putDword(at(t.vars, 0x400, 4 * i), getDword(base + nb.vars + 4 * i));
    for (uint32_t n = 0; n < 10; ++n)
        for (uint32_t i = 0; i < 0x80; ++i) put(at(t.slotNames, 0x500, 0x80 * n + i), get(base + nb.slots + 0x80 * n + i));
    for (uint32_t i = 0; i < 0x80; ++i) put(at(t.scriptName, 0x80, i), get(base + nb.script + i));
    put(at(t.colourKind, 1, 0), sc.colourKind);
    for (uint32_t i = 0; i < 10; ++i) {  // op 13's x, y and scale, slot by slot
        putDword(at(t.slotX, 0x28, 4 * i), static_cast<uint32_t>(sc.slotX[i]));
        putDword(at(t.slotY, 0x28, 4 * i), static_cast<uint32_t>(sc.slotY[i]));
        put(at(t.slotScale, 10, i), sc.slotScale[i]);
    }
    for (uint32_t k = 0; k < 4; ++k) {  // 0x100315d3..0x1003169a: each text, then its target
        for (uint32_t i = 0; i < 0x80; ++i) put(at(t.texts, 0x200, 0x80 * k + i), rawByte(c.options[k].text, i));
        putDword(at(t.targets, 0x10, 4 * k), c.options[k].target);
    }
    put(at(t.id, 1, 0), c.id);
    put(at(t.count, 1, 0), c.count);
    put(at(t.byteB8, 1, 0), in.byteB8);  // 0x100316d5
    putDword(at(t.backlogCount, 4, 0), getDword(base - 0x30004));
    for (uint32_t line = 0; line < 256; ++line)  // 0x1003171b..0x1003186e: text, name, voice, byte by byte
        for (uint32_t i = 0; i < 0x100; ++i)
            for (uint32_t col = 0; col < 3; ++col)
                put(at(t.backlog + 0x400000 * col, 0x10000, 0x100 * line + i),
                    get(base - 0x30000 + 0x10000 * col + 0x100 * line + i));
    const int64_t rects = base - 0x30004 - 0x2f4;  // the first rectangle array (Hiver S+0x1634)
    for (uint32_t i = 0; i < 10; ++i) {  // 0x10031896..: the mark, then the nine arrays, slot by slot
        if (get(base + nb.slots + 0x80 * i) != 0) putDword(rects + 0x140 + 4 * i, 0xff);
        for (uint32_t k = 0; k < 9; ++k)
            putDword(at(t.rects + 0xa00 * k, 0x28, 4 * i), getDword(rects + 0x28 * k + 4 * i));
    }
    for (uint32_t i = 0; i < 0x80; ++i) put(at(t.bgmName, 0x80, i), so.names[i]);
    for (uint32_t k = 0; k < 2; ++k) {
        for (uint32_t i = 0; i < 0x80; ++i) put(at(t.seNames, 0x100, 0x80 * k + i), so.names[0x100 + 0x80 * k + i]);
        if (v == Volume::Hiver) put(at(t.seLoop, 2, k), so.names[0x200 + k]);
    }
    for (uint32_t i = 0; i < 0x80; ++i) put(at(t.speakerName, 0x80, i), 0);  // the memset (0x10032299)
    const std::string speaker = tx.name ? cstr(*tx.name) : std::string();  // when I+0x624 is set: strlen bytes
    for (uint32_t k = 0; k < speaker.size(); ++k) put(at(t.speakerName, 0x80, k), static_cast<uint8_t>(speaker[k]));
    for (uint32_t i = 0; i < 0x100; ++i) put(at(t.currentLine, 0x100, i), rawByte(tx.currentLine, i));
}

// The depth-0 test of the menu and of back-to-previous-choice: _stricmp(first script, S+0x5a4b4) == 0 (Hiver
// `PUSH S+0x5a4b4; PUSH 0x100703c0; CALL 0x10051613` at 0x1002788e..0x10027894 and 0x100323aa..0x100323b0; sa
// 0x1002358f / 0x1002d30b with _stricmp 0x1004b919, se 0x10022dff / 0x1002d17b with 0x1004a69b; Printemps has
// neither). The CRT's _stricmp (VS2008:
// sh 0x10051613, __stricmp_l 0x1005153e) takes __ascii_stricmp while __locale_changed (sh 0x1007a50c) is 0, else
// __stricmp_l with the current locale. The flag is set by the first setlocale to a name other than "C" (sh
// 0x10053bc6): AppendTextA's std::locale("japanese") does that (font.cpp appendTextWide; its _Locinfo sets LC_ALL
// to "japanese" and puts the old "C" back when the facet is made), so from the first text on __stricmp_l runs, in
// the "C" locale again by then (the same thread does both). Either way it folds A..Z to a..z and nothing else
// ("C" locale's tolower), and stops at the first pair that differs or at the first string's NUL: it reads the
// snapshot's name only that far (strlen(first script) + 1 bytes at most), so a name with no NUL near it does not
// matter here. Only the loader that back-to-previous-choice then calls takes its full strlen (snapshotScriptName).
bool firstScriptAtSlot0(Game& g, const std::string& firstScript) {
    auto fold = [](uint8_t ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<uint8_t>(ch - 'A' + 'a') : ch; };
    for (uint32_t k = 0;; ++k) {
        const uint8_t f = fold(k < firstScript.size() ? static_cast<uint8_t>(firstScript[k]) : uint8_t{0});
        const uint8_t l = fold(snapshotStackByte(g, k));
        if (f == 0 || f != l) return f == l;
    }
}

// The message-window redraw ops 1c, the menu and FUN_1002e950 call: FUN_1002eef0 (ruby reset, TextClear
// on both layers, the speaker name, the current line I+0x524; Hiver EAX = I) then FUN_1002f5f0 (the last
// backlog entry's name on the name layer; ESI = I). Printemps FUN_10029e20 / FUN_1002a520, Ete
// FUN_1002a200 / FUN_1002a900, Automne FUN_1002a990 / FUN_1002b090. The text part's.
void redrawWindow(Game& g) {
    g.text.redrawMessage(g);
    g.text.redrawBacklogName(g);
}

// DestroyLayer on the four option layers (0x10027910..0x10027939; FUN_1002e950 0x1002e95f..0x1002e988): a fixed
// four (`MOV EDI,4`), whatever the count, each tested for NULL and then zeroed: a font layer or a picture op 9c put
// there (ChoiceOptionLayer::destroy; the pens and colours are the menu's, they stay).
// +0x3c(layer, 1) on an option's slot after its NULL test (sub-state 1, 0x10027c75..0x10027c83; FUN_1002e950
// 0x1002eca5..0x1002ecb4): whatever the slot holds, a picture op 9c put there included (setLayerVisible).
void showOptionLayer(Game& g, int i) {
    ChoiceOptionLayer& l = optionLayerSlot(g, i);
    if (l.layer) l.visible = true;
    else setLayerVisible(optionPicture(g, i), true);
}

void destroyOptionLayers(ChoiceState& c) {
    for (size_t i = 0; i < 4; ++i) c.layers[i].destroy();
}

// The option layers and their texts (sub-state 0 from 0x1002793b, FUN_1002e950 from 0x1002e98a): the four
// rectangles set, then one layer per option (count = I+0x1d40, no bound: 0x100279af / 0x10027a71..0x10027a85, read
// again each turn), placed at (rect.left, rect.top + 0x17) and hidden. Then per option (0x10027ac0..0x10027c15; sp
// 0x10022b45.., se 0x10022f56.., sa 0x100236e6.., the same code): the text fields I+0x2218 = I+0x2220 = 0, the colour
// 0xff0080 if the option was chosen before (0x10027ad9: NEG; SBB; AND), else 0; I+0x221c = strlen of the slot; the
// pen (0, 0), then x 0x1c6 - 24 * (len / 4) when len % 4 == 0, else 0x1ba - 24 * (len / 4) (signed: AND 0x80000003 /
// CDQ; SAR); "SetTextPos"(x, 0) on the layer (0x10027b56..0x10027b6d); then the slot drawn two bytes per AppendTextA
// at the pen in that colour, the pen taking what it returns, while I+0x2220 (from 0, step 2, with I+0x2218) is <= len
// (0x10027b80..0x10027bf6). In Hiver as installed the fan patch's detour zeroes I+0x2218 before each call and, while
// the window type is 1, draws the options transposed like the page text (draw-text-layout.md 6.3: inferred there,
// the code's course here).
// Every array is indexed with the option number and no bound (ESI / EDI / EBX step 4, 8, 0x10 from I+0x2798 /
// I+0x214c / I+0x216c / I+0x217c): with a count over 4 (op 13's slot -1 or an op 1d text can set the count byte)
// option 5's and 6's layers go to the quick save's pair (layers[4], [5]), their rectangles are the unnamed bytes
// I+0x21bc.. (the heap's until a store reached them: B when read so), their colours land on rectangle 0's left and
// top and their pens on colours 0..3, all through choiceMenuByte as the PC's stores and reads go; options 7's and
// 8's layer slots are the sprite sheet's and the flash layer's (optionLayerSlot: layers[6] / [7]); then B.
void buildOptionLayers(Game& g) {
    ChoiceState& c = g.choice;
    const uint32_t fields = choiceMenuFields(g.volume());
    const uint32_t pens = fields + 8, colours = fields + 0x28, rects = fields + 0x38;
    c.rects = {kRects[0], kRects[1], kRects[2], kRects[3]};
    for (int i = 0; i < c.count; ++i) {
        // GetBufferingMode() 3: L"D3D9Font", 1..2: L"Utaki", both 908 x height; other modes no layer.
        // CreateLayer into the slot, FillRectLayer(layer, 0, 0), +0x24(rect.left, rect.top + 0x17), +0x3c(0),
        // "SetFont"(I+0x27c0) (0x100279e6..0x10027a64).
        ChoiceOptionLayer& l = optionLayerSlot(g, i);
        // The store replaces whatever the slot held: options 5 and 6 (the quick save pair's dwords, which the four
        // DestroyLayer's do not reach) leave a picture op 9c put there, or the quick save's thumbnail, allocated and
        // unreferenced, which changes nothing but what a pending quick save then draws into and saves
        // (save_data.cpp quickSave).
        optionPicture(g, i).reset();  // (left allocated: the sheet's or the flash's picture for options 7 / 8)
        l.thumbnail = false;
        l.alpha = 0xff;  // CreateLayer's
        l.layer = makeTextLayer(g, 0x38c, optionLayerHeight(g.volume()), LogFont::Text);
        // The rectangle only for a layer (`MOV EAX,[ESI]; TEST EAX,EAX; JZ` 0x10027a23..0x10027a2a; FUN_1002e950
        // 0x1002ea71..0x1002ea78): its top, then its left (0x10027a2c / 0x10027a2f; 0x1002ea7e / 0x1002ea81).
        if (l.layer) {
            const uint32_t r = rects + 0x10 * static_cast<uint32_t>(i);
            l.y = static_cast<int32_t>(menuDword(g, r + 4)) + 0x17;  // [EBX + 4] + 0x17
            l.x = static_cast<int32_t>(menuDword(g, r));             // [EBX]
        }
        l.visible = false;
    }
    TextState& t = g.text;
    for (int i = 0; i < c.count; ++i) {
        ChoiceOptionLayer& l = c.layers[static_cast<size_t>(i)];  // (the first loop stopped before a slot past them)
        const uint32_t pen = pens + 8 * static_cast<uint32_t>(i), colour = colours + 4 * static_cast<uint32_t>(i);
        // The text loop's fields, which the message window's loop shares (TextState column I+0x2218,
        // length I+0x221c, index I+0x2220; sp +0x202c / +0x2030 / +0x2034, se +0x2210 / +0x2214 /
        // +0x2218, sa +0x2214 / +0x2218 / +0x221c): left as this loop leaves them.
        t.column = 0;
        t.index = 0;
        setMenuDword(g, colour, g.configByte(chosenFlags(g) + size_t{c.id} * 4 + static_cast<size_t>(i)) != 0
                                    ? 0xff0080u : 0u);  // [EDI] (0x10027aef)
        l.text = optionText(g, i);
        const int32_t len = static_cast<int32_t>(l.text.size());
        t.length = len;
        setMenuDword(g, pen, 0);      // [ESI] = [ESI + 4] = 0 (0x10027b03 / 0x10027b05)
        setMenuDword(g, pen + 4, 0);
        setMenuDword(g, pen, static_cast<uint32_t>((len % 4 == 0 ? 0x1c6 : 0x1ba) - 24 * (len / 4)));  // [ESI]
        // "SetTextPos"([ESI], 0) on the layer [EDI + 0x62c] (0x10027b56..0x10027b6d).
        if (l.layer) l.layer->setTextPos(static_cast<int32_t>(menuDword(g, pen)), 0);  // (a picture ignores it)
        do {
            // The unit: slot bytes [index], [index + 1] in a zeroed 4-byte buffer (0x10027b80..0x10027bb6).
            const size_t at = static_cast<size_t>(t.index);
            std::string unit;
            if (at < l.text.size()) unit += l.text[at];
            if (at + 1 < l.text.size() && !unit.empty()) unit += l.text[at + 1];
            // AppendTextA(layer [EDI + 0x62c], colour [EDI], pen [ESI], [ESI + 4]); the pen it returns into [ESI],
            // [ESI + 4] (0x10027baa..0x10027bd3).
            int32_t x = static_cast<int32_t>(menuDword(g, pen)), y = static_cast<int32_t>(menuDword(g, pen + 4));
            appendText(g, l.layer, menuDword(g, colour), x, y, unit, &optionPicture(g, i));
            setMenuDword(g, pen, static_cast<uint32_t>(x));
            setMenuDword(g, pen + 4, static_cast<uint32_t>(y));
            t.column += 2;
            t.index += 2;
        } while (t.index <= t.length);
    }
}

// The particle position for its kind (the 8-way switches at 0x10027f85 and 0x10028341; their tables
// 0x100289e8 and 0x10028a08, read with pe.py, list the cases in kind order 0..7, as do sp 0x10023b44 /
// 0x10023b64, se 0x10023f58 / 0x10023f78, sa 0x100246e8 / 0x10024708; the moduli and offsets are the
// same in all four): x and y are (now * rand() * k) % m + a in unsigned 32-bit arithmetic (IMUL, then
// DIV), each with its own clock read and rand(), stored as 16-bit words.
void placeParticle(Game& g, ChoiceParticle& p, uint32_t k) {
    static constexpr uint32_t xMod[8] = {0x34e, 0x350, 0x352, 0x354, 0x358, 0x35a, 0x366, 0x368};
    static constexpr uint32_t xAdd[8] = {0x15, 0x14, 0x13, 0x12, 0xb, 10, 8, 6};
    static constexpr uint32_t yMod[8] = {0x17, 0x19, 0x1d, 0x1f, 0x22, 0x23, 0x24, 0x26};
    static constexpr uint32_t yAdd[8] = {9, 8, 7, 6, 5, 4, 3, 2};
    if (p.kind > 7) return;  // `CMP 7; JA`: never, the kind is & 7
    uint32_t r = g.rand();  // the CRT rand (Hiver 0x10051d78), shared with the config screen
    p.x = static_cast<int16_t>(static_cast<uint16_t>((g.now() * r * k) % xMod[p.kind] + xAdd[p.kind]));
    r = g.rand();
    p.y = static_cast<int16_t>(static_cast<uint16_t>((g.now() * r * k) % yMod[p.kind] + yAdd[p.kind]));
}

// Every particle rolled anew when the hovered option changes (0x10027f3a..0x10028282), particle k = 1..48:
// kind = (now * rand() * (k - 1)) & 7, its position, size = (now * rand() * k) & 0x1f,
// phase = size * 0x5a / 32 (signed, toward zero), step = 4 - kind / 2; then the stamp 0x10b2b22c = now.
void rollParticles(Game& g) {
    ChoiceState& c = g.choice;
    for (uint32_t k = 1; k <= 48; ++k) {
        ChoiceParticle& p = c.particles[k - 1];
        const uint32_t r = g.rand();
        p.kind = static_cast<uint16_t>((g.now() * r * (k - 1)) & 7u);
        placeParticle(g, p, k);
        const uint32_t r2 = g.rand();
        const uint16_t size = static_cast<uint16_t>((g.now() * r2 * k) & 0x1fu);
        p.size = static_cast<int16_t>(size);
        p.phase = static_cast<int16_t>(size * 0x5a / 32);
        p.step = static_cast<int16_t>(4 - static_cast<int16_t>(p.kind) / 2);
    }
    c.particleTime = g.now();
}

// One particle step, more than 0x21 ms after the stamp (unsigned, 0x10028294..0x1002829f), particle
// k = 1..48 (0x100282ac..0x10028581): size + 1 (16-bit), phase + step (16-bit); size set to 0x20 when it
// is >= 0x20 (signed 16-bit `CMP CX, 0x20; JL`); a particle whose phase is >= 0xb4 (signed 16-bit)
// starts again at phase 0, size 0 with a new kind ((now * rand() * (k - 1)) & 7), step and position.
// Then the stamp = now (0x10028589).
void stepParticles(Game& g) {
    ChoiceState& c = g.choice;
    for (uint32_t k = 1; k <= 48; ++k) {
        ChoiceParticle& p = c.particles[k - 1];
        p.size = static_cast<int16_t>(static_cast<uint16_t>(p.size) + 1);
        p.phase = static_cast<int16_t>(static_cast<uint16_t>(p.phase) + static_cast<uint16_t>(p.step));
        if (p.size >= 0x20) p.size = 0x20;
        if (p.phase >= 0xb4) {
            const uint32_t r = g.rand();
            const uint16_t kind = static_cast<uint16_t>((g.now() * r * (k - 1)) & 7u);
            p.phase = 0;
            p.size = 0;
            p.kind = kind;
            p.step = static_cast<int16_t>(4 - static_cast<int16_t>(kind) / 2);
            placeParticle(g, p, k);
        }
    }
    c.particleTime = g.now();
}

// The pick's backlog line (0x1002867e..0x10028806; the other games the same at their offsets): with 250
// lines or more (signed `CMP 0xfa; JL`) the three columns move up one line (249 slot copies each,
// 0x1002868e..0x10028712) and the count drops by one; then the line's text and voice slots are zeroed
// (its name slot is not: it keeps what it held), the text becomes open marker + option text + close
// marker (three strcat_s into 0x100 bytes) and the count goes up. The option text is read from its slot as
// strcat_s reads a source (byte by byte up to its NUL, through the next slots and fields when the slot holds
// none, and no further than the room left).
//
// Each memset and strcat_s takes its slot from the count read anew, S+0x192c (text) or S+0x2192c (voice) + (count
// SHL 8) (0x10028721..0x100287f9), with no bound: the count is any int32 a variable store or a save puts there, so
// the slots are G's name block's view of S (setNameByte / nameByte, the text column 0x30000 below the background
// name, 32-bit arithmetic as the PC's; ops_text.cpp backlogWrite): exact over the backlog block, the name block and
// S's other fields (stateByte), the heap's memory past S (B, thrown) at the first byte the PC writes there.
void appendBacklogLine(Game& g, const std::string& open, int option, const std::string& close) {
    TextState& t = g.text;
    if (t.backlogCount >= 0xfa) {
        for (size_t i = 0; i < 0xf9; ++i) t.backlog[i] = t.backlog[i + 1];
        --t.backlogCount;  // DEC (0x10028719): >= 0xfa, so it never wraps
    }
    auto slot = [&](uint32_t column) { return (static_cast<uint32_t>(t.backlogCount) << 8) + column - 0x30000u; };
    auto clearSlot = [&](uint32_t column) {
        const uint32_t at = slot(column);
        for (uint32_t i = 0; i < 0x100; ++i) setNameByte(g, at + i, 0);
    };
    clearSlot(0);        // 0x10028721..0x10028739
    clearSlot(0x20000);  // 0x1002873e..0x10028759
    clearSlot(0);        // 0x1002875e..0x10028779
    // strcat_s(line, 0x100, source) three times (Hiver 0x100520a1 called at 0x1002879c / 0x100287d1 /
    // 0x100287f9; Printemps 0x10047947 at 0x100238fc / 0x10023931 / 0x10023959, Ete 0x1004b129 at 0x10023d0c /
    // 0x10023d41 / 0x10023d69, Automne 0x1004c3a7 at 0x1002449c / 0x100244d1 / 0x100244f9): it finds the line's NUL
    // within the 0x100 bytes, copies the source after it until the source's NUL, and when the 0x100 bytes run out
    // first it takes the CRT's invalid-parameter end (ERANGE; no handler is set: _invoke_watson, TerminateProcess
    // 0xc0000417). A: the process ends. Only an option text of about 0x100 bytes gets there (the markers are a few
    // bytes), which on the PC runs on from its 0x80-byte slot into the next (op 1d). (The line always holds a NUL:
    // the memset zeroed it and each copy ends with one, so the NUL search never runs out.)
    const char* site = g.volume() == Volume::Hiver     ? "sh 0x100520a1"
                       : g.volume() == Volume::Automne ? "sa 0x1004c3a7"
                       : g.volume() == Volume::Ete     ? "se 0x1004b129"
                                                       : "sp 0x10047947";
    auto strcatS = [&](auto byteAt) {
        const uint32_t at = slot(0);  // the destination pushed for this call
        uint32_t p = 0;
        uint32_t available = 0x100;
        while (available > 0 && nameByte(g, at + p) != 0) {
            ++p;
            --available;
        }
        for (size_t k = 0;; ++k) {
            const uint8_t c = byteAt(k);
            setNameByte(g, at + p++, c);
            if (c == 0) return;
            if (--available == 0) {
                g.crash(std::string("the choice's backlog line runs past its 0x100 bytes: strcat_s (") + site +
                        ") takes the CRT's invalid-parameter end: the game ends");
            }
        }
    };
    strcatS([&](size_t k) { return k < open.size() ? static_cast<uint8_t>(open[k]) : uint8_t{0}; });
    const uint32_t text = optionWindow(g.volume()).texts + 0x80 * static_cast<uint32_t>(option);
    // (option -1, the hover byte 0: from I+0x1aaf, sh, the byte view's heap bytes before the first slot)
    strcatS([&](size_t k) { return optionTextByte(g, text + static_cast<uint32_t>(k)); });
    strcatS([&](size_t k) { return k < close.size() ? static_cast<uint8_t>(close[k]) : uint8_t{0}; });
    t.countBacklogLine();  // INC (0x10028806)
}

// FUN_1001cf00 on its own, the first thing back-to-previous-choice does after its depth test (Hiver
// 0x100323db, Automne FUN_10019cf0 at 0x1002d33b, Ete FUN_100198f0 at 0x1002d1ab): every part's share of it,
// which touch different fields (the DLL's order: the text's window type and layer, the choice fields, the
// ruby layers, the scene's layers and scale bytes, the voice and its name, the speaker name and TextClear,
// the SE slots, the ten-slot tween and sprite tables, the flash layer, the page counter).
void clearSceneShares(Game& g) {
    g.text.clearScene(g);
    g.choice.reset();
    g.scene.clearScene(g);
    g.sound.clearScene(g);
    g.anim.reset();
}

// --- State 7, sub-state by sub-state ---

// 0 (0x100278c4..0x10027c39): the window cleared (FUN_10023d20, "TextClear" on +0x278c and +0x2780) and
// redrawn (FUN_1002eef0, FUN_1002f5f0), then the option layers and their texts.
void buildMenu(Game& g) {
    ChoiceState& c = g.choice;
    g.text.clearWindow(g);  // 0x100278c4..0x10027902
    redrawWindow(g);        // 0x10027904 / 0x1002790b
    destroyOptionLayers(c);
    buildOptionLayers(g);
    c.lastHover = 0;        // 0x10027c1b
    c.hover = 0;            // 0x10027c22
    c.subState = 1;         // 0x10027c29
}

// 1 (0x10027c3a..0x10027d19): show the frame and particle sheets and the options; with the cursor glide
// (config + 0xce: Hiver 0x1007b086, sp 0x1006fe26, se 0x10073e86, sa 0x10074f06) set, glide from the
// cursor to the centre of option 1 first.
void showMenu(Game& g) {
    ChoiceState& c = g.choice;
    setLayerVisible(c.frameSheet, true);     // 0x10027c3a
    setLayerVisible(c.particleSheet, true);  // 0x10027c4f
    for (int i = 0; i < c.count; ++i) {  // the count's layer slots (0x10027c64..0x10027c93)
        showOptionLayer(g, i);
    }
    c.shown = 1;  // 0x10027c95
    if (g.configByte(0xce) == 0) {
        c.subState = 2;  // 0x10027d09
        return;
    }
    MiscState& m = g.misc;  // I+0x25f0..0x25fc (sp +0x274c.., se +0x25cc.., sa +0x25ec..)
    const ChoiceRect& r = c.rects[0];
    m.glideTargetX = ((r.right - r.left) >> 1) + r.left;  // 0x10027ca5..0x10027cc9 (SAR)
    m.glideTargetY = ((r.bottom - r.top) >> 1) + r.top;
    m.glideStartX = g.input().x;  // 0x10027cd5 (the latched x)
    m.glideStartY = g.input().y;
    g.interp().waitStart = g.now();  // I+0x22a0 (0x10027cf2)
    c.subState = 0x14;               // 0x10027cf8
}

// 0x14 (0x100288f1..0x100289a6): t = (u16)(((now - start) * 0x5a) / 200) (IMUL wraps at 32 bits, then an
// unsigned division by 200: MUL 0x51eb851f; SHR 6); from t = 0x5a the cursor is put on the target and the
// menu goes to 2; until then it moves to target + (s16)trunc((start - target) * sin((t + 90) * pi / 180)),
// y computed first, then x.
void glideCursor(Game& g) {
    ChoiceState& c = g.choice;
    const MiscState& m = g.misc;
    const uint32_t start = stampTime(g, g.interp().waitStart, "the menu's cursor glide (I+0x22a0, 0x100288f9)");
    const uint16_t t = static_cast<uint16_t>(((g.now() - start) * 0x5au) / 200u);
    if (t >= 0x5a) {  // `CMP AX, 0x5a; JC`
        g.moveMouseCursor(m.glideTargetX, m.glideTargetY);  // 0x10028923
        c.subState = 2;                                  // 0x10028929
        return;
    }
    // pi and 180.0 are the doubles at 0x1006e268 and 0x10070bf0 (sp 0x10063290 / 0x100654a0, se 0x10067260 /
    // 0x10069560, sa 0x100681e8 / 0x1006a570; all read with pe.py: M_PI and 180.0 exactly); FILD, FMUL,
    // FDIV in the x87 unit at the CRT's 53-bit precision, i.e. double arithmetic; FUN_10066450 is the CRT
    // sine and FUN_10066360 the float-to-integer truncation (only AX is kept: MOVSX / CWDE).
    // menuSine has the sine and its one Guess (the x87 precision). At t = 60 the sine is the double below 0.5, so
    // an even positive distance d lands at d / 2 - 1 (an odd one at (d - 1) / 2).
    const double s = menuSine(int{t} + 0x5a);
    const int16_t dy = static_cast<int16_t>(static_cast<int32_t>(static_cast<double>(m.glideStartY - m.glideTargetY) * s));
    const int16_t dx = static_cast<int16_t>(static_cast<int32_t>(static_cast<double>(m.glideStartX - m.glideTargetX) * s));
    // MoveMouseCursor (Himorogi 0x10003b60), the core's: recorded for the host and fed to OnMouseMove.
    g.moveMouseCursor(m.glideTargetX + dx, m.glideTargetY + dy);  // 0x100289a0
}

// 2 (0x10027d1a..0x10028589): wheel up opens the backlog; the hover test; the hover sound; a left click
// picks the option under the cursor; the particles.
void pickOption(Game& g, Volume v) {
    ChoiceState& c = g.choice;
    const DllNames& names = dllNames(v);
    if (g.input().wheel > 0) {  // 0x10027d1a: `CMP 0; JLE`
        g.clearInput();                // FUN_100118e0 (0x10027d23)
        g.setReturnState(g.state());   // S+0x419 = S+0x418 (sp S+0x3c6 = S+0x3c5)
        g.setState(states::Backlog);   // 0x10027d39
        return;
    }
    c.lastHover = c.hover;  // 0x10027d52
    // PtInRect against the latched cursor for each of the count options (0x10027d70..0x10027d9e), the rectangle
    // I+0x217c + 0x10i passed by address with no bound (choiceMenuByte: from the fifth on the unnamed bytes after the
    // four): the first hit gives hover = i + 1 (INC BL: its low byte); each miss stores 0. With no options hover
    // keeps its value. user32's PtInRect reads the rectangle itself (the call is `PUSH y; PUSH x; PUSH rect; CALL
    // [0x1006b16c]`, nothing copied first): its documented rule is left <= x < right and top <= y < bottom; its
    // order of reads is user32's own, not in the binaries here (inferred: Wine's and ReactOS's PtInRect test left,
    // right, top, bottom, each `&&` short-circuiting), so a dword after the first failing test is not read and an
    // unsettled one there is no B.
    const uint32_t rects = choiceMenuFields(v) + 0x38;
    for (int i = 0; i < c.count; ++i) {
        const uint32_t at = rects + 0x10 * static_cast<uint32_t>(i);
        const int32_t x = g.input().x, y = g.input().y;
        const bool hit = x >= static_cast<int32_t>(menuDword(g, at)) && x < static_cast<int32_t>(menuDword(g, at + 8)) &&
                         y >= static_cast<int32_t>(menuDword(g, at + 4)) &&
                         y < static_cast<int32_t>(menuDword(g, at + 12));
        if (hit) {
            c.hover = static_cast<uint8_t>(i + 1);
            break;
        }
        c.hover = 0;
    }
    // The hover sound (0x10027da4..0x10027e4a): the system SE object stopped and freed, a new one,
    // FUN_10015bd0 (sp FUN_100137c0, se FUN_10013870, sa FUN_10013a60) creates "se/" + name + ".ogg",
    // fn+4(sound, 0) plays it once, obj+0x10 = config + 0x10 goes to fn+0x1c: the sound part's
    // playSystemSe, the same sequence as Hiver 0x10001a5c..0x10001b0f.
    if (c.lastHover != c.hover && c.hover != 0) g.sound.playSystemSe(g, g.dllString(names.hoverSe));
    if (g.input().left) {  // 0x10027e4d
        g.clearInput();    // inline 0x10027e60..0x10027e83: L, R, M, the raw word, both wheels
        if (c.hover != 0) {
            g.sound.playSystemSe(g, g.dllString(names.clickSe));  // 0x10027e95..0x10027f21
            c.blink = 0;               // 0x10027f24
            c.blinkTime = g.now();     // 0x10027f2d
            c.subState = 3;            // 0x10027f33
        }
    }
    if (c.lastHover != c.hover) rollParticles(g);                          // 0x10027f3a
    if (c.hover != 0 && g.now() - c.particleTime > 0x21u) stepParticles(g);  // 0x10028287..0x1002829f
}

// 3 (0x10028598..0x100285fb): the picked option blinks: shown = 2 each frame; a step when more than
// 100 ms passed (unsigned `CMP 0x64; JBE`); after the ninth step (blink > 8, unsigned), or at once with
// Ctrl (0x10b2b540) or config + 0xd0 (skip waits: Hiver 0x1007b088, sp 0x1006fe28, se 0x10073e88, sa
// 0x10074f08), the input is cleared, shown = 1, sub-state 4.
void blinkPick(Game& g) {
    ChoiceState& c = g.choice;
    c.shown = 2;  // 0x1002859e
    if (g.now() - c.blinkTime > 100u) {
        ++c.blink;               // 0x100285b4
        c.blinkTime = g.now();   // 0x100285ba
    }
    if (c.blink > 8 || g.input().ctrl || g.configByte(0xd0) != 0) {
        g.clearInput();   // FUN_100118e0 (0x100285df)
        c.shown = 1;      // 0x100285e4
        c.subState = 4;   // 0x100285eb
    }
}

// 4 (0x100285fc..0x100288e0): jump to the option's target, set its chosen flag, add the backlog line,
// take the menu down, count the snapshot depth up (se/sa/sh), write config.dat, back to state 2.
void resolvePick(Game& g, Volume v) {
    ChoiceState& c = g.choice;
    Interpreter& in = g.interp();
    const DllNames& names = dllNames(v);
    g.text.clearWindow(g);  // FUN_10023d20, then "TextClear" (FUN_1003e280) on +0x278c and +0x2780
    // 0x10028620..0x1002863d: the system SE object stopped (FUN_10015d50), freed (FUN_10001000) and its
    // pointer zeroed: the pick sound is cut here.
    g.sound.stopSystemSe(g);
    // 0x10028647..0x10028669: pc = resume = base + the dword I+0x1d2c + 4 * hover, the hovered option's target,
    // read with no bound through the option window (hover 5 is the count byte and the three unnamed bytes after
    // it, 6 op 13's slot 0 x; hover 0, which a count of 0 and an op 1d length store into the hover byte leave, the
    // fourth text slot's last bytes). Then 0x10028676: the flag at the table - 1 + id * 4 + hover.
    const uint32_t from = optionWindow(v).targets + 4u * (uint32_t{c.hover} - 1u);
    uint32_t target = 0;
    for (uint32_t b = 0; b < 4; ++b) target |= uint32_t{optionWindowByte(g, from + b)} << (8 * b);
    in.pc = in.resume = target;
    g.setConfigByte(chosenFlags(g) - 1 + size_t{c.id} * 4 + c.hover, 1);
    appendBacklogLine(g, cstr(g.dllString(names.markOpen)), c.hover - 1, cstr(g.dllString(names.markClose)));
    if (g.tracing()) g.trace("choice " + std::to_string(c.id) + " picks " + std::to_string(c.hover));
    destroyOptionLayers(c);  // 0x1002880c..0x1002884f, each with its 0x80-byte text slot zeroed
    for (ChoiceOption& o : c.options) o.text.clear();
    setLayerVisible(c.frameSheet, false);     // 0x10028851
    setLayerVisible(c.particleSheet, false);  // 0x10028865
    if (v != Volume::Printemps) ++in.choiceDepth;  // 0x1002887a (sa +0x509, se +0x505; sp has none)
    // 0x10028880..0x100288bc: config + 0 = (GetWindowMode() == 1), then save/config.dat (OpenStream mode 2,
    // 0x10ad4 bytes from the block): the core's writeConfig does both.
    g.writeConfig();
    c.shown = 0;      // 0x100288c8
    c.subState = 0;   // 0x100288cf
    g.text.sub = 0;   // I+0x2214 = 0 (0x100288d6; sp +0x2028, se +0x220c, sa +0x2210): the text sub-state
    g.setState(Run);  // 0x100288e0
}

// State 7 (Hiver FUN_100277c0).
void choiceFrame(Game& g, Volume v) {
    ChoiceState& c = g.choice;
    Interpreter& in = g.interp();
    if (c.subState == 2) {
        // 0x100277da..0x1002787a: the hide flag I+0x2245 (sa +0x2241, se +0x223d, sp +0x2059). Shown (== 1):
        // a right click hides it. Hidden (0): nothing reacts until a left or right click or the wheel down
        // (`CMP 0; JGE` returns) shows it again. Either way the input is cleared (inline: the raw word,
        // both wheels, M, R, L) and the frame ends.
        if (in.windowShown == 1 && g.input().right) {  // CMP AL,1
            g.clearInput();
            in.windowShown = 0;
            return;
        }
        if (in.windowShown == 0) {  // TEST AL,AL (any other value: neither)
            if (!g.input().left && !g.input().right && g.input().wheel >= 0) return;
            g.clearInput();
            in.windowShown = 1;
            return;
        }
        // 0x1002787b..0x100278a1: the window buttons (FUN_10025600; sp FUN_10020ee0, se FUN_100211c0, sa
        // FUN_10021940), except at depth 0 when snapshot slot 0 (the one this menu's op 1b filled) holds
        // the title's first script (_stricmp == 0). Printemps has no such test.
        if (c.buttonsCalled(g)) g.text.windowButtons(g);
    }
    // The sub-state switch, read again after the buttons (MOVSX at 0x100278a6): a button may have moved it
    // (back-to-previous-choice ends in sub-state 2).
    switch (c.subState) {
    case 0: buildMenu(g); break;
    case 1: showMenu(g); break;
    case 2: pickOption(g, v); break;
    case 3: blinkPick(g); break;
    case 4: resolvePick(g, v); break;
    case 0x14: glideCursor(g); break;
    default: break;
    }
}

}  // namespace

bool ChoiceState::buttonsCalled(Game& game) const {
    const Volume v = game.volume();
    return v == Volume::Printemps || game.interp().choiceDepth != 0 ||
           !firstScriptAtSlot0(game, cstr(game.dllString(dllNames(v).firstScript)));
}

const OptionWindow& optionWindow(Volume v) {
    // Read in all four: op 1d (Hiver FUN_1001ef20 0x1001ef42 / 0x1001ef58 / 0x1001ef8e / 0x1001efbb, sp
    // FUN_1001bb20, se FUN_1001b710, sa FUN_1001bb80), op 13 (Hiver FUN_100202a0 0x100202c9 / 0x100202e3 /
    // 0x10020302, sp FUN_1001cc90 0x1001ccb9 / 0x1001ccd3 / 0x1001ccf0 (words), se 0x1001ca79 / 0x1001ca93 /
    // 0x1001cab2, sa 0x1001cee9 / 0x1001cf03 / 0x1001cf22), the tween block's offsets as the blob writers copy
    // them (save-format.md 4.1 / 4.2); the unnamed bytes have no reference of their own in any of the four.
    static const OptionWindow sh{0x1b2f, 0x1d30, 0x1d40, 0x1d44, 0x1d6c, 0x1d94, 4, 0x2130,
                                 {0x1d2f, 0x1d41, 0x1d42, 0x1d43, 0x1e02, 0x1e03, 0x1f4e, 0x1f4f}};
    static const OptionWindow se{0x1b2b, 0x1d2c, 0x1d3c, 0x1d40, 0x1d68, 0x1d90, 4, 0x212c,
                                 {0x1d2b, 0x1d3d, 0x1d3e, 0x1d3f, 0x1dfe, 0x1dff, 0x1f4a, 0x1f4b}};
    // Printemps' run ends with its scale bytes (0x1f48); its tween block, I+0x20a8..0x243c, is a second run, with
    // its own unnamed bytes (none of them named by any code: 0x20b2, 0x20b3, 0x210e, 0x210f, 0x225a, 0x225b).
    static const OptionWindow sp{0x1d03, 0x1f04, 0x1f14, 0x1f16, 0x1f2a, 0x1f3e, 2, 0x243c,
                                 {0x1f03, 0x1f15, 0x20b2, 0x20b3, 0x210e, 0x210f, 0x225a, 0x225b}};
    if (v == Volume::Printemps) return sp;
    if (v == Volume::Ete) return se;
    return sh;
}

uint8_t optionWindowByte(Game& g, uint32_t off) {
    WindowRef r;
    if (!locate(g, off, r)) outsideWindow(g, off, "a read of");
    if (r.raw) return rawByte(*r.raw, r.i);
    if (r.u8) return *r.u8;
    if (r.dword) return static_cast<uint8_t>(*r.dword >> (8 * r.i));
    if (r.word) return static_cast<uint8_t>(static_cast<uint16_t>(*r.word) >> (8 * r.i));
    if (*r.pad < 0) {
        fail(g.where() + ": a read of I+0x" + hexOf(off) + ", a byte between the interpreter's fields that no "
             "store has reached (B: the heap's byte, the interpreter being a `new` with no memset)");
    }
    return static_cast<uint8_t>(*r.pad);
}

bool optionWindowHolds(Game& g, uint32_t off) {
    WindowRef r;
    return locate(g, off, r);
}

void setOptionWindowByte(Game& g, uint32_t off, uint8_t value) {
    WindowRef r;
    if (!locate(g, off, r)) outsideWindow(g, off, "a store to");
    if (r.raw) {
        setRawByte(*r.raw, r.i, value);
    } else if (r.u8) {
        *r.u8 = value;
    } else if (r.dword) {
        *r.dword = (*r.dword & ~(0xffu << (8 * r.i))) | (uint32_t{value} << (8 * r.i));
    } else if (r.word) {
        uint16_t w = static_cast<uint16_t>(*r.word);
        w = static_cast<uint16_t>((w & ~(0xffu << (8 * r.i))) | (uint32_t{value} << (8 * r.i)));
        *r.word = static_cast<int16_t>(w);
    } else {
        *r.pad = value;
    }
}

uint32_t choiceMenuFields(Volume v) {
    // The lengths: Hiver 0x2144 (op 1d 0x1001efb4, the reset's loop 0x1001d022), Automne 0x2140, Ete 0x213c,
    // Printemps 0x1f58; hover I+0x2148 / 0x2144 / 0x2140 / 0x1f5c four on (state 7 0x10027d4a, sa / se / sp the same
    // code), the pens, colours and rectangles at +8 / +0x28 / +0x38 (sub-state 0: 0x10027aa6 / 0x10027aac /
    // 0x10027955; sp 0x1f60 / 0x1f80 / 0x1f90), the base pointer at +0xa0 (Hiver 0x21e4, sp 0x1ff8).
    switch (v) {
    case Volume::Printemps: return 0x1f58;
    case Volume::Ete: return 0x213c;
    case Volume::Automne: return 0x2140;
    case Volume::Hiver: break;
    }
    return 0x2144;
}

uint8_t choiceMenuByte(Game& g, uint32_t off) {
    WindowRef r;
    if (!locateMenu(g, off, r)) return readInterpByte(g, off, "a read of the menu's fields");
    if (r.u8) return *r.u8;
    if (r.dword) return static_cast<uint8_t>(*r.dword >> (8 * r.i));
    if (*r.pad < 0) {
        fail(g.where() + ": a read of I+0x" + hexOf(off) + ", a byte between the interpreter's fields that no "
             "store has reached (B: the heap's byte, the interpreter being a `new` with no memset)");
    }
    return static_cast<uint8_t>(*r.pad);
}

void setChoiceMenuByte(Game& g, uint32_t off, uint8_t value, InterpStore how) {
    WindowRef r;
    if (!locateMenu(g, off, r)) {
        setInterpByte(g, off, value, how);
        return;
    }
    if (r.u8) {
        *r.u8 = value;
    } else if (r.dword) {
        *r.dword = (*r.dword & ~(0xffu << (8 * r.i))) | (uint32_t{value} << (8 * r.i));
    } else {
        *r.pad = value;
    }
}

void registerChoice(Registry& r, Volume v) {
    // 1c ChoiceBegin (Hiver FUN_1001eea0, Automne FUN_1001bb00, Ete FUN_1001b690, Printemps FUN_1001baa0;
    // the same 39 instructions): resume = this instruction (a save made on the menu resumes here), the
    // header dword to a write-only global (not kept), the four slots emptied, the window redrawn, count
    // and sub-state 0, state 2. Next pc = pc + byte 1.
    r.op(0x1c, [](Game& g, const Instruction& ins) -> uint32_t {
        ChoiceState& c = g.choice;
        g.interp().resume = static_cast<uint32_t>(ins.offset);  // 0x1001eea7
        for (ChoiceOption& o : c.options) {  // memset 0x200 at I+0x1b2f, targets and lengths (0x1001eeba..0x1001eef0)
            o.text.clear();
            o.target = 0;
            o.length = 0;
        }
        redrawWindow(g);  // FUN_1002eef0, FUN_1002f5f0 (0x1001eef4 / 0x1001eef9)
        c.count = 0;      // 0x1001ef04
        c.subState = 0;   // 0x1001ef0a
        g.setState(Run);  // 0x1001ef14
        return Game::next(ins);
    });

    // 1d ChoiceItem (Hiver FUN_1001ef20, Automne FUN_1001bb80, Ete FUN_1001b710, Printemps FUN_1001bb20;
    // the same 44 instructions): the header dwords to write-only globals (not kept), target[count] = u32 at
    // +4, slot[count] = the byte-2 bytes after the header (zeroed first, no NUL added; the slot is 0x80
    // bytes and the shipped lengths are < 0x80), length[count] = byte 2, count + 1, state 2. Next pc = pc +
    // byte 1 + byte 2.
    // With no bound on the count and none on the text: the code, store by store, on the option window
    // (state_choice.hpp), re-reading the count byte each time as the DLL does. A text of 0x80 bytes or more runs
    // on into the next slot, and from the fourth over the unnamed byte, the targets and the count byte itself
    // (which then moves the rest of the copy); a fifth op 1d's target lands on the count byte (I+0x1d30 + 16 =
    // I+0x1d40, its low byte the new count) and its text in slot (that byte). All inside the interpreter, and the
    // PC runs on: modelled exactly while every store stays in the window (B otherwise, thrown: the error and state 6),
    // and the length store as below.
    r.op(0x1d, [](Game& g, const Instruction& ins) -> uint32_t {
        ChoiceState& c = g.choice;
        const OptionWindow& w = optionWindow(g.volume());
        const uint32_t target = g.u32(ins, 4);
        const std::string text = g.stringOf(ins);  // byte 2's bytes after the header
        uint8_t k = optionWindowByte(g, w.count);   // 0x1001ef33
        for (uint32_t b = 0; b < 4; ++b)            // target[count] = dword +4 (0x1001ef42)
            setOptionWindowByte(g, w.targets + 4u * k + b, static_cast<uint8_t>(target >> (8 * b)));
        k = optionWindowByte(g, w.count);  // memset(texts + 0x80 * count, 0, 0x80) (0x1001ef49..0x1001ef62)
        for (uint32_t b = 0; b < 0x80; ++b) setOptionWindowByte(g, w.texts + (uint32_t{k} << 7) + b, 0);
        for (uint32_t b = 0; b < text.size(); ++b) {  // byte by byte, the count read each time (0x1001ef80..)
            k = optionWindowByte(g, w.count);
            setOptionWindowByte(g, w.texts + (uint32_t{k} << 7) + b, static_cast<uint8_t>(text[b]));
        }
        // length[count] = byte 2 (0x1001efa2..0x1001efb4: I+0x2144 + count, sp +0x1f58, se +0x213c, sa +0x2140), with no
        // bound: from count 4 on the hover, lastHover and blink bytes, an unnamed byte, the pens, the colours, the
        // rectangles and the unnamed bytes after them (choiceMenuByte, exact), then the script pointers and the
        // interpreter's next fields to menu + 0xff (sh I+0x2243): the byte view's (interp_bytes.hpp), exact where it
        // places the byte, else thrown with its class. A byte of the pc dword (count 0xa4..0xa7, sh I+0x21e8) leaves
        // no trace: op 1d never reads it and returns pc + length (0x1001ef40 ADD EDI,EAX; 0x1001efc1 MOV EAX,EDI),
        // which the step loop stores over it at once (0x1001d8ac / 0x1001d8d9; sa 1001a53c, se 1001a12c, sp
        // 1001a58b): InterpStore::ByOpcode. Then INC count (0x1001efbb), which wraps at 0x100.
        k = optionWindowByte(g, w.count);
        setChoiceMenuByte(g, choiceMenuFields(g.volume()) + k, g.u8(ins, 2), InterpStore::ByOpcode);
        c.count = static_cast<uint8_t>(k + 1);
        g.setState(Run);                        // 0x1001efc3
        return Game::next(ins);
    });

    // 1b Choose (Hiver FUN_1001eb30, Automne FUN_1001b7b0, Ete FUN_1001b340, Printemps FUN_1001b740):
    // the header dword to a write-only global (not kept), the choice id (byte 2), sub-state 0; under
    // fast-forward the scene rebuilt and the flag cleared; the snapshot (se/sa/sh); state 7. Next pc = pc +
    // byte 1 (state 7 later sets pc itself).
    r.op(0x1b, [v](Game& g, const Instruction& ins) -> uint32_t {
        ChoiceState& c = g.choice;
        Interpreter& in = g.interp();
        c.id = g.u8(ins, 2);  // 0x1001eb5c
        c.subState = 0;       // 0x1001eb62
        // Hiver only (0x1001eb51): replay mode 3 runs on without a menu. No store of 3 to I+0x1b0
        // exists in Hiver's DLL (op_1b.md), so this path is dead; kept as the code has it.
        if (v == Volume::Hiver && in.replay == 3) {
            g.setState(Run);  // 0x1001eb70
            return Game::next(ins);
        }
        if (in.fastForward) {  // 0x1001eb83 (sp +0x1ff2, se +0x21d6, sa +0x21da)
            g.scene.rebuild(g);  // FUN_1002ddc0 (0x1001eb91; sp FUN_10028f80, se FUN_10029320, sa FUN_10029ab0)
            // The named slots' rectangles from their reloaded layers, then the background, the named slots
            // and the extra layer shown (0x1001eb96..0x1001ee6a; sp 0x1001b783.., se 0x1001b385.., sa the same
            // block at its offsets): the scene part's catch-up placement.
            g.scene.placeAfterRebuild(g);
            in.fastForward = false;  // 0x1001ee79 (sp 0x1001ba6d, se 0x1001b663, sa 0x1001bad3)
        }
        // FUN_10031050 on both paths (0x1001ee88; se FUN_1002be30 0x1001b672, sa FUN_1002bfc0 0x1001bae2);
        // Printemps has none.
        if (v != Volume::Printemps) c.snapshot(g);
        g.setState(states::Choice);  // 0x1001ee91 (sp 0x1001ba74 / 0x1001ba8c, se 0x1001b67d, sa 0x1001baed)
        return Game::next(ins);
    });

    r.state(states::Choice, [v](Game& g) { choiceFrame(g, v); });
    // The choice part's share of the interpreter reset (Game::resetInterpreter): FUN_1001cf00's choice fields.
    // Printemps' reset FUN_10019db0 clears only three of the four slots: memset(I+0x1d03, 0, 0x180) and a
    // three-pass loop over the targets I+0x1f04 and lengths I+0x1f58 (10019fc9..10019ff6); the fourth
    // option's text, target and length stay until the next op 1c clears all four (1001baba..1001baf0).
    r.reset([v](Game& g) {
        const ChoiceOption fourth = g.choice.options[3];
        g.choice.reset();
        if (v == Volume::Printemps) g.choice.options[3] = fourth;
    });

    // The interpreter's constructor (Hiver FUN_1001b840) loads the menu's two pictures into 32 x 32
    // layers and hides them; Nyanroid makes them on the first frame (Initialize has no hook here).
    r.draw(loadMenuSheets);
}

void loadMenuSheets(Game& g) {
    ChoiceState& c = g.choice;
    if (c.imagesLoaded) return;
    c.imagesLoaded = true;
    auto sheet = [&](Layer& layer, uint32_t va) {
        createLayer(layer, 0x20, 0x20);
        const std::string path = g.dllWideString(va);
        if (!path.empty()) loadImageLayer(g, layer, path);  // (a made-up DLL holds no name)
        setLayerVisible(layer, false);
    };
    sheet(c.frameSheet, dllNames(g.volume()).frameImage);        // 0x1001bcaf..0x1001bcd6
    sheet(c.particleSheet, dllNames(g.volume()).particleImage);  // 0x1001bd0e..0x1001bd35
}

void ChoiceState::draw(Game& g) {
    // Hiver 0x10024612..0x100248c7 (draw-scene.md 3.8), while shown (I+0x1b2d) is non-zero.
    if (shown == 0) return;
    const size_t flags = chosenFlags(g) + size_t{id} * 4;  // the chosen-before flags of this choice
    const int sel = hover;                                  // I+0x2148, 1-based
    // rect[sel - 1] as the DLL addresses it, I+0x216c + sel * 0x10 (left) and I+0x2170 + sel * 0x10 (top;
    // 0x10024652..0x1002466f), read where each draw needs it, through the menu fields with no bound: sel 0 (never
    // during the blink or the particles but after an op 1d length store into the hover byte) reads the colour dwords
    // I+0x216c / +0x2170 before the rectangles, sel 5 and 6 the unnamed bytes after them.
    const uint32_t fields = choiceMenuFields(g.volume());
    const uint32_t at = fields + 0x28 + 0x10 * static_cast<uint32_t>(sel);
    auto selLeft = [&] { return static_cast<int32_t>(menuDword(g, at)); };
    auto selTop = [&] { return static_cast<int32_t>(menuDword(g, at + 4)); };
    const int n = count;  // no bound (0x1002468e, 0x10024718)
    // 1. The picked option's blink row under the rows (0x1002467f): shown 2 and blink odd (MOVZX & 1).
    if (shown == 2 && (blink & 1) != 0)
        drawLayerXYWH(g, frameSheet, selLeft(), selTop(), 0x38b, 0x4a, 0, 0x4a, 0x38b, 0x4a);
    // 2. Each option's row (0x100246c7) and, unless it is the hovered one, its chosen-before mark (0x10024713).
    for (int k = 0; k < n; ++k) {
        const uint32_t r = fields + 0x38 + 0x10 * static_cast<uint32_t>(k);
        const int32_t left = static_cast<int32_t>(menuDword(g, r)), top = static_cast<int32_t>(menuDword(g, r + 4));
        drawLayerXYWH(g, frameSheet, left, top, 0x38b, 0x4a, 0, 0, 0x38b, 0x4a);
        if (sel - 1 != k && g.configByte(flags + static_cast<size_t>(k)) != 0)
            drawLayerXYWH(g, frameSheet, left - 0xc, top - 7, 0x48, 0x40, 0x14, 0x96, 0x48, 0x40);
    }
    if (sel != 0) {
        // 3. The 48 particles (0x1002473a..0x100247e8): dst (left + x - size/2 + 0x10, top + y - size/2 + 0x10,
        // size, size) src (kind * 0x21, 0, 0x20, 0x20), alpha (int)(sin(angle * pi / 180) * 255.0): FILD, FMUL
        // pi, FDIV 180 in x87, the CRT's sine (FUN_10066450; menuSine) and truncation (FUN_10066360). The angle
        // stays in 0..179, so the alpha in 0..255; besides 0 and 90 no angle's sine * 255 lies within 0.001 of an
        // integer, so the x87 precision cannot change an alpha (at 24 bits the 90-degree product rounds back to
        // 255.0), and menuSine pins 90 to the CRT's 1.0.
        const double sinceStep = g.clock().even(g.now() - particleTime);
        for (size_t i = 0; i < particles.size(); ++i) {
            const ChoiceParticle& p = particles[i];
            const int32_t size = p.size;
            const double v = menuSine(p.phase) * 255.0;
            const size_t before = g.opCount();
            drawLayerXYWHAlpha(g, particleSheet, selLeft() + p.x - size / 2 + 0x10, selTop() + p.y - size / 2 + 0x10, size,
                               size, static_cast<int16_t>(p.kind) * 0x21, 0, 0x20, 0x20, static_cast<int32_t>(v));
            if (g.opCount() == before) continue;
            // The particles take a step every second frame (stepParticles): smooth motion shows each step spread over
            // the two, the last one still on its way while the frame has it done.
            Track note{.key = trackKey(TrackedThing::Particle, i, sel, p.kind), .guarded = true};
            const float left = 1.0f - static_cast<float>(std::min(sinceStep / (2 * g.clock().period()), 1.0));
            const float wide = size >= 0x20 ? 32.0f : std::max(static_cast<float>(size) - left, 0.0f);
            const double turn = std::max(static_cast<double>(p.phase) - left * p.step, 0.0);
            note.pose = poseOf(g.lastOp());
            note.pose->dx = static_cast<float>(selLeft() + p.x + 0x10) - wide / 2;
            note.pose->dy = static_cast<float>(selTop() + p.y + 0x10) - wide / 2;
            note.pose->dw = note.pose->dh = wide;
            note.pose->alpha = static_cast<float>(std::sin(turn * std::numbers::pi / 180) * 255);
            g.track(before, std::move(note));
        }
        // Then the hovered row (0x10024833) and its own mark from (0x5c, 0x96) (0x1002488b): the flag at
        // table - 1 + id * 4 + sel.
        drawLayerXYWH(g, frameSheet, selLeft(), selTop(), 0x38b, 0x4a, 0, 0x4a, 0x38b, 0x4a);
        if (g.configByte(flags - 1 + static_cast<size_t>(sel)) != 0)
            drawLayerXYWH(g, frameSheet, selLeft() - 0xc, selTop() - 7, 0x48, 0x40, 0x5c, 0x96, 0x48, 0x40);
    }
    // 4. The option texts (0x100248b5): DrawLayer, at their +0x24 position and CreateLayer size, at the layer's alpha
    // (0xff: only the sprite and flash draws' DrawLayerXYWHAlpha reach a text layer, options 7 / 8), while shown
    // (+0x3c).
    for (int k = 0; k < n; ++k) {
        const ChoiceOptionLayer& l = optionLayerSlot(g, k);  // I+0x2798 + 4k (0x100248a1..0x100248c7)
        if (!l.layer) {
            // A picture op 9c put there (options 7 / 8: the sprite sheet, the flash layer): DrawLayer's own NULL and
            // +0x40 tests.
            drawLayer(g, optionPicture(g, k));
            continue;
        }
        if (!l.visible) continue;
        g.drawLayer(l.layer->source(), l.x, l.y, l.layer->width(), l.layer->height(), 0, 0, l.layer->width(),
                    l.layer->height(), l.alpha);
    }
}

bool ChoiceState::firstOptionCentre(const Game& game, int& x, int& y) const {
    // The options are on screen from sub-state 1 (their layers shown) until sub-state 4 takes them down.
    // The centre is computed as sub-state 1's glide target is (0x10027ca5).
    if (game.state() != states::Choice || count == 0 || !layers[0].visible) return false;
    const ChoiceRect& r = rects[0];
    x = ((r.right - r.left) >> 1) + r.left;
    y = ((r.bottom - r.top) >> 1) + r.top;
    return true;
}

void ChoiceState::snapshot(Game& game) {
    // Hiver FUN_10031050, Automne FUN_1002bfc0, Ete FUN_1002be30 (EDI = interpreter); Printemps has no
    // snapshot stack. Slot = (s8) I+0x509 (se +0x505), with no bound in the DLL; its tables hold 64. The
    // copies in the DLL's order; the parts' fields are read where those parts keep them.
    if (game.volume() == Volume::Printemps) return;
    Interpreter& in = game.interp();
    const int slot = static_cast<int8_t>(in.choiceDepth);
    if (slot < 0 || slot >= static_cast<int>(snapshots.size())) {
        // No shipped route makes 64 picks without going back; a made-up script or a load's blob can. Each table's
        // entry for the slot is another table's, S's other fields or past S: snapshotOutside, as the PC stores it.
        snapshotOutside(game, slot);
        return;
    }
    SceneState& sc = game.scene;
    TextState& t = game.text;
    const SoundState& so = game.sound;
    ChoiceSnapshot& s = snapshots[slot];
    s.taken = true;
    s.resume = in.resume;  // 0x10031051..0x1003106b: I+0x21ec - I+0x21e4 (se S+0x4236c: +0x21e4 - +0x21dc)
    s.background = sc.background;  // S+0x3192c -> S+0x424b4 (0x10031070..)
    s.extraName = sc.extraName;    // S+0x31f2c -> S+0x584b4, in the same loop
    for (uint32_t i = 0; i < 256; ++i) s.vars[i] = game.var(i);  // S+0x31fac (0x10031166..0x100311d2)
    s.slotName = sc.slotName;      // S+0x319ac + 0x80i -> S+0x444b4 + 0x80(10s + i)
    s.scriptName = sc.scriptName;  // S+0x31eac (0x10031290..0x10031304), the buffer's 0x80 bytes
    s.colourKind = sc.colourKind;  // I+0x1ea -> S+0x6c4b4 + s
    s.slotX = sc.slotX;            // I+0x1d44 + 4i -> S+0x6c4f4 + 0x28s
    s.slotY = sc.slotY;            // I+0x1d6c + 4i -> S+0x6cef4 + 0x28s
    s.slotScale = sc.slotScale;    // I+0x1d94 + i -> S+0x6d8f4 + 10s
    for (size_t i = 0; i < 4; ++i) {  // I+0x1b2f.., I+0x1d30.. (0x100315d3..0x1003169a)
        s.texts[i] = options[i].text;
        s.targets[i] = options[i].target;
    }
    s.id = id;                   // I+0x1b2e (0x100316ad)
    s.count = count;             // I+0x1d40 (0x100316c1)
    s.byteB8 = in.byteB8;        // I+0x1e6 (0x100316d5)
    s.backlogCount = t.backlogCount;  // S+0x1928 -> S+0x75ff4 + 4s (0x100316e3)
    s.backlog = t.backlog;            // the three 256-line columns, 0x100 bytes a line
    // Per slot: S+0x1774 + 4i = 0xff when the slot is named (0x10031896..), then its nine draw arrays.
    const NameBlock& names = nameBlock(game.volume());
    for (uint32_t i = 0; i < 10; ++i)
        if (named(game, names.slots + names.stride * i)) sc.snapshotMark[i] = 0xff;
    s.rect = sc.rect;
    s.snapshotMark = sc.snapshotMark;
    // The BGM name I+0x1f7 (0x80 bytes) and the two SE names I+0x2f7 + 0x80i with, in Hiver, their loop flags
    // I+0x3f7 + i: SoundState::names at 0, 0x100 and 0x200 (0x10032167..).
    std::copy_n(so.names.begin(), s.bgmName.size(), s.bgmName.begin());
    std::copy_n(so.names.begin() + 0x100, s.seNames.size(), s.seNames.begin());
    if (game.volume() == Volume::Hiver) std::copy_n(so.names.begin() + 0x200, s.seLoop.size(), s.seLoop.begin());
    // The speaker name: the 0x80 bytes zeroed (0x10032299), then strlen bytes of I+0x624's string when the
    // pointer is set (`CMP [I+0x624],0` 0x100322b0, copy 0x100322e7..0x100322f5); no bound in the DLL. A name of
    // 0x80 bytes or more runs on into the next slots' names (S+0xc85b74 + 0x80 * slot; se S+0xc85aac, sa
    // S+0xc85af4), then the op b8 bytes S+0xc87b74 + slot (se S+0xc87aac, sa S+0xc87af4), the last array of S;
    // no shipped name is that long. Modelled as the bytes land (the PC runs on), up to the end of S.
    s.speakerName.clear();
    const std::string speaker = t.name ? cstr(*t.name) : std::string();
    for (size_t k = 0; k < speaker.size(); ++k) {
        const size_t at = 0x80 * static_cast<size_t>(slot) + k;
        const uint8_t b = static_cast<uint8_t>(speaker[k]);
        if (at < 0x80 * snapshots.size()) {
            setRawByte(snapshots[at / 0x80].speakerName, at % 0x80, b);
        } else if (at - 0x80 * snapshots.size() < snapshots.size()) {
            snapshots[at - 0x80 * snapshots.size()].byteB8 = b;
        } else {
            // B: S ends with the op b8 bytes (its size, Hiver 0xc87bb4, at 0x1000bfd2); the copy goes on into the
            // heap past it, whose contents and owner the binaries do not settle.
            fail(game.where() + ": the snapshot's speaker name runs past the end of the state block (B: heap memory)");
        }
    }
    // I+0x524, 0x100 bytes -> S+0xc81b74 + 0x100s (0x10032317..0x10032324): the whole buffer, trailing zeros dropped.
    {
        const std::array<uint8_t, 0x100> b = t.lineBuffer();
        size_t n = b.size();
        while (n > 0 && b[n - 1] == 0) --n;
        s.currentLine.assign(reinterpret_cast<const char*>(b.data()), n);
        s.lineKnown = t.lineKnown;
    }
}

void ChoiceState::backToPreviousChoice(Game& game) {
    // Hiver FUN_10032390, Automne FUN_1002d2f0, Ete FUN_1002d160 (EAX = interpreter). Printemps has no
    // such function (its button 7 is another action).
    const Volume v = game.volume();
    if (v == Volume::Printemps) return;
    Interpreter& in = game.interp();
    in.choiceDepth = static_cast<uint8_t>(in.choiceDepth - 1);  // ADD byte, 0xff (0x10032397)
    // At 0 (ZF of the ADD), _stricmp(first script, slot 0's name) == 0: the full interpreter reset
    // FUN_1001d470 (0x100323be; sa FUN_1001a160 0x1002d31e, se FUN_10019d60 0x1002d18e).
    if (in.choiceDepth == 0 && firstScriptAtSlot0(game, cstr(game.dllString(dllNames(v).firstScript)))) {
        game.resetInterpreter();
    }
    if (static_cast<int8_t>(in.choiceDepth) < 0) {  // signed `CMP 0; JGE`
        in.choiceDepth = 0;  // 0x100323cc
        return;
    }
    const int slot = static_cast<int8_t>(in.choiceDepth);
    clearSceneShares(game);  // FUN_1001cf00 (0x100323db)
    if (slot >= static_cast<int>(snapshots.size())) {
        // Slots 64..127 (a negative one returned above): the copies back read each table's entry for the slot, which
        // up to op b8's byte all lie inside S (other tables' entries: the background names from S+0x444b4 on, the
        // variables up to S+0x7c4b3, ...); op b8's byte, S+0xc87b74 + slot (0x1003298c; se S+0xc87aac, sa
        // S+0xc87af4: S's last 64 bytes), lies past S's end for every slot from 64: the heap's memory after the block
        // (B, snapshotPastState). The copies before it change nothing that outlasts the error and state 6.
        snapshotPastState(game, snapshotStackStart(v) + snapshotTables(v).byteB8 + slot,
                          "back to the previous choice reads op b8's byte of slot " + std::to_string(slot));
    }
    // The copies back, in the DLL's order (Hiver 0x100323e0..0x10033225; Ete and Automne the same without the
    // loop flags), all before the rebuild, which restarts the BGM and the SEs from the names.
    SceneState& sc = game.scene;
    TextState& t = game.text;
    SoundState& so = game.sound;
    const ChoiceSnapshot& s = snapshots[slot];
    sc.background = s.background;
    sc.extraName = s.extraName;
    for (uint32_t i = 0; i < 256; ++i) game.var(i) = s.vars[i];  // 0x100324d7..0x10032543
    sc.slotName = s.slotName;
    sc.colourKind = s.colourKind;
    sc.slotX = s.slotX;
    sc.slotY = s.slotY;
    sc.slotScale = s.slotScale;
    for (size_t i = 0; i < 4; ++i) {  // 0x100328bc..0x10032963
        options[i].text = s.texts[i];
        options[i].target = s.targets[i];
    }
    id = s.id;              // 0x10032978
    count = s.count;        // 0x10032986
    in.byteB8 = s.byteB8;   // 0x10032994
    t.backlogCount = s.backlogCount;
    t.backlog = s.backlog;
    sc.rect = s.rect;
    sc.snapshotMark = s.snapshotMark;
    std::copy_n(s.bgmName.begin(), s.bgmName.size(), so.names.begin());
    std::copy_n(s.seNames.begin(), s.seNames.size(), so.names.begin() + 0x100);
    if (v == Volume::Hiver) std::copy_n(s.seLoop.begin(), s.seLoop.size(), so.names.begin() + 0x200);
    // A saved speaker name that is not empty is copied byte by byte into the buffer I+0x624 points at
    // (Hiver 0x100330d7..0x10033122; sa I+0x624, se I+0x620), which FUN_1001cf00 has just freed and set to 0
    // (0x1001d158): its first byte store (sh 0x10033129, se 0x1002ded9, sa 0x1002e069) writes address 0, an
    // access violation in the frame thread, which nothing catches. A: the process ends.
    if (rawByte(s.speakerName, 0) != 0)
        game.crash("back to the previous choice writes the saved speaker name through a null pointer (sh "
                   "0x10033129 writes address 0), an access violation: the game ends");
    {  // I+0x524, the 0x100 bytes (0x1003313f..0x10033147)
        std::array<uint8_t, 0x100> buf{};
        for (size_t k = 0; k < std::min(buf.size(), s.currentLine.size()); ++k)
            buf[k] = static_cast<uint8_t>(s.currentLine[k]);
        t.setLineBuffer(buf);
        t.lineKnown = s.lineKnown;
    }
    // The script: its name's 0x80 bytes back into S+0x31eac (0x100331aa..0x10033225), FUN_1001d660 (0x1003323a)
    // with the snapshot's name itself (EDX = S+0x5a4b4 + 0x80 * slot, 0x10033231), which stores it again, then
    // pc = resume = base + the saved offset (0x1003324c..0x10033261), state 7, the scene rebuild
    // FUN_1002ddc0 and the menu FUN_1002e950.
    sc.scriptName = s.scriptName;
    game.loadScript(snapshotScriptName(game, slot));
    in.pc = in.resume = s.resume;
    game.setState(states::Choice);  // 0x10033268
    game.scene.rebuild(game);       // 0x1003326f
    restoreMenu(game);              // 0x10033276
}

void ChoiceState::restoreMenu(Game& game) {
    // Hiver FUN_1002e950 (sa FUN_1002a5e0, se FUN_10029e50, sp FUN_10029a70): sub-state 0's layers and
    // texts without its first clear, hover cleared, the sheets and options shown, the window redrawn,
    // hover 0 again, shown 1, sub-state 2. No cursor glide.
    destroyOptionLayers(*this);  // 0x1002e95f..0x1002e988
    buildOptionLayers(game);     // 0x1002e98a..0x1002ec56
    lastHover = 0;               // 0x1002ec62
    hover = 0;                   // 0x1002ec69
    setLayerVisible(frameSheet, true);     // 0x1002ec74
    setLayerVisible(particleSheet, true);  // 0x1002ec89
    for (int i = 0; i < count; ++i) {  // the count's layer slots (0x1002ec9f..)
        showOptionLayer(game, i);
    }
    redrawWindow(game);  // FUN_1002eef0, FUN_1002f5f0 (0x1002ecc8 / 0x1002eccd)
    hover = 0;           // 0x1002ecd3
    shown = 1;           // 0x1002ecda
    subState = 2;        // 0x1002ece1
}

void ChoiceState::reset() {
    // The choice fields of the scene reset FUN_1001cf00 (Hiver 0x1001cffd..0x1001d059; Automne
    // FUN_10019cf0, Ete FUN_100198f0): the 0x200 bytes of option text, the four targets and lengths, the
    // id, the count, the hover pair, the sub-state and the shown flag, and the word I+0x21dc (0x1001d04c; sa
    // 0x10019e3c, se 0x10019a3c, sp 0x1001a012), which nothing else references (menuPads). The option layers,
    // the two sheets' visibility, the rectangles, the blink and the particles stay as they are: the draw
    // shows none of them while shown is 0.
    for (ChoiceOption& o : options) o = ChoiceOption{};
    id = 0;
    count = 0;
    lastHover = 0;
    hover = 0;
    subState = 0;
    shown = 0;
    menuPads[33] = menuPads[34] = 0;
}

// --- The snapshot stack's bytes (state_choice.hpp) ---

uint8_t snapshotByte(const Game& g, uint32_t at) {
    // (snapshotPlace hands out the storage for the store too; nothing here changes it.)
    const SnapshotPlace p = snapshotPlace(const_cast<Game&>(g), at);
    if (p.str) return rawByte(*p.str, p.i);
    if (p.raw) return *p.raw;
    return static_cast<uint8_t>(*p.word >> (8 * p.i));
}

void setSnapshotByte(Game& g, uint32_t at, uint8_t value) {
    const SnapshotPlace p = snapshotPlace(g, at);
    if (p.str) {
        setRawByte(*p.str, p.i, value);
    } else if (p.raw) {
        *p.raw = value;
    } else {
        const uint32_t shift = static_cast<uint32_t>(8 * p.i);
        *p.word = (*p.word & ~(0xffu << shift)) | (uint32_t{value} << shift);
    }
}

}  // namespace nyan::ig
