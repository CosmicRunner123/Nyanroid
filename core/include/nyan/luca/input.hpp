#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

// Input as the engine sees it. The platform reports what happens (keys, pad, mouse, fingers); once per frame Input
// turns that into the state all tasks look at until the next frame. Whoever acts on something marks it as used, so that
// nobody else does.
//
// The exe asks Windows for the state of keys and buttons once per frame, and so misses what goes down and up in
// between; here it counts for one frame. Everything after that follows the exe.

// ---- keys and game pad

// Keyboard and pad share one mask of 64 bits; these are the bits. Kanon.exe 0x140286000 (keys) and 0x140057770 (pad),
// CARTAGRA.exe 0x1402e8fb0 and 0x1400a85b0.
enum class Key : uint8_t {
    PadSelect = 0,
    Digit8 = 1,
    Digit9 = 2,
    PadStart = 3,
    Up = 4,  // cursor keys, digits of the number pad, directions of the pad
    Right = 5,
    Down = 6,
    Left = 7,
    SkipHeld = 8,  // 8, 9, 38 to 40 and 42 are pad buttons that were given an action of their own
    RewindHeld = 9,
    PadL1 = 10,
    PadR1 = 11,
    PadX = 12,
    Decide = 13,  // Enter, pad A
    Cancel = 14,  // pad B
    PadY = 15,
    StickUp = 16,
    StickDown = 17,
    StickLeft = 18,
    StickRight = 19,
    V = 20,
    H = 21,
    L = 22,
    F1 = 24,
    F2 = 25,
    F3 = 26,
    F4 = 27,
    F5 = 28,
    F6 = 29,
    F7 = 30,
    F8 = 31,
    Ctrl = 32,
    Space = 33,
    Tab = 34,
    Escape = 35,
    PageUp = 36,  // also 9 and 3 of the number pad
    PageDown = 37,
    SkipSwitch = 38,
    RewindSwitch = 39,
    RewindOnce = 40,
    Delete = 41,
    Language = 42,
    Q = 43,
    W = 44,
    E = 45,
    A = 46,
    S = 47,
    D = 48,
    Z = 49,
    X = 50,
    C = 51,
    Digit0 = 52,
    Digit1 = 53,
    Digit2 = 54,
    Digit3 = 55,
    Digit4 = 56,
    Digit5 = 57,
    Digit6 = 58,
    Digit7 = 59,
    WheelUp = 60,
    WheelDown = 61,
    // Has a place in the lists below, but nothing sets it where anybody asks: CARTAGRA.exe 0x1402e8fb0 sets it with the
    // keyboard's Enter, only among what the devices hold (0x141178d30), of which nobody reads this bit.
    Unnamed = 62,
    M = 63,
    None = 0xff,
};

constexpr uint64_t bit(Key key) { return uint64_t{1} << static_cast<int>(key); }
template <typename... Keys>
constexpr uint64_t bits(Keys... keys) {
    return (bit(keys) | ... | uint64_t{0});
}

// What a key can be made to do in the scenario. Numbers as in the settings of CARTAGRA.exe; Kanon.exe leaves out the
// "fastest" ones and counts on without gaps.
enum class Action : uint8_t {
    None = 0,
    GoOn = 1,              // finishes the text, or shows the next message
    NextWholeMessage = 2,  // the same, and the next message appears at once
    RewindOnce = 3,        // one message back
    SkipWhileHeld = 4,
    SkipSwitch = 5,
    FastestSkipWhileHeld = 6,
    FastestSkipSwitch = 7,
    RewindWhileHeld = 8,
    RewindSwitch = 9,
    FastestRewindWhileHeld = 0xa,
    FastestRewindSwitch = 0xb,
    Log = 0xc,
    AutoMode = 0xd,
    SystemMenu = 0xe,
    JumpForward = 0xf,
    JumpBackward = 0x10,
    QuickSave = 0x11,
    QuickLoad = 0x12,
    HideWindow = 0x13,
    HideWindowStick = 0x14,  // both hide the window; the options give the stick one or the other
    HideWindowStick2 = 0x15,
    Keywords = 0x18,         // LITBUS_WIN32.exe: the list of words that are explained; its number there is 20
    Language = 0x19,
    ButtonHelp = 0x1a,
};
inline constexpr int kActions = 0x1b;

