// Script.dll's config screen (step 6; the config agent's file): state 0xc. Private notes
// innocentgrey-trace/screen-config.md; the shared interfaces in step6-interfaces.md.
//
// One screen object (screen_config.hpp) with a sub-state: 0/1 the opening fade, 2 the main page (14 toggle boxes in
// seven pairs, six sliders, the voice page, SETUP DEFAULT and EXIT buttons), 5 the EXIT flash,
// 3 the closing fade in game, 4 the way out; 10..15 the voice page (a volume slider and a test button per character,
// SETUP DEFAULT, EXIT). Every change goes into the config block at once; the screen never writes save/config.dat.
// Addresses are Hiver's first (sh), then Printemps (sp), Ete (se) and Automne (sa) where they differ.

#include <cmath>
#include <string>

#include "nyan/ig/game.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {

namespace {

// The per-game addresses the screen reads from the player's Script.dll: the pictures (UTF-16 names) and the voice
// sample tables (char* per row, row k at table + 4k).
struct Names {
    uint32_t base;    // the main page's background: sh 0x1006e8b0, sp 0x100637a0, se 0x100678b0, sa 0x10068824
    uint32_t page;    // the parts picture (marks, fills, buttons): sh 0x1006e8e0, sp 0x100637d0, se 0x100678e0, sa 0x10068854
    uint32_t voice;   // the 9-row (sh) / 10-row voice page: sh 0x1006e9b0, sp 0x10063840, se 0x10067950, sa 0x100688c4
    uint32_t voice2;  // sh only: the 11-row voice page, 0x1006e980
    uint32_t label;   // sp only: the voice page's name label, 0x1006386c
    uint32_t samples, altSamples;  // the test samples, and the ones after ending 1 (sp has none)
    uint32_t etc, altEtc;          // sh only: the three ETC samples (+4 * the random pick)
    uint32_t row9, row9Alt;        // sp only: row 9's pair, picked by op 36's table[0]
};

Names names(Volume v) {
    switch (v) {
    case Volume::Printemps:
        return {0x100637a0, 0x100637d0, 0x10063840, 0, 0x1006386c, 0x1006e124, 0, 0, 0, 0x1006e148, 0x1006e150};
    case Volume::Ete: return {0x100678b0, 0x100678e0, 0x10067950, 0, 0, 0x1007215c, 0x10072184, 0, 0, 0, 0};
    case Volume::Automne: return {0x10068824, 0x10068854, 0x100688c4, 0, 0, 0x10073224, 0x1007324c, 0, 0, 0, 0};
    case Volume::Hiver: break;
    }
    return {0x1006e8b0, 0x1006e8e0, 0x1006e9b0, 0x1006e980, 0, 0x10079340, 0x10079378, 0x10079370, 0x100793a8, 0, 0};
}

// The char* at `va` in Script.dll, and the string it points to ("" for none).
// The entry as the run has left it (globals.hpp liveTableString).
std::string namePointer(const Game& g, uint32_t va) { return liveTableString(g, va, "the config screen's name draw"); }

constexpr uint8_t kSlotBase = 10, kSlotVoice = 11;  // the overlay slots of the two pages' backgrounds
constexpr size_t kTable0 = 0x10aa8;  // op 36's system table[0] (sh 0x1008ba60, sp 0x10080800, se 0x10084860, sa
                                     // 0x100858e0): Hiver's two extra rows, Printemps' name label and row-9 sample

bool hiver(const Game& g) { return g.volume() == Volume::Hiver; }

// PtInRect (sh import at 0x1006b16c).
bool inRect(const ConfigRect& r, int x, int y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

ConfigRect rect(int32_t l, int32_t t, int32_t r, int32_t b) { return {l, t, r, b}; }

// The fades' progress: (timeGetTime() - start) * k, 32-bit, then a signed division (sh 1000618a..100061aa: IMUL by
// 0xff, the 0x57619f1 magic for 1500; 0x10624dd3 SAR 6 for 1000, SAR 5 for 500 with k = 0xb4).
int32_t progressOf(const Game& g, uint32_t start, uint32_t k, int32_t ms) {
    return static_cast<int32_t>((g.now() - start) * k) / ms;
}

// The EXIT flash (sh 100075b0..10007627, sub 0xf 10008640..100086b7): p = elapsed * 180 / 500 capped at 180, then
// FILD p, FMUL pi (sh 0x1006e268, sp 0x10063290), FDIV 180.0 (0x10070bf0), the CRT sin, FMUL 255.0 (0x10070bf8; sp
// 0x100654a8, se 0x10069568, sa 0x1006a578) and FISTP with the rounding control set to chop (OR 0xc00): truncated.
// A half sine, 0 -> 255 at 250 ms -> 0. Returns p (the caller's end test) and stores the alpha.
int32_t flashStep(Game& g, ConfigScreen& c) {
    int32_t p = progressOf(g, c.start, 0xb4, 500);
    if (p >= 0xb4) p = 0xb4;
    constexpr double kPi = 3.141592653589793;  // the double at sh 0x1006e268
    const double a = std::sin(static_cast<double>(p) * kPi / 180.0) * 255.0;
    c.flash = static_cast<int32_t>(static_cast<int64_t>(a));  // FISTP qword (chop), the low dword kept
    return p;
}

// The end test of every fade and flash: done, or L, or Ctrl, or config + 0xd0 ("visual effects: off").
bool cut(Game& g, bool done) { return done || g.input().left || g.input().ctrl || g.configByte(0xd0) != 0; }

// A slider's value from the cursor (sh 10006e66..10006e9a): ((x - left) / 11) * 10 (IMUL 0x2e8ba2e9, SAR 1: a signed
// division), then held to 0..100 (dead for an x inside the 0x78-wide rect: 0..119 gives 0..100).
int32_t sliderValue(int32_t x, int32_t left) {
    const int32_t v = static_cast<int32_t>(static_cast<uint32_t>((x - left) / 11) * 10u);
    return v < 0 ? 0 : v > 100 ? 100 : v;
}

// A slider's fill width (sh drawMain 10005e50..10005e72: magic 0x66666667 SAR 2, a signed division): (v / 10 + 1) * 11
// pixels from the rect's left, 11..121 for 0..100 (the strip's first 11 pixels are transparent).
int32_t fillWidth(int32_t v) { return static_cast<int32_t>(static_cast<uint32_t>(v / 10 + 1) * 11u); }

// An overlay slot loaded as sub 0 / sub 10 do it (sh 10006068..10006113, 100079a9..10007a85): the slot cleared
// (FUN_1000bcc0), CreateLayer(32 x 32) by the buffering mode, LoadImageLayer, then the slot's w / sw = the layer's
// width (vtbl+0x34) and h / sh = its height (vtbl+0x38). x, y, sx, sy and the alpha are not written: zero after the
// clear, kept when the slot had no layer.
void loadSlot(Game& g, size_t slot, const std::string& path) {
    g.clearOverlay(slot);
    Layer layer;
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, path);
    Overlay& o = g.overlays[slot];
    o.present = true;
    o.visible = true;  // a new layer is visible
    o.image = path;
    o.fill = 0;
    o.missing = !layer.loaded;
    o.width = layer.width;
    o.height = layer.height;
    o.dstW = o.srcW = layer.width;
    o.dstH = o.srcH = layer.height;
}

// A screen layer made as every creation site does it (sh 1000611b..1000615c): CreateLayer(32 x 32), LoadImageLayer.
void loadLayer(Game& g, Layer& layer, const std::string& path) {
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, path);
}

