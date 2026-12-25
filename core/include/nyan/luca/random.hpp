#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace nyan::luca {

// The engine's random numbers: MT19937, but with signed shifts and the seeding of its first version. Every script
// context has one of these. Kanon.exe 0x140287880 (seed), 0x1402878f0 (next); CARTAGRA.exe 0x1402ea8d0, 0x1402ea930.
class RandomGenerator {
public:
    // The exe seeds with the low half of the machine's performance counter.
    explicit RandomGenerator(uint32_t seed = 0) { this->seed(seed); }
    void seed(uint32_t value);
    int32_t next();  // 0 to 0x7fffffff
    // From one number to the other, both included, in any order. Two equal ones draw nothing (Kanon.exe 0x14018b810).
    int32_t between(int32_t from, int32_t to);

private:
    std::array<uint32_t, 624> state_{};
    std::size_t index_ = 624;
};

}  // namespace nyan::luca
