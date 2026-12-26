// Script.dll's extras screens (step 6; the extras agent's file): the extras menu (0x1e), the CG view (0x1f) and the
// four-panel comic (StateKind::Comic). Private notes innocentgrey-trace/screen-extras-a.md; the shared interfaces in
// step6-interfaces.md. Addresses are Hiver's (sh) first, then Printemps (sp), Ete (se) and Automne (sa) where they
// differ. Every name these screens load is read from the player's Script.dll.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {

namespace {

// --- Per-game data -----------------------------------------------------------------------------------------------

// The strings and tables the screens read, by their addresses in each Script.dll.
struct Addresses {
    uint32_t menuBase, menuSheet;              // wide: the extras menu's picture (slot 10) and hover sheet
    uint32_t cgBase, cgSheet;                  // wide: the CG view's picture (slot 11) and button sheet
    uint32_t cgThumbs, cgThumbsLit;            // wide: the page's thumbnail formats (%02d of the page)
    uint32_t bgFolder, fgFolder;               // ASCII: the folders of seen flag 1 and 2
    uint32_t comicBase, comicSheet, comicPage; // wide: the comic's picture, sheet and panel format (%02d of the comic)
    uint32_t cells;       // char[]: cells per page, read at + page (tables.md rule CELLS: its disp is cells - 1)
    uint32_t spotCounts;  // sa/sh char[]: hotspots per comic and panel, read at + comic * 4 + panel
    uint32_t spotNames;   // sa/sh char*[]: the hotspots' voice names
};

const Addresses& addresses(Volume v) {
    static const Addresses sh{0x10070638, 0x1007066c, 0x1007052c, 0x10070554, 0x10070574, 0x100705a4,
                              0x10070364, 0x10070358, 0x100709e8, 0x10070a18, 0x10070a4c, 0x1006e257,
                              0x10078cf4, 0x10078ca4};
    static const Addresses sp{0x10065138, 0x1006516c, 0x1006502c, 0x10065054, 0x10065074, 0x100650a4,
                              0x10064e88, 0x10064e7c, 0x1006519c, 0x100651cc, 0x10065200, 0x1006327f, 0, 0};
    static const Addresses se{0x100691cc, 0x10069200, 0x10069048, 0x10069070, 0x10069090, 0x100690c0,
                              0x10068e90, 0x10068e84, 0x10069230, 0x10069260, 0x10069294, 0x1006724f, 0, 0};
    static const Addresses sa{0x1006a0b8, 0x1006a0ec, 0x10069fac, 0x10069fd4, 0x10069ff4, 0x1006a024,
                              0x10069e00, 0x10069df4, 0x1006a230, 0x1006a260, 0x1006a294, 0x100681d7,
                              0x10072d78, 0x10072d5c};
    switch (v) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

// The comics' voice hotspots by comic, panel and spot: SetRect immediates (sa setup FUN_10034e30 into obj + 0xf0..,
// sh FUN_1003cc30 1003cdf3..1003d685). Spot k of (comic c, panel p) is at sa obj + 0x10 * (k + 3 * (p + 4 * c + 1)),
// sh obj + 0x10 * (k - 9 + 6 * (p + 4 * c)), c 1-based. The DLL's counts use 1..3 (sa) and 2..6 (sh) of them. Hiver's
// comic 4 panel 1 counts 3, but its third rect is SetRect(0, 0, 0, 0) (1003d54a): that hotspot is never hit.
constexpr ExtrasRect kSpotsA[4][4][3] = {
    {{{770, 144, 930, 344}, {370, 144, 480, 284}, {}},
     {{770, 144, 930, 394}, {340, 254, 440, 464}, {}},
     {{860, 284, 950, 414}, {550, 144, 650, 344}, {330, 144, 430, 274}},
     {{860, 364, 940, 474}, {610, 184, 740, 474}, {350, 174, 410, 264}}},
    {{{650, 154, 720, 244}, {370, 264, 490, 464}, {}},
     {{810, 144, 940, 374}, {490, 144, 570, 294}, {}},
     {{820, 154, 920, 294}, {340, 244, 480, 464}, {}},
     {{450, 284, 580, 464}, {}, {}}},
    {{{760, 154, 900, 354}, {}, {}},
     {{850, 334, 940, 464}, {330, 174, 450, 464}, {}},
     {{850, 284, 940, 464}, {340, 274, 470, 464}, {}},
     {{830, 144, 930, 334}, {620, 384, 700, 464}, {}}},
    {{{810, 154, 930, 324}, {340, 144, 460, 354}, {}},
     {{810, 154, 920, 304}, {500, 134, 550, 204}, {}},
     {{820, 154, 930, 344}, {350, 244, 430, 444}, {}},
     {{630, 274, 710, 434}, {340, 144, 390, 214}, {}}},
};
constexpr ExtrasRect kSpotsH[4][4][6] = {
    {{{840, 314, 940, 464}, {550, 134, 590, 204}, {330, 134, 440, 344}, {}, {}, {}},
     {{860, 134, 950, 294}, {700, 374, 770, 464}, {510, 134, 620, 274}, {330, 134, 480, 274}, {470, 294, 520, 404},
      {420, 364, 460, 454}},
     {{880, 134, 950, 284}, {660, 304, 780, 464}, {520, 134, 570, 214}, {330, 324, 430, 474}, {}, {}},
     {{790, 254, 900, 464}, {630, 134, 670, 194}, {440, 194, 540, 324}, {}, {}, {}}},
    {{{830, 184, 940, 324}, {340, 144, 460, 314}, {}, {}, {}, {}},
     {{820, 154, 950, 314}, {830, 314, 940, 454}, {350, 344, 420, 434}, {}, {}, {}},
     {{810, 144, 930, 304}, {360, 184, 480, 324}, {}, {}, {}, {}},
     {{820, 244, 950, 464}, {350, 154, 540, 304}, {620, 304, 660, 384}, {510, 344, 580, 454}, {325, 404, 380, 479},
      {}}},
    {{{820, 144, 940, 304}, {330, 264, 450, 474}, {}, {}, {}, {}},
     {{660, 134, 740, 324}, {590, 324, 660, 424}, {350, 304, 430, 474}, {}, {}, {}},
     {{840, 134, 950, 324}, {480, 134, 630, 334}, {}, {}, {}, {}},
     {{860, 134, 950, 264}, {780, 364, 850, 464}, {340, 304, 440, 464}, {}, {}, {}}},
    {{{820, 144, 930, 354}, {400, 234, 450, 334}, {}, {}, {}, {}},
     {{830, 144, 940, 464}, {340, 354, 410, 454}, {}, {}, {}, {}},
     {{820, 134, 950, 334}, {330, 144, 470, 354}, {}, {}, {}, {}},
     {{840, 144, 920, 304}, {640, 134, 780, 334}, {340, 294, 410, 464}, {}, {}, {}}},
};

constexpr double kPi = 3.141592653589793;  // the DLLs' pi (sh 0x1006e268, sp 0x10063290, se 0x10067260, sa 0x100681e8)

// --- Shared pieces -----------------------------------------------------------------------------------------------

bool hiver(const Game& g) { return g.volume() == Volume::Hiver; }
bool printemps(const Game& g) { return g.volume() == Volume::Printemps; }

// A byte of the player's Script.dll. A table the DLL reads that is not there would be another DLL: an error (C:
// Nyanroid's check; every read here is of a table in the installed DLLs' sections, at an index their own counts
// bound, so the PC reads its module's byte and runs on).
uint8_t dllByte(const Game& g, uint32_t va) {
    // As the run has left it (globals.hpp liveImageByte: a store of the script's into the table included).
    const std::optional<uint8_t> b = liveImageByte(g, va);
    if (!b) {
        char s[64];
        std::snprintf(s, sizeof s, "plugin/Script.dll: no byte at 0x%08x", va);
        fail(s);
    }
    return *b;
}


// swprintf / wsprintfW of a DLL format with one integer: %d and %0Nd (the formats here hold "%02d").
std::string format1(const std::string& fmt, int value) {
    std::string out;
    bool used = false;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%' || used) {
            out += fmt[i];
            continue;
        }
        size_t j = i + 1;
        const bool zero = j < fmt.size() && fmt[j] == '0';
        if (zero) ++j;
        int width = 0;
        while (j < fmt.size() && fmt[j] >= '0' && fmt[j] <= '9') width = width * 10 + (fmt[j++] - '0');
        if (j < fmt.size() && fmt[j] == 'd') {
            char b[32];
            std::snprintf(b, sizeof b, zero ? "%0*d" : "%*d", width, value);
            out += b;
            used = true;
            i = j;
        } else {
            out += fmt[i];
        }
    }
    return out;
}

