// Script.dll's boot screens (step 6): the boot logos (state 0), the second sequences (sp / se / sa 0x2b, Hiver 0x2c
// and 0x2d), the title (1), the exit menu (0xd), the quick load (0x1c), the quit dialog (OnExit) and the title
// restore the menus call (screens.hpp returnToTitle). Addresses are Hiver's first, then Printemps (sp), Ete (se) and
// Automne (sa) where they differ. Private notes: innocentgrey-trace/screen-boot-title.md, vm.md 2.6.
//
// Every picture, sound and script name is read from the player's Script.dll at run time (Game::dllWideString /
// dllString, systemSeName); only the addresses are here.
//
// State 9 (the notebook) is never entered in any of the four games: no store of 9 reaches the state byte or the
// return byte (screen-boot-title.md 9). Nothing is registered for it.

#include <algorithm>
#include <climits>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/interp_bytes.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/pe_image.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {
namespace {

constexpr double kPi = 3.14159265358979323846;  // Hiver 0x1006e268, sp 0x10063290

// --- Per-game addresses (Script.dll virtual addresses of the names the screens load) ---

struct IntroPicture {
    size_t slot;
    uint32_t name;
    int32_t x, y;
};

struct Names {
    uint32_t quitFrame, quitButtons;  // the quit dialog's two pictures
    std::array<uint32_t, 3> logos;     // state 0: slots 1..3
    std::array<uint32_t, 5> second;    // 0x2b: pictures 1..5 (0 none)
    std::array<uint32_t, 3> titleBase; // by the title variant 0 / 1 / other
    uint32_t titleSheet, titleParts, flower;
    uint32_t titleLogo2, titleLogo3;
    std::array<IntroPicture, 5> intro;  // the intro's loads, in load order
    size_t introCount;
    std::array<size_t, 5> chain;  // the intro's fade chain, by slot
    uint32_t chainMs;
    size_t returnTop;  // the title restore's alpha stores: slots 0..returnTop (the logo variant 0..3)
    std::array<uint32_t, 3> bgm;  // the title BGM by variant
    uint32_t start, extra;        // the START and EXTRA scripts (0 none)
    uint32_t exitBase, exitP, exitP01;
    std::array<uint32_t, 5> exitBox;  // the exit menu's boxes 1..5 (0 none)
};

// screen-boot-title.md "What Nyanroid needs", read from the asm pushes.
const Names kHiver = {
    0x1006eb64, 0x1006eb88,
    {0x1006ecd8, 0x1006ecfc, 0x1006ed20},
    {0, 0, 0, 0, 0},
    {0x10070480, 0x10070420, 0x10070450},
    0x100704ac, 0x100704dc, 0x100702d4,
    0x1006e920, 0x1006e950,
    {{{3, 0x1006dd60, 0xa0, 0x32}, {4, 0x1006dd88, 0xea, 0xf0}}},  // 1003439b, 1003442e
    2,
    {3, 4},
    1800,
    7,
    {0x1006dd58, 0x1007050c, 0x10070514},
    0x100703c0, 0x10070520,
    0x1006e9fc, 0x1006eab0, 0x1006ea58,
    {0x1006ea80, 0x1006eb34, 0x1006eb04, 0x1006ea28, 0x1006ead4},
};
const Names kPrintemps = {
    0x100639c0, 0x100639e4,
    {0x10063b34, 0x10063b58, 0x10063b7c},
    {0x10063ba8, 0x10063bcc, 0x10063bf0, 0x10063c1c, 0},
    {0x10064f98, 0x10064f68, 0x10064f68},
    0x10064fc4, 0x10064ff4, 0x10064dcc,
    0x10063810, 0x10063810,
    {{{3, 0x10062d68, 0x208, 0x4b}, {4, 0x10062d90, 0x13c, 0x50}, {5, 0x10062db8, 0x172, 0xf0},
      {6, 0x10062de0, 0xea, 0xf0}}},  // 10007194.., 1000725a.., 10007320.., 100073e7..
    4,
    {5, 3, 4, 6},
    1800,
    6,
    {0x10062d60, 0x10063380, 0x10063380},
    0x10065024, 0,
    0x100638b0, 0x1006390c, 0,
    {0x100638dc, 0x10063990, 0x10063960, 0, 0x10063930},
};
const Names kEte = {
    0x10067b04, 0x10067b28,
    {0x10067c78, 0x10067c9c, 0x10067cc0},
    {0x10067cec, 0x10067d10, 0x10067d34, 0x10067d60, 0x10067d8c},
    {0x10068fa8, 0x10068f78, 0x10068f78},
    0x10068fd4, 0x10069004, 0x10068e00,
    0x10067920, 0x10067920,
    {{{3, 0x10066d60, 400, 200}, {4, 0x10066d88, 0x145, 0x32}, {5, 0x10066db0, 0xea, 0xf0}}},  // 100071d0..
    3,
    {4, 3, 5},
    1800,
    5,
    {0x10066d58, 0x10069034, 0x10069034},
    0x10068f4c, 0x1006903c,
    0x1006799c, 0x10067a50, 0x100679f8,
    {0x10067a20, 0x10067ad4, 0x10067aa4, 0x100679c8, 0x10067a74},
};
const Names kAutomne = {
    0x10068a78, 0x10068a9c,
    {0x10068bec, 0x10068c10, 0x10068c34},
    {0x10068c60, 0x10068c84, 0x10068ca8, 0x10068cd4, 0x10068d00},
    {0x10069f18, 0x10069ee8, 0x10069ee8},
    0x10069f44, 0x10069f74, 0x10069d70,
    0x10068894, 0x10068894,
    {{{6, 0x10067d60, 0x1a4, 0xdc}, {5, 0x10067d88, 0x2b8, 0x70}, {4, 0x10067db0, 0xce, 0x50},
      {3, 0x10067dd8, 0xcc, 0x186}, {7, 0x10067e00, 0xea, 0xf0}}},  // 10007205.., 100072cb.., ..
    5,
    {6, 5, 4, 3, 7},
    2000,
    7,
    {0x10067d58, 0x10069fa4, 0x10069fa4},
    0x10069ebc, 0x10067e2c,
    0x10068910, 0x100689c4, 0x1006896c,
    {0x10068994, 0x10068a48, 0x10068a18, 0x1006893c, 0x100689e8},
};

const Names& names(const Game& g) {
    switch (g.volume()) {
    case Volume::Printemps: return kPrintemps;
    case Volume::Ete: return kEte;
    case Volume::Automne: return kAutomne;
    default: return kHiver;
    }
}

// Hiver's second sequences: 0x2c's logo 0x1006ed8c, its pictures 2..7 by +4 (part 0, slot 1) from the table below,
// then 7..13 (part 1, slot 2) from 0x1006ee88 by 0x20; 0x2d's logo 0x1006ef80, by +3 picture 2 at 0x1006efa8 and
// 3..9 from 0x1006efd0 by 0x20. The voices come
// from the char* tables 0x100792dc (by +4) and 0x100792c4 (by +3).
constexpr uint32_t kGeLogo = 0x1006ed8c, kGfLogo = 0x1006ef80;
constexpr std::array<uint32_t, 6> kGeBmp = {0x1006edb4, 0x1006eddc, 0x1006edfc, 0x1006ee1c, 0x1006ee3c, 0x1006ee5c};
constexpr uint32_t kGePng = 0x1006ee88;  // + 0x20 * (index - 7)
constexpr uint32_t kGfLogo2 = 0x1006efa8, kGfBmp = 0x1006efd0;  // + 0x20 * (index - 3)
constexpr uint32_t kGeVoices = 0x100792dc, kGfVoices = 0x100792c4;

// --- Helpers ---

bool isHiver(const Game& g) { return g.volume() == Volume::Hiver; }
bool isPrintemps(const Game& g) { return g.volume() == Volume::Printemps; }

std::string picture(const Game& g, uint32_t va) { return g.dllWideString(va); }

// A voice name from the char* tables (globals.hpp liveTableString: the entry as the run has left it).
std::string voiceName(const Game& g, uint32_t va) { return liveTableString(g, va, "the system voice's path builder"); }

// x over n ms: (int)((timeGetTime() - t) * 255) / n, the product wrapping in 32 bits, the division signed (IMUL by the
// magic number, SAR, then the sign fix).
int32_t ramp(const Game& g, uint32_t t, int32_t n) { return static_cast<int32_t>((g.now() - t) * 255u) / n; }
// The same from one of I's timeGetTime fields (Hiver's quick-load fade, I+0x25ec).
int32_t ramp(Game& g, const Stamp& s, int32_t n) { return ramp(g, stampTime(g, s, "state 0x1c's fade (I+0x25ec)"), n); }
// The unsigned form (MUL, SHR): the quick-load dialog's /500 (se 1002b330), the title's chain.
int32_t rampU(const Game& g, uint32_t t, uint32_t n) { return static_cast<int32_t>(((g.now() - t) * 255u) / n); }
int32_t rampU(Game& g, const Stamp& s, uint32_t n) {
    return rampU(g, stampTime(g, s, "the quick-load dialog's fade (sp I+0x2748, se I+0x25c8)"), n);
}

// FUN_10066360 (CVTTSD2SI) and FISTP with the rounding control set to truncate: 0x80000000 out of range.
int32_t truncInt(double v) {
    if (!(v > -2147483649.0 && v < 2147483648.0)) return INT32_MIN;
    return static_cast<int32_t>(v);
}

// "skip": the left click, Ctrl or config + 0xd0 ("skip effects") ends a ramp.
bool skipInput(Game& g) { return g.input().left || g.input().ctrl || g.configByte(0xd0) != 0; }

// PtInRect: left and top inside, right and bottom outside.
bool inRect(const BootRect& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

// A picture into an overlay slot as these screens load one (Hiver 1000f340.., 1000ff1a.., 10008ec6..): the slot
// cleared (FUN_1000bcc0), CreateLayer(32 x 32), LoadImageLayer, then only dst w / h and src w / h = the layer's size.
// The x / y and the alpha are not stored: zero after the clear, kept when the slot had no layer.
void slotPicture(Game& g, size_t slot, const std::string& path) {
    g.clearOverlay(slot);
    const Overlay kept = g.overlays.at(slot);
    g.loadOverlay(slot, path, kept.dstX, kept.dstY, kept.alpha);
}

// sp / se / sa 0x2b sub 3 and 5 (sp 1000f134..1000f18d, 1000f30a..1000f362): slot 0 cleared, then a 1280 x 720
// layer made in it and filled white with no store to the slot's numbers (zero after the clear), so the per-frame
// draw draws it at size 0.
void bareWhiteSlot0(Game& g) {
    g.clearOverlay(0);
    Overlay& o = g.overlays[0];
    o.present = true;
    o.visible = true;
    o.image.clear();
    o.missing = false;
    o.fill = 0xffffffffu;
    o.width = 0x500;
    o.height = 0x2d0;
}

// The boot constructors' start (Hiver 1000f1f0.., 1000f870.., 10010a30..): the defaults, then
// OpenStream(L"save/config.dat", 1) read over them (0x10ad4 bytes), then the five sound pointers zeroed without a
// stop (1000f23d..1000f255).
void bootReset(Game& g) {
    g.applyConfigDefaults();  // Hiver FUN_10008780 (sp FUN_10008470, se FUN_10008340, sa FUN_10008520)
    if (std::optional<Bytes> saved = g.saveStore().read("save/config.dat")) g.setConfig(*saved);
    g.sound.dropObjects();
}

// The PC window mode the boot constructors set from config.dat (Hiver state 0 1000f287..1000f2b9, 0x2c
// 1000f936..1000f962, 0x2d 10010af3..10010b1f; sp 1000e470..1000e49c / 0x2b 1000eb7d..1000eba9, se
// 1000e820..1000e84c / 1000ee1d..1000ee49, sa 1000ea50..1000ea7c / 1000f02d..1000f059): with config + 0 == 1 (sh
// 0x1007afb8, sp 0x1006fd58, se 0x10073db8, sa 0x10074e38), SetEnlargeMode(config + 0xcc != 0 ? 3 : 1), then
// SetWindowMode(GetWindowMode() == 0) (NEG / SBB / INC). Both are requests the frame's UpdateFrameBuffer applies.
void applyWindowMode(Game& g) {
    if (g.configByte(0) != 1) return;
    g.setEnlargeMode(g.configByte(0xcc) != 0 ? 3 : 1);
    g.setWindowMode(g.windowMode() == 0 ? 1 : 0);
}

// The title variant (config + 0xd2: Hiver 0x1007b08a, se 0x10073e8a, sa 0x10074f0a; Printemps ending flag 1,
// config + 0x14c, 0x1006fea4).
uint8_t titleVariant(Game& g) { return isPrintemps(g) ? endingFlagByte(g, 1) : g.configByte(0xd2); }

// =====================================================================================================================
// State 0: the boot logos (Hiver FUN_1000f1f0 ctor, FUN_1000f2d0 frame; sp FUN_1000e3f0 / e4b0, se FUN_1000e7a0 /
// e860, sa FUN_1000e9d0 / ea90) and sp / se / sa state 0x2b (sp FUN_1000eac0 / ebc0, se FUN_1000ed60 / ee60, sa
// FUN_1000ef70 / f070). Both 0x10-byte objects: +0 sub, +1 picture (= its slot), +4 progress, +8 t.
// =====================================================================================================================

void createLogos(Game& g) {
    BootLogos& o = g.boot.logos;
    o = BootLogos{};
    o.exists = true;
    bootReset(g);
    // The redirect: Hiver config + 0xd2 == 1 → 0x2c (1000f266), == 2 → 0x2d (1000f27c); sp ending flag 1 != 0
    // (1000e465), se / sa config + 0xd2 != 0 (1000e815, 1000ea45) → 0x2b; each returns at once. Not redirected, the
    // window mode from config.dat (1000f287..1000f2b9).
    const uint8_t v = titleVariant(g);
    if (isHiver(g)) {
        if (v == 1) return g.setState(stateFor(g.volume(), StateKind::SecondBoot));
        if (v == 2) return g.setState(stateFor(g.volume(), StateKind::SecondBootGf));
    } else if (v != 0) {
        return g.setState(stateFor(g.volume(), StateKind::SecondBoot));
    }
    applyWindowMode(g);
}

void createSecond(Game& g) {
    // sp FUN_1000eac0, se FUN_1000ed60, sa FUN_1000ef70: as state 0's, then after an ending (logosAfterEnding, sp
    // S+0x1876, se +0x1882, sa +0x18ca) the flag cleared and, with config + 0xd0, L or Ctrl, the input cleared and
    // sub 5 (se 1000edcb..1000ee16). Only with the flag clear, the window mode (sp 1000eb31 → 1000eb7d; after an
    // ending both branches return without it, sp 1000eb4f, se 1000edef, sa 1000efff).
    BootLogos& o = g.boot.second;
    o = BootLogos{};
    o.exists = true;
    bootReset(g);
    const bool skip = g.configByte(0xd0) != 0 || g.input().left || g.input().ctrl;
    // Printemps on a fresh boot after ending 1 (state 0 redirects here, 1000e465) reads S+0x1876 (1000eb2b) before any
    // code has stored it (not the constructor FUN_10009e40, not Initialize, which stores only S+0x3c5 at 1000b683;
    // the resets that zero it run later): past S's first kPrintempsHeapBytes, a fresh page's 0 (SceneState::
    // stateKnown, INFERRED), as Ete's and Automne's (and Hiver's) bytes are. So the window mode is applied.
    if (!g.logosAfterEnding) return applyWindowMode(g);
    g.logosAfterEnding = 0;
    if (skip) {
        g.clearInput();
        o.sub = 5;
    }
}

// Sub 1, the fade in (Hiver FUN_1000f5b0; sp FUN_1000ee90, se FUN_1000f1c0 and sa FUN_1000f3d0, which 0x2b shares):
// slot[+1] alpha over 3000 ms; L, Ctrl or config + 0xd0 ends it.
void logoFadeIn(Game& g, BootLogos& o) {
    o.progress = ramp(g, o.t, 3000);
    g.overlays.at(static_cast<size_t>(o.index)).alpha = o.progress;
    if (o.progress < 255 && !skipInput(g)) return;
    g.clearInput();
    o.progress = 255;
    g.overlays.at(static_cast<size_t>(o.index)).alpha = 255;
    o.t = g.now();
    o.sub = 2;
}

// Sub 4 (Hiver FUN_1000f840, se FUN_1000ed30, sa FUN_1000f6d0, which their 0x2b shares): the cross-fade to the title.
// The overlays stay; the snapshot covers them.
void logosToTitle(Game& g) {
    g.setTransitionType(0);
    g.beginTransition(5000);  // 0x1388
    g.viewFlag1 = 0;          // S+0x423b1 (1000f858)
    g.setState(states::Title);
}

void logosFrame(Game& g) {
    BootLogos& o = g.boot.logos;
    switch (o.sub) {
    case 0:
        // FUN_1000f340: by +1, the three pictures into slots 1..3; only w / h stored (no x / y / alpha).
        if (o.index >= 1 && o.index <= 3) {
            slotPicture(g, static_cast<size_t>(o.index), picture(g, names(g).logos[static_cast<size_t>(o.index - 1)]));
        }
        o.t = g.now();
        o.sub = 1;
        break;
    case 1:
        logoFadeIn(g, o);
        break;
    case 2:
        // FUN_1000f650: hold 3000 ms (no alpha store), then the next picture or the black.
        o.progress = ramp(g, o.t, 3000);
        if (o.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        ++o.index;
        if (o.index <= 3) {
            o.sub = 0;
            return;
        }
        o.index = 5;
        g.fillOverlay(5, 0x500, 0x2d0, 0xff000000u, 0);  // 1000f6c5..: black, alpha 0
        o.t = g.now();
        o.sub = 3;
        break;
    case 3: {
        // FUN_1000f7b0: slot 5 over 2000 ms. Only Hiver also ends it on config + 0xd0 (1000f800); sp FUN_1000e8f0,
        // se FUN_1000eca0 and sa FUN_1000eed0 test L and Ctrl only.
        o.progress = ramp(g, o.t, 2000);
        g.overlays.at(static_cast<size_t>(o.index)).alpha = o.progress;
        const bool skip = g.input().left || g.input().ctrl || (isHiver(g) && g.configByte(0xd0) != 0);
        if (o.progress < 255 && !skip) return;
        g.clearInput();
        o.progress = 255;
        g.overlays.at(static_cast<size_t>(o.index)).alpha = 255;
        o.sub = 4;
        break;
    }
    case 4:
        if (isPrintemps(g)) {
            // sp FUN_1000e980: SetTransitionType(0) (1000e987), BeginTransition(3000), slots 0..9 cleared, S+0x4295d
            // = 0, state 1.
            g.setTransitionType(0);
            g.beginTransition(3000);
            for (size_t i = 0; i < 10; ++i) g.clearOverlay(i);
            g.viewFlag1 = 0;
            g.setState(states::Title);
        } else {
            logosToTitle(g);
        }
        break;
    default:
        break;
    }
}

void secondFrame(Game& g) {
    // sp FUN_1000ebc0, se FUN_1000ee60, sa FUN_1000f070: the switch on +0 (no seen-before test here).
    BootLogos& o = g.boot.second;
    const bool sp = isPrintemps(g);
    switch (o.sub) {
    case 0: {
        // sp FUN_1000ec30, se FUN_1000eed0, sa FUN_1000f0e0: by +1, the four pictures (se / sa five) into slot +1,
        // only w / h stored.
        const auto& list = names(g).second;
        if (o.index >= 1 && o.index <= 5 && list[static_cast<size_t>(o.index - 1)] != 0) {
            slotPicture(g, static_cast<size_t>(o.index), picture(g, list[static_cast<size_t>(o.index - 1)]));
        }
        o.t = g.now();
        o.sub = 1;
        break;
    }
    case 1:
        logoFadeIn(g, o);
        break;
    case 2: {
        // sp FUN_1000ef40, se FUN_1000f260, sa FUN_1000f470: hold 3000 ms; then the next picture (sp while +1 <= 4,
        // se / sa <= 5) or a white slot (sp 5, se / sa 6) at alpha 0 (se 1000f2d2..1000f3ad).
        o.progress = ramp(g, o.t, 3000);
        if (o.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        ++o.index;
        const int8_t last = sp ? 4 : 5;
        if (o.index <= last) {
            o.sub = 0;
            return;
        }
        o.index = static_cast<int8_t>(last + 1);
        g.fillOverlay(static_cast<size_t>(o.index), 0x500, 0x2d0, 0xffffffffu, 0);
        o.t = g.now();
        o.sub = 3;
        break;
    }
    case 3:
        // sp FUN_1000f0a0, se FUN_1000f3c0, sa FUN_1000f5d0: the white over 2000 ms (L, Ctrl, config + 0xd0), then
        // slot 0 a bare white layer (sp 1000f134).
        o.progress = ramp(g, o.t, 2000);
        g.overlays.at(static_cast<size_t>(o.index)).alpha = o.progress;
        if (o.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        o.progress = 255;
        g.overlays.at(static_cast<size_t>(o.index)).alpha = 255;
        bareWhiteSlot0(g);
        o.sub = 4;
        break;
    case 4:
        if (sp) {
            // sp FUN_1000f1a0: SetTransitionType(0), BeginTransition(5000), slots 1..9 cleared (not 0), S+0x4295d = 0,
            // state 1.
            g.setTransitionType(0);
            g.beginTransition(5000);
            for (size_t i = 1; i < 10; ++i) g.clearOverlay(i);
            g.viewFlag1 = 0;
            g.setState(states::Title);
        } else {
            logosToTitle(g);  // se 1000ed30, sa 1000f6d0
        }
        break;
    case 5:
        // sp FUN_1000f2e0, se FUN_1000f4c0, sa FUN_1000f700: the skip after an ending.
        g.clearInput();
        bareWhiteSlot0(g);
        o.sub = 4;
        break;
    default:
        break;
    }
}

// =====================================================================================================================
// Hiver 0x2c ("ge": ctor FUN_1000f870, frame FUN_1000f970) and 0x2d ("gf": FUN_10010a30 / FUN_10010b30).
// =====================================================================================================================

void createSequence(Game& g, BootSequence& o) {
    // 1000f870 / 10010a30: the fields (picture 1), the defaults and config.dat, the sound pointers dropped. After an
    // ending: the flag cleared and, with config + 0xd0, L or Ctrl, the input cleared and sub 5 (10010aa1..10010aec).
    // Only with the flag clear, the window mode (1000f8ea → 1000f936, 10010aa7 → 10010af3; after an ending both
    // branches return without it, 1000f908, 10010ac5).
    o = BootSequence{};
    o.exists = true;
    bootReset(g);
    if (!g.logosAfterEnding) return applyWindowMode(g);
    g.logosAfterEnding = 0;
    if (g.configByte(0xd0) != 0 || g.input().left || g.input().ctrl) {
        g.clearInput();
        o.sub = 5;
    }
}

// The voice wait both sequences run in phase 4 (0x2c 1001017d..1001020b, 0x2d 100114c8..10011544): +2 = 0 waits for
// the system SE to report stopped (a missing object or handle waits for ever), then 1600 ms (config + 0xd0 ends it).
// True when it ends.
bool voiceWait(Game& g, BootSequence& o) {
    if (o.seStep == 0) {
        if (!g.sound.systemSeExists() || !g.sound.systemSeFinished(g)) return false;
        o.t = g.now();
        o.seStep = 1;
        return false;
    }
    if (o.seStep != 1) return false;
    o.progress = ramp(g, o.t, 1600);  // 0x51eb851f, SAR 9
    if (o.progress < 255 && g.configByte(0xd0) == 0) return false;
    g.clearInput();
    o.t = g.now();
    return true;
}

// Sub 1 (0x2c FUN_1000fbf0, 0x2d FUN_10010db0): 1000 ms, the logo in over 1000 ms, then 4500 ms; config + 0xd0 ends
// each stage.
void sequenceLogo(Game& g, BootSequence& o) {
    switch (o.phase) {
    case 0:
        o.progress = ramp(g, o.t, 1000);
        if (o.progress < 255 && g.configByte(0xd0) == 0) return;
        g.clearInput();
        o.t = g.now();
        o.phase = 1;
        break;
    case 1:
        o.progress = ramp(g, o.t, 1000);
        g.overlays[1].alpha = o.progress;
        if (o.progress < 255 && g.configByte(0xd0) == 0) return;
        g.clearInput();
        g.fillOverlay(2, 0x500, 0x2d0, 0xffffffffu, 0);  // 10010eb5..10010f37: the white veil
        o.progress = 255;
        g.overlays[1].alpha = 255;
        g.overlays[0].alpha = 0;
        o.t = g.now();
        o.phase = 2;
        break;
    case 2:
        o.progress = ramp(g, o.t, 4500);  // 0x7482296b, SAR 0xb
        if (o.progress < 255 && g.configByte(0xd0) == 0) return;
        g.clearInput();
        o.phase = 0;
        o.t = g.now();
        o.sub = 2;
        break;
    default:
        break;
    }
}

// Sub 4 (FUN_10010840, both): config + 0xd3 = 2 ("seen"), the cross-fade to the title. Config is written by the
// title's sub 0.
void sequenceEnd(Game& g) {
    g.setConfigByte(0xd3, 2);  // 10010842
    g.setTransitionType(0);
    g.beginTransition(5000);
    g.viewFlag1 = 0;  // 1001085f
    g.setState(states::Title);
}

// Sub 5 (0x2c FUN_10010880, 0x2d FUN_100116e0): the input cleared, the system SE and both SE slots stopped and freed,
// the slots cleared (0x2c 3..0, 0x2d only 0), slot 0 white at 255, sub 4.
void sequenceSkip(Game& g, BootSequence& o, bool ge) {
    g.clearInput();
    g.sound.stopSystemSe(g);
    g.sound.stopSe(g, 0);
    g.sound.stopSe(g, 1);
    if (ge) {
        for (size_t i : {3, 2, 1}) g.clearOverlay(i);
    }
    g.fillOverlay(0, 0x500, 0x2d0, 0xffffffffu, 255);
    o.sub = 4;
}

void geFrame(Game& g) {
    BootSequence& o = g.boot.ge;
    // 1000f970: the seen-before skip, (Ctrl or L) with config + 0xd3 == 2.
    if ((g.input().ctrl || g.input().left) && g.configByte(0xd3) == 2) {
        g.clearInput();
        o.sub = 5;
    }
    switch (o.sub) {
    case 0:
        // FUN_1000fa20: the system SE stopped and freed; slot 0 white at 255; slot 1 its logo (alpha 0).
        g.sound.stopSystemSe(g);
        g.fillOverlay(0, 0x500, 0x2d0, 0xffffffffu, 255);
        slotPicture(g, 1, picture(g, kGeLogo));
        g.overlays[1].alpha = 0;
        o.index = 1;
        o.t = g.now();
        o.sub = 1;
        o.phase = 0;
        break;
    case 1:
        sequenceLogo(g, o);
        break;
    case 2:
        if (o.part == 0) {
            // FUN_1000fe20, part 0 (jump table 0x10010678): the bmp pictures into slot 1 under the veil in slot 2.
            switch (o.phase) {
            case 0:  // 1000fe49: the veil in over 1000 ms
                o.progress = ramp(g, o.t, 1000);
                g.overlays[2].alpha = o.progress;
                if (o.progress < 255 && g.configByte(0xd0) == 0) return;
                g.clearInput();
                g.overlays[2].alpha = 255;
                o.t = g.now();
                o.phase = 1;
                break;
            case 1:  // 1000feaf: 500 ms
                o.progress = ramp(g, o.t, 500);
                if (o.progress < 255 && g.configByte(0xd0) == 0) return;
                g.clearInput();
                ++o.index;
                o.t = g.now();
                o.phase = 2;
                break;
            case 2:  // 1000ff03: the next picture (2..7) at 255; pictures 5 and 6 start their voice unless config + 0xd0
                if (o.index >= 2 && o.index <= 7) {
                    slotPicture(g, 1, picture(g, kGeBmp[static_cast<size_t>(o.index - 2)]));
                    g.overlays[1].alpha = 255;
                }
                if (o.index >= 5 && o.index < 7 && g.configByte(0xd0) == 0) {
                    g.sound.playSystemSe(g, voiceName(g, kGeVoices + 4u * static_cast<uint32_t>(o.index)));
                }
                o.t = g.now();
                o.phase = 3;
                break;
            case 3: {  // 100100d4: the veil out over 1000 ms (picture 7) or 600 ms
                o.progress = ramp(g, o.t, o.index == 7 ? 1000 : 600);
                g.overlays[2].alpha = 255 - o.progress;
                if (o.progress < 255 && g.configByte(0xd0) == 0) return;
                g.clearInput();
                g.overlays[2].alpha = 0;
                o.t = g.now();
                o.phase = 4;
                o.seStep = 0;
                break;
            }
            case 4:
                if (o.index >= 5 && o.index < 7) {
                    // 1001015e: with config + 0xd0 the sequence stops here (10010171: no voice was started, and only
                    // the frame's seen-before skip leaves).
                    if (g.configByte(0xd0) != 0) return;
                    if (voiceWait(g, o)) o.phase = 0;
                    return;
                }
                // 1001020e: 10000 ms (picture 4 or 13), 2500 ms (7) or 4500 ms; no skip.
                o.progress = ramp(g, o.t, (o.index == 4 || o.index == 13) ? 10000 : o.index == 7 ? 2500 : 4500);
                if (o.progress < 255) return;
                g.clearInput();
                o.t = g.now();
                o.phase = 0;
                if (o.index < 7) return;
                // 10010296: picture 7 stays in slot 1; part 1 starts at its load.
                g.overlays[1].alpha = 255;
                o.t = g.now();
                o.part = 1;
                o.phase = 2;
                o.seStep = 0;
                break;
            default:
                break;
            }
        } else if (o.part == 1) {
            // 100102bb, part 1 (jump table 0x100106a4): pictures 7..13 into slot 2 over picture 7.
            switch (o.phase) {
            case 0:  // 100102d7: slot 2 out over 1000 ms, no skip
                o.progress = ramp(g, o.t, 1000);
                g.overlays[2].alpha = 255 - o.progress;
                if (o.progress < 255) return;
                g.clearInput();
                g.overlays[2].alpha = 0;
                o.t = g.now();
                o.phase = 1;
                break;
            case 1:  // 10010339: 500 ms
                o.progress = ramp(g, o.t, 500);
                if (o.progress < 255 && g.configByte(0xd0) == 0) return;
                g.clearInput();
                ++o.index;
                o.t = g.now();
                o.phase = 2;
                break;
            case 2:  // 1001038d: pictures 7..13 into slot 2 at alpha 0; the voices of 7..12 with no config test
                if (o.index >= 7 && o.index <= 13) {
                    slotPicture(g, 2, picture(g, kGePng + 0x20u * static_cast<uint32_t>(o.index - 7)));
                    g.overlays[2].alpha = 0;
                }
                if (o.index >= 5 && o.index <= 12) {
                    g.sound.playSystemSe(g, voiceName(g, kGeVoices + 4u * static_cast<uint32_t>(o.index)));
                }
                o.t = g.now();
                o.phase = 3;
                break;
            case 3:  // 100104f6: slot 2 in over 600 ms, no skip
                o.progress = ramp(g, o.t, 600);
                g.overlays[2].alpha = o.progress;
                if (o.progress < 255) return;
                g.clearInput();
                g.overlays[2].alpha = 255;
                o.t = g.now();
                o.phase = 4;
                o.seStep = 0;
                break;
            case 4:  // 10010557
                if (o.index >= 5 && o.index <= 12) {
                    if (voiceWait(g, o)) o.phase = 0;
                    return;
                }
                o.progress = ramp(g, o.t, o.index == 13 ? 8000 : 4500);  // no skip
                if (o.progress < 255) return;
                g.clearInput();
                if (o.index < 13) {
                    o.t = g.now();
                    o.phase = 0;
                    return;
                }
                g.fillOverlay(3, 0x500, 0x2d0, 0xffffffffu, 0);  // 100105c5..1001063f: the white
                o.t = g.now();
                o.sub = 3;
                o.seStep = 0;
                o.phase = 0;
                break;
            default:
                break;
            }
        }
        break;
    case 3:
        // FUN_100106e0: slot 3 white over 4000 ms (config + 0xd0); slots 3..0 cleared; slot 0 white at 255.
        o.progress = ramp(g, o.t, 4000);
        g.overlays[3].alpha = o.progress;
        if (o.progress < 255 && g.configByte(0xd0) == 0) return;
        g.clearInput();
        o.progress = 255;
        g.overlays[3].alpha = 255;
        for (size_t i : {3, 2, 1}) g.clearOverlay(i);
        g.fillOverlay(0, 0x500, 0x2d0, 0xffffffffu, 255);
        o.sub = 4;
        break;
    case 4:
        sequenceEnd(g);
        break;
    case 5:
        sequenceSkip(g, o, true);
        break;
    default:
        break;
    }
}

void gfFrame(Game& g) {
    BootSequence& o = g.boot.gf;
    // 10010b32: the seen-before skip.
    if ((g.input().left || g.input().ctrl) && g.configByte(0xd3) == 2) {
        g.clearInput();
        o.sub = 5;
    }
    switch (o.sub) {
    case 0:
        // FUN_10010be0: the system SE stopped and freed; slot 0 white at 255; slot 1 its logo at alpha 0.
        g.sound.stopSystemSe(g);
        g.fillOverlay(0, 0x500, 0x2d0, 0xffffffffu, 255);
        slotPicture(g, 1, picture(g, kGfLogo));
        g.overlays[1].alpha = 0;
        o.index = 1;
        o.t = g.now();
        o.sub = 1;
        o.phase = 0;
        break;
    case 1:
        sequenceLogo(g, o);
        break;
    case 2: {
        // FUN_10010fd0 (jump table 0x10011550).
        const bool voiced = o.index == 5 || o.index == 7 || o.index == 9;
        switch (o.phase) {
        case 0:  // 10010fec: the veil in over 1000 ms
            o.progress = ramp(g, o.t, 1000);
            g.overlays[2].alpha = o.progress;
            if (o.progress < 255 && g.configByte(0xd0) == 0) return;
            g.clearInput();
            g.overlays[2].alpha = 255;
            o.t = g.now();
            o.phase = 1;
            break;
        case 1:  // 10011073: 500 ms
            o.progress = ramp(g, o.t, 500);
            if (o.progress < 255 && g.configByte(0xd0) == 0) return;
            g.clearInput();
            g.overlays[2].alpha = 255;
            ++o.index;
            o.t = g.now();
            o.phase = 2;
            break;
        case 2:  // 100110f5: pictures 2..9 into slot 1 at 255; voices for 5, 7, 9 unless config + 0xd0
            if (o.index == 2) {
                slotPicture(g, 1, picture(g, kGfLogo2));
                g.overlays[1].alpha = 255;
            } else if (o.index >= 3 && o.index <= 9) {
                slotPicture(g, 1, picture(g, kGfBmp + 0x20u * static_cast<uint32_t>(o.index - 3)));
                g.overlays[1].alpha = 255;
            }
            if (voiced && g.configByte(0xd0) == 0) {
                g.sound.playSystemSe(g, voiceName(g, kGfVoices + 4u * static_cast<uint32_t>(o.index)));
            }
            o.t = g.now();
            o.phase = 3;
            break;
        case 3:  // 10011362: the veil out over 600 ms
            o.progress = ramp(g, o.t, 600);
            g.overlays[2].alpha = 255 - o.progress;
            if (o.progress < 255 && g.configByte(0xd0) == 0) return;
            g.clearInput();
            g.overlays[2].alpha = 0;
            o.t = g.now();
            o.phase = 4;
            o.seStep = 0;
            break;
        case 4: {  // 100113f0
            bool done = false;
            if (voiced) {
                if (g.configByte(0xd0) != 0) {  // 100114a0: no stall here
                    g.clearInput();
                    o.t = g.now();
                    g.overlays[2].alpha = 0;
                    done = true;
                } else if (voiceWait(g, o)) {
                    g.overlays[2].alpha = 0;
                    done = true;
                }
            } else {
                o.progress = ramp(g, o.t, o.index == 8 ? 7000 : 4500);
                if (o.progress >= 255 || g.configByte(0xd0) != 0) {
                    g.clearInput();
                    o.t = g.now();
                    g.overlays[2].alpha = 0;
                    done = true;
                }
            }
            if (!done) return;
            o.phase = 0;  // 1001147b
            if (o.index < 9) return;
            o.t = g.now();
            o.sub = 3;
            o.phase = 0;
            o.seStep = 0;
            break;
        }
        default:
            break;
        }
        break;
    }
    case 3:
        // FUN_10011590: slot 2 over 2000 ms (config + 0xd0); only slot 0 cleared; slot 0 white at 255.
        o.progress = ramp(g, o.t, 2000);
        g.overlays[2].alpha = o.progress;
        if (o.progress < 255 && g.configByte(0xd0) == 0) return;
        g.clearInput();
        o.progress = 255;
        g.overlays[2].alpha = 255;
        g.fillOverlay(0, 0x500, 0x2d0, 0xffffffffu, 255);
        o.sub = 4;
        break;
    case 4:
        sequenceEnd(g);
        break;
    case 5:
        sequenceSkip(g, o, false);
        break;
    default:
        break;
    }
}

// =====================================================================================================================
// The title (state 1): Hiver ctor FUN_100334f0, frame FUN_100336c0, draw FUN_10033790; sp FUN_1002ba60 / bc80 /
// bd70; se FUN_1002e2a0 / e470 / e530; sa FUN_1002e430 / e610 / e6d0.
// =====================================================================================================================

// The intro's slots by the title variant: the flowers and the logo (variant 0) or one full-screen logo in slot 3.
// Hiver 1003437f..100344a6, the logo variant 1003415b..10034205; the title restores load the same.
void loadIntroSlots(Game& g, bool logoVariant) {
    const Names& n = names(g);
    if (logoVariant) {
        const uint32_t name = isHiver(g) && g.configByte(0xd2) != 1 ? n.titleLogo3 : n.titleLogo2;
        g.loadOverlay(3, picture(g, name), 0, 0, 0);
        return;
    }
    for (size_t i = 0; i < n.introCount; ++i) {
        const IntroPicture& p = n.intro[i];
        g.loadOverlay(p.slot, picture(g, p.name), p.x, p.y, 0);
    }
}

void createTitle(Game& g) {
    // Hiver FUN_100334f0 (sp FUN_1002ba60): the fields, menu visible, the sheet off-screen, the item rectangles.
    TitleScreen& t = g.boot.title;
    t = TitleScreen{};
    t.exists = true;
    if (isPrintemps(g)) {
        t.count = 5;
        t.rects = {{{0x445, 0x94, 0x4ce, 0xc9}, {0x445, 0xfa, 0x4e1, 0x12f}, {0x445, 0x160, 0x4d6, 0x195},
                    {0x445, 0x1c6, 0x4ea, 0x1fb}, {0x445, 0x22c, 0x4cd, 0x261}, {}}};
    } else {
        t.rects = {{{0x445, 0x7c, 0x4ce, 0xb1}, {0x445, 0xd8, 0x4e1, 0x10d}, {0x445, 0x134, 0x4d6, 0x169},
                    {0x445, 400, 0x4ea, 0x1c5}, {0x445, 0x1ec, 0x4cd, 0x221}, {0x445, 0x248, 0x4cd, 0x27d}}};
    }
}

void destroyTitle(Game& g) {
    // Hiver FUN_1000ab30 (se FUN_1000a5c0, sa FUN_1000a7a0, sp FUN_1002bc10): the three layers destroyed; no slot is
    // cleared.
    g.boot.title = TitleScreen{};
}

int titleItems(const Game& g) { return isPrintemps(g) ? 5 : g.boot.title.count; }

// Sub 0 (Hiver FUN_10033b40, sp FUN_1002c0f0, se FUN_1002e8d0, sa FUN_1002ea70).
void titleSetup(Game& g) {
    TitleScreen& t = g.boot.title;
    const Names& n = names(g);
    g.writeConfig();  // 10033b55..10033b84: every entry
    switch (g.volume()) {
    case Volume::Hiver:  // 10033b91: ending flag 4
        t.gallery = endingFlagByte(g, 4) != 0 ? 1 : 0;
        t.count = 5;
        break;
    case Volume::Ete: {  // any of flags 1..5; EXTRA with config + 0xd2
        bool any = false;
        for (int i = 1; i <= 5; ++i) any = any || endingFlagByte(g, i) != 0;
        t.gallery = any ? 1 : 0;
        t.count = static_cast<int8_t>(5 + (g.configByte(0xd2) != 0 ? 1 : 0));
        break;
    }
    case Volume::Automne: {  // any of flags 1..4; EXTRA with all four
        bool any = false, all = true;
        for (int i = 1; i <= 4; ++i) {
            any = any || endingFlagByte(g, i) != 0;
            all = all && endingFlagByte(g, i) != 0;
        }
        t.gallery = any ? 1 : 0;
        t.count = all ? 6 : 5;
        break;
    }
    case Volume::Printemps:  // flag 1
        t.gallery = endingFlagByte(g, 1) != 0 ? 1 : 0;
        t.count = 5;
        break;
    }
    // The base picture into slot 0 at 255: Hiver by config + 0xd2 (0 / 1 / other), se / sa likewise with the second picture for
    // both, sp by its GALLERY flag.
    const uint8_t variant = isPrintemps(g) ? t.gallery : g.configByte(0xd2);
    slotPicture(g, 0, picture(g, n.titleBase[std::min<size_t>(variant, 2)]));
    g.overlays[0].alpha = 255;
    t.itemAlpha.fill(255);  // 10033c7d..10033ca4 (sa also writes +0xa8 / +0xac)
    // The sheet, the parts and the flower layer made again (32 x 32 + LoadImageLayer).
    t.sheet.reset();
    createLayer(t.sheet, 0x20, 0x20);
    loadImageLayer(g, t.sheet, picture(g, n.titleSheet));
    t.parts.reset();
    createLayer(t.parts, 0x20, 0x20);
    loadImageLayer(g, t.parts, picture(g, n.titleParts));
    t.flower.reset();
    createLayer(t.flower, 0x20, 0x20);
    loadImageLayer(g, t.flower, picture(g, n.flower));
    t.sheetX = 0x500;
    t.menuVisible = 1;
    t.sheetAlpha = 255;
    if (g.viewFlag1 != 0) {
        // 10033df0: back from a menu: no slot clear, no BGM, no reset.
        t.sub = 1;
        t.phase = 0;
        return;
    }
    if (!isPrintemps(g)) {
        for (size_t i = 1; i < 10; ++i) g.clearOverlay(i);  // 10033e38..: sp clears none
    }
    // The BGM restarted (10033f05..1003407a): the old one stopped and freed, the new one looped at config + 0xc.
    g.sound.playBgm(g, g.dllString(n.bgm[std::min<size_t>(variant, 2)]), true);
    t.t = g.now();
    g.resetInterpreter();  // FUN_1001d470 (100340a7)
    t.sub = 1;
    t.phase = 0;
}

// Sub 1 (Hiver FUN_100340c0, sp FUN_1002c510, se FUN_1002ee50, sa FUN_1002f010).
void titleIntro(Game& g) {
    TitleScreen& t = g.boot.title;
    const Names& n = names(g);
    if (g.viewFlag1 != 0) {  // 100340c5: back from a menu
        g.clearInput();
        t.phase = 0;
        t.sub = 0x14;
        return;
    }
    const bool logoVariant = titleVariant(g) != 0;
    switch (t.phase) {
    case 0:
        if (skipInput(g)) {
            g.endTransition();
            g.clearInput();
        }
        if (!g.transitionDone()) return;
        loadIntroSlots(g, logoVariant);
        if (!logoVariant) {
            t.introStarted[0] = 1;  // 100344b0
            t.introTime[0] = g.now();
        }
        t.t = g.now();
        t.phase = 1;
        break;
    case 1:
        if (logoVariant) {
            // 10034221: slot 3 over 2000 ms, signed.
            t.progress = ramp(g, t.t, 2000);
            g.overlays[3].alpha = t.progress;
            if (t.progress < 255 && !skipInput(g)) return;
            g.clearInput();
            g.overlays[3].alpha = 255;
        } else {
            // 100344d3: the chain while its last slot is under 255 and no skip; each alpha (u32)((now - start) * 255) /
            // 1800 (sa 2000) clamped to 255; the next starts when one reaches 180 (0xb4).
            const size_t count = n.introCount;
            const size_t last = n.chain[count - 1];
            if (g.overlays[last].alpha < 255 && !skipInput(g)) {
                for (size_t i = 0; i < count; ++i) {
                    Overlay& o = g.overlays[n.chain[i]];
                    if (i == 0 || t.introStarted[i]) {
                        o.alpha = std::min(rampU(g, t.introTime[i], n.chainMs), 255);
                    }
                    if (i + 1 < count && o.alpha >= 0xb4 && !t.introStarted[i + 1]) {
                        t.introStarted[i + 1] = 1;
                        t.introTime[i + 1] = g.now();
                    }
                }
                return;
            }
            g.clearInput();
            // 100345cc: Hiver sets slots 4 and 5 (unused) then 3; the others their intro slots.
            if (isHiver(g)) {
                g.overlays[4].alpha = 255;
                g.overlays[5].alpha = 255;
                g.overlays[3].alpha = 255;
            } else {
                for (size_t i = 0; i < count; ++i) g.overlays[n.chain[i]].alpha = 255;
            }
        }
        t.t = g.now();
        t.phase = 2;
        break;
    case 2: {
        // 1003429a: the sheet slides in, x = 0x500 - trunc(log10(sin(t * pi / 180) * 9 + 1) * 200), t =
        // (int)((now - +4) * 90) / 1200.
        const int32_t s = static_cast<int32_t>((g.now() - t.t) * 90u) / 1200;
        const double a = std::sin(static_cast<double>(s) * kPi / 180.0) * 9.0 + 1.0;
        t.sheetX = 0x500 - truncInt(std::log10(a) * 200.0);
        {
            const double turn = std::min(g.clock().even(g.now() - t.t) / 1200.0, 1.0) * kPi / 2;
            t.sheetAt = static_cast<float>(0x500 - std::log10(std::sin(turn) * 9.0 + 1.0) * 200.0);
        }
        if (s <= 90 && !skipInput(g)) return;
        t.sheetAt.reset();
        g.clearInput();
        t.sheetX = 0x438;
        t.phase = 3;
        break;
    }
    case 3:  // 100345e2
        t.phase = 0;
        t.sub = 2;
        g.clearInput();
        break;
    default:
        break;
    }
}

// Sub 2, the menu (Hiver FUN_10034620, sp FUN_1002cc60).
void titleIdle(Game& g) {
    TitleScreen& t = g.boot.title;
    if (t.menuVisible) {
        t.hover = 0;
        const int items = titleItems(g);
        for (int i = 0; i < items; ++i) {
            if (inRect(t.rects[static_cast<size_t>(i)], g.input().x, g.input().y)) {
                t.hover = i + 1;
                break;
            }
        }
        if (!t.gallery && t.hover == 4) t.hover = 0;
        if (g.input().left) {
            g.clearInput();
            if (t.hover == 0) return;
            g.sound.playSystemSe(g, systemSeName(g, SystemSe::Title));
            t.sheetAlpha = 255;
            t.flash = 0;
            t.hoverAlpha = 255;
            for (int i = 0; i < items; ++i) t.itemAlpha[static_cast<size_t>(i)] = 255;
            // START, EXIT, EXTRA (sp: START, EXIT) fade the BGM out over 3000 ms from config + 0xc.
            const bool leaves = t.hover == 1 || t.hover == 5 || (!isPrintemps(g) && t.hover == 6);
            if (leaves && g.sound.bgm().exists) g.sound.fadeOutBgm(g, g.configDword(0xc), 3000);
            t.t = g.now();
            t.phase = 0;
            t.sub = 3;
            return;
        }
    }
    if (g.input().right) {  // also while hidden: R shows and hides the sheet and the items
        g.clearInput();
        t.menuVisible = t.menuVisible ? 0 : 1;
    }
}

// Sub 3, the chosen item's flash and the menu's fade (Hiver FUN_10034820).
void titleChosen(Game& g) {
    TitleScreen& t = g.boot.title;
    const int items = titleItems(g);
    switch (t.phase) {
    case 0: {
        // 10034ad7: p = (int)((now - +4) * 180) / 800, clamped to 180; flash = sin(p) * 255, hover alpha = 255 -
        // sin(min(p, 90)) * 255.
        const int32_t raw = static_cast<int32_t>((g.now() - t.t) * 180u) / 800;
        const int32_t p = std::min(raw, 180);
        t.flash = truncInt(std::sin(static_cast<double>(p) * kPi / 180.0) * 255.0);
        if (t.flash > 255) t.flash = 255;
        if (t.flash <= 0) t.flash = 0;
        t.hoverAlpha = 255 - truncInt(std::sin(static_cast<double>(std::min(p, 90)) * kPi / 180.0) * 255.0);
        if (t.hoverAlpha <= 0) t.hoverAlpha = 0;
        if (p < 180 && !skipInput(g)) return;
        g.clearInput();
        t.flash = 0;
        t.hoverAlpha = 0;
        t.phase = 1;
        t.t = g.now();
        break;
    }
    case 1:  // 10034a52: 300 ms
        t.progress = ramp(g, t.t, 300);
        if (t.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        t.progress = 255;
        t.phase = 2;
        t.t = g.now();
        break;
    case 2:  // 1003484a: the sheet and the items out over 500 ms
        t.progress = ramp(g, t.t, 500);
        t.sheetAlpha = 255 - t.progress;
        for (int i = 0; i < items; ++i) t.itemAlpha[static_cast<size_t>(i)] = 255 - t.progress;
        if (t.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        t.progress = 255;
        t.sheetX = 0x438;
        for (int i = 0; i < items; ++i) t.itemAlpha[static_cast<size_t>(i)] = 0;
        t.sheetAlpha = 0;
        t.phase = 0;
        if (t.hover != 1 && t.hover != 5 && (isPrintemps(g) || t.hover != 6)) {
            t.sub = 4;
            return;
        }
        // 10034940..10034a48: slot 9 black at 0, then sub 10.
        g.fillOverlay(9, 0x500, 0x2d0, 0xff000000u, 0);
        t.t = g.now();
        t.sub = 10;
        break;
    default:
        break;
    }
}

// Sub 4, the action by the item (Hiver FUN_10034c10, sp FUN_1002d220, se FUN_1002fb10, sa FUN_1002fef0).
void titleAction(Game& g) {
    TitleScreen& t = g.boot.title;
    const Names& n = names(g);
    switch (t.hover) {
    case 1:  // START: the BGM stopped and freed, slots 0..9 cleared, the first script (Hiver also reloads the window images)
        g.sound.stopBgm(g);
        for (size_t i = 0; i < 10; ++i) g.clearOverlay(i);
        if (isHiver(g)) g.text.reloadWindowImages(g);  // FUN_1001d380
        g.startScript(g.dllString(n.start));
        break;
    case 2:  // LOAD: I+0x27b8 (sp +0x2914, se +0x2794, sa +0x27b4) = 0, "opened from the title"
        g.interp().openedInGame = 0;
        g.setState(states::Load);
        break;
    case 3:  // CONFIG
        g.interp().openedInGame = 0;
        g.setState(states::Config);
        break;
    case 4:  // GALLERY
        g.interp().openedInGame = 0;
        g.setState(states::Extras);
        break;
    case 5:  // EXIT: config written, slots 0..9 cleared, the run flag 0 (no quit dialog)
        g.writeConfig();
        for (size_t i = 0; i < 10; ++i) g.clearOverlay(i);
        g.quit();
        break;
    case 6:  // EXTRA (se / sa; Hiver's count is always 5)
        if (isPrintemps(g)) break;
        g.sound.stopBgm(g);
        for (size_t i = 0; i < 10; ++i) g.clearOverlay(i);
        g.startScript(g.dllString(n.extra));
        break;
    default:
        break;
    }
}

void titleFrame(Game& g) {
    TitleScreen& t = g.boot.title;
    switch (t.sub) {
    case 0:
        titleSetup(g);
        titleIntro(g);  // falls through into 1
        break;
    case 1:
        titleIntro(g);
        break;
    case 2:
        titleIdle(g);
        break;
    case 3:
        titleChosen(g);
        break;
    case 4:
        titleAction(g);
        break;
    case 10:
        // FUN_10034d70: slot 9 black over 2000 ms.
        t.progress = ramp(g, t.t, 2000);
        g.overlays[9].alpha = t.progress;
        if (t.progress < 255 && !skipInput(g)) return;
        g.overlays[9].alpha = 255;
        t.sub = 4;
        g.clearInput();
        break;
    case 11:
        // FUN_10034df0: no store of 11 reaches the sub-state (dead in all four); kept as the DLL has it.
        t.progress = std::min(ramp(g, t.t, 2000), 255);
        g.overlays[9].alpha = t.progress;
        if (t.progress < 255) return;
        g.clearInput();
        t.progress = 0;
        for (int i = 0; i < titleItems(g); ++i) t.itemAlpha[static_cast<size_t>(i)] = 0;
        for (size_t i = 0; i < 8; ++i) g.overlays[i].alpha = 0;
        t.sub = 4;
        break;
    case 0x14:
        // FUN_10034eb0 (sp inline 1002bcf1): back from a menu, the menu shown at once; falls into 0x15.
        for (int i = 0; i < titleItems(g); ++i) t.itemAlpha[static_cast<size_t>(i)] = 255;
        t.sheetX = 0x438;
        t.sheetAlpha = 255;
        t.sub = 0x15;
        [[fallthrough]];
    case 0x15:
        // FUN_10034ef0: the 1500 ms cross-fade (skippable), then the reset and view flag 1 = 0 (10034f52).
        if (skipInput(g)) {
            g.endTransition();
            g.clearInput();
        }
        if (!g.transitionDone()) return;
        g.resetInterpreter();
        g.viewFlag1 = 0;
        t.sub = 2;
        break;
    default:
        break;
    }
}

// The title's draw (Hiver FUN_10033790, sp FUN_1002bd70, se FUN_1002e530, sa FUN_1002e6d0), after the overlays.
void titleDraw(Game& g) {
    if (g.state() != states::Title || !g.boot.title.exists) return;
    TitleScreen& t = g.boot.title;
    if (!t.menuVisible) return;
    const bool sp = isPrintemps(g), h = isHiver(g);
    // Smooth motion's note of a draw on the sheet (Game::track): one thing by its number, at the slide's unrounded place.
    auto note = [&](size_t before, TrackedThing thing, int i) {
        if (g.opCount() == before) return;
        Track k{.key = trackKey(thing, i), .guarded = true};
        if (t.sheetAt) {
            k.pose = poseOf(g.lastOp());
            k.pose->dx += *t.sheetAt - static_cast<float>(t.sheetX);
        }
        g.track(before, std::move(k));
    };
    size_t n = g.opCount();
    drawLayerXYWHAlpha(g, t.sheet, t.sheetX, 0, 200, 720, 0, 0, 200, 720, t.sheetAlpha);
    note(n, TrackedThing::TitleSheet, 0);
    const int items = titleItems(g);
    const int32_t pitch = sp ? 0x66 : 0x5c, top = sp ? 0x94 : 0x7c, galleryRow = sp ? 0x10e : 0x144;
    auto rowY = [&](int i) { return i * pitch + top; };
    auto rowSy = [&](int i) { return (i == 3 && t.gallery) ? galleryRow : i * 0x36; };
    const uint8_t s = t.sub;
    const bool choosing = s == 3 || s == 4 || (h && s == 5);
    // The items at rest (not in subs 3, 4, 10, 11; Hiver also 5).
    if (!choosing && s != 10 && s != 11 && t.parts.exists && items > 0) {
        for (int i = 0; i < items; ++i) {
            n = g.opCount();
            drawLayerXYWHAlpha(g, t.parts, t.sheetX + 0xc, rowY(i), 0xa6, 0x36, 0, rowSy(i), 0xa6, 0x36, 255);
            note(n, TrackedThing::TitleItem, i);
        }
    }
    if (t.hover == 0) return;
    if (s == 2 && t.parts.exists) {
        // The hover sprite (column 0xa6; the enabled GALLERY's glow is row 0xa2).
        const int32_t y = sp ? t.hover * 0x66 + 0x2e : t.hover * 0x5c + 0x20;
        drawLayerXYWHAlpha(g, t.parts, t.sheetX + 0xc, y, 0xa6, 0x36, 0xa6, t.hover * 0x36 - 0x36, 0xa6, 0x36, 255);
    } else if (choosing && t.parts.exists) {
        for (int i = 0; i < items; ++i) {
            const int32_t y = rowY(i);
            const auto alpha = t.itemAlpha[static_cast<size_t>(i)];
            if (i == t.hover - 1) {
                const int32_t glow = i * 0x36;  // the enabled GALLERY's glow is row 0xa2 = 3 * 0x36
                drawLayerXYWHAlpha(g, t.parts, 0x444, y, 0xa6, 0x36, 0, rowSy(i), 0xa6, 0x36, alpha);
                drawLayerXYWHAlpha(g, t.parts, 0x444, y, 0xa6, 0x36, 0xa6, glow, 0xa6, 0x36, t.hoverAlpha);
                drawLayerXYWHAlpha(g, t.parts, 0x444, y, 0xa6, 0x36, 0x14c, glow, 0xa6, 0x36, t.flash);
            } else {
                drawLayerXYWHAlpha(g, t.parts, 0x444, y, 0xa6, 0x36, 0, rowSy(i), 0xa6, 0x36, alpha);
            }
        }
    }
}

// =====================================================================================================================
// The exit menu (state 0xd): Hiver ctor FUN_10008a30, dtor FUN_10008b20, frame FUN_10008b90; sp FUN_10008710 /
// 100087a0 / 10008800, se FUN_100085e0 / 8670 / 86e0, sa FUN_100087c0 / 8850 / 88c0.
// =====================================================================================================================

size_t exitTintSlot(const Game& g) { return isPrintemps(g) ? 10 : 12; }
size_t exitBlackSlot(const Game& g) { return isPrintemps(g) ? 12 : 13; }

// The rectangle the confirm sprites are drawn at: [(+0x24 + 6) * 0x10] / [+0x24 * 0x10 + 0x64] (Hiver 1000a1d2..
// 1000a1e4, sp 10009ca3..10009cca), so YES / NO by +0x24 and, at 0, the third menu rectangle (+0x60).
const BootRect& confirmRect(const ExitMenu& m) {
    if (m.confirm >= 1 && m.confirm <= 2) return m.yesNo[static_cast<size_t>(m.confirm - 1)];
    return m.rects[2];
}

bool menuStashState(const Game& g) {
    // S+0x419 is the search (0x25) or the choice (7).
    return g.returnState() == stateFor(g.volume(), StateKind::Search) || g.returnState() == states::Choice;
}

void createExitMenu(Game& g) {
    ExitMenu& m = g.boot.exitMenu;
    m = ExitMenu{};
    m.exists = true;
    m.rects = {{{0x1d4, 0x13d, 0x2b2, 0x15d}, {0x1d4, 0x17d, 0x2b2, 0x19d}, {0x2e2, 0x17d, 0x33b, 0x19d}}};
    m.hostPick = g.boot.exitMenuHostPick;  // (Nyanroid's: host.hpp)
    g.boot.exitMenuHostPick = false;
    // Hiver only (10008ab9..10008b0d): from the search or a choice, skip and auto stashed and turned off.
    if (isHiver(g) && menuStashState(g)) {
        Interpreter& in = g.interp();
        in.stashedSkip = in.skip;
        in.stashedAuto = in.autoMode;
        in.skip = 0;
        in.autoMode = 0;
    }
}

void destroyExitMenu(Game& g) {
    // Hiver / se / sa: slot 12 cleared, then the three layers. sp FUN_100087a0 leaves slot 10 alone.
    if (!isPrintemps(g)) g.clearOverlay(12);
    g.boot.exitMenu = ExitMenu{};
}

// The cursor glide (Hiver FUN_1000a2c0, the quit dialog's sub 3 and sp / se's quick load sub 10): 200 ms of a cosine
// ease from the start to the target, t = (u16)((u32)(now - t0) * 90 / 200). True when it ends.
bool glide(Game& g, uint32_t t0, int32_t tx, int32_t ty, int32_t sx, int32_t sy) {
    const uint16_t t = static_cast<uint16_t>(((g.now() - t0) * 90u) / 200u);
    if (t >= 90) {
        g.moveMouseCursor(tx, ty);
        return true;
    }
    const double s = std::sin(static_cast<double>(t + 90) * kPi / 180.0);
    const int16_t dy = static_cast<int16_t>(truncInt(static_cast<double>(sy - ty) * s));
    const int16_t dx = static_cast<int16_t>(truncInt(static_cast<double>(sx - tx) * s));
    g.moveMouseCursor(tx + dx, ty + dy);
    return false;
}
// The same from one of I's timeGetTime fields (the quit dialog's I+0x2600, sp / se's quick-load I+0x2748 / 0x25c8).
bool glide(Game& g, const Stamp& start, int32_t tx, int32_t ty, int32_t sx, int32_t sy) {
    return glide(g, stampTime(g, start, "the cursor glide (sh I+0x2600, sp I+0x2748, se I+0x25c8)"), tx, ty, sx, sy);
}

void exitMenuFrame(Game& g) {
    ExitMenu& m = g.boot.exitMenu;
    const Names& n = names(g);
    const bool h = isHiver(g), sp = isPrintemps(g);
    const size_t tint = exitTintSlot(g);
    // The menu box (+0x94) and the confirm box (+0x98), drawn first (10008ba1..10008d3d).
    {
        int32_t y = -1;
        switch (m.sub) {
        case 1: case 5: y = m.boxOffset + 0xc4; break;
        case 2: case 0x1e: y = 0x104; break;
        case 3: case 4: y = m.boxOffset + 0x104; break;
        default: break;
        }
        if (y >= 0) drawLayerXYWHAlpha(g, m.box, 0x17c, y, 0x208, 0xd0, 0, 0, 0x208, 0xd0, m.boxAlpha);
        y = -1;
        if (m.sub == 11) y = m.boxOffset + 0xc4;
        else if (m.sub == 12 || m.sub == 0x1f) y = 0x104;
        else if (m.sub == 13 || m.sub == 14 || (h && m.sub == 15)) y = m.boxOffset + 0x104;
        if (y >= 0) drawLayerXYWHAlpha(g, m.confirmBox, 0x17c, y, 0x208, 0xd0, 0, 0, 0x208, 0xd0, m.confirmAlpha);
    }
    const bool replay = g.interp().replay != 0;
    switch (m.sub) {
    case 0: {
        // FUN_10008e70: slot 12 (sp 10) the tint at alpha 0 and shown; the box and buttons by the replay byte (sp
        // always box 1 and the plain buttons).
        slotPicture(g, tint, picture(g, n.exitBase));
        g.overlays[tint].alpha = 0;
        g.overlays[tint].visible = true;
        const bool alt = replay && !sp;
        m.box.reset();
        createLayer(m.box, 0x20, 0x20);
        loadImageLayer(g, m.box, picture(g, alt ? n.exitBox[3] : n.exitBox[0]));
        m.buttons.reset();
        createLayer(m.buttons, 0x20, 0x20);
        loadImageLayer(g, m.buttons, picture(g, alt ? n.exitP01 : n.exitP));
        m.t = g.now();
        m.sub = 1;
        m.phase = 0;
        break;
    }
    case 1:
        // FUN_100090b0: open over 800 ms (not clamped); then the glide to "Return to Title" with config + 0xce.
        m.progress = ramp(g, m.t, 800);
        g.overlays[tint].alpha = m.progress;
        m.boxAlpha = m.progress;
        m.boxOffset = 0x40;
        if (m.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        m.progress = m.boxAlpha = 255;
        g.overlays[tint].alpha = 255;
        if (g.configByte(0xce) != 0) {
            m.targetX = (m.rects[0].left + m.rects[0].right) >> 1;
            m.targetY = (m.rects[0].top + m.rects[0].bottom) >> 1;
            m.startX = g.input().x;
            m.startY = g.input().y;
            m.t = g.now();
            m.sub = 0x1e;
            m.glideReturn = 2;
        } else {
            m.sub = 2;
        }
        break;
    case 2: {
        // FUN_100091a0: hover, sprites, L, R.
        m.choice = 0;
        for (int i = 0; i < 3; ++i) {
            if (inRect(m.rects[static_cast<size_t>(i)], g.input().x, g.input().y)) {
                m.choice = i + 1;
                break;
            }
        }
        // Nyanroid's: the host's Return to Title (host.hpp) is the player's click on the first item, "Return to
        // Title" (in a replay the way back to the ending list): hovered, then the click's path below.
        const bool hostPick = m.hostPick;
        if (hostPick) {
            m.hostPick = false;
            m.choice = 1;
        }
        if (m.choice != m.previous && m.choice != 0) {
            const BootRect& r = m.rects[static_cast<size_t>(m.choice - 1)];
            if (m.choice == 3) {
                drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7, 0x67, 0x2e, 0, 0x5c, 0x67, 0x2e, 255);
            } else {
                drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7, 0xec, 0x2e, 0, (m.choice - 1) * 0x2e, 0xec,
                                   0x2e, 255);
            }
        }
        if (g.input().left || hostPick) {
            g.clearInput();
            if (m.choice == 0) return;
            m.boxOffset = 0;
            if (m.choice == 3) {
                g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
                if (h) m.progress = 0;  // 100094c9
                m.t = g.now();
                m.sub = 4;
            } else {
                g.sound.playSystemSe(g, systemSeName(g, SystemSe::Ok));
                m.t = g.now();
                m.sub = 3;
            }
            return;
        }
        if (g.input().right) {
            m.boxOffset = 0;
            m.choice = 3;
            g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
            g.clearInput();
            if (h) m.progress = 0;
            m.t = g.now();
            m.sub = 4;
        }
        break;
    }
    case 3: {
        // FUN_100094e0: the chosen item's pressed sprite fades with the box over 800 ms.
        m.progress = std::min(ramp(g, m.t, 800), 255);
        m.boxAlpha = 255 - m.progress;
        if (m.progress < 255 && !skipInput(g)) {
            const BootRect& r = m.rects[static_cast<size_t>(m.choice - 1)];
            drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7 + m.boxOffset, 0xec, 0x2e, 0xec,
                               (m.choice - 1) * 0x2e, 0xec, 0x2e, 255 - m.progress);
            return;
        }
        g.clearInput();
        m.progress = m.boxAlpha = 0;
        m.t = g.now();
        m.sub = 10;
        break;
    }
    case 4: {
        // FUN_100095e0: CANCEL, the menu and the tint out over 800 ms, then back to S+0x419.
        if (h && m.progress == 0 && menuStashState(g)) {  // 100095e3..10009631
            Interpreter& in = g.interp();
            in.skip = in.stashedSkip;
            in.autoMode = in.stashedAuto;
        }
        m.progress = std::min(ramp(g, m.t, 800), 255);
        g.overlays[tint].alpha = 255 - m.progress;
        m.boxAlpha = 255 - m.progress;
        const BootRect& r = m.rects[static_cast<size_t>(std::clamp(m.choice, 1, 3) - 1)];
        drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7 + m.boxOffset, 0x67, 0x2e, 0x67, 0x5c, 0x67, 0x2e,
                           255 - m.progress);
        if (m.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        if (h) {
            g.overlays[tint].alpha = m.progress;  // 255, or the partial value when skipped
        } else {
            m.progress = 0;
            g.overlays[tint].alpha = 0;
        }
        m.boxAlpha = 0;
        m.sub = 0;
        g.setState(g.returnState());  // 1000972b
        break;
    }
    case 5:
        // FUN_10009740: back from the confirm box (+0x34 stays 0x40).
        m.progress = ramp(g, m.t, 800);
        m.boxAlpha = m.progress;
        m.boxOffset = 0x40;
        if (m.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        m.progress = m.boxAlpha = 255;
        m.sub = 2;
        break;
    case 10:
        // FUN_100097d0: the confirm box by the choice (to the title: box 3, in a replay box 5; quit: box 2).
        m.confirmAlpha = 0;
        m.boxOffset = 0;
        m.confirmBox.reset();
        createLayer(m.confirmBox, 0x20, 0x20);
        if (m.choice == 1) {
            loadImageLayer(g, m.confirmBox, picture(g, replay ? n.exitBox[4] : n.exitBox[2]));
        } else if (m.choice == 2) {
            loadImageLayer(g, m.confirmBox, picture(g, n.exitBox[1]));
        }
        m.yesNo = {{{0x20f, 0x17b, 0x256, 0x19d}, {0x2aa, 0x17b, 0x2f1, 0x19d}}};
        m.confirm = 0;
        m.previousConfirm = 0;
        m.t = g.now();
        m.sub = 11;
        break;
    case 11:
        // FUN_100098b0: the confirm box opens over 800 ms; then the glide to YES with config + 0xce.
        m.progress = ramp(g, m.t, 800);
        m.confirmAlpha = m.progress;
        m.boxOffset = 0x40;
        if (m.progress < 255 && !skipInput(g)) return;
        g.clearInput();
        m.progress = m.confirmAlpha = 255;
        m.boxOffset = 0;
        if (g.configByte(0xce) != 0) {
            m.targetX = (m.yesNo[0].left + m.yesNo[0].right) >> 1;
            m.targetY = (m.yesNo[0].top + m.yesNo[0].bottom) >> 1;
            m.startX = g.input().x;
            m.startY = g.input().y;
            m.t = g.now();
            m.sub = 0x1f;
            m.glideReturn = 12;
        } else {
            m.sub = 12;
        }
        break;
    case 12: {
        // FUN_10009980: YES / NO.
        m.confirm = 0;
        for (int i = 0; i < 2; ++i) {
            if (inRect(m.yesNo[static_cast<size_t>(i)], g.input().x, g.input().y)) {
                m.confirm = i + 1;
                break;
            }
        }
        if (m.confirm != m.previousConfirm && m.confirm != 0) {
            const BootRect& r = m.yesNo[static_cast<size_t>(m.confirm - 1)];
            drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7, 0x55, 0x30, 0, m.confirm == 1 ? 0x8a : 0xba, 0x55,
                               0x30, 255);
        }
        if (g.input().left) {
            g.clearInput();
            if (m.confirm == 0) return;
            if (m.confirm == 2) {
                g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
                m.t = g.now();
                m.sub = 13;
                return;
            }
            g.sound.playSystemSe(g, systemSeName(g, SystemSe::Ok));
            if (m.choice == 1) {
                m.boxOffset = 0;
                if (sp) {
                    g.fillOverlay(12, 0x500, 0x2d0, 0xff000000u, 0);  // sp 100096a8: slot 12 black
                } else {
                    g.makeFadeLayer();  // 10009b51..10009bce: S+0x410 made black, S+0x414 = 0
                }
                m.t = g.now();
                m.sub = 14;
            } else if (m.choice == 2) {
                g.fillOverlay(exitBlackSlot(g), 0x500, 0x2d0, 0xff000000u, 0);  // 10009bfc..10009cb9
                m.t = g.now();
                m.sub = 0x14;
            }
            return;
        }
        if (g.input().right) {
            g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
            g.clearInput();
            m.confirm = 2;
            m.t = g.now();
            m.sub = 13;
        }
        break;
    }
    case 13: {
        // FUN_10009e80: NO, the confirm box out over 800 ms.
        m.progress = ramp(g, m.t, 800);
        m.confirmAlpha = 255 - m.progress;
        if (m.progress >= 255 || skipInput(g)) {
            g.clearInput();
            m.progress = m.confirmAlpha = 0;
            m.t = g.now();
            m.sub = 5;
        }
        const BootRect& r = confirmRect(m);
        drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7 + m.boxOffset, 0x55, 0x30, 0x55, 0xba, 0x55, 0x30,
                           m.confirmAlpha);
        break;
    }
    case 14:
    case 15: {
        if (h && m.sub == 14) {
            // FUN_10009f60 (Hiver only): wait until the OK sound has stopped, then free it (a missing object or handle
            // waits for ever).
            if (!g.sound.systemSeExists() || !g.sound.systemSeFinished(g)) return;
            g.sound.stopSystemSe(g);
            m.t = g.now();
            m.sub = 15;
            return;
        }
        if (!h && m.sub == 15) return;  // sp / se / sa have no case 15
        // Hiver FUN_10009fc0, sp FUN_10009af0, se FUN_10009a50, sa FUN_10009c30: to black over 800 ms.
        m.progress = ramp(g, m.t, 800);
        m.confirmAlpha = 255 - m.progress;
        if (sp) g.overlays[12].alpha = m.progress;
        else g.fadeLayer.alpha = m.progress;
        // At the end the input is cleared and the numbers set first; only then does the choice decide (Hiver
        // 1000a054, sp 10009b77, se 10009ae4, sa 10009cc4: `CMP +0x1c, 1; JNZ` to the draw). Sub 14 is only entered
        // with choice 1, so the other branch only draws.
        const bool done = m.progress >= 255 || skipInput(g);
        if (done) {
            g.clearInput();
            if (sp) {
                m.progress = m.confirmAlpha = 0;  // 10009b7b / 10009b7e
            } else {
                m.progress = 255;
                m.confirmAlpha = 0;
                g.fadeLayer.alpha = 255;  // 1000a048..1000a04e
            }
        }
        if (done && m.choice == 1) {
            for (size_t i = 0; i < (sp ? 15u : 16u); ++i) g.clearOverlay(i);
            m.buttons.reset();
            if (!h) g.sound.stopSystemSe(g);
            const uint8_t r = g.interp().replay;
            if (sp) {
                // sp 10009c84..10009c95: the state, then the reset and the transition for both.
                if (r == 0) {
                    g.setState(states::Title);
                } else {
                    g.sound.stopBgm(g);
                    g.setState(stateFor(g.volume(), StateKind::ReplayDead));
                }
                g.resetInterpreter();
                g.setTransitionType(0);
                g.beginTransition(1000);
            } else if (r == 0) {
                // 1000a1c4: the BGM stays (the title restarts it).
                g.setTransitionType(0);
                g.beginTransition(1000);
                g.resetInterpreter();
                g.clearFadeLayer();
                g.setState(states::Title);
            } else {
                g.sound.stopBgm(g);
                if (r == 2) {  // 1000a0fa..1000a141: a state with no case (unreachable)
                    g.setTransitionType(0);
                    g.beginTransition(1000);
                    g.resetInterpreter();
                    g.clearFadeLayer();
                    g.setState(stateFor(g.volume(), StateKind::ReplayDead));
                } else {
                    // 1000a14c..1000a171: to the ending view, no transition, the fade layer left at 255.
                    g.resetInterpreter();
                    g.overlays[13].alpha = 255;
                    g.viewFlag2 = 1;
                    g.viewFlag1 = 1;
                    g.setState(stateFor(g.volume(), StateKind::EndingView));
                }
            }
            if (!sp) return;
        }
        // The pressed sprite at the confirm button's rectangle (sp also on its last frame, with the layer already
        // gone; Hiver 1000a1cf.., sp 10009ca0..10009ce2).
        const BootRect& r = confirmRect(m);
        drawLayerXYWHAlpha(g, m.buttons, r.left - 7, r.top - 7 + m.boxOffset, 0x55, 0x30, 0x55, 0x8a, 0x55, 0x30,
                           m.confirmAlpha);
        break;
    }
    case 0x14:
        // Hiver FUN_1000a220: quit, slot 12 over 2000 ms (sh / se / sa the tint; sp its black), then slots 10..12
        // cleared, config written, the run flag 0 (1000a2b4).
        m.progress = std::min(ramp(g, m.t, 2000), 255);
        g.overlays[12].alpha = m.progress;
        if (m.progress < 255) return;
        g.clearInput();
        for (size_t i : {10, 11, 12}) g.clearOverlay(i);
        g.writeConfig();
        g.quit();
        break;
    case 0x1e:
    case 0x1f:
        if (glide(g, m.t, m.targetX, m.targetY, m.startX, m.startY)) m.sub = m.glideReturn;
        break;
    default:
        break;
    }
}

// =====================================================================================================================
// The quick load (state 0x1c): Hiver FUN_10030850, sa FUN_1002ba10, sp FUN_1002aea0 / se FUN_1002b280 (a YES / NO
// dialog first). Window button 9 (sp 8) sets the text part's fields and opens it.
// =====================================================================================================================

void quickLoadHiver(Game& g) {
    TextState& t = g.text;
    switch (t.quickLoadStep) {  // I+0x25bf, jump table 0x10030bbc
    case 1:
        g.clearInput();
        g.fillOverlay(10, 0x500, 0x2d0, 0xff000000u, 0);  // 1003089e..1003091d, SetVisible(1)
        g.overlays[10].visible = true;
        t.quickLoadB = g.now();  // I+0x25ec
        t.quickLoadStep = 2;
        [[fallthrough]];
    case 2:
        t.quickLoadA = ramp(g, t.quickLoadB, 1000);  // I+0x25e4
        g.overlays[10].alpha = t.quickLoadA;
        if (t.quickLoadA < 255 && !skipInput(g)) return;
        g.clearInput();
        g.overlays[10].alpha = 255;
        t.quickLoadStep = 3;
        break;
    case 3:
        g.clearInput();
        quickLoad(g);  // FUN_10030dc0
        t.quickLoadStep = 4;
        t.quickLoadA = 0;
        g.fillOverlay(10, 0x500, 0x2d0, 0xff000000u, 255);
        t.quickLoadB = g.now();
        break;
    case 4:
        t.quickLoadA = ramp(g, t.quickLoadB, 1000);
        g.overlays[10].alpha = 255 - t.quickLoadA;
        if (t.quickLoadA < 255 && !skipInput(g)) return;
        g.clearInput();
        g.overlays[10].alpha = 0;
        t.quickLoadStep = 5;
        break;
    case 5:
        g.clearInput();
        g.clearOverlay(10);
        g.setState(g.returnState());  // 10030ba5
        t.quickLoadStep = 0;
        break;
    default:
        break;
    }
}

void quickLoadAutomne(Game& g) {
    TextState& t = g.text;
    switch (t.quickLoadStep) {  // I+0x25bb, jump table 0x1002bb54
    case 1:
        g.clearInput();
        g.setTransitionType(0);
        g.beginTransition(500);
        t.quickLoadStep = 2;
        break;
    case 2:
        g.clearInput();
        quickLoad(g);  // FUN_1002bd60
        t.quickLoadStep = 3;
        break;
    case 3:
        if (skipInput(g)) {
            g.endTransition();
            g.clearInput();
        }
        if (g.transitionDone()) t.quickLoadStep = 4;
        break;
    case 4:
        g.clearInput();
        g.setState(g.returnState());
        t.quickLoadStep = 0;
        break;
    default:
        break;
    }
}

// sp FUN_1002aea0 / se FUN_1002b280 (sub-state sp I+0x271b, se I+0x259b; jump table se 0x1002b9a8). The scene draw
// draws the dialog from these fields (ops_text.cpp).
void quickLoadDialog(Game& g) {
    TextState& t = g.text;
    MiscState& m = g.misc;  // the glide target / start: sp I+0x274c..0x2758, se I+0x25cc..0x25d8
    auto close = [&] {
        t.quickLoadA = 0;
        t.quickLoadHover = 0;
        g.boot.quickLoadGlideReturn = 0;
        t.quickLoadStep = 0;
        t.quickLoadFlag = 0;
        g.setState(g.returnState());
    };
    const Stamp& t0 = t.quickLoadB;  // (read by the steps that subtract it)
    switch (t.quickLoadStep) {
    case 0:
        t.quickLoadA = 0;
        t.quickLoadHover = 0;
        g.boot.quickLoadGlideReturn = 0;
        t.quickLoadRects = {{{0x20f, 0x17b, 0x256, 0x19d}, {0x2aa, 0x17b, 0x2f1, 0x19d}}};
        t.quickLoadRectsSet = true;
        t.quickLoadB = g.now();
        t.quickLoadStep = 1;
        break;
    case 1:
        t.quickLoadA = rampU(g, t0, 500);  // unsigned (se 1002b330 MUL, 1002b332 SHR 5)
        if (t.quickLoadA < 255 && !skipInput(g)) return;
        g.clearInput();
        t.quickLoadA = 255;
        if (g.configByte(0xce) != 0) {
            const auto& yes = t.quickLoadRects[0];
            m.glideTargetX = yes[0] + ((yes[2] - yes[0]) >> 1);
            m.glideTargetY = yes[1] + ((yes[3] - yes[1]) >> 1);
            m.glideStartX = g.input().x;
            m.glideStartY = g.input().y;
            t.quickLoadB = g.now();
            t.quickLoadStep = 10;
            g.boot.quickLoadGlideReturn = 2;
        } else {
            t.quickLoadStep = 2;
        }
        break;
    case 2: {
        t.quickLoadHover = 0;
        for (int i = 0; i < 2; ++i) {
            const auto& r = t.quickLoadRects[static_cast<size_t>(i)];
            if (inRect(BootRect{r[0], r[1], r[2], r[3]}, g.input().x, g.input().y)) {
                t.quickLoadHover = static_cast<uint8_t>(i + 1);
                break;
            }
        }
        if (t.quickLoadHover != 0 && g.input().left) {
            g.clearInput();
            g.sound.playSystemSe(g, systemSeName(g, t.quickLoadHover == 1 ? SystemSe::Ok : SystemSe::Cancel));
            t.quickLoadA2 = 0;
            t.quickLoadB = g.now();
            t.quickLoadStep = 3;
        }
        if (g.input().right) {
            g.clearInput();
            g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
            t.quickLoadA2 = 0;
            t.quickLoadHover = 2;
            t.quickLoadB = g.now();
            t.quickLoadStep = 3;
        }
        break;
    }
    case 3: {
        // The pressed button's 750 ms sine flash (FLDCW with truncation, se 1002b6eb..1002b70b).
        const uint32_t start = stampTime(g, t0, "the quick-load dialog's flash (sp I+0x2748, se I+0x25c8)");
        const int32_t p = std::min(static_cast<int32_t>((g.now() - start) * 180u) / 750, 180);
        t.quickLoadA2 = truncInt(std::sin(static_cast<double>(p) * kPi / 180.0) * 255.0);
        if (p < 180 && !skipInput(g)) return;
        g.clearInput();
        t.quickLoadB = g.now();
        t.quickLoadStep = t.quickLoadHover == 1 ? 5 : 4;
        break;
    }
    case 4:  // NO: the dialog out over 500 ms, then back
        t.quickLoadA = 255 - rampU(g, t0, 500);
        if (t.quickLoadA >= 1 && !skipInput(g)) return;
        g.clearInput();
        close();
        break;
    case 5:  // YES: the box (without buttons, drawn this frame) fades out over the load
        g.clearInput();
        t.quickLoadA = 0;
        t.quickLoadHover = 0;
        g.setTransitionType(0);
        g.beginTransition(500);
        t.quickLoadStep = 6;
        break;
    case 6:
        g.clearInput();
        quickLoad(g);  // sp FUN_1002b7f0, se FUN_1002bbd0
        t.quickLoadStep = 7;
        break;
    case 7:
        if (skipInput(g)) {
            g.endTransition();
            g.clearInput();
        }
        if (g.transitionDone()) t.quickLoadStep = 8;
        break;
    case 8:
        g.clearInput();
        close();
        break;
    case 10:
        if (glide(g, t0, m.glideTargetX, m.glideTargetY, m.glideStartX, m.glideStartY)) {
            t.quickLoadStep = g.boot.quickLoadGlideReturn;
        }
        break;
    default:
        break;
    }
}

// =====================================================================================================================
// The quit dialog (OnExit; Hiver UpdateFrame 1000c1d0..1000c878, sp 1000b820.., se 1000bad0.., sa 1000bd00..).
// =====================================================================================================================

void quitInit(Game& g) {
    // Initialize 0x1000bff5..0x1000c145: the rectangles, the button bytes, the frame (centred, hidden) and the buttons.
    QuitDialog& q = g.boot.quit;
    const Names& n = names(g);
    q = QuitDialog{};
    q.rects = {{{0x20f, 0x17b, 0x256, 0x19d}, {0x2aa, 0x17b, 0x2f1, 0x19d}}};
    createLayer(q.frame, 0x20, 0x20);
    loadImageLayer(g, q.frame, picture(g, n.quitFrame));
    createLayer(q.buttons, 0x20, 0x20);
    loadImageLayer(g, q.buttons, picture(g, n.quitButtons));
    q.frame.x = (0x500 - q.frame.width) / 2;  // SetPosition (vtbl+0x24)
    q.frame.y = (0x2d0 - q.frame.height) / 2;
    setLayerVisible(q.frame, false);
}

void quitLogic(Game& g) {
    QuitDialog& q = g.boot.quit;
    MiscState& m = g.misc;  // the glide's target and start (Hiver I+0x25f0..0x25fc)
    const bool h = isHiver(g);
    // Hiver 1000c1de..1000c1fc: in the search, its cursor hidden if it is up (I+0x17a2).
    if (h && g.state() == stateFor(g.volume(), StateKind::Search) && m.search.cursorShown == 1) {
        m.search.cursorShown = 0;
        g.setMouseCursor(0);
    }
    switch (q.sub) {
    case 0:
        // 1000c218: with config + 0xce the cursor glides to the first button.
        if (g.configByte(0xce) != 0) {
            m.glideTargetX = q.rects[0].left + ((q.rects[0].right - q.rects[0].left) >> 1);
            m.glideTargetY = q.rects[0].top + ((q.rects[0].bottom - q.rects[0].top) >> 1);
            m.glideStartX = g.input().x;
            m.glideStartY = g.input().y;
            q.glideTime = g.now();
            q.sub = 3;
        } else {
            q.sub = 1;
        }
        break;
    case 1: {
        // 1000c29b: the button under the cursor (the buttons shown); L on one, or R.
        q.chosen = q.previous;
        for (int i = 0; i < 2; ++i) {
            if (!inRect(q.rects[static_cast<size_t>(i)], g.input().x, g.input().y)) {
                q.chosen = 0;
                continue;
            }
            q.chosen = static_cast<uint8_t>(i + 1);
            if (q.buttons.exists) setLayerVisible(q.buttons, true);
            break;
        }
        if (g.input().left && q.chosen != 0) {
            g.clearInput();
            if (q.chosen == 1) {
                g.writeConfig();  // FUN_10008890 (1000c34d)
                g.sound.playSystemSe(g, systemSeName(g, SystemSe::Ok));
            } else {
                g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
            }
            q.sub = 2;
            q.alpha = 1;
            q.start = g.now();
        }
        if (g.input().right) {
            g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel));
            q.chosen = 2;
            q.sub = 2;
            q.alpha = 1;
            q.start = g.now();
            g.clearInput();
        }
        break;
    }
    case 2: {
        // 1000c576: the frame drawn here too (1000c58c), the 750 ms sine of the pressed button, then quit or close.
        drawLayer(g, q.frame);
        const int32_t p = std::min(static_cast<int32_t>((g.now() - q.start) * 0xb4u) / 750, 180);
        q.alpha = truncInt(std::sin(static_cast<double>(p) * kPi / 180.0) * 255.0);  // FISTP, truncating (1000c5f3)
        // Hiver does not end it on config + 0xd0 (1000c618..1000c62a); sp 1000bc6c, se 1000bf1c, sa 1000c14c do.
        const bool skip = g.input().left || g.input().ctrl || (!h && g.configByte(0xd0) != 0);
        if (p < 180 && !skip) break;
        g.clearInput();
        if (q.chosen == 1) {
            g.quit();  // the run flag 0 (1000c63d)
            break;
        }
        q.sub = 0;
        g.setExitRequested(false);
        q.chosen = 0;
        // Hiver 1000c665..1000c6a0: in the search, its cursor shown again if it is hidden.
        if (h && g.state() == stateFor(g.volume(), StateKind::Search) && m.search.cursorShown == 0) {
            m.search.cursorShown = 1;
            g.setMouseCursor(0x66);
            g.moveMouseCursor(g.input().x + 1, g.input().y + 1);
        }
        break;
    }
    case 3:
        // The glide (1000c6a5..): 200 ms, then sub 1.
        if (glide(g, q.glideTime, m.glideTargetX, m.glideTargetY, m.glideStartX, m.glideStartY)) q.sub = 1;
        break;
    default:
        break;
    }
    setLayerVisible(q.frame, true);  // 1000c761
}

void quitDraw(Game& g) {
    // 1000c7b3..1000c878: the frame, then the button by the sub-state and the choice.
    QuitDialog& q = g.boot.quit;
    drawLayer(g, q.frame);
    if (q.sub == 1) {
        if (q.chosen == 1) drawLayerXYWHAlpha(g, q.buttons, 0x208, 0x174, 0x55, 0x30, 0, 0, 0x55, 0x30, 0xff);
        else if (q.chosen == 2) drawLayerXYWHAlpha(g, q.buttons, 0x2a3, 0x174, 0x55, 0x30, 0x55, 0, 0x55, 0x30, 0xff);
    } else if (q.sub == 2) {
        if (q.chosen == 1) drawLayerXYWHAlpha(g, q.buttons, 0x208, 0x174, 0x55, 0x30, 0, 0x30, 0x55, 0x30, q.alpha);
        else if (q.chosen == 2) {
            drawLayerXYWHAlpha(g, q.buttons, 0x2a3, 0x174, 0x74, 0x2c, 0x55, 0x30, 0x74, 0x2c, q.alpha);
        }
    }
}

}  // namespace

void applyBootWindowMode(Game& game) { applyWindowMode(game); }

// =====================================================================================================================
// The title restore (screens.hpp). Hiver Menu FUN_10007250, ExtrasMenu FUN_10038f40, View FUN_10036a00, EndingView
// FUN_10037c50 + FUN_10037f70; sp FUN_10007070 / FUN_100302e0 / FUN_10031880; se FUN_100070b0 / FUN_10033bc0 /
// FUN_10036de0 / FUN_10032830 + FUN_10032c70; sa FUN_100070e0 / FUN_100340a0 / FUN_10036040 / FUN_10032bb0 +
// FUN_10033180.
// =====================================================================================================================

void returnToTitle(Game& game, TitleReturn from) {
    Game& g = game;
    const Names& n = names(g);
    // Printemps has no ending-view restore of its own: its ending list's RETURN TITLE (FUN_1002ef80 sub 6) calls the
    // views' copy, FUN_10031880 (CALL at 1002f00b), so EndingView there is View.
    if (from == TitleReturn::EndingView && isPrintemps(g)) from = TitleReturn::View;
    // View and EndingView clear the input first (10036a05..10036a23, 10037c54..10037c72; sp 10031885..).
    if (from == TitleReturn::View || from == TitleReturn::EndingView) g.clearInput();
    // The intro's slots again by the variant (10007257..100074b4), then their alphas (100074d1..100074fb): slots 0..3
    // with the logo variant, else 0..7 (sp 0..6, se 0..5).
    const bool logoVariant = titleVariant(g) != 0;
    loadIntroSlots(g, logoVariant);
    const size_t top = logoVariant ? 3 : n.returnTop;
    for (size_t i = 0; i <= top; ++i) g.overlays[i].alpha = 255;
    // SetVisible(1) on every layer of slots 0..9 (10007501..10007520).
    for (size_t i = 0; i < 10; ++i) {
        if (g.overlayHeld(i, 0x3c, "SetVisible's read of [p + 0x3c]")) g.overlays[i].visible = true;
    }
    // sp / se / sa: the extras' and views' restores stop and free the system SE (se 10033f89..10033f9d); Hiver's
    // do not.
    if (from != TitleReturn::Menu && !isHiver(g)) g.sound.stopSystemSe(g);
    g.setTransitionType(0);
    g.beginTransition(isPrintemps(g) ? 1000 : 1500);  // 0x5dc; sp 0x3e8 (100074c3)
    if (from == TitleReturn::EndingView) {
        // FUN_10037f70: slots 10..13 cleared; view flag 1, I+0x27b8 and I+0x1b0 = 1 (10037fa7..10037fb3).
        for (size_t i : {10, 11, 12, 13}) g.clearOverlay(i);
        g.viewFlag1 = 1;
        g.interp().openedInGame = 1;
        g.interp().replay = 1;
        g.setState(states::Title);
        return;
    }
    g.clearOverlay(10);  // 10007534..10007583
    if (from != TitleReturn::Menu) g.clearOverlay(11);  // 10039228..100392cb
    g.viewFlag1 = 1;     // 10007592
    g.setState(states::Title);
}

void registerScreenBoot(Registry& r, Volume v) {
    const bool h = v == Volume::Hiver;
    // State 0 and the second sequences: plain deletes (no dtor), Hiver 1000b9ab / 1000b9cc / 1000b9ed.
    r.object(states::Logos, ScreenObject{[](const Game& g) { return g.boot.logos.exists; }, createLogos,
                                         [](Game& g) { g.boot.logos = BootLogos{}; }});
    r.state(states::Logos, logosFrame);
    if (h) {
        r.object(stateFor(v, StateKind::SecondBoot),
                 ScreenObject{[](const Game& g) { return g.boot.ge.exists; },
                              [](Game& g) { createSequence(g, g.boot.ge); },
                              [](Game& g) { g.boot.ge = BootSequence{}; }});
        r.state(stateFor(v, StateKind::SecondBoot), geFrame);
        r.object(stateFor(v, StateKind::SecondBootGf),
                 ScreenObject{[](const Game& g) { return g.boot.gf.exists; },
                              [](Game& g) { createSequence(g, g.boot.gf); },
                              [](Game& g) { g.boot.gf = BootSequence{}; }});
        r.state(stateFor(v, StateKind::SecondBootGf), gfFrame);
    } else {
        r.object(stateFor(v, StateKind::SecondBoot),
                 ScreenObject{[](const Game& g) { return g.boot.second.exists; }, createSecond,
                              [](Game& g) { g.boot.second = BootLogos{}; }});
        r.state(stateFor(v, StateKind::SecondBoot), secondFrame);
    }
    // The title: its draw after the overlays while its object exists.
    r.object(states::Title,
             ScreenObject{[](const Game& g) { return g.boot.title.exists; }, createTitle, destroyTitle});
    r.state(states::Title, titleFrame);
    r.screen(titleDraw);
    // The exit menu.
    r.object(states::ExitMenu,
             ScreenObject{[](const Game& g) { return g.boot.exitMenu.exists; }, createExitMenu, destroyExitMenu});
    r.state(states::ExitMenu, exitMenuFrame);
    // The quick load.
    switch (v) {
    case Volume::Hiver: r.state(states::QuickLoad, quickLoadHiver); break;
    case Volume::Automne: r.state(states::QuickLoad, quickLoadAutomne); break;
    default: r.state(states::QuickLoad, quickLoadDialog); break;
    }
    // The quit dialog: Initialize's share, the logic and draw while the exit is requested, and the frame hidden on the
    // frames without a request (1000c774..1000c782, before the per-frame draw).
    r.init(quitInit);
    r.quitDialog(quitLogic, quitDraw);
    r.draw([](Game& g) {
        if (!g.exitRequested()) setLayerVisible(g.boot.quit.frame, false);
    });
}

}  // namespace nyan::ig
