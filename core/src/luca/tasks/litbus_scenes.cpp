// Effects over the scenes of Little Busters! English Edition: tasks/litbus_scenes.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_scenes.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {
namespace {

constexpr uint32_t kWhite = 0xffffff;
constexpr int kNoises = 0x650c;  // three pictures of noise

// What of an effect is saved as the scenario's variables.
constexpr int kVarNoise = 0x405, kVarDoves = 0x41d;

OperandReader& operandsOf(ScriptVm& script) { return script.asContext()->operands(); }

// The noise changes 15 times a second.
size_t noiseAt(int64_t frames) { return static_cast<size_t>(std::max<int64_t>(frames / 4 % 3, 0)); }

}  // namespace

// ---- cHeart

LitbusHeart::LitbusHeart(Engine& engine) : LitbusEffect(engine) { stepsItself(dark_); }  // not cut short by skipping: 0x54d96a

void LitbusHeart::startFromScript(ScriptVm& script) {
    const int kind = operandsOf(script).i16(), ms = operandsOf(script).i16();
    if (ms == 0) {
        beats_ = false;
        if (!startedWithParents()) return;
        if (jumping()) return end();
        // The beat that goes on ends with the one there is.
        holdFrom(script);
        kind_ -= 2;
        return;
    }
    if (kind < 2 && jumping()) {
        kind_ = kind;
        ms_ = ms;
        if (startedWithParents()) end();
        return goOn();
    }
    kind_ = kind;
    ms_ = ms;
    dark_.put((kind & 1) != 0 ? 200 : 0);
    if (kind < 2) {
        half_ = framesOf(ms) / 2;
        if (focused() && hurried()) ms_ /= 3;
        depth_ = 20.0f;
    } else {
        depth_ = 10.0f;
        half_ = framesOf(ms) / 4;
    }
    hold();
    if (startedWithParents()) goOn();
    else start();
}

void LitbusHeart::listFiles(FileList& list) {
    list.add(FileKind::Effects, 0x314b5);
    list.add(FileKind::Effects, 0x314b6);
}

void LitbusHeart::onStart() {
    beat_ = 0;
    beats_ = true;
}

void LitbusHeart::zoomTo(float by) {
    zoomAt(engine_.screen().layer(0).scale, by, by, static_cast<float>(engine_.width / 2), static_cast<float>(engine_.height / 2));
}

// The scene as it is `depth` nearer to an eye that is 224 away.
float LitbusHeart::zoomNow() const {
    return (static_cast<float>(beat_) * depth_ / static_cast<float>(half_) + 224.0f) / 224.0f;
}

void LitbusHeart::main() {
    if (goesOn()) goOn();
    const auto open = [this](std::string_view name) {
        const Task* task = engine_.findTask(name);
        return task && task->startedWithParents();
    };
    const auto cutBeat = [this] { return !goesOn() && cut(); };
    for (;; Fiber::yield()) {
        if (open("task::SystemMenu") || open("task::BackLog")) continue;
        if (step == 0) {
            if (jumping()) continue;
            beat_ = 0;
            playSound(0x314b5);
            dark_.rise(half_);
            step = 1;
        }
        if (step == 1) {
            if (cutBeat()) {
                zoomTo((depth_ + 224.0f) / 224.0f);
                step = 2;
                continue;
            }
            zoomTo(zoomNow());
            beat_ += frameStep();
            if (beat_ < half_) continue;
            step = 2;
            beat_ = half_;
        }
        if (step == 2) {
            playSound(0x314b6);
            dark_.fall(half_);
            step = 3;
        }
        if (step == 3) {
            zoomTo(zoomNow());
            if (!cutBeat()) {
                beat_ -= frameStep();
                if (beat_ > 0) continue;
            }
            beat_ = 0;
            zoomTo(1.0f);
            if (!goesOn()) break;
            step = 4;
            continue;
        }
        beat_ += frameStep();
        if (beat_ < half_ * 2) continue;
        step = 0;
        beat_ = half_ * 2;
    }
    step = 0;
    goOn();
    beats_ = false;
}

void LitbusHeart::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::SceneOver || jumping()) return;
    plate(0x000080, valueOf(dark_));
}

void LitbusHeart::onEnd() {
    zoomTo(1.0f);
    beats_ = false;
}

void LitbusHeart::writeState(Bytes& out) {
    out.push_back((jumping() ? beats_ : startedWithParents()) ? 1 : 0);  // 0x54e6a3
    out.push_back(static_cast<uint8_t>(kind_));
    out.push_back(static_cast<uint8_t>(framesOf(ms_)));
}

void LitbusHeart::readState(ByteReader& in) {
    saved_ = {};
    if (in.remaining() > 0) saved_.beats = in.u8() != 0;
    if (in.remaining() > 0) saved_.kind = in.u8();
    if (in.remaining() > 0) saved_.ms = in.u8() * 1000 / 60;
}

