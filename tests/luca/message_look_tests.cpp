// The message windows' own rules: names that choose a plate, and the message's place in the window.

#include "check.hpp"
#include "luca/tasks/message_look_common.hpp"

namespace luca_tests {

using namespace nyan::luca;

namespace {

void testSameWord() {
    CHECK(sameWord(u"Red Fox", "red fOX"));
    CHECK(!sameWord(u"Red Fox", "Red Foxes"));
    CHECK(!sameWord(u"Red Foxes", "Red Fox"));
    CHECK(!sameWord(u"[", "{"));  // only letters have two forms
    // The names in the exes are UTF-8.
    CHECK(sameWord(u"\u72d0\u30fb\u732b", "\xe7\x8b\x90\xe3\x83\xbb\xe7\x8c\xab"));
    CHECK(!sameWord(u"\u72d0\u30fb\u72ac", "\xe7\x8b\x90\xe3\x83\xbb\xe7\x8c\xab"));
    CHECK(sameWord(u"\u00e9T", "\xc3\xa9t"));
    CHECK(sameWord(u"", ""));
}

void testPlaces() {
    // Kanon.exe 0x1403505e0 makes the message's place narrower than the window (166, 1280 - 332); AIR.exe has no such lines.
    CHECK_EQ(lookRulesFor(LucaGame::Kanon).beside, 166);
    CHECK_EQ(lookRulesFor(LucaGame::Air).beside, 0);
    CHECK_EQ(lookRulesFor(LucaGame::Lunaria).beside, 0);
}

}  // namespace

void messageLookTests() {
    testSameWord();
    testPlaces();
}

}  // namespace luca_tests
