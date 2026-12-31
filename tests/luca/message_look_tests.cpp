// The message windows' own rules: names that choose a plate, and the message's place in the window.

#include "check.hpp"
#include "luca/tasks/message_look_common.hpp"
#include "nyan/luca/tasks/bgm_select.hpp"
#include "nyan/luca/tasks/language_list.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"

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

void testHurry() {
    // (rules, place, no text, ends the block, on show, all typed)
    const MessageWinRules kanon = messageWinRulesFor(LucaGame::Kanon), cartagra = messageWinRulesFor(LucaGame::Cartagra);
    for (const MessageWinRules& rules : {kanon, cartagra}) {
        CHECK(hurriesOverPage(rules, 0, false, false, true, false));
        CHECK(!hurriesOverPage(rules, 0, false, true, true, false));
        CHECK(hurriesOverPage(rules, 1, true, true, true, false));
        CHECK(!hurriesOverPage(rules, 1, true, false, true, true));
    }
    // Nothing is left to type: only CARTAGRA.exe leaves the run mode alone then.
    CHECK(hurriesOverPage(kanon, 0, true, false, false, true));
    CHECK(!hurriesOverPage(cartagra, 0, true, false, false, true));
    CHECK(hurriesOverPage(kanon, 1, false, false, true, true));
    CHECK(!hurriesOverPage(cartagra, 1, false, false, true, true));
}

void testTextAhead() {
    // 0x1401df54e: a slow fade of AIR's window takes its text along.
    CHECK(60.0f <= messageWinRulesFor(LucaGame::Air).textAheadUpTo);
    CHECK(!(91.0f <= messageWinRulesFor(LucaGame::Air).textAheadUpTo));
    CHECK(6000.0f <= messageWinRulesFor(LucaGame::Kanon).textAheadUpTo);
}

void testLogRules() {
    CHECK_EQ(messageLogRulesFor(LucaGame::Kanon).boxColour, 0xffd29600u);
    CHECK_EQ(messageLogRulesFor(LucaGame::Air).boxColour, 0xffd28c28u);  // 0x140033690
    // A task's choice in the log: only CARTAGRA.exe asks for the entry's mark "undo".
    CHECK(messageLogLinesRulesFor(LucaGame::Cartagra).taskChoiceAsksUndo);
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Air})
        CHECK(!messageLogLinesRulesFor(game).taskChoiceAsksUndo);
}

void testListRules() {
    CHECK_EQ(languageListRulesFor(LucaGame::Kanon).titleEdge, 0xff782800u);
    CHECK_EQ(languageListRulesFor(LucaGame::Lunaria).titleEdge, 0xc8696969u);
    CHECK_EQ(languageListRulesFor(LucaGame::Air).titleEdge, 0xffa5462du);
    // One colour over another: over nothing it stays, as nothing at all; over white it lightens it.
    CHECK_EQ(LanguageList::over(0, 0x28dacc8d), 0x28dacc8du);
    CHECK_EQ(LanguageList::over(0, 0x00dacc8d), 0u);
    CHECK_EQ(LanguageList::over(0xffffffff, 0x00123456), 0xffffffffu);
    CHECK_EQ(LanguageList::over(0xffffffff, 0xff123456), 0xff123456u);
    CHECK_EQ(LanguageList::over(0xffffffff, 0x80000000), 0xff7f7f7fu);
    // Names that can be read on their rows: dark ones on a box, light ones where the window alone lies behind them.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Air, LucaGame::Loopers, LucaGame::SummerPocketsRB}) {
        const LanguageListRules rules = languageListRulesFor(game);
        CHECK_EQ(rules.row >> 24 != 0, rules.nameColour == 0xff000000);
        CHECK_EQ(rules.currentStays, game == LucaGame::SummerPocketsRB);
    }
    // The music chooser has its numbers in every language.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air})
        for (int i = 0; i < languageCount(game); ++i) CHECK(bgmSelectRulesFor(game).numberSize[static_cast<size_t>(i)] > 0);
    CHECK_EQ(bgmSelectRulesFor(LucaGame::Kanon).numberDown[2], -2);
    // Only AIR.exe asks for a wait before both jumps.
    CHECK(messageWinRulesFor(LucaGame::Air).backNeedsWait && !messageWinRulesFor(LucaGame::Kanon).backNeedsWait);
}

}  // namespace

void messageLookTests() {
    testListRules();
    testTextAhead();
    testLogRules();
    testSameWord();
    testPlaces();
    testHurry();
}

}  // namespace luca_tests
