// Luca System's tests on made-up data, one function per area.

#include "check.hpp"

namespace luca_tests {
void filesTests();
void frameworkTests();
void imagesTests();
void savesTests();
void savesEarlyTests();
void pagesEarlyTests();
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
void manualTests();
void optionsRowsTests();
void unreadGamesTests();
void shortcutMenuTests();
void titleSpecksTests();
void titleTextTests();
void voiceAdjustTests();
void snowKanonTests();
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

int main() {
    luca_tests::filesTests();
    luca_tests::frameworkTests();
    luca_tests::imagesTests();
    luca_tests::savesTests();
    luca_tests::savesEarlyTests();
    luca_tests::pagesEarlyTests();
    luca_tests::scriptTests();
    luca_tests::scriptEarlyTests();
    luca_tests::soundTests();
    luca_tests::textTests();
    luca_tests::earlyTextTests();
    luca_tests::earlyWindowTests();
    luca_tests::texturesTests();
    luca_tests::platformTests();
    luca_tests::thumbnailTests();
    luca_tests::partsTests();
    luca_tests::textObjectTests();
    luca_tests::slideScreenTests();
    luca_tests::optionsPageTests();
    luca_tests::sceneTasksTests();
    luca_tests::motionTests();
    luca_tests::imageTests();
    luca_tests::imageUpdateTests();
    luca_tests::imageDrawTests();
    luca_tests::layerTests();
    luca_tests::itemSelectTests();
    luca_tests::itemsLayoutTests();
    luca_tests::itemSelectDrawTests();
    luca_tests::contextTests();
    luca_tests::evScrollTests();
    luca_tests::manualTests();
    luca_tests::optionsRowsTests();
    luca_tests::selectWinTests();
    luca_tests::messageLookTests();
    luca_tests::gameStoryTests();
    luca_tests::gameTaskTests();
    luca_tests::gameScriptTests();
    luca_tests::gameChoiceTests();
    luca_tests::gamePagesTests();
    luca_tests::gamePlayTests();
    luca_tests::gameCustomTests();
    luca_tests::unreadGamesTests();
    luca_tests::shortcutMenuTests();
    luca_tests::titleSpecksTests();
    luca_tests::titleTextTests();
    luca_tests::voiceAdjustTests();
    luca_tests::snowKanonTests();
    luca_tests::siglusTests();
    luca_tests::earlyScreenTests();
    if (luca_tests::failures) {
        std::printf("%d check(s) failed\n", luca_tests::failures);
        return 1;
    }
    std::printf("all Luca System tests passed\n");
    return 0;
}
