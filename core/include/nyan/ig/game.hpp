#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/ig/draw.hpp"
#include "nyan/ig/late.hpp"
#include "nyan/ig/fault.hpp"
#include "nyan/ig/font.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/globals.hpp"
#include "nyan/ig/save_data.hpp"
#include "nyan/ig/save_store.hpp"
#include "nyan/ig/screen_backlog.hpp"
#include "nyan/ig/screen_boot.hpp"
#include "nyan/ig/screen_config.hpp"
#include "nyan/ig/screen_extras.hpp"
#include "nyan/ig/screen_saveload.hpp"
#include "nyan/ig/screen_views.hpp"
#include "nyan/ig/script.hpp"
#include "nyan/ig/state_anim.hpp"
#include "nyan/ig/state_choice.hpp"
#include "nyan/ig/state_misc.hpp"
#include "nyan/ig/state_scene.hpp"
#include "nyan/ig/state_sound.hpp"
#include "nyan/ig/state_text.hpp"

namespace nyan::ig {

// Milliseconds as Script.dll reads them (timeGetTime), advanced by Himorogi's pacer (0x1000d620):
// SetMaxFPS (0x100091f0) stores the frame period as 0x3E80000 / fps, a 16.16 fixed-point
// millisecond count; each frame adds its whole milliseconds and carries the fraction. The exe asks
// for 55 fps (FLOWERS.exe 0x4019c0). Nyanroid's clock is virtual: it moves only when tick() is
// called, so every run of a script takes the same course.
class FrameClock {
public:
    explicit FrameClock(uint32_t fps = 55, uint32_t start = 100000);
    uint32_t now() const { return now_; }
    // One paced frame.
    void tick();
    // Moves the clock on by `ms` (a front end that follows real time).
    void advance(uint32_t ms) { now_ += ms; }
    // For smooth motion's notes, nothing the game reads: how long the frames between two readings `ms` apart really
    // took. The frames are all as long, the clock's whole milliseconds are not (18 or 19 of 18.18), and a motion shown
    // by them goes now 5 % faster and now slower. Readings no whole number of frames lies between (advance) are taken
    // as they are.
    double even(uint32_t ms) const;
    double period() const { return period_ / 65536.0; }

private:
    uint32_t period_;   // 16.16
    uint32_t fraction_ = 0;
    uint32_t now_;
};

// The input as Script.dll's latch (Hiver 0x10011870) copies it each frame from the raw globals the
// exports write (OnMouseDown/Up/Move/Wheel, OnKeyDown/Up).
struct Input {
    bool left = false;   // MK_LBUTTON (bit 0)
    bool right = false;  // MK_RBUTTON (bit 1)
    bool middle = false; // bit 4, never read by the games
    bool shift = false;  // bit 2, never read
    bool ctrl = false;   // bit 3: held skip
    int x = 0, y = 0;    // frame coordinates (1280 x 720)
    int wheel = 0;       // > 0 up (backlog), < 0 down (advance)
};

// Values of the state byte (Hiver S+0x418, Automne S+0x418, Ete S+0x3d0, Printemps S+0x3c5) that
// mean the same in all four games (vm.md 2.3, 2.4). The rest differ: see stateFor().
namespace states {
constexpr uint8_t Logos = 0, Title = 1, Run = 2, Text = 3, SceneChange = 4, Wait = 5, Halt = 6, Choice = 7,
                  Notebook = 9, Save = 0xa, Load = 0xb, Config = 0xc, ExitMenu = 0xd, Backlog = 0xe, SeWait = 0x11,
                  ClickWait = 0x12, LayerTween = 0x19, Movie = 0x1a, QuickLoad = 0x1c, Flash = 0x1d, Extras = 0x1e;
}

// The states whose numbers differ between Hiver and the three older games (the screen-object tables in game.cpp
// list every screen state of each game).
enum class StateKind {
    Search, Op62, Op63, CreditsA, CreditsB, WindowFade, EndingView,
    SecondBoot,    // the boot logos' second part: Hiver 0x2c (config + 0xd2 == 1), the others 0x2b
    SecondBootGf,  // Hiver 0x2d (config + 0xd2 == 2); none in the others
    Comic,         // the extras' four-panel comic: Hiver 0x24, the others 0x22
    MovieView,     // the extras' movie view: Hiver 0x22; none in the others
    ReplayDead,    // the exit menu's I+0x1b0 == 2 branch (no case in any switch): Hiver 0x2b, the others 0x2a
};
// A kind a game does not have.
constexpr uint8_t kNoState = 0xff;
uint8_t stateFor(Volume volume, StateKind kind);

// The interpreter object's fields the loop and many opcodes share (Hiver I = DAT_10b2b4f4; offsets
// per game in vm.md 3.1). Positions are byte offsets from the start of the loaded script ("base").
struct Interpreter {
    Bytes script;            // I+0x21e0: the loaded script, NOTed, with a NUL after its last byte
    std::string scriptName;  // the name the loader was last given (where(), the tools); the DLL's copy of it,
                             // S+0x31eac, is SceneState::scriptName (saves and snapshots copy that)
    // The buffer's pointer I+0x21e0 holds zero (an overrun's, interp_bytes.cpp): only the loader reads it, and frees
    // it unless zero (sh 1001d694..1001d6af); the next load stores the new buffer. Until then the old one is leaked.
    bool bufferNull = false;
    uint32_t pc = 0;         // I+0x21e8
    uint32_t resume = 0;     // I+0x21ec: the save point; ops store their next pc here
    // I+0x2130 (sp +0x1ff2, se +0x21d6, sa +0x21da): run many per frame. A byte: an overrun may store any value
    // there (op 1d's length, op 48), and every reader in the four DLLs compares it with zero (CMP with 0 or a
    // register just zeroed), as Nyanroid's do.
    uint8_t fastForward = 0;
    uint8_t waitSub = 0;     // I+0x223d (sp +0x2051, se +0x2235, sa +0x2239): the generic wait sub-state
                             // (states 5, 0x11, 0x12, 0x19)
    // The five mode bytes (opened in game, skip, auto and Hiver's two stashes) are bytes, not bools: the code stores
    // 0 / 1 (and Hiver's toggles SETZ), but an overrun through the byte view may store any value, and each reader
    // makes the DLL's own test at its site (CMP with 0 or a register just zeroed, CMP with 1, SETZ), so Nyanroid's
    // readers write the test out: `!= 0`, `== 1` or `== 0` (the sites per game in the readers' comments).
    // skip: tested `== 1` by the skip test (sh 1001e4af / 1001e4bc, sp 1001b0bf / 1001b0cc, se 1001acbf / 1001accc,
    // sa 1001b12f / 1001b13c) and its inline copy in the voice op (sh 10021bf5 / 10021c06, sp 1001e30d / 1001e31e,
    // se 1001e16d / 1001e17e, sa 1001e7fd / 1001e80e), the indicators, the click wait and the two loops' preamble;
    // `!= 0` by the per-frame click, the window buttons' rules and highlight; `== 0` by Hiver's toggles (SETZ).
    // auto: `== 1` by the indicators only; `!= 0` everywhere else; `== 0` by Hiver's toggles.
    uint8_t skip = 0;        // I+0x27b9 (sp +0x2915, se +0x2795, sa +0x27b5; window button 4)
    uint8_t autoMode = 0;    // I+0x27ba (sp +0x2916, se +0x2796, sa +0x27b6; window button 5)
    // Hiver only: skip and auto as the menus' constructors stash them when S+0x419 is 0x25 or 7 (I+0x27bb = skip,
    // I+0x27bc = auto, then both 0: config 10005a8d / 10005aba, exit menu 10008ace / 10008afb, load 1000cc1a /
    // 1000cc47, save 10017e7c / 10017ea9, backlog 1000123e..10001294) and put back as they close (config
    // 10007175 / 10007197, exit menu 100095fc..10009625, load 1000e305 / 1000e327, save 100193cd / 100193ef,
    // backlog 10002350..10002384). The interpreter reset zeroes both (1001d493 / 1001d499). The older games have
    // no such bytes: their LOGFONT follows the auto byte (sp I+0x2918, se +0x2798, sa +0x27b8).
    // Only copied (MOV / MOVZX byte to byte, the sites above): no code tests them.
    uint8_t stashedSkip = 0;  // I+0x27bb
    uint8_t stashedAuto = 0;  // I+0x27bc
    uint8_t replay = 0;      // I+0x1b0: ending replay from the extras (0 in play)
    uint8_t choiceDepth = 0; // I+0x509: the choice-snapshot depth (se/sa/sh)
    // I+0x27b8 (sp +0x2914, se +0x2794, sa +0x27b4): every reader in the four DLLs tests it against 0 (CMP with 0 or a
    // register just zeroed: sh 10005b2d, 10006213, 1000715d, 10007674, 1000cdcb, 1000d7e8, 1000e2ed, 1000f1c4,
    // 1003842e, 10038a53, 100393b4; sp 10005a19, 10006103, 1000763a, 1000c2e8, 1000cc38, 1000e3ba, 1002f88b,
    // 1002fe23, 10030934; se 100059e9, 100060d3, 100075aa, 1000c5f8, 1000cf48, 1000e76a, 100330db, 100336f3, 10034144;
    // sa 10005a19, 10006103, 1000777a, 1000c828, 1000d178, 1000e99a, 100335eb, 10033bd3, 100347c4), so `!= 0`.
    uint8_t openedInGame = 0;
    // I+0x2245 (sp +0x2059, se +0x223d, sa +0x2241): the window shown. A byte: the code stores 0 / 1; the scene draw
    // tests it against 0 (sh 10023fef) and the two text loops and the menu against 1 and then 0 (sh 100277e6 /
    // 10027824, 10028d53 / 10028d91, 10029895 / 100298d3: `CMP AL,1; JNZ; ...; TEST AL,AL; JNZ`), so an overrun's
    // other value draws the window and makes neither branch run.
    uint8_t windowShown = 1;
    uint32_t messageId = 0;     // I+0x21f4 (sp +0x2008, se +0x21ec, sa +0x21f0): the current line's id (op 0c),
                                // the read-flag index
    uint32_t waitDuration = 0;  // I+0x21fc (sp +0x2010, se +0x21f4, sa +0x21f8): op 0e's milliseconds (op 83's
                                // repeat count shares it)
    Stamp waitStart;            // I+0x22a0 (sp +0x2098, se +0x227c, sa +0x229c): stamped by state 5's first frame
    // Bytes some opcodes store and nothing in the four DLLs reads except saves (kept for them).
    uint8_t byte59 = 1;  // I+0x1e7 (sp +0x1bf); the constructor and the reset set 1
    uint8_t byteB7 = 0;  // I+0x63e (sp +0x812, se +0x63a)
    uint8_t byteB8 = 0;  // I+0x1e6 (sp +0x1be)
    uint8_t creditsEnding = 0;  // I+0x4f8 (Automne, Hiver: op 3a)
    // The byte view's own bytes (interp_bytes.hpp): the bytes an overrun stored over constants no code reads and over
    // bytes no code stores (I offset -> byte). The interpreter is never deleted before exit: they last.
    std::map<uint32_t, uint8_t> bytes;
    // (the byte view) For each stray layer op 9c made (SceneState::strayLayers, by its dword's I offset): the store
    // count of what lies under each of the dword's four bytes when it was made (Late::stores, Stamp::stores, `resets`
    // for the constants the reset stores again; 0 for the rest), so that a later store of the DLL's own code over
    // one of them is seen (interp_bytes.hpp strayOverwritten); and the interpreter resets' count.
    std::map<uint32_t, std::array<uint32_t, 4>> strayStores;
    uint32_t resets = 0;
};

// Himorogi's built-in screen transition (SetTransitionType 0x10009f90, BeginTransition 0x10009fd0,
// EndTransition 0x1000a010, WaitTransition 0x1000a030; the thread loop's part after UpdateFrame,
// FUN_10009570 1000969c..1000994f): the frame is captured and faded from over one of 9 types (table
// 0x1004dbac), progress (now - start) * 256 / duration. The renderer draws it (step 4).
// The initial values are Himorogi's .data (the same Himorogi.dll in all four games): type 0x100 (no type of
// the table, so a fade begun without SetTransitionType draws nothing at 1000970b..10009710) and done 1
// (WaitTransition is true before the first BeginTransition); the rest are .bss.
struct Transition {
    int type = 0x100;       // 0x1004c1c8 (.data 00 01 00 00)
    uint32_t duration = 0;  // 0x1004f4a0
    uint32_t start = 0;     // 0x1004f49c
    bool active = false;    // 0x1004f169: begun
    bool started = false;   // 0x1004f16a: the screen captured, the fade running
    bool done = true;       // 0x1004c18e (.data 01): what WaitTransition returns
};

class Game;

// An opcode's handler: does what the DLL's handler does and returns the next pc, as the handler's
// EAX (an offset from base).
using OpHandler = std::function<uint32_t(Game&, const Instruction&)>;
// A state's frame function, called once per UpdateFrame while the state byte holds its value.
using StateFrame = std::function<void(Game&)>;

// A state's screen object (Script.dll's operator new'd object behind a global pointer, e.g. Hiver's save screen
// DAT_10b2b4f0): the state switch's enter pass makes it when the state holds its value and the pointer is null,
// the exit pass destroys it once the state holds another (Game::updateFrame).
struct ScreenObject {
    std::function<bool(const Game&)> exists;  // the global pointer is set
    StateFrame create;                        // operator new + the constructor (+ the pointer stored)
    StateFrame destroy;                       // the destructor + delete (+ the pointer zeroed)
};

// Where each part of the engine plugs in its opcodes, states, per-frame work and its share of the
// interpreter reset. Every ops_*.cpp file registers its own in register<Part>().
class Registry {
public:
    // Nyanroid's status for an opcode, as the catalogue shows it: "Done (EXE)" (stored and used by the
    // update or the renderer, read in the binaries), "Partial" (say what is missing in a comment),
    // "Fitted", "Guess", "Stub".
    void op(uint8_t op, OpHandler handler, const char* status = "Done (EXE)") {
        ops_[op] = std::move(handler);
        status_[op] = status;
    }
    // Changes a registered opcode's status (after its handler, with the reason in a comment).
    void status(uint8_t op, const char* status) { status_[op] = status; }
    // A state's frame function (one per state: a second registration of the same value makes Game's constructor
    // fail, so that two parts cannot both claim a state).
    void state(uint8_t value, StateFrame frame) {
        if (!states_.emplace(value, std::move(frame)).second) twice_.push_back("state " + std::to_string(value));
    }
    // Work UpdateFrame does after the state machine (Hiver 1000c7a1..1000c92e: sound ramps and fades).
    void afterFrame(StateFrame fn) { afterFrame_.push_back(std::move(fn)); }
    // Work the per-frame draw does before the state machine (Hiver FUN_1000b170 calls the scene draw
    // FUN_10023d80, whose sprite tweens and animations run on the clock and whose draws go into the frame's
    // list); in registration order, before the 16 overlays.
    void draw(StateFrame fn) { draw_.push_back(std::move(fn)); }
    // The per-frame draw's screen switch on the state (Hiver 1000b2f5..1000b45b: the menus, the movie layer,
    // the credits), after the 16 overlays and before the black fade layer.
    void screen(StateFrame fn) { screen_.push_back(std::move(fn)); }
    // A part's share of the interpreter reset (Hiver FUN_1001d470 with FUN_1001cf00 and FUN_1000bd70;
    // Automne FUN_1001a160, Ete FUN_10019d60, Printemps FUN_10019db0), run by Game::resetInterpreter().
    void reset(StateFrame fn) { reset_.push_back(std::move(fn)); }
    // The screen object of `state` (one per state; the state must be in the game's object table in game.cpp, or
    // Game's constructor fails, as it does for a second object of the same state). The passes run the objects in
    // that table's order, not in registration order.
    void object(uint8_t state, ScreenObject object) {
        if (!objects_.emplace(state, std::move(object)).second) twice_.push_back("object " + std::to_string(state));
    }
    // The quit dialog (Hiver 1000c1d0..1000c761, the others the same; vm.md 2.6): `logic` runs at the start of
    // UpdateFrame while the exit is requested (before the per-frame draw, in place of the state machine), `draw`
    // after the state machine while it is (1000c7b3..1000c878). One of each (a second call makes Game's
    // constructor fail).
    void quitDialog(StateFrame logic, StateFrame draw) {
        if (quitLogic_ || quitDraw_) twice_.push_back("quit dialog");
        quitLogic_ = std::move(logic);
        quitDraw_ = std::move(draw);
    }
    // Work Initialize does after the config and state 0 (Hiver 0x1000bff5..0x1000c145: the quit dialog's
    // rectangles and its two layers), run by Game::initialize() in registration order.
    void init(StateFrame fn) { init_.push_back(std::move(fn)); }

private:
    friend class Game;
    std::array<OpHandler, 256> ops_{};
    std::array<const char*, 256> status_{};
    std::vector<StateFrame> draw_;
    std::vector<StateFrame> screen_;
    std::vector<StateFrame> reset_;
    std::map<uint8_t, StateFrame> states_;
    std::vector<StateFrame> afterFrame_;
    std::map<uint8_t, ScreenObject> objects_;
    StateFrame quitLogic_, quitDraw_;
    std::vector<StateFrame> init_;
    std::vector<std::string> twice_;  // what was registered more than once
};

// What a run of the engine noticed that the PC would show as an error or a missing file.
struct Diagnostics {
    std::set<std::string> missingAssets;       // "bgimage/xxx.bmp" opened and not found
    std::map<uint8_t, size_t> unhandledOps;     // opcodes Nyanroid has no handler for, by count
    std::map<uint8_t, size_t> unhandledStates;  // state values Nyanroid has no frame function for
    std::vector<std::string> errors;            // what went wrong, with the script and position
    std::vector<std::string> warnings;          // what the DLL passes over silently (a sound that does not decode)
    std::string crash;                          // the fault that ended the game (fault.hpp); "" while it runs
    std::string hang;                           // the loop the frame never leaves (fault.hpp FrameHang); "" if none
    // The dispatcher's message box (Game::messageBox) while it is open: its caption and text, for the host to show
    // ("" when none is open); messageBoxes counts the boxes opened (a host tells a new box from the same one by it).
    std::string messageBoxCaption, messageBox;
    uint32_t messageBoxes = 0;
};

// One of the 16 overlay layers the per-frame draw draws over the scene (Hiver DAT_1008bb90[0..15],
// arguments from S+0x434.. 0x200 bytes apart; Printemps 0x10080930, Ete 0x10084990, Automne 0x10085a10;
// vm.md 2.5): the boot logos, the credits, the quick load's black layer.
struct Overlay {
    std::string image;  // the picture the layer holds ("" with a colour fill)
    uint32_t fill = 0;  // ARGB when the layer is a FillRectLayer one
    bool present = false;
    // The layer's visible flag (D3D9Layer +0x88, set through vtbl+0x3c, SetVisible): DrawLayerXYWHAlpha draws
    // nothing for a hidden layer (Himorogi 0x10005cf2..0x10005d08). CreateLayer makes it visible.
    bool visible = true;
    bool missing = false;  // `image` did not open: the layer's texture is empty (0 x 0) and nothing is drawn
    int32_t width = 0, height = 0;  // the layer's size (CreateLayer's, or the picture's): its texture's
    int32_t dstX = 0, dstY = 0, dstW = 0, dstH = 0;  // S+0x434, +0x634, +0x834, +0xa34 (+ 4 * slot)
    int32_t srcX = 0, srcY = 0, srcW = 0, srcH = 0;  // S+0xc34, +0xe34, +0x1034, +0x1234
    int32_t alpha = 0;                               // S+0x1434
    // The slot's layer pointer (Hiver 0x1008bb90 + 4 * slot, sp 0x10080930, se 0x10084990, sa 0x10085a10) while
    // no layer is present: 0, or what a store of the script's left there (globals.cpp writeDataByte). The draw and
    // the clear read through a non-zero one (Game::clearOverlay, the per-frame draw).
    uint32_t wild = 0;
};

// What the game asks of the host besides drawing and sound: Himorogi's cursor calls.
struct HostRequests {
    int cursor = -1;           // SetMouseCursor (Hiver only): the exe's cursor resource id; -1 none asked
    bool cursorMoved = false;  // MoveMouseCursor (Himorogi 0x10003b60) this frame
    int cursorX = 0, cursorY = 0;
    // Himorogi's window mode (0x1004c804: 0 windowed, 1 full screen; GetWindowMode 0x10003620) and enlarge mode
    // (0x1004c80c: 1 fit with bars, 3 stretch; full screen only), as the exe sets them up (SetEnlargeMode(1),
    // SetWindowMode(0)): a host shows the frame by these. Script.dll's SetWindowMode / SetEnlargeMode only store a
    // request (0x1004c810 / 0x1004c818: Game::setWindowMode / setEnlargeMode), which Game::updateFrameBuffer applies.
    int windowMode = 0, enlargeMode = 1;
    int windowModeRequest = 0, enlargeModeRequest = 1;
    bool modePosted = false;  // UpdateFrameBuffer posted WM_USER for a request at the end of the last frame
};

// One Flowers game as Script.dll runs it: the per-frame state machine (UpdateFrame), the interpreter,
// the input latch, the config block and the variables. Headless: the renderer and the mixer read its
// state (steps 4 and 5). One Game per folder.
class Game {
public:
    explicit Game(std::shared_ptr<GameFiles> files);