// The skip test every fade and pulse ends on: latched L (sh 0x10b2b53c, sp 0x104a71f4), Ctrl (0x10b2b540,
// 0x104a71f8) or config + 0xd0 (0x1007b088, 0x1006fe28).
bool skipTest(Game& g) { return g.input().left || g.input().ctrl || g.configByte(0xd0) != 0; }

// a = (int)((now - t) * 255) / d: a 32-bit IMUL, then a signed divide (magic 0x10624dd3 >> 6 = 1000, 0x57619f1 >> 5
// = 1500, 0x10624dd3 >> 5 = 500).
int32_t fadeValue(const Game& g, uint32_t t, int32_t d) {
    return static_cast<int32_t>((g.now() - t) * 255u) / d;
}

// The pressed button's pulse (sh FUN_100392f0, FUN_10036860, FUN_1003e0c0; sp FUN_10030870, FUN_1002ede0,
// FUN_10031700): d = (int)((now - t) * 180) / 500, at most 180; alpha = sin(d * pi / 180) * 255.0, stored by FISTP
// under a chop control word (sh 1003e11a..1003e143), so truncated. Returns d.
int32_t pulseStep(const Game& g, uint32_t t, int32_t& alpha) {
    int32_t d = static_cast<int32_t>((g.now() - t) * 180u) / 500;
    if (d >= 180) d = 180;
    alpha = static_cast<int32_t>(static_cast<int64_t>(std::trunc(std::sin(d * kPi / 180.0) * 255.0)));
    return d;
}

// The base picture of a screen in an overlay slot (sh 100385f0.. slot 10, 10035590.. and 1003cc30..1003ccde slot 11):
// the slot cleared (FUN_1000bcc0), a 32 x 32 layer and LoadImageLayer, then dst w / h and src w / h = the picture's
// size (S+0x834 / +0xa34 / +0x1034 / +0x1234). Neither the position nor the alpha is written: zero after the clear,
// kept when the slot had no layer.
void loadBase(Game& g, size_t slot, const std::string& path) {
    g.clearOverlay(slot);
    Layer layer;
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, path);
    Overlay& o = g.overlays[slot];
    o.present = true;
    o.visible = true;
    o.image = path;
    o.fill = 0;
    o.missing = !layer.loaded;
    o.width = layer.width;
    o.height = layer.height;
    o.dstW = o.srcW = layer.width;
    o.dstH = o.srcH = layer.height;
}

// DestroyLayer, CreateLayer(32 x 32) by the buffering mode, LoadImageLayer (e.g. sh 1003cce4..1003cd27).
void loadLayer(Game& g, Layer& layer, const std::string& path) {
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, path);
}

// SetVisible (vtbl+0x3c) on an overlay slot's layer, when it has one.
void showSlot(Game& g, size_t slot, bool visible) {
    if (g.overlayHeld(slot, 0x3c, "SetVisible's read of [p + 0x3c]")) g.overlays[slot].visible = visible;
}

// sh I+0x27b8, sp +0x2914, se +0x2794, sa +0x27b4 (Interpreter::openedInGame): a byte the menu's three readers test
// against 0 (sh 10038a53 / 100393b4 / 1003842e, sp 1002fe23 / 10030934 / 1002f88b, se 100336f3 / 10034144 / 100330db,
// sa 10033bd3 / 100347c4 / 100335eb).
uint8_t& returnFlag(Game& g) { return g.interp().openedInGame; }

void playOk(Game& g) { g.sound.playSystemSe(g, systemSeName(g, SystemSe::Ok)); }
void playCancel(Game& g) { g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel)); }

// --- The extras menu (state 0x1e) --------------------------------------------------------------------------------

// The seen-flag block: config + 0x160 (sh 0x1007b118), the older games + 0x15f (sp 0x1006feb7, se 0x10073f17, sa
// 0x10074f97). 450 bytes, one per CG table entry.
size_t seenBase(const Game& g) { return g.configOffset(0x160, 0x15f); }

// "All CG seen" (sh 100388d0..10038977, sp 1002fc49..1002fcbe): the non-NULL names of the 450-entry CG table counted
// (sh 0x100793c0..), the non-zero seen flags counted, the byte is their equality. No DLL's table has an empty name,
// so the CG locator's "" for NULL counts the same.
uint8_t allCgSeen(Game& g) {
    // The entries' NULL tests only (SceneState::cgEntry: as the run has left them).
    int named = 0;
    for (size_t i = 0; i < g.scene.cgTableSize(g) && i < 450; ++i)
        if (g.scene.cgEntry(g, i).pointer != 0) ++named;
    int seen = 0;
    for (size_t i = 0; i < 450; ++i)
        if (g.configByte(seenBase(g) + i) != 0) ++seen;
    return named == seen ? 1 : 0;
}

// Ending flags first..last added as unsigned bytes (MOVZX), compared with their count.
uint8_t flagsAll(Game& g, int first, int last) {
    int sum = 0;
    for (int k = first; k <= last; ++k) sum += endingFlagByte(g, k);
    return sum == last - first + 1 ? 1 : 0;
}

bool flagsAny(Game& g, int first, int last) {
    for (int k = first; k <= last; ++k)
        if (endingFlagByte(g, k) != 0) return true;
    return false;
}

// The enable bytes (sh 10038823..100389a1 and again in sub-state 10 1003957f..; sp 1002fc3b..1002fd79, se and sa
// 10033611.. / 10033afd..). The "any" bytes are only ever set: otherwise they keep the ctor's 0 or an earlier 1.
void computeEnables(Game& g, ExtrasMenu& m) {
    auto& e = m.enable;
    switch (g.volume()) {
    case Volume::Hiver:
        e[0] = endingFlagByte(g, 4);      // the CG view
        e[1] = endingFlagByte(g, 3);      // the music view
        e[2] = flagsAll(g, 1, 8);         // the voice view
        e[3] = endingFlagByte(g, 1);      // the movie view
        e[4] = allCgSeen(g);              // the comic
        if (flagsAny(g, 1, 4)) e[5] = 1;  // the ending list
        break;
    case Volume::Printemps:
        e[0] = 1;
        e[1] = endingFlagByte(g, 7);
        e[2] = allCgSeen(g);
        e[3] = flagsAll(g, 1, 7);
        e[4] = 1;
        break;
    case Volume::Ete:
        e[0] = endingFlagByte(g, 2);
        e[1] = endingFlagByte(g, 1);
        e[2] = allCgSeen(g);
        e[3] = flagsAll(g, 1, 10);
        if (flagsAny(g, 1, 5)) e[4] = 1;
        break;
    case Volume::Automne:
        e[0] = endingFlagByte(g, 1);
        e[1] = endingFlagByte(g, 3);
        e[2] = allCgSeen(g);
        e[3] = flagsAll(g, 1, 8);
        if (flagsAny(g, 1, 4)) e[4] = 1;
        break;
    }
}

int menuItems(const Game& g) { return hiver(g) ? 6 : 5; }

