// The batting practice of Little Busters!: the field without its page. What stands here as numbers came out of LITBUS_WIN32.exe's own
// functions, run beside these.

#include <bit>

#include "check.hpp"
#include "nyan/luca/litbus_practice_field.hpp"

namespace luca_tests {

namespace {

using namespace nyan::luca;
using namespace nyan::luca::practice;

struct Quiet : Host {
    int32_t values[0x4000] = {};
    int32_t variable(int number) override { return values[number]; }
    void setVariable(int number, int32_t value) override { values[number] = value; }
};

void ground(Field& field) {
    bool sloped = false, behind = false;
    CHECK_EQ(int(field.groundAt(0, 1000, &sloped, &behind)), 0);
    CHECK(!sloped);
    CHECK_EQ(int(field.groundAt(-1000, 0, &sloped, &behind)), 73);  // on the bank
    CHECK(sloped);
    CHECK_EQ(int(field.groundAt(-9000, 0, &sloped, &behind)), 325);
    CHECK(!sloped && !behind);
    CHECK_EQ(int(field.groundAt(9100, 0, &sloped, &behind)), -567);
    CHECK(behind);
}

void flight(Field& field) {
    // A ball that is hit from the plate; the prediction and the flight are one.
    field.launch({0, 200, 2000}, {1000, 0, 800}, 400, 300);
    field.ballState = 2;
    field.stepBall();
    const auto path = field.path;
    for (size_t i = 0; i < 90; ++i) {
        field.stepBall();
        CHECK(field.hit.at.x == path[i].x && field.hit.at.y == path[i].y && field.hit.at.z == path[i].z);
    }
    CHECK(field.hit.speed < 400);  // it came down on the way
    CHECK(field.thrown.at.x == field.hit.at.x * 0.5f);
}

// Ten thousand steps with keys from a small generator; the sum of what came of it.
uint32_t play(int day, int part, uint32_t seed, int& throws, int& hits) {
    Quiet host;
    RandomGenerator random(seed);
    uint32_t crt = seed;
    Field field(host, random, crt);
    field.day = day;
    field.part = part;
    field.setUp();
    uint32_t keys = seed, sum = 0;
    const auto draw = [&keys](uint32_t below) {
        keys = keys * 1103515245u + 12345u;
        return (keys >> 16) % below;
    };
    Input in;
    in.zone = -1;
    for (int step = 0; step < 10000; ++step) {
        if (field.phase == 0 && field.ballState == 0 && step % 300 == 0) {
            field.phase = 1;
            field.throwsLeft = 20;
        }
        if (draw(40) == 0) in.held = draw(16) << 4;
        in.swing = in.pressed = in.go = field.ballState == 1 && field.thrown.at.z < field.batter.z + 200.0f && draw(4) == 0;
        field.soundRequest = 0;
        field.line = -1;
        const int before = field.ballState;
        field.step(in);
        throws += before == 0 && field.ballState == 1;
        hits += before == 1 && field.ballState == 2;
        const auto add = [&sum](uint32_t value) { sum = (sum ^ value) * 16777619u; };
        for (const Figure& who : field.figures) {
            if (!who.present) continue;
            add(std::bit_cast<uint32_t>(who.at.x));
            add(std::bit_cast<uint32_t>(who.at.y));
            add(std::bit_cast<uint32_t>(who.at.z));
            add(uint32_t(who.state));
        }
        add(crt);
    }
    return sum;
}

}  // namespace

void litbusPracticeTests() {
    Quiet host;
    RandomGenerator random(1);
    uint32_t crt = 1;
    Field field(host, random, crt);
    field.day = 1;
    field.setUp();
    ground(field);
    flight(field);

    int throws = 0, hits = 0;
    const uint32_t first = play(1, 0, 5, throws, hits), again = play(1, 0, 5, throws, hits);
    CHECK_EQ(first, again);
    CHECK(play(1, 0, 6, throws, hits) != first);
    for (int day = 2; day <= 8; ++day) play(day, 0, uint32_t(day), throws, hits);
    CHECK(throws > 100);
    CHECK(hits > 5);
}

}  // namespace luca_tests
