#include "nyan/luca/tasks/white_flash.hpp"

#include <algorithm>
#include <limits>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// (Not in the port: +0xe08, which END and rebuild() set to 0 and nobody reads.)
WhiteFlash::WhiteFlash(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) { white_.skips = true; }

WhiteFlash::~WhiteFlash() = default;

void WhiteFlash::changeRecords() {
    Script& script = engine_.script();
    const auto place = [](int v) {
        return v == kNumberUnset ? std::numeric_limits<float>::quiet_NaN() : static_cast<float>(v);
    };
    script.commands().initPictures(script.context(), group_, index_);
    script.commands().loadPicture(script.context(), group_, index_, picture_, 0, 0, place(x_), place(y_), 0, false);
}

void WhiteFlash::drawScene() {
    Script& script = engine_.script();
    script.commands().draw(script.context(), 0, 0, -1, -1, -1, -1, false);
}

// Kanon.exe 0x140367760.
void WhiteFlash::startFromScript(ScriptVm& vm) {
    Script& script = engine_.script();
    if (engine_.motion.replay > 0 || engine_.motion.quiet) {
        // Nobody sees it: the scene gets the picture. The operands are not read (exe): what counts here is what the flash was
        // told the last time.
        if (script.marks.runMode == RunMarks::kNextWhole) script.noteRunModeOver();
        script.marks.runMode = RunMarks::kNone;
        if (hasPicture() && intoScene_ != 0) {
            changeRecords();
            drawScene();
        }
        return;
    }

    OperandReader& operands = vm.operands();
    times_ = operands.s8();
    kind_ = operands.s8();
    framesUp_ = operands.i16();
    framesDown_ = operands.i16();
    const int atOnce = operands.i16();
    group_ = operands.i16(kNoGroup);
    if (hasPicture()) {
        index_ = operands.i16();
        picture_ = operands.i16();
        intoScene_ = operands.i16();
        x_ = operands.i16();
        y_ = operands.i16();
        sceneShinesFirst_ = operands.s8() != 0;
        if (!sceneShinesFirst_) script.context().notAtEnd = false;
    }
    if (atOnce == 0) {
        engine_.screen().whenPictureOpens([this] { start(); });
        return;
    }
    // The records change now, the picture on the screen when it is white.
    script.context().recordsOnly = true;
    changeRecords();
    script.context().recordsOnly = false;
    Task::start();
    rule(TaskRule::StillMoves) = true;
    vm.running = false;
}

// Kanon.exe 0x140367a80. (It does not name the task's files: there are none but the picture.)
void WhiteFlash::scriptCommand(ScriptVm& vm) {
    OperandReader& operands = vm.operands();
    operands.s8();
    operands.s8();
    for (int i = 0; i < 3; ++i) operands.i16();
    if (operands.i16(kNoGroup) == kNoGroup) return;
    operands.i16();
    const int picture = operands.i16();
    if (picture != 0) engine_.loader->queue(FileKind::Images, picture);
}

// Kanon.exe 0x140368a70.
bool WhiteFlash::rebuild() {
    if (startedWithParents()) {
        engine_.screen().forgetOldPicture();
        engine_.screen().keepOldPicture(true, false);
    }
    end();
    return false;
}

// Kanon.exe 0x140368a40.
void WhiteFlash::resetFields() {
    if (!sceneShinesFirst_) engine_.script().context().notAtEnd = true;
}

void WhiteFlash::openPicture(Image& image, int picture) {
    while (!image.open(picture)) Fiber::yield();
}

void WhiteFlash::waitForFade() {
    for (;;) {
        white_.look(engine_.motion, engine_.motionRules);
        if (!white_.busy() || engine_.script().mayShorten()) return;
        Fiber::yield();
    }
}

// Kanon.exe 0x140367de0.
void WhiteFlash::main() {
    if (hasPicture() && (kind_ != kCovering || sceneShinesFirst_)) {
        first_ = &list_.add();
        second_ = &list_.add();
        if (sceneShinesFirst_) {
            openPicture(*first_, engine_.screen().coveringPicture());
            openPicture(*second_, picture_);
        } else {
            openPicture(*first_, picture_);
        }
        first_->setPlace(x_, y_);  // (the second one stays at 0, 0)
    }
    rule(TaskRule::StillMoves) = true;
    white_.put(kind_ == kCovering ? 255 : kind_ == kAddedMore ? 128 : 96);
    for (int i = 0; i < times_; ++i) {
        if (sceneShinesFirst_) {
            flashTwice();
        } else {
            flash();
        }
    }
}

void WhiteFlash::flash() {
    const bool withPicture = hasPicture() && kind_ != kCovering;
    white_.rise(framesUp_);
    if (withPicture) first_->show(framesUp_);
    waitForFade();
    if (hasPicture() && intoScene_ != 0) {
        changeRecords();
        drawScene();
    }
    white_.fall(framesDown_);
    if (withPicture) first_->fadeOut(framesDown_);
    waitForFade();
}

void WhiteFlash::flashTwice() {
    white_.rise(framesUp_);
    if (hasPicture()) first_->show();
    waitForFade();
    if (hasPicture()) {
        second_->show();
        if (intoScene_ != 0) changeRecords();
    }
    white_.fall(framesDown_);
    if (hasPicture()) first_->fadeOut(0);
    waitForFade();
    if (hasPicture()) {
        if (intoScene_ != 0) drawScene();
        second_->fadeOut(0);
    }
}

// Kanon.exe 0x140368970.
void WhiteFlash::draw(DrawStep step) {
    // Over the scene; in the scene's first group it lies under the script's pictures.
    if (step == DrawStep::Behind ? group_ == 0 : step == DrawStep::Scene && group_ != 0 && hasPicture()) {
        list_.draw();
        return;
    }
    if (step != DrawStep::SceneOver) return;
    white_.look(engine_.motion, engine_.motionRules);
    if (white_.value() == 0) return;
    const uint32_t alpha = static_cast<uint32_t>(std::min(white_.value(), 255)) << 24;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), alpha | 0xffffff,
                                   kind_ == kCovering ? kModeNormal : kModeAdd);
}

}  // namespace nyan::luca
