// The anim part: the sprite tweens (ops 72 start state, 73 end state, 74 / bf start, 75 / c0 finish)
// and the animated sprites (ops b0, b1), with the per-frame work the scene draw does for them on the
// clock (Hiver FUN_10027260 and FUN_1002a070, called from FUN_10023d80; ops_scene.cpp's draw calls
// them). Traced in all four Script.dlls (private notes innocentgrey-trace/op_72.md .. op_75.md,
// op_bf.md, op_c0.md, op_b0.md, op_b1.md); addresses are Hiver's unless a game is named.

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>

#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/interp_bytes.hpp"

namespace nyan::ig {

namespace {

using states::Run;

constexpr double kPi = 3.141592653589793;  // Hiver 0x1006e268 (sp 0x10063290)
constexpr double kDegrees = 180.0;         // Hiver 0x10070bf0 (sp 0x100654a0)

std::string hexOf(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}
int32_t add32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b)); }
int32_t sub32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b)); }
int32_t mul32(int32_t a, int32_t b) { return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b)); }
// A divide the compiler made a multiply by a magic constant (the /100 of ops 72 and 73): truncated toward zero,
// never faulting.
int32_t sdiv(int32_t a, int32_t b) { return a / b; }
// CDQ; IDIV by a duration: a zero divisor, or INT32_MIN / -1 (a quotient past 32 bits), raises #DE. Nothing
// catches it (the status doc, section 3a): the scene draw runs on Himorogi's frame thread (FUN_10009570: no try
// block, /EHs), the CRT's _XcptFilter has no entry for it and no module installs an unhandled-exception filter or
// a vectored handler, so the PC's process ends: A, the game closes (Game::crash). `at` names the instruction.
int32_t idiv(const Game& g, int32_t a, int32_t b, const char* at) {
    if (b == 0) g.crash(std::string(at) + ": IDIV by zero raises #DE: the process ends");
    if (b == -1 && a == INT32_MIN) g.crash(std::string(at) + ": IDIV of INT32_MIN by -1 raises #DE: the process ends");
    return a / b;
}
// The CRT's double-to-int truncation (Hiver FUN_10066360): CVTTSD2SI, 0x80000000 when out of range, on
// any CPU with SSE2 (DAT_10b2c584 is CPUID's SSE2 bit and the OS test, 1005e954; the FISTP path is
// for older CPUs).
int32_t truncate(double v) {
    if (!(v > -2147483649.0 && v < 2147483648.0)) return INT32_MIN;
    return static_cast<int32_t>(v);
}
// FILD degrees; FMUL pi; FDIV 180 (x87 at double precision: the frame thread keeps the CRT's control word,
// draw-himorogi.md 6.1); then the CRT sine (FUN_10066450) or cosine (FUN_100666d0). Those are the static
// CRT's: with SSE2 present (DAT_10b2b55c, set at 100667c5) and the default MXCSR and x87 masks they run
// its SSE2 routines (sine 0x100667d0, cosine 0x10067200; log10 FUN_10066580 -> 0x10066d60), table-driven
// double arithmetic; the x87 FSIN / FCOS only past |x| ~ 86000 radians. The host's libm stands in for
// that library code. Checked against an instruction-for-instruction transcription of the three routines
// on integer degrees (step 6): glibc differs from them by an ulp at some angles (about 0.2 % of sines and
// cosines, 13 % of the mode-0 logarithms), and over every |n| <= 32768 no truncated value this file makes
// from them changes (deltas to +-2560, starts to +-1280, the animator's amplitudes); at the angles where
// truncation is sensitive (sin 30 deg just under 1/2, cos 60 deg just over, sin 90 deg exactly 1) they
// agree, and the tests pin those. This file is built without fused multiply-adds (core/CMakeLists.txt).
double radians(int32_t degrees) {
    const double r = static_cast<double>(degrees) * kPi;
    return r / kDegrees;
}
// A dword's low word, as the animator's word stores keep it (and its 16-bit ADD / SUB / IMUL).
int16_t word(uint32_t v) { return static_cast<int16_t>(static_cast<uint16_t>(v)); }
// start + delta * f as the x87 code rounds it (FILD delta; FMUL f; FIADD start; truncate), kept in
// two statements so the compiler does not fuse them.
int32_t along(int32_t start, int32_t delta, double f) {
    const double product = static_cast<double>(delta) * f;
    const double sum = product + static_cast<double>(start);
    return truncate(sum);
}

void destroyLayer(Layer& layer) { layer = Layer{}; }

// An animated sprite past the ten: the DLL indexes its tables with it unchecked (the G+ sprite table, the I+ words)
// and writes the neighbouring fields, which Nyanroid does not lay out as memory. No shipped script does it. The stores
// stay inside I / G (an s8 index), so ops b0 and b1, which only store, run on: C, Nyanroid's check. The error, state
// 6, the op not passed (as ops 28 / 29 and 60 do for theirs).
bool inTable(Game& g, int index, const char* what) {
    if (index >= 0 && index < 10) return true;
    g.diagnostics().errors.push_back(g.where() + ": " + what + " " + std::to_string(index) + " is outside the ten");
    g.setState(states::Halt);
    return false;
}

// A tween slot (ops 72 / 73 / bf / c0, and Printemps' size slot) also indexes the layer run I + A + 4k (Hiver A =
// 0x2744, Automne 0x2740, Ete 0x2720, Printemps 0x28a0) and calls through what it holds: +0x34 / +0x38 for the size,
// +0x3c to show, DestroyLayer. From -2 to 28 that is the run's dword (the background, the CG, the ten slots, the
// interface's and the menu's layers: runLayerSize / showRunLayer / destroyRunLayer, exact), and the tween arrays'
// stores and reads land on I's and S's other fields through their byte views (runTween below). Past the run the
// dword is another field of I or the heap past it, which the call takes for a layer: B, the outcome depends on what
// it holds (the error, state 6, the op not passed).
bool inRun(Game& g, int index, const char* what) {
    if (index >= -2 && index <= 28) return true;
    g.diagnostics().errors.push_back(g.where() + ": " + what + " " + std::to_string(index) +
                                     " is outside the layer run (B: the call goes through I+A+4k, another field)");
    g.setState(states::Halt);
    return false;
}

// The tween arrays' I offsets (ten entries each: dwords at base + 4k, bytes at base + k) and S's rectangle arrays (x,
// y, w, h, source x, y, w, h at rects + 0x28 j), which a slot outside 0..9 indexes on into the next fields. Hiver and
// Automne the same (sh FUN_10020d90 / FUN_10020f90 / FUN_100211a0 / FUN_10021340 / FUN_10025070, sa FUN_1001d9b0 /
// FUN_1001dbb0 / FUN_1001ddc0 / FUN_1001df60 / FUN_10021520), Ete 4 lower (FUN_1001d540, FUN_1001d740) with S's
// rectangles at 0x15ec, Printemps' own (FUN_1001d780, FUN_1001d980; S+0x15e0). Printemps has no bf / c0 and Ete none
// either: their fields those two alone reach are 0 there.
struct TweenAt {
    uint32_t lastX, lastY, running, halfWidth, armed, loop, repeat, angle, x0, y0, w0, h0, a0, mode, x1, y1, w1, h1,
        a1, duration, x, y, w, h, alpha, start, rects;
};
const TweenAt& tweenAt(Volume v) {
    static const TweenAt sh{0x1d44, 0x1d6c, 0x1d9e, 0x1dd0, 0x1df8, 0x1e04, 0x1e2c, 0x1e54, 0x1e7c, 0x1ea4,
                            0x1ecc, 0x1ef4, 0x1f1c, 0x1f44, 0x1f50, 0x1f78, 0x1fa0, 0x1fc8, 0x1ff0, 0x2018,
                            0x2040, 0x2068, 0x2090, 0x20b8, 0x20e0, 0x2108, 0x1634};
    static const TweenAt se{0x1d40, 0x1d68, 0x1d9a, 0x1dcc, 0x1df4, 0x1e00, 0x1e28, 0x1e50, 0x1e78, 0x1ea0,
                            0x1ec8, 0x1ef0, 0x1f18, 0x1f40, 0x1f4c, 0x1f74, 0x1f9c, 0x1fc4, 0x1fec, 0x2014,
                            0x203c, 0x2064, 0x208c, 0x20b4, 0x20dc, 0x2104, 0x15ec};
    static const TweenAt sp{0, 0, 0x20a8, 0x20dc, 0x2104, 0x2110, 0x2138, 0x2160, 0x2188, 0x21b0,
                            0x21d8, 0x2200, 0x2228, 0x2250, 0x225c, 0x2284, 0x22ac, 0x22d4, 0x22fc, 0x2324,
                            0, 0, 0, 0, 0x23ec, 0, 0x15e0};
    return v == Volume::Printemps ? sp : v == Volume::Ete ? se : sh;
}

