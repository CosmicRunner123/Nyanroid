#include "nyan/luca/input.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <initializer_list>
#include <limits>

#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {
namespace {

// ---- the key lists

constexpr std::array<Key, kAssignableKeys> kKanonPlaces = {
    Key::PadL1,        Key::PadR1,        Key::None,         Key::None,         Key::Up,            // 0
    Key::Down,         Key::Left,         Key::Right,        Key::StickUp,      Key::StickDown,     // 5
    Key::StickLeft,    Key::StickRight,   Key::PadX,         Key::Cancel,       Key::PadY,          // 10
    Key::Decide,       Key::None,         Key::None,         Key::None,         Key::None,          // 15
    Key::PadSelect,    Key::PadStart,     Key::F1,           Key::F2,           Key::F3,            // 20
    Key::F4,           Key::F5,           Key::F6,           Key::F7,           Key::F8,            // 25
    Key::Unnamed,      Key::Ctrl,         Key::Space,        Key::Tab,          Key::Escape,        // 30
    Key::PageUp,       Key::PageDown,     Key::None,         Key::None,         Key::None,          // 35
    Key::Delete,       Key::None,         Key::Q,            Key::W,            Key::E,             // 40
    Key::A,            Key::S,            Key::D,            Key::Z,            Key::X,             // 45
    Key::C,            Key::V,            Key::M,            Key::H,            Key::L,             // 50
    Key::Digit0,       Key::Digit1,       Key::Digit2,       Key::Digit3,       Key::Digit4,        // 55
    Key::Digit5,       Key::Digit6,       Key::Digit7,       Key::Digit8,       Key::Digit9,        // 60
    Key::WheelUp,      Key::WheelDown,    Key::None,         Key::None,         Key::None,          // 65
    Key::None,         Key::SkipHeld,     Key::RewindHeld,   Key::SkipSwitch,   Key::RewindSwitch,  // 70
    Key::RewindOnce,   Key::Language,                                                               // 75
};

// No F4 to F8 in the row of function keys. The bits of F5 to F8 have the last places, for the buttons of the pad that
// were given the fastest skipping and rewinding: the exe doesn't ask the keyboard for these keys (InputRules).
constexpr std::array<Key, kAssignableKeys> kCartagraPlaces = {
    Key::PadL1,        Key::PadR1,        Key::None,         Key::None,         Key::Up,            // 0
    Key::Down,         Key::Left,         Key::Right,        Key::StickUp,      Key::StickDown,     // 5
    Key::StickLeft,    Key::StickRight,   Key::PadX,         Key::Cancel,       Key::PadY,          // 10
    Key::Decide,       Key::None,         Key::None,         Key::None,         Key::None,          // 15
    Key::PadSelect,    Key::PadStart,     Key::F1,           Key::F2,           Key::F3,            // 20
    Key::None,         Key::Unnamed,      Key::Ctrl,         Key::Space,        Key::Tab,           // 25
    Key::Escape,       Key::PageUp,       Key::PageDown,     Key::None,         Key::None,          // 30
    Key::None,         Key::Delete,       Key::None,         Key::Q,            Key::W,             // 35
    Key::E,            Key::A,            Key::S,            Key::D,            Key::Z,             // 40
    Key::X,            Key::C,            Key::V,            Key::M,            Key::H,             // 45
    Key::L,            Key::Digit0,       Key::Digit1,       Key::Digit2,       Key::Digit3,        // 50
    Key::Digit4,       Key::Digit5,       Key::Digit6,       Key::Digit7,       Key::Digit8,        // 55
    Key::Digit9,       Key::WheelUp,      Key::WheelDown,    Key::None,         Key::None,          // 60
    Key::None,         Key::None,         Key::SkipHeld,     Key::RewindHeld,   Key::SkipSwitch,    // 65
    Key::RewindSwitch, Key::RewindOnce,   Key::Language,     Key::F5,           Key::F6,            // 70
    Key::F7,           Key::F8,                                                                     // 75
};

// LITBUS_WIN32.exe has 64 places: 0x769180, the actions 0x42c570.
constexpr std::array<Key, kAssignableKeys> kEarlyPlaces = {
    Key::PadL1,        Key::PadR1,        Key::SkipHeld,     Key::RewindHeld,   Key::Up,            // 0
    Key::Down,         Key::Left,         Key::Right,        Key::StickUp,      Key::StickDown,     // 5
    Key::StickLeft,    Key::StickRight,   Key::PadX,         Key::Cancel,       Key::PadY,          // 10
    Key::Decide,       Key::V,            Key::H,            Key::L,            Key::None,          // 15
    Key::PadSelect,    Key::PadStart,     Key::F1,           Key::F2,           Key::F3,            // 20
    Key::F4,           Key::F5,           Key::F6,           Key::F7,           Key::F8,            // 25
    Key::Unnamed,      Key::Ctrl,         Key::Space,        Key::Tab,          Key::Escape,        // 30
    Key::PageUp,       Key::PageDown,     Key::SkipSwitch,   Key::RewindSwitch, Key::RewindOnce,    // 35
    Key::Delete,       Key::Language,     Key::Q,            Key::W,            Key::E,             // 40
    Key::A,            Key::S,            Key::D,            Key::Z,            Key::X,             // 45
    Key::C,            Key::M,            Key::Digit0,       Key::Digit1,       Key::Digit2,        // 50
    Key::Digit3,       Key::Digit4,       Key::Digit5,       Key::Digit6,       Key::Digit7,        // 55
    Key::Digit8,       Key::Digit9,       Key::WheelUp,      Key::WheelDown,    Key::None,          // 60
    Key::None,         Key::None,         Key::None,         Key::None,         Key::None,          // 65
    Key::None,         Key::None,         Key::None,         Key::None,         Key::None,          // 70
    Key::None,         Key::None,                                                                   // 75
};

constexpr std::array<Key, kAssignableKeys> withKey(std::array<Key, kAssignableKeys> places, size_t place, Key key) {
    places[place] = key;
    return places;
}

constexpr std::array<uint8_t, kAssignableKeys> kKanonActions = {
    6,  4,  0,  0,  0,  0,  3,  1,  16, 16, 12, 11, 10, 2,  8,  1,  0,  0,  0,  0,    // 0
    9,  13, 13, 14, 0,  0,  0,  0,  0,  0,  0,  0,  15, 0,  10, 8,  15, 0,  0,  0,    // 20
    0,  0,  12, 10, 11, 9,  13, 0,  6,  2,  4,  0,  8,  22, 0,  0,  0,  0,  0,  0,    // 40
    0,  0,  0,  0,  0,  8,  0,  0,  0,  0,  0,  4,  6,  5,  7,  3,  21,               // 60
};
constexpr std::array<uint8_t, kAssignableKeys> kEarlyActions = {
    6,  4,  12, 11, 0,  0,  0,  0,  16, 16, 12, 11, 10, 2,  8,  1,  0,  0,  0,  0,    // 0
    9,  13, 13, 14, 0,  0,  0,  0,  0,  0,  0,  0,  15, 0,  10, 8,  0,  0,  0,  0,    // 20
    0,  0,  12, 10, 11, 9,  13, 0,  6,  2,  4,  8,  0,  0,  0,  0,  0,  0,  0,  0,    // 40
    0,  0,  8,  0,                                                                    // 60
};
constexpr std::array<uint8_t, kAssignableKeys> kCartagraActions = {
    8,  4,  0,  0,  0,  0,  3,  1,  20, 20, 16, 15, 14, 2,  12, 1,  0,  0,  0,  0,    // 0
    13, 17, 17, 18, 0,  0,  0,  0,  19, 0,  14, 12, 19, 0,  0,  0,  0,  0,  16, 14,   // 20
    15, 13, 17, 0,  8,  2,  4,  0,  12, 26, 0,  0,  0,  0,  0,  0,  0,  0,  0,  0,    // 40
    0,  12, 0,  0,  0,  0,  0,  4,  8,  5,  9,  3,  25, 4,  8,  5,  9,                // 60
};

// The normal choice of InputOptions::skipSpeed; any other one makes the assigned keys skip as fast as possible.
constexpr int kChosenSpeed = 8;

// ---- numbers

constexpr int kAutomaticPeriod = 30;       // frames
constexpr double kRepeatDelay = 20.0;      // units until a held key counts again
constexpr double kRepeatEvery = 5.0;       // and then this often
constexpr double kCursorStays = 2000.0;    // milliseconds
constexpr double kReleaseBridge = 30.0;    // milliseconds a finger may be off the screen without having let go

// Kanon.exe 0x1402869c0: -1 to 1, with nothing in the middle quarter.
float afterDeadZone(float value) {
    value *= 128.0f;
    if (value >= 32.0f) return (value - 32.0f) / 96.0f;
    if (value <= -32.0f) return -((-value - 32.0f) / 96.0f);
    return 0.0f;
}

// Pixels per 16 ms. No way at all is no speed, however short the time was: the exe asks the clock again at each step
// and never divides by 0.
float speedOf(float way, double milliseconds) {
    return way == 0.0f ? 0.0f : static_cast<float>(static_cast<double>(way) / milliseconds * 16.0);
}

float distance(Point a, Point b) {
    const float x = std::abs(a.x - b.x);
    const float y = std::abs(a.y - b.y);
    return std::sqrt(y * y + x * x);
}

// The later one when both are as large.
float larger(float a, float b) { return std::abs(a) <= std::abs(b) ? b : a; }

}  // namespace

