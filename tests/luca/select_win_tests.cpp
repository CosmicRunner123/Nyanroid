// The window of the choices: where the games differ, and how the text of a SELECT is split. The numbers are the exes'
// (the addresses stand at SelectWinRules' fields).

#include <array>
#include <string>

#include "check.hpp"
#include "nyan/luca/tasks/custom_select.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"

namespace luca_tests {

using namespace nyan::luca;

namespace {

void rules() {
    // An item without a size of its own has no room for its text, which then isn't drawn.
    const SelectWinRules kanon = selectWinRulesFor(LucaGame::Kanon), air = selectWinRulesFor(LucaGame::Air);
    CHECK(kanon.itemWidth == 1280 && kanon.itemHeight == 74);
    CHECK(air.itemWidth == 1280 && air.itemHeight == 74);
    const SelectWinRules lunaria = selectWinRulesFor(LucaGame::Lunaria), cartagra = selectWinRulesFor(LucaGame::Cartagra);
    // The mouse goes with the cursor by itself in the two later ones: slot 12 of each.
    CHECK_EQ(kanon.mouseFollows + air.mouseFollows, 0);
    CHECK_EQ(lunaria.mouseFollows + cartagra.mouseFollows, 2);
    CHECK(cartagra.mouseBelowText && !lunaria.mouseBelowText && !lunaria.placedForMouse);
    CHECK(cartagra.startKeepsFastestSkip && !lunaria.startKeepsFastestSkip && !air.startKeepsFastestSkip);
    CHECK(lunaria.itemWidth == 1152 && lunaria.itemHeight == 96);
    CHECK(cartagra.itemWidth == 1080 && cartagra.itemHeight == 122);
    for (const LucaGame game : {LucaGame::Loopers, LucaGame::SummerPocketsRB}) {
        const SelectWinRules other = selectWinRulesFor(game);
        CHECK(other.itemWidth > 0 && other.itemHeight > 0);
    }
    // LUNARiA.exe's option counts the other way round.
    CHECK_EQ(kanon.readTextsOff, 0);
    CHECK_EQ(air.readTextsOff, 0);
    CHECK_EQ(cartagra.readTextsOff, 0);
    CHECK_EQ(lunaria.readTextsOff, 1);
    // LUNARiA.exe's choices know nothing of skip mode; CARTAGRA.exe asks whether the answer's text is read, and keeps the mode
    // while the question before a jump stands.
    using Mode = SelectWinRules::SkipMode;
    CHECK(kanon.skipMode == Mode::AnyKeyEnds && air.skipMode == Mode::AnyKeyEnds && lunaria.skipMode == Mode::NotHere &&
          cartagra.skipMode == Mode::ReadAnswer);
    CHECK(kanon.questionEndsSkipMode && air.questionEndsSkipMode && !lunaria.questionEndsSkipMode && !cartagra.questionEndsSkipMode);
    CHECK(cartagra.goOnNeedsUsable && !kanon.goOnNeedsUsable && !air.goOnNeedsUsable && !lunaria.goOnNeedsUsable);
}

void taskRules() {
    // Only CARTAGRA.exe's choices of a task know both keys for rewinding at a set speed; Kanon.exe has no such keys at all.
    const CustomSelectRules kanon = customSelectRulesFor(LucaGame::Kanon), cartagra = customSelectRulesFor(LucaGame::Cartagra),
                            lunaria = customSelectRulesFor(LucaGame::Lunaria), air = customSelectRulesFor(LucaGame::Air);
    CHECK(cartagra.fastestRewindHeld && !kanon.fastestRewindHeld && !lunaria.fastestRewindHeld && !air.fastestRewindHeld);
    CHECK(cartagra.fastestRewindSwitch && !kanon.fastestRewindSwitch && lunaria.fastestRewindSwitch && air.fastestRewindSwitch);
    CHECK(cartagra.quickLoadAsksItself && lunaria.quickLoadAsksItself && !kanon.quickLoadAsksItself && !air.quickLoadAsksItself);
    CHECK(cartagra.questionEndsSkipMode && !lunaria.questionEndsSkipMode && kanon.questionEndsSkipMode && air.questionEndsSkipMode);
}

void split() {
    std::array<std::u16string, 16> items;
    const auto zero = [](std::u16string_view) { return 0; };
    CHECK_EQ(splitChoice(items, u"one$dtwo$dthree", zero, false), 3);
    CHECK(items[0] == u"one" && items[1] == u"two" && items[2] == u"three");
}

}  // namespace

void selectWinTests() {
    rules();
    taskRules();
    split();
}

}  // namespace luca_tests