// One slot k of -2..28 outside the ten as the DLL's code reaches its tween fields: each MOV a store or read through
// I's byte view (interp_bytes.hpp; a stop is thrown: the error and state 6 with its class), each rectangle store a
// dword of S through the name block's view (setNameDword), in the DLL's order.
struct RunTween {
    Game& g;
    int k;
    const TweenAt& at;
    RunTween(Game& game, int slot) : g(game), k(slot), at(tweenAt(game.volume())) {}
    uint32_t dw(uint32_t base) const { return base + static_cast<uint32_t>(k) * 4u; }
    uint32_t by(uint32_t base) const { return base + static_cast<uint32_t>(k); }
    void put(uint32_t base, int32_t v, const char* what) const {
        const auto u = static_cast<uint32_t>(v);
        storeInterpBytes(g, dw(base),
                         {static_cast<uint8_t>(u), static_cast<uint8_t>(u >> 8), static_cast<uint8_t>(u >> 16),
                          static_cast<uint8_t>(u >> 24)},
                         what, InterpStore::ByOpcode);
    }
    void putByte(uint32_t base, uint8_t v, const char* what) const {
        storeInterpBytes(g, by(base), {v}, what, InterpStore::ByOpcode);
    }
    int32_t get(uint32_t base, const char* what) const {
        return static_cast<int32_t>(readInterpDword(g, dw(base), what));
    }
    uint8_t getByte(uint32_t base, const char* what) const { return readInterpByte(g, by(base), what); }
    // S's rectangle array j (0 x, 1 y, 2 w, 3 h, 4 source x, 5 source y, 6 source w, 7 source h), entry k.
    void rect(uint32_t j, int32_t v) const {
        const int64_t off = int64_t{at.rects} + 0x28 * int64_t{j} + 4 * int64_t{k};
        setNameDword(g, static_cast<uint32_t>(off - int64_t{nameBlock(g.volume()).base}), static_cast<uint32_t>(v));
    }
};

// FUN_10025070 (sa FUN_10021520) for a slot outside the ten (c0's), every access in its order: an end alpha of 0
// clears the name and destroys the layer and the last position; a running slot then disarms, commits its end to S's
// rectangle, the last position and the alpha (an end alpha of 0 the clear again) and zeroes its values.
void finishRunSlot(Game& g, int k) {
    const RunTween r(g, k);
    const TweenAt& o = r.at;
    auto clearLayer = [&] {
        clearRunSlotName(g, k, "c0's finish: the slot name");  // 1002509c / 100251ce
        destroyRunLayer(g, k);                                // 100250a1..100250bf / 100251d3..100251eb
        r.put(o.lastX, 0, "c0's finish: the last x");        // 100250c6 / 100251f6
        r.put(o.lastY, 0, "c0's finish: the last y");        // 100250cd / 100251fd
    };
    if (r.get(o.a1, "c0's finish: the end alpha") == 0) clearLayer();  // 10025080
    if (r.getByte(o.running, "c0's finish: the running byte") == 0) return;  // 100250d4
    r.putByte(o.armed, 0, "c0's finish: the armed byte");      // 100250e1
    r.putByte(o.running, 0, "c0's finish: the running byte");  // 100250e8
    const int32_t left = sub32(r.get(o.x1, "c0's finish: the end x"), r.get(o.halfWidth, "c0's finish: the half width"));
    r.put(o.loop, 0, "c0's finish: the loop");      // 100250fd
    r.put(o.repeat, 0, "c0's finish: the repeat");  // 10025104
    r.put(o.angle, 0, "c0's finish: the angle");    // 1002510b
    r.rect(0, left);                                 // 10025119
    const bool hop = r.getByte(o.mode, "c0's finish: the mode byte") == 4;  // 10025120
    r.rect(1, hop ? r.get(o.y0, "c0's finish: the start y") : r.get(o.y1, "c0's finish: the end y"));
    r.rect(2, r.get(o.w1, "c0's finish: the end width"));   // 10025147
    r.rect(3, r.get(o.h1, "c0's finish: the end height"));  // 10025155
    r.rect(4, 0);                                            // 10025163
    r.rect(5, 0);                                            // 1002516a
    r.rect(6, r.get(o.w1, "c0's finish: the end width"));   // 10025171
    r.rect(7, r.get(o.h1, "c0's finish: the end height"));  // 1002517f
    const int32_t x1 = r.get(o.x1, "c0's finish: the end x");     // 1002518d
    const int32_t a1 = r.get(o.a1, "c0's finish: the end alpha");  // 10025194
    r.put(o.lastX, x1, "c0's finish: the last x");                 // 1002519b
    const int32_t y1 = r.get(o.y1, "c0's finish: the end y");     // 100251a2
    r.put(o.alpha, a1, "c0's finish: the alpha");                  // 100251a9
    r.put(o.lastY, y1, "c0's finish: the last y");                 // 100251b0
    if (a1 == 0) clearLayer();                                     // 100251b7
    for (uint32_t f : {o.halfWidth, o.x0, o.y0, o.w0, o.h0, o.x1, o.y1, o.w1, o.h1, o.x, o.y, o.w, o.h})
        r.put(f, 0, "c0's finish: the tween values");  // 10025204..10025258
    r.putByte(o.mode, 0, "c0's finish: the mode byte");  // 1002525f
}
uint32_t stay(const Instruction& ins) { return static_cast<uint32_t>(ins.offset); }

// The slot's end committed to the scene's rectangle (the natural finish, Hiver 100276be..1002779e;
// Printemps 10022830..100228f7, which always takes y1): x1 - half width, y (y0 for mode 4), w1, h1,
// source (0, 0, w1, h1); an end alpha of 0 forgets the name and destroys the layer.
void commitEnd(Game& g, int i, bool hopKeepsY) {
    SceneState& s = g.scene;
    const SlotTween& t = g.anim.tween[static_cast<size_t>(i)];
    SlotRect& r = s.rect[static_cast<size_t>(i)];
    r.x = sub32(t.x1, t.halfWidth);
    r.y = (hopKeepsY && t.mode == 4) ? t.y0 : t.y1;
    r.w = t.w1;
    r.h = t.h1;
    r.sx = 0;
    r.sy = 0;
    r.sw = t.w1;
    r.sh = t.h1;
    if (t.a1 == 0) {
        s.slotName[static_cast<size_t>(i)].clear();
        destroyLayer(s.slots[static_cast<size_t>(i)]);
    }
}

// The list of ops bf / c0: count byte 2, slots (MOVZX) from byte 3, read from the op's 16-byte copy of its
// header (Hiver 100211a4..100211bf to 0x10b2b130, 1002134c..1002136b to 0x10b2b2cc). Past 13 the slots are read on
// from the globals after the copy (other ops' header copies, the choice particles: readGlobalByte), still inside
// the copy block for any count (Hiver bf up to 0x10b2b231, c0 up to 0x10b2b3cd). A heap byte there (copied from
// past a script's end: B, heap contents) and a slot past the layer run (inRun: B) are the error and state 6: nullopt
// then. The reads themselves stay inside the DLL's .data and never fault. The list holds the bytes as read; `signedRun`
// (c0's): the layer run is reached with the byte sign-extended (its finish's MOVSX, sh 10025079, sa 10021529), so 0xfe
// / 0xff are the run's dwords -2 / -1.
std::optional<std::vector<int>> slotList(Game& g, const Instruction& ins, bool signedRun = false) {
    const unsigned n = g.u8(ins, 2);
    const uint32_t copy = g.globals.copyAddress(ins.op);
    std::vector<int> list;
    for (unsigned k = 0; k < n; ++k) {
        int slot;
        if (k < 13 || copy == 0) {
            slot = g.u8(ins, 3 + k);  // within the copy: the instruction's own bytes
        } else {
            const std::optional<uint8_t> b = readGlobalByte(g, copy + 3 + k);
            if (!b) {
                // B: the slot is a heap byte that Nyanroid does not hold.
                g.diagnostics().errors.push_back(g.where() + ": slot " + std::to_string(k) +
                                                 " of the list is read from heap bytes past the op's copy");
                g.setState(states::Halt);
                return std::nullopt;
            }
            slot = *b;
        }
        if (!inRun(g, signedRun ? static_cast<int8_t>(slot) : slot, "slot")) return std::nullopt;
        list.push_back(slot);
    }
    return list;
}

// Op 74's and bf's catch-up branch (Ete, Automne, Hiver; Hiver 10021104..1002113e): a slot that does
// not loop is disarmed and its last position set to its end.
void snapToEnd(Game& g, int i) {
    SlotTween& t = g.anim.tween[static_cast<size_t>(i)];
    if (t.loop != 0) return;
    t.armed = 0;
    t.running = 0;
    g.scene.slotX[static_cast<size_t>(i)] = t.x1;
    g.scene.slotY[static_cast<size_t>(i)] = t.y1;
}

// The start of op 74 and bf (Hiver 10021150..1002117c): an armed slot runs, its layer is shown, the
// clock starts.
void startSlot(Game& g, int i) {
    SlotTween& t = g.anim.tween[static_cast<size_t>(i)];
    if (!t.armed) return;
    t.running = 1;
    Layer& layer = g.scene.slots[static_cast<size_t>(i)];
    if (layer.exists) layer.visible = true;  // +0x3c(layer, 1)
    t.start = g.now();
}

}  // namespace

