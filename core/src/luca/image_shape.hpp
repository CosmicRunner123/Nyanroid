// The corners of a picture that is turned and scaled, for image_draw.cpp and image_draw_early.cpp. Compile with -ffp-contract=off.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>

#include "nyan/luca/image.hpp"

namespace nyan::luca {

inline constexpr float kShapePi = 3.14159274f;  // Kanon.exe 0x1404a55a0

// The exe's sinf and cosf (0x140445c70, 0x140441900) work in f64 and round once.
inline float sine(float radians) { return static_cast<float>(std::sin(static_cast<double>(radians))); }
inline float cosine(float radians) { return static_cast<float>(std::cos(static_cast<double>(radians))); }
inline float radians(float degrees) { return (degrees * kShapePi) / 180.0f; }

// The angle of an endless turn, in degrees. `start` and `now` in 1/60 s.
inline float spun(double now, double start, int frames) { return static_cast<float>(((now - start) / static_cast<double>(frames)) * 360.0); }

// The four points of a picture on the screen: top left, top right, bottom left, bottom right. Every step that moves them
// sets `moved`; without one the picture is a plain rectangle.
struct Image::Shape {
    std::array<float, 12> p{};
    bool moved = false;
    bool is3D = false;

    void scale(float cx, float cy, float sx, float sy) {
        for (size_t i = 0; i < 12; i += 3) {
            p[i] = (p[i] - cx) * sx + cx;
            p[i + 1] = (p[i + 1] - cy) * sy + cy;
        }
    }
    void turn(float cx, float cy, float rad) {
        const float c = cosine(rad), s = sine(rad);
        for (size_t i = 0; i < 12; i += 3) {
            const float dx = p[i] - cx, dy = p[i + 1] - cy;
            p[i] = (dx * c - dy * s) + cx;
            p[i + 1] = (dx * s + dy * c) + cy;
        }
    }
    // About the x axis (0) or the y axis (1). `back`: the depth in front of the axis each point is turned from.
    void tilt(size_t axis, float cx, float cy, float cz, float rad, bool keepDepth) {
        const float c = cosine(rad), s = sine(rad);
        for (size_t i = 0; i < 12; i += 3) {
            const float dx = p[i] - cx, dy = p[i + 1] - cy;
            // Kanon.exe turns every point from depth 0, whatever the turn before has given it.
            const float dz = keepDepth ? p[i + 2] - cz : -cz;
            if (axis == 0) {
                p[i] = dx + cx;
                p[i + 1] = (c * dy - s * dz) + cy;
                p[i + 2] = (c * dz + s * dy) + cz;
            } else {
                p[i] = (c * dx - s * dz) + cx;
                p[i + 1] = dy + cy;
                p[i + 2] = (c * dz + s * dx) + cz;
            }
        }
    }
};

}  // namespace nyan::luca
