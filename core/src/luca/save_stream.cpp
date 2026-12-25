#include "nyan/luca/save_stream.hpp"

#include <algorithm>
#include <bit>
#include <utility>

namespace nyan::luca {

namespace {

constexpr uint64_t kPrime1 = 0x9E3779B185EBCA87ull;
constexpr uint64_t kPrime2 = 0xC2B2AE3D27D4EB4Full;
constexpr uint64_t kPrime3 = 0x165667B19E3779F9ull;
constexpr uint64_t kPrime4 = 0x85EBCA77C2B2AE63ull;
constexpr uint64_t kPrime5 = 0x27D4EB2F165667C5ull;

uint64_t load64(const uint8_t* p) { return readLE32(p) | static_cast<uint64_t>(readLE32(p + 4)) << 32; }

uint64_t hashRound(uint64_t lane, uint64_t input) { return std::rotl(lane + input * kPrime2, 31) * kPrime1; }

}  // namespace

// The exe has the steps in three functions: update 0x14001e8c0, the end 0x14001e6f0 (CARTAGRA.exe 0x140022720 and
// 0x140022540).
uint64_t saveHash(ByteSpan data) {
    if (data.empty()) return 0;
    const uint8_t* p = data.data();
    const uint8_t* const end = p + data.size();
    uint64_t h = kPrime5;
    if (data.size() >= 32) {
        uint64_t lanes[4] = {kPrime1 + kPrime2, kPrime2, 0, 0 - kPrime1};
        for (; end - p >= 32; p += 32) {
            for (int i = 0; i < 4; ++i) lanes[i] = hashRound(lanes[i], load64(p + 8 * i));
        }
        h = std::rotl(lanes[0], 1) + std::rotl(lanes[1], 7) + std::rotl(lanes[2], 12) + std::rotl(lanes[3], 18);
        for (uint64_t lane : lanes) h = (h ^ hashRound(0, lane)) * kPrime1 + kPrime4;
    }
    h += data.size();
    for (; end - p >= 8; p += 8) h = std::rotl(h ^ hashRound(0, load64(p)), 27) * kPrime1 + kPrime4;
    if (end - p >= 4) {
        h = std::rotl(h ^ readLE32(p) * kPrime1, 23) * kPrime2 + kPrime3;
        p += 4;
    }
    for (; p < end; ++p) h = std::rotl(h ^ *p * kPrime5, 11) * kPrime1;
    h = (h ^ h >> 33) * kPrime2;
    h = (h ^ h >> 29) * kPrime3;
    return h ^ h >> 32;
}

uint16_t SaveWriter::toHalf(float value) {
    const uint32_t bits = std::bit_cast<uint32_t>(value);
    const uint32_t sign = bits & 0x80000000u;
    uint32_t a = bits ^ sign;
    if (a < 0x38800000u) {
        // Too small for a leading 1: count in steps of 2^-24, below in the digits cut off by the shift.
        a = static_cast<uint32_t>(static_cast<int32_t>(std::bit_cast<float>(a) * 137438953472.0f));  // 2^37
    } else if (a > 0x477fe000u && a < 0x7f800000u) {
        a = 0x7f800000u;  // too large: infinite
    } else if (a > 0x7f800000u && a < 0x7f802000u) {
        a = 0x7f802000u;  // not a number, and stays so when the digits are cut
    }
    uint32_t u = a >> 13;
    if (u > 0x23bff) u -= 0x1c000;
    if (u > 0x3ff) u = (u + 0x4000) & 0xffff;
    return static_cast<uint16_t>(u | sign >> 16);
}

float SaveReader::fromHalf(uint16_t half) {
    const uint32_t sign = half & 0x8000u;
    uint32_t u = half ^ sign;
    if (u > 0x3ff) u += 0x1c000;
    if (u > 0x23bff) u += 0x1c000;
    const uint32_t bits =
        u < 0x400 ? std::bit_cast<uint32_t>(static_cast<float>(u) * 5.9604644775390625e-08f) : u << 13;  // 2^-24
    return std::bit_cast<float>(bits | sign << 16);
}

// ---- Writing ----

void SaveWriter::number(uint64_t value, size_t size) {
    bits_ = 0;
    for (size_t i = 0; i < size; ++i) data_.push_back(static_cast<uint8_t>(value >> (8 * i)));
}

void SaveWriter::bit(bool value) {
    if (bits_ == 0) data_.push_back(0);
    if (value) data_.back() |= static_cast<uint8_t>(1 << bits_);
    bits_ = (bits_ + 1) & 7;
}

void SaveWriter::bytes(ByteSpan data) {
    bits_ = 0;
    data_.insert(data_.end(), data.begin(), data.end());
}

void SaveWriter::string(std::string_view utf8) {
    bytes({reinterpret_cast<const uint8_t*>(utf8.data()), utf8.size()});
    u8(0);
}

void SaveWriter::string16(std::u16string_view text) {
    for (char16_t c : text) u16(c);
    u16(0);
}

void SaveWriter::patch(size_t at, uint64_t value, size_t size) {
    if (at > data_.size() || size > data_.size() - at) fail("Save data: a value is to be filled in past the end");
    for (size_t i = 0; i < size; ++i) data_[at + i] = static_cast<uint8_t>(value >> (8 * i));
}

Bytes SaveWriter::take() {
    bits_ = 0;
    return std::exchange(data_, {});
}

// ---- Reading ----

void SaveReader::closeBits() {
    pos_ = pos();
    bits_ = 0;
}

uint64_t SaveReader::number(size_t size, size_t needed, uint64_t missing) {
    closeBits();
    if (data_.size() - pos_ < needed) {
        overran_ = true;
        return missing;
    }
    uint64_t value = 0;
    for (size_t i = 0; i < size; ++i) value |= static_cast<uint64_t>(data_[pos_ + i]) << (8 * i);
    pos_ += size;
    return value;
}

bool SaveReader::bit(bool missing) {
    if (pos_ >= data_.size()) {
        overran_ = true;
        return missing;
    }
    const bool value = (data_[pos_] >> bits_ & 1) != 0;
    if (++bits_ == 8) {
        bits_ = 0;
        ++pos_;
    }
    return value;
}

ByteSpan SaveReader::bytes(size_t n) {
    closeBits();
    if (data_.size() - pos_ < n) {
        overran_ = true;
        return {};
    }
    const ByteSpan part = data_.subspan(pos_, n);
    pos_ += n;
    return part;
}

ByteSpan SaveReader::bytesOrRest(size_t n) {
    closeBits();
    if (data_.size() - pos_ < n) overran_ = true;
    return bytes(std::min(n, data_.size() - pos_));
}

std::string SaveReader::string() {
    closeBits();
    std::string text;
    while (pos_ < data_.size()) {
        const uint8_t c = data_[pos_++];
        if (c == 0) break;
        text.push_back(static_cast<char>(c));
    }
    return text;
}

std::u16string SaveReader::string16() {
    closeBits();
    std::u16string text;
    while (data_.size() - pos_ >= 2) {
        const uint16_t c = readLE16(&data_[pos_]);
        pos_ += 2;
        if (c == 0) break;
        text.push_back(static_cast<char16_t>(c));
    }
    return text;
}

}  // namespace nyan::luca