    Volume volume() const { return volume_; }
    const GameFiles& files() const { return *files_; }
    FrameClock& clock() { return clock_; }
    const FrameClock& clock() const { return clock_; }
    uint32_t now() const { return clock_.now(); }

    // --- The exports the host calls (Script.dll Hiver 0x1000c930..0x1000ca00) ---
    // OnMouseDown / OnMouseUp: the MK_ word after the event, and the position.
    void mouseButtons(uint32_t mk, int x, int y);
    void mouseMove(int x, int y);
    void mouseWheel(int delta);
    void keyDown(uint32_t vk);
    void keyUp(uint32_t vk);
    // OnExit (Hiver 0x1000ca00, sp 0x1000bfa0, se 0x1000c2b0, sa 0x1000c4e0): the exit-requested byte (Hiver
    // 0x10b2b4a1, sp 0x104a7161, se 0x10a42605, sa 0x10a436a9) = 1, which opens the quit dialog
    // (Registry::quitDialog). The host sends it when the player closes the window.
    void requestExit() { setExitRequested(true); }
    // The byte != 0, as each of its readers tests it (globals.cpp storeBool).
    bool exitRequested() const { return exitRequested_; }
    // The dialog closing (sub-state 2's end, Hiver 1000c64e..: the byte back to 0). The DLL's own store of 0 / 1.
    void setExitRequested(bool value);
    // The run flag (Hiver 0x10b2b4a0, sp 0x104a7160, se 0x10a42604, sa 0x10a436a8) = 0: UpdateFrame returns 0 and
    // the host ends the game (the quit dialog's first button, 1000c63d; the exit menu's quit).
    void quit();
    bool running() const { return running_; }
    // A fault that ends the PC's process (fault.hpp): throws ProcessEnd with `what` (the position is added), which
    // updateFrame / initialize catch. crashed(): the game ended so; updateFrame then returns 0 at once.
    [[noreturn]] void crash(const std::string& what) const;
    bool crashed() const { return !diag_.crash.empty(); }
    // A loop the PC's frame thread never leaves (fault.hpp FrameHang): throws FrameHang with `what` (the position is
    // added), which updateFrame catches and records (Diagnostics::hang, also as an error). hung(): from then on
    // updateFrame does nothing and returns true, frame() stays the last finished frame (the PC's window keeps the
    // last picture it presented), and only the host's closing of the window ends the game.
    [[noreturn]] void hang(const std::string& what) const;
    bool hung() const { return !diag_.hang.empty(); }
    // The dispatcher's default case (D; Hiver 0x1001e1ee..0x1001e215, sp 1001ae23.., se 1001aa0c.., sa 1001ae68..):
    // MessageBoxW(NULL, text, caption, MB_OK) on the frame thread, which waits in it with the frame lock held: no
    // frame is presented and nothing in the game moves until the player answers it. messageBoxOpen(): the box is up
    // (Diagnostics::messageBox holds its text); updateFrame does nothing and returns true, frame() is the last
    // finished frame. closeMessageBox(): the player's OK; the dispatcher returns the same pc and the frame runs on to
    // its end (the box's frame is then the finished one), so the next frame's step opens the box again. Under a
    // fast-forward the step's loop dispatches the same opcode again inside the same frame: the box comes back at
    // every OK and the frame never ends (a hang with the box up; closeMessageBox opens the next box). Returns the
    // run flag, as updateFrame.
    bool messageBoxOpen() const { return boxOpen_; }
    bool closeMessageBox();
    // Initialize (Hiver 0x1000bf50, sp 0x1000b5c0, se 0x1000b870, sa 0x1000baa0), after the front end has set the
    // save store: the config defaults (Hiver FUN_10008780), save/config.dat read over them (0x1000bf7e..0x1000bfa2,
    // see setConfig), the run flag 1 (0x1000bfbd), the state object's state 0 (0x1000c013), then the parts' init
    // work (Registry::init: the quit dialog's rectangles and layers, 0x1000bff5..0x1000c145). The constructor has
    // already set the defaults and state 0, so a game that never calls this runs as before.
    void initialize();
    // UpdateFrame (Hiver 0x1000c1b0; vm.md 2.1): one frame of the game. Returns the run flag (false: the game
    // asked to quit). The order: the input latch (FUN_10011870); while the exit is requested the quit dialog's
    // logic (1000c1c4..1000c784); the per-frame draw (FUN_1000b170, 1000c787); unless the exit is requested the
    // state switch (FUN_1000acf0, 1000c7a1): the enter pass, the state's function, the exit pass; the quit
    // dialog's draw while the exit is requested (also when it was requested during the switch, 1000c7a6); the
    // sound updates (Registry::afterFrame, 1000c881..1000c92e); then Himorogi's transition step after it.
    bool updateFrame();
    // A long frame (Game::step's slice bound reached under a fast-forward): the PC's frame thread is still in the step
    // function's loop (sh 0x1001d8c0..0x1001d8e6, sp 1001a5a0..1001a5c5, se 1001a140..1001a166, sa 1001a550..
    // 1001a576), which has no bound of its own and leaves only when the fast-forward flag clears. The frame stays
    // open: nothing is presented (frame() is the last finished frame), the input is not latched, and the next
    // updateFrame runs the same loop on (another slice) instead of a new frame; when the loop leaves, that call finishes
    // the frame (the exit pass, the quit dialog's draw, the sound updates, the transition step, UpdateFrameBuffer), as
    // closeMessageBox finishes the box's frame. A host does not tick the clock for such a call (it is no new frame);
    // the PC's timeGetTime moves on all the same while the loop runs, so a host that follows real time advances the
    // clock by it (ig_session.cpp). A loop that never ends stays open for good: the PC's hang.
    bool frameOpen() const { return frameOpen_; }
    // A hang, an open message box or a long frame: the PC's frame thread has not left its UpdateFrame.
    bool frozen() const { return hung() || boxOpen_ || frameOpen_; }

