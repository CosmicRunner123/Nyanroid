#include "nyan/luca/tasks/mayohiga.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "../custom_moves_lunaria_parts.hpp"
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
constexpr int kField = 25255, kBalls = 25656, kFirstLine = 25256;
constexpr int kLanguages = 3;
constexpr float kFieldX = -165.0f, kFieldY = -710.0f, kFieldScale = 2.5f;
constexpr int kBallSize = 300;

// Data: SummerPocketsRB.exe's lists. A colour of the ball comes and goes within 10 s, the next one 5 s after it. PC screenshot, 12.62 s
// after the start: size and bobbing have begun anew by then. guess: so do the others at their ends.
using Key = Mayohiga::Key;
constexpr Key kAcross[] = {{0, 145000, -350, 0}};                        // 0x14070a908, from 1900
constexpr Key kDown[] = {{0, 10000, 400, 2}, {10000, 20000, 300, 2}};    // 0x14070a928, from 300
constexpr Key kBob[] = {{0, 6000, -40, 1}, {6000, 12000, 0, 1}};         // 0x14070a8a8, from 0
constexpr Key kSize[] = {{0, 4500, 800, 2}, {4500, 9000, 1000, 2}};      // 0x14070a7b8, from 1000
constexpr Key kColour[] = {{0, 5000, 255, 0}, {5000, 10000, 0, 0}};      // 0x14070a7e8, 818, 848, 878 and 8d8, from 0
constexpr int kColourStep = 5000, kColours = 5;
}  // namespace

Mayohiga::Mayohiga(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::Selection) = true;
    rule(TaskRule::NoSkipping) = true;
}

// Eight groups of pictures, by their names, and seven parts. The first five are what parts 0 to 4 tell. guess: 5, the last meeting, has
// the two that follow, and 6, before the last chapter, the eighth, which ends with what that chapter begins with.
Mayohiga::Lines Mayohiga::linesOf(int part) {
    constexpr std::array<int, 7> counts = {17, 15, 13, 15, 17, 41, 9};
    if (part < 0 || part >= static_cast<int>(counts.size())) return {};
    Lines lines{kFirstLine, counts[static_cast<size_t>(part)]};
    for (int i = 0; i < part; ++i) lines.first += counts[static_cast<size_t>(i)] * kLanguages;
    return lines;
}

// The lists have the form of those LUNARiA.exe's custom moves walk, and that exe says how a value goes between two keys: 0x140368460.
float Mayohiga::along(int from, std::span<const Key> keys, double ms) { return lunaria_moves::keyed(keys, static_cast<int>(ms), from).value; }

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

void Mayohiga::listFiles(FileList& files) {
    for (const int id : {kField, kBalls}) files.add(FileKind::Images, id);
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
    if (linesOf(part).count == 0) {  // 10 and 11: the script goes on at once and has texts of its own; what is shown is not known
        engine_.log("Luca System: part " + std::to_string(part) + " of task::Mayohiga is not known (its code can't be read); the story goes on without it");
        return;
    }
    part_ = part;
    start();
}

void Mayohiga::onStart() {
    over_ = false;
    begun_ = engine_.clock->now();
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
}

void Mayohiga::main() {
    const auto opened = [this](int id) {
        Image* const image = list_.open(id);
        return image ? list_.track(*image) : PicturePointer<Image>();
    };
    field_ = opened(kField);
    if (field_) {
        field_->setPlace(static_cast<int>(kFieldX), static_cast<int>(kFieldY));
        field_->setScale(kFieldScale, 0, 0);
        field_->show();
    }
    for (int i = 0; i < kColours; ++i) {
        PicturePointer<Image>& ball = balls_[static_cast<size_t>(i)] = opened(kBalls);
        if (!ball) break;
        ball->setPart(0, 0, i % 2 * kBallSize, i / 2 * kBallSize, kBallSize, kBallSize);
        ball->show();
    }
    begun_ = engine_.clock->now();
    // When a line comes and goes by itself is not known: each stands until the player goes on, as a message does.
    const Lines lines = linesOf(part_);
    for (int i = 0; i < lines.count && !over_; ++i) {
        line_ = opened(lines.first + i * kLanguages);
        if (!line_) continue;
        line_->show();
        do {
            place();
            Fiber::yield();
        } while (!tapped());
        list_.remove(*line_);
        line_.reset();
    }
    if (engine_.script().startedWithParents()) engine_.script().goOn();
}

void Mayohiga::draw(DrawStep step) {
    if (step == DrawStep::SceneTop) list_.draw();
}

}  // namespace nyan::luca
