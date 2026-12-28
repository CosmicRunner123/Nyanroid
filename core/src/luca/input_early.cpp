// The keys of LITBUS_WIN32.exe, where they differ from those of the later exes (input.cpp).
#include <algorithm>
#include <bit>

#include "nyan/luca/input.hpp"

namespace nyan::luca {
namespace {

// 0x769180, bits of the keys.
constexpr std::array<Key, kAssignableKeys> kPlaces = {
    Key::PadL1,        Key::PadR1,        Key::SkipHeld,     Key::RewindHeld,   Key::Up,            // 0
    Key::Down,         Key::Left,         Key::Right,        Key::StickUp,      Key::StickDown,     // 5
    Key::StickLeft,    Key::StickRight,   Key::PadX,         Key::Cancel,       Key::PadY,          // 10
    Key::Decide,       Key::V,            Key::H,            Key::L,            static_cast<Key>(23),  // 15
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
// 0x42c570.
constexpr std::array<uint8_t, kAssignableKeys> kActionsAtStart = {
    6,  4,  12, 11, 0,  0,  0,  0,  16, 16, 12, 11, 10, 2,  8,  1,  0,  0,  0,  0,    // 0
    9,  13, 13, 14, 0,  0,  0,  0,  0,  0,  0,  0,  15, 0,  10, 8,  0,  0,  0,  0,    // 20
    0,  0,  12, 10, 11, 9,  13, 0,  6,  2,  4,  8,  0,  0,  0,  0,  0,  0,  0,  0,    // 40
    0,  0,  8,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,                // 60
};

}  // namespace

const KeyList kEarlyKeys = {kPlaces, kActionsAtStart, false};

// The keys (0x4ef7c0) and the assigned ones (0x4f0cd0) never touch the cursor's mode, which only the lists hide (the callers of
// 0x4eefe0); the wheel is a button of its own (0x4ee2c0). 0x4fbed0: a second finger takes away its own flick and the first one's tap,
// not the first one's flick. The exe keeps no last device; its lists ask whether the cursor is shown. The companion keys are for the
// code that asks here all the same: those used along with the mouse, as in the later exes.
InputRules InputRules::littleBusters() {
    InputRules rules{&kEarlyKeys, 0, bits(Key::L, Key::Z, Key::X, Key::C), false, false, false};
    rules.early = true;
    return rules;
}

uint64_t earlyKeyBits(int virtualKey) {
    if ('0' <= virtualKey && virtualKey <= '7') return bit(Key::Digit0) << (virtualKey - '0');
    if (0x70 <= virtualKey && virtualKey <= 0x77) return bit(Key::F1) << (virtualKey - 0x70);
    switch (virtualKey) {
        case '8': return bit(Key::Digit8);
        case '9': return bit(Key::Digit9);
        case 0x0d: return bit(Key::Decide);
        case 0x25: return bit(Key::Left);
        case 0x26: return bit(Key::Up);
        case 0x27: return bit(Key::Right);
        case 0x28: return bit(Key::Down);
        case 0x64: return bit(Key::StickLeft);
        case 0x66: return bit(Key::StickRight);
        case 0x68: return bit(Key::StickUp);
        case 0x62: return bit(Key::StickDown);
        case 0x11: case 0xa2: case 0xa3: return bit(Key::Ctrl);
        case 0x20: return bit(Key::Space);
        case 0x09: return bit(Key::Tab);
        case 0x1b: return bit(Key::Escape);
        case 0x21: return bit(Key::PageUp);
        case 0x22: return bit(Key::PageDown);
        case 0x24: return bit(Key::SkipSwitch);    // Home; the names are those of later buttons with the same bits
        case 0x23: return bit(Key::RewindSwitch);  // End
        case 0x2d: return bit(Key::RewindOnce);    // Insert
        case 0x2e: return bit(Key::Delete);
        case 0x08: return bit(Key::Language);      // Backspace
        case 'Q': return bit(Key::Q);
        case 'W': return bit(Key::W);
        case 'E': return bit(Key::E);
        case 'A': return bit(Key::A);
        case 'S': return bit(Key::S);
        case 'D': return bit(Key::D);
        case 'Z': return bit(Key::Z);
        case 'X': return bit(Key::X);
        case 'C': return bit(Key::C);
        case 'B': return bit(Key::M);
        // Exe slip: a loop over F1 to F10 takes 0x1000000 + n for a bit shifted by n, and each key that is up takes its bits back.
        // The last one's are left over.
        case 0x79: return bits(Key::PadSelect, Key::PadStart);
        default: return 0;
    }
}

// 0x52a3a0, in every frame. A value without an action leaves the key as it is.
void Keys::applyEarlyOptions(const InputOptions& options) {
    const auto choose = [this](std::initializer_list<Key> keys, int value, std::initializer_list<Action> actions) {
        if (value < 0 || value >= static_cast<int>(actions.size())) return;
        for (size_t i = 0; i < assigned.size(); ++i) {
            if (list_->keys[i] != Key::None && std::find(keys.begin(), keys.end(), list_->keys[i]) != keys.end())
                assigned[i] = numberOf(actions.begin()[value], false);
        }
    };
    choose({Key::PadR1, Key::C}, options.r1, {Action::SkipWhileHeld, Action::SkipSwitch, Action::None});
    choose({Key::PadL1, Key::Z}, options.l1, {Action::RewindWhileHeld, Action::RewindSwitch, Action::None});
    choose({Key::PadStart, Key::S}, options.start, {Action::QuickSave, Action::None});
    choose({Key::StickUp, Key::StickDown}, options.stick, {Action::HideWindowStick, Action::HideWindowStick2});
    choose({Key::WheelUp}, options.wheelUp, {Action::None, Action::RewindOnce, Action::Log, Action::HideWindow});
    choose({Key::WheelDown}, options.wheelDown, {Action::None, Action::GoOn});
    choose({Key::Right}, options.right, {Action::GoOn, Action::None});
    choose({Key::Left}, options.left, {Action::RewindOnce, Action::None});
    choose({Key::Up}, options.up, {Action::Log, Action::Keywords, Action::None});
    choose({Key::PageUp}, options.pageUp, {Action::Log, Action::HideWindow});
}

// 0x4ef7c0: every key of the keyboard repeats that isn't one of the pad's as well, and the stick doesn't.
void Keys::startEarlyRepeat() {
    constexpr size_t kFirstKey = 22;  // place, 0x769230
    for (size_t i = kFirstKey; i < 64; ++i) {
        const uint64_t key = pressed & bit(list_->keys[i]);
        if (key == 0) continue;
        repeatKey_ = repeatDirection_ = key;
        repeatTime_ = 0.0;
    }
    const auto first = [this](std::initializer_list<Key> keys) {
        for (const Key key : keys) {
            if ((pressed & bit(key)) != 0) return bit(key);
        }
        return uint64_t{0};
    };
    if (const uint64_t key = first({Key::Up, Key::Down, Key::Right, Key::Left})) {
        repeatKey_ = repeatDirection_ = key;
        repeatTime_ = 0.0;
    } else if (const uint64_t other = first({Key::Decide, Key::Cancel, Key::PadX, Key::PadY, Key::PadL1, Key::PadR1})) {
        repeatKey_ = other;
        repeatTime_ = 0.0;
    }
    for (uint64_t keys = pressed; keys != 0; keys &= keys - 1) since_[static_cast<size_t>(std::countr_zero(keys))] = now_;
}

// 0x4ef7c0: a direction of the stick that is held, by the number pad or by the stick itself, moves it further out the longer it is
// held: a quarter at once, all the way after a second and a half.
void Keys::moveEarlyStick() {
    const auto push = [this](float& axis, Key key, int range) {
        if (!isHeld(bit(key))) return;
        const int way = std::min(heldFor(bit(key)) + 500, 2000) * range / 2000;
        axis = static_cast<float>(range == 128 ? -way : way) / 128.0f;
    };
    push(stick_.x, Key::StickLeft, 128);
    push(stick_.x, Key::StickRight, 127);
    push(stick_.y, Key::StickUp, 128);
    push(stick_.y, Key::StickDown, 127);
}

}  // namespace nyan::luca
