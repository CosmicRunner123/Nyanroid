// Effects of Little Busters! English Edition that stay with the scene: tasks/litbus_layers.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_layers.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr uint32_t kWhite = 0xffffff;
constexpr float kPi = std::numbers::pi_v<float>;

}  // namespace

// ---- cGas

namespace {
constexpr int kGasBehind = 0x656c, kGasOver = 0x6569;
constexpr int kBehindHeight = 540;
constexpr float kBehindTop = 218.0f, kBehindTopLow = 339.0f;
}  // namespace

LitbusGas::LitbusGas(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(overAlpha_), stepsItself(behindAlpha_);
    rule(TaskRule::OldPictureMoves) = true;
    overAlpha_.skips = behindAlpha_.skips = true;
}

bool LitbusGas::hurriedOn() const { return hurried() || script().restoringOrLoaded() || script().jumpedBack; }

void LitbusGas::startFromScript(ScriptVm& script) {
    OperandReader& operands = script.asContext()->operands();
    burst_ = operands.i16();
    if (burst_ != 0) {
        if (jumping()) {
            isAsked_ = false;
            asked_ = {};
            end();
            return;
        }
        if (!startedWithParents()) start();
        hold();
        return;
    }
    isAsked_ = true;
    asked_.over = operands.s8();
    asked_.behind = operands.s8();
    asked_.behindFrom = operands.u8();
    asked_.alpha = operands.u8();
    askedFrames_ = operands.i16();
    const bool any = asked_.over != 0 || asked_.behind != 0;
    if (jumping()) {
        if (!any) end();
        return;
    }
    if (!any) return;
    overAlpha_.finishWhole();
    behindAlpha_.finishWhole();
    if (!startedWithParents()) start();
}

void LitbusGas::listFiles(FileList& list) {
    list.add(FileKind::Images, kGasBehind);
    list.add(FileKind::Images, kGasOver);
    list.add(FileKind::Effects, 0x314f9);
}

void LitbusGas::onStart() {
    now_ = before_ = {};
    over_.reset();
    behind_.reset();
}

void LitbusGas::beforeFibers() {
    // 0x5d2be0. (It asks 0xc1bad0, too, which is only ever set to 0: 0x4a8fa0, 0x4ae884.)
    if (!script().context().notAtEnd) waits();
}

// The gas flies up from the middle, and the layers that were there go.
bool LitbusGas::burst() {
    const Fader<int>::State state = static_cast<Fader<int>::State>(stateOf(behindAlpha_));
    if (state == Fader<int>::Off || (state == Fader<int>::Rising && behindAlpha_.delay != 0)) {
        behindAlpha_.put(255);
        behindAlpha_.rise(60);
    }
    // (The exe sets up a white cloud and two more strips here that it never draws.)
    if (burst_ == 1) behindY_ = static_cast<float>(engine_.height / 2);
    playSound(0x314f9);
    const bool restoring = script().restoringOrLoaded();
    if (!restoring) {
        if (burst_ == 2 && !jumping()) goOn();
        overAlpha_.fall(60);
    }
    burstSince_ = clock() - 30;
    overY_ = 0.0f;
    const auto until = [this](int frames) {
        while (clock() - burstSince_ < frames && !script().restoringOrLoaded() && !hurried() && !jumping()) Fiber::yield();
    };
    until(75);
    if (!script().restoringOrLoaded()) {
        overAlpha_.fall(75);
        behindAlpha_.fall(75);
    }
    until(150);
    if (script().rewindBegins()) return false;  // 0x5d3360: on the way back the story stays held, and what was asked stands
    if (burst_ == 1) goOn();
    now_ = asked_ = {};
    isAsked_ = false;
    return true;
}

void LitbusGas::main() {
    behind_ = list_.track(open(list_, kGasBehind));
    over_ = list_.track(open(list_, kGasOver));
    behind_->sourceHeight = static_cast<float>(behind_->canvasHeight() / 2 - 2);
    for (;; Fiber::yield()) {
        if (burst_ != 0 && burst()) break;
        if (now_.over != 0 || now_.behind != 0) continue;
        if (before_.over != 0 || before_.behind != 0) {
            if (!screenChanges()) break;
        } else if (!isAsked_) {
            break;
        }
    }
    overAlpha_.fall(0);
    behindAlpha_.fall(0);
    now_ = {};
    burst_ = 0;
}