// The keys that can be given an action. The settings keep one action number for each place of this list, so the order
// belongs to the game's config file.
inline constexpr int kAssignableKeys = 77;
struct KeyList {
    std::array<Key, kAssignableKeys> keys;          // None = a place without a key
    std::array<uint8_t, kAssignableKeys> defaults;  // action numbers of a new config file
    bool fastestActions;                            // counts the actions as CARTAGRA.exe does
};
// Kanon.exe 0x140468c30 and 0x14008fb90. LOOPERS.exe 0x140413590 has the same list; not checked in LOOPERS.exe: the
// defaults.
extern const KeyList kKanonKeys;
// CARTAGRA.exe 0x1404d3dd0 and 0x1400e8260.
extern const KeyList kCartagraKeys;
// CARTAGRA.exe's with F4 at place 25: SummerPocketsRB.exe 0x1406bbed0, AIR.exe 0x14045fab0 and 0x140090370,
// LUNARiA.exe 0x1404654d0 and 0x14008fc90. Not checked in SummerPocketsRB.exe: the defaults (the function that sets
// them, 0x1400ce860, is as long as those of AIR.exe and LUNARiA.exe).
extern const KeyList kSummerPocketsKeys;
// LITBUS_WIN32.exe 0x769180 and 0x42c570: 64 places.
extern const KeyList kEarlyKeys;
// What a key of Windows stands for in LITBUS_WIN32.exe (0x4ef7c0): the number pad is a stick, B has the last bit, and V, H, L and M
// do nothing.
uint64_t earlyKeyBits(int virtualKey);

// ---- settings

// The settings that say what keys, fingers and the mouse do. Values as in the config file; the comments give their
// places in Kanon.exe and CARTAGRA.exe.
// LITBUS_WIN32.exe's numbers mean something else where it says so in input_early.cpp.
struct InputOptions {
    int r1 = 0;         // 0x140514d0c, 0x14059299c; also C: 0 skips while held, 1 switches skipping, 2 nothing
    int l1 = 0;         // 0x140514d10, 0x1405929a0; also Z: the same for rewinding
    int right = 0;      // 0x140514d1c, 0x1405929bc: 0 goes on, 1 switches skipping, 2 nothing
    int left = 0;       // 0x140514d20, 0x1405929c0: 0 one message back, 1 nothing
    int up = 0;         // 0x140514d24, 0x1405929c4: 0 log, 1 nothing
    int down = 0;       // 0x140514d28, 0x1405929c8: 0 hides the window, 1 nothing
    int pageUp = 1;     // 0x140514d2c, 0x1405929cc: 1 log, 2 hides the window, 0 leaves the assignment alone
    int start = 1;      // 0x140514d34, 0x1405929d4; also S: 0 nothing, 1 quick save
    int select = 1;     // 0x140514d38, 0x1405929d8: 0 quick load, 1 auto mode, 2 language
    int stick = 0;      // 0x140514d44, 0x1405929e4: 0 or 1, which of the two actions hides the window
    int wheelUp = 1;    // 0x140514dfc, 0x140592a98: 0 nothing, 1 log, 2 one message back, 3 hides the window
    int wheelDown = 0;  // 0x140514e00, 0x140592a9c: 0 nothing, 1 hides the window, 2 goes on
    int l = 2;          // 0x140514e30, 0x140592acc: 0 nothing, 1 quick load, 2 language
    int skipSpeed = 8;  // -, 0x1405929ac: with 8 the skip and rewind keys use the chosen speed, else the fastest

    bool stickIsDirection = true;   // 0x140514d84: menus follow the stick as they follow the cursor keys
    bool mouseGestures = false;     // 0x140514e10, 0x140592aac: flicks and long presses with the mouse, too
    bool wheelTurnsPages = false;   // 0x140514df8, 0x140592a94
    int swipeSkips = 0;             // 0x140514ce4, 0x140592974: 0 lines already read, 1 every line, 2 never
    int swipeDirection = 0;         // 0x140514cf4, 0x140592984: a swipe that skips goes 0 to the right, 1 to the left
};

// ---- one frame

// What the last input came from. The help shows its buttons for that one.
enum class Device { Keys = 0, Touch = 1, Mouse = 2 };

enum class LucaGame;  // exe_image.hpp

// Differences between the exes.
struct InputRules {
    const KeyList* keys = &kKanonKeys;
    // Function keys the exe doesn't ask the keyboard for. Their bits still come from the pad.
    uint64_t unreadKeys = 0;
    // Keys that don't make the keyboard the last device: those used along with the mouse.
    uint64_t companionKeys = bits(Key::L, Key::Z, Key::X, Key::C);
    // The mouse cursor goes away as soon as a button or the stick of the pad is used: Kanon.exe 0x1402869c0, CARTAGRA.exe
    // 0x1402e99c0, AIR.exe 0x140287260; not in LUNARiA.exe 0x140276560.
    bool padHidesCursor = true;
    // A second finger takes away the first one's flick. CARTAGRA.exe 0x140307c70.
    bool secondFingerStopsFlick = false;
    // For whoever fills in InputFrame::ctrlSkips: false while a task (TaskRule::NoSkipping) or the script (variable
    // 0x659d) forbids skipping: CARTAGRA.exe 0x140307c70, AIR.exe 0x1402a3630. Without this it stays true: Kanon.exe 0x1402a3350,
    // LUNARiA.exe 0x140292780.
    bool forbiddenSkipStopsSwipe = false;

