#include "nyan/luca/tasks/summer_effects.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// ---- a view behind everything ------------------------------------------------------------------------------------------------------

namespace {
constexpr float kPanScale = 1.5f;
constexpr int kPanHeld = 99;
}  // namespace

PanLoop::PanLoop(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = true;
}

// The operands: 2 (0 ends it, 99 comes between), the picture, from x to x, from y to y, frames, milliseconds, two more.
void PanLoop::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    OperandReader operands = context->operands();
    const int how = operands.i16();
    if (how == kPanHeld) return;
    if (engine_.script().runsQuietly()) return end();
    if (how <= 0) {  // it goes with the next picture
        if (startedWithParents()) wasVisible = false, afterWipe = 2;
        return;
    }
    end();
    picture_ = operands.i16();
    from_[0] = operands.i16();
    operands.i16();
    from_[1] = operands.i16();
    pictureLayer = 0;
    pictureGroup = static_cast<uint8_t>(engine_.screen().picture(0, 0).above);
    pictureOrder = 0x7fff;
    visible = wasVisible = false;
    leaveWithPicture = 1;
    start();
}

void PanLoop::main() {
    if (Image* const image = list_.open(picture_)) {
        image->setPlace(static_cast<float>(width - image->ownWidth) / 2 + from_[0], static_cast<float>(height - image->ownHeight) / 2 + from_[1]);
        image->setScale(kPanScale, image->ownWidth / 2, image->ownHeight / 2);
        image->show();
    }
    for (;;) Fiber::yield();
}

void PanLoop::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

// ---- lines from a picture ----------------------------------------------------------------------------------------------------------

namespace {
constexpr int kVoiceSheet = 25642, kThoughtSheets = 25642, kLoveSheet = 25648, kSheetStep = 3;
}  // namespace

SheetLines::SheetLines(Engine& engine, Kind kind) : Task(*engine.tasks), engine_(engine), kind_(kind), list_(engine) {}

void SheetLines::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    if (engine_.script().runsQuietly()) return end();
    OperandReader operands = context->operands();
    const int line = operands.i16(-1);
    const auto leave = [&] {
        for (Line& shown : lines_) shown.until = engine_.clock->now();
    };
    if (line < 0) return leave();
    if (kind_ == Kind::Voice) {
        operands.i16();
        operands.i16();
        // Three times for each line, 0, 1 and 2: before its voice, and twice behind it.
        if (operands.i16() == 0) return add(kVoiceSheet, line, 0.0f, 0.0f, -1.0);
        return leave();
    }
    const auto x = static_cast<float>(operands.i16()), y = static_cast<float>(operands.i16());
    if (kind_ == Kind::Love) return add(kLoveSheet, line, x, y, operands.i16());
    operands.text();
    const int time = operands.i16();
    operands.i16();
    add(kThoughtSheets + (std::clamp<int>(operands.i16(), 1, 4) - 1) * kSheetStep, line, x, y, time);
}

void SheetLines::add(int sheet, int line, float x, float y, double ms) {
    Image* const image = list_.open(sheet);
    if (!image) return;
    image->show();
    lines_.push_back({list_.track(*image), ms < 0.0 ? -1.0 : engine_.clock->now() + ms});
    const int w = image->ownWidth;
    image->setPart((static_cast<float>(width) - w) / 2 + x, static_cast<float>(height - kLineHeight) / 2 + y, 0.0f, static_cast<float>(line * kLineHeight), w, kLineHeight);
    if (state() != State::Started) start();
}

void SheetLines::main() {
    while (!lines_.empty()) {
        const double now = engine_.clock->now();
        std::erase_if(lines_, [&](Line& line) {
            Image* const image = line.picture.get();
            if (!image) return true;
            if (line.until < 0.0 || now < line.until) return false;
            list_.remove(*image);
            return true;
        });
        Fiber::yield();
    }
}

void SheetLines::draw(DrawStep step) {
    if (step == DrawStep::MessageUnder) list_.draw();
}

}  // namespace nyan::luca
