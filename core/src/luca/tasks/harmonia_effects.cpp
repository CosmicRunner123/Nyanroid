#include "nyan/luca/tasks/harmonia_effects.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Every address here is HarmoniaFHD.exe's.

namespace {

// The exe seeds from the performance counter (0x140276bc0).
uint32_t seedNow(Engine& engine) { return static_cast<uint32_t>(static_cast<int64_t>(engine.clock->time().milliseconds() * 10000.0)); }

int frames(int ms) { return ms * 60 / 1000; }

// The rest of a division, 0 for one by 0: nothing is drawn from the generator then.
int below(RandomGenerator& random, int limit) { return limit != 0 ? random.next() % limit : 0; }

// cvttss2si: what does not fit is the smallest number.
int whole(float value) {
    if (!(value > -2147483648.0f && value < 2147483648.0f)) return std::numeric_limits<int>::min();
    return static_cast<int>(value);
}

}  // namespace

// ---- SandStorm

namespace {

struct Sheet {
    int id, thin, full;  // its picture, and its alpha in mode 1 and in the others
};
constexpr std::array<Sheet, SandStorm::kPictures / 2> kSheets{{
    {64006, 96, 255}, {64006, 96, 255}, {64005, 96, 255}, {64004, 96, 255}, {64001, 48, 96}, {64001, 48, 96},
    {64000, 48, 96}, {64000, 48, 96}, {64003, 32, 64}, {64002, 16, 48}, {64002, 16, 48},
}};
// One goes round for ever, from its size times (x, y) to where it belongs, in so many ms.
struct Mover {
    int picture, msX, msY, x, y;
};
constexpr std::array<Mover, 8> kMovers{{
    {0, 40000, 40000, -1, 0}, {2, 35000, 35000, -1, 0}, {4, 30000, 30000, -1, 0}, {6, 25000, 25000, -1, 0},
    {8, 20000, 20000, -1, -1}, {12, 15000, 15000, -1, -1}, {16, 18000, 18000, 0, -1}, {18, 24000, 16000, -1, -1},
}};
// The others lie beside one of them.
struct Follower {
    int picture, mover, x, y;
};
constexpr std::array<Follower, 14> kFollowers{{
    {1, 0, 1, 0}, {3, 2, 1, 0}, {5, 4, 1, 0}, {7, 6, 1, 0}, {9, 8, 0, 1}, {10, 8, 1, 0}, {11, 8, 1, 1},
    {13, 12, 0, 1}, {14, 12, 1, 0}, {15, 12, 1, 1}, {17, 16, 0, 1}, {19, 18, 0, 1}, {20, 18, 1, 0}, {21, 18, 1, 1},
}};

}  // namespace

SandStorm::SandStorm(Engine& engine) : ImageLinkedTask(engine), list_(engine) {}

void SandStorm::startFromScript(ScriptVm& script) {
    if (readPlace(script)) mode_ = script.asContext()->operands().i16(1);
}

void SandStorm::main() {
    for (Image*& picture : pictures_) picture = &list_.add();
    for (size_t i = 0; i < pictures_.size(); ++i) {
        const Sheet& sheet = kSheets[i / 2];
        Image& picture = *pictures_[i];
        while (!picture.open(sheet.id)) Fiber::yield();
        picture.setAlpha(mode_ == 1 ? sheet.thin : sheet.full);
        picture.smooth = 0;
    }
    // 0x140352560
    for (const Mover& way : kMovers) {
        Image& picture = *pictures_[static_cast<size_t>(way.picture)];
        picture.place[0].x.put(static_cast<float>(picture.canvasWidth() * way.x));
        picture.place[1].y.put(static_cast<float>(picture.canvasHeight() * way.y));
        picture.move[0].setAgain(picture.place[0], engine_.motionRules, 0.0f, 0.0f, frames(way.msX), 0);
        if (way.y != 0) picture.move[1].setAgain(picture.place[1], engine_.motionRules, 0.0f, 0.0f, frames(way.msY), 0);
        picture.show();
    }
    // 0x140352730
    for (const Follower& beside : kFollowers) {
        Image& picture = *pictures_[static_cast<size_t>(beside.picture)];
        picture.setPlace2(picture.canvasWidth() * beside.x, picture.canvasHeight() * beside.y);
        picture.linked = pictures_[static_cast<size_t>(beside.mover)];
        picture.linkedSlot = 0;
        picture.linkedShakes = false;
        picture.show();
    }
    for (;;) Fiber::yield();
}

void SandStorm::prepareDraw() {
    list_.prepareDraw();
    for (Image* picture : pictures_) {
        if (picture && picture->linked) picture->place[1].y = picture->linked->place[1].y;  // linkedSlot has x alone
    }
}