    // LITBUS_WIN32.exe, see input_early.cpp: what the options choose, which keys repeat, a stick that is a key.
    bool early = false;

    static InputRules kanon();          // Kanon.exe
    static InputRules cartagra();       // CARTAGRA.exe
    static InputRules summerPockets();  // SummerPocketsRB.exe
    static InputRules air();            // AIR.exe
    static InputRules lunaria();        // LUNARiA.exe
    static InputRules loopers();        // LOOPERS.exe
    static InputRules littleBusters();  // LITBUS_WIN32.exe
};
InputRules inputRulesFor(LucaGame game);

class TouchAreas;

// What the engine says about the frame that begins.
struct InputFrame {
    double now = 0.0;    // TimeSource::milliseconds()
    double units = 1.0;  // FrameClock::units()
    bool alive = true;   // false while the game shuts down
    // The window is being moved or its menu is open, or something of the system is in front: whatever is held now
    // counts as used.
    bool interrupted = false;
    // Taken away from the actions: TaskList::ownKeys().
    uint64_t ownKeys = 0;
    // SkipWhileHeld and RewindWhileHeld do nothing: a task forbids skipping, the script doesn't run, or Ctrl means
    // something else at the moment (Kanon.exe 0x141075710, 0x141075711).
    bool skipKeysOff = false;
    // A started task lets the mouse make gestures (TaskRule::MouseFlicks).
    bool mouseGestures = false;
    // For the swipe that skips, when only lines already read are to be skipped: the message on the screen is one.
    // Holding Ctrl allows the others, too, if skipping is allowed (InputRules::forbiddenSkipStopsSwipe).
    bool messageRead = false;
    bool ctrlSkips = true;
    // The message window's areas: 1 is the one where swipes count.
    const TouchAreas* messageAreas = nullptr;
    // Presses these keys by itself every 30 frames (a test aid of the engine, Kanon.exe 0x140593b44).
    uint64_t automatic = 0;
};

struct Point {
    float x = 0.0f;
    float y = 0.0f;
    bool operator==(const Point&) const = default;
};

class Input;
class Pointers;

// A mouse button in this frame.
struct MouseButton {
    bool pressed = false;
    bool released = false;
    bool held = false;
    bool doubleClicked = false;
    bool used = false;

    bool clicked() const { return pressed && !used; }
    bool down() const { return held && !used; }
};

// The mouse (object 0x14170ada0 of Kanon.exe, 0x14189bf20 of CARTAGRA.exe).
class Mouse {
public:
    enum Button { Left, Right, Middle, Forward, Back };

    // ---- events, positions in the design's pixels
    void moveTo(float x, float y);
    void setButton(Button button, bool down);
    void doubleClick(Button button);
    // Notches, < 0 away from the user; the other one < 0 to the left. A second event in one frame replaces the first.
    void turnWheel(int notches);
    void turnSideWheel(int notches);

    // ---- this frame
    float x = 0.0f;
    float y = 0.0f;
    // Where it was in the frame before: for what scrolls under a mouse at rest. Only CARTAGRA.exe (0x14189bf28) and
    // AIR.exe (0x1417a4068) keep this.
    Point previous;
    bool moved = false;
    // The same without the first event, which counts as a movement in `moved`. Used along with `previous`:
    // CARTAGRA.exe 0x14189bfa1, AIR.exe 0x1417a40e1.
    bool changedPlace = false;
    bool inside = false;          // the pointer is inside the picture
    bool ignorePosition = false;  // no mouse has been there yet, or a task doesn't want it to select in this frame
    MouseButton left, right, middle, forward, back;
    MouseButton both;  // left and right together; the right one doesn't count then
    int wheel = 0;
    int sideWheel = 0;
    bool lastWasRight = false;

    // What becomes of the mouse cursor: 0 = always shown, 1 = hidden after two seconds without a mouse event, -1 =
    // hidden until the mouse is used, -2 = the same, but the next nine movements don't count (the window has changed
    // under the mouse, Kanon.exe 0x140270830). 2 = shown (a dialog). Input::setCursor() shows or hides it at once.
    int cursorMode = 0;
    bool cursorHidden() const { return cursor_ > 0; }

    // Marks every button as used.
    void useAll();

private:
    friend class Input;
    friend class Pointers;
    struct Raw {
        bool down = false;           // as reported
        bool wentDown = false;       // since the last frame
        bool wentUp = false;
        bool counts = false;         // taken as down in this frame (the exe's 0x14170ae90 and following)
        bool doubleClicked = false;
    };

