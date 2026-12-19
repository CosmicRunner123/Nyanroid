// Script.dll's save and load screens (step 6; the saveload agent's file): states 0xa and 0xb. Private notes
// innocentgrey-trace/screen-save-load.md; the shared interfaces in step6-interfaces.md. Addresses are Hiver's (sh)
// unless a game is named; Printemps (sp), Ete (se) and Automne (sa) are given where they differ. The two screens are
// one code shape with the fields at different offsets (SaveLoadScreen); `load` picks the load screen's ways.

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/ig/fault.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/screens.hpp"
#include "nyan/ig/state_text.hpp"

namespace nyan::ig {

namespace {

constexpr double kPi = 3.141592653589793;  // sh 0x1006e268, sp 0x10063290 (180.0 / 255.0 at 0x10070bf0 / 0x10070bf8)

// The pictures both screens load (sub-state 0: sh save FUN_10018600 / load FUN_1000d4e0, sp FUN_10015b40 /
// FUN_1000c930, se FUN_10015240 / FUN_1000cc40, sa FUN_10015630 / FUN_1000ce70; each name wsprintfW'd through "%s"),
// wide strings of the player's Script.dll: the save and load base pictures (overlay slot 10), the slot frames, the
// digits, the file numbers, the chapter strips and the dialog panel.
struct Pictures {
    uint32_t saveBase, loadBase, frames, day, file, chapter, panel;
};

Pictures pictures(Volume v) {
    switch (v) {
    case Volume::Printemps:
        return {0x1006482c, 0x10063a24, 0x10063a50, 0x10063a74, 0x10063a94, 0x10063ab4, 0x10063adc};
    case Volume::Ete:
        return {0x10068860, 0x10067b68, 0x10067b94, 0x10067bb8, 0x10067bd8, 0x10067bf8, 0x10067c20};
    case Volume::Automne:
        return {0x100697d0, 0x10068adc, 0x10068b08, 0x10068b2c, 0x10068b4c, 0x10068b6c, 0x10068b94};
    case Volume::Hiver:
        break;
    }
    return {0x1006fd54, 0x1006ebc8, 0x1006ebf4, 0x1006ec18, 0x1006ec38, 0x1006ec58, 0x1006ec80};
}

// The slot text's colour (+0x1d4; sh 1001974a, sp 10016d3a, se 100162ba, sa 100166aa; the load copies the same).
uint32_t slotColour(Volume v) {
    switch (v) {
    case Volume::Printemps: return 0x387c70;
    case Volume::Ete: return 0xf88a92;
    case Volume::Automne: return 0x8e7cc8;
    case Volume::Hiver: break;
    }
    return 0x69adf8;
}

// Where the cache holds the line (the serializer's copy of I+0x524) and the op b8 byte (I+0x1e6, sp I+0x1be).
size_t textOffset(Volume v) { return v == Volume::Printemps ? 0xc85 : 0x685; }
size_t chapterOffset(Volume v) { return v == Volume::Printemps ? 0x314df : 0x3116f; }

// --- The rectangles (the constructors: sh save FUN_10017c30, load FUN_1000ca30) ---------------------------------

struct Rect {
    int32_t l, t, r, b;
};

// PtInRect: left and top inside, right and bottom outside.
bool hit(const Rect& r, int x, int y) { return x >= r.l && x < r.r && y >= r.t && y < r.b; }

// Slot i: two columns of five.
Rect slotRect(int i) {
    const int32_t x = 0x56 + (i / 5) * 0x229, y = 0x26 + (i % 5) * 0x67;
    return {x, y, x + 0x228, y + 0x66};
}

// Page button i, 0..9 (the hit test's loop and the hovered page's draw).
Rect pageRect(int i) {
    const int32_t x = 0x3b1 + 0x19 * i;
    return {x, 0x245, x + 0x14, 0x259};
}

constexpr Rect kYes{0x20f, 0x17b, 0x256, 0x19d};
constexpr Rect kNo{0x2aa, 0x17b, 0x2f1, 0x19d};
constexpr Rect kExit{0x4b5, 0x289, 0x4da, 0x2ac};

// The current page's button in the draw (save sh 10018407..10018435, sp 10015947..10015966, se 10015047..10015066,
// sa 10015437..10015456; load sh 1000d2c2..1000d2dd, sp 1000c737..1000c756, se 1000ca47..1000ca66, sa
// 1000cc77..1000cc96): the left and top of rect[page], read page * 16 bytes past the ten page rectangles (save
// +0x110; load sh +0x114, sp/se/sa +0x110) with no bound. Before those the object holds the ten slot rectangles,
// YES and NO, and after them EXIT, all constants from the constructor, so a page from -12 to 10 (only a config.dat
// edited by hand gives one outside 0..9) reads one of them.
std::optional<Rect> currentPageRect(int32_t page) {
    if (page >= 0 && page <= 9) return pageRect(page);
    if (page == 10) return kExit;
    if (page == -1) return kNo;
    if (page == -2) return kYes;
    if (page >= -12 && page <= -3) return slotRect(page + 12);
    // B (memory the binaries do not settle; the caller warns and draws nothing). Guess: further out the read lands
    // on the object's run-time fields (the timer and sub-state fields before
    // the rectangles; the slot walk's counters, the colour, the LOGFONT, the glide and the layer pointers after
    // them), some never written (padding bytes, the LOGFONT's face past its NUL, the glide fields before a glide),
    // then on heap memory past the object: values the binaries cannot give. Nothing is drawn.
    return std::nullopt;
}

// The file number of slot i on the page, i + page * 10 with the DLL's 32-bit wrap (LEA, 10018339..10018343).
int32_t fileNumber(const SaveLoadScreen& s, int32_t i) {
    return static_cast<int32_t>(static_cast<uint32_t>(i) + static_cast<uint32_t>(s.page) * 10u);
}

// --- Small pieces every sub-state uses -----------------------------------------------------------------------------

// t * k / d as the sub-states compute it: t = timeGetTime - start (unsigned), the product IMUL's (it wraps), the
// quotient the signed magic-constant division's (toward zero).
int32_t ramp(const Game& g, uint32_t start, int32_t k, int32_t d) {
    const uint32_t t = g.now() - start;
    return static_cast<int32_t>(t * static_cast<uint32_t>(k)) / d;
}

// What ends a fade at once: L, Ctrl, or config + 0xd0 (sh 0x1007b088, sp 0x1006fe28: "skip animations").
bool hurried(Game& g) { return g.input().left || g.input().ctrl || g.configByte(0xd0) != 0; }

void playSe(Game& g, SystemSe which) { g.sound.playSystemSe(g, systemSeName(g, which)); }

void warnOnce(Game& g, const std::string& w) {
    auto& ws = g.diagnostics().warnings;
    if (std::find(ws.begin(), ws.end(), w) == ws.end()) ws.push_back(w);
}

// The dialog's sub-states: Hiver put the SE wait at 1 and moved the rest up by one.
struct DialogSteps {
    int8_t fadeIn, open, fadeOut;
};
DialogSteps dialogSteps(Volume v) {
    if (v == Volume::Hiver) return {2, 3, 4};
    return {1, 2, 3};
}

// Hiver's stash in both constructors (save 10017e67 / 10017e94, load 1000cc05 / 1000cc32): opened from the choice
// (7) or the search (0x25), skip and auto are kept in I+0x27bb / +0x27bc and turned off, so that the per-frame
// draw's click cancel (game.cpp drawFrame) does not eat the screen's clicks.
void stashModes(Game& g) {
    const uint8_t from = g.returnState();
    if (from != 0x25 && from != states::Choice) return;
    Interpreter& in = g.interp();
    in.stashedSkip = in.skip;
    in.stashedAuto = in.autoMode;
    in.skip = 0;
    in.autoMode = 0;
}

// Their way back (save sub 3 100193b4.., load sub 3 1000e2e3..): the stashed modes put back.
void restoreModes(Game& g) {
    const uint8_t from = g.returnState();
    if (from != 0x25 && from != states::Choice) return;
    Interpreter& in = g.interp();
    in.skip = in.stashedSkip;
    in.autoMode = in.stashedAuto;
}

// --- The slot text -------------------------------------------------------------------------------------------------

// The ruby skipper (sh FUN_1000e660, sp FUN_10016c60, se FUN_100161e0, sa FUN_100165d0; the four are the same code),
// called at the second '<' with the walk's position cut to a byte: strlen of the rest of the line, a stack buffer
// at ESP after `SUB ESP,0x184` whose first 0x100 bytes are zeroed and the rest of the line copied over them
// (1000e68e..1000e6af), then a scan for '>' with a byte counter (1000e6c6..1000e6d3). Returns (counter + 1 + pos)
// as a byte (1000e6dd..1000e6e8; the caller's MOVZX).
int32_t skipRuby(const Bytes& blob, size_t at, int32_t pos) {
    size_t length = 0;
    while (at + length < blob.size() && blob[at + length] != 0) ++length;
    uint8_t window[0x100] = {};
    for (size_t k = 0; k < length && k < sizeof window; ++k) window[k] = blob[at + k];
    uint8_t i = 0;
    if (window[0] != '>') {
        do {
            ++i;
            // With no '>' in the 256 bytes the counter wraps and the scan never ends (1000e6c6..1000e6d3; sp, se, sa the
            // same code): the frame thread spins with no fault, so the frame never ends and the window keeps its last
            // picture (fault.hpp FrameHang). The copy before it is bounded by the line (B when it reaches past the
            // stack's top first: the stack's layout decides; not modelled).
            if (i == 0)
                throw FrameHang("save slot text: a second '<' with no '>' after it: Script.dll's ruby skip loops for "
                                "ever inside the frame (sh 0x1000e6c6..0x1000e6d3)");
        } while (window[i] != '>');
    }
    // The buffer is 0x180 bytes: the stack cookie (__security_cookie XOR ESP) sits right after it (stored at
    // [ESP + 0x180] 1000e66d, checked 1000e6ea..1000e6f3; sp 10016c6d, se 100161ed, sa 100165dd). The copy is memcpy of
    // the strlen bytes, no NUL (1000e6af), so a longer rest of the line writes its bytes 0x180.. over the cookie.
    // A: 0x184 bytes or more replace the whole cookie with the line's bytes, and __security_check_cookie (0x100513ff)
    // goes to __report_gsfailure (0x10057bfb), which calls TerminateProcess: the game ends (unless those four bytes
    // equal the process's random cookie, a 2^-32 chance). B: 0x181..0x183 bytes replace one to three of its bytes,
    // which the line's bytes match by chance (1 in 256 for one byte) as the random cookie has it: the game may run on.
    if (length >= 0x184)
        throw ProcessEnd("save slot text: the line after its second '<' overruns the ruby skip's stack buffer over "
                         "the whole stack cookie: the CRT's check (__report_gsfailure, TerminateProcess) ends the "
                         "game");
    if (length > 0x180)
        fail("save slot text: the line after its second '<' overruns the ruby skip's stack buffer into part of the "
             "stack cookie; whether the CRT's check ends the game depends on the random cookie");
    return static_cast<uint8_t>(static_cast<uint8_t>(i + 1) + (pos & 0xff));
}

// The slot loader's text: the walk drawn into the slot's text layer with the screen's pen and colour.
void slotText(Game& g, SaveLoadScreen& s, SaveLoadSlot& slot, const Bytes& blob) {
    s.colour = slotColour(g.volume());
    walkSlotText(s, blob, textOffset(g.volume()), [&](std::string_view unit) {
        appendText(g, slot.text, s.colour, s.penX, s.penY, unit);  // sh 1001981b..10019845
    });
}

// --- The slot loader (save sh FUN_100194a0, load FUN_1000e3d0; sp 100169e0 / 1000d640, se 10015f60 / 1000d9e0,
// sa 10016350 / 1000dc10) --------------------------------------------------------------------------------------------

void loadSlots(Game& g, SaveLoadScreen& s, bool load) {
    const Volume v = g.volume();
    const size_t blobSize = saveBlobSize(v);
    for (int i = 0; i < 10; ++i) {
        SaveLoadSlot& slot = s.slots[static_cast<size_t>(i)];
        // The cache memset, the thumbnail and text layers destroyed; (load) the valid flag 0.
        slot = SaveLoadSlot{};
        if (load) s.valid[static_cast<size_t>(i)] = 0;
        // OpenStream(save/savedata%02d.dat, 1) with i + page * 10, the size tests and the reads: save_data.cpp's.
        const SaveSlot file = readSaveSlot(g, fileNumber(s, i));
        // The cache global as the reader leaves it (zeroed, then the file's blob when good), kept past the screen's
        // life (globals.cpp: a store of the script's reaches it).
        g.globals.slotCache(load)[static_cast<size_t>(i)] = file.blob;
        if (!file.opened) continue;
        // CreateLayer(0x8e, 0x8e) (load 0x72 x 0x55): a file that opens but is short keeps this blank layer, so its
        // date and chapter are drawn from the zeroed cache ("000.00.00 00:00:00", strip 0) with no text.
        slot.thumbnail = true;
        slot.thumbnailWidth = load ? 0x72 : 0x8e;
        slot.thumbnailHeight = load ? 0x55 : 0x8e;
        if (!file.valid) continue;
        // LoadImageLayerFromStream (Himorogi 0x10005f30): the file read whole into an HGLOBAL, a GDI+ Bitmap made
        // from it, the layer resized to the bitmap's size (vtbl +0x30, 0x10006021) and the bitmap drawn in through
        // the layer's "GetDC" / "DeleteDC"; with no DC, "SetImage" hands the file's bytes to the layer instead
        // (0x10006098..0x100060b5). A picture GDI+ cannot read sizes the layer 0 x 0 (GdipGetImageWidth / Height
        // fail and leave 0), so it draws nothing, as the blank layer kept here draws nothing. Guess: what
        // SetImage makes of a picture GDI+ cannot read but D3DX can (TGA, DDS) is not followed: the game writes
        // only BMPs, and decodeThumbnail reads BMP, PNG and JPEG.
        if (file.thumbnail) {
            slot.pixels = file.thumbnail;
            slot.thumbnailWidth = file.thumbnail->width;
            slot.thumbnailHeight = file.thumbnail->height;
        }
        // Read(cache, blob size): the date words and the chapter byte the draw reads.
        const size_t dateAt = blobSize - 0xc;
        for (size_t k = 0; k < 6; ++k) {
            const size_t o = dateAt + 2 * k;
            slot.date[k] = o + 1 < file.blob.size() ? static_cast<uint16_t>(file.blob[o] | file.blob[o + 1] << 8) : 0;
        }
        const size_t c = chapterOffset(v);
        slot.chapter = c < file.blob.size() ? file.blob[c] : 0;
        // CreateLayer(L"D3D9Font", 0, 0, 0x14a, 0x16), FillRectLayer 0, +0x24(0, 0) (load (0x92, 0x208): no effect on
        // the XYWH draws), +0x3c(1), SetFont(the screen's LOGFONT), then the slot text.
        // The screen's own LOGFONT, copied by its constructor (create).
        slot.text = makeTextLayer(g, 0x14a, 0x16, s.font);
        slotText(g, s, slot, file.blob);
        if (load) s.valid[static_cast<size_t>(i)] = 1;
    }
}

// --- The objects -----------------------------------------------------------------------------------------------------

// The constructors (save sh FUN_10017c30, sp FUN_100151e0, se FUN_100148e0, sa FUN_10014cd0; load sh FUN_1000ca30,
// sp FUN_1000bfd0, se FUN_1000c2e0, sa FUN_1000c510): the fields zeroed, the page from config + 0x10aa0, the
// rectangles and the LOGFONT (LogFont::SaveSlot), and Hiver's stash. +0x10, +0x3c, +0x40 and +0x48 are left as
// operator new gave them; each is written before it is read.
void create(Game& g, SaveLoadScreen& s) {
    s = SaveLoadScreen{};
    s.exists = true;
    s.page = g.configDword(0x10aa0);
    // The LOGFONT (sh 1000caff / 10017cfc, sp 1000c08a / 100152ac, se 1000c39a / 100149ac, sa 1000c5ca / 10014d9c):
    // its face from the string as the run has left it (the older games' .add is writable).
    s.font = liveLogFont(g, LogFont::SaveSlot);
    if (g.volume() == Volume::Hiver) stashModes(g);
}

// The destructors (save sh FUN_10017ed0, sp FUN_10015420, se FUN_10014b20, sa FUN_10014f10; load sh FUN_1000cc70,
// sp FUN_1000c1a0, se FUN_1000c4b0, sa FUN_1000c6e0): every layer destroyed. Only the load screen's also clears
// overlay slot 10 (when it holds a layer); the save screen leaves its base picture there at alpha 0.
void destroy(Game& g, SaveLoadScreen& s, bool load) {
    s = SaveLoadScreen{};
    if (load) g.clearOverlay(10);
}

// --- Sub-state 0: the set-up ---------------------------------------------------------------------------------------

void loadPicture(Game& g, Layer& layer, uint32_t va) {
    createLayer(layer, 0x20, 0x20);
    loadImageLayer(g, layer, g.dllWideString(va));
}

void setUp(Game& g, SaveLoadScreen& s, bool load) {
    const Pictures p = pictures(g.volume());
    // Save only: GetFrameImage (10018603): the frame now finishing (the screen the save was opened over) is kept.
    if (!load) s.capture = g.getFrameImage();
    // Slot 10 = the base picture (save 10018660, load 1000d530): FUN_1000bcc0, CreateLayer(32 x 32) and
    // LoadImageLayer, dst / src w and h the picture's, the alpha 0, shown. Its x / y are not written.
    g.clearOverlay(10);
    g.loadOverlay(10, g.dllWideString(load ? p.loadBase : p.saveBase), g.overlays[10].dstX, g.overlays[10].dstY, 0);
    loadPicture(g, s.frames, p.frames);
    loadPicture(g, s.day, p.day);
    loadPicture(g, s.file, p.file);
    loadPicture(g, s.chapter, p.chapter);
    loadPicture(g, s.panel, p.panel);
    // Save only: +0x248 = CreateLayer(0x8e, 0x50), no picture and no fill.
    if (!load) {
        s.thumbnailLayer = true;
        s.thumbnailPixels = nullptr;
    }
    loadSlots(g, s, load);
    s.dialogAlpha = 0;
    s.dialogRamp = 0;
    s.start = g.now();
    s.sub = 1;
}

// --- Sub-state 1: the screen fades in (save sh FUN_100188d0, load FUN_1000d760) ----------------------------------

void fadeIn(Game& g, SaveLoadScreen& s, bool load) {
    if (!load && s.fade == 0) {
        // The first frame (or one less than 4 ms in): the frame layer drawn into +0x248 from the mapped frame rect
        // (GetMappedFrameRect, DrawLayerXYWH 1001890d). It holds the image of the latest frame a GetFrameImage asked
        // for (Game::frameLayerCapture): sub 0's (s.capture) once that frame has ended.
        // sp FUN_10015e10 first compares the scene's picture name (S+0x318d8) with 36 CG names and on a match draws
        // from layer +0x2a4 instead; +0x2a4 is only ever stored 0 (100151fa), so that path draws nothing and the
        // frame copy follows. It is left out.
        // With no pixels for the capture the layer keeps what it had. Guess: all zero at first. CreateLayer's
        // texture (D3D9Layer FUN_100027b0, Texture::Create: D3DXCreateTexture) is given no fill, so its first
        // contents are the driver's; on the PC GetFrameImage always has a frame, so only a host without frame
        // pixels gets here.
        if (auto pixels = captureThumbnail(g, g.frameLayerCapture())) s.thumbnailPixels = std::move(pixels);
    }
    s.fade = ramp(g, s.start, 255, 1000);
    g.overlays[10].alpha = s.fade;
    if (s.fade >= 255 || hurried(g)) {
        g.clearInput();
        s.fade = 255;
        g.overlays[10].alpha = 255;
        // Load only: opened from the title, the title's pictures in slots 0..9 hidden (vtbl +0x3c(0), 1000d7f0..).
        if (load && g.interp().openedInGame == 0) {
            for (size_t i = 0; i < 10; ++i) {
                if (g.overlayHeld(i, 0x3c, "SetVisible's read of [p + 0x3c]")) g.overlays[i].visible = false;
            }
        }
        s.sub = 2;
    }
}

// --- Sub-state 2: the slot page and the dialog (save sh FUN_100189b0, sp FUN_10015fe0, se FUN_100155f0, sa
// FUN_100159e0; load sh FUN_1000d820, sp 1000cc70, se 1000cf80, sa 1000d1b0) --------------------------------------

// YES on the save screen (sh 10018c31..10018d21, sp 10016280.., se 10015890.., sa 10015c80..).
void writeSave(Game& g, SaveLoadScreen& s) {
    Bytes blob = serializeState(g);
    stampSaveDate(g, blob);
    // A refused write changes nothing here: the screen goes on as if saved.
    writeSaveFile(g, fileNumber(s, s.slot - 1), s.thumbnailPixels, blob);
    loadSlots(g, s, false);  // the page read back from the files
    g.setConfigDword(0x10aa0, s.page);
    g.setConfigDword(0x10aa4, fileNumber(s, s.slot));
    g.writeConfig();  // sh FUN_10008890
}

// YES on the load screen, at the dialog's fade-out end (sh 1000dcd4..1000de4d).
void readSave(Game& g, SaveLoadScreen& s) {
    std::optional<Bytes> blob = readSaveBlob(g, fileNumber(s, s.slot - 1));
    // A missing or short file: back with the dialog still fading out, so the next frame ends the fade again and
    // tries again (the input cleared every frame).
    if (!blob) return;
    s.blob = std::move(*blob);
    // sp alone calls FUN_1000b540 between the slot clears and the reset: frees two objects (0x104a7154 / 0x104a7158)
    // under config + 0x155 (printempsFreeObjects), zeroes S+0..0x3bf, destroys the layer S+0x3c0 and zeroes the byte
    // S+0x3c4 (clearPrintempsTables, S's memory there); restoreSave's LoadPath::Screen.
    restoreSave(g, s.blob, LoadPath::Screen);
    s.dialog = 0;
    if (g.volume() == Volume::Hiver) {
        // +0x2b8 (destroyed first when set) = CreateLayer(0x500, 0x2d0), FillRectLayer(0xff000000), shown.
        createLayer(s.black, 0x500, 0x2d0);
        fillLayer(s.black, 0xff000000u);
        setLayerVisible(s.black, true);
    }
    s.start = g.now();
    s.sub = 10;
}

void slotPage(Game& g, SaveLoadScreen& s, bool load) {
    const bool sh = g.volume() == Volume::Hiver;
    const Input& in = g.input();
    s.slotPrev = s.slot;
    s.pageHoverPrev = s.pageHover;
    s.exitHoverPrev = s.exitHover;
    s.slot = 0;
    for (int i = 0; i < 10; ++i) {
        if (!hit(slotRect(i), in.x, in.y)) continue;
        // Load: only a slot holding a good file (file 00, the quick save, included).
        if (!load || s.valid[static_cast<size_t>(i)] != 0) s.slot = i + 1;
        break;
    }
    // Save: file 00 cannot be saved to from here (10018f69..10018f7a).
    if (!load && fileNumber(s, s.slot - 1) == 0) s.slot = 0;
    s.pageHover = 0;
    for (int i = 0; i < 10; ++i) {
        if (hit(pageRect(i), in.x, in.y)) {
            s.pageHover = i + 1;
            break;
        }
    }
    if (s.pageHover - 1 == s.page) s.pageHover = 0;
    s.exitHover = hit(kExit, in.x, in.y) ? 1 : 0;
    if (g.input().left) {
        // The three are tested one after another (only one can be hovered).
        g.clearInput();
        if (s.slot != 0) {
            // Hiver plays the check SE and waits for it (save 10019093, load 1000dfc5); the others go straight on.
            if (sh) playSe(g, SystemSe::Check);
            s.dialog = 1;
            s.buttonPrev = 0;
            s.button = 0;
            s.start = g.now();
        }
        if (s.pageHover != 0) {
            playSe(g, SystemSe::Ok);  // save 10019165, load 1000e097
            s.page = s.pageHover - 1;
            loadSlots(g, s, load);
            s.pageHoverPrev = 0;
            s.pageHover = 0;
        }
        if (s.exitHover != 0) {
            playSe(g, SystemSe::Cancel);  // save 10019238, load 1000e16a
            s.start = g.now();
            s.sub = 5;
        }
    } else if (g.input().right) {
        playSe(g, SystemSe::Cancel);  // save 10019285.., load 1000e235
        g.clearInput();
        s.start = g.now();
        s.sub = 5;
    }
}

void dialogFrame(Game& g, SaveLoadScreen& s, bool load) {
    const DialogSteps d = dialogSteps(g.volume());
    if (g.volume() == Volume::Hiver && s.dialog == 1) {
        // Hiver's wait for the check SE (save 100189e8, load 1000d860): FUN_10015d90 on the system SE object (no null
        // test), then the object stopped and freed. The input is not read meanwhile. A check SE that did not open has
        // no handle and never reports stopped: the dialog never opens. A: with no object FUN_10015d90's read of
        // [NULL + 0x18] (0x10015d90) is an access violation: the game ends.
        if (!g.sound.systemSeExists())
            g.crash("save / load dialog: the system SE object is gone while waiting for it: the read of [NULL + 0x18] "
                    "at 0x10015d90 is an access violation: the game ends");
        if (g.sound.systemSeFinished(g)) {
            g.sound.stopSystemSe(g);
            s.dialog = 2;
        }
        return;
    }
    if (s.dialog == d.fadeIn) {
        // 500 ms from the slot click (Hiver's SE wait included).
        s.dialogAlpha = ramp(g, s.start, 255, 500);
        s.dialogRamp = ramp(g, s.start, 64, 500);  // (t << 6) / 500
        if (s.dialogAlpha >= 255 || hurried(g)) {
            g.clearInput();
            s.dialogAlpha = 255;
            s.dialogRamp = 0x40;
            s.dialog = d.open;
            if (g.configByte(0xce) != 0) {
                // The cursor glide to YES's centre (config + 0xce, sh 0x1007b086), from where the cursor is.
                s.glideX = ((kYes.r - kYes.l) >> 1) + kYes.l;
                s.glideY = ((kYes.b - kYes.t) >> 1) + kYes.t;
                s.glideFromX = g.input().x;
                s.glideFromY = g.input().y;
                s.start = g.now();
                s.sub = 0x14;
            }
        }
        return;
    }
    if (s.dialog == d.open) {
        // The "previous" copy runs the other way in the two screens (save +0x34 = +0x38, load +0x30 = +0x2c);
        // nothing reads either.
        if (load) s.buttonPrev = s.button;
        else s.button = s.buttonPrev;
        const Input& in = g.input();
        s.button = hit(kYes, in.x, in.y) ? 1 : hit(kNo, in.x, in.y) ? 2 : 0;
        if (g.input().left) {
            // A click on neither is used up.
            g.clearInput();
            if (s.button == 1) {
                playSe(g, SystemSe::Ok);  // save 10018bc9, load 1000da49
                g.clearInput();
                if (!load) writeSave(g, s);  // the load reads at the fade-out's end
                s.start = g.now();
                s.dialog = d.fadeOut;
            } else if (s.button == 2) {
                playSe(g, SystemSe::Cancel);  // save 10018d76, load 1000db06
                g.clearInput();
                s.start = g.now();
                s.dialog = d.fadeOut;
            }
        }
        if (g.input().right) {
            playSe(g, SystemSe::Cancel);  // save 10018dc8.., load 1000dbb2
            g.clearInput();
            s.button = 2;
            s.start = g.now();
            s.dialog = d.fadeOut;
        }
        return;
    }
    if (s.dialog == d.fadeOut) {
        s.dialogAlpha = 255 - ramp(g, s.start, 255, 500);
        s.dialogRamp = ramp(g, s.start, 64, 500) + 64;
        if (s.dialogAlpha <= 0 || hurried(g)) {
            g.clearInput();
            s.dialogAlpha = 0;
            s.dialogRamp = 0x80;
            if (load && s.button == 1) {
                readSave(g, s);
                return;
            }
            // Back to the slot page (the save screen stays open after a save).
            s.dialog = 0;
            s.slot = 0;
            s.slotPrev = 0;
            s.button = 0;
            s.buttonPrev = 0;
        }
    }
}

void pageFrame(Game& g, SaveLoadScreen& s, bool load) {
    if (s.dialog == 0) slotPage(g, s, load);
    else dialogFrame(g, s, load);
}

// --- Leaving ---------------------------------------------------------------------------------------------------------

// Sub-state 3, the screen fades out over 1000 ms. Hiver's own (save FUN_100193b0, load FUN_1000e2e0) first put the
// stashed modes back (the load screen only when opened in-game); sp/se/sa share one function between both screens
// (sp FUN_10016950, se FUN_1000d950, sa FUN_1000db80) without that.
void fadeOut(Game& g, SaveLoadScreen& s, bool load) {
    if (g.volume() == Volume::Hiver && s.fade == 0 && (!load || g.interp().openedInGame != 0)) restoreModes(g);
    s.fade = ramp(g, s.start, 255, 1000);
    g.overlays[10].alpha = 255 - s.fade;
    if (s.fade >= 255 || hurried(g)) {
        g.clearInput();
        s.fade = 0;
        g.overlays[10].alpha = 0;
        s.sub = 4;
    }
}

// Sub-state 5, the EXIT button's pulse (save sh FUN_10019fe0, sp FUN_100175d0, se FUN_10016b50, sa FUN_10016f40; load
// sh FUN_1000f100, sp 1000e2c0, se 1000e670, sa 1000e8a0): p = min(t * 180 / 500, 180), the alpha sin(p degrees) *
// 255 truncated (FISTP under a chop control word).
void pulse(Game& g, SaveLoadScreen& s, bool load) {
    const bool sh = g.volume() == Volume::Hiver;
    int32_t p = ramp(g, s.start, 180, 500);
    if (p >= 180) p = 180;
    s.pulse = static_cast<int32_t>(static_cast<int64_t>(std::sin(static_cast<double>(p) * kPi / 180.0) * 255.0));
    if (p < 180 && !hurried(g)) return;
    g.clearInput();
    // sp/se/sa stop and free the system SE here (cutting a long cancel SE short).
    if (!sh) g.sound.stopSystemSe(g);
    // The load screen opened from the title goes straight to sub-state 4 (no fade).
    if (load && g.interp().openedInGame == 0) {
        s.sub = 4;
        return;
    }
    // Hiver zeroes +0x18 for its fade-out's first-frame test; the shared fade-out does not need it.
    if (sh) s.fade = 0;
    s.start = g.now();
    s.sub = 3;
}

// Sub-state 0x14, the cursor glide (save sh FUN_10019f20, sp FUN_10017510, se FUN_10016a90, sa FUN_10016e80; load sh
// FUN_1000f040, sp 1000e200, se 1000e5b0, sa 1000e7e0): s = (u16)((u32)(t * 90) / 200); over 200 ms the cursor eases
// from where it was to YES's centre by sin((s + 90) degrees), each offset _ftol'd and cut to 16 bits.
void glide(Game& g, SaveLoadScreen& s) {
    const uint32_t t = g.now() - s.start;
    const auto step = static_cast<uint16_t>((t * 90u) / 200u);
    if (step >= 90) {
        g.moveMouseCursor(s.glideX, s.glideY);
        s.sub = 2;
        return;
    }
    const double f = std::sin(static_cast<double>(step + 90) * kPi / 180.0);
    const auto dy = static_cast<int16_t>(static_cast<int32_t>(static_cast<double>(s.glideFromY - s.glideY) * f));
    const auto dx = static_cast<int16_t>(static_cast<int32_t>(static_cast<double>(s.glideFromX - s.glideX) * f));
    g.moveMouseCursor(s.glideX + dx, s.glideY + dy);
}

// --- The load's end ----------------------------------------------------------------------------------------------

// Hiver sub-state 10 (FUN_1000ee60): the black layer fades in over 1000 ms.
void blackIn(Game& g, SaveLoadScreen& s) {
    s.fade = ramp(g, s.start, 255, 1000);
    s.blackAlpha = s.fade;
    if (s.fade >= 255 || hurried(g)) {
        g.clearInput();
        s.fade = 0;
        g.overlays[10].alpha = 0;  // the slots and the base go under the black
        s.blackAlpha = 255;
        s.sub = 0xb;
        s.start = g.now();
    }
}

// Hiver sub-state 0xb (FUN_1000ef00): the black fades out over the restored scene, then the saved script is entered
// (the state change destroys this object). A saved state 3 with window type 2 stores no state: this repeats.
void blackOut(Game& g, SaveLoadScreen& s) {
    s.fade = ramp(g, s.start, 255, 1000);
    s.blackAlpha = 255 - s.fade;
    if (s.fade >= 255 || hurried(g)) {
        g.clearInput();
        s.fade = 0;
        s.blackAlpha = 0;
        enterSavedScript(g, s.blob, LoadPath::Screen);
    }
}

// sp/se/sa sub-state 10 (sp FUN_1000e0d0, se FUN_1000e470, sa FUN_1000e6a0): the screen itself fades out over the
// restored scene, then the saved script is entered.
void screenOut(Game& g, SaveLoadScreen& s) {
    s.fade = ramp(g, s.start, 255, 1000);
    g.overlays[10].alpha = 255 - s.fade;
    if (s.fade >= 255 || hurried(g)) {
        g.clearInput();
        s.fade = 0;
        g.overlays[10].alpha = 0;
        enterSavedScript(g, s.blob, LoadPath::Screen);
    }
}

// --- The frame functions (save sh FUN_10017f80, sp FUN_100154d0, se FUN_10014bd0, sa FUN_10014fc0; load sh
// FUN_1000cd70, sp FUN_1000c290, se FUN_1000c5a0, sa FUN_1000c7d0): a jump table on the signed sub-state -----------

void saveFrame(Game& g) {
    SaveLoadScreen& s = g.saveLoad.save;
    const bool sh = g.volume() == Volume::Hiver;
    switch (s.sub) {
    case 0: setUp(g, s, false); return;
    case 1: fadeIn(g, s, false); return;
    case 2: pageFrame(g, s, false); return;
    case 3: fadeOut(g, s, false); return;
    case 4: g.setState(g.returnState()); return;  // 10017fdb
    case 5: pulse(g, s, false); return;
    case 6:
        // Hiver FUN_1001a0c0, which no code reaches (nothing stores 6): once the system SE reports stopped, it is
        // stopped and freed and sub-state 3 follows. sp/se/sa have no case 6.
        if (sh && g.sound.systemSeFinished(g)) {
            g.sound.stopSystemSe(g);
            s.sub = 3;
        }
        return;
    case 0x14: glide(g, s); return;
    default: return;
    }
}

void loadFrame(Game& g) {
    SaveLoadScreen& s = g.saveLoad.load;
    const bool sh = g.volume() == Volume::Hiver;
    switch (s.sub) {
    case 0: setUp(g, s, true); return;
    case 1: fadeIn(g, s, true); return;
    case 2: pageFrame(g, s, true); return;
    case 3: fadeOut(g, s, true); return;
    case 4:
        // 1000cddf: opened in-game, back to the state it was opened from; from the title, the title restore (sh
        // FUN_10007250, sp FUN_10007070, se FUN_100070b0, sa FUN_100070e0).
        if (g.interp().openedInGame != 0) g.setState(g.returnState());
        else returnToTitle(g, TitleReturn::Menu);
        return;
    case 5: pulse(g, s, true); return;
    case 10:
        if (sh) blackIn(g, s);
        else screenOut(g, s);
        return;
    case 0xb:
        if (sh) blackOut(g, s);
        return;
    case 0x14: glide(g, s); return;
    default: return;
    }
}

// --- The draws (save sh FUN_10018050, sp FUN_10015590, se FUN_10014c90, sa FUN_10015080; load sh FUN_1000ce80, sp
// FUN_1000c380, se FUN_1000c690, sa FUN_1000c8c0): DrawLayerXYWHAlpha onto the frame layer ------------------------

uint8_t low8(int32_t alpha) { return static_cast<uint8_t>(alpha); }

// The date and the chapter strip (save sh FUN_100198a0, sp 10016e90, se 10016410, sa 10016800; load sh FUN_1000e890,
// sp 1000da50, se 1000ddf0, sa 1000e020): digits 10 x 0x13 from the digit sheet, "." at x 100, ":" at x 0x6e.
void drawDate(Game& g, SaveLoadScreen& s, int i, int32_t a) {
    const Rect r = slotRect(i);
    const SaveLoadSlot& c = s.slots[static_cast<size_t>(i)];
    const int32_t year = c.date[0], month = c.date[1], day = c.date[2];
    const int32_t hour = c.date[3], minute = c.date[4], second = c.date[5];
    auto glyph = [&](int32_t x, int32_t cell) {
        drawLayerXYWHAlpha(g, s.day, r.l + x, r.t + 0x29, 10, 0x13, cell, 0, 10, 0x13, a);
    };
    if (year / 1000 != 0) glyph(0x114, year / 1000 * 10);  // only a non-zero thousands digit
    glyph(0x11d, year % 1000 / 100 * 10);
    glyph(0x126, year % 100 / 10 * 10);
    glyph(0x12f, year % 10 * 10);
    glyph(0x138, 100);
    glyph(0x141, month / 10 * 10);  // a zero tens digit drawn too
    glyph(0x14a, month % 10 * 10);
    glyph(0x153, 100);
    glyph(0x15c, day / 10 * 10);
    glyph(0x165, day % 10 * 10);
    glyph(0x17e, hour / 10 * 10);
    glyph(0x187, hour % 10 * 10);
    glyph(0x190, 0x6e);
    glyph(0x199, minute / 10 * 10);
    glyph(0x1a2, minute % 10 * 10);
    glyph(0x1ab, 0x6e);
    glyph(0x1b4, second / 10 * 10);
    glyph(0x1bd, second % 10 * 10);
    drawLayerXYWHAlpha(g, s.chapter, r.l + 0xfc, r.t + 0xc, 0x122, 0x14, 0, c.chapter * 0x14, 0x122, 0x14, a);
}

void drawScreen(Game& g, SaveLoadScreen& s, bool load) {
    const bool sh = g.volume() == Volume::Hiver;
    // Nothing until sub-state 0 has loaded the slot frames (+0x244; load +0x254, whose test covers all but the
    // black layer).
    if (s.frames.exists) {
        const int32_t screen = g.overlays[10].alpha;  // S+0x145c (sp S+0x1408, se S+0x1414)
        const int32_t newest = g.configDword(0x10aa4);
        for (int i = 0; i < 10; ++i) {
            const Rect r = slotRect(i);
            const int32_t n = fileNumber(s, i);
            int32_t a = screen;
            if (i != s.slot - 1) {
                s.dimAlpha = screen - 100;
                if (s.dimAlpha <= 0) s.dimAlpha = 0;
                a = s.dimAlpha;
            }
            // The frame: file 00's own (the quick save) or the normal one.
            drawLayerXYWHAlpha(g, s.frames, r.l, r.t, 0x229, 0x67, 0, n == 0 ? 0 : 0x68, 0x229, 0x67, a);
            // NO.nnn (save sh FUN_10019eb0, sp 100174a0, se 10016a20, sa 10016e10; inline in the sh load draw).
            drawLayerXYWHAlpha(g, s.file, r.l + 0x12, r.t + 1, 0x24, 10, n / 50 * 0x24, n % 50 * 10, 0x24, 10, a);
            const SaveLoadSlot& slot = s.slots[static_cast<size_t>(i)];
            if (slot.thumbnail) {
                LayerSource src;
                src.width = slot.thumbnailWidth;
                src.height = slot.thumbnailHeight;
                if (slot.pixels) {
                    src.kind = LayerSource::Kind::Pixels;
                    src.pixels = slot.pixels;
                }
                g.drawLayer(src, r.l + 0x11, r.t + 0xc, 0x8e, 0x50, 0, 0, 0x8e, 0x50, low8(a));
                drawDate(g, s, i, a);
            }
            if (slot.text) {
                // w, h: the layer's vtbl +0x34 / +0x38.
                const int w = slot.text->width(), h = slot.text->height();
                g.drawLayer(slot.text->source(), r.l + 0xd2, r.t + 0x4a, w, h, 0, 0, w, h, low8(a));
            }
            // The NEW tag on the last slot saved to (config + 0x10aa4 = file + 1), at the screen's alpha.
            if (newest != 0 && newest == fileNumber(s, i + 1)) {
                drawLayerXYWHAlpha(g, s.frames, r.l, r.t + 0xc, 0xc, 0x50, 0x22a, 0, 0xc, 0x50, screen);
            }
        }
        if (s.pageHover != 0) {
            const Rect p = pageRect(s.pageHover - 1);
            drawLayerXYWHAlpha(g, s.frames, p.l, p.t, 0x14, 0x14, (s.pageHover - 1) * 0x19, 0xd0, 0x14, 0x14, screen);
        }
        // The current page (its source x page * 0x19, IMUL's 32-bit product).
        if (const std::optional<Rect> p = currentPageRect(s.page)) {
            const auto sx = static_cast<int32_t>(static_cast<uint32_t>(s.page) * 0x19u);
            drawLayerXYWHAlpha(g, s.frames, p->l, p->t, 0x14, 0x14, sx, 0xd0, 0x14, 0x14, screen);
        } else {
            warnOnce(g, "save / load screen: page " + std::to_string(s.page) +
                            " (config.dat) reads its button's place from Script.dll memory Nyanroid does not hold; "
                            "the button is not drawn");
        }
        // EXIT hovered; Hiver only while the sub-state is 2 or lower (not once leaving).
        if (s.exitHover != 0 && (!sh || s.sub <= 2)) {
            drawLayerXYWHAlpha(g, s.frames, 0x4b5, 0x289, 0x25, 0x23, 0x104, 0xd0, 0x25, 0x23, screen);
        }
        if (s.dialog != 0) {
            // The wash (a flat tint stretched over the screen) and the panel ("save" at y 0, "load" at y 0xd0).
            drawLayerXYWHAlpha(g, s.panel, 0, 0, 0x500, 0x2d0, 0x12d, 0x1a5, 0x3e, 0x3e, s.dialogAlpha);
            drawLayerXYWHAlpha(g, s.panel, 0x17c, 0x104, 0x208, 0xd0, 0, load ? 0xd0 : 0, 0x208, 0xd0, s.dialogAlpha);
            // The button's box: the same dialog numbers in all four, which Hiver renumbered. sp/se/sa: the plain box
            // on the hovered button while open (2), the glowing one on the choice while fading out (3); Hiver:
            // nothing while fading in (2, the button 0), the glow on the hovered one while open (3), nothing after.
            const Rect b = s.button == 1 ? kYes : kNo;
            if (s.dialog == 2 && s.button != 0) {
                drawLayerXYWHAlpha(g, s.panel, b.l - 7, b.t - 7, 0x55, 0x30, 0, s.button * 0x30 + 0x174, 0x55, 0x30,
                                   s.dialogAlpha);
            }
            if (s.dialog == 3 && s.button != 0) {
                drawLayerXYWHAlpha(g, s.panel, b.l - 7, b.t - 7, 0x55, 0x30, 0x55, s.button * 0x30 + 0x174, 0x55,
                                   0x30, s.dialogAlpha);
            }
        }
        // EXIT pressed, at the pulse's alpha.
        if (s.sub == 5) drawLayerXYWHAlpha(g, s.frames, 0x4b5, 0x289, 0x25, 0x23, 0x12c, 0xd0, 0x25, 0x23, s.pulse);
    }
    // Hiver's load: the black layer last (1000d49f).
    if (s.black.exists) drawLayerXYWHAlpha(g, s.black, 0, 0, 0x500, 0x2d0, 0, 0, 0x500, 0x2d0, s.blackAlpha);
}

}  // namespace

void walkSlotText(SaveLoadScreen& s, const Bytes& blob, size_t offset, const std::function<void(std::string_view)>& draw) {
    // The line's bytes, zero past the blob (the cache runs on into the next slot's; no line comes near).
    auto at = [&](int32_t k) -> uint8_t {
        if (k < 0) return 0;
        const size_t o = offset + static_cast<size_t>(k);
        return o < blob.size() ? blob[o] : 0;
    };
    // +4 = +8 = drawn = pos = 0, the colour (the caller sets it), strlen (unread), the pen (0, 0). The '<'
    // count +0 is not reset: what one slot's walk leaves is where the next one starts.
    s.walkStart = 0;
    s.walkSkip = 0;
    s.drawn = 0;
    s.pos = 0;
    s.length = 0;
    while (at(s.length) != 0) ++s.length;
    s.penX = 0;
    s.penY = 0;
    do {
        // '<' is tested only at the start of a 2-byte unit: an odd number of single bytes before the second '<'
        // makes it a unit's second byte, and its reading is drawn.
        if (at(s.pos) == '<') {
            ++s.pos;
            ++s.tagCount;
        }
        const char unit[2] = {static_cast<char>(at(s.pos)), static_cast<char>(at(s.pos + 1))};
        if (s.tagCount <= 1) {
            // The unit in a zeroed 4-byte buffer: AppendTextA draws it up to its first NUL ("\0\0" draws nothing).
            const std::string_view text(unit, unit[0] == 0 ? 0 : unit[1] == 0 ? 1 : 2);
            draw(text);
            s.pos += 2;
            s.drawn += 2;
            // A '＄' (81 90, the line break) after it is skipped and widens the window.
            if (at(s.pos) == 0x81 && at(s.pos + 1) == 0x90) {
                s.pos += 2;
                s.walkSkip += 2;
            }
        } else if (s.tagCount == 2) {
            // The second '<': its reading skipped up to the '>' (the position cut to a byte).
            s.walkStart = s.pos;
            s.pos = skipRuby(blob, offset + static_cast<size_t>(s.pos), s.pos);
            s.tagCount = 0;
            s.walkSkip += s.pos - s.walkStart;
        }
    } while (s.pos <= s.walkSkip + 0x26);  // about 40 bytes drawn (signed compare)
}

void registerScreenSaveLoad(Registry& r, Volume v) {
    (void)v;
    // The save screen (state 0xa): opened by the window's save button (S+0x419 = the state; the opened-in-game flag
    // untouched); made by the state switch's enter pass (sh 1000b6ad) and destroyed by its exit pass (1000ba89).
    r.object(states::Save, ScreenObject{[](const Game& g) { return g.saveLoad.save.exists; },
                                        [](Game& g) { create(g, g.saveLoad.save); },
                                        [](Game& g) { destroy(g, g.saveLoad.save, false); }});
    r.state(states::Save, saveFrame);
    // The load screen (state 0xb): opened by the window's load button (the flag 1) or the title's load item (the
    // flag 0); enter / exit 1000b6df / 1000bab1.
    r.object(states::Load, ScreenObject{[](const Game& g) { return g.saveLoad.load.exists; },
                                        [](Game& g) { create(g, g.saveLoad.load); },
                                        [](Game& g) { destroy(g, g.saveLoad.load, true); }});
    r.state(states::Load, loadFrame);
    // The per-frame draw's screen switch (sh FUN_1000b170: case 0xa / 0xb, each only while its object exists),
    // after the 16 overlays (slot 10 holds the base picture) and before the black fade layer.
    r.screen([](Game& g) {
        if (g.state() == states::Save && g.saveLoad.save.exists) drawScreen(g, g.saveLoad.save, false);
        else if (g.state() == states::Load && g.saveLoad.load.exists) drawScreen(g, g.saveLoad.load, true);
    });
}

void slotCacheChanged(Game& g, bool load, size_t i) {
    // The draw's reads of the cache (sh FUN_100198a0 / FUN_1000e890): the date words at blob + size - 0xc and the
    // chapter byte, which the slot keeps as the reader left them.
    const Volume v = g.volume();
    const Bytes& c = g.globals.slotCache(load)[i];
    SaveLoadSlot& slot = (load ? g.saveLoad.load : g.saveLoad.save).slots[i];
    const size_t size = saveBlobSize(v);
    auto at = [&](size_t o) -> uint8_t { return o < c.size() ? c[o] : 0; };
    for (size_t k = 0; k < 6; ++k)
        slot.date[k] = static_cast<uint16_t>(at(size - 0xc + 2 * k) | at(size - 0xc + 2 * k + 1) << 8);
    slot.chapter = at(chapterOffset(v));
}

}  // namespace nyan::ig
