// The save files (step 6; the savedata agent's file): the state blob, save/savedataNN.dat, the load sequence, the
// quick save and load and the thumbnails (their renderer side is render/src/ig/renderer_saves.cpp). Private notes
// innocentgrey-trace/save-format.md; the shared interfaces in step6-interfaces.md.
//
// The files are the PC's, byte for byte wherever Nyanroid keeps the state the DLL copies: the same BMP header and
// thumbnail rows, the blob at bfSize in its per-game layout, every field at its offset, zero padding. The name
// buffers (G's name block, the snapshots' names, the option texts) are kept as the bytes the DLL's stores leave,
// overruns included, and copied as such. Where the DLL copies another whole fixed buffer (a line), the bytes after
// a string's NUL are whatever the buffer held before (an older, longer line); Nyanroid keeps the string only, so it
// writes zeros there. Those bytes are never read: a PC file and a Nyanroid file that differ only there load the
// same on either side.

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <optional>

#include "nyan/ig/game.hpp"
#include "nyan/ig/image.hpp"
#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/screens.hpp"
#include "stb_image.h"

namespace nyan::ig {

namespace {

// The thumbnail layer both writers save: 0x8e x 0x50 (the quick save's FUN_1003e240 with EDI = 0x8e, ESI = 0x50,
// sh 10030c46; the save screen's CreateLayer at 10018868 / 1001887f).
constexpr int kThumbW = 0x8e, kThumbH = 0x50;
// SaveImageLayerToStream's two headers (H:0x10006120).
constexpr uint32_t kBmpHeaders = 0x36;

void put16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v);
    p[1] = static_cast<uint8_t>(v >> 8);
}

// A string up to its first NUL (strlen).
std::string cstr(const std::string& s) { return s.substr(0, std::min(s.size(), s.find('\0'))); }

// The live blob the loads read the file into and the restores read from: a Script.dll global (Hiver 0x109d3348,
// Printemps 0x10474358, Ete 0x109cb568, Automne 0x109cc5e8: the PUSH before each load's stream read, sh 0x1000dd5b /
// 0x10018cec / 0x10030e87, sp 0x1000ce13 / 0x100162bd / 0x1002b8b7, se 0x1000d123 / 0x100158cd / 0x1002bc97, sa
// 0x1000d353 / 0x10015cbd / 0x1002be27; the writer's MOV [blob] at sh 0x1001a150, sp 0x1001770f, se 0x10016c90, sa
// 0x10017080).
uint32_t liveBlob(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x10474358;
    case Volume::Ete: return 0x109cb568;
    case Volume::Automne: return 0x109cc5e8;
    case Volume::Hiver: break;
    }
    return 0x109d3348;
}

// The C string the restore's strlen takes from the live blob's byte `at` (the speaker name: sh `CMP byte
// [0x109d3acd],0` and the loop 0x1001b0e7..0x1001b0fd; the script name the loader gets, EDX = 0x109d394d at
// 0x1000ef7f / 0x10030ec6). A blob with no NUL from `at` to its end (no writer makes one; an edited save) runs the
// strlen on past the blob, into the Script.dll globals after it: the header copies of ops 01, 81, 84, 78 and b9
// (Printemps 0x104a6c88.., Ete 0x10a42114.., Automne 0x10a43194..; Hiver 0x10a49f8c..0x10a49fb7, then the search
// mask's buffer), read by the shared rule (Game::readDllByte, globals.hpp): the PC's byte where Nyanroid keeps the
// global; elsewhere its class (B for a heap value, C for the static CRT's data), thrown there.
std::string blobString(Game& g, const Bytes& b, size_t at) {
    std::string s;
    for (size_t n = at;; ++n) {
        uint8_t c = 0;
        if (n < b.size()) {
            c = b[n];
        } else {
            const uint32_t va = liveBlob(g.volume()) + static_cast<uint32_t>(n);
            char what[64];
            std::snprintf(what, sizeof what, "the save blob's name byte blob + 0x%zx", n);
            const ByteRead r = g.readDllByte(va - 0x10000000u, what, "the restore's strlen");
            if (r.kind != ByteRead::Known) fail(g.where() + ": " + r.why);
            c = r.value;
        }
        if (c == 0) return s;
        s += static_cast<char>(c);
    }
}

// --- Copies between the core's fields and the blob ------------------------------------------------------------
// The writers and the restores copy the same bytes (save-format.md 0: 0 mismatches in all four games, only B+4 is
// written and not read back), so one list of fields serves both: Out writes each field into the blob, In reads it
// back. Strings: `str` is a C string in a zeroed fixed buffer (read back up to its NUL), `raw` the bytes the
// buffer holds (op 1d's option bytes, a backlog line; read back without the zeros after them).

struct Out {
    Game& g;
    Bytes& b;
    void u8(size_t at, const uint8_t& v) { b[at] = v; }
    void i8(size_t at, const int8_t& v) { b[at] = static_cast<uint8_t>(v); }
    // A late member (late.hpp) as its byte (what the writer copies is what the member holds).
    void u8(size_t at, const Late<uint8_t>& v) { b[at] = v.get(); }
    void u16(size_t at, const uint16_t& v) { put16(&b[at], v); }
    void i16(size_t at, const int16_t& v) { put16(&b[at], static_cast<uint16_t>(v)); }
    // A dword the DLL keeps as a word (Printemps' op 13 x / y, I+0x1f16 / +0x1f2a): its low 16 bits.
    void word(size_t at, const int32_t& v) { put16(&b[at], static_cast<uint16_t>(v)); }
    void u32(size_t at, const uint32_t& v) { writeLE32(&b[at], v); }
    void i32(size_t at, const int32_t& v) { writeLE32(&b[at], static_cast<uint32_t>(v)); }
    void bytes(size_t at, const uint8_t* p, size_t n) { std::memcpy(&b[at], p, n); }
    void str(size_t at, const std::string& s, size_t size) { raw(at, cstr(s), size); }
    void raw(size_t at, const std::string& s, size_t size) {
        // The DLL's buffer holds `size` bytes; a longer string would have run into the next field when it was set,
        // which Nyanroid's producers do not let happen. C (Nyanroid's check): recorded, the bytes that fit written.
        if (s.size() > size) {
            g.diagnostics().errors.push_back(g.where() + ": a save field of " + std::to_string(s.size()) +
                                             " bytes is longer than its " + std::to_string(size) + "-byte buffer");
        }
        std::memcpy(&b[at], s.data(), std::min(s.size(), size));
    }
};

struct In {
    Game& g;
    const Bytes& b;
    void u8(size_t at, uint8_t& v) { v = b[at]; }
    void i8(size_t at, int8_t& v) { v = static_cast<int8_t>(b[at]); }
    // The restore's store reaches a late member (late.hpp): it holds the blob's byte from then on.
    void u8(size_t at, Late<uint8_t>& v) { v = b[at]; }
    void u16(size_t at, uint16_t& v) { v = readLE16(&b[at]); }
    void i16(size_t at, int16_t& v) { v = static_cast<int16_t>(readLE16(&b[at])); }
    // Printemps' readers sign-extend the words (MOVSX; op 13's note in ops_scene.cpp).
    void word(size_t at, int32_t& v) { v = static_cast<int16_t>(readLE16(&b[at])); }
    void u32(size_t at, uint32_t& v) { v = readLE32(&b[at]); }
    void i32(size_t at, int32_t& v) { v = static_cast<int32_t>(readLE32(&b[at])); }
    void bytes(size_t at, uint8_t* p, size_t n) { std::memcpy(p, &b[at], n); }
    void str(size_t at, std::string& s, size_t size) {
        const char* p = reinterpret_cast<const char*>(&b[at]);
        s.assign(p, strnlen(p, size));
    }
    void raw(size_t at, std::string& s, size_t size) {
        size_t n = size;
        while (n > 0 && b[at + n - 1] == 0) --n;
        s.assign(reinterpret_cast<const char*>(&b[at]), n);
    }
};

// The current line's 0x100 bytes (TextState::lineBuffer): the writer copies them all, the restore copies them back
// (sh 1001a5c0..1001a5d0 / 1001b1bb..1001b1d9, sp 10017aea.. / 1001835a..10018379), the line to its NUL and the bytes
// after it. (Before op 00 or a restore has filled the buffer, the PC's writer copies the heap's bytes there; the save
// writes the zeros Nyanroid keeps: TextState::lineKnown.)
void lineBytes(Out& io, size_t at, TextState& t) {
    const std::array<uint8_t, 0x100> b = t.lineBuffer();
    io.bytes(at, b.data(), b.size());
}
void lineBytes(In& io, size_t at, TextState& t) {
    std::array<uint8_t, 0x100> b{};
    io.bytes(at, b.data(), b.size());
    t.setLineBuffer(b);
}

// The backlog block (sh S+0x1928, sp S+0x18d4, se S+0x18e0; 0x30004 bytes copied as one): the count, then the
// three 256-line columns of 0x100 bytes, text, name, voice.
template <class IO>
void backlogBlock(IO& io, TextState& t, size_t at) {
    io.i32(at, t.backlogCount);
    for (size_t i = 0; i < 256; ++i) {
        BacklogEntry& e = t.backlog[i];
        io.raw(at + 4 + 0x100 * i, e.text, 0x100);
        io.raw(at + 4 + 0x10000 + 0x100 * i, e.name, 0x100);   // the slot's bytes, as the voice's
        io.raw(at + 4 + 0x20000 + 0x100 * i, e.voice, 0x100);  // the slot's bytes (BacklogEntry::voice)
    }
}

