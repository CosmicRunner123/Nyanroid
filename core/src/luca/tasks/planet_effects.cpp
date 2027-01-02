#include "nyan/luca/tasks/planet_effects.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Every address here is planetarian_SnowGlobe.exe's.
namespace {

constexpr float kPi = 3.1415927410125732f;       // 0x1404b2fb8
constexpr float kQuarter = 1.5707963705062866f;  // 0x1404b2e18
constexpr double kPiWide = 3.1415927410125732;   // 0x1404b2ed8: the float's value

float radians(float degrees) { return degrees * kPi / 180.0f; }

uint32_t seed(Engine& engine) { return static_cast<uint32_t>(static_cast<int64_t>(engine.clock->time().milliseconds() * 10000.0)); }

// How far a flake of full size goes in one unit: `share` of the way down in 23000 ms.
float fullSpeed(int height, float share) { return static_cast<float>(height) * 1000.0f / 600.0f * share / 23000.0f; }

}  // namespace

// ---- Snow1 ----------------------------------------------------------------------------------------------------------

namespace {
constexpr int kTurningFlake = 0x61ca;
constexpr float kFlakeSize = 70.0f;
}  // namespace

PlanetSnow1::PlanetSnow1(Engine& engine) : ImageLinkedTask(engine), random_(seed(engine)), picture_(engine) {}

SnowFrame PlanetSnow1::frame() { return {engine_.clock->now(), engine_.motion.step, engine_.width, engine_.height, &random_}; }

// Angles are measured upwards; the screen's y goes down.
void PlanetSnow1::Flake::blow(int degrees) {
    const float now = speed * scale;
    const float angle = radians(static_cast<float>(degrees) + from);
    speedX = std::cos(angle) * now;
    speedY = std::sin(angle) * -now;
}

void PlanetSnow1::Flake::chooseScale(const SnowFrame& frame) {
    const int a = static_cast<int>(sizeFrom * 1000.0f), b = static_cast<int>(sizeTo * 1000.0f);
    scale = static_cast<float>(frame.random->between(std::min(a, b), std::max(a, b))) / 1000.0f;
}

void PlanetSnow1::Flake::place(const SnowFrame& frame, int angleFrom, int angleTo, int percentFrom, int percentTo) {
    sizeFrom = static_cast<float>(percentFrom) / 100.0f;
    sizeTo = static_cast<float>(percentTo) / 100.0f;
    speed = fullSpeed(frame.height, 60.0f);
    chooseScale(frame);
    from = static_cast<float>(angleFrom);
    to = static_cast<float>(angleTo);
    blow(angleTo == angleFrom ? 0 : frame.random->next() % (angleTo - angleFrom));
    x = static_cast<float>(frame.random->next() % 681 + 300);
    y = static_cast<float>(frame.random->between(0, frame.height));
    used = true;
    born = frame.now;
    turnSpeed = static_cast<float>(frame.random->next() % 2000) / 1000.0f + 1.5f;
}

void PlanetSnow1::Flake::step(const SnowFrame& frame) {
    if (!used || frame.now - born < 0.0) return;
    // (The size it had before it comes in anew counts for its place in this frame.)
    const float whole = scale * kFlakeSize * 0.4f;  // 0x1404b2d50
    const float half = whole * 0.5f;
    x = static_cast<float>(static_cast<double>(speedX) * frame.units + static_cast<double>(x));
    y = static_cast<float>(static_cast<double>(speedY) * frame.units + static_cast<double>(y));
    const float edge = y - half;
    if (speedY <= 0.0f ? edge < 0.0f : static_cast<float>(frame.height) <= edge) {
        // At the top, or from the right side; for the numbers between the two it goes on where it is.
        const int span = static_cast<int>(to - from);
        const int at = frame.random->between(0, frame.height + 680);
        const bool top = at < 680;
        if (top) {
            y = -kFlakeSize;
            x = static_cast<float>(at + 300);
        } else if (at >= frame.width) {
            y = static_cast<float>(at - frame.width);
            x = static_cast<float>(frame.width + 70);
        }
        if (top || at >= frame.width) blow(span == 0 ? 0 : frame.random->next() % span);
        born = frame.now;
        chooseScale(frame);
        if (span != 0) frame.random->next();  // the direction of its sway, which has no width
    }
    size = scale * kFlakeSize * kFlakeSize / kFlakeSize;
    left = x - half + size * 0.5f;
    top = y - whole * 0.5f + size * 0.5f;
    turn = static_cast<float>(static_cast<double>(turnSpeed) * frame.units + static_cast<double>(turn));
}

