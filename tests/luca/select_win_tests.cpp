// The window of the choices: where the games differ, and how the text of a SELECT is split. The numbers are the exes'
// (the addresses stand at SelectWinRules' fields).

#include <array>
#include <string>

#include "check.hpp"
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
    // Skip mode while a choice stands.
    using Skip = SelectWinRules::SkipMode;
    CHECK(kanon.skipMode == Skip::AnyKeyEnds && air.skipMode == Skip::AnyKeyEnds);
    CHECK(lunaria.skipMode == Skip::Nothing && cartagra.skipMode == Skip::ReadItems);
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
    split();
}

}  // namespace luca_tests
