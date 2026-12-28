// The window of the choices: where the games differ, and how the text of a SELECT is split. The numbers are the exes'
// (the addresses stand at SelectWinRules' fields).

#include <array>
#include <string>

#include "check.hpp"
#include "nyan/luca/tasks/custom_select.hpp"
#include "nyan/luca/tasks/early_select.hpp"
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

// LITBUS_WIN32.exe's window. All of it was run beside the exe's functions with made-up numbers.
void early() {
    using namespace early_select;
    const auto value = [](std::u16string_view condition) { return condition == u"yes" ? 1 : 0; };
    const Pieces items = split(u"one$d[no,]two$d[yes,]three$d[,yes]four$d[]$dfive$d", value);
    CHECK_EQ(items.all, 5);
    CHECK_EQ(items.shown.size(), size_t{3});  // "[]" has no comma: all the rest is its condition
    CHECK(items.conditions);
    CHECK(items.shown[0].text == u"one" && items.shown[0].place == 0 && items.shown[0].usable);
    CHECK(items.shown[1].text == u"three" && items.shown[1].place == 2);
    CHECK(items.shown[2].text == u"four" && !items.shown[2].usable);
    CHECK(split(u"a$$db", value).shown.size() == 1);  // a "$" right before "$d" hides it

    StairsFor f;
    f.rows = 3, f.pieces = 3, f.widest = 400, f.textWidth = 400;
    const Stairs s = stairs(f);
    CHECK_EQ(s.width, 648);
    CHECK_EQ(s.x, 313);
    CHECK_EQ(s.y, 250);
    f.atBottom = true;
    CHECK_EQ(stairs(f).y, 444);
    f.rows = f.pieces = 4, f.widest = 160;
    CHECK_EQ(stairs(f).width, 324);  // short texts and more than three
    f.overGame = true;
    CHECK_EQ(stairs(f).width, 308);
    // They come one after the other, each from two rows above, and go to the chosen one.
    CHECK(row(s, 2, {}).x == 353 && row(s, 2, {}).y == 410 && row(s, 2, {}).alpha == 255);
    const Row comes = row(s, 2, {.rising = true, .risen = 12.0f});
    CHECK(comes.x == 333 && comes.y == 330 && comes.alpha == 127);
    CHECK_EQ(row(s, 0, {.rising = true}).alpha, 255);
    const Row goes = row(s, 2, {.cursor = 0, .left = 10});
    CHECK(goes.x == 333 && goes.y == 330 && goes.alpha == 127);
    CHECK_EQ(row(s, 0, {.cursor = 0, .left = 10}).alpha, 255);

    // One column goes round; with eleven rows the keys know two of six and five.
    CHECK_EQ(moved(0, 3, 1, 3, 0, -1), 2);
    CHECK_EQ(moved(2, 3, 1, 3, 0, 1), 0);
    CHECK_EQ(moved(6, 11, 2, 6, 0, -1), 10);
    CHECK_EQ(moved(10, 11, 2, 6, 0, 1), 6);
    CHECK_EQ(moved(5, 11, 2, 6, 1, 0), 10);
    CHECK_EQ(moved(8, 11, 2, 6, 1, 0), 2);
    CHECK_EQ(moved(0, 11, 2, 6, -1, 0), 6);

    const std::vector<Lamp> all = lamps(65);
    CHECK_EQ(all.size(), size_t{130});
    CHECK(all[64].column % 2 == 1 && all[65].column % 2 == 0);
    CHECK(all[17].x == 255 && all[17].y == 0 && all[17].column == 3);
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
    early();
    split();
}

}  // namespace luca_tests
