// The table of the sample voices' volumes as the exes' INIT reads it (Kanon.exe 0x14030f3e0): four bytes a character, 0 for
// one the table has no room for, nothing for an empty table. The interpreter confirmed it on random tables.

#include <array>

#include "check.hpp"
#include "nyan/luca/tasks/voice_adjust.hpp"

namespace luca_tests {

void voiceAdjustTests() {
    using nyan::luca::SampleVoiceAdjust;
    std::array<int32_t, SampleVoiceAdjust::kCharacters> first{}, second{};
    first.fill(7);
    second.fill(9);
    SampleVoiceAdjust::readTable({}, 4, first, second);
    CHECK_EQ(first[0], 7);
    CHECK_EQ(second[0], 9);
    // Two numbers and one byte more, for four characters.
    SampleVoiceAdjust::readTable({1, 0, 0, 0, 0xfe, 0xff, 0xff, 0xff, 5}, 4, first, second);
    for (const auto* list : {&first, &second}) {
        CHECK_EQ((*list)[0], 1);
        CHECK_EQ((*list)[1], -2);
        CHECK_EQ((*list)[2], 0);
        CHECK_EQ((*list)[3], 0);
    }
    CHECK_EQ(first[4], 7);
    CHECK_EQ(second[4], 9);
}

}  // namespace luca_tests
