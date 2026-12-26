#include "nyan/luca/tasks/moji000.hpp"

#include <algorithm>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/moji.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kSheets = 10;
constexpr int kFirstSheet = 0x61c1;  // three pictures for each, one per language
constexpr int kLines[kSheets] = {27, 8, 7, 10, 9, 8, 9, 7, 5, 11};  // 0x140469440

constexpr float kFrames = 75.0f;     // of each of the three parts of the way
constexpr int kAbove = 123;          // how far over its line the strip stands
constexpr double kStands = 180.0;    // frames: the last line stands, then goes

int sheetPicture(int sheet) { return kFirstSheet + 3 * (sheet - 1); }  // 0x140469468

}  // namespace

Moji000::Moji000(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = true;  // +0xdae
}

void Moji000::listFiles(FileList& files) {
    if (sheet_ >= 1 && sheet_ <= kSheets) files.add(FileKind::Images, sheetPicture(sheet_));
}

void Moji000::startFromScript(ScriptVm& script) {
    Context& context = *script.asContext();
    Script& scenario = engine_.script();
    const int number = context.operands().i16();
    if (number == 0) {
        if (startedWithParents()) end();
        sheet_ = line_ = 0;
        return;
    }
    if (number > 0) {
        if (!scenario.hasFocus()) {
            context.repeat();
            return;
        }
        if (startedWithParents()) end();
        sheet_ = number >= 500 ? number - 500 : number;
        line_ = context.operands().i16();
        y_ = savedY_ = 0.0f;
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

void Moji000::writeState(Bytes& out) {
    moji::putShort(out, sheet_);
    moji::putShort(out, line_);
    moji::putShort(out, static_cast<int>(y_));
}

void Moji000::readState(ByteReader& in) {
    sheet_ = moji::savedShort(in);
    line_ = moji::savedShort(in);
    savedY_ = static_cast<float>(moji::savedShort(in));
}

bool Moji000::rebuild() {
    const bool wasClosed = moji::reopen(engine_, *this, sheet_ >= 1);
    if (sheet_ < 1) return false;
    rebuilt_ = true;
    fromSave_ = engine_.script().fromSave;
    return wasClosed;
}

void Moji000::onStateRestored() {
    rebuild();
    rebuilt_ = false;
}

void Moji000::onBackToTitle() {
    end();
    sheet_ = line_ = 0;
}

bool Moji000::shortened() {
    Script& script = engine_.script();
    return script.hasFocus() && script.mayShorten();
}

void Moji000::put(float y) {
    y_ = y;
    image_->setPlaceMixed(0, y_);
}

void Moji000::step(float& t) {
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

void Moji000::main() {
    if (sheet_ < 1 || sheet_ > kSheets) fail("Luca System: a sheet of lettering that isn't there");  // the exe reads past its table
    const int scale = tasks().screenWidth() / 640;  // 0x140f5b2b8
    shownLine_ = line_;
    image_ = moji::openPicture(list_, sheetPicture(sheet_));
    y_ = static_cast<float>(scale * 196 - kAbove);
    if (rebuilt_ && fromSave_ && savedY_ != 0.0f) y_ = savedY_;
    put(y_);
    if (!engine_.script().mayShorten() && !rebuilt_) moji::setAlpha(*image_, 0);
    image_->show(0);
    moji::waitForScript(engine_, fromSave_);
    if (shownLine_ >= kLines[sheet_ - 1] - 1) {
        lastLine();
    } else {
        passingLine();
    }
}

void Moji000::lastLine() {
    const int scale = tasks().screenWidth() / 640;
    Script& script = engine_.script();
    moji::setAlpha(*image_, 255);
    put(static_cast<float>(scale * 230 - kAbove));
    float t = 0.0f;
    do {
        if (rebuilt_ || shortened()) break;
        if (t <= kFrames) moji::setAlpha(*image_, static_cast<int>(t * 255.0f / kFrames));
        t = static_cast<float>(static_cast<double>(t) + engine_.clock->units());
        Fiber::yield();
    } while (t <= kFrames);
    moji::setAlpha(*image_, 255);
    moji::endSkipping(engine_);
    if (script.mayShorten()) Fiber::yield();

    // Every round but the first takes two frames, in the exe too. (Its 300 frames for the sheets 508 and 509 can't come up: there
    // are no such sheets.)
    const auto stand = [&](auto&& frame) {
        const double since = engine_.clock->counter();
        for (bool begun = false; !(kStands < engine_.clock->counter() - since); begun = true) {
            if (begun) Fiber::yield();
            if (shortened()) return;
            frame(engine_.clock->counter() - since);
            Fiber::yield();
        }
    };
    stand([](double) {});

    // INIT for the scene's second picture and a DRAW of 180 frames, which the script's records don't hear of.
    Image::Asked& asked = engine_.screen().picture(0, 1).asked;
    asked.toneAsked = false;
    const uint8_t stop = asked.stop;
    if (engine_.screen().picture(0, 1).drawWaits()) engine_.screen().picture(0, 1).clearAsked();
    asked.stop = stop;
    asked.init = true;
    asked.x[0] = asked.y[0] = kUnset;
    engine_.screen().startDraw(180, -1, -1, -1, -1, false);

    stand([](double) {});
    stand([&](double passed) {
        if (passed <= kStands) moji::setAlpha(*image_, std::min(255 - static_cast<int>(passed * 255.0 / kStands), 255));
    });
    moji::setAlpha(*image_, 0);
}

void Moji000::passingLine() {
    Script& script = engine_.script();
    const int scale = tasks().screenWidth() / 640;
    const float size = static_cast<float>(scale), above = static_cast<float>(kAbove);
    const auto wayTo = [&](float t, float way, float from) { return (t * way / kFrames + from) * size - above; };

    // It appears.
    float t = 0.0f;
    y_ = static_cast<float>(scale * 196 - kAbove);
    do {
        if ((rebuilt_ && !fromSave_) || shortened()) break;
        if (t <= kFrames) {
            moji::setAlpha(*image_, static_cast<int>(t * 255.0f / kFrames));
            put(wayTo(t, 23.0f, 196.0f));
        }
        step(t);
    } while (t <= kFrames);
    put(static_cast<float>(scale * 219 - kAbove));
    moji::endSkipping(engine_);
    if ((!rebuilt_ || !fromSave_ || y_ <= savedY_) && script.mayShorten()) Fiber::yield();

    // It is there, and rises on.
    moji::setAlpha(*image_, 255);
    put(static_cast<float>(scale * 219 - kAbove));
    t = 1.0f;
    do {
        if (shortened()) break;
        put(wayTo(t, 24.0f, 219.0f));
        step(t);
    } while (t <= kFrames);

    // It goes.
    y_ = static_cast<float>(scale * 243 - kAbove);
    t = 1.0f;
    do {
        if (shortened()) return;
        if (t <= kFrames) {
            moji::setAlpha(*image_, std::min(255 - static_cast<int>(t * 255.0f / kFrames), 255));
            put(wayTo(t, 23.0f, 243.0f));
        }
        step(t);
    } while (t <= kFrames);
}

void Moji000::draw(DrawStep step) {
    if (step != DrawStep::Scene) return;
    if (image_) {
        // English has two rows for each line.
        const bool english = engine_.language == Language::English;
        const int row = english ? 80 : 40;
        const int scale = tasks().screenWidth() / 640;
        image_->setSource(0.0f, static_cast<float>(shownLine_ * row), static_cast<float>(scale * 640), static_cast<float>(row));
        image_->setPlace2(0, english ? -20 : 0);
    }
    list_.draw();
}

}  // namespace nyan::luca
