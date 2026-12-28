// The dialogs as LITBUS_WIN32.exe runs them (class cDialog there; the objects 0xc05740, 0xc0ae30 and 0xc10520). The later exes hand
// the buttons and choices to their list class; this one has a cursor of its own and asks the mouse, the fingers and the keys itself.
// What is chosen blinks before the box goes. All addresses are LITBUS_WIN32.exe's; drawing is in dialog_glass.cpp.
//
// Left out: that a button may be one that can't be chosen (+0x1380): 0x49a090 marks both as usable and nothing changes it.

#include <algorithm>
#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

using Item = ItemSelect::Item;
using Page = ItemSelect::Page;

namespace {

constexpr int kDark = 30;    // units; the light under the cursor begins at its darkest (0x49a090) ...
constexpr int kBright = 15;  // ... and stays at its brightest for so long when it has moved
constexpr int kBlinks = 25;  // units from the choice to the end
constexpr uint64_t kCancelKeys = bits(Key::X, Key::Escape, Key::Cancel);
constexpr double kPi = 3.1415927410125732;  // 0x7bf930

}  // namespace

// The part of 0x49bc60 behind the numbers of the kinds, and what 0x49c430 lists: the buttons, or the strips of the choices.
void Dialog::setUpEarly() {
    const bool asks = kind == kQuestion || kind == kQuestion1;
    cursor_ = asks && engine_.options->snapPointer == 0 ? 1 : 0;
    lit_ = engine_.clock->counter() - kDark;
    chosenFor_ = 0.0;
    list.entered = !list.pages.empty();
    list.running = stands_ = false;
    places_.unlink();
    Page* const page = lastPage();
    if (page == nullptr) return;
    for (size_t i = 0; i < page->items.size(); ++i) {
        places_.add({.id = static_cast<int>(i), .box = [this, i]() -> TouchAreas::Box {
            const Page* now = lastPage();
            if (!stands_ || now == nullptr || i >= now->items.size()) return {};
            const Item& item = now->items[i];
            if (kind != kList) return {item.x, item.y, item.width, item.height};
            return {item.x + item.touchX, item.y + item.touchY, item.touchW, item.touchH};
        }});
    }
}

void Dialog::earlySound(int number) { engine_.sound->playSystem(number); }

void Dialog::moveEarly(int to) {
    if (cursor_ == to) return;
    cursor_ = to;
    earlySound(3);
}

// 0x49a8a3 on: after a yes the box goes on to the other side, after a no it goes back.
void Dialog::chooseEarly(int number, int count) {
    answered(number);
    if (((kind == kQuestion || kind == kQuestion1) && number != count) || kind == kList) {
        slideX = -slideX;
        slideY = 0.0f;
    }
    if (kind == kQuestion && fromBelow && number == count) slideY = static_cast<float>(height);
    chosenFor_ = count != 0 ? kBlinks : 1;
}

// The mouse, then the fingers. True: a button or a choice was tapped.
bool Dialog::pointEarly(int count) {
    const Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    // 0x88e5b0, 0xf480f8
    if (engine_.options->unused != 0 && input.mouse.moved && !input.mouse.ignorePosition && pointers.isMouse) {
        const int at = places_.at({input.mouse.x, input.mouse.y});
        if (at >= 0 && at < count && cursor_ != at) {
            moveEarly(at);
            lit_ = engine_.clock->counter() + kBright;
        }
    }
    if ((fromBelow && shadeFade.moving(engine_)) || boxFade.moving(engine_) || pointers.down(1)) return false;
    const int under = places_.under(pointers);
    if (pointers[0].steady && !pointers[0].used && under >= 0) fingerMoves_ = true;
    bool tapped = false;
    if (pointers.tapped() && under >= 0 && under < count) {
        tapped = true;
        cursor_ = under;
    }
    if (fingerMoves_ && pointers.down()) {
        if (under >= 0 && under < count) {
            moveEarly(under);
            lit_ = engine_.clock->counter() + kBright;
        }
    } else {
        fingerMoves_ = false;
    }
    return tapped;
}

// 0x49a9ad: the decide key, a touch for a message, and Y and N. True: it is decided, for better or worse.
bool Dialog::decideEarly(int count) {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const bool y = keys.codePressed(Keys::kCodeY), n = keys.codePressed(Keys::kCodeN);
    const bool under = which_ == Which::Dialog2;  // what goes on in the scene closes it, and still does so there
    const bool message = kind == kMessage || kind == kMessageAtOnce;
    const bool two = (kind == kQuestion || kind == kQuestion1) && count == 2;
    const bool asked = (!input.pointers.down() && keys.isPressed(bit(Key::Decide))) ||
                       (under && (keys.isPressed(Action::SkipSwitch) || keys.isPressed(Action::GoOn) || keys.isPressed(Action::NextWholeMessage)));
    if (!asked && !(two && (y || n)) && !(message && input.pointers.pressed(0))) return false;
    if (y) cursor_ = 0;
    if (n) cursor_ = 1;
    Script& script = engine_.script();
    if (under && keys.isPressed(Action::SkipSwitch)) script.marks.skipping = true;               // 0x8bbf58
    if (under && keys.isPressed(Action::NextWholeMessage)) script.marks.runMode = RunMarks::kNextWhole;  // 0x8bbf68
    if (!message && cursor_ == -1) {
        earlySound(5);
        return true;
    }
    earlySound(shownKind_ == kMessage || shownKind_ == kMessageAtOnce ? 2 : 4);
    chooseEarly(message ? 1 : cursor_ + 1, count);
    return true;
}

