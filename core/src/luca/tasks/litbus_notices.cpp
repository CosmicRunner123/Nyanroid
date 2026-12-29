// Notices of Little Busters! English Edition: tasks/litbus_notices.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_notices.hpp"

#include <cmath>
#include <numbers>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr int kMiddle = Image::kMiddle;
constexpr uint32_t kWhite = 0xffffff;

OperandReader& operandsOf(ScriptVm& script) { return script.asContext()->operands(); }

// The kind of a movement that slows down (Move::kind).
constexpr int16_t kSlowing = 2;

}  // namespace

// ---- cMission

LitbusMission::LitbusMission(Engine& engine) : LitbusEffect(engine), list_(engine) {
    fader_.skips = true;
    stepsItself(fader_);
}

void LitbusMission::startFromScript(ScriptVm& script) {
    const int number = operandsOf(script).i16();
    if (jumping()) return;
    number_ = number;
    if (!startedWithParents()) start();
}

void LitbusMission::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x6267 + (number_ >= 3 ? 1 : 0));
    list.add(FileKind::Images, 0x6269 + number_);
    if (number_ > 0) list.add(FileKind::Effects, 0x312dd + number_);
}

void LitbusMission::onStart() {
    hold();
    drawn_ = false;
}

int LitbusMission::middleOf(const Image& image) const { return (windowTop() - image.placedHeight()) / 2 + 20; }

void LitbusMission::main() {
    Image& bar = open(list_, 0x6267 + (number_ >= 3 ? 1 : 0));
    Image& text = open(list_, 0x6269 + number_);
    showAs(bar, 30, 0, 0);
    showAs(text, 20, 0, 0);
    text.setPlace(engine_.width, middleOf(text));
    slideX(text, kMiddle, 30);
    bar.setPlace(0, middleOf(bar));
    bar.setSize(engine_.width, bar.placedHeight());  // 0x551fa6
    drawn_ = true;
    if (number_ > 0) playSound(0x312dd + number_);
    bool broken = false;
    while (!broken && stillMoves(list_)) {
        pass();
        if (!cut()) continue;
        showAs(bar, 0, 0, 0);
        text.alpha.finishWhole();
        text.finishMove();
        text.setPlace(kMiddle, middleOf(text));
        broken = true;
    }
    if (!broken) passed();
    clearHurry();
    const auto& keys = engine_.input->keys;
    bool whole = true;
    for (int time = 0; time < 120;) {
        pass();
        whole = !cut();
        if (!whole) break;
        time += frameStep();
        if (focused() && (goOnPressed() || keys.isPressed(Action::NextWholeMessage))) break;
    }
    if (whole) {
        wholeKey();
        showAs(text, 0, 0, 0);
        text.setPlace(kMiddle, middleOf(text));
        slideX(text, -engine_.width, 30);
        text.fadeOut(30);
        bar.fadeOut(30);
        while (stillMoves(list_)) {
            pass();
            if (cut()) break;
        }
    }
    drawn_ = false;
    goOn();
}

void LitbusMission::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene && drawn_) list_.draw();
}

void LitbusMission::onEnd() { fader_.put(0); }

// ---- cEpisodeIn

LitbusEpisodeIn::LitbusEpisodeIn(Engine& engine) : LitbusEffect(engine), list_(engine) {
    white_.skips = true;
    stepsItself(white_);
}

void LitbusEpisodeIn::startFromScript(ScriptVm& script) {
    if (jumping()) return;
    number_ = operandsOf(script).i16();
    ms_ = operandsOf(script).i16();
    holdFrom(script);
    if (!startedWithParents()) start();
}

void LitbusEpisodeIn::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x523 + number_);
    list.add(FileKind::Images, 0x650f + number_ * 2);
}

void LitbusEpisodeIn::main() {
    white_.put(0);
    Image& ground = open(list_, 0x523 + number_);
    Image& name = open(list_, 0x650f + number_ * 2);
    followSkipping(list_);
    script().markCgSeen(ground.picture);
    const int frames = framesOf(ms_);
    showAs(ground, frames, 0, 0);
    ground.setPlace(0, 0);
    int length = frames;
    if (number_ == 6) {
        name.wait = static_cast<float>(frames / 3);
        length = frames - frames / 3;
    }
    if (number_ == 5) {
        name.setPlace(kMiddle, kMiddle);
        name.place[0].y.put(name.place[0].y.value() + 80.0f);
        name.wait = static_cast<float>(length / 3);
        showAs(name, length - length / 3, 0, 0);
    } else {
        showAs(name, length, 0, 0);
        name.setPlace(engine_.width, engine_.height - name.canvasHeight() - 16);
        slideX(name, engine_.width - name.canvasWidth() - 20, length);
    }
    name.move[0].kind = kSlowing;
    while (stillMoves(list_)) Fiber::yield();
    clearMarks();
    clearHurry();
    for (int time = 0; time < 120; ++time) {
        pass();
        if (focused() && (goOnPressed() || hurried())) break;
    }
    white_.put(255);
    white_.rise(frames);
    do pass();
    while (!hurried() && changes(white_));
    goOn();
}

