// The gun fights of LITBUS_WIN32.exe, as far as they need no game: aims, places, waits, what moves how, and the words they show.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "check.hpp"
#include "nyan/luca/tasks/litbus_gun_clock.hpp"
#include "nyan/luca/tasks/litbus_gun_duel.hpp"
#include "nyan/luca/tasks/litbus_gun_range.hpp"
#include "nyan/luca/tasks/litbus_gun_small.hpp"

namespace luca_tests {
namespace {

using namespace nyan::luca;

bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

void clock() {
    // An hour reaches from half an hour before it to half an hour after it.
    const auto hourAt = [](float x, float y) { return static_cast<int>(gun_clock::aimAt(x, y).hour); };
    CHECK_EQ(hourAt(640, 200), 12);
    CHECK_EQ(hourAt(900, 320), 3);
    CHECK_EQ(hourAt(640, 450), 6);
    CHECK_EQ(hourAt(400, 320), 9);
    CHECK_EQ(hourAt(1240, 320), 0);  // too far away
    CHECK(gun_clock::aimAt(1240, 320).length > 500.0f);
    // The clock of the lesson stands 50 higher: the same hour, 50 higher (0x5f7687 beside 0x5ea4ff).
    for (const float y : {120.0f, 319.0f, 321.0f, 500.0f}) {
        const gun_clock::Aim fight = gun_clock::aimAt(700.0f, y), lesson = gun_clock::aimAt(700.0f, y - 50.0f, gun_clock::kLessonMiddleY);
        CHECK(fight.hour == lesson.hour && fight.dy == lesson.dy);
    }
    CHECK(gun_clock::aimAt(940.0f, 300.0f, gun_clock::kLessonMiddleY).hour != gun_clock::aimAt(940.0f, 300.0f).hour);

    // The rings meet on their hour, and stay there.
    const gun_clock::Rings three = gun_clock::ringsAt(3, 0), later = gun_clock::ringsAt(3, 400);
    CHECK(near(three.inner.x, 850) && near(three.inner.y, 302));
    CHECK(near(three.outer.x, 972) && near(three.outer.y, 320));
    CHECK(three.inner.x == later.inner.x && three.outer.y == later.outer.y);
    // They begin on the other side.
    CHECK(near(gun_clock::ringsAt(3, -900).inner.x, 430));

    CHECK_EQ(gun_clock::staysFor(0), 800);
    CHECK_EQ(gun_clock::staysFor(7), 400);

    RandomGenerator random(7);
    CHECK_EQ(gun_clock::waitBefore(0, 0, random), 200);
    for (int i = 0; i < 50; ++i) {
        const int wait = gun_clock::waitBefore(1, 1, random);
        CHECK(wait >= 600 && wait <= 650);
    }

    // With one of the companions there are no voices but the hours'.
    const gun_clock::Voices alone = gun_clock::chooseVoices(3, 1000, 3, 0, 0, random);
    CHECK(alone.hours == 0xa03b && alone.good == 0 && alone.perfect == 0 && alone.lost == 0);
    CHECK_EQ(gun_clock::chooseVoices(0, 1000, 0, 7, 7, random).perfect, 0xa048);
}

void range() {
    RandomGenerator random(11);
    // Twenty come up at twenty places, two of them never in front.
    std::array<bool, gun_range::kPlaces> used{};
    for (int shown = 0; shown < gun_range::kMost; ++shown) {
        const gun_range::Spot spot = gun_range::spotFor(shown, used, random);
        CHECK(used[static_cast<size_t>(spot.place)]);
        CHECK(spot.x >= 0 && spot.x < 850);
        if (shown == 4 || shown == 5 || shown == 10) CHECK(spot.row < 5);
    }
    CHECK_EQ(std::count(used.begin(), used.end(), true), gun_range::kMost);

    CHECK_EQ(gun_range::sideFor(0, 10, random), 1);
    CHECK_EQ(gun_range::sideFor(0, 790, random), -1);

    std::vector<int> kinds{1, 1, 2, 5, 9};
    gun_range::shuffle(kinds, random);
    std::sort(kinds.begin(), kinds.end());
    CHECK(kinds == (std::vector<int>{1, 1, 2, 5, 9}));

    // The first one comes soon, and right after a long wait there is no other.
    int since = 0;
    CHECK_EQ(gun_range::waitBefore(0, 0, since, false, random), 200);
    for (int i = 0; i < 50; ++i) {
        since = 0;
        const int wait = gun_range::waitBefore(0, 1, since, true, random);
        CHECK(wait >= 700 && wait <= 800);
    }

    // One that jumps once: a second after it stands, for a second.
    gun_range::Way way;
    way.kind = 2;
    const gun_range::Picture picture{100, 200, 0.0f};
    gun_range::step(way, 500, picture, false, 1280);
    CHECK(way.dy == 0.0f && near(way.dx, 1.5f));
    gun_range::step(way, 1000, picture, false, 1280);
    gun_range::step(way, 1500, picture, false, 1280);
    CHECK(near(way.dy, -132.0f));
    gun_range::step(way, 2000, picture, false, 1280);
    CHECK(way.dy == 0.0f && way.jump == 2);
    // One that only stands there.
    gun_range::Way still;
    const gun_range::Step rests = gun_range::step(still, 700, picture, false, 1280);
    CHECK(still.dx == 0.0f && still.dy == 0.0f && !rests.turns && rests.slide == 0.0f);
}

void duel() {
    RandomGenerator random(3);
    int side = 1;
    for (int row = 0; row < 6; ++row) {
        const gun_duel::Spot spot = gun_duel::spotFor(row, side, random);
        if (row > 0) CHECK_EQ(spot.side, -side);
        side = spot.side;
        const gun_duel::Slide slide = gun_duel::slideFor(spot, row, 100, false, 1280);
        CHECK(slide.from != slide.to);
    }
    CHECK_EQ(gun_duel::rowAfter(5, random), 5);
    CHECK_EQ(gun_duel::rowAfter(4, random), 5);
    CHECK(near(gun_duel::stepOf(5, -1), -1.0f));
    CHECK(gun_duel::shake(0) == 0.0f && gun_duel::tremble(0).across == 0.0f);
    CHECK(std::fabs(gun_duel::shake(700)) <= 0.125f);

    // At the end he comes to the same place, wherever it was drawn.
    gun_duel::Spot left, right;
    left.x = 100, right.x = 700;
    CHECK_EQ(gun_duel::slideFor(left, 4, 174, true, 1280).to, gun_duel::slideFor(right, 4, 174, true, 1280).to);
    CHECK(gun_duel::slideFor(left, 4, 174, false, 1280).to < gun_duel::slideFor(right, 4, 174, false, 1280).to);
}

void wordsAndVoices() {
    for (int kind = 0; kind < gun_words::kWords; ++kind) {
        const gun_words::Word& word = gun_words::word(kind);
        CHECK(!word.letters.empty() && word.letters.size() <= 16);
        CHECK(gun_words::widthOf(word) <= 1280);
    }
    CHECK(gun_words::jump(0) == 0.0f && gun_words::jump(120) == 0.0f);
    CHECK(near(gun_words::jump(30), 64.0f));

    CHECK_EQ(gun_words::textOf(0x9fc2), 11);
    CHECK_EQ(gun_words::textOf(0x970e), 0);
    CHECK_EQ(gun_words::textOf(5000), -1);

    // Two made-up lines: a command 0x69 with a number and both languages; a command of another kind lies between them.
    const std::vector<uint8_t> script{14, 0, 0x69, 0, 3, 0, 'a', 0, 0, 0, 'b', 0, 'c', 0, 4, 0, 1, 0};
    std::vector<uint8_t> whole{16, 0, 0x69, 0, 3, 0, 'a', 0, 0, 0, 'b', 0, 'c', 0, 0, 0, 4, 0, 1, 0, 12, 0, 0x69, 0, 4, 0, 'd', 0, 0, 0, 0, 0};
    const auto texts = gun_words::readTexts(whole);
    CHECK(texts[3].japanese == u"a" && texts[3].english == u"bc");
    CHECK(texts[4].japanese == u"d" && texts[4].english.empty());
    // A file that ends in the middle of a line is no reason to fall over.
    CHECK(gun_words::readTexts(script)[3].english == u"bc");
}

// LITBUS_WIN32.exe 0x5f43d0, 0x5fe290: on a sheet of 40 x 30, whose part of 20 x 10 at (10, 5) has one solid point at (3, 4).
void shots() {
    std::vector<uint8_t> sheet(40 * 30 * 4, 0);
    sheet[static_cast<size_t>((5 + 4) * 40 + 10 + 3) * 4 + 3] = 1;
    ShotTarget target{.left = 100, .top = 200, .width = 20, .height = 10, .sourceX = 10, .sourceY = 5, .sheetWidth = 40};
    CHECK(shotMeets(target, sheet, 103.0f, 204.0f, false));
    CHECK(shotMeets(target, sheet, 105.0f, 206.0f, false));   // two points away
    CHECK(!shotMeets(target, sheet, 106.0f, 204.0f, false));
    CHECK(!shotMeets(target, sheet, 103.0f, 207.0f, false));
    CHECK(shotMeets(target, sheet, 118.0f, 209.0f, true));    // the edges are enough
    CHECK(shotMeets(target, sheet, 98.0f, 200.0f, true));
    CHECK(!shotMeets(target, sheet, 97.0f, 200.0f, true));
    CHECK(!shotMeets(target, sheet, 122.0f, 200.0f, true));
    // Upside down about its middle the point lies at (17, 6).
    target.angle = 180.0f, target.centreX = 10.0f, target.centreY = 5.0f;
    CHECK(shotMeets(target, sheet, 117.0f, 206.0f, false));
    CHECK(!shotMeets(target, sheet, 103.0f, 201.0f, false));
}

void noise() {
    RandomGenerator random(5);
    for (int i = 0; i < 50; ++i) {
        const int slow = gun_noise::waitOf(2, 0, random);
        CHECK(slow >= 250 && slow <= 600);
    }
    CHECK_EQ(gun_noise::waitOf(9, 77, random), 77);
    CHECK_EQ(gun_noise::shots(2), 0);
}

}  // namespace

void litbusGunsTests() {
    clock();
    range();
    duel();
    wordsAndVoices();
    shots();
    noise();
}

}  // namespace luca_tests