const KeyList kKanonKeys = {kKanonPlaces, kKanonActions, false};
const KeyList kEarlyKeys = {kEarlyPlaces, kEarlyActions, false, true};
const KeyList kCartagraKeys = {kCartagraPlaces, kCartagraActions, true};
const KeyList kSummerPocketsKeys = {withKey(kCartagraPlaces, 25, Key::F4), kCartagraActions, true};

// ---- Mouse

void Mouse::moveTo(float px, float py) {
    reported_ = {px, py};
    // Windows repeats the last position without a movement.
    if (px == x && py == y) return;
    event();
    if (cursorMode <= -2) {
        --cursorMode;
        if (cursorMode <= -11) cursorMode = -1;
    }
    if (cursorMode > -2) gestureMove_ = true;
}

void Mouse::setButton(Button button, bool down) {
    Raw& raw = raw_[button];
    raw.down = down;
    (down ? raw.wentDown : raw.wentUp) = true;
    event();
}

void Mouse::doubleClick(Button button) {
    raw_[button].doubleClicked = true;
    event();
}

void Mouse::turnWheel(int notches) {
    rawWheel_ = notches;
    event();
}

void Mouse::turnSideWheel(int notches) {
    rawSideWheel_ = notches;
    event();
}

void Mouse::event() {
    event_ = true;
    if ((cursorMode != 1 && cursorMode != -1) || cursor_ < 0) return;
    cursor_ = -1;
    if (cursorMode < 0) cursorMode = 0;
}

void Mouse::showOrHide() {
    if (cursorMode != -2) cursor_ = cursorMode != 0 && cursorMode != 2 ? 1 : 0;
}

void Mouse::useAll() {
    for (MouseButton* button : {&left, &right, &middle, &both, &forward, &back}) button->used = true;
}

bool Mouse::update(const InputFrame& frame, Pointers& pointers, int width, int height) {
    const bool event = std::exchange(event_, false);
    if (event) lastEvent_ = frame.now;

    const Point before{x, y};
    previous = before;
    if (event || raw_[Left].counts || raw_[Right].counts) {
        x = reported_.x;
        y = reported_.y;
    }
    // Windows makes mouse events out of touches; those don't count.
    const bool touching = pointers[0].touching && !pointers[0].used;
    moved = changedPlace = !touching && (x != before.x || y != before.y);
    if (!touching && reported_ != seen_) pointers.isMouse = true;
    seen_ = reported_;
    inside = x >= 0.0f && x < static_cast<float>(width) && y >= 0.0f && y < static_cast<float>(height);

    // A press counts only when it came to the window; its end is seen anywhere.
    for (const Button button : {Left, Right, Middle}) {
        Raw& raw = raw_[button];
        raw.counts = (raw.down || raw.wentDown) && !touching && (event || raw.counts);
    }
    // The two at the side end one frame later.
    std::array<bool, 5> isDown = {raw_[Left].counts, raw_[Right].counts, raw_[Middle].counts};
    for (const Button button : {Forward, Back}) {
        Raw& raw = raw_[button];
        const bool counted = raw.counts || raw.wentDown;
        const bool now = raw.down && !touching && (event || counted);
        isDown[button] = now || counted;
        raw.counts = now && !raw.wentUp;
    }
    for (Raw& raw : raw_) raw.wentDown = raw.wentUp = false;

    const auto change = [](MouseButton& button, bool down) {
        button.pressed = down && !button.held;
        button.released = !down && button.held;
        button.held = down;
    };
    if (!frame.alive) {
        for (MouseButton* button : {&left, &right, &middle, &both, &forward, &back}) {
            button->pressed = button->released = button->held = false;
        }
    } else {
        change(left, isDown[Left]);
        // The right one pressed besides the left one is a button of its own.
        if (isDown[Right] && isDown[Left]) {
            right.pressed = right.released = false;
        } else {
            change(right, isDown[Right]);
        }
        change(both, isDown[Right] && isDown[Left]);
        change(middle, isDown[Middle]);
        change(back, isDown[Back]);
        change(forward, isDown[Forward]);
    }
    if (left.held && !raw_[Left].doubleClicked) lastWasRight = false;
    if (right.held) lastWasRight = true;

    left.doubleClicked = std::exchange(raw_[Left].doubleClicked, false);
    right.doubleClicked = std::exchange(raw_[Right].doubleClicked, false);
    middle.doubleClicked = std::exchange(raw_[Middle].doubleClicked, false);
    wheel = std::exchange(rawWheel_, 0);
    sideWheel = std::exchange(rawSideWheel_, 0);
    for (MouseButton* button : {&left, &right, &middle, &both, &forward, &back}) {
        if (!button->held || button->pressed) button->used = false;
    }
    ignorePosition = false;

    if (cursorMode != 0 && cursor_ < 0 && frame.now - lastEvent_ > kCursorStays) {
        cursor_ = 0;
        showOrHide();
    }

    // Until the first event the position means nothing, and with it the mouse has moved, wherever it is.
    if (known_ == 0) ignorePosition = true;
    if (known_ == 1) moved = true;
    known_ = known_ != 0 ? 2 : event ? 1 : 0;

    return moved || left.held || right.held || middle.held || both.held || forward.held || back.held;
}

// ---- Keys

void Keys::set(int id, bool pad, uint64_t keys, bool down) {
    const auto key = std::find_if(physical_.begin(), physical_.end(),
                                  [&](const Physical& p) { return p.id == id && p.pad == pad; });
    if (!pad) keys &= ~unread_;
    if (key == physical_.end()) {
        if (down) physical_.push_back({id, pad, keys, true, true});
        return;
    }
    if (down && !key->down) {
        key->wentDown = true;
        key->keys = keys;
    }
    key->down = down;
}