    // --- The state machine ---
    uint8_t state() const { return state_; }
    void setState(uint8_t value) { state_ = value; }
    uint8_t returnState() const { return returnState_; }  // S+0x419: where a menu goes back to
    void setReturnState(uint8_t value) {
        returnState_ = value;
        returnStateStored_ = true;
    }
    // Whether code has stored S+0x419 yet: neither the constructor nor a reset does, so in Printemps (whose S holds
    // the heap's bytes, SceneState::stateKnown) it is the heap's byte until the first store.
    bool returnStateStored() const { return returnStateStored_; }
    // The Enter latch S+0x423b3 (sp S+0x4295e, se S+0x4236b): OnKeyDown presses the left button only while it is 0,
    // then stores 1; OnKeyUp stores 0. A byte: a script's store may leave any value there.
    uint8_t enterLatch() const { return enterLatch_; }
    void setEnterLatch(uint8_t value) { enterLatch_ = value; }
    // Whether the screen object of `state` exists (its global pointer is set); false for a state Nyanroid has none for.
    bool screenObjectExists(uint8_t state) const;

    // --- The interpreter ---
    Interpreter& interp() { return interp_; }
    const Interpreter& interp() const { return interp_; }
    // The script loader (Hiver FUN_1001d660): reads script/<name>, NOTs it, base = pc = resume = 0.
    // A missing script leaves an empty buffer (a single NUL byte), as the DLL does.
    void loadScript(const std::string& name);
    // Starts a script as the title's new game does (state 2 from its first instruction).
    void startScript(const std::string& name);
    // The step function (Hiver FUN_1001d880): one instruction, or while fastForward many (a slice of them at a time:
    // past it the frame stays open, frameOpen(); a later call runs the loop on).
    void step();
    // The current script's bytes (with the trailing NUL), for handlers that read past the header.
    ByteSpan script() const { return ByteSpan(interp_.script); }
    // Nyanroid's read-ahead hint (no part of the PC's run, which reads each file when an op asks for it): the files
    // the next `maxInstructions` instructions from pc name, as their ops would build the paths (0f, 10, ae:
    // "bgimage/" + name; 12, b4: "fgimage/" + name; 9c: either; 22: "bgm/" + name + ".ogg"; 28: "se/" + name +
    // ".ogg"), in order, each once, only those the archives hold. It follows op 0d's jump and stops at a script load,
    // an instruction that stalls or one that does not decode. A guess for the host's prefetching only: what a later
    // op opens is decided when it runs.
    std::vector<std::string> upcomingFiles(size_t maxInstructions) const;