// The nine rectangle arrays (sh S+0x1634..0x179b, sp S+0x15e0.., se S+0x15ec..): x, y, w, h, sx, sy, sw, sh, then
// the snapshot mark, 10 dwords each.
// Printemps' ninth array S+0x1720..0x1747 (written from S+0x1608 + 0x118, 100178ce, to blob 0x137c + 4i): its only
// store in sp is the restore's copy back (10018095); the constructor (10009f23..10009f37: the first eight arrays
// only) and Initialize (only S+0x3c5, 1000b683) do not store it, and sp has no other reader. So until a load (or a
// script's store through the byte view), the PC's writer copies S's bytes there as they were made: past S's first
// kPrintempsHeapBytes, a fresh page's zeros (SceneState::stateKnown, INFERRED), which Nyanroid's snapshotMark holds.
// After a load they are the blob's, copied exactly.
template <class IO>
void rectBlock(IO& io, SceneState& sc, size_t at) {
    for (size_t i = 0; i < 10; ++i) {
        SlotRect& r = sc.rect[i];
        int32_t* f[8] = {&r.x, &r.y, &r.w, &r.h, &r.sx, &r.sy, &r.sw, &r.sh};
        for (size_t k = 0; k < 8; ++k) io.i32(at + 0x28 * k + 4 * i, *f[k]);
        io.i32(at + 0x28 * 8 + 4 * i, sc.snapshotMark[i]);
    }
}

// --- Ete, Automne, Hiver (sh FUN_1001a120 / FUN_1001ac80, se FUN_10016c60 / FUN_10017700, sa FUN_10017050 /
// FUN_10017af0; save-format.md 4.1, 4.2) ---------------------------------------------------------------------------
// One layout up to B+0x311f0; Hiver then has the SE loop flags and the search block, and everything from the page
// counter on lies 0x18 later than in Ete and Automne (`tail`).

size_t tailOf(Volume v) { return v == Volume::Hiver ? 0x3130c : 0x312f4; }

// What the writer copies before the speaker name, in its order (sh 1001a160..1001a54b; se 10016c94..10017086).
template <class IO>
void newerBeforeName(IO& io, Game& g) {
    const bool sh = g.volume() == Volume::Hiver;
    const size_t tail = tailOf(g.volume());
    Interpreter& in = g.interp();
    SceneState& sc = g.scene;
    TextState& t = g.text;
    SoundState& so = g.sound;
    AnimState& an = g.anim;
    // The script name S+0x31eac, the background S+0x3192c and the extra name S+0x31f2c in one loop of 0x80
    // (1001a16a..1001a1bd), then the ten slot names S+0x319ac (1001a1c5..1001a1ec): the buffers' bytes, a name
    // that ran on into the next buffer included (SceneState keeps them as bytes).
    io.raw(0x605, sc.scriptName, 0x80);
    io.raw(0x5, sc.background, 0x80);
    io.raw(0x585, sc.extraName, 0x80);
    for (size_t i = 0; i < 10; ++i) io.raw(0x85 + 0x80 * i, sc.slotName[i], 0x80);
    backlogBlock(io, t, 0x1164);  // 1001a1f4..1001a240
    for (uint32_t i = 0; i < 256; ++i) io.i32(0x808 + 4 * i, g.var(i));  // S+0x31fac (1001a248..1001a25d)
    io.i32(tail + 0x220, so.bgmPercent);  // I+0x1bc (1001a26a)
    io.i32(tail + 0x224, so.sePercent);   // I+0x1d0 (1001a275)
    // Op 13's placement (I+0x1d44 / +0x1d6c / +0x1d94), the rectangles and the op 72..74 tweens (I+0x1d9e..+0x212f),
    // one 10-slot loop (1001a291..1001a45b).
    for (size_t i = 0; i < 10; ++i) {
        io.i32(0xc0c + 4 * i, sc.slotX[i]);
        io.i32(0xc34 + 4 * i, sc.slotY[i]);
        io.u8(0xc5c + i, sc.slotScale[i]);
    }
    rectBlock(io, sc, 0xc68);
    for (size_t i = 0; i < 10; ++i) {
        SlotTween& w = an.tween[i];
        io.u8(0xdd0 + i, w.running);     // I+0x1d9e
        io.i32(0xddc + 4 * i, w.elapsed);  // I+0x1da8
        io.i32(0xe04 + 4 * i, w.halfWidth);  // I+0x1dd0
        io.u8(0xe2c + i, w.armed);        // I+0x1df8
        int32_t* a[8] = {&w.loop, &w.repeat, &w.angle, &w.x0, &w.y0, &w.w0, &w.h0, &w.a0};  // I+0x1e04..
        for (size_t k = 0; k < 8; ++k) io.i32(0xe38 + 0x28 * k + 4 * i, *a[k]);
        io.u8(0xf78 + i, w.mode);  // I+0x1f44
        int32_t* e[11] = {&w.x1, &w.y1, &w.w1, &w.h1, &w.a1, &w.duration, &w.x, &w.y, &w.w, &w.h, &w.alpha};  // I+0x1f50..
        for (size_t k = 0; k < 11; ++k) io.i32(0xf84 + 0x28 * k + 4 * i, *e[k]);
        // I+0x2108: a raw timeGetTime value, kept as it is (save-format.md open question 4 for what it does in
        // another session; the update reads it as the DLL's does).
        io.u32(0xf84 + 0x28 * 11 + 4 * i, w.start);
    }
    io.u8(0xc08, t.windowType);  // S+0x423b0 (1001a465)
    io.u8(0x31168, sc.byte1b8);  // I+0x1b8.. (1001a472..)
    io.u8(0x31169, sc.byte1b9);
    io.u8(0x3116a, sc.pair[0]);
    io.u8(0x3116b, sc.pair[1]);
    io.u8(0x3116c, sc.pairPending[0]);
    io.u8(0x3116d, sc.pairPending[1]);
    io.u8(0x3116e, sc.colourKind);  // I+0x1ea (the colour I+0x1ec is not kept)
    io.u8(0x3116f, in.byteB8);      // I+0x1e6
    // The window bytes I+0x1f1, 0x1f3, 0x1f2, 0x1f4 and op 59's I+0x1e7 (1001a4d7..), the BGM loop flag I+0x1e1.
    io.u8(tail + 0x21a, t.windowVisible);
    io.u8(tail + 0x21b, t.plainBg);
    io.u8(tail + 0x21c, t.windowVisiblePending);
    io.u8(tail + 0x21d, t.plainBgPending);
    io.u8(tail + 0x21e, in.byte59);
    io.u8(tail + 0x228, so.bgmLoop);
    // The BGM name I+0x1f7 (0x80; 1001a50c..) and the two SE names I+0x2f7 (0x100), with Hiver's loop flags
    // I+0x3f7 (1001a529..1001a54b): SoundState::names at 0 and 0x100.
    io.bytes(0x31171, so.names.data(), 0x80);
    io.bytes(0x311f1, so.names.data() + 0x100, sh ? 0x102 : 0x100);
}

// What the writer copies after the speaker name (sh 1001a5c0..1001a7f0; se 100170d0..).
template <class IO>
void newerAfterName(IO& io, Game& g) {
    const bool sh = g.volume() == Volume::Hiver;
    const size_t tail = tailOf(g.volume());
    Interpreter& in = g.interp();
    TextState& t = g.text;
    ChoiceState& c = g.choice;
    lineBytes(io, 0x685, t);  // I+0x524, 0x100 bytes (1001a5c0..1001a5d0)
    io.i32(tail, t.pageLines);            // I+0x628 (1001a5db)
    io.u8(tail + 4, c.subState);          // I+0x1b2c (1001a5e8)
    io.u8(tail + 5, c.shown);             // I+0x1b2d
    io.u8(tail + 0x218, c.id);            // I+0x1b2e
    io.u8(tail + 0x219, c.count);         // I+0x1d40
    for (size_t i = 0; i < 4; ++i) {      // I+0x1b2f.. and I+0x1d30.. (1001a611..1001a654)
        io.raw(tail + 6 + 0x80 * i, c.options[i].text, 0x80);
        io.u32(tail + 0x208 + 4 * i, c.options[i].target);
    }
    if (sh) {  // the search block I+0x1788..0x179e (1001a666..): Hiver only
        SearchState& s = g.misc.search;
        io.u8(0x312f3, s.number);
        io.u8(0x312f4, s.selected);
        io.u8(0x312f5, s.byte178a);
        io.bytes(0x312f6, s.flags.data(), s.flags.size());
    }
    io.u8(tail + 0x229, in.choiceDepth);  // I+0x509 (1001a6d2; se I+0x505)
    // The snapshot stack (1001a6a9..; save-format.md 4.4): S+0x423b4..0x75ff3 and S+0xc760f4 to the end of S, the
    // DLL's arrays of 64, every slot whether taken or not. The per-slot backlogs between them are not saved.
    const size_t p1 = tail + 0x22c;
    const size_t p2 = p1 + 0x33c40;
    const size_t line = sh ? 0xba80 : 0xba00;  // Ete and Automne have no loop-flag table before the lines
    for (size_t s = 0; s < 64; ++s) {
        ChoiceSnapshot& n = c.snapshots[s];
        io.u32(p1 + 4 * s, n.resume);
        io.raw(p1 + 0x100 + 0x80 * s, n.background, 0x80);
        for (size_t i = 0; i < 10; ++i) io.raw(p1 + 0x2100 + 0x500 * s + 0x80 * i, n.slotName[i], 0x80);
        io.raw(p1 + 0x16100 + 0x80 * s, n.extraName, 0x80);
        io.raw(p1 + 0x18100 + 0x80 * s, n.scriptName, 0x80);
        for (size_t i = 0; i < 256; ++i) io.i32(p1 + 0x1a100 + 0x400 * s + 4 * i, n.vars[i]);
        io.u8(p1 + 0x2a100 + s, n.colourKind);
        for (size_t i = 0; i < 10; ++i) {
            io.i32(p1 + 0x2a140 + 0x28 * s + 4 * i, n.slotX[i]);
            io.i32(p1 + 0x2ab40 + 0x28 * s + 4 * i, n.slotY[i]);
            io.u8(p1 + 0x2b540 + 10 * s + i, n.slotScale[i]);
        }
        for (size_t i = 0; i < 4; ++i) {
            io.raw(p1 + 0x2b7c0 + 0x200 * s + 0x80 * i, n.texts[i], 0x80);
            io.u32(p1 + 0x337c0 + 0x10 * s + 4 * i, n.targets[i]);
        }
        io.u8(p1 + 0x33bc0 + s, n.id);
        io.u8(p1 + 0x33c00 + s, n.count);
        for (size_t i = 0; i < 10; ++i) {
            SlotRect& r = n.rect[i];
            int32_t* f[9] = {&r.x, &r.y, &r.w, &r.h, &r.sx, &r.sy, &r.sw, &r.sh, &n.snapshotMark[i]};
            for (size_t k = 0; k < 9; ++k) io.i32(p2 + 0xa00 * k + 0x28 * s + 4 * i, *f[k]);
        }
        io.bytes(p2 + 0x5a00 + 0x80 * s, n.bgmName.data(), n.bgmName.size());
        io.bytes(p2 + 0x7a00 + 0x100 * s, n.seNames.data(), n.seNames.size());
        if (sh) io.bytes(p2 + 0xba00 + 2 * s, n.seLoop.data(), n.seLoop.size());
        io.raw(p2 + line + 0x100 * s, n.currentLine, 0x100);  // the 0x100 bytes (ChoiceSnapshot)
        io.raw(p2 + line + 0x4000 + 0x80 * s, n.speakerName, 0x80);
        io.u8(p2 + line + 0x6000 + s, n.byteB8);
    }
}