// DestroyLayer when the pointer is set, then the pointer zeroed (sh 10007a91..10007aa5, 100085fb..1000862b).
void destroyLayer(Layer& layer) {
    if (layer.exists) layer.reset();
}

// The voice page's row volume: row k is config + 0x14 + 4k (= 0x18 + 4 (k - 1)), indexed with no bound as the DLL
// does (sh MOVSX sel, [sel * 4 + 0x1007afcc]).
size_t rowOffset(int32_t k) { return static_cast<size_t>(0x14 + 4 * static_cast<int64_t>(k)); }

// --- The screen object (sh ctor FUN_10005680, dtor FUN_1000ab80; sp FUN_100055d0 / FUN_1000a320, se FUN_100055a0 /
// FUN_1000a610, sa FUN_100055d0 / FUN_1000a7f0) ---

void create(Game& g) {
    ConfigScreen& c = g.configScreen;
    // operator new (sh 1000b618: 0x8c0; the others 0x8b8), then the ctor (sh 10005689..10005a75): sub 0, the three
    // layers null, +0x2c = +0x30 = 0, +1 = 0, the rects and sources of controls 5..23 and sliders 1..6, the hovers 0,
    // +0x3c = 0. +0x34, +0x38, +0x40, +0x44, the row count and the voice page's rects are not set (their sub-states
    // write them before any read).
    c = ConfigScreen{};
    // Controls 5..23 (sh 1000569f..10005a2a), identical in the four games; source (0, 0x28) is the check mark.
    const ConfigPoint mark{0, 0x28};
    c.controls[5] = rect(0x2f6, 0x12e, 0x30a, 0x142);   // the voice plays on into the next line (config + 0xcd = 0)
    c.controls[6] = rect(0x35f, 0x12e, 0x373, 0x142);   // ... or stops at it (1)
    c.controls[7] = rect(0x24b, 0xd4, 0x25f, 0xe8);     // skip read lines only (config + 3 = 0)
    c.controls[8] = rect(0x35f, 0xd4, 0x373, 0xe8);     // ... or all (1)
    c.controls[9] = rect(0x2f6, 0x165, 0x30a, 0x179);   // fades and effects run (config + 0xd0 = 0)
    c.controls[10] = rect(0x35f, 0x165, 0x373, 0x179);  // ... or end at once (1)
    // 11 and 12: empty rects, source (0, 0) (their hover is forced to 0).
    c.controls[13] = rect(0x24b, 0x1a4, 0x25f, 0x1b8);  // windowed (config + 0 = 0)
    c.controls[14] = rect(0x35f, 0x1a4, 0x373, 0x1b8);  // ... or full screen (1)
    c.controls[15] = rect(0x2f6, 0x1d9, 0x30a, 0x1ed);  // full screen keeps the aspect (config + 0xcc = 0)
    c.controls[16] = rect(0x35f, 0x1d9, 0x373, 0x1ed);  // ... or stretches (1)
    c.controls[17] = rect(0x2f6, 0x232, 0x30a, 0x246);  // the cursor is left alone (config + 0xce = 0)
    c.controls[18] = rect(0x35f, 0x232, 0x373, 0x246);  // ... or moved onto the first option (1)
    c.controls[19] = rect(0x2f6, 0x259, 0x30a, 0x26d);  // movies play (config + 0xcf = 0)
    c.controls[20] = rect(0x35f, 0x259, 0x373, 0x26d);  // ... or are skipped (1)
    c.controls[21] = rect(0x330, 0x105, 0x3cc, 0x119);  // the voice page
    c.controls[22] = rect(0x45b, 0x289, 0x4d9, 0x2ac);  // SETUP DEFAULT
    c.controls[23] = rect(0x41c, 0x289, 0x442, 0x2ac);  // EXIT
    for (int i = 5; i <= 20; ++i) c.sources[static_cast<size_t>(i)] = (i == 11 || i == 12) ? ConfigPoint{} : mark;
    c.sources[21] = {0, 0x3c};
    c.sources[22] = {0, 0x96};
    c.sources[23] = {0, 0x50};
    // Sliders 1..6 (sh 10005a2a..10005a4a): BGM, SE, message speed, auto speed, window transparency, voice.
    c.sliders[1] = rect(0x240, 0x70, 0x2b8, 0x84);
    c.sliders[2] = rect(0x354, 0x70, 0x3cc, 0x84);
    c.sliders[3] = rect(0x240, 0xab, 0x2b8, 0xbf);
    c.sliders[4] = rect(0x354, 0xab, 0x3cc, 0xbf);
    c.sliders[5] = rect(0x2e7, 0x1fd, 0x35f, 0x211);
    c.sliders[6] = rect(0x240, 0x105, 0x2b8, 0x119);
    // Hiver only (sh 10005a78..10005acc; the older games do not stash): entered with S+0x419 = 0x25 (search)
    // and then 7 (choice), two separate tests, skip and auto are stashed in I+0x27bb / I+0x27bc and turned off. The
    // test is on S+0x419 alone, whoever opened the screen.
    if (hiver(g)) {
        Interpreter& in = g.interp();
        for (uint8_t from : {uint8_t{0x25}, uint8_t{7}}) {
            if (g.returnState() != from) continue;
            in.stashedSkip = in.skip;
            in.stashedAuto = in.autoMode;
            in.skip = in.autoMode = 0;
        }
    }
    c.exists = true;  // the pointer stored after the ctor (sh 1000b634)
}

