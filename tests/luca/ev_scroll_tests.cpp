// Luca System: looking at a picture larger than the screen (tasks/ev_scroll.hpp).

#include "check.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"

namespace luca_tests {

void evScrollTests();

// Where a zoomed-out picture stands and about which point it shrinks. The numbers behind the twelve inputs of each line are
// what Kanon.exe's own function (slot 3 of cEvScroll, 0x14021c2a0) gives for them: its picture's fourth place, the centre
// and the scale of its second scale.
void evScrollTests() {
    using nyan::luca::EvScroll;
    struct Case {
        int screenW, screenH, w, h;
        float x, zoom, y, startX;
        int centreX, centreY;
        float shiftX, shiftY;
        float placeX, placeY, outX, outY, scale;
    };
    const Case cases[] = {
        {1280, 720, 1280, 1600, 0x0p+0f, -0x1p-1f, 0x1.2cp+8f, 0x0p+0f, -1, -1, 0x0p+0f, 0x0p+0f, -0x0p+0f, -0x1.2cp+7f, 0x1.4p+9f, 0x0p+0f, 0x1.733334p-1f},
        {1280, 720, 2560, 720, 0x1.9p+8f, -0x1p-2f, 0x0p+0f, 0x1.8p+3f, -1, -1, 0x0p+0f, 0x0p+0f, -0x1.2cp+8f, -0x0p+0f, 0x0p+0f, 0x1.68p+8f, 0x1.cp-1f},
        {1280, 720, 2000, 900, 0x1.92p+6f, -0x1p+0f, 0x1.92p+5f, 0x1.8p+1f, -1, -1, 0x0p+0f, 0x0p+0f, -0x0p+0f, -0x0p+0f, 0x0p+0f, 0x1.8ffffep+7f, 0x1.47ae14p-1f},
        {1280, 720, 1500, 1700, 0x1.4p+3f, -0x1.8p-1f, 0x1.4p+4f, 0x0p+0f, -1, -1, 0x0p+0f, 0x0p+0f, -0x1.4p+1f, -0x1.4p+2f, 0x1.179782p+9f, 0x0p+0f, 0x1.22a2a2p-1f},
        {1920, 1080, 1920, 2400, 0x0p+0f, -0x1.333334p-2f, 0x1.f4p+9f, 0x0p+0f, -1, -1, 0x0p+0f, 0x0p+0f, -0x0p+0f, -0x1.5ep+9f, 0x1.ep+9f, 0x0p+0f, 0x1.ab851ep-1f},
        {1280, 720, 900, 1500, 0x0p+0f, -0x1.333334p-1f, 0x1.34p+6f, 0x0p+0f, -1, -1, 0x0p+0f, 0x0p+0f, -0x0p+0f, -0x1.eccccap+4f, 0x1.c2p+8f, 0x0p+0f, 0x1.604188p-1f},
        {1280, 720, 3000, 500, 0x1.f4p+7f, -0x1.99999ap-2f, 0x0p+0f, 0x0p+0f, -1, -1, 0x0p+0f, 0x0p+0f, -0x1.2cp+7f, -0x0p+0f, 0x0p+0f, 0x1.68p+8f, 0x1.8a94d2p-1f},
        {1280, 720, 2000, 1500, 0x1.ep+4f, -0x1p-1f, 0x1.4p+5f, 0x0p+0f, 640, 360, 0x0p+0f, 0x0p+0f, -0x1.ep+3f, -0x1.4p+4f, 0x1.999998p+8f, 0x1.ccccccp+7f, 0x1.a3d70ap-1f},
        {1280, 720, 2000, 1500, 0x1.ep+4f, -0x1p-1f, 0x1.4p+5f, 0x0p+0f, -1, -1, 0x1.ep+2f, -0x1.2p+1f, -0x1.2cp+4f, -0x1.2ep+4f, 0x1.33b13cp+8f, 0x0p+0f, 0x1.7ae148p-1f},
        {1280, 720, 2560, 1440, 0x1.4p+9f, -0x1p-3f, 0x1.68p+8f, 0x1.4p+2f, -1, -1, 0x0p+0f, 0x0p+0f, -0x1.18p+9f, -0x1.3bp+8f, 0x0p+0f, 0x0p+0f, 0x1.ep-1f},
    };
    for (const Case& c : cases) {
        const EvScroll::ZoomedOut out =
            EvScroll::zoomedOut(c.screenW, c.screenH, c.w, c.h, c.x, c.zoom, c.y, c.startX, c.centreX, c.centreY, c.shiftX, c.shiftY);
        CHECK_EQ(out.placeX, c.placeX);
        CHECK_EQ(out.placeY, c.placeY);
        CHECK_EQ(out.centreX, c.outX);
        CHECK_EQ(out.centreY, c.outY);
        CHECK_EQ(out.scale, c.scale);
    }

    // The stick as a way per frame: nothing in the middle quarter, then up to the range (Kanon.exe 0x1402869c0: the value
    // times 128, 32 taken off, times the range, by 96).
    using nyan::luca::Keys;
    CHECK_EQ(Keys::stickIn(0.0f, 6), 0.0f);
    CHECK_EQ(Keys::stickIn(0.2f, 6), 0.0f);
    CHECK_EQ(Keys::stickIn(-0.2f, 6), 0.0f);
    CHECK_EQ(Keys::stickIn(1.0f, 6), 6.0f);
    CHECK_EQ(Keys::stickIn(-1.0f, 6), -6.0f);
    CHECK_EQ(Keys::stickIn(0.625f, 6), 3.0f);
    CHECK_EQ(Keys::stickIn(-0.625f, 9), -4.5f);

    // The oldest exe's: 48 of 128 are nothing, then up to 6 (LITBUS_WIN32.exe 0x4ce9e0).
    CHECK_EQ(EvScroll::stickEarly(0.25f), 0.0f);
    CHECK_EQ(EvScroll::stickEarly(-0.25f), 0.0f);
    CHECK_EQ(EvScroll::stickEarly(1.0f), 6.0f);
    CHECK_EQ(EvScroll::stickEarly(-1.0f), -6.0f);
    CHECK_EQ(EvScroll::stickEarly(0.6875f), 3.0f);
    // Its shrinking (0x4cff60): about the middle of the picture, its left, its top, or where the look began.
    const auto small = [](int w, int h, float zoom) { return EvScroll::zoomedOutEarly(1280, 720, w, h, 0.0f, zoom, 200.0f, 5.0f, 40.0f, 0.0f, 0.0f); };
    EvScroll::ZoomedOut out = small(1280, 1440, -1.0f);
    CHECK(out.placeX == 0.0f && out.placeY == 0.0f && out.centreX == 640.0f && out.centreY == 0.0f && out.scale == 0.5f);
    out = small(1280, 1440, -0.5f);
    CHECK(out.placeY == -100.0f && out.scale == 0.75f);
    out = small(2560, 1440, -1.0f);
    CHECK(out.centreX == 5.0f && out.centreY == 40.0f && out.scale == 0.5f);
}

}  // namespace luca_tests
