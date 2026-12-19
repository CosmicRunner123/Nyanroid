// Script.dll's extras views (step 6; the views agent's file): the music view (0x20), the voice view (0x21), Hiver's
// movie view (StateKind::MovieView), the ending view (0x23) and the ending replay. Private notes
// innocentgrey-trace/screen-extras-b.md; the shared interfaces in step6-interfaces.md.
//
// Addresses are Hiver's (sh) first, then Printemps (sp), Ete (se) and Automne (sa) where they differ. Every file name
// is read from the player's Script.dll at run time.

#include <cmath>
#include <cstdint>
#include <string>

#include "nyan/ig/game.hpp"
#include "nyan/ig/screens.hpp"

namespace nyan::ig {

namespace {

constexpr uint8_t kMusic = 0x20, kVoice = 0x21, kEnding = 0x23;
constexpr size_t kMenuSlot = 10;  // the extras menu's base picture, hidden while a view shows
constexpr size_t kViewSlot = 11;  // the view's own picture

// What differs between the four Script.dlls. Pictures are wide strings, BGM names and tables byte strings; a table
// holds char* with entry 0 unused.
struct ViewDll {
    uint32_t musicBase, musicParts, voiceBase, voiceParts, endingBase, endingParts;
    uint32_t menuBase;                          // the ending view's slot 10 rebuild (none in sp)
    uint32_t titleBase, titleBase2, titleBase3; // the replay return's slot 0 (sh has three)
    uint32_t tracks, voices, endings;           // the tables
    uint32_t menuBgm0, menuBgm1, menuBgm2;      // the menu BGMs by the title variant (Hiver alone has a third)
    int trackCount;                             // the music view's list
    int32_t trackTop;                           // its first row's top
    int32_t row, hoverRow, titleRow, pressedRow;  // the music parts picture's rows
    int32_t transportUnused;
    // The older games' music flash restore, by ending flag 1: the BGM and the track that skips it.
    uint32_t restoreSet, restoreClear;
    int restoreSetTrack, restoreClearTrack;
};

const ViewDll& dllOf(Volume v) {
    // Pictures from each setup's PUSHes (sh 1003adb0 / 1003be90 / 10037030, sp 10032240 / 10033150 / 1002f0f0,
    // se 10035550 / 100363c0 / 10031b60, sa 10036ad0 / 10037a90 / 10031f70); the replay return's from sh
    // FUN_10038120, se FUN_10032df0, sa FUN_10033300. The music rows from the draws (sh FUN_1003aaa0, sp
    // FUN_10031f40); the restores from the flashes (sh FUN_1003b8f0, se 10035f39.., sa 10037609..).
    static const ViewDll sp = {0x1006523c, 0x10065268, 0x100652d8, 0x10065304, 0x100650d4, 0x10065104, 0,
                               0, 0, 0, 0x1006dd1c, 0x1006dcf4, 0, 0, 0, 0,
                               19, 0x8c, 0x178, 0x19c, 0x12c, 0x150, 0x178,
                               0x10063380, 0x10062d60, 0x11, 0x10};
    static const ViewDll se = {0x10069300, 0x1006932c, 0x1006939c, 0x100693c8, 0x10069168, 0x10069198, 0x100691cc,
                               0x10068fa8, 0x10068f78, 0, 0x10071d1c, 0x10071cf4, 0x10071d80, 0x10066d58, 0x10069034,
                               0, 23, 0x68, 0x1b4, 0x1d8, 0x168, 0x18c, 0x1b4,
                               0x10069034, 0x10066d58, 0x12, 0x10};
    static const ViewDll sa = {0x1006a310, 0x1006a33c, 0x1006a3ac, 0x1006a3d8, 0x1006a054, 0x1006a084, 0x1006a0b8,
                               0x10069f18, 0x10069ee8, 0, 0x10072d1c, 0x10072cf4, 0x10072e50, 0x10067d58, 0x10069fa4,
                               0, 23, 0x68, 0x1b4, 0x1d8, 0x168, 0x18c, 0x1b4,
                               0x10069fa4, 0x10067d58, 0x11, 0xf};
    static const ViewDll sh = {0x1007076c, 0x10070798, 0x10070810, 0x1007083c, 0x100705d4, 0x10070604, 0x10070638,
                               0x10070480, 0x10070420, 0x10070450, 0x10078eb4, 0x10078e88, 0x10078f24, 0x1006dd58,
                               0x1007050c, 0x10070514, 24, 0x68, 0x1fa, 0x21e, 0x1ae, 0x1d2, 0x1b4,
                               0, 0, 0, 0};
    switch (v) {
    case Volume::Printemps: return sp;
    case Volume::Ete: return se;
    case Volume::Automne: return sa;
    case Volume::Hiver: break;
    }
    return sh;
}

// Hiver's movie view (sh FUN_10039a80, FUN_1003a3e0).
constexpr uint32_t kMovieBase = 0x100706ac, kMovieParts = 0x100706d8;  // wide
constexpr uint32_t kMovie1 = 0x1006f194, kMovie2 = 0x1006f1cc;  // wide, pushed at 1003a4fd / 1003a4f6

// The string a char* table entry points to (entry i at table + 4 * i, MOVSX'd index); "" outside the file.
// The entry as the run has left it (globals.hpp liveTableString).
std::string tableString(const Game& g, uint32_t table, int index) {
    return liveTableString(g, table + static_cast<uint32_t>(index) * 4u, "the view's use of the name");
}

// Win32 PtInRect against the latched cursor (left / top inside, right / bottom outside).
bool inRect(const Game& g, const ViewRect& r) {
    const int x = g.input().x, y = g.input().y;
    return x >= r.l && x < r.r && y >= r.t && y < r.b;
}

ViewRect rect(int32_t l, int32_t t, int32_t r, int32_t b) { return ViewRect{l, t, r, b}; }

// The 1500 ms fades: (int)((now - t) * 255) / 1500 (IMUL 0xff, magic 0x57619f1 SAR 5: signed, truncated). The
// other steps divide by 1000 (SAR 6) or 2000 (SAR 7) with the 0x10624dd3 magic.
int32_t step255(uint32_t elapsed, int32_t ms) { return static_cast<int32_t>(elapsed * 255u) / ms; }

// The pressed-button flash (sh 1003b8f0 and its copies): q = (now - t) * 180 / 500 held at 180, alpha =
// sin(q * pi / 180) * 255 stored by FISTP with the chop mode. Returns q.
int32_t flashStep(const Game& g, uint32_t t, int32_t& alpha) {
    int32_t q = static_cast<int32_t>((g.now() - t) * 180u) / 500;
    if (q >= 180) q = 180;
    // pi = 3.141592653589793 (sh 0x1006e268, sp 0x10063290), 180.0 and 255.0 (sh 0x10070bf0 / 0x10070bf8).
    alpha = static_cast<int32_t>(static_cast<int64_t>(std::sin(q * 3.141592653589793 / 180.0) * 255.0));
    return q;
}

// The skip test the fades share: the left click, Ctrl, or the skip-all config byte (sh 0x1007b088 = config + 0xd0,
// sp 0x1006fe28).
bool leftCtrlOrSkip(Game& g) { return g.input().left || g.input().ctrl || g.configByte(0xd0) != 0; }
bool rightCtrlOrSkip(Game& g) { return g.input().right || g.input().ctrl || g.configByte(0xd0) != 0; }

// The views' picture into slot 11 (sh 1003adb0..1003ae6d and the other setups): the clear helper (ESI = 0xb),
// CreateLayer(32 x 32), LoadImageLayer, then only dst w / h and src w / h from the layer. Its x / y, source x / y
// and alpha are not written: zero after the clear, kept when the slot had no layer.
void loadViewSlot(Game& g, size_t slot, const std::string& path, bool setAlpha = false, int32_t alpha = 0) {
    g.clearOverlay(slot);
    const Overlay& o = g.overlays[slot];
    g.loadOverlay(slot, path, o.dstX, o.dstY, setAlpha ? alpha : o.alpha);
}

void setSlotVisible(Game& g, size_t slot, bool visible) {
    // [slot + 0x3c](v) when the slot holds a layer
    if (g.overlayHeld(slot, 0x3c, "SetVisible's read of [p + 0x3c]")) g.overlays[slot].visible = visible;
}

void setSlotAlpha(Game& g, size_t slot, int32_t alpha) { g.overlays[slot].alpha = alpha; }
int32_t slotAlpha(const Game& g, size_t slot) { return g.overlays[slot].alpha; }

// A parts picture: DestroyLayer when set, CreateLayer(32 x 32), LoadImageLayer.
void loadParts(Game& g, Layer& layer, uint32_t name) {
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, g.dllWideString(name));
}

void playOk(Game& g) { g.sound.playSystemSe(g, systemSeName(g, SystemSe::Ok)); }
void playCancel(Game& g) { g.sound.playSystemSe(g, systemSeName(g, SystemSe::Cancel)); }

// Sub-state 4 of every view: slot 11 cleared, the "back from a view" byte, state 0x1e (sh 1003aa40..1003aa5c). sp /
// se / sa first stop and free the system SE when there is one (sp FUN_10031680, se FUN_100325a0, sa FUN_10038350,
// which then make the same two stores).
void backToExtras(Game& g) {
    g.clearOverlay(kViewSlot);
    if (g.volume() != Volume::Hiver && g.sound.systemSeExists()) g.sound.stopSystemSe(g);
    g.interp().openedInGame = 1;  // I+0x27b8 (sp +0x2914, se +0x2794, sa +0x27b4)
    g.setState(states::Extras);
}

// The 1500 ms fade-in all views share (sh 1003afd0, 1003c080, 10039c10; the ending's 10037320 without the restamp):
// slot 11's alpha follows the progress; at 255, a left click, Ctrl or skip: the input cleared, alpha 255, the "back
// from a view" byte cleared, slot 10 hidden, sub-state 2.
bool fadeIn(Game& g, uint32_t& t, int32_t& fade, bool restamp) {
    fade = step255(g.now() - t, 1500);
    setSlotAlpha(g, kViewSlot, fade);
    if (fade < 0xff && !leftCtrlOrSkip(g)) return false;
    g.clearInput();
    fade = 0xff;
    setSlotAlpha(g, kViewSlot, 0xff);
    g.interp().openedInGame = 0;
    setSlotVisible(g, kMenuSlot, false);
    if (restamp) t = g.now();
    return true;
}

// The 1500 ms fade-out (sh 1003b850, 1003c6b0, 1003a1c0, 100379a0): slot 11 at 255 - progress; at the end the input
// cleared, alpha 0, t = now.
bool fadeOut(Game& g, uint32_t& t, int32_t& fade) {
    fade = step255(g.now() - t, 1500);
    setSlotAlpha(g, kViewSlot, 0xff - fade);
    if (fade < 0xff && !leftCtrlOrSkip(g)) return false;
    g.clearInput();
    fade = 0xff;
    setSlotAlpha(g, kViewSlot, 0);
    t = g.now();
    return true;
}

// --- The music view (0x20; sh DAT_10b2b520) ----------------------------------------------------------------------

void createMusic(Game& g) {
    // operator new(0x2e8) + FUN_1003a9b0 (sh 1000b7e7..; sp FUN_10031e30, se FUN_10035140, sa FUN_100366c0): byte 0,
    // the latch and the layer zeroed, +4..+0x20 zeroed, playing 1, the selected track by the title variant (sh
    // config + 0xd2: 2 none, 1 0x14, else 0x11) or by ending flag 1 (sp 0x11 / 0x10, se 0x12 / 0x10, sa 0x11 / 0xf).
    MusicView& m = g.views.music;
    m = MusicView{};
    m.exists = true;
    switch (g.volume()) {
    case Volume::Hiver: {
        const uint8_t variant = g.configByte(0xd2);
        m.selected = variant == 2 ? 0 : variant == 1 ? 0x14 : 0x11;
        break;
    }
    case Volume::Printemps: m.selected = endingFlagByte(g, 1) ? 0x11 : 0x10; break;
    case Volume::Ete: m.selected = endingFlagByte(g, 1) ? 0x12 : 0x10; break;
    case Volume::Automne: m.selected = endingFlagByte(g, 1) ? 0x11 : 0xf; break;
    }
}

// The exit pass (sh 1000bb70..1000bb8f): DestroyLayer(+0x2e4), delete.
void destroyMusic(Game& g) { g.views.music = MusicView{}; }

std::string trackName(const Game& g, int track) { return tableString(g, dllOf(g.volume()).tracks, track); }

void musicSetup(Game& g, MusicView& m) {
    // sh FUN_1003adb0 (sp FUN_10032240, se FUN_10035550, sa FUN_10036ad0).
    const ViewDll& d = dllOf(g.volume());
    loadViewSlot(g, kViewSlot, g.dllWideString(d.musicBase));
    loadParts(g, m.parts, d.musicParts);
    // The track rects, four to a row (col = i & 3, row = i >> 2): sp 19 from y 0x8c, se / sa 23 and sh 24 from 0x68.
    for (int i = 0; i < d.trackCount; ++i) {
        const int32_t x = 0x9a + (i & 3) * 0xf8, y = d.trackTop + (i >> 2) * 0x3d;
        m.tracks[static_cast<size_t>(i)] = rect(x, y, x + 0xe4, y + 0x20);
    }
    m.transportRects = {rect(0x1e3, 0x1d6, 0x242, 0x1f9), rect(0x251, 0x1d6, 0x2b0, 0x1f9),
                        rect(0x2bf, 0x1d6, 0x31e, 0x1f9)};
    m.transportUnused = {d.transportUnused, d.transportUnused, d.transportUnused};  // sh 1003af50..1003af66
    m.transportSrcX = {0, 0x60, 0xc0};                                              // sh 1003af78..1003af8c
    m.titleRect = rect(0x411, 0x28a, 0x486, 0x2ad);
    m.exitRect = rect(0x4aa, 0x28a, 0x4cf, 0x2ad);
    m.t = g.now();
    m.sub = 1;
}

void musicMain(Game& g, MusicView& m) {
    // sh FUN_1003b080.
    const ViewDll& d = dllOf(g.volume());
    const bool h = g.volume() == Volume::Hiver;
    m.prevTrack = m.track;
    m.prevTitle = m.title;
    m.prevTransport = m.transport;
    m.prevExit = m.exit;
    int i = 0;
    m.track = 0;
    for (; i < d.trackCount; ++i) {
        if (inRect(g, m.tracks[static_cast<size_t>(i)])) {
            m.track = i + 1;
            break;
        }
    }
    if (m.selected == m.track) m.track = 0;              // the playing one does not light (1003b0cf..1003b0d8)
    m.title = inRect(g, m.titleRect) ? i + 1 : 0;        // the loop's index + 1 (1003b0f9)
    m.transport = 0;
    for (int k = 0; k < 3; ++k) {
        if (inRect(g, m.transportRects[static_cast<size_t>(k)])) {
            m.transport = k + 1;
            break;
        }
    }
    m.exit = inRect(g, m.exitRect) ? 1 : 0;
    if (g.input().left) {
        g.clearInput();
        m.latch = 1;
    }
    if (m.track != 0 && m.latch) {
        // A track (1003b18d..1003b26f): selected and played, no click sound; the latch stays for the next frame.
        m.selected = static_cast<int8_t>(m.track);
        m.playing = 1;
        g.sound.playBgm(g, trackName(g, m.selected), true);
        if (g.tracing()) g.trace("music view: track " + std::to_string(m.selected));
        return;
    }
    if (m.transport != 0 && m.latch) {
        // The transport (1003b270..): the click sound, the input cleared, then 1 back, 2 play / stop, 3 forward.
        playOk(g);
        g.clearInput();
        if (m.transport == 2) {
            if (m.playing == 1) {
                m.playing = 0;
                g.sound.stopBgm(g);  // 1003b397..1003b3ea
            } else {
                m.playing = 1;
                // Hiver with no track selected plays the third menu BGM (1003b46a..1003b471).
                const std::string name = h && m.selected == 0 ? g.dllString(d.menuBgm2) : trackName(g, m.selected);
                g.sound.playBgm(g, name, true);
            }
        } else {
            if (m.transport == 1) {
                if (--m.selected <= 0) m.selected = static_cast<int8_t>(d.trackCount);  // 1003b4c1..1003b4c9
            } else if (++m.selected >= d.trackCount + 1) {
                m.selected = 1;  // 1003b376..1003b383
            }
            if (m.playing != 0) g.sound.playBgm(g, trackName(g, m.selected), true);  // 1003b4cd..
        }
    }
    if (m.title != 0 && m.latch) {
        playOk(g);
        if (h) m.t = g.now();  // sh 1003b65b; sp / se / sa leave t at the fade-in's end
        m.sub = 5;
    }
    if (m.exit != 0 && m.latch) {
        playOk(g);
        m.t = g.now();
        m.sub = 5;
    }
    m.latch = 0;
    if (g.input().right) {
        playCancel(g);
        g.clearInput();
        m.fade = 0;
        m.exit = 1;
        m.title = 0;
        m.t = g.now();
        m.sub = 5;
    }
}

// The menu BGM the flash brings back unless it is already the one playing (sh 1003b9be..1003bb3d by the title
// variant; the older games by ending flag 1: se 10035f39.., sa 10037609..1003771c, sp the same test).
void musicRestore(Game& g, MusicView& m) {
    const ViewDll& d = dllOf(g.volume());
    uint32_t name = 0;
    if (g.volume() == Volume::Hiver) {
        const uint8_t variant = g.configByte(0xd2);
        if (variant == 1) {
            if (m.playing == 1 && m.selected == 0x14) return;
            name = d.menuBgm1;
        } else if (variant == 2) {
            if (m.selected == 0 && m.playing != 0) return;
            name = d.menuBgm2;
        } else {
            if (m.playing == 1 && m.selected == 0x11) return;
            name = d.menuBgm0;
        }
    } else if (endingFlagByte(g, 1)) {
        if (m.playing == 1 && m.selected == d.restoreSetTrack) return;
        name = d.restoreSet;
    } else {
        if (m.playing == 1 && m.selected == d.restoreClearTrack) return;
        name = d.restoreClear;
    }
    g.sound.playBgm(g, g.dllString(name), true);
}

void musicFrame(Game& g) {
    // sh FUN_1003aa00 (sp / se / sa the same switch).
    MusicView& m = g.views.music;
    switch (m.sub) {
    case 0:
        musicSetup(g, m);
        [[fallthrough]];  // the fade-in runs in the same frame (sh 1003aa1a)
    case 1:
        if (fadeIn(g, m.t, m.fade, true)) m.sub = 2;
        break;
    case 2: musicMain(g, m); break;
    case 3:
        if (fadeOut(g, m.t, m.fade)) m.sub = 4;
        break;
    case 4: backToExtras(g); break;
    case 5: {
        // sh FUN_1003b8f0.
        if (flashStep(g, m.t, m.flash) < 180 && !leftCtrlOrSkip(g)) break;
        g.clearInput();
        musicRestore(g, m);
        if (m.title != 0) {
            m.t = g.now();
            m.sub = 6;
        }
        if (m.exit != 0) {
            setSlotVisible(g, kMenuSlot, true);
            m.t = g.now();
            m.sub = 3;
        }
        break;
    }
    case 6: returnToTitle(g, TitleReturn::View); break;  // sh FUN_10036a00
    default: break;
    }
}

void musicDraw(Game& g, MusicView& m) {
    // sh FUN_1003aaa0 (sp FUN_10031f40): nothing without the parts picture; slot 11's alpha unless named.
    if (!m.parts.exists) return;
    const ViewDll& d = dllOf(g.volume());
    const int32_t a = slotAlpha(g, kViewSlot);
    const bool anySub = g.volume() == Volume::Printemps;  // sp draws the hovers in every sub-state
    for (size_t k = 0; k < 3; ++k) {
        const int32_t sx = k == 0 ? 0 : k == 1 ? (m.playing ? 0x60 : 0x120) : 0xc0;
        const ViewRect& r = m.transportRects[k];
        drawLayerXYWHAlpha(g, m.parts, r.l, r.t, 0x5f, 0x23, sx, d.row, 0x5f, 0x23, a);
    }
    if (m.transport != 0) {
        const size_t k = static_cast<size_t>(m.transport - 1);
        const int32_t sx = m.playing == 0 && m.transport == 2 ? 0x120 : m.transportSrcX[k];
        const ViewRect& r = m.transportRects[k];
        drawLayerXYWHAlpha(g, m.parts, r.l, r.t, 0x5f, 0x23, sx, d.hoverRow, 0x5f, 0x23, a);
    }
    if (m.exit != 0 && (anySub || m.sub <= 2))
        drawLayerXYWHAlpha(g, m.parts, m.exitRect.l, m.exitRect.t, 0x25, 0x23, 0x78, d.titleRow, 0x25, 0x23, a);
    if (m.title != 0 && (anySub || m.sub <= 2))
        drawLayerXYWHAlpha(g, m.parts, m.titleRect.l, m.titleRect.t, 0x75, 0x23, 0, d.titleRow, 0x75, 0x23, a);
    if (m.sub == 5) {
        // sh FUN_1003bb80, at the flash's alpha.
        if (m.exit != 0)
            drawLayerXYWHAlpha(g, m.parts, m.exitRect.l, m.exitRect.t, 0x25, 0x23, 0x78, d.pressedRow, 0x25, 0x23,
                               m.flash);
        if (m.title != 0)
            drawLayerXYWHAlpha(g, m.parts, m.titleRect.l, m.titleRect.t, 0x75, 0x23, 0, d.pressedRow, 0x75, 0x23,
                               m.flash);
    }
    // The hovered track, then the selected one: the light at (left - 9, top - 8), 0xf6 x 0x30, from the picture's
    // grid of 4 (signed division of track - 1).
    for (const int track : {m.track, static_cast<int>(m.selected)}) {
        if (track == 0) continue;
        const int i = track - 1;
        const ViewRect& r = m.tracks[static_cast<size_t>(i)];
        drawLayerXYWHAlpha(g, m.parts, r.l - 9, r.t - 8, 0xf6, 0x30, (i % 4) * 0xf8, (i / 4) * 0x3d, 0xf6, 0x30, a);
    }
}

// --- The voice view (0x21; sh DAT_10b2b524) ----------------------------------------------------------------------

void createVoice(Game& g) {
    // Inline (sh 1000b817..1000b84c): byte 0, the layer, the two bytes +0x1c / +0x1d and +4..+0x18 zeroed.
    g.views.voice = VoiceView{};
    g.views.voice.exists = true;
}

void destroyVoice(Game& g) {
    // sh FUN_1003bc00: DestroyLayer(+0x14c), then the voice object stopped and freed if there is one.
    g.views.voice = VoiceView{};
    g.sound.stopVoice(g);
}

int voiceCount(Volume v) { return v == Volume::Hiver ? 9 : 8; }

void voiceSetup(Game& g, VoiceView& o) {
    // sh FUN_1003be90 (sp FUN_10033150, se FUN_100363c0, sa FUN_10037a90).
    const ViewDll& d = dllOf(g.volume());
    loadViewSlot(g, kViewSlot, g.dllWideString(d.voiceBase));
    loadParts(g, o.parts, d.voiceParts);
    if (g.volume() == Volume::Hiver) {
        // Four, then five below (1003bfc0..1003c025).
        for (int i = 0; i < 4; ++i) o.chars[static_cast<size_t>(i)] = rect(0xc4 + i * 0xe7, 0xa0, 0x188 + i * 0xe7, 0x114);
        for (int i = 0; i < 5; ++i)
            o.chars[static_cast<size_t>(4 + i)] = rect(0x50 + i * 0xe7, 0x154, 0x114 + i * 0xe7, 0x1c8);
    } else {
        // Two rows of four (se 100364f2..10036528).
        for (int i = 0; i < 8; ++i) {
            const int32_t x = 0xc2 + (i & 3) * 0xe7, y = 0x9e + (i >> 2) * 0xb4;
            o.chars[static_cast<size_t>(i)] = rect(x, y, x + 0xc8, y + 0x78);
        }
    }
    o.titleRect = rect(0x411, 0x28a, 0x486, 0x2ad);
    o.exitRect = rect(0x4aa, 0x28a, 0x4cf, 0x2ad);
    o.t = g.now();
    o.sub = 1;
}

void voiceMain(Game& g, VoiceView& o) {
    // sh FUN_1003c130 (sp FUN_100333c0).
    const ViewDll& d = dllOf(g.volume());
    const int n = voiceCount(g.volume());
    o.prevHover = o.hover;
    o.prevTitle = o.title;
    o.prevExit = o.exit;
    int i = 0;
    o.hover = 0;
    for (; i < n; ++i) {
        if (inRect(g, o.chars[static_cast<size_t>(i)])) {
            o.hover = i + 1;
            break;
        }
    }
    o.title = inRect(g, o.titleRect) ? i + 1 : 0;  // the loop's index + 1 (1003c19d)
    o.exit = inRect(g, o.exitRect) ? 1 : 0;
    if (g.input().left) {
        g.clearInput();
        o.latch = 1;
    }
    if (o.hover != 0 && o.latch) {
        // A character (1003c1f5..1003c37c): the click sound, then its voice at the voice master volume (config +
        // 0x14), played once.
        o.played = static_cast<int8_t>(o.hover);
        playOk(g);
        g.sound.playVoice(g, tableString(g, d.voices, o.played), g.configDword(0x14));
        if (g.tracing()) g.trace("voice view: character " + std::to_string(o.played));
    }
    if (o.title != 0 && o.latch) {
        playOk(g);
        if (g.volume() != Volume::Printemps) o.t = g.now();  // sp leaves t at the fade-in's end
        o.sub = 5;
    }
    if (o.exit != 0 && o.latch) {
        playOk(g);
        o.t = g.now();
        o.sub = 5;
    }
    // A voice that has played out is stopped and freed (1003c52b..1003c592).
    if (g.sound.voiceObjectExists() && g.sound.voiceFinished(g)) g.sound.stopVoice(g);
    o.latch = 0;
    if (g.input().right) {
        playCancel(g);
        g.clearInput();
        o.title = 0;
        o.exit = 1;
        o.t = g.now();
        o.sub = 5;
    }
}

void voiceFrame(Game& g) {
    // sh FUN_1003bc60.
    VoiceView& o = g.views.voice;
    switch (o.sub) {
    case 0:
        voiceSetup(g, o);
        [[fallthrough]];
    case 1:
        if (fadeIn(g, o.t, o.fade, true)) o.sub = 2;
        break;
    case 2: voiceMain(g, o); break;
    case 3:
        if (fadeOut(g, o.t, o.fade)) {
            // sh / sa free the voice here (sh 1003c741..1003c764); sp / se keep it to the dtor.
            if (g.volume() == Volume::Hiver || g.volume() == Volume::Automne) g.sound.stopVoice(g);
            o.sub = 4;
        }
        break;
    case 4: backToExtras(g); break;
    case 5:
        // sh FUN_1003c780.
        if (flashStep(g, o.t, o.flash) < 180 && !leftCtrlOrSkip(g)) break;
        g.clearInput();
        if (o.title != 0) {
            o.t = g.now();
            o.sub = 6;
        }
        if (o.exit != 0) {
            setSlotVisible(g, kMenuSlot, true);
            o.t = g.now();
            o.sub = 3;
        }
        break;
    case 6: returnToTitle(g, TitleReturn::View); break;
    default: break;
    }
}

void voiceDraw(Game& g, VoiceView& o) {
    // sh FUN_1003bd00 (sp FUN_10032fd0, se FUN_10036230, sa FUN_10037900).
    if (!o.parts.exists) return;
    const bool h = g.volume() == Volume::Hiver, sp = g.volume() == Volume::Printemps;
    const int32_t a = slotAlpha(g, kViewSlot);
    if (o.hover != 0) {
        // The lit character: sh at (left - 10, top - 10), 0xd8 x 0x88; the others (left - 9, top - 9), 0xda x 0x8a.
        const int i = o.hover - 1;
        const ViewRect& r = o.chars[static_cast<size_t>(i)];
        const int32_t off = h ? 10 : 9, w = h ? 0xd8 : 0xda, ht = h ? 0x88 : 0x8a;
        drawLayerXYWHAlpha(g, o.parts, r.l - off, r.t - off, w, ht, (i % 4) * 0xda, (i / 4) * 0x8a, w, ht, a);
    }
    if (o.exit != 0 && (sp || o.sub <= 2))
        drawLayerXYWHAlpha(g, o.parts, o.exitRect.l, o.exitRect.t, 0x25, 0x23, h ? 0x154 : 0x78, 0x118, 0x25, 0x23, a);
    if (o.title != 0 && (sp || o.sub <= 2))
        drawLayerXYWHAlpha(g, o.parts, o.titleRect.l, o.titleRect.t, 0x75, 0x23, h ? 0xdc : 0, 0x118, 0x75, 0x23, a);
    if (o.played != 0) {
        // The mark on the last character played (sh 1003be26..1003be72).
        const ViewRect& r = o.chars[static_cast<size_t>(o.played - 1)];
        drawLayerXYWHAlpha(g, o.parts, r.l + 0x4c, r.t + 0x20, 0x32, 0x34, h ? 0x186 : 0xaa, 0x118, 0x32, 0x34, a);
    }
    if (o.sub == 5 && !sp) {
        // sh FUN_1003c880 (se FUN_10036d50, sa FUN_100384d0; sp has none), at the flash's alpha.
        if (o.exit != 0)
            drawLayerXYWHAlpha(g, o.parts, o.exitRect.l, o.exitRect.t, 0x25, 0x23, h ? 0x154 : 0x78, 0x13c, 0x25,
                               0x23, o.flash);
        if (o.title != 0)
            drawLayerXYWHAlpha(g, o.parts, o.titleRect.l, o.titleRect.t, 0x75, 0x23, h ? 0xdc : 0, 0x13c, 0x75,
                               0x23, o.flash);
    }
}

// --- Hiver's movie view (0x22; DAT_10b2b51c) ---------------------------------------------------------------------

void createMovie(Game& g) {
    // operator new(0x118) + FUN_10039710. The movie layer +0x114 is MiscState::viewMovie.
    g.views.movie = MovieView{};
    g.views.movie.exists = true;
    g.misc.viewMovie = MovieState{};
    g.misc.viewMovie.exists = true;
}

void destroyMovie(Game& g) {
    // FUN_10039760: DestroyLayer(+0x10c); the movie layer stopped ("Stop") and destroyed; DestroyLayer(+0x110).
    g.views.movie = MovieView{};
    g.misc.viewMovie = MovieState{};
}

void movieSetup(Game& g, MovieView& o) {
    // FUN_10039a80.
    loadViewSlot(g, kViewSlot, g.dllWideString(kMovieBase));
    loadParts(g, o.parts, kMovieParts);
    o.buttons = {rect(0x123, 0x123, 0x182, 0x146), rect(0x37e, 0x123, 0x3dd, 0x146)};
    o.titleRect = rect(0x411, 0x28a, 0x486, 0x2ad);
    o.exitRect = rect(0x4aa, 0x28a, 0x4cf, 0x2ad);
    o.t = g.now();
    o.sub = 1;
}

void movieMain(Game& g, MovieView& o) {
    // FUN_10039cc0. +4 is not copied; +0x1c is copied but nothing sets it.
    o.prevTitle = o.title;
    o.prevExit = o.exit;
    o.unused20 = o.unused1c;
    o.hover = 0;
    for (int k = 0; k < 2; ++k) {
        if (inRect(g, o.buttons[static_cast<size_t>(k)])) {
            o.hover = k + 1;
            break;
        }
    }
    o.title = inRect(g, o.titleRect) ? 1 : 0;
    o.exit = inRect(g, o.exitRect) ? 1 : 0;
    if (g.input().left) {
        o.latch = 1;
        g.clearInput();
    }
    if (o.hover != 0 && o.latch) {
        // A movie (10039d7d..10039f07): the BGM fades out over 2000 ms from the config BGM volume, the click sound,
        // a new opaque black 1280 x 720 layer at alpha 0, sub-state 10.
        o.latch = 0;
        if (g.sound.bgm().exists) g.sound.fadeOutBgm(g, g.configDword(0xc), 2000);
        playOk(g);
        createLayer(o.blackLayer, 0x500, 0x2d0);
        fillLayer(o.blackLayer, 0xff000000u);
        o.black = 0;
        o.t = g.now();
        o.sub = 10;
        if (g.tracing()) g.trace("movie view: movie " + std::to_string(o.hover));
        return;
    }
    if (o.title != 0 && o.latch) {
        playOk(g);
        o.t = g.now();
        o.sub = 5;
    }
    if (o.exit != 0 && o.latch) {
        playOk(g);
        o.t = g.now();
        o.sub = 5;
    }
    o.latch = 0;
    if (g.input().right) {
        playCancel(g);
        g.clearInput();
        o.title = 0;
        o.exit = 1;
        o.t = g.now();
        o.sub = 5;
    }
}

// The menu BGM by the title variant (config + 0xd2: 0 the first, 1 the second, else Hiver's third), as the movie view's 0xd and
// the ending view's 0x14 start it: stop and free, a new object, Play(1), the config BGM volume.
void playMenuBgm(Game& g) {
    const ViewDll& d = dllOf(g.volume());
    const uint8_t variant = g.configByte(0xd2);
    uint32_t name = d.menuBgm0;
    if (variant != 0) name = variant == 1 || g.volume() != Volume::Hiver ? d.menuBgm1 : d.menuBgm2;
    g.sound.playBgm(g, g.dllString(name), true);
}

void movieFrame(Game& g) {
    // FUN_100397d0.
    MovieView& o = g.views.movie;
    MovieState& mv = g.misc.viewMovie;
    switch (o.sub) {
    case 0:
        movieSetup(g, o);
        [[fallthrough]];
    case 1:
        if (fadeIn(g, o.t, o.fade, true)) o.sub = 2;
        break;
    case 2: movieMain(g, o); break;
    case 3:
        if (fadeOut(g, o.t, o.fade)) o.sub = 4;
        break;
    case 4: backToExtras(g); break;
    case 5:
        // FUN_1003a260.
        if (flashStep(g, o.t, o.flash) < 180 && !leftCtrlOrSkip(g)) break;
        g.clearInput();
        if (o.title != 0) {
            o.t = g.now();
            o.sub = 6;
        }
        if (o.exit != 0) {
            setSlotVisible(g, kMenuSlot, true);
            o.t = g.now();
            o.sub = 3;
        }
        break;
    case 6: returnToTitle(g, TitleReturn::View); break;  // FUN_10036a00
    case 10: {
        // FUN_1003a3e0: the black over 2000 ms; a left click or Ctrl ends it (not the skip byte).
        o.black = step255(g.now() - o.t, 2000);
        if (o.black < 0xff && !g.input().left && !g.input().ctrl) break;
        o.black = 0xff;
        g.clearInput();
        g.sound.releaseBgm(g);
        // An old movie layer is stopped ("Stop", 1003a494) and destroyed (1003a49d). The new one: L"Movie" in
        // buffering mode 3, L"Sakaki" in 1..2; the movie file by the button; filled 0; hidden.
        mv.layer.reset();
        mv.playing = false;
        createLayer(mv.layer, 0x20, 0x20);
        // Movie.dll's InstantiationLayer (M:0x100036e0) makes a new movie object. Guess: its "complete" latch
        // (+0x14), never written before IsComplete, starts 0 (heap memory; any value but 1 reads as not complete,
        // CMP EAX,1 at 1003a5fe). No graph yet: GetDuration's 0.0 until SetImage builds one.
        mv.complete = false;
        mv.graphDuration = 0;
        const std::string path = g.dllWideString(o.hover == 1 ? kMovie1 : kMovie2);
        loadMovieLayer(g, mv.layer, path);  // Movie.dll's SetImage: OpenStream, the picture's size (ops_misc.cpp)
        fillLayer(mv.layer, 0);
        mv.number = o.hover;
        mv.shown = false;
        o.sub = 0xb;
        break;
    }
    case 0xb:
        // FUN_1003a540, each call only on a non-null layer: "Play" (M:0x10003955, IMediaControl::Run), "SetPosition"
        // 0 (M:0x10003bcb, a seek to stream time 0), "GetDuration" (M:0x10003b09, whole seconds chopped, 0 without a
        // graph; 0 with a null layer too, 1003a580) into +0x3c, which nothing reads; shown.
        mv.playing = true;
        mv.position = 0;
        o.duration = mv.layer.exists ? mv.graphDuration : 0;
        mv.shown = true;
        o.sub = 0xc;
        break;
    case 0xc:
        // FUN_1003a5c0: "GetPosition" (M:0x10003b6a) into +0x40 (the player keeps it; 0 with a null layer, 1003a5cd);
        // "IsComplete" (M:0x10003c3f, one graph event, the latch compared with 1), a right click or Ctrl ends it (a
        // left click does not).
        o.position = mv.layer.exists ? mv.position : 0;
        if (!(mv.layer.exists && mv.complete) && !g.input().right && !g.input().ctrl) break;
        g.clearInput();
        mv.playing = false;  // "Stop" (M:0x1000398a); the texture keeps the last picture
        g.setTransitionType(0);
        g.beginTransition(1000);
        mv.layer.reset();
        mv.shown = false;
        o.sub = 0xd;
        break;
    case 0xd:
        // FUN_1003a680: a right click, Ctrl or skip ends the transition at once; otherwise it waits for it. Then the
        // menu BGM again (it was freed in 10).
        if (rightCtrlOrSkip(g)) {
            g.endTransition();
            g.clearInput();
        } else if (!g.transitionDone()) {
            break;
        }
        playMenuBgm(g);
        o.t = g.now();
        o.sub = 0xe;
        break;
    case 0xe:
        // FUN_1003a910: the black fades out over 1000 ms (255 + (t - now) * 255 / 1000).
        o.black = 0xff + static_cast<int32_t>((o.t - g.now()) * 255u) / 1000;
        if (o.black > 0 && !rightCtrlOrSkip(g)) break;
        o.black = 0;
        g.clearInput();
        o.hover = 0;
        o.blackLayer.reset();
        o.sub = 2;
        break;
    default: break;
    }
}

void movieDraw(Game& g, MovieView& o) {
    // FUN_100398d0.
    if (o.parts.exists) {
        const int32_t a = slotAlpha(g, kViewSlot);
        for (ViewRect& r : o.buttons) drawLayerXYWHAlpha(g, o.parts, r.l, r.t, 0x5f, 0x23, 0, 0, 0x5f, 0x23, a);
        if (o.hover != 0) {
            const ViewRect& r = o.buttons[static_cast<size_t>(o.hover - 1)];
            drawLayerXYWHAlpha(g, o.parts, r.l, r.t, 0x5f, 0x23, 0x62, 0, 0x5f, 0x23, a);
        }
        if (o.exit != 0 && o.sub <= 2)
            drawLayerXYWHAlpha(g, o.parts, o.exitRect.l, o.exitRect.t, 0x25, 0x23, 0x78, 0x26, 0x25, 0x23, a);
        if (o.title != 0 && o.sub <= 2)
            drawLayerXYWHAlpha(g, o.parts, o.titleRect.l, o.titleRect.t, 0x75, 0x23, 0, 0x26, 0x75, 0x23, a);
        if (o.sub == 5) {
            // FUN_1003a360, at the flash's alpha.
            if (o.exit != 0)
                drawLayerXYWHAlpha(g, o.parts, o.exitRect.l, o.exitRect.t, 0x25, 0x23, 0x78, 0x4a, 0x25, 0x23, o.flash);
            if (o.title != 0)
                drawLayerXYWHAlpha(g, o.parts, o.titleRect.l, o.titleRect.t, 0x75, 0x23, 0, 0x4a, 0x75, 0x23, o.flash);
        }
    }
    drawLayerXYWHAlpha(g, o.blackLayer, 0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0, o.black);
    const MovieState& mv = g.misc.viewMovie;
    if (o.sub == 0xc && mv.layer.exists && mv.shown) {
        // DrawLayer(frame, +0x114) (10039a6b): the layer's position and its size, the one SetImage left
        // (loadMovieLayer: the picture's, 1280 x 720 for both movies), as op b2's draw.
        LayerSource src;
        src.kind = LayerSource::Kind::Movie;
        src.movie = mv.number;
        src.width = mv.layer.width;
        src.height = mv.layer.height;
        g.drawLayer(src, mv.layer.x, mv.layer.y, mv.layer.width, mv.layer.height, 0, 0, mv.layer.width,
                    mv.layer.height, mv.layer.alpha);
    }
}

// --- The ending view (0x23; sh DAT_10b2b514) and the ending replay ---------------------------------------------

// The list's geometry (screen-extras-b.md 4.2): sp 7 in columns of 4 (x, y, w, h); se 10 in columns of 5; sa / sh 8
// in columns of 4.
int endingCount(Volume v) { return v == Volume::Printemps ? 7 : v == Volume::Ete ? 10 : 8; }
int endingRows(Volume v) { return v == Volume::Ete ? 5 : 4; }

void createEnding(Game& g) {
    // Inline (sh 1000b892..1000b8d0): byte 0 / +1, +0x160, +0x164, +0x18, +0x1c, +4, +0xc and bytes +0x14..+0x17
    // zeroed (sp also +2, +8, +0x10).
    g.views.ending = EndingView{};
    g.views.ending.exists = true;
}

// The exit pass (sh 1000bc18..1000bc3b): DestroyLayer(+0x160), delete.
void destroyEnding(Game& g) { g.views.ending = EndingView{}; }

void endingSetup(Game& g, EndingView& e) {
    // sh FUN_10037030 (sp FUN_1002f0f0, se FUN_10031b60, sa FUN_10031f70).
    const Volume v = g.volume();
    const ViewDll& d = dllOf(v);
    // Slot 11 at alpha 0 (sh 100370f0; sp does not write it).
    loadViewSlot(g, kViewSlot, g.dllWideString(d.endingBase), v != Volume::Printemps, 0);
    loadParts(g, e.parts, d.endingParts);
    const int rows = endingRows(v);
    for (int i = 0; i < endingCount(v); ++i) {
        const int32_t col = i / rows, row = i % rows;
        ViewRect& r = e.items[static_cast<size_t>(i)];
        if (v == Volume::Printemps) r = rect(0x16d + col * 0x132, 0xd0 + row * 0x3d, 0xf4, 0x30);  // x, y, w, h
        else if (v == Volume::Ete) r = rect(0x16d + col * 0x132, 0xd0 + row * 0x3d, 0x261 + col * 0x132, 0x100 + row * 0x3d);
        else r = rect(0x175 + col * 0x132, 0xd8 + row * 0x3d, 0x259 + col * 0x132, 0xf8 + row * 0x3d);
    }
    const bool low = v == Volume::Automne || v == Volume::Hiver;  // sa / sh one pixel higher
    e.titleRect = rect(0x411, low ? 0x289 : 0x28a, 0x486, low ? 0x2ac : 0x2ad);
    e.exitRect = rect(0x4aa, low ? 0x289 : 0x28a, 0x4cf, low ? 0x2ac : 0x2ad);
    if (v != Volume::Printemps && g.viewFlag2) {
        // Back from a replay (sh 100371e1..10037302): slot 10 made again with the menu base, alpha 255, hidden (the
        // replay cleared the slots).
        loadViewSlot(g, kMenuSlot, g.dllWideString(d.menuBase), true, 0xff);
        setSlotVisible(g, kMenuSlot, false);
    }
    e.t = g.now();
    e.sub = 1;
}

void endingMainPrintemps(Game& g, EndingView& e) {
    // sp FUN_1002f340: the list is only shown; no item test, no click.
    e.prevHover = e.hover;
    e.prevTitle = e.title;
    e.prevExit = e.exit;
    e.title = inRect(g, e.titleRect) ? 1 : 0;
    e.exit = inRect(g, e.exitRect) ? 1 : 0;
    if (g.input().left) {
        g.clearInput();
        e.latch = 1;
    }
    if (e.title != 0 && e.latch) {
        playOk(g);
        e.sub = 5;  // t not restamped (1002f46f)
    }
    if (e.exit != 0 && e.latch) {
        playOk(g);
        e.t = g.now();
        e.sub = 5;
    }
    e.latch = 0;
    if (g.input().right) {
        playCancel(g);
        g.clearInput();
        e.exit = 1;
        e.title = 0;
        e.t = g.now();
        e.sub = 5;
    }
}

void endingMain(Game& g, EndingView& e) {
    // sh FUN_100373f0 (se FUN_10031f30, sa FUN_10032330).
    const bool h = g.volume() == Volume::Hiver;
    e.prevTitle = e.title;
    e.prevExit = e.exit;
    e.prevHover = e.hover;
    e.hover = 0;
    for (int i = 0; i < endingCount(g.volume()); ++i) {
        if (inRect(g, e.items[static_cast<size_t>(i)])) {
            e.hover = static_cast<int8_t>(i + 1);
            break;
        }
    }
    e.title = inRect(g, e.titleRect) ? 1 : 0;
    e.exit = inRect(g, e.exitRect) ? 1 : 0;
    if (g.input().left) {
        g.clearInput();
        e.latch = 1;
    }
    if (e.title != 0 && e.latch) {
        playOk(g);
        e.t = g.now();
        e.sub = 5;
    }
    if (e.exit != 0 && e.latch) {
        playOk(g);
        e.t = g.now();
        e.sub = 5;
    }
    if (e.hover != 0 && endingFlagByte(g, e.hover) != 0 && e.latch) {
        // An unlocked ending (10037669..10037884): the click sound, the input cleared, the BGM stopped and freed,
        // overlay slots 0..9 cleared (10 and 11 stay), a 1000 ms transition, sub-state 10.
        playOk(g);
        g.clearInput();
        g.sound.releaseBgm(g);
        for (size_t s = 0; s < 10; ++s) g.clearOverlay(s);
        if (h) {
            g.interp().replay = 1;  // 10037856
            e.latch = 0;            // 1003785e
        }
        g.setTransitionType(0);
        g.beginTransition(1000);
        e.sub = 10;
        if (g.tracing()) g.trace("ending view: replay of ending " + std::to_string(e.hover));
        return;
    }
    e.latch = 0;
    if (g.input().right) {
        playCancel(g);
        g.clearInput();
        e.exit = 1;
        e.title = 0;
        e.t = g.now();
        e.sub = 5;
    }
}

void endingStartReplay(Game& g, EndingView& e) {
    // sh FUN_10038050 (se FUN_10032d40, sa FUN_10033250): the interpreter reset, the BGM stopped and freed, the parts
    // destroyed, replay mode and view flag 1, slot 11 cleared, the ending's script loaded, state 2 (it runs from its
    // first instruction).
    g.resetInterpreter();
    g.sound.releaseBgm(g);
    e.parts.reset();
    if (g.volume() == Volume::Hiver) {
        g.clearInput();  // 100380b4..100380d2
        e.latch = 0;
    }
    g.interp().replay = 1;  // sh 100380dd, se 10032da8, sa 100332b8
    g.viewFlag1 = 1;
    g.clearOverlay(kViewSlot);
    g.loadScript(tableString(g, dllOf(g.volume()).endings, e.hover));  // sh 100380f3..10038104
    g.setState(states::Run);
}

void endingBackFromReplay(Game& g, EndingView& e) {
    // sh FUN_10038120 (se FUN_10032df0, sa FUN_10033300): the view shows at once under the black, which fades out
    // over 1000 ms.
    e.fade = step255(g.now() - e.t, 1000);
    g.fadeLayer.alpha = 0xff - e.fade;  // S+0x414
    setSlotAlpha(g, kViewSlot, 0xff);
    if (e.fade <= 0xff && !leftCtrlOrSkip(g)) return;  // ends past 255 (JG)
    g.clearInput();
    e.fade = 0xff;
    g.clearFadeLayer();  // DestroyLayer(S+0x410), S+0x414 = 0
    g.viewFlag2 = 0;
    // Slot 0 = the title base by the title variant (sh 0 base, 1 base2, else base3; se / sa 0 base, else base2),
    // alpha 255; its x / y not written.
    const ViewDll& d = dllOf(g.volume());
    const uint8_t variant = g.configByte(0xd2);
    uint32_t base = d.titleBase;
    if (variant != 0) base = variant == 1 || g.volume() != Volume::Hiver ? d.titleBase2 : d.titleBase3;
    loadViewSlot(g, 0, g.dllWideString(base), true, 0xff);
    playMenuBgm(g);
    for (size_t s = 0; s < 10; ++s) setSlotVisible(g, s, false);
    e.sub = 2;
}

void endingFrame(Game& g) {
    // sh FUN_10036de0 (byte table 0x10036ec8); sp FUN_1002ef80 (0..6 only).
    EndingView& e = g.views.ending;
    const bool sp = g.volume() == Volume::Printemps;
    switch (e.sub) {
    case 0:
        endingSetup(g, e);
        [[fallthrough]];
    case 1:
        // sh FUN_10037320: back from a replay (view flag 2) skips the fade-in. The fade-in's end does not restamp t
        // (sp's does, 1002f331).
        if (!sp && g.viewFlag2) {
            e.t = g.now();
            e.sub = 0x14;
            break;
        }
        if (fadeIn(g, e.t, e.fade, sp)) e.sub = 2;
        break;
    case 2:
        if (sp) endingMainPrintemps(g, e);
        else endingMain(g, e);
        break;
    case 3:
        if (fadeOut(g, e.t, e.fade)) e.sub = 4;
        break;
    case 4: backToExtras(g); break;
    case 5:
        // sh FUN_10037ad0 (sp FUN_1002f740).
        if (flashStep(g, e.t, e.flash) < 180 && !leftCtrlOrSkip(g)) break;
        g.clearInput();
        if (e.title != 0) {
            e.t = g.now();
            e.sub = 6;
        }
        if (e.exit != 0) {
            setSlotVisible(g, kMenuSlot, true);
            e.t = g.now();
            e.sub = 3;
        }
        break;
    case 6:
        if (sp) {
            returnToTitle(g, TitleReturn::View);  // sp FUN_10031880, the views' copy
            break;
        }
        // sh FUN_10037c50 sets sub-state 7 (10037f66) and FUN_10037f70 runs in the same frame; the title restore
        // holds both.
        e.sub = 7;
        returnToTitle(g, TitleReturn::EndingView);
        break;
    case 7:
        // sh FUN_10037f70 alone (byte table 0x10036ec8 entry 7 -> 10036e68; se FUN_10032c70 at 100319ac, sa
        // FUN_10033180 at 10031d9c; sp has no sub-state 7). Never reached: sub-state 6 runs it in the frame that sets
        // 7, and its state 1 makes the exit pass free the object. Kept as the code has it: slots 10..13 cleared
        // (10037f71..10037f94), view flag 1, I+0x27b8 and I+0x1b0 = 1, state 1 (10037fa7..10037fb9).
        if (sp) break;
        for (size_t s : {size_t{10}, size_t{11}, size_t{12}, size_t{13}}) g.clearOverlay(s);
        g.viewFlag1 = 1;
        g.interp().openedInGame = 1;
        g.interp().replay = 1;
        g.setState(states::Title);
        break;
    case 10:
        if (sp) break;
        // sh FUN_10037fe0: slot 11 at 0 while the transition runs; a left click, Ctrl or skip ends it.
        setSlotAlpha(g, kViewSlot, 0);
        if (leftCtrlOrSkip(g)) {
            g.endTransition();
            g.clearInput();
        }
        if (g.transitionDone()) e.sub = 0xb;
        break;
    case 0xb:
        if (!sp) endingStartReplay(g, e);
        break;
    case 0x14:
        if (!sp) endingBackFromReplay(g, e);
        break;
    default: break;
    }
}

void endingDraw(Game& g, EndingView& e) {
    // sh FUN_10036ee0 (se FUN_10031a30, sa FUN_10031e20); sp FUN_1002f040. Nothing without the parts picture.
    if (!e.parts.exists) return;
    const Volume v = g.volume();
    const int32_t a = slotAlpha(g, kViewSlot);
    if (v == Volume::Printemps) {
        // Exit and title hovers in every sub-state (row 200), then the unlocked labels at the "rects" (x, y, w, h).
        if (e.exit != 0)
            drawLayerXYWHAlpha(g, e.parts, e.exitRect.l, e.exitRect.t, 0x25, 0x23, 0x78, 200, 0x25, 0x23, a);
        if (e.title != 0)
            drawLayerXYWHAlpha(g, e.parts, e.titleRect.l, e.titleRect.t, 0x75, 0x23, 0, 200, 0x75, 0x23, a);
        for (int i = 0; i < 7; ++i) {
            if (!endingFlagByte(g, i + 1)) continue;  // sp 0x1006fea4 + i
            const ViewRect& r = e.items[static_cast<size_t>(i)];
            drawLayerXYWHAlpha(g, e.parts, r.l, r.t, r.r, r.b, (i / 4) * 0xf4, (i % 4) * 0x30, r.r, r.b, a);
        }
        return;
    }
    const int rows = endingRows(v);
    const int32_t off = v == Volume::Ete ? 0 : 8;  // sa / sh draw from 8 left of and above the rect
    const int32_t titleRow = v == Volume::Ete ? 0xfa : 0xc8, pressedRow = v == Volume::Ete ? 0x11e : 0xec;
    // The labels of the unlocked endings (sh FUN_10037a40); a locked one leaves the base picture's placeholder.
    for (int i = 0; i < endingCount(v); ++i) {
        if (!endingFlagByte(g, i + 1)) continue;
        const ViewRect& r = e.items[static_cast<size_t>(i)];
        drawLayerXYWHAlpha(g, e.parts, r.l - off, r.t - off, 0xf4, 0x30, (i / rows) * 0xf4, (i % rows) * 0x30, 0xf4,
                           0x30, a);
    }
    // The hovered ending glows only when it is unlocked (sh 10036f10).
    if (e.hover != 0 && endingFlagByte(g, e.hover) != 0) {
        const int i = e.hover - 1;
        const ViewRect& r = e.items[static_cast<size_t>(i)];
        drawLayerXYWHAlpha(g, e.parts, r.l - off, r.t - off, 0xf4, 0x30, 0x1ea + (i / rows) * 0xf4, (i % rows) * 0x30,
                           0xf4, 0x30, a);
    }
    if (e.exit != 0 && e.sub <= 2)
        drawLayerXYWHAlpha(g, e.parts, e.exitRect.l, e.exitRect.t, 0x25, 0x23, 0x78, titleRow, 0x25, 0x23, a);
    if (e.title != 0 && e.sub <= 2)
        drawLayerXYWHAlpha(g, e.parts, e.titleRect.l, e.titleRect.t, 0x75, 0x23, 0, titleRow, 0x75, 0x23, a);
    if (e.sub == 5) {
        // sh FUN_10037bd0, at the flash's alpha.
        if (e.exit != 0)
            drawLayerXYWHAlpha(g, e.parts, e.exitRect.l, e.exitRect.t, 0x25, 0x23, 0x78, pressedRow, 0x25, 0x23,
                               e.flash);
        if (e.title != 0)
            drawLayerXYWHAlpha(g, e.parts, e.titleRect.l, e.titleRect.t, 0x75, 0x23, 0, pressedRow, 0x75, 0x23,
                               e.flash);
    }
}

}  // namespace