void Keys::releaseAll() {
    physical_.clear();
    stick_ = {};
    systemKey_ = false;
    codeDown_.fill(0);
}

// ---- the keyboard's own table

void Keys::setCode(int code, bool down) {
    if (code < 0 || code > 0xff) return;
    uint8_t& state = codeDown_[static_cast<size_t>(code)];
    if (down && (state & 1) == 0) state |= 2;
    state = static_cast<uint8_t>(down ? state | 1 : state & ~1);
}

// The end of Kanon.exe 0x140286000 (0x140286a.. the two loops over 2 to 0x5a and 0x60 to 0x7b, then the one over all 256):
// a key counts while the window has the keyboard, no system key is held (Alt, the Windows keys, the menu key) and nothing
// of the system is in front (0x141633f18). The used mark goes for every key that is held or was held the frame before.
// As with the mask, a key that went down and up again between two frames counts as held for one frame (the exe asks the
// state at the frame's start and would miss it).
void Keys::updateCodes(const InputFrame& frame) {
    const std::array<bool, 256> previous = codeHeld_;
    for (int code = 0; code < 0x100; ++code) {
        if (!codeRead(code)) continue;
        const auto i = static_cast<size_t>(code);
        codePressed_[i] = false;
        const bool down = codeDown_[i] != 0 && frame.alive && !systemKey_ && !frame.interrupted;
        if (down && !codeHeld_[i]) codePressed_[i] = true;
        codeHeld_[i] = down;
        codeDown_[i] &= 1;
    }
    for (size_t i = 0; i < 0x100; ++i)
        if (codeHeld_[i] || previous[i]) codeUsed_[i] = false;
}

// Kanon.exe 0x14003e150.
bool Keys::codePressed(int code) const {
    if (code < 0 || code > 0xff) return false;
    return codePressed_[static_cast<size_t>(code)] && !codeUsed_[static_cast<size_t>(code)];
}

// Kanon.exe 0x1400a7630.
void Keys::useCode(int code) {
    if (code < 0 || code > 0xff) return;
    if (codeHeld_[static_cast<size_t>(code)]) codeUsed_[static_cast<size_t>(code)] = true;
}

void Keys::markCodeUsed(int code) {
    if (code >= 0 && code <= 0xff) codeUsed_[static_cast<size_t>(code)] = true;
}

bool Keys::padInUse() const {
    if (stick_.x != 0.0f || stick_.y != 0.0f) return true;
    return std::any_of(physical_.begin(), physical_.end(), [](const Physical& p) { return p.pad && p.keys != 0; });
}

void Keys::update(const InputFrame& frame, int wheel) {
    now_ = frame.now;
    const uint64_t previous = held;
    const uint64_t previousDevices = devices_;
    devices_ = 0;
    for (Physical& key : physical_) {
        // Those that are up by now have been pressed and let go since the last frame.
        if (frame.alive && (key.pad || !systemKey_) && (key.down || key.wentDown)) devices_ |= key.keys;
        key.wentDown = false;
    }
    std::erase_if(physical_, [](const Physical& key) { return !key.down; });
    held = devices_;

    if (frame.automatic != 0) {
        automaticFrames_ = automaticFrames_ > 0xfffffff ? 0 : automaticFrames_ + 1;
        if (automaticFrames_ % kAutomaticPeriod == 0) held |= frame.automatic;
    }
    stickX = afterDeadZone(stick_.x);
    stickY = afterDeadZone(stick_.y);
    if (!stickXUsed) {
        if (stickX <= -0.9f) held |= bit(Key::StickLeft);
        if (stickX >= 0.9f) held |= bit(Key::StickRight);
    }
    if (!stickYUsed) {
        if (stickY <= -0.9f) held |= bit(Key::StickUp);
        if (stickY >= 0.9f) held |= bit(Key::StickDown);
    }

    // The mark outlives the key by a frame, so that nobody takes the release for something new.
    used &= held | previous;
    if (useAllNext_) used = ~uint64_t{0};
    useAllNext_ = false;
    if (!frame.interrupted) {
        pressed = held & ~previous;
        released = previous & ~held;
        devicePressed = devices_ & ~previousDevices;
    } else {
        used = ~uint64_t{0};
        pressed = released = devicePressed = 0;
    }
    // One notch is pressed and held for one frame. The next one is pressed again, whatever was there before.
    if (wheel < 0) {
        held |= bit(Key::WheelUp);
        pressed |= bit(Key::WheelUp);
    }
    if (wheel > 0) {
        held |= bit(Key::WheelDown);
        pressed |= bit(Key::WheelDown);
    }

    updateCodes(frame);
    updateRepeat(frame.units);
    if (stickXUsed && std::abs(stickX) < 0.5f) stickXUsed = false;
    if (stickYUsed && std::abs(stickY) < 0.5f) stickYUsed = false;
    updateActions(frame);
    if (ctrlOff > 0) --ctrlOff;
}

void Keys::updateRepeat(double units) {
    const auto firstPressed = [this](std::initializer_list<Key> keys) {
        for (const Key key : keys) {
            if ((pressed & bit(key)) != 0) return bit(key);
        }
        return uint64_t{0};
    };
    if (const uint64_t key = firstPressed({Key::Up, Key::Down, Key::Right, Key::Left})) {
        repeatKey_ = repeatDirection_ = key;
        repeatTime_ = 0.0;
    }
    if (const uint64_t key = firstPressed({Key::StickUp, Key::StickDown, Key::StickRight, Key::StickLeft})) {
        repeatKey_ = repeatDirection_ = key;
        repeatTime_ = 0.0;
    } else if (const uint64_t other = firstPressed({Key::Decide, Key::Cancel, Key::PadX, Key::PadY, Key::PadL1,
                                                    Key::PadR1, Key::PageUp, Key::PageDown, Key::Z, Key::C, Key::Q,
                                                    Key::E})) {
        repeatKey_ = other;
        repeatTime_ = 0.0;
    }
    for (uint64_t keys = pressed; keys != 0; keys &= keys - 1) {
        since_[static_cast<size_t>(std::countr_zero(keys))] = now_;
    }

    repeated = repeatedDirections = pressed;
    if ((held & (repeatKey_ | repeatDirection_)) == 0) return;
    repeatTime_ += units;
    if (repeatTime_ < kRepeatDelay) return;
    if ((held & repeatKey_) != 0) repeated = repeatKey_;
    if ((held & repeatDirection_) != 0) repeatedDirections = repeatDirection_;
    repeatTime_ = kRepeatDelay - kRepeatEvery;
}

void Keys::updateActions(const InputFrame& frame) {
    for (int i = 0; i < kActions; ++i) {
        const Action action = static_cast<Action>(i);
        const bool off = (frame.skipKeysOff || ctrlOff != 0) && (action == Action::SkipWhileHeld || action == Action::RewindWhileHeld);
        actions_[static_cast<size_t>(i)] = off ? 0 : assignedTo(action) & ~(neverActions | frame.ownKeys);
    }
    withheld_ = {};
}

uint64_t Keys::assignedTo(Action action) const {
    const int number = numberOf(action, list_->fastestActions);
    uint64_t keys = 0;
    for (size_t i = 0; i < assigned.size(); ++i) {
        if (assigned[i] == number && !withheld_[i] && list_->keys[i] != Key::None) keys |= bit(list_->keys[i]);
    }
    return keys;
}

bool Keys::isPressedAlone(Action action) const {
    const uint64_t others = ~(of(action) | bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight));
    return (held & others) == 0 && isPressed(action);
}

