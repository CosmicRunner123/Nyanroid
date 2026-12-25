#include "nyan/luca/lzw.hpp"

#include <algorithm>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

// The container's two strings (Kanon.exe 0x14048cb88, CARTAGRA.exe 0x1404fc9a0).
constexpr char kMagicU16[] = "LZW";
constexpr char kMagicBits[] = "LZW2";

// Compares the NUL-terminated string at the start of the data without regard to ASCII case (Kanon.exe 0x1400ae000).
// The string may also end with the data.
bool startsWithString(ByteSpan data, const char* text) {
    size_t i = 0;
    for (; text[i]; ++i) {
        if (i >= data.size()) return false;
        uint8_t c = data[i];
        if (c >= 'a' && c <= 'z') c = static_cast<uint8_t>(c - 'a' + 'A');
        if (c != static_cast<uint8_t>(text[i])) return false;
    }
    return i == data.size() || data[i] == 0;
}

void copy16(uint8_t* to, const uint8_t* from) {
    uint8_t t[16];
    std::memcpy(t, from, 16);
    std::memcpy(to, t, 16);
}

// Where one block's phrases go. Phrase k is what code number k gave; starts[k] is where it begins.
struct PhraseWriter {
    uint8_t* out;
    size_t size;
    uint32_t* starts;
    size_t pos = 0;
    size_t cut = 0;  // bytes that found no room

    // Code number `i` of the block.
    void put(size_t i, uint32_t code) {
        starts[i] = static_cast<uint32_t>(pos);
        if (code < 0x100) {
            if (pos < size) {
                out[pos++] = static_cast<uint8_t>(code);
            } else {
                ++cut;
            }
            return;
        }
        const size_t k = code - 0x100;
        if (k == 0 || k > i) fail("LZW: a code refers to a phrase that does not exist yet");
        // Phrase k - 1 and the byte after it, which is the first of phrase k. When k is this very phrase, that byte
        // is the one written first here, so the bytes go in order.
        const uint8_t* from = out + starts[k - 1];
        const size_t length = starts[k] - starts[k - 1] + 1;
        uint8_t* to = out + pos;
        if (length + 16 <= size - pos) {
            size_t n = 0;
            do {
                copy16(to + n, from + n);
                n += 16;
            } while (n < length - 1);
            to[length - 1] = from[length - 1];
            pos += length;
            return;
        }
        const size_t room = std::min(length, size - pos);
        for (size_t n = 0; n < room; ++n) to[n] = from[n];
        pos += room;
        cut += length - room;
    }
};

}  // namespace

bool isLzw(ByteSpan data) { return startsWithString(data, kMagicU16) || startsWithString(data, kMagicBits); }

// cLzw's block list: Kanon.exe 0x140148ce0 reads the count and adds up the sizes, 0x140148e90 hands the blocks to the
// threads (CARTAGRA.exe 0x1401a55a0, 0x1401a5760). A thread's object has room for 256 blocks; that limit is not kept.
LzwBlocks lzwReadBlocks(ByteSpan data, LzwCodes codes) {
    ByteReader in(data, "LZW data");
    LzwBlocks list;
    list.codes = codes;
    const int32_t count = in.i32();
    if (count < 0 || static_cast<size_t>(count) > in.remaining() / 8) fail("LZW: bad block count");
    list.blocks.resize(static_cast<size_t>(count));
    const size_t unit = codes == LzwCodes::U16 ? 2 : 1;
    ByteReader table(in.span(static_cast<size_t>(count) * 8), "LZW block table");
    for (LzwBlock& b : list.blocks) {
        const int32_t length = table.i32();
        const int32_t size = table.i32();
        if (length < 0 || size < 0) fail("LZW: bad block size");
        b.codes = in.span(static_cast<size_t>(length) * unit);
        b.offset = list.size;
        b.size = static_cast<size_t>(size);
        list.size += b.size;
    }
    list.consumed = in.pos();
    return list;
}

// cLzw::cPackThread, the thread's work: Kanon.exe 0x1401491c0, CARTAGRA.exe 0x1401a5a60. The exe keeps a pointer per
// phrase and copies them byte by byte in order; the result is the same here. It cuts the last phrase of a block at the
// block's size (for bit codes every phrase); here nothing is ever written past it.
size_t lzwUnpackBlock(const LzwBlock& block, LzwCodes codes, uint8_t* out, std::vector<uint32_t>& starts) {
    const uint8_t* p = block.codes.data();
    const size_t bytes = block.codes.size();
    const size_t most = bytes / 2 + 1;  // a code takes at least 16 bits in both kinds
    if (starts.size() < most) starts.resize(most);
    PhraseWriter w{out, block.size, starts.data()};
    if (codes == LzwCodes::U16) {
        const size_t count = bytes / 2;
        for (size_t i = 0; i < count; ++i) w.put(i, readLE16(p + 2 * i));
        return w.pos + w.cut;
    }
    // 0x1401495a0: the block ends with the first code whose successor would start past the last byte.
    size_t bit = 0;
    for (size_t i = 0;; ++i) {
        const size_t at = bit >> 3;
        uint32_t window = 0;  // 1 + 18 bits from any bit of a byte fit in 26
        if (at + 4 <= bytes) {
            window = readLE32(p + at);
        } else {
            for (size_t n = 0; at + n < bytes; ++n) window |= static_cast<uint32_t>(p[at + n]) << (8 * n);
        }
        window >>= bit & 7;
        const uint32_t width = (window & 1) ? 18 : 15;
        const uint32_t code = (window >> 1) & ((1u << width) - 1);
        bit += 1 + width;
        if ((bit >> 3) > bytes) break;
        w.put(i, code);
    }
    return w.pos + w.cut;
}