bool LitbusHeart::rebuild() {
    const bool open = startedWithParents();
    if (!saved_.beats) {
        if (open) end();
        return false;
    }
    if (!open || !goesOn() || saved_.kind < 2) {
        kind_ = saved_.kind;
        ms_ = saved_.ms;
        dark_.put((kind_ & 1) != 0 ? 200 : 0);
        depth_ = 10.0f;
        half_ = framesOf(ms_) / 4;
    }
    if (!open) start();
    return false;
}

// ---- cSea

LitbusSea::LitbusSea(Engine& engine) : LitbusEffect(engine), list_(engine) {
    white_.skips = true;
    stepsItself(white_);
}

void LitbusSea::startFromScript(ScriptVm&) {
    if (jumping() || cut()) return;
    start();
    hold();
}

void LitbusSea::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x626f);
    list.add(FileKind::Images, 0x6270);
}

void LitbusSea::main() {
    white_.put(0);
    Image& deep = open(list_, 0x626f);
    Image& light = open(list_, 0x6270);
    followSkipping(list_);
    showAs(deep, 120, 0, 0);
    deep.setPlace(0, 0);
    while (deep.fades() && !cut()) Fiber::yield();
    showAs(light, 480, 0, 0);
    light.setPlace(0, 0);
    light.params.mode = kModeAdd;
    const int64_t since = milliseconds() + 7200;  // 0x55a700: eight seconds of light on the water
    while (milliseconds() - since < 1000 && !cut()) Fiber::yield();
    const auto wait = [this] {
        while (changes(white_) && !cut()) Fiber::yield();
    };
    white_.put(255);
    white_.rise(60);
    wait();
    deep.fadeOut(0);
    light.fadeOut(0);
    engine_.screen().showPicture(65000, 1);
    white_.finishWhole();
    white_.fall(60);
    wait();
    goOn();
}

void LitbusSea::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
    if (drawStep == DrawStep::SceneOver) plate(kWhite, valueOf(white_));
}

// ---- cHato

LitbusHato::LitbusHato(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusHato::startFromScript(ScriptVm& script) {
    if (jumping()) return;
    const int what = operandsOf(script).i16();
    if (what == 0) {
        start();
    } else {
        if (what != 1 || !startedWithParents()) return;
        step = 1;
    }
    hold();
    setVariable(kVarDoves, what == 0 ? 1 : 0);
}

void LitbusHato::listFiles(FileList& list) {
    for (const int id : {0x6532, 0x88, 0x47b}) list.add(FileKind::Images, id);
}

void LitbusHato::main() {
    recordPicture(0, 0, 0x88, 0, 0);
    drawRecords(60);
    // Until its pictures are there.
    const Screen& screen = engine_.screen();
    while (screen.opening() && !screen.transition.running) Fiber::yield();
    std::array<Image*, 3> doves{};
    for (Image*& dove : doves) dove = &open(list_, 0x6532);
    Image& after = open(list_, 0x47b);
    struct Way {
        int x, y, to, cell;
    };
    constexpr std::array<Way, 3> kWays{{{1086, 74, -240, 0}, {900, 108, -192, 3}, {976, 63, -264, 5}}};
    const int width = doves[0]->canvasWidth() / 10, height = doves[0]->canvasHeight() - 1;
    for (const size_t i : {size_t{1}, size_t{0}, size_t{2}}) {
        Image& dove = *doves[i];
        const Way& way = kWays[i];
        showAs(dove, 0, 0, 0);
        dove.setCells(width, height, 0, 9, 80);
        // 0x54d2e4 gives each a size too (0.83, 0.75, 1): the picture's next step puts its own zoom, 1, in its place
        // (0x459ece -> 0x485770 -> 0x45e8e0), so that it never shows.
        dove.setPlace(way.x, way.y);
        slideX(dove, way.to, 1440);
        if (way.cell != 0) dove.cells.now = static_cast<int16_t>(way.cell);
    }
    // They were to bob up and down on a sine of 1.5 s; the exe works it out once, at its beginning, where it is 0.
    while (screen.opening()) {
        waits();
        Fiber::yield();
    }
    goOn();
    while (step == 0) Fiber::yield();
    showAs(after, 120, 0, 0);
    waitWhileFading(after, true);
    recordPicture(0, 0, 0x47b, 0, 0);
    drawRecords(0);
    Fiber::yield();
    goOn();
}

void LitbusHato::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

bool LitbusHato::rebuild() {
    end();
    if (variable(kVarDoves) != 0 && !startedWithParents()) start();
    return false;
}

// ---- cNoise2513

LitbusNoise2513::LitbusNoise2513(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusNoise2513::startFromScript(ScriptVm&) {
    if (jumping() || hurried()) return;
    start();
    hold();
}

void LitbusNoise2513::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x650b);
    for (int i = 0; i < 3; ++i) list.add(FileKind::Images, kNoises + i);
    list.add(FileKind::Effects, 0x30d59);
}

