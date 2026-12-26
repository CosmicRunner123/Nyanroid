#include "nyan/luca/tasks/moji513.hpp"

#include <algorithm>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kSheet = 0x61b8;
constexpr int kAbove = 123;
}  // namespace

// The scale is worked out from the screen's width once (0x14001e060): 1280 / 640.
Moji513::Moji513(Engine& engine) : MojiRise(engine, {kAbove, 90.0f, 105.0f}), scale_(1280 / 640) {}

void Moji513::listFiles(FileList& files) { files.add(FileKind::Images, kSheet); }

void Moji513::main() {
    Script& script = engine_.script();
    shown_ = number_ - 1;
    image_ = moji::openPicture(list_, kSheet);
    image_->setPlace(0, scale_ * 196 - kAbove);
    hideAtFirst();
    moji::waitForScript(engine_, fromSave_);
    if (shown_ > 6) {
        standStill();
        return;
    }
    rise(scale_);
    float t = 0.0f;
    do {
        if (script.mayShorten()) return;
        t = static_cast<float>(static_cast<double>(t) + engine_.clock->units());
        Fiber::yield();
    } while (t <= 15.0f);
}

void Moji513::standStill() {
    y_ = static_cast<float>(scale_ * 230 - kAbove);
    moji::setAlpha(*image_, 255);
    image_->setPlaceMixed(0, y_);
    appear(240.0f);
    // Each round of the two takes two frames (exe).
    for (moji::Wait wait(engine_, 300.0); wait.goesOn();) Fiber::yield();
    for (moji::Wait wait(engine_, 240.0); wait.goesOn();) {
        const double t = wait.elapsed();
        if (t <= 240.0) moji::setAlpha(*image_, std::min(255 - static_cast<int>(t * 255.0 / 240.0), 255));
        Fiber::yield();
    }
    moji::setAlpha(*image_, 0);
}

void Moji513::draw(DrawStep step) {
    if (step != DrawStep::Scene || !image_) return;
    const float across = static_cast<float>(scale_ * 640);
    if (engine_.language == Language::English) {
        image_->setSource(0.0f, static_cast<float>(shown_ * 80), across, 80.0f);
        image_->setPlace2(0, -20);
    } else {
        image_->setSource(0.0f, static_cast<float>(shown_ * 40), across, 40.0f);
        image_->setPlace2(0, 0);
    }
    list_.draw();
}

void Moji513::writeState(Bytes& out) {
    moji::putShort(out, number_);
    moji::putShort(out, static_cast<int>(y_));
}

void Moji513::readState(ByteReader& in) {
    number_ = moji::savedShort(in);
    savedY_ = static_cast<float>(moji::savedShort(in));
}

bool Moji513::rebuild() { return showAgain(); }

}  // namespace nyan::luca
