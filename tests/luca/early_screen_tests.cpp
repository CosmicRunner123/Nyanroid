// The screen of the oldest exe of Luca System (LITBUS_WIN32.exe): its records as they lie in memory, its clock, its tasks' rules.

#include <algorithm>

#include "check.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/task.hpp"

namespace luca_tests {

void earlyScreenTests();

namespace {

using namespace nyan::luca;
using nyan::Bytes;

struct Time final : TimeSource {
    double at = 1000.0;
    double milliseconds() override { return at; }
    void sleep(int) override {}
};

// Bytes that a record holds as they are: the ones it has no use for are 0.
void recordsTests() {
    // What 0x4907d0 leaves of a picture's: all 0 but the scale in percent, the alpha with the colour, and "no mask".
    PictureRecord picture;
    picture.reset();
    Bytes expected(0x3c, 0);
    expected[0x0c] = expected[0x0e] = 100;
    std::fill(expected.begin() + 0x12, expected.begin() + 0x16, uint8_t{0xff});
    expected[0x31] = 0xff;
    CHECK(picture.memory() == expected);

    LayerRecord layer;
    layer.homeX = 640, layer.homeY = 360;
    layer.reset();
    const Bytes reset = layer.memory();
    CHECK_EQ(reset.size(), size_t{0x5c});
    CHECK(reset[0x08] == 100 && reset[0x40] == 100 && reset[0x0c] == 255 && reset[0x42] == 1);

    // Any bytes come back.
    uint32_t seed = 77;
    const auto next = [&seed] { return static_cast<uint8_t>((seed = seed * 1103515245 + 12345) >> 16); };
    for (int run = 0; run < 200; ++run) {
        Bytes bytes(0x3c);
        for (uint8_t& b : bytes) b = next();
        bytes[0x03] &= 0x1f, bytes[0x2f] &= 7;
        PictureRecord one, two;
        one.setMemory(bytes);
        two.setMemory(one.memory());
        CHECK(one.memory() == two.memory());
        CHECK(std::equal(bytes.begin(), bytes.begin() + 2, one.memory().begin()));  // the picture's number

        Bytes ofLayer(0x5c);
        for (uint8_t& b : ofLayer) b = next();
        LayerRecord a, b;
        a.setMemory(ofLayer);
        b.setMemory(a.memory());
        CHECK(a.memory() == b.memory());
    }
}


void clockTests() {
    // Whole steps of 1/60 s, whatever the display's rate; a skipping player gets one in every frame.
    Time time;
    FrameClock clock(time, FrameClock::Steps::Whole);
    clock.setRefreshRate(120);
    clock.step();
    int due = 0;
    for (int i = 0; i < 120; ++i) {
        time.at += 1000.0 / 120.0;
        clock.step();
        due += clock.due();
    }
    CHECK(due >= 58 && due <= 62);
    due = 0;
    for (int i = 0; i < 120; ++i) {
        time.at += 1000.0 / 120.0;
        clock.nextIsDue();
        clock.step();
        due += clock.due();
    }
    CHECK_EQ(due, 120);
}

}  // namespace

void earlyScreenTests() {
    recordsTests();
    clockTests();
    CHECK(taskRulesFor(LucaGame::LittleBusters).oldPictureHasMessage);
    CHECK(!taskRulesFor(LucaGame::LittleBusters).childTakesInput);
    CHECK(!taskRulesFor(LucaGame::Kanon).oldPictureHasMessage && !taskRulesFor(LucaGame::Cartagra).oldPictureHasMessage);
}

}  // namespace luca_tests
