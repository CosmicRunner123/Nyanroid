#include "nyan/luca/tasks/moji424.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kSheet = 0x61e2;
}

Moji424::Moji424(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = true;
}

void Moji424::listFiles(FileList& files) { files.add(FileKind::Images, kSheet); }

void Moji424::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    Script& scenario = engine_.script();
    leaving_ = 0;
    const int line = context.operands().i16();
    const int ms = context.operands().i16();
    if (line == 0) {
        leaving_ = line_;
        line_ = -1;
        if (!scenario.jumping()) afterWipe = 1;
        return;
    }
    if (line > 0) {
        if (!scenario.hasFocus()) {
            context.repeat();
            return;
        }
        Screen& screen = engine_.screen();
        if (startedWithParents()) {
            screen.forgetOldPicture();
            screen.keepOldPicture(true, false);
            end();
        } else if (!scenario.jumping() && screen.transition.oldSide == Screen::kNone) {
            screen.keepOldPicture(true, false);
        }
        line_ = line;
        if (scenario.jumping()) return;
        rebuilt_ = false;
        start();
        return;
    }
    if (scenario.jumping() || !startedWithParents()) return;
    if (static_cast<double>(ms) <= engine_.clock->now() - since_) return;
    moji::takeGoOn(engine_);
    if (!scenario.mayShorten()) context.repeat();
}

void Moji424::main() {
    image_ = moji::openPicture(list_, kSheet);
    image_->setPlace(0, 340);
    Screen& screen = engine_.screen();
    if (!rebuilt_) screen.startDraw(90, 0, -1, -1, -1, false);
    since_ = engine_.clock->now();
    image_->show(0);
    while (screen.busy()) Fiber::yield();
    moji::endSkipping(engine_);
    for (;;) Fiber::yield();
}

void Moji424::draw(DrawStep step) {
    if (step != DrawStep::Scene || !image_) return;
    const int line = line_ == -1 ? leaving_ : line_;
    const float across = static_cast<float>(width / 640 * 640);
    if (engine_.language == Language::English) {
        image_->setSource(0.0f, static_cast<float>(line * 80 - 80), across, 80.0f);
        image_->setPlace2(0, -20);
    } else {
        image_->setSource(0.0f, static_cast<float>(line * 40 - 40), across, 40.0f);
        image_->setPlace2(0, 0);
    }
    list_.draw();
}

void Moji424::writeState(Bytes& out) { moji::putShort(out, line_); }

void Moji424::readState(ByteReader& in) { line_ = moji::savedShort(in); }

bool Moji424::rebuild() {
    const bool wasClosed = moji::reopen(engine_, *this, line_ >= 1);
    if (line_ >= 1) rebuilt_ = true;
    return wasClosed;
}

void Moji424::onStateRestored() { rebuild(); }

void Moji424::onBackToTitle() {
    end();
    line_ = -1;
}

}  // namespace nyan::luca
