// The names of the manual's pictures and its chapters, on made-up ones. The words are the engine's own (Kanon.exe 0x1401c0a80,
// 0x1401c40f0); number() was compared with 0x1400c2610 in the interpreter.
#include <string_view>

#include "check.hpp"
#include "nyan/luca/tasks/manual.hpp"

namespace luca_tests {

using namespace nyan::luca;

namespace {

int numberOf(std::string_view text, size_t& at) {
    at = 0;
    return ManualName::number(text, at);
}

}  // namespace

void manualTests() {
    size_t at = 0;
    CHECK(numberOf("007_", at) == 7 && at == 3);
    CHECK(numberOf("-42", at) == -42 && at == 3);
    CHECK(numberOf("+x", at) == 0 && at == 0);
    CHECK(numberOf("", at) == 0 && at == 0);

    int language = 0, number = 0;
    CHECK(ManualName::page("MANUAL03", 3, language, number) && language == 0 && number == 3);
    CHECK(ManualName::page("deck_en_manual12", 3, language, number) && language == 1 && number == 12);
    CHECK(ManualName::page("ZC_MANUAL01", 3, language, number) && language == 2 && number == 1);
    CHECK(!ManualName::page("ZT_MANUAL01", 3, language, number));
    CHECK(!ManualName::page("MANUAL01_LINKTO_1_02", 3, language, number));

    // A game with five languages: FR_ is the third, the Chinese ones follow.
    CHECK(ManualName::page("FR_MANUAL01", 5, language, number) && language == 2 && number == 1);
    CHECK(ManualName::page("ZC_MANUAL01", 5, language, number) && language == 3);
    CHECK(ManualName::page("ZT_MANUAL01", 5, language, number) && language == 4);

    int place = 0, target = 0;
    CHECK(ManualName::link("MANUAL01_LINKTO_2_05", 3, 0, true, place, target) && place == 2 && target == 5);
    CHECK(!ManualName::link("MANUAL02_LINKTO_2_05", 3, 0, true, place, target));
    CHECK(ManualName::link("EN_MANUAL02_LINKTO_1_09", 3, 1, false, place, target) && place == 1 && target == 9);
    CHECK(!ManualName::link("MANUAL02_LINKTO_1_09", 3, 1, false, place, target));  // not of this language

    // Three chapters and a last page; in the other language the middle one has twice the pages.
    ManualChapters a, b;
    a.starts = {0, 1, 3};
    a.finish(2, 6);
    b.starts = {0, 1, 5};
    b.finish(2, 8);
    CHECK(a.counts[1] == 2 && a.counts[2] == 2 && a.starts[3] == 5);
    CHECK(a.ofPage[2] == 1 && a.ofPage[4] == 2);
    CHECK(a.same(0, b) == 0);
    CHECK(a.same(2, b) == 3);
    CHECK(b.same(4, a) == 2);
    CHECK(a.same(-1, b) == -1);
    ManualChapters none;
    CHECK(none.same(0, a) == -1);
}

}  // namespace luca_tests
