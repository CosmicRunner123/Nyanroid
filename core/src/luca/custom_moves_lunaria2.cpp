// LUNARiA.exe's own CUSTOMMOVEs, second part: the numbers from 207 on, all but 999 and 1200, which are in
// custom_moves_lunaria.cpp. That file also tells how a move is called and what it keeps (a float clock in
// CustomMoveState::work, counted in frames). The table is LUNARiA.exe 0x1402e4bd0.
//
// Nearly all of these are for pictures of the scene alone: the exe asks the byte at +0xd11 (the layer a picture of the scene
// lies in, negative for every other picture and for all layers) and does nothing else. They light the picture up by its
// second colour (+0x1160: white, as strong as the move says), let it appear, turn it about the z axis, show one cell of a
// sheet or scale it. 1001 shakes layers, too.
//
// Each was run whole against the exe's body in the interpreter (private/tests/luca/custom_moves2_game_tests.cpp).
//
// LOOPERS' table lies in encrypted code (not checked in LOOPERS.exe); nothing here is used for it.

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <utility>

#include "custom_moves_lunaria_parts.hpp"
#include "nyan/common/error.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/rumble.hpp"
#include "nyan/luca/services.hpp"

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

// ---- more that the bodies have in common ------------------------------------------------------------------------------

// The head of nearly all: skipping (0x140094b00) puts the clock to the end, and so does the sign that the picture is only
// put back from its record (+0xf2a: a load, going back), which is used up by it.
void jumpToEnd(ImageLayer& object, CustomMoveState& state, float frames, bool whenPutBack) {
    if ((object.services().motion.skipping && clockOf(state) < frames) || (whenPutBack && state.flag6)) {
        setClock(state, frames);
        if (whenPutBack) state.flag6 = false;
    }
}
// The tail of those that end: over when the clock has come to `frames`.
bool goOnUntil(ImageLayer& object, CustomMoveState& state, float frames) {
    advance(object, state);
    return clockOf(state) < frames;
}
int msOf(const CustomMoveState& state) { return whole(clockOf(state) * kMsPerFrame); }
// The same, counted from `delay` on, as the exe has it: -delay - (int)(clock * -16.667) - more.
int msBehind(const CustomMoveState& state, int delay, int more = 0) {
    return static_cast<int>(static_cast<uint32_t>(-delay) - static_cast<uint32_t>(whole(clockOf(state) * -16.667f)) - static_cast<uint32_t>(more));
}
// Milliseconds to frames, cut to a whole number ([0x1404a2a40]).
float framesOf(float ms) { return static_cast<float>(whole(ms / 16.666f)); }

// All four corners get the first one's colour with this alpha: over 255 is 255, and only the low byte counts.
void opacity(Image& image, int v) {
    const uint32_t c = static_cast<uint32_t>(v > 0xff ? 0xff : v) << 24 | (image.color[0] & 0xffffff);
    image.color.fill(c);
}
// The scale at once, about this point (what zoomAboutMiddle() does about the screen's middle).
void zoomAt(ImageLayer& object, float x, float y, float cx, float cy) {
    zoomAboutMiddle(object, x);
    Zoom& z = object.scale;
    z.from = z.to = z.now = {x, y, cx, cy};
}
// LUNARiA.exe 0x1402e2640, 0x1402e2400, 0x1402e2520: the scale, or only its x or y, in 1/1000 about this point; without one
// about the canvas' middle. The other half stays what it goes from (+0x728, +0x72c).
void zoomBoth(Image& image, int v, int cx, int cy) {
    const float s = static_cast<float>(v) / 1000.0f;
    zoomAt(image, s, s, static_cast<float>(cx), static_cast<float>(cy));
}
void zoomBoth(Image& image, int v) { zoomBoth(image, v, image.canvasWidth() / 2, image.canvasHeight() / 2); }
void zoomX(Image& image, int v, int cx, int cy) { zoomAt(image, static_cast<float>(v) / 1000.0f, image.scale.from.y, static_cast<float>(cx), static_cast<float>(cy)); }
void zoomX(Image& image, int v) { zoomX(image, v, image.canvasWidth() / 2, image.canvasHeight() / 2); }
void zoomY(Image& image, int v) { zoomAt(image, image.scale.from.x, static_cast<float>(v) / 1000.0f, static_cast<float>(image.canvasWidth() / 2), static_cast<float>(image.canvasHeight() / 2)); }

