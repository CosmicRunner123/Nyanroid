#include "nyan/luca/tasks/summer_effects.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/tasks/mayohiga.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

// ---- a flash ---------------------------------------------------------------------------------------------------------------------

SceneFlash::SceneFlash(Engine& engine) : Task(*engine.tasks), engine_(engine) {}

double SceneFlash::strengthAt(double ms, int up, int times, int away) {
    const double step = std::max(up, 1), last = step * (2 * std::max(times, 1) - 1);
    if (ms <= last) {
        const double phase = std::fmod(ms, 2 * step);
        return phase <= step ? phase / step : 2.0 - phase / step;
    }
    const double left = 1.0 - (ms - last) / std::max(away, 1);
    return left > 0.0 ? left * left : -1.0;
}

void SceneFlash::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context || engine_.script().runsQuietly() || engine_.script().mayShorten()) return;
    OperandReader operands = context->operands();
    up_ = operands.i16(100);
    times_ = operands.i16(1);
    operands.i16();
    away_ = operands.i16(1500);
    const int red = operands.i16(255), green = operands.i16(255), blue = operands.i16(255);
    colour_ = static_cast<uint32_t>(blue & 255) << 16 | static_cast<uint32_t>(green & 255) << 8 | static_cast<uint32_t>(red & 255);
    since_ = engine_.clock->now();
    strength_ = 0.0;
    end();
    start();
}

void SceneFlash::main() {
    while (!engine_.script().mayShorten() && (strength_ = strengthAt(engine_.clock->now() - since_, up_, times_, away_)) >= 0.0) Fiber::yield();
}

void SceneFlash::draw(DrawStep step) {
    if (step != DrawStep::MessageUnder || strength_ <= 0.0) return;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), static_cast<uint32_t>(255.0 * strength_) << 24 | colour_, kModeNormal);
}

// ---- butterflies -----------------------------------------------------------------------------------------------------------------

namespace {
constexpr double kButterflyFade = 1000.0;
}

Butterflies::Rules Butterflies::single() {
    return {Way::One, {{725, {{0, 0, 217, 224}}, 221, 0, {444, 0, 172, 224}}, {723, {{0, 0, 221, 224}}, 221, 0, {446, 0, 172, 224}},
                       {729, {{0, 0, 626, 648}}, 627, 0, {1256, 0, 484, 648}}, {728, {{0, 0, 626, 648}}, 627, 0, {1254, 0, 480, 648}}}};
}

Butterflies::Rules Butterflies::sideways() {
    Rules rules = single();
    rules.films[0] = {727, {{0, 0, 217, 224}}, 217, 0, {438, 0, 172, 224}};
    rules.films[1] = {726, {{0, 0, 217, 224}}, 219, 0, {440, 0, 172, 224}};
    return rules;
}

