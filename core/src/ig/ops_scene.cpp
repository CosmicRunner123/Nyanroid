// The scene part: the background and event CGs, the ten sprite slots and the extra picture (staged by
// ops 0f, 10, 11, 12, 13, 16, b4, 9c and loaded by op 14's state 4 under Himorogi's cross-fade), the
// CG layer (ops ae, af, 81 and state 0x19), the screen shake (ops 50, 51), the flash (op 83 and state
// 0x1d), ops 48 and 33, the CG-seen flags, the scene rebuild and the scene draw. Traced in all four
// Script.dlls (private notes innocentgrey-trace/op_XX.md, vm.md, tables.md); addresses are Hiver's
// unless a game is named. Headless: Himorogi's layers are state (what each holds, its size, its
// visible flag, its alpha) and the scene draw records the DrawLayer calls it makes in the frame's draw list
// (Game::drawLayer), for the renderer to replay.

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>

#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/interp_bytes.hpp"

namespace nyan::ig {

namespace {

using states::Run;

constexpr int kFrameW = 0x500, kFrameH = 0x2d0;  // the 1280 x 720 frame
// The doubles the DLL reads (Hiver 0x1006e268 pi, 0x10070bf0 180.0; the same values in all four).
constexpr double kPi = 3.141592653589793;
constexpr double kDegrees = 180.0;

// --- Integer arithmetic as the x86 code does it ---

int32_t mul32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
int32_t sub32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
// The CRT's double-to-int truncation (Hiver FUN_10066360, CVTTSD2SI at 10066375): 0x80000000 for NaN
// or a value out of range.
int32_t truncate(double v) {
    if (!(v > -2147483649.0 && v < 2147483648.0)) return INT32_MIN;
    return static_cast<int32_t>(v);
}
// sin(degrees * pi / 180) as the code computes it: FILD, FMUL pi, FDIV 180, CALL sin (Hiver
// FUN_10066450 _CIsin; sp FUN_1005bd00, se FUN_1005f4d0, sa FUN_10060750), the result multiplied by an
// int16 and truncated by the caller. _CIsin takes the SSE2 routine (Hiver 0x100667d0, sp 0x1005c080, se
// 0x1005f850, sa 0x10060ad0) when MXCSR is 0x1f80 and the x87 control word & 0x7f is 0x7f: the precision
// bits are not tested, and the angle and the product are x87 at the thread's precision. The draw runs on
// Himorogi's frame thread (FUN_10009570, started by InitializeScripter after CreateFrameBuffer made the device;
// a mode change there only posts WM_USER, UpdateFrameBuffer 0x100038d0, and NotifyFrameBuffer 0x10003990
// rebuilds the device on the window's thread); d3d9.dll lowers the precision to 24 bits only in device
// creation (Windows d3d9.dll 0x1008c696, in 0x1008c080 called from 0x10041e20), and its scoped guard
// 0x1008d175 / 0x1008d1c7 restores what it changes, so the frame thread keeps the thread default (53 bits)
// and the x87 steps round as doubles do (inferred for the display driver's user-mode part, which is not
// among the reference DLLs). The four DLLs' SSE2 routines, run on (d * pi) / 180 for d in
// -720..1080, return the same doubles. The shake's angles are 0..359 (a negative one needs P = 1 and 99
// minutes between two drawn frames); there glibc's sin differs from them in the last bit at 183 and 297
// only, and trunc(sin * m) is the same for every int16 m. A libm up to 1024 ulps off changes that
// truncation only at 30, 90, 150, 210, 270 and 330, whose CRT values are pinned here so that the result
// does not depend on the host's libm.
double sinDegrees(int32_t degrees) {
    switch (degrees) {
    case 30:
    case 150: return 0x1.fffffffffffffp-2;  // 0.49999999999999994 (0.5 - 2^-54)
    case 90: return 1.0;
    case 210: return -0x1.0000000000001p-1;  // -0.5000000000000001
    case 270: return -1.0;
    case 330: return -0x1.0000000000004p-1;  // -0.5000000000000004
    default: break;
    }
    const double radians = static_cast<double>(degrees) * kPi;
    return std::sin(radians / kDegrees);
}

// CDQ; IDIV: the quotient truncated toward zero. A zero divisor, or INT32_MIN / -1 (a quotient past 32 bits),
// raises #DE. Nothing catches it (the status doc, section 3a): the state functions and the scene draw run on
// Himorogi's frame thread (FUN_10009570: no try block, /EHs), the CRT's _XcptFilter has no entry for it and
// no module installs an unhandled-exception filter or a vectored handler, so the PC's process ends: A, the game
// closes (Game::crash). `at` names the instruction.
int32_t idiv(Game& g, int32_t a, int32_t b, const char* at) {
    if (b == 0) g.crash(std::string(at) + ": IDIV by zero raises #DE: the process ends");
    if (b == -1 && a == INT32_MIN) g.crash(std::string(at) + ": IDIV of INT32_MIN by -1 raises #DE: the process ends");
    return a / b;
}

// --- Himorogi's layer calls, as state (the shared ones are declared in state_scene.hpp) ---

void destroyLayer(Layer& layer) { layer.reset(); }
void setVisible(Layer& layer, bool visible) { setLayerVisible(layer, visible); }

// The layer's +0x34 / +0x38, or 0 for a null layer (the code tests the pointer first, e.g. 10026814).
int32_t layerWidth(const Layer& layer) { return layer.exists ? layer.width : 0; }
int32_t layerHeight(const Layer& layer) { return layer.exists ? layer.height : 0; }

std::string lowerAscii(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// A picture's size from its header (BMP BITMAPINFOHEADER, PNG IHDR): the size D3DX's GetImageInfo reports
// for the games' files. D3DX's own BMP tests (bfSize <= the file's size, biPlanes 1; loadImageLayer) are not
// repeated: a BMP failing them goes to GDI+ on the PC, which was not read, and no shipped BMP fails them.
bool pictureSize(const RandomAccessFile& file, int& w, int& h) {
    uint8_t head[32] = {};
    const size_t n = static_cast<size_t>(std::min<uint64_t>(file.size(), sizeof head));
    file.readAt(0, head, n);
    if (n >= 26 && head[0] == 'B' && head[1] == 'M') {
        const int32_t width = static_cast<int32_t>(readLE32(&head[18]));
        const int32_t height = static_cast<int32_t>(readLE32(&head[22]));
        if (width <= 0 || height == 0 || height == INT32_MIN) return false;
        w = width;
        h = height < 0 ? -height : height;
        return true;
    }
    static const uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (n >= 24 && std::memcmp(head, kPng, 8) == 0) {
        auto be32 = [&](size_t at) {
            return (uint32_t{head[at]} << 24) | (uint32_t{head[at + 1]} << 16) | (uint32_t{head[at + 2]} << 8) | head[at + 3];
        };
        w = static_cast<int>(be32(16));
        h = static_cast<int>(be32(20));
        return w > 0 && h > 0;
    }
    return false;
}

// --- Names ---

// A raw name buffer's byte `i` (the bytes it holds, trailing zeros dropped) and its store.
uint8_t rawByte(const std::string& s, size_t i) { return i < s.size() ? static_cast<uint8_t>(s[i]) : 0; }
void setRawByte(std::string& s, size_t i, uint8_t v) {
    if (i >= s.size()) {
        if (v == 0) return;
        s.resize(i + 1, '\0');
    }
    s[i] = static_cast<char>(v);
    while (!s.empty() && s.back() == '\0') s.pop_back();
}

// The buffer of the block holding byte `at` (below `vars`) and the byte's place in it.
std::string* nameBuffer(SceneState& s, const NameBlock& b, uint32_t at, size_t& i) {
    if (at < b.slots) {
        i = at;
        return &s.background;
    }
    if (at < b.script) {
        i = (at - b.slots) % b.stride;
        return &s.slotName[(at - b.slots) / b.stride];
    }
    if (at < b.extra) {
        i = at - b.script;
        return &s.scriptName;
    }
    i = at - b.extra;
    return &s.extraName;
}

// The store of ops 0f, 10, ae (background), 12 / 9c (slot k: `MOVSX; SHL 7` or 8 in Printemps, no bound), b4
// (extra): memset(buffer, 0, stride), memcpy(buffer, pc + byte 1, byte 3) (e.g. Hiver 1001febb / 1001fecc,
// 10020253 / 10020275), the byte-3 bytes as they are (a NUL among them stays, and the readers stop there).
// A name as long as the buffer or longer has no NUL in it and runs on into the next buffer (the background's into
// slot 0, slot 9's into the script name, the extra name's into the variables); exact (storeName), as the PC.
void stageName(Game& g, int64_t at, const Instruction& ins, const char* site) {
    storeName(g, at, nameBlock(g.volume()).stride, g.stringOf(ins), site);
}
// Slot `slot`'s buffer from the background name (negative below it: slot -2 and lower).
int64_t slotAt(const NameBlock& b, int slot) {
    return static_cast<int64_t>(b.slots) + static_cast<int64_t>(b.stride) * slot;
}
// The readers' views of the background (0), slot i's and the extra name: the first-byte test and the strlen.
bool bgNamed(const Game& g) { return named(g, 0); }
bool slotNamed(const Game& g, int i) { return named(g, static_cast<uint32_t>(slotAt(nameBlock(g.volume()), i))); }
bool extraNamed(const Game& g) { return named(g, nameBlock(g.volume()).extra); }
std::string bgName(const Game& g) { return readName(g, 0); }
std::string slotNameOf(const Game& g, int i) {
    return readName(g, static_cast<uint32_t>(slotAt(nameBlock(g.volume()), i)));
}
std::string extraNameOf(const Game& g) { return readName(g, nameBlock(g.volume()).extra); }

// Ops 0f, 10 and 16 clear the ten slot names and their scale bytes (Hiver 1001fef0..1001ff13,
// 10020090..100200af, 100201a6..100201c5) and the extra name.
void clearStaged(SceneState& s) {
    for (int i = 0; i < 10; ++i) {
        s.slotName[i].clear();
        s.slotScale[i] = 0;
    }
    s.extraName.clear();
}

// The CG unlock of ops 0f (value 1), ae (1) and 9c (2): the first table entry equal to the name at `at` of G's name
// block sets its seen flag; no match sets nothing (Hiver 1001ff34..1001ff85, 10020b21..10020b6a,
// 1002080f..10020864). Flags at config + 0x160 (Hiver 0x1007b118), + 0x15f in the older three. Each compare is
// `_stricmp(table entry, name)` on the name block's own bytes (Hiver 9c: PUSH G+0x319ac + slot * 0x80; PUSH entry;
// CALL 0x10051613 at 0x1002082f..0x10020831), the CRT's C-locale path (__ascii_stricmp: A..Z folded, a pair read
// from both strings, stopping at the first pair that differs or at the entry's NUL; names-5 for the locale): the
// name's bytes are read only that far, entry by entry, never with a strlen of their own. A null entry pointer is
// skipped (`TEST EAX,EAX; JZ`, 0x1002081a).
void unlockCg(Game& g, uint32_t at, uint8_t value) {
    auto fold = [](uint8_t ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<uint8_t>(ch - 'A' + 'a') : ch; };
    const size_t entries = g.scene.cgTableSize(g);
    for (size_t k = 0; k < entries; ++k) {
        // The entry as the run has left it (SceneState::cgEntry); one a store of the script's made 1..0xffff is read
        // by _stricmp's compare (__ascii_stricmp, after its NULL tests): an access violation.
        const SceneState::CgEntry e = g.scene.cgEntry(g, k);
        if (e.pointer == 0) continue;
        if (e.pointer < 0x10000)
            g.crash("CG table entry " + std::to_string(k) + " is " + std::to_string(e.pointer) +
                    " since a store of the script's: _stricmp reads it, an access violation");
        const std::string& entry = e.name;
        bool equal = false;
        for (uint32_t i = 0;; ++i) {
            const uint8_t f = fold(i < entry.size() ? static_cast<uint8_t>(entry[i]) : uint8_t{0});
            const uint8_t l = fold(nameByte(g, at + i));
            if (f == 0 || f != l) {
                equal = f == l;
                break;
            }
        }
        if (!equal) continue;
        g.setConfigByte(g.configOffset(0x160, 0x15f) + k, value);
        return;
    }
}

// config + 0 = (GetWindowMode() == 1), then save/config.dat (OpenStream mode 2, 0x10ad4 bytes; op 0f
// Hiver 1001ffb3..1001ffee, op 9c 100209f6..10020a32, op ae 10020cb6..10020cf1; the same in all four):
// the core's writeConfig (FUN_10008890's sequence) does both.
void saveConfig(Game& g) { g.writeConfig(); }

// --- The slots ---

// The rectangle state 4 gives a loaded slot (FUN_10026130 10026714..100268d6; op 1b's catch-up
// 0x1001ec02..0x1001edbc computes the same): scale s = MOVSX of the byte; 0 or 100 (`CMP AL,0x64`):
// (x - w/2, y, w, h), otherwise (x - (s*w/100)/2, y, s*w/100, s*h/100); source (0, 0, w, h). 32-bit
// IMUL, /100 by the magic 0x51eb851f with the sign fix, /2 by CDQ; SUB; SAR 1: all truncate toward 0.
void placeSlot(SceneState& s, int i) {
    const int32_t w = layerWidth(s.slots[i]);
    const int32_t h = layerHeight(s.slots[i]);
    const int32_t scale = static_cast<int8_t>(s.slotScale[i]);
    SlotRect& r = s.rect[i];
    if (scale == 0 || scale == 100) {
        r.x = sub32(s.slotX[i], w / 2);  // 10026821..1002682c
        r.w = w;
        r.h = h;
    } else {
        r.x = sub32(s.slotX[i], (mul32(scale, w) / 100) / 2);  // 10026751..10026782
        r.w = mul32(scale, w) / 100;                           // 100267af..100267cd
        r.h = mul32(scale, h) / 100;                           // 100267ea..10026804
    }
    r.y = s.slotY[i];
    r.sx = 0;
    r.sy = 0;
    r.sw = w;
    r.sh = h;
}

// State 4's clean-up when a new background comes: every slot that has a layer loses it and its
// rectangle; a slot without a layer keeps its rectangle (10026250..100262dc, 10026466..100264f2); then
// the extra layer goes (100262e2, 100264f8).
void dropSlotLayers(SceneState& s) {
    for (int i = 0; i < 10; ++i) {
        if (!s.slots[i].exists) continue;
        destroyLayer(s.slots[i]);
        s.rect[i] = SlotRect{};
    }
    destroyLayer(s.extra);
}

// --- The shake (Hiver FUN_1002fa80, sp FUN_1002a9b0, se FUN_1002ad90, sa FUN_1002b520) ---

int16_t shakeOffset(Game& g) {
    SceneState& s = g.scene;
    const uint32_t now = g.now();
    if (s.shakeType != 6 && s.shakeType != 7) {
        if (s.shakePeriod == 0)
            // A: P = 0 (no script has it): the DIV at 1002faae (sp 1002a9de, se 1002adbe, sa 1002b54e) raises #DE on
            // the first drawn frame, and nothing on the draw path catches it: Himorogi's frame-thread loop (Himorogi
            // FUN_10009570, FuncInfo 0x10048800) has one unwind entry and no try block, and FUN_1000b170,
            // FUN_10023d80 and this function install no handler, so the PC process ends: the game closes.
            g.crash("the shake's DIV by a period of 0 (1002faae) raises #DE: the process ends");
        // ph = ((now - start) * 360) / P, 32-bit and unsigned (1002fa9e..1002faae), compared signed.
        const uint32_t start = stampTime(g, s.shakeStart, "the shake (I+0x25a8, 1002faa0)");
        int32_t ph = static_cast<int32_t>(((now - start) * 360u) / s.shakePeriod);
        if (ph >= 360) {
            if (s.shakeRepeat == 0) {  // one period, then off (1002fb31)
                s.shakeActive = 0;
                return 0;
            }
            s.shakeStart = now;  // 1002faca
            ph = 0;
            if (s.shakeType >= 2 && s.shakeType <= 5) {  // a 1/2 counter nothing reads (1002fae6..1002fafa)
                s.shakeCounter += 1;
                if (s.shakeCounter > 2) s.shakeCounter = 1;
            }
        }
        const double v = sinDegrees(ph) * static_cast<double>(s.shakeAmplitude);
        return static_cast<int16_t>(static_cast<uint16_t>(truncate(v)));
    }
    // Types 6 and 7 (1002fb3d..1002fbdf): a half-sine swell over P, then a 4-degree-per-frame wobble.
    const uint32_t e = now - stampTime(g, s.shakeStart, "the shake (I+0x25a8, 1002fb43)");
    int16_t envelope;
    if (e < s.shakePeriod) {
        const int32_t a = static_cast<int32_t>((e * 180u) / s.shakePeriod);
        const double v = sinDegrees(a) * static_cast<double>(s.shakeAmplitude);
        envelope = static_cast<int16_t>(static_cast<uint16_t>(truncate(v)));
    } else {
        envelope = s.shakeAmplitude;
    }
    s.shakeCounter = (s.shakeCounter + 4) % 360;  // signed IDIV (1002fba7)
    const double v = sinDegrees(s.shakeCounter) * static_cast<double>(envelope);
    return static_cast<int16_t>(static_cast<uint16_t>(truncate(v)));
}

// --- The scene draw ---

// The scene draw (Hiver FUN_10023d80, sp FUN_1001fca0, se FUN_1001fd90, sa FUN_10020430; draw-scene.md 3):
// FUN_1000b170 runs it every frame, before the state machine, and every draw goes into the frame's list in
// call order. The scene's layers first, then the message-window block of the text, choice, misc and text
// parts (skipped while the window is hidden, I+0x2245; 10023fef), then the flash.
void sceneDraw(Game& g) {
    SceneState& s = g.scene;
    g.anim.tweenFrame(g);  // 10023d8e
    int16_t d = 0;         // 10023d93
    if (s.shakeActive) d = shakeOffset(g);  // 10023d99..10023da9
    s.shakeOffset = d;
    // The background at (-d, d) (10023db7..10023dc3).
    size_t n = g.opCount();  // (for smooth motion's notes, Game::track)
    drawLayerXY(g, s.backgroundLayer, -d, d);
    g.track(n, {.key = trackKey(TrackedThing::Background, trackName(s.backgroundLayer.image))});
    // The CG layer: a 1280 x 720 window at (x, y) of it, unshaken (10023dcc..10023e21).
    if (s.cgShown) {
        n = g.opCount();
        drawLayerXYWHAlpha(g, s.cgLayer, 0, 0, kFrameW, kFrameH, static_cast<int16_t>(s.cgX),
                           static_cast<int16_t>(s.cgY), kFrameW, kFrameH, s.cgAlpha);
        g.track(n, {.key = trackKey(TrackedThing::CgLayer, trackName(s.cgLayer.image), s.panStart.value())});
    }
    // The ten slots (10023e76..10023f4e): an idle slot at its rectangle, shaken, alpha 255; a tweening
    // one at the tween's place from its whole picture (source size G+0x1724 / 0x174c), unshaken.
    for (int i = 0; i < 10; ++i) {
        if (!s.slots[i].exists) continue;
        const SlotRect& r = s.rect[i];
        const SlotTween& t = g.anim.tween[i];
        n = g.opCount();
        if (!t.running)
            drawLayerXYWHAlpha(g, s.slots[i], r.x - d, r.y + d, r.w, r.h, r.sx, r.sy, r.sw, r.sh, 0xff);
        else
            drawLayerXYWHAlpha(g, s.slots[i], t.x, t.y, t.w, t.h, 0, 0, r.sw, r.sh, t.alpha);
        g.track(n, g.anim.slotTrack(g, i));
    }
    // The animated sprites from the sheet layer (10023f54..10023fed): the animator (whose effect types draw
    // from the sheet first), then the sprite, shaken.
    if (runSlotHolds(g, 27)) {  // CMP [I+0x27b0],0 (10023f54)
        for (int i = 0; i < 10; ++i) {
            AnimatedSprite& a = g.anim.sprite[i];
            if (!a.active) continue;
            g.anim.animate(g, i);
            drawRunXYWHAlpha(g, 27, a.x - d, a.y + d, a.w, a.h, a.sx, a.sy, a.sw, a.sh, a.alpha);  // [I+0x27b0] again
        }
    }
    // The message-window block, only while the window is shown (10023fef `CMP [I+0x2245],0; JZ` to the
    // flash): the window by type (10023ffc..10024612, the extra layer among it), the choice menu
    // (10024612..100248c7), Hiver's search bar (100248c9..10024ae5), the quick-save and quick-load cards and
    // sp / se's quick-load dialog (10024aee..10024ff2).
    if (g.interp().windowShown != 0) {
        g.text.drawWindow(g);
        g.choice.draw(g);
        g.misc.drawSearchBar(g);
        g.text.drawCards(g);
    }
    // The flash, last (10024ffb..1002503f).
    if (s.flashOn) drawRunXYWHAlpha(g, 28, 0, 0, kFrameW, kFrameH, 0, 0, kFrameW, kFrameH, s.flashAlpha);
}

// --- States ---

// State 4 (Hiver FUN_10026130, sp FUN_100213e0, se FUN_10021720, sa FUN_10021eb0; the same logic in all
// four, op_14.md): phases 0..2 build the new scene hidden, start the cross-fade and show it, in one call;
// phase 3 waits for the fade.
void sceneChange(Game& g) {
    SceneState& s = g.scene;
    switch (s.phase) {
    case 0: {
        if (s.colourKind != 0) {  // 10026188
            destroyLayer(s.backgroundLayer);
            createLayer(s.backgroundLayer, kFrameW, kFrameH);  // FUN_1003e240 (100261a5..100261af)
            s.colour += 0xff000000u;                           // in place (100261b4)
            fillLayer(s.backgroundLayer, s.colour);
            setVisible(s.backgroundLayer, false);
            dropSlotLayers(s);
        } else if (bgNamed(g)) {  // 10026315
            destroyLayer(s.backgroundLayer);
            createLayer(s.backgroundLayer, 0x20, 0x20);
            loadImageLayer(g, s.backgroundLayer, "bgimage/" + bgName(g));  // 100263dc
            setVisible(s.backgroundLayer, false);
            dropSlotLayers(s);
        }
        for (int i = 0; i < 10; ++i) {  // 10026565..10026958
            if (!slotNamed(g, i)) continue;  // an empty slot keeps its old layer
            destroyLayer(s.slots[i]);
            createLayer(s.slots[i], 0x20, 0x20);
            loadImageLayer(g, s.slots[i], "fgimage/" + slotNameOf(g, i));  // 100266f3
            placeSlot(s, i);
            setVisible(s.slots[i], false);  // 100268e5
        }
        if (extraNamed(g)) {  // 1002695e
            destroyLayer(s.extra);
            createLayer(s.extra, 0x20, 0x20);
            loadImageLayer(g, s.extra, "fgimage/" + extraNameOf(g));  // 10026a97
            setVisible(s.extra, false);
        }
        s.phase = 1;
    }
        [[fallthrough]];
    case 1:  // 10026b22: SetTransitionType(0), BeginTransition(I+0x21f8) (Himorogi's, through the core)
        g.setTransitionType(0);
        g.beginTransition(s.transitionDuration);  // 10026b34
        s.phase = 2;
        [[fallthrough]];
    case 2: {  // 10026b44: commit the pending bytes, show the new layers
        // I+0x1f1 = (I+0x1f2 != 0), I+0x1f3 = (I+0x1f4 != 0): the text part's copies of those bytes
        // (see state_scene.hpp); I+0x1b8 = I+0x1b9, I+0x1e2 / 0x1e3 = I+0x1e4 / 0x1e5 (10026b44..10026b89).
        TextState& t = g.text;
        t.windowVisible = t.windowVisiblePending != 0 ? 1 : 0;
        t.plainBg = t.plainBgPending != 0 ? 1 : 0;
        s.byte1b8 = s.byte1b9;
        s.pair = s.pairPending;
        if (s.colourKind != 0 || bgNamed(g)) setVisible(s.backgroundLayer, true);
        for (int i = 0; i < 10; ++i)
            if (slotNamed(g, i)) setVisible(s.slots[i], true);
        if (extraNamed(g)) setVisible(s.extra, true);
        s.phase = 3;  // 10026c32
        break;
    }
    case 3: {  // 10026c3b: an early end on a left click / Enter, Ctrl, config + 0xd0, a negative
               // wheel value or the skip test; then WaitTransition
        const Input& in = g.input();
        if (in.left || in.ctrl || g.configByte(0xd0) != 0 || in.wheel < 0 || g.skipping()) {
            g.clearInput();     // 10026c6b..10026c8c
            g.endTransition();  // EndTransition (10026c92)
        }
        if (g.transitionDone()) {  // WaitTransition (10026c98)
            s.phase = 0;
            g.setState(Run);  // 10026caf
        }
        break;
    }
    default:
        break;
    }
}

// State 0x19 (Hiver FUN_100270c0, sp FUN_10022310, se FUN_10022630, sa FUN_10022dc0): op 81's pan and
// fade of the CG layer, on the generic wait sub-state I+0x223d.
void panCg(Game& g) {
    SceneState& s = g.scene;
    Interpreter& in = g.interp();
    if (in.waitSub == 0) {  // 1002720f
        setVisible(s.cgLayer, true);  // 10027219..1002721f
        s.panStart = g.now();         // 1002722a
        s.cgShown = 1;                // 10027230
        g.text.windowVisible = 0;     // I+0x1f1 (10027237): the message window is not drawn
        g.text.plainBg = 0;           // I+0x1f3 (1002723e)
        in.waitSub = 1;               // 10027245
    } else if (in.waitSub == 1) {  // 100270f7
        const int32_t e = static_cast<int32_t>(g.now() - stampTime(g, s.panStart, "op 81's pan (I+0x2294, 10027110)"));
        s.panElapsed = e;  // 10027126
        const int32_t D = s.panDuration;
        // x0 + ((s16)(x1 - x0) * e) / D, stored as a word (10027134..10027165); y is divided first (10027132).
        auto delta = [&](uint16_t from, uint16_t to) {
            return mul32(static_cast<int16_t>(static_cast<uint16_t>(to - from)), e);
        };
        // A: D = 0, or D = -1 with an INT32_MIN product, faults at the first such IDIV (y 10027132, x 10027155,
        // the fade 10027179; 1002718e repeats the fade's; sp 10022382.., se 100226a2.., sa 10022e32..).
        const int32_t dy = idiv(g, delta(s.panY0, s.panY1), D, "op 81's pan (10027132)");
        const int32_t dx = idiv(g, delta(s.panX0, s.panX1), D, "op 81's pan (10027155)");
        const int32_t a = idiv(g, mul32(s.panElapsed, 0xff), D, "op 81's fade (10027179)");
        s.cgX = static_cast<uint16_t>(s.panX0 + dx);
        s.cgY = static_cast<uint16_t>(s.panY0 + dy);
        s.cgAlpha = a;
        if (a > 0xff || g.input().ctrl || g.configByte(0xd0) != 0 || g.skipping()) {  // no click test
            g.clearInput();  // 100271b4..100271d5
            s.cgX = s.panX1;
            s.cgY = s.panY1;
            s.cgAlpha = 0xff;
            in.waitSub = 2;
        }
    } else if (in.waitSub == 2) {  // 100270e6
        g.setState(Run);
    }
}

// State 0x1d (Hiver FUN_1002fbe0, sp FUN_1002ab10, se FUN_1002aef0, sa FUN_1002b680): op 83's flashes,
// on the sub-state I+0x223e (state 4's), the count in I+0x21fc (op 0e's duration) and the start in
// I+0x22a0 (state 5's).
Layer* fontSlotPicture(Game& g, int k);

void flashFrame(Game& g) {
    SceneState& s = g.scene;
    Interpreter& in = g.interp();
    const int8_t sub = static_cast<int8_t>(s.phase);  // MOVSX; above 3 (unsigned) does nothing
    if (sub < 0 || sub > 3) return;
    const int32_t D = static_cast<int32_t>(s.transitionDuration);
    auto ended = [&](bool done) {
        // The other ways out of a half (1002fcb0..1002fccd): Ctrl, config + 0xd1, a negative wheel value, skip.
        return done || g.input().ctrl || g.configByte(0xd1) != 0 || g.input().wheel < 0 || g.skipping();
    };
    switch (sub) {
    case 0:  // 1002fbff
        destroyLayer(*fontSlotPicture(g, 28));  // whatever the dword holds (the menu's font layer too)
        createLayer(s.flash, 0x80, 0x2d0);  // FUN_1003e240 with EDI 0x80, ESI 0x2d0: 128 x 720 (draw-scene.md 3.13)
        switch (s.flashColour) {             // table 0x1002fdcc
        case 0: fillLayer(s.flash, 0xffffffffu); break;
        case 1: fillLayer(s.flash, 0xffff0000u); break;
        case 2: fillLayer(s.flash, 0xff0000ffu); break;
        case 3: fillLayer(s.flash, 0xff00ff00u); break;
        default: break;  // no fill
        }
        in.waitStart = g.now();
        s.phase = 1;
        s.flashOn = 1;
        [[fallthrough]];  // into sub-state 1's body (1002fc86)
    case 1: {
        // A: D = 0 (or D = -1 after 2^31 ms) faults here (sp 1002abcd, se 1002afad, sa 1002b73d).
        // (A zero D faults whatever the start holds: the start is read for the others.)
        const uint32_t start = D == 0 ? 0u : stampTime(g, in.waitStart, "op 83's flash (I+0x22a0, 1002fc90)");
        const int32_t a = idiv(g, mul32(static_cast<int32_t>(g.now() - start), 0xff), D, "op 83's flash (1002fc9d)");
        s.flashAlpha = a;
        if (ended(a >= 0xff)) {
            s.flashAlpha = 0xff;
            in.waitStart = g.now();
            s.phase = 2;
        }
        break;
    }
    case 2: {
        // A as above (sp 1002ac42, se 1002b022, sa 1002b7b2).
        const uint32_t start = D == 0 ? 0u : stampTime(g, in.waitStart, "op 83's flash (I+0x22a0, 1002fd00)");
        const int32_t q = idiv(g, mul32(static_cast<int32_t>(g.now() - start), 0xff), D, "op 83's flash (1002fd12)");
        const int32_t a = sub32(0xff, q);  // 1002fd18
        s.flashAlpha = a;
        if (ended(a <= 0)) {
            s.flashAlpha = 0;
            const int32_t count = static_cast<int32_t>(in.waitDuration) - 1;  // DEC (1002fd56)
            in.waitDuration = static_cast<uint32_t>(count);
            in.waitStart = g.now();
            s.phase = count <= 0 ? 3 : 1;  // SETLE; LEA [EAX+EAX+1] (1002fd69..1002fd71)
        }
        break;
    }
    case 3:  // 1002fd7b
        s.phase = 0;
        destroyLayer(*fontSlotPicture(g, 28));
        s.flashOn = 0;
        g.setState(Run);
        break;
    default:
        break;
    }
}

}  // namespace

// --- G's name block (state_scene.hpp) ---

const NameBlock& nameBlock(Volume v) {
    // base, stride, slots, script, extra, vars, tables, end (offsets from the background name). Hiver / Automne:
    // G+0x3192c, slots G+0x319ac, script G+0x31eac, extra G+0x31f2c, variables G+0x31fac, the dword G+0x323ac and
    // the tables to the window type G+0x423b0. Ete the same 0x48 lower (window type G+0x42368). Printemps: the
    // 0x100-byte buffers G+0x318d8, G+0x319d8.., the script name G+0x323d8 (0x80), extra G+0x32458, variables
    // G+0x32558, the dword G+0x32958, window type G+0x4295c.
    static const NameBlock sh{0x3192c, 0x80, 0x80, 0x580, 0x600, 0x680, 0xa80, 0x10a84};
    static const NameBlock se{0x318e4, 0x80, 0x80, 0x580, 0x600, 0x680, 0xa80, 0x10a84};
    static const NameBlock sp{0x318d8, 0x100, 0x100, 0xb00, 0xb80, 0xc80, 0x1080, 0x11084};
    if (v == Volume::Printemps) return sp;
    if (v == Volume::Ete) return se;
    return sh;
}

namespace {

std::string hexOf(uint32_t v);

// The fault of the first name block byte `at` (signed: below the background name when negative) an access reaches
// outside the state block (`what` names it). The PC's address is S + base + at, wrapping at 2^32 as the DLL's 32-bit
// address arithmetic does (a backlog count of 0x800000, which restoreNameAndVoice and the backlog's readers scale by
// 0x100, is S + 0x8002182c in Hiver). No-access wherever the heap puts S (fault.hpp noAccessWherever: the first 64
// KiB, or from 0x7fff0000 up, for every placement): an access violation, which nothing catches on the frame thread
// (A: the game ends). Otherwise before S's start or past its end, the heap's memory beside it (B: which the binaries
// do not settle). Inside S every byte is the name block's, the backlog block's or S's other fields' (stateByte).
[[noreturn]] void pastStateBlock(const Game& g, int64_t at, const std::string& what) {
    const DllLayout& d = dllLayout(g.volume());
    const NameBlock& b = nameBlock(g.volume());
    const int64_t sOffset = int64_t{b.base} + at;
    const auto offset = static_cast<uint32_t>(sOffset);  // mod 2^32
    if (noAccessWherever(d.stateSize, offset)) {
        g.crash(what + " is S + 0x" + hexOf(offset) + ", no-access wherever the heap puts the state block: an access "
                "violation: the game ends");
    }
    fail(g.where() + ": " + what + (sOffset < 0 ? " before the start" : " past the end") +
         " of the state block (B: the heap's memory beside it)");
}

// Below the background name lies TextState's backlog block, kept as the DLL's bytes (save-format.md 6.6): its three
// columns of 256 slots of 0x100 bytes, text, name and voice (Hiver / Automne S+0x192c, S+0x1192c, S+0x2192c up to
// the background name S+0x3192c; Ete S+0x18e4.., Printemps S+0x18d8..: the same 0x30000 bytes before it in all
// four), and before them the count (Hiver / Automne S+0x1928, Ete S+0x18e0, Printemps S+0x18d4). Every byte is
// settled: S's constructor zeroes the columns (sh 1000a4ba..1000a507), each backlog line memsets its three slots and
// copies into them (sh 1001f164..1001f27b), the shifts and the loads copy whole slots; the count is a dword. `at` is
// signed, -0x30004 <= at < 0.
constexpr int64_t kBacklogBelow = 0x30004;
std::string& backlogColumn(TextState& t, int64_t at, size_t& i) {
    const int64_t from = 0x30000 + at;  // 0 .. 0x2ffff
    i = static_cast<size_t>(from % 0x100);
    BacklogEntry& e = t.backlog[static_cast<size_t>(from / 0x100 % 256)];
    const int64_t column = from / 0x10000;
    return column == 0 ? e.text : column == 1 ? e.name : e.voice;
}

// --- The interpreter's dwords op 9c's and op 48's layer slot reaches ---
//
// Op 9c's signed slot byte k and op 48's unsigned one address the dword I + A + 4k with no bound, A the ten slots'
// array (Hiver I+0x2744, Automne 0x2740, Ete 0x2720, Printemps 0x28a0; sh 0x100208e3 / 0x100214a0). From k = -2 to
// 28 it is a layer pointer of the interpreter's run (layerOfRun). Around the run it is the interpreter's other bytes
// (the byte view, interp_bytes.hpp: every offset of I mapped onto the member Nyanroid keeps there, the constructor's
// constants, the heap's bytes no code stores, the late fields with whether a store has reached them, the timeGetTime
// values and the face names the constructor wsprintfW's), and past the interpreter's end (sp 0x2a00, se 0x2880, sa
// 0x28a0, sh 0x28a8 bytes, 1000a81d) the heap's memory after the block (B). `read` (InterpByte::read): code reads the
// bytes after the constructor, so a heap address op 9c stores over them reaches a read the binaries do not settle
// (B). The other constant bytes are read by nothing (the constructor's word and byte tables, a rectangle and three
// zero fields no code names) or only by the destructor (FUN_1001cad0, the interpreter's teardown at exit, which
// DestroyLayer's a layer pointer it finds there: the one op 9c stored, harmless).

// The ten slots' array A per game.
uint32_t slotArray(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x28a0;
    case Volume::Ete: return 0x2720;
    case Volume::Automne: return 0x2740;
    case Volume::Hiver: break;
    }
    return 0x2744;
}

std::string hexOf(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

// DestroyLayer(p) (Himorogi 0x10005ae0 -> FUN_100085a0) reads [p + 4] first (H:0x100085b6, CMP dword ptr
// [EAX+0x4],0): an access violation where p + 4 (mod 2^32) is no-access for every placement, the first 64 KiB or from
// 0x7fff0000 up (fault.hpp: FLOWERS.exe is not large-address aware). Nothing catches it on the frame thread: A.
bool destroyFaults(uint32_t p) {
    const uint32_t at = p + 4u;
    return at < kUserLow || at >= kUserEnd;
}

// The dword I + off of the window: its value, or that every value it may hold faults DestroyLayer, or why it is
// not known (`cls`). `read`: some byte of it is read after the constructor.
struct HeldDword {
    bool known = false;
    uint32_t value = 0;
    bool faults = false;
    bool read = false;
    std::string readName;  // the first byte's field that is read
    char cls = 'B';
    std::string why;
};
HeldDword heldDword(Game& g, uint32_t off) {
    HeldDword d;
    if (off >= interpSize(g.volume())) {
        d.why = "I+0x" + hexOf(off) + " lies past the interpreter's block (B: the heap's memory after it)";
        return d;
    }
    uint32_t bits = 0, unknown = 0;
    std::string whyB, whyC;
    for (uint32_t k = 0; k < 4; ++k) {
        const InterpByte b = interpByte(g, off + k);
        if (b.read && !d.read) d.readName = b.name;
        d.read = d.read || b.read;
        if (b.known) {
            bits |= uint32_t{b.value} << (8 * k);
        } else {
            unknown |= 0xffu << (8 * k);
            std::string& why = b.cls == 'C' ? whyC : whyB;
            if (why.empty()) why = b.why;
        }
    }
    if (unknown == 0) {
        d.known = true;
        d.value = bits;
        return d;
    }
    // Every value the unknown bytes may give faults: from bits (all unknown 0) up to bits | unknown.
    const uint32_t low = bits, high = bits | unknown;
    if ((low >= 1 && high <= kUserLow - 5) || low >= kUserEnd - 4) {
        d.faults = true;
        d.value = low;
        return d;
    }
    d.cls = whyB.empty() ? 'C' : 'B';
    d.why = whyB.empty() ? whyC : whyB;
    return d;
}

// The interpreter's run of layer pointers A - 8 .. A + 0x73, the same in all four games (EXE: sh 0x100208e3..
// 0x10020952, sa 0x1001d503.., se 0x1001d093.., sp 0x1001d2d3..; state_scene.hpp, state_text.hpp, state_choice.hpp):
// k = -2 the background layer (sh I+0x273c, sa 0x2738, se 0x2718, sp 0x2898), -1 the CG layer, 0..9 the slots, 10 the
// extra picture's layer, 11 the window, 12 its frame, 13 the button bar, 14 the card sheet, 15 the name text layer, 16
// the gauge, 17 the wait cursor strip, 18 the message text layer, 19 the particle sheet, 20 the frame sheet, 21..24
// the option text layers, 25 / 26 the quick save pair, 27 the sprite sheet, 28 the flash layer. The PC replaces any of
// them the same way and runs on. This returns the Layer Nyanroid keeps for slot k, exact: for the dwords Script.dll
// fills with D3D9Font layers (15, 18, 21..26, and 27 / 28 when a menu of seven or eight options stored its layers
// there) the picture Layer beside the font layer (fontSlotPicture), the font layer taken out first. The interface's
// layers and the menu's sheets are made first where Nyanroid has not made them yet: the PC's constructor made them
// before any script ran.
Layer* fontSlotPicture(Game& g, int k);
Layer* layerOfRun(Game& g, int k) {
    SceneState& s = g.scene;
    TextState& t = g.text;
    ChoiceState& c = g.choice;
    if (k >= 0 && k < 10) return &s.slots[static_cast<size_t>(k)];
    switch (k) {
    case -2: return &s.backgroundLayer;
    case -1: return &s.cgLayer;
    case 10: return &s.extra;
    case 11: ensureTextInterface(g); return &t.window;
    case 12: ensureTextInterface(g); return &t.windowFrame;
    case 13: ensureTextInterface(g); return &t.bar;
    case 14: ensureTextInterface(g); return &t.cardSheet;
    case 16: ensureTextInterface(g); return &t.gauge;
    case 17: ensureTextInterface(g); return &t.cursorStrip;
    case 19: loadMenuSheets(g); return &c.particleSheet;
    case 20: loadMenuSheets(g); return &c.frameSheet;
    default: break;
    }
    return fontSlotPicture(g, k);
}

// The run's dwords Script.dll fills with D3D9Font layers: k 15 the name layer (TextState::nameLayer), 18 the message
// layer (TextState::message), 21..24 the option layers (ChoiceState::layers[0..3]), 25 / 26 the quick save pair
// (layers[4] / [5]: the thumbnail button 8 makes for the quick save, or a menu's fifth / sixth option layer; the
// constructor zeroes both and nothing else fills them). Nyanroid keeps the font layer as a TextLayer and, beside it,
// the Layer the PC's pointer becomes when op 9c puts a picture D3D9Layer there (TextState::messagePicture /
// namePicture, ChoiceOptionLayer::picture); the pointer is NULL when neither exists. Op 9c's DestroyLayer (sh
// 0x100208e3..0x10020906) and op 48's (0x100214a0..0x100214c2) test the pointer and destroy whatever it is: the font
// layer goes here, with what Nyanroid keeps of it (the message layer's page record, the name drawn, the option
// layer's position, visible flag and text; the menu's pens and colours stay: they are the menu's arrays), the
// thumbnail too (ChoiceOptionLayer::destroy), and the picture Layer is returned for the caller's destroyLayer, and
// for op 9c's CreateLayer, LoadImageLayer and hide. Every later reader of the dword then meets that picture or NULL
// as the PC's does (state_text.hpp TextState::messagePicture, state_choice.hpp ChoiceOptionLayer::picture: the font
// commands go to D3D9Layer's command function, which ignores them; DestroyLayer where the DLL makes the font layer
// again; the draws while shown; the fan patch's AppendTextA detour: A on NULL, B on a picture; the quick save's
// DrawLayerXYWHAlpha / SaveImageLayerToStream: save_data.cpp quickSave). The same in all four games, at each one's
// offsets: slot 15 at I+0x28dc / 0x275c / 0x277c / 0x2780 (Printemps / Ete / Automne / Hiver), 18 at that + 0xc,
// 21..26 at that + 0x18 + 4 (k - 21). Null for other k.
Layer* fontSlotPicture(Game& g, int k) {
    TextState& t = g.text;
    switch (k) {
    case 15:
        ensureTextInterface(g);
        t.nameLayer.reset();
        t.nameShown.clear();
        return &t.namePicture;
    case 18:
        ensureTextInterface(g);
        t.message.reset();
        t.page.clear();
        return &t.messagePicture;
    default: break;
    }
    if (k == 27 || k == 28) {
        // The sprite sheet's and the flash layer's dwords: a menu of seven or eight options stores its layers there
        // (ChoiceState::layers[6] / [7]); the picture beside is the sheet or the flash.
        g.choice.layers[static_cast<size_t>(k - 21)].dropFont();
        return k == 27 ? &g.scene.sheet : &g.scene.flash;
    }
    if (k < 21 || k > 26) return nullptr;
    ChoiceOptionLayer& l = g.choice.layers[static_cast<size_t>(k - 21)];
    l.dropFont();
    return &l.picture;
}

// The dword's I offset for slot k: A + 4k with the DLL's 32-bit arithmetic (k >= -128).
uint32_t slotDwordAt(Game& g, int k) {
    return slotArray(g.volume()) + static_cast<uint32_t>(k) * 4u;
}

[[noreturn]] void destroyFault(Game& g, const std::string& op, int k, uint32_t value) {
    g.crash(op + "'s slot " + std::to_string(k) + " passes 0x" + hexOf(value) +
            " to DestroyLayer, whose first read [p + 4] (H:0x100085b6) is no-access wherever the game runs: an "
            "access violation: the game ends");
}

// A stray layer at I + off whose pointer the DLL's own code has since stored over (interp_bytes.hpp strayOverwritten:
// a late member's store, a timeGetTime stamp, the reset's zero): all four bytes, the layer is left allocated and
// unreferenced (nothing draws a stray layer) and the dword is the code's, read as any other (true); part of them, the
// dword is part address, part the code's bytes, which DestroyLayer then takes for a layer (B, thrown).
bool strayLost(Game& g, const std::string& where, uint32_t off) {
    const uint8_t m = strayOverwritten(g, off);
    if (m == 0) return false;
    if (m != 0xf) {
        fail(where + "the DLL's own code has stored over part of the pointer of the layer op 9c made at I+0x" +
             hexOf(off) + ", which then holds part of that heap address (B: what DestroyLayer does with it the "
             "binaries do not settle)");
    }
    g.scene.strayLayers.erase(off);
    g.interp().strayStores.erase(off);
    return true;
}

// Op 9c's layer for slot k (after the name's store, the unlock and the path's strlen, sh 0x100208dc..): the run's
// Layer; outside the run, the dword's value: a layer op 9c stored there before (strayLayers: exact, unless the DLL's
// code has stored over its pointer since: strayLost), zero where no code reads the bytes after the constructor (a new
// stray layer: the PC stores its pointer there and runs on, exact; a later store of the DLL's own code over a byte of
// it is recorded, recordStray), a value DestroyLayer faults on (A: the game ends), or else the error and state 6 (B:
// zero over bytes the PC reads later, which then hold a heap address; a non-zero value whose page the binaries do not
// settle; an unknown byte; or the byte view's class).
Layer& spriteCgLayer(Game& g, int k) {
    const std::string op = "op 9c";
    if (k >= -2 && k <= 28) return *layerOfRun(g, k);
    const uint32_t off = slotDwordAt(g, k);
    const std::string where = g.where() + ": " + op + "'s slot " + std::to_string(k) + ": ";
    auto stray = g.scene.strayLayers.find(off);
    if (stray != g.scene.strayLayers.end() && !strayLost(g, where, off)) return stray->second;
    const HeldDword d = heldDword(g, off);
    if (d.faults || (d.known && d.value != 0 && destroyFaults(d.value))) destroyFault(g, op, k, d.value);
    if (!d.known) fail(where + d.why);
    if (d.value != 0) {
        fail(where + "I+0x" + hexOf(off) + " holds 0x" + hexOf(d.value) + ", which DestroyLayer takes for a layer (B: "
             "whether [p + 4] is mapped, and what the call then does, the binaries do not settle)");
    }
    if (d.read) {
        fail(where + "the PC stores the new layer's heap address over I+0x" + hexOf(off) + " (" + d.readName +
             "), which its code reads later (B: a heap address the binaries do not settle)");
    }
    recordStray(g, off);
    return g.scene.strayLayers[off];
}

// Op 48's layer for slot k >= 10 (100214a0..100214c2: p = [A + 4k]; if p, DestroyLayer(p) and [A + 4k] = 0): the
// run's Layer is destroyed (exact; for the dwords holding D3D9Font layers, whatever the slot holds, fontSlotPicture:
// the slot reads NULL after). A slot past the run reaches here when op 48's earlier stores all land (its rectangle
// stores onto S's fields, clearStateDword, and its interpreter stores, the byte view: exact). Past the run, the dword
// as the byte view holds it (heldDword): zero, nothing (the JZ at 100214ae); a layer op 9c made there (strayLayers),
// destroyed and the dword zeroed (exact; strayLost where the DLL's code has stored over its pointer since); a value
// DestroyLayer faults on wherever the game runs (A: the game ends); else the error and state 6 (B: a non-zero value
// whose page the binaries do not settle, an unknown byte, the heap past the block; or the view's class).
void removeLayerAt(Game& g, int k) {
    const std::string op = "op 48";
    if (k <= 28) {
        destroyLayer(*layerOfRun(g, k));
        return;
    }
    const uint32_t off = slotDwordAt(g, k);
    const std::string where = g.where() + ": " + op + "'s slot " + std::to_string(k) + ": ";
    auto stray = g.scene.strayLayers.find(off);
    if (stray != g.scene.strayLayers.end() && !strayLost(g, where, off)) {
        destroyLayer(stray->second);
        storeInterpBytes(g, off, {0, 0, 0, 0}, op + "'s layer store");  // 100214bc: the stray's entry goes with it
        return;
    }
    const HeldDword d = heldDword(g, off);
    if (d.faults || (d.known && d.value != 0 && destroyFaults(d.value))) destroyFault(g, op, k, d.value);
    if (!d.known) fail(where + d.why);
    if (d.value == 0) return;
    fail(where + "I+0x" + hexOf(off) + " holds 0x" + hexOf(d.value) + ", which DestroyLayer takes for a layer (B: "
         "whether [p + 4] is mapped, and what the call then does, the binaries do not settle)");
}

// --- S's other fields as the DLL's bytes (state_scene.hpp stateByte) ---
//
// Each game's layout below the backlog's count and from G's window type on, read from the four DLLs: S's constructor
// (sh FUN_1000a370, sa FUN_1000a040, se FUN_10009e60, sp FUN_10009e40) and Initialize's store after it (the state
// byte: sh 1000c013, sa 1000bb63, se 1000b933, sp 1000b683), the interpreter reset's S stores (FUN_1000bd70: sa
// FUN_1000b8d0, se FUN_1000b700, sp FUN_1000b3e0; FUN_1001cf00's animated-sprite loop, sh 1001d211..1001d344),
// Printemps' FUN_1000b540, and every instruction that names an offset there (the state switch's byte, the menus'
// return state, the fade layer's sites, the CG pan, the overlay slots 0..15 of the screens, op 48 / state 4 / the
// tweens on the rectangles, op b0 / b1 and the animator on the animated sprites, the title / ending flag, op c1).
// Hiver and Automne share their offsets; Ete's and Printemps' head differs, and from the overlays on they lie 0x48
// (Ete) and 0x54 (Printemps) lower.
struct StateLayout {
    uint32_t overlays;  // the overlays' nine arrays of 0x200 bytes (x, y, w, h, source x, y, w, h, alpha; 4 * slot)
    uint32_t rects;     // the nine arrays of 0x28 bytes (SceneState::rect, snapshotMark), then the animated sprites
    uint32_t count;     // the backlog's count: the end of the low part
    uint32_t window;    // G's window type: then three bytes, then (se / sa / sh) the snapshot stack
};
const StateLayout& stateLayout(Volume v) {
    static const StateLayout sh{0x434, 0x1634, 0x1928, 0x423b0};
    static const StateLayout se{0x3ec, 0x15ec, 0x18e0, 0x42368};
    static const StateLayout sp{0x3e0, 0x15e0, 0x18d4, 0x4295c};
    return v == Volume::Printemps ? sp : v == Volume::Ete ? se : sh;
}

// What a byte is.
enum class SK : uint8_t {
    Mem,  // no field of Nyanroid's: SceneState::stateMem
    Effect, FadePointer, FadeAlpha, State, Return, CgX, CgY, CgAlpha, PanDuration,
    Overlay,  // array = which of the nine, index = the slot (0..15)
    Rect,     // array 0..7 SlotRect's fields, 8 the snapshot mark; index = the slot
    SpriteType, SpriteWord, SpriteFrameTime, SpriteAlpha, SpriteLoop, SpriteActive, Logos, SpritePhase, SpriteCounter,
    SpriteTimer,  // a timeGetTime value
    WindowType, ViewFlag1, ViewFlag2, EnterLatch,
};
// Which code stores the byte before any script can run (Printemps' settled bytes, SceneState::stateKnown; and the
// memory the resets zero).
enum : uint8_t {
    kCtor = 1,   // S's constructor (or, for the state byte, Initialize right after it)
    kReset = 2,  // the interpreter reset (FUN_1000bd70, FUN_1001cf00), which the title runs before any script
    kLoad = 4,   // Printemps' FUN_1000b540 (its load screen)
};
struct SSpan {
    uint32_t at, len;
    SK kind;
    uint8_t init;
    const char* what;  // Mem: what lies there
};
// The head, S+0 to the overlays.
// Hiver and Automne: S+0..0x3ff a table of 32 entries (two dwords at 8 * i, then six arrays of 32 dwords from
// S+0x100) that only FUN_1000bd70 names (it zeroes it, 1000be5c..1000bf18); S+0x400 a layer pointer only the
// constructor and FUN_1000bd70 name (it destroys a non-zero one, 1000bec7..1000bed9; nothing stores one); op c1's
// byte; S+0x408 / 0x40c two dwords only FUN_1000bd70 zeroes; the fade layer (FUN_10009980, FUN_10009fc0, FUN_1000bd30,
// the per-frame draw 1000b46d, op 01, the views); the state and return state; six words only the constructor and
// the reset zero (1000a3f8.. / 1000bd9a..); the CG pan (op ae / af / 81, the scene draw).
const SSpan kHeadSh[] = {
    {0x000, 0x400, SK::Mem, kReset, "the table FUN_1000bd70 zeroes"},
    {0x400, 0x4, SK::Mem, kCtor | kReset, "the layer pointer FUN_1000bd70 destroys"},
    {0x404, 0x1, SK::Effect, kCtor | kReset, nullptr},
    {0x405, 0x3, SK::Mem, 0, "bytes no code names"},
    {0x408, 0x8, SK::Mem, kReset, "two dwords FUN_1000bd70 zeroes"},
    {0x410, 0x4, SK::FadePointer, kCtor, nullptr},
    {0x414, 0x4, SK::FadeAlpha, kCtor, nullptr},
    {0x418, 0x1, SK::State, kCtor, nullptr},
    {0x419, 0x1, SK::Return, 0, nullptr},
    {0x41a, 0xc, SK::Mem, kCtor | kReset, "six words only the constructor and the reset zero"},
    {0x426, 0x2, SK::CgX, kCtor | kReset, nullptr},
    {0x428, 0x2, SK::CgY, kCtor | kReset, nullptr},
    {0x42a, 0x2, SK::Mem, 0, "bytes no code names"},
    {0x42c, 0x4, SK::CgAlpha, kCtor | kReset, nullptr},
    {0x430, 0x4, SK::PanDuration, kCtor | kReset, nullptr},
};
// Ete: S+0..0x3bf no code names; S+0x3c0 (a dword) and S+0x3c4 (a byte) only the constructor zeroes (no op c1, no
// table, no layer there in Ete's code); then the fade layer, the state bytes, the six words and the CG pan.
const SSpan kHeadSe[] = {
    {0x000, 0x3c0, SK::Mem, 0, "bytes no code names"},
    {0x3c0, 0x4, SK::Mem, kCtor, "a dword only the constructor zeroes"},
    {0x3c4, 0x1, SK::Mem, kCtor, "a byte only the constructor zeroes"},
    {0x3c5, 0x3, SK::Mem, 0, "bytes no code names"},
    {0x3c8, 0x4, SK::FadePointer, kCtor, nullptr},
    {0x3cc, 0x4, SK::FadeAlpha, kCtor, nullptr},
    {0x3d0, 0x1, SK::State, kCtor, nullptr},
    {0x3d1, 0x1, SK::Return, 0, nullptr},
    {0x3d2, 0xc, SK::Mem, kCtor | kReset, "six words only the constructor and the reset zero"},
    {0x3de, 0x2, SK::CgX, kCtor | kReset, nullptr},
    {0x3e0, 0x2, SK::CgY, kCtor | kReset, nullptr},
    {0x3e2, 0x2, SK::Mem, 0, "bytes no code names"},
    {0x3e4, 0x4, SK::CgAlpha, kCtor | kReset, nullptr},
    {0x3e8, 0x4, SK::PanDuration, kCtor | kReset, nullptr},
};
// Printemps: S+0..0x3bf a table of 80 entries (two dwords at 8 * i, then a dword array from S+0x280) and the layer
// pointer S+0x3c0 and byte S+0x3c4, which only the constructor (1000a023 / 1000a029) and FUN_1000b540 name (it zeroes
// the table and the byte and destroys a non-zero layer: its load screen, 1000ce41, and the teardown); no fade layer.
const SSpan kHeadSp[] = {
    {0x000, 0x3c0, SK::Mem, kLoad, "the table FUN_1000b540 zeroes"},
    {0x3c0, 0x4, SK::Mem, kCtor | kLoad, "the layer pointer FUN_1000b540 destroys"},
    {0x3c4, 0x1, SK::Mem, kCtor | kLoad, "a byte only the constructor and FUN_1000b540 zero"},
    {0x3c5, 0x1, SK::State, kCtor, nullptr},
    {0x3c6, 0x1, SK::Return, 0, nullptr},
    {0x3c7, 0x1, SK::Mem, 0, "a byte no code names"},
    {0x3c8, 0xc, SK::Mem, kCtor | kReset, "six words only the constructor and the reset zero"},
    {0x3d4, 0x2, SK::CgX, kCtor | kReset, nullptr},
    {0x3d6, 0x2, SK::CgY, kCtor | kReset, nullptr},
    {0x3d8, 0x4, SK::CgAlpha, kCtor | kReset, nullptr},
    {0x3dc, 0x4, SK::PanDuration, kCtor | kReset, nullptr},
};
// The animated sprites from their base A (Hiver S+0x179c, Ete S+0x1754, Printemps S+0x1748): type (10 bytes), the
// eight word arrays x, y, w, h, sx, sy, sw, sh (0x14 each), two bytes no code names, frame time, alpha, loop (0x28
// each), active (10), the title's ending flag (S+0x18ca), phase (10), three bytes no code names, counter and timer
// (0x28 each), up to the backlog's count. The constructor zeroes type .. active (sh 1000a43c..1000a4b8), FUN_1001cf00
// every sprite field, FUN_1000bd70 the flag.
const SSpan kSprites[] = {
    {0x000, 0xa, SK::SpriteType, kCtor | kReset, nullptr},
    {0x00a, 0xa0, SK::SpriteWord, kCtor | kReset, nullptr},
    {0x0aa, 0x2, SK::Mem, 0, "bytes no code names"},
    {0x0ac, 0x28, SK::SpriteFrameTime, kCtor | kReset, nullptr},
    {0x0d4, 0x28, SK::SpriteAlpha, kCtor | kReset, nullptr},
    {0x0fc, 0x28, SK::SpriteLoop, kCtor | kReset, nullptr},
    {0x124, 0xa, SK::SpriteActive, kCtor | kReset, nullptr},
    {0x12e, 0x1, SK::Logos, kReset, nullptr},
    {0x12f, 0xa, SK::SpritePhase, kReset, nullptr},
    {0x139, 0x3, SK::Mem, 0, "bytes no code names"},
    {0x13c, 0x28, SK::SpriteCounter, kReset, nullptr},
    {0x164, 0x28, SK::SpriteTimer, kReset, nullptr},
};

// The byte S+off of the low part (off < count) or of the four from the window type: what it is, the field's first
// byte, its size, which array and element.
struct SPlace {
    SK kind = SK::Mem;
    uint32_t start = 0;  // the field's (or the memory span's) S offset
    uint32_t size = 1;   // the field's bytes (a memory span's whole length)
    uint32_t array = 0, index = 0;
    uint8_t init = 0;
    const char* what = nullptr;
};
SPlace fromSpans(const SSpan* spans, size_t n, uint32_t base, uint32_t off) {
    for (size_t k = 0; k < n; ++k) {
        const SSpan& sp = spans[k];
        if (off < base + sp.at || off >= base + sp.at + sp.len) continue;
        SPlace p;
        p.kind = sp.kind;
        p.init = sp.init;
        p.what = sp.what;
        const uint32_t rel = off - base - sp.at;
        uint32_t size = sp.len;
        switch (sp.kind) {
        case SK::SpriteType: case SK::SpriteActive: case SK::SpritePhase: size = 1; break;
        case SK::SpriteWord: size = 2; p.array = rel / 0x14; break;
        case SK::SpriteFrameTime: case SK::SpriteAlpha: case SK::SpriteLoop: case SK::SpriteCounter:
        case SK::SpriteTimer: size = 4; break;
        default: break;
        }
        const uint32_t inArray = sp.kind == SK::SpriteWord ? rel % 0x14 : rel;
        p.index = sp.kind == SK::Mem ? 0 : inArray / size;
        p.start = off - (sp.kind == SK::Mem ? rel : inArray % size);
        p.size = sp.kind == SK::Mem ? sp.len : size;
        return p;
    }
    return SPlace{};  // (the tables tile their parts)
}
SPlace stateField(Volume v, uint32_t off) {
    const StateLayout& l = stateLayout(v);
    SPlace p;
    if (off >= l.window) {
        // The window type, then the view flags and the Enter latch (sh 0x423b0..3, se 0x42368..b); Printemps has one
        // view flag (0x4295d), the latch at 0x4295e and a byte no code names. The constructor stores the latch (sh
        // 1000a579, se / sp likewise), FUN_1000bd70 the rest and the latch.
        static constexpr SK kNewer[] = {SK::WindowType, SK::ViewFlag1, SK::ViewFlag2, SK::EnterLatch};
        static constexpr SK kSp[] = {SK::WindowType, SK::ViewFlag1, SK::EnterLatch, SK::Mem};
        p.kind = (v == Volume::Printemps ? kSp : kNewer)[off - l.window];
        p.start = off;
        p.init = p.kind == SK::EnterLatch ? kCtor | kReset : p.kind == SK::Mem ? 0 : kReset;
        p.what = p.kind == SK::Mem ? "a byte no code names" : nullptr;
        return p;
    }
    if (off < l.overlays) {
        if (v == Volume::Printemps) return fromSpans(kHeadSp, std::size(kHeadSp), 0, off);
        if (v == Volume::Ete) return fromSpans(kHeadSe, std::size(kHeadSe), 0, off);
        return fromSpans(kHeadSh, std::size(kHeadSh), 0, off);
    }
    if (off < l.rects) {
        // The overlays: slots 0..15 of each array (the constructor zeroes them, 1000a3b0..1000a3f0); the rest of the
        // 0x200 bytes no code names (every screen's slot is a constant 0..15).
        const uint32_t rel = off - l.overlays;
        if (rel % 0x200 < 0x40) {
            p.kind = SK::Overlay;
            p.array = rel / 0x200;
            p.index = rel % 0x200 / 4;
            p.start = off & ~3u;
            p.size = 4;
            p.init = kCtor;
            return p;
        }
        p.start = off - (rel % 0x200 - 0x40);
        p.size = 0x1c0;
        p.what = "an overlay array's bytes past the 16 slots, which no code names";
        return p;
    }
    if (off < l.rects + 0x168) {
        // The rectangles' eight arrays (the constructor zeroes them, 1000a453..1000a46d) and the snapshot marks
        // (no code before a snapshot or, in Printemps, a load stores them).
        const uint32_t rel = off - l.rects;
        p.kind = SK::Rect;
        p.array = rel / 0x28;
        p.index = rel % 0x28 / 4;
        p.start = off & ~3u;
        p.size = 4;
        p.init = p.array < 8 ? kCtor : 0;
        return p;
    }
    return fromSpans(kSprites, std::size(kSprites), l.rects + 0x168, off);
}

// The index of S+off in SceneState::stateMem / stateKnown: the low part, then the four bytes from the window type.
size_t memIndex(const StateLayout& l, uint32_t off) { return off < l.count ? off : l.count + (off - l.window); }

// A field's value as the DLL holds it (its low `size` bytes) and its store.
uint32_t fieldGet(const Game& g, const SPlace& p) {
    const SceneState& s = g.scene;
    const auto i = static_cast<size_t>(p.index);
    const AnimatedSprite* a = p.kind >= SK::SpriteType && p.kind <= SK::SpriteTimer && p.kind != SK::Logos
                                  ? &g.anim.sprite[i] : nullptr;
    switch (p.kind) {
    case SK::Effect: return g.effectFlag;
    case SK::FadeAlpha: return static_cast<uint32_t>(g.fadeLayer.alpha);
    case SK::State: return g.state();
    case SK::Return: return g.returnState();
    case SK::CgX: return s.cgX;
    case SK::CgY: return s.cgY;
    case SK::CgAlpha: return static_cast<uint32_t>(s.cgAlpha);
    case SK::PanDuration: return static_cast<uint32_t>(s.panDuration);
    case SK::Overlay: {
        const Overlay& o = g.overlays[i];
        const int32_t f[9] = {o.dstX, o.dstY, o.dstW, o.dstH, o.srcX, o.srcY, o.srcW, o.srcH, o.alpha};
        return static_cast<uint32_t>(f[p.array]);
    }
    case SK::Rect: {
        const SlotRect& r = s.rect[i];
        const int32_t f[9] = {r.x, r.y, r.w, r.h, r.sx, r.sy, r.sw, r.sh, s.snapshotMark[i]};
        return static_cast<uint32_t>(f[p.array]);
    }
    case SK::SpriteType: return a->type;
    case SK::SpriteWord: {
        const int16_t f[8] = {a->x, a->y, a->w, a->h, a->sx, a->sy, a->sw, a->sh};
        return static_cast<uint16_t>(f[p.array]);
    }
    case SK::SpriteFrameTime: return a->frameTime;
    case SK::SpriteAlpha: return static_cast<uint32_t>(a->alpha);
    case SK::SpriteLoop: return a->loop;
    case SK::SpriteActive: return a->active;
    case SK::Logos: return g.logosAfterEnding;
    case SK::SpritePhase: return a->phase;
    case SK::SpriteCounter: return static_cast<uint32_t>(a->counter);
    case SK::SpriteTimer: return a->timer;
    case SK::WindowType: return g.text.windowType;
    case SK::ViewFlag1: return g.viewFlag1;
    case SK::ViewFlag2: return g.viewFlag2;
    case SK::EnterLatch: return g.enterLatch();
    case SK::Mem: case SK::FadePointer: break;
    }
    return 0;
}
void fieldSet(Game& g, const SPlace& p, uint32_t v) {
    SceneState& s = g.scene;
    const auto i = static_cast<size_t>(p.index);
    AnimatedSprite* a = p.kind >= SK::SpriteType && p.kind <= SK::SpriteTimer && p.kind != SK::Logos
                            ? &g.anim.sprite[i] : nullptr;
    const auto s32 = static_cast<int32_t>(v);
    const auto b = static_cast<uint8_t>(v);
    switch (p.kind) {
    case SK::Effect: g.effectFlag = b; break;
    case SK::FadeAlpha: g.fadeLayer.alpha = s32; break;
    case SK::State: g.setState(b); break;
    case SK::Return: g.setReturnState(b); break;
    case SK::CgX: s.cgX = static_cast<uint16_t>(v); break;
    case SK::CgY: s.cgY = static_cast<uint16_t>(v); break;
    case SK::CgAlpha: s.cgAlpha = s32; break;
    case SK::PanDuration: s.panDuration = s32; break;
    case SK::Overlay: {
        Overlay& o = g.overlays[i];
        int32_t* f[9] = {&o.dstX, &o.dstY, &o.dstW, &o.dstH, &o.srcX, &o.srcY, &o.srcW, &o.srcH, &o.alpha};
        *f[p.array] = s32;
        break;
    }
    case SK::Rect: {
        SlotRect& r = s.rect[i];
        int32_t* f[9] = {&r.x, &r.y, &r.w, &r.h, &r.sx, &r.sy, &r.sw, &r.sh, &s.snapshotMark[i]};
        *f[p.array] = s32;
        break;
    }
    case SK::SpriteType: a->type = b; break;
    case SK::SpriteWord: {
        int16_t* f[8] = {&a->x, &a->y, &a->w, &a->h, &a->sx, &a->sy, &a->sw, &a->sh};
        *f[p.array] = static_cast<int16_t>(v);
        break;
    }
    case SK::SpriteFrameTime: a->frameTime = v; break;
    case SK::SpriteAlpha: a->alpha = s32; break;
    case SK::SpriteLoop: a->loop = v; break;
    case SK::SpriteActive: a->active = b; break;
    case SK::Logos: g.logosAfterEnding = b; break;
    case SK::SpritePhase: a->phase = b; break;
    case SK::SpriteCounter: a->counter = s32; break;
    case SK::SpriteTimer: a->timer = v; break;
    case SK::WindowType: g.text.windowType = b; break;
    case SK::ViewFlag1: g.viewFlag1 = b; break;
    case SK::ViewFlag2: g.viewFlag2 = b; break;
    case SK::EnterLatch: g.setEnterLatch(b); break;
    case SK::Mem: case SK::FadePointer: break;
    }
}

std::string sName(uint32_t off) { return "S+0x" + hexOf(off); }

// Whether the PC's byte S+off is settled (not the heap's): SceneState::stateKnown, and the return state's first store.
bool settled(const Game& g, const StateLayout& l, const SPlace& p, uint32_t off) {
    if (g.scene.stateKnown[memIndex(l, off)]) return true;
    return p.kind == SK::Return && g.returnStateStored();
}
[[noreturn]] void heapByte(const Game& g, uint32_t off) {
    fail(g.where() + ": " + sName(off) + " is a byte in the first 0x1000 of Printemps' state block no code has stored "
         "yet (B: the heap's byte, which a free block's links, a freed block or a commit's header may hold; no "
         "memset)");
}

// The fade layer's pointer (Hiver / Automne S+0x410, Ete S+0x3c8) as a dword: a layer's heap address (fadeLayer.
// present), a number a script stored (fadeLayerWild), partly both after a one-byte store (fadeLayerHeapBytes), or 0.
// Byte k is a known number unless it is (part of) the heap address.
bool fadeByteKnown(const Game& g, uint32_t k) {
    return !g.fadeLayer.present && !(g.fadeLayerHeapBytes & (1u << k));
}
// A store over the whole pointer: 0 leaves no layer (the old one, if any, leaked: nothing destroys it or draws it
// again; the next clear or creation finds the pointer null, exact); another value is a number the DLL's next use
// of the pointer passes to Himorogi (wildFadeLayerUse).
void storeFadePointer(Game& g, uint32_t v) {
    g.fadeLayer.present = false;
    g.fadeLayerHeapBytes = 0;
    g.fadeLayerWild = v;
}

uint8_t lowByte(const Game& g, uint32_t off) {
    const StateLayout& l = stateLayout(g.volume());
    const SPlace p = stateField(g.volume(), off);
    if (!settled(g, l, p, off)) heapByte(g, off);
    switch (p.kind) {
    case SK::Mem: return g.scene.stateMem[memIndex(l, off)];
    case SK::FadePointer:
        if (!fadeByteKnown(g, off - p.start)) {
            fail(g.where() + ": " + sName(off) + " is a byte of the black fade layer's pointer, a heap address (B: the "
                 "heap's layout decides it)");
        }
        return static_cast<uint8_t>(g.fadeLayerWild >> (8 * (off - p.start)));
    case SK::SpriteTimer:
        // The reset's zero and a byte a script stored are exact; the animator's timeGetTime value is not.
        if (g.anim.sprite[p.index].timerClock && !(g.anim.sprite[p.index].timerStored & (1u << (off - p.start)))) {
            fail(g.where() + ": " + sName(off) + " is animated sprite " + std::to_string(p.index) + "'s timer, a "
                 "timeGetTime value the animator stored (B: Nyanroid's clock is its own, not the PC's timeGetTime, so "
                 "the value is unknown)");
        }
        break;
    default: break;
    }
    return static_cast<uint8_t>(fieldGet(g, p) >> (8 * (off - p.start)));
}

void setLowByte(Game& g, uint32_t off, uint8_t value) {
    const StateLayout& l = stateLayout(g.volume());
    const SPlace p = stateField(g.volume(), off);
    const uint32_t shift = 8 * (off - p.start);
    switch (p.kind) {
    case SK::Mem:
        g.scene.stateMem[memIndex(l, off)] = value;
        break;
    case SK::FadePointer:
        // One byte of the pointer: the number with the byte replaced; over a layer's heap address, the layer is no
        // longer what the pointer names (leaked) and its other bytes stay the address's (fadeLayerHeapBytes), so the
        // next use passes a number partly the heap's (wildFadeLayerUse).
        if (g.fadeLayer.present) {
            g.fadeLayer.present = false;
            g.fadeLayerWild = 0;
            g.fadeLayerHeapBytes = 0xf;
        }
        g.fadeLayerHeapBytes = static_cast<uint8_t>(g.fadeLayerHeapBytes & ~(1u << (off - p.start)));
        g.fadeLayerWild = (g.fadeLayerWild & ~(0xffu << shift)) | (uint32_t{value} << shift);
        break;
    case SK::SpriteTimer: {
        // Exact (the byte replaced); the animator's next time measured from the timer is B (AnimatedSprite::
        // timerStored), unless its next timeGetTime store comes first.
        AnimatedSprite& a = g.anim.sprite[p.index];
        a.timer = (a.timer & ~(0xffu << shift)) | (uint32_t{value} << shift);
        a.timerStored = static_cast<uint8_t>(a.timerStored | (1u << (off - p.start)));
        break;
    }
    default: {
        // A field's byte, the field's other bytes as they are. (In Printemps a field may hold heap bytes beside it, the
        // ninth rectangle array's: those stay unsettled, read as B through this view; the field's value Nyanroid keeps
        // has 0 for them, which only the save writer copies, as it copies the array's never-stored bytes.)
        const uint32_t mask = 0xffu << shift;
        fieldSet(g, p, (fieldGet(g, p) & ~mask) | (uint32_t{value} << shift));
        break;
    }
    }
    g.scene.stateKnown[memIndex(l, off)] = 1;
}

// S+off's byte for any offset inside S outside the name and backlog blocks.
uint8_t otherStateByte(const Game& g, uint32_t off) {
    const StateLayout& l = stateLayout(g.volume());
    if (off < l.window + 4) return lowByte(g, off);  // (below the count, or the four bytes from the window type)
    return snapshotByte(g, off - (l.window + 4));
}
void setOtherStateByte(Game& g, uint32_t off, uint8_t value) {
    const StateLayout& l = stateLayout(g.volume());
    if (off < l.window + 4) return setLowByte(g, off, value);
    setSnapshotByte(g, off - (l.window + 4), value);
}

// The S offset of name block byte `at` (signed), or -1 past S's ends.
int64_t stateOffset(const Game& g, int64_t at) {
    const DllLayout& d = dllLayout(g.volume());
    const int64_t off = int64_t{nameBlock(g.volume()).base} + at;
    return off >= 0 && off < int64_t{d.stateSize} ? off : -1;
}

// Op 48's zero store of a dword at S + off (its rectangle stores, sh 0x10021453..0x10021484): one MOV of 0 onto S's
// dword there, through the state block's view (nameDword), exact as the PC stores it. Op 48 stores into the first
// eight of the nine arrays of ten dwords from the first rectangle array R (Hiver / Automne S+0x1634, Ete S+0x15ec,
// Printemps S+0x15e0: x, y, w, h, source x, y, w, h; the ninth is the snapshot mark): slot k's store into array a
// (0..7) is R + 0x28a + 4k. The animated sprites start at R + 0x168 and the backlog's count lies at R + 0x2f4, so from
// slot 20 (array 7) up to slot 90 (array 0) the stores first reach the animated sprites, and from slot 119 (array 7)
// up to slot 189 (array 0) the backlog's count and then its columns.
void clearStateDword(Game& g, uint32_t off) {
    setNameDword(g, static_cast<uint32_t>(int64_t{off} - nameBlock(g.volume()).base), 0);
}

// A layer pointer dword of S's memory that only the resets destroy (Hiver / Automne S+0x400 in FUN_1000bd70, Printemps
// S+0x3c0 in FUN_1000b540): `if (p) { DestroyLayer(p); p = 0; }`. No code of the game's stores a layer there, so a
// non-zero value is a number a script stored: DestroyLayer reads [p + 4] first (destroyFaults: A), else what the call
// does with the bytes there the binaries do not settle (B).
void destroyStoredLayer(Game& g, uint32_t off, const char* site) {
    const StateLayout& l = stateLayout(g.volume());
    uint32_t p = 0;
    for (uint32_t k = 0; k < 4; ++k) {
        if (!g.scene.stateKnown[memIndex(l, off + k)]) heapByte(g, off + k);
        p |= uint32_t{g.scene.stateMem[memIndex(l, off + k)]} << (8 * k);
    }
    if (p == 0) return;
    if (destroyFaults(p)) {
        g.crash(std::string(site) + " passes " + sName(off) + "'s 0x" + hexOf(p) + " to DestroyLayer, whose first read "
                "[p + 4] (H:0x100085b6) is no-access wherever the game runs: an access violation: the game ends");
    }
    fail(g.where() + ": " + site + " passes " + sName(off) + "'s 0x" + hexOf(p) + " to DestroyLayer (B: whether [p + "
         "4] is mapped, and what the call then does, the binaries do not settle)");
}
// The memory and settled bytes a reset's zero stores leave.
void zeroState(Game& g, uint32_t off, uint32_t len) {
    const StateLayout& l = stateLayout(g.volume());
    for (uint32_t k = 0; k < len; ++k) {
        g.scene.stateMem[memIndex(l, off + k)] = 0;
        g.scene.stateKnown[memIndex(l, off + k)] = 1;
    }
}
// Every byte whose span `init` names (kReset, kLoad) settled, its memory zeroed (the fields are their parts' own
// resets').
void settleBy(Game& g, uint8_t init) {
    const StateLayout& l = stateLayout(g.volume());
    for (uint32_t off = 0; off < l.window + 4; off = off + 1 == l.count ? l.window : off + 1) {
        const SPlace p = stateField(g.volume(), off);
        if (!(p.init & init)) continue;
        if (p.kind == SK::Mem) g.scene.stateMem[memIndex(l, off)] = 0;
        g.scene.stateKnown[memIndex(l, off)] = 1;
    }
}

}  // namespace

void drawRunXYWHAlpha(Game& g, int k, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx, int32_t sy,
                      int32_t sw, int32_t sh, int32_t alpha) {
    ChoiceOptionLayer& l = g.choice.layers[static_cast<size_t>(k - 21)];
    if (!l.layer) {
        drawLayerXYWHAlpha(g, k == 27 ? g.scene.sheet : g.scene.flash, dx, dy, dw, dh, sx, sy, sw, sh, alpha);
        return;
    }
    // The menu's font layer there: D3D9Font keeps D3D9Layer's +0x40 (the visible test, Himorogi 0x10005cf2) and +0x44
    // (the alpha's low byte, L:0x100014a0); its draw slot +0x5c calls the saved D3D9Layer draw (draw-font.md 2), so its
    // texture is drawn as any layer's.
    if (!l.visible) return;
    l.alpha = static_cast<uint8_t>(alpha);
    g.drawLayer(l.layer->source(), dx, dy, dw, dh, sx, sy, sw, sh, l.alpha);
}

bool runSlotHolds(Game& g, int k) {
    TextState& t = g.text;
    switch (k) {
    case 15: ensureTextInterface(g); return t.nameLayer != nullptr || t.namePicture.exists;
    case 18: ensureTextInterface(g); return t.message != nullptr || t.messagePicture.exists;
    default: break;
    }
    if (k >= 21 && k <= 28) {
        const ChoiceOptionLayer& l = g.choice.layers[static_cast<size_t>(k - 21)];
        if (l.layer || l.thumbnail) return true;
        return k == 27 ? g.scene.sheet.exists : k == 28 ? g.scene.flash.exists : l.picture.exists;
    }
    return layerOfRun(g, k)->exists;
}

void clearRunSlot(Game& g, int k) {
    // As op 48's `p = 0` after its DestroyLayer (which only frees): Nyanroid's layers keep nothing a leak would.
    if (k == 15 || k == 18 || (k >= 21 && k <= 28)) {
        fontSlotPicture(g, k)->reset();
        return;
    }
    layerOfRun(g, k)->reset();
}

// The tween ops on the layer run (state_scene.hpp). The dwords holding D3D9Font layers (15, 18, 21..26, and 27 / 28
// while a menu of seven or eight options keeps its seventh / eighth layer there, ChoiceState::layers[6] / [7]) hold
// the font layer, else the quick save's thumbnail (26: never), else the picture op 9c put there (27 / 28: the sprite
// sheet, the flash layer), else NULL (fontSlotPicture); a D3D9Font layer answers +0x34 / +0x38 / +0x3c through the
// D3D9Layer functions it keeps (draw-font.md 2: its CreateLayer size, its visible flag), as the sprite and flash draws
// reach its +0x5c (drawRunXYWHAlpha). Nothing is taken out of the dword: the font layer stays where it is. The message
// and name layers have no flag of Nyanroid's: nothing in the four DLLs hides them, so a +0x3c(1) on them changes
// nothing; nor does it on the thumbnail (filled with 0, and destroyed by the quick save that draws it).
int32_t runLayerSize(Game& g, int k, bool height) {
    TextState& t = g.text;
    auto of = [&](const Layer& l) { return l.exists ? (height ? l.height : l.width) : 0; };
    auto font = [&](const TextLayer& f) { return height ? f.height() : f.width(); };
    if (k == 15 || k == 18) {
        ensureTextInterface(g);
        const std::shared_ptr<TextLayer>& f = k == 15 ? t.nameLayer : t.message;
        return f ? font(*f) : of(k == 15 ? t.namePicture : t.messagePicture);
    }
    if (k >= 21 && k <= 28) {
        const ChoiceOptionLayer& l = g.choice.layers[static_cast<size_t>(k - 21)];
        if (l.layer) return font(*l.layer);
        if (l.thumbnail) return height ? 0x50 : 0x8e;  // button 8's CreateLayer (FUN_1003e240)
        return of(optionPicture(g, k - 21));  // (27 / 28: the sprite sheet, the flash layer)
    }
    return of(*layerOfRun(g, k));
}

void showRunLayer(Game& g, int k) {
    TextState& t = g.text;
    if (k == 15 || k == 18) {
        ensureTextInterface(g);
        if (!(k == 15 ? t.nameLayer : t.message)) setLayerVisible(k == 15 ? t.namePicture : t.messagePicture, true);
        return;
    }
    if (k >= 21 && k <= 28) {
        ChoiceOptionLayer& l = g.choice.layers[static_cast<size_t>(k - 21)];
        if (l.layer) l.visible = true;
        else if (!l.thumbnail) setLayerVisible(optionPicture(g, k - 21), true);
        return;
    }
    setLayerVisible(*layerOfRun(g, k), true);
}

void destroyRunLayer(Game& g, int k) { removeLayerAt(g, k); }

void clearRunSlotName(Game& g, int k, const char* site) {
    storeName(g, slotAt(nameBlock(g.volume()), k), 0x80, std::string(), site);
}

void SceneState::constructState(Volume v) {
    const StateLayout& l = stateLayout(v);
    stateMem.assign(l.count + 4, 0);
    // Hiver, Ete, Automne: S's fresh pages, every byte 0. Printemps: 0 from S+kPrintempsHeapBytes on (fresh pages
    // too); below it the constructor's and Initialize's stores only (stateKnown's comment, INFERRED).
    stateKnown.assign(l.count + 4, 1);
    if (v != Volume::Printemps) return;
    for (uint32_t off = 0; off < kPrintempsHeapBytes && off < l.count; ++off) {
        if (!(stateField(v, off).init & kCtor)) stateKnown[memIndex(l, off)] = 0;
    }
}

uint8_t stateByte(const Game& g, uint32_t sOffset) {
    const NameBlock& b = nameBlock(g.volume());
    return nameByte(g, static_cast<uint32_t>(int64_t{sOffset} - b.base));
}

void setStateByte(Game& g, uint32_t sOffset, uint8_t value) {
    const NameBlock& b = nameBlock(g.volume());
    setNameByte(g, static_cast<uint32_t>(int64_t{sOffset} - b.base), value);
}

bool stateSettled(const Game& g, uint32_t sOffset) {
    // (S's other bytes, the name block, the backlog block and the snapshot stack, are every one settled.)
    const StateLayout& l = stateLayout(g.volume());
    if (!(sOffset < l.count || (sOffset >= l.window && sOffset < l.window + 4))) return true;
    return settled(g, l, stateField(g.volume(), sOffset), sOffset);
}

void wildFadeLayerUse(Game& g, bool draw, const std::string& site) {
    // The caller's null test of the pointer (the draw 1000b442, FUN_1000bd30 1000bd36), then DrawLayerXYWHAlpha
    // (Himorogi 0x10005ce0) reads [p + 0x40] first (0x10005cf2, the visible test's method), after the target's null
    // test; DestroyLayer [p + 4] (destroyFaults). An address in the first 64 KiB or from 0x7fff0000 up is no-access
    // wherever the game runs (A); another's page the binaries do not settle (B). With bytes of the heap address left
    // in the pointer, every value they may take: A when each one faults, else B (a null one skips the call).
    const uint32_t d = draw ? 0x40u : 4u;
    const std::string call = draw ? "DrawLayerXYWHAlpha, whose first read [p + 0x40] (H:0x10005cf2)"
                                  : "DestroyLayer, whose first read [p + 4] (H:0x100085b6)";
    auto faults = [&](uint32_t p) { return p != 0 && (p + d < kUserLow || p + d >= kUserEnd); };
    const uint8_t heap = g.fadeLayerHeapBytes;
    std::string what = "the 0x" + hexOf(g.fadeLayerWild) + " a script stored over the fade layer's pointer";
    bool all = faults(g.fadeLayerWild);
    if (heap != 0) {
        what = "the fade layer's pointer, bytes of it a script's (0x" + hexOf(g.fadeLayerWild) + ") and the others its "
               "layer's heap address,";
        // The unknown bytes' values (at most three bytes: one was stored), stopping at the first that does not fault.
        uint32_t spots[4] = {}, n = 0;
        for (uint32_t k = 0; k < 4; ++k)
            if (heap & (1u << k)) spots[n++] = k;
        all = true;
        for (uint64_t x = 0; all && x < (uint64_t{1} << (8 * n)); ++x) {
            uint32_t p = g.fadeLayerWild;
            for (uint32_t i = 0; i < n; ++i) p |= static_cast<uint32_t>((x >> (8 * i)) & 0xff) << (8 * spots[i]);
            all = faults(p);
        }
    }
    if (all) {
        g.crash(site + " passes " + what + " to " + call + " is no-access wherever the game runs: an access "
                "violation: the game ends");
    }
    fail(g.where() + ": " + site + " passes " + what + " to " + call + " (B: whether that page is mapped, and what the "
         "call then does, the binaries do not settle)");
}

void resetStateFields(Game& g) {
    // FUN_1000bd70 (Hiver; sa FUN_1000b8d0, se FUN_1000b700, sp FUN_1000b3e0) and FUN_1001cf00's sprite loop: their
    // zero stores on S's memory (Hiver / Automne the table S+0..0x3ff, 1000be5c..1000bf18, the dwords S+0x408 /
    // 0x40c, 1000bec1 / 1000bec7, and the six words S+0x41a.., 1000bd9a..; Ete and Printemps the six words), with the
    // fields they settle; Hiver and Automne destroy the layer S+0x400 first when it is not zero (1000becd..1000bee6).
    if (g.volume() == Volume::Hiver || g.volume() == Volume::Automne) {
        destroyStoredLayer(g, 0x400, "the interpreter reset (FUN_1000bd70)");
        zeroState(g, 0x400, 4);
    }
    settleBy(g, kReset);
}

void clearPrintempsTables(Game& g) {
    // sp FUN_1000b540 (1000b57b..1000b5af): S+0..0x3bf zeroed, then the layer S+0x3c0 destroyed when it is not zero
    // and zeroed, then S+0x3c4 = 0. (The two objects it frees first are .data's, globals.cpp.)
    if (g.volume() != Volume::Printemps) return;
    zeroState(g, 0, 0x3c0);
    destroyStoredLayer(g, 0x3c0, "the load screen's FUN_1000b540");
    zeroState(g, 0x3c0, 5);
}

void settleState(Game& g, uint32_t sOffset, uint32_t len) {
    const StateLayout& l = stateLayout(g.volume());
    for (uint32_t k = 0; k < len; ++k) {
        const uint32_t off = sOffset + k;
        if (off < l.count || (off >= l.window && off < l.window + 4)) g.scene.stateKnown[memIndex(l, off)] = 1;
    }
}

uint8_t nameByte(const Game& g, uint32_t at) {
    const NameBlock& b = nameBlock(g.volume());
    const int64_t signedAt = static_cast<int32_t>(at);
    if (signedAt < -kBacklogBelow || signedAt >= int64_t{b.end}) {
        // S's other fields (below the backlog's count, from G's window type on), or past S (B).
        const int64_t off = stateOffset(g, signedAt);
        if (off < 0) pastStateBlock(g, signedAt, "name block byte " + std::to_string(signedAt));
        return otherStateByte(g, static_cast<uint32_t>(off));
    }
    if (signedAt < 0) {
        if (signedAt < -0x30000) {
            const uint32_t count = static_cast<uint32_t>(g.text.backlogCount);
            return static_cast<uint8_t>(count >> (8 * (signedAt + kBacklogBelow)));
        }
        size_t i = 0;
        const std::string& column = backlogColumn(const_cast<TextState&>(g.text), signedAt, i);
        return rawByte(column, i);
    }
    if (at < b.vars) {
        size_t i = 0;
        const std::string& buffer = *nameBuffer(const_cast<SceneState&>(g.scene), b, at, i);
        return rawByte(buffer, i);
    }
    if (at < b.tables) {
        const uint32_t v = static_cast<uint32_t>(g.var(static_cast<uint8_t>((at - b.vars) / 4)));
        return static_cast<uint8_t>(v >> (8 * ((at - b.vars) % 4)));
    }
    return g.scene.tables[at - b.tables];
}

void setNameByte(Game& g, uint32_t at, uint8_t value) {
    const NameBlock& b = nameBlock(g.volume());
    const int64_t signedAt = static_cast<int32_t>(at);
    if (signedAt < -kBacklogBelow || signedAt >= int64_t{b.end}) {  // as above
        const int64_t off = stateOffset(g, signedAt);
        if (off < 0) pastStateBlock(g, signedAt, "name block byte " + std::to_string(signedAt));
        return setOtherStateByte(g, static_cast<uint32_t>(off), value);
    }
    if (signedAt < 0) {  // the backlog block, as above
        if (signedAt < -0x30000) {
            const uint32_t shift = static_cast<uint32_t>(8 * (signedAt + kBacklogBelow));
            const uint32_t count = static_cast<uint32_t>(g.text.backlogCount);
            g.text.backlogCount = static_cast<int32_t>((count & ~(0xffu << shift)) | (uint32_t{value} << shift));
            return;
        }
        size_t i = 0;
        std::string& column = backlogColumn(g.text, signedAt, i);
        setRawByte(column, i, value);
        return;
    }
    if (at < b.vars) {
        size_t i = 0;
        std::string& buffer = *nameBuffer(g.scene, b, at, i);
        setRawByte(buffer, i, value);
        return;
    }
    if (at < b.tables) {
        int32_t& var = g.var(static_cast<uint8_t>((at - b.vars) / 4));
        const uint32_t shift = 8 * ((at - b.vars) % 4);
        var = static_cast<int32_t>((static_cast<uint32_t>(var) & ~(0xffu << shift)) | (uint32_t{value} << shift));
        return;
    }
    g.scene.tables[at - b.tables] = value;
}

uint32_t nameDword(const Game& g, uint32_t at) {
    // The four bytes one MOV reads (little endian); a store between them cannot happen (one instruction).
    uint32_t v = 0;
    for (uint32_t k = 0; k < 4; ++k) v |= uint32_t{nameByte(g, at + k)} << (8 * k);
    return v;
}

void setNameDword(Game& g, uint32_t at, uint32_t value) {
    // One MOV: its four bytes replace whole fields (every field of S is 1, 2 or 4 bytes at its own alignment, and the
    // dword is aligned), so in S's low part none of them keeps a heap byte (Printemps) and the fade layer's pointer is
    // replaced as a whole (its old value, a heap address or not, is gone).
    const int64_t off = stateOffset(g, static_cast<int32_t>(at));
    const StateLayout& l = stateLayout(g.volume());
    if (off >= 0 && (off < l.count || (off >= l.window && off < l.window + 4))) {
        const auto o = static_cast<uint32_t>(off);
        const SPlace p = stateField(g.volume(), o);
        if (p.kind == SK::FadePointer) {
            storeFadePointer(g, value);
            return;
        }
        settleState(g, o, 4);
    }
    for (uint32_t k = 0; k < 4; ++k) setNameByte(g, at + k, static_cast<uint8_t>(value >> (8 * k)));
}

void storeName(Game& g, int64_t at, uint32_t clear, const std::string& bytes, const char* site) {
    const DllLayout& d = dllLayout(g.volume());
    const NameBlock& b = nameBlock(g.volume());
    const int64_t reach = at + static_cast<int64_t>(std::max<size_t>(clear, bytes.size()));
    if (int64_t{b.base} + reach > int64_t{d.stateSize}) {
        // A signed slot byte reaches at most slot 127 (G+0x3592c + 0xff, sp G+0x398d8 + 0xff), inside the tables; only
        // a loader name of over 0x10500 bytes (a strlen run on through a save blob's or the snapshot stack's fields)
        // stores on past them, over G's window type and the snapshot stack (stateByte, exact); one that runs past S's
        // end stores into the heap's memory after it (B: its first byte past S, which may be mapped wherever S sits).
        // Nothing is stored.
        pastStateBlock(g, int64_t{d.stateSize} - b.base, std::string(site) + " runs past the state block;");
    }
    // Below the background name lies the backlog block (setNameByte): a slot byte below -1 stores into the voice
    // column's last lines (Hiver -2 is line 255's second half, -128 line 192's; Printemps -2 line 255, -128 line 129)
    // and runs on into the next lines and the background name, exactly, and the PC runs on. A signed slot byte
    // reaches at most 0x3f80 bytes below the background name (slot -128; Printemps 0x7f00), so never the name and
    // text columns or the count, which setNameByte keeps as bytes all the same. Past the tables every byte of G's
    // window type and the snapshot stack takes the store as on the PC (stateByte).
    for (uint32_t i = 0; i < clear; ++i) setNameByte(g, static_cast<uint32_t>(at + i), 0);
    for (size_t i = 0; i < bytes.size(); ++i)
        setNameByte(g, static_cast<uint32_t>(at + static_cast<int64_t>(i)), static_cast<uint8_t>(bytes[i]));
}

std::string readName(const Game& g, uint32_t at) {
    std::string name;
    for (uint8_t c; (c = nameByte(g, at)) != 0; ++at) name += static_cast<char>(c);
    return name;
}

bool named(const Game& g, uint32_t at) { return nameByte(g, at) != 0; }

// --- Himorogi's layer exports (state_scene.hpp) ---

void createLayer(Layer& layer, int width, int height) {
    // CreateLayer(NULL or L"D3D9Layer", 0, 0, w, h): Script.dll makes a default layer when
    // GetBufferingMode() is 1..2, a D3D9Layer when it is 3 and none otherwise (the helper FUN_1003e240 and
    // its inline copies). Nyanroid always has a layer: L:InstantiationLayer 0x10001170 (+0x24(0, 0), +0x30(w, h)).
    layer = Layer{};
    layer.exists = true;
    layer.width = width;
    layer.height = height;
}

void loadImageLayer(Game& g, Layer& layer, const std::string& path, bool keepFile) {
    // LoadImageLayer(layer, path) (Himorogi 0x10005d40): a null layer returns at once; .mpg / .avi go to the
    // layer's "SetImage" as SetImage(path, 1) (H:0x10005e99..0x10005ea5); any other name is sent to D3D9Layer's
    // SetImage(path, 0)
    // (H:0x10005de0): Texture::CreateFromFile, OpenStream(path, 1), D3DXGetImageInfoFromFileInMemory, a
    // texture of the picture's size with the picture at its top left (draw-layer.md 6.1). A stream that does
    // not open, or a file D3DX cannot read, leaves an empty texture object whose +0x34 / +0x38 return 0
    // (L:0x10003b83, corrected in verification there); GDI+'s retry for .bmp / .png / .jpg / .tga opens the
    // same stream and fails the same way. The archives' pictures are all BMP or PNG (draw-layer.md 6.8), whose
    // size the header gives.
    if (!layer.exists) return;
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos && !path.empty())
        // (Every name a real game passes is a DLL constant, a DLL format or a script name under a directory, so
        // never empty; "" is a made-up DLL's missing name in the tests, loaded as a stream that does not open.)
        // wcsrchr(path, '.') (0x10005d70) is NULL, and wcsncpy_s(ext, 8, NULL, _TRUNCATE) (0x10005d91) is an
        // invalid parameter: no handler is set (__init_pointers 0x10022783 stores an encoded null), so
        // __invoke_watson ends the process (TerminateProcess(0xc0000417), 0x10022b81). No name in the four games'
        // scripts lacks a '.'. A: the game closes (Game::crash); the invalid-parameter end is the same on any thread.
        g.crash("LoadImageLayer: \"" + path + "\" has no '.': wcsncpy_s(NULL) (Himorogi 0x10005d91) is an invalid "
                "parameter, and __invoke_watson ends the process");
    layer.image = path;
    layer.loaded = false;
    // The extension, cut to seven characters (wcsncpy_s _TRUNCATE into 8), compared without case (0x10005da5,
    // 0x10005dc4): a longer one cannot equal ".mpg" or ".avi" either way.
    const std::string ext = dot == std::string::npos ? std::string() : lowerAscii(path.substr(dot));
    if (ext == ".mpg" || ext == ".avi") {
        // A D3D9Layer (every layer but the movie layers, whose Movie.dll SetImage ops_misc.cpp loadMovieLayer
        // models, keeping their size over this). D3D9Layer's SetImage with b = 1 (L:0x100020c0, draw-layer.md 5)
        // destroys the texture object, makes a new one and calls CreateFromMemory(the name's UTF-16 string, 1 byte):
        // D3DXGetImageInfoFromFileInMemory of one byte fails (the BMP reader needs 14, X:0x100da837; every other
        // container's header is longer: inferred from the formats), which leaves the empty texture object with image
        // size 0 (L:0x10003b83), +0x7c / +0x80 = 0. Himorogi does not retry these two (H:0x10005e99..0x10005eb8).
        layer.width = 0;
        layer.height = 0;
        layer.file.reset();
        return;
    }
    auto file = g.open(path);
    int w = 0, h = 0;
    layer.file.reset();
    if (file && pictureSize(*file, w, h)) {
        layer.width = w;
        layer.height = h;
        layer.loaded = true;
        // The texture is the file's texels from here on, whatever later becomes of the archive.
        if (keepFile) layer.file = std::make_shared<const Bytes>(file->readAll());
        g.notePictureLoaded(path);
    } else {
        // A stream that does not open: size 0, as above. Any other file is Data-level (third-party decoders,
        // as the status doc records them): D3DX tries its containers in the order BMP, PPM, DDS, JPG, PNG,
        // PFM, HDR, TGA, DIB (D3DX9_43 0x100dbf52..0x100dbf89); its BMP reader needs "BM", bfSize <= the
        // file's size and biPlanes 1 (0x100da837, 0x100d7556), which every shipped BMP meets; a file it
        // rejects goes to GDI+'s retry for .bmp / .png / .jpg / .tga (Himorogi 0x10005f30), whose decoders were
        // not read. Every picture of the four installs is a BMP or PNG whose header gives the size
        // (draw-layer.md 6.8), so no shipped file whose stream opens comes here; another container is taken
        // as one neither reads (size 0, and the renderer draws nothing for it).
        layer.width = 0;
        layer.height = 0;
    }
    if (g.tracing()) g.trace("  layer <- " + path + " " + std::to_string(layer.width) + "x" + std::to_string(layer.height));
}

void fillLayer(Layer& layer, uint32_t argb) {
    // FillRectLayer(layer, NULL, argb) (Himorogi 0x10006340): every texel of the power-of-two texture, the
    // padding included (draw-himorogi.md 4).
    if (!layer.exists) return;
    layer.filled = true;
    layer.fillColour = argb;
}

void setLayerVisible(Layer& layer, bool visible) {
    // +0x3c(layer, v) (L:0x10001470): the callers test the pointer first.
    if (layer.exists) layer.visible = visible;
}

LayerSource Layer::source() const {
    LayerSource src;
    src.width = width;
    src.height = height;
    if (loaded) {
        src.kind = LayerSource::Kind::Image;
        src.path = image;
    } else if (filled) {
        src.kind = LayerSource::Kind::Fill;
        src.fill = fillColour;
    }
    return src;
}

void drawLayer(Game& g, const Layer& layer) {
    // DrawLayer (Himorogi 0x10005b00): nothing for a null or hidden layer; else (x, y, w, h, 0, 0, w, h) from
    // the layer's +0x28 / +0x2c and +0x34 / +0x38, its stored alpha.
    if (!layer.exists || !layer.visible) return;
    g.drawLayer(layer.source(), layer.x, layer.y, layer.width, layer.height, 0, 0, layer.width, layer.height,
                layer.alpha);
}

void drawLayerXY(Game& g, const Layer& layer, int32_t x, int32_t y) {
    // DrawLayerXY (Himorogi 0x10005bd0): (x, y, w, h, 0, 0, w, h), the stored alpha.
    if (!layer.exists || !layer.visible) return;
    g.drawLayer(layer.source(), x, y, layer.width, layer.height, 0, 0, layer.width, layer.height, layer.alpha);
}

void drawLayerXYWH(Game& g, const Layer& layer, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx,
                   int32_t sy, int32_t sw, int32_t sh) {
    // DrawLayerXYWH (Himorogi 0x10005c80): the eight numbers as given, the stored alpha.
    if (!layer.exists || !layer.visible) return;
    g.drawLayer(layer.source(), dx, dy, dw, dh, sx, sy, sw, sh, layer.alpha);
}

void drawLayerXYWHAlpha(Game& g, Layer& layer, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx,
                        int32_t sy, int32_t sw, int32_t sh, int32_t alpha) {
    // DrawLayerXYWHAlpha (Himorogi 0x10005ce0): nothing for a null or hidden layer (+0x40 before the setter,
    // 0x10005cf2..0x10005d08); else +0x44(alpha), which keeps the low byte (L:0x100014a0), then the draw.
    if (!layer.exists || !layer.visible) return;
    layer.alpha = static_cast<uint8_t>(alpha);
    g.drawLayer(layer.source(), dx, dy, dw, dh, sx, sy, sw, sh, layer.alpha);
}

// --- SceneState ---

size_t SceneState::cgTableSize(const Game& game) {
    // tables.md section 17, rule CG: `BD imm32` (MOV EBP, table) followed within 0x80 bytes by
    // `81 FD imm32'` (CMP EBP, end) with end - table a positive multiple of 0x28: the unlock loops of
    // ops 0f, 9c and ae (three equal sites in every DLL; 45 rows of 10 char*). The names are read from
    // the player's own Script.dll; none is copied into Nyanroid.
    if (cgSearched) return cgCount;
    cgSearched = true;
    const auto& dll = game.files().scriptDll();
    if (!dll) return cgCount;
    const PeImage::Section* text = dll->section(".text");
    if (!text) return cgCount;
    const Bytes& b = dll->bytes();
    const size_t begin = text->fileOffset;
    const size_t end = std::min(b.size(), size_t{text->fileOffset} + std::min(text->fileSize, text->virtualSize));
    std::map<std::pair<uint32_t, uint32_t>, int> sites;
    for (size_t at = begin; at + 5 <= end; ++at) {
        if (b[at] != 0xbd) continue;
        const uint32_t table = readLE32(&b[at + 1]);
        for (size_t k = at + 5; k < at + 0x80 && k + 6 <= end; ++k) {
            if (b[k] != 0x81 || b[k + 1] != 0xfd) continue;
            const uint32_t limit = readLE32(&b[k + 2]);
            if (limit > table && (limit - table) % 0x28 == 0) ++sites[{table, limit}];
        }
    }
    const std::pair<uint32_t, uint32_t>* best = nullptr;
    int count = 0;
    for (const auto& [key, n] : sites)
        if (n > count && dll->read32(key.first)) {
            best = &key;
            count = n;
        }
    if (!best || count < 2) return cgCount;
    cgTableVa = best->first;
    cgCount = (best->second - best->first) / 0x28 * 10;
    return cgCount;
}

SceneState::CgEntry SceneState::cgEntry(const Game& game, size_t k) {
    CgEntry e;
    if (k >= cgTableSize(game)) return e;
    e.pointer = liveTablePointer(game, cgTableVa + 4 * static_cast<uint32_t>(k)).value_or(0);
    if (e.pointer >= 0x10000) e.name = game.dllString(e.pointer);
    return e;
}

void SceneState::rebuild(Game& g) {
    // Hiver FUN_1002ddc0 (sp FUN_10028f80, se FUN_10029320, sa FUN_10029ab0, the same order): called
    // after a load, by the fast-forward stops (ops 0c, 1b, 5d, 8b) and by the back-to-choice. Unlike state
    // 4 it shows the layers at once and keeps the rectangles as they are (the catch-up paths recompute
    // them after it: placeAfterRebuild). It does not touch the CG layer, its draw flag or the pan.
    // First the BGM and the two SE slots from the recorded names (1002ddfb..1002e01b): the sound part's.
    g.sound.restore(g);
    if (colourKind == 0) {
        if (bgNamed(g)) {  // 1002e0e5
            destroyLayer(backgroundLayer);                                // 1002e0f1..1002e0fc
            createLayer(backgroundLayer, 0x20, 0x20);                     // 1002e15c..1002e1a1
            loadImageLayer(g, backgroundLayer, "bgimage/" + bgName(g));  // 1002e206
            setVisible(backgroundLayer, true);                            // 1002e245
        }
    } else {  // 1002e035
        destroyLayer(backgroundLayer);                   // 1002e041..1002e04c
        createLayer(backgroundLayer, kFrameW, kFrameH);  // 1002e051..1002e08f
        // Hiver: kind 2 (a colour other than black) comes back white, DEC (1002e09e); otherwise
        // + 0xff000000 (1002e0a6). Printemps, Ete, Automne add only (sp 100291d3, se 100295aa, sa 10029d3a).
        if (g.volume() == Volume::Hiver && colourKind == 2)
            colour -= 1;
        else
            colour += 0xff000000u;
        fillLayer(backgroundLayer, colour);  // 1002e0b9
        setVisible(backgroundLayer, true);   // 1002e0d6
    }
    // (colourKind 0 and no background name: the background layer stays as it is.)
    for (Layer& layer : slots) destroyLayer(layer);  // 1002e2a0..1002e2b8
    for (int i = 0; i < 10; ++i) {
        if (!slotNamed(g, i)) continue;  // 1002e2ca
        createLayer(slots[i], 0x20, 0x20);                      // 1002e338..1002e37a
        loadImageLayer(g, slots[i], "fgimage/" + slotNameOf(g, i));  // 1002e3e2
        setVisible(slots[i], true);                             // 1002e41e
    }
    if (extraNamed(g)) {  // 1002e480 (an empty name keeps the old extra layer)
        destroyLayer(extra);                               // 1002e4ef..1002e503
        createLayer(extra, 0x20, 0x20);                    // 1002e509..1002e556
        loadImageLayer(g, extra, "fgimage/" + extraNameOf(g));  // 1002e5b2
        setVisible(extra, true);                           // 1002e5f2
    }
    // Last the message window's layers for the current window type (1002e635..1002e91e): the text part's.
    g.text.rebuildWindowLayers(g);
}

void SceneState::placeAfterRebuild(Game& g) {
    // Op 1b's catch-up after FUN_1002ddc0 (Hiver 0x1001eb96..0x1001ee6a; sp FUN_1001b740, se FUN_1001b340,
    // sa FUN_1001b7b0 the same block with their offsets, op_1b.md; Hiver's ops 5d (0x10022d33..) and 8b
    // (0x10023200..) and Printemps' op 0c (0x1001c4e9..) repeat it; op 0c elsewhere: placeAfterLineStop).
    // Every named slot gets state 4's rectangle from its reloaded layer (0x1001ec02..0x1001edbc).
    for (int i = 0; i < 10; ++i)
        if (slotNamed(g, i)) placeSlot(*this, i);
    // Shown: the background when I+0x1ea != 0 or a background name is staged (0x1001edd9..0x1001ee11),
    // each named slot (0x1001ee22..0x1001ee38), the extra layer when named (0x1001ee51..0x1001ee6a).
    if (colourKind != 0 || bgNamed(g)) setVisible(backgroundLayer, true);
    for (int i = 0; i < 10; ++i)
        if (slotNamed(g, i)) setVisible(slots[static_cast<size_t>(i)], true);
    if (extraNamed(g)) setVisible(extra, true);
}

void SceneState::placeAfterLineStop(Game& g) {
    // Op 0c's catch-up after FUN_1002ddc0. Ete, Automne and Hiver (Hiver 0x1001fa3e..0x1001fb2a, Automne
    // 0x1001c65e..0x1001c74a, Ete 0x1001c1ee..0x1001c2da; ESI = I+0x1dd0+4i, se I+0x1dcc+4i): for each named
    // slot whose loop flag I+0x1e04 is non-zero, from its layer's +0x34 / +0x38 (0 for a null layer): the
    // half width = w/2 (CDQ; SUB; SAR), this frame's x = x1 - w/2 and y = y1, this frame's w / h, the start
    // and end sizes all = (w, h), this frame's alpha = the end alpha, the start time = now. The running
    // byte, the start position and the end alpha are not touched. Each slot's rectangle follows in the same
    // loop; neither half reads what the other writes, so the order below gives the same result. Printemps'
    // op 0c (FUN_1001c490 0x1001c4e9..) has no such step.
    if (g.volume() != Volume::Printemps) {
        for (size_t i = 0; i < 10; ++i) {
            if (!slotNamed(g, static_cast<int>(i))) continue;  // 0x1001fa30
            SlotTween& t = g.anim.tween[i];
            if (t.loop == 0) continue;  // 0x1001fa3e
            const int32_t w = layerWidth(slots[i]);
            const int32_t h = layerHeight(slots[i]);
            t.halfWidth = w / 2;             // 0x1001fa6e
            t.x = sub32(t.x1, t.halfWidth);  // I+0x2040 (0x1001fa76)
            t.y = t.y1;                      // I+0x2068 (0x1001fa7c)
            t.w = w;                         // I+0x2090 (0x1001fa8f)
            t.h = h;                         // I+0x20b8 (0x1001faa8)
            t.w0 = w;                        // I+0x1ecc (0x1001fac1)
            t.h0 = h;                        // I+0x1ef4 (0x1001fada)
            t.w1 = w;                        // I+0x1fa0 (0x1001faf3)
            t.h1 = h;                        // I+0x1fc8 (0x1001fb0c)
            t.alpha = t.a1;                  // I+0x20e0 = I+0x1ff0 (0x1001fb18)
            t.start = g.now();               // I+0x2108 (0x1001fb2a)
        }
    }
    placeAfterRebuild(g);  // 0x1001fb30..0x1001fda4: the same rectangles and showing as op 1b's
}

void SceneState::clearScene(Game& g) {
    // FUN_1001cf00, the scene's share: the background, slot and extra layers go (1001d082..1001d0da; the
    // CG and sheet layers stay), the ten scale bytes clear (dword, dword, word at 1001d0e5..1001d0f1), the
    // flash layer's dword goes (1001d34a..1001d360: DestroyLayer unless 0, then 0), whatever it holds: a menu
    // of eight options' eighth font layer too (fontSlotPicture). (Its ten-slot loop over the tween and
    // animated-sprite tables, 1001d211..1001d344, is AnimState::reset.) Read in Hiver; the older games clear the
    // same scene fields at their own offsets (checked store by store: sp FUN_10019db0 10019d33..10019e8f / 1001a05a..1001a1d7,
    // se FUN_100198f0 10019a72..10019e4f, sa FUN_10019cf0 10019e72..1001a24f).
    destroyLayer(backgroundLayer);
    for (Layer& layer : slots) destroyLayer(layer);
    destroyLayer(extra);
    slotScale = {};
    destroyLayer(*fontSlotPicture(g, 28));
}

void SceneState::reset(Game& g) {
    clearScene(g);
    // FUN_1000bd70 (Hiver; sp FUN_1000b3e0, se FUN_1000b700, sa FUN_1000b8d0), the scene's fields: the CG
    // pan words S+0x426 / +0x428 and dwords S+0x42c / +0x430 (1000bdc4..1000bdd8; sp S+0x3d4.., se
    // S+0x3de..), the background name (memset 0x80, 1000be7c), the ten slot names (0x500, 1000be8e; sp 0xa00)
    // and the extra name (0x80, 1000bea0), not the script name; the dword after the variables (S+0x323ac,
    // 1000bd94) and the two tables after it (0x10000 bytes from S+0x323b0, 1000be3e..1000be7a), where the
    // sprite-sheet name lies (slot 27 of the name table, S+0x3272c). The slot x / y and the rectangles stay.
    // (Its words S+0x41a..0x424 have no field here: nothing in Nyanroid reads them.)
    cgX = cgY = 0;
    cgAlpha = 0;
    panDuration = 0;
    background.clear();
    for (std::string& name : slotName) name.clear();
    extraName.clear();
    std::fill(tables.begin(), tables.end(), uint8_t{0});
    // FUN_1001d470 after it (1001d481..1001d5cb), the scene's bytes. (Its I+0x1f1..0x1f4 = 0 at
    // 1001d4bd..1001d4cf are TextState's bytes: TextState::reset clears them.)
    cgShown = 0;
    shakeAmplitude = 0;
    phase = 0;
    colourKind = 0;
    colour = 0;
    shakeActive = 0;
    shakeRepeat = 0;
    shakeStart.zero();
    shakePeriod = 0;
    shakeType = 0;
    shakeCounter = 0;
    flashOn = 0;
    flashAlpha = 0;
    flashColour = 0;
    byte1b8 = byte1b9 = 0;
    panByte3 = 0;
}

void registerScene(Registry& r, Volume v) {
    // 0f EventPicture (Hiver FUN_1001fe90, sp FUN_1001c880, se FUN_1001c640, sa FUN_1001cab0): stage an
    // event CG as the next background, unlock it in the CG table (flag 1) and save config.dat unless
    // fast-forwarding (config.dat through the save store, Game::writeConfig).
    r.op(0x0f, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        stageName(g, 0, ins, "op 0f's name");  // 1001febb..1001fecc
        clearStaged(s);
        unlockCg(g, 0, 1);  // _stricmp with G+0x3192c (1001ff4a)
        s.colourKind = 0;  // 1001ff98
        s.colour = 0;
        g.text.plainBgPending = 0;  // I+0x1f4 (1001ffa9)
        if (!g.interp().fastForward) saveConfig(g);
        g.setState(Run);
        return Game::next(ins);
    });