int Keys::digitPressed() const {
    for (int digit = 0; digit < 8; ++digit) {
        if (isPressed(bit(Key::Digit0) << digit)) return digit;
    }
    if (isPressed(bit(Key::Digit8))) return 8;
    if (isPressed(bit(Key::Digit9))) return 9;
    return -1;
}

int Keys::heldFor(uint64_t keys) const {
    keys &= held & ~used;
    if (keys == 0) return 0;
    return static_cast<int>(now_ - since_[static_cast<size_t>(std::countr_zero(keys))]);
}

Action Keys::actionOf(int number, bool fastestActions) {
    if (!fastestActions) {
        if (number == 6 || number == 7) number += 2;
        else if (number >= 8) number += 4;
    }
    return number > 0 && number < kActions ? static_cast<Action>(number) : Action::None;
}

int Keys::numberOf(Action action, bool fastestActions) {
    const int number = static_cast<int>(action);
    if (fastestActions || number < 6) return number;
    switch (action) {
        case Action::FastestSkipWhileHeld:
        case Action::FastestSkipSwitch:
        case Action::FastestRewindWhileHeld:
        case Action::FastestRewindSwitch:
            return std::numeric_limits<int>::min();  // no place has it
        case Action::RewindWhileHeld:
        case Action::RewindSwitch:
            return number - 2;
        default:
            return number - 4;
    }
}

void Keys::withhold(Key key) {
    for (size_t i = 0; i < withheld_.size(); ++i) {
        if (list_->keys[i] == key) withheld_[i] = true;
    }
}

// LITBUS_WIN32.exe 0x52a3a0.
void Keys::applyEarlyOptions(const InputOptions& options) {
    const auto choose = [&](std::initializer_list<Key> keys, int value, std::initializer_list<Action> actions) {
        if (value < 0 || value >= static_cast<int>(actions.size())) return;
        for (const Key key : keys)
            for (size_t i = 0; i < assigned.size(); ++i)
                if (list_->keys[i] == key) assigned[i] = numberOf(actions.begin()[value], false);
    };
    choose({Key::PadR1, Key::C}, options.r1, {Action::SkipWhileHeld, Action::SkipSwitch, Action::None});
    choose({Key::PadL1, Key::Z}, options.l1, {Action::RewindWhileHeld, Action::RewindSwitch, Action::None});
    choose({Key::PadStart, Key::S}, options.start, {Action::QuickSave, Action::None});
    choose({Key::StickUp, Key::StickDown}, options.stick, {Action::HideWindowStick, Action::HideWindowStick2});
    choose({Key::WheelUp}, options.wheelUp, {Action::None, Action::RewindOnce, Action::Log, Action::HideWindow});
    choose({Key::WheelDown}, options.wheelDown, {Action::None, Action::GoOn});
    choose({Key::Right}, options.right, {Action::GoOn, Action::None});
    choose({Key::Left}, options.left, {Action::RewindOnce, Action::None});
    choose({Key::Up}, options.up, {Action::Log, Action::Dictionary, Action::None});
    choose({Key::PageUp}, options.pageUp, {Action::Log, Action::HideWindow});
}

void Keys::applyOptions(const InputOptions& options) {
    stickIsDirection_ = options.stickIsDirection;
    if (list_->early) return applyEarlyOptions(options);

    const auto assign = [this](Key key, Action action) {
        for (size_t i = 0; i < assigned.size(); ++i) {
            if (list_->keys[i] == key) assigned[i] = numberOf(action, list_->fastestActions);
        }
    };
    // A value without an action leaves the keys as they are.
    const auto choose = [&](std::initializer_list<Key> keys, int value, std::initializer_list<Action> actions) {
        if (value < 0 || value >= static_cast<int>(actions.size())) return;
        for (const Key key : keys) assign(key, actions.begin()[value]);
    };
    const bool fastest = list_->fastestActions && options.skipSpeed != kChosenSpeed;
    const Action skipHeld = fastest ? Action::FastestSkipWhileHeld : Action::SkipWhileHeld;
    const Action skipSwitch = fastest ? Action::FastestSkipSwitch : Action::SkipSwitch;
    const Action rewindHeld = fastest ? Action::FastestRewindWhileHeld : Action::RewindWhileHeld;
    const Action rewindSwitch = fastest ? Action::FastestRewindSwitch : Action::RewindSwitch;

    choose({Key::PadR1, Key::C}, options.r1, {skipHeld, skipSwitch, Action::None});
    choose({Key::PadL1, Key::Z}, options.l1, {rewindHeld, rewindSwitch, Action::None});
    if (list_->fastestActions) {
        assign(Key::SkipHeld, skipHeld);
        assign(Key::RewindHeld, rewindHeld);
        assign(Key::SkipSwitch, skipSwitch);
        assign(Key::RewindSwitch, rewindSwitch);
    }
    choose({Key::PadStart, Key::S}, options.start, {Action::None, Action::QuickSave});
    choose({Key::PadSelect}, options.select, {Action::QuickLoad, Action::AutoMode, Action::Language});
    choose({Key::L}, options.l, {Action::None, Action::QuickLoad, Action::Language});
    choose({Key::StickUp, Key::StickDown}, options.stick, {Action::HideWindowStick, Action::HideWindowStick2});
    choose({Key::WheelUp}, options.wheelUp, {Action::None, Action::Log, Action::RewindOnce, Action::HideWindow});
    choose({Key::WheelDown}, options.wheelDown, {Action::None, Action::HideWindow, Action::GoOn});
    choose({Key::Right}, options.right, {Action::GoOn, Action::SkipSwitch, Action::None});
    choose({Key::Left}, options.left, {Action::RewindOnce, Action::None});
    assign(Key::Up, options.up == 0 ? Action::Log : Action::None);
    assign(Key::Down, options.down == 0 ? Action::HideWindow : Action::None);
    if (options.pageUp == 1) assign(Key::PageUp, Action::Log);
    if (options.pageUp == 2) assign(Key::PageUp, Action::HideWindow);
}

// ---- Pointers

Pointers::Pointers() {
    // All of them long ago, so that the first touch isn't the second half of a double tap.
    for (Pointer& pointer : pointers_) {
        for (Timer* timer : {&pointer.sincePress, &pointer.sinceMove, &pointer.sinceQuick}) timer->restart(0.0);
        pointer.sinceTap.restart(0.0, 750.0);
        pointer.sinceRelease.restart(0.0, kReleaseBridge);
    }
}

void Pointers::touchDown(int64_t id, float x, float y) {
    // One that has left gives its place to the new one.
    std::erase_if(fingers_, [id](const Finger& finger) { return finger.up || finger.id == id; });
    fingers_.push_back({id, {x, y}, false});
}

void Pointers::touchMove(int64_t id, float x, float y) {
    for (Finger& finger : fingers_) {
        if (finger.id == id && !finger.up) finger.place = {x, y};
    }
}

void Pointers::touchUp(int64_t id) {
    for (Finger& finger : fingers_) {
        if (finger.id == id) finger.up = true;
    }
}

void Pointers::cancelTouches() {
    fingers_.clear();
    for (Pointer& pointer : pointers_) {
        if (!pointer.touching) continue;
        pointer.pressed = pointer.down = pointer.touching = pointer.wasDown = false;
        pointer.state = Pointer::State::Idle;
        pointer.drag = pointer.previousDrag = pointer.movement = {};
        pointer.steady = pointer.steadySideways = false;
        pointer.earlyFlick = pointer.quickFlick = {};
    }
}