    // --- Data ---
    // The 256 script variables (Hiver G+0x31fac), for Nyanroid's own callers (the snapshot, the saves, the name block,
    // the gauge): a uint8_t index is always one of them. A script's index goes through readVar / writeVar.
    int32_t& var(uint8_t index) { return vars_[index]; }
    int32_t var(uint8_t index) const { return vars_[index]; }
    // A script's variable index as ops 04 / 05 / 06..0b take it (S + vars + 4 * index, no bound, 32-bit wrap): the
    // 256 above, or the little-endian dword of G's name block it lands on (the tables after the variables, the
    // name buffers before them: SceneState's bytes; the backlog block before those: TextState's count and columns;
    // read and stored through nameByte / setNameByte), or S's other fields (stateByte); past S the fault's class (A
    // no-access for every placement, else B), thrown or ended there.
    int32_t readVar(uint32_t index);
    void writeVar(uint32_t index, int32_t value);
    // The config block (save/config.dat, 0x10ad4 bytes; Hiver at 0x1007afb8, Automne 0x10074e38, Ete
    // 0x10073db8, Printemps 0x1006fd58): settings, flags, read flags, the system table.
    Bytes& config() { return config_; }
    // A saved save/config.dat read over the block as Initialize and the boot screens do (Hiver 0x1000bf94..
    // 0x1000bfa2: Read(stream, config, 0x10ad4) with no size check): a shorter file replaces only the bytes it
    // has, a longer one only its first 0x10ad4.
    void setConfig(const Bytes& block);
    // The config defaults function (Hiver FUN_10008780, sp FUN_10008470, se FUN_10008340, sa FUN_10008520) over the
    // block: Initialize and every boot screen's constructor run it before reading config.dat.
    void applyConfigDefaults();
    // A byte of the block as the DLL reads it, at config + offset (mod 2^32, as the DLL's address arithmetic wraps:
    // a caller's negative index lands before the block): inside the block its byte; outside, Script.dll's byte there
    // by the shared rule (readDllByte): the PC's byte where it can be read, the game ended where the read faults for
    // every load address (A), else nyan::Error (the error and state 6, B or C as the message says).
    uint8_t configByte(size_t offset) const;
    // The same read as a result instead of an error (A still ends the game): for a caller whose path depends on the
    // byte only sometimes (the movie's seen flags). `access` names the DLL's instruction, `name` what the byte is.
    ByteRead readConfig(size_t offset, const std::string& access = "the DLL's byte read",
                        const std::string& name = {}) const;
    // The DLL's byte store at config + offset: inside the block the byte; outside, writeDllByte's rule (a read-only
    // page or memory no-access for every load address ends the game, A).
    void setConfigByte(size_t offset, uint8_t value, const std::string& access = "the DLL's byte store",
                       const std::string& name = {});
    // The signed dword at a config offset (the volumes +0xc / +0x10 / +0x14, the voice rows +0x18 + 4 * i, the
    // text and auto speeds +4 / +8, the window opacity +0xc8, the last-saved page and slot +0x10aa0 / +0x10aa4),
    // little-endian as the DLL reads it. Throws nyan::Error past the block.
    int32_t configDword(size_t offset) const;
    void setConfigDword(size_t offset, int32_t value);
    static constexpr size_t kConfigSize = 0x10ad4;
    // The read-flag table (0x10000 bytes at config + 0xa60; Hiver 0x1007ba18), indexed by op 0c's id: the read
    // (configByte's rule) and the store (setConfigByte's).
    uint8_t readFlag(uint32_t id) const;
    void setReadFlag(uint32_t id, uint8_t value);