std::array<float, 12> PlanetSnow1::Flake::corners() const {
    const float cx = size * 0.5f + left, cy = size * 0.5f + top;
    const float angle = radians(turn);
    const float c = std::cos(angle), s = std::sin(angle);
    const float l = left - cx, r = size + left - cx, t = top - cy, b = size + top - cy;
    return {c * l - s * t + cx, s * l + c * t + cy, 0.0f, c * r - s * t + cx, s * r + c * t + cy, 0.0f,
            c * l - s * b + cx, c * b + s * l + cy, 0.0f, c * r - s * b + cx, s * r + c * b + cy, 0.0f};
}

void PlanetSnow1::listFiles(FileList& files) { files.add(FileKind::Images, kTurningFlake); }

void PlanetSnow1::main() {
    hidden_ = !engine_.script().startedWithParents();
    std::vector<Flake> flakes(45);
    const SnowFrame now = frame();
    for (size_t i = 0; i < flakes.size(); ++i) {
        if (i < 28) flakes[i].place(now, 290, 300, 20, 40);
        else if (i < 38) flakes[i].place(now, 280, 290, 40, 70);
        else flakes[i].place(now, 270, 280, 70, 100);
    }
    flakes_ = std::move(flakes);
    picture_.open(kTurningFlake);
    picture_.params.mode = 2;
    for (;;) Fiber::yield();
}

void PlanetSnow1::prepareDraw() {
    const SnowFrame now = frame();
    for (Flake& flake : flakes_) flake.step(now);
}

void PlanetSnow1::draw(DrawStep step) {
    if (step == DrawStep::InPicture && !hidden_) drawAt(0.0f, 0.0f);
}

void PlanetSnow1::drawAt(float x, float y) {
    if (flakes_.empty()) return;
    Canvas& canvas = *engine_.canvas;
    picture_.prepare();
    DrawParams& params = picture_.params;
    canvas.beginBatch(params, params.texture, static_cast<int>(flakes_.size()) * 4);
    for (const Flake& flake : flakes_) {
        if (!flake.used || engine_.clock->now() - flake.born < 0.0) continue;
        // 220 of 255: all are of the first kind; the exe has two more, which nothing makes.
        std::array<float, 12> corners = flake.corners();
        for (size_t i = 0; i < corners.size(); i += 3) corners[i] += x, corners[i + 1] += y;
        canvas.batchCorners(params, 0xdcffffff, corners, 0.0f, 0.0f, kFlakeSize, kFlakeSize);
    }
    canvas.endBatch(params);
}

void PlanetSnow1::resetFields() { flakes_.clear(); }

// ---- Snow2 ----------------------------------------------------------------------------------------------------------

namespace {
constexpr int kNearingFlake = 0x61d3;
constexpr double kLife = 8500.0;
constexpr float kNearSize = 20.0f;
constexpr int kSwingTime = 2700;  // ms
constexpr float kSwing = 20.0f;

float farX(RandomGenerator& random) { return static_cast<float>(random.next() % 0x1e01 - 0xf00); }
float farY(RandomGenerator& random) { return static_cast<float>(random.next() % 0x10e1 - 0x870); }
}  // namespace

PlanetSnow2::PlanetSnow2(Engine& engine) : ImageLinkedTask(engine), random_(seed(engine)), picture_(engine) {}

SnowFrame PlanetSnow2::frame() { return {engine_.clock->now(), engine_.motion.step, engine_.width, engine_.height, &random_}; }

