// The rows of the options screen: what must hold for every table, whatever the games' words are. That the tables are the
// exes' own is checked with the exes (private/tests).

#include <cstdlib>
#include <set>

#include "check.hpp"
#include "nyan/luca/options_rows.hpp"

namespace luca_tests {

using namespace nyan::luca;

void optionsRowsTests() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air, LucaGame::SummerPocketsRB,
                                LucaGame::Loopers}) {
        Options options = optionsRulesFor(game, 10, 1).defaults;
        const std::vector<OptionsTabRows>& tabs = optionsTabsFor(game);
        CHECK_EQ(tabs.size(), static_cast<size_t>(kOptionsTabs));
        std::set<const int*> settings;
        size_t rows = 0;
        for (const OptionsTabRows& tab : tabs) {
            CHECK(&tab == &optionsTabRows(game, tab.tab));
            // (guess for LOOPERS.exe: its tabs are pictures with their words in them)
            CHECK(!tab.name.empty() || game == LucaGame::Loopers || game == LucaGame::SummerPocketsRB);
            CHECK_EQ(tab.rows.empty(), tab.tab == OptionsTab::Voice);
            for (const OptionRow& row : tab.rows) {
                ++rows;
                const int highest = std::abs(row.count);
                CHECK(!row.name.empty() && row.nameLetters.size > 0 && row.step > 0);
                CHECK(row.count != 0);
                const int* value = settingOf(row, options);
                settings.insert(value);
                switch (row.maker) {
                    case OptionRow::Maker::Choices:
                    case OptionRow::Maker::ChoicesByWidth:
                        CHECK(row.languageNames ? row.choices.empty() : row.choices.size() == static_cast<size_t>(highest));
                        CHECK(*value >= 0 && *value < highest);
                        break;
                    case OptionRow::Maker::Steps:
                        CHECK_EQ(highest % row.step, 0);
                        CHECK_EQ(row.choices.size(), static_cast<size_t>(highest / row.step + 1));
                        CHECK(*value >= 0 && *value <= highest);
                        break;
                    case OptionRow::Maker::Slider:
                        CHECK(row.choices.empty() && row.choiceLetters.size == 0);
                        CHECK(highest % row.step == 0 && *value >= 0 && *value <= highest);
                        break;
                }
            }
        }
        // No setting has two rows, but for the two of the page Touch, which has one row for each way.
        CHECK_EQ(settings.size(), rows - 2);
        CHECK(voiceLetters(game).size > 0);
    }
    CHECK(throws([] { optionsTabsFor(LucaGame::Unknown); }));
    CHECK(throws([] { voiceLetters(LucaGame::Unknown); }));

    Options options;
    OptionRow row;
    options.own = {3, 4};
    row.ownIndex = 1;
    CHECK(settingOf(row, options) == &options.own[1]);
    row.ownIndex = 2;
    CHECK(throws([&] { settingOf(row, options); }));
    row.setting = &Options::skipAll;
    CHECK(settingOf(row, options) == &options.skipAll);

    const OptionsPage::TextLooks looks = textLooks({30, 28, 0.95f, -1});
    CHECK(looks[0].size == 30 && looks[1].size == 28 && looks[2].size == 30);
    CHECK(looks[0].stretch == 1.0f && looks[1].stretch == 0.95f && looks[1].down == -1 && looks[2].down == 0);
}

}  // namespace luca_tests
