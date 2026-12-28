#include "nyan/luca/tasks/mayohiga.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kField = 25255, kSpeck = 25655, kBalls = 25656, kFirstLine = 25256;
constexpr int kLanguages = 3;
constexpr float kFieldX = -165.0f, kFieldY = -710.0f, kFieldScale = 2.5f;
constexpr int kBallSize = 300;

// EXE: SummerPocketsRB.exe's tables. A colour of the ball comes and goes within 10 s, the next one 5 s after it.
using Key = Mayohiga::Key;
constexpr Key kAcross[] = {{145000, -350, 0}};                          // 0x14070a900, from 1900
constexpr Key kDown[] = {{10000, 400, 2}, {20000, 300, 2}};             // 0x14070a920, from 300
constexpr Key kBob[] = {{6000, -40, 1}, {12000, 0, 1}};                 // 0x14070a8a0, from 0
constexpr Key kSize[] = {{4500, 800, 2}, {9000, 1000, 2}};              // 0x14070a7b0, from 1000
constexpr Key kColour[] = {{5000, 255, 0}, {10000, 0, 0}};              // 0x14070a7e0 to 0x14070a8d0, from 0
constexpr int kColourStep = 5000, kColours = 5;

// guess: 145 s are the ball's way over the screen, for the 17 lines of the first part.
constexpr double kFirstLineAt = 6000.0, kLineFade = 1300.0, kLineStays = 5600.0, kFieldFade = 1500.0;

float noise(int number, int salt) {
    uint32_t h = static_cast<uint32_t>(number) * 0x9e3779b1u + static_cast<uint32_t>(salt) * 0x85ebca77u;
    h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15;
    return static_cast<float>(h & 0xffffff) / static_cast<float>(0x1000000);
}
float between(float from, float to, float part) { return from + (to - from) * part; }
}  // namespace

Mayohiga::Mayohiga(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::Selection) = true;
    rule(TaskRule::NoSkipping) = true;
}

// Eight groups of pictures. The first five are what parts 0 to 4 tell. guess: 5, the last meeting, has the two that follow, and 6,
// before the last chapter, the eighth: the beginning once more, up to what that chapter begins with.
Mayohiga::Lines Mayohiga::linesOf(int part) {
    constexpr std::array<int, 7> counts = {17, 15, 13, 15, 17, 41, 9};
    if (part < 0 || part >= static_cast<int>(counts.size())) return {};
    Lines lines{kFirstLine, counts[static_cast<size_t>(part)]};
    for (int i = 0; i < part; ++i) lines.first += counts[static_cast<size_t>(i)] * kLanguages;
    return lines;
}

float Mayohiga::along(int from, std::span<const Key> keys, double ms) {
    int since = 0;
    float value = static_cast<float>(from);
    for (const Key& key : keys) {
        if (ms < key.until) {
            float t = static_cast<float>((ms - since) / (key.until - since));
            if (key.easing == 1) t *= t;
            if (key.easing == 2) t = 1.0f - (1.0f - t) * (1.0f - t);
            return between(value, static_cast<float>(key.value), t);
        }
        value = static_cast<float>(key.value);
        since = key.until;
    }
    return value;
}

Mayohiga::Ball Mayohiga::ballAt(double ms) {
    Ball ball;
    ball.x = along(1900, kAcross, std::fmod(ms, 145000.0));
    ball.y = along(300, kDown, std::fmod(ms, 20000.0)) + along(0, kBob, std::fmod(ms, 12000.0));
    ball.scale = along(1000, kSize, std::fmod(ms, 9000.0)) / 1000.0f;
    for (int i = 0; i < kColours; ++i) {
        const double own = ms - i * kColourStep;
        if (own >= 0.0) ball.colours[static_cast<size_t>(i)] = along(0, kColour, std::fmod(own, double{kColours * kColourStep}));
    }
    return ball;
}

// Three kinds, as far as one picture can tell: many small ones from where the meadow ends up into the sky, some of twice their size from
// a little below it, and a few large ones from the foreground. All get smaller as they rise and begin again.
Mayohiga::Speck Mayohiga::speckAt(int number, double ms) {
    struct Kind {
        int count;
        float from, to;      // where it begins
        float way, wayTo;    // how far up it goes
        float scale, scaleTo;
    };
    constexpr Kind kinds[] = {{64, 385, 415, 180, 430, 0.06f, 0.1f}, {9, 430, 560, 200, 400, 0.15f, 0.21f}, {5, 780, 1080, 300, 500, 0.38f, 0.5f}};
    int of = number;
    const Kind* kind = kinds;
    while (of >= kind->count && kind != std::end(kinds) - 1) of -= kind++->count;
    const double life = 11000.0 + 2000.0 * noise(number, 1);  // (as cSiglusParticle's in LUNARiA.exe)
    const double rounds = ms / life + noise(number, 2);
    const int round = static_cast<int>(rounds);
    const float t = static_cast<float>(rounds - round);
    const int lot = number + round * kSpecks;
    Speck s;
    s.x = noise(lot, 3) * 1920.0f + between(-30.0f, 30.0f, noise(lot, 4)) * t;
    s.y = between(kind->from, kind->to, noise(lot, 5)) - between(kind->way, kind->wayTo, noise(lot, 6)) * t;
    s.scale = between(kind->scale, kind->scaleTo, noise(lot, 7)) * (1.0f - t) * std::min(1.0f, t * 12.0f);
    return s;
}