void SandStorm::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    for (Image* picture : pictures_) {
        if (picture) picture->drawPlain(255);
    }
}

// ---- SionaHorrorFlash

SionaHorrorFlash::SionaHorrorFlash(Engine& engine) : ImageLinkedTask(engine), random_(seedNow(engine)) {
    since_ = engine.clock->now();
    light_.skips = true;
}

namespace {
constexpr int kThunder = 200050, kThunderChannel = 7;
}

void SionaHorrorFlash::listFiles(FileList& files) { files.add(FileKind::Effects, kThunder); }

void SionaHorrorFlash::onStart() {
    since_ = engine_.clock->now() - (std::isnan(kept_) ? 0.0 : kept_);
    kept_ = std::numeric_limits<double>::quiet_NaN();
    step_ = 3;
    wait_ = 4000;
    if (!(light_.state == Fader<int>::Rising && light_.delay != 0.0f) && light_.state != Fader<int>::Off) light_.switchOff();
}

void SionaHorrorFlash::main() {
    which_ = 0;
    const auto moves = [&] {
        light_.look(engine_.motion, engine_.motionRules);
        return light_.busy();
    };
    for (;; Fiber::yield()) {
        if (step_ == 0) {
            const int strength = random_.next() % 191;
            light_.put(strength + 64);
            light_.rise(0);
            ScriptSounds::Effect effect;
            effect.channel = which_ + kThunderChannel;
            effect.id = kThunder;
            effect.volume = std::pow(10.0f, (static_cast<float>(strength) / 255.0f + 0.25f) / 20.0f);
            effect.endMs = (191 - strength) * 2;
            engine_.scriptSounds().playEffect(effect);
            which_ ^= 1;
            ++step_;
        }
        if (step_ == 1) {
            if (moves()) continue;
            light_.fall(180);
            ++step_;
        }
        if (step_ == 2) {
            if (moves()) continue;
            since_ = engine_.clock->now();
            wait_ = random_.next() % 5000 + 7500;
            ++step_;
        }
        if (step_ == 3 && static_cast<double>(wait_) <= engine_.clock->now() - since_) step_ = 0;
    }
}

void SionaHorrorFlash::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    light_.look(engine_.motion, engine_.motionRules);
    if (light_.value() == 0) return;
    const uint32_t alpha = static_cast<uint32_t>(std::min(light_.value(), 0xff)) << 24;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), alpha | 0xffffff, 2);
}

void SionaHorrorFlash::resetFields() {
    kept_ = engine_.clock->now() - since_;
    step_ = 0;
    if (!(light_.state == Fader<int>::Rising && light_.delay != 0.0f) && light_.state != Fader<int>::Off) light_.switchOff();
    SoundRecords& records = engine_.script().context().sounds;
    for (int channel = kThunderChannel; channel < kThunderChannel + 2; ++channel) {
        engine_.sound->effect(channel).stop(0);
        SoundRecord& record = records.effects[static_cast<size_t>(channel)];
        record.id = record.mode = 0;
        record.pan = 0;
        record.gain = 0.0f;
        record.sounded = false;
    }
}

// ---- CollapseNoise

CollapseNoise::CollapseNoise(Engine& engine) : ImageLinkedTask(engine), random_(seedNow(engine)) {}

void CollapseNoise::setKind(int kind) {
    kind_ = kind;
    const auto set = [&](int upright, int across, int boxes, int from, int to) {
        upright_ = upright;
        across_ = across;
        boxes_ = boxes;
        sizeFrom_ = from;
        sizeTo_ = to;
    };
    switch (kind) {
        case 0:
        case 1: return set(5, 0, 20, 2, 6);
        case 2: return set(10, 0, 20, 8, 12);
        case 4: return set(10, 10, 20, 32, 64);
        case 10: return set(5, 0, 0, sizeFrom_, sizeTo_);
        default: return;
    }
}

void CollapseNoise::startFromScript(ScriptVm& script) {
    if (readPlace(script)) setKind(script.asContext()->operands().i16(1));
}

void CollapseNoise::writeState(Bytes& out) { out.push_back(static_cast<uint8_t>(kind_)); }
void CollapseNoise::readState(ByteReader& in) { setKind(in.remaining() == 0 ? 0 : static_cast<int8_t>(in.u8())); }

void CollapseNoise::main() {
    for (Box& box : box_) box.until = engine_.clock->counter();
    for (;;) Fiber::yield();
}

// A line begins anywhere and runs away from there; how far depends on how long it lasts.
void CollapseNoise::moveLines(std::array<Line, kLines>& lines, int count, int size) {
    for (size_t i = 0; i < static_cast<size_t>(count); ++i) {
        Line& line = lines[i];
        line.place.look(engine_.motion, engine_.motionRules);
        if (line.place.busy()) continue;
        const int from = below(random_, size);
        const int speed = 22 - random_.next() % 172;
        const int time = random_.next() % 60;
        line.place.put(from);
        const int to = whole(static_cast<float>(speed) / (static_cast<float>(time) / 20.0f) + static_cast<float>(from));
        line.place.glide(to, time + 4);
        line.alpha = random_.next() & 63;
    }
}