Butterflies::Rules Butterflies::threes() { return {Way::Group, {{709, {{0, 0, 218, 224}, {222, 0, 218, 224}, {440, 0, 216, 224}}, 0, 240}}}; }
Butterflies::Rules Butterflies::fours() {
    return {Way::Group, {{710, {{116, 0, 220, 224}, {500, 0, 174, 180}, {336, 0, 164, 168}, {0, 0, 112, 112}}, 0, 240}}};
}
Butterflies::Rules Butterflies::tens() {
    return {Way::Group, {{712, {{948, 4, 432, 440}, {472, 4, 472, 484}, {0, 4, 472, 484}, {1380, 4, 384, 396}, {1772, 4, 296, 308}, {2070, 4, 256, 264},
                                {2328, 0, 196, 200}, {2072, 268, 172, 176}, {2328, 200, 172, 176}, {1768, 312, 148, 152}}}}};
}
Butterflies::Rules Butterflies::setFree() {
    return {Way::Group, {{718, {{0, 0, 220, 224}, {220, 0, 220, 224}, {440, 0, 220, 224}, {660, 0, 220, 224}, {880, 0, 220, 224}}, 0, 224}}, true};
}
Butterflies::Rules Butterflies::rising() {
    return {Way::Placed, {{720, {{8, 8, 368, 376}, {392, 8, 368, 376}, {776, 8, 368, 376}, {1160, 8, 368, 376}, {1544, 8, 368, 376}, {8, 396, 368, 376}, {392, 396, 368, 376}, {776, 396, 368, 376}}, 0, 0, {}, Film::Alpha::None}}};
}
Butterflies::Rules Butterflies::onDay(int day) {
    switch (day) {
        case 803: return {Way::Group, {{721, {{0, 0, 216, 224}}, 217, 0, {620, 64, 168, 196}}}};
        case 817: return {Way::Group, {{713, {{156, 16, 328, 336}}, 674, 0}}};
        case 819: return {Way::Group, {{714, {{0, 0, 288, 292}, {292, 0, 256, 260}, {552, 0, 224, 228}, {780, 0, 224, 228}, {1008, 0, 224, 228}, {1236, 0, 192, 194}}}}};
        default: return {Way::Group, {{719, {{0, 0, 480, 488}}, 528, 0}}};
    }
}
Butterflies::Rules Butterflies::line() { return {Way::Line, {{717, {{}}}}}; }

Butterflies::Butterflies(Engine& engine, Rules rules) : Task(*engine.tasks), engine_(engine), rules_(std::move(rules)), list_(engine) {}

void Butterflies::listFiles(FileList& files) {
    for (const Film& film : rules_.films) files.add(FileKind::Images, film.picture);
}

Butterflies::Place Butterflies::spread(int number, int count) {
    if (count <= 1) return {};
    const double angle = number * 2.399963, out = std::sqrt((number + 0.5) / count);  // as the seeds of a sunflower
    return {static_cast<float>(620.0 * out * std::cos(angle)), static_cast<float>(330.0 * out * std::sin(angle))};
}

Butterflies::Place Butterflies::swayAt(int number, double ms) {
    const double t = ms * 2.0 * 3.14159265358979 / 1000.0, phase = number * 1.7;
    return {static_cast<float>(26.0 * std::sin(t / 7.3 + phase) - 26.0 * std::sin(phase)), static_cast<float>(16.0 * std::sin(t / 4.1 + phase) - 16.0 * std::sin(phase))};
}

void Butterflies::add(const Film& film, size_t body, Place place, float size, double fade) {
    Animal animal;
    animal.place = place;
    animal.size = size;
    animal.number = static_cast<int>(animals_.size());
    animal.since = engine_.clock->now();
    animal.fade = std::max(fade, 1.0);
    const auto opened = [&](Body part, int dx, int dy) {
        Image* const image = part.width == 0 && rules_.way != Way::Line ? nullptr : list_.open(film.picture);
        if (!image) return PicturePointer<Image>();
        if (part.width != 0) {
            // A film whose alpha is one half of it lies in the texture blown up to the size of the whole.
            const int across = film.alpha == Film::Alpha::Left ? 2 : 1, down = film.alpha == Film::Alpha::Top ? 2 : 1;
            image->setPart(0, 0, static_cast<float>((part.x + dx) * across), static_cast<float>((part.y + dy) * down), part.width * across, part.height * down);
            image->setSize(part.width, part.height);
        }
        image->show();
        return list_.track(*image);
    };
    const Body part = film.bodies[body % film.bodies.size()];
    animal.dust = opened(film.dust, 0, 0);
    if (film.glowX != 0 || film.glowY != 0) animal.glow = opened(part, film.glowX, film.glowY);
    animal.sharp = opened(part, 0, 0);
    animals_.push_back(std::move(animal));
}

