// The parts made for LOOPERS and Summer Pockets REFLECTION BLUE, whose code can't be read: what holds the guesses together.

#include <algorithm>
#include <set>
#include <string>

#include "check.hpp"
#include "luca/custom_moves_lunaria_parts.hpp"
#include <cmath>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/options_page.hpp"
#include "nyan/luca/picture_effects.hpp"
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
#include "nyan/luca/tasks/summer_date.hpp"
#include "nyan/luca/rumble.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/manual.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/text_tags.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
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
    // Both take the buttons that turn the options' pages from their own sheets: cells side by side that don't overlap, the pressed ones below.
    for (const LucaGame game : {LucaGame::Loopers, LucaGame::SummerPocketsRB}) {
        const OptionsMenuRules rules = optionsMenuRulesFor(game);
        CHECK_EQ(rules.turnCut[0].x + rules.turnCut[0].w <= rules.turnCut[1].x, true);
        CHECK(rules.turnCut[0].y + rules.turnCut[0].h <= rules.turnCutOver[0].y);
        CHECK_EQ(rules.turnCutOver[1].x, rules.turnCut[1].x);
        // The arrows of the two manuals are pictures of their own archives, not of the exes they are modelled on.
        CHECK(manualRulesFor(game).arrows != manualRulesFor(LucaGame::Lunaria).arrows);
        CHECK(manualRulesFor(game).arrows != 0);
    }
    // Summer Pockets has some of CARTAGRA's ways and some of the others': what the lengths of its functions say.
    const MessageWinRules messages = messageWinRulesFor(LucaGame::SummerPocketsRB);
    CHECK(!messages.savingNeedsRest && !messages.jumpHasOwnText && messages.messageEndsRunModes);
    CHECK(messageWinRulesFor(LucaGame::Cartagra).savingNeedsRest && messageWinRulesFor(LucaGame::Cartagra).jumpHasOwnText);
    CHECK(!screenRulesFor(LucaGame::SummerPocketsRB).oldMovesBySecondVariable);
    CHECK(guideRulesFor(LucaGame::SummerPocketsRB).padWidthCounts && !guideRulesFor(LucaGame::Loopers).padWidthCounts);
    CHECK(!effectRulesFor(LucaGame::SummerPocketsRB).framesAreSine && effectRulesFor(LucaGame::SummerPocketsRB).softEdgesFromSource);
    CHECK(!scriptRulesFor(LucaGame::Loopers).jumpEndsWaits && scriptRulesFor(LucaGame::Lunaria).jumpEndsWaits);
    CHECK(!selectWinRulesFor(LucaGame::Loopers).placedForMouse && selectWinRulesFor(LucaGame::SummerPocketsRB).placedForMouse);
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
    const Mayohiga::Key keys[] = {{0, 1000, 100, 0}, {1000, 3000, 200, 1}, {3000, 5000, 0, 2}};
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
    // PC screenshot: the ball 12.62 s after the start, two of its colours about half each.
    const Mayohiga::Ball ball = Mayohiga::ballAt(12620);
    CHECK(std::abs(ball.x + 150 - 1854.25f) < 0.5f && std::abs(ball.y + 150 - 504.1f) < 0.5f && std::abs(ball.scale - 0.8075f) < 0.002f);
    CHECK(ball.colours[0] == 0 && std::abs(ball.colours[1] - 121) < 3 && std::abs(ball.colours[2] - 134) < 3 && ball.colours[3] == 0);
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

    // The ring of KOUSAI_TOSHI.exe's menu: its icons stand clockwise from the top, and keys, stick and pointer agree about that.
    {
        const uint64_t up = bit(Key::Up), down = bit(Key::Down), left = bit(Key::Left), right = bit(Key::Right);
        CHECK_EQ(ring::byKeys(8, up, up), 0);
        CHECK_EQ(ring::byKeys(8, right, right), 2);
        CHECK_EQ(ring::byKeys(8, down, down), 4);
        CHECK_EQ(ring::byKeys(8, left, left), 6);
        CHECK_EQ(ring::byKeys(0, right, right), 1);
        CHECK_EQ(ring::byKeys(6, up, up), 7);
        CHECK_EQ(ring::byKeys(3, 0, up | left), 7);
        CHECK_EQ(ring::byKeys(3, 0, down | left), 5);
        CHECK_EQ(ring::byKeys(-1, 0, 0), 0);
        CHECK_EQ(ring::byKeys(5, 0, 0), 5);
        CHECK_EQ(ring::byStick(5, 0.3f, 0.3f), 5);
        const float slant = 0.7071f;
        const Point around[ring::kIcons] = {{0, -1}, {slant, -slant}, {1, 0}, {slant, slant}, {0, 1}, {-slant, slant}, {-1, 0}, {-slant, -slant}};
        for (int i = 0; i < ring::kIcons; ++i) {
            const Point at = around[i];
            CHECK_EQ(ring::byStick(8, at.x, at.y), i);
            for (int other = 0; other < ring::kIcons; ++other)
                CHECK_EQ(ring::touches(other, {960.0f + 330.0f * at.x, 540.0f + 330.0f * at.y}), other == i);
            CHECK(!ring::touches(i, {960.0f, 540.0f}));
        }
    }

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
        for (int i = 0; i < languageCount(game); ++i) CHECK(exitRulesFor(game).question[static_cast<size_t>(i)] != 0);
    }
    // The speaker's name stands beside the text in CARTAGRA.exe alone.
    CHECK(messageWinRulesFor(LucaGame::Cartagra).nameStandsBeside && !messageWinRulesFor(LucaGame::SummerPocketsRB).nameStandsBeside);
    // Rules that stand on the lengths of the unreadable functions (the comment at each names them).
    {
        const EvScrollRules summer = evScrollRulesFor(LucaGame::SummerPocketsRB), loopers = evScrollRulesFor(LucaGame::Loopers);
        CHECK(!summer.startFromFile && !summer.hidingKeepsCamera && summer.pictureMayRefuse && !loopers.startFromFile);
        CHECK(evScrollRulesFor(LucaGame::Kanon).startFromFile);
        CHECK(optionsPageRulesFor(LucaGame::SummerPocketsRB).opensWithoutRows && !optionsPageRulesFor(LucaGame::Kanon).opensWithoutRows);
        CHECK(logVoiceRulesFor(LucaGame::SummerPocketsRB).menusAsk && !logVoiceRulesFor(LucaGame::Loopers).menusAsk);
        CHECK(!scriptRulesFor(LucaGame::SummerPocketsRB).setSpeedSkipsBehindTasks && scriptRulesFor(LucaGame::Cartagra).setSpeedSkipsBehindTasks);
        CHECK(manualRulesFor(LucaGame::SummerPocketsRB).downFromNoneIsFirst && !manualRulesFor(LucaGame::Loopers).downFromNoneIsFirst);
        CHECK(!textRulesFor(LucaGame::SummerPocketsRB).speedIsKept && textRulesFor(LucaGame::SummerPocketsRB).commaPairs);
        CHECK(!rumbleRulesFor(LucaGame::SummerPocketsRB).endless && !rumbleRulesFor(LucaGame::SummerPocketsRB).countsFrames);
    }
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
