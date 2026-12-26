// What siglus_draw.cpp, siglus_particle.cpp and siglus_weather.cpp have in common: writes that LUNARiA.exe has in line again and again.
#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca::siglus {

// These three read the clock itself, a stopwatch of their own that nothing stops (0x1417873c0), not the frame's time: what
// FrameClock drops after a long frame counts here. Only differences of it are used.
inline double clockNow(const Services& services) { return services.clock->time().milliseconds(); }

// cvttss2si: what does not fit becomes the smallest int.
inline int32_t whole(float v) {
    if (!(v >= -2147483648.0f && v < 2147483648.0f)) return INT32_MIN;
    return static_cast<int32_t>(v);
}

// All four corners get the first one's colour, this strong. Only values above 255 are cut (exe): of one below 0 the low byte counts.
inline void setStrength(Image& image, int32_t alpha) {
    const uint32_t a = static_cast<uint32_t>(std::min(alpha, 0xff));
    image.color.fill((image.color[0] & 0xffffff) | a << 24);
}

// A colour (0xbbggrr) laid over the picture, this strong. 0x1402e22c0, and in line.
inline void tint(Image& image, int strength, uint32_t rgb) {
    const uint32_t v = static_cast<uint32_t>(std::min(strength, 0xff)) << 24 | (rgb & 0xffffff);
    image.params.color2 = v < 0x1000000 ? 0 : v;
}

// A grey taken from the picture. Above 255 the parts differ (exe): it puts the level three times into one number.
inline void darken(Image& image, int level) {
    const uint32_t v = static_cast<uint32_t>(level), all = (v << 8 | v) << 8 | v;
    image.addKind = 2;
    image.subtractColors(static_cast<int>(v & 0xff), static_cast<int>(all >> 8 & 0xff), static_cast<int>(all >> 16 & 0xff));
}

inline void setTurn(Image& image, int tenths, int centreX, int centreY) {
    image.turn[2].set(static_cast<float>(tenths) / 10.0f, static_cast<float>(centreX), static_cast<float>(centreY), 0);
}
inline void setTurn(Image& image, int tenths) { setTurn(image, tenths, image.canvasWidth() / 2, image.canvasHeight() / 2); }

// 0xcccccccc is "not given" to Image::setSource's whole numbers, which become a NaN then ([0x1404a2c74]).
inline float orNothing(int v) { return v == kUnset ? std::bit_cast<float>(0x7fc00000u) : static_cast<float>(v); }
// Cell `n` of a sheet of so many columns and rows. 0x1402e21a0, and in line.
inline void showCell(Image& image, int n, int columns, int rows) {
    const float h = orNothing(image.canvasHeight() / rows);
    const float w = orNothing(image.canvasWidth() / columns);
    const float v = orNothing((n / columns) * image.canvasHeight() / rows);
    const float u = orNothing(image.canvasWidth() * (n % columns) / columns);
    image.setSource(u, v, w, h);
}

}  // namespace nyan::luca::siglus