void Mayohiga::listFiles(FileList& files) {
    for (const int id : {kField, kBalls, kSpeck}) files.add(FileKind::Images, id);
    if (const Lines lines = linesOf(part_); lines.count > 0) files.add(FileKind::Images, lines.first);
}

// The operands: the part, then a number that isn't known. -1 and 99 end what stands there.
void Mayohiga::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    const int part = context->operands().i16(-1);
    if (part < 0 || part == 99) {
        end();
        return;
    }
    if (engine_.script().runsQuietly()) return;
    part_ = part;
    if (!scenery() && linesOf(part).count == 0) return;
    start();
}

void Mayohiga::onStart() {
    over_ = false;
    begun_ = engine_.clock->now();
    if (scenery()) return;
    Script& script = engine_.script();
    takesInput = true;
    engine_.tasks->findActive();
    script.stopSkipping();
    script.context().running = script.context().notAtEnd = false;
}

bool Mayohiga::tapped() {
    if (over_ || engine_.script().mayShorten()) return over_ = true;
    if (!hasFocus()) return false;
    const Input& input = *engine_.input;
    return input.keys.isPressed(Action::GoOn) || input.pointers.tapped(0);
}

void Mayohiga::place() {
    const double ms = engine_.clock->now() - begun_;
    const Ball ball = ballAt(ms);
    for (size_t i = 0; i < balls_.size(); ++i) {
        Image* const image = balls_[i].get();
        if (!image) continue;
        image->place[1].put(ball.x, ball.y);
        image->setScale(ball.scale, kBallSize / 2, kBallSize / 2);
        image->color.fill(static_cast<uint32_t>(std::lround(ball.colours[i])) << 24 | 0xffffff);
    }
    for (size_t i = 0; i < specks_.size(); ++i) {
        Image* const image = specks_[i].get();
        if (!image) continue;
        const Speck s = speckAt(static_cast<int>(i), ms);
        const int middleX = image->canvasWidth() / 2, middleY = image->canvasHeight() / 2;
        image->place[1].put(s.x - static_cast<float>(middleX), s.y - static_cast<float>(middleY));
        image->setScale(s.scale, middleX, middleY);
    }
}

void Mayohiga::main() {
    const auto opened = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    field_ = opened(kField);
    const int fade = static_cast<int>(kFieldFade * 60.0 / 1000.0);
    if (field_) {
        field_->setPlace(static_cast<int>(kFieldX), static_cast<int>(kFieldY));
        field_->setScale(kFieldScale, 0, 0);
        field_->show(fade);
    }
    specks_.clear();
    for (int i = 0; i < kSpecks; ++i) {
        specks_.push_back(opened(kSpeck));
        if (!specks_.back()) break;
        specks_.back()->params.mode = kModeAdd;
        specks_.back()->show(fade);
    }
    for (int i = 0; i < kColours; ++i) {
        PicturePointer<Image>& ball = balls_[static_cast<size_t>(i)] = opened(kBalls);
        if (!ball) break;
        ball->setPart(0, 0, i % 2 * kBallSize, i / 2 * kBallSize, kBallSize, kBallSize);
        ball->show(fade);
    }
    begun_ = engine_.clock->now();
    const auto wait = [this](double until) {  // false: the player wants to go on
        while (engine_.clock->now() < until) {
            place();
            if (tapped()) return false;
            Fiber::yield();
        }
        return true;
    };
    if (scenery())
        for (;;) {
            place();
            Fiber::yield();
        }
    const int lineFade = static_cast<int>(kLineFade * 60.0 / 1000.0), quick = lineFade / 3;
    const Lines lines = linesOf(part_);
    wait(begun_ + kFirstLineAt);
    for (int i = 0; i < lines.count && !over_; ++i) {
        line_ = opened(lines.first + i * kLanguages);
        if (!line_) continue;
        line_->show(lineFade);
        Fiber::yield();  // (what was tapped before is not for this one)
        const double since = engine_.clock->now();
        const bool alone = wait(since + kLineFade + kLineStays);
        line_->fadeOut(alone ? lineFade : quick);
        Fiber::yield();
        while (!over_ && line_ && line_->fades()) {
            place();
            Fiber::yield();
        }
        line_.reset();
    }
    // It stays until the script's next picture is drawn under it, then goes away.
    if (engine_.script().startedWithParents()) engine_.script().goOn();
    for (const auto& node : list_.nodes())
        if (Image* const image = node->image()) image->fadeOut(40);
    while (field_ && field_->fades()) {
        place();
        Fiber::yield();
    }
}

void Mayohiga::draw(DrawStep step) {
    // Under the message window while the script tells its own texts, else over everything of the scene.
    if (step == (scenery() ? DrawStep::MessageUnder : DrawStep::SceneTop)) list_.draw();
}

}  // namespace nyan::luca