// LUNARiA.exe 0x1402f2560: between() for whole numbers, in 64 bits.
int betweenWhole(int t, int start, int end, int from, int to, int easing) {
    if (end <= t) return to;
    if (t < start) return from;
    const int64_t length = end - start, passed = t - start, way = to - from;
    if (easing == 0) return static_cast<int>(from + way * passed / length);
    if (easing == 1) return static_cast<int>(way * passed * passed / length / length + from);
    if (easing == 2) return static_cast<int>(to - way * (passed - length) * (passed - length) / length / length);
    return 0;
}
// `size` * (ms - end)^2 / length^2, cut: what is left of a way that slows down.
int left(int ms, int end, int size, int64_t lengthSquared) {
    const int64_t d = ms - end;
    return static_cast<int>(d * d * size / lengthSquared);
}

// The pad's beat of 20 frames (custom_moves_lunaria.cpp, beat(), tells about it), here begun anew in every frame that asks.
void padBeat(ImageLayer& object) {
    PadRumble* rumble = object.shake[0].rumble;
    if (rumble && !rumble->noShakes) rumble->start(20, 0, 20, 0, true, false);
}
void padBeatOff(ImageLayer& object) {
    if (PadRumble* rumble = object.shake[0].rumble) rumble->stop();
}

// ---- 221 to 228 -------------------------------------------------------------------------------------------------------

// Number 221, LUNARiA.exe 0x1402ecb10 (list at 0x140494e98): the picture comes and goes, round in 540 frames.
constexpr Key kKeys221[] = {{500, 3000, 255, 0}, {6000, 8500, 0, 0}};
// Number 222, LUNARiA.exe 0x1402ecc90 (lists at 0x140494e18 and 0x140494db8): the same, and the glow with it.
constexpr Key kKeys222[] = {{1500, 3000, 255, 0}, {6000, 7500, 0, 0}};
constexpr Key kGlow222[] = {{1500, 3000, 255, 0}, {3000, 4000, 96, 0}, {4000, 5000, 255, 0}, {5000, 6000, 96, 0}, {6000, 7500, 0, 0}};
bool comesAndGoes(ImageLayer& object, CustomMoveState& state, bool on, std::span<const Key> keys, std::span<const Key> light) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    if (clockOf(state) >= 9000.0f) setClock(state, 0.0f);
    opacity(*image, whole(keyed(keys, keyTimeNow(state)).value));
    if (!light.empty()) glow(*image, keyed(light, keyTimeNow(state)).value);
    advanceRound(object, state, 540.0);
    return true;
}

// Number 223, LUNARiA.exe 0x1402ecf10: it appears in 3 s and shrinks from its size to 3/4 about the screen's middle.
bool move223(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    jumpToEnd(object, state, 180.0f, false);
    const int ms = msOf(state);
    const int size = ms >= 3000 ? 750 : ms < 0 ? 1000 : left(ms, 3000, 250, 9000000) + 750;
    zoomAboutMiddle(object, static_cast<float>(size) / 1000.0f);
    opacity(*image, ms >= 3000 ? 255 : ms < 0 ? 0 : 255 - left(ms, 3000, 255, 9000000));
    return goOnUntil(object, state, 180.0f);
}

// Number 224, LUNARiA.exe 0x1402eddf0 (lists at 0x140494d38 and 0x140494d98): it falls from 100, bounces twice and grows from
// 1.2 to 2 meanwhile, and the pad beats all the time. The scale is about the corner (0, 0).
constexpr Key kKeys224[] = {{0, 500, 0, 1}, {500, 700, 70, 2}, {700, 900, 0, 1}, {900, 1050, 20, 2}, {1050, 1200, 0, 1}};
constexpr Key kZoom224[] = {{0, 1200, 2000, 0}};
bool move224(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    if (!on || !scenePicture(object)) {
        settle(object, place.x);
        place.y.put(0.0f);
        padBeatOff(object);
        return false;
    }
    jumpToEnd(object, state, 120.0f, false);
    const float y = keyed(kKeys224, keyTimeNow(state), 100).value;
    settle(object, place.x);
    place.y.put(y);
    const Keyed size = keyed(kZoom224, keyTimeNow(state), 1200);
    const float s = size.value / 1000.0f;
    zoomAt(object, s, s, 0.0f, 0.0f);
    advance(object, state);
    padBeat(object);
    return size.running;
}