void destroy(Game& g) {
    // sh FUN_1000ab80: DestroyLayer of +0x8b4, +0x8b8, +0x8bc when set, then delete. Overlay slots 10 and 11 stay.
    ConfigScreen& c = g.configScreen;
    destroyLayer(c.page);
    destroyLayer(c.voice);
    destroyLayer(c.label);
    c = ConfigScreen{};
}

// --- Main page ---

// Sub 0 (sh FUN_10006060, the same in all four): slot 10 = the background (its alpha not written), L1 = the parts,
// +0x38 = now, +0 = 1.
void openPage(Game& g) {
    ConfigScreen& c = g.configScreen;
    const Names n = names(g.volume());
    loadSlot(g, kSlotBase, g.dllWideString(n.base));
    loadLayer(g, c.page, g.dllWideString(n.page));
    c.start = g.now();
    c.sub = 1;
}

// Sub 1, the opening fade, 1500 ms (sh FUN_10006180, the same in all four).
void fadeIn(Game& g) {
    ConfigScreen& c = g.configScreen;
    const int32_t p = progressOf(g, c.start, 0xff, 0x5dc);
    c.progress = p;
    g.overlays[kSlotBase].alpha = p;  // S+0x145c (sp S+0x1408, se S+0x1414, sa S+0x145c)
    c.alpha = p;
    if (!cut(g, p >= 0xff)) return;
    g.clearInput();
    c.progress = c.alpha = 0xff;
    g.overlays[kSlotBase].alpha = 0xff;
    // Opened from the title (I+0x27b8 == 0; sp +0x2914, se +0x2794, sa +0x27b4): every layer of slots 0..9 (the
    // title's) hidden, vtbl+0x3c(0) (sh 1000621c..1000623a). The title return shows them again.
    if (g.interp().openedInGame == 0) {
        for (size_t i = 0; i < 10; ++i) {
            if (g.overlayHeld(i, 0x3c, "SetVisible's read of [p + 0x3c]")) g.overlays[i].visible = false;
        }
    }
    c.start = g.now();
    c.sub = 2;
}

// The volume a BGM slider value gives (sh 10006ea9..10006ecc, 10006c7d..10006ca6): Ete, Automne and Hiver scale it by
// the script's BGM percentage I+0x1bc; Printemps writes it as is (sp 10006d46..10006d5f, 10006b53).
int32_t bgmVolume(Game& g, int32_t v) {
    return g.volume() == Volume::Printemps ? v : volumePercent(g.sound.bgmPercent, v);
}

// BGM +0x10 = volume and SetVolume, when the BGM object exists (the screen tests it first).
void setBgm(Game& g, int32_t volume) {
    if (g.sound.bgm().exists) g.sound.setBgmVolume(g, volume);
}

void playSe(Game& g, SystemSe which) { g.sound.playSystemSe(g, systemSeName(g, which)); }

// The window mode pair's click (sh 100067bb..100067ef): only a change of the stored value asks Himorogi, and then for
// the opposite of the window's actual mode. The request lands after the next frame (Game::updateFrameBuffer), whose
// drawMain still writes the old mode into config + 0: the mark shows the old box for that one frame.
void windowClick(Game& g, int32_t i) {
    const uint8_t mode = g.configByte(0);
    if (mode == 0) {
        if (i != 14) return;
        g.setConfigByte(0, 1);
    } else if (mode == 1) {
        if (i != 13) return;
        g.setConfigByte(0, 0);
    } else {
        return;
    }
    g.setWindowMode(g.windowMode() == 0 ? 1 : 0);  // SetWindowMode(GetWindowMode() == 0): NEG, SBB, INC
}

