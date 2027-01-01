#pragma once

#include <cstdint>

namespace nyan::luca {

// A variable the engine itself looks at, by the number it has in the newer exes (Kanon.exe and those after it: 26001 on, 30001
// on). LITBUS_WIN32.exe gives some of them other numbers and lacks the rest: VariableRules::engineVariables says which. A type of its
// own, so that a script's number and an engine's name for one are never mixed up.
struct EngineVar {
    int32_t number = 0;
    constexpr EngineVar operator+(int32_t n) const { return {number + n}; }
    constexpr bool operator==(const EngineVar&) const = default;
    constexpr explicit operator bool() const { return number != 0; }
};

// A second variable for what 26036 says, the window stays open behind a message. KOUSAI_TOSHI.exe alone, where its number is 26037;
// the other games have none, and theirs is one that no game has, always 0.
inline constexpr EngineVar kVarWindowStaysOpenToo{26900};

}  // namespace nyan::luca