// --- Printemps (FUN_100176e0 / FUN_10017ed0; save-format.md 4.3) ----------------------------------------------
// 0x100-byte name buffers, no snapshot stack and no tweens; the notebook, search and op 62 tables and the op b0 /
// b1 sprites instead.

template <class IO>
void printempsBeforeName(IO& io, Game& g) {
    Interpreter& in = g.interp();
    SceneState& sc = g.scene;
    TextState& t = g.text;
    SoundState& so = g.sound;
    // The script name S+0x323d8 (0x80), the background S+0x318d8 and the extra name S+0x32458 (0x100 each;
    // 10017724..1001777d), the slot names S+0x319d8 (10017785..100177b2): the buffers' bytes.
    io.raw(0xc05, sc.scriptName, 0x80);
    io.raw(0x5, sc.background, 0x100);
    io.raw(0xb05, sc.extraName, 0x100);
    for (size_t i = 0; i < 10; ++i) io.raw(0x105 + 0x100 * i, sc.slotName[i], 0x100);
    backlogBlock(io, t, 0x14d4);  // S+0x18d4 (100177ba..10017810)
    for (uint32_t i = 0; i < 256; ++i) io.i32(0xe08 + 4 * i, g.var(i));  // S+0x32558 (10017818..1001782d)
    // Op 13's placement as words I+0x1f16 / +0x1f2a and bytes I+0x1f3e, the rectangles S+0x15e0, the op b0 / b1
    // sprites S+0x1748..0x1875 (10017835..1001795d).
    for (size_t i = 0; i < 10; ++i) {
        io.word(0x120a + 2 * i, sc.slotX[i]);
        io.word(0x121e + 2 * i, sc.slotY[i]);
        io.u8(0x1232 + i, sc.slotScale[i]);
    }
    rectBlock(io, sc, 0x123c);
    for (size_t i = 0; i < 10; ++i) {
        AnimatedSprite& a = g.anim.sprite[i];
        io.u8(0x13a4 + i, a.type);
        int16_t* f[8] = {&a.x, &a.y, &a.w, &a.h, &a.sx, &a.sy, &a.sw, &a.sh};
        for (size_t k = 0; k < 8; ++k) io.i16(0x13ae + 0x14 * k + 2 * i, *f[k]);
        // Frame time, alpha, loop and active (S+0x17f4.., 10017906..1001792f); the phase, counter and timer are not
        // saved.
        io.u32(0x1450 + 4 * i, a.frameTime);
        io.i32(0x1478 + 4 * i, a.alpha);
        io.u32(0x14a0 + 4 * i, a.loop);
        io.u8(0x14c8 + i, a.active);
    }
    io.u8(0x1208, t.windowType);  // S+0x4295c (10017990)
    io.u8(0x314d8, sc.byte1b8);   // I+0x1b8.. (1001799a..)
    io.u8(0x314d9, sc.byte1b9);
    io.u8(0x314da, sc.pair[0]);
    io.u8(0x314db, sc.pair[1]);
    io.u8(0x314dc, sc.pairPending[0]);
    io.u8(0x314dd, sc.pairPending[1]);
    io.u8(0x314de, sc.colourKind);  // I+0x1c1
    io.u8(0x314df, in.byteB8);      // I+0x1be
    io.u8(0x3291e, t.windowVisible);  // I+0x1c9 (10017a09..)
    io.u8(0x3291f, t.plainBg);        // I+0x1cb
    io.u8(0x32920, t.windowVisiblePending);  // I+0x1ca
    io.u8(0x32921, t.plainBgPending);  // I+0x1cc
    io.u8(0x32922, in.byte59);         // I+0x1bf
    io.u8(0x317e1, g.misc.notebook.mapFlags[0]);  // the op 5b table's entry 0, I+0x5cf (10017a42)
    io.bytes(0x314e1, so.names.data(), 0x100);          // the BGM name I+0x1cf (10017a50..)
    io.bytes(0x315e1, so.names.data() + 0x200, 0x200);  // the SE names I+0x3cf (10017a65..10017a8c)
}

template <class IO>
void printempsAfterName(IO& io, Game& g) {
    Interpreter& in = g.interp();
    TextState& t = g.text;
    ChoiceState& c = g.choice;
    NotebookState& nb = g.misc.notebook;
    SearchState& s = g.misc.search;
    PanelState& p = g.misc.panel;
    SaveData& sd = g.saveData;
    lineBytes(io, 0xc85, t);  // I+0x6f8 (10017aea..)
    io.u8(0x317e2, in.byteB7);            // I+0x812 (10017b05)
    io.u8(0x317e3, sd.byte813);           // I+0x813 (10017b1c)
    // The notebook I+0x814..0x1615 (10017b22..10017c8e): the seven people arrays, the count, the "new" flags, then
    // the proof arrays without their entry 255 (the copies run 0xff bytes, the 256th stays zero in the blob).
    std::array<uint8_t, 256>* people[7] = {&nb.name, &nb.portrait, &nb.sex, &nb.job, &nb.relation, &nb.variant, &nb.list};
    for (size_t k = 0; k < 7; ++k) io.bytes(0x317e4 + 0x100 * k, people[k]->data(), 0x100);
    io.u8(0x31ee4, nb.count);
    io.bytes(0x31ee5, nb.isNew.data(), 0x100);
    io.bytes(0x31fe5, nb.proofVariant.data(), 0xff);
    io.bytes(0x320e5, nb.proofList.data(), 0xff);
    io.u8(0x321e5, nb.proofCount);
    io.bytes(0x321e6, nb.proof2.data(), 0xff);
    io.bytes(0x322e6, nb.acquisition.data(), 0xff);
    io.bytes(0x323e6, nb.category.data(), 0xff);
    io.bytes(0x324e6, nb.proofNew.data(), 0xff);
    io.bytes(0x325e6, nb.diary.data(), 0xc9);  // op b9's D[100], T[100] and the counter, I+0x1618..0x16e0
    io.bytes(0x326af, nb.mapFlags.data() + 1, 20);  // op 5b's entries 1..20, I+0x5d0..0x5e3 (10017cc3..)
    io.u8(0x326c3, nb.correlation);   // I+0x1616 (10017d13)
    io.u8(0x326c4, nb.relationship);  // I+0x1617
    // The search block (I+0x195c..0x1983; sh +0x1788..): hover, +0x1974, sub-state, active, +0x1978, the two
    // dwords, then the number, selection, +0x195e and the 20 flags. The cursor byte +0x1976 is not saved.
    io.u8(0x326c5, s.hover);
    io.u8(0x326c6, s.byte17a0);
    io.u8(0x326c7, s.sub);
    io.u8(0x326c8, s.active);
    io.u8(0x326c9, s.byte17a4);
    io.i32(0x326cc, s.dword17a8);
    io.i32(0x326d0, s.dword17ac);
    io.u8(0x326d4, s.number);
    io.u8(0x326d5, s.selected);
    io.u8(0x326d6, s.byte178a);
    io.bytes(0x326d7, s.flags.data(), s.flags.size());
    // The op 62 block (I+0x19cc..0x19f0; 10017d83..10017e46): SaveData keeps the bytes no op writes.
    io.u8(0x326eb, sd.panel19cc);
    io.i32(0x326ec, p.dword17fc);
    io.i32(0x326f0, p.dword1800);
    io.u8(0x326f4, p.count);
    io.u8(0x326f5, p.value);
    io.u8(0x326f6, p.byte1806);
    io.bytes(0x326f7, p.results.data(), p.results.size());
    io.bytes(0x326fc, sd.panel19e0.data(), sd.panel19e0.size());
    io.u8(0x326ff, p.byte181b);
    io.u8(0x32700, sd.panel19f0);
    io.i32(0x32704, t.pageLines);  // I+0x7fc (10017e4c)
    io.u8(0x32708, c.subState);    // I+0x1d00
    io.u8(0x32709, c.shown);       // I+0x1d01
    io.u8(0x3291c, c.id);          // I+0x1d02
    io.u8(0x3291d, c.count);       // I+0x1f14
    for (size_t i = 0; i < 4; ++i) {  // I+0x1d03.., I+0x1f04.. (10017e95..)
        io.raw(0x3270a + 0x80 * i, c.options[i].text, 0x80);
        io.u32(0x3290c + 4 * i, c.options[i].target);
    }
}

// Where each game keeps its fields in the blob that the code outside the field lists uses.
struct Places {
    size_t name;      // the speaker name (sh / se / sa B+0x785, sp B+0xd85)
    size_t script;    // the script name the loads read (B+0x605, sp B+0xc05)
    size_t backlog;   // the backlog block (B+0x1164, sp B+0x14d4)
    size_t voice;     // the voice name in SoundState::names (I+0x277, sp I+0x2cf)
    size_t voiceLen;  // its buffer (0x80, sp 0x100)
};