// Sub 2, the main page (sh FUN_10006250; sp FUN_10006140, se FUN_10006110, sa FUN_10006140), in the DLL's order.
void mainPage(Game& g) {
    ConfigScreen& c = g.configScreen;
    SoundState& s = g.sound;
    const Input& in = g.input();
    // 1. The "previous" copies (both always 0).
    c.hover = c.hoverPrev;
    c.slider = c.sliderPrev;
    // 2. The hit tests (sh 10006264..100062c9): controls 5..23, then sliders 1..6, the first hit taken.
    c.hover = 0;
    for (int32_t i = 5; i <= 23; ++i) {
        if (inRect(c.controls[static_cast<size_t>(i)], in.x, in.y)) {
            c.hover = i;
            break;
        }
    }
    c.slider = 0;
    for (int32_t k = 1; k <= 6; ++k) {
        if (inRect(c.sliders[static_cast<size_t>(k)], in.x, in.y)) {
            c.slider = k;
            break;
        }
    }
    // 3. Hovers 1, 2, 3, 4, 11, 12 forced to 0 (100062cc..100062f9; only the empty 11 and 12 can occur).
    for (int32_t pair : {1, 3, 11}) {
        if (c.hover == pair || c.hover == pair + 1) c.hover = 0;
    }
    // 4. A new hover (+4 != +8): the box of a pair's current value cannot be hovered (100062fc..10006398), each test
    // on the byte as stored (MOVZX); then the highlight is drawn now, after the frame's draw list, with L1's stored
    // alpha (DrawLayerXYWH: drawMain's +0x2c).
    if (c.hover != c.hoverPrev) {
        const std::pair<size_t, int32_t> pairs[] = {{0xcd, 4}, {3, 6}, {0xd0, 8}, {0, 0xc}, {0xcc, 0xe}, {0xce, 0x10},
                                                    {0xcf, 0x12}};
        for (const auto& [offset, base] : pairs) {
            if (c.hover - 1 == static_cast<int32_t>(g.configByte(offset)) + base) c.hover = 0;
        }
        if (c.hover != 0) {
            const ConfigRect& r = c.controls[static_cast<size_t>(c.hover)];
            const int32_t w = r.right - r.left, h = r.bottom - r.top;
            if (c.hover < 0x15) {
                // A toggle box: the filled box (0x14, 0x28) (100063f8..1000642e).
                drawLayerXYWH(g, c.page, r.left, r.top, w, h, 0x14, 0x28, w, h);
            } else {
                // A button: its own source (100063a3..100063eb).
                const ConfigPoint& src = c.sources[static_cast<size_t>(c.hover)];
                drawLayerXYWH(g, c.page, r.left, r.top, w, h, src.x, src.y, w, h);
            }
        }
    }
    // 5. A press outside the sliders is taken as a click (10006437..10006468); a press on a slider is not cleared, so
    // it drags while held, and a drag that leaves the slider becomes a click on whatever lies under the cursor.
    if (c.slider == 0 && in.left) {
        g.clearInput();
        c.clicked = 1;
    }
    // 6. The click, by the hovered control (1000646c..10006ddf), each pair tested in turn.
    if (c.clicked) {
        const int32_t i = c.hover;
        if (i == 5 || i == 6) {
            playSe(g, SystemSe::Check);  // 100064fb (sp 100063e9.., se 100063bc.., sa 100063ec..)
            g.setConfigByte(0xcd, static_cast<uint8_t>(i - 5));
        }
        if (i == 7 || i == 8) {
            playSe(g, SystemSe::Check);  // 100065cf
            g.setConfigByte(3, static_cast<uint8_t>(i - 7));
        }
        if (i == 9 || i == 10) {
            playSe(g, SystemSe::Check);  // 100066a3
            g.setConfigByte(0xd0, static_cast<uint8_t>(i - 9));
        }
        if (i == 13 || i == 14) {
            playSe(g, SystemSe::Check);  // 10006777
            windowClick(g, i);
        }
        if (i == 15 || i == 16) {
            playSe(g, SystemSe::Check);  // 1000687e
            g.setConfigByte(0xcc, static_cast<uint8_t>(i - 15));
            g.setEnlargeMode(g.configByte(0xcc) == 0 ? 1 : 3);  // 100068c2..100068d6
        }
        if (i == 17 || i == 18) {
            playSe(g, SystemSe::Check);  // 10006965
            g.setConfigByte(0xce, static_cast<uint8_t>(i - 17));
        }
        if (i == 19 || i == 20) {
            playSe(g, SystemSe::Check);  // 10006a3b
            g.setConfigByte(0xcf, static_cast<uint8_t>(i - 19));
        }
        if (i == 0x15) {
            // The voice page (10006b0a..10006b4e): the voice is left alone.
            playSe(g, SystemSe::Ok);
            c.sub = 10;
        }
        if (i == 0x16) {
            // SETUP DEFAULT (10006bd1..10006cb4): the sound first, at the old SE volume, then its own store list (not
            // the defaults function's: +0, +0xcc and the voice rows stay; +0xce is written), then the BGM's volume.
            playSe(g, SystemSe::Default);
            g.setConfigByte(1, 0);
            g.setConfigByte(2, 0);
            g.setConfigDword(4, 50);
            g.setConfigDword(8, 50);
            g.setConfigDword(0xc, 30);
            g.setConfigDword(0x10, 50);
            g.setConfigDword(0x14, 50);
            g.setConfigDword(0xc8, 60);
            g.setConfigByte(0xce, 0);
            g.setConfigByte(0xcd, 1);
            g.setConfigByte(3, 0);
            g.setConfigByte(0xd0, 0);
            g.setConfigByte(0xd1, 0);
            g.setConfigByte(0xcf, 0);
            setBgm(g, bgmVolume(g, 30));
        }
        if (i == 0x17) {
            // EXIT (10006cc1..10006ddf): the voice stopped and freed (not on R), the OK sound, the flash.
            s.stopVoice(g);
            playSe(g, SystemSe::Ok);
            c.start = g.now();
            c.button = 0;
            c.flash = 0;
            c.sub = 5;
        }
    }
    // 7. Every frame (10006de3..10006e4d): a voice that has finished is freed.
    if (s.voiceObjectExists() && s.voiceFinished(g)) s.stopVoice(g);
    // 8. The sliders while L is held (10006e53..10007035): the value, and for the BGM slider the playing BGM's volume.
    const size_t dwords[7] = {0, 0xc, 0x10, 4, 8, 0xc8, 0x14};
    for (int32_t k = 1; k <= 6; ++k) {
        if (c.slider != k || !g.input().left) continue;
        const int32_t v = sliderValue(g.input().x, c.sliders[static_cast<size_t>(k)].left);
        g.setConfigDword(dwords[k], v);
        if (k == 1) setBgm(g, bgmVolume(g, v));
    }
    // 9.
    c.clicked = 0;
    // 10. R (10007038..10007138): the input cleared, the cancel sound, the EXIT flash.
    if (g.input().right) {
        g.clearInput();
        playSe(g, SystemSe::Cancel);
        c.hover = 0x17;
        c.button = 0;
        c.flash = 0;
        c.sub = 5;
        c.start = g.now();
    }
}