void registerScreenViews(Registry& r, Volume v) {
    // The state switch calls a view's frame function only while its object exists (sh 1000b000..1000b063).
    r.state(kMusic, [](Game& g) {
        if (g.views.music.exists) musicFrame(g);
    });
    r.object(kMusic, ScreenObject{[](const Game& g) { return g.views.music.exists; }, createMusic, destroyMusic});
    r.state(kVoice, [](Game& g) {
        if (g.views.voice.exists) voiceFrame(g);
    });
    r.object(kVoice, ScreenObject{[](const Game& g) { return g.views.voice.exists; }, createVoice, destroyVoice});
    const uint8_t movie = stateFor(v, StateKind::MovieView);
    if (movie != kNoState) {
        r.state(movie, [](Game& g) {
            if (g.views.movie.exists) movieFrame(g);
        });
        r.object(movie, ScreenObject{[](const Game& g) { return g.views.movie.exists; }, createMovie, destroyMovie});
    }
    r.state(kEnding, [](Game& g) {
        if (g.views.ending.exists) endingFrame(g);
    });
    r.object(kEnding, ScreenObject{[](const Game& g) { return g.views.ending.exists; }, createEnding, destroyEnding});

    // The draw switch (sh 1000b3d1..1000b406): each view while its state holds and its object exists.
    r.screen([movie](Game& g) {
        const uint8_t s = g.state();
        if (s == kMusic && g.views.music.exists) musicDraw(g, g.views.music);
        else if (s == kVoice && g.views.voice.exists) voiceDraw(g, g.views.voice);
        else if (movie != kNoState && s == movie && g.views.movie.exists) movieDraw(g, g.views.movie);
        else if (s == kEnding && g.views.ending.exists) endingDraw(g, g.views.ending);
    });
}

}  // namespace nyan::ig