void Butterflies::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    OperandReader operands = context->operands();
    const int first = operands.i16();
    const auto begin = [&](bool anew) {
        if (engine_.script().runsQuietly()) return false;
        if (anew || leavingAt_ >= 0.0) drop();
        until_ = -1.0;
        strength_ = 1.0;
        return true;
    };
    switch (rules_.way) {
        case Way::One: {
            if (first < 0) return leave(kButterflyFade);
            const bool right = operands.i16() != 0, near = operands.i16() == 2;
            Place place;
            place.x = static_cast<float>(operands.i16());
            place.y = static_cast<float>(operands.i16());
            const int time = operands.i32(-1), fade = operands.i32();
            if (!begin(true)) return;
            add(rules_.films[static_cast<size_t>(right ? 1 : 0) + (near ? 2 : 0)], 0, place, 1.0f, fade > 0 ? fade : kButterflyFade);
            if (time > 0) until_ = engine_.clock->now() + time;
            break;
        }
        case Way::Placed: {
            const Place place{static_cast<float>(operands.i16()), static_cast<float>(operands.i16())};
            const int size = operands.i16(), time = operands.i16();
            if (size <= 0) return leave(kButterflyFade);
            if (!begin(first == 0)) return;
            add(rules_.films[0], static_cast<size_t>(std::max(first, 0)), place, static_cast<float>(size) / 1000.0f, kButterflyFade + time);
            break;
        }
        case Way::Group: {
            if (first <= 0) return leave(kButterflyFade);
            if (!begin(true)) return;
            const int count = rules_.byCount ? first : static_cast<int>(rules_.films[0].bodies.size());
            for (int i = 0; i < count; ++i) add(rules_.films[0], static_cast<size_t>(i), spread(i, count), 1.0f, kButterflyFade);
            break;
        }
        case Way::Line: {
            const int strength = operands.i16(255);
            operands.i16();
            if (operands.i16() < 0) return leave(kButterflyFade);
            if (!begin(true)) return;
            add(rules_.films[0], 0, {}, 1.0f, 1.0);
            strength_ = strength / 255.0;
            break;
        }
    }
    if (state() != State::Started) start();
}

void Butterflies::leave(double ms) {
    if (animals_.empty() || leavingAt_ >= 0.0) return;
    if (engine_.script().runsQuietly()) return leaveAtOnce();
    leavingAt_ = engine_.clock->now();
    leavingFor_ = ms;
}

void Butterflies::leaveAtOnce() {
    drop();
    end();
}

void Butterflies::drop() {
    for (Animal& animal : animals_)
        for (auto* const picture : {&animal.dust, &animal.glow, &animal.sharp})
            if (Image* const image = picture->get()) list_.remove(*image);
    animals_.clear();
    leavingAt_ = until_ = -1.0;
}

void Butterflies::main() {
    while (!animals_.empty()) {
        step();
        Fiber::yield();
    }
}

void Butterflies::step() {
    const double now = engine_.clock->now();
    if (until_ >= 0.0 && now >= until_) leave(kButterflyFade), until_ = -1.0;
    const double away = leavingAt_ < 0.0 ? 1.0 : 1.0 - (now - leavingAt_) / leavingFor_;
    if (away <= 0.0) return drop();
    for (Animal& animal : animals_) {
        const double ms = now - animal.since;
        const int alpha = static_cast<int>(255.0 * away * strength_ * std::min(ms / animal.fade, 1.0));
        const Place sway = swayAt(animal.number, ms);
        for (const auto& [picture, share] : {std::pair(&animal.dust, 255), std::pair(&animal.glow, 200), std::pair(&animal.sharp, 255)}) {
            Image* const image = picture->get();
            if (!image) continue;
            image->setAlpha(alpha * share / 255);
            if (rules_.way == Way::Line) continue;
            image->setPlace(static_cast<float>(width) / 2 + animal.place.x + sway.x - image->width / 2, static_cast<float>(height) / 2 + animal.place.y + sway.y - image->height / 2);
            image->setScale(animal.size, static_cast<int>(image->width / 2), static_cast<int>(image->height / 2));
        }
    }
}

void Butterflies::draw(DrawStep step) {
    if (step == DrawStep::MessageUnder) list_.draw();
}