// How 225 to 227 unfold a picture: from twice its width and no height to its own size, `delay` and the command's parameter
// (its low 16 bits) after the start, slowing down, in `length`.
struct Unfold {
    int id, delay, length;
    int64_t lengthSquared;
    int all;      // the whole time without the parameter's part
    bool ofTen;   // the picture is a sheet of 10 rows, the parameter's upper half says which (from 1), and it goes from white
};
// LUNARiA.exe 0x1402ed190 (225), 0x1402ed400 (226), 0x1402ed7b0 (227).
constexpr Unfold kUnfolds[] = {{225, 500, 350, 122500, 850, false}, {226, 1000, 500, 250000, 1500, true}, {227, 1500, 500, 250000, 2000, true}};
bool unfoldMove(ImageLayer& object, CustomMoveState& state, bool on, const Unfold& u) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    const int more = state.data & 0xffff;
    const float frames = framesOf(static_cast<float>(more + u.all));
    jumpToEnd(object, state, frames, false);
    if (u.ofTen) cell(*image, (state.data >> 16) - 1, 1, 10);
    const int ms = msBehind(state, u.delay, more);
    float x = 1000.0f;
    int y = 1000;
    if (ms < u.length) {
        x = 2000.0f, y = 0;
        if (ms >= 0) x = static_cast<float>(left(ms, u.length, 1000, u.lengthSquared) + 1000), y = 1000 - left(ms, u.length, 1000, u.lengthSquared);
    }
    zoomAt(object, x / 1000.0f, static_cast<float>(y) / 1000.0f, image->width * 0.5f, image->height * 0.5f);
    if (u.ofTen) {
        const int there = ms >= u.length ? 255 : ms < 0 ? 0 : static_cast<int>(int64_t{ms} * 255 / u.length);
        opacity(*image, there);
        glow(*image, 255 - there);
    }
    return goOnUntil(object, state, frames);
}

// Number 228, LUNARiA.exe 0x1402edb60: the bar of a menu: in 9 frames it slides in from the side (the parameter's third byte
// is 0; from the right if its second byte is 0, too) out of white, or it goes up to its place, 135 for each step of the
// third byte. It stays until it is taken away and then lies at its place at once. (583 is what the exe says for the
// lowest place, in pixels of the script.)
bool move228(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    const int row = state.data >> 16 & 0xff;
    if (!on) {
        if (row == 0) image->setPlace(0, 583);
        else image->setPlaceMixed(0, static_cast<float>(row * -135) + 583.0f);
        image->params.color2 = 0;
        return false;
    }
    jumpToEnd(object, state, 9.0f, true);
    const int ms = msOf(state);
    if (row == 0) {
        int x = (state.data >> 8 & 0xff) == 0 ? 100 : -100;
        if (ms >= 150) x = 0;
        else if (ms >= 0) x = left(ms, 150, x, 22500);
        image->setPlaceMixed(static_cast<float>(x) + 0.0f, 583);
        glow(*image, ms >= 150 ? 0 : ms < 0 ? 255 : 255 - static_cast<int>(int64_t{ms} * 255 / 150));
    } else {
        int y = row * -135;
        if (ms < 150) y += ms < 0 ? 135 : left(ms, 150, 135, 22500);
        image->setPlaceMixed(0, static_cast<float>(y) + 583.0f);
    }
    advance(object, state);
    return true;
}

// ---- 229 to 249: pictures that fold in and out in 12 frames ------------------------------------------------------------