void AnimState::tweenFrame(Game& g) {
    // Hiver FUN_10027260; Ete FUN_100227d0 and Automne FUN_10022f60 are the same code; Printemps
    // FUN_100224b0 has modes 0..3 only and tests the end before the loop flag.
    const bool printemps = g.volume() == Volume::Printemps;
    for (int i = 0; i < 10; ++i) {
        SlotTween& t = tween[static_cast<size_t>(i)];
        if (!t.running) continue;  // 100272e8
        const int32_t e = static_cast<int32_t>(g.now() - t.start);  // 100272f6..10027304
        const int32_t D = t.duration;
        t.elapsed = e;  // 10027320
        // Every divide by D below is an IDIV (Hiver 10027311, 100274cd..10027501, 10027518, 100275d3 / 100275e5,
        // 1002761c; sp from 10022561, se from 10022881, sa from 10023011): A, D = 0 ends the process at the first
        // (each frame of a running tween reaches it), D = -1 at the first whose product is INT32_MIN.
        auto div = [&](int32_t a, const char* at) { return idiv(g, a, D, at); };
        const int32_t turn = div(mul32(t.angle, e), "a sprite tween's turn (10027311)");  // 1002730a..10027311
        const int32_t dX = sub32(t.x1, t.x0), dY = sub32(t.y1, t.y0), dW = sub32(t.w1, t.w0), dH = sub32(t.h1, t.h0);
        int32_t X = 0, Y = 0, W = 0, H = 0;  // the default case (100275b0)
        // MOVSX of the mode byte, compared unsigned (1002737a..10027389; Printemps `CMP EAX,3`, 100225d6).
        const uint32_t mode = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(t.mode)));
        if (mode <= (printemps ? 3u : 5u)) {
            switch (mode) {
            case 0: {  // 10027396: f = log10(9 sin t + 1)
                const double sine = std::sin(radians(turn));
                const double nine = sine * 9.0;  // 0x10070c10
                // log10 of 0 or less (sin t = -1/9 or below) is a math error: the CRT's error path (B where a store
                // made its flag non-zero: globals.hpp libmErrorSupport).
                if (!(nine + 1.0 > 0.0)) libmErrorSupport(g, "a sprite tween's log10 (mode 0)");
                const double f = std::log10(nine + 1.0);  // 0x10070c08, FUN_10066580
                X = along(t.x0, dX, f);
                Y = along(t.y0, dY, f);
                W = along(t.w0, dW, f);
                H = along(t.h0, dH, f);
                break;
            }
            case 1: {  // 10027407: f = sin t
                const double f = std::sin(radians(turn));
                X = along(t.x0, dX, f);
                Y = along(t.y0, dY, f);
                W = along(t.w0, dW, f);
                H = along(t.h0, dH, f);
                break;
            }
            case 2: {  // 10027467: f = cos t
                const double f = std::cos(radians(turn));
                X = along(t.x0, dX, f);
                Y = along(t.y0, dY, f);
                W = along(t.w0, dW, f);
                H = along(t.h0, dH, f);
                break;
            }
            case 3:  // 100274c7: linear, integer
                X = add32(div(mul32(e, dX), "a sprite tween's x (100274cd)"), t.x0);
                Y = add32(div(mul32(e, dY), "a sprite tween's y (100274d9)"), t.y0);
                W = add32(div(mul32(e, dW), "a sprite tween's width (100274ef)"), t.w0);
                H = add32(div(mul32(e, dH), "a sprite tween's height (10027501)"), t.h0);
                break;
            case 4: {  // 1002750e: x linear, y = y0 + dY sin 2t (a hop), w / h with sin t
                X = add32(div(mul32(e, dX), "a sprite tween's x (10027518)"), t.x0);
                Y = along(t.y0, dY, std::sin(radians(add32(turn, turn))));
                const double f = std::sin(radians(turn));
                W = along(t.w0, dW, f);
                H = along(t.h0, dH, f);
                break;
            }
            case 5: {  // 10027567: x = x0 + dX sin 2t, y / w / h with sin t
                X = along(t.x0, dX, std::sin(radians(add32(turn, turn))));
                const double f = std::sin(radians(turn));
                Y = along(t.y0, dY, f);
                W = along(t.w0, dW, f);
                H = along(t.h0, dH, f);
                break;
            }
            default:
                break;
            }
        }
        // The alpha, always linear (100275b4..100275eb).
        const int32_t dA = sub32(t.a1, t.a0);
        int32_t A;
        if (dA < 0) {
            const int32_t magnitude = dA == INT32_MIN ? INT32_MIN : -dA;
            A = sub32(t.a0, div(mul32(magnitude, e), "a sprite tween's alpha (100275d3)"));
        } else {
            A = add32(div(mul32(e, dA), "a sprite tween's alpha (100275e5)"), t.a0);
        }
        t.alpha = A;  // 100275f5
        t.y = Y;
        t.w = W;
        t.x = sub32(X, t.halfWidth);  // 10027614: x is the unscaled centre
        t.h = H;
        const int32_t progress = div(mul32(e, 0xff), "a sprite tween's progress (1002761c)");  // 100275fb..1002761c
        const Input& in = g.input();
        if (printemps) {
            // 100227ca..100228ff: the end or the skip inputs first; then a looping tween restarts, else
            // one repeat is used up and the last one finishes.
            if (!(progress >= 0xff || in.ctrl || g.configByte(0xd0) != 0 || g.skipping())) continue;
            g.clearInput();  // 100227f4..10022817
            if (t.loop != 0) {
                t.start = g.now();
                continue;
            }
            t.repeat = sub32(t.repeat, 1);
            if (t.repeat >= 0) {
                t.start = g.now();
                continue;
            }
            t.running = 0;  // 10022838
            commitEnd(g, i, false);
            continue;
        }
        if (t.loop != 0) {  // 10027624: a looping tween restarts at its end; skip does not end it
            if (progress >= 0xff) t.start = g.now();
            continue;
        }
        if (!(progress >= 0xff || in.ctrl || g.configByte(0xd0) != 0 || g.skipping())) continue;  // 10027665..10027689
        g.clearInput();  // 1002768d..100276ae
        t.repeat = sub32(t.repeat, 1);  // 100276b4
        if (t.repeat >= 0) {
            t.start = g.now();  // 10027630
            continue;
        }
        t.running = 0;  // 100276ca (the armed byte stays set)
        commitEnd(g, i, true);
    }
}

void AnimState::finishSlot(Game& g, int slot) {
    SceneState& s = g.scene;
    SlotTween& t = tween[static_cast<size_t>(slot)];
    const size_t i = static_cast<size_t>(slot);
    if (g.volume() == Volume::Printemps) {
        // FUN_10020bc0: a running slot only; no last position, no clearing of the tween values.
        if (!t.running) return;  // 10020bc9
        t.armed = 0;
        t.running = 0;
        t.loop = 0;
        t.repeat = 0;
        t.angle = 0;
        t.alpha = t.a1;  // 10020c67
        commitEnd(g, slot, false);
        return;
    }
    // Hiver FUN_10025070 (se FUN_10020da0, sa FUN_10021520).
    if (t.a1 == 0) {  // 10025080: any slot whose end alpha is 0, running or not
        s.slotName[i].clear();
        destroyLayer(s.slots[i]);
        s.slotX[i] = 0;
        s.slotY[i] = 0;
    }
    if (!t.running) return;  // 100250d4
    t.armed = 0;
    t.running = 0;
    t.loop = 0;
    t.repeat = 0;
    t.angle = 0;
    SlotRect& r = s.rect[i];
    r.x = sub32(t.x1, t.halfWidth);
    r.y = t.mode == 4 ? t.y0 : t.y1;
    r.w = t.w1;
    r.h = t.h1;
    r.sx = 0;
    r.sy = 0;
    r.sw = t.w1;
    r.sh = t.h1;
    s.slotX[i] = t.x1;
    s.slotY[i] = t.y1;
    t.alpha = t.a1;
    if (t.a1 == 0) {  // 100251b7..100251fd
        s.slotName[i].clear();
        destroyLayer(s.slots[i]);
        s.slotX[i] = 0;
        s.slotY[i] = 0;
    }
    t.halfWidth = 0;  // 10025204..1002525f (a1, the duration, a0 and the start stay)
    t.x0 = t.y0 = t.w0 = t.h0 = 0;
    t.x1 = t.y1 = t.w1 = t.h1 = 0;
    t.x = t.y = t.w = t.h = 0;
    t.mode = 0;
}

namespace {

// tweenFrame's curves at `e` ms without its truncations (the turn to whole degrees, the place to whole pixels); the
// slot's rectangle as its draw takes it. nullopt outside the tween's time, and for a curve tweenFrame has no case for.
std::optional<Pose> tweenPose(const SlotTween& t, double e, bool printemps, const SlotRect& r) {
    if (t.duration <= 0 || t.mode > (printemps ? 3 : 5)) return std::nullopt;
    // Past its end (a run's last frame can be, by less than a frame) it is where the game put it.
    if (e < 0 || e > t.duration) return std::nullopt;
    const double part = e / t.duration;
    const double turn = t.angle * part * std::numbers::pi / 180.0;
    const double sine = std::sin(turn), twice = std::sin(2 * turn);
    double x = part, y = part, size = part;  // 3: linear
    switch (t.mode) {
    case 0:
        if (!(sine * 9.0 + 1.0 > 0.0)) return std::nullopt;
        x = y = size = std::log10(sine * 9.0 + 1.0);
        break;
    case 1: x = y = size = sine; break;
    case 2: x = y = size = std::cos(turn); break;
    case 4: y = twice, size = sine; break;
    case 5: x = twice, y = size = sine; break;
    default: break;
    }
    const auto at = [](int32_t from, int32_t to, double f) {
        return static_cast<float>(from + (static_cast<double>(to) - from) * f);
    };
    return Pose{at(t.x0, t.x1, x) - static_cast<float>(t.halfWidth), at(t.y0, t.y1, y), at(t.w0, t.w1, size),
                at(t.h0, t.h1, size), 0, 0, static_cast<float>(r.sw), static_cast<float>(r.sh), at(t.a0, t.a1, part)};
}

// Whether a pose is the place of a sprite at rest, but for a rounding.
bool restsAt(const Pose& p, const SlotRect& r) {
    const auto near = [](float a, int32_t b) { return std::fabs(a - static_cast<float>(b)) <= 1.0f; };
    return p.alpha == 255.0f && near(p.dx, r.x) && near(p.dy, r.y) && near(p.dw, r.w) && near(p.dh, r.h) && r.sx == 0 &&
           r.sy == 0;
}

}  // namespace