// The item rects, the hover-sheet sources and EXIT (sh 100386c0.., sp 1002fb4a..; setup and sub-state 10).
void menuRects(const Game& g, ExtrasMenu& m) {
    if (hiver(g)) {
        m.items = {{{0x4e, 0x94, 0x116, 0x10c}, {0x135, 0x94, 0x1fd, 0x10c}, {0x21c, 0x94, 0x2e4, 0x10c},
                    {0x21c, 0x15c, 0x2e4, 0x1d4}, {0x303, 0x15c, 0x3cb, 0x1d4}, {0x3ea, 0x15c, 0x4b2, 0x1d4}}};
        m.sources = {{{0, 0}, {0xd8, 0}, {0x1b0, 0}, {0, 0x96}, {0xd8, 0x96}, {0x1b0, 0x96}}};
    } else {
        for (int i = 0; i < 5; ++i) {
            const int32_t x = 0x4e + 0xe7 * i;
            m.items[static_cast<size_t>(i)] = {x, 0xf8, x + 0xc8, 0x170};
            m.sources[static_cast<size_t>(i)] = {0xda * i, 0};
        }
    }
    m.exit = {0x4aa, 0x28a, 0x4d0, 0x2ab};
}

// The hover sheet made again (sh 100385f0.. and 100393e0..).
void menuSheet(Game& g, ExtrasMenu& m) { loadLayer(g, m.sheet, g.dllWideString(addresses(g.volume()).menuSheet)); }

// Sub-state 0 (sh FUN_100385f0, sp FUN_1002fa30, se FUN_10033290, sa FUN_100337a0).
void menuSetup(Game& g, ExtrasMenu& m) {
    loadBase(g, 10, g.dllWideString(addresses(g.volume()).menuBase));
    menuSheet(g, m);
    menuRects(g, m);
    computeEnables(g, m);
    m.time = g.now();
    m.sub = 1;
}

// Sub-state 1, the fade-in over 1000 ms (sh FUN_100389c0, sp FUN_1002fd90, se FUN_10033660, sa FUN_10033b40).
void menuFadeIn(Game& g, ExtrasMenu& m) {
    const int32_t a = fadeValue(g, m.time, 1000);
    m.fade = a;
    g.overlays[10].alpha = a;
    m.fadeCopy = a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        m.fade = 255;
        g.overlays[10].alpha = 255;
        m.fadeCopy = 255;
        // From the title: its pictures hidden under the menu.
        if (returnFlag(g) == 0)
            for (size_t s = 0; s < 10; ++s) showSlot(g, s, false);
        m.time = g.now();
        m.sub = 2;
    }
}

// The item switch (sh table 0x10038e80; sp 100300b5..100300f5, se 100338dd.., sa 10033dbd..): the view's state.
void menuOpen(Game& g, int item) {
    static constexpr uint8_t kHiver[6] = {0x1f, 0x20, 0x21, 0x22, 0x24, 0x23};  // 0x22 the movie view, 0x24 comic
    static constexpr uint8_t kOlder[5] = {0x1f, 0x20, 0x21, 0x22, 0x23};        // 0x22 the comic
    if (item < 1 || item > menuItems(g)) return;
    if (hiver(g)) {
        // The ending list: FUN_1001d380 (the window images loaded again) before its state (10038c81).
        if (item == 6) g.text.reloadWindowImages(g);
        g.setState(kHiver[item - 1]);
    } else {
        g.setState(kOlder[item - 1]);
    }
}

// Sub-state 2, the input (sh FUN_10038a90, sp FUN_1002fe60, se FUN_10033730, sa FUN_10033c10).
void menuInput(Game& g, ExtrasMenu& m) {
    m.hoverPrev = m.hover;
    m.exitHoverPrev = m.exitHover;
    const Input& in = g.input();
    for (int i = 0; i < menuItems(g); ++i) {
        if (m.items[static_cast<size_t>(i)].contains(in.x, in.y)) {
            m.hover = i + 1;
            break;
        }
        m.hover = 0;
    }
    // obj[0x2f + hover]: for 0 that is t's high byte, and the result is 0 either way (sh 10038adc, sp 1002feac).
    if (m.hover != 0 && m.enable[static_cast<size_t>(m.hover - 1)] == 0) m.hover = 0;
    m.exitHover = m.exit.contains(in.x, in.y) ? 1 : 0;
    if (g.input().left) {
        g.clearInput();
        m.click = 1;
    }
    if (printemps(g)) {
        // sp: EXIT first, then the item, neither clearing the input (1002ff8c, 10030061); the input cleared at the
        // end of every frame without a right click (100301fe..1003021c).
        if (m.exitHover && m.click) {
            playOk(g);
            m.time = g.now();
            m.sub = 5;
        }
        if (m.hover && m.click) {
            playOk(g);
            menuOpen(g, m.hover);
        }
        m.click = 0;
        if (g.input().right) {
            playCancel(g);
            g.clearInput();
            m.time = g.now();
            m.sub = 5;
            return;
        }
        g.clearInput();
        return;
    }
    // sh / se / sa: the item (sh 10038bbc), then EXIT (10038d0d) under the same click test.
    if (m.click) {
        if (m.hover) {
            playOk(g);
            g.clearInput();
            m.click = 0;
            menuOpen(g, m.hover);
        }
        if (m.exitHover) {
            playOk(g);
            g.clearInput();
            m.click = 0;
            m.time = g.now();
            m.sub = 5;
        }
    }
    m.click = 0;  // 10038d84
    if (g.input().right) {
        playCancel(g);  // 10038e05
        g.clearInput();
        m.time = g.now();
        m.sub = 5;
    }
}

// Sub-state 3, the fade-out (sh FUN_10038ea0, sp FUN_10030240 over 1000 ms, se FUN_10033b20 and sa FUN_10034000 over
// 1500). Reached only with the return flag set, which every way into sub-state 2 clears first.
void menuFadeOut(Game& g, ExtrasMenu& m) {
    const int32_t a = fadeValue(g, m.time, printemps(g) ? 1000 : 1500);
    m.fade = a;
    g.overlays[10].alpha = 255 - a;
    m.fadeCopy = 255 - a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        m.fade = 255;
        m.fadeCopy = 0;
        g.overlays[10].alpha = 0;
        m.sub = 4;
    }
}

// Sub-state 5, the pressed EXIT's pulse (sh FUN_100392f0, sp FUN_10030870, se FUN_10034080, sa FUN_10034700).
void menuPulse(Game& g, ExtrasMenu& m) {
    const int32_t d = pulseStep(g, m.time, m.pulse);
    if (d >= 180 || skipTest(g)) {
        g.clearInput();
        if (returnFlag(g) != 0) {
            m.time = g.now();
            m.sub = 3;
        } else {
            m.sub = 4;
        }
    }
}

// Sub-state 10, back from a view (sh FUN_100393e0, sp FUN_10030960, se FUN_10034170, sa FUN_100347f0): no fade, no
// timestamp; slot 10 is still loaded, shown and at 255.
void menuBack(Game& g, ExtrasMenu& m) {
    menuSheet(g, m);
    menuRects(g, m);
    returnFlag(g) = 0;  // sh 10039573, sp 10030aca, se 100342da, sa 1003495a
    computeEnables(g, m);
    m.sub = 2;
}

// The frame (sh FUN_10038440 by table 0x100384a8, sp FUN_1002f8a0 by 0x1002f904; MOVSX, above 10 nothing).
void menuFrame(Game& g) {
    ExtrasMenu& m = g.extras.menu;
    switch (m.sub) {
    case 0:
        menuSetup(g, m);
        menuFadeIn(g, m);
        break;
    case 1: menuFadeIn(g, m); break;
    case 2: menuInput(g, m); break;
    case 3: menuFadeOut(g, m); break;
    case 4: returnToTitle(g, TitleReturn::ExtrasMenu); break;  // sh FUN_10038f40, sp FUN_100302e0
    case 5: menuPulse(g, m); break;
    case 10: menuBack(g, m); break;
    default: break;
    }
}