// Sub 3, the closing fade when opened in game, 1000 ms (sh FUN_10007150; sp FUN_10006fd0, se FUN_10007010, sa
// FUN_10007040).
void fadeOut(Game& g) {
    ConfigScreen& c = g.configScreen;
    // Hiver only (10007153..100071a9): while +0x34 is 0 (sub 5 zeroed it; so again on any frame whose p is still 0)
    // and opened in game, skip and auto come back from the stash when S+0x419 is 7, and again when it is 0x25.
    if (hiver(g) && c.progress == 0 && g.interp().openedInGame != 0) {
        Interpreter& in = g.interp();
        for (uint8_t from : {uint8_t{7}, uint8_t{0x25}}) {
            if (g.returnState() != from) continue;
            in.skip = in.stashedSkip;
            in.autoMode = in.stashedAuto;
        }
    }
    const int32_t p = progressOf(g, c.start, 0xff, 1000);
    c.progress = p;
    g.overlays[kSlotBase].alpha = 0xff - p;
    c.alpha = 0xff - p;
    if (!cut(g, p >= 0xff)) return;
    g.clearInput();
    c.progress = 0xff;
    c.alpha = 0;
    g.overlays[kSlotBase].alpha = 0;
    c.sub = 4;
}

// Sub 4, the way out (the frame fn's case 4, sh 10005b28..10005b4d): in game back to S+0x419 (the object is destroyed
// at this frame's exit pass; slot 10 stays at alpha 0); from the title, the title restore (sh FUN_10007250, sp
// FUN_10007070, se FUN_100070b0, sa FUN_100070e0).
void leave(Game& g) {
    if (g.interp().openedInGame != 0) {
        g.setState(g.returnState());
    } else {
        returnToTitle(g, TitleReturn::Menu);
    }
}

// Sub 5, the EXIT flash, 500 ms (sh FUN_100075b0; sp FUN_10007540, se FUN_100074b0, sa FUN_10007680).
void exitFlash(Game& g) {
    ConfigScreen& c = g.configScreen;
    const int32_t p = flashStep(g, c);
    if (!cut(g, p >= 0xb4)) return;
    g.clearInput();
    // Printemps, Ete and Automne free the system SE here, cutting the OK / cancel sound (sp 100075e1..1000762e, se
    // 10007599, sa 10007769); Hiver lets it play.
    if (!hiver(g)) g.sound.stopSystemSe(g);
    if (g.interp().openedInGame != 0) {
        if (hiver(g)) c.progress = 0;  // sh 1000767c (sub 3's stash test)
        c.start = g.now();
        c.sub = 3;
    } else {
        c.sub = 4;
    }
}

// Sub 6 (Hiver only, sh FUN_100076a0): wait for the system SE, then the flash. No code stores 6.
void waitSystemSe(Game& g) {
    SoundState& s = g.sound;
    if (!s.systemSeExists() || !s.systemSeFinished(g)) return;
    s.stopSystemSe(g);
    g.configScreen.sub = 5;
}

// --- Voice page ---

// Sub 10, the voice page (sh FUN_100079a0; sp FUN_10007820, se FUN_10007750, sa FUN_10007920).
void openVoicePage(Game& g) {
    ConfigScreen& c = g.configScreen;
    const Names n = names(g.volume());
    if (hiver(g)) {
        // 100079a9..10007a8b (+0x2e8 = 0 first, then the slot cleared): 9 rows before op 36 has set table[0], else 11
        // and the other picture; slot 11's alpha 0.
        const bool eleven = g.configByte(kTable0) != 0;
        c.rows = eleven ? 11 : 9;
        loadSlot(g, kSlotVoice, g.dllWideString(eleven ? n.voice2 : n.voice));
        g.overlays[kSlotVoice].alpha = 0;
    } else {
        // sp 10007828..100078da: slot 11's alpha not written.
        loadSlot(g, kSlotVoice, g.dllWideString(n.voice));
    }
    destroyLayer(c.voice);
    loadLayer(g, c.voice, g.dllWideString(n.page));
    if (g.volume() == Volume::Printemps) {
        destroyLayer(c.label);  // sp 1000793e..10007999
        loadLayer(g, c.label, g.dllWideString(n.label));
    }
    c.buttonPrev = c.button = 0;
    c.voiceSliderPrev = c.voiceSlider = 0;
    c.testPrev = c.test = 0;
    c.selected = 0;
    if (hiver(g)) {
        // 10007b07..10007b3a: timeGetTime, then the CRT rand, multiplied (32 bits) and taken unsigned modulo 3.
        const uint32_t now = g.now();
        c.etcSample = (g.rand() * now) % 3;
    }
    c.buttons[1] = rect(0x45b, 0x289, 0x4d9, 0x2ac);  // SETUP DEFAULT
    c.buttonSources[1] = {0, 0x96};
    c.buttons[2] = rect(0x41c, 0x289, 0x442, 0x2ac);  // EXIT
    c.buttonSources[2] = {0, 0x50};
    // The rows: Hiver row by row in two columns (10007ba0..10007c1c), the others column by column, five to a column
    // (sp 10007a21..10007a96): slider (col * 0x153 + 0x1dd, row * 99 + 0xa1, + 0x78, + 0x14), test button
    // (col * 0x153 + 0x1b5, row * 99 + 0x5a, + 0x1e, + 0x1d).
    const int32_t count = hiver(g) ? c.rows : 10;
    for (int32_t i = 0; i < count; ++i) {
        const int32_t col = hiver(g) ? i % 2 : i / 5, row = hiver(g) ? i / 2 : i % 5;
        const int32_t x = col * 0x153, y = row * 0x63;
        c.voiceSliders[static_cast<size_t>(i + 1)] = rect(x + 0x1dd, y + 0xa1, x + 0x255, y + 0xb5);
        c.tests[static_cast<size_t>(i + 1)] = rect(x + 0x1b5, y + 0x5a, x + 0x1d3, y + 0x77);
    }
    if (hiver(g)) {
        // 10007c24..10007c5c: row 11 (the ETC row of the 11-row picture) always moved to column 1, row 5.
        c.voiceSliders[11] = rect(0x330, 0x290, 0x3a8, 0x2a4);
        c.tests[11] = rect(0x308, 0x249, 0x326, 0x266);
    }
    c.clicked = 0;
    c.start = g.now();
    c.sub = 0xb;
}

