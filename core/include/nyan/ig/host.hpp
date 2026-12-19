#pragma once

// What a host (the desktop player, Android) does for the player around Script.dll, as the game itself would do it:
// the window buttons the app's own buttons stand for, the story's place kept while the app is in the background,
// and FLOWERS.exe's start-up (its window, its second-instance check, its small-display warning). Nyanroid's own
// glue: every action goes through the DLL's code paths (the window buttons, the exit menu, the save writer and the
// load's restore), never a store of the bytes they change.

#include <cstdint>
#include <optional>
#include <string>

#include "nyan/common/bytes.hpp"

namespace nyan::ig {

class Game;
class PeImage;

// --- The story and the window buttons ---------------------------------------------------------------------------

// Whether a story runs: a state the interpreter's scripts are in (2, 3, 4, 5, 7, 0x11, 0x12, 0x19, 0x1a, 0x1d, the
// search, ops 62 / 63's and the window fade), not a screen of the menus, the title, the boot, the extras, the
// credits, the ending view or the error state 6; and the game neither ended nor frozen.
bool storyRuns(const Game& game);

// Whether the window buttons (Hiver FUN_10025600, the search's FUN_10025c00) run in the next frame, the state as it
// stands: the ADV or page loop past its fast-forward and its hidden-window test (the text state); the choice
// menu's sub-state 2 with the window shown, where the menu calls them (ChoiceState::buttonsCalled); Hiver's click
// wait with buttons (op 54's mode 2) waiting; Hiver's search at its pointer step. The quit dialog stops the switch.
bool windowButtonsRun(Game& game);

// The buttons a host presses, by the action's number in Hiver's numbering (Printemps, which has no button 7,
// numbers 8..13 one lower; TextState::hostButton).
enum class HostButton : uint8_t { Skip = 4, Auto = 5, Settings = 12, ExitMenu = 13 };

// A press of a window button for the player, taken by the buttons' next run as a click on the button: under the
// buttons' own rules (a disabled button does nothing), with the click sound and the button's action (skip and auto
// with Hiver's toggles in the choice and the search, the settings with I+0x27b8 = 1, the exit menu; S+0x419 = the
// state). `waits`: kept until the buttons next run (while the story runs, the host drops it otherwise); else taken
// in the next frame or dropped. False (nothing asked) when no story runs, or, not waiting, when the buttons do not
// run in the next frame.
bool pressWindowButton(Game& game, HostButton button, bool waits);

// After each frame the host runs: a one-frame press the buttons did not take is dropped, a waiting one once no
// story runs (the player went to a menu, the title, the credits).
void afterHostFrame(Game& game);

// The host's Return to Title: the exit menu (window button 13), whose first item, "Return to Title", is picked as a
// click would pick it; the game's confirm box then asks the player (YES: the fade to the title; in an ending replay
// the way back to the ending list). False when the buttons do not run in the next frame.
bool hostReturnToTitle(Game& game);

// --- The story's place (the session's resume) -------------------------------------------------------------------

// Nyanroid's own file in the save folder: the story's place as a save of the PC's format (savedataNN.dat's), written
// when the app goes to the background and read once by the next session. The PC's own files are never touched.
inline constexpr const char* kResumeFile = "save/nyanroid-resume.dat";

// Whether the player could make a save now: a state whose window buttons offer the save button (the text state, a
// choice waiting at sub-state 2 where the menu calls the buttons, Hiver's click wait with buttons, Hiver's search),
// outside an ending replay (where the buttons disable it). The window shown or hidden alike (one click shows it).
bool placeSaveable(Game& game);

// The resume file's bytes for the place now: the save the save screen's YES would write had the player opened it
// here (the blob writer, S+0x419 = the state, the date; the thumbnail layer empty). The game is left as it was
// (S+0x419 and the live blob untouched). nullopt when no save can be made now (placeSaveable) or the writer fails.
std::optional<Bytes> keepPlace(Game& game);

// A fresh game (initialize() run, no frame yet) back at a kept place, as the title's load would bring it back
// (the boot's window mode from config.dat, then the load screen's restore and its entry of the saved script; no
// screen or fade around them). False, the game untouched, when the file is not a save of this game's format.
// May throw nyan::Error (a fault in the restore): the caller starts a fresh game then.
bool resumePlace(Game& game, const Bytes& file);

// --- FLOWERS.exe's start-up (WinMain: Hiver 0x4019c0, the same code in the four exes) -----------------------------

struct ExeStartup {
    std::string mutexName;    // CreateMutexW's name (0x4019cf), also the window class: the second-instance check
    std::string windowTitle;  // CreateWindowExW's title (0x401ffb; Ete's the localiser's), which FindWindowW looks for
    // The client size (0x433d78 / 0x433d7c, 1280 x 720), AdjustWindowRectEx'd to a window of style 0x10ca0000
    // (a caption, the system menu and a minimise box: no resizing, no maximise), centred on the display.
    int clientWidth = 1280, clientHeight = 720;
    std::string warningCaption, warningText;  // the small-display MessageBoxW (0x401b40 / 0x401b76; MB_ICONWARNING)
};
// Read from FLOWERS.exe's code and data; nullopt when it is not the four games' WinMain.
std::optional<ExeStartup> readExeStartup(const PeImage& exe);

// WinMain's display test (0x401b26..0x401b90) on a display of `width` x `height`: narrower than the client, the
// warning and a client as wide as the display, 9/16 as high ((w / 16) * 9, signed); else lower than 720, the warning
// and 1024 x 576. True when the warning is shown (the client size changed in `startup`).
bool shrinkForDisplay(ExeStartup& startup, int width, int height);

}  // namespace nyan::ig