    // Kanon.exe 0x1402840c0, CARTAGRA.exe 0x1402e6f10. True when the player did something.
    bool update(const InputFrame& frame, Pointers& pointers, int width, int height);
    void event();

    // Follows cursorMode. Kanon.exe 0x140285890.
    void showOrHide();

    std::array<Raw, 5> raw_;
    bool staysInside_ = false;  // LITBUS_WIN32.exe 0x4ee2c0: a place outside counts as the nearest one of the picture
    Point reported_;
    Point seen_;                // reported_ at the last update
    int rawWheel_ = 0;
    int rawSideWheel_ = 0;
    bool event_ = false;        // since the last frame
    bool gestureMove_ = false;  // has moved, for Pointers
    int known_ = 0;             // 0: no event yet, 1: the first one came in the last frame, 2: before
    double lastEvent_ = 0.0;
    int cursor_ = 0;            // 1 hidden, 0 shown, -1 shown because the mouse was used
};

// Keys and pad (object 0x141073f40 of Kanon.exe, 0x141178c90 of CARTAGRA.exe).
class Keys {
public:
    // ---- events
    // A key of the keyboard or a button of the pad goes down or up; `id` tells the physical ones apart (each kind has
    // numbers of its own), `keys` is what it stands for: several may stand for the same. Repeated downs do no harm.
    void setKey(int id, uint64_t keys, bool down) { set(id, false, keys, down); }
    void setPadButton(int id, uint64_t keys, bool down) { set(id, true, keys, down); }
    // The analogue stick of the pad, -1 to 1, right and down positive.
    void setStick(float x, float y) { stick_ = padStick_ = {x, y}; }
    Point stick() const { return stick_; }
    // Wanted by EvScroll: the stick as a way per frame of up to `range`, with nothing in the middle quarter; what the exe
    // asks the pad for wherever a task scrolls by the stick. Kanon.exe 0x1402869c0 (x), 0x140286b30 (y). (The exe's
    // functions also take a stick that is moved for "the player uses the pad" and hide the cursor, 0x1402856c0.)
    float stickXIn(int range) const { return stickIn(stick_.x, range); }
    float stickYIn(int range) const { return stickIn(stick_.y, range); }
    static float stickIn(float value, int range) {
        value *= 128.0f;
        if ((0.0f <= value && value < 32.0f) || (value < 0.0f && -32.0f < value)) return 0.0f;
        if (value != 0.0f) {
            if (0.0f < value) value = ((value - 32.0f) * static_cast<float>(range)) / 96.0f;
            if (value < 0.0f) value = (-(-value - 32.0f) * static_cast<float>(range)) / 96.0f;
        }
        return value;
    }
    // While Alt, a Windows key or the menu key is held no key counts: the shortcut belongs to the system.
    void setSystemKey(bool down) { systemKey_ = down; }
    // Everything is up: the window has lost the keyboard, or the pad is gone.
    void releaseAll();

    // ---- this frame; ask with & ~used
    uint64_t held = 0;
    uint64_t pressed = 0;
    uint64_t released = 0;
    uint64_t repeated = 0;            // pressed, or held long enough to count again
    uint64_t repeatedDirections = 0;  // the same, but a direction goes on when another key is pressed besides it
    uint64_t devicePressed = 0;       // pressed without stick, wheel and automatic input
    uint64_t used = 0;                // until one frame after the key is up
    uint64_t neverActions = 0;        // keys no action may use
    // The stick after its dead zone, -1 to 1. A task that uses it itself sets the mark; it goes when the stick is back
    // near the middle.
    float stickX = 0.0f;
    float stickY = 0.0f;
    bool stickXUsed = false;
    bool stickYUsed = false;

    bool isPressed(uint64_t keys) const { return (pressed & ~used & keys) != 0; }
    bool isHeld(uint64_t keys) const { return (held & ~used & keys) != 0; }
    bool isRepeated(uint64_t keys) const { return (repeated & ~used & keys) != 0; }
    // Only what is held can be used up: Kanon.exe 0x14003e280, CARTAGRA.exe 0x1400486d0.
    void use(uint64_t keys) { used |= keys & held; }
    // Everything held now is used from the next frame on, until it is let go; so is a key pressed in the frame after
    // that. Kanon.exe 0x141074428.
    void useHeldFromNextFrame() { useAllNext_ = true; }
    // Ctrl means something else for so many frames: the message window and Exit set it, update() counts it down once the actions
    // of its frame are known. MotionFrame::skipKeyOff and GoOnMoment::ctrlIsOff ask for it, too. Kanon.exe 0x141075711.
    int ctrlOff = 0;

