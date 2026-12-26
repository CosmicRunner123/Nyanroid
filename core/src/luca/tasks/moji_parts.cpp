#include "nyan/luca/tasks/moji_parts.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace moji {

void takeGoOn(Engine& engine) {
    Script& script = engine.script();
    if (!script.hasFocus()) return;
    const Input& input = *engine.input;
    if (input.keys.isPressed(Action::GoOn) || input.pointers.tapped(0)) script.marks.emptyTexts = 1;
    if (input.keys.isPressed(Action::NextWholeMessage)) script.setRunMode(RunMarks::kNextWhole);
}

void endSkipping(Engine& engine) {
    Script& script = engine.script();
    script.setRunMode(RunMarks::kNone);
    script.marks.finishText = 0;
    script.marks.emptyTexts = 0;
}

bool menuOpen(Engine& engine) {
    return engine.saveLoad().startedWithParents() || engine.saveDataMan().startedWithParents() ||
           engine.systemMenu().startedWithParents();
}

void waitForScript(Engine& engine, const bool& anyway) {
    Script& script = engine.script();
    while (!((script.hasFocus() || anyway) && script.jumpState == 0)) Fiber::yield();
}

PicturePointer<Image> openPicture(ImageList& list, int id) {
    Image* image = list.open(id);
    if (!image) fail("Luca System: a picture of the lettering is missing");  // the exe would crash
    return list.track(*image);
}

void setAlpha(Image& image, int alpha) { image.setColor(alpha, 255, 255, 255); }

void putShort(Bytes& out, int value) {
    out.push_back(static_cast<uint8_t>(value));
    out.push_back(static_cast<uint8_t>(value >> 8));
}

int savedShort(ByteReader& in) { return in.remaining() < 2 ? 0 : static_cast<int16_t>(in.u16()); }

bool reopen(Engine& engine, Task& task, bool wanted) {
    const bool wasOpen = task.startedWithParents();
    if (wasOpen) task.end();
    if (!wanted) {
        if (task.startedWithParents()) task.end();
        return false;
    }
    if (!wasOpen && engine.script().jumpState == 0) {
        task.visible = false;
        task.leaveWithPicture = 1;
    }
    task.start();
    return !wasOpen;
}

Wait::Wait(Engine& engine, double frames) : engine_(engine), frames_(frames), since_(engine.clock->counter()) {}

double Wait::elapsed() const { return engine_.clock->counter() - since_; }

bool Wait::goesOn() {
    if (frames_ < elapsed() || engine_.script().mayShorten()) return false;
    if (begun_) Fiber::yield();
    begun_ = true;
    return true;
}

}  // namespace moji

MojiRise::MojiRise(Engine& engine, const Course& course)
    : Task(*engine.tasks), engine_(engine), list_(engine), course_(course) {}

void MojiRise::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

// First operand: above 0 = show it, 0 = away with it, below 0 = the script waits until it has gone.
void MojiRise::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    Script& scenario = engine_.script();
    const int number = context.operands().i16();
    if (number == 0) {
        if (startedWithParents()) end();
        number_ = strip_ = 0;
        return;
    }
    if (number > 0) {
        if (!scenario.hasFocus()) {
            context.repeat();
            return;
        }
        if (startedWithParents()) end();
        number_ = number;
        readStrip(script);
        if (scenario.jumping()) return;
        rebuilt_ = fromSave_ = false;
        start();
        return;
    }
    if (scenario.jumping() || !startedWithParents()) return;
    context.repeat();
    moji::takeGoOn(engine_);
    scenario.waiting = 1;
}

bool MojiRise::showAgain() {
    const bool wasClosed = moji::reopen(engine_, *this, number_ >= 1);
    if (number_ < 1) return false;
    rebuilt_ = true;
    fromSave_ = engine_.script().fromSave;
    return wasClosed;
}

void MojiRise::onStateRestored() {
    rebuild();
    rebuilt_ = false;
}

void MojiRise::onBackToTitle() {
    end();
    number_ = strip_ = 0;
}

void MojiRise::hideAtFirst() {
    if (!engine_.script().mayShorten() && !rebuilt_) moji::setAlpha(*image_, 0);
    image_->show(0);
}

void MojiRise::step(float& t) {
    const auto later = [&] { t = static_cast<float>(static_cast<double>(t) + engine_.clock->units()); };
    if (!rebuilt_ || !fromSave_) {
        if (!moji::menuOpen(engine_)) {
            later();
            Fiber::yield();
            return;
        }
    } else if (y_ < savedY_) {
        later();
        return;
    }
    rebuilt_ = fromSave_ = false;
    Fiber::yield();
}

bool MojiRise::rise(int scale) {
    Script& script = engine_.script();
    const float size = static_cast<float>(scale), above = static_cast<float>(course_.above), frames = course_.frames;
    const auto put = [&](float y) {
        y_ = y;
        image_->setPlaceMixed(0, y_);
    };
    const auto wayTo = [&](float t, float way, float from) { return (t * way / frames + from) * size - above; };

    // It appears.
    float t = 0.0f;
    y_ = static_cast<float>(scale * 196 - course_.above);
    do {
        if (script.mayShorten() || (rebuilt_ && !fromSave_)) break;
        if (t <= frames) {
            moji::setAlpha(*image_, static_cast<int>(t * 255.0f / frames));
            put(wayTo(t, 23.0f, 196.0f));
        }
        step(t);
    } while (t <= frames);
    put(static_cast<float>(scale * 219 - course_.above));
    moji::endSkipping(engine_);
    if ((!rebuilt_ || !fromSave_ || y_ <= savedY_) && script.mayShorten()) Fiber::yield();

    // It is there, and rises on.
    y_ = static_cast<float>(scale * 219 - course_.above);
    placeStrip();
    moji::setAlpha(*image_, 255);
    image_->setPlaceMixed(0, y_);
    t = 1.0f;
    do {
        if (script.mayShorten()) break;
        put(wayTo(t, 24.0f, 219.0f));
        step(t);
    } while (t <= frames);

    // It goes.
    y_ = static_cast<float>(scale * 243 - course_.above);
    t = 1.0f;
    do {
        if (script.mayShorten()) return false;
        if (t <= frames) {
            moji::setAlpha(*image_, std::min(255 - static_cast<int>(t * 255.0f / frames), 255));
            put(wayTo(t, 23.0f, 243.0f));
        }
        step(t);
    } while (t <= course_.lastFrames);
    return true;
}

void MojiRise::appear(float frames) {
    Script& script = engine_.script();
    float t = 0.0f;
    do {
        if (script.mayShorten() || rebuilt_) break;
        if (t <= frames) moji::setAlpha(*image_, static_cast<int>(t * 255.0f / frames));
        t = static_cast<float>(static_cast<double>(t) + engine_.clock->units());
        Fiber::yield();
    } while (t <= frames);
    moji::setAlpha(*image_, 255);
    moji::endSkipping(engine_);
    if (script.mayShorten()) Fiber::yield();
}

}  // namespace nyan::luca
