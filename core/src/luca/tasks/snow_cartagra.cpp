#include "nyan/luca/tasks/snow_cartagra.hpp"

#include <string>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// Every address here is CARTAGRA.exe's.
namespace {
constexpr int kFlakePicture = 63888;  // the title's, too
constexpr int kVarHeavy = 6068;
constexpr int kWhite = 65000, kBlack = 65001;

char small(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 0x20) : c; }
}  // namespace

// 0x140022080. The exe seeds from the performance counter (0x1402ea8d0).
SnowCartagra::SnowCartagra(Engine& engine)
    : ImageLinkedTask(engine),
      random_(static_cast<uint32_t>(static_cast<int64_t>(engine.clock->time().milliseconds() * 10000.0))),
      picture_(engine) {}

TitleSpeck::Frame SnowCartagra::frame() {
    return {engine_.clock->now(), engine_.motion.step, engine_.width, engine_.height, &random_};
}

std::vector<TitleSpeck> SnowCartagra::makeFlakes(const TitleSpeck::Frame& frame, bool heavy) {
    RandomGenerator& random = *frame.random;
    const int count = heavy ? 500 : 400;
    std::vector<TitleSpeck> flakes(static_cast<size_t>(count));
    // Of every kind. (The 100 between these and the next stay unused: the exe never places them.)
    for (int i = 0; i < count - 300; ++i) {
        int kind = random.next() % 3;
        if (kind == 0) kind = (random.next() % 6) & 2;
        if (kind == 1) kind = random.next() % 2 + 1;
        const int time = kind == 2 ? 25000 : kind == 1 ? 17000 : 12500;
        const int from = heavy ? (kind == 2 ? 60 : 30) : (kind == 0 ? 30 : 60);
        const int to = heavy && kind != 2 ? 50 : 100;
        flakes[static_cast<size_t>(i)].place(frame, kind, time, from, to, false);
    }
    for (int i = count - 200; i < count - 80; ++i) flakes[static_cast<size_t>(i)].place(frame, heavy ? 2 : 1, 19000, 40, 80, false);
    for (int i = count - 80; i < count; ++i) flakes[static_cast<size_t>(i)].place(frame, 2, 27000, 50, 70, false);
    return flakes;
}

int SnowCartagra::sceneryPicture() {
    const auto& records = engine_.script().context().records;
    int found = 0;
    for (int group = 0; group < 8; ++group) {
        for (int index = 0; index < 10; ++index) {
            const int picture = records.picture(group, index).picture;
            // (The exe also asks a second list of archives, which nothing fills, for the number 1.)
            if (picture == kWhite || picture == kBlack ||
                (picture != 0 && picture < kWhite && engine_.screen().isBackgroundPicture(picture))) {
                found = picture;
            }
        }
    }
    for (const auto& layer : records.layers) {
        const Canvas::Solid* solid = engine_.canvas->solid(layer.picture);
        if (!solid) continue;
        if (solid->color == 0xffffffff) found = kWhite;
        if (solid->color == 0xff000000) found = kBlack;
    }
    return found;
}

void SnowCartagra::main() {
    const bool heavy = engine_.script().variable(kVarHeavy) == 2;
    std::vector<TitleSpeck> flakes = makeFlakes(frame(), heavy);

    // Over a scenery whose name ends with one of two letters the flakes are darker. The letters: 0x140514da8, 0x140514dac.
    color_ = 0xffffff;
    if (const int scenery = sceneryPicture(); scenery != 0) {
        if (!engine_.exe || !identifyExe(*engine_.exe).knownBuild) fail("Luca System: this build of the game's exe is not known, so its snow can't be shown");
        const std::string name = engine_.files->name(FileKind::Images, scenery);
        for (const uint64_t at : {0x140514da8ull, 0x140514dacull}) {
            const std::string letter = engine_.exe->string(at);
            if (!name.empty() && letter.size() == 1 && small(name.back()) == small(letter[0])) color_ = 0xc8c3be;
        }
    }
    flakes_ = std::move(flakes);

    // The exe asks once. fitted: if the picture's file is not there yet it is asked for again (it is not in slot 31's list), as
    // for the title's specks; the exe's snow would then stay without a picture.
    bool there = picture_.open(kFlakePicture);
    for (;;) {
        Fiber::yield();
        if (!there) there = picture_.open(kFlakePicture);
    }
}

void SnowCartagra::prepareDraw() {
    const TitleSpeck::Frame now = frame();
    for (TitleSpeck& flake : flakes_) flake.step(now);
}

void SnowCartagra::draw(DrawStep step) {
    if (step != DrawStep::InPicture || flakes_.empty()) return;
    Canvas& canvas = *engine_.canvas;
    picture_.prepare();
    DrawParams& params = picture_.params;
    canvas.beginBatch(params, params.texture, static_cast<int>(flakes_.size()) * 4);
    for (TitleSpeck& flake : flakes_) {
        if (!flake.used) continue;
        flake.alpha.look(engine_.motion, engine_.motionRules);
        uint32_t argb = 0;
        if (!flake.colour(engine_.clock->now(), flake.alpha.value(), argb)) continue;
        argb = (argb & 0xff000000) | color_;
        canvas.batchRect(params, argb, argb, argb, argb, flake.left, flake.top, flake.width, flake.height, flake.sourceX, flake.sourceY,
                         flake.sourceSize, flake.sourceSize);
    }
    canvas.endBatch(params);
}

void SnowCartagra::resetFields() { flakes_.clear(); }

}  // namespace nyan::luca
