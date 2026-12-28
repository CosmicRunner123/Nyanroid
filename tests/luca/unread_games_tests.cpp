// The parts made for LOOPERS and Summer Pockets REFLECTION BLUE, whose code can't be read: what holds the guesses together.

#include <algorithm>
#include <set>
#include <string>

#include "check.hpp"
#include <cmath>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/options_rows.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/extra_look.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/chapter_select.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/music.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/mayohiga.hpp"
#include "nyan/luca/tasks/picture_question.hpp"
#include "nyan/luca/tasks/record_list.hpp"
#include "nyan/luca/tasks/summer_awards.hpp"
#include "nyan/luca/tasks/summer_date.hpp"
#include "nyan/luca/tasks/summer_effects.hpp"
#include "nyan/luca/tasks/unread_tasks.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

void unreadGamesTests() {
    // The days of the map: every place once, in order, and none of the numbers that lead to games of their own or once more.
    for (int day = 0; day < PlaceChoice::kDays; ++day) {
        const auto places = PlaceChoice::placesOf(day);
        CHECK(!places.empty() && places.size() < 12);
        for (size_t i = 0; i < places.size(); ++i) {
            CHECK(places[i] >= 0 && places[i] != 31 && places[i] != 33 && places[i] != 99);
            CHECK(i == 0 || places[i - 1] < places[i]);
        }
    }
    CHECK(PlaceChoice::placesOf(-1).empty());
    CHECK(PlaceChoice::placesOf(PlaceChoice::kDays).empty());

    // A choice gives the number of its piece, so the numbers in between are empty pieces, which make no item.
    const int8_t some[] = {0, 2, 3};
    CHECK(PlaceChoice::pieces(some, {u"a", u"b", u"c"}) == u"a$d$db$dc");
    const int8_t later[] = {2};
    CHECK(PlaceChoice::pieces(later, {u"x"}) == u"$d$dx");
    CHECK(PlaceChoice::pieces({}, {}).empty());

    // A script that waits for a task's answer gets one.
    CHECK(UnreadTask::answerOf("task::DagashiSelect") && UnreadTask::answerOf("task::DagashiSelect")->value >= 300);
    CHECK(!UnreadTask::answerOf("task::MayoigaLight"));

    // The tale over the meadow: courses bend at the begin or the end; every group of lines follows the one before.
    const Mayohiga::Key keys[] = {{1000, 100, 0}, {3000, 200, 1}, {5000, 0, 2}};
    CHECK_EQ(Mayohiga::along(0, keys, 500), 50.0f);
    CHECK_EQ(Mayohiga::along(0, keys, 2000), 125.0f);
    CHECK_EQ(Mayohiga::along(0, keys, 4000), 50.0f);
    CHECK_EQ(Mayohiga::along(0, keys, 9000), 0.0f);
    int next = Mayohiga::linesOf(0).first;
    for (int part = 0; part < 7; ++part) {
        CHECK_EQ(Mayohiga::linesOf(part).first, next);
        next += Mayohiga::linesOf(part).count * 3;
    }
    CHECK_EQ(Mayohiga::linesOf(-1).count, 0);
    CHECK_EQ(Mayohiga::linesOf(7).count, 0);
    // fitted: PC screenshot: the ball 12.62 s after the start, two of its colours about half each.
    const Mayohiga::Ball ball = Mayohiga::ballAt(12620);
    CHECK(std::abs(ball.x + 150 - 1854.25f) < 0.5f && std::abs(ball.y + 150 - 504.1f) < 0.5f && std::abs(ball.scale - 0.8075f) < 0.002f);
    CHECK(ball.colours[0] == 0 && std::abs(ball.colours[1] - 121) < 3 && std::abs(ball.colours[2] - 134) < 3 && ball.colours[3] == 0);
    for (int i = 0; i < Mayohiga::kSpecks; ++i)
        for (double ms = 0; ms < 40000; ms += 777) CHECK(Mayohiga::speckAt(i, ms).scale >= 0.0f && Mayohiga::speckAt(i, ms).scale <= 0.5f);

    // A date's letters: the month, the digits one behind the other, the ending of that day.
    const auto date = [](const char* text) { return SummerDate::lettersOf(text, SummerDate::Kind::White); };
    CHECK_EQ(date("0726").size(), size_t{8});
    CHECK_EQ(date("0801").size(), size_t{9});
    CHECK_EQ(date("0811").size(), size_t{10});
    CHECK(date("0811").back().picture != date("0821").back().picture && date("0811").back().picture == date("0820").back().picture);
    CHECK(date("0823")[6].digit == 2 && date("0823")[7].digit == 3 && date("0823")[6].x < date("0823")[7].x);
    for (const char* wrong : {"", "08", "0900", "0800", "0832", "ab01"}) CHECK(date(wrong).empty());
    for (int day = 25; day <= 31; ++day) CHECK(!date(("07" + std::to_string(day)).c_str()).empty());
    for (int day = 10; day <= 31; ++day) CHECK(!date(("08" + std::to_string(day)).c_str()).empty());
    CHECK_EQ(SummerDate::lettersOf("0808", SummerDate::Kind::Black).size(), size_t{2});

    // Names in the exe's order: two and two, with the English of the second at the end.
    {
        const char raw[] = "E0\0\0J0\0J1\0\0\0C0\0C1\0E1\0E2\0J2\0J3\0C2\0C3\0E3";
        const auto texts = SummerNames::textsIn({reinterpret_cast<const uint8_t*>(raw), sizeof raw});
        CHECK_EQ(texts.size(), size_t{12});
        const auto names = SummerNames::inPairs(texts, 0, 3);
        CHECK_EQ(names.size(), size_t{3});
        CHECK(names[0] == (SummerNames::Texts{u"J0", u"E0", u"C0"}) && names[1] == (SummerNames::Texts{u"J1", u"E1", u"C1"}) && names[2][1] == u"E2");
        CHECK(SummerNames::filled(u"a %s b", u"x") == u"a x b" && SummerNames::filled(u"none", u"x") == u"none");
        // What the script gives a title: a number, or texts of its own.
        const uint8_t number[] = {0, 0, 7, 0, 20, 0};
        const TitleWon::Asked first = TitleWon::askedBy(number);
        CHECK(first.texts[0].empty() && first.number == 7 && first.kind == 20);
        const uint8_t text[] = {2, 0, 'a', 0, 'b', 0, 0, 0, 0, 0, 0xfe, 0xff, 1, 0, 'c', 0, 0, 0, 0, 0};
        const TitleWon::Asked second = TitleWon::askedBy(text);
        CHECK(second.texts[0] == u"ab" && second.kind == -2 && second.texts[1] == u"c" && second.texts[2].empty());
        CHECK(TitleWon::askedBy({}).number == 0);
    }

    // A flash: up, down and up again, the last time slowly away.
    CHECK(SceneFlash::strengthAt(50, 100, 1, 1500) == 0.5 && SceneFlash::strengthAt(100, 100, 1, 1500) == 1.0);
    CHECK(SceneFlash::strengthAt(200, 100, 2, 1500) == 0.0 && SceneFlash::strengthAt(300, 100, 2, 1500) == 1.0);
    CHECK(SceneFlash::strengthAt(1050, 100, 2, 1500) < 0.5 && SceneFlash::strengthAt(1050, 100, 2, 1500) > 0.0);
    CHECK(SceneFlash::strengthAt(1800, 100, 2, 1500) < 0.0);

    // One butterfly is in the middle; those of a group keep apart and on the screen, and all begin where they are put.
    CHECK(Butterflies::spread(0, 1).x == 0.0f && Butterflies::swayAt(3, 0.0).x == 0.0f && Butterflies::swayAt(3, 0.0).y == 0.0f);
    for (int i = 0; i < 10; ++i) {
        const Butterflies::Place a = Butterflies::spread(i, 10);
        CHECK(std::abs(a.x) < 640.0f && std::abs(a.y) < 340.0f);
        for (int j = 0; j < i; ++j) CHECK(std::hypot(a.x - Butterflies::spread(j, 10).x, a.y - Butterflies::spread(j, 10).y) > 100.0f);
    }

    // A view goes past: the next round begins before the last one is at its end.
    {
        const auto first = PanLoop::roundsAt(1000.0, 10000.0, 2000.0);
        CHECK(!first[0].seen && first[1].alpha == 1.0 && std::abs(first[1].way - 0.1) < 1e-9);
        const auto both = PanLoop::roundsAt(9000.0, 10000.0, 2000.0);
        CHECK(both[0].seen && std::abs(both[0].way - 0.9) < 1e-9 && std::abs(both[1].way - 0.1) < 1e-9 && std::abs(both[1].alpha - 0.5) < 1e-9);
        CHECK(!PanLoop::roundsAt(10001.0, 10000.0, 2000.0)[0].seen);
    }
    CHECK(PageCaption::linesOf(u"one$dtwo") == (std::vector<std::u16string>{u"one", u"two"}) && PageCaption::linesOf(u"").empty());

    CHECK(RecordList::percent(250, 251) == 99 && RecordList::percent(251, 251) == 100 && RecordList::percent(0, 0) == 0);

    // The questions' answers stand side by side on the screen, and each has a value of its own.
    for (const PictureQuestion::Rules& rules : {PictureQuestion::prologue(), PictureQuestion::umi()}) {
        CHECK(!rules.answers[0].empty());
        for (const auto& row : rules.answers)
            for (size_t i = 0; i < row.size(); ++i) {
                CHECK(row[i].x >= 0 && row[i].x + row[i].width <= 1920);
                if (i > 0) CHECK(row[i].x >= row[i - 1].x + row[i - 1].width && row[i].value != row[i - 1].value);
            }
    }

    // The system menu of both: the lit look of an icon is the row above (LOOPERS) or below (Summer Pockets), never outside the picture.
    for (const auto game : {LucaGame::Loopers, LucaGame::SummerPocketsRB}) {
        const SystemMenuRules menu = systemMenuRulesFor(game);
        const int over = menu.overBelow != 0 ? menu.overBelow : menu.cellHeight;
        CHECK_EQ(over, menu.pressedBelow);
        for (size_t row = 0; row < 2; ++row) {
            CHECK(menu.cellY[row] + over >= 0 && menu.cellY[row] + over < 4 * menu.cellHeight);
            CHECK_EQ(menu.rowWidth[row], menu.cellWidth + (row == 0 ? 4 : 3) * menu.stepX);
        }
        CHECK_EQ(menu.toPageOver.y - menu.toPage.y, over);
    }

    // The credits begin below the screen and go up evenly.
    CHECK_EQ(RollingCredits::top(0, 80, 1080), 1080.0f);
    CHECK_EQ(RollingCredits::top(1000, 80, 1080), 1000.0f);
    CHECK_EQ(RollingCredits::top(20000, 80, 1080), -520.0f);

    // Only these two have anything of a panel; both have pictures for every kind of row they use.
    const MusicRules loopers = musicRulesFor(LucaGame::Loopers), summer = musicRulesFor(LucaGame::SummerPocketsRB);
    CHECK(loopers.rows == MusicRules::Rows::Bars && loopers.cells != musicRulesFor(LucaGame::Lunaria).cells);
    CHECK(summer.rows == MusicRules::Rows::Panel && summer.rowCount * summer.stepY + summer.listY < 1080);
    CHECK_EQ(musicRulesFor(LucaGame::Lunaria).rowCount, 6);
    CHECK(extraRulesFor(LucaGame::Loopers).seenLook == ExtraRules::SeenLook::LanguageCaption);

    const ChapterSelectRules chapters = chapterSelectRulesFor(LucaGame::Loopers);
    CHECK(chapters.firstAlwaysOpen && chapters.chapters == 17);
    CHECK(!chapterSelectRulesFor(LucaGame::Lunaria).firstAlwaysOpen);

    // A question without a text answers itself: every game has one before it ends, in each of its languages.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air, LucaGame::Loopers, LucaGame::SummerPocketsRB}) {
        for (const uint64_t text : exitRulesFor(game).question) CHECK(text != 0);
    }
    // The speaker's name stands beside the text in CARTAGRA.exe alone.
    CHECK(messageWinRulesFor(LucaGame::Cartagra).nameStandsBeside && !messageWinRulesFor(LucaGame::SummerPocketsRB).nameStandsBeside);
    // What is chosen in the options stands on a plate.
    CHECK(optionsPageRulesFor(LucaGame::SummerPocketsRB).drawnChoiceBox && optionsPageRulesFor(LucaGame::Loopers).drawnChoiceBox);
    // Event pictures: CARTAGRA.exe's x counts from the middle of the screen, Summer Pockets' from its left edge.
    CHECK(screenRulesFor(LucaGame::Cartagra).eventPicturesMiddle && !screenRulesFor(LucaGame::SummerPocketsRB).eventPicturesMiddle);
    // LOOPERS' table of groups ends with 7: the faces are 8, and a record has room for them. Its figures count from the screen's middle.
    const ScreenRules screen = screenRulesFor(LucaGame::Loopers);
    CHECK_EQ(screen.groups, 8);
    CHECK_EQ(recordFormFor(LucaGame::Loopers).groups, screen.groups + 1);
    CHECK(screen.middleGroup < 0 && screen.anchoredMiddle);
    CHECK(screenRulesFor(LucaGame::Lunaria).middleGroup == 1 && screenRulesFor(LucaGame::Lunaria).anchoredMiddle);
    CHECK(messageWinRulesFor(LucaGame::Loopers).facesArePlaced && !messageWinRulesFor(LucaGame::Lunaria).facesArePlaced);
    // Three lines of LOOPERS' text stand in the large box of its window's pictures, 815 to 1053.
    // Summer Pockets has a picture for its choices, LOOPERS none.
    CHECK(selectWinRulesFor(LucaGame::SummerPocketsRB).look == SelectWinRules::Look::Plate && selectWinRulesFor(LucaGame::SummerPocketsRB).barPicture != 0);
    CHECK(selectWinRulesFor(LucaGame::Loopers).look == SelectWinRules::Look::Frames && selectWinRulesFor(LucaGame::Loopers).barPicture == 0);

    // How much has been seen: LOOPERS' caption stands lower than LUNARiA's, Summer Pockets has a picture of two rows for each language.
    const ExtraRules lunariaPages = extraRulesFor(LucaGame::Lunaria), loopersPages = extraRulesFor(LucaGame::Loopers);
    CHECK(lunariaPages.seenY == 0 && lunariaPages.lastDigitX == -1 && loopersPages.seenY > 0 && loopersPages.lastDigitX > 1740);
    CHECK(extraRulesFor(LucaGame::SummerPocketsRB).seenLook == ExtraRules::SeenLook::LanguageRows);
    CHECK(extraLookRulesFor(LucaGame::SummerPocketsRB).simple[2] != 0);

    const Style window = styleFor(LucaGame::Loopers);
    for (size_t l = 0; l < 3; ++l) {
        CHECK(window.windowY[l] >= 815);
        CHECK(window.windowY[l] + 3 * window.textSize[l] + 2 * window.lineSpacing[l] <= 1053);
    }

    // Summer Pockets' message window is LUNARiA's, number by number, and so are its characters' places, for which the fonts are read
    // one pixel within their cells.
    const Style summerWindow = styleFor(LucaGame::SummerPocketsRB), lunariaWindow = styleFor(LucaGame::Lunaria);
    CHECK(summerWindow.windowX == lunariaWindow.windowX && summerWindow.windowY == lunariaWindow.windowY);
    CHECK(summerWindow.lineSpacing == lunariaWindow.lineSpacing && summerWindow.nameFromBottom == lunariaWindow.nameFromBottom);
    CHECK(summerWindow.windowTop == lunariaWindow.windowTop);
    CHECK(textDrawRulesFor(LucaGame::SummerPocketsRB).innerCell && !textDrawRulesFor(LucaGame::Lunaria).innerCell);

    // The rows of hints: black on light plates in Summer Pockets, and what can't be used keeps its colours and is fainter.
    const GuideStyle hints = guideStyleFor(LucaGame::SummerPocketsRB);
    CHECK_EQ(hints.text, 0xff000000u);
    for (size_t i = 0; i < 2; ++i) {
        CHECK_EQ(hints.greyBox[i] & 0xffffff, hints.box[i] & 0xffffff);
        CHECK_EQ(hints.greyBox[i] >> 24, 0x50u);
    }
    CHECK_EQ(hints.greyText[0], 0x50000000u);

    // Its options have a row for the speed of skipping, on the first page and nowhere else.
    for (const OptionsTabRows& tab : optionsTabsFor(LucaGame::SummerPocketsRB)) {
        const auto speed = [](const OptionRow& row) { return row.setting == &Options::skipSpeed; };
        CHECK_EQ(std::count_if(tab.rows.begin(), tab.rows.end(), speed), tab.tab == OptionsTab::Basic ? 1 : 0);
    }
}

}  // namespace luca_tests
