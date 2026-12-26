#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// What Luca System's saves are made of: the check value every save file has, and the exe's own way of writing and
// reading values (class ex::buffer). Whatever keeps itself in a save goes through these two classes, so a file from
// the PC reads here as it does there, and one written here has the same bytes.

// The check value: XXH64 with seed 0 (Kanon.exe 0x14001e630, CARTAGRA.exe 0x1400223a0). The exe's one exception: no
// bytes at all give 0.
uint64_t saveHash(ByteSpan data);

// Writes values one after another, little endian and unaligned.
class SaveWriter {
public:
    // Only the lowest bits of a value are written, as the exe does with its ints.
    void u8(uint32_t value) { number(value, 1); }    // Kanon.exe 0x140060be0, CARTAGRA.exe 0x1400b3510
    void u16(uint32_t value) { number(value, 2); }   // 0x1400788d0, 0x1400cf010
    void u24(uint32_t value) { number(value, 3); }   // 0x1401b0f90, 0x1402120a0
    void u32(uint32_t value) { number(value, 4); }   // 0x1400a7cc0, 0x140101620
    void u64(uint64_t value) { number(value, 8); }   // 0x1400a7d80, 0x140101ad0
    void half(float value) { u16(toHalf(value)); }   // 0x1401b0ed0, 0x140211fe0
    // Bits fill a byte from the lowest one up; after eight comes a new byte. Any other value starts at the next whole
    // byte (0x1400a7ad0, 0x1401018f0).
    void bit(bool value);
    void bytes(ByteSpan data);  // 0x140106a10, 0x14015ff20
    // Text and a 0 after it. The exe turns its texts into UTF-8 here (0x1400a7710, 0x140101400).
    void string(std::string_view utf8);
    void string16(std::u16string_view text);

    // A byte of bits that is not full counts as a whole one.
    size_t size() const { return data_.size(); }
    const Bytes& data() const { return data_; }
    Bytes take();

    // For lengths and check values that are known only afterwards. The place must have been written.
    void patch16(size_t at, uint16_t value) { patch(at, value, 2); }
    void patch32(size_t at, uint32_t value) { patch(at, value, 4); }
    void patch64(size_t at, uint64_t value) { patch(at, value, 8); }

    // Volumes are kept as 16-bit floats. The digits that have no room are cut off, not rounded, and -0 keeps its sign
    // (Kanon.exe 0x1401b0e00, CARTAGRA.exe 0x140211f10; the scripts' operands have a function of their own).
    static uint16_t toHalf(float value);

private:
    void number(uint64_t value, size_t size);
    void patch(size_t at, uint64_t value, size_t size);

    Bytes data_;
    int bits_ = 0;  // how many bits of the last byte are taken; 0 = no byte of bits is open
};

// Reads them back. A value that is not there does not stop the exe: it is 0, or what the caller gives for `missing`,
// and the position stays where it is. So a save of an older version, which ends earlier, reads with the rest at its
// defaults.
class SaveReader {
public:
    explicit SaveReader(ByteSpan data) : data_(data) {}

    uint8_t u8(uint8_t missing = 0) { return static_cast<uint8_t>(number(1, 1, missing)); }
    int8_t i8(int8_t missing = 0) { return static_cast<int8_t>(u8(static_cast<uint8_t>(missing))); }
    uint16_t u16(uint16_t missing = 0) { return static_cast<uint16_t>(number(2, 2, missing)); }
    int16_t i16(int16_t missing = 0) { return static_cast<int16_t>(u16(static_cast<uint16_t>(missing))); }
    uint32_t u32(uint32_t missing = 0) { return static_cast<uint32_t>(number(4, 4, missing)); }
    int32_t i32(int32_t missing = 0) { return static_cast<int32_t>(u32(static_cast<uint32_t>(missing))); }
    uint64_t u64(uint64_t missing = 0) { return number(8, 8, missing); }
    // These two only count as there if four bytes are left, although they take three and two: the exe loads four.
    uint32_t u24() { return static_cast<uint32_t>(number(3, 4, 0)); }
    float half(float missing = 0.0f) { return fromHalf(static_cast<uint16_t>(number(2, 4, SaveWriter::toHalf(missing)))); }
    bool bit(bool missing = false);

    // The next n bytes; empty, and the position stays, if there are fewer.
    ByteSpan bytes(size_t n);
    // The next n bytes, or all that is left if there are fewer: how the system data's blocks are read.
    ByteSpan bytesOrRest(size_t n);
    void skip(size_t n) { bytes(n); }
    // The next n bytes as a reader of their own.
    SaveReader sub(size_t n) { return SaveReader(bytes(n)); }

    // Up to the next 0, which is skipped, or to the end (Kanon.exe 0x14008b1e0, CARTAGRA.exe 0x140101cd0).
    std::string string();
    std::u16string string16();  // Kanon.exe in 0x140186480

    // What is left, from the next whole byte on, without taking it.
    ByteSpan rest() const { return data_.subspan(pos()); }
    // Goes on at another place of the same data; past the end = at the end.
    void seek(size_t to) {
        pos_ = to < data_.size() ? to : data_.size();
        bits_ = 0;
    }

    // Where the next value that is not a bit starts.
    size_t pos() const { return bits_ > 0 ? pos_ + 1 : pos_; }
    size_t remaining() const { return data_.size() - pos(); }
    bool atEnd() const { return remaining() == 0; }
    // Whether a value was asked for that was not there. The exe does not keep this.
    bool overran() const { return overran_; }

    // The ordinary value of the 16 bits (Kanon.exe in 0x140186480, CARTAGRA.exe in 0x1401e6aa0).
    static float fromHalf(uint16_t half);

private:
    void closeBits();
    uint64_t number(size_t size, size_t needed, uint64_t missing);

    ByteSpan data_;
    size_t pos_ = 0;
    int bits_ = 0;  // how many bits of the byte at pos_ have been read
    bool overran_ = false;
};

}  // namespace nyan::luca
