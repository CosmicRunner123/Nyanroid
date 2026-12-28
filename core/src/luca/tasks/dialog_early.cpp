// The dialogs of LITBUS_WIN32.exe take their input themselves (slot 10, 0x49a360); dialog.cpp has the later games' way through
// ItemSelect, and what both have in common. Addresses are LITBUS_WIN32.exe's.

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kGone = 2, kMoves = 3, kChosen = 4, kRefused = 5;  // of the system's sounds
constexpr int kFlashes = 25;                                      // frames
constexpr double kHalfWave = 30.0;                                 // frames: there the light is darkest
constexpr double kRests = 15.0;                                   // frames before the light pulses again
constexpr uint64_t kCancelBoth = bits(Key::Cancel, Key::Escape, Key::X);

}  // namespace

int Dialog::pointed(bool mouse) const {
    const Input& input = *engine_.input;
    const Pointer& finger = input.pointers[0];
    if (!mouse && finger.used) return -1;
    const bool flicks = finger.earlyFlick.x != 0.0f || finger.earlyFlick.y != 0.0f;
    const float px = mouse ? input.mouse.x : flicks ? finger.quickPlace.x : finger.position.x;
    const float py = mouse ? input.mouse.y : flicks ? finger.quickPlace.y : finger.position.y;
    const float x = std::clamp(px, 0.0f, static_cast<float>(engine_.width - 1)), y = std::clamp(py, 0.0f, static_cast<float>(engine_.height - 1));
    for (size_t i = 0; i < early_.areas.size(); ++i) {
        const Early::Area& area = early_.areas[i];
        if (area.x <= x && x < area.x + area.w && area.y <= y && y < area.y + area.h) return static_cast<int>(i);
    }
    return -1;
}

void Dialog::pointAt(int item) {
    if (early_.cursor != item) {
        early_.cursor = item;
        engine_.sound->playSystem(kMoves);
    }
    early_.pulse = engine_.clock->counter() + kRests;
}

// 0x49b5f0: the light on the button under the cursor.
int Dialog::glowEarly() {
    if (!hasFocus()) early_.pulse = engine_.clock->counter() - kHalfWave;  // 0x49b5c6
    if (fadingOut && staysAnswered) return 0;
    if (early_.left != 0) return static_cast<int>(static_cast<float>(early_.left & 4) * 0.25f * 127.0f + 128.0f);
    const int since = static_cast<int>(engine_.clock->counter() - early_.pulse);
    if (since < 0) return 0xff;
    constexpr float kPi = 3.1415927410125732f;  // 0x7bf930
    return static_cast<int>(static_cast<float>(std::cos(static_cast<double>(static_cast<float>(since) * kPi / 30.0f))) * 127.0f + 128.0f);
}

void Dialog::mainEarly() {
    Input& input = *engine_.input;
    leaving = fadingOut = false;
    bool mouseWaits = true;
    const int cursorMode = input.mouse.cursorMode;
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        const Early::Area& button = early_.areas[0];
        if ((!input.mouse.moved || input.mouse.ignorePosition) && engine_.options->snapPointer != 0 && mouseWaits && button.w != 0.0f &&
            !shadeFade.moving(engine_)) {
            input.moveCursor({static_cast<float>(static_cast<int>(button.w * 0.5f + button.x)), static_cast<float>(static_cast<int>(button.h * 0.5f + button.y))});
            mouseWaits = false;
        }
        const Task& movie = engine_.movie();
        if (movie.startedWithParents() && (!movie.usesPhases || movie.phase() == Phase::Run)) early_.pulse -= 1.0;
        if (which_ == Which::Dialog3) input.freeEverything();
        if (hasFocus() && early_.left == 0 && (which_ == Which::Dialog || !engine_.images->lookingAtCg)) {
            if (frameEarly()) break;
            if (which_ == Which::Dialog3) input.useEverything();
        }
        if (0 <= closesAfter && static_cast<double>(closesAfter) <= engine_.clock->counter() - openedAt) break;
        list.running = early_.left != 0;  // while the button flashes nobody takes the answer (0x49d250)
        if (early_.left == 0) continue;
        early_.left -= static_cast<int>(engine_.clock->units()) * (which_ == Which::Dialog2 && engine_.script().mayShorten() ? 2 : 1);
        if (early_.left <= 0) break;
    }
    early_.left = 0;
    list.running = false;
    close(cursorMode);
}

bool Dialog::frameEarly() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    if (engine_.options->unused != 0 && input.mouse.moved && !input.mouse.ignorePosition && input.pointers.isMouse)
        if (const int item = pointed(true); item >= 0 && item < itemCount() && item != early_.cursor) pointAt(item);
    bool tapped = false;
    if (!fromBelow || !shadeFade.moving(engine_)) pointerEarly(tapped);
    if (kind == kNotice || kind == kNoticeDark) return false;

    if (!noCancelKey && (keys.isPressed(kCancelBoth) || (downCancels && keys.isPressed(bit(Key::Down))))) cancelAsked = true;
    if (!boxFade.moving(engine_) && decidesEarly()) return false;
    if (kind != kList && wantsToCancelEarly()) {
        if (fromBelow) slideY = static_cast<float>(height);
        keys.use(kCancelBoth & keys.held);
        if (!silent) engine_.sound->playSystem(kGone);
        answered(0);
        return true;
    }
    if (tapped) {
        engine_.sound->playSystem(kChosen);
        decideEarly(early_.cursor + 1, kFlashes);
    }
    moveByKeysEarly();
    return false;
}

