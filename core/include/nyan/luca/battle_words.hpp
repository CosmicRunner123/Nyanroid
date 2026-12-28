#pragma once

// The words the scripts of LITBUS_WIN32.exe give to its battles: what a fighter can own, and the parts of the titles they bear. The
// page Status shows them, too. BTFUNC with the functions 0 and 1 reads them (0x515190); two scripts with nothing else in them do so
// when the engine starts (0x56b2b0).

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace nyan::luca {

class OperandReader;
class ScriptMachine;

struct BattleWords {
    static constexpr int kThings = 142, kParts = 746;

    struct Thing {
        int8_t kind = 0, value = 0, icon = 0;  // 0xf9dee8 on: `icon` is the picture before its name (0x7a5a98)
        std::array<std::u16string, 2> name;    // Japanese, English
    };

    // The operands behind the function's number. False: it is none of the two.
    bool read(int function, OperandReader& in);
    const Thing* thing(int number) const {
        return number >= 0 && static_cast<size_t>(number) < things.size() ? &things[static_cast<size_t>(number)] : nullptr;
    }
    // A title is made of two parts, each of which may be missing (0); `between` stands before the second one in English. 0x57b5e0.
    std::u16string title(int first, int second, int language, const std::u16string& between) const;

    std::vector<Thing> things;                            // 0xf9dee8
    std::vector<std::array<std::u16string, 2>> parts;     // 0xf9e590
};

}  // namespace nyan::luca