    // --- Script.dll's bytes Nyanroid does not keep as its own fields (fault.hpp: the shared rule) ---
    // The DLL's byte read at Script.dll + rva (module-relative, so the same byte wherever the DLL is loaded; past the
    // image it depends on the load address): in .data the global as Nyanroid keeps it (readDataByte, globals.hpp's
    // layout) or Unknown (a value the binaries do not settle: B; the static CRT's data and the constant tables: C); in
    // the older games' .add its live byte; in a read-only part the file's byte as the loader maps it, or the byte Hiver's fan patch
    // wrote there (C, exact; fault.hpp FanPatch), Unknown where the byte follows the load addresses (the loader's
    // relocations, ImageBase and import table, the fan patch's hook displacements: B); past the image the game ends
    // where noAccessWherever proves the read faults (A), else MayFault (B). `what` names the byte for messages,
    // `access` the DLL's instruction.
    ByteRead readDllByte(uint32_t rva, const std::string& what, const std::string& access) const;
    // The DLL's byte store there: on .data writeDataByte's rule (globals.hpp: Nyanroid's field for the global changes
    // as the PC's byte does; a heap pointer B; the static CRT's data and the constant tables C, the error and state
    // 6); on the older games' .add the live byte (DllGlobals); a read-only part of the image (the headers, .text,
    // .rdata, .rsrc, .reloc, .patch: their protection holds, fault.hpp DllLayout) or memory no-access for every load
    // address ends the game (A); elsewhere past the image B.
    void writeDllByte(uint32_t rva, uint8_t value, const std::string& what, const std::string& access);
    // readDllByte, but the older games' .add as the loader mapped it (a copy made at Initialize, before any store).
    ByteRead readDllByteAsLoaded(uint32_t rva, const std::string& what, const std::string& access) const;
    // A LOGFONT face a constructor's wsprintfW copies now from the DLL's string at `va` (UTF-8), as the run has
    // left its bytes (the older games' .add). Throws nyan::Error (C) for a '%' or a name past lfFaceName's 32 WCHARs.
    std::string liveFace(uint32_t va) const;

    // The skip test (Hiver FUN_1001e4a0): skip mode on and either "skip unread" (config + 3 == 1) or the
    // current line already read.
    bool skipping();
    // Himorogi's transition exports. SetTransitionType is ignored while one is started; BeginTransition
    // while one is active (it sets active, done 0, the duration, 0 becoming 1); EndTransition sets done
    // if active and started; WaitTransition returns done.
    void setTransitionType(int type);
    void beginTransition(uint32_t ms);
    void endTransition();
    bool transitionDone() const { return transition.done; }
    Transition transition;

    // The interpreter reset (Hiver FUN_1001d470, Automne FUN_1001a160, Ete FUN_10019d60, Printemps
    // FUN_10019db0): every part's share (Registry::reset), the variables and S+0x404 (FUN_1000bd70), and
    // the core fields. The title, a load, the exit menu's "to title", the quick load, op 01's replay
    // path and back-to-choice call it.
    void resetInterpreter();