void CollapseNoise::prepareDraw() {
    Screen& screen = engine_.screen();
    // The background grows a little the further down it lies, so that its edge never shows.
    Image& back = screen.picture(0, 0);
    const float size = (((back.place[0].y.value() + 360.0f + 4.0f) * 0.125f) / 720.0f) * 0.5f + 1.0f;
    Zoom& zoom = back.scale;
    zoom.from = zoom.to = zoom.now = {size, size, 0.0f, 0.0f};
    zoom.elapsed = zoom.frames = 0.0f;
    zoom.used = true;
    zoom.thereAndBack = false;
    zoom.keep = 0;
    zoom.breath = zoom.swingX = zoom.swingY = 0.0f;
    zoom.time = zoom.limit = 0.0f;
    Image& figure = screen.picture(0, 1);
    figure.place[1].y.look(engine_.motion, engine_.motionRules);
    if (!figure.place[1].y.busy()) {
        const int to = random_.next() % 20 - 10;
        const int time = (random_.next() & 7) + 2;
        figure.place[2].y.glide(static_cast<float>(to), time);
    }
    moveLines(uprightLines_, upright_, width);
    moveLines(acrossLines_, across_, height);
    const double now = engine_.clock->counter();
    for (size_t i = 0; i < static_cast<size_t>(boxes_); ++i) {
        Box& box = box_[i];
        if (!(0.0 <= now - box.until)) continue;
        box.x = below(random_, width);
        box.y = below(random_, height);
        box.width = sizeFrom_ + below(random_, sizeTo_ - sizeFrom_);
        box.height = sizeFrom_ + below(random_, sizeTo_ - sizeFrom_);
        box.alpha = (random_.next() & 63) + 64;
        box.until = now + static_cast<double>(random_.next() % 7 + 1);
    }
    if (kind_ == 10) screen.picture(0, 2).alpha2.look(engine_.motion, engine_.motionRules);
}

void CollapseNoise::draw(DrawStep step) {
    if (step != DrawStep::InPicture) return;
    Canvas& canvas = *engine_.canvas;
    const auto grey = [](int alpha) { return static_cast<uint32_t>(alpha) << 24 | 0x808080u; };
    for (size_t i = 0; i < static_cast<size_t>(upright_); ++i) {
        Line& line = uprightLines_[i];
        line.place.look(engine_.motion, engine_.motionRules);
        canvas.fillRectAtTask(static_cast<float>(line.place.value()), 0.0f, static_cast<float>(line.alpha / 64 + 1),
                              static_cast<float>(height), grey(line.alpha), kModeNormal);
    }
    for (size_t i = 0; i < static_cast<size_t>(across_); ++i) {
        Line& line = acrossLines_[i];
        line.place.look(engine_.motion, engine_.motionRules);
        canvas.fillRectAtTask(0.0f, static_cast<float>(line.place.value()), static_cast<float>(width),
                              static_cast<float>(line.alpha / 32 + 1), grey(line.alpha), kModeNormal);
    }
    for (size_t i = 0; i < static_cast<size_t>(boxes_); ++i) {
        const Box& box = box_[i];
        canvas.fillRectAtTask(static_cast<float>(box.x), static_cast<float>(box.y), static_cast<float>(box.width),
                              static_cast<float>(box.height), static_cast<uint32_t>(box.alpha) << 24, kModeNormal);
    }
}

// ---- SoftFilter

void SoftFilter::startFromScript(ScriptVm& script) {
    if (readPlace(script)) group_ = script.asContext()->operands().i16(0);
}

void SoftFilter::main() {
    for (;;) Fiber::yield();
}

bool SoftFilter::rebuild() {
    ImageLinkedTask::rebuild();
    return false;
}

// The picture four times over itself, half a pixel to each side. While a render is drawn, the old scene's one (0x14057a66b).
void SoftFilter::draw(DrawStep step) {
    if (step != DrawStep::InPicture || group_ != 0 || numbers[1] < 0) return;
    Screen& screen = engine_.screen();
    Image& image = engine_.canvas->drawingRender() ? screen.oldPicture(0, numbers[1]) : screen.picture(0, numbers[1]);
    for (Fader<float>* const place : {&image.place[3].x, &image.place[3].y}) {
        place->put(place->held - 0.5f);
        image.drawPlain(100);
        place->put(place->held + 1.0f);
        image.drawPlain(100);
        place->put(0.0f);
    }
}

}  // namespace nyan::luca
