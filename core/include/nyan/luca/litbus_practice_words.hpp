#pragma once

// The words of the batting practice of Little Busters!, out of the player's own exe. They are single strings that the code pushes just
// before the number of the voice (push the English, push the Japanese, push the voice), so they are found by that number.

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "nyan/luca/exe_image.hpp"

namespace nyan::luca::practice {

class Words {
public:
    struct Text {
        uint64_t japanese = 0, english = 0;  // where they stand
    };
    Words() = default;
    explicit Words(const ExeImage& exe);

    // `which`: the one in the order of the code, of those with other words for the same voice.
    Text find(int voice, int which = 0) const;
    size_t size() const { return found_.size(); }

private:
    void scan(const ExeImage& exe, uint64_t from, uint64_t to);
    std::map<int, std::vector<Text>> found_;
};

}  // namespace nyan::luca::practice