// ---- a view that goes past again and again ----------------------------------------------------------------------------------------

namespace {
constexpr float kPanScale = 1.5f;
constexpr int kPanHeld = 99;
constexpr double kFrame = 1000.0 / 60.0;
}  // namespace

PanLoop::PanLoop(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {
    rule(TaskRule::OldPictureMoves) = true;
}

std::array<PanLoop::Round, 2> PanLoop::roundsAt(double ms, double length, double together) {
    length = std::max(length, 1.0);
    together = std::clamp(together, 0.0, length / 2);
    const double each = length - together;  // from one beginning to the next
    const double number = std::floor(ms / each), own = ms - number * each;
    std::array<Round, 2> rounds;
    if (number > 0 && own < together) rounds[0] = {(own + each) / length, 1.0, true};
    rounds[1] = {own / length, rounds[0].seen ? own / together : 1.0, true};
    return rounds;
}

void PanLoop::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    OperandReader operands = context->operands();
    const int how = operands.i16();
    if (how == kPanHeld) {
        heldAt_ = engine_.clock->now() - since_;
        return;
    }
    if (engine_.script().runsQuietly()) return end();
    if (how <= 0) {  // it goes with the next picture
        if (startedWithParents()) wasVisible = false, afterWipe = 2;
        return;
    }
    end();
    picture_ = operands.i16();
    from_[0] = operands.i16(), to_[0] = operands.i16();
    from_[1] = operands.i16(), to_[1] = operands.i16();
    together_ = operands.i16() * kFrame;
    length_ = operands.i32(1);
    since_ = engine_.clock->now();
    heldAt_ = -1.0;
    pictureLayer = 0;
    pictureGroup = static_cast<uint8_t>(engine_.screen().picture(0, 0).above);
    pictureOrder = 0x7fff;
    visible = wasVisible = false;
    leaveWithPicture = 1;
    start();
}

void PanLoop::main() {
    std::array<PicturePointer<Image>, 2> views;
    for (auto& view : views)
        if (Image* const image = list_.open(picture_)) image->show(), view = list_.track(*image);
    for (;;) {
        const auto rounds = roundsAt(heldAt_ >= 0.0 ? heldAt_ : engine_.clock->now() - since_, length_, together_);
        for (size_t i = 0; i < views.size(); ++i) {
            Image* const image = views[i].get();
            if (!image) continue;
            const float way = static_cast<float>(rounds[i].way);
            image->setPlace(static_cast<float>(width - image->ownWidth) / 2 + from_[0] + (to_[0] - from_[0]) * way,
                            static_cast<float>(height - image->ownHeight) / 2 + from_[1] + (to_[1] - from_[1]) * way);
            image->setScale(kPanScale, image->ownWidth / 2, image->ownHeight / 2);
            image->setAlpha(rounds[i].seen ? static_cast<int>(255.0 * rounds[i].alpha) : 0);
        }
        Fiber::yield();
    }
}

void PanLoop::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

// ---- lines from a picture ----------------------------------------------------------------------------------------------------------

namespace {
constexpr int kVoiceSheet = 25642, kThoughtSheets = 25642, kLoveSheet = 25648, kSheetStep = 3;
constexpr double kSheetFade = 500.0, kVoiceFade = 1000.0;
}  // namespace

SheetLines::SheetLines(Engine& engine, Kind kind) : Task(*engine.tasks), engine_(engine), kind_(kind), list_(engine) {}

void SheetLines::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    if (engine_.script().runsQuietly()) return end();
    OperandReader operands = context->operands();
    const double now = engine_.clock->now();
    const int line = operands.i16(-1);
    const auto leave = [&](double ms) {
        for (Line& shown : lines_)
            if (shown.until < 0.0 || shown.until > now) shown.until = now + ms;
    };
    if (line < 0) return leave(kSheetFade);
    if (kind_ == Kind::Voice) {
        operands.i16();
        operands.i16();
        // Three times for each line: it comes, it goes after the voice, and it is gone.
        if (operands.i16() == 0) return add(kVoiceSheet, line, 0.0f, 0.0f, -1.0);
        return leave(kVoiceFade);
    }
    const auto x = static_cast<float>(operands.i16()), y = static_cast<float>(operands.i16());
    if (kind_ == Kind::Love) return add(kLoveSheet, line, x, y, operands.i16());
    operands.text();
    const int time = operands.i16();
    operands.i16();
    add(kThoughtSheets + (std::clamp<int>(operands.i16(), 1, 4) - 1) * kSheetStep, line, x, y, time);
}

