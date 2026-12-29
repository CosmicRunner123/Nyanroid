#pragma once

// For the tools that run every command of a game: which commands stand where the story never comes, because a condition that has
// numbers alone keeps it away. The games' scripts were made with macros, which leave such conditions behind.

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"

namespace nyan::luca {

// The value of an IFY's or IFN's condition if no variable, function or name is in it.
std::optional<int32_t> constantCondition(const ScriptInstruction& instruction, const ScriptDialect& dialect);

// The places where other commands begin scripts (JUMP and FARCALL) in this one, by the called script's name in lower case.
void addCalledPlaces(const ScriptFile& script, const ScriptDialect& dialect, std::map<std::string, std::set<int32_t>>& called);

// The commands of a script that could be reached from its start or one of `starts` if every condition went both ways, but not as the
// constant ones really go.
std::set<int32_t> behindConstants(const ScriptFile& script, const ScriptDialect& dialect, const std::set<int32_t>& starts);

}  // namespace nyan::luca