// The draw (sh FUN_100384e0, sp FUN_1002f930, se FUN_10033190, sa FUN_100336a0); slot 10 is the overlay loop's.
void menuDraw(Game& g) {
    ExtrasMenu& m = g.extras.menu;
    if (!m.sheet.exists) return;
    const int32_t a = g.overlays[10].alpha;
    const bool h = hiver(g);
    if (m.exitHover) {
        if (!h) drawLayerXYWHAlpha(g, m.sheet, m.exit.left, m.exit.top, 0x25, 0x23, 0x4c4, 0, 0x25, 0x23, a);
        else if (m.sub <= 2) drawLayerXYWHAlpha(g, m.sheet, m.exit.left, m.exit.top, 0x26, 0x21, 0x28a, 0, 0x26, 0x21, a);
    }
    if (m.hover) {
        const ExtrasRect& r = m.items[static_cast<size_t>(m.hover - 1)];
        const ExtrasPoint& s = m.sources[static_cast<size_t>(m.hover - 1)];
        if (h) drawLayerXYWHAlpha(g, m.sheet, r.left - 8, r.top - 8, 0xd8, 0x88, s.x, s.y, 0xd8, 0x88, a);
        else drawLayerXYWHAlpha(g, m.sheet, r.left - 9, r.top - 9, 0xda, 0x8a, s.x, s.y, 0xda, 0x8a, a);
    }
    // The pressed EXIT, whatever the hover (a right click leaves +0x14 alone).
    if (m.sub == 5) {
        if (h) drawLayerXYWHAlpha(g, m.sheet, m.exit.left, m.exit.top, 0x26, 0x21, 0x28a, 0x23, 0x26, 0x21, m.pulse);
        else drawLayerXYWHAlpha(g, m.sheet, m.exit.left, m.exit.top, 0x25, 0x23, 0x4c4, 0x24, 0x25, 0x23, m.pulse);
    }
}

void createMenu(Game& g) {
    // sh FUN_100383e0, sp FUN_1002f840: sub-state 10 when back from a view (the return flag).
    ExtrasMenu& m = g.extras.menu;
    m = ExtrasMenu{};
    m.exists = true;
    if (printemps(g)) m.enable[0] = m.enable[4] = 1;
    if (returnFlag(g) != 0) m.sub = 10;
}

// The dtor (sh FUN_1000ac00, sp FUN_1000a3a0) destroys the sheet; slot 10 stays for the view.
void destroyMenu(Game& g) { g.extras.menu = ExtrasMenu{}; }

// --- The CG view (state 0x1f) ------------------------------------------------------------------------------------

// Cells on a page: the DLL's char table at + page (MOVSX, signed; sh 1003588b.., sp 1002ddf7..).
int32_t cellsOn(const Game& g, int8_t page) {
    return static_cast<int8_t>(dllByte(g, addresses(g.volume()).cells + static_cast<uint32_t>(int32_t{page})));
}

// The page load (sh FUN_10035f00, sp FUN_1002e480, se FUN_10030e10, sa FUN_10031200).
void cgLoadPage(Game& g, CgView& c) {
    const Addresses& a = addresses(g.volume());
    loadLayer(g, c.thumbs, format1(g.dllWideString(a.cgThumbs), c.page));
    loadLayer(g, c.thumbsLit, format1(g.dllWideString(a.cgThumbsLit), c.page));
    c.cellSeen.fill(0);
    c.variantSeen.fill(0);
    // seen[((page - 1) * 10 + cell) * 10 + variant] (sh 0x1007b0b4 + (cell + page * 10) * 10 + v, 1003607f; sp
    // 0x1006fe53, se 0x10073eb3, sa 0x10074f33). Page 5's cells 5..9 read past the 450 flags, never shown.
    for (int cell = 0; cell < 10; ++cell)
        for (int v = 0; v < 10; ++v) {
            const int32_t index = ((c.page - 1) * 10 + cell) * 10 + v;
            if (g.configByte(static_cast<size_t>(static_cast<int64_t>(seenBase(g)) + index)) != 0) {
                c.cellSeen[static_cast<size_t>(cell)] = 1;
                c.variantSeen[static_cast<size_t>(cell * 10 + v)] = 1;
            }
        }
}

// Sub-state 0 (sh FUN_10035590, sp FUN_1002db10, se FUN_100304a0, sa FUN_10030880).
void cgSetup(Game& g, CgView& c) {
    const Addresses& a = addresses(g.volume());
    c.page = 1;
    c.cellHover = c.cellPrev = c.titleHover = c.titlePrev = c.pageHover = c.pagePrev = c.exitHover = c.exitPrev = 0;
    loadBase(g, 11, g.dllWideString(a.cgBase));
    loadLayer(g, c.sheet, g.dllWideString(a.cgSheet));
    cgLoadPage(g, c);
    for (int i = 0; i < 10; ++i) {
        const int32_t x = (i % 5) * 0xe7, y = (i / 5) * 0xb4;
        c.cells[static_cast<size_t>(i)] = {x + 0x4e, y + 0x9e, x + 0x116, y + 0x116};
    }
    c.title = {0x411, 0x28a, 0x486, 0x2ad};
    c.exit = {0x4aa, 0x28a, 0x4cf, 0x2ad};
    for (int k = 0; k < 5; ++k) {
        c.pages[static_cast<size_t>(k)] = {0x456 + 0x19 * k, 0x257, 0x46a + 0x19 * k, 0x26b};
        c.digits[static_cast<size_t>(k)] = {0x19 * k, 0x8c};
    }
    c.time = g.now();
    c.sub = 1;
}

// Sub-state 1, the fade-in over 1500 ms (sh FUN_100357b0, sp FUN_1002dd10, se FUN_100306a0, sa FUN_10030a80).
void cgFadeIn(Game& g, CgView& c) {
    const int32_t a = fadeValue(g, c.time, 1500);
    c.fade = a;
    g.overlays[11].alpha = a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        c.fade = 255;
        g.overlays[11].alpha = 255;
        returnFlag(g) = 0;
        showSlot(g, 10, false);
        c.time = g.now();
        c.sub = 2;
    }
}

// Sub-state 2, the grid (sh FUN_10035870, sp FUN_1002ddd0, se FUN_10030760, sa FUN_10030b40).
void cgInput(Game& g, CgView& c) {
    const bool h = hiver(g);
    if (!h) {
        // sp/se/sa only (sp 1002dddf..1002ddf2).
        c.titlePrev = c.titleHover;
        c.cellPrev = c.cellHover;
        c.pagePrev = c.pageHover;
        c.exitPrev = c.exitHover;
    }
    const Input& in = g.input();
    // The cells (not written when the page has none).
    for (int32_t i = 0; i < cellsOn(g, c.page); ++i) {
        if (c.cells[static_cast<size_t>(i)].contains(in.x, in.y)) {
            c.cellHover = i + 1;
            break;
        }
        c.cellHover = 0;
    }
    // The page buttons: sh tests 5 (100358ec); sp/se/sa 9 (sp 1002de6c, se 100307fc, sa 10030bdc).
    // Guess: the last 4 of their 9 (obj+0x2c4..+0x303) are written by nothing: not the ctor (sp FUN_1002d4e0, se
    // FUN_1002fe70, sa FUN_10030250), not the setup (5 rects, sp 1002dcac..1002dce7), and the block is not cleared
    // when made: operator new(0x32c) (sp 1000aea9 -> 10046cbf, se 1000b198 -> 1004a4a1, sa 1000b3a9 -> 1004b71f) is
    // the VS2008 CRT's malloc (sp 1004d5f3, se 10050dd0, sa 10052050), HeapAlloc(_crtheap, 0, size) with
    // __active_heap set to 1 by _heap_init (sp 10050719: HeapCreate, then 1; se 10053ee9, sa 1005516b): no
    // HEAP_ZERO_MEMORY, no memset. So they hold whatever the DLL's private heap left in that block, zero only when it
    // is fresh pages, which the binaries cannot tell: unlike S (made at start-up before any block it could reuse was
    // freed, SceneState::stateKnown), this small block is made in play, when the heap's freed blocks may hold it. On
    // the PC the test of those four is B (the heap's bytes): any cursor off the first five buttons may fall in one,
    // and the hover and a click then differ. Nyanroid takes them as zero, empty rects never hit: CHOSEN, INFERRED, for
    // the user to accept (zero is one of the values the PC may hold, a block in fresh pages; a stop, the error and
    // state 6, would end the CG viewer of sp, se and sa on nearly every frame).
    const int pageRects = h ? 5 : 9;
    for (int k = 0; k < pageRects; ++k) {
        if (c.pages[static_cast<size_t>(k)].contains(in.x, in.y)) {
            c.pageHover = k + 1;
            break;
        }
        c.pageHover = 0;
    }
    if (c.pageHover == c.page) c.pageHover = 0;
    c.titleHover = c.title.contains(in.x, in.y) ? 1 : 0;
    c.exitHover = c.exit.contains(in.x, in.y) ? 1 : 0;
    if (g.input().left) {
        g.clearInput();
        c.click = 1;
    }
    auto cellClick = [&] { return c.cellHover && c.cellSeen[static_cast<size_t>(c.cellHover - 1)] && c.click; };
    if (h) {
        // sh: the page first; each branch clears the click first.
        if (c.pageHover && c.click) {
            c.click = 0;
            playOk(g);  // 10035a0e
            c.page = static_cast<int8_t>(c.pageHover);
            cgLoadPage(g, c);
            return;
        }
        if (cellClick()) {
            c.click = 0;
            playOk(g);  // 10035af8
            c.variant = 0;
            c.sub = 10;
            return;
        }
        if (c.titleHover && c.click) {
            c.click = 0;
            playOk(g);  // 10035bd1
            c.time = g.now();
            c.sub = 5;
        }
        if (c.exitHover && c.click) {
            c.click = 0;
            playOk(g);  // 10035cab
            c.time = g.now();
            c.sub = 5;
        }
    } else {
        // sp/se/sa: the cell first (sa clears the click and returns, 10030c87..10030d4d), then the page, RETURN TITLE
        // and EXIT, none of them clearing the click (sp 1002df04.., 1002dfd3.., 1002e0a6.., 1002e17d..).
        if (cellClick()) {
            const bool sa = g.volume() == Volume::Automne;
            if (sa) c.click = 0;
            playOk(g);
            c.variant = 0;
            c.sub = 10;
            if (sa) return;
        }
        if (c.pageHover && c.click) {
            playOk(g);
            c.page = static_cast<int8_t>(c.pageHover);
            cgLoadPage(g, c);
        }
        if (c.titleHover && c.click) {
            playOk(g);
            c.time = g.now();
            c.sub = 5;
        }
        if (c.exitHover && c.click) {
            playOk(g);
            c.time = g.now();
            c.sub = 5;
        }
    }
    c.click = 0;
    // A right click is EXIT (sh 10035d7f, sp 1002e2d5..1002e353).
    if (g.input().right) {
        playCancel(g);
        g.clearInput();
        c.exitHover = 1;
        c.titleHover = 0;
        c.time = g.now();
        c.sub = 5;
    }
}