enum class Folds : uint8_t {
    InBoth,    // from twice its width and no height to its size: 229 and its like
    InHigh,    // from no height: 233
    OutHigh,   // to no height: 230, 235 and its like
    InWide,    // from no width, after a wait of 12 frames: 234
    None,      // only the glow: 231, 232
};
struct Fold {
    int id;
    Folds folds;
    bool toWhite;      // the glow comes; else it goes
    bool whenPutBack;  // jumps to its end when the picture is put back from its record
    uint32_t after;    // the second colour when it is taken away
};
// LUNARiA.exe 0x1402ee260 (229 ...), 0x1402ee4a0 (230), 0x1402f1090 (231), 0x1402f0f30 (232), 0x1402ee660 (233), 0x1402ee850
// (234), 0x1402eea40 (235 ...).
constexpr Fold kFolds[] = {
    {229, Folds::InBoth, false, true, 0},   {239, Folds::InBoth, false, true, 0},  {241, Folds::InBoth, false, true, 0},  {243, Folds::InBoth, false, true, 0},
    {245, Folds::InBoth, false, true, 0},   {247, Folds::InBoth, false, true, 0},  {230, Folds::OutHigh, true, false, 0xffffffff},
    {231, Folds::None, false, true, 0},     {232, Folds::None, true, false, 0xffffffff},
    {233, Folds::InHigh, false, true, 0},   {234, Folds::InWide, true, true, 0},   {235, Folds::OutHigh, false, true, 0}, {237, Folds::OutHigh, false, true, 0},
    {240, Folds::OutHigh, false, true, 0},  {242, Folds::OutHigh, false, true, 0}, {244, Folds::OutHigh, false, true, 0}, {246, Folds::OutHigh, false, true, 0},
};
bool foldMove(ImageLayer& object, CustomMoveState& state, bool on, const Fold& f) {
    Image* image = scenePicture(object);
    if (!image) return false;
    if (!on) {
        image->params.color2 = f.after;
        switch (f.folds) {
        case Folds::InBoth: zoomBoth(*image, 1000); break;
        case Folds::InHigh: zoomY(*image, 1000); break;
        case Folds::OutHigh: zoomY(*image, 0); break;
        case Folds::InWide: zoomX(*image, 1000); break;
        case Folds::None: break;
        }
        return false;
    }
    const float frames = f.folds == Folds::InWide ? 24.0f : 12.0f;
    jumpToEnd(object, state, frames, f.whenPutBack);
    const int ms = msOf(state) - (f.folds == Folds::InWide ? 200 : 0);
    const bool before = ms < 0, behind = ms >= 200;
    if (f.toWhite) glow(*image, before ? 0 : behind ? 255 : 255 - left(ms, 200, 255, 40000));
    else glow(*image, before ? 255 : behind ? 0 : 255 - left(ms, 0, 255, 40000));
    const int rest = before ? 1000 : behind ? 0 : left(ms, 200, 1000, 40000);
    switch (f.folds) {
    case Folds::InBoth: zoomX(*image, rest + 1000), zoomY(*image, 1000 - rest); break;
    case Folds::InHigh: zoomY(*image, 1000 - rest); break;
    case Folds::OutHigh: zoomY(*image, rest); break;
    case Folds::InWide: zoomX(*image, 1000 - rest); break;
    case Folds::None: break;
    }
    return goOnUntil(object, state, frames);
}

// Number 236, LUNARiA.exe 0x1402eec20: after 18 frames it glows and fades for ever, 0.4 s each way with the parameter 1, 1 s
// with 2, not at all with any other.
bool move236(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    jumpToEnd(object, state, 18.0f, true);
    if (clockOf(state) >= 18.0f && (state.data == 1 || state.data == 2))
        glow(*image, wave(clockOf(state) * kMsPerFrame - 300.0f, state.data == 1 ? 400.0f : 1000.0f, 0.0f, 255.0f, 0.0f));
    advance(object, state);
    return true;
}

// Number 238, LUNARiA.exe 0x1402eed50 (list at 0x140494d08): it is pressed to 0.85 and comes back, and rests until 60 frames.
constexpr Key kKeys238[] = {{0, 200, 850, 2}, {200, 400, 1000, 2}};
bool move238(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    if (!on) {
        zoomBoth(*image, 1000);
        return false;
    }
    jumpToEnd(object, state, 60.0f, true);
    const int t = std::max(msOf(state), 0);
    int size = 1000;
    for (const Key& k : kKeys238) {
        if (t < k.start) break;
        size = betweenWhole(t, k.start, k.end, size, k.value, k.easing);
        if (t <= k.end) break;
    }
    zoomBoth(*image, size);
    return goOnUntil(object, state, 60.0f);
}

