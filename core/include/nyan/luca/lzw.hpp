#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// Luca System's LZW (class cLzw), used by the save data, the script labels and the CZ pictures.
//
// Packed data is a list of blocks, each with a dictionary of its own:
//   i32 block count, then per block u32 length and u32 unpacked size, then the blocks' codes one after another.
// The length counts 16-bit codes (LzwCodes::U16) or bytes (LzwCodes::Bits). A code under 0x100 is that byte; code n
// from 0x101 on is what code number n - 0x101 of the block gave, plus the byte after it. (0x100 is never written.)
// The container saves and scripts use puts a string and the whole size in front:
//   "LZW" or "LZW2", 0, i32 unpacked size, then the list; "LZW2" holds bit codes.

enum class LzwCodes {
    U16,   // little-endian 16-bit codes ("LZW", CZ1, CZ3, CZ4)
    Bits,  // a stream of bits, lowest first: one bit that says 15 (0) or 18 (1) bits follow ("LZW2", CZ2, CZ5)
};

// True if the data starts with the string "LZW" or "LZW2" (in any case, as the exe compares it).
bool isLzw(ByteSpan data);

// Unpacks a container; throws nyan::Error on anything else or on codes that point outside their block.
Bytes lzwUnpack(ByteSpan data);

// Packs the data into an "LZW" container, byte for byte as the exe does.
Bytes lzwPack(ByteSpan data);

// One block of a list: its codes and the bytes they unpack to.
struct LzwBlock {
    ByteSpan codes;
    size_t offset = 0;  // where its bytes start in the whole
    size_t size = 0;
};

struct LzwBlocks {
    LzwCodes codes = LzwCodes::U16;
    std::vector<LzwBlock> blocks;
    size_t size = 0;      // all blocks together, unpacked
    size_t consumed = 0;  // the list's length in the packed data
};

// Reads the list at the start of the data; throws nyan::Error if it runs past the end.
LzwBlocks lzwReadBlocks(ByteSpan data, LzwCodes codes);

// Unpacks one block to out[0, block.size). Blocks don't depend on each other, so a caller may unpack them on several
// threads. `starts` is scratch space, reused from call to call. Returns how many bytes the codes stand for: the last
// phrase is cut at the block's size, as in the exe, so this can be more than block.size (no file of the games is so).
size_t lzwUnpackBlock(const LzwBlock& block, LzwCodes codes, uint8_t* out, std::vector<uint32_t>& starts);

}  // namespace nyan::luca