void LitbusGas::prepareDraw() {
    const float step = static_cast<float>(frameStep());
    const float width = static_cast<float>(engine_.width), around = static_cast<float>(engine_.width * 4 / 3);
    if (burst_ > 0) {
        const int passed = static_cast<int>(clock() - burstSince_);
        int h = (180 - passed) * 6 - engine_.height;
        if (passed < 90) {
            const float away = 1.0f - std::fabs(sineOf(static_cast<float>(90 - passed) * kPi / 180.0f));
            h = kBehindHeight - static_cast<int>(away * static_cast<float>(engine_.height));
        }
        burstHeight_ = static_cast<float>(h);
        overY_ = std::min(behindY_ + burstHeight_ - static_cast<float>(engine_.height), 0.0f);
    }
    if (now_.behind != 0) {
        behindLow_ += 0.25f;
        if (behindLow_ > width) behindLow_ -= width;
        behindHigh_ -= 0.25f;
        if (behindHigh_ < 0.0f) behindHigh_ += width;
        const float top = now_.behind == 3 ? kBehindTopLow : kBehindTop;
        behindY_ = hurriedOn() ? top : std::max(behindY_ - step, top);
    }
    overLeft_ += step / 3.0f;
    if (overLeft_ > around) overLeft_ -= around;
    overRight_ -= step / 3.0f;
    if (overRight_ < 0.0f) overRight_ += around;
    if (overY_ > 0.0f) overY_ = hurriedOn() ? 0.0f : std::max(overY_ - step * 10.0f / 3.0f, 0.0f);
}

void LitbusGas::draw(DrawStep step) { drawLayers(step, now_); }
void LitbusGas::drawForCapture(DrawStep step) { drawLayers(step, before_); }

void LitbusGas::drawBehind(float x, bool lower, int alpha) {
    behind_->sourceY = lower ? static_cast<float>(behind_->canvasHeight() / 2 + 1) : 1.0f;
    behind_->setPlace(x, behindY_);
    behind_->setSize(engine_.width, kBehindHeight);
    behind_->drawPlain(alpha);
}

void LitbusGas::drawOver(bool second) {
    const float half = static_cast<float>(engine_.height / 2);
    float y = overY_;
    if (y > 0.0f) {
        const float height = static_cast<float>(engine_.height);
        y = (1.0f - std::fabs(sineOf((height - y) * kPi / (height * 2.0f)))) * height;
    }
    if (now_.over == 2) second ? over_->setColor(255, 0x78, 0xbf, 0x7a) : over_->setColor(255, 0x26, 0x98, 0x29);  // 0x5d3c8c, 0x5d3d3e: red is the lowest byte
    else over_->setColor(255, 255, 255, 255);
    over_->setSource(0.0f, second ? half + 1.0f : 1.0f, static_cast<float>(over_->canvasWidth()), half - 1.0f);
    over_->setSize(over_->canvasWidth() * 2, engine_.height - 1);
    over_->setPlace(second ? -overRight_ : -overLeft_, y + 1.0f);
    over_->drawPlain(valueOf(overAlpha_));
}

void LitbusGas::drawLayers(DrawStep step, const Layers& layers) {
    if (!over_ || !behind_) return;
    if (step == DrawStep::Behind) {
        const int alpha = valueOf(behindAlpha_);
        if (burst_ > 0) {
            const int passed = static_cast<int>(clock() - burstSince_);
            const int strength = passed <= 75 ? 255 : (150 - passed) * 255 / 75;
            behind_->setPlace(0.0f, behindY_);
            behind_->setSize(engine_.width, static_cast<int>(burstHeight_));
            behind_->drawPlain(alpha * strength / 255);
            return;
        }
        if (layers.behind == 0 || alpha == 0) return;
        const float width = static_cast<float>(engine_.width);
        drawBehind(behindHigh_, false, alpha);
        drawBehind(behindHigh_ - width, false, alpha);
        drawBehind(behindLow_, true, alpha * 6 / 10);
        drawBehind(behindLow_ - width, true, alpha * 6 / 10);
    } else if (step == DrawStep::Scene && layers.over != 0 && valueOf(overAlpha_) != 0) {
        const Layers kept = std::exchange(now_, layers);
        drawOver(false);
        drawOver(true);
        now_ = kept;
    }
}