// Number 248, LUNARiA.exe 0x1402eeee0: it opens in its width about (960, 390) in 1/4 s and comes out of white in 1/2 s.
bool move248(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    if (!on) {
        image->params.color2 = 0;
        zoomX(*image, 1000, 960, 390);
        return false;
    }
    jumpToEnd(object, state, 30.0f, true);
    const int ms = msOf(state);
    zoomX(*image, ms >= 250 ? 1000 : ms < 0 ? 0 : 1000 - left(ms, 250, 4, 250), 960, 390);
    glow(*image, ms >= 500 ? 0 : ms < 0 ? 255 : 255 - left(ms, 0, 255, 250000));
    return goOnUntil(object, state, 30.0f);
}

// Number 249, LUNARiA.exe 0x1402ef170: from 1/4 s on it grows out of (960, 390) in 1/2 s, turning once around it.
bool move249(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    if (!on) {
        zoomBoth(*image, 1000, 960, 390);
        image->turn[2].set(0.0f, 960.0f, 390.0f, 0);
        return false;
    }
    jumpToEnd(object, state, 45.0f, true);
    if (clockOf(state) >= 15.0f) {
        const int ms = msBehind(state, 250);
        zoomBoth(*image, ms >= 500 ? 1000 : ms < 0 ? 0 : 1000 - left(ms, 500, 2, 500), 960, 390);
        const int turn = ms >= 500 ? 0 : ms < 0 ? 3600 : left(ms, 500, 3600, 250000);
        image->turn[2].set(static_cast<float>(turn) / 10.0f, 960.0f, 390.0f, 0);
    }
    return goOnUntil(object, state, 45.0f);
}

// ---- 266, 267 -----------------------------------------------------------------------------------------------------------

// Number 266, LUNARiA.exe 0x1402ef4c0: the picture's alpha swells to 64 and goes again, 7 s each round, from 1/4 s on. The
// parameter is the alpha it had, if not -1: as long as the round is no nearer to that than the picture is now, it keeps or
// gets it.
bool move266(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    int v = 0;
    if (msOf(state) >= 251) {
        const int ms = msBehind(state, 250) % 7000;
        if (ms >= 3500) v = left(ms, 7000, 64, 12250000);
        else if (ms >= 0) v = 64 - left(ms, 3500, 64, 12250000);
    }
    const int had = state.data;
    bool taken = false;
    if (had != -1) {
        const int64_t toRound = int64_t{had} - v, toNow = int64_t{had} - static_cast<int>(image->color[0] >> 24);
        if (std::abs(toNow) <= std::abs(toRound)) {
            taken = true;
            const bool keeps = toNow < 0 ? toRound < 0 : toNow == 0 || toRound > 0;
            if (!keeps) opacity(*image, had);
        }
    }
    if (!taken) opacity(*image, v);
    advance(object, state);
    return true;
}

// Number 267, LUNARiA.exe 0x1402ef6f0: rings that grow and fade every 1.5 s: glowing by the parameter's low byte, from the
// size in its bits 8 to 18 (and 200) to 300 more, about (0, 0), turned as the scene's first picture is ([0x141375120], cut
// to whole degrees).
bool move267(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    const Image* first = object.world().firstPicture ? object.world().firstPicture() : nullptr;
    const int degrees = first ? whole(first->turn[2].angle) : 0;
    glow(*image, state.data & 0xff);
    const int size = state.data >> 8 & 0x7ff;
    const int ms = msOf(state) % 1500;
    int there = 0;
    if (ms >= 750) there = 196 - static_cast<int>(int64_t{ms - 750} * 196 / 750);
    else if (ms >= 0) there = static_cast<int>(int64_t{ms} * 196 / 750);
    opacity(*image, there);
    zoomBoth(*image, ms < 0 ? size + 200 : size + 500 - left(ms, 1500, 300, 2250000), 0, 0);
    image->turn[2].set(static_cast<float>(static_cast<int32_t>(static_cast<uint32_t>(degrees) * 10u)) / 10.0f, 0.0f, 0.0f, 0);
    advance(object, state);
    return true;
}

// ---- 1000 to 1005: with the parameter as the script packs it -----------------------------------------------------------

// Bits 0 to 7 the value to go to, 8 to 15 the one to come from, 16 to 28 the length in frames, 29 and 30 the easing.
struct Packed {
    int to, from, length, easing;  // length in 1/1000 s
    explicit Packed(int32_t data)
        : to(data & 0xff), from(data >> 8 & 0xff), length(whole(static_cast<float>(data >> 16 & 0x1fff) * kMsPerFrame)), easing(data >> 29 & 3) {}
    float frames() const { return framesOf(static_cast<float>(length)); }
    int at(const CustomMoveState& state, int times = 1) const { return betweenWhole(msOf(state), 0, length, from * times, to * times, easing); }
};