// 0x49a692: a finger takes the cursor along, a tap decides.
void Dialog::pointerEarly(bool& tapped) {
    const Pointers& pointers = engine_.input->pointers;
    if (boxFade.moving(engine_)) return;
    if (pointers.down(1)) {
        early_.fingerOn = false;
        return;
    }
    if (pointers.steady() && pointed(false) >= 0) early_.fingerOn = true;
    if (pointers.tapped() && !pointers[0].usedTap) {
        if (const int item = pointed(false); item >= 0 && item < itemCount()) {
            tapped = true;
            early_.cursor = item;
        }
    }
    if (early_.fingerOn && pointers.down()) {
        if (const int item = pointed(false); item >= 0 && item < itemCount()) pointAt(item);
        return;
    }
    early_.fingerOn = false;
}

// 0x49a9b0.
bool Dialog::decidesEarly() {
    Script& script = engine_.script();
    const Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const bool question = kind == kQuestion || kind == kQuestion1, message = kind == kMessage || kind == kMessageAtOnce;
    const bool yes = keys.codePressed(Keys::kCodeY), no = keys.codePressed(Keys::kCodeN);
    const bool story = which_ == Which::Dialog2;
    const bool decides = (!input.pointers.down() && keys.isPressed(bit(Key::Decide))) ||
                         (story && (keys.isPressed(Action::SkipSwitch) || keys.isPressed(Action::GoOn) || keys.isPressed(Action::NextWholeMessage)));
    if (!decides && !(question && itemCount() == 2 && (yes || no)) && !(message && input.pointers.pressed())) return false;
    if (yes) early_.cursor = 0;
    if (no) early_.cursor = 1;
    if (story) {
        if (keys.isPressed(Action::SkipSwitch)) script.marks.skipping = true;
        if (keys.isPressed(Action::NextWholeMessage)) script.marks.runMode = RunMarks::kNextWhole;
    }
    if (!message && early_.cursor == -1) {
        engine_.sound->playSystem(kRefused);
        return true;
    }
    if (!silent) engine_.sound->playSystem(shownKind_ == kMessage || shownKind_ == kMessageAtOnce ? kGone : kChosen);
    decideEarly(message ? 1 : early_.cursor + 1, itemCount() != 0 ? kFlashes : 1);
    return true;
}

// After a yes it goes on to the other side, after a no it goes back.
void Dialog::decideEarly(int number, int frames) {
    answered(number);
    const bool last = number == itemCount();
    if (((kind == kQuestion || kind == kQuestion1) && !last) || kind == kList) {
        slideX = -slideX;
        slideY = 0.0f;
    }
    if (kind == kQuestion && fromBelow && last) slideY = static_cast<float>(height);
    early_.left = frames;
}

// 0x49ac34.
bool Dialog::wantsToCancelEarly() const {
    const Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    if (!pointers.down() && !noCancelKey && (input.keys.held & ~kCancelBoth) == 0 && input.keys.isPressed(kCancelBoth)) return true;
    return cancelAsked || (slideX < 0.0f && pointers.flicksLeft()) || (0.0f < slideX && pointers.flicksRight()) || (slideY < 0.0f && pointers.flicksUp()) ||
           ((fromBelow || 0.0f < slideY) && pointers.flicksDown()) || input.mouse.right.clicked();
}

// 0x49ad8e.
void Dialog::moveByKeysEarly() {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const int count = itemCount(), before = early_.cursor;
    if (kind == kList) {
        if (keys.isPressed(bit(Key::Up))) early_.cursor = before - 1 < 0 ? count - 1 : before - 1;
        else if (keys.isPressed(bit(Key::Down))) early_.cursor = count <= before + 1 ? 0 : before + 1;
        else return;
        if (early_.cursor != before) {
            engine_.sound->playSystem(kMoves);
            early_.pulse = engine_.clock->counter() + kRests;
        }
        input.hideCursor();
        return;
    }
    if (count == 0) return;
    // Up to two buttons: once for each press.
    const auto asked = [&](Key key, Action jump) {
        return (count < 3 ? keys.isPressed(bit(key)) : keys.isRepeated(bit(key))) || (reserved4234 && keys.isPressedAlone(jump));
    };
    if (asked(Key::Left, Action::JumpBackward)) {
        early_.cursor = before == -1 ? 0 : before - 1 < 0 ? count - 1 : before - 1;
    } else if (asked(Key::Right, Action::JumpForward)) {
        if (before == -1) early_.cursor = keys.isPressedAlone(Action::JumpForward) ? 0 : count - 1;
        else early_.cursor = count <= before + 1 ? 0 : before + 1;
    } else {
        return;
    }
    engine_.sound->playSystem(kMoves);
    early_.pulse = engine_.clock->counter() + kRests;
    for (int i = 0; i < Pointers::kCount; ++i) input.pointers.use(i);  // 0x4ff1b0(-1)
    input.hideCursor();
}

}  // namespace nyan::luca