    // The keys an action has in this frame, and whether one of them was pressed or is held. Kanon.exe 0x14014bb60 also
    // keeps the down key from hiding the window while the voice list of the log is open; its caller has to do that.
    uint64_t of(Action action) const { return actions_[static_cast<size_t>(action)]; }
    bool isPressed(Action action) const { return isPressed(of(action)); }
    bool isHeld(Action action) const { return isHeld(of(action)); }
    // Pressed while nothing else is held but the stick. Kanon.exe 0x1400a7a90.
    bool isPressedAlone(Action action) const;

    // Directions of cursor keys, pad and (if the options say so) stick. Kanon.exe 0x14014ba40 to 0x14014bb30.
    bool upPressed() const { return isPressed(direction(Key::Up, Key::StickUp)); }
    bool downPressed() const { return isPressed(direction(Key::Down, Key::StickDown)); }
    bool leftRepeated() const { return isRepeated(direction(Key::Left, Key::StickLeft)); }
    bool rightRepeated() const { return isRepeated(direction(Key::Right, Key::StickRight)); }
    bool upRepeated() const { return isRepeated(direction(Key::Up, Key::StickUp)); }
    bool downRepeated() const { return isRepeated(direction(Key::Down, Key::StickDown)); }
    // The digit pressed in this frame, -1 = none. Kanon.exe 0x14014b980.
    int digitPressed() const;
    // Milliseconds since the first held key of `keys` was pressed. Kanon.exe 0x14014b730.
    int heldFor(uint64_t keys) const;

    // The actions as the settings keep them: one number of the game's own counting per place of the KeyList. Whoever
    // fills it calls Input::setOptions() afterwards.
    std::array<int32_t, kAssignableKeys> assigned = {};
    static Action actionOf(int number, bool fastestActions);
    static int numberOf(Action action, bool fastestActions);
    // Some keys follow the options, whatever is assigned to them. Kanon.exe 0x14030e140, CARTAGRA.exe 0x1403717f0 (in
    // every frame).
    void applyOptions(const InputOptions& options);
    void applyEarlyOptions(const InputOptions& options);
    // The key gets no action at the next update: a list under the mouse uses the wheel itself. CARTAGRA.exe
    // 0x1401a88a0; no task of the other exes does this.
    void withhold(Key key);

    // ---- wanted by others (Dialog, ClearSave, MessageLog): the keyboard's own table, by Windows' virtual key code. The exes
    // keep it beside the mask for the text fields and for the few keys that have no bit: Y and N answer a question, L loads
    // the quick save, Enter jumps in the log. Kanon.exe 0x1410740f8 (held), 0x141073ff8 (newly pressed), 0x1410741f8 (used),
    // filled at the end of 0x140286000 for the codes 2 to 0x5a and 0x60 to 0x7b (CARTAGRA.exe 0x1402e8fb0 alike).
    static constexpr int kCodeEnter = 0x0d, kCodeL = 0x4c, kCodeN = 0x4e, kCodeY = 0x59;
    // The host: a key of the keyboard goes down or up, whatever setKey() is told about it besides.
    void setCode(int code, bool down);
    // Newly pressed and not used in this frame. Kanon.exe 0x14003e150.
    bool codePressed(int code) const;
    // Nobody else takes it in this frame; the mark goes with the next update while the key is or was held. useCode() is
    // Kanon.exe 0x1400a7630 (only a held key is marked); markCodeUsed() is the plain write of 0x14009fca0 (0x141074244 = 1).
    void useCode(int code);
    void markCodeUsed(int code);
    // wanted by EditBox: a button of the pad is down, used or not. CARTAGRA.exe 0x141178d38.
    bool padHeld() const {
        for (const Physical& key : physical_) {
            if (key.pad && key.down && key.keys != 0) return true;
        }
        return false;
    }

private:
    friend class Input;
    struct Physical {
        int id;
        bool pad;
        uint64_t keys;
        bool down;
        bool wentDown;  // since the last frame
    };

    // Kanon.exe 0x14014ac70, CARTAGRA.exe 0x1401a7960.
    void update(const InputFrame& frame, int wheel);
    void updateRepeat(double units);
    void startRepeat();
    void startEarlyRepeat();
    void moveEarlyStick();
    void updateActions(const InputFrame& frame);
    void set(int id, bool pad, uint64_t keys, bool down);
    bool padInUse() const;
    // Kanon.exe 0x14014b7e0.
    uint64_t assignedTo(Action action) const;
    uint64_t direction(Key key, Key stick) const { return bit(key) | (stickIsDirection_ ? bit(stick) : 0); }