Track AnimState::slotTrack(const Game& g, int slot) const {
    const size_t i = static_cast<size_t>(slot);
    const SlotTween& t = tween[i];
    const SlotRect& r = g.scene.rect[i];
    const uint64_t name = trackName(g.scene.slots[i].image);
    const bool printemps = g.volume() == Volume::Printemps;
    // The time this frame's values were computed from: tweenFrame may have stored the next run's start already.
    const uint32_t start = g.now() - static_cast<uint32_t>(t.elapsed);
    const uint64_t run = trackKey(TrackedThing::SlotTween, slot, name, start);
    const auto rest = [&](int32_t x, int32_t y, int32_t w, int32_t h) {
        return trackKey(TrackedThing::Slot, slot, name, static_cast<uint32_t>(x), static_cast<uint32_t>(y),
                        static_cast<uint32_t>(w), static_cast<uint32_t>(h));
    };
    Track note;
    if (t.running) {
        note.key = run;
        // (By the frames' own time, FrameClock::even, which can lie a part of a millisecond past the end.)
        if (t.elapsed >= 0 && t.elapsed <= t.duration)
            note.pose = tweenPose(t, std::min(g.clock().even(static_cast<uint32_t>(t.elapsed)), double(t.duration)), printemps, r);
        // Its first frame moves on from where the sprite stood, if it stood there.
        if (const auto first = tweenPose(t, 0, printemps, r); first && first->alpha == 255.0f)
            note.from = rest(static_cast<int32_t>(std::lround(first->dx)), static_cast<int32_t>(std::lround(first->dy)),
                             static_cast<int32_t>(std::lround(first->dw)), static_cast<int32_t>(std::lround(first->dh)));
        // Started again in this frame's tweenFrame (a loop, a repeat), from the place it ends at (a hop on the spot).
        if (t.start != start) {
            const auto near = [](float a, float b) { return std::fabs(a - b) <= 1.0f; };
            const auto last = tweenPose(t, t.duration, printemps, r), again = tweenPose(t, 0, printemps, r);
            if (last && again && near(last->dx, again->dx) && near(last->dy, again->dy) && near(last->dw, again->dw) &&
                near(last->dh, again->dh) && last->alpha == again->alpha)
                note.onto = trackKey(TrackedThing::SlotTween, slot, name, t.start);
        }
        return note;
    }
    note.key = rest(r.x, r.y, r.w, r.h);
    // Ended by its own time in this frame's tweenFrame, at the end of its curve: still that run.
    if (t.duration > 0 && t.elapsed >= t.duration && t.start == start) {
        const auto last = tweenPose(t, t.duration, printemps, r);
        if (last && restsAt(*last, r)) note.key = run;
    }
    return note;
}

