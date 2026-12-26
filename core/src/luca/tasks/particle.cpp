#include "nyan/luca/tasks/particle.hpp"

#include <span>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kLight = 0x6392, kPetal = 0x634c;
constexpr uint64_t kModeName = 0x14049e938;  // the same text as Fragment's
constexpr auto kOnce = SiglusParticle::Once, kForEver = SiglusParticle::ForEver;

SiglusParticle::Course course(SiglusParticle::Range y, SiglusParticle::Range speedX, SiglusParticle::Range speedY, SiglusParticle::Range pullX,
                              SiglusParticle::Range pullY, SiglusParticle::Range scale, SiglusParticle::Range angle) {
    SiglusParticle::Course c;
    c.y = y;
    c.speedX = speedX, c.speedY = speedY;
    c.pullX = pullX, c.pullY = pullY;
    c.scaleX = c.scaleY = scale;
    c.angle = angle;
    return c;
}
}  // namespace

const std::array<std::array<Particle::Crowd, 2>, 3> Particle::kModes = {{
    {{
        {0, 96, kLight, true, true, course({0, 0}, {-50, 50}, {-50, -70}, {-10, 10}, {-10, -20}, {200, 500}, {-1800, 1800}), -10000, 10000,
         8000, kOnce, 0x30, 0x20, 0xff},
        {96, 32, kLight, true, true, course({0, 0}, {-30, 30}, {-70, -140}, {-50, 50}, {-10, -30}, {1500, 2000}, {-900, 900}), -15000, 15000,
         6000, kOnce, 0x30, 0x20, 0xff},
    }},
    {{
        {0, 96, kLight, true, true, course({0, 0}, {-50, 50}, {-30, -50}, {-10, 10}, {-10, -20}, {200, 500}, {-1800, 1800}), -10000, 10000,
         8000, kForEver, 0x80, 0x30, 0xff},
        {96, 32, kLight, true, true, course({0, 0}, {-30, 30}, {-50, -120}, {-50, 50}, {-10, -30}, {1500, 2000}, {-900, 900}), -15000, 15000,
         6000, kForEver, 0x80, 0x30, 0xff},
    }},
    {{
        {0, 32, kPetal, false, false, course({-200, -200}, {-50, 50}, {200, 280}, {-10, 10}, {10, 20}, {500, 500}, {-1800, 1800}), -10000,
         10000, 250, kOnce, 0x30, 0x20, 0x80},
        {32, 16, kPetal, false, false, course({-600, -600}, {-60, 60}, {400, 600}, {-50, 50}, {10, 30}, {3000, 3000}, {-900, 900}), -15000,
         15000, 250, kOnce, 0x30, 0x20, 0x80},
    }},
}};

Particle::Particle(Engine& engine)
    : ImageLinkedTask(engine), list_(engine), crowds_{SiglusParticle(engine), SiglusParticle(engine)}, timeline_(engine) {}

void Particle::init() { mode_ = keepValue(kModeName); }

void Particle::listFiles(FileList& files) {
    files.add(FileKind::Images, kLight);
    files.add(FileKind::Images, kPetal);
}

void Particle::startFromScript(ScriptVm& script) {
    readPlace(script);
    mode_->in(engine_.script().context()) = script.operands().s8(0);
}

void Particle::main() {
    for (Image*& picture : pictures_) picture = &addPicture(list_);
    timeline_.clear();
    // The exe leaves the crowds as they were for a mode it doesn't know, with pictures that are gone.
    for (SiglusParticle& crowd : crowds_) crowd.attach({});

    const int mode = mode_->in(engine_.script().context());
    if (mode >= 1 && mode <= static_cast<int>(kModes.size())) {
        const std::array<Crowd, 2>& crowds = kModes[static_cast<size_t>(mode - 1)];
        for (size_t i = 0; i < crowds.size(); ++i) {
            const Crowd& look = crowds[i];
            SiglusParticle& crowd = crowds_[i];
            if (look.ownScales) crowd.ownScales = true;
            crowd.attach(std::span<Image* const>(pictures_).subspan(static_cast<size_t>(look.first), static_cast<size_t>(look.count)));
            crowd.columns = crowd.rows = 0;
            SiglusParticle::Course course = look.course;
            course.gatherY = look.gathersBelow ? height : 0;
            crowd.begin(look.picture, look.count, course);
            crowd.aim(look.turnFrom, look.turnTo);
            crowd.spread(look.spread);
            crowd.start(look.state);
        }
        for (size_t i = 0; i < crowds.size(); ++i) timeline_.addBright(crowds_[i], crowds[i].brightFrom, crowds[i].brightTo);
        for (size_t i = 0; i < crowds.size(); ++i) crowds_[i].strength = static_cast<uint8_t>(crowds[i].strength);
    }
    for (;;) {
        timeline_.step(false);
        for (SiglusParticle& crowd : crowds_) crowd.step();
        Fiber::yield();
    }
}

void Particle::draw(DrawStep step) {
    if (step == DrawStep::InPicture) list_.draw();
}

}  // namespace nyan::luca