void PlanetSnow2::Flake::place(const SnowFrame& frame, int mode) {
    speed = fullSpeed(frame.height, 45.0f);
    const float angle = radians(static_cast<float>(frame.random->next() % 360));
    speedX = std::cos(angle) * speed;
    speedY = std::sin(angle) * speed;  // here the exe forgets that y goes down; step() doesn't
    x = farX(*frame.random);
    y = farY(*frame.random);
    swingX = std::cos(angle + kQuarter);
    swingY = std::sin(angle + kQuarter);
    born = frame.now - static_cast<double>(frame.random->next() % 0x2135);
    frame.random->next();  // how fast it would turn: these are drawn upright
    // With mode 1 those older than 250 ms rise to nothing and are first seen when they begin anew.
    alpha.put(mode == 1 && frame.now - born > 250.0 ? 0 : 255);
    if (mode == 1) alpha.rise(60);
}

void PlanetSnow2::Flake::step(const SnowFrame& frame) {
    if (frame.now - born < 0.0) return;
    x = static_cast<float>(static_cast<double>(speedX) * frame.units + static_cast<double>(x));
    y = static_cast<float>(static_cast<double>(speedY) * frame.units + static_cast<double>(y));
    if (frame.now - born > kLife) {
        x = farX(*frame.random);
        y = farY(*frame.random);
        const float angle = radians(static_cast<float>(frame.random->next() % 360));
        speedX = std::cos(angle) * speed;
        speedY = std::sin(angle) * -speed;
        born = frame.now;
        swingX = std::cos(angle + kQuarter);
        swingY = std::sin(angle + kQuarter);
        alpha.put(255);
    }
    const double age = frame.now - born;
    const float swung = std::sin(static_cast<float>((age + age) * kPiWide / static_cast<double>(kSwingTime))) * kSwing;
    const float half = kNearSize * 0.5f;
    left = swung * swingX + (x - half) + half;
    top = y - half + swung * swingY + half;
}

bool PlanetSnow2::Flake::look(const SnowFrame& frame, int alphaNow, std::array<float, 12>& corners, uint32_t& argb) const {
    const double age = frame.now - born;
    if (age < 0.0) return false;
    const float part = static_cast<float>(age + 90.0) / static_cast<float>(static_cast<int>(kLife));
    double near = std::max(static_cast<double>(part * part * part) * kLife * 0.5, 0.0);
    int strength = 255;
    if (age < 2000.0) strength = static_cast<int>(age * 255.0 / 2000.0);
    if (age > kLife - 5000.0) strength = static_cast<int>((kLife - age) * static_cast<double>(strength) / 1000.0);
    if (strength <= 0) return false;
    near += 400.0;

    const float cx = static_cast<float>(frame.width / 2 + 200), cy = static_cast<float>(frame.height / 2 - 100);
    const auto seen = [&](float at, float centre) {
        return static_cast<float>(static_cast<double>(at - centre) * near / 3000.0 + static_cast<double>(centre));
    };
    const float l = seen(left, cx), r = seen(left + kNearSize, cx), t = seen(top, cy), b = seen(top + kNearSize, cy);
    if (t < 0.0f && b < 0.0f) return false;  // above the picture; no other side is looked at
    corners = {l, t, 0.0f, r, t, 0.0f, l, b, 0.0f, r, b, 0.0f};
    // (Above 255 in the middle of its life: only the last amount is kept in bounds.)
    const int a = std::min(alphaNow * (220 * strength / 255) / 255, 255);
    argb = static_cast<uint32_t>(a) << 24 | 0xffffff;
    return true;
}

void PlanetSnow2::listFiles(FileList& files) { files.add(FileKind::Images, kNearingFlake); }

void PlanetSnow2::startFromScript(ScriptVm& script) {
    readPlace(script);
    mode_ = script.operands().i16(0);
}