// Kanon.exe 0x140148460 (CARTAGRA.exe 0x1401a4d20): string, i32 size, block list.
Bytes lzwUnpack(ByteSpan data) {
    LzwCodes codes = LzwCodes::U16;
    size_t head = 0;
    if (startsWithString(data, kMagicU16)) {
        head = sizeof(kMagicU16);
    } else if (startsWithString(data, kMagicBits)) {
        codes = LzwCodes::Bits;
        head = sizeof(kMagicBits);
    } else {
        fail("Not LZW data");
    }
    ByteReader in(data, "LZW data");
    in.skip(head);
    const int32_t size = in.i32();
    const LzwBlocks list = lzwReadBlocks(data.subspan(in.pos()), codes);
    if (size < 0 || list.size > static_cast<size_t>(size)) fail("LZW: the blocks are larger than the data");
    Bytes out(static_cast<size_t>(size));
    std::vector<uint32_t> starts;
    for (const LzwBlock& b : list.blocks) lzwUnpackBlock(b, codes, out.data() + b.offset, starts);
    return out;
}

// Kanon.exe 0x140149870, CARTAGRA.exe 0x1401a60e0; the dictionary's start at 0x14014a150 / 0x1401a6c80.
// The dictionary is a tree of phrases in an array: node 0 is the root, nodes 1 to 256 the single bytes, then every new
// phrase takes the next node. The array holds 0x27ffb0 bytes of 0x28-byte nodes; the phrase that takes the last one
// closes the block. A node's code is its index, or its index - 1 up to 256, so 0x100 is never written.
Bytes lzwPack(ByteSpan data) {
    constexpr uint32_t kNodes = 0x27ffb0 / 0x28;
    std::vector<uint16_t> firstChild(kNodes), nextSibling(kNodes);
    std::vector<uint8_t> value(kNodes);
    for (uint32_t c = 0; c < 256; ++c) value[c + 1] = static_cast<uint8_t>(c);

    std::vector<uint8_t> codes;
    codes.reserve(data.size() / 2);
    struct Block {
        uint32_t codes;
        uint32_t size;
    };
    std::vector<Block> blocks;
    size_t blockCodes = 0;  // where the block's codes start in `codes`
    size_t blockStart = 0;
    uint32_t used = 257;
    uint32_t node = 0;
    const auto emit = [&] {
        const uint32_t code = node > 0x100 ? node : node - 1;
        codes.push_back(static_cast<uint8_t>(code));
        codes.push_back(static_cast<uint8_t>(code >> 8));
    };
    const auto closeBlock = [&](size_t end) {
        blocks.push_back({static_cast<uint32_t>((codes.size() - blockCodes) / 2), static_cast<uint32_t>(end - blockStart)});
        blockCodes = codes.size();
        blockStart = end;
    };
    for (size_t i = 0; i < data.size();) {
        const uint8_t c = data[i];
        uint32_t next = 0;
        uint32_t last = 0;
        if (node == 0) {
            next = c + 1u;  // the root always has every byte
        } else {
            for (next = firstChild[node]; next && value[next] != c; next = nextSibling[next]) last = next;
        }
        if (next) {
            node = next;
            ++i;
            continue;
        }
        value[used] = c;
        firstChild[used] = 0;
        nextSibling[used] = 0;
        (last ? nextSibling[last] : firstChild[node]) = static_cast<uint16_t>(used);
        ++used;
        emit();
        node = 0;
        if (used == kNodes) {
            closeBlock(i);
            used = 257;
            std::fill(firstChild.begin(), firstChild.begin() + 257, uint16_t{0});
        }
    }
    // The exe reads a byte past an empty input here; nothing it packs is empty.
    if (node) {
        emit();
        closeBlock(data.size());
    }

    Bytes out(sizeof(kMagicU16) + 8 + 8 * blocks.size() + codes.size());
    std::memcpy(out.data(), kMagicU16, sizeof(kMagicU16));
    uint8_t* p = out.data() + sizeof(kMagicU16);
    writeLE32(p, static_cast<uint32_t>(data.size()));
    writeLE32(p + 4, static_cast<uint32_t>(blocks.size()));
    p += 8;
    for (const Block& b : blocks) {
        writeLE32(p, b.codes);
        writeLE32(p + 4, b.size);
        p += 8;
    }
    if (!codes.empty()) std::memcpy(p, codes.data(), codes.size());
    return out;
}

}  // namespace nyan::luca
