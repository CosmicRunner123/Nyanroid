#include "nyan/luca/random.hpp"

#include <utility>

namespace nyan::luca {

namespace {

uint32_t shiftedRight(uint32_t value, int by) { return static_cast<uint32_t>(static_cast<int32_t>(value) >> by); }

}  // namespace

void RandomGenerator::seed(uint32_t value) {
    state_[0] = value;
    for (std::size_t i = 1; i < state_.size(); ++i) state_[i] = state_[i - 1] * 69069u;
    index_ = state_.size();
}

int32_t RandomGenerator::next() {
    constexpr std::size_t n = 624, m = 397;
    if (index_ >= n) {
        for (std::size_t i = 0; i < n; ++i) {
            const uint32_t y = (state_[i] & 0x80000000u) | (state_[(i + 1) % n] & 0x7FFFFFFFu);
            state_[i] = state_[(i + m) % n] ^ shiftedRight(y, 1) ^ ((y & 1) != 0 ? 0x9908B0DFu : 0u);
        }
        index_ = 0;
    }
    uint32_t y = state_[index_++];
    y ^= shiftedRight(y, 11);
    y ^= (y & 0xFF3A58ADu) << 7;
    y ^= (y & 0xFFFFDF8Cu) << 15;
    return static_cast<int32_t>((shiftedRight(y, 18) ^ y) & 0x7FFFFFFFu);
}

int32_t RandomGenerator::between(int32_t from, int32_t to) {
    if (from == to) return from;
    if (to < from) std::swap(from, to);
    const uint32_t count = static_cast<uint32_t>(to) - static_cast<uint32_t>(from) + 1u;
    const int32_t drawn = next();
    // The exe divides signed; a range of more than 2^31 numbers would come out negative there.
    const int32_t divisor = static_cast<int32_t>(count);
    return divisor == 0 ? from : static_cast<int32_t>(static_cast<uint32_t>(from) + static_cast<uint32_t>(drawn % divisor));
}

}  // namespace nyan::luca
