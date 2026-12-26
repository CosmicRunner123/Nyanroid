#include "nyan/luca/tasks/edit_box.hpp"

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/app.hpp"

namespace nyan::luca {

EditBox::EditBox(Engine& engine) : FiberTask(*engine.tasks), field(engine.host ? engine.host->textField() : nullptr), engine_(engine) {}

// Slot 7, CARTAGRA.exe 0x1400b1190.
void EditBox::startWithMode(int mode) {
    start();
    changed_ = false;
    from_ = engine_.motion.time + static_cast<double>(mode);
    engine_.input->ignoredDevice = 0;
}

// Slot 26, CARTAGRA.exe 0x1400b2a80.
void EditBox::resetFields() {
    if (fieldOpen_ && field) field->close();
    fieldOpen_ = active_ = false;
    state_ = State::Idle;
    engine_.app().extraShade().put(0);
    engine_.input->ignoredDevice = -1;
}

// CARTAGRA.exe 0x140378d20.
void EditBox::setText(const std::string& text) {
    if (state_ != State::Idle) return;
    text_ = text;
    enabled_ = true;
}

bool EditBox::clear() {
    if (state_ != State::Idle) return false;
    text_.clear();
    enabled_ = false;
    keyCode = 0;
    return true;
}

bool EditBox::takeChanged() {
    const bool changed = changed_;
    changed_ = false;
    return changed;
}

// CARTAGRA.exe 0x1400b2f10: the first pointer, in whole pixels; box and pointer both move with the task that runs, the pointer with
// the two faders of its drawing besides.
bool EditBox::over(const Box& box) const {
    const Point p = engine_.input->pointers[0].position;
    const float x0 = x(), y0 = y();
    // (The faders +0x9f8 and +0xa80 are the ones drawnX and drawnY stand for; nothing moves this task.)
    const float px = static_cast<float>(static_cast<int32_t>(x0 + static_cast<float>(static_cast<int32_t>(p.x))));
    const float py = static_cast<float>(static_cast<int32_t>(y0 + static_cast<float>(static_cast<int32_t>(p.y))));
    const float left = static_cast<float>(box.x) + x0, top = static_cast<float>(box.y) + y0;
    return !(px < left) && !(static_cast<float>(box.width) + left <= px) && !(py < top) && py < static_cast<float>(box.height) + top;
}

// In MAIN, 0x1400b1200: a press elsewhere, another button of the mouse, or the pad.
bool EditBox::playerLeaves() const {
    const Input& input = *engine_.input;
    const Mouse& mouse = input.mouse;
    if (input.pointers.pressed() && !over(touchArea)) return true;
    if (mouse.right.clicked() || mouse.middle.clicked() || mouse.back.clicked() || mouse.forward.clicked()) return true;
    if (input.keys.padHeld()) return true;
    // (The exe asks two libraries for the stick, each with marks of its own; here they are one.)
    return (!input.keys.stickXUsed && input.keys.stickXIn(1) != 0.0f) || (!input.keys.stickYUsed && input.keys.stickYIn(1) != 0.0f);
}

// In MAIN: does the player want it open?
bool EditBox::asked() const {
    const Input& input = *engine_.input;
    if (openNow_) return true;
    if (input.pointers.pressed() && !input.mouse.right.down() && over(touchArea)) return true;
    // (The exe asks Windows whether the key is held; the engine only knows of the press.)
    return !input.pointers.down() && keyCode != 0 && input.keys.codePressed(keyCode);
}

void EditBox::begin() {
    takesInput = true;
    engine_.tasks->findActive();
    state_ = State::Opening;
    active_ = false;
    Fader<int>& shade = engine_.app().extraShade();
    shade.put(kShade);
    shade.rise(kShadeFrames);
}

// In MAIN: the box is left. Comes back when nothing is held any more.
void EditBox::finish() {
    Input& input = *engine_.input;
    if (fieldOpen_) field->close();
    fieldOpen_ = active_ = false;
    takesInput = false;
    engine_.tasks->findActive();
    state_ = State::Idle;
    changed_ = true;
    engine_.app().extraShade().fall(kShadeFrames);
    const auto quiet = [&] {
        const Mouse& mouse = input.mouse;
        return !input.pointers.down() && (input.keys.held & ~input.keys.used) == 0 && !mouse.right.down() && !mouse.middle.down() &&
               !mouse.back.down() && !mouse.forward.down();
    };
    while (!quiet()) {
        // The press that has left the box is no press for the page behind it.
        const Pointer& first = input.pointers[0];
        if (first.down || first.tap || first.flick.x != 0.0f || first.flick.y != 0.0f) input.pointers.use();
        Fiber::yield();
    }
}

// Slot 12, CARTAGRA.exe 0x1400b1200. Left out: the field's look (the font by the user's language, its size and place, the colours
// +0x11b0 and +0x11b4) and the mouse and key events the exe hands to its library so that the cursor stands where the box was
// pressed, or at the end: the platform's own field sees to both.
void EditBox::main() {
    while (engine_.motion.time - from_ < 0.0) Fiber::yield();
    Input& input = *engine_.input;
    state_ = State::Idle;
    active_ = false;
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (state_ == State::Idle) {
            input.ignoredDevice = -1;
            const bool may = field != nullptr && hasFocus() && enabled_;
            Fader<int>& shade = engine_.app().menuShade();
            shade.look(engine_.motion, engine_.motionRules);
            const bool opens = may && shade.value() == 0 && !waits && asked();
            waits = false;
            if (opens) begin();
            continue;
        }
        input.ignoredDevice = 0;
        waits = false;
        const bool done = state_ == State::Writing && !active_;
        if (done || playerLeaves() || !hasFocus()) {
            finish();
            continue;
        }
        if (!fieldOpen_) {
            field->open(text_, place, maxBytes);
            fieldOpen_ = true;
        }
        active_ = field->edit(text_);
        if (maxBytes != 0 && text_.size() >= maxBytes) {
            size_t end = maxBytes - 1;
            while (end > 0 && (static_cast<unsigned char>(text_[end]) & 0xc0) == 0x80) --end;
            text_.resize(end);
        }
        if (state_ == State::Opening) {
            state_ = State::Open;
            continue;
        }
        if (!input.pointers.down()) openNow_ = false;
        if (state_ == State::Open && active_) state_ = State::Writing;
    }
}

}  // namespace nyan::luca