// Sub-state 3, the fade-out over 1500 ms (sh FUN_10035e10, sp FUN_1002e360, se FUN_10030cf0, sa FUN_100310e0).
void cgFadeOut(Game& g, CgView& c) {
    const int32_t a = fadeValue(g, c.time, 1500);
    c.fade = a;
    g.overlays[11].alpha = 255 - a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        c.fade = 255;
        g.overlays[11].alpha = 0;
        c.time = g.now();
        c.sub = 4;
    }
}

// Sub-state 4, back to the extras menu (sh FUN_10035eb0, sp FUN_1002e400, se FUN_10030d90, sa FUN_10031180).
void cgBack(Game& g, CgView& c) {
    c.thumbs.reset();
    if (!hiver(g)) g.sound.stopSystemSe(g);  // sp 1002e421..1002e44a; sh does not
    g.clearOverlay(11);
    returnFlag(g) = 1;
    g.setState(states::Extras);  // sh 10035eef, sp 1002e46c / 1002e472
}

// Sub-state 5, the pressed button's pulse (sh FUN_10036860, sp FUN_1002ede0, se FUN_10031770, sa FUN_10031b60).
void cgPulse(Game& g, CgView& c) {
    const int32_t d = pulseStep(g, c.time, c.pulse);
    if (d >= 180 || skipTest(g)) {
        g.clearInput();
        if (c.titleHover) {
            c.time = g.now();
            c.sub = 6;
        }
        if (c.exitHover) {
            showSlot(g, 10, true);
            c.time = g.now();
            c.sub = 3;
        }
    }
}

// Sub-state 10, the next seen variant of the chosen cell (sh FUN_100360c0, asm 100360f1..100365e9; sp FUN_1002e640,
// se FUN_10030fd0, sa FUN_100313c0).
void cgShow(Game& g, CgView& c) {
    const Addresses& a = addresses(g.volume());
    const int32_t row = (c.page - 1) * 10 + c.cellHover - 1;
    // The flag of (page, cell, v): 1 bgimage/, 2 fgimage/, else the next v (10036107..1003614e).
    uint32_t folder = 0;
    for (;;) {
        const int32_t index = row * 10 + c.variant;
        const uint8_t f = g.configByte(static_cast<size_t>(static_cast<int64_t>(seenBase(g)) + index));
        if (f == 1) {
            folder = a.bgFolder;
            break;
        }
        if (f == 2) {
            folder = a.fgFolder;
            break;
        }
        c.variant = static_cast<int8_t>(c.variant + 1);
        if (c.variant >= 10) {
            // No variant left: the close (100365d6..).
            c.cellHover = 0;
            c.time = g.now();
            c.sub = 0xd;
            return;
        }
    }
    // cg[row * 10 + v] (sh 0x100793c0, 1003618f; sp 0x1006e160, se 0x100721b8, sa 0x10073280), a narrow name
    // widened for LoadImageLayer. A NULL entry (a seen flag 1 or 2 for a cell with no picture: config.dat's bytes)
    // is an access violation in its strlen (sh 100361a0 / 100363e3, sp 1002e720 / 1002e963, se 100310b0 / 100312f3,
    // sa 100314a0 / 100316e3): the game ends (A). In the four installed DLLs every entry is NULL or a relocated
    // pointer to a name, none empty (cgTable keeps "" only for NULL). An index past the 450 entries needs a page
    // with more cells than the DLL's own count gives (cellsOn): C, Nyanroid's check, the error and state 6.
    const int32_t index = row * 10 + c.variant;
    if (index < 0 || static_cast<size_t>(index) >= g.scene.cgTableSize(g))
        fail(g.where() + ": the CG view's entry " + std::to_string(index) + " is past the table (Nyanroid's check: C)");
    // The entry as the run has left it (SceneState::cgEntry); NULL, or 1..0xffff from a store of the script's.
    const SceneState::CgEntry e = g.scene.cgEntry(g, static_cast<size_t>(index));
    if (e.pointer < 0x10000)
        g.crash("the CG view's entry " + std::to_string(index) + " is " +
                (e.pointer == 0 ? std::string("NULL") : std::to_string(e.pointer)) +
                ": the strlen on it is an access violation");
    loadLayer(g, c.picture, g.dllString(folder) + e.name);
    // The black layer under it: CreateLayer(0x500 x 0x2d0), FillRectLayer(0xff000000) (10036500..10036543).
    createLayer(c.black, 0x500, 0x2d0);
    fillLayer(c.black, 0xff000000u);
    c.pictureWidth = c.picture.width;
    c.pictureHeight = c.picture.height;
    c.scrollMode = c.pictureWidth > 1280 ? 1 : c.pictureHeight > 720 ? 2 : 0;  // 1003657d..1003659c
    g.setTransitionType(0);  // 100365a0
    g.beginTransition(500);  // 100365ae
    c.variant = static_cast<int8_t>(c.variant + 1);
    c.scroll = 0;
    c.sub = 0xb;
}

// Sub-state 0xb, the cross-fade's wait (sh FUN_10036610, sp FUN_1002eb90, se FUN_10031520, sa FUN_10031910).
void cgWait(Game& g, CgView& c) {
    c.pictureAlpha = 255;
    if (skipTest(g)) {
        g.endTransition();
        g.clearInput();
    }
    if (g.transitionDone()) {
        c.viewTimer = g.now();
        c.sub = 0xc;
    }
}

