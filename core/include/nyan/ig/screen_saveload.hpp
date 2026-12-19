#pragma once

// The save and load screens' own state (screen_saveload.cpp; step 6, the saveload agent's): states 0xa and 0xb.
// Private notes innocentgrey-trace/screen-save-load.md. The files themselves are save_data.cpp's (screens.hpp).
// Owned by that file; Game holds one (Game::saveLoad).

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/draw.hpp"
#include "nyan/ig/font.hpp"
#include "nyan/ig/state_scene.hpp"

namespace nyan::ig {

class Game;

// One of the ten slots a page shows: its two layers and what the draw reads from its slot cache (the save screen's
// sh 0x1052f8a0 + i * blob size, the load screen's sh 0x1008bdf8 + i * blob size; sp 0x1027a778 / 0x10080b98, se
// 0x105280b0 / 0x10084bf8, sa 0x10529130 / 0x10085c78).
struct SaveLoadSlot {
    // The thumbnail layer (save +0x24c + 4 * i; load sh +0x258, sp/se/sa +0x254): made once the file opens,
    // CreateLayer(0x8e, 0x8e) (load 0x72 x 0x55), then resized to the picture LoadImageLayerFromStream decodes.
    bool thumbnail = false;
    int thumbnailWidth = 0, thumbnailHeight = 0;
    std::shared_ptr<const PixelImage> pixels;  // the decoded picture; null: an untouched texture
    // The text layer (save +0x274 + 4 * i; load sh +0x280, sp/se/sa +0x27c): made for a good file only.
    std::shared_ptr<TextLayer> text;
    // The cache's date words (blob + size - 0xc: year, month, day, hour, minute, second) and chapter byte (blob +
    // 0x3116f, sp + 0x314df); zero after the loader's memset when the file was not good.
    uint16_t date[6] = {};
    uint8_t chapter = 0;
};

// One screen object: the save screen (sh DAT_10b2b4f0, 0x2b0 bytes; sp DAT_104a71ac, se DAT_10a42650, sa
// DAT_10a436f4) or the load screen (sh DAT_10b2b4b8, 0x2bc bytes; sp DAT_104a7178, se DAT_10a4261c, sa
// DAT_10a436c0). Both hold the same fields at different offsets: the comments give the save screen's, then the
// load screen's where it differs (sh; sp/se/sa in screen-save-load.md 4.1 and 5.1).
struct SaveLoadScreen {
    bool exists = false;     // the global pointer is set
    uint8_t tagCount = 0;    // +0: the '<' count of the slot-text walk (only the constructor and the walk zero it)
    int32_t walkStart = 0;   // +4: the position at the second '<'
    int32_t walkSkip = 0;    // +8: the bytes skipped (it widens the walk's window)
    int8_t sub = 0;          // +0xc
    int8_t dialog = 0;       // +0xd: the YES / NO dialog (sh 1 SE wait, 2 in, 3 open, 4 out; sp/se/sa 1 in, 2 open, 3 out)
    uint32_t start = 0;      // +0x10: timeGetTime at the step's start
    int32_t fade = 0;        // +0x18
    int32_t slot = 0, slotPrev = 0;            // +0x1c / +0x20: the hovered (then chosen) slot 1..10
    int32_t pageHover = 0, pageHoverPrev = 0;  // +0x24 / +0x28: the hovered page button 1..10
    int32_t exitHover = 0, exitHoverPrev = 0;  // +0x2c / +0x30 (load +0x34 / +0x38)
    int32_t button = 0, buttonPrev = 0;        // +0x34 / +0x38 (load +0x2c / +0x30): 1 YES, 2 NO
    int32_t dialogAlpha = 0;  // +0x3c
    int32_t dialogRamp = 0;   // +0x40: 0..0x80 over the dialog's fades; nothing reads it
    int32_t dimAlpha = 0;     // +0x44: the alpha of the slots not hovered, made by the draw
    int32_t pulse = 0;        // +0x48: the EXIT pulse's alpha
    int32_t page = 0;         // +0x4c (load sh +0x50): from config + 0x10aa0
    int32_t blackAlpha = 0;   // load sh +0x4c: the black layer's alpha
    std::array<uint8_t, 10> valid{};  // load sh +0x1c4, sp/se/sa +0x1c0: the slot holds a good file
    // The slot-text walk (+0x1c0.. ; load sh +0x1d0.., sp/se/sa +0x1cc..).
    int32_t drawn = 0, length = 0, pos = 0, penX = 0, penY = 0;
    uint32_t colour = 0;
    // The cursor glide to YES (+0x234 / +0x238 target, +0x23c / +0x240 start; load sh +0x244.., sp/se/sa +0x240..).
    int32_t glideX = 0, glideY = 0, glideFromX = 0, glideFromY = 0;
    // The pictures (+0x244 slot frames, page buttons and EXIT; +0x29c digits; +0x2a0 file numbers; +0x2a8 dialog
    // panel; +0x2ac chapter strips; load sh +0x254, +0x2a8, +0x2ac, +0x2b0, +0x2b4).
    Layer frames, day, file, panel, chapter;
    Layer black;  // load sh +0x2b8: the 1280 x 720 black layer of a load
    // Save only: +0x248, the 0x8e x 0x50 thumbnail of the screen the save screen was opened over, and the
    // GetFrameImage capture sub-state 0 asked for.
    bool thumbnailLayer = false;
    std::shared_ptr<const PixelImage> thumbnailPixels;
    int capture = 0;
    std::array<SaveLoadSlot, 10> slots;
    // Load only: the blob the YES read into the state blob global (sh 0x109d3348), kept for the script's entry.
    Bytes blob;
    // The LOGFONT as the constructor copied it (liveLogFont: SaveSlot, its face from the string as it was then).
    FontRequest font;
};

struct SaveLoadScreens {
    SaveLoadScreen save;  // state 0xa
    SaveLoadScreen load;  // state 0xb
};

// The slot-text walk (sh save FUN_10019720 / load FUN_1000e710; sp 10016d10 / 1000d8d0, se 10016290 / 1000dc70,
// sa 10016680 / 1000dea0) over the line at blob + `offset`, `draw` called with each 2-byte unit it gives AppendTextA
// (the unit up to its first NUL). Throws FrameHang where the DLL hangs, ProcessEnd where it ends and nyan::Error
// where the outcome is not settled (the ruby skipper's cases).
void walkSlotText(SaveLoadScreen& s, const Bytes& blob, size_t offset, const std::function<void(std::string_view)>& draw);

// A store of the script's changed slot `slot`'s cache (globals.cpp writeDataByte; DllGlobals::slotCache): the date
// words and the chapter byte the draw reads from it, as the slot keeps them.
void slotCacheChanged(Game& g, bool load, size_t slot);

}  // namespace nyan::ig