// 0x49ac34: the cancel keys, the right button, or the way back the box came from.
bool Dialog::cancelEarly() {
    if (kind == kList) return false;
    Input& input = *engine_.input;
    const Pointers& pointers = input.pointers;
    const bool back = cancelAsked || (slideX < 0.0f && pointers.flicksLeft()) || (slideX > 0.0f && pointers.flicksRight()) ||
                      (slideY < 0.0f && pointers.flicksUp()) || ((fromBelow || slideY > 0.0f) && pointers.flicksDown()) || input.mouse.right.clicked();
    if (!back) return false;
    if (fromBelow) slideY = static_cast<float>(height);
    input.keys.used |= input.keys.held & kCancelKeys;
    earlySound(2);
    answered(0);
    return true;
}

// 0x49aded on: the cursor's keys.
void Dialog::cursorKeysEarly(int count) {
    Input& input = *engine_.input;
    const Keys& keys = input.keys;
    if (kind == kList) {
        const int before = cursor_;
        if (keys.isPressed(bit(Key::Up))) cursor_ = cursor_ - 1 < 0 ? count - 1 : cursor_ - 1;
        else if (keys.isPressed(bit(Key::Down))) cursor_ = cursor_ + 1 >= count ? 0 : cursor_ + 1;
        if (cursor_ == before) return;
        earlySound(3);
        lit_ = engine_.clock->counter() + kBright;
        input.hideCursor();
        return;
    }
    if (count == 0) return;
    // More than two would repeat; none of the exe's has them.
    const auto asked = [&](Key key) { return count < 3 ? keys.isPressed(bit(key)) : keys.isRepeated(bit(key)); };
    const auto jump = [&](Action action) { return reserved4234 && keys.isPressedAlone(action); };  // +0x11d5, 0x4342e0
    if (asked(Key::Left) || jump(Action::JumpBackward)) {
        earlySound(3);
        if (cursor_ == -1) cursor_ = 0;
        else cursor_ = cursor_ - 1 < 0 ? count - 1 : cursor_ - 1;
    } else if (asked(Key::Right) || jump(Action::JumpForward)) {
        earlySound(3);
        if (cursor_ == -1) cursor_ = keys.isPressedAlone(Action::JumpForward) ? 0 : count - 1;
        else cursor_ = cursor_ + 1 >= count ? 0 : cursor_ + 1;
    } else {
        return;
    }
    lit_ = engine_.clock->counter() + kBright;
    for (int i = 0; i < Pointers::kCount; ++i) input.pointers.use(i);
    input.hideCursor();
}

// One frame's input. True: the box closes at once.
bool Dialog::useInputEarly() {
    Input& input = *engine_.input;
    const Page* const page = lastPage();
    const int count = page != nullptr ? page->count : 0;
    const bool tapped = pointEarly(count);
    if (kind == kNotice || kind == kNoticeDark) return false;
    if (input.keys.isPressed(kCancelKeys) && !noCancelKey) cancelAsked = true;
    if (downCancels && input.keys.isPressed(bit(Key::Down)) && !noCancelKey) cancelAsked = true;
    if (!boxFade.moving(engine_) && decideEarly(count)) return false;
    if (cancelEarly()) return true;
    if (tapped) {
        earlySound(4);
        chooseEarly(cursor_ + 1, count);
    }
    cursorKeysEarly(count);
    return false;
}

// Slot 10, 0x49a360.
void Dialog::mainEarly() {
    Input& input = *engine_.input;
    leaving = fadingOut = false;
    const int cursorMode = input.mouse.cursorMode;
    bool snaps = true;
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        // The mouse goes to the first button once the box has come to rest.
        if (snaps && (!input.mouse.moved || input.mouse.ignorePosition) && engine_.options->snapPointer != 0 && !places_.empty() &&
            !shadeFade.moving(engine_)) {
            const TouchAreas::Box box = places_.boxOf(0);
            if (box.width != 0.0f) {
                input.moveCursor({static_cast<float>(static_cast<int>(box.width * 0.5f + box.x)), static_cast<float>(static_cast<int>(box.height * 0.5f + box.y))});
                snaps = false;
            }
        }
        if (engine_.movie().startedWithParents()) lit_ -= 1.0;
        if (which_ == Which::Dialog3) input.freeEverything();
        // 0x8bbf44: while a menu holds the scene only the menus' own dialog listens.
        if (hasFocus() && chosenFor_ == 0.0 && (which_ == Which::Dialog || !engine_.images->framesStandStill)) {
            if (useInputEarly()) break;
            if (which_ == Which::Dialog3) input.useEverything();
        }
        if (closesAfter >= 0 && engine_.clock->counter() - openedAt >= static_cast<double>(closesAfter)) break;
        list.running = chosenFor_ != 0.0;
        if (chosenFor_ == 0.0) continue;
        // (Skipping hurries the one under the menus, 0x42eac0.)
        chosenFor_ -= engine_.clock->units() * (which_ == Which::Dialog2 && engine_.script().mayShorten() ? 2.0 : 1.0);
        if (chosenFor_ <= 0.0) break;
    }
    chosenFor_ = 0.0;
    list.running = false;
    close(cursorMode);
}

// In 0x49b3e0: how strong the light is on the button under the cursor. It blinks when that is chosen.
int Dialog::earlyLight() {
    const double now = engine_.clock->counter();
    if (!hasFocus()) lit_ = now - kDark;
    if (fadingOut && staysAnswered) return 0;
    if (chosenFor_ != 0.0) return static_cast<int>(static_cast<float>(static_cast<int>(chosenFor_) & 4) * 0.25f * 127.0f + 128.0f);
    if (now < lit_) return 0xff;
    return static_cast<int>(static_cast<float>(std::cos((now - lit_) * kPi / 30.0)) * 127.0f + 128.0f);
}

}  // namespace nyan::luca