// Sub 0xb, the voice page's fade in, 1000 ms (sh FUN_10007c80, the same in all four).
void voiceFadeIn(Game& g) {
    ConfigScreen& c = g.configScreen;
    const int32_t p = progressOf(g, c.start, 0xff, 1000);
    c.progress = p;
    g.overlays[kSlotVoice].alpha = p;
    c.alpha = 0xff - p;
    c.voiceAlpha = p;
    if (!cut(g, p >= 0xff)) return;
    g.clearInput();
    c.progress = 0xff;
    c.alpha = 0;
    c.voiceAlpha = 0xff;
    g.overlays[kSlotVoice].alpha = 0xff;
    c.start = g.now();
    c.sub = 0xc;
}

// Whether the row is Hiver's 9-row ETC row, which reads and writes config + 0x40 (row 11's) instead of row 9's.
bool etcRow9(Game& g, int32_t k) { return hiver(g) && g.configByte(kTable0) == 0 && k == 9; }

// The test sample of row k (sh 1000813b..10008207; sp 10007f3f..10007f68; se and sa the same as Hiver's 10 regular
// rows, se 10007e0f.., sa 10007ff7..10008010).
std::string sampleOf(Game& g, int32_t k) {
    const Names n = names(g.volume());
    const uint32_t row = n.samples + 4u * static_cast<uint32_t>(k);
    if (g.volume() == Volume::Printemps) {
        // Row 9's pair by op 36's table[0] (sp 10007f42..10007f56); no alternate samples.
        if (k == 9) return namePointer(g, g.configByte(kTable0) != 0 ? n.row9Alt : n.row9);
        return namePointer(g, row);
    }
    // After ending 1 (sh config + 0x14d, 0x1007b105; se / sa config + 0x14c) the other table.
    const bool alt = endingFlagByte(g, 1) != 0;
    if (hiver(g) && k == (g.configByte(kTable0) != 0 ? 11 : 9)) {
        // The ETC row: one of three, picked when the page opened (+0x40 read as a dword).
        return namePointer(g, (alt ? n.altEtc : n.etc) + 4u * g.configScreen.etcSample);
    }
    return namePointer(g, alt ? n.altSamples + 4u * static_cast<uint32_t>(k) : row);
}

// A row's volume for its sample: the row times the voice master (config + 0x14) / 100 (sh 10008229..1000824f; Hiver's
// 9-row ETC row reads config + 0x40, 100081cc..100081ed).
int32_t sampleVolume(Game& g, int32_t k) {
    const size_t at = etcRow9(g, k) ? 0x40 : rowOffset(k);
    return volumePercent(g.configDword(at), g.configDword(0x14));
}

// Sub 0xc, the voice page (sh FUN_10007d30; sp FUN_10007b70, se FUN_10007a40, sa FUN_10007c10), in the DLL's order.
void voicePage(Game& g) {
    ConfigScreen& c = g.configScreen;
    SoundState& s = g.sound;
    const Input& in = g.input();
    const int32_t rows = hiver(g) ? c.rows : 10;  // sh +0x2e8; the older games' loops run to 10
    // 1. (10007d30..10007d41)
    c.voiceSliderPrev = c.voiceSlider;
    c.testPrev = c.test;
    // 2. The hit tests (10007d44..10007df9): buttons 1..2, sliders 1..rows, test buttons 1..rows, each 0 on a miss.
    c.button = 0;
    for (int32_t j = 1; j <= 2; ++j) {
        if (inRect(c.buttons[static_cast<size_t>(j)], in.x, in.y)) {
            c.button = j;
            break;
        }
    }
    if (rows > 0) {
        c.voiceSlider = 0;
        c.test = 0;
    }
    for (int32_t k = 1; k <= rows; ++k) {
        if (inRect(c.voiceSliders[static_cast<size_t>(k)], in.x, in.y)) {
            c.voiceSlider = k;
            break;
        }
    }
    for (int32_t k = 1; k <= rows; ++k) {
        if (inRect(c.tests[static_cast<size_t>(k)], in.x, in.y)) {
            c.test = k;
            break;
        }
    }
    // 3. A hovered button drawn now, with L2's stored alpha (10007dfc..10007e5d).
    if (c.button != 0) {
        const ConfigRect& r = c.buttons[static_cast<size_t>(c.button)];
        const ConfigPoint& src = c.buttonSources[static_cast<size_t>(c.button)];
        const int32_t w = r.right - r.left, h = r.bottom - r.top;
        drawLayerXYWH(g, c.voice, r.left, r.top, w, h, src.x, src.y, w, h);
    }
    // 4. A press off the sliders is a click (10007e60..10007e91).
    if (c.voiceSlider == 0 && in.left) {
        g.clearInput();
        c.clicked = 1;
    }
    // 5. The click (10007e95..100082d6).
    if (c.clicked) {
        if (c.button == 1) {
            // SETUP DEFAULT (10007ea2..10007fd8): the default sound at the old SE volume, every row 50 (Hiver 11 dwords,
            // config + 0x18..+0x40; the others 10, + 0x18..+0x3c), then a held voice's volume from row[sel] as
            // indexed, with no row-9 / ETC special and sel 0 reading the master itself: Hiver and Automne times the
            // master / 100 (sh 10007fa4..10007fcd, sa 10007e60..10007e86), Printemps and Ete as is (sp 10007dc0..
            // 10007dce, se 10007c90..10007c9e).
            playSe(g, SystemSe::Default);
            const int32_t count = hiver(g) ? 11 : 10;
            for (int32_t k = 1; k <= count; ++k) g.setConfigDword(rowOffset(k), 50);
            if (s.voiceObjectExists()) {
                const int32_t row = g.configDword(rowOffset(c.selected));
                const bool scaled = hiver(g) || g.volume() == Volume::Automne;
                s.setVoiceVolume(g, scaled ? volumePercent(row, g.configDword(0x14)) : row);
            }
        }
        if (c.button == 2) {
            // EXIT (10007fe1..100080b6): the OK sound, the flash; the voice plays on until sub 0xd.
            playSe(g, SystemSe::Ok);
            c.start = g.now();
            c.buttonPrev = 0;
            c.flash = 0;
            c.sub = 0xf;
        }
        if (c.test != 0) {
            // A test button (100080b9..1000825d): sel = the row (a byte), the voice stopped and freed, the row's
            // sample played once at its volume.
            c.selected = static_cast<int8_t>(c.test);
            s.playVoice(g, sampleOf(g, c.selected), sampleVolume(g, c.selected));
        }
        // On a click frame only (10008266..100082d6): a sample that has finished is freed and sel = 0.
        if (s.voiceObjectExists() && s.voiceFinished(g)) {
            s.stopVoice(g);
            c.selected = 0;
        }
    }
    // 6. A slider while L is held (100082de..100083f4): the row's value, and the held sample's volume when it is that
    // row's. Hiver's 9-row ETC slider (rect 9) writes config + 0x40.
    const int32_t k = c.voiceSlider;
    if (k != 0 && g.input().left) {
        const size_t at = etcRow9(g, k) ? 0x40 : rowOffset(k);
        g.setConfigDword(at, sliderValue(g.input().x, c.voiceSliders[static_cast<size_t>(k)].left));
        if (s.voiceObjectExists() && c.selected == k) {
            s.setVoiceVolume(g, volumePercent(g.configDword(at), g.configDword(0x14)));
        }
    }
    // 7.
    c.clicked = 0;
    // 8. R (100083fa..100084f6): the cancel sound, the input cleared, the EXIT flash.
    if (g.input().right) {
        playSe(g, SystemSe::Cancel);
        g.clearInput();
        c.button = 2;
        c.buttonPrev = 0;
        c.start = g.now();
        c.flash = 0;
        c.sub = 0xf;
    }
}