bool Pointers::update(const InputFrame& frame) {
    taskAllowsMouse_ = frame.mouseGestures;
    messageRead_ = frame.messageRead;
    ctrlSkips_ = frame.ctrlSkips;
    messageAreas_ = frame.messageAreas;

    Mouse& mouse = input_->mouse;
    const bool mouseMoved = std::exchange(mouse.gestureMove_, false);
    std::array<Point, kCount> places;
    for (size_t i = 0; i < std::min(fingers_.size(), places.size()); ++i) places[i] = fingers_[i].place;
    const bool touched = readFingers(frame);
    if (frame.interrupted) letGo(frame.now);

    Pointer& first = pointers_[0];
    Pointer& second = pointers_[1];
    if (second.down) {
        second.usedFlick = true;
        first.usedTap = true;
    }
    for (int i = 0; i < kCount; ++i) {
        Pointer& pointer = pointers_[static_cast<size_t>(i)];
        pointer.previous = pointer.position;
        if (i >= touches_) continue;
        // Whole pixels inside the picture.
        const Point place = places[static_cast<size_t>(i)];
        pointer.position = {static_cast<float>(std::clamp(static_cast<int>(place.x), 0, input_->width())),
                            static_cast<float>(std::clamp(static_cast<int>(place.y), 0, input_->height()))};
    }
    for (int i = 0; i < kCount; ++i) {
        Pointer& pointer = pointers_[static_cast<size_t>(i)];
        if (pointer.pressed) {
            reset(pointer, frame.now);
            pointer.start = pointer.downAt = pointer.movePlace = pointer.previous = pointer.position;
            pointer.drag = pointer.previousDrag = {};
            if (i == 1) firstWhenSecondCame = first.position;
        }
        pointer.quickPlace = pointer.position;
    }
    // The mouse comes after the start of a press has been noted down: its press starts where it was a frame ago.
    if (touches_ == 0 &&
        (mouse.left.down() || mouse.right.down() || isMouse || (mouse.moved && !mouse.ignorePosition))) {
        first.position = {mouse.x, mouse.y};
        isMouse = true;
        if (mouseMoved) input_->use(Device::Mouse);
    }
    if (first.down && !first.used) input_->use(isMouse ? Device::Mouse : Device::Touch);
    if (input_->rules_.secondFingerStopsFlick && second.down && !second.used &&
        (first.down || first.tap || first.flick.x != 0.0f || first.flick.y != 0.0f)) {
        first.usedFlick = true;
    }

    for (int i = 0; i < kCount; ++i) follow(i, frame.now, frame.units);
    updateSwipes();
    return touched;
}

bool Pointers::readFingers(const InputFrame& frame) {
    const MouseButton& left = input_->mouse.left;
    Pointer& first = pointers_[0];
    if (fingers_.empty()) {
        for (Pointer& pointer : pointers_) pointer.pressed = pointer.down = pointer.touching = pointer.wasDown = false;
        first.pressed = left.pressed;
        first.down = left.held;
        touches_ = 0;
        return false;
    }

    const int count = std::min(static_cast<int>(fingers_.size()), kCount);
    for (int i = 0; i < kCount; ++i) {
        Pointer& pointer = pointers_[static_cast<size_t>(i)];
        pointer.touching = i < count;
        pointer.pressed = pointer.touching && !pointer.down;
        pointer.down = pointer.touching;
    }
    const auto justReleased = [&](const Pointer& pointer) {
        return pointer.sinceRelease.elapsed(frame.now) < kReleaseBridge;
    };
    first.pressed = (first.pressed || left.clicked()) && !justReleased(first);
    first.down = first.down || left.down();
    // Fingers jump: for a moment one that is gone counts as still there.
    for (Pointer& pointer : pointers_) {
        if (pointer.wasDown && !pointer.down) pointer.sinceRelease.restart(frame.now);
        pointer.wasDown = pointer.down;
        if (!pointer.down && justReleased(pointer)) pointer.down = pointer.touching = true;
    }
    if (pointers_[1].pressed || (first.pressed && pointers_[1].down)) firstWhenSecondCame = first.position;
    isMouse = false;
    touches_ = frame.alive ? count : 0;
    // One that has left was there for this frame.
    std::erase_if(fingers_, [](const Finger& finger) { return finger.up; });
    return touches_ > 0;
}

// The window is being moved or its menu is open.
void Pointers::letGo(double now) {
    for (Pointer& pointer : pointers_) {
        pointer.pressed = pointer.down = pointer.touching = pointer.wasDown = false;
        pointer.used = pointer.usedFlick = pointer.usedPress = pointer.usedLongPress = pointer.usedTap = false;
        pointer.usedDrag = pointer.usedDragY = false;
        for (Timer* timer : {&pointer.sincePress, &pointer.sinceMove, &pointer.sinceQuick}) timer->restart(now);
        pointer.mean = {};
        pointer.samples = 0;
    }
}

// Kanon.exe 0x1402a2f40, CARTAGRA.exe 0x140307850.
void Pointers::reset(Pointer& pointer, double now) {
    pointer.state = Pointer::State::Idle;
    pointer.steady = pointer.steadySideways = false;
    pointer.tap = pointer.doubleTap = false;
    pointer.pressCount = 0;
    pointer.stillFor = 0.0f;
    pointer.flickGiven = false;
    pointer.flick = pointer.earlyFlick = pointer.quickFlick = {};
    pointer.quickPlace = {};
    pointer.peak = {};
    pointer.used = pointer.usedFlick = pointer.usedPress = pointer.usedLongPress = pointer.usedTap = false;
    pointer.usedDrag = pointer.usedDragY = false;
    for (Timer* timer : {&pointer.sincePress, &pointer.sinceMove, &pointer.sinceQuick}) timer->restart(now);
    pointer.drag = {};
}

void Pointers::follow(int i, double now, double units) {
    Pointer& pointer = pointers_[static_cast<size_t>(i)];
    if (pointer.state == Pointer::State::Idle) {
        if (!pointer.pressed) return;
        pointer.used = pointer.usedFlick = pointer.usedPress = pointer.usedLongPress = pointer.usedTap = false;
        pointer.usedDragY = false;
        for (Timer* timer : {&pointer.sincePress, &pointer.sinceMove, &pointer.sinceQuick}) timer->restart(now);
        pointer.state = Pointer::State::Pressed;
        pointer.mean = {};
        pointer.samples = 0;
        return;
    }
    if (pointer.state == Pointer::State::Finished) {
        // A tap and a flick are there for one frame.
        reset(pointer, now);
        return;
    }

    const double press = pointer.sincePress.elapsed(now);
    const double sinceMove = pointer.sinceMove.elapsed(now);
    const Point speed{speedOf(pointer.position.x - pointer.movePlace.x, sinceMove),
                      speedOf(pointer.position.y - pointer.movePlace.y, sinceMove)};
    pointer.samples = std::min(pointer.samples + 1, 3);
    Point& movement = pointer.movement;
    movement = {pointer.position.x - pointer.previous.x, pointer.position.y - pointer.previous.y};
    if (movement.x != 0.0f || movement.y != 0.0f) {
        const float before = static_cast<float>(pointer.samples - 1);
        const float count = static_cast<float>(pointer.samples);
        pointer.mean = {(before * pointer.mean.x + movement.x) / count, (before * pointer.mean.y + movement.y) / count};
    }
    if (std::abs(pointer.peak.x) < std::abs(movement.x)) pointer.peak.x = movement.x;
    if (std::abs(pointer.peak.y) < std::abs(movement.y)) pointer.peak.y = movement.y;
    if (std::abs(movement.x) < 20.0f && std::abs(movement.y) < 20.0f) {
        pointer.sinceQuick.restart(now);
        pointer.quickPlace = pointer.position;
    }
    if (std::abs(movement.x) < 4.0f && std::abs(movement.y) < 4.0f) {
        pointer.sinceMove.restart(now);
        pointer.movePlace = pointer.previous = pointer.position;
        pointer.samples = 0;
        if (isMouse) pointer.mean = {};
    }
    const double sinceQuick = pointer.sinceQuick.elapsed(now);
    const Point quickSpeed{speedOf(pointer.position.x - pointer.quickPlace.x, sinceQuick),
                           speedOf(pointer.position.y - pointer.quickPlace.y, sinceQuick)};

    if (!pointer.down) {
        letGoOf(i, now, press);
        return;
    }
    watch(i, press, speed, quickSpeed);

    pointer.quickFlickGiven = pointer.earlyFlickGiven && press < 600.0;
    pointer.quickFlick = press < 600.0 ? pointer.earlyFlick : Point{};
    if (std::abs(movement.x) < 1.0f && std::abs(movement.y) < 1.0f) pointer.peak = {};
    if (std::abs(movement.x) >= 2.0f || std::abs(movement.y) >= 2.0f) {
        pointer.stillFor = 0.0f;
    } else {
        pointer.earlyFlickGiven = false;
        pointer.earlyFlick = {};
        pointer.stillFor = static_cast<float>(static_cast<double>(pointer.stillFor) + units);
    }
    pointer.previousDrag = pointer.drag;
    pointer.drag = {pointer.position.x - pointer.start.x, pointer.position.y - pointer.start.y};
}

