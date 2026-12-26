#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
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
// The program unpacked, once for all the questions below; empty for a file that is no .kcs.
class KcsCode {
public:
    struct Instruction {
        uint8_t op;
        uint8_t type[3];
        int32_t value[3];
    };

    KcsCode(ByteSpan kcs);
    KcsCode(const Bytes& kcs) : KcsCode(ByteSpan(kcs)) {}

    // The code's instructions in order (bytes that are no opcode skipped, as the disassembler does).
    const std::vector<Instruction>& instructions() const { return instructions_; }
    ByteSpan data() const { return data_; }  // the script's data, after the code
    KcsCode(const KcsCode&) = delete;
    KcsCode& operator=(const KcsCode&) = delete;

private:
    Bytes unpacked_;
    ByteSpan data_;
    std::vector<Instruction> instructions_;
};

// How many `callidx <native>` instructions (opcode 0x2b) the code holds; 0 if it is not a .kcs.
// Nyanroid runs the scene scripts itself, so where the games' sscripts differ it asks the game's own:
// Fruit's sscript calls native 737 (an image's colour conversion) only from its image load, the later
// ones from their per-frame step too (see ScenePlayer::setModeEachFrame).
size_t kcsNativeCallSites(const KcsCode& kcs, int32_t native);
// Whether the script's data (after the code; the tenth header word is its end) has this string
// constant, such as the adv.xml path of a setting it reads.
bool kcsHasString(const KcsCode& kcs, std::string_view text);
// How many `push` instructions push that string constant's address (the data's table of string
// constants gives it): where the code names a label it sends to an FE script, e.g. sscript's
// SEL_ENABLE to the choice screen, five times from Labyrinth's (2.6.1.72) on and four in Fruit's,
// REBELLIONS' and Ikinari's, whose choice state does not send it for request 0.
size_t kcsStringPushSites(const KcsCode& kcs, std::string_view text);
// The text a save made at a choice gets after its message where sscript's save writes it as a
// constant (Fruit's, REBELLIONS', Ikinari's and Amakano 1 PE's sscripts): the string constant the
// code pushes for the `callidx 14` (strcat) after the choice-state test `eq m[state], 15; eq
// m[state], 3` (Fruit 0x083b6d..0x083bb6, REBELLIONS 0x097e7f..0x097ec8, amakanoPE's 0x0a8953..
// 0x0a899c). The later sscripts append adv.xml's save/selectcomment, which main.kcs keeps in its
// settings (Nekopara 0x0ad3df..0x0ad433: `index <settings>, 84`): no constant, none then.
std::optional<std::string> kcsChoiceSaveComment(const KcsCode& sscript);
// The default a main.kcs gives an adv.xml string setting before it reads it: the string constant it
// copies (`push <text>; callidx 13`, in LSG's 1063) last before it pushes the setting's path
// (Nekopara main.kcs 0x005d9b / 0x005dca for save/selectcomment). None where it does not read it.
std::optional<std::string> kcsStringSettingDefault(const KcsCode& main, std::string_view path);
// The global string records a main.kcs reads back at boot: each `callidx 254` that reads the global
// record <key> (0x3000000n) whose `callidx 276` then sets string variable <var>, as (key, var).
// Amakano+'s main.kcs keeps the player's family and given names so (0x001ef7..0x001f73), as does
// Amakano 2's; Cyanotype's, Happiness 2's and Yukikoi's read the same two records, unused there.
// sscript writes them with the global flags (0x0aafe5).
std::vector<std::pair<uint32_t, int32_t>> kcsGlobalStringReads(const KcsCode& kcs);
// How many start parameters a motion script (mot.int's mot*.kcs / mc*.kcs) reads: one more than the
// highest k of its parameter reads, `mul 4, k` then `index` into the parameter block (m[0x8000009c],
// where the motion's start copies them). Two mcShake.kcs exist: Fruit's, Labyrinth's, REBELLIONS'
// and Ikinari's reads 5 (frames, count, x, y, z), the others' 6 (and a hold after each sway).
int32_t kcsMotionParameters(const KcsCode& kcs);
// How many `case <value>` instructions (opcode 0x34) the code holds: where a message reaches sscript
// only if its message switch has a case for it (the focus loss, 0xffff0019, in six of them).
size_t kcsCaseSites(const KcsCode& kcs, int32_t value);
// sscript's skip test, which the story asks each frame whether it skips (Nekopara 0x0153f4, Fruit
// 0x01137b, Labyrinth 0x013755): a switch on `keyskip` with cases 0, 1 and 2, whose cases ask for the
// Force Skip key (`push 12`, `callidx 285`), then the auto tests after the last ask, up to the
// function's `ret 0, 0`. Whether those tests let the scene's `auto on` keep the key when the fifth
// number of its `auto` is set (`lnot m[number]`, `land m[scene auto], [sp]`: Nekopara, Amakano 2,
// Cyanotype, Happiness 2, LSG, Yukikoi, Hatsumira and Amakano+). In Fruit's, Ikinari's, Labyrinth's,
// Eden's, Himawari's, Amakano 1's and REBELLIONS' the scene's auto holds the key back whatever.
bool kcsSkipTestReadsAutoNumber(const KcsCode& kcs);

}  // namespace nyan::cs2
