#include <array>
#include <cmath>

#include "check.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/parts.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/boot_logo.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/early_system_menu.hpp"
#include "nyan/luca/tasks/early_title_lights.hpp"
#include "nyan/luca/tasks/early_title_menu.hpp"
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

    CHECK(!backToTitleRulesFor(LucaGame::LittleBusters).endsFades && backToTitleRulesFor(LucaGame::Air).savesSystemData);
    CHECK(!clearSaveRulesFor(LucaGame::LittleBusters).endsScenario && clearSaveRulesFor(LucaGame::Kanon).endsScenario);
    CHECK(!exitRulesFor(LucaGame::LittleBusters).fades && exitRulesFor(LucaGame::Lunaria).fades && exitRulesFor(LucaGame::Kanon).sound == 0);
    // A tap while a page still comes in counts for it.
    CHECK(!slideRulesFor(LucaGame::LittleBusters).usesFinger && slideRulesFor(LucaGame::Kanon).usesFinger);
    CHECK(slideRulesFor(LucaGame::LittleBusters).strip == 28);
    // 200 places, five by four, and the pictures' size.
    const SaveLoadRules page = saveLoadRulesFor(LucaGame::LittleBusters);
    CHECK(page.perPage() == 20 && page.pages() == 10 && page.quick() == 201 && !page.staysAfterSaving);
    CHECK(page.shade == 200 && saveLoadRulesFor(LucaGame::Kanon).shade == 255);
    CHECK(thumbnailRulesFor(LucaGame::LittleBusters).width == 228 && thumbnailRulesFor(LucaGame::LittleBusters).height == 128);

    CHECK(saveDataManRulesFor(LucaGame::LittleBusters).keepsOpeningFade && !saveDataManRulesFor(LucaGame::Kanon).keepsOpeningFade);
}

void testTitleButtons() {
    const std::vector<bool> usable{true, false, true, false};
    // To the left it stops at the first one, to the right at the last one, usable or not: it does not go round.
    CHECK(EarlyTitleMenu::stepLeft(2, usable) == 0 && EarlyTitleMenu::stepLeft(0, usable) == 0);
    CHECK(EarlyTitleMenu::stepRight(0, usable) == 2 && EarlyTitleMenu::stepRight(2, usable) == 3 && EarlyTitleMenu::stepRight(3, usable) == 3);
    CHECK(EarlyTitleMenu::lookFor(false, false) == EarlyTitleMenu::First && EarlyTitleMenu::lookFor(true, false) == EarlyTitleMenu::Second);
    CHECK(EarlyTitleMenu::lookFor(true, true) == EarlyTitleMenu::Third);
}

void testSystemMenuCursor() {
    CHECK(EarlySystemMenu::along(0, -1) == 5 && EarlySystemMenu::along(5, 1) == 0 && EarlySystemMenu::along(2, 1) == 3);
    CHECK(EarlySystemMenu::along(6, -1) == 8 && EarlySystemMenu::along(8, 1) == 6 && EarlySystemMenu::along(7, -1) == 6);
    CHECK(EarlySystemMenu::across(0) == 6 && EarlySystemMenu::across(2) == 7 && EarlySystemMenu::across(5) == 8);
    CHECK(EarlySystemMenu::across(6) == 1 && EarlySystemMenu::across(7) == 2 && EarlySystemMenu::across(8) == 3);
}

void testTitleLights() {
    RandomGenerator random(1);
    EarlyTitleLights lights;
    lights.begin(8, 10000.0, 500, 1000);
    lights.newPoints(random, true, 0, 0, true);
    int quarters = 0;
    for (const auto& way : lights.points) {
        // Through the middle and out on the other side.
        CHECK(way[5].x == -way[3].x && way[5].y == -way[3].y && way[5].z == -way[3].z);
        CHECK(std::fabs(way[3].x) >= 96.0f && std::fabs(way[3].y) >= 96.0f && std::fabs(way[4].x) <= 32.0f);
        quarters |= 1 << ((way[3].x > 0.0f ? 1 : 0) + (way[3].y > 0.0f ? 2 : 0));
    }
    CHECK(quarters == 15);

    EarlyTitleLights::Frame frame;
    frame.pictureWidth = frame.pictureHeight = 128;
    // All points in the middle: a curve through them stays there.
    for (auto& way : lights.points) way.fill({});
    frame.now = 10000.0;
    const EarlyTitleLights::Spot spot = lights.fly(1, frame, random);
    CHECK(spot.x == 640.0f && spot.y == 360.0f);
    CHECK(spot.width == 106 && spot.alpha == 227 && spot.leavesRing);  // (48 + 32) * 1280 / 960
    CHECK(lights.step[1] == 0);
    frame.now = 10500.0;
    lights.fly(1, frame, random);
    CHECK(lights.step[1] == 1 && lights.start[1] == 10500.0);
    // The curve's weights add up to one everywhere.
    for (auto& way : lights.points) way.fill({100.0f, 50.0f, -10.0f});
    frame.now = 10700.0;
    const EarlyTitleLights::Spot off = lights.fly(1, frame, random);
    CHECK(std::fabs(off.x - (640.0f + 1280.0f * 100.0f / 410.0f)) < 0.01f && off.leavesRing);

    // The first light's eighth point draws the second half anew.
    lights.step[0] = 7, lights.start[0] = 0.0;
    lights.fly(0, frame, random);
    CHECK(lights.step[0] == 8 && lights.points[2][15].x == 100.0f && lights.points[2][15].z == -10.0f);
    bool changed = false;
    for (int i = 16; i < 32; ++i) changed |= lights.points[2][static_cast<size_t>(i)].z != -10.0f;
    CHECK(changed);

    EarlyTitleLights::RingSpot ring;
    CHECK(!lights.grow(3, ring));
    lights.ringAt(3, 11, 12);
    int frames = 0;
    float radius = -1.0f;
    while (lights.grow(3, ring)) {
        CHECK(ring.x == 11.0f && ring.y == 12.0f && ring.radius > radius);
        radius = ring.radius;
        ++frames;
    }
    CHECK(frames == 0x27 && ring.alpha < 0xff);
}

}  // namespace

void pagesEarlyTests() {
    testTitleButtons();
    testSystemMenuCursor();
    testTitleLights();
    testGlassCells();
    testValues();
}

}  // namespace luca_tests
