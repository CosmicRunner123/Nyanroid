// The specks over CARTAGRA.exe's title. The numbers are what 0x1403ced70 and 0x1403cf130 made of the same random numbers in
// the interpreter; private/tests/luca/title_specks_exe.cpp compares many more, bit by bit.

#include <cmath>

#include "check.hpp"
#include "nyan/luca/tasks/title_specks.hpp"

namespace luca_tests {

void titleSpecksTests() {
    using namespace nyan::luca;
    struct Expected {
        float x, y, speedX, speedY, left, top, width, sourceY, sourceSize, sourceX, size;
    };
    constexpr Expected kExpected[3][3] = {
        // after 1, 200 and 1500 frames
        {{1319.91724f, 389.578949f, -0.0827496946f, 1.57895315f, 1319.94275f, 389.577606f, 17.08f, 0, 70, 0, 0.61f},
         {1303.44727f, 703.793518f, -0.0827496946f, 1.57895315f, 1305.5575f, 703.682922f, 17.08f, 0, 70, 0, 0.61f},
         {1316.27637f, 543.767822f, 0.220049635f, 1.5657326f, 1314.29224f, 543.488953f, 17.08f, 0, 70, 0, 0.61f}},
        {{1492.10547f, 310.205872f, 0.10549888f, 1.20585787f, 1487.922f, 306.004578f, 11.208f, 15, 40, 85, 0.467f},
         {1513.09375f, 550.174316f, 0.10549888f, 1.20585787f, 1510.50232f, 546.112305f, 11.208f, 15, 40, 85, 0.467f},
         {773.992676f, 961.150757f, 0.0211259816f, 1.2102797f, 770.689453f, 956.96344f, 11.208f, 15, 40, 85, 0.467f}},
        {{502.200836f, 560.295532f, 0.200831905f, 2.29551935f, 478.234955f, 536.295776f, 14.224f, 27, 16, 167, 0.889f},
         {542.162659f, 1017.10645f, 0.200831905f, 2.29551935f, 521.227539f, 993.371887f, 14.224f, 27, 16, 167, 0.889f},
         {775.849121f, 460.609589f, -0.280821532f, 2.28711224f, 754.152405f, 436.323425f, 14.224f, 27, 16, 167, 0.889f}},
    };
    const auto near = [](float a, float b) { return std::fabs(a - b) <= 0.02f; };
    RandomGenerator random(5);
    for (int kind = 0; kind < 3; ++kind) {
        TitleSpeck::Frame frame{5000.0, 1.0, 1920, 1080, &random};
        TitleSpeck speck;
        speck.place(frame, kind, 12500, 30, 100, true);
        CHECK(speck.used);
        CHECK_EQ(speck.alpha.state, Fader<int>::Rising);
        int row = 0;
        for (int i = 1; i <= 1500; ++i) {
            frame.now += 1000.0 / 60;
            speck.step(frame);
            if (i != 1 && i != 200 && i != 1500) continue;
            const Expected& e = kExpected[kind][row++];
            CHECK(near(speck.x, e.x) && near(speck.y, e.y) && near(speck.speedX, e.speedX) && near(speck.speedY, e.speedY));
            CHECK(near(speck.left, e.left) && near(speck.top, e.top) && near(speck.width, e.width) && speck.height == speck.width);
            CHECK(speck.sourceX == e.sourceX && speck.sourceY == e.sourceY && speck.sourceSize == e.sourceSize && near(speck.size, e.size));
        }
    }
    // Weaker the larger, and none before its time.
    TitleSpeck speck;
    uint32_t argb = 0;
    CHECK(!speck.colour(0.0, 255, argb));
    speck.used = true;
    CHECK(speck.colour(0.0, 255, argb) && argb == 0xdcffffffu);
    speck.kind = 2;
    CHECK(speck.colour(0.0, 128, argb) && argb == 0x80ffffffu);
    CHECK(!speck.colour(-1.0, 255, argb));

    // A page takes them away from where they are, also while they still rise.
    {
        TitleSpecks specks;
        RandomGenerator choice(7), numbers(8);
        const MotionRules rules = MotionRules::cartagra();
        specks.place({0.0, 1.0, 1920, 1080, &numbers}, choice);
        MotionFrame motion;
        motion.now = 1.0, motion.time = 30.0, motion.step = 30.0, motion.firstStep = 30.0;
        specks.fadeOut(34, motion, rules);
        const Fader<int>& alpha = specks[0].alpha;
        CHECK_EQ(alpha.state, Fader<int>::Falling);
        CHECK_EQ(alpha.edgeLength, 34.0f);
        CHECK_EQ(alpha.held, 127);
    }
}

}  // namespace luca_tests
