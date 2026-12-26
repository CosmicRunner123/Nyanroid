// LUNARiA.exe's own CUSTOMMOVEs, second part: the numbers from 207 on and those whose body lies in the function object's
// own call (231, 232, 250 to 265, 1002, 1003; 20 is in the first part). The table is LUNARiA.exe 0x1402e4bd0; custom_moves_lunaria.cpp has the
// first part and tells how a move is called and what it keeps (a float clock in CustomMoveState::work, counted in frames).
//
// Nearly all of these are for pictures of the scene alone: the exe asks the byte at +0xd11 (the layer a picture of the scene
// lies in, negative for every other picture and for all layers) and does nothing else. They light the picture up by its
// second colour (+0x1160: white, as strong as the move says), turn it about the z axis, show one cell of a sheet or
// scale it.
//
// Each was run whole against the exe's body in the interpreter (build/luca-scratch/moves2/prove2.cpp).
//
// LOOPERS' table lies in encrypted code (not checked in LOOPERS.exe); nothing here is used for it.

#include <bit>
#include <cmath>
#include <cstdint>
#include <span>

#include "custom_moves_lunaria_parts.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/siglus_draw.hpp"

namespace nyan::luca {

namespace {

using namespace lunaria_moves;

// ---- what the bodies have in common ---------------------------------------------------------------------------------

// cvttss2si: what does not fit becomes the smallest int.
int32_t whole(float v) {
    if (!(v >= -2147483648.0f && v < 2147483648.0f)) return INT32_MIN;
    return static_cast<int32_t>(v);
}

// Frames to 1/1000 s ([0x1404a2a44]).
constexpr float kMsPerFrame = 16.667f;

// The picture the move is for, if it is one of the scene (+0xd11 is not negative).
Image* scenePicture(ImageLayer& object) {
    Image* image = dynamic_cast<Image*>(&object);
    return image && image->inScene.layer >= 0 ? image : nullptr;
}

// LUNARiA.exe 0x1402f2480: a value that goes from `a` to `b` in `half` and back in another, again and again, slowing towards
// each end. Before `phase` it is `a`.
float wave(float t, float half, float a, float b, float phase) {
    const float period = half + half;
    const float at = std::fmod(t - phase, period);
    if (half > at) {
        if (0.0f >= at) return a;
        const float length = half - 0.0f, back = (at - 0.0f) - length;
        return b - (((b - a) * back * back) / length) / length;
    }
    if (!(at < period)) return a;
    if (!(half < at)) return b;
    const float length = period - half, back = (at - half) - length;
    return a - (((a - b) * back * back) / length) / length;
}

// The second colour is white and this strong; the bodies have it in line: what is over 255 is 255, and only the low
// byte counts.
void glow(Image& image, int32_t strength) {
    const uint32_t v = static_cast<uint32_t>(strength > 0xff ? 0xff : strength);
    image.params.color2 = (v & 0xff) == 0 ? 0 : (v << 24) | 0xffffff;
}
void glow(Image& image, float strength) { glow(image, whole(strength)); }

// LUNARiA.exe 0x1402e21a0: the picture shows cell `n` of a sheet of so many columns and rows.
float orNothing(int v) { return v == kUnset ? std::bit_cast<float>(0x7fc00000u) : static_cast<float>(v); }
void cell(Image& image, int n, int columns, int rows) {
    const float h = orNothing(image.canvasHeight() / rows);
    const float w = orNothing(image.canvasWidth() / columns);
    const int row = n / columns, column = n % columns;
    const float v = orNothing(image.canvasHeight() * row / rows);
    const float u = orNothing(image.canvasWidth() * column / columns);
    image.setSource(u, v, w, h);
}

// LUNARiA.exe 0x1402f2410: a number from one to the other, both included, by the C runtime's rand() (0x140407d1c).
int crtRand(ImageLayer& object) {
    uint32_t& seed = object.world().crtRandSeed;
    seed = seed * 0x343fdu + 0x269ec3u;
    return static_cast<int>(seed >> 16 & 0x7fff);
}
int drawn(ImageLayer& object, int from, int to) {
    const int span = to - from;
    if (span == 0) return from;
    const int r = crtRand(object);
    return span > 0 ? from + r % (span + 1) : to + r % ((from - to) + 1);
}

// ---- 250 to 265: a glow that swells and fades for ever, and something beside it -------------------------------------

// What a glowing move does beside the glow.
enum class Beside : uint8_t {
    Nothing,
    CellBySecond,     // 252: a sheet of 5 rows, the next row every second, 4 of them
    Turn,             // 253, 260, 264: turned about (62, 98), a tenth of a degree for each 1/1000 s times `rate`
    CellByData,       // 255: a sheet of 10 columns; data 0: the last, data 1: one of the last three, every third frame
    CellOfTen,        // 256: one of 10 columns, every third frame
    WidthByData,      // 257: with data 1 as Width
    CellOfFive,       // 258: one of 5 rows, every sixth frame
    Width,            // 259: a random width of the picture from its left edge, every sixth frame
    CellByFifth,      // 262: a sheet of 10 columns, the next every 1/5 s up to the sixth
    CellByFrames,     // 263: a sheet of 5 rows, the next every 500 frames, 4 of them
};
struct Glow {
    int id;
    float half, strength;  // of the wave, in 1/1000 s
    double loop;           // 0, or the wave's clock starts again after so many frames (253, 260)
    Beside beside;
    float rate;
};
// LUNARiA.exe 0x1402f0c60 (250, 251), 0x1402f0b30, 0x1402f09a0, 0x1402f08b0, 0x1402f0750, 0x1402f0620, 0x1402f0490,
// 0x1402f0360, 0x1402f01e0, 0x1402f0050, 0x1402eff60, 0x1402efe30, 0x1402efd10, 0x1402efb90 (264).
constexpr Glow kGlows[] = {
    {250, 1000.0f, 48.0f, 0.0, Beside::Nothing, 0.0f},      {251, 1000.0f, 48.0f, 0.0, Beside::Nothing, 0.0f},
    {252, 1000.0f, 48.0f, 0.0, Beside::CellBySecond, 0.0f}, {253, 1000.0f, 48.0f, 120.0, Beside::Turn, 1.0f},
    {254, 500.0f, 128.0f, 0.0, Beside::Nothing, 0.0f},      {255, 500.0f, 128.0f, 0.0, Beside::CellByData, 0.0f},
    {256, 500.0f, 128.0f, 0.0, Beside::CellOfTen, 0.0f},    {257, 500.0f, 128.0f, 0.0, Beside::WidthByData, 0.0f},
    {258, 500.0f, 128.0f, 0.0, Beside::CellOfFive, 0.0f},   {259, 500.0f, 128.0f, 0.0, Beside::Width, 0.0f},
    {260, 500.0f, 128.0f, 60.0, Beside::Turn, 20.0f},       {261, 500.0f, 192.0f, 0.0, Beside::Nothing, 0.0f},
    {262, 500.0f, 192.0f, 0.0, Beside::CellByFifth, 0.0f},  {263, 500.0f, 192.0f, 0.0, Beside::CellByFrames, 0.0f},
    {264, 500.0f, 192.0f, 0.0, Beside::Turn, 5.0f},
};

void randomWidth(Image& image) {
    const int w = drawn(image, 0, image.canvasWidth());
    image.setSource(0.0f, 0.0f, orNothing(w), orNothing(whole(image.height)));
}

bool glowMove(ImageLayer& object, CustomMoveState& state, bool on, const Glow& g) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    const float clock = clockOf(state);
    if (g.loop != 0.0)
        glow(*image, wave(static_cast<float>(std::fmod(static_cast<double>(clock), g.loop) * 16.667), g.half, 0.0f, g.strength, 0.0f));
    else
        glow(*image, wave(clock * kMsPerFrame, g.half, 0.0f, g.strength, 0.0f));
    switch (g.beside) {
    case Beside::Nothing: break;
    case Beside::CellBySecond: cell(*image, whole(clock * kMsPerFrame) / 1000 % 4, 1, 5); break;
    case Beside::Turn: {
        const float ms = g.rate == 1.0f ? clock * kMsPerFrame : clock * kMsPerFrame * g.rate;
        image->turn[2].set(static_cast<float>(whole(ms)) / 10.0f, 62.0f, 98.0f, 0);
        break;
    }
    case Beside::CellByData:
        if (state.data == 1) {
            if (whole(clock) % 3 == 0) cell(*image, drawn(object, 7, 9), 10, 1);
        } else if (state.data == 0) {
            cell(*image, 9, 10, 1);
        }
        break;
    case Beside::CellOfTen:
        if (whole(clock) % 3 == 0) cell(*image, drawn(object, 0, 9), 10, 1);
        break;
    case Beside::WidthByData:
        if (state.data == 1 && whole(clock) % 6 == 0) randomWidth(*image);
        break;
    case Beside::CellOfFive:
        if (whole(clock) % 6 == 0) cell(*image, drawn(object, 0, 4), 1, 5);
        break;
    case Beside::Width:
        if (whole(clock) % 6 == 0) randomWidth(*image);
        break;
    case Beside::CellByFifth: {
        const int ms = whole(clock * kMsPerFrame);
        cell(*image, ms < 1200 ? ms / 200 : 5, 10, 1);
        break;
    }
    case Beside::CellByFrames: cell(*image, whole(clock / 500.0f) % 4, 1, 5); break;
    }
    advance(object, state);
    return true;
}

// Number 265, LUNARiA.exe 0x1402efa30: the glow comes in 24 frames, from 150/1000 s on, quickly at first; ending it leaves
// the second colour at 0xffffffff.
bool move265(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    if (!on) {
        image->params.color2 = 0xffffffff;
        return false;
    }
    if (object.services().motion.skipping && clockOf(state) < 24.0f) setClock(state, 24.0f);
    const int ms = -whole(clockOf(state) * -16.667f);
    int strength = 0xff;
    if (ms - 150 < 250) {
        if (ms - 150 < 0) {
            strength = 0;
        } else {
            const int64_t left = ms - 400;
            strength = 0xff - static_cast<int32_t>((left * left * 0xff) / 62500);
        }
    }
    glow(*image, strength);
    advance(object, state);
    return clockOf(state) < 24.0f;
}

}  // namespace

// The second part of the table of LUNARiA.exe 0x1402e4bd0.
void addLunariaCustomMoves2(std::map<int, std::shared_ptr<const CustomMove>>& moves) {
    for (const Glow& g : kGlows)
        moves[g.id] = std::make_shared<const CustomMove>([g](ImageLayer& object, CustomMoveState& state, bool on) { return glowMove(object, state, on, g); });
    moves[265] = std::make_shared<const CustomMove>(move265);
}

}  // namespace nyan::luca