void AnimState::animate(Game& g, int index) {
    // Hiver FUN_1002a070 (sp FUN_10025230, se FUN_100255d0, sa FUN_10025d60: the same instructions at their
    // offsets, the same 99 double constants): a switch on the type byte (`CMP 0x23; JA` to the return,
    // table 0x1002dd28; sp 0x10028ee8, se 0x10029288, sa 0x10029a18), each type a small state machine on
    // the phase byte (MOVSX; 0, 1 and for some 2 handled, any other returns) on the clock. Every
    // timeGetTime of one call reads the one virtual clock here. e is now - timer (unsigned); e * k / T is
    // a wrapping IMUL and a DIV (T = 0 faults); "tick" is the `e <= T` (JBE) return.
    AnimatedSprite& a = sprite[static_cast<size_t>(index)];
    const uint32_t now = g.now();
    const uint32_t T = a.frameTime;
    const uint8_t type = a.type;
    auto elapsed = [&] {
        // e is timeGetTime minus the timer. Only a timer the animator stored (restart: timeGetTime then, Nyanroid's
        // clock then) gives a difference Nyanroid's clock measures as the PC's does. A timer a script stored (S's byte
        // view, AnimatedSprite::timerStored) or one still holding the reset's zero (FUN_1001cf00, sh 1001d316; no
        // restart since: reached only with a phase byte other than 0 that no phase 0 of the animator's set, i.e. one a
        // script stored through the byte view, phase 0 restarting first) gives timeGetTime minus a known number: the
        // PC's own timeGetTime (its uptime for the zero), which Nyanroid's clock, its own, cannot give (B).
        if (a.timerStored != 0 || !a.timerClock) {
            fail(g.where() + ": animated sprite " + std::to_string(index) + " measures its time from a timer " +
                 (a.timerStored != 0 ? "a script stored" : "the reset's zero, no timeGetTime stored since") +
                 " (B: the PC's timeGetTime minus it; Nyanroid's clock is its own, not the PC's)");
        }
        return static_cast<uint32_t>(now - a.timer);
    };
    auto ratio = [&](uint32_t k) { return (elapsed() * k) / T; };
    auto due = [&] { return elapsed() > T; };
    // Every such DIV is preceded by XOR EDX,EDX, so only T = 0 faults: #DE, which ends the process as the IDIVs
    // do (A; the game closes). Called where each type's phase first divides.
    auto timeFault = [&] {
        if (T == 0)
            g.crash("an animated sprite of type " + std::to_string(type) +
                    ": DIV by a frame time of 0 (FUN_1002a070) raises #DE: the process ends");
    };
    // The rectangle the balloon types draw from the sheet before their update, at the second rectangle,
    // unshaken (MOVSX words; DrawLayerXYWHAlpha, which skips a hidden sheet).
    auto drawSecond = [&](int32_t dx, int32_t sx, int32_t sy, int32_t sw, int32_t sh) {
        drawRunXYWHAlpha(g, 27, a.x2 + dx, a.y2, a.w2, a.h2, sx, sy, sw, sh, 0xff);  // [I+0x27b0]
    };
    // Phase-0 tails.
    auto begin = [&] {  // 1002a1b7: counter, clock, phase 1
        a.counter = 0;
        a.restart(now);
        a.phase = 1;
    };
    auto beginAtCentre = [&](int16_t centreY) {  // 1002a50c / 1002b527 / 1002c06e / 1002a834 / 1002dcbe
        a.counter = 0;
        a.restart(now);
        a.centreX = a.x;
        a.centreY = centreY;
        a.phase = 1;
    };
    auto beginSaved = [&] {  // 1002c37a, 1002c9a0: the centre, kept in the second rectangle's w / h too
        a.counter = 0;
        a.alpha = 0;
        a.restart(now);
        a.phase = 1;
        a.centreX = a.x;
        a.centreY = a.y;
        a.h2 = a.y;
        a.w2 = a.x;
    };
    // The balloon's phase 0 (types 3..8, 0x1f, 0x20, 0x22, 0x23): the second rectangle a point at (x, y), the
    // sprite's source, centre (x, y + 0x7a).
    auto beginBalloon = [&](int16_t w, int16_t h, int16_t sx, int16_t sy, int16_t sw, int16_t sh) {
        a.x2 = a.x;
        a.y2 = a.y;
        a.w2 = 0;
        a.h2 = 0;
        a.w = w;
        a.h = h;
        a.sx = sx;
        a.sy = sy;
        a.sw = sw;
        a.sh = sh;
        a.alpha = 0;
        beginAtCentre(word(a.y + 0x7a));
    };
    // The balloon's phase 1: it grows to 0x92 x 0x7a from its lower left (or lower right) corner; at the
    // end it is whole at (x, y). Returns true when it ended this frame.
    auto growBalloon = [&](bool fromRight) {
        a.w2 = word(ratio(0x92));
        a.h2 = word(ratio(0x7a));
        a.x2 = fromRight ? word(a.centreX - a.w2 + 0x92) : a.centreX;
        a.y2 = word(a.centreY - a.h2);
        if (!due()) return false;
        a.x2 = a.x;
        a.y2 = a.y;
        a.w2 = 0x92;
        a.h2 = 0x7a;
        return true;
    };
    // 1002a65b: the fade in over T, then phase 3.
    auto fadeIn = [&] {
        a.alpha = static_cast<int32_t>(ratio(0xff));
        if (a.alpha < 0xff) return;  // signed
        a.restart(now);
        a.alpha = 0xff;
        a.phase = 3;
    };
    // A frame step (types 0, 1, 9, 0xa, 0x13, 0x1e; 0x1f, 0x20, 0x22, 0x23 phase 2): tick, the next frame
    // down the sheet (a word IMUL of the counter's low word), the clock restarted. Returns false on the
    // tick.
    auto step = [&](int k, int base) {
        if (!due()) return false;
        a.counter = add32(a.counter, 1);
        a.sy = word(static_cast<uint16_t>(a.counter) * k + base);
        a.restart(now);
        return true;
    };
    // The trigonometric types: the counter's degrees (FILD of the dword), the CRT sine or cosine, a FMUL by
    // a constant, maybe a FIADD-like add of a word, then the CRT truncation.
    auto sine = [](int32_t degrees) { return std::sin(radians(degrees)); };
    auto cosine = [](int32_t degrees) { return std::cos(radians(degrees)); };
    auto toWord = [](double v) { return word(static_cast<uint32_t>(truncate(v))); };
    // Types 0x14..0x19's end (1002c2c4.., 1002c516.., 1002cb4e..): tick; a looping sprite starts again from
    // the centre kept in the second rectangle, else phase 2.
    auto swayEnd = [&] {
        if (!due()) return;
        if (a.loop == 0) {
            a.phase = 2;  // 1002dc38
            return;
        }
        a.restart(now);
        a.counter = 0;
        a.alpha = 0;
        a.centreX = a.w2;
        a.centreY = a.h2;
    };

    switch (type) {
    case 0:
    case 1:
        // Three frames of 0x50 (0x52) x 0x3b down the sheet at sx 0 (700).
        if (a.phase == 0) {  // type 0 1002a16f, type 1 1002a1d8
            a.w = type == 0 ? 0x50 : 0x52;
            a.sx = type == 0 ? 0 : 700;
            a.h = 0x3b;
            a.sy = 0;
            a.sw = a.w;
            a.sh = 0x3b;
            begin();
        } else if (a.phase == 1) {  // 1002a0b6
            if (!step(0x3b, 0)) return;
            if (a.loop != 0) {
                if (a.counter <= 2) return;  // 1002a10b
                a.counter = 0;               // 1002a120
                a.sy = 0;
                a.restart(now);
            } else if (a.counter >= 2) {  // 1002a14a: stays on frame 2
                a.phase = 2;
            }
        }
        return;
    case 2:
        // A pop at the centre: grow 0 -> 30 x 52 and fade in over T, then shrink and fade out
        // (1002a3de..1002a4cb, 1002a2e0..1002a3db).
        if (a.phase == 0) {
            a.w = 0x1e;
            a.h = 0x34;
            a.sx = 0x5b;
            a.sy = 0x2a;
            a.sw = 0x1e;
            a.sh = 0x34;
            a.alpha = 0;
            beginAtCentre(a.y);  // 1002a50c
            return;
        }
        if (a.phase != 1 && a.phase != 2) return;
        timeFault();
        if (a.phase == 1) {
            a.w = word(ratio(0x1e));
            a.h = word(ratio(0x34));
            a.x = word(a.centreX - a.w / 2);
            a.y = word(a.centreY - a.h / 2);
            a.alpha = static_cast<int32_t>(ratio(0xff));
            if (a.alpha < 0xff) return;
            a.restart(now);  // 1002a4a0
            a.alpha = 0xff;
            a.phase = 2;
        } else {
            a.w = word(0x1e - word(ratio(0x1e)));
            a.h = word(0x34 - word(ratio(0x34)));
            a.x = word(a.centreX - a.w / 2);
            a.y = word(a.centreY - a.h / 2);
            a.alpha = static_cast<int32_t>(0xffu - ratio(0xff));
            if (a.alpha > 0) return;
            a.restart(now);
            a.alpha = 0;
            a.phase = 3;  // 1002a3ca: phase 3 does nothing, the sprite stays active
        }
        return;
    case 3: case 4: case 5: case 6: case 7: case 8: {
        // A speech balloon (the second rectangle, sheet (0x1a8, 0xf8 / 0x78) 0x92 x 0x7a) grows from its
        // lower corner over T, then the sprite grows from its centre and fades in over T. Odd types grow
        // from the left, even ones from the right. Hiver 3 1002a59c, 4 1002a8a0, 5 1002aaa6, 6 1002ad0a,
        // 7 1002aeea, 8 1002b0e7.
        const bool right = (type % 2) == 0;
        drawSecond(0, 0x1a8, right ? 0x78 : 0xf8, 0x92, 0x7a);
        const int pair = (type - 3) / 2;  // 3/4, 5/6, 7/8
        if (a.phase == 0) {
            static constexpr int16_t kSource[3][4] = {
                {0x87, 0xcb, 0x1a, 0x4c}, {0xae, 0, 0x3e, 0x40}, {0x140, 0, 0x3a, 0x48}};
            const int16_t* s = kSource[pair];
            const int16_t sy = type == 6 ? 0x8c : type == 8 ? 0xb2 : s[1];
            beginBalloon(0, 0, s[0], sy, s[2], s[3]);
            return;
        }
        if (a.phase == 1) {
            timeFault();
            if (!growBalloon(right)) return;
            // The sprite's centre in the balloon: 3 (0x52, 0x61), 4 (0x44, 0x61), 5 (0x50, 0x3e),
            // 6 (0x42, 0x3e), 7 (0x50, 0x3b), 8 (0x42, 0x3b); then the clock and phase 2 (1002a7a9).
            static constexpr int16_t kCentreY[3] = {0x61, 0x3e, 0x3b};
            const int16_t dx = type == 3 ? 0x52 : type == 4 ? 0x44 : right ? 0x42 : 0x50;
            a.centreX = word(a.x + dx);
            a.centreY = word(a.y + kCentreY[pair]);
            a.restart(now);
            a.phase = 2;
            return;
        }
        if (a.phase != 2) return;
        // 1002a5ce (3 / 4: the bottom edge stays), 1002aaf8 (5 / 6), 1002af38 (7 / 8).
        timeFault();
        static constexpr int16_t kSize[3][2] = {{0x1a, 0x4c}, {0x3e, 0x40}, {0x3a, 0x48}};
        a.w = word(ratio(static_cast<uint32_t>(kSize[pair][0])));
        a.h = word(ratio(static_cast<uint32_t>(kSize[pair][1])));
        a.x = word(a.centreX - a.w / 2);
        a.y = pair == 0 ? word(a.centreY - a.h) : word(a.centreY - a.h / 2);
        fadeIn();
        return;
    }
    case 9:
    case 0xa:
        // Three frames of 0x54 x 0x4e at sx 0x248 (0x328); a looping one stays on the last frame's row
        // (sy is not reset, 1002b2d3..1002b35a).
        if (a.phase == 0) {  // 1002b366, 1002b39b
            a.w = 0x54;
            a.h = 0x4e;
            a.sx = type == 9 ? 0x248 : 0x328;
            a.sy = 0;
            a.sw = 0x54;
            a.sh = 0x4e;
            begin();  // 1002a1a7
        } else if (a.phase == 1) {
            if (!step(0x4e, 0)) return;
            if (a.counter < 2) return;
            if (a.loop != 0) {
                a.counter = 0;
                a.restart(now);
            } else {
                a.phase = 2;  // 1002db0a
            }
        }
        return;
    case 0xb:
    case 0xc:
        // A drift right (left) and down by (0x30, 0x18) over T while the alpha follows sin 0..180 degrees;
        // then alpha 0. Hiver 0xb 1002b3c5, 0xc 1002b551.
        if (a.phase == 0) {
            a.w = 0x42;
            a.h = 0x36;
            a.sx = type == 0xb ? 0x304 : 0x244;
            a.sy = 0x1ba;
            a.sw = 0x42;
            a.sh = 0x36;
            a.alpha = 0;
            beginAtCentre(a.y);  // 1002b510 / 1002a50c
            return;
        }
        if (a.phase != 1) return;
        timeFault();
        a.x = type == 0xb ? word(word(ratio(0x30)) + a.centreX) : word(a.centreX - word(ratio(0x30)));
        a.y = word(word(ratio(0x18)) + a.centreY);
        a.counter = static_cast<int32_t>(ratio(0xb4));
        a.alpha = truncate(sine(a.counter) * 255.0);  // 1002b46d..1002b494
        if (!due()) return;
        a.alpha = 0;
        a.phase = 2;
        return;
    case 0xd:
    case 0xe:
        // Grows from its centre to 0x2a x 0x30 over T (looping: pulses with sin 0..180 degrees).
        // Hiver 0xd 1002b64e, 0xe 1002b7a9.
        if (a.phase == 0) {
            a.w = 0;
            a.h = 0;
            a.sx = type == 0xd ? 0x203 : 0x186;
            a.sy = type == 0xd ? 0x1d0 : 0x18e;
            a.sw = 0x2a;
            a.sh = 0x30;
            a.alpha = 0xff;
            beginAtCentre(a.y);  // 1002b7e8 -> 1002b527
            return;
        }
        if (a.phase != 1) return;
        timeFault();
        if (a.loop != 0) {  // 1002b671..1002b6e9
            a.counter = static_cast<int32_t>(ratio(0xb4));
            a.w = toWord(sine(a.counter) * 42.0);
            a.h = toWord(sine(a.counter) * 48.0);
        } else {  // 1002b6eb..1002b72b
            a.w = word(ratio(0x2a));
            a.h = word(ratio(0x30));
        }
        a.x = word(a.centreX - a.w / 2);  // 1002b732..1002b772
        a.y = word(a.centreY - a.h / 2);
        if (!due()) return;
        if (a.loop != 0) {
            a.counter = 0;
            a.restart(now);
        } else {
            a.phase = 2;  // 1002dc38
        }
        return;
    case 0xf:
        // A bob: y = cy + 24 sin (0..90 degrees), alpha 255 sin; then alpha 255 (1002b8a6..1002b95d; the
        // clock is not restarted, 1002a4af).
        if (a.phase == 0) {
            a.w = 0x12;
            a.h = 0x20;
            a.sx = 0x14e;
            a.sy = 0x116;
            a.sw = 0x12;
            a.sh = 0x20;
            a.alpha = 0;
            beginAtCentre(a.y);  // 1002b510
            return;
        }
        if (a.phase != 1) return;
        timeFault();
        a.counter = static_cast<int32_t>(ratio(0x5a));
        a.y = toWord(sine(a.counter) * 24.0 + static_cast<double>(a.centreY));
        a.alpha = truncate(sine(a.counter) * 255.0);
        if (!due()) return;
        a.alpha = 0xff;
        a.phase = 2;
        return;
    case 0x10:
    case 0x11:
    case 0x21: {
        // Two copies of the second rectangle side by side (sheet (0x1ac, 0) 0x3a x 0x2c, 0x3a apart; type
        // 0x21 (0x14, 0x186) 0x26 x 0x26, 0x2e apart) grow from their centre over T; a looping one then
        // pulses with the cosine (phase 2) forever; the sprite itself is 0 x 0. Hiver 0x10 1002b9e9, 0x11
        // 1002bd1e, 0x21 1002d6fc.
        const bool hearts = type != 0x21;
        if (hearts) {
            drawSecond(0, 0x1ac, 0, 0x3a, 0x2c);
            drawSecond(0x3a, 0x1ac, 0, 0x3a, 0x2c);
        } else {
            drawSecond(0, 0x14, 0x186, 0x26, 0x26);
            drawSecond(0x2e, 0x14, 0x186, 0x26, 0x26);
        }
        if (a.phase == 0) {  // 1002bc6f, 1002bf16
            a.x2 = a.x;
            a.y2 = a.y;
            a.w2 = a.h2 = 0;
            a.w = a.h = a.sx = a.sy = a.sw = a.sh = 0;
            a.alpha = 0;
            beginAtCentre(a.y);
            return;
        }
        if (a.phase == 1) {
            timeFault();
            a.w2 = word(ratio(hearts ? 0x3a : 0x26));
            a.h2 = word(ratio(hearts ? 0x2c : 0x26));
            a.x2 = word(a.centreX - a.w2 / 2);
            a.y2 = word(a.centreY - a.h2 / 2);
            if (!due()) return;  // 1002bbeb
            if (a.loop != 0) {
                a.restart(now);
                a.phase = 2;
            } else {
                a.phase = 3;  // 1002a3ca
            }
            return;
        }
        if (a.phase != 2) return;
        timeFault();
        const uint32_t degrees = type == 0x11 ? 0x5a : 0xb4;
        a.counter = static_cast<int32_t>(ratio(degrees));
        if (type == 0x10) {  // 1002ba98..1002baeb: FLD 29; FMUL ST1; FXCH; FABS; FADDP
            a.w2 = toWord(29.0 + std::fabs(cosine(a.counter) * 29.0));
            a.h2 = toWord(22.0 + std::fabs(cosine(a.counter) * 22.0));
        } else if (type == 0x11) {  // 1002bdc9..1002be14: FLD 29; FMUL ST1; FADDP
            a.w2 = toWord(cosine(a.counter) * 29.0 + 29.0);
            a.h2 = toWord(cosine(a.counter) * 22.0 + 22.0);
        } else {  // 1002d7ab..1002d7f2: FMUL 38; FABS
            a.w2 = toWord(std::fabs(cosine(a.counter) * 38.0));
            a.h2 = toWord(std::fabs(cosine(a.counter) * 38.0));
        }
        a.x2 = word(a.centreX - a.w2 / 2);
        a.y2 = word(a.centreY - a.h2 / 2);
        if (a.counter < static_cast<int32_t>(degrees)) return;  // signed
        a.restart(now);
        return;
    }
    case 0x12:
        // A wipe down: h 0 -> 0x66 over T, then phase 2 (no clock restart; 1002bfee..1002c0b7).
        if (a.phase == 0) {
            a.w = 0x3a;
            a.h = 0;
            a.sx = 0x16a;
            a.sy = 0xf6;
            a.sw = 0x3a;
            a.sh = 0x66;
            a.alpha = 0xff;
            beginAtCentre(a.y);  // 1002c06e
            return;
        }
        if (a.phase != 1) return;
        timeFault();
        a.h = word(ratio(0x66));
        if (due()) a.phase = 2;
        return;
    case 0x13:
        // Three frames of 0x36 x 0x6a, 0x6f apart, at sx 0xfe (1002c0d0..1002c1a8).
        if (a.phase == 0) {
            a.w = 0x36;
            a.h = 0x6a;
            a.sx = 0xfe;
            a.sy = 0;
            a.sw = 0x36;
            a.sh = 0x6a;
            a.alpha = 0xff;
            begin();  // 1002a1b7
        } else if (a.phase == 1) {
            if (!step(0x6f, 0)) return;
            if (a.counter < 2) return;
            if (a.loop != 0) {
                a.counter = 0;  // 1002a26e
                a.sy = 0;
                a.restart(now);
            } else {
                a.phase = 2;  // 1002db0a
            }
        }
        return;
    case 0x14:
    case 0x15:
    case 0x16:
    case 0x17:
    case 0x18:
    case 0x19: {
        // Floating notes: n = e * 360 (180) / T degrees; x and y sway with the sine about the centre, the
        // alpha 255 sin(n / 2) (0x18 / 0x19: sin n). Hiver 0x14 1002c1b3, 0x15 1002c3f5, 0x16 1002c59a,
        // 0x17 1002c6e7, 0x18 1002c815, 0x19 1002ca47.
        if (a.phase == 0) {
            if (type <= 0x15) {  // 1002c33c..1002c375
                a.h = 0x2a;
                a.w = 0x28;
                a.sx = 0x154;
                a.sy = type == 0x14 ? 0x25a : 0x286;
                a.sw = 0x28;
                a.sh = 0x2a;
            } else if (type <= 0x17) {  // 1002c6b1..1002c6c3
                a.w = 0x42;
                a.h = 0x40;
                a.sx = type == 0x16 ? 0x154 : 0x112;
                a.sy = 0x214;
                a.sw = 0x42;
                a.sh = 0x40;
            } else {  // 1002c98e..1002c9a0
                a.h = 0x24;
                a.w = 0x10;
                a.sx = 0x18a;
                a.sy = type == 0x18 ? 0xc : 0x82;
                a.sw = 0x10;
                a.sh = 0x20;
            }
            beginSaved();
            return;
        }
        if (a.phase != 1) return;
        timeFault();
        const int32_t n = static_cast<int32_t>(ratio(type <= 0x17 ? 0x168 : 0xb4));
        a.counter = n;
        const double cx = static_cast<double>(a.centreX), cy = static_cast<double>(a.centreY);
        if (type <= 0x15) {
            // x = cx +- 30 sin(n / 4); y = cy - 30 sin(n / 3) (IDIV-free signed divisions, toward zero).
            const double swing = sine(n / 4) * 30.0;
            a.x = toWord(type == 0x14 ? swing + cx : cx - swing);  // FADDP / FSUBR
            a.y = toWord(cy - sine(n / 3) * 30.0);
            a.alpha = truncate(sine(n / 2) * 255.0);
        } else if (type <= 0x17) {
            // x = (8 sin n + cx) +- n / 10 (FADDP; FILD; FADDP / FSUBP); y = cy - 30 sin(n / 4).
            const double swing = sine(n) * 8.0 + cx;
            const double drift = static_cast<double>(n / 10);
            a.x = toWord(type == 0x16 ? swing + drift : swing - drift);
            a.y = toWord(cy - sine(n / 4) * 30.0);
            a.alpha = truncate(sine(n / 2) * 255.0);
        } else {
            // x = cx +- 16 sin(n / 2); y = cy - 8 sin(n / 2); alpha 255 sin n.
            const double swing = sine(n / 2) * 16.0;
            a.x = toWord(type == 0x18 ? swing + cx : cx - swing);
            a.y = toWord(cy - sine(n / 2) * 8.0);
            a.alpha = truncate(sine(n) * 255.0);
        }
        swayEnd();
        return;
    }
    case 0x1a:
    case 0x1b:
        // Blinks: the alpha 255 on odd counts, 0 on even, five times, then phase 2 (1002cbd1..1002cc87).
        if (a.phase == 0) {
            a.h = 0x2e;
            a.w = 0x1a;
            a.sx = 0x5c;
            a.sy = type == 0x1a ? 300 : 0xfe;
            a.sw = 0x1a;
            a.sh = 0x2e;
            beginSaved();  // 1002c37a
            return;
        }
        if (a.phase != 1) return;
        if (!due()) return;
        a.counter = add32(a.counter, 1);
        a.alpha = (a.counter % 2) != 0 ? 0xff : 0;  // AND 0x80000001: the signed remainder
        a.restart(now);  // 1002cc44
        if (a.counter > 4) a.phase = 2;
        return;
    case 0x1c:
    case 0x1d: {
        // A pop: w, h and alpha follow sin over 0..90 degrees (0x1c not looping) or 0..180, from the centre.
        // 0x1c ends keeping its alpha, 0x1d at alpha 0. Hiver 0x1c 1002cd29, 0x1d 1002ced8.
        if (a.phase == 0) {
            a.w = 0x24;
            a.h = 0x2e;
            a.sx = 0x58;
            a.sy = 0x2c;
            a.sw = 0x24;
            a.sh = 0x2e;
            a.alpha = 0;
            beginAtCentre(a.y);  // 1002c06e
            return;
        }
        if (a.phase != 1) return;
        timeFault();
        a.counter = static_cast<int32_t>(ratio(type == 0x1c && a.loop == 0 ? 0x5a : 0xb4));
        a.w = toWord(sine(a.counter) * 36.0);
        a.h = toWord(sine(a.counter) * 46.0);
        a.x = word(a.centreX - a.w / 2);
        a.y = word(a.centreY - a.h / 2);
        a.alpha = truncate(sine(a.counter) * 255.0);
        if (!due()) return;
        if (a.loop != 0) {  // 1002ce8b
            a.restart(now);
            a.counter = 0;
            a.alpha = 0;
        } else {
            if (type == 0x1d) a.alpha = 0;
            a.phase = 2;
        }
        return;
    }
    case 0x1e:
        // Three frames of 0xd8 x 0x88 from sy 0x1fe (1002cf8e..1002d0b8).
        if (a.phase == 0) {
            a.w = 0xd8;
            a.h = 0x88;
            a.sx = 0;
            a.sy = 0x1fe;
            a.sw = 0xd8;
            a.sh = 0x88;
            begin();  // 1002a1a7
        } else if (a.phase == 1) {
            if (!step(0x88, 0x1fe)) return;
            if (a.counter < 2) return;
            if (a.loop != 0) {
                a.counter = 0;  // 1002a120
                a.sy = 0x1fe;
                a.restart(now);
            } else {
                a.phase = 2;  // 1002db0a
            }
        }
        return;
    case 0x1f:
    case 0x20:
    case 0x22:
    case 0x23: {
        // A balloon (as type 3) grows, then the sprite appears whole at alpha 255 inside it and steps
        // through frames: 0x1f / 0x20 three of 0x4a x 0x52 (0x53 / 0x52 apart), 0x22 / 0x23 four of
        // 0x4e x 0x40, 0x40 apart, ending on the fifth row (0x1a3) when not looping. Hiver 0x1f 1002d227,
        // 0x20 1002d493, 0x22 1002d8d6, 0x23 1002da42.
        const bool right = type == 0x20 || type == 0x23;
        drawSecond(0, 0x1a8, right ? 0x78 : 0xf8, 0x92, 0x7a);
        const bool flower = type <= 0x20;
        if (a.phase == 0) {
            if (flower)  // 1002d437
                beginBalloon(0x4a, 0x52, right ? 0x21c : 8, right ? 0x262 : 0xbe, 0x4a, 0x52);
            else  // 1002dc4c
                beginBalloon(0x4e, 0x40, 0xac, 0x123, 0x4e, 0x40);
            return;
        }
        if (a.phase == 1) {
            timeFault();
            if (!growBalloon(right)) return;
            // The sprite's place in the balloon: 0x1f (0x32, 0xc), 0x20 (0x1a, 0xe), 0x22 (0x30, 0x1c),
            // 0x23 (0x24, 0x1a); then the clock, alpha 255, phase 2 (1002a4a0, 1002dc22).
            const int16_t dx = type == 0x1f ? 0x32 : type == 0x20 ? 0x1a : type == 0x22 ? 0x30 : 0x24;
            const int16_t dy = type == 0x1f ? 0xc : type == 0x20 ? 0xe : type == 0x22 ? 0x1c : 0x1a;
            a.x = word(a.x2 + dx);
            a.y = word(a.y2 + dy);
            a.restart(now);
            a.alpha = 0xff;
            a.phase = 2;
            return;
        }
        if (a.phase != 2) return;
        const int16_t first = flower ? (right ? 0x262 : 0xbe) : 0x123;
        if (!step(flower ? (right ? 0x52 : 0x53) : 0x40, first)) return;
        if (a.counter < (flower ? 2 : 3)) return;
        if (!flower) a.alpha = 0xff;  // 1002dae2
        if (a.loop != 0) {
            a.counter = 0;  // 1002a120
            a.sy = first;
            a.restart(now);
        } else {
            if (!flower) a.sy = 0x1a3;
            a.phase = 3;  // 1002a3ca, 1002db0a
        }
        return;
    }
    default:
        return;  // above 0x23 (1002dd1b)
    }
}