// Sub 0xd, the voice page's fade out, 1000 ms (sh FUN_10008510, the same in all four).
void voiceFadeOut(Game& g) {
    ConfigScreen& c = g.configScreen;
    g.sound.stopVoice(g);  // every frame (10008512..1000853d): a sample or the scene's voice
    const int32_t p = progressOf(g, c.start, 0xff, 1000);
    c.progress = p;
    g.overlays[kSlotVoice].alpha = 0xff - p;
    c.alpha = p;
    c.voiceAlpha = 0xff - p;
    if (!cut(g, p >= 0xff)) return;
    g.clearInput();
    c.progress = 0xff;
    c.alpha = 0xff;
    c.voiceAlpha = 0;
    g.overlays[kSlotVoice].alpha = 0;
    c.sub = 0xe;
}

// Sub 0xe (sh FUN_100085f0): slot 11 cleared, L2 and the label destroyed, back to the main page (+0x38 kept).
void closeVoicePage(Game& g) {
    ConfigScreen& c = g.configScreen;
    g.clearOverlay(kSlotVoice);
    destroyLayer(c.voice);
    destroyLayer(c.label);
    c.sub = 2;
}

// Sub 0xf, the voice page's EXIT flash, 500 ms (sh FUN_10008640). No SE is freed in any game.
void voiceFlash(Game& g) {
    ConfigScreen& c = g.configScreen;
    const int32_t p = flashStep(g, c);
    if (!cut(g, p >= 0xb4)) return;
    g.clearInput();
    c.start = g.now();
    c.sub = 0xd;
}

// --- The draw (sh FUN_10005bf0; sp 10005ae0, se 10005ab0, sa 10005ae0), from the frame's screen switch ---

// A toggle pair's mark (sh drawMain 10005c30..10005d16): control base + value, its source, 0x14 x 0x14, alpha +0x2c.
// The value is the config byte as stored (MOVZX). Control i = base + value reads its position at object + 0x38 + 16i
// and its source at + 0x1c0 + 8i (10005c3c..10005c62). Past control 23 those are the object's other fields, and from
// i = 136 on past the 0x8c0-byte object (new at 1000b618) into whatever the heap holds there; only a hand-made
// config.dat (a byte above 1) gets there, which nothing in the games writes. Not modelled: nothing is drawn then.
void drawMark(Game& g, ConfigScreen& c, size_t offset, int32_t base) {
    const int32_t i = base + g.configByte(offset);
    if (i > 23) return;
    const ConfigRect& r = c.controls[static_cast<size_t>(i)];
    const ConfigPoint& src = c.sources[static_cast<size_t>(i)];
    drawLayerXYWHAlpha(g, c.page, r.left, r.top, 0x14, 0x14, src.x, src.y, 0x14, 0x14, c.alpha);
}

// The main page (sh FUN_10005c30): the seven marks, then the six sliders' fills (the hovered one from source row
// 0x14), all at +0x2c.
void drawMain(Game& g) {
    ConfigScreen& c = g.configScreen;
    drawMark(g, c, 0xcd, 5);
    drawMark(g, c, 3, 7);
    drawMark(g, c, 0xd0, 9);
    // 10005d18..10005d24: config + 0 = (GetWindowMode() == 1) every frame, before its mark.
    g.setConfigByte(0, g.windowMode() == 1 ? 1 : 0);
    drawMark(g, c, 0, 13);
    drawMark(g, c, 0xcc, 15);
    drawMark(g, c, 0xce, 17);
    drawMark(g, c, 0xcf, 19);
    const size_t dwords[7] = {0, 0xc, 0x10, 4, 8, 0xc8, 0x14};
    for (int32_t k = 1; k <= 6; ++k) {
        const ConfigRect& r = c.sliders[static_cast<size_t>(k)];
        const int32_t w = fillWidth(g.configDword(dwords[k]));
        drawLayerXYWHAlpha(g, c.page, r.left, r.top, w, 0x14, 0, c.slider == k ? 0x14 : 0, w, 0x14, c.alpha);
    }
}

// The main page's EXIT flash (sh FUN_10007700): control +4's lit half (source x + its width) at +0x3c.
void drawFlash(Game& g) {
    ConfigScreen& c = g.configScreen;
    if (c.hover < 0 || c.hover > 23) return;
    const ConfigRect& r = c.controls[static_cast<size_t>(c.hover)];
    const ConfigPoint& src = c.sources[static_cast<size_t>(c.hover)];
    const int32_t w = r.right - r.left, h = r.bottom - r.top;
    drawLayerXYWHAlpha(g, c.page, r.left, r.top, w, h, src.x + w, src.y, w, h, c.flash);
}

