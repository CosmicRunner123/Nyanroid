// The flakes of Kanon.exe's snow: strewn with one seed for every generator and followed for 900 frames of 1/60 s. The numbers are
// what the exe's MAIN (0x140366580) made of them in the interpreter.

#include <bit>
#include <cmath>
#include <iterator>
#include <vector>

#include "check.hpp"
#include "nyan/luca/tasks/snow_kanon.hpp"

namespace luca_tests {

void snowKanonTests() {
    using namespace nyan::luca;
    constexpr uint32_t kSeed = 1234;
    struct Expected {
        int frame, flake;
        uint32_t x, y;  // as the bits of a float
        int alpha;
    };
    constexpr Expected kExpected[] = {
        {0, 0, 0x43d1fdb2, 0x43640000, 0x00},    {0, 1, 0x4495bf6d, 0x43b60000, 0x00},    {0, 24, 0x445e3ed8, 0x43960000, 0x00},
        {0, 31, 0x42d1f944, 0x43190000, 0x00},   {90, 0, 0x43feb4b9, 0x44130000, 0x24},   {90, 1, 0x43c611de, 0xc0e00000, 0x4c},
        {90, 24, 0x44749557, 0x440e8000, 0x24},  {90, 31, 0x435bbc8e, 0x4416c000, 0x24},  {899, 0, 0x43a6bd05, 0x43a08000, 0xd9},
        {899, 1, 0x4421e573, 0x43e48000, 0xc7},  {899, 24, 0x44427b4e, 0x430c0000, 0xe3}, {899, 31, 0x4425962a, 0x43e38000, 0x77},
    };

    RandomGenerator shared(kSeed);
    std::vector<SnowFlake> flakes(32);
    SnowFlake::Frame frame{1280, 720, 1280, 720, 1.0f, 0.0f};
    for (size_t i = 0; i < flakes.size(); ++i) {
        flakes[i].own.seed(kSeed);
        flakes[i].strew(i < 24 ? SnowFlake::kSmall : SnowFlake::kLarge, frame, shared);
    }
    size_t next = 0;
    for (int n = 0; n < 900; ++n) {
        const bool comingIn = frame.elapsed <= SnowFlake::kComeIn;
        for (SnowFlake& flake : flakes) {
            flake.fade = comingIn ? 255 - static_cast<int>(frame.elapsed * 255.0f / SnowFlake::kComeIn) : 0;
        }
        if (comingIn) frame.elapsed += frame.step;
        for (size_t i = 0; i < flakes.size(); ++i) {
            SnowFlake& flake = flakes[i];
            const int alpha = flake.fall(frame);
            if (next < std::size(kExpected) && kExpected[next].frame == n && kExpected[next].flake == static_cast<int>(i)) {
                const Expected& e = kExpected[next++];
                CHECK(std::fabs(flake.x - std::bit_cast<float>(e.x)) < 0.001f);
                CHECK_EQ(std::bit_cast<uint32_t>(flake.y), e.y);
                CHECK_EQ(alpha < 0 ? 0 : alpha, e.alpha);  // below 0 it keeps the last one: 0, from MAIN
                CHECK(!flake.gone);
            }
            if (flake.gone) flake.again(frame, shared);
        }
    }
    CHECK_EQ(next, std::size(kExpected));
}

}  // namespace luca_tests