// Sub-state 0xc, the picture on screen (sh FUN_10036680, sp FUN_1002ec00, se FUN_10031590, sa FUN_10031980).
void cgViewing(Game& g, CgView& c) {
    if (c.scrollMode != 0) {
        // The latched wheel scrolls every frame until this 300 ms clear (unsigned compare, 1003669b). It clears the
        // latched buttons too, before the click tests (1003673a): a click on that frame is lost.
        if (g.now() - c.viewTimer > 300) {
            g.clearInput();
            c.viewTimer = g.now();
        }
        const int32_t wheel = g.input().wheel;
        if (c.pictureHeight > 720) {
            if (wheel < 0) {
                c.scroll += 8;
                if (c.scroll > c.pictureHeight - 720) c.scroll = c.pictureHeight - 720;
            } else if (wheel > 0) {
                c.scroll -= 8;
                if (c.scroll < 0) c.scroll = 0;
            }
        }
        if (c.pictureWidth > 1280) {
            if (wheel < 0) {
                c.scroll += 12;
                if (c.scroll > c.pictureWidth - 1280) c.scroll = c.pictureWidth - 1280;
            } else if (wheel > 0) {
                c.scroll -= 12;
                if (c.scroll < 0) c.scroll = 0;
            }
        }
    }
    if (g.input().left) {
        g.clearInput();
        c.sub = 10;
    } else if (g.input().right) {
        g.clearInput();
        c.cellHover = 0;
        c.time = g.now();
        c.sub = 0xd;
    }
}

// Sub-state 0xd, the close over 500 ms (sh FUN_100367b0, sp FUN_1002ed30, se FUN_100316c0, sa FUN_10031ab0). The
// picture's alpha is not clamped and keeps its last value: the next show's first frame draws with it (the draw keeps
// its low byte, so -5 draws at 251).
void cgClose(Game& g, CgView& c) {
    const int32_t a = fadeValue(g, c.time, 500);
    c.pictureAlpha = 255 - a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        c.picture.reset();
        c.black.reset();
        c.sub = 2;
    }
}

// The frame (sh FUN_10035060 by table 0x100350f4, sp FUN_1002d5e0; MOVSX, above 13 nothing).
void cgFrame(Game& g) {
    CgView& c = g.extras.cg;
    switch (c.sub) {
    case 0:
        cgSetup(g, c);
        cgFadeIn(g, c);
        break;
    case 1: cgFadeIn(g, c); break;
    case 2: cgInput(g, c); break;
    case 3: cgFadeOut(g, c); break;
    case 4: cgBack(g, c); break;
    case 5: cgPulse(g, c); break;
    case 6: returnToTitle(g, TitleReturn::View); break;  // sh FUN_10036a00, sp FUN_10031880
    case 10: cgShow(g, c); break;
    case 0xb: cgWait(g, c); break;
    case 0xc: cgViewing(g, c); break;
    case 0xd: cgClose(g, c); break;
    default: break;
    }
}

// The draw (sh FUN_10035130, sp FUN_1002d6b0, se FUN_10030040, sa FUN_10030420); slot 11 is the overlay loop's.
void cgDraw(Game& g) {
    CgView& c = g.extras.cg;
    const int32_t a = g.overlays[11].alpha;
    // The cells: the placeholder for each (locked too), the thumbnail for a seen one; "c" for the hovered cell.
    for (int32_t i = 0; i < cellsOn(g, c.page); ++i) {
        const ExtrasRect& r = c.cells[static_cast<size_t>(i)];
        if (c.sheet.exists) drawLayerXYWHAlpha(g, c.sheet, r.left - 8, r.top - 8, 0xd8, 0x88, 0, 0, 0xd8, 0x88, a);
        if (c.thumbs.exists && c.thumbsLit.exists && c.cellSeen[static_cast<size_t>(i)]) {
            Layer& l = c.cellHover - 1 == i ? c.thumbsLit : c.thumbs;
            drawLayerXYWHAlpha(g, l, r.left, r.top, 200, 0x78, (i % 5) * 200, (i / 5) * 0x78, 200, 0x78, a);
        }
    }
    if (c.sheet.exists) {
        // The page digits: the hovered one, then the current one (the rect at obj+0x264 + 16k).
        auto digit = [&](int32_t k) {
            const ExtrasRect& r = c.pages[static_cast<size_t>(k - 1)];
            drawLayerXYWHAlpha(g, c.sheet, r.left, r.top, 0x14, 0x14, k * 0x19 - 0x19, 0x8c, 0x14, 0x14, a);
        };
        if (c.pageHover != 0 && c.pageHover != c.page) digit(c.pageHover);
        digit(c.page);
        // The hovers at their rects' top left (EXIT obj+0x304 / +0x308, RETURN TITLE +0x164 / +0x168: sh
        // 1003535e.., 100353a5..): sp has no sub-state test, so it draws them under the pressed one and through the
        // fade-out; se / sa / sh only up to sub-state 2 (CMP byte [obj], 2; JG: 1003534d, 10035394).
        const bool test = !printemps(g);
        if (c.exitHover && (!test || c.sub <= 2))
            drawLayerXYWHAlpha(g, c.sheet, c.exit.left, c.exit.top, 0x25, 0x23, 0x78, 0xa2, 0x25, 0x23, a);
        if (c.titleHover && (!test || c.sub <= 2))
            drawLayerXYWHAlpha(g, c.sheet, c.title.left, c.title.top, 0x75, 0x23, 0, 0xa2, 0x75, 0x23, a);
        // Pressed (sh FUN_10036970, sp FUN_1002eef0, se FUN_10031880, sa FUN_10031c70; the same rects, 10036983..).
        if (c.sub == 5) {
            if (c.exitHover)
                drawLayerXYWHAlpha(g, c.sheet, c.exit.left, c.exit.top, 0x25, 0x23, 0x78, 0xc6, 0x25, 0x23, c.pulse);
            if (c.titleHover)
                drawLayerXYWHAlpha(g, c.sheet, c.title.left, c.title.top, 0x75, 0x23, 0, 0xc6, 0x75, 0x23, c.pulse);
        }
    }
    // The picture (100353f6..10035586): scrolled along its longer side, else centred over the black layer.
    if (c.sub >= 10 && c.picture.exists) {
        const int32_t w = c.pictureWidth, h = c.pictureHeight, s = c.scroll, pa = c.pictureAlpha;
        auto black = [&] { drawLayerXYWHAlpha(g, c.black, 0, 0, 1280, 720, 0, 0, 1280, 720, pa); };
        const size_t n = g.opCount();
        if (w > 1280 && h == 720) {
            drawLayerXYWHAlpha(g, c.picture, 0, 0, 1280, 720, s, 0, 1280, 720, pa);
        } else if (w == 1280 && h > 720) {
            drawLayerXYWHAlpha(g, c.picture, 0, 0, 1280, 720, 0, s, 1280, 720, pa);
        } else if (w > 1280 && h < 720) {
            black();
            drawLayerXYWHAlpha(g, c.picture, 0, (720 - h) / 2, 1280, h, s, 0, 1280, h, pa);
        } else if (w < 1280 && h > 720) {
            black();
            drawLayerXYWHAlpha(g, c.picture, (1280 - w) / 2, 0, w, 720, 0, s, w, 720, pa);
        } else {
            black();
            drawLayerXYWHAlpha(g, c.picture, (1280 - w) / 2, (720 - h) / 2, w, h, 0, 0, w, h, pa);
        }
        // (Smooth motion's: the picture is the last of these draws; its scroll moves the source, 12 pixels at most.)
        g.track(n, {.key = trackKey(TrackedThing::GalleryPicture, trackName(c.picture.image)), .guarded = true});
    }
}

void createCg(Game& g) {
    // sh FUN_10034f70 (sp FUN_1002d4e0 also zeroes +0x04..+0x20): page 1, the picture size 0x500 x 0x2d0.
    g.extras.cg = CgView{};
    g.extras.cg.exists = true;
}

// The dtor (sh FUN_10034fe0) destroys every layer.
void destroyCg(Game& g) { g.extras.cg = CgView{}; }

// --- The comic (StateKind::Comic) --------------------------------------------------------------------------------

int comicTitles(const Game& g) { return g.volume() == Volume::Hiver || g.volume() == Volume::Automne ? 4 : 3; }
bool comicSpots(const Game& g) { return g.volume() == Volume::Hiver || g.volume() == Volume::Automne; }