// The voice page's EXIT flash (sh FUN_10008710): button +0x14's lit half at +0x3c.
void drawFlashV(Game& g) {
    ConfigScreen& c = g.configScreen;
    if (c.button < 0 || c.button > 2) return;
    const ConfigRect& r = c.buttons[static_cast<size_t>(c.button)];
    const ConfigPoint& src = c.buttonSources[static_cast<size_t>(c.button)];
    const int32_t w = r.right - r.left, h = r.bottom - r.top;
    drawLayerXYWHAlpha(g, c.voice, r.left, r.top, w, h, src.x + w, src.y, w, h, c.flash);
}

// A voice row's fill at slider rect k: (v / 10 + 1) * 11 wide, source row `sy` (0, or 0x14 hovered), alpha +0x30.
void drawRow(Game& g, ConfigScreen& c, size_t k, int32_t value, int32_t sy) {
    const ConfigRect& r = c.voiceSliders[k];
    const int32_t w = fillWidth(value);
    drawLayerXYWHAlpha(g, c.voice, r.left, r.top, w, 0x14, 0, sy, w, 0x14, c.voiceAlpha);
}

// The voice page (sh FUN_10007770; sp FUN_100076d0, se FUN_10007640, sa FUN_10007810).
void drawVoice(Game& g) {
    ConfigScreen& c = g.configScreen;
    if (hiver(g) && g.configByte(kTable0) == 0) {
        // Hiver's 9 rows (100077f5..100078f5): rows 1..rows-1 as usual, the ninth from config + 0x40 at rect 9; the
        // hovered one again from source row 0x14.
        for (int32_t k = 1; k <= c.rows - 1; ++k) drawRow(g, c, static_cast<size_t>(k), g.configDword(rowOffset(k)), 0);
        drawRow(g, c, 9, g.configDword(0x40), 0);
        if (c.voiceSlider == 9) {
            drawRow(g, c, 9, g.configDword(0x40), 0x14);
        } else if (c.voiceSlider != 0) {
            drawRow(g, c, static_cast<size_t>(c.voiceSlider), g.configDword(rowOffset(c.voiceSlider)), 0x14);
        }
    } else {
        // Hiver's 11 rows (1000777b..100077e1) and the older games' 10 (se 10007649..100076a0).
        const int32_t rows = hiver(g) ? c.rows : 10;
        for (int32_t k = 1; k <= rows; ++k) drawRow(g, c, static_cast<size_t>(k), g.configDword(rowOffset(k)), 0);
        if (g.volume() == Volume::Printemps) {
            // sp 10007732..1000776d: the name label, 0x8c x 0x22 at (0x303, 0x1a2), its lower half once op 36 has
            // set table[0].
            drawLayerXYWHAlpha(g, c.label, 0x303, 0x1a2, 0x8c, 0x22, 0, g.configByte(kTable0) != 0 ? 0x22 : 0, 0x8c,
                               0x22, c.voiceAlpha);
        }
        if (c.voiceSlider != 0 && c.voiceSlider <= 11) {
            drawRow(g, c, static_cast<size_t>(c.voiceSlider), g.configDword(rowOffset(c.voiceSlider)), 0x14);
        }
    }
    // The hovered test button (10007949..1000798a): (0x82, 0x1e), 0x1e x 0x1d.
    if (c.test != 0 && c.test <= 11) {
        const ConfigRect& r = c.tests[static_cast<size_t>(c.test)];
        drawLayerXYWHAlpha(g, c.voice, r.left, r.top, 0x1e, 0x1d, 0x82, 0x1e, 0x1e, 0x1d, c.voiceAlpha);
    }
}

// FUN_10005bf0: the flash under the page, the main page, the voice page's flash, then the voice page (Hiver from sub
// 11 on: JLE 10 at 10005c17; the others from sub 10, JL 10 at sp 10005b07).
void draw(Game& g) {
    ConfigScreen& c = g.configScreen;
    if (c.sub == 5) drawFlash(g);
    drawMain(g);
    if (c.sub == 0xf) drawFlashV(g);
    if (static_cast<int8_t>(c.sub) > (hiver(g) ? 10 : 9)) drawVoice(g);
}

// The frame fn (sh FUN_10005ae0; sp FUN_100059d0, se FUN_100059a0, sa FUN_100059d0): a switch on the sub-state with
// two fall-throughs (0 into 1, 10 into 0xb); 6..9 (Hiver 7..9) and above 0xf do nothing.
void frame(Game& g) {
    switch (g.configScreen.sub) {
    case 0:
        openPage(g);
        fadeIn(g);
        return;
    case 1: fadeIn(g); return;
    case 2: mainPage(g); return;
    case 3: fadeOut(g); return;
    case 4: leave(g); return;
    case 5: exitFlash(g); return;
    case 6:
        if (hiver(g)) waitSystemSe(g);
        return;
    case 10:
        openVoicePage(g);
        voiceFadeIn(g);
        return;
    case 0xb: voiceFadeIn(g); return;
    case 0xc: voicePage(g); return;
    case 0xd: voiceFadeOut(g); return;
    case 0xe: closeVoicePage(g); return;
    case 0xf: voiceFlash(g); return;
    default: return;
    }
}

}  // namespace

void registerScreenConfig(Registry& r, Volume v) {
    r.object(states::Config, {[](const Game& g) { return g.configScreen.exists; }, create, destroy});
    r.state(states::Config, frame);
    // The frame's screen switch (sh 1000b343..1000b34f): state 0xc with the object.
    r.screen([](Game& g) {
        if (g.state() == states::Config && g.configScreen.exists) draw(g);
    });
    // Himorogi's UpdateFrameBuffer, which applies the window and enlarge mode requests, runs in Game::updateFrame
    // after the frame (10009982).
}

}  // namespace nyan::ig