Places placesOf(Volume v) {
    if (v == Volume::Printemps) return {0xd85, 0xc05, 0x14d4, 0x100, 0x100};
    return {0x785, 0x605, 0x1164, 0x80, 0x80};
}

// The writers' copy of the speaker name (sh 1001a560..1001a5b2, sp 10017a94..10017ae2, se 10017090..100170d0):
// its 0x80 bytes zeroed, then, when I+0x624 (sp +0x7f8, se +0x620) is set, strlen bytes of the string with no
// bound. A name of 0x80 bytes or more runs on over the padding and into the variables, which the writer copied
// before it (save-format.md 11 quirk 1).
void writeName(Game& g, Bytes& b, size_t at) {
    std::fill_n(b.begin() + static_cast<ptrdiff_t>(at), 0x80, uint8_t{0});
    const TextState& t = g.text;
    if (!t.name) return;
    const std::string s = cstr(*t.name);
    const size_t n = s.size();
    const size_t inBlob = std::min(n, b.size() - at);
    std::memcpy(&b[at], s.data(), inBlob);
    // A name longer than the rest of the blob (over 0x30000 bytes; a name is part of one script line) runs the copy
    // on past the live blob into Script.dll's globals after it (Hiver's low header copies 0x10a49f8c.. and the
    // search mask's buffer; the others' header-copy block): stored by the shared rule (Game::writeDllByte, globals.hpp:
    // exact where Nyanroid keeps the global, else the global's class), the PC's stores. Only the live blob's bytes
    // go to the file.
    const uint32_t base = liveBlob(g.volume()) - 0x10000000u + static_cast<uint32_t>(b.size());
    for (size_t i = inBlob; i < n; ++i) {
        char what[64];
        std::snprintf(what, sizeof what, "the speaker name's byte blob + 0x%zx", at + i);
        g.writeDllByte(base + static_cast<uint32_t>(at + i - b.size()), static_cast<uint8_t>(s[i]), what,
                       "the writer's name copy");
    }
}

// The restores' share of the name and the voice (sh 1001b0be..1001b1b9, sp 10018257..1001835a, se 10017b25..,
// sa 10017f15..): the old name freed, a new one malloc'd (strlen + 1, zeroed) and copied when the blob's first
// name byte is not zero, its strlen running on past the 0x80 bytes as the writer's copy may have; then the voice.
void restoreNameAndVoice(Game& g, const Bytes& b, uint8_t saved) {
    const Volume v = g.volume();
    const Places at = placesOf(v);
    TextState& t = g.text;
    t.name.reset();
    if (b[at.name] != 0) t.name = blobString(g, b, at.name);
    // The voice name back from the last backlog line's voice (sh/se/sa only when the saved state is not 7, sh
    // 1001b14a; sp always): S+0x2182c + count * 0x100 (sp S+0x217d8), the voice column's line count - 1. With a count
    // of 0 that is the name column's line 255. When its first byte is not zero, the voice buffer is zeroed (0x80, sp
    // 0x100) and strlen bytes copied into it, without a bound: a longer string runs on into the SE names, which the
    // restore has already copied back (SoundState::names keeps them in that order), and past them.
    if (v != Volume::Printemps && saved == 7) return;
    const int64_t count = static_cast<int32_t>(readLE32(&b[at.backlog]));
    const int64_t src = static_cast<int64_t>(at.backlog) + 4 + 0x20000 + (count - 1) * 0x100;
    const int64_t end = static_cast<int64_t>(at.backlog) + 4 + 0x30000;
    // The source is S's copy of the line (S+0x2182c + count * 0x100; the backlog block, its count included, was
    // restored from these blob bytes just before, so they are the same), and the voice column ends where G's name
    // block begins (sh S+0x3192c, sp S+0x318d8, se S+0x318e4; restored too): a line with no NUL runs the strlen on
    // into the background name and the buffers after it, as on the PC (nameByte). A count past 256 reads on into G's
    // name block and past it, a count under -511 (only an edited save holds one; the game's own hold 0..256) from S's
    // fields below the backlog's count (the animated sprites, the rectangles the restore has just copied back, the
    // overlays' values, the state bytes ...), both through nameByte's view of S (exact, or its own class: B past S),
    // in 32 bits as the PC's address arithmetic wraps.
    auto sourceByte = [&](int64_t k) -> uint8_t {
        if (k >= static_cast<int64_t>(at.backlog) && k < end) return b[static_cast<size_t>(k)];
        return nameByte(g, static_cast<uint32_t>(static_cast<uint64_t>(k - end)));
    };
    if (sourceByte(src) == 0) return;
    std::string name;
    for (int64_t k = src; sourceByte(k) != 0; ++k) name += static_cast<char>(sourceByte(k));
    // The destination: memset(voice, 0, 0x80; sp 0x100), then memcpy of the strlen with no bound. The voice name
    // (I+0x277, sp I+0x2cf) is followed by the SE names (and Hiver's loop flags), which end at I+0x3f9 (se / sa
    // I+0x3f7, sp I+0x5cf), where op 5b's map flags begin (256 bytes; Hiver's last is I+0x4f8, op 3a's byte), then
    // the interpreter's next fields. No save the game writes gets past the voice buffer (its voice names are short);
    // a longer name runs on over those, as on the PC, through the byte view (interp_bytes.hpp): every byte placed
    // first, then all stored; the first byte it cannot place is thrown with its class (B: op 35's start time, the
    // speaker name's pointer, the heap past the block). The bytes over the current line and the page's line count
    // (sh / sa I+0x524..0x623 / 0x628, se 0x520.. / 0x624, sp 0x6f8.. / 0x7fc) are left out: the restore copies the blob's
    // over them right after (sh 1001b1bb..1001b1d9 / 1001b1e0; newerAfterName / printempsAfterName), before any read.
    SoundState& so = g.sound;
    std::fill_n(so.names.begin() + static_cast<ptrdiff_t>(at.voice), at.voiceLen, uint8_t{0});
    const uint32_t base = (v == Volume::Printemps ? 0x1cfu : 0x1f7u) + static_cast<uint32_t>(at.voice);
    const uint32_t line = v == Volume::Printemps ? 0x6f8u : v == Volume::Ete ? 0x520u : 0x524u;
    std::vector<std::pair<uint32_t, uint8_t>> bytes;
    bytes.reserve(name.size());
    for (size_t k = 0; k < name.size(); ++k) {
        const uint32_t to = base + static_cast<uint32_t>(k);
        if ((to >= line && to < line + 0x100) || (to >= line + 0x104 && to < line + 0x108)) continue;
        bytes.emplace_back(to, static_cast<uint8_t>(name[k]));
    }
    storeInterpBytes(g, bytes, "the load's voice name copy");
}

// The blob's size check, as each caller makes it. C (Nyanroid's check): the blobs the readers and the writer make
// always have this game's size; only a caller handing in another fails it.
bool rightSize(Game& g, const Bytes& blob) {
    if (blob.size() == saveBlobSize(g.volume())) return true;
    g.diagnostics().errors.push_back(g.where() + ": a save blob of " + std::to_string(blob.size()) + " bytes (this game's is " +
                                     std::to_string(saveBlobSize(g.volume())) + ")");
    return false;
}

// --- The thumbnail as GDI+ decodes it (LoadImageLayerFromStream, H:0x10005f30: the whole file to GDI+) -----------

// Bits `mask` of `v` as 0..255.
uint8_t channel(uint32_t v, uint32_t mask) {
    if (!mask) return 0;
    int shift = 0;
    while (!((mask >> shift) & 1)) ++shift;
    uint32_t bits = mask >> shift;
    const uint32_t x = (v & mask) >> shift;
    if (bits == 0xff) return static_cast<uint8_t>(x);
    return static_cast<uint8_t>((static_cast<uint64_t>(x) * 255 + bits / 2) / bits);
}