// Numbers 1000 (LUNARiA.exe 0x1402f2120) and 1002 (0x1402f1550): the glow. The value it ends with stays; 1000 leaves it alone
// while the scene is being put back.
bool move1000(ImageLayer& object, CustomMoveState& state, bool on, bool alsoWhenPutBack) {
    Image* image = scenePicture(object);
    if (!image) return false;
    const Packed p(state.data);
    if (!on) {
        const MotionFrame& motion = object.services().motion;
        if (alsoWhenPutBack || (!motion.restoring && !motion.rushing)) glow(*image, p.to);
        return false;
    }
    jumpToEnd(object, state, p.frames(), false);
    glow(*image, p.at(state));
    return goOnUntil(object, state, p.frames());
}

// Number 1003, LUNARiA.exe 0x1402f16e0: the glow, there and back for ever.
bool move1003(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    const Packed p(state.data);
    if (p.length == 0) fail("Luca System: custom move 1003 without a length");  // (the exe divides by it and crashes)
    const int ms = msOf(state) % (p.length * 2);
    glow(*image, ms < p.length ? betweenWhole(ms, 0, p.length, p.from, p.to, p.easing) : betweenWhole(ms, p.length, p.length * 2, p.to, p.from, p.easing));
    advance(object, state);
    return true;
}

// Number 1004, LUNARiA.exe 0x1402eb5a0: the picture's sepia level. It makes the sepia's colours grey, the canvas' and the
// script's ([0x140509bbc] on and [0x141567098] on). It never ends by itself.
void greySepia(ImageLayer& object) {
    const SepiaTone grey{0xffffffff, 0, 0x10101};
    if (Canvas* canvas = object.services().canvas) canvas->sepia() = grey;
    if (object.world().scriptSepia) object.world().scriptSepia(grey);
}
bool move1004(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    const Packed p(state.data);
    if (on) jumpToEnd(object, state, p.frames(), true);
    greySepia(object);
    image->sepia = static_cast<uint8_t>(on ? p.at(state) : p.to);
    if (!on) return false;
    advance(object, state);
    return true;
}

// Number 1005, LUNARiA.exe 0x1402eb7b0: the turn about the z axis, in whole degrees, about (0, 0).
bool move1005(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    const Packed p(state.data);
    if (on) jumpToEnd(object, state, p.frames(), true);
    image->turn[2].set(static_cast<float>(on ? p.at(state, 10) : p.to * 10) / 10.0f, 0.0f, 0.0f, 0);
    return on && goOnUntil(object, state, p.frames());
}