// The pointer has just been let go: a flick, a tap or nothing.
void Pointers::letGoOf(int i, double now, double press) {
    Pointer& pointer = pointers_[static_cast<size_t>(i)];
    bool flicked = false;
    if (mayFlick()) {
        const float enough = isMouse ? 20.0f : 10.0f;
        if (std::abs(pointer.mean.x) < std::abs(pointer.movement.x)) pointer.mean.x = pointer.movement.x;
        if (std::abs(pointer.mean.y) < std::abs(pointer.movement.y)) pointer.mean.y = pointer.movement.y;
        const auto give = [&](float& flick, float& earlyFlick, float mean) {
            if (std::abs(mean) < enough) return;
            pointer.state = Pointer::State::Finished;
            // The marks serve both directions, so sideways goes first.
            flick = std::exchange(pointer.flickGiven, true) ? 0.0f : mean;
            earlyFlick = std::exchange(pointer.earlyFlickGiven, true) ? 0.0f : mean;
            flicked = true;
        };
        give(pointer.flick.x, pointer.earlyFlick.x, pointer.mean.x);
        give(pointer.flick.y, pointer.earlyFlick.y, pointer.mean.y);
        pointer.quickFlick = press < 600.0 ? pointer.earlyFlick : Point{};
    }

    const bool byMouse = input_->device == Device::Mouse;
    const auto near = [](Point a, Point b) { return std::abs(a.x - b.x) < 50.0f && std::abs(a.y - b.y) < 50.0f; };
    if ((press < 300.0 || byMouse) && near(pointer.position, pointer.start) && !(i == 0 && pointers_[1].down)) {
        if ((pointer.sinceTap.stopped() || pointer.sinceTap.elapsed(now) < 750.0 || byMouse) &&
            near(pointer.tapPlace, pointer.start) && !pointer.usedDoubleTap) {
            pointer.doubleTap = true;
        }
        pointer.usedDoubleTap = false;
        pointer.tap = true;
        pointer.pressCount = pointer.pressCount != 0 ? 2 : 1;
        pointer.sinceTap.restart(now);
        pointer.tapPlace = pointer.start;
        pointer.state = Pointer::State::Finished;
    } else if (!flicked) {
        pointer.state = Pointer::State::Idle;
        pointer.tap = pointer.doubleTap = false;
        pointer.pressCount = 0;
    }
    if (pointer.state != Pointer::State::Finished) pointer.flick = pointer.earlyFlick = pointer.quickFlick = {};

    pointer.steady = pointer.steadySideways = false;
    pointer.drag = pointer.previousDrag = pointer.movement = {};
    pointer.flickGiven = pointer.earlyFlickGiven = pointer.quickFlickGiven = false;
    pointer.stillFor = 0.0f;
}

// The pointer is down: a flick that can be told already, or a finger at rest.
void Pointers::watch(int i, double press, Point speed, Point quickSpeed) {
    Pointer& pointer = pointers_[static_cast<size_t>(i)];
    if (mayFlick()) {
        // The first movement that is quick enough is given in one frame; as long as it goes on nothing follows.
        const auto give = [&](float& flick, float value) {
            flick = std::exchange(pointer.earlyFlickGiven, true) ? 0.0f : value;
        };
        const auto quick = [](float way, float across) {
            return std::abs(way) >= 40.0f && std::abs(way) > std::abs(across);
        };
        const Point movement = pointer.movement;
        const bool early = press < 300.0;
        if (early && quick(movement.x, movement.y)) {
            // A jump of 150 pixels in one frame isn't a finger's movement.
            if (pointer.earlyFlickGiven || std::abs(movement.x) < 150.0f) give(pointer.earlyFlick.x, movement.x);
            return;
        }
        if (quick(speed.x, speed.y)) {
            give(pointer.earlyFlick.x, speed.x);
            return;
        }
        if (early && quick(movement.y, movement.x)) {
            if (pointer.earlyFlickGiven || std::abs(movement.y) < 150.0f) {
                give(pointer.earlyFlick.y, movement.y);
            } else {
                pointer.usedFlick = true;
                if (i != 0) pointers_[0].usedTap = true;
            }
            return;
        }
        if (quick(speed.y, speed.x)) {
            give(pointer.earlyFlick.y, speed.y);
            return;
        }
        if (quick(quickSpeed.y, quickSpeed.x)) {
            give(pointer.earlyFlick.y, quickSpeed.y);
            return;
        }
    }

    const bool moving = std::abs(speed.x) >= 1.0f || std::abs(speed.y) >= 1.0f;
    const bool longEnough = (press > 150.0 || (press > 80.0 && moving)) &&
                            (input_->device != Device::Mouse || speed.x != 0.0f || speed.y != 0.0f);
    if (std::abs(speedOf(pointer.position.x - pointer.start.x, press)) < 40.0f &&
        std::abs(speedOf(pointer.position.y - pointer.start.y, press)) < 40.0f && longEnough) {
        pointer.steady = true;
    }
    if (std::abs(speed.x) < 2.0f && longEnough) pointer.steadySideways = true;
    if (press >= 70.0 && std::abs(speed.x) <= 0.6f && std::abs(speed.y) <= 0.6f) {
        pointer.pressCount = pointer.pressCount != 0 ? 2 : 1;
    }
}

void Pointers::updateSwipes() {
    skipSwipe = rewindSwipe = 0.0f;
    if (!overMessage()) return;
    const int direction = input_->options_.swipeDirection;
    const float x = dragX();
    const bool forward = direction == 0 ? x > 20.0f : direction == 1 && x < -20.0f;
    if (forward && swipeMaySkip() && std::abs(dragY()) < std::abs(x)) skipSwipe = std::abs(x) / swipeLength();
    const float flick = earlyFlickX();
    if (direction == 0 ? flick < 0.0f : direction == 1 && flick > 0.0f) rewindSwipe = 1.0f;
}

bool Pointers::mayFlick() const { return !isMouse || input_->options_.mouseGestures || taskAllowsMouse_; }

bool Pointers::overMessage() const {
    const Point start = pointers_[0].start;
    return start != Point{-1.0f, -1.0f} && messageAreas_ != nullptr && messageAreas_->at(start) == 1;
}