    std::vector<Physical> physical_;
    const KeyList* list_ = &kKanonKeys;
    uint64_t unread_ = 0;  // InputRules::unreadKeys
    bool early_ = false;   // InputRules::early
    Point stick_;
    Point padStick_;       // what the pad says; in LITBUS_WIN32.exe keys move stick_, too
    bool systemKey_ = false;
    uint64_t devices_ = 0;          // held without stick, wheel and automatic input
    uint64_t repeatKey_ = 0;        // the key that repeats (0x1410743a0)
    uint64_t repeatDirection_ = 0;  // the direction that does (0x1410743a8)
    double repeatTime_ = 0.0;       // units (0x141074398)
    std::array<double, 64> since_ = {};
    double now_ = 0.0;
    std::array<uint64_t, kActions> actions_ = {};
    std::array<bool, kAssignableKeys> withheld_ = {};
    bool useAllNext_ = false;
    bool stickIsDirection_ = true;
    int automaticFrames_ = 0;
    // The keyboard's own table. `codeDown_` is what the host has told (bit 0: down now, bit 1: went down since the last
    // frame); the other three are the exe's.
    void updateCodes(const InputFrame& frame);
    static bool codeRead(int code) { return (code >= 2 && code < 0x5b) || (code >= 0x60 && code < 0x7c); }
    std::array<uint8_t, 256> codeDown_ = {};
    std::array<bool, 256> codeHeld_ = {}, codePressed_ = {}, codeUsed_ = {};
};

// ---- fingers, and the mouse as a finger

// One finger; the mouse counts as the first. Fields marked "one frame" are true or set in exactly one.
struct Pointer {
    enum class State { Idle, Pressed, Finished };

    bool pressed = false;   // one frame
    bool down = false;
    bool touching = false;  // down, and a finger
    bool wasDown = false;
    Point position;
    Point previous;
    State state = State::Idle;

    bool tap = false;        // one frame: let go soon and near the place of the press
    bool doubleTap = false;  // one frame, with a tap near the last one and soon after it
    Point tapPlace;
    Timer sinceTap;
    int pressCount = 0;  // 1 with the first tap or as soon as it rests, then 2

    Point start;
    Point downAt;  // where it really came down: holdHere() moves only `start`. Only CARTAGRA.exe keeps it (+0x420, 0x140307c70)
    Timer sincePress;
    Point drag;          // from the start
    Point previousDrag;
    Point movement;      // in this frame
    Point mean;          // of the last three movements
    int samples = 0;
    Point peak;

    Point flick;       // one frame, when it is let go: the last movement, if it was quick
    Point earlyFlick;  // the same as soon as the movement is quick enough, one frame, too
    Point quickFlick;  // as earlyFlick, but only within 600 ms of the press
    bool flickGiven = false;
    bool earlyFlickGiven = false;
    bool quickFlickGiven = false;

    bool steady = false;          // held without moving much
    bool steadySideways = false;  // the same, moving up and down allowed
    float stillFor = 0.0f;        // units: how long it has rested; a long press is 40

    // Where speeds are measured from.
    Point movePlace;
    Timer sinceMove;
    Point quickPlace;
    Timer sinceQuick;
    Timer sinceRelease;

    // Used: all of it, or one kind of gesture.
    bool used = false;
    bool usedPress = false;
    bool usedLongPress = false;
    bool usedFlick = false;
    bool usedTap = false;
    bool usedDrag = false;
    bool usedDragY = false;
    bool usedDoubleTap = false;
};

// Gestures (object 0x1416324c0 of Kanon.exe, 0x1417b0d00 of CARTAGRA.exe). The questions below are those of the exe;
// where no pointer is named they are about the first one.
class Pointers {
public:
    static constexpr int kCount = 10;

    Pointers();

    // ---- events, positions in the design's pixels. A finger's number is its place among those on the screen in the
    // order they came; it moves up when an earlier one leaves.
    void touchDown(int64_t id, float x, float y);
    void touchMove(int64_t id, float x, float y);
    void touchUp(int64_t id);
    // The system has taken the fingers away: no tap, no flick.
    void cancelTouches();

    const Pointer& operator[](int i) const { return pointers_[static_cast<size_t>(i)]; }
    Pointer& operator[](int i) { return pointers_[static_cast<size_t>(i)]; }
    int touches() const { return touches_; }
    bool isMouse = false;       // the first pointer is the mouse, and the mouse is what the player uses
    Point firstWhenSecondCame;  // where the first finger was when the second came
    // Where the first finger was last, until the mouse is used. Windows moves the mouse along with a finger, so there an exe finds the
    // mouse at that place; elsewhere no mouse follows.
    std::optional<Point> lastTouch;

