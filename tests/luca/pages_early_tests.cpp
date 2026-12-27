#include <array>

#include "check.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/boot_logo.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/thumbnail.hpp"

// The small pages as LITBUS_WIN32.exe has them: their values and the cells of its boxes.

using namespace nyan;
using namespace nyan::luca;

namespace luca_tests {

namespace {

void testGlassCells() {
    const std::array<uint32_t, 4> corners = {1, 2, 3, 4};
    const Parts::Pieces p = Parts::glassPieces(100, 50, 112, 92, 5, corners, 10.0f, 20.0f);
    CHECK(p[0].x == 94.0f && p[0].y == 54.0f && p[0].w == 24.0f && p[0].h == 24.0f);
    CHECK(p[0].u == 320.0f && p[0].v == 0.0f);
    CHECK(p[4].x == 118.0f && p[4].y == 78.0f && p[4].w == 100.0f && p[4].h == 80.0f);
    CHECK(p[4].u == 344.0f && p[4].v == 24.0f && p[4].sw == 16.0f && p[4].sh == 16.0f);
    CHECK(p[8].x == 218.0f && p[8].y == 158.0f && p[8].u == 360.0f && p[8].v == 40.0f);
    // A corner has one colour, a side runs along itself, the middle has all four.
    CHECK((p[0].color == std::array<uint32_t, 4>{1, 1, 1, 1}));
    CHECK((p[1].color == std::array<uint32_t, 4>{1, 2, 1, 2}));
    CHECK((p[3].color == std::array<uint32_t, 4>{1, 1, 3, 3}));
    CHECK((p[4].color == corners));
    CHECK((p[5].color == std::array<uint32_t, 4>{2, 2, 4, 4}));
    CHECK((p[7].color == std::array<uint32_t, 4>{3, 4, 3, 4}));
    CHECK((p[8].color == std::array<uint32_t, 4>{4, 4, 4, 4}));
    // Lower than its corners: the middle has one pixel.
    CHECK(Parts::glassPieces(0, 0, 40, 5, 1, corners, 0.0f, 0.0f)[4].h == 1.0f);
}

void testValues() {
    const DialogRules dialog = dialogRulesFor(LucaGame::LittleBusters);
    CHECK(dialog.look == DialogRules::Look::Glass && !dialog.hasButtonKind && dialog.firstBySnap && !dialog.fadesAsPicture);
    CHECK(dialog.buttonWidth == 220 && dialog.buttonStep == 240 && dialog.gap == 16);
    CHECK(!dialogRulesFor(LucaGame::Kanon).gapAlways && dialogRulesFor(LucaGame::Kanon).fadesAsPicture);

    // The words come last, on black; in the others with the first picture.
    const BootLogoRules logos = bootLogoRulesFor(LucaGame::LittleBusters);
    CHECK(logos.logos.size() == 4 && logos.logos.back().says && logos.logos.back().toBlack && logos.logos.back().holdUnits == 600);
    for (const BootLogoRules::Logo& logo : bootLogoRulesFor(LucaGame::Kanon).logos) CHECK(!logo.says && !logo.toBlack);

    CHECK(!backToTitleRulesFor(LucaGame::LittleBusters).savesSystemData && backToTitleRulesFor(LucaGame::Air).savesSystemData);
    CHECK(!clearSaveRulesFor(LucaGame::LittleBusters).endsScenario && clearSaveRulesFor(LucaGame::Kanon).endsScenario);
    CHECK(!exitRulesFor(LucaGame::LittleBusters).fades && exitRulesFor(LucaGame::Lunaria).fades && exitRulesFor(LucaGame::Kanon).sound == 0);
    // 200 places, five by four, and the pictures' size.
    const SaveLoadRules page = saveLoadRulesFor(LucaGame::LittleBusters);
    CHECK(page.perPage() == 20 && page.pages() == 10 && page.quick() == 201 && !page.staysAfterSaving);
    CHECK(page.pagesTop == 146 && saveLoadRulesFor(LucaGame::Kanon).pagesTop == 0);
    CHECK(thumbnailRulesFor(LucaGame::LittleBusters).width == 228 && thumbnailRulesFor(LucaGame::LittleBusters).height == 128);

    CHECK(saveDataManRulesFor(LucaGame::LittleBusters).tellsSystemData && !saveDataManRulesFor(LucaGame::Kanon).tellsSystemData);
}

}  // namespace

void pagesEarlyTests() {
    testGlassCells();
    testValues();
}

}  // namespace luca_tests
