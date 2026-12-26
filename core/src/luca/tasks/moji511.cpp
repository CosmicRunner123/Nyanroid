#include "nyan/luca/tasks/moji511.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {
constexpr int kSheet = 0x61df;
constexpr int kStripHeight = 57;
constexpr int kAbove = 117;
}  // namespace

Moji511::Moji511(Engine& engine) : MojiRise(engine, {kAbove, 92.0f, 92.0f}) { rule(TaskRule::OldPictureMoves) = true; }

void Moji511::listFiles(FileList& files) { files.add(FileKind::Images, kSheet); }

void Moji511::readStrip(ScriptVm& script) { strip_ = script.asContext()->operands().i16(); }

void Moji511::placeStrip() {
    image_->setSource(0.0f, static_cast<float>(shown_ * kStripHeight), static_cast<float>(scale_ * 640),
                      static_cast<float>(kStripHeight));
}

void Moji511::main() {
    scale_ = width / 640;
    shown_ = strip_;
    image_ = moji::openPicture(list_, kSheet);
    image_->setPlace(0, 0);
    placeStrip();
    hideAtFirst();
    moji::waitForScript(engine_, fromSave_);
    if (shown_ > 8) {
        standStill();
    } else {
        rise(scale_);
    }
}

void Moji511::standStill() {
    placeStrip();
    moji::setAlpha(*image_, 255);
    image_->setPlaceMixed(0, static_cast<float>(scale_ * 230 - kAbove));
    appear(75.0f);
    for (moji::Wait wait(engine_, number_ == 508 || number_ == 509 ? 300.0 : 180.0); wait.goesOn();) {
    }
    // The scene's second picture goes while the letters still stand.
    Screen& screen = engine_.screen();
    screen.initPicture(0, 1);
    screen.startDraw(180, 0, -1, -1, -1, false);
    for (moji::Wait wait(engine_, 300.0); wait.goesOn();) {
    }
    for (moji::Wait wait(engine_, 300.0); wait.goesOn();) {
        const double t = wait.elapsed();
        if (t <= 180.0) moji::setAlpha(*image_, std::min(255 - static_cast<int>(t * 255.0 / 180.0), 255));
    }
    moji::setAlpha(*image_, 0);
}

void Moji511::writeState(Bytes& out) {
    moji::putShort(out, number_);
    moji::putShort(out, strip_);
    moji::putShort(out, static_cast<int>(y_));
}

void Moji511::readState(ByteReader& in) {
    number_ = moji::savedShort(in);
    strip_ = moji::savedShort(in);
    savedY_ = static_cast<float>(moji::savedShort(in));
}

bool Moji511::rebuild() {
    showAgain();
    return false;
}

}  // namespace nyan::luca