// Hotspots on (comic, panel): the DLL's signed char at + comic * 4 + panel (sh 1003d81f, sa 1003565c). Automne reads
// it with no comic chosen too: its byte before the table is negative, so nothing is tested.
int32_t spotCount(const Game& g, const ComicView& v) {
    const uint32_t at = addresses(g.volume()).spotCounts + static_cast<uint32_t>(int32_t{v.comic} * 4 + v.panel);
    return static_cast<int8_t>(dllByte(g, at));
}

// Spot k (0-based) of the current comic and panel. The DLL indexes its object with no bound: an entry outside the
// rects its setup writes is only reachable with another DLL's counts, and is an error here (C: Nyanroid's check).
const ExtrasRect& spotRect(const Game& g, const ComicView& v, int32_t k) {
    const bool h = hiver(g);
    const int32_t perPanel = h ? 6 : 3;
    if (v.comic < 1 || v.comic > 4 || v.panel < 0 || v.panel > 3 || k < 0 || k >= perPanel)
        fail(g.where() + ": comic hotspot " + std::to_string(k + 1) + " of comic " + std::to_string(v.comic) +
             " panel " + std::to_string(v.panel) + " is outside the setup's rects");
    const size_t c = static_cast<size_t>(v.comic - 1), p = static_cast<size_t>(v.panel), s = static_cast<size_t>(k);
    return h ? kSpotsH[c][p][s] : kSpotsA[c][p][s];
}

// Sub-state 0 (sh FUN_1003cc30, sp FUN_10030ea0, se FUN_10034720, sa FUN_10034e30).
void comicSetup(Game& g, ComicView& v) {
    const Addresses& a = addresses(g.volume());
    loadBase(g, 11, g.dllWideString(a.comicBase));
    loadLayer(g, v.sheet, g.dllWideString(a.comicSheet));
    if (comicTitles(g) == 4) {
        for (int i = 0; i < 4; ++i) v.titles[static_cast<size_t>(i)] = {0x33, 0xd2 + 0x37 * i, 0x117, 0xf2 + 0x37 * i};
    } else {
        for (int i = 0; i < 3; ++i) v.titles[static_cast<size_t>(i)] = {0x33, 0xed + 0x37 * i, 0x117, 0x10d + 0x37 * i};
    }
    v.buttons = {{{0x411, 0x28a, 0x486, 0x2ad}, {0x222, 0x58, 0x256, 0x72}, {0x2ac, 0x58, 0x2e0, 0x72}}};
    v.exit = {0x4aa, 0x28a, 0x4cf, 0x2ad};
    v.time = g.now();
    v.sub = 1;
}

// Sub-state 1, the fade-in over 1500 ms (sh FUN_1003d6a0, sp FUN_10032460, se FUN_100348e0, sa FUN_100354c0).
void comicFadeIn(Game& g, ComicView& v) {
    const int32_t a = fadeValue(g, v.time, 1500);
    v.fade = a;
    g.overlays[11].alpha = a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        v.fade = 255;
        g.overlays[11].alpha = 255;
        returnFlag(g) = 0;
        showSlot(g, 10, false);
        v.time = g.now();
        v.sub = 2;
    }
}

// Sub-state 2, the input (sh FUN_1003d750, sp FUN_10031060, se FUN_10034990, sa FUN_10035570).
void comicInput(Game& g, ComicView& v) {
    const bool h = hiver(g), sp = printemps(g), spots = comicSpots(g);
    if (!h) {
        // sp/se/sa (sp 10031082..10031088, sa 1003558f..1003559e).
        v.buttonPrev = v.button;
        v.exitPrev = v.exitHover;
        v.titlePrev = v.titleHover;
        if (spots) v.spotPrev = v.spot;
    }
    const Input& in = g.input();
    for (int i = 0; i < comicTitles(g); ++i) {
        if (v.titles[static_cast<size_t>(i)].contains(in.x, in.y)) {
            v.titleHover = i + 1;
            break;
        }
        v.titleHover = 0;
    }
    if (v.titleHover == v.comic) v.titleHover = 0;
    for (int i = 0; i < 3; ++i) {
        if (v.buttons[static_cast<size_t>(i)].contains(in.x, in.y)) {
            v.button = i + 1;
            break;
        }
        v.button = 0;
    }
    // Back and next need a comic; back is off on panel 0, next on panel 3 (sh 1003d7d9..1003d813).
    if (v.comic == 0 && v.button == 2) v.button = 0;
    if (v.comic == 0 && v.button == 3) v.button = 0;
    if (v.panel == 0 && v.button == 2) v.button = 0;
    if (v.panel == 3 && v.button == 3) v.button = 0;
    // The voice hotspots: sh only with a comic chosen (1003d813); sa always. Not written when there are none.
    if (spots && (!h || v.comic != 0)) {
        for (int32_t k = 0; k < spotCount(g, v); ++k) {
            if (spotRect(g, v, k).contains(in.x, in.y)) {
                v.spot = k + 1;
                break;
            }
            v.spot = 0;
        }
    }
    v.exitHover = v.exit.contains(in.x, in.y) ? 1 : 0;
    if (g.input().left) {
        v.click = 1;
        g.clearInput();
    }
    // A comic title: the panels of that comic, from panel 0 (sh 1003d8d4..1003da96).
    if (v.titleHover && v.click) {
        if (spots) {
            v.click = 0;
            g.sound.stopVoice(g);
        }
        playOk(g);
        v.comic = static_cast<int8_t>(v.titleHover);
        v.panel = 0;
        loadLayer(g, v.panels, format1(g.dllWideString(addresses(g.volume()).comicPage), v.comic));
    }
    // A hotspot: its voice at the character's volume, no click sound (sh 1003da99..1003dc21, sa 100358cf..10035a2d):
    // the prefix slot, the voice stopped and freed, voice/<name>.ogg played once.
    if (spots && v.spot && v.click) {
        v.click = 0;
        const int32_t perPanel = h ? 6 : 3;
        const uint32_t entry = static_cast<uint32_t>(v.spot + perPanel * (v.panel + v.comic * 4));
        // The name's first four bytes are copied at once (sh 1003dad3, sa 10035908): a NULL or small entry is an
        // access violation, the game ends (A). One outside the file's sections is C (Nyanroid's check: the installed
        // tables hold NULL, small numbers and relocated pointers to names).
        const uint32_t name = liveTablePointer(g, addresses(g.volume()).spotNames + 4 * entry).value_or(0);
        if (name < 0x10000)
            g.crash("comic hotspot " + std::to_string(entry) + "'s voice name is " + std::to_string(name) +
                    ": the copy of its first bytes is an access violation");
        if (!g.files().scriptDll() || !g.files().scriptDll()->read8(name))
            fail(g.where() + ": comic hotspot " + std::to_string(entry) +
                 "'s voice name is outside plugin/Script.dll's sections (Nyanroid's check: C)");
        const std::string voice = g.dllString(name);
        const uint32_t slot = g.sound.voiceSlotOf(g, voice);
        g.sound.playVoice(g, voice, g.sound.characterVoiceVolume(g, slot));
    }
    // RETURN TITLE, back, next (sh 1003dc2a..1003dd7f). sp stamps no time for RETURN TITLE: its pulse starts from the
    // fade-in's end and is over at once.
    if (v.button && v.click) {
        if (spots) g.sound.stopVoice(g);
        playOk(g);
        switch (v.button) {
        case 1:
            if (!sp) v.time = g.now();
            v.sub = 5;
            break;
        case 2:
            v.panel = static_cast<int8_t>(v.panel - 1);
            if (v.panel <= 0) v.panel = 0;
            break;
        case 3:
            v.panel = static_cast<int8_t>(v.panel + 1);
            if (v.panel >= 3) v.panel = 3;
            break;
        default: break;
        }
    }
    if (v.exitHover && v.click) {
        if (spots) g.sound.stopVoice(g);
        playOk(g);
        v.time = g.now();
        v.sub = 5;
    }
    v.click = 0;
    // A right click is EXIT (sh 1003deb5..1003e001).
    if (g.input().right) {
        if (spots) g.sound.stopVoice(g);
        playCancel(g);
        g.clearInput();
        v.button = 0;
        v.exitHover = 1;
        v.time = g.now();
        v.sub = 5;
    }
}

