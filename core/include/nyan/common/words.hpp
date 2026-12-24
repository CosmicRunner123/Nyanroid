#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace nyan {

// The words of a line: what stands between white space (as `stream >> word` in the C locale).
inline std::vector<std::string> splitWords(std::string_view line) {
    constexpr std::string_view kSpace = " \t\n\v\f\r";
    std::vector<std::string> out;
    for (size_t at = line.find_first_not_of(kSpace); at != std::string_view::npos;) {
        const size_t end = std::min(line.find_first_of(kSpace, at), line.size());
        out.emplace_back(line.substr(at, end - at));
        at = line.find_first_not_of(kSpace, end);
    }
    return out;
}

}  // namespace nyan