void AnimState::reset() {
    // 1001d245..1001d344, per slot i: the running byte I+0x1d9e, the elapsed time I+0x1da8, the half width
    // I+0x1dd0, the armed byte I+0x1df8, the loop, repeat and angle dwords, the start and end values, the
    // mode byte I+0x1f44, the duration, this frame's values and the start time (I+0x1e04..0x2108), then the
    // animated sprite's type, its eight words, frame time, alpha, loop, active, phase, counter and timer
    // (S+0x179c..0x1900) and its six interpreter words (I+0x22b0..0x2314): every field of both tables.
    // lastFromSlot (Printemps' header copy DAT_104a6f77) is a global the loop does not touch.
    tween = {};
    sprite = {};
}

void registerAnim(Registry& r, Volume v) {
    // The anim part's share of the interpreter reset (Game::resetInterpreter).
    r.reset([](Game& g) { g.anim.reset(); });

    // 72 TweenFrom (Hiver FUN_10020d90): slot (s8) byte 3's start: x, y, size in percent of its layer,
    // alpha, loop flag, repeats, angle; the layer's natural size to the rectangle's source size; armed.
    // Done (EXE), step 6: the handler in the four DLLs (sp FUN_1001d780, se FUN_1001d540, sa FUN_1001d9b0;
    // op_72.md), and every reader of what it stores: the tween frame (sh FUN_10027260, se FUN_100227d0
    // and sa FUN_10022f60 the same instructions, sp FUN_100224b0; their pi, 180, 9 and 1 equal), the scene
    // draw's running slot (sh 10023e80..10023f4e: the tween's rectangle from the whole picture, unshaken,
    // DrawLayerXYWHAlpha), the finishes (sh FUN_10025070, sp FUN_10020bc0, the natural finish
    // 100276be..1002779e) and the saves (save_data.cpp). The renderer draws the tween's quad as any
    // other (Renderer::quad: sizes from the frame's values, mirrored quads culled as D3D9 culls them).
    // A slot of -2..28 outside the ten (inRun): the same stores in the same order onto the arrays' entry k through the
    // byte views (RunTween), the size from the run's dword k (runLayerSize: sh 10020e02, 10020e46, 10020eb4,
    // 10020ee3, 10020f12; sp 1001d7f2.., se FUN_1001d540, sa FUN_1001d9b0), exact.
    r.op(0x72, [v](Game& g, const Instruction& ins) -> uint32_t {
        const int slot = g.s8(ins, 3);
        if (v == Volume::Printemps) g.anim.lastFromSlot = g.u8(ins, 3);  // DAT_104a6f77, read by op 73
        if (!inRun(g, slot, "slot")) return stay(ins);
        auto size = [&](bool height) { return runLayerSize(g, slot, height); };
        if (slot < 0 || slot >= 10) {
            const RunTween r(g, slot);
            const TweenAt& o = r.at;
            r.put(o.x0, g.s16(ins, 4), "op 72's start x");                                     // 10020dd1
            r.put(o.y0, g.s16(ins, 6), "op 72's start y");                                     // 10020def
            r.put(o.w0, sdiv(mul32(g.s16(ins, 8), size(false)), 100), "op 72's start width");  // 10020e38
            r.put(o.h0, sdiv(mul32(g.s16(ins, 10), size(true)), 100), "op 72's start height"); // 10020e7c
            r.put(o.a0, g.s16(ins, 12), "op 72's start alpha");                                // 10020e91
            r.put(o.loop, g.s16(ins, 14), "op 72's loop");                                     // 10020ea6
            r.rect(6, size(false));                                                            // 10020ed5
            r.rect(7, size(true));                                                             // 10020f04
            r.put(o.halfWidth, size(false) / 2, "op 72's half width");                         // 10020f32
            r.put(o.repeat, g.s16(ins, 16), "op 72's repeat");                                 // 10020f47
            r.put(o.angle, g.s16(ins, 18), "op 72's angle");                                   // 10020f5c
            r.putByte(o.armed, 1, "op 72's armed byte");                                       // 10020f70
            g.setState(Run);
            return Game::next(ins);
        }
        const size_t i = static_cast<size_t>(slot);
        SlotTween& t = g.anim.tween[i];
        t.x0 = g.s16(ins, 4);                                         // 10020dd1
        t.y0 = g.s16(ins, 6);                                         // 10020def
        t.w0 = sdiv(mul32(g.s16(ins, 8), size(false)), 100);   // 10020e16..10020e38
        t.h0 = sdiv(mul32(g.s16(ins, 10), size(true)), 100);   // 10020e5a..10020e7c
        t.a0 = g.s16(ins, 12);
        t.loop = g.s16(ins, 14);
        g.scene.rect[i].sw = size(false);  // G+0x1724 (10020ed5)
        g.scene.rect[i].sh = size(true);   // G+0x174c (10020f04)
        t.halfWidth = size(false) / 2;     // 10020f26..10020f32
        t.repeat = g.s16(ins, 16);
        t.angle = g.s16(ins, 18);
        t.armed = 1;  // 10020f70
        g.setState(Run);
        return Game::next(ins);
    });

    // 73 TweenTo (Hiver FUN_10020f90): slot (s8) byte 2's end: mode byte 3, x, y, size in percent, alpha
    // (dword), duration (dword). Printemps takes the percentages against the layer of the last op 72's
    // slot (1001da02, 1001da46).
    // Done (EXE), step 6: the handler in the four DLLs (op_73.md) and its readers as for op 72; the six
    // curves (four in Printemps) re-read against the tween frame, the mode-0 `FMUL ST1` bytes (D8 C9 at
    // 100273c0 / d1 / e4: ST0 * ST1, so the delta times the curve) included. The CRT's sine, cosine and
    // log10 are library code the host's libm stands in for (radians(); the status doc's Data level).
    // A slot (or Printemps' size slot) of -2..28 outside the ten: as op 72's (sh 10020fd3..100210c4, sp
    // 1001d9c3..1001dab0), exact.
    r.op(0x73, [v](Game& g, const Instruction& ins) -> uint32_t {
        const int slot = g.s8(ins, 2);
        if (!inRun(g, slot, "slot")) return stay(ins);
        int sizeSlot = slot;
        if (v == Volume::Printemps) {
            sizeSlot = static_cast<int8_t>(g.anim.lastFromSlot);  // MOVSX 1001da02, 1001da46
            if (!inRun(g, sizeSlot, "size slot")) return stay(ins);
        }
        auto size = [&](bool height) { return runLayerSize(g, sizeSlot, height); };
        if (slot < 0 || slot >= 10) {
            const RunTween r(g, slot);
            const TweenAt& o = r.at;
            r.putByte(o.mode, g.u8(ins, 3), "op 73's mode byte");                               // 10020fd3
            r.put(o.x1, g.s16(ins, 4), "op 73's end x");                                        // 10020fed
            r.put(o.y1, g.s16(ins, 6), "op 73's end y");                                        // 1002100b
            r.put(o.w1, sdiv(mul32(g.s16(ins, 8), size(false)), 100), "op 73's end width");    // 10021054
            r.put(o.h1, sdiv(mul32(g.s16(ins, 10), size(true)), 100), "op 73's end height");   // 10021098
            r.put(o.a1, g.s32(ins, 12), "op 73's end alpha");                                   // 100210ab
            r.put(o.duration, g.s32(ins, 16), "op 73's duration");                              // 100210c4
            g.setState(Run);
            return Game::next(ins);
        }
        const size_t i = static_cast<size_t>(slot);
        SlotTween& t = g.anim.tween[i];
        t.mode = g.u8(ins, 3);  // 10020fd3
        t.x1 = g.s16(ins, 4);
        t.y1 = g.s16(ins, 6);
        t.w1 = sdiv(mul32(g.s16(ins, 8), size(false)), 100);   // 10021032..10021054
        t.h1 = sdiv(mul32(g.s16(ins, 10), size(true)), 100);   // 10021076..10021098
        t.a1 = g.s32(ins, 12);        // 100210ab
        t.duration = g.s32(ins, 16);  // 100210c4
        g.setState(Run);
        return Game::next(ins);
    });

    // 74 TweenStart (Hiver FUN_100210e0): every armed slot runs, its layer shown, its clock started. Ete,
    // Automne and Hiver first snap the slots that do not loop to their end under fast-forward; Printemps
    // has no such branch (sp FUN_1001dad0).
    // Done (EXE), step 6: the four handlers (sp FUN_1001dad0, se FUN_1001d890, sa FUN_1001dd00) and the
    // frame, finish and draw they start, as for op 72.
    r.op(0x74, [v](Game& g, const Instruction& ins) -> uint32_t {
        if (v != Volume::Printemps && g.interp().fastForward)
            for (int i = 0; i < 10; ++i) snapToEnd(g, i);
        for (int i = 0; i < 10; ++i) startSlot(g, i);
        g.setState(Run);
        return Game::next(ins);
    });

    // 75 TweenFinish (Hiver FUN_100212e0): every slot to its end now (byte 2 is not read). Ete, Automne
    // and Hiver first disarm a slot that is armed but not running (10021300..10021314); Printemps does
    // not (sp FUN_1001db50).
    // Done (EXE), step 6: the four handlers and their per-slot finishes (sh FUN_10025070, se FUN_10020da0,
    // sa FUN_10021520, sp FUN_10020bc0), then the scene draw of the idle slots.
    r.op(0x75, [v](Game& g, const Instruction& ins) -> uint32_t {
        for (int i = 0; i < 10; ++i) {
            SlotTween& t = g.anim.tween[static_cast<size_t>(i)];
            if (v != Volume::Printemps && !t.running && t.armed) t.armed = 0;
            g.anim.finishSlot(g, i);
        }
        g.setState(Run);
        return Game::next(ins);
    });

    if (v == Volume::Automne || v == Volume::Hiver) {
        // bf TweenStartList (Hiver FUN_100211a0, Automne FUN_1001ddc0): op 74 for the listed slots, the
        // catch-up pass over the list first, then the start pass.
        // Done (EXE), step 6: both handlers; a slot read from heap bytes past the op's copy or a slot past the
        // layer run is the error and state 6 (slotList: B, the PC's outcome depends on memory Nyanroid does not
        // hold). A slot of 10..28 (the run's dwords past the ten; bf's list bytes are MOVZX, 0..255): its loop, armed
        // byte, end and last position through I's byte view and its layer shown (showRunLayer), exact; its start
        // time is B (below).
        r.op(0xbf, [](Game& g, const Instruction& ins) -> uint32_t {
            const std::optional<std::vector<int>> list = slotList(g, ins);
            if (!list) return stay(ins);
            if (g.interp().fastForward) {
                for (int slot : *list) {  // 100211d6..10021249
                    if (slot < 10) {
                        snapToEnd(g, slot);
                        continue;
                    }
                    const RunTween r(g, slot);
                    const TweenAt& o = r.at;
                    if (r.get(o.loop, "bf's loop") != 0) continue;            // 100211f7
                    r.putByte(o.armed, 0, "bf's armed byte");                  // 10021200
                    r.putByte(o.running, 0, "bf's running byte");              // 1002120e
                    r.put(o.lastX, r.get(o.x1, "bf's end x"), "bf's last x");  // 1002121c..10021223
                    r.put(o.lastY, r.get(o.y1, "bf's end y"), "bf's last y");  // 10021231..10021238
                }
            }
            for (int slot : *list) {  // 1002124b..100212b3
                if (slot < 10) {
                    startSlot(g, slot);
                    continue;
                }
                const RunTween r(g, slot);
                if (r.getByte(r.at.armed, "bf's armed byte") == 0) continue;  // 10021269
                r.putByte(r.at.running, 1, "bf's running byte");              // 10021271
                showRunLayer(g, slot);                                        // 1002127f..10021290
                // timeGetTime at I+0x2108 + 4k (10021295..100212a2; sa the same): past the ten, the fields after the
                // start array (Hiver's fast-forward byte at k = 10), which then hold the PC's absolute clock (ms since its boot), which
                // Nyanroid's (Game::now: the differences, not the epoch) does not know: B (interp_bytes.hpp's
                // timeGetTime class). The error and state 6, the running byte and the show before it done.
                fail(g.where() + ": bf stores timeGetTime (10021295..100212a2) at I+0x" + hexOf(r.dw(r.at.start)) +
                     ", slot " + std::to_string(slot) + "'s start time past the ten (B: the PC's absolute clock, which "
                     "Nyanroid's is not, over a field its code reads)");
            }
            g.setState(Run);
            return Game::next(ins);
        });

        // c0 TweenFinishList (Hiver FUN_10021340, Automne FUN_1001df60): op 75 for the listed slots.
        // Done (EXE), step 6: both handlers and FUN_10025070 (sa FUN_10021520); faults as for bf.
        r.op(0xc0, [](Game& g, const Instruction& ins) -> uint32_t {
            const std::optional<std::vector<int>> list = slotList(g, ins, true);
            if (!list) return stay(ins);
            for (int slot : *list) {
                if (slot >= 10) {
                    // The run's dwords past the ten (10..28, and 0xfe / 0xff: -2 / -1), through the byte views, exact:
                    // the check reads the bytes at the byte as read (MOVZX, 1002137a), the finish at its sign-extended
                    // value (finishRunSlot).
                    const TweenAt& o = tweenAt(g.volume());
                    const auto u = static_cast<uint32_t>(slot);
                    if (readInterpByte(g, o.running + u, "c0's running byte") == 0 &&  // 10021387
                        readInterpByte(g, o.armed + u, "c0's armed byte") != 0)        // 10021394
                        storeInterpBytes(g, o.armed + u, std::vector<uint8_t>{0}, "c0's armed byte", InterpStore::ByOpcode);  // 1002139d
                    finishRunSlot(g, static_cast<int8_t>(slot));
                    continue;
                }
                SlotTween& t = g.anim.tween[static_cast<size_t>(slot)];
                if (!t.running && t.armed) t.armed = 0;  // 10021387..1002139d
                g.anim.finishSlot(g, slot);
            }
            g.setState(Run);
            return Game::next(ins);
        });
    }

    // b0 AnimationClear (Hiver case 1001ddff + FUN_10021e50): animated sprite (s8) byte 2's entry zeroed
    // (the timer, the centre and the second rectangle stay); nothing under fast-forward.
    // Done (EXE), step 6: the four handlers (op_b0.md); the scene draw neither animates nor draws an
    // inactive entry, nor any without the sheet (sh 10023f54..10023fed). No shipped script uses it (tests
    // on made-up scripts).
    r.op(0xb0, [](Game& g, const Instruction& ins) -> uint32_t {
        if (!g.interp().fastForward) {
            const int index = g.s8(ins, 2);  // MOVSX 10021e58
            if (!inTable(g, index, "animated sprite")) return stay(ins);
            AnimatedSprite& a = g.anim.sprite[static_cast<size_t>(index)];
            const uint32_t timer = a.timer;
            const bool timerClock = a.timerClock;
            const uint8_t timerStored = a.timerStored;
            const int16_t cx = a.centreX, cy = a.centreY, x2 = a.x2, y2 = a.y2, w2 = a.w2, h2 = a.h2;
            a = AnimatedSprite{};  // 10021e69..10021f38
            a.timer = timer;
            a.timerClock = timerClock;
            a.timerStored = timerStored;
            a.centreX = cx;
            a.centreY = cy;
            a.x2 = x2;
            a.y2 = y2;
            a.w2 = w2;
            a.h2 = h2;
        }
        g.setState(Run);
        return Game::next(ins);
    });

    // b1 Animation (Hiver FUN_10021cc0): animated sprite (unsigned) byte 2: type byte 3, x / y words,
    // loop, alpha and frame time dwords; phase and counter 0, active; its second rectangle 0. Nothing
    // under fast-forward. The scene draw animates and draws it from the sheet layer (op 9c slot 27).
    // Done (EXE), step 6: the four handlers (op_b1.md) and the animator in all four DLLs, every one of its
    // 36 types with their draws (AnimState::animate); the scene draw (sh 10023f54..10023fed) and the
    // saves (Printemps keeps the type, eight words, frame time, alpha, loop and active flag, sp
    // 10017835..1001798a; the newer games none of it). No shipped script uses it (tests on made-up
    // scripts).
    r.op(0xb1, [](Game& g, const Instruction& ins) -> uint32_t {
        if (!g.interp().fastForward) {
            const int index = g.u8(ins, 2);  // MOVZX 10021d1b
            if (!inTable(g, index, "animated sprite")) return stay(ins);
            AnimatedSprite& a = g.anim.sprite[static_cast<size_t>(index)];
            a.type = g.u8(ins, 3);                   // 10021d24
            a.x = g.s16(ins, 4);                     // 10021d3e
            a.y = g.s16(ins, 6);                     // 10021d5b
            a.frameTime = g.u32(ins, 0x10);          // 10021d75
            a.alpha = g.s32(ins, 0xc);               // 10021d8e
            a.loop = g.u32(ins, 8);                  // 10021da7
            a.phase = 0;                             // 10021dba
            a.counter = 0;                           // 10021dcd
            a.active = 1;                            // 10021de0
            a.x2 = a.y2 = a.w2 = a.h2 = 0;           // 10021df6..10021e32
        }
        g.setState(Run);
        return Game::next(ins);
    });
}

}  // namespace nyan::ig