// A BMP as GDI+ loads it. inferred (save-format.md 3.6): a 32-bpp BI_RGB file becomes PixelFormat32bppRGB, so its
// fourth bytes are ignored and the picture is opaque; so are 1..24-bit files and bit fields without an alpha mask.
// Bit fields with an alpha mask (a V4 / V5 header) keep their alpha. Null when GDI+ would not load it.
std::shared_ptr<const PixelImage> decodeBmp(const Bytes& d) {
    if (d.size() < 26) return nullptr;
    const uint32_t offBits = readLE32(&d[10]);
    const uint32_t hdr = readLE32(&d[14]);
    int32_t width = 0, rawHeight = 0;
    uint16_t bits = 0;
    uint32_t compression = 0, colours = 0;
    size_t paletteAt = 14 + hdr;
    size_t paletteEntry = 4;
    uint32_t masks[4] = {0, 0, 0, 0};  // r, g, b, a
    if (hdr == 12) {  // BITMAPCOREHEADER
        width = readLE16(&d[18]);
        rawHeight = readLE16(&d[20]);
        bits = readLE16(&d[24]);
        paletteEntry = 3;
    } else if (hdr >= 40 && d.size() >= 14 + size_t{hdr}) {
        width = static_cast<int32_t>(readLE32(&d[18]));
        rawHeight = static_cast<int32_t>(readLE32(&d[22]));
        bits = readLE16(&d[28]);
        compression = readLE32(&d[30]);
        colours = readLE32(&d[46]);
        if (compression == 3 || compression == 6) {
            // BI_BITFIELDS: the masks in the header (V2 and later) or the three dwords after a 40-byte one;
            // BI_ALPHABITFIELDS adds the alpha mask.
            const size_t m = hdr >= 52 ? 54 : 14 + size_t{hdr};
            const size_t count = hdr >= 56 || compression == 6 ? 4 : 3;
            if (d.size() < m + 4 * count) return nullptr;
            for (size_t k = 0; k < count; ++k) masks[k] = readLE32(&d[m + 4 * k]);
            if (hdr == 40) paletteAt += 4 * count;
        }
    } else {
        return nullptr;
    }
    const bool bottomUp = rawHeight > 0;
    const int64_t height = bottomUp ? rawHeight : -static_cast<int64_t>(rawHeight);
    if (width <= 0 || height <= 0 || width > 0x4000 || height > 0x4000) return nullptr;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32) return nullptr;
    const bool rle = compression == 1 || compression == 2;
    if (rle ? (compression == 1 ? bits != 8 : bits != 4) || !bottomUp
            : !(compression == 0 || ((compression == 3 || compression == 6) && (bits == 16 || bits == 32)))) {
        return nullptr;
    }
    // The colour table for 1..8 bits.
    std::vector<uint32_t> palette;
    if (bits <= 8) {
        const size_t n = colours ? std::min<size_t>(colours, size_t{1} << bits) : size_t{1} << bits;
        if (paletteAt + n * paletteEntry > d.size()) return nullptr;
        for (size_t k = 0; k < n; ++k) {
            const uint8_t* q = &d[paletteAt + k * paletteEntry];
            palette.push_back(0xff000000u | uint32_t{q[2]} << 16 | uint32_t{q[1]} << 8 | q[0]);
        }
    }
    if (compression == 0 && bits == 16) masks[0] = 0x7c00, masks[1] = 0x3e0, masks[2] = 0x1f;
    const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    auto img = std::make_shared<PixelImage>();
    img->width = width;
    img->height = static_cast<int>(height);
    img->argb.assign(w * h, 0xff000000u);
    const size_t at = offBits;
    if (at > d.size()) return nullptr;
    auto put = [&](size_t x, size_t yFile, uint32_t argb) {
        if (x >= w || yFile >= h) return;
        const size_t y = bottomUp ? h - 1 - yFile : yFile;
        img->argb[y * w + x] = argb;
    };
    auto pal = [&](size_t i) { return i < palette.size() ? palette[i] : 0xff000000u; };
    if (rle) {
        // BI_RLE8 / BI_RLE4: runs and escapes (0 end of line, 1 end of picture, 2 delta, n >= 3 absolute).
        size_t p = at, x = 0, y = 0;
        while (p + 1 < d.size()) {
            const uint8_t n = d[p], c = d[p + 1];
            p += 2;
            if (n) {
                for (size_t k = 0; k < n; ++k, ++x)
                    put(x, y, pal(bits == 8 ? c : (k & 1 ? c & 0xf : c >> 4)));
            } else if (c == 0) {
                x = 0, ++y;
            } else if (c == 1) {
                break;
            } else if (c == 2) {
                if (p + 1 >= d.size()) break;
                x += d[p], y += d[p + 1];
                p += 2;
            } else {
                const size_t bytes = bits == 8 ? c : (c + 1u) / 2;
                for (size_t k = 0; k < c && p + (bits == 8 ? k : k / 2) < d.size(); ++k, ++x) {
                    const uint8_t v = d[p + (bits == 8 ? k : k / 2)];
                    put(x, y, pal(bits == 8 ? v : (k & 1 ? v & 0xf : v >> 4)));
                }
                p += (bytes + 1) & ~size_t{1};  // word aligned
            }
        }
        return img;
    }
    const size_t stride = (w * bits / 8 + (w * bits % 8 ? 1 : 0) + 3) & ~size_t{3};
    if (stride * h > d.size() - at) return nullptr;
    const bool alpha = masks[3] != 0 && bits == 32;
    for (size_t yf = 0; yf < h; ++yf) {
        const uint8_t* row = &d[at + stride * yf];
        for (size_t x = 0; x < w; ++x) {
            uint32_t v = 0;
            switch (bits) {
            case 1: put(x, yf, pal((row[x / 8] >> (7 - x % 8)) & 1)); continue;
            case 4: put(x, yf, pal(x & 1 ? row[x / 2] & 0xf : row[x / 2] >> 4)); continue;
            case 8: put(x, yf, pal(row[x])); continue;
            case 16: v = readLE16(&row[2 * x]); break;
            case 24: put(x, yf, 0xff000000u | uint32_t{row[3 * x + 2]} << 16 | uint32_t{row[3 * x + 1]} << 8 | row[3 * x]); continue;
            default: v = readLE32(&row[4 * x]); break;
            }
            if (bits == 32 && compression == 0) {
                put(x, yf, 0xff000000u | (v & 0xffffff));  // PixelFormat32bppRGB: the fourth byte is not read
                continue;
            }
            const uint32_t a = alpha ? channel(v, masks[3]) : 0xff;
            put(x, yf, a << 24 | uint32_t{channel(v, masks[0])} << 16 | uint32_t{channel(v, masks[1])} << 8 |
                           channel(v, masks[2]));
        }
    }
    return img;
}

// What GDI+ makes of the whole file: a BMP (every PC save), else a PNG or JPEG (GDI+ reads those too; Nyanroid's
// stb_image has only these two of GDI+'s other formats). Null when it does not decode: the slot then keeps the
// empty layer the reader made before the load.
std::shared_ptr<const PixelImage> decodeThumbnail(const Bytes& file) {
    if (file.size() >= 2 && file[0] == 'B' && file[1] == 'M') return decodeBmp(file);
    if (file.size() > 0x7fffffff) return nullptr;
    int w = 0, h = 0, n = 0;
    uint8_t* px = stbi_load_from_memory(file.data(), static_cast<int>(file.size()), &w, &h, &n, 4);
    if (!px) return nullptr;
    auto img = std::make_shared<PixelImage>();
    img->width = w;
    img->height = h;
    img->argb.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (size_t i = 0; i < img->argb.size(); ++i) {
        const uint8_t* q = px + 4 * i;
        img->argb[i] = uint32_t{q[3]} << 24 | uint32_t{q[0]} << 16 | uint32_t{q[1]} << 8 | q[2];
    }
    stbi_image_free(px);
    return img;
}

// The read both the slot readers and the load actions make (sh FUN_1000e3d0 1000e492..1000e55b, FUN_1000d820
// 1000dcec..1000dd61, FUN_10030dc0 10030e0a..10030e8d): OpenStream mode 1; Size (H:10013650, which leaves the
// position at 0) must be above 6 (JBE); Read 2 (the "BM", not compared), Read 4 (bfSize); Size must be at least
// bfSize + the blob size, an unsigned 32-bit sum (JC). Then Seek(bfSize, 0) and Read the blob: `copy` gets the
// bytes there are (all of them, unless the sum wrapped and the Seek went past the end).
struct FileRead {
    bool opened = false;
    bool valid = false;
    Bytes file;
};

// The checks on a file's bytes (`r.file`, opened).
void checkFile(Game& g, FileRead& r);

FileRead readFile(Game& g, int index) {
    FileRead r;
    std::optional<Bytes> data = g.saveStore().read(saveFileName(index));
    if (!data) return r;  // OpenStream returned NULL
    r.opened = true;
    r.file = std::move(*data);
    checkFile(g, r);
    return r;
}

void checkFile(Game& g, FileRead& r) {
    const uint32_t size = static_cast<uint32_t>(r.file.size());
    if (size <= 6) return;  // the stream stays open on the PC (save-format.md 11 quirk 2)
    const uint32_t bfSize = readLE32(&r.file[2]);
    if (size < bfSize + static_cast<uint32_t>(saveBlobSize(g.volume()))) return;  // likewise
    r.valid = true;
}

void copyBlob(const Bytes& file, Bytes& blob) {
    const uint32_t bfSize = readLE32(&file[2]);
    if (bfSize >= file.size()) return;  // Read gets nothing
    const size_t n = std::min(blob.size(), file.size() - bfSize);
    std::memcpy(blob.data(), &file[bfSize], n);
}

// The redraw for the saved state after the load screen's restore (sh FUN_1000d820 1000dd98..1000ddeb, sp FUN_1000cc70
// 1000ce62..1000ce8e, se FUN_1000cf80 1000d166.., sa FUN_1000d1b0 1000d396..; save-format.md 6.2 step 3).
void screenRedraw(Game& g, uint8_t saved) {
    const Volume v = g.volume();
    TextState& t = g.text;
    if (saved == states::Text) {
        if (v == Volume::Printemps) {
            // sp tests the window type for zero only (1000ce71): any other type is a page.
            if (t.windowType != 0) t.redrawPage(g);  // FUN_1002a180
            else t.redrawLine(g);                    // FUN_1002a650
        } else if (t.windowType == 1) {
            t.redrawPage(g);  // sh FUN_1002f250 (1000ddb1), se FUN_1002a560, sa FUN_1002acf0
        } else if (t.windowType == 0) {
            t.redrawLine(g);  // sh FUN_1002f720 (1000ddbc), se FUN_1002aa30, sa FUN_1002b1c0
        }
        // Window type 2: no redraw (sh 1000ddba jumps past the other tests).
        return;
    }
    if (saved == states::ClickWait && v == Volume::Hiver) t.resumeClickWait(g);  // FUN_1002eeb0 (1000ddca)
    if (saved == states::Choice) g.choice.restoreMenu(g);                        // FUN_1002e950 (1000dddd)
    if (saved == stateFor(Volume::Hiver, StateKind::Search) && v == Volume::Hiver) {
        g.misc.restoreSearch(g);  // FUN_1002ed00 (1000ddeb)
    }
}

void warnOnce(Game& g, const std::string& w) {
    auto& ws = g.diagnostics().warnings;
    if (std::find(ws.begin(), ws.end(), w) == ws.end()) ws.push_back(w);
}

}  // namespace

size_t saveBlobSize(Volume volume) {
    // save-format.md 3.2: sh 0x76c44, se / sa 0x76bac, sp 0x32930.
    switch (volume) {
    case Volume::Printemps: return 0x32930;
    case Volume::Ete:
    case Volume::Automne: return 0x76bac;
    case Volume::Hiver: break;
    }
    return 0x76c44;
}