void PlanetSnow2::main() {
    std::vector<Flake> flakes(200);
    const SnowFrame now = frame();
    for (Flake& flake : flakes) flake.place(now, mode_);
    flakes_ = std::move(flakes);
    picture_.open(kNearingFlake);
    for (;;) Fiber::yield();
}

void PlanetSnow2::prepareDraw() {
    const SnowFrame now = frame();
    for (Flake& flake : flakes_) flake.step(now);
}

void PlanetSnow2::draw(DrawStep step) {
    if (step == DrawStep::InPicture) drawAt(0.0f, 0.0f);
}

void PlanetSnow2::startFading() {
    start();
    mode_ = 1;
}

void PlanetSnow2::drawAt(float x, float y) {
    if (flakes_.empty()) return;
    Canvas& canvas = *engine_.canvas;
    picture_.prepare();
    DrawParams& params = picture_.params;
    canvas.beginBatch(params, params.texture, static_cast<int>(flakes_.size()) * 4);
    const SnowFrame now = frame();
    for (Flake& flake : flakes_) {
        flake.alpha.look(engine_.motion, engine_.motionRules);
        std::array<float, 12> corners{};
        uint32_t argb = 0;
        if (!flake.look(now, flake.alpha.value(), corners, argb)) continue;
        for (size_t i = 0; i < corners.size(); i += 3) corners[i] += x, corners[i + 1] += y;
        canvas.batchCorners(params, argb, corners, 0.0f, 0.0f, kNearSize, kNearSize);
    }
    canvas.endBatch(params);
}

void PlanetSnow2::resetFields() {
    flakes_.clear();
    mode_ = 0;
}

// ---- Effect02 -------------------------------------------------------------------------------------------------------

namespace {
constexpr uint64_t kSlitMode = ExeImage::kHere | 0x1404af238, kSlitX = ExeImage::kHere | 0x1404af244, kSlitY = ExeImage::kHere | 0x1404af240;
constexpr int kCutLayer = 3;
constexpr float kUpright = 694.0f, kUprightTop = 13.0f, kUprightBottom = 707.0f;
constexpr float kLevel = 1024.0f, kLevelLeft = 128.0f;
constexpr float kUprightHalf = 200.0f, kLevelHalf = 226.0f;
constexpr uint32_t kBlack = 0xff000000;
}  // namespace

void PlanetSlit::init() {
    mode_ = keepValue(kSlitMode);
    x_ = keepValue(kSlitX);
    y_ = keepValue(kSlitY);
}

int32_t& PlanetSlit::kept(const std::unique_ptr<TaskValue>& value) { return value->in(engine_.script().context()); }

float PlanetSlit::now(Fader<float>& fader) {
    fader.look(engine_.motion, engine_.motionRules);
    return fader.value();
}

void PlanetSlit::prepareDraw() { lastMode_ = kept(mode_); }

void PlanetSlit::startFromScript(ScriptVm& script) {
    readPlace(script);
    OperandReader& operands = script.operands();
    const int mode = kept(mode_) = operands.i16(0);
    if (mode == 1 || mode == 3) {
        half_.put(0.0f);
        kept(x_) = operands.i16(0);
        kept(y_) = 0;
        return;
    }
    if (mode == 2 || mode == 4) {
        if (mode == 2) line_.put(0.0f);
        half_.put(0.0f);
        kept(x_) = 0;
        kept(y_) = operands.i16(0);
        if (startedWithParents()) restart();
        return;
    }
    const auto close = [&](float delay) {
        half_.fall(60, engine_.motionRules);
        half_.delay = delay;
    };
    if (mode == 5) {
        line_.put(0.0f);
        close(85.0f);
        return;
    }
    kept(x_) = operands.i16(0);
    line_.look(engine_.motion, engine_.motionRules);
    if (line_.busy()) line_.finish();
    half_.look(engine_.motion, engine_.motionRules);
    if (half_.busy()) half_.finish();
    else half_.put(kUprightHalf);
    float lineDelay = 60.0f;
    if (engine_.script().mayShorten()) {
        const float before = half_.delay;
        close(before);
    } else {
        close(180.0f);
        lineDelay = 240.0f;
    }
    line_.put(kUpright);
    line_.fall(30, engine_.motionRules);
    line_.delay = lineDelay;
}