void SheetLines::add(int sheet, int line, float x, float y, double ms) {
    Image* const image = list_.open(sheet);
    if (!image) return;
    image->show();
    image->setAlpha(0);
    const double now = engine_.clock->now();
    lines_.push_back({list_.track(*image), now, ms < 0.0 ? -1.0 : now + ms});
    const int w = image->ownWidth;
    image->setPart((static_cast<float>(width) - w) / 2 + x, static_cast<float>(height - kLineHeight) / 2 + y, 0.0f, static_cast<float>(line * kLineHeight), w, kLineHeight);
    if (state() != State::Started) start();
}

void SheetLines::main() {
    const double fade = kind_ == Kind::Voice ? kVoiceFade : kSheetFade;
    while (!lines_.empty()) {
        const double now = engine_.clock->now();
        std::erase_if(lines_, [&](Line& line) {
            Image* const image = line.picture.get();
            if (!image) return true;
            // Its time is over when it has gone.
            const double left = line.until < 0.0 ? 1.0 : (line.until - now) / fade;
            if (left <= 0.0) {
                list_.remove(*image);
                return true;
            }
            image->setAlpha(static_cast<int>(255.0 * std::min({(now - line.since) / fade, left, 1.0})));
            return false;
        });
        Fiber::yield();
    }
}

void SheetLines::draw(DrawStep step) {
    if (step == DrawStep::MessageUnder) list_.draw();
}

// ---- the words of a page -----------------------------------------------------------------------------------------------------------

namespace {
constexpr int kCaptionText = 40, kCaptionLine = 56, kCaptionBottom = 60, kCaptionAhead = 60;
constexpr double kCaptionFade = 500.0;
}  // namespace

PageCaption::PageCaption(Engine& engine) : Task(*engine.tasks), engine_(engine) {}

std::vector<std::u16string> PageCaption::linesOf(std::u16string_view text) {
    std::vector<std::u16string> lines;
    while (!text.empty()) {
        const size_t end = text.find(u"$d");
        lines.emplace_back(text.substr(0, end));
        if (end == std::u16string_view::npos) break;
        text.remove_prefix(end + 2);
    }
    return lines;
}

void PageCaption::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    if (engine_.script().runsQuietly()) return end();
    OperandReader operands = context->operands();
    operands.i16();  // group and place, -1: nothing of it stays in a save
    operands.i16();
    operands.i32();  // the number of the page
    const int how = operands.i32();
    if (how == 1 || how == 2 || how < 0) {
        if (until_ < 0.0) until_ = engine_.clock->now() + kCaptionFade;
        return;
    }
    end();
    for (auto& text : texts_) text.clear();
    Context walker = Context::light(*context);
    walker.notAtEnd = true;
    for (int i = 0; i < kCaptionAhead && walker.started && walker.notAtEnd; ++i) {
        const int command = walker.fetch();
        if (walker.runOwn()) continue;
        if (command == static_cast<int>(Op::MESSAGE) || command == static_cast<int>(Op::SELECT)) break;
        if (command != static_cast<int>(Op::LOG_BEGIN)) continue;
        OperandReader& words = walker.operands();
        words.s8();
        words.i16();
        for (auto& text : texts_) text = linesOf(words.text().str());
        break;
    }
    if (texts_[1].empty() && texts_[2].empty()) return;
    since_ = engine_.clock->now();
    until_ = -1.0;
    alpha_ = 0;
    start();
}

