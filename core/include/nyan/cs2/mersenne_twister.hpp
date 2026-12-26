#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nyan::cs2 {

// Several steps of the twister's seeding generator (69069 x + 1) at once.
struct SeedJump {
    uint32_t a = 1, c = 0;
    constexpr explicit SeedJump(int steps) {
        for (int i = 0; i < steps; ++i) a *= 69069u, c = c * 69069u + 1;
    }
    constexpr uint32_t operator()(uint32_t seed) const { return a * seed + c; }
};

// The 1999-10-28 variant of MT19937 (seeded with the old Knuth 69069 LCG),
// which is what CatSystem2 links against. Not interchangeable with std::mt19937.
class MersenneTwister {
public:
    explicit MersenneTwister(uint32_t seed);
    uint32_t next();

    // First output for a given seed; this is all KIF decryption needs (once for each name). It reads
    // the state words 0 (its top bit), 1 and 397 alone, which hold the generator's values 0, 2, 3,
    // 794 and 795 from the seed.
    static uint32_t first(uint32_t seed) {
        constexpr SeedJump j2(2), j3(3), j794(794), j795(795);
        const uint32_t w1 = (j2(seed) & 0xFFFF0000u) | (j3(seed) >> 16);
        const uint32_t w397 = (j794(seed) & 0xFFFF0000u) | (j795(seed) >> 16);
        const uint32_t y = (seed & 0x80000000u) | (w1 & 0x7FFFFFFFu);
        return temper(w397 ^ (y >> 1) ^ ((y & 1) ? 0x9908B0DFu : 0));
    }

private:
    static constexpr uint32_t temper(uint32_t y) {
        y ^= y >> 11;
        y ^= (y << 7) & 0x9D2C5680u;
        y ^= (y << 15) & 0xEFC60000u;
        return y ^ (y >> 18);
    }
    void twist();

    std::array<uint32_t, 624> state_{};
    std::size_t index_ = 624;
};

}  // namespace nyan::cs2