void LitbusGas::takeAsked() {
    if (!isAsked_) return;
    const Layers old = std::exchange(now_, asked_);
    frames_ = askedFrames_;
    if (now_.over != 0) {
        if (old.over == 0) {
            overAlpha_.put(now_.alpha);
            overAlpha_.rise(frames_);
            overY_ = frames_ != 0 ? static_cast<float>(engine_.height) : 0.0f;
        } else {
            overAlpha_.glide(now_.alpha, frames_, 0);
        }
    }
    if (now_.behind == 3) {
        if (old.behind == 0) {
            behindAlpha_.put(now_.behindFrom);
            behindAlpha_.glide(now_.alpha, frames_, 0);
            behindY_ = static_cast<float>(engine_.height);
        } else {
            behindAlpha_.put(now_.alpha);
            behindY_ = kBehindTopLow;
        }
    } else if (now_.behind != 0) {
        behindAlpha_.put(255);
        behindAlpha_.rise(0);
    }
    if (now_.behind == 6) behindY_ = kBehindTop;
    if (now_.behind == 4 || now_.behind == 5) behindY_ = frames_ != 0 ? kBehindTopLow : kBehindTop;
    isAsked_ = false;
}

void LitbusGas::onPictureShown() {
    before_ = now_;
    takeAsked();
}

void LitbusGas::onEnd() {
    burst_ = 0;
    now_ = {};
    over_.reset();
    behind_.reset();
    overY_ = behindY_ = 0.0f;
    overAlpha_.fall(0);
    behindAlpha_.fall(0);
}

void LitbusGas::writeState(Bytes& out) {
    // 0x5d30cd: while it flies up there is nothing any more.
    const Layers kept = isAsked_ || jumping() ? asked_ : burst_ != 0 ? Layers{} : now_;
    for (const int value : {kept.over, kept.behind, kept.behindFrom, kept.alpha}) out.push_back(static_cast<uint8_t>(value));
}

void LitbusGas::readState(ByteReader& in) {
    isAsked_ = true;
    // A state that was kept without the tasks' part has nothing here: 0.
    for (int* const value : {&asked_.over, &asked_.behind, &asked_.behindFrom, &asked_.alpha}) *value = in.remaining() > 0 ? in.u8() : 0;
    askedFrames_ = 0;
}

// The exe has two steps here: whether it differs, and then this.
bool LitbusGas::rebuild() {
    if (asked_.over == 0 && asked_.behind == 0 && burst_ == 0) {
        end();
        return false;
    }
    askedFrames_ = 0;
    if (burst_ != 0) {
        burst_ = 0;
        now_ = {};
        takeAsked();
    } else if (!startedWithParents()) {
        start();
    }
    if (!(now_ == asked_)) takeAsked();
    return false;
}

// ---- cAnime

LitbusAnime::LitbusAnime(Engine& engine) : LitbusEffect(engine), list_(engine) {
    white_.skips = true;
    stepsItself(white_);
}

void LitbusAnime::filesAhead(OperandReader& in, FileList& list) {
    if (in.i16() != 1) return;
    in.i16(), in.i16();
    while (!in.atEnd()) {
        const int picture = in.i16();
        if (picture == 0) break;
        list.add(FileKind::Images, picture);
        in.i16(), in.i16();
    }
}