void LitbusEpisodeIn::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    list_.draw();
    plate(kWhite, valueOf(white_));
}

// ---- cExInfo

LitbusExInfo::LitbusExInfo(Engine& engine) : LitbusEffect(engine), list_(engine), marks_(engine) {}

void LitbusExInfo::startFromScript(ScriptVm&) {
    if (jumping()) return;
    if (!startedWithParents()) start();
    hold();
}

void LitbusExInfo::listFiles(FileList& list) {
    for (const int id : {0x639b, 0x6397, 0x6398, 0x6399}) list.add(FileKind::Images, id);
    list.add(FileKind::Effects, 0x3137c);
}

void LitbusExInfo::onStart() {
    takesInput = true;
    engine_.tasks->findActive();
    drawn_ = marked_ = false;
}

void LitbusExInfo::main() {
    Image& panel = open(list_, 0x639b);
    title_ = &open(list_, 0x6397);
    mark_ = &open(marks_, 0x6398);
    Image& gauge = open(list_, 0x6399);
    drawn_ = true;
    showAs(panel, 30, 0, 0);
    panel.setPlace(kMiddle, kMiddle);
    const float y = panel.place[0].y.value();
    panel.place[0].y.put(y + 120.0f);
    slideYTo(panel, y, 30);
    showAs(*title_, 30, 0, 0);
    title_->setPlace(20, -60);
    slideY(*title_, 20, 30);
    title_->move[0].kind = kSlowing;
    showAs(gauge, 0, 0, 0);
    gauge.setPlace(90, -28);
    slideY(gauge, 24, 30);
    gauge.move[0].kind = kSlowing;
    gauge.setSource(0.0f, 0.0f, static_cast<float>(gauge.canvasWidth() * variable(0x1f43) / 1000), static_cast<float>(gauge.canvasHeight()));
    playSound(0x3137c);
    followSkipping(list_);
    while (stillMoves(list_)) Fiber::yield();
    marked_ = true;
    const auto& keys = engine_.input->keys;
    do Fiber::yield();
    while (!goOnPressed() && !keys.isPressed(Action::NextWholeMessage) && !tapped() && !hurried());
    playSystemSound(4);
    wholeKey();
    slideY(*title_, -60, 30);
    slideY(gauge, -56, 30);
    fadeOutAll(list_, 30);
    waitWhileMoving(list_, true);
    goOn();
    takesInput = false;
    engine_.tasks->findActive();
}

void LitbusExInfo::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !drawn_) return;
    list_.draw();
    if (!marked_) {
        since_ = milliseconds();
        return;
    }
    // 0x80bbb0: an empty mark and a full one below it.
    constexpr float kWidth = 44.0f, kHeight = 34.0f, kFull = 48.0f;
    Image& mark = *mark_;
    mark.visible = true;
    mark.setPlace(0, -100);
    mark.draw(255);
    const int half = variable(0x18dc) % 4, whole = variable(0x18dc) / 4;
    for (int i = 0; i < 5; ++i) {
        mark.setSource(0.0f, 0.0f, kWidth, kHeight);
        mark.setPlaceMixed(260 + 46 * i, title_->top() + 28.0f);
        const int length = 640 + 128 * i;
        const int64_t t = milliseconds() - since_ - 128 * i;
        if (t > 0) {
            float s = 1.0f;
            if (t < length) {
                const float wave = sineOf(static_cast<float>(t) * std::numbers::pi_v<float> / static_cast<float>(length));
                s = std::fabs(wave * (static_cast<float>(i) * 0.4f + 2.0f)) * 0.5f + 1.0f;
            }
            // 0x45e8e0: for this tick, as the picture has made its step already in the draw above (0x458a30, +0x588).
            mark.setScale(s);
            mark.draw(255);
        }
        if (whole < i || (whole == i && half == 0)) continue;
        mark.setSource(0.0f, kFull, whole == i ? static_cast<float>(half * 40 / 4 + 2) : kWidth, kHeight);
        mark.drawPlain(title_->alphaNow(255));
    }
    mark.visible = false;
}

}  // namespace nyan::luca
