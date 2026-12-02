#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::cs2 {

// A compiled CatSystem2 script (.kcs: sscript, main, movie, ...): "KCS\0", twelve header words (the
// third the code's offset, 0x34, the fourth its size), then zlib data: the code, addressed from 0,
// and after it the script's data. Each instruction is an opcode byte and a fixed number of operands,
// each a type byte and a 32-bit value.
//
// How many `callidx <native>` instructions (opcode 0x2b) the code holds; 0 if it is not a .kcs.
// Nyanroid runs the scene scripts itself, so where the games' sscripts differ it asks the game's own:
// Fruit's sscript calls native 737 (an image's colour conversion) only from its image load, the later
// ones from their per-frame step too (see ScenePlayer::setModeEachFrame).
size_t kcsNativeCallSites(ByteSpan kcs, int32_t native);
// Whether the script's data (after the code; the tenth header word is its end) has this string
// constant, such as the adv.xml path of a setting it reads.
bool kcsHasString(ByteSpan kcs, std::string_view text);
// The global string records a main.kcs reads back at boot: each `callidx 254` that reads the global
// record <key> (0x3000000n) whose `callidx 276` then sets string variable <var>, as (key, var).
// Amakano+'s main.kcs keeps the player's family and given names so (0x001ef7..0x001f73), as does
// Amakano 2's; Cyanotype's, Happiness 2's and Yukikoi's read the same two records, unused there.
// sscript writes them with the global flags (0x0aafe5).
std::vector<std::pair<uint32_t, int32_t>> kcsGlobalStringReads(ByteSpan kcs);
// How many start parameters a motion script (mot.int's mot*.kcs / mc*.kcs) reads: one more than the
// highest k of its parameter reads, `mul 4, k` then `index` into the parameter block (m[0x8000009c],
// where the motion's start copies them). Two mcShake.kcs exist: Fruit's, Labyrinth's, REBELLIONS'
// and Ikinari's reads 5 (frames, count, x, y, z), the others' 6 (and a hold after each sway).
int32_t kcsMotionParameters(ByteSpan kcs);

}  // namespace nyan::cs2