void LitbusAnime::startFromScript(ScriptVm& script) {
    clearMarks();
    OperandReader& operands = script.asContext()->operands();
    switch (operands.i16()) {
        case 0:
            since_ = milliseconds();
            if (startedWithParents()) runs_ = true;
            break;
        case 1: {
            if (jumping()) return;
            x_ = operands.i16();
            y_ = operands.i16();
            shown_.clear();
            while (!operands.atEnd()) {
                const int picture = operands.i16(), alpha = operands.i16(), ms = operands.i16();
                if (picture == 0) break;
                shown_.push_back({picture, alpha, ms});
            }
            if (askForFiles(script)) start();
            break;
        }
        case 2:
            zoom_ = static_cast<float>(operands.i16()) / 100.0f;
            zoomX_ = operands.i16();
            zoomY_ = operands.i16();
            zoomFrames_ = operands.i16();
            zoomEasing_ = operands.i16();
            break;
        case 3: angle_ = static_cast<float>(operands.i16()) / 10.0f; break;
        case 4: {
            flashes_.clear();
            while (!operands.atEnd()) {
                const int alpha = operands.u8(), ms = operands.i16();
                flashes_.push_back({alpha, framesOf(ms)});
            }
            white_.put(0);
            white_.rise(0);
            const Flash first = flashes_.empty() ? Flash{} : flashes_.front();
            flashAlpha_ = first.alpha;
            flashFrames_ = first.frames;
            nextFlash_ = 1;
            break;
        }
        case -1:
            if (startedWithParents()) script.repeat();
            break;
        default: break;
    }
}

void LitbusAnime::listFiles(FileList& list) {
    for (const Shown& each : shown_) list.add(FileKind::Images, each.picture);
}

void LitbusAnime::onStart() {
    zoom_ = angle_ = 0.0f;
    zoomX_ = zoomY_ = zoomFrames_ = zoomEasing_ = 0;
    flashFrames_ = wait_ = 0;
    runs_ = false;
}

void LitbusAnime::showNext(const Shown& next) {
    const bool empty = image_->stateNow() == -1;
    take(*image_, next.picture);
    if (empty) showAs(*image_, 0, 0, 0);
    image_->setPlace(x_, y_);
    image_->setColor(next.alpha, 255, 255, 255);
    if (count_++ != 0) return;
    turnTo(*image_, angle_, image_->canvasWidth() / 2, image_->canvasHeight() / 2);
    if (zoom_ != 0.0f) {
        const float x = static_cast<float>(zoomX_ - x_), y = static_cast<float>(zoomY_ - y_);
        zoomAt(image_->scale, 1.0f, 1.0f, x, y);
        zoomOver(image_->scale, zoom_ * 0.9f, zoom_ * 0.9f, x, y, zoomFrames_, zoomEasing_, 0);
    }
    if (flashFrames_ != 0) white_.glide(flashAlpha_, flashFrames_, 0);
}

void LitbusAnime::main() {
    count_ = 0;
    nextShown_ = 0;
    image_ = &list_.add();
    for (;; Fiber::yield()) {
        if (!runs_ || (milliseconds() - since_ < wait_ && !cut())) continue;
        since_ = milliseconds();
        const Shown next = nextShown_ < shown_.size() ? shown_[nextShown_++] : Shown{};
        wait_ = next.ms;
        if (next.picture != 0) showNext(next);
        else if (!zooms(*image_)) break;
        if (flashFrames_ == 0 || changes(white_)) continue;
        const Flash flash = nextFlash_ < flashes_.size() ? flashes_[nextFlash_++] : Flash{};
        flashFrames_ = flash.frames;
        if (flashFrames_ != 0) white_.glide(flash.alpha, flash.frames, 0);
    }
    angle_ = 0.0f;
    runs_ = false;
}

void LitbusAnime::draw(DrawStep step) {
    if (step != DrawStep::Scene || !runs_) return;
    list_.draw();
    plate(kWhite, valueOf(white_));
}

bool LitbusAnime::rebuild() {
    end();
    return false;
}

// ---- cTokikazeSentou

