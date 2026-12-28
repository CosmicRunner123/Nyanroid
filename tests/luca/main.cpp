// Luca System's tests on made-up data, one function per area. Without arguments all of them run; names (files, gameStory ...)
// run those areas only, "parts" all that need no whole engine, and names of games (Kanon, Air ...) play the made-up game as
// those only. CMakeLists.txt makes parts of all this that run side by side.

#include "check.hpp"
#include "made_game.hpp"

#include <algorithm>
#include <chrono>
#include <string_view>

namespace luca_tests {
void filesTests();
void frameworkTests();
void imagesTests();
void savesTests();
void savesEarlyTests();
void pagesEarlyTests();
void extraEarlyTests();
void scriptTests();
void scriptEarlyTests();
void soundTests();
void textTests();
void earlyTextTests();
void earlyWindowTests();
void texturesTests();
void platformTests();
void thumbnailTests();
void partsTests();
void textObjectTests();
void slideScreenTests();
void optionsPageTests();
void sceneTasksTests();
void motionTests();
void imageTests();
void imageUpdateTests();
void imageDrawTests();
void layerTests();
void itemSelectTests();
void itemsLayoutTests();
void itemSelectDrawTests();
void contextTests();
void evScrollTests();
void ownPicturesTests();
void manualTests();
void optionsRowsTests();
void unreadGamesTests();
void shortcutMenuTests();
void titleSpecksTests();
void titleTextTests();
void voiceAdjustTests();
void snowKanonTests();
void litbusEffectsTests();
void litbusBattleTests();
void litbusMatchTests();
void litbusMazeTests();
void litbusGunsTests();
void litbusPracticeTests();
void siglusTests();
void selectWinTests();
void gameStoryTests();
void gameTaskTests();
void gameScriptTests();
void gameChoiceTests();
void gamePagesTests();
void gamePlayTests();
void gameCustomTests();
void messageLookTests();
void earlyScreenTests();
}  // namespace luca_tests

namespace {
struct Area {
    std::string_view name;
    void (*run)();
};
constexpr Area kAreas[] = {
    {"files", luca_tests::filesTests},
    {"framework", luca_tests::frameworkTests},
    {"images", luca_tests::imagesTests},
    {"saves", luca_tests::savesTests},
    {"savesEarly", luca_tests::savesEarlyTests},
    {"pagesEarly", luca_tests::pagesEarlyTests},
    {"script", luca_tests::scriptTests},
    {"scriptEarly", luca_tests::scriptEarlyTests},
    {"sound", luca_tests::soundTests},
    {"text", luca_tests::textTests},
    {"earlyText", luca_tests::earlyTextTests},
    {"earlyWindow", luca_tests::earlyWindowTests},
    {"textures", luca_tests::texturesTests},
    {"platform", luca_tests::platformTests},
    {"thumbnail", luca_tests::thumbnailTests},
    {"parts", luca_tests::partsTests},
    {"textObject", luca_tests::textObjectTests},
    {"slideScreen", luca_tests::slideScreenTests},
    {"optionsPage", luca_tests::optionsPageTests},
    {"sceneTasks", luca_tests::sceneTasksTests},
    {"motion", luca_tests::motionTests},
    {"image", luca_tests::imageTests},
    {"imageUpdate", luca_tests::imageUpdateTests},
    {"imageDraw", luca_tests::imageDrawTests},
    {"layer", luca_tests::layerTests},
    {"itemSelect", luca_tests::itemSelectTests},
    {"itemsLayout", luca_tests::itemsLayoutTests},
    {"itemSelectDraw", luca_tests::itemSelectDrawTests},
    {"context", luca_tests::contextTests},
    {"evScroll", luca_tests::evScrollTests},
    {"manual", luca_tests::manualTests},
    {"optionsRows", luca_tests::optionsRowsTests},
    {"selectWin", luca_tests::selectWinTests},
    {"messageLook", luca_tests::messageLookTests},
    {"gameStory", luca_tests::gameStoryTests},
    {"gameTask", luca_tests::gameTaskTests},
    {"gameScript", luca_tests::gameScriptTests},
    {"gameChoice", luca_tests::gameChoiceTests},
    {"gamePages", luca_tests::gamePagesTests},
    {"gamePlay", luca_tests::gamePlayTests},
    {"gameCustom", luca_tests::gameCustomTests},
    {"unreadGames", luca_tests::unreadGamesTests},
    {"shortcutMenu", luca_tests::shortcutMenuTests},
    {"titleSpecks", luca_tests::titleSpecksTests},
    {"titleText", luca_tests::titleTextTests},
    {"voiceAdjust", luca_tests::voiceAdjustTests},
    {"snowKanon", luca_tests::snowKanonTests},
    {"litbusEffects", luca_tests::litbusEffectsTests},
    {"litbusBattle", luca_tests::litbusBattleTests},
    {"litbusMatch", luca_tests::litbusMatchTests},
    {"litbusMaze", luca_tests::litbusMazeTests},
    {"litbusGuns", luca_tests::litbusGunsTests},
    {"litbusPractice", luca_tests::litbusPracticeTests},
    {"siglus", luca_tests::siglusTests},
    {"extraEarly", luca_tests::extraEarlyTests},
    {"ownPictures", luca_tests::ownPicturesTests},
    {"earlyScreen", luca_tests::earlyScreenTests},
};
constexpr std::pair<std::string_view, nyan::luca::LucaGame> kGames[] = {
    {"Kanon", nyan::luca::LucaGame::Kanon}, {"Cartagra", nyan::luca::LucaGame::Cartagra}, {"Lunaria", nyan::luca::LucaGame::Lunaria},
    {"LittleBusters", nyan::luca::LucaGame::LittleBusters},
    {"Air", nyan::luca::LucaGame::Air}, {"Loopers", nyan::luca::LucaGame::Loopers}, {"SummerPocketsRB", nyan::luca::LucaGame::SummerPocketsRB}};
}  // namespace

int main(int count, char** arguments) {
    std::vector<std::string_view> areas;
    std::vector<nyan::luca::LucaGame> games;
    for (int i = 1; i < count; ++i) {
        const std::string_view name = arguments[i];
        const auto game = std::find_if(std::begin(kGames), std::end(kGames), [&](const auto& g) { return g.first == name; });
        const bool area = name == "parts" || std::any_of(std::begin(kAreas), std::end(kAreas), [&](const Area& a) { return a.name == name; });
        if (game != std::end(kGames)) games.push_back(game->second);
        else if (area) areas.push_back(name);
        else return std::printf("no such tests: %s\n", arguments[i]), 2;
    }
    if (!games.empty()) luca_tests::madeGames = games;
    const auto wanted = [&](std::string_view name) { return areas.empty() || std::find(areas.begin(), areas.end(), name) != areas.end(); };
    for (const Area& area : kAreas) {
        if (!wanted(area.name) && !(area.name.substr(0, 4) != "game" && wanted("parts"))) continue;
        const auto began = std::chrono::steady_clock::now();
        area.run();
        const std::chrono::duration<double> took = std::chrono::steady_clock::now() - began;
        std::printf("%-16.*s %6.2f s\n", static_cast<int>(area.name.size()), area.name.data(), took.count());
    }
    if (luca_tests::failures) {
        std::printf("%d check(s) failed\n", luca_tests::failures);
        return 1;
    }
    std::printf("all Luca System tests passed\n");
    return 0;
}