bool Pointers::swipeMaySkip() const {
    const int lines = input_->options_.swipeSkips;
    return lines == 1 || (lines == 0 && (messageRead_ || (ctrlSkips_ && input_->keys.isHeld(bit(Key::Ctrl)))));
}

float Pointers::swipeLength() const { return static_cast<float>(input_->width() / 2) * 0.8f; }

Point Pointers::direction(const Pointer& pointer) {
    return {larger(pointer.mean.x, pointer.movement.x), larger(pointer.mean.y, pointer.movement.y)};
}

bool Pointers::pressed(int i) const { return (*this)[i].pressed && !(*this)[i].used; }
bool Pointers::down(int i) const { return (*this)[i].down && !(*this)[i].used; }
bool Pointers::tapped(int i) const { return (*this)[i].tap && !(*this)[i].used && !(*this)[i].usedTap; }
bool Pointers::firstPress() const { return anyPress() && pointers_[0].pressCount == 1; }
bool Pointers::anyPress() const {
    return pointers_[0].pressCount != 0 && !pointers_[0].used && !pointers_[0].usedPress;
}

namespace {
float sideways(Point flick, Point direction) { return std::abs(direction.y) <= std::abs(direction.x) ? flick.x : 0.0f; }
float upright(Point flick, Point direction) { return std::abs(direction.x) <= std::abs(direction.y) ? flick.y : 0.0f; }
bool flickUsed(const Pointer& pointer) { return pointer.used || pointer.usedFlick; }
}  // namespace

float Pointers::flickX(int i) const {
    const Pointer& pointer = (*this)[i];
    return flickUsed(pointer) ? 0.0f : sideways(pointer.flick, direction(pointer));
}
float Pointers::flickY(int i) const {
    const Pointer& pointer = (*this)[i];
    return flickUsed(pointer) ? 0.0f : upright(pointer.flick, direction(pointer));
}
float Pointers::earlyFlickX(int i) const {
    const Pointer& pointer = (*this)[i];
    return flickUsed(pointer) ? 0.0f : sideways(pointer.earlyFlick, direction(pointer));
}
float Pointers::earlyFlickY(int i) const {
    const Pointer& pointer = (*this)[i];
    return flickUsed(pointer) ? 0.0f : upright(pointer.earlyFlick, direction(pointer));
}
float Pointers::quickFlickX() const {
    const Pointer& pointer = pointers_[0];
    return flickUsed(pointer) ? 0.0f : sideways(pointer.quickFlick, direction(pointer));
}
float Pointers::quickFlickY() const {
    const Pointer& pointer = pointers_[0];
    return flickUsed(pointer) ? 0.0f : upright(pointer.quickFlick, direction(pointer));
}

bool Pointers::steady(int i) const { return (*this)[i].steady && !(*this)[i].used && !(*this)[i].usedDrag; }
bool Pointers::steadySideways(int i) const {
    return (*this)[i].steadySideways && !(*this)[i].used && !(*this)[i].usedDrag;
}
float Pointers::dragX(int i) const { return down(i) && !(*this)[i].usedDrag ? (*this)[i].drag.x : 0.0f; }
float Pointers::dragY(int i) const {
    return down(i) && !(*this)[i].usedDrag && !(*this)[i].usedDragY ? (*this)[i].drag.y : 0.0f;
}
float Pointers::speedX(int i) const {
    const Pointer& pointer = (*this)[i];
    return pointer.used ? 0.0f : direction(pointer).x;
}
float Pointers::speedY(int i) const {
    const Pointer& pointer = (*this)[i];
    return pointer.used ? 0.0f : direction(pointer).y;
}

bool Pointers::longPress(float units) const {
    const Pointer& pointer = pointers_[0];
    const bool allowed = input_->device != Device::Mouse || input_->options_.mouseGestures;
    return pointer.stillFor >= units && !pointer.used && !pointer.usedLongPress && allowed;
}

float Pointers::pinch(float divisor, float deadZone, float threshold) const {
    if (!down(0) || !down(1)) return 0.0f;
    const float before = std::max(distance(pointers_[0].start, pointers_[1].start) - deadZone, 0.0f);
    const float now = std::max(distance(pointers_[0].position, pointers_[1].position) - deadZone, 0.0f);
    if (std::abs(before - now) < threshold || now == 0.0f) return 0.0f;
    return now < before ? (now - before) / before : (now - before) / divisor;
}

// ---- turning pages

namespace {
bool goes(float flick, float across) { return flick != 0.0f && std::abs(across) < std::abs(flick); }
}  // namespace

bool Pointers::flickedLeft() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.sideWheel < 0) return true;
    return flickX() < 0.0f && goes(flickX(), flickY());
}
bool Pointers::flickedRight() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.sideWheel > 0) return true;
    return flickX() > 0.0f && goes(flickX(), flickY());
}
bool Pointers::flicksLeft() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.sideWheel < 0) return true;
    return earlyFlickX() < 0.0f && goes(earlyFlickX(), earlyFlickY());
}
bool Pointers::flicksRight() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.sideWheel > 0) return true;
    return earlyFlickX() > 0.0f && goes(earlyFlickX(), earlyFlickY());
}
bool Pointers::flicksUp() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.wheel > 0) return true;
    return earlyFlickY() < 0.0f && goes(earlyFlickY(), earlyFlickX());
}
bool Pointers::flicksDown() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.wheel < 0) return true;
    return earlyFlickY() > 0.0f && goes(earlyFlickY(), earlyFlickX());
}
bool Pointers::pullsDown() const {
    if (input_->options_.wheelTurnsPages && input_->mouse.wheel < 0) return true;
    return quickFlickY() > 0.0f && goes(quickFlickY(), quickFlickX());
}

// ---- skipping and rewinding by swiping

bool Pointers::skipFlick() const {
    const InputOptions& options = input_->options_;
    if (!mayFlick() || options.swipeSkips == 2 || !overMessage()) return false;
    return options.swipeDirection == 0 ? flickX() > 0.0f : options.swipeDirection == 1 && flickX() < 0.0f;
}

float Pointers::swiped(bool forward, bool swiping) const {
    const int direction = input_->options_.swipeDirection;
    if (direction != 0 && direction != 1) return 0.0f;
    const float x = dragX();
    const float way = forward == (direction == 0) ? x : -x;
    const bool started = way > 20.0f && std::abs(dragY()) < std::abs(x);
    return started || (way > 0.0f && swiping) ? std::abs(x) / swipeLength() : 0.0f;
}
float Pointers::skipAmount(bool swiping) const {
    return mayFlick() && swipeMaySkip() && overMessage() ? swiped(true, swiping) : 0.0f;
}
float Pointers::rewindAmount(bool swiping) const {
    return mayFlick() && overMessage() ? swiped(false, swiping) : 0.0f;
}
float Pointers::swipeAmount() const { return dragX() / swipeLength(); }

// ---- using up

void Pointers::use(int i) {
    Pointer& pointer = (*this)[i];
    if (pointer.down || pointer.tap || pointer.flick.x != 0.0f || pointer.flick.y != 0.0f) pointer.used = true;
}

void Pointers::useFlick() {
    Pointer& pointer = pointers_[0];
    if (pointer.down || pointer.tap || pointer.flick.x != 0.0f || pointer.flick.y != 0.0f) pointer.usedFlick = true;
}

void Pointers::hold() {
    Pointer& pointer = pointers_[0];
    if (pointer.steady) return;
    pointer.steady = pointer.steadySideways = true;
    pointer.drag = {pointer.position.x - pointer.start.x, pointer.position.y - pointer.start.y};
}