namespace {

constexpr int kRunner = 0x6592, kFar = 0x6388;
constexpr int kStage = 201, kStageFar = 238, kNoPicture = 65001;
constexpr float kNearY = 280.0f;

constexpr size_t kShadows = 5;
constexpr std::array<int, kShadows> kFarAlpha{32, 96, 160, 224, 255};     // 0x7ba920
constexpr std::array<int, kShadows> kLeaveMs{1100, 1000, 900, 800, 700};  // 0x7ba940
constexpr std::array<int, kShadows> kAlpha{0, 32, 96, 160, 224};          // 0x7ba960
constexpr std::array<int, kShadows> kRunMs{1000, 800, 600, 400, 200};     // 0x7ba980

// 0x80c9a0: who runs in the distance, in one picture.
struct FarCell {
    int16_t x, y, w, h;
};
constexpr std::array<FarCell, 6> kFarCells{{{0, 0, 48, 150}, {0, 150, 66, 208}, {0, 358, 92, 296}, {112, 0, 128, 414}, {112, 414, 174, 564},
                                            {286, 0, 226, 740}}};

}  // namespace

LitbusTokikazeSentou::LitbusTokikazeSentou(Engine& engine) : LitbusEffect(engine), list_(engine) {
    stepsItself(flash_);
    flash_.skips = true;
    for (Fader<float>& each : stage) each.skips = true;
}

void LitbusTokikazeSentou::listFiles(FileList& list) {
    if (asked_ == 20) list.add(FileKind::Images, kStage);
    if (asked_ == 30) list.add(FileKind::Images, kStageFar);
    if (asked_ == 40 || asked_ == 70) list.add(FileKind::Images, kRunner);
    if (asked_ == 80) list.add(FileKind::Images, kFar);
    if (asked_ == 50) list.add(FileKind::Effects, 0x31334);
}

// The scene grows about a point in its upper half, and the next one comes out of that point.
void LitbusTokikazeSentou::comeNear(int easing, int picture) {
    Zoom& scene = engine_.screen().layer(0).scale;
    const float middle = static_cast<float>(engine_.width / 2);
    zoomOver(scene, 2.75f, 2.75f, middle, kNearY, 20, easing, 0);
    clearRecords(1, -1);
    recordPicture(0, 0, picture, 0, 0);
    drawRecords(20);
    if (picture == kStageFar) {
        const auto ready = [this] {
            const Task& screen = engine_.screen();
            return screen.phase() == Phase::Run || (screen.phase() == Phase::Open && screen.step >= 2);
        };
        while (!ready()) Fiber::yield();
    }
    zoomAt(scene, 0.5f, 0.5f, middle, kNearY);
    zoomOver(scene, 1.0f, 1.0f, middle, kNearY, 10, easing, 0);
}

// Somebody runs, and those behind him are slower and fainter.
void LitbusTokikazeSentou::shadows(int from, int to, bool leave) {
    for (size_t i = 0; i < kShadows; ++i) {
        Image& image = open(list_, kRunner);
        showAs(image, 0, 0, 0);
        image.setColor(kAlpha[i], 255, 255, 255);
        image.setPlace(from, 0);
        slideX(image, to, framesOf(kRunMs[i]));
        image.move[0].kind = 1;
        if (!leave) continue;
        image.alpha.delay = static_cast<float>(framesOf(kLeaveMs[i]));
        if (image.visible && !image.fadesOut()) image.fadeOut(12);
    }
}