    // 10 Background (Hiver FUN_10020030): stage a plain background.
    r.op(0x10, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        stageName(g, 0, ins, "op 10's name");  // 1002005d / 1002006e
        clearStaged(s);
        s.colourKind = 0;  // 100200d5
        s.colour = 0;
        g.text.plainBgPending = 1;  // I+0x1f4 (100200e6)
        g.setState(Run);
        return Game::next(ins);
    });

    // 11 ClearSprites (Hiver FUN_10020100): the ten slot names and the extra name; nothing else.
    r.op(0x11, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        for (auto& name : s.slotName) name.clear();
        s.extraName.clear();
        g.setState(Run);
        return Game::next(ins);
    });

    // 12 Sprite (Hiver FUN_10020220): slot (s8) byte 2's name, G+0x319ac + slot * 0x80 (10020247; sp
    // G+0x319d8 + slot * 0x100, se G+0x31964), with no bound: slot -1 is the background name, 10 the script
    // name, 11 the extra name, 12..19 the variables (sp: 10 is the script name and half the extra name, 11
    // the extra name's second half and the first variables), 20 (sp 12) up the tables after them; all stores
    // inside G, and the PC runs on: modelled (storeName). Below -1 the backlog's voice lines: B.
    r.op(0x12, [](Game& g, const Instruction& ins) -> uint32_t {
        stageName(g, slotAt(nameBlock(g.volume()), g.s8(ins, 2)), ins, "op 12's name");
        g.setState(Run);
        return Game::next(ins);
    });

    // 13 SpritePlace (Hiver FUN_100202a0, sp FUN_1001cc90, se FUN_1001ca50, sa FUN_1001cec0): slot (s8) byte 2's
    // scale byte 3 (I+0x1d94 + slot, 100202c9), x the s16 at +4 sign-extended (dword I+0x1d44 + 4 * slot, 100202e3),
    // y the s16 at +6 (I+0x1d6c + 4 * slot, 10020302), in that order, with no bound (Printemps: words at I+0x1f16 /
    // 0x1f2a + 2 * slot, scale I+0x1f3e + slot, 1001ccb9..1001ccf0; its readers sign-extend them, so the values are
    // the same). A slot outside 0..9 stores into the interpreter's neighbouring fields (the option texts below; the
    // tweens above, AnimState) and the PC runs on: modelled byte by byte on the option window (state_choice.hpp),
    // which every slot byte of Hiver, Automne and Ete stays in. Printemps' first run ends with the scale bytes, so a
    // slot from 5 (scale) or 10 (x / y) on stores into fields Nyanroid does not keep as bytes: B there.
    r.op(0x13, [](Game& g, const Instruction& ins) -> uint32_t {
        const int slot = g.s8(ins, 2);
        const OptionWindow& w = optionWindow(g.volume());
        auto store = [&](uint32_t base, uint32_t size, uint32_t value) {
            const uint32_t at = static_cast<uint32_t>(static_cast<int64_t>(base) + static_cast<int64_t>(size) * slot);
            for (uint32_t b = 0; b < size; ++b) setOptionWindowByte(g, at + b, static_cast<uint8_t>(value >> (8 * b)));
        };
        store(w.scale, 1, g.u8(ins, 3));
        store(w.x, w.xyStride, static_cast<uint32_t>(static_cast<int32_t>(g.s16(ins, 4))));
        store(w.y, w.xyStride, static_cast<uint32_t>(static_cast<int32_t>(g.s16(ins, 6))));
        g.setState(Run);
        return Game::next(ins);
    });

    // 14 ShowScene (Hiver FUN_10020380, sp FUN_1001cd70, se FUN_1001cb30, sa FUN_1001cfa0): the cross-fade's
    // ms (I+0x21f8, 100203a6), then state 4; under fast-forward the slot layers and the extra layer go at
    // once and the named slots get a zero-size rectangle at their x / y (100203b8..10020651), and the script
    // runs on. Done (EXE): the handler is the same code in se / sa / sh (sp: other registers, its positions
    // read as s16 words); state 4 (sceneChange) as read in all four; the layers it shows are drawn by the
    // scene draw (sceneDraw, 10023db7..10023f4e) and the cross-fade by the core and the renderer from
    // Himorogi's SetTransitionType / BeginTransition / EndTransition / WaitTransition (Game::beginTransition,
    // transitionFrameEnd). I+0x21f8 is not saved (save-format.md 4.1). The pictures go through loadImageLayer,
    // whose only open part is D3DX's decoding of containers other than BMP / PNG (Data-level; none shipped).
    r.op(0x14, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        s.transitionDuration = g.u32(ins, 4);
        if (!g.interp().fastForward) {
            s.phase = 0;
            g.setState(states::SceneChange);
            return Game::next(ins);
        }
        for (int i = 0; i < 10; ++i) {
            destroyLayer(s.slots[i]);
            if (slotNamed(g, i)) s.rect[i] = SlotRect{s.slotX[i], s.slotY[i], 0, 0, 0, 0, 0, 0};
        }
        destroyLayer(s.extra);
        s.phase = 0;
        g.setState(Run);
        return Game::next(ins);
    });
    r.state(states::SceneChange, sceneChange);

    // 16 ColourBackground (Hiver FUN_10020160): stage a solid colour (u32 at +4, 0x00RRGGBB); byte 2 to
    // the pending plain-background byte. The kind is 1 in Printemps, Ete, Automne (sp 1001cbe2, se
    // 1001c99f, sa 1001ce0f); Hiver stores 1 for black, 2 for any other colour (10020202).
    r.op(0x16, [v](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        s.background.clear();  // 10020185..10020196
        clearStaged(s);
        g.text.plainBgPending = g.u8(ins, 2);     // I+0x1f4 (100201e9)
        s.colour = g.u32(ins, 4);                 // 100201f9
        s.colourKind = v == Volume::Hiver ? static_cast<uint8_t>((s.colour != 0) + 1) : 1;
        g.setState(Run);
        return Game::next(ins);
    });

    // 33 PendingPair (inline, Hiver 1001da77): bytes 2 and 3 to the pending pair; state 4's phase 2
    // copies them to the current pair; only saves read either.
    r.op(0x33, [](Game& g, const Instruction& ins) -> uint32_t {
        g.scene.pairPending[0] = g.u8(ins, 2);
        g.scene.pairPending[1] = g.u8(ins, 3);
        g.setState(Run);
        return Game::next(ins);
    });

    // 48 RemoveSprite (Hiver FUN_100213f0, sp FUN_1001db90, se FUN_1001d9b0, sa FUN_1001e010; the same code):
    // slot (unsigned) byte 2 at once: its tween bytes and values, its rectangle, end and current alpha,
    // name (memset 1002149b) and layer (DestroyLayer, I+0x2744 + 4 * slot = 0, 100214a0..100214c2).
    // Fast-forward is not tested. Done (EXE): the scene draw skips a slot without a layer
    // (10023e80..10023e88), so the slot is no longer drawn; a save writes the cleared name and rectangle.
    // A slot of 10 or more is not checked (op_48.md): each store lands, in the PC's order, on whatever lies at its
    // address (the stores below; per game: armed / running I+0x1df8 / 0x1d9e (se 0x1df4 / 0x1d9a, sp 0x2104 /
    // 0x20a8), loop / repeat / angle 0x1e04 / 0x1e2c / 0x1e54 (se 4 lower, sp 0x2110 / 0x2138 / 0x2160), the eight
    // rectangle arrays G+0x1634 + 0x28 k (se G+0x15ec, sp G+0x15e0), end and current alpha I+0x1ff0 / 0x20e0 (se 4
    // lower, sp 0x22fc / 0x23ec), the name G+0x319ac + slot * 0x80 (sp 0x100 bytes)). The interpreter's stores go
    // through the byte view (interp_bytes.hpp: the member at each byte, exact; a zero over the pc dword too, the step
    // loop storing op 48's return over it); the rectangle stores from slot 20 on reach the animated sprites and from
    // 119 the backlog's count (S's bytes, clearStateDword: exact). A store the views cannot place stops there (thrown
    // before it: the error and state 6; B on the script's buffer, base or resume pointer or a timeGetTime field, C
    // where the view says so). The layer is then the run's (exact; its text layers' and the quick save pair's dwords read NULL after,
    // fontSlotPicture) or, past the run, the dword the view holds
    // (removeLayerAt).
    r.op(0x48, [](Game& g, const Instruction& ins) -> uint32_t {
        const int slot = g.u8(ins, 2);
        SceneState& s = g.scene;
        if (slot < 10) {
            SlotTween& t = g.anim.tween[static_cast<size_t>(slot)];
            t.armed = 0;  // 1002140c
            t.running = 0;
            t.loop = 0;  // 10021427..10021435
            t.repeat = 0;
            t.angle = 0;
            s.rect[static_cast<size_t>(slot)] = SlotRect{};  // 10021453..10021484
            t.a1 = 0;  // 1002148d
            t.alpha = 0;
            s.slotName[static_cast<size_t>(slot)].clear();  // 1002149b
            destroyLayer(s.slots[static_cast<size_t>(slot)]);
        } else {
            struct Offsets {
                uint32_t armed, running, loop, repeat, angle, rects, a1, alpha;
            };
            static const Offsets sh{0x1df8, 0x1d9e, 0x1e04, 0x1e2c, 0x1e54, 0x1634, 0x1ff0, 0x20e0};
            static const Offsets se{0x1df4, 0x1d9a, 0x1e00, 0x1e28, 0x1e50, 0x15ec, 0x1fec, 0x20dc};
            static const Offsets sp{0x2104, 0x20a8, 0x2110, 0x2138, 0x2160, 0x15e0, 0x22fc, 0x23ec};
            const Offsets& o = g.volume() == Volume::Printemps ? sp : g.volume() == Volume::Ete ? se : sh;
            const auto i = static_cast<uint32_t>(slot);
            // One MOV each, through the byte view (interp_bytes.hpp): every byte placed before any is stored; a
            // zero over the pc dword is the step loop's to overwrite (InterpStore::ByOpcode).
            auto clear = [&](uint32_t off, uint32_t size, const char* what) {
                storeInterpBytes(g, off, std::vector<uint8_t>(size, 0), what, InterpStore::ByOpcode);
            };
            clear(o.armed + i, 1, "op 48's armed byte");      // 1002140c
            clear(o.running + i, 1, "op 48's running byte");  // 10021413
            clear(o.loop + 4 * i, 4, "op 48's loop");         // 10021427
            clear(o.repeat + 4 * i, 4, "op 48's repeat");     // 1002142e
            clear(o.angle + 4 * i, 4, "op 48's angle");       // 10021435
            for (uint32_t k = 0; k < 8; ++k) clearStateDword(g, o.rects + 0x28 * k + 4 * i);  // 10021453..10021484
            clear(o.a1 + 4 * i, 4, "op 48's end alpha");      // 1002148d
            clear(o.alpha + 4 * i, 4, "op 48's alpha");       // 10021494
            const NameBlock& b = nameBlock(g.volume());
            storeName(g, slotAt(b, slot), b.stride, std::string(), "op 48's name");  // 1002149b
            removeLayerAt(g, slot);  // 100214a0..100214c2
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // 50 Shake (Hiver FUN_10021890, sp FUN_1001dfc0, se FUN_1001de10, sa FUN_1001e4b0; the same code): type,
    // repeat, amplitude (s16), period; active with a start time unless config + 0xd1 is set (10021900);
    // nothing under fast-forward. Done (EXE): the scene draw computes the offset d (shakeOffset, the same
    // code in all four) each frame and draws the background, the idle slots and the animated sprites at
    // (-d, +d); the CG, a tweening slot, the window block and the flash are not moved (10023d99..10023fed).
    // The sine is the CRT's on every angle the shake reaches (sinDegrees). Nothing of the shake is saved,
    // and a load's reset clears the active byte (1001d571).
    r.op(0x50, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        if (g.interp().fastForward) {
            g.setState(Run);
            return Game::next(ins);
        }
        s.shakeType = g.u8(ins, 2);
        s.shakeRepeat = g.u8(ins, 3);
        s.shakeAmplitude = g.s16(ins, 4);
        s.shakePeriod = g.u32(ins, 8);
        if (g.configByte(0xd1) == 0) {
            s.shakeStart = g.now();
            s.shakeActive = 1;
            // The counter: types 2 and 4 1, 3 and 5 2, others 0 (10021926..10021958).
            s.shakeCounter = (s.shakeType == 2 || s.shakeType == 4) ? 1 : (s.shakeType == 3 || s.shakeType == 5) ? 2 : 0;
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // 51 StopShake (Hiver FUN_10021970, sp FUN_1001e0a0, se FUN_1001def0, sa FUN_1001e590; the same code):
    // byte 4 to a global nothing reads (0x10b2b2e0); then, unless fast-forwarding, the shake's active byte
    // and type to 0 (100219a5..100219ab). Done (EXE): the next scene draw draws unshaken.
    r.op(0x51, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        s.stopShakeByte = g.u8(ins, 4);
        if (!g.interp().fastForward) {
            s.shakeActive = 0;
            s.shakeType = 0;
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // 81 PanCg (Hiver FUN_10020680, sp FUN_1001d070, se FUN_1001ce30, sa FUN_1001d2a0; the same code): 28
    // header bytes; the pan from (x0, y0) to (x1, y1) over D ms in state 0x19 (panCg), the CG alpha from 0.
    // Fast-forward is not tested. Done (EXE): the scene draw draws the CG layer while I+0x229c is set, a
    // 1280 x 720 window of it from (s16 G+0x426, s16 G+0x428) at the screen's origin with alpha G+0x42c,
    // unshaken, after the background and before the slots (10023dcc..10023e21). Neither the layer nor the
    // pan is saved; a load's reset clears I+0x229c (1001d481) and keeps the layer, as Nyanroid does. D = 0
    // and INT32_MIN / -1 fault in state 0x19's IDIVs: the process ends, and the game closes (idiv). No shipped script
// has op 81.
    r.op(0x81, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        s.panByte3 = g.u8(ins, 3);
        s.panWords[0] = g.u16(ins, 4);
        s.panWords[1] = g.u16(ins, 6);
        s.panX0 = g.u16(ins, 8);
        s.panY0 = g.u16(ins, 10);
        s.panWords[2] = g.u16(ins, 12);
        s.panWords[3] = g.u16(ins, 14);
        s.panX1 = g.u16(ins, 16);
        s.panY1 = g.u16(ins, 18);
        s.panDword = g.u32(ins, 20);
        s.panDuration = g.s32(ins, 24);  // 1002073b
        s.cgAlpha = 0;                   // 10020741
        g.interp().waitSub = 0;          // 1002074c
        g.setState(states::LayerTween);
        return Game::next(ins);
    });
    r.state(states::LayerTween, panCg);

    // 83 Flash (Hiver FUN_100219c0, sp FUN_1001e0f0, se FUN_1001df40, sa FUN_1001e5e0; the same code): colour
    // byte 2, count byte 3, ms per half at +4, then state 0x1d (flashFrame); under fast-forward nothing.
    // Done (EXE): the scene draw draws the 128 x 720 filled layer last, over the window block, stretched to
    // (0, 0, 1280, 720) from (0, 0, 1280, 720) of it with alpha I+0x25b8 (10024ffb..1002503f): CLAMP takes
    // every u past the layer to its last column and FillRectLayer fills every texel (draw-himorogi.md 4), so
    // the frame is the colour, as the renderer draws a Fill layer. A colour above 3 leaves the new layer
    // unfilled: its texture, taken as zero (draw-layer.md 7.1, inferred), draws nothing. D = 0 and INT32_MIN /
    // -1 fault in state 0x1d's IDIVs: the process ends, and the game closes (idiv). Not saved; a load's reset clears I+0x25bc and
    // I+0x25b8 (1001d595, 1001d59b), and clearScene destroys the layer (1001d34a).
    r.op(0x83, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        if (g.interp().fastForward) {
            g.setState(Run);
            return Game::next(ins);
        }
        s.flashColour = g.u8(ins, 2);
        g.interp().waitDuration = g.u8(ins, 3);  // a dword store of the byte (10021a08)
        s.transitionDuration = g.u32(ins, 4);
        s.phase = 0;
        g.setState(states::Flash);
        return Game::next(ins);
    });
    r.state(states::Flash, flashFrame);

    // 9c SpriteCg (Hiver FUN_10020760): slot (s8) byte 2's name, the CG flag 2 (also under fast-
    // forward), then, unless fast-forwarding, the layer the slot byte names loaded hidden and config.dat saved
    // (spriteCgLayer: the run's layers, exact, its text layers' and the quick save pair's dwords holding the picture
    // from then on, fontSlotPicture; the dwords beside the run as their bytes give them: exact, A where DestroyLayer
    // faults, B / C where not settled or not kept). The
    // scene draw draws the slots' layers.
    // The name goes where op 12's would (100207b7..100207f0: memset 0x80, memcpy byte 3), whatever the slot.
    r.op(0x9c, [](Game& g, const Instruction& ins) -> uint32_t {
        const int slot = g.s8(ins, 2);
        const int64_t place = slotAt(nameBlock(g.volume()), slot);
        // A slot byte below -1 stores into the backlog's voice column and runs on, as op 12's (storeName).
        stageName(g, place, ins, "op 9c's name");
        const uint32_t at = static_cast<uint32_t>(place);
        // The unlock looks the stored name up whatever the slot (_stricmp with G+0x319ac + slot * 0x80,
        // 1002080f..10020864), before the fast-forward test (10020870); the layer pointer is read only after that
        // test, so under a fast-forward no slot byte stops.
        unlockCg(g, at, 2);
        if (g.interp().fastForward) {  // 10020870
            g.setState(Run);
            return Game::next(ins);
        }
        // The path "fgimage/" + the name (its strlen 100208c5..100208cf), then the layer pointer the slot byte
        // names (100208dc..), as the PC orders them (spriteCgLayer).
        const std::string path = "fgimage/" + readName(g, at);
        Layer& layer = spriteCgLayer(g, slot);
        destroyLayer(layer);
        createLayer(layer, 0x20, 0x20);
        // Slot 25's picture is the one the quick save reads as texels (save_data.cpp pictureTexels): its file is kept.
        loadImageLayer(g, layer, path, slot == 25);  // 100209be
        setVisible(layer, false);                     // 100209f1
        saveConfig(g);
        g.setState(Run);
        return Game::next(ins);
    });

    // ae ShowCg (Hiver FUN_10020a80): the name into the background buffer; then, unless fast-forwarding,
    // the CG flag 1, bgimage/<name> loaded hidden into the CG layer, config.dat saved. Op 81 shows it.
    // The scene draw draws the layer.
    r.op(0xae, [](Game& g, const Instruction& ins) -> uint32_t {
        SceneState& s = g.scene;
        // The name into the background buffer with no bound and no slot clear (10020ac4..10020af1): a name of
        // 0x80 bytes or more runs on into slot 0's name (storeName), as on the PC.
        stageName(g, 0, ins, "op ae's name");
        if (g.interp().fastForward) {  // 10020b04
            g.setState(Run);
            return Game::next(ins);
        }
        unlockCg(g, 0, 1);
        destroyLayer(s.cgLayer);
        createLayer(s.cgLayer, 0x20, 0x20);
        loadImageLayer(g, s.cgLayer, "bgimage/" + readName(g, 0));  // 10020c86
        setVisible(s.cgLayer, false);                              // 10020cb1
        saveConfig(g);
        g.setState(Run);
        return Game::next(ins);
    });

    // af HideCg (Hiver FUN_10020d40, sp FUN_1001d730, se FUN_1001d4f0, sa FUN_1001d960; the same code): the
    // CG layer goes (DestroyLayer, I+0x2740 = 0, 10020d52..10020d66) and its draw flag I+0x229c clears
    // (10020d76); also under fast-forward. Done (EXE): the scene draw's CG draw tests the flag and the layer
    // (10023dcc), so the CG is no longer drawn.
    r.op(0xaf, [](Game& g, const Instruction& ins) -> uint32_t {
        destroyLayer(g.scene.cgLayer);
        g.scene.cgShown = 0;  // 10020d76
        g.setState(Run);
        return Game::next(ins);
    });

    // b4 ExtraSprite (Hiver FUN_10020320): the extra picture's name (10020335..10020359; sp 0x100 bytes,
    // 1001cd25..1001cd49). A name of 0x80 bytes or more runs on into the variables (storeName), as on the PC.
    r.op(0xb4, [](Game& g, const Instruction& ins) -> uint32_t {
        stageName(g, nameBlock(g.volume()).extra, ins, "op b4's name");
        g.setState(Run);
        return Game::next(ins);
    });

    r.draw(sceneDraw);
    // The scene's share of the interpreter reset (Game::resetInterpreter).
    r.reset([](Game& g) { g.scene.reset(g); });
}

}  // namespace nyan::ig