    // The CRT's rand (Hiver 0x10051d78, the same LCG in all four; holdrand starts at 1): one sequence
    // shared by every caller, as in the DLL.
    uint32_t rand();
    // Himorogi's GetWindowMode (0x10003620): the window mode (HostRequests::windowMode; 0, windowed, as the exe sets
    // it up, until the config screen or the boot asks for full screen).
    int windowMode() const { return host.windowMode; }
    // Himorogi's SetMouseCursor / MoveMouseCursor: recorded for the host; a move reaches the game as a
    // mouse move would (WM_MOUSEMOVE to OnMouseMove).
    void setMouseCursor(int id) { host.cursor = id; }
    void moveMouseCursor(int x, int y);
    HostRequests host;
    // Himorogi's SetWindowMode (0x10003630: 0..1, unsigned) and SetEnlargeMode (0x10003680: 0..3): the request
    // stored, another value ignored.
    void setWindowMode(int mode) {
        if (static_cast<unsigned>(mode) <= 1) host.windowModeRequest = mode;
    }
    void setEnlargeMode(int mode) {
        if (static_cast<unsigned>(mode) <= 3) host.enlargeModeRequest = mode;
    }
    // After each frame Himorogi's UpdateFrameBuffer (0x100038d0, 0x10003937..0x10003970) posts WM_USER while a
    // request differs from the current mode, and the exe's NotifyFrameBuffer (0x10003990) applies the enlarge mode
    // (0x10003a0e..0x10003a31) and, under the frame lock, the window mode (0x10003a51..0x10003a7f).
    // The frame thread (Himorogi 0x10009632..0x10009993) leaves the frame lock 0x1004f5d0 after UpdateFrame and the
    // transition step (10009972), waits in the frame limiter (1000997d: 0x1000d620), calls UpdateFrameBuffer
    // (10009982; it posts WM_USER at 10003970 holding the lock) and loops straight back to EnterCriticalSection
    // (10009637). The window thread's NotifyFrameBuffer waits for the lock (10003a5e) while the next frame runs and
    // takes it at that frame's leave, during the limiter's Sleep: a request made in frame N lands after frame N + 1,
    // which still reads the old GetWindowMode. The enlarge mode is set without the lock (10003a0e..10003a31) while
    // frame N + 1 runs; Script.dll never reads GetEnlargeMode, so only a host sees when. Game::updateFrame calls this
    // last (UpdateFrameBuffer at 10009982).
    // While a frame is frozen (frozen()), the window thread's NotifyFrameBuffer runs only up to the frame lock (below:
    // windowThreadWaiting).
    void updateFrameBuffer() {
        if (host.modePosted) notifyFrameBuffer();
        host.modePosted = host.windowMode != host.windowModeRequest || host.enlargeMode != host.enlargeModeRequest;
    }
    // NotifyFrameBuffer (0x10003990), the exe's WM_USER answer (FLOWERS.exe 0x401e7f): the requests applied, the
    // buffering mode (0x100039fc..0x10003a09; always 3, SetBufferingMode has no caller), the enlarge mode
    // (0x10003a0e..0x10003a31) and the window mode (0x10003a51..0x10003a7f). Its ShowCursor match with the hidden flag
    // 0x1004f168 (0x100039d4..0x100039fa) changes nothing (only HideMouseCursor sets the flag, and no module calls
    // it); the window and device work (H:FUN_100041d0, FUN_10004050, FB+0xc) is the host's showing of the two modes.
    void notifyFrameBuffer() {
        host.enlargeMode = host.enlargeModeRequest;
        host.windowMode = host.windowModeRequest;
    }
    // ChangeWindowMode (0x100035f0), the exe's Alt+Enter (WM_SYSKEYDOWN with VK_RETURN, FLOWERS.exe
    // 0x401db0..0x401dbc: ChangeWindowMode(GetWindowMode() == 0)): a mode below 2 (unsigned) becomes the request, then
    // SendMessageW(WM_USER) runs NotifyFrameBuffer on the window thread at once (0x1000360d). Between two frames it
    // applies both modes now. While the frame is frozen (a hang, the message box, a long frame) the frame thread holds
    // the frame lock 0x1004f5d0 (taken at 0x10009632/0x10009637, left only after UpdateFrame at 0x1000996d/
    // 0x10009972), and NotifyFrameBuffer waits for it (beginNotify): the window mode lands when the frame ends
    // (finishFrame), never during a hang. Returns 1 (0x10003613).
    int changeWindowMode(int mode) {
        if (static_cast<unsigned>(mode) < 2) host.windowModeRequest = mode;
        if (frozen()) beginNotify();
        else notifyFrameBuffer();
        return 1;
    }
    // The window thread waits in NotifyFrameBuffer for the frame lock the frozen frame holds (Alt+Enter's, or the
    // WM_USER UpdateFrameBuffer posted at the end of the last finished frame, which the window thread takes up while
    // this frame runs). Windows queues the window's later messages until it gets the lock: a host keeps the input it
    // would give the exports (OnMouseDown, OnKeyDown, OnExit, Alt+Enter ...) and gives it, in order, once the frame
    // has ended (windowThreadWaiting() false again); during a hang, never (the PC's window is "not responding").
    bool windowThreadWaiting() const { return windowWaiting_; }

    // The 16 overlay layers, the black fade layer (Hiver S+0x410 with alpha S+0x414; Ete S+0x3c8 /
    // +0x3cc; none in Printemps; drawn full-screen, 1280 x 720, by the per-frame draw) and the two view
    // flags S+0x423b1 / S+0x423b2 (Ete +0x42369 / +0x4236a; Printemps has only the first, +0x4295d: its
    // +0x4295e is the Enter latch) the ending view and the credits set.
    std::array<Overlay, 16> overlays{};
    Overlay fadeLayer;
    // A value a script stored over the fade layer's pointer (S+0x410; se S+0x3c8), not zero: no layer, a number the
    // DLL's next use of the pointer passes to Himorogi (wildFadeLayerUse). Zero when the pointer is a layer
    // (fadeLayer.present) or null. fadeLayerHeapBytes: after a one-byte store over a layer's pointer, the bytes still
    // the layer's heap address (bit k: byte k; their bytes in fadeLayerWild are 0); the others are the script's.
    uint32_t fadeLayerWild = 0;
    uint8_t fadeLayerHeapBytes = 0;
    // Whether the pointer holds a script's bytes (wildFadeLayerUse at its next use).
    bool fadePointerWild() const { return fadeLayerWild != 0 || fadeLayerHeapBytes != 0; }
    // The overlay helpers every screen uses (the slot is 0..15; another throws nyan::Error):
    // The slot-clear helper (Hiver FUN_1000bcc0, sp FUN_1000b370, se FUN_1000b650, sa FUN_1000b820; ESI = slot):
    // only when the slot holds a layer (1000bcd3), DestroyLayer and its nine values zeroed; a slot without a
    // layer keeps its values.
    void clearOverlay(size_t slot);
    // The DLL's `slot pointer != 0` test before a call through it (e.g. SetVisible, whose function pointer the layer
    // object holds at +0x3c: `MOV ECX,[EAX+0x3c]`, Hiver 10006227, 1000750f, 10035851; over slots 0..9): true for a
    // layer. A null pointer a store made non-null (Overlay::wild) is read through at +offset: the game ends where that
    // dword is no-access for every placement (A), else nyan::Error (B).
    bool overlayHeld(size_t slot, uint32_t offset, const std::string& use);
    // A picture into a slot, as the screens' "slot = picture" sequences do (e.g. Hiver 10007266..100072f5): the
    // slot cleared first (clearOverlay), CreateLayer(32 x 32) and LoadImageLayer(path), which resizes the layer
    // to the picture; then dst (x, y, layer w, layer h), src (0, 0, layer w, layer h) and the alpha. A missing
    // picture is recorded and leaves a 0 x 0 layer that draws nothing.
    void loadOverlay(size_t slot, const std::string& path, int32_t x, int32_t y, int32_t alpha);
    // A colour layer into a slot, as the screens' fill sequences do (e.g. Hiver 1000fcf5..1000fd86, 1003089e..
    // 1003091d): cleared first, CreateLayer(w, h) (FUN_1003e240, EDI = w, ESI = h) and FillRectLayer(argb); then
    // dst w / h and src w / h = the layer's size (vtbl+0x34 / +0x38) and the alpha. As in loadOverlay, the x / y
    // (dst and src) are not written: zero after a clear, kept when the slot had no layer.
    void fillOverlay(size_t slot, int32_t width, int32_t height, uint32_t argb, int32_t alpha);
    // The black fade layer (Hiver S+0x410 / alpha S+0x414, se S+0x3c8 / +0x3cc, sa as Hiver; none in Printemps):
    // DestroyLayer when there is one, the alpha 0 either way (Hiver FUN_1000bd30 0x1000bd4b..0x1000bd64).
    void clearFadeLayer();
    // FUN_1000bd30, then the 1280 x 720 layer op 01 makes after it (Hiver 0x1001f86f..0x1001f8cc, se
    // 0x1001c013.., sa 0x1001c47f..0x1001c4eb): CreateLayer(0x500, 0x2d0), FillRectLayer(0xff000000), the alpha 0.
    void makeFadeLayer();
    uint8_t viewFlag1 = 0, viewFlag2 = 0;
    // S+0x18ca: op 01 sets it when it goes back to the boot logos after an ending.
    uint8_t logosAfterEnding = 0;
    // S+0x404 (Automne, Hiver): op c1's byte; nothing reads it.
    uint8_t effectFlag = 0;
    // Config-block offsets: Hiver keeps its tables from +0xd4 one byte later than the older games.
    size_t configOffset(size_t hiver, size_t older) const { return volume_ == Volume::Hiver ? hiver : older; }