void LitbusTokikazeSentou::startFromScript(ScriptVm& script) {
    OperandReader& operands = script.asContext()->operands();
    asked_ = operands.i16();
    if (jumping()) {
        followSkipping(list_);
        return;
    }
    const bool open = startedWithParents();
    if (!open && !askForFiles(script)) return;
    const auto across = [&] { return operands.i16() * engine_.width / 800; };
    switch (asked_) {
        case 10: comeNear(1, kNoPicture); break;
        case 20:
            mode_ = asked_;
            if (!open) start();
            clearRecords(1, -1);
            recordPicture(0, 0, kStage, 0, 0);
            drawRecords(20);
            storyStepsStage();
            stage[0].put(0.0f);
            stage[1].put(2.0f);
            stage[2].put(0.0f);
            stage[1].glide(0.0f, 30, 0);
            hold();
            break;
        case 30: comeNear(0, kStageFar); break;
        case 40: {
            if (open) return script.repeat();
            mode_ = asked_;
            operands.i16();
            shadows(across(), 0, false);
            start();
            hold();
            break;
        }
        case 50:
            hits_ = operands.i16();
            if (!open) start();
            break;
        case 70:
            if (open) return script.repeat();
            mode_ = asked_;
            clearRecords(1, -1);
            drawRecords(0);
            shadows(0, across(), true);
            start();
            hold();
            break;
        case 80: {
            mode_ = asked_;
            const int which = operands.i16(), x = across(), y = operands.i16() * engine_.height / 600, to = operands.i16();
            const FarCell& cell = kFarCells[static_cast<size_t>(std::clamp(which, 0, static_cast<int>(kFarCells.size()) - 1))];
            for (size_t i = 0; i < kShadows; ++i) {
                Image& image = LitbusEffect::open(list_, kFar);
                image.setSource(cell.x, cell.y, cell.w, cell.h);
                showAs(image, 0, 0, 0);
                image.setColor(kFarAlpha[i], 255, 255, 255);
                image.setPlace(static_cast<float>(x) - image.width * 0.5f, static_cast<float>(y) - image.height / 3.0f + 20.0f);
                slideX(image, to, framesOf(kRunMs[i]));
                image.move[0].kind = 1;
                image.alpha.delay = static_cast<float>(framesOf(kLeaveMs[i]));
                if (image.visible && !image.fadesOut()) image.fadeOut(12);
            }
            if (!open) start();
            hold();
            break;
        }
        default: break;
    }
}

// A fade hangs on the task that runs when it is put for the first time (0x466c30): the stage's three are put by the command, in the story's
// fiber (0x6080b5), so the story steps them (0x439840), also while the effect is still opening, and clears them at its own end (0x438540).
void LitbusTokikazeSentou::storyStepsStage() {
    if (std::exchange(stageHangs_, true)) return;
    for (Fader<float>& each : stage) {
        script().prepareDrawCalls.push_back([this, &each] { each.stepOwn(engine_.motion, engine_.motionRules); });
        script().closeCalls.push_back([&each] { each.reset(); });
    }
}

void LitbusTokikazeSentou::onStart() { flash_.put(0); }

// One hit after another: 0x608ad0.
void LitbusTokikazeSentou::beforeFibers() {
    if (hits_ == 0 || (changes(flash_) && !cut())) return;
    flash_.put(255);
    flash_.rise(0);
    flash_.fall(12);
    playSound(0x31334);
    --hits_;
}

void LitbusTokikazeSentou::main() {
    since_ = clock();
    followSkipping(list_);
    for (;; Fiber::yield()) {
        switch (mode_) {
            case 20:
                if (changes(stage[1]) && !cut()) continue;  // 0x608d05
                stage[2].glide(90.0f, 16, 0);
                stage[0].glide(4.0f, 60, 0);
                since_ = clock();
                rule(TaskRule::OldPictureMoves) = true;
                ++mode_;
                [[fallthrough]];
            case 21:
                if (clock() - since_ < 30 && !cut()) continue;
                clearRecords(1, -1);
                recordPicture(0, 0, kNoPicture, 0, 0);
                drawRecords(30, 0);  // 0x60925a
                ++mode_;
                [[fallthrough]];
            case 22: {
                const Zoom& scene = engine_.screen().layer(0).scale;
                if (screenChanges() || scene.frames != 0.0f || scene.quake != 0.0f) continue;
                for (Fader<float>& each : stage) each.put(0.0f);
                rule(TaskRule::OldPictureMoves) = false;
                goOn();
                return;
            }
            case 40:
                if (stillMoves(list_)) continue;
                ++mode_;
                goOn();
                continue;
            case 41: return;
            case 70:
            case 80:
                if (stillMoves(list_) && !cut()) continue;
                mode_ = -1;
                [[fallthrough]];
            case -1:
                if (hits_ != 0 || changes(flash_)) continue;
                goOn();
                return;
            // (110: they shrink back to the edge; no command leads there.)
            default: continue;
        }
    }
}

void LitbusTokikazeSentou::draw(DrawStep step) {
    if (step != DrawStep::Scene || jumping()) return;
    list_.draw();
    plate(kWhite, valueOf(flash_));
}

}  // namespace nyan::luca
