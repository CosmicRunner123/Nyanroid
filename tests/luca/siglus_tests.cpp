// The three classes behind LUNARiA.exe's falling and flying pictures. The numbers of the first two are what 0x140360e80, 0x140361da0,
// 0x140363ab0 and 0x140364200 made in the interpreter of the same random numbers; private/tests/luca/siglus_game_tests.cpp
// compares many more, SiglusDraw's too.

#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/siglus_draw.hpp"
#include "nyan/luca/siglus_particle.hpp"
#include "nyan/luca/siglus_weather.hpp"

namespace luca_tests {
namespace {
using namespace nyan::luca;

constexpr int kSheet = 990001;

struct Hand final : TimeSource {
    double at = 1000.0;
    double milliseconds() override { return at; }
    void sleep(int) override {}
};

struct Stage {
    Hand hand;
    FrameClock clock{hand};
    Services services;
    std::unique_ptr<Canvas> canvas;
    std::unique_ptr<ImageWorld> world;
    std::vector<std::unique_ptr<Image>> pictures;
    std::vector<Image*> all;

    Stage() {
        services.game = LucaGame::Lunaria, services.clock = &clock;
        services.width = 1920, services.height = 1080;
        services.motionRules = MotionRules::kanon();
        services.motion.now = 1000.0, services.motion.step = 1.0;
        canvas = std::make_unique<Canvas>(services.width, services.height, drawRulesFor(services.game));
        canvas->addSolid({kSheet, 0xff102030, 64, 32});
        services.canvas = canvas.get();
        world = std::make_unique<ImageWorld>(services, imageRulesFor(services.game));
        world->crtRandSeed = 1;
        for (int i = 0; i < 3; ++i) pictures.push_back(std::make_unique<Image>(services)), all.push_back(pictures.back().get());
    }
};

struct Look { float x, y; int alpha; float scaleX, scaleY, angle; };

void same(const Stage& s, const Look (&expected)[3], bool flying) {
    const auto near = [](float a, float b) { return std::fabs(a - b) <= 0.01f; };
    for (size_t i = 0; i < 3; ++i) {
        const Image& p = *s.pictures[i];
        CHECK(near(float(p.place[1].x.held), expected[i].x));
        CHECK(near(float(p.place[1].y.held), expected[i].y));
        CHECK_EQ(int(p.color[0] >> 24), expected[i].alpha);
        CHECK(near(p.scale.now.x, expected[i].scaleX));
        CHECK(near(p.scale.now.y, expected[i].scaleY));
        if (flying) CHECK(near(p.turn[2].to, expected[i].angle));
    }
}

void falling() {
    constexpr Look kExpected[3][3] = {
        // after 1, 20 and 1500 steps
        {{1178, 923.444336f, 0x10, 0.5f, 0.7f, 0}, {1880, 581.245117f, 0xff, 0.5f, 0.7f, 0}, {543, 208.850708f, 0xff, 0.5f, 0.7f, 0}},
        {{1178, 870.665527f, 0x93, 0.5f, 0.7f, 0}, {1880, 528.46582f, 0xff, 0.5f, 0.7f, 0}, {543, 156.071777f, 0xff, 0.5f, 0.7f, 0}},
        {{1178, 65.472168f, 0xff, 0.5f, 0.7f, 0}, {1412, 756.742798f, 0xff, 0.5f, 0.7f, 0}, {543, 452.87793f, 0xff, 0.5f, 0.7f, 0}},
    };
    Stage s;
    SiglusWeather weather(s.services);
    weather.attach(s.all);
    weather.picture = kSheet, weather.columns = 2;
    weather.begin(3, 1, -6000, 500, 700);
    int row = 0;
    for (int i = 1; i <= 1500; ++i) {
        weather.step();
        if (i == 1 || i == 20 || i == 1500) same(s, kExpected[row++], false);
    }
}

void flying() {
    constexpr Look kExpected[3][3] = {
        // at the start, 3.5 and 15.5 seconds later
        {{867, -13, 0xff, 0.24f, 0.361f, 37.5f}, {499, 137, 0xff, 0.39f, 0.486f, -66.1f}, {-900, -47, 0xff, 0.492f, 0.241f, 121.7f}},
        {{391, 202, 0xff, 0.24f, 0.361f, 304.4f}, {-64, 60, 0xff, 0.39f, 0.486f, 139.8f}, {-404, 105, 0xff, 0.492f, 0.241f, 225.8f}},
        {{300, 172, 0xff, 0.24f, 0.361f, 343.5f}, {-13, 124, 0xff, 0.39f, 0.486f, 117}, {-232, 102, 0xff, 0.492f, 0.241f, 256}},
    };
    Stage s;
    SiglusParticle crowd(s.services);
    crowd.attach(s.all);
    crowd.ownScales = true;
    SiglusParticle::Course course;
    course.gatherY = 540, course.y = {-200, 200}, course.speedX = {-50, 50}, course.speedY = {20, 20}, course.pullX = {-10, 10}, course.pullY = {-20, -5};
    course.scaleX = course.scaleY = {200, 500}, course.angle = {-1800, 1800};
    crowd.begin(kSheet, 3, course);
    crowd.aim(-10000, 10000), crowd.spread(4000), crowd.start(SiglusParticle::State::ForEver);
    int row = 0;
    for (const double ms : {1000.0, 4500.0, 16500.0}) {
        s.hand.at = ms;
        crowd.step(), crowd.step();
        same(s, kExpected[row++], true);
    }
}

// The list of events: a function is called until it has had enough, a picture's strength goes from one value to the other.
void events() {
    Stage s;
    ImageList list(s.services);
    list.link(*s.all[0]);
    SiglusDraw draw(s.services);
    draw.clear();
    int calls = 0;
    draw.addCall([&](const SiglusDraw::Event&, int, bool) { return ++calls < 3; }, 0, 0);
    for (int i = 0; i < 2; ++i) draw.step(false);
    CHECK_EQ(calls, 2);
    CHECK(!draw.finished(false, false));
    draw.step(false);
    CHECK_EQ(calls, 3);
    CHECK(draw.finished(false, false));

    draw.restart();
    draw.addAlpha(list, *s.all[0], 0, 200, 1000, 0, SiglusDraw::Easing(0));
    s.hand.at += 500;
    draw.step(false), draw.step(false);  // the first one still has the time of before
    const int half = s.all[0]->color[0] >> 24;
    CHECK(half > 95 && half < 105);
    s.hand.at += 600;
    draw.step(false), draw.step(false);
    CHECK_EQ(int(s.all[0]->color[0] >> 24), 200);
    CHECK(draw.finished(false, false));
}
}  // namespace

void siglusTests() {
    falling();
    flying();
    events();
}
}  // namespace luca_tests
