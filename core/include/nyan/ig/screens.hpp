#pragma once

// The calls Script.dll's own screens (step 6) make into each other, so that each screen file needs only its own
// code and these declarations. Each function says which file implements it (its owner); until the owner fills it
// in, its body is a stub that does nothing (or reads nothing). The interfaces, the frame order and the ownership
// are in the private notes innocentgrey-trace/step6-interfaces.md.

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/draw.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/save_store.hpp"

namespace nyan::ig {

class Game;

// --- Shared helpers (screens.cpp; done) ------------------------------------------------------------------------

// The system sound effects the menus play on the system SE object (SoundState::playSystemSe), by their names as
// the player's Script.dll holds them (read at run time).
enum class SystemSe : uint8_t {
    Ok,       // sh 0x1006dd44, sp 0x10062d4c, se 0x10066d44, sa 0x10067d44
    Cancel,   // sh 0x1006dd4c, sp 0x10062d54, se 0x10066d4c, sa 0x10067d4c
    Check,    // sh 0x1006e908, sp 0x100637f8, se 0x10067908, sa 0x1006887c (also the window buttons' click)
    Default,  // sh 0x1006e914, sp 0x10063804, se 0x10067914, sa 0x10068888
    Title,    // sh 0x100703d0, sp 0x10064f4c, se 0x10068f5c, sa 0x10069ecc
};
std::string systemSeName(const Game& game, SystemSe which);

// Ending flag `index` (ops 21 / 3b; the extras' gates): config + 0x14c + index in Hiver (0x1007b104 + index), + 0x14b
// + index in the older games (sp 0x1006fea3, se 0x10073f03, sa 0x10074f83). Unbounded as in the DLLs: an index
// outside the block is Script.dll's byte there (Game::configByte's rule). The store: Game::setConfigByte's.
uint8_t endingFlagByte(const Game& game, int index);
void setEndingFlagByte(Game& game, int index, uint8_t value);

// --- The title restore (screen_boot.cpp: the boot agent) -------------------------------------------------------

// Which caller's copy of the title restore runs. All rebuild the title's overlay slots by the title variant
// (config + 0xd2; Printemps ending flag 1, config + 0x14c), set their alphas, show slots 0..9, SetTransitionType(0)
// and BeginTransition (1500 ms, Printemps 1000), set view flag 1 and go to state 1; they differ in what they clear.
enum class TitleReturn : uint8_t {
    // The config and load screens opened from the title (sh FUN_10007250, sp FUN_10007070, se FUN_100070b0, sa
    // FUN_100070e0): slot 10 cleared.
    Menu,
    // The extras menu's exit (sh FUN_10038f40, sp FUN_100302e0, se FUN_10033bc0, sa FUN_100340a0): sp/se/sa also stop
    // and free the system SE; slots 10 and 11 destroyed.
    ExtrasMenu,
    // The views' RETURN TITLE (sh FUN_10036a00, sp FUN_10031880 (also Printemps' ending list), se FUN_10036de0, sa
    // FUN_10036040): the input cleared first, then as ExtrasMenu.
    View,
    // The ending view's way back (sh FUN_10037c50 + FUN_10037f70, se FUN_10032830 + FUN_10032c70, sa FUN_10032bb0 +
    // FUN_10033180): the input cleared first; se/sa stop and free the system SE; slots 10..13 cleared; view flag 1,
    // I+0x27b8 and I+0x1b0 = 1.
    EndingView,
};
void returnToTitle(Game& game, TitleReturn from);
// The window mode the boot constructors set from config.dat (state 0's and the second logos'; screen_boot.cpp): with
// config + 0 == 1, SetEnlargeMode(config + 0xcc != 0 ? 3 : 1) and SetWindowMode(GetWindowMode() == 0), requests
// the frame's end applies. The session's resume, which starts in the story without the logos, makes it too.
void applyBootWindowMode(Game& game);

// --- The save files (save_data.cpp: the savedata agent) --------------------------------------------------------

// The state blob's size: sh 0x76c44, se / sa 0x76bac, sp 0x32930 (save-format.md 3.2).
size_t saveBlobSize(Volume volume);
// "save/savedata%02d.dat" with `index` (the DLL's swprintf of L"save/savedata%02d.dat": sh 0x1006ecac, sp
// 0x10063b08, se 0x10067c4c, sa 0x10068bc0); index 0 is the quick save.
std::string saveFileName(int index);
// The serializer (sh FUN_1001a120, sp FUN_100176e0, se FUN_10016c60, sa FUN_10017050): the game's state as the
// blob, saveBlobSize bytes, its date words zero.
Bytes serializeState(Game& game);
// GetLocalTime (Game::localTime) into the blob's last 0xc bytes: year, month, day, hour, minute, second as u16 (sh
// blob + 0x76c38, se / sa + 0x76ba0, sp + 0x32924; sh 10018c31.., the quick save the same).
void stampSaveDate(Game& game, Bytes& blob);
// The date words a blob holds (zero for a blob of the wrong size).
SaveDate saveDateOf(Volume volume, const Bytes& blob);
// Save file `index` written through the save store: the thumbnail as SaveImageLayerToStream writes it (Himorogi
// 0x10006120: a 54-byte BMP header and the 0x8e x 0x50 pixels, 32 bpp bottom-up, bfSize 0xb1b6) then the blob (sh
// 10018caf..10018d21). A null thumbnail is the layer's FillRect 0 (all zero). False when the store refused it
// (the DLL goes on as if saved).
bool writeSaveFile(Game& game, int index, const std::shared_ptr<const PixelImage>& thumbnail, const Bytes& blob);
// The bytes writeSaveFile writes (the thumbnail layer's BMP, then the blob), for a file of Nyanroid's own in the same
// format (the session's resume file).
Bytes saveFileBytes(const std::shared_ptr<const PixelImage>& thumbnail, const Bytes& blob);
// The blob of a file in that format, by the readers' checks (readSaveBlob's, on bytes already read): nullopt when
// they refuse it.
std::optional<Bytes> saveFileBlob(Game& game, const Bytes& file);
// One slot as the slot readers read it (sh FUN_100194a0 save screen / FUN_1000e3d0 load screen; save-format.md
// 6.1).
struct SaveSlot {
    bool opened = false;  // OpenStream mode 1 opened it (the thumbnail layer is made)
    bool valid = false;   // Size > 6 and Size >= bfSize + the blob size: the blob was read
    std::shared_ptr<const PixelImage> thumbnail;  // as GDI+ decodes the file (opaque); null when not valid
    Bytes blob;           // saveBlobSize bytes, zero when not valid
};
SaveSlot readSaveSlot(Game& game, int index);
// The exists check (sh FUN_10030fb0, sp FUN_1002b9a0, se FUN_1002bd90, sa FUN_1002bf20): OpenStream mode 1 opens
// the file (no size check).
bool saveFileExists(Game& game, int index);
// The load's read (sh 1000dcc3..1000dd67; the quick load's first step): the blob, nullopt when the file is missing or
// too short.
std::optional<Bytes> readSaveBlob(Game& game, int index);
// Who loads: the load screen or the quick load (state 0x1c); the restores differ (save-format.md 6.2 / 6.4).
enum class LoadPath : uint8_t { Screen, Quick };
// The restore (sh 1000dd72..1000dde9 for the load screen; FUN_10030dc0 10030e9c..10030ec1 for the quick load):
// overlay slots 0..9 cleared, the interpreter reset (Game::resetInterpreter), the blob copied back (sh
// FUN_1001ac80), the scene rebuilt (FUN_1002ddc0). Screen: then the redraw for the saved state (save-format.md 6.2
// step 3, sh 1000dd98..), before the screen's black layer and fade. Quick: no redraw here (enterSavedScript does it,
// after the script load). Returns the saved state (blob + 4).
uint8_t restoreSave(Game& game, const Bytes& blob, LoadPath path);
// The load's end: the script named in the blob loaded, pc = resume = blob + 0, then the state. Screen (sh
// FUN_1000ef00, after the screen's 1000 ms fade): Game::setState by save-format.md 6.3. Quick (sh 10030ecd..
// 10030f81): the redraw for the saved state, then Game::setReturnState by 6.4 (3 with window type 2: nothing).
void enterSavedScript(Game& game, const Bytes& blob, LoadPath path);
// The quick save (sh FUN_10030bd0, sp FUN_1002b600, se FUN_1002b9e0, sa FUN_1002bb70), run by the scene draw's
// quick-save card in its phase 1 (TextState::drawCards): the input cleared, the frame layer drawn into what I+0x27a8
// holds (Game::frameLayerCapture), the serializer, the date, save/savedata00.dat, the thumbnail layers dropped,
// config + 0x10aa0 = + 0x10aa4 = 0 and config.dat written inline (save_data.cpp).
void quickSave(Game& game);
// The quick load (sh FUN_10030dc0, sp FUN_1002b7f0, se FUN_1002bbd0, sa FUN_1002bd60), from state 0x1c: read,
// restore (LoadPath::Quick), enter. False when save/savedata00.dat is missing or short (nothing restored).
bool quickLoad(Game& game);
// The thumbnail: capture `capture` (Game::getFrameImage) drawn into a 0x8e x 0x50 layer from the mapped frame rect
// (the quick save 10030c2b..10030c4f, the save screen 1001890d), through Game::thumbnail. Null with no pixels.
std::shared_ptr<const PixelImage> captureThumbnail(Game& game, int capture);

}  // namespace nyan::ig