    // --- Input as the latch left it this frame ---
    const Input& input() const { return input_; }
    // FUN_100118e0: L = R = M = 0, the raw word and both wheels 0 (Ctrl follows the raw word next frame).
    void clearInput();

    // --- Files ---
    // Opens a file as OpenStream mode 1 (archives, then the game folder); records it as missing if
    // neither has it. A "save/" name is the save store's (never recorded as missing).
    std::shared_ptr<RandomAccessFile> open(const std::string& path);
    // Whether the file exists (without recording a missing file); a "save/" name asks the save store.
    bool exists(const std::string& path) const;
    // Records a file the game would open and does not find.
    void noteMissing(const std::string& path) { diag_.missingAssets.insert(path); }
    // Writes save/config.dat (Hiver FUN_10008890, sp FUN_10008570, se FUN_10008440, sa FUN_10008620): config + 0 =
    // (GetWindowMode() == 1), then OpenStream(L"save/config.dat", 2) and the whole 0x10ad4-byte block written,
    // through the save store.
    void writeConfig();
    // writeConfig was called since the game was made.
    bool configDirty() const { return configDirty_; }

    // --- The save store (save_store.hpp): save/config.dat and save/savedataNN.dat ---
    // Where the game's own files go; a MemorySaveStore until the front end sets another (before initialize()).
    void setSaveStore(std::shared_ptr<SaveStore> store);
    SaveStore& saveStore() { return *saves_; }
    const SaveStore& saveStore() const { return *saves_; }
    // GetLocalTime for the save writers' date words; the host's clock unless a test sets another.
    SaveDate localTime() const { return localTime_ ? localTime_() : hostLocalTime(); }
    void setLocalTime(std::function<SaveDate()> clock) { localTime_ = std::move(clock); }

    // --- The parts' own state ---
    TextState text;
    ChoiceState choice;
    SceneState scene;
    AnimState anim;
    SoundState sound;
    MiscState misc;
    // Script.dll's own screens (step 6), one struct per group, each owned by its file (see screens.hpp).
    BootScreens boot;            // screen_boot.cpp
    SaveLoadScreens saveLoad;    // screen_saveload.cpp
    SaveData saveData;           // save_data.cpp
    ConfigScreen configScreen;   // screen_config.cpp
    BacklogScreen backlogScreen; // screen_backlog.cpp
    ExtrasScreens extras;        // screen_extras.cpp
    ViewScreens views;           // screen_views.cpp
    // Script.dll's header copies and the globals after them (globals.hpp): written by dispatch() as each op runs.
    DllGlobals globals;

    // --- Drawing (step 4) ---
    // A Himorogi DrawLayer* call: recorded in the frame's draw list, in call order.
    void drawLayer(const LayerSource& source, int32_t dx, int32_t dy, int32_t dw, int32_t dh, int32_t sx, int32_t sy,
                   int32_t sw, int32_t sh, uint8_t alpha);
    // The draw list UpdateFrame made (cleared at the start of each updateFrame), with Himorogi's transition
    // overlay and snapshot requests from the frame end.
    // While the frame is frozen (a hang, an open message box) the last finished frame's list: the PC presents no
    // frame after it.
    const Frame& frame() const { return frozen() ? lastFrame_ : frame_; }
    // Smooth motion's notes (draw.hpp Track), given beside a draw call: opCount() before the call, then track(), which
    // notes the draw made since (nothing when the layer was hidden and nothing was drawn).
    size_t opCount() const { return frame_.ops.size(); }
    void track(size_t before, Track note) {
        if (frame_.ops.size() > before) frame_.ops.back().track = std::move(note);
    }
    const DrawOp& lastOp() const { return frame_.ops.back(); }
    // This Game is smooth motion's copy (FramePreview), drawing the frame the real one has not reached.
    bool previewing() const { return previewing_; }
    // GetFrameImage (Himorogi 0x1000a040): only sets 0x1004f16b; at the end of this frame Himorogi keeps the
    // finished back buffer (100097d8..100098f9; draw-scene.md 3.12). Returns the capture's id (from 1).
    int getFrameImage();
    // The frame layer's capture: the id of the latest GetFrameImage whose frame has ended (its reload of the frame
    // layer done, H:0x100097d8..0x100098f9), 0 before any. The layer-to-layer draws from the frame layer (the quick
    // save's, sh 10030c4f; the save screen's, sh 1001890d) draw what it holds then, whichever call asked for it.
    int frameLayerCapture() const { return frameLayerCapture_; }
    // The thumbnail contract: the pixels of capture `capture` (a getFrameImage id of an earlier frame) drawn into
    // a `width` x `height` layer from the mapped frame rect, as the quick save's DrawLayerXYWHAlpha(thumbnail
    // layer, frame layer, 0, 0, 0x8e, 0x50, GetMappedFrameRect, 0xff) (Hiver 10030c2b..10030c4f) and the save
    // screen's DrawLayerXYWH (1001890d) do. The host's renderer answers (setThumbnailSource); with none, or for a
    // capture it no longer holds, nullptr: the layer keeps what it had (its FillRect 0, all zero).
    using ThumbnailSource = std::function<std::shared_ptr<const PixelImage>(int capture, int width, int height)>;
    void setThumbnailSource(ThumbnailSource source) { thumbnailSource_ = std::move(source); }
    std::shared_ptr<const PixelImage> thumbnail(int capture, int width, int height) const {
        return thumbnailSource_ ? thumbnailSource_(capture, width, height) : nullptr;
    }
    // Nyanroid's read-ahead hook (no part of the PC's run): told the path of every picture LoadImageLayer gives a
    // layer (loadImageLayer, a picture whose header read), when D3DX would decode it on the PC, so that the host can
    // decode it before the layer's first draw, which may come frames later.
    using PictureLoaded = std::function<void(const std::string& path)>;
    void setPictureLoaded(PictureLoaded hook) { pictureLoaded_ = std::move(hook); }
    void notePictureLoaded(const std::string& path) const {
        if (pictureLoaded_) pictureLoaded_(path);
    }
    // The fonts the text layers draw with: the game's own font/ folder is added when the game is made; a
    // front end adds the faces it has (Nyanroid's fonts folder, the user's system fonts).
    FontLibrary& fonts() { return fonts_; }
    void addFont(Bytes data) { fonts_.add(std::move(data)); }
    // What the English release changes in text layers (the localiser's D3D9Font edits in Printemps, Ete and
    // Automne; Hiver's fan patch read from its config.json).
    const FontPatches& fontPatches() const { return fontPatches_; }
    // Hiver's fan patch at injection (fault.hpp FanPatch): what initialize() reports before the first frame.
    const FanPatch& fanPatch() const { return fanPatch_; }
    // A D3D9Font layer (CreateLayer(L"D3D9Font", ..., w, h)).
    std::shared_ptr<TextLayer> createTextLayer(int width, int height) {
        return std::make_shared<TextLayer>(width, height, &fonts_, &fontPatches_);
    }

    // --- Strings the player's Script.dll holds (file names stay out of Nyanroid's source) ---
    // The NUL-terminated byte string at a virtual address of Script.dll ("" outside the file).
    std::string dllString(uint32_t va) const;
    // The NUL-terminated UTF-16 string at a virtual address, as UTF-8 ("" outside the file).
    std::string dllWideString(uint32_t va) const;

    // Nyanroid's status for an opcode (Registry::op); "Missing" without a handler.
    const char* opcodeStatus(uint8_t op) const;