void PlanetSlit::open(float line, int lineDelay, int lineFrames, float half, int halfDelay) {
    if (now(half_) != 0.0f) return;
    line_.put(line);
    line_.rise(lineFrames, engine_.motionRules);
    line_.delay = static_cast<float>(lineDelay);
    half_.put(half);
    half_.rise(60, engine_.motionRules);
    half_.delay = static_cast<float>(halfDelay);
}

// The layer's scissor, on the old side of a change of picture, too, while the task stands there.
void PlanetSlit::cut(int x, int y, int w, int h) {
    const auto give = [&](Layer& layer) {
        layer.visible = w > 0 && h > 0;
        if (!layer.visible) return;
        layer.scissor = {static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h)};
        layer.clipShape = 0;
    };
    give(engine_.screen().layer(kCutLayer));
    if (wasVisible) give(engine_.screen().oldLayer(kCutLayer));
}

void PlanetSlit::main() {
    while (!ready() || !(visible || wasVisible)) Fiber::yield();

    const int mode = kept(mode_);
    if (mode == 1 || mode == 3) open(kUpright, 0, 30, kUprightHalf, 30);
    if (mode == 2) open(kLevel, 0, 30, kLevelHalf, 30);
    if (mode == 4) open(1280.0f, 45, 60, 38.0f, 105);

    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (kept(mode_) == 4 && engine_.script().mayShorten()) {
            now(line_);
            line_.finish();
            now(half_);
            half_.finish();
        }
        if (const int x = kept(x_); x != 0) {
            const int half = std::min(static_cast<int>(std::ceil(now(half_))), 195);
            cut(x - half, 13, half * 2, 694);
        }
        if (const int y = kept(y_); y != 0) {
            const int half = std::min(static_cast<int>(std::ceil(now(half_))), 221);
            cut(128, y - half, 1024, half * 2);
        }
        const int now4 = kept(mode_);
        if ((now4 == 0 || now4 == 5) && now(line_) == 0.0f && now(half_) == 0.0f) return;
    }
}

void PlanetSlit::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    Canvas& canvas = *engine_.canvas;
    const int mode = kept(mode_);
    const float half = now(half_);
    const auto x = static_cast<float>(kept(x_)), y = static_cast<float>(kept(y_));
    if (kept(x_) != 0) {
        if (half != 0.0f) {
            canvas.fillRectAtTask(x - half, kUprightTop, half + half, kUpright, kBlack, 1);
        } else if (const float line = now(line_); mode == 3) {
            canvas.fillRectAtTask(x, kUprightBottom - line, 1.0f, line, kBlack, 1);
        } else {
            canvas.fillRectAtTask(x, kUprightTop, 1.0f, line, kBlack, 1);
        }
        return;
    }
    const bool wide = mode == 4 || mode == 5;  // over the whole width, half as strong
    const float left = wide ? 0.0f : kLevelLeft;
    const uint32_t colour = wide ? 0x80000000 : kBlack;
    if (half == 0.0f) canvas.fillRectAtTask(left, y, now(line_), 1.0f, colour, 1);
    else canvas.fillRectAtTask(left, y - half, wide ? 1280.0f : kLevel, half + half, colour, 1);
}

bool PlanetSlit::rebuild() {
    if (lastMode_ > 0 && lastMode_ != kept(mode_)) end();
    if (!ImageLinkedTask::rebuild()) return false;
    const int mode = kept(mode_);
    if (mode == 1 || mode == 3) {
        line_.put(0.0f);
        half_.put(kUprightHalf);
        return true;
    }
    if (mode == 2) {
        line_.put(0.0f);
        half_.put(kLevelHalf);
        return true;
    }
    half_.put(0.0f);
    if (mode == 0) end();
    return false;
}

}  // namespace nyan::luca
