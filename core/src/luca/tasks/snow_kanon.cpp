#include "nyan/luca/tasks/snow_kanon.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"

namespace nyan::luca {

// Every address here is Kanon.exe's.
namespace {
constexpr int kFlakePicture = 25096;  // the small flake at 0, 0, the large one below it
constexpr int kSmallFlakes = 24;

uint32_t clockSeed() {
    // The exe: the low half of the performance counter.
    return static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
}
}  // namespace

// ---- a flake, all of it in 0x140366580

// How fast it falls and drifts. The order in which the numbers are drawn is the exe's.
void SnowFlake::chooseFall(const Frame& frame, RandomGenerator& shared) {
    if (size == kSmall) {
        speedY = static_cast<float>(shared.next() % 3 + 2);
        speedX = 0.0f;
    } else {
        speedY = static_cast<float>(shared.next() % 3 + 3);
        speedX = static_cast<float>(shared.next() % 5 - 2);
    }
    chooseSway(frame);
}

void SnowFlake::chooseSway(const Frame& frame) {
    const float time = (static_cast<float>(frame.screenHeight) - from) / speedY;
    angle = static_cast<float>(own.next() % 180);
    turn = static_cast<float>(own.next() % (speedX == 0.0f ? 90 : 360)) / time;
    own.next();  // +0x2c
}

void SnowFlake::strew(int withSize, const Frame& frame, RandomGenerator& shared) {
    size = withSize;
    const int down = frame.taskHeight != 0 ? shared.next() % frame.taskHeight : 0;
    const int across = shared.next() % (frame.taskWidth - size);
    x = static_cast<float>(across);
    from = y = static_cast<float>(down - size);
    life = fade = 255;
    gone = false;
    chooseFall(frame, shared);
}

int SnowFlake::fall(const Frame& frame) {
    angle += frame.step * turn;
    // The sine in double precision, as the exe's own function for floats works it out (0x140445c70).
    const float radians = std::fmod(angle, 360.0f) * 3.1415927f / 180.0f;
    const auto sway = static_cast<float>(std::sin(static_cast<double>(radians)));
    x = sway * frame.step + x + frame.step * speedX;
    y = frame.step * speedY + y;
    if (fade != 0) life = std::max(static_cast<int>(static_cast<float>(life) - frame.step), 0);
    const int alpha = std::min(std::min(life - fade, life), 255);
    gone = x < static_cast<float>(-size) || static_cast<float>(frame.screenWidth) < x || static_cast<float>(frame.screenHeight) < y ||
           life == 0;
    return alpha;
}

void SnowFlake::again(const Frame& frame, RandomGenerator& shared) {
    x = static_cast<float>(shared.next() % frame.taskWidth - size);
    from = y = static_cast<float>(-size);
    gone = false;
    chooseFall(frame, shared);
    if (frame.elapsed <= kComeIn) fade = static_cast<int>(255.0f - frame.elapsed * 255.0f / kComeIn);
    life = shared.next() % 150 + 100;
}

// ---- the task

SnowKanon::SnowKanon(Engine& engine) : ImageLinkedTask(engine), list_(engine), random_(clockSeed()) {
    for (SnowFlake& flake : flakes_) flake.own.seed(clockSeed());
}

void SnowKanon::listFiles(FileList& files) { files.add(FileKind::Images, kFlakePicture); }

void SnowKanon::main() {
    SnowFlake::Frame frame{width, height, engine_.width, engine_.height, 0.0f, 0.0f};
    for (size_t i = 0; i < flakes_.size(); ++i) {
        flakes_[i].strew(i < kSmallFlakes ? SnowFlake::kSmall : SnowFlake::kLarge, frame, random_);
    }
    for (size_t i = 0; i < flakes_.size(); ++i) {
        images_[i] = list_.open(kFlakePicture);
        if (!images_[i]) continue;  // fitted: a file without the picture; the exe would write through the null pointer
        Image& image = *images_[i];
        image.color.fill(0x00ffffff);
        image.show();
        const bool small = flakes_[i].size == SnowFlake::kSmall;
        const auto size = static_cast<float>(flakes_[i].size);
        image.setSource(0.0f, small ? 0.0f : static_cast<float>(SnowFlake::kSmall), size, size);
    }

    float elapsed = 0.0f;
    bool allIn = false;
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        frame.step = static_cast<float>(engine_.motion.step);
        frame.screenWidth = engine_.width, frame.screenHeight = engine_.height;
        // The width they are strewn over stays the one of the start (exe).
        if (elapsed <= SnowFlake::kComeIn) {
            const int fade = 255 - static_cast<int>(elapsed * 255.0f / SnowFlake::kComeIn);
            for (SnowFlake& flake : flakes_) flake.fade = fade;
            elapsed += frame.step;
        } else if (!allIn) {
            for (SnowFlake& flake : flakes_) flake.fade = 0;
            allIn = true;
        }
        frame.elapsed = elapsed;

        for (size_t i = 0; i < flakes_.size(); ++i) {
            SnowFlake& flake = flakes_[i];
            Image* image = images_[i];
            if (image && !flake.gone) {
                const int alpha = flake.fall(frame);
                for (uint32_t& corner : image->color) {
                    corner = (alpha < 0 ? corner & 0xff000000 : static_cast<uint32_t>(alpha) << 24) | 0xffffff;
                }
                if (!flake.gone) image->setPlace(flake.x, flake.y);
            }
            if (flake.gone) flake.again(frame, random_);
        }
    }
}

void SnowKanon::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

}  // namespace nyan::luca