void LitbusNoise2513::resetFields() { noise_ = nullptr; }

void LitbusNoise2513::main() {
    Image& last = open(list_, 0x650b);
    for (size_t i = 0; i < noises_.size(); ++i) noises_[i] = &open(list_, kNoises + static_cast<int>(i));
    noise_ = &list_.add(*noises_[0]);
    since_ = clock();
    showAs(*noise_, 20, 0, 0);
    noise_->setPlace(0, 0);
    if (!jumping()) {
        ScriptSounds::Effect effect;
        effect.id = 0x30d59;
        effect.channel = 0;
        engine_.scriptSounds().playEffect(effect);
    }
    waitWhileFading(*noise_, false);
    showAs(last, 0, 0, 0);
    last.setPlace(0, 0);
    // How bright the noise is while a counter goes up or down.
    const auto change = [this](int from, int to, auto&& alphaAt) {
        for (int c = from; from < to ? c < to : c > to; c += from < to ? frameStep() : -frameStep()) {
            if (hurried()) break;
            if (c != from) Fiber::yield();
            if (const int alpha = alphaAt(c); alpha >= 0) noise_->setAlpha(alpha);
        }
    };
    change(160, 0, [](int c) { return c * 128 / 160 + 127; });
    change(0, 30, [](int c) { return c * 64 / 30 + 127; });
    change(60, 0, [](int c) { return c * 127 / 60 + 63; });
    change(0, 20, [](int c) { return c * 64 / 20 + 63; });
    change(180, 0, [](int c) { return c * 128 / 180; });
    waitFrames(60);  // 0x558210
    change(0, 180, [](int c) { return c * 255 / 180; });
    noise_->setAlpha(255);
    last.drop();
    change(120, 0, [](int c) { return c * 255 / 120; });
    engine_.sound->effect(0).stop();
    goOn();
}

void LitbusNoise2513::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !noise_) return;
    noise_->follow(*noises_[noiseAt(clock() - since_)]);
    list_.draw();
}

// ---- cNoise0518

LitbusNoise0518::LitbusNoise0518(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusNoise0518::filesAhead(OperandReader& in, FileList& list) {
    if (in.i16() == 0) listFiles(list);
}

void LitbusNoise0518::startFromScript(ScriptVm& script) {
    kind_ = operandsOf(script).i16();
    if (kind_ == 0) {
        hold();
        if (!startedWithParents()) start();
    } else if (kind_ == 2) {
        start();
    } else if (kind_ == 1) {
        if (!jumping()) {
            if (noise_ && noise_->visible && !noise_->fadesOut()) noise_->fadeOut(180);
        } else if (startedWithParents()) {
            end();
            setVariable(kVarNoise, 0);
        } else {
            requestFiles();
        }
    }
}

void LitbusNoise0518::listFiles(FileList& list) {
    for (int i = 0; i < 3; ++i) list.add(FileKind::Images, kNoises + i);
}

void LitbusNoise0518::onStart() {
    setVariable(kVarNoise, 1);
    since_ = clock();
}

void LitbusNoise0518::main() {
    for (size_t i = 0; i < noises_.size(); ++i) noises_[i] = &open(list_, kNoises + static_cast<int>(i));
    noise_ = list_.track(list_.add(*noises_[0]));
    showAs(*noise_, 0, 0, 0);
    noise_->setPlace(0, 0);
    if (kind_ == 0) goOn();
    while (noise_ && noise_->stateNow() != -1 && noise_->visible && !hurried()) Fiber::yield();
    waitWhileMoving(list_, true);
    setVariable(kVarNoise, 0);
}

void LitbusNoise0518::prepareDraw() {
    if (noise_) noise_->follow(*noises_[noiseAt(clock() - since_)]);
}

void LitbusNoise0518::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene && !jumping()) list_.draw();
}

bool LitbusNoise0518::rebuild() {
    if (variable(kVarNoise) != 0) {
        if (!startedWithParents()) {
            kind_ = 2;
            start();
        }
    } else if (startedWithParents()) {
        end();
        setVariable(kVarNoise, 0);
    }
    return false;
}

// ---- cBakuha

LitbusBakuha::LitbusBakuha(Engine& engine) : LitbusEffect(engine), list_(engine) {
    there_.skips = true;
    stepsItself(there_);
}

void LitbusBakuha::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x6570);
    list.add(FileKind::Images, 0x6571);
    list.add(FileKind::Effects, 0x314b4);
}