// Number 1001, LUNARiA.exe 0x1402eb9f0: shaking, for pictures and layers: the parameter's low byte says how. 1 to 3: for
// ever, both ways alike, and the pad beats for the first 5 s. 100 to 103: once, down and up for `lengthY` ms and across for
// `lengthX`, each at its own pace; 103 as often as the second byte says. The next byte, if not 0, keeps the pad still.
// Any other number holds the third position at 0.
constexpr Key kShake2[] = {{0, 25, -2, 0}, {25, 50, 0, 0}, {50, 75, 2, 0}, {75, 100, 0, 0}};         // 0x140494f18
constexpr Key kShake3[] = {{0, 25, -3, 0}, {25, 50, 0, 0}, {50, 75, 3, 0}, {75, 100, 0, 0}};         // 0x140494ec8
constexpr Key kShake5[] = {{0, 12, -5, 0}, {12, 24, 0, 0}, {24, 36, 5, 0}, {36, 48, 0, 0}};          // 0x140494e48
constexpr Key kAcross5[] = {{0, 17, -5, 0}, {17, 34, 0, 0}, {34, 51, 5, 0}, {51, 68, 0, 0}};         // 0x140495058
constexpr Key kAcross10[] = {{0, 17, -10, 0}, {17, 34, 0, 0}, {34, 51, 10, 0}, {51, 68, 0, 0}};      // 0x140495008
constexpr Key kAcross15[] = {{0, 17, -15, 0}, {17, 34, 0, 0}, {34, 51, 15, 0}, {51, 68, 0, 0}};      // 0x140494f68
constexpr Key kDown5[] = {{0, 30, -5, 0}, {30, 60, 0, 0}, {60, 90, 5, 0}, {90, 120, 0, 0}};          // 0x1404950f8
constexpr Key kDown10[] = {{0, 30, -10, 0}, {30, 60, 0, 0}, {60, 90, 10, 0}, {90, 120, 0, 0}};       // 0x1404950a8
constexpr Key kDown15[] = {{0, 30, -15, 0}, {30, 60, 0, 0}, {60, 90, 15, 0}, {90, 120, 0, 0}};       // 0x140494fb8
bool move1001(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    if (!on) {
        place.put(0.0f, 0.0f);
        padBeatOff(object);
        return false;
    }
    float x = 0.0f, y = 0.0f;
    bool running = true, beats = false;
    const int32_t kind = state.data & 0xff;
    const auto forEver = [&](std::span<const Key> keys, int period) {
        x = y = keyed(keys, std::max(msOf(state) % period, 0)).value;
        beats = msOf(state) < 5000 && !state.flag6;
    };
    const auto once = [&](std::span<const Key> down, float lengthY, std::span<const Key> across, float lengthX, int32_t still) {
        const float ms = clockOf(state) * kMsPerFrame;
        const auto at = [ms](std::span<const Key> keys, double period) { return keyed(keys, std::max(static_cast<int>(std::fmod(static_cast<double>(ms), period)), 0)).value; };
        running = false;
        if (ms < lengthY) y = at(down, 120.0), running = true;
        if (ms < lengthX) x = at(across, 70.0), running = true;
        beats = still == 0;
    };
    switch (kind) {
    case 1: forEver(kShake2, 100); break;
    case 2: forEver(kShake3, 100); break;
    case 3: forEver(kShake5, 50); break;
    case 100: once(kDown5, 240.0f, kAcross5, 140.0f, state.data & 0xff00); break;
    case 101: once(kDown10, 360.0f, kAcross10, 210.0f, state.data & 0xff00); break;
    case 102: once(kDown15, 480.0f, kAcross15, 280.0f, state.data & 0xff00); break;
    case 103: {
        const int times = state.data >> 8 & 0xff;
        once(kDown15, static_cast<float>(times * 120), kAcross15, static_cast<float>(times * 70), state.data & 0xff0000);
        break;
    }
    default: break;
    }
    if (beats) padBeat(object);
    place.put(x, y);
    advance(object, state);
    return running;
}

}  // namespace

// The second part of the table of LUNARiA.exe 0x1402e4bd0.
void addLunariaCustomMoves2(std::map<int, std::shared_ptr<const CustomMove>>& moves) {
    const auto add = [&moves](int id, CustomMove move) { moves[id] = std::make_shared<const CustomMove>(std::move(move)); };
    for (const Glow& g : kGlows) add(g.id, [g](ImageLayer& object, CustomMoveState& state, bool on) { return glowMove(object, state, on, g); });
    for (const Unfold& u : kUnfolds) add(u.id, [u](ImageLayer& object, CustomMoveState& state, bool on) { return unfoldMove(object, state, on, u); });
    for (const Fold& f : kFolds) add(f.id, [f](ImageLayer& object, CustomMoveState& state, bool on) { return foldMove(object, state, on, f); });
    add(221, [](ImageLayer& object, CustomMoveState& state, bool on) { return comesAndGoes(object, state, on, kKeys221, {}); });
    add(222, [](ImageLayer& object, CustomMoveState& state, bool on) { return comesAndGoes(object, state, on, kKeys222, kGlow222); });
    add(223, move223);
    add(224, move224);
    add(228, move228);
    add(236, move236);
    add(238, move238);
    add(248, move248);
    add(249, move249);
    add(265, move265);
    add(266, move266);
    add(267, move267);
    add(1000, [](ImageLayer& object, CustomMoveState& state, bool on) { return move1000(object, state, on, false); });
    add(1001, move1001);
    add(1002, [](ImageLayer& object, CustomMoveState& state, bool on) { return move1000(object, state, on, true); });
    add(1003, move1003);
    add(1004, move1004);
    add(1005, move1005);
}

}  // namespace nyan::luca