// Sub-state 3, the fade-out over 1500 ms (sh FUN_1003e020, sp FUN_100315e0, se FUN_10034f20, sa FUN_10035e20).
void comicFadeOut(Game& g, ComicView& v) {
    const int32_t a = fadeValue(g, v.time, 1500);
    v.fade = a;
    g.overlays[11].alpha = 255 - a;
    if (a >= 255 || skipTest(g)) {
        g.clearInput();
        v.fade = 255;
        g.overlays[11].alpha = 0;
        v.time = g.now();
        v.sub = 4;
    }
}

// Sub-state 4, back to the extras menu (sh 1003c990..1003c9ac, sp 10030c70.. with FUN_10031680, se 100344e0.., sa
// 10034b70..).
void comicBack(Game& g) {
    g.clearOverlay(11);
    if (!hiver(g)) g.sound.stopSystemSe(g);
    returnFlag(g) = 1;
    g.setState(states::Extras);
}

// Sub-state 5, the pressed button's pulse (sh FUN_1003e0c0, sp FUN_10031700, se FUN_10034fc0, sa FUN_10035ec0).
void comicPulse(Game& g, ComicView& v) {
    const int32_t d = pulseStep(g, v.time, v.pulse);
    if (d >= 180 || skipTest(g)) {
        g.clearInput();
        if (v.button) {
            v.time = g.now();
            v.sub = 6;
        }
        if (v.exitHover) {
            showSlot(g, 10, true);
            v.time = g.now();
            v.sub = 3;
        }
    }
}

// The frame (sh FUN_1003c950 by table 0x1003c9d4, sp FUN_10030c30 by 0x10030cc8, se FUN_100344a0, sa FUN_10034b30;
// MOVSX, above 6 nothing).
void comicFrame(Game& g) {
    ComicView& v = g.extras.comic;
    switch (v.sub) {
    case 0:
        comicSetup(g, v);
        comicFadeIn(g, v);
        break;
    case 1: comicFadeIn(g, v); break;
    case 2: comicInput(g, v); break;
    case 3: comicFadeOut(g, v); break;
    case 4: comicBack(g); break;
    case 5: comicPulse(g, v); break;
    case 6: returnToTitle(g, TitleReturn::View); break;  // sh FUN_10036a00, sp FUN_10031880, se FUN_10036de0
    default: break;
    }
}

// The draw (sh FUN_1003c9f0, sp FUN_10030cf0, se FUN_10034560, sa FUN_10034bf0); slot 11 is the overlay loop's.
void comicDraw(Game& g) {
    ComicView& v = g.extras.comic;
    const int32_t a = g.overlays[11].alpha;
    const bool h = hiver(g), sp = printemps(g), wide = comicTitles(g) == 4;
    if (v.sheet.exists) {
        // A title's highlight: sp/se from one column, sa/sh from two.
        auto title = [&](int32_t i) {
            const ExtrasRect& r = v.titles[static_cast<size_t>(i - 1)];
            const int32_t sx = wide ? (i - 1) / 2 * 0xf4 : 0, sy = wide ? (i - 1) % 2 * 0x37 : (i - 1) * 0x37;
            drawLayerXYWHAlpha(g, v.sheet, r.left - 8, r.top - 8, 0xf4, 0x30, sx, sy, 0xf4, 0x30, a);
        };
        if (v.titleHover) title(v.titleHover);
        if (wide && v.comic) title(v.comic);  // sa/sh: the comic shown stays lit
        if (v.exitHover) {
            if (sp) drawLayerXYWHAlpha(g, v.sheet, v.exit.left, v.exit.top, 0x25, 0x23, 0xe0, 0xa0, 0x25, 0x23, a);
            else if (v.sub <= 2)
                drawLayerXYWHAlpha(g, v.sheet, v.exit.left, v.exit.top, 0x26, 0x21, 0xde, 0xa0, 0x26, 0x21, a);
        }
        const ExtrasRect& b = v.buttons[static_cast<size_t>(v.button > 0 && v.button <= 3 ? v.button - 1 : 0)];
        switch (v.button) {
        case 1:
            if (sp) drawLayerXYWHAlpha(g, v.sheet, b.left, b.top, 0x75, 0x23, 0x68, 0xa0, 0x75, 0x23, a);
            else if (v.sub <= 2) drawLayerXYWHAlpha(g, v.sheet, b.left, b.top, 0x75, 0x21, 0x68, 0xa0, 0x75, 0x21, a);
            break;
        case 2:
            if (h) drawLayerXYWHAlpha(g, v.sheet, b.left - 1, b.top - 1, 0x36, 0x1c, 0, 0xa0, 0x36, 0x1c, a);
            else drawLayerXYWHAlpha(g, v.sheet, b.left, b.top, 0x34, 0x1a, 0, 0xa0, 0x34, 0x1a, a);
            break;
        case 3:
            if (h) drawLayerXYWHAlpha(g, v.sheet, b.left - 1, b.top - 1, 0x36, 0x1c, 0, 0xbe, 0x36, 0x1c, a);
            else drawLayerXYWHAlpha(g, v.sheet, b.left, b.top, 0x34, 0x1a, 0x34, 0xa0, 0x34, 0x1a, a);
            break;
        default: break;
        }
        // Pressed (sh FUN_1003e1c0, sp FUN_10031800, se FUN_100350c0, sa FUN_10035fc0): RETURN TITLE's picture for
        // any button.
        if (v.sub == 5) {
            const ExtrasRect& t = v.buttons[0];
            if (v.exitHover) {
                if (sp) drawLayerXYWHAlpha(g, v.sheet, v.exit.left, v.exit.top, 0x25, 0x23, 0xe0, 0xc4, 0x25, 0x23, v.pulse);
                else drawLayerXYWHAlpha(g, v.sheet, v.exit.left, v.exit.top, 0x26, 0x21, 0xde, 0xc4, 0x26, 0x21, v.pulse);
            }
            if (v.button) {
                if (sp) drawLayerXYWHAlpha(g, v.sheet, t.left, t.top, 0x75, 0x23, 0x68, 0xc4, 0x75, 0x23, v.pulse);
                else drawLayerXYWHAlpha(g, v.sheet, t.left, t.top, 0x75, 0x21, 0x68, 0xc4, 0x75, 0x21, v.pulse);
            }
        }
    }
    // The comic's current panel, with or without the sheet.
    drawLayerXYWHAlpha(g, v.panels, 0x140, 0x7c, 0x280, 0x168, 0, v.panel * 0x168, 0x280, 0x168, a);
}

void createComic(Game& g) {
    // sh FUN_1003c910, sa FUN_10034af0, sp / se inline (1000af65.., 1000b254..): every field read before written is
    // zeroed.
    g.extras.comic = ComicView{};
    g.extras.comic.exists = true;
}

// The dtor (sh FUN_1000ac50) destroys the sheet and the panels.
void destroyComic(Game& g) { g.extras.comic = ComicView{}; }

}  // namespace

void registerScreenExtras(Registry& r, Volume v) {
    const uint8_t comic = stateFor(v, StateKind::Comic);
    r.state(states::Extras, menuFrame);
    r.state(0x1f, cgFrame);
    r.state(comic, comicFrame);
    r.object(states::Extras, {[](const Game& g) { return g.extras.menu.exists; }, createMenu, destroyMenu});
    r.object(0x1f, {[](const Game& g) { return g.extras.cg.exists; }, createCg, destroyCg});
    r.object(comic, {[](const Game& g) { return g.extras.comic.exists; }, createComic, destroyComic});
    // The per-frame draw's switch: each screen while its object exists (sh 1000b2e6..1000b438).
    r.screen([comic](Game& g) {
        if (g.state() == states::Extras && g.extras.menu.exists) menuDraw(g);
        else if (g.state() == 0x1f && g.extras.cg.exists) cgDraw(g);
        else if (g.state() == comic && g.extras.comic.exists) comicDraw(g);
    });
}

}  // namespace nyan::ig