    bool pressed(int i = 0) const;    // 0x1402a5380
    bool down(int i = 0) const;       // 0x1402a53b0
    bool tapped(int i = 0) const;     // 0x1402a53e0
    bool firstPress() const;          // 0x1402a5420: a tap, or the finger has come to rest, for the first time
    bool anyPress() const;            // 0x1402a5450
    // How far a flick went in one frame; only the direction of the larger movement answers.
    float flickX(int i = 0) const;    // 0x1402a5480
    float flickY(int i = 0) const;    // 0x1402a5520
    float earlyFlickX(int i = 0) const;  // 0x1402a55c0
    float earlyFlickY(int i = 0) const;  // 0x1402a5660
    float quickFlickX() const;        // 0x1402a5700
    float quickFlickY() const;        // 0x1402a57d0
    bool steady(int i = 0) const;     // 0x1402a58a0
    bool steadySideways(int i = 0) const;  // 0x1402a5950
    float dragX(int i = 0) const;     // 0x1402a58d0
    float dragY(int i = 0) const;     // 0x1402a5910
    float speedX(int i = 0) const;    // 0x1402a5980
    float speedY(int i = 0) const;    // 0x1402a59d0
    // Has rested for this long, in units. CARTAGRA.exe 0x140309ea0.
    bool longPress(float units) const;
    // Two fingers move apart (> 0) or together (< 0), as a part of the start distance, or of `divisor` when they move
    // apart. `deadZone` is taken off both distances, a change below `threshold` is none. Kanon.exe 0x1402a5a20.
    float pinch(float divisor, float deadZone, float threshold) const;

    // Turning pages: a flick, or the wheel if the options allow it. The early ones answer while the finger is down.
    bool flickedLeft() const;    // 0x1402a61e0
    bool flickedRight() const;   // 0x1402a6320
    bool flicksLeft() const;     // 0x1402a6460
    bool flicksRight() const;    // 0x1402a6580
    bool flicksUp() const;       // 0x1402a66a0
    bool flicksDown() const;     // 0x1402a67c0
    bool pullsDown() const;      // 0x1402a68e0: quick, from the press on
    bool pullsLeft() const;      // LITBUS_WIN32.exe 0x4fefe0
    bool pullsRight() const;     // LITBUS_WIN32.exe 0x4ff070

    // Skipping and rewinding by swiping over the message. A flick starts skip mode; a drag gives how far it went (1.0 =
    // 0.8 of half the screen), from 20 pixels on, or from the first pixel once `swiping` (a swipe already skips).
    bool skipFlick() const;                   // 0x1402a5c00
    float skipAmount(bool swiping) const;     // 0x1402a5cd0
    float rewindAmount(bool swiping) const;   // 0x1402a5ed0
    float swipeAmount() const;                // 0x1402a6180: signed, in any direction
    // As they stood at the update: +0x1128, +0x112c.
    float skipSwipe = 0.0f;
    float rewindSwipe = 0.0f;

    // Marks a pointer that does or did something as used, or only the first one's flick. Kanon.exe 0x1402a6970,
    // 0x1402a69c0.
    void use(int i = 0);
    void useFlick();
    // A menu takes hold of the pointer at once, from where it was pressed or from where it is. Kanon.exe 0x1402a6c90,
    // 0x1402a6ce0.
    void hold();
    void holdHere();

    // ---- wanted by others
    // A flick of the first pointer counts for the message: its press began in the window's area 1, and it is a finger or a
    // mouse that may flick. Written out twice in Kanon.exe 0x1401cdb50 (0x1401cee48 to 0x1401ceee0) | MessageWin.
    bool flickOverMessage() const { return overMessage() && mayFlick(); }

private:
    friend class Input;
    struct Finger {
        int64_t id;
        Point place;
        bool up;
    };

    // Kanon.exe 0x1402a3350, CARTAGRA.exe 0x140307c70. True when a finger is on the screen.
    bool update(const InputFrame& frame);
    bool readFingers(const InputFrame& frame);
    void letGo(double now);
    void updateSwipes();
    // One pointer that is down, or was until now.
    void follow(int i, double now, double units);
    void letGoOf(int i, double now, double pressMilliseconds);
    void watch(int i, double pressMilliseconds, Point speed, Point quickSpeed);
    static void reset(Pointer& pointer, double now);
    bool mayFlick() const;
    bool overMessage() const;
    bool swipeMaySkip() const;
    float swipeLength() const;
    float swiped(bool forward, bool swiping) const;
    // The larger of a pointer's last movement and their mean.
    static Point direction(const Pointer& pointer);

    std::array<Pointer, kCount> pointers_;
    std::vector<Finger> fingers_;
    int touches_ = 0;
    Input* input_ = nullptr;
    // From the last InputFrame, for the questions.
    bool taskAllowsMouse_ = false;
    bool messageRead_ = false;
    bool ctrlSkips_ = true;
    const TouchAreas* messageAreas_ = nullptr;
};