    // --- Diagnostics and tracing ---
    Diagnostics& diagnostics() { return diag_; }
    // A line for `nyan-cli boot --trace`; costs nothing when tracing is off.
    void trace(const std::string& line);
    void setTraceSink(std::function<void(const std::string&)> sink) { traceSink_ = std::move(sink); }
    bool tracing() const { return static_cast<bool>(traceSink_); }
    // The instruction being run (for error messages): script name and position.
    std::string where() const;

    // Instruction field readers for handlers.
    uint8_t u8(const Instruction& ins, size_t k) const;
    int8_t s8(const Instruction& ins, size_t k) const { return static_cast<int8_t>(u8(ins, k)); }
    uint16_t u16(const Instruction& ins, size_t k) const;
    int16_t s16(const Instruction& ins, size_t k) const { return static_cast<int16_t>(u16(ins, k)); }
    uint32_t u32(const Instruction& ins, size_t k) const;
    int32_t s32(const Instruction& ins, size_t k) const { return static_cast<int32_t>(u32(ins, k)); }
    // The instruction's trailing string, as many bytes as its length says.
    std::string stringOf(const Instruction& ins) const;
    // The trailing string up to its first NUL (text).
    std::string textOf(const Instruction& ins) const;
    // The fall-through: pc + byte 1 + the string.
    static uint32_t next(const Instruction& ins) { return static_cast<uint32_t>(ins.next); }

private:
    // Smooth motion's copy (smooth.hpp): the only one that copies a Game.
    friend class FramePreview;
    Game(const Game&) = default;
    Game& operator=(const Game&) = default;
    void previewFrame();
    bool previewing_ = false;
    friend struct GlobalsAccess;  // readGlobalDword: the run flag, the exit request, the raw input, the objects
    void latchInput();
    void drawFrame();
    // The state switch's object passes (Hiver FUN_1000b4f0 / FUN_1000b990; tables in game.cpp).
    void enterPass();
    void exitPass();
    // A part's code that throws nyan::Error (a B or C site, or a D the part models so): recorded as an error and
    // state 6. ProcessEnd and FrameHang pass through to updateFrame.
    void guarded(const std::function<void()>& fn);
    // UpdateFrame after the state switch's function (the exit pass when the switch ran, the quit dialog's draw, the
    // sound updates, Himorogi's transition step and UpdateFrameBuffer); returns the run flag.
    bool finishFrame(bool switchRan);
    // Terminate, which Himorogi calls once its frame loop has ended on UpdateFrame's 0 (H:0x10009689.., the export
    // at param_1[7], 6853 of himorogi.c): the teardown's reads through the pointers a store of the script's left
    // (Game::teardown in game.cpp). Once.
    void teardown();
    bool tornDown_ = false;
    // The dispatcher's default case: the box opened (Diagnostics), its text formatted as the DLL formats it.
    void messageBox(uint8_t op, uint32_t pc);
    void transitionFrameEnd();
    uint32_t dispatch(uint32_t pc);
    // NotifyFrameBuffer on the window thread while the frame thread holds the frame lock: the part before the lock
    // (the buffering mode 0x100039fc..0x10003a09, the enlarge mode 0x10003a0e..0x10003a31) runs now; the window mode's
    // compare (0x10003a49) is made now, and the thread then waits (0x10003a5e, or 0x10003a8e when the modes were the
    // same); the rest lands when the frame ends (finishFrame).
    void beginNotify() {
        host.enlargeMode = host.enlargeModeRequest;
        windowDiffers_ = windowDiffers_ || host.windowMode != host.windowModeRequest;
        windowWaiting_ = true;
    }
    // The frame has just become frozen: a WM_USER the last finished frame posted (HostRequests::modePosted) is taken
    // up by the window thread during this frame, which then waits for the lock (beginNotify).
    void frameFreezes() {
        if (!host.modePosted) return;
        host.modePosted = false;
        beginNotify();
    }
    // Game::step's endless-loop watch under a fast-forward (Diagnostics only: Brent's cycle search over the state the
    // pure ops 04, 05, 06..0b and 0d read and write: the pc and the 256 variables).
    void watchLoop(bool pure);

    void setUpFonts();
    // A read through overlay `slot`'s pointer a store made non-null (Overlay::wild) at +offset by `use`: the game
    // ends where that dword is no-access for every placement (A), else nyan::Error (B).
    void wildOverlay(size_t slot, uint32_t offset, const std::string& use);

    std::shared_ptr<GameFiles> files_;
    Volume volume_;
    Frame frame_;
    int captures_ = 0;  // GetFrameImage captures so far (their ids)
    int frameLayerCapture_ = 0;  // frameLayerCapture()
    FontLibrary fonts_;
    FontPatches fontPatches_;
    FrameClock clock_;
    Registry registry_;
    uint8_t state_ = states::Logos;
    uint8_t returnState_ = 0;
    bool returnStateStored_ = false;
    Interpreter interp_;
    std::array<int32_t, 256> vars_{};
    // readVar / writeVar's place of an index outside the 256: its offset in G's name block, or the fault (thrown or
    // ended there).
    uint32_t varPlace(uint32_t index);
    Bytes config_;
    bool configDirty_ = false;
    void recordCrash(const ProcessEnd& e);
    void recordHang(const FrameHang& e);
    Frame lastFrame_;        // the last finished frame's list (frame() while frozen)
    bool boxOpen_ = false;   // the dispatcher's message box is up
    bool frameOpen_ = false;  // a long frame: the step's loop runs on at the next updateFrame (frameOpen())
    bool windowWaiting_ = false;  // the window thread waits for the frame lock in NotifyFrameBuffer
    bool windowDiffers_ = false;  // ... and its window-mode compare (0x10003a49) found the modes different
    // Game::step's endless-loop watch (watchLoop).
    struct LoopWatch {
        uint64_t run = 0;       // fast-forward instructions this frame
        bool valid = false;     // `pc` / `vars` hold a state reached by pure ops only since
        uint32_t pc = 0;
        std::array<int32_t, 256> vars{};
        uint64_t steps = 0, limit = 1;
        bool warned = false;  // the long frame's one warning (kWarnAfter)
    } loop_;
    // Hiver's fan patch at injection as the player's d3d9.dll and config.json drive it (fault.hpp FanPatch).
    FanPatch fanPatch_;
    bool running_ = true;
    bool exitRequested_ = false;
    std::shared_ptr<SaveStore> saves_;
    std::function<SaveDate()> localTime_;
    ThumbnailSource thumbnailSource_;
    PictureLoaded pictureLoaded_;
    // Raw globals the exports write (Hiver 0x10b2b52c..0x10b2b538) and the Enter latch (S+0x423b3).
    uint32_t holdrand_ = 1;
    uint32_t rawButtons_ = 0;
    int rawX_ = 0, rawY_ = 0, rawWheel_ = 0;
    uint8_t enterLatch_ = 0;
    Input input_;
    Diagnostics diag_;
    std::function<void(const std::string&)> traceSink_;
};

// Each part registers its opcodes, states and per-frame work (ops_<part>.cpp).
void registerFlow(Registry& r, Volume v);
void registerText(Registry& r, Volume v);
void registerChoice(Registry& r, Volume v);
void registerScene(Registry& r, Volume v);
void registerAnim(Registry& r, Volume v);
void registerSound(Registry& r, Volume v);
void registerMisc(Registry& r, Volume v);
// Step 6: Script.dll's own screens (screens.hpp names the owner of each).
void registerScreenBoot(Registry& r, Volume v);
void registerScreenSaveLoad(Registry& r, Volume v);
void registerSaveData(Registry& r, Volume v);
void registerScreenConfig(Registry& r, Volume v);
void registerScreenBacklog(Registry& r, Volume v);
void registerScreenExtras(Registry& r, Volume v);
void registerScreenViews(Registry& r, Volume v);

}  // namespace nyan::ig
