#include "nyan/luca/md5.hpp"

#include <algorithm>
#include <bit>

namespace nyan::luca {

namespace {

// floor(2^32 * |sin(i + 1)|)
constexpr std::array<uint32_t, 64> kSines = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
};
constexpr int kShifts[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};

void block(std::array<uint32_t, 4>& state, const uint8_t* from) {
    std::array<uint32_t, 16> words;
    for (size_t i = 0; i < words.size(); ++i) words[i] = readLE32(from + 4 * i);
    auto [a, b, c, d] = state;
    for (size_t i = 0; i < 64; ++i) {
        uint32_t mix = 0;
        size_t word = i;
        switch (i / 16) {
            case 0: mix = (b & c) | (~b & d); break;
            case 1: mix = (d & b) | (~d & c); word = (5 * i + 1) % 16; break;
            case 2: mix = b ^ c ^ d; word = (3 * i + 5) % 16; break;
            default: mix = c ^ (b | ~d); word = (7 * i) % 16; break;
        }
        const uint32_t turned = std::rotl(a + mix + kSines[i] + words[word], kShifts[i / 16][i % 4]);
        a = d;
        d = c;
        c = b;
        b += turned;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

}  // namespace

std::array<uint8_t, 16> md5(ByteSpan data) {
    std::array<uint32_t, 4> state = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    size_t at = 0;
    for (; data.size() - at >= 64; at += 64) block(state, data.data() + at);

    // The rest, a 1 bit, zeros, and the length in bits.
    std::array<uint8_t, 128> tail{};
    const size_t left = data.size() - at;
    std::copy_n(data.begin() + static_cast<ptrdiff_t>(at), left, tail.begin());
    tail[left] = 0x80;
    const size_t size = left < 56 ? 64 : 128;
    const uint64_t bits = static_cast<uint64_t>(data.size()) * 8;
    writeLE32(&tail[size - 8], static_cast<uint32_t>(bits));
    writeLE32(&tail[size - 4], static_cast<uint32_t>(bits >> 32));
    for (size_t i = 0; i < size; i += 64) block(state, &tail[i]);

    std::array<uint8_t, 16> out;
    for (size_t i = 0; i < 4; ++i) writeLE32(&out[4 * i], state[i]);
    return out;
}

}  // namespace nyan::luca