std::string saveFileName(int index) {
    // swprintf(L"save/savedata%02d.dat", index) (sh 10018caf, 1000dcc3..1000dce0; sp 1001626f..1001628c).
    char b[32];
    std::snprintf(b, sizeof b, "save/savedata%02d.dat", index);
    return b;
}

Bytes serializeState(Game& game) {
    // The blob writer (sh FUN_1001a120, se FUN_10016c60, sa FUN_10017050, sp FUN_100176e0) into the live blob:
    // memset(blob, 0, size) (sh 1001a133, sp 100176f2), the resume offset I+0x21ec - I+0x21e4 (sh 1001a144; sp I+0x2000
    // - I+0x1ff8, 1001770f) and the return state S+0x419 (sp S+0x3c6, se S+0x3d1), then the fields in the writer's
    // order: those before the speaker name, the name, the rest. The date words at the end stay zero (the caller
    // stamps them).
    const Volume v = game.volume();
    Bytes& b = game.saveData.liveBlob;
    b.assign(saveBlobSize(v), 0);
    Out out{game, b};
    out.u32(0, game.interp().resume);
    out.u8(4, game.returnState());
    const Places at = placesOf(v);
    if (v == Volume::Printemps) {
        printempsBeforeName(out, game);
        writeName(game, b, at.name);
        printempsAfterName(out, game);
    } else {
        newerBeforeName(out, game);
        writeName(game, b, at.name);
        newerAfterName(out, game);
    }
    return b;
}

void stampSaveDate(Game& game, Bytes& blob) {
    // GetLocalTime into the blob's last 12 bytes as wYear, wMonth, wDay, wHour, wMinute, wSecond (sh 10018c3b..
    // 10018c94 into 0x10a49f80.., the quick save 10030c62..10030cb5; sp +0x32924 from 1001620c; se / sa
    // +0x76ba0). The DLL stamps its live blob, which is what it then writes: so does this, besides `blob`.
    const SaveDate d = game.localTime();
    auto stamp = [&](Bytes& b) {
        if (b.size() != saveBlobSize(game.volume())) return;
        uint8_t* p = &b[b.size() - 0xc];
        const uint16_t w[6] = {d.year, d.month, d.day, d.hour, d.minute, d.second};
        for (size_t k = 0; k < 6; ++k) put16(p + 2 * k, w[k]);
    };
    if (!rightSize(game, blob)) return;
    stamp(blob);
    if (&blob != &game.saveData.liveBlob) stamp(game.saveData.liveBlob);
}

SaveDate saveDateOf(Volume volume, const Bytes& blob) {
    // The six words the date draws read (sh FUN_100198a0 / FUN_1000e890 from the slot caches' +0x76c38, sp +0x32924,
    // se / sa +0x76ba0).
    SaveDate d;
    const size_t size = saveBlobSize(volume);
    if (blob.size() != size) return d;
    const uint8_t* p = &blob[size - 0xc];
    d.year = readLE16(p);
    d.month = readLE16(p + 2);
    d.day = readLE16(p + 4);
    d.hour = readLE16(p + 6);
    d.minute = readLE16(p + 8);
    d.second = readLE16(p + 10);
    return d;
}

namespace {

// OpenStream(name, 2) (sh 10018cc7, quick save 10030ce4), SaveImageLayerToStream(layer, stream) (H:0x10006120; sh
// 10018cde, 10030cf7), Write(blob, size) (10018ce7.., 10030d0b), CloseStream. SaveImageLayerToStream returns at once
// for a NULL layer (H:0x10006150): the file is the blob alone (`layer` null here). Else the headers: "BM", bfSize =
// 0x36 + w * h * 4, reserved 0, bfOffBits 0x36; biSize 0x28, the layer's +0x34 / +0x38 (its image size) as width and
// height (positive: bottom-up), biPlanes 1, biBitCount 0x20, the rest 0 (BI_RGB). Then file row y from layer row
// h - y - 1, each texel's B, G, R, A bytes with its own alpha (`layer`: its w x h texels, top row first).
Bytes layerSaveFileBytes(const PixelImage* layer, const Bytes& blob) {
    Bytes f;
    if (layer) {
        const uint32_t w = static_cast<uint32_t>(layer->width), h = static_cast<uint32_t>(layer->height);
        const uint32_t bfSize = kBmpHeaders + w * h * 4;  // 0xb1b6 for the thumbnail
        f.assign(bfSize, 0);
        f[0] = 'B';
        f[1] = 'M';
        writeLE32(&f[2], bfSize);
        writeLE32(&f[10], kBmpHeaders);
        writeLE32(&f[14], 0x28);
        writeLE32(&f[18], w);
        writeLE32(&f[22], h);
        put16(&f[26], 1);
        put16(&f[28], 0x20);
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* row = &f[kBmpHeaders + (h - 1 - y) * w * 4];
            for (uint32_t x = 0; x < w; ++x)
                writeLE32(row + 4 * x, layer->argb[static_cast<size_t>(y) * w + x]);  // 0xAARRGGBB: B, G, R, A
        }
    }
    f.insert(f.end(), blob.begin(), blob.end());
    return f;
}

bool writeLayerSaveFile(Game& game, int index, const PixelImage* layer, const Bytes& blob) {
    const Bytes f = layerSaveFileBytes(layer, blob);
    // A stream that does not open skips both writes and the caller goes on (sh 10018cd4, 10030ced).
    if (game.saveStore().write(saveFileName(index), f)) return true;
    warnOnce(game, saveFileName(index) + " could not be written");
    return false;
}

// The thumbnail layer (0x8e x 0x50, filled with 0) with the thumbnail drawn into it at its top left (null: the layer
// as it was, zero), as writeLayerSaveFile then writes it.
PixelImage thumbnailLayer(const std::shared_ptr<const PixelImage>& thumbnail) {
    PixelImage layer;
    layer.width = kThumbW;
    layer.height = kThumbH;
    layer.argb.assign(static_cast<size_t>(kThumbW) * kThumbH, 0);
    if (thumbnail) {
        const PixelImage& img = *thumbnail;
        for (int y = 0; y < kThumbH && y < img.height; ++y) {
            for (int x = 0; x < kThumbW && x < img.width; ++x) {
                const size_t i = static_cast<size_t>(y) * static_cast<size_t>(img.width) + static_cast<size_t>(x);
                if (i >= img.argb.size()) break;
                layer.argb[static_cast<size_t>(y) * kThumbW + static_cast<size_t>(x)] = img.argb[i];
            }
        }
    }
    return layer;
}

}  // namespace

bool writeSaveFile(Game& game, int index, const std::shared_ptr<const PixelImage>& thumbnail, const Bytes& blob) {
    const PixelImage layer = thumbnailLayer(thumbnail);
    return writeLayerSaveFile(game, index, &layer, blob);
}

Bytes saveFileBytes(const std::shared_ptr<const PixelImage>& thumbnail, const Bytes& blob) {
    const PixelImage layer = thumbnailLayer(thumbnail);
    return layerSaveFileBytes(&layer, blob);
}

std::optional<Bytes> saveFileBlob(Game& game, const Bytes& file) {
    FileRead r;
    r.opened = true;
    r.file = file;
    checkFile(game, r);
    if (!r.valid) return std::nullopt;
    Bytes blob(saveBlobSize(game.volume()), 0);
    copyBlob(r.file, blob);
    return blob;
}

SaveSlot readSaveSlot(Game& game, int index) {
    // The slot readers (load screen sh FUN_1000e3d0, save screen FUN_100194a0; sp FUN_1000d640 / FUN_100169e0, se
    // FUN_1000d9e0 / FUN_10015f60, sa FUN_1000dc10 / FUN_10016350): the slot's cache zeroed (1000e418), the file
    // read as readFile says, then LoadImageLayerFromStream (the whole file to GDI+, save-format.md 3.6), Seek(bfSize)
    // and the blob into the cache (1000e538..1000e55b).
    SaveSlot slot;
    slot.blob.assign(saveBlobSize(game.volume()), 0);
    FileRead r = readFile(game, index);
    slot.opened = r.opened;
    if (!r.valid) return slot;
    slot.valid = true;
    slot.thumbnail = decodeThumbnail(r.file);
    copyBlob(r.file, slot.blob);
    return slot;
}

bool saveFileExists(Game& game, int index) {
    // sh FUN_10030fb0 (sp FUN_1002b9a0, se FUN_1002bd90, sa FUN_1002bf20): OpenStream(name, 1) not NULL (10030ffe),
    // closed either way; no size check.
    return game.exists(saveFileName(index));
}

std::optional<Bytes> readSaveBlob(Game& game, int index) {
    // The load screen's action (sh 1000dcd4..1000dd67) and the quick load (10030dd8..10030e93): the read as the slot
    // readers make it, into the live blob. Nothing restored when the file is missing or short (nullopt).
    FileRead r = readFile(game, index);
    if (!r.valid) return std::nullopt;
    Bytes& live = game.saveData.liveBlob;
    live.resize(saveBlobSize(game.volume()), 0);
    copyBlob(r.file, live);
    return live;
}