// Areas of the screen a press can belong to (class cTouchList): buttons, menus, the message.
class TouchAreas : public ObjectLink {
public:
    struct Box {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };
    struct Area {
        int id = 0;                // one with a negative number doesn't end the search
        std::function<Box()> box;  // where it is now: a picture, a text and a list move
        // Larger by this much on each side.
        float left = 0.0f;
        float top = 0.0f;
        float right = 0.0f;
        float bottom = 0.0f;
        // Asked with the pointer and the box instead of comparing them: KOUSAI_TOSHI.exe +0x78 of an entry, 0x1402e3880.
        std::function<bool(Point, const Box&)> inside;
        float radius = 0.0f;       // not 0: a circle around the box's corner instead, which `offset` doesn't move
        bool off = false;          // nothing touches it (CARTAGRA.exe +0x38 of an entry, 0x14030b8f0; the others have no such mark)
    };

    void add(Area area) { areas_.push_back(std::move(area)); }
    void add(int id, Box box) {
        Area area;
        area.id = id;
        area.box = [box] { return box; };
        areas_.push_back(std::move(area));
    }
    bool empty() const { return areas_.empty(); }
    int count() const { return static_cast<int>(areas_.size()); }  // Kanon.exe 0x140056ae0
    void setOff(int place, bool off) {
        if (place >= 0 && place < count()) areas_[static_cast<size_t>(place)].off = off;
    }
    // Where one of them is now, in the order of adding; nothing if there is no such area.
    Box boxOf(int place) const {
        const bool there = place >= 0 && place < count() && areas_[static_cast<size_t>(place)].box;
        return there ? areas_[static_cast<size_t>(place)].box() : Box{};
    }
    // The first area with this point in it, in the order of adding; -1 = none. `offset` is where the task that asks
    // stands (its x() + drawnX and y() + drawnY). Kanon.exe 0x1402a6ea0, CARTAGRA.exe 0x14030b8f0.
    int at(Point point, Point offset = {}) const;
    // The area under the first pointer; for a flick, the one where it began. Kanon.exe 0x1402a6d70.
    int under(const Pointers& pointers, Point offset = {}) const;
    // The area where the first pointer last was slow, moved by `shift`. Kanon.exe 0x1402a6de0.
    int underQuickPlace(const Pointers& pointers, Point shift, Point offset = {}) const;
    // The area under the mouse moved by `shift`, if the cursor is there to stay. Kanon.exe 0x1402a6e30.
    int underMouse(const Input& input, Point shift, Point offset = {}) const;
    // The areas go when their task ends (0x1402a6d40).
    void unlink() override;

private:
    std::vector<Area> areas_;
};

// All of it, in the order of a frame. The tasks read and mark its parts directly.
class Input {
public:
    // The design size of the screen.
    Input(const InputRules& rules, int width, int height);
    Input(const Input&) = delete;
    Input& operator=(const Input&) = delete;

    // At the beginning of a frame (FrameHost::readMouse()), and after the tasks have been put in order
    // (FrameHost::readKeysAndTouch()).
    void readMouse(const InputFrame& frame);
    void readKeysAndTouch(const InputFrame& frame);

    void setOptions(const InputOptions& options);
    const InputOptions& options() const { return options_; }
    int width() const { return width_; }
    int height() const { return height_; }

    // The player uses the pad, or a window takes over that the mouse has nothing to do with: the cursor goes until the
    // mouse is used again. Kanon.exe 0x1402856c0.
    void hideCursor();
    // Sets the cursor's mode and shows it (mode 0) or hides it. Kanon.exe 0x1402857b0.
    void setCursor(int mode);
    // Puts the cursor on something, a dialog's button for example. The platform takes the wish, moves the cursor and
    // reports the movement like any other. Kanon.exe 0x1402859e0.
    void moveCursor(Point place);
    std::optional<Point> takeCursorWish() { return std::exchange(cursorWish_, std::nullopt); }

    // A dialog, for example, frees everything for itself and uses it all up afterwards, so that whatever is behind it
    // gets nothing. Kanon.exe 0x1401b3ae0.
    void freeEverything();
    void useEverything();

    Mouse mouse;
    Keys keys;
    Pointers pointers;
    // The last one used. The exes start with the mouse; without one the platform sets Touch.
    Device device = Device::Mouse;
    // FrameClock::counter() of the frame in which a list last put the mouse on its cursor: one list does it in a frame.
    // Kanon.exe 0x14170c758, LUNARiA.exe 0x1417888a0, CARTAGRA.exe 0x14189db88 (ItemSelect::hover()).
    double listPutMouseAt = 0.0;
    // Not to switch to this one; -1 = none. The text box of CARTAGRA.exe keeps typing from counting as the keyboard.
    int ignoredDevice = -1;
    // The player did something in this frame: the time without input begins again.
    bool active = false;

private:
    friend class Pointers;
    void use(Device device);

    InputRules rules_;
    InputOptions options_;
    int width_;
    int height_;
    std::optional<Point> cursorWish_;
};

}  // namespace nyan::luca