void PageCaption::main() {
    for (;;) {
        const double now = engine_.clock->now();
        if (until_ >= 0.0 && now >= until_) return;
        alpha_ = static_cast<int>(255.0 * std::min({(now - since_) / kCaptionFade - 1.0, until_ < 0.0 ? 1.0 : (until_ - now) / kCaptionFade, 1.0}));
        Fiber::yield();
    }
}

void PageCaption::draw(DrawStep step) {
    if (step != DrawStep::SceneOver || alpha_ <= 0 || engine_.language == Language{}) return;
    const auto& lines = texts_[static_cast<size_t>(engine_.language)];
    const int all = static_cast<int>(lines.size()) * kCaptionLine, top = height - kCaptionBottom - all;
    engine_.canvas->fillRectAtTask(0.0f, static_cast<float>(top - 20), static_cast<float>(width), static_cast<float>(all + 40), static_cast<uint32_t>(alpha_ / 2) << 24, kModeNormal);
    for (size_t i = 0; i < lines.size(); ++i)
        drawTextsCentred(*engine_.fonts, static_cast<float>(width) / 2, static_cast<float>(top + static_cast<int>(i) * kCaptionLine), kCaptionText, static_cast<uint32_t>(alpha_) << 24 | 0xffffff, {lines[i], lines[i], lines[i]});
}

// ---- the ball of light -------------------------------------------------------------------------------------------------------------

namespace {
constexpr int kBalls = 25656, kBallSize = 300;
constexpr double kBallFade = 1000.0, kBallBegun = 25000.0;  // all colours have been there once
}  // namespace

LightBall::LightBall(Engine& engine) : Task(*engine.tasks), engine_(engine), list_(engine) {}

void LightBall::startFromScript(ScriptVm& script) {
    Context* const context = script.asContext();
    if (!context) return;
    if (engine_.script().runsQuietly()) return end();
    OperandReader operands = context->operands();
    const double now = engine_.clock->now();
    if (operands.i16() <= 0) {
        if (until_ < 0.0 || until_ > now + kBallFade) until_ = now + kBallFade;
        return;
    }
    end();
    x_ = static_cast<float>(operands.i16());
    y_ = static_cast<float>(operands.i16());
    const int time = operands.i32(-1);
    since_ = now;
    until_ = time > 0 ? now + time + kBallFade : -1.0;
    start();
}

void LightBall::main() {
    std::array<PicturePointer<Image>, std::tuple_size_v<decltype(Mayohiga::Ball::colours)>> balls;
    for (size_t i = 0; i < balls.size(); ++i) {
        Image* const image = list_.open(kBalls);
        if (!image) return;
        image->setPart(0, 0, static_cast<float>(i % 2 * kBallSize), static_cast<float>(i / 2 * kBallSize), kBallSize, kBallSize);
        image->show();
        balls[i] = list_.track(*image);
    }
    const float middle = Mayohiga::ballAt(0.0).y;
    for (;;) {
        const double now = engine_.clock->now();
        if (until_ >= 0.0 && now >= until_) return;
        const double strength = std::min({(now - since_) / kBallFade, until_ < 0.0 ? 1.0 : (until_ - now) / kBallFade, 1.0});
        const Mayohiga::Ball ball = Mayohiga::ballAt(kBallBegun + now - since_);
        for (size_t i = 0; i < balls.size(); ++i) {
            Image* const image = balls[i].get();
            if (!image) continue;
            image->setPlace(static_cast<float>(width - kBallSize) / 2 + x_, static_cast<float>(height - kBallSize) / 2 + y_ + (ball.y - middle) / 4);
            image->setScale(ball.scale, kBallSize / 2, kBallSize / 2);
            image->setAlpha(static_cast<int>(ball.colours[i] * strength));
        }
        Fiber::yield();
    }
}

void LightBall::draw(DrawStep step) {
    if (step == DrawStep::MessageUnder) list_.draw();
}

}  // namespace nyan::luca