uint8_t restoreSave(Game& game, const Bytes& blob, LoadPath path) {
    // sh 1000dd72..1000dd93 (the load screen) / 10030e9c..10030ec1 (the quick load): the overlay slots 0..9 cleared
    // (FUN_1000bcc0 x 10; sp FUN_1000b370, se FUN_1000b650, sa FUN_1000b820), the interpreter reset (FUN_1001d470; sp
    // FUN_10019db0, se FUN_10019d60, sa FUN_1001a160), the restore (FUN_1001ac80; sp FUN_10017ed0, se FUN_10017700,
    // sa FUN_10017af0) and the scene rebuild (FUN_1002ddc0; sp FUN_10028f80, se FUN_10029320, sa FUN_10029ab0).
    if (!rightSize(game, blob)) return 0;
    for (size_t i = 0; i < 10; ++i) game.clearOverlay(i);
    // Printemps' load screen also calls FUN_1000b540 here (1000ce41; not its quick load; also called at 1000a311):
    // with config + 0x155 set it frees the objects 0x104a7154 / 0x104a7158 (1000b54b..1000b575; nothing in Printemps'
    // code sets those two globals, only a store of the script's can: printempsFreeObjects), then, whatever config +
    // 0x155 holds, zeroes S+0..0x3bf (1000b57b..1000b593), destroys the layer S+0x3c0 (1000b595..1000b5a9) and zeroes
    // the byte S+0x3c4 (1000b5af): S's memory there (clearPrintempsTables; only a script's store puts a value in them).
    if (path == LoadPath::Screen) {
        printempsFreeObjects(game);
        if (game.volume() == Volume::Printemps) clearPrintempsTables(game);
    }
    game.resetInterpreter();
    const uint8_t saved = blob[4];
    In in{game, blob};
    // The restore copies back the fields the writer saved, in the same order, except B+0 and B+4 (its callers read
    // those), with the name and the voice between the two halves.
    if (game.volume() == Volume::Printemps) {
        printempsBeforeName(in, game);
        restoreNameAndVoice(game, blob, saved);
        printempsAfterName(in, game);
        // The restore's own stores: I+0x813 and the op 62 bytes come from the blob above (SaveData).
    } else {
        newerBeforeName(in, game);
        restoreNameAndVoice(game, blob, saved);
        newerAfterName(in, game);
        // Every one of the 64 snapshot slots now holds the blob's bytes (the DLL does not know which were taken).
        // Their backlogs (S+0x75ff4..0xc760f3) are not in the blob and stay as they were (save-format.md 6.7).
        for (ChoiceSnapshot& s : game.choice.snapshots) s.taken = true;
    }
    // The scene rebuild: the BGM and SEs from their names, the background (sh: a colour kind 2 comes back white,
    // the others always black, save-format.md 6.6), the sprites, the extra picture, the window layers.
    game.scene.rebuild(game);
    if (path == LoadPath::Screen) screenRedraw(game, saved);
    return saved;
}

void enterSavedScript(Game& game, const Bytes& blob, LoadPath path) {
    // The script named in the blob (sh/se/sa B+0x605, sp B+0xc05) through the loader (sh FUN_1001d660 with EDX =
    // the blob's name, 1000ef7f / 10030ec6; it copies the name with no bound), then pc = resume = base + dword B+0
    // (1000ef8f..1000efa8 / 10030ed2..10030ee5).
    if (!rightSize(game, blob)) return;
    const Volume v = game.volume();
    const Places at = placesOf(v);
    game.loadScript(blobString(game, blob, at.script));
    Interpreter& in = game.interp();
    in.pc = in.resume = readLE32(&blob[0]);
    const uint8_t saved = blob[4];
    TextState& t = game.text;
    const uint8_t search = stateFor(v, StateKind::Search);
    if (path == LoadPath::Screen) {
        // The state from B+4 (sh FUN_1000ef00 1000efb3..1000f032, sp FUN_1000e0d0 1000e182..1000e1f2, se FUN_1000e470
        // 1000e52c..1000e5ac, sa FUN_1000e6a0 1000e75c..1000e7d5; vm.md 4.4): the search state (sh 0x25, others 0x24),
        // 7, op 63's state (sh 0x27, others 0x26) and 6 are kept; 3 is kept in sp, and in the others only for window
        // type 0 or 1; Hiver keeps 0x12 (`SETNZ; DEC; AND 0x10; ADD 2`, 1000f029); anything else becomes 2.
        if (saved == search || saved == states::Choice || saved == stateFor(v, StateKind::Op63) || saved == states::Halt) {
            game.setState(saved);
        } else if (saved == states::Text) {
            if (v == Volume::Printemps || t.windowType == 0 || t.windowType == 1) {
                game.setState(states::Text);
            } else {
                // Window type 2 (sh 1000f01b, se 1000e599, sa likewise): no state is stored. The load screen's
                // sub-state runs again the next frame and loads the script again, every frame (save-format.md 6.3;
                // inferred: a hang). Only a save taken in state 3 with no window reaches it, which no script makes.
                warnOnce(game, "a save of state 3 with window type 2 loads its script again every frame (the DLL "
                               "stores no state)");
            }
        } else if (saved == states::ClickWait && v == Volume::Hiver) {
            game.setState(states::ClickWait);
        } else {
            game.setState(states::Run);
        }
        return;
    }
    // The quick load (sh 10030eeb..10030f81, sp 1002b91c..1002b979, se 1002bce0.., sa 1002be70..; save-format.md
    // 6.4): the saved state's redraw, then the return state S+0x419, which state 0x1c copies into the state.
    if (saved == states::Text) {
        if (v == Volume::Printemps) {
            if (t.windowType != 0) t.redrawPage(game);  // FUN_1002a180 (1002b934)
            else t.redrawLine(game);                    // FUN_1002a650 (1002b948)
            game.setReturnState(states::Text);
        } else if (t.windowType == 1) {
            t.redrawPage(game);  // sh FUN_1002f250 (10030f04)
            game.setReturnState(states::Text);
        } else if (t.windowType == 0) {
            t.redrawLine(game);  // sh FUN_1002f720 (10030f1c)
            game.setReturnState(states::Text);
        }
        // Any other window type: the return state is not written (sh 10030f1a), so state 0x1c returns to the state
        // window button 9 left there.
        return;
    }
    if (saved == states::ClickWait && v == Volume::Hiver) {
        t.resumeClickWait(game);  // FUN_1002eeb0 (10030f33)
        game.setReturnState(states::ClickWait);
    } else if (saved == states::Choice) {
        game.choice.restoreMenu(game);  // sh FUN_1002e950 (10030f50), sp FUN_10029a70 (1002b95f)
        game.setReturnState(states::Choice);
    } else if (saved == search && v == Volume::Hiver) {
        game.misc.restoreSearch(game);  // FUN_1002ed00 (10030f68)
        game.setReturnState(search);
    } else {
        // Everything else, 6 and op 63's state included, comes back as 2 (sh 10030f81, sp 1002b979).
        game.setReturnState(states::Run);
    }
}