void LitbusBakuha::main() {
    there_.put(255);
    useSceneLayers(list_);
    Image& smoke = open(list_, 0x6570);
    smoke_ = list_.track(smoke);
    Image& flash = open(list_, 0x6571);
    showAs(smoke, 30, 0, 0);
    smoke.setSize(1920, engine_.height);
    smoke.setPlace(0, 0);
    slideX(smoke, -engine_.width, 2560);
    showAs(flash, 0, 0, 0);
    flash.setPlace(0, 0);
    flash.fadeOut(18);
    flash.params.mode = kModeAdd;
    playSound(0x314b4);
    engine_.screen().layer(0).scale.setQuake(12, 1.7f, 1, 0, static_cast<float>(engine_.width / 2), static_cast<float>(engine_.height / 2));
    goOn();
    const auto wait = [&] {
        while (smoke.fades() && valueOf(there_) != 0) Fiber::yield();
    };
    wait();
    if (smoke.alpha.state != Fader<int>::Falling && valueOf(there_) != 0) {
        smoke.alpha.delay = 60.0f;
        smoke.fadeOut(300);
    }
    wait();
}

void LitbusBakuha::fadeAway(int frames) {
    if (startedWithParents()) there_.fall(frames);
}

void LitbusBakuha::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::SceneOver || !smoke_) return;
    smoke_->setColor(valueOf(there_), 255, 255, 255);
    list_.draw();
}

// The smoke goes when the scene turns black.
void LitbusBakuha::onPictureShown() {
    if (engine_.screen().coveringPicture() == 65001 && startedWithParents()) there_.fall(20);
}

// ---- cKama

namespace {

// 0x80bc80: the four pictures of a turning sickle, and where each is held; 0x80bbc0: how long each stands.
constexpr std::array<Image::ListPart, 4> kSickle{{
    {336, 66, 0, 0, 512, 190, 672, 95},
    {336, 60, 0, 190, 512, 248, 672, 124},
    {336, 54, 0, 437, 512, 201, 672, 100},
    {336, 68, 0, 637, 512, 218, 672, 109},
}};
constexpr std::array<Image::ListKey, 4> kSickleTurns{{{0, 0, 0, 60, 255, 0}, {1, 0, 0, 50, 255, 0}, {2, 0, 0, 50, 255, 0}, {3, 0, 0, 0, 255, 1}}};

}  // namespace

LitbusKama::LitbusKama(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusKama::listFiles(FileList& list) {
    list.add(FileKind::Images, 0x7560);
    list.add(FileKind::Images, 0x7561);
}

void LitbusKama::comeFlying(Image& sickle, int x, int y, float from, float to, int startDelay) {
    showAs(sickle, 0, 0, 0);
    sickle.list.parts = kSickle.data();
    sickle.list.sized = true;
    sickle.list.next = sickle.list.again = kSickleTurns.data();
    sickle.list.until = engine_.motion.now;
    sickle.setPlace(x, y);
    const auto zoomTo = [&](float s, int frames, int waiting) {
        sickle.scale.set(engine_.motion, engine_.motionRules, s, s, 0.0f, 0.0f, frames, waiting, 0, false, 0);
    };
    zoomTo(0.15f, 0, 0);
    zoomTo(3.5f, hurried() ? 0 : 54, startDelay);
    Turn& turn = sickle.turn[2];
    turn.set(from, 0.0f, 0.0f, 0);
    turn.to = to;
    turn.elapsed = 0.0f;
    turn.frames = 54.0f;
    turn.easing = 2;
    turn.delay = startDelay;
}

void LitbusKama::main() {
    Image& right = open(list_, 0x7560);
    Image& left = open(list_, 0x7561);
    right_ = list_.track(right);
    left_ = list_.track(left);
    comeFlying(right, 952, 250, -30.0f, -180.0f, 0);
    comeFlying(left, 312, 298, 30.0f, 180.0f, 3);
    since_ = milliseconds();
    const auto flies = [](const Image& sickle) {
        return sickle.scale.frames != 0.0f || sickle.scale.quake != 0.0f || sickle.turn[2].frames != 0.0f || sickle.turn[2].swing > 0;
    };
    while (flies(right) || flies(left)) Fiber::yield();
    goOn();
}

void LitbusKama::prepareDraw() {
    if (!right_ || !left_ || milliseconds() - since_ >= 700) return;
    constexpr float kPi = std::numbers::pi_v<float>;
    const float half = std::fabs(sineOf(static_cast<float>(milliseconds() - since_) * kPi / 1400.0f));
    const float away = sineOf(half * kPi);
    right_->place[2].x.put(away * -600.0f);
    right_->place[2].y.put(away * 180.0f);
    left_->place[2].x.put(away * 600.0f);
    left_->place[2].y.put(away * 180.0f);
}

void LitbusKama::draw(DrawStep drawStep) {
    if (drawStep == DrawStep::Scene) list_.draw();
}

}  // namespace nyan::luca