void Pointers::holdHere() {
    Pointer& pointer = pointers_[0];
    pointer.start = pointer.position;
    pointer.steady = pointer.steadySideways = true;
    pointer.drag = {};
}

// ---- TouchAreas

int TouchAreas::at(Point point, Point offset) const {
    int found = -1;
    for (const Area& area : areas_) {
        if (area.off) continue;
        const Box box = area.box ? area.box() : Box{};
        bool hit;
        if (area.radius == 0.0f) {
            const float left = box.x - area.left + offset.x;
            const float top = box.y - area.top + offset.y;
            hit = left <= point.x && point.x < box.width + area.left + area.right + left && top <= point.y &&
                  point.y < box.height + area.top + area.bottom + top;
        } else {
            hit = distance(point, {box.x, box.y}) <= area.radius;
        }
        if (!hit) continue;
        found = area.id;
        if (found >= 0) break;
    }
    return found;
}

int TouchAreas::under(const Pointers& pointers, Point offset) const {
    const Pointer& pointer = pointers[0];
    if (pointer.used) return -1;
    const bool flicks = pointer.earlyFlick.x != 0.0f || pointer.earlyFlick.y != 0.0f;
    return at(flicks ? pointer.quickPlace : pointer.position, offset);
}

int TouchAreas::underQuickPlace(const Pointers& pointers, Point shift, Point offset) const {
    const Pointer& pointer = pointers[0];
    if (pointer.used) return -1;
    return at({shift.x + pointer.quickPlace.x, shift.y + pointer.quickPlace.y}, offset);
}

int TouchAreas::underMouse(const Input& input, Point shift, Point offset) const {
    if (input.mouse.cursorMode != 0 || !input.pointers.isMouse) return -1;
    return at({shift.x + input.mouse.x, shift.y + input.mouse.y}, offset);
}

void TouchAreas::unlink() {
    areas_.clear();
    ObjectLink::unlink();
}

// ---- Input

namespace {
// Kanon.exe 0x14014ac70 takes no notice of keys used along with the mouse; the later exes (CARTAGRA.exe 0x1401a7960,
// AIR.exe 0x14014b760, LUNARiA.exe 0x140145f80) leave different ones out.
constexpr uint64_t kKanonCompanions = bits(Key::L, Key::Z, Key::X, Key::C);
constexpr uint64_t kCartagraCompanions = bits(Key::L, Key::Ctrl, Key::Q, Key::E, Key::Z, Key::X, Key::C);
constexpr uint64_t kF5ToF8 = bits(Key::F5, Key::F6, Key::F7, Key::F8);
}  // namespace

// Keys: 0x140468c30, 0x140286000. Pad and stick: 0x140057770, 0x1402869c0, 0x140286b30. Fingers: 0x1402a3350.
InputRules InputRules::kanon() { return {&kKanonKeys, 0, kKanonCompanions, true, false, false}; }

// 0x1404d3dd0, 0x1402e8fb0; 0x1400a85b0, 0x1402e99c0, 0x1402e9b30; 0x140307c70.
InputRules InputRules::cartagra() {
    return {&kCartagraKeys, bit(Key::F4) | kF5ToF8, kCartagraCompanions, true, true, true};
}

// Not checked in SummerPocketsRB.exe but for the key list at 0x1406bbed0: CARTAGRA.exe's rules. The function that sets
// up the keys (0x14018c670) and those behind the gestures (0x1402ed990) are as long as there and not as long as in the
// other exes; the stick's functions (0x1402d14e0, 0x1402d1650) are as long as in all that hide the cursor.
InputRules InputRules::summerPockets() {
    return {&kSummerPocketsKeys, kF5ToF8, kCartagraCompanions, true, true, true};
}

// 0x14045fab0, 0x140286880; 0x140056510, 0x140287260, 0x1402873d0; 0x1402a3630.
InputRules InputRules::air() { return {&kSummerPocketsKeys, kF5ToF8, kKanonCompanions, true, false, true}; }

// 0x1404654d0, 0x140275b50; 0x140056420, 0x140276560, 0x1402766c0; 0x140292780.
InputRules InputRules::lunaria() { return {&kSummerPocketsKeys, kF5ToF8, kKanonCompanions, false, false, false}; }

// Not checked in LOOPERS.exe but for the key list at 0x140413590. The stick's functions (0x140236400, 0x140236560) are
// as long as those of LUNARiA.exe, so they should leave the cursor alone, too.
InputRules InputRules::loopers() { return {&kKanonKeys, 0, kKanonCompanions, false, false, false}; }

// The keys that can be given an action are LITBUS_WIN32.exe's. guess: the rest as Kanon.exe, the nearest in time; not looked up
// in the exe yet.
InputRules InputRules::littleBusters() { return {&kEarlyKeys, 0, kKanonCompanions, true, false, false}; }

InputRules inputRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::Cartagra: return InputRules::cartagra();
        case LucaGame::SummerPocketsRB: return InputRules::summerPockets();
        case LucaGame::Air: return InputRules::air();
        case LucaGame::Lunaria: return InputRules::lunaria();
        case LucaGame::Loopers: return InputRules::loopers();
        case LucaGame::LittleBusters: return InputRules::littleBusters();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return InputRules::kanon();
}

Input::Input(const InputRules& rules, int width, int height) : rules_(rules), width_(width), height_(height) {
    keys.list_ = rules_.keys;
    keys.unread_ = rules_.unreadKeys;
    std::copy(rules_.keys->defaults.begin(), rules_.keys->defaults.end(), keys.assigned.begin());
    pointers.input_ = this;
    setOptions(options_);
}

void Input::setOptions(const InputOptions& options) {
    options_ = options;
    keys.applyOptions(options_);
}

void Input::use(Device newDevice) {
    if (static_cast<int>(newDevice) != ignoredDevice) device = newDevice;
}

void Input::readMouse(const InputFrame& frame) { active = mouse.update(frame, pointers, width_, height_); }

void Input::readKeysAndTouch(const InputFrame& frame) {
    if (rules_.padHidesCursor && frame.alive && keys.padInUse()) hideCursor();
    keys.update(frame, mouse.wheel);
    const uint64_t held = keys.held & ~bits(Key::WheelUp, Key::WheelDown);
    if (held != 0) active = true;
    if (held != 0 && (held & rules_.companionKeys) == 0) use(Device::Keys);
    if (pointers.update(frame)) active = true;
}

void Input::hideCursor() {
    if (mouse.cursorMode != -2) mouse.cursorMode = -1;
    mouse.showOrHide();
    pointers.isMouse = false;
    if (device != Device::Keys) use(Device::Touch);
}

void Input::setCursor(int mode) {
    mouse.cursorMode = mode;
    mouse.showOrHide();
    if (device != Device::Keys) use(mode == 0 ? Device::Mouse : Device::Touch);
    pointers.isMouse = mode == 0;
}

void Input::moveCursor(Point place) {
    if (mouse.cursorMode != 0) return;
    cursorWish_ = place;
    // The movement mustn't be taken for a flick.
    pointers.useFlick();
}

void Input::freeEverything() {
    keys.used = 0;
    for (int i = 0; i < Pointers::kCount; ++i) pointers[i].used = false;
    for (MouseButton* button :
         {&mouse.left, &mouse.right, &mouse.middle, &mouse.both, &mouse.forward, &mouse.back}) {
        button->used = false;
    }
    mouse.ignorePosition = false;
}

void Input::useEverything() {
    keys.used |= keys.held;
    pointers.use(0);
    mouse.useAll();
    mouse.ignorePosition = true;
}

}  // namespace nyan::luca