namespace {

// The capture drawn into a layer of the quick save's slot (the DrawLayerXYWHAlpha of quickSave's step 2): the
// layer-to-layer branch of D3D9Layer's Draw (L:FUN_10001540), GDI's AlphaBlend into the destination's (0, 0, 0x8e,
// 0x50) with SourceConstantAlpha 0xff and AC_SRC_ALPHA over a source of alpha 0xff (the renderer's Game::thumbnail
// contract), so every destination texel there becomes the capture's, alpha 0xff, whatever it held; GDI clips the
// rectangle to the destination's surface (inferred: GDI's clipping to the DC's bitmap). No capture (no renderer):
// the layer keeps its texels.
void drawCapture(PixelImage& layer, const std::shared_ptr<const PixelImage>& capture) {
    if (!capture) return;
    const PixelImage& c = *capture;
    for (int y = 0; y < layer.height && y < kThumbH && y < c.height; ++y) {
        for (int x = 0; x < layer.width && x < kThumbW && x < c.width; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(c.width) + static_cast<size_t>(x);
            if (i >= c.argb.size()) break;
            layer.argb[static_cast<size_t>(y) * static_cast<size_t>(layer.width) + static_cast<size_t>(x)] = c.argb[i];
        }
    }
}

// A D3D9Font layer in the slot (a menu's fifth option layer stored over the thumbnail): its CreateLayer size (+0x34 /
// +0x38) and its A8R8G8B8 texels as the core rasterised them (TextLayer::bitmap), the capture drawn over them. A
// D3D9Font layer is a D3D9Layer one with an extension (draw-font.md 2): GetDC, Lock and GetLineBuffer reach the
// D3D9Layer command function it saved. Exact: D3D9Font's command function answers SetText, GetText, AddText .. TextClear
// itself and passes every other name to the saved template's (its one `(**(code **)(iVar4 + 8))(param_1, param_2,
// param_3, param_4)` at the end, in each of the four D3D9Font builds).
PixelImage fontLayerTexels(const TextLayer& font, const std::shared_ptr<const PixelImage>& capture) {
    PixelImage img;
    img.width = font.width();
    img.height = font.height();
    img.argb.assign(static_cast<size_t>(img.width) * static_cast<size_t>(img.height), 0);
    if (const std::shared_ptr<const TextBitmap> b = font.bitmap()) {
        for (int y = 0; y < img.height && y < b->textureHeight; ++y) {
            for (int x = 0; x < img.width && x < b->textureWidth; ++x) {
                img.argb[static_cast<size_t>(y) * static_cast<size_t>(img.width) + static_cast<size_t>(x)] =
                    b->argb[static_cast<size_t>(y) * static_cast<size_t>(b->textureWidth) + static_cast<size_t>(x)];
            }
        }
    }
    drawCapture(img, capture);
    return img;
}

// The quick save's draw into a picture op 9c put in the slot (its slot 25), before anything else of the save
// (DrawLayerXYWHAlpha, quickSave's step 2): the picture's image size (+0x34 / +0x38) and texels as D3DX left them in
// the texture (draw-layer.md 6.9), the capture drawn over its top left, for SaveImageLayerToStream (H:0x10006120),
// which copies w * 4 bytes from each of Lock's row pointers (L:0x10001e30, +0x80 rows, pitch apart), so a texture of
// 4 bytes a texel is saved as it is.
// - A picture that did not load (a stream that does not open, a file D3DX cannot read, a .mpg / .avi name): the
//   layer's texture object has no D3D texture (L:0x10003b83), so its GetDC (L:0x100038f0 -> +0x30, 0x100032f0) is
//   NULL, the GDI branch is skipped (L:0x10001721) and the draw goes to the destination's Texture::StretchRect
//   (L:0x10003330, both texture objects non-null): its surface getter (L:0x100032c0) gives a NULL destination
//   surface, IDirect3DDevice9::StretchRect is tried three times with it (L:0x1000347a, 0x100034b6, 0x100034ef), and
//   after the third failure GetDesc is called through that NULL surface (L:0x10003520..0x10003524, `MOV ECX,[EAX]`
//   with EAX = 0): an access violation on Himorogi's frame thread, which nothing catches: the process ends. A runtime
//   that took the NULL surface would end it inside, and one that returned success would reach SaveImageLayerToStream
//   with size 0, whose &v[0] check on the empty vector calls __invalid_parameter (H:0x10022ccf -> 0x10022ca9: no
//   handler is set, __init_pointers 0x10022783) and __invoke_watson ends the process there. A: the game closes. The
//   end comes before the blob writer, the date and OpenStream (inferred: that the system's D3D9 runtime rejects a
//   NULL surface, as its documentation says, D3DERR_INVALIDCALL; the runtime is not among the binaries read), so
//   save/savedata00.dat is left as it was.
// - Exact for the A8R8G8B8 textures (BMP 24 with alpha 1.0, a 32-bit BMP with alpha, PNG RGBA), PNG RGB's X8R8G8B8
//   (filler 0xff) and a 32-bit BMP without alpha (X8R8G8B8 with X = the file's fourth byte, 0: D3DX's DIB reader
//   keeps the file's rows as they are, memcpy X:0x100d8013.., and D3DXLoadSurfaceFromMemory's blit X:0x100e036b takes
//   its first path for the same format, colour key 0 and the same size, FUN_100dda5e, a memcpy of each row), the
//   capture's texels written by AlphaBlend as into the thumbnail (inferred as there: GDI's AlphaBlend into a 32-bit
//   surface, alpha 0xff).
// - B for a grey PNG: its L8 / A8L8 texture has no GetDC (D3D9 gives a DC for 32-bit and 16-bit RGB surfaces only), so
//   the draw goes to Texture::StretchRect (L:0x10003330, L:0x10001788..0x100017a8), the D3D runtime's, and the save's
//   4-byte copy of a row of 1 or 2 bytes a texel runs on into the next rows. Thrown at the draw, before the blob
//   writer: the error and state 6.
// The texels are the file's as LoadImageLayer read it (Layer::file: op 9c keeps it for slot 25, the only way a picture
// reaches this slot), so the archive is not read again. Nyanroid's decoder reads every picture of the four installs
// (draw-layer.md 6.8); a file D3DX read the size of and Nyanroid's decoder cannot read (another BMP depth or
// compression, a damaged PNG) is a picture no install has: C, Nyanroid's check (thrown at the draw).
PixelImage pictureTexels(Game& game, const Layer& picture, const std::shared_ptr<const PixelImage>& capture) {
    const std::string what = game.where() + ": the quick save draws into and saves the picture op 9c put in its "
                             "thumbnail's slot I+0x27a8, ";
    if (!picture.loaded || picture.width <= 0 || picture.height <= 0) {
        game.crash("the quick save's DrawLayerXYWHAlpha into I+0x27a8, a picture (" + picture.image + ") whose texture "
                   "object has no D3D texture: Texture::StretchRect's NULL destination surface (L:0x10003524) is an "
                   "access violation: the game ends");
    }
    // Layer::file is set for every picture that loaded here: op 9c keeps slot 25's, and nothing else puts a picture in
    // I+0x27a8 (ops_scene.cpp layerOfRun). A loaded picture without it is a fault of Nyanroid's own.
    if (!picture.file)
        fail(what + picture.image + ", whose file Nyanroid did not keep (Nyanroid's own fault: every load into this "
             "slot keeps it)");
    Image decoded;
    try {
        decoded = decodeImage(*picture.file);
    } catch (const Error&) {
        fail(what + picture.image + ", whose texels Nyanroid's decoder cannot read (C: D3DX read its size; no install "
             "has such a picture)");
    }
    const std::string& f = decoded.format;
    if (f == "PNG grey" || f == "PNG grey alpha")
        fail(what + "an L8 / A8L8 texture: no GetDC, so the draw goes to Texture::StretchRect (L:0x10003330), and "
             "SaveImageLayerToStream copies 4 bytes a texel of its rows (H:0x10006120) (B: the D3D runtime's copy, and "
             "the bytes after each row)");
    // X8R8G8B8's X byte: the file's fourth byte, 0 in every texel of a "BMP 32" (decodeImage's own name for it).
    const bool xZero = f == "BMP 32";
    PixelImage img;
    img.width = picture.width;
    img.height = picture.height;
    img.argb.assign(static_cast<size_t>(img.width) * static_cast<size_t>(img.height), 0);
    for (int y = 0; y < img.height && y < decoded.height; ++y) {
        for (int x = 0; x < img.width && x < decoded.width; ++x) {
            const uint8_t* p =
                &decoded.rgba[(static_cast<size_t>(y) * static_cast<size_t>(decoded.width) + static_cast<size_t>(x)) * 4];
            const uint32_t a = xZero ? 0u : p[3];
            img.argb[static_cast<size_t>(y) * static_cast<size_t>(img.width) + static_cast<size_t>(x)] =
                a << 24 | uint32_t{p[0]} << 16 | uint32_t{p[1]} << 8 | p[2];
        }
    }
    drawCapture(img, capture);
    return img;
}

}  // namespace

void quickSave(Game& game) {
    // sh FUN_10030bd0 (sp FUN_1002b600, se FUN_1002b9e0, sa FUN_1002bb70; save-format.md 5.2):
    // 1. The input cleared (10030bf1..10030c0f; FUN_100118e0's set).
    game.clearInput();
    // 2. GetMappedFrameRect and DrawLayerXYWHAlpha(I+0x27a8, the frame layer, 0, 0, 0x8e, 0x50, the mapped rect, 0xff)
    //    (10030c15..10030c4f; sp 1002b67f, se 1002ba5f, sa 1002bbef): the frame layer as it stands, the image of the
    //    latest frame a GetFrameImage asked for (Game::frameLayerCapture: button 8's, or a later one's where the
    //    thumbnail outlived its frame), drawn into the layer I+0x27a8 holds (ChoiceState::layers[4]): the thumbnail
    //    layer the button filled with 0; or, where the thumbnail outlived its frame (ChoiceOptionLayer::thumbnail), a
    //    menu's fifth option layer stored over it, a picture op 9c put there (both: drawCapture; a picture that did not
    //    load ends the process here, pictureTexels), or NULL after op 48 (the export returns at once, H:0x10005ce5).
    ChoiceOptionLayer& slot = game.choice.layers[4];
    const int frame = game.frameLayerCapture();
    const std::shared_ptr<const PixelImage> capture = frame ? captureThumbnail(game, frame) : nullptr;
    std::optional<PixelImage> drawn;  // what the slot holds after the draw (none: NULL)
    if (slot.thumbnail) drawn = thumbnailLayer(capture);
    else if (slot.layer) drawn = fontLayerTexels(*slot.layer, capture);
    else if (slot.picture.exists) drawn = pictureTexels(game, slot.picture, capture);
    // 3. The blob writer (10030c58), 4. the date (10030c62..10030cb5).
    Bytes blob = serializeState(game);
    stampSaveDate(game, blob);
    // 5. save/savedata00.dat: OpenStream(mode 2), SaveImageLayerToStream(I+0x27a8) and the blob (10030cc6..10030d0e;
    //    NULL: the blob alone).
    writeLayerSaveFile(game, 0, drawn ? &*drawn : nullptr, blob);
    // 6. The layer I+0x27a8 destroyed (10030d17..10030d2d) and I+0x27ac (10030d33..10030d43), which nothing creates
    //    (the constructor zeroes it at 1001b90f) but a menu of six options, whose sixth layer it holds then
    //    (ChoiceState::layers[5]; sp 1002b747..1002b773, se 1002bb27..1002bb53, sa 1002bcb7..1002bce3), and op 9c's
    //    slot 26, whose picture it holds then (ChoiceOptionLayer::picture).
    game.choice.layers[4].destroy();
    game.choice.layers[5].destroy();
    // 7. config + 0x10aa0 = config + 0x10aa4 = 0, the save screen's page and slot (10030d49 / 10030d4f; sp 1002b779 /
    //    1002b77f, se 1002bb59 / 1002bb5f, sa 1002bce9 / 1002bcef).
    game.setConfigDword(0x10aa0, 0);
    game.setConfigDword(0x10aa4, 0);
    // 8. config + 0 = (GetWindowMode() == 1) and config.dat written inline (10030d55..10030d8d): writeConfig's
    //    sequence, with the CloseStream of a NULL stream as there.
    game.writeConfig();
}

bool quickLoad(Game& game) {
    // sh FUN_10030dc0 (sp FUN_1002b7f0, se FUN_1002bbd0, sa FUN_1002bd60), called by state 0x1c: savedata00.dat into
    // the live blob (10030dd8..10030e93), then the restore and the entry. The DLL returns 0 either way (10030f93); false
    // here when nothing was restored, and the return state keeps what window button 9 stored.
    const std::optional<Bytes> blob = readSaveBlob(game, 0);
    if (!blob) return false;
    restoreSave(game, *blob, LoadPath::Quick);
    enterSavedScript(game, *blob, LoadPath::Quick);
    return true;
}

std::shared_ptr<const PixelImage> captureThumbnail(Game& game, int capture) {
    // The 0x8e x 0x50 layer (FUN_1003e240 with EDI = 0x8e, ESI = 0x50) the frame layer is drawn into: the
    // renderer's answer (Game::thumbnail).
    return game.thumbnail(capture, kThumbW, kThumbH);
}

void registerSaveData(Registry& r, Volume v) {
    // Nothing to register: the save files have no opcode, state or draw of their own, and the interpreter resets
    // do not touch SaveData (its live blob is .bss; I+0x813 and the op 62 bytes are written only by the
    // constructor, the writer and the restore).
    (void)r;
    (void)v;
}

}  // namespace nyan::ig
