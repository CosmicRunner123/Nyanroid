// Luca System's tests on made-up data, one function per area.

#include "check.hpp"

namespace luca_tests {
void filesTests();
void frameworkTests();
void imagesTests();
void savesTests();
void scriptTests();
void soundTests();
void textTests();
void texturesTests();
void platformTests();
void thumbnailTests();
void partsTests();
void textObjectTests();
void slideScreenTests();
void optionsPageTests();
void sceneTasksTests();
void motionTests();
}  // namespace luca_tests

int main() {
    luca_tests::filesTests();
    luca_tests::frameworkTests();
    luca_tests::imagesTests();
    luca_tests::savesTests();
    luca_tests::scriptTests();
    luca_tests::soundTests();
    luca_tests::textTests();
    luca_tests::texturesTests();
    luca_tests::platformTests();
    luca_tests::thumbnailTests();
    luca_tests::partsTests();
    luca_tests::textObjectTests();
    luca_tests::slideScreenTests();
    luca_tests::optionsPageTests();
    luca_tests::sceneTasksTests();
    luca_tests::motionTests();
    if (luca_tests::failures) {
        std::printf("%d check(s) failed\n", luca_tests::failures);
        return 1;
    }
    std::printf("all Luca System tests passed\n");
    return 0;
}
