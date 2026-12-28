#pragma once

// The lights that fly over the title of LITBUS_WIN32.exe while a story starts or nobody touches anything: up to eight that follow
// curves through random points, each leaving rings where it passes the plane of the picture. The numbers alone; the title
// (early_title_menu.hpp) draws them. Addresses are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>

#include "nyan/luca/random.hpp"

namespace nyan::luca {

class EarlyTitleLights {
public:
    static constexpr int kLights = 8, kPoints = 32;

    struct Point {
        float x = 0.0f, y = 0.0f, z = 0.0f;
    };
    // A light as it is drawn: its middle on the screen, its size, how much of it is seen.
    struct Spot {
        float x = 0.0f, y = 0.0f;
        int width = 0, height = 0;
        int alpha = 0;
        bool leavesRing = false;  // it is near the picture's plane
    };
    struct Ring {
        int age = 0, length = 0;  // 0 = none
        int x = 0, y = 0;
    };
    struct RingSpot {
        float x = 0.0f, y = 0.0f, radius = 0.0f;
        int alpha = 0;
    };
    struct Frame {
        double now = 0.0;     // milliseconds
        bool fast = false;    // the player shortens it
        int width = 1280, height = 720;
        int pictureWidth = 0, pictureHeight = 0;
    };

    int count = 0;                              // +0x9fb8
    std::array<int, kLights> step{};            // +0x9e84: which of the points it has passed
    std::array<double, kLights> start{};        // +0x9f10
    std::array<int, kLights> length{};          // +0x9f50: milliseconds from one point to the next
    std::array<std::array<Point, kPoints>, kLights> points{};  // +0x9fc4
    std::array<Ring, kPoints> rings{};          // +0xabd8, +0xac58, +0xacd8, +0xad58
    double narrowedAt = 0.0;                    // +0xabc8

    // All of them stand at their first point; the first step is over in `length` - `passed`. In 0x53cdc0.
    void begin(int howMany, double now, int passed, int stepLength);
    // New points for all lights: all 32, or `amount` from `first` on. `central`: points 3 to 5 lead through the middle, each
    // light through another quarter. 0x541a90.
    void newPoints(RandomGenerator& random, bool whole, int first, int amount, bool central);
    // The curves are drawn together, for the one light that goes round. 0x542480.
    void narrow(double now);

    // One light in this frame, and its time goes on. 0x541db0.
    Spot fly(int light, const Frame& frame, RandomGenerator& random);
    // The only light, on its way round. 0x542510.
    Spot flyRound(const Frame& frame);
    // Where the light's ring begins.
    void ringAt(int light, int x, int y) { rings[static_cast<size_t>(light)] = {0, 0x27, x, y}; }
    // The ring as it is now, and it grows. False if there is none. In 0x540f00.
    bool grow(int ring, RingSpot& out);

private:
    // Uniform B-spline through the four points from the light's step on, by milliseconds of a second.
    Point onCurve(int light, int milliseconds) const;
    int timeOf(int light, double now) const;
};

}  // namespace nyan::luca
