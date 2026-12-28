#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

namespace nyan::luca {

// The value of an expression in LITBUS_WIN32.exe's scripts (0x47f160; the newer exes' is ScriptVm::evaluate()). There are two ranks
// of operators only, each worked out from the left: `* / % && || & | << >>` bind tighter than `+ - == != < > <= >=`. One sign or `!`
// may stand before each operand, brackets included. The end is the end of the text or a comma; an empty text is 0.
// `read` gives a variable's value ("#12", "#12[...]"; "?12" is 1 if it isn't 0), `log` gets what the exe writes into its log.
int32_t evaluateTwoRanks(std::string_view text, const std::function<int32_t(int32_t)>& read,
                         const std::function<void(const char*)>& log = {});

}  // namespace nyan::luca
