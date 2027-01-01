// KOUSAI_TOSHI.exe's own CUSTOMMOVEs: the table in 0x140337aa0 makes one function object for each number. A picture or layer
// has room for two there (80 bytes each, +0xe88; the setter is 0x140173b00): the first moves the second part of the position,
// the second the fourth, which is the number the function objects are made with (1 or 3).
//
// Most walk a list of keys as LUNARiA.exe's do (custom_moves_lunaria.cpp) and have the same pieces in line; KOUSAI_TOSHI.exe
// 0x140343310 is between(), 0x140074170 the same for whole numbers.
//
// Written here: 1 to 18, 999, 1000, 1006, 1008 to 1011, 1014 to 1017, 1019. The game's scripts use none of the others (1001 to
// 1005, 1007, 1012, 1013, 1018); customMove() in commands_scene.cpp tells of them.

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>

#include "custom_moves_lunaria_parts.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/rumble.hpp"

namespace nyan::luca {

namespace {

using namespace lunaria_moves;

// cvttsd2si: what does not fit becomes the smallest int.
int cut(double v) { return v >= -2147483648.0 && v < 2147483648.0 ? static_cast<int>(v) : INT32_MIN; }

constexpr float kMsPerFrame = 16.667f;  // 0x140514aa4

int32_t whole(float v) {
    if (!(v >= -2147483648.0f && v < 2147483648.0f)) return INT32_MIN;
    return static_cast<int32_t>(v);
}
int msOf(const CustomMoveState& state) { return whole(clockOf(state) * kMsPerFrame); }
// Frames (16 bits or fewer) to 1/1000 s, and back (16.666 there).
int msOfFrames(uint32_t frames) { return whole(static_cast<float>(frames) * kMsPerFrame); }
float framesOf(float ms) { return static_cast<float>(whole(ms / 16.666f)); }

// The part of the position this movement has for itself.
Place& partOf(ImageLayer& object, const CustomMoveState& state) { return object.place[&state == &object.custom2 ? 3 : 1]; }

// The picture of the scene it is for (+0xc99 is not negative).
Image* scenePicture(ImageLayer& object) {
    Image* image = dynamic_cast<Image*>(&object);
    return image && image->inScene.layer >= 0 ? image : nullptr;
}

// 0x140074170.
int betweenWhole(int t, int start, int end, int from, int to, int easing) {
    if (end <= t) return to;
    if (t <= start) return from;
    const int64_t length = end - start, passed = t - start, way = to - from;
    if (easing == 0) return static_cast<int>(from + way * passed / length);
    if (easing == 1) return static_cast<int>(way * passed * passed / length / length + from);
    if (easing == 2) return static_cast<int>(to - way * (passed - length) * (passed - length) / length / length);
    return 0;
}

// The second colour is white and this strong (+0x1198).
void glow(Image& image, int v) {
    const uint32_t c = static_cast<uint32_t>(v) << 24 | 0xffffff;
    image.params.color2 = v > 255 ? 0xffffffff : c < 0x1000000 ? 0 : c;
}
// All four corners get the first one's colour with this alpha.
void opacity(Image& image, int v) { image.color.fill(static_cast<uint32_t>(v) << 24 | (image.color[0] & 0xffffff)); }

// The scale is this about a point at once.
void zoomTo(ImageLayer& object, float size, float cx, float cy) {
    zoomAboutMiddle(object, size);
    object.scale.from = object.scale.to = object.scale.now = {size, size, cx, cy};
}

// The scene is being put back or jumped through (0x1416c59f5, 0x1416c0fa1): ending a movement leaves the picture as it is.
bool putBack(const ImageLayer& object) { return object.services().motion.restoring || object.services().motion.rushing; }

// ---- 1 to 9, 17, 18: a list walked once -------------------------------------------------------------------------------

// The value goes into the x or y; the other stays where it is. `frames`: to where skipping jumps.
struct KeyedMove {
    int id;
    std::span<const Key> keys;
    float frames;
    bool across;
};
bool keyedMove(ImageLayer& object, CustomMoveState& state, bool on, const KeyedMove& m) {
    Place& place = partOf(object, state);
    Fader<float>& moved = m.across ? place.x : place.y;
    settle(object, m.across ? place.y : place.x);
    if (!on) {
        moved.put(0.0f);
        return false;
    }
    const Keyed k = keyed(m.keys, keyTime(object, state, m.frames));
    moved.put(k.value);
    advance(object, state);
    return k.running;
}
constexpr Key kKeys1[] = {{0, 200, 30, 2}, {200, 400, 0, 0}};
constexpr Key kKeys2[] = {{0, 150, 30, 2}, {150, 300, 0, 0}, {300, 450, 30, 2}, {450, 600, 0, 0}};
constexpr Key kKeys3[] = {{0, 400, 50, 2}, {400, 800, 0, 0}};
constexpr Key kKeys4[] = {{0, 150, -40, 2}, {150, 300, 0, 0}};
constexpr Key kKeys5[] = {{0, 100, -20, 2}, {100, 200, 0, 0}, {200, 300, -20, 2}, {300, 400, 0, 0}};
constexpr Key kKeys6[] = {{0, 200, 20, 2}, {200, 400, 0, 0}, {400, 600, -20, 2}, {600, 800, 0, 0}};
constexpr Key kKeys7[] = {{0, 50, 15, 2}, {50, 100, 0, 0}, {100, 150, -15, 2}, {150, 200, 0, 0}, {200, 250, 15, 2}, {250, 300, 0, 0}, {300, 350, -15, 2}, {350, 400, 0, 0}};
constexpr Key kKeys17[] = {{0, 100, -30, 2}, {100, 200, 0, 0}, {200, 300, -30, 2}, {300, 400, 0, 0}, {400, 500, -30, 2}, {500, 600, 0, 0}};
constexpr Key kKeys18[] = {{0, 100, -80, 2}, {100, 200, 0, 0}};
constexpr KeyedMove kKeyedMoves[] = {
    {1, kKeys1, 24.0f, false}, {2, kKeys2, 36.0f, false}, {3, kKeys3, 48.0f, false},   {4, kKeys4, 18.0f, false},   {5, kKeys5, 24.0f, false},
    {6, kKeys6, 48.0f, true},  {7, kKeys7, 24.0f, true},  {17, kKeys17, 36.0f, false}, {18, kKeys18, 12.0f, false},
};

// Two lists at once; over when both are.
constexpr Key kKeys8x[] = {{0, 30, 10, 0}, {30, 60, 5, 0}, {60, 90, -10, 0}, {90, 120, -5, 0}, {120, 150, 0, 0}, {150, 180, 0, 0}};
constexpr Key kKeys8y[] = {{0, 30, -10, 0}, {30, 60, 0, 0}, {60, 90, 10, 0}, {90, 120, -10, 0}, {120, 150, 10, 0}, {150, 180, 0, 0}};
constexpr Key kKeys9x[] = {{0, 30, -15, 1}, {30, 60, 0, 2}, {60, 90, 15, 1}, {90, 120, 0, 2}, {120, 150, -5, 1}, {150, 180, 0, 2}, {180, 210, 5, 1}, {210, 240, 0, 2}};
constexpr Key kKeys9y[] = {{0, 120, -20, 2}, {120, 240, 0, 2}};
constexpr Key kKeys16x[] = {{0, 400, 30, 2}, {400, 800, 0, 1}, {800, 1200, -30, 2}, {1200, 1600, 0, 1}};
constexpr Key kKeys16y[] = {{0, 1600, 200, 0}};
constexpr Key kKeys16alpha[] = {{0, 1600, 0, 1}};  // 0x140505fc0, from 255
bool bothWays(ImageLayer& object, CustomMoveState& state, bool on, std::span<const Key> across, std::span<const Key> down, float frames, bool fades) {
    Place& place = partOf(object, state);
    if (!on) {
        place.put(0.0f, 0.0f);
        return false;
    }
    const int t = keyTime(object, state, frames);
    const Keyed x = keyed(across, t), y = keyed(down, t);
    place.put(x.value, y.value);
    if (Image* image = fades ? dynamic_cast<Image*>(&object) : nullptr) opacity(*image, static_cast<int>(keyed(kKeys16alpha, t, 255).value));  // 0x14033b050
    advance(object, state);
    return x.running || y.running;
}

// ---- 10 to 15: round until something else is asked --------------------------------------------------------------------

// Taken away it glides back to 0 in `fade` frames, the clock below 0 as the mark for that.
struct RoundMove {
    int id;
    std::span<const Key> across, down;  // empty: that one is not touched
    double period;
    int fade;
};
bool roundMove(ImageLayer& object, CustomMoveState& state, bool on, const RoundMove& m) {
    Place& place = partOf(object, state);
    const bool x = !m.across.empty(), y = !m.down.empty();
    if (on) {
        if (object.gliding()) return true;
        const int t = keyTimeNow(state);
        if (x) place.x.put(keyed(m.across, t).value);
        if (y) place.y.put(keyed(m.down, t).value);
        advanceRound(object, state, m.period);
        return true;
    }
    if (clockOf(state) >= 0.0f) {
        // Slot 9 of this exe's fader (0x14004e800), which has one function more before it: the one that skipping cuts short.
        if (x) place.x.glide(0.0f, m.fade, 0);
        if (y) place.y.glide(0.0f, m.fade, 0);
        setClock(state, static_cast<float>(-object.services().motion.step));
    }
    place.x.stepOwn(object.services().motion, object.services().motionRules);
    place.y.stepOwn(object.services().motion, object.services().motionRules);
    return (x && place.x.value() != 0.0f) || (y && place.y.value() != 0.0f);
}
constexpr Key kKeys10x[] = {{0, 30, 4, 0}, {30, 60, 2, 0}, {60, 90, -4, 0}, {90, 120, -2, 0}, {120, 150, 0, 0}, {150, 180, 0, 0}};
constexpr Key kKeys10y[] = {{0, 30, -4, 0}, {30, 60, 0, 0}, {60, 90, 4, 0}, {90, 120, -4, 0}, {120, 150, 4, 0}, {150, 180, 0, 0}};
constexpr Key kKeys11[] = {{0, 750, 30, 2}, {800, 1550, 0, 1}, {1550, 2300, -30, 2}, {2350, 3100, 0, 1}};
constexpr Key kKeys12[] = {{0, 750, 15, 2}, {800, 1800, 0, 2}};
constexpr Key kKeys13[] = {{0, 900, -15, 2}, {1800, 2800, 0, 2}};
constexpr Key kKeys14[] = {{0, 1000, 10, 2}, {1000, 2000, 0, 1}, {2000, 3000, -10, 2}, {3000, 4000, 0, 1}};
constexpr Key kKeys15[] = {{0, 250, -30, 2}, {250, 500, 0, 1}};
constexpr RoundMove kRoundMoves[] = {
    {10, kKeys10x, kKeys10y, 10.0, 2}, {11, kKeys11, {}, 186.0, 46}, {12, {}, kKeys12, 138.0, 34},
    {13, {}, kKeys13, 198.0, 49},      {14, {}, kKeys14, 240.0, 60}, {15, {}, kKeys15, 30.0, 7},
};

// ---- 999, 1000, 1006, 1014, 1019: a picture of the scene --------------------------------------------------------------

// 0x140342a30: the picture's centre is x in the low 16 bits and y in the next.
bool move999(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    image->centreX[0] = static_cast<float>(static_cast<int16_t>(state.data));
    image->centreY[0] = static_cast<float>(state.data >> 16);
    advance(object, state);
    return true;
}

// 0x14033b8e0: the glow goes from one value (high 16 bits) to another (low) after a delay, and stays.
bool move1000(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    const int to = static_cast<int16_t>(state.data), from = state.data >> 16;
    if (!on) {
        if (!putBack(object)) glow(*image, to);
        return false;
    }
    const uint32_t how = static_cast<uint32_t>(state.more[0]);
    const int length = msOfFrames(how & 0x1fff), delay = msOfFrames(how >> 13 & 0x1fff);
    if (object.services().motion.skipping && clockOf(state) < framesOf(static_cast<float>(length))) setClock(state, framesOf(static_cast<float>(length)));
    const int ms = msOf(state);
    glow(*image, ms < delay ? from : betweenWhole(ms - delay, 0, length, from, to, static_cast<int>(how >> 26 & 3)));
    advance(object, state);
    return clockOf(state) < framesOf(static_cast<float>(delay + length));
}

// 0x14033ecb0: the picture grows from one size to another (in 1/1000) about a point of it that the third word gives; the point
// counts on a picture 960 wide to its anchor. It stays until it is taken away.
bool move1006(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image || (!on && putBack(object))) return false;
    const int to = static_cast<int16_t>(state.data), from = state.data >> 16;
    float size = static_cast<float>(to);
    if (on) {
        if (state.flag6) {
            state.flag6 = false;
            setClock(state, 0.0f);
        }
        const uint32_t how = static_cast<uint32_t>(state.more[0]);
        const float ms = clockOf(state) * kMsPerFrame, length = static_cast<float>(msOfFrames(how & 0x1fff));
        const float a = static_cast<float>(from), b = static_cast<float>(to);
        if (ms >= length) size = b;
        else if (ms <= 0.0f) size = a;
        else if (const uint32_t easing = how >> 26 & 3; easing == 0) size = (b - a) * ms / length + a;
        else if (easing == 1) size = (b - a) * ms * ms / length / length + a;
        else if (easing == 2) size = b - (b - a) * (ms - length) * (ms - length) / length / length;
        else size = 0.0f;
    }
    float x = 0.0f, y = 0.0f;
    if (state.more[1] != -1) {
        const int cx = static_cast<int16_t>(state.more[1]), cy = state.more[1] >> 16;
        const PicturePlace at = image->texture ? image->texture->place() : PicturePlace{};
        const float part = static_cast<float>(at.anchorX) / 960.0f, grown = part * size / 1000.0f;
        x = (static_cast<float>(at.anchorX) / part - static_cast<float>(cx)) * grown + static_cast<float>(cx - 960);
        y = (static_cast<float>(at.anchorY) / part - static_cast<float>(cy)) * grown + static_cast<float>(cy - 540);
    }
    zoomTo(object, size / 1000.0f, 0.0f, 0.0f);
    object.place[1].put(x, y);
    if (on) advance(object, state);
    return on;
}

// 0x140341170: the alpha breathes between 0 and 64, 7 s a round, 250/1000 s after it began; with a value to start from it
// takes over only when it comes past it.
bool move1014(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = on ? scenePicture(object) : nullptr;
    if (!image) return false;
    int v = 0;
    if (const int ms = msOf(state); ms > 250) {
        const int t = (ms - 250) % 7000;
        const int64_t d = t < 3500 ? t - 3500 : t - 7000;
        const int part = static_cast<int>(d * d * 64 / 12250000);
        v = t < 3500 ? 64 - part : part;
    }
    const int start = state.data;
    if (start == -1) {
        opacity(*image, v);
    } else {
        const int toStart = start - v, left = start - static_cast<int>(image->color[0] >> 24);
        if (std::abs(left) > std::abs(toStart)) opacity(*image, v);
        else if ((left < 0 && toStart >= 0) || (left > 0 && toStart <= 0)) opacity(*image, std::min(start, 255));
    }
    advance(object, state);
    return true;
}

// 0x140340e30: a white picture comes, stays and goes. The exe compares the clock, which counts frames, with 1/1000 s where
// it decides which of the two halves it is in and where skipping jumps to (slip).
bool move1019(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* image = scenePicture(object);
    if (!image) return false;
    const uint32_t first = static_cast<uint32_t>(state.data), second = static_cast<uint32_t>(state.more[0]);
    if (!on) {
        if (!putBack(object)) image->color.fill(second == 0 ? 0xffffffff : 0);
        return false;
    }
    const int delay = msOfFrames(first & 0xffff), in = msOfFrames(first >> 16), hold = msOfFrames(second & 0xffff), out = msOfFrames(second >> 16);
    if (const float stay = static_cast<float>(hold + in + delay); object.services().motion.skipping && clockOf(state) < stay) setClock(state, framesOf(stay));
    const int ms = msOf(state);
    int v = 255;
    if (static_cast<float>(in + delay) <= clockOf(state)) {
        const int goes = hold + in + delay, gone = goes + out;
        if (second != 0 && ms >= goes) v = ms < gone ? 255 - static_cast<int>(static_cast<int64_t>(ms - goes) * 255 / (gone - goes)) : 0;
    } else if (ms < in + delay) {
        v = ms < delay ? 0 : static_cast<int>(static_cast<int64_t>(ms - delay) * 255 / in);
    }
    image->color.fill(static_cast<uint32_t>(std::clamp(v, 0, 255)) << 24 | 0xffffff);
    advance(object, state);
    return clockOf(state) < framesOf(static_cast<float>(hold + out + in + delay));
}

// ---- 1008 to 1011: shaking, for layers, too ---------------------------------------------------------------------------

// Bit 0: for ever; 1 to 16 the length of one in frames; 17 to 21 how many; 22 to 29 how far, which the script's variable 6002
// replaces if it is not 0. The second word's bits 16 to 19: the pad beats with it.
constexpr int kStrengthVariable = 0x1772;
struct ShakeMove {
    bool forEver, runs;
    int period, times, strength;
    float ms;

    ShakeMove(ImageLayer& object, const CustomMoveState& state) {
        const uint32_t how = static_cast<uint32_t>(state.data);
        forEver = how & 1;
        period = msOfFrames(how >> 1 & 0xffff);
        times = how >> 17 & 31;
        strength = how >> 22 & 255;
        if (const auto& variable = object.world().scriptVariable) {
            if (const int given = variable(kStrengthVariable); given != 0) strength = given;
        }
        ms = clockOf(state) * kMsPerFrame;
        runs = forEver;
    }
    // The list's value in the round of this length; 0 behind the last round.
    float at(std::span<const Key> keys, int length) {
        if (!forEver) {
            if (!(static_cast<float>(times * length) > ms)) return 0.0f;
            runs = true;
        }
        return keyed(keys, std::max(static_cast<int>(std::fmod(static_cast<double>(ms), static_cast<double>(length))), 0)).value;
    }
};
// There, back, as far the other way, back.
float swing(ShakeMove& m, int length) {
    const int q = length / 4;
    const Key keys[] = {{0, q, -m.strength, 0}, {q, q * 2, 0, 0}, {q * 2, q * 3, m.strength, 0}, {q * 3, q * 4, 0, 0}};
    return m.at(keys, length);
}
// The strength the exe writes into the record first (a sixteenth of the bits' value, times the player's setting) is
// overwritten by the start's own (0x1402c33b0), so it is without effect.
void beat(ImageLayer& object, const CustomMoveState& state, const ShakeMove& m) {
    if ((static_cast<uint32_t>(state.more[0]) >> 16 & 15) == 0) return;
    PadRumble* rumble = object.shake[0].rumble;
    if (!rumble || rumble->setting == 0) return;
    if (m.forEver ? whole(m.ms) >= 5000 || state.flag6 : rumble->noShakes) return;
    rumble->start(20, 0, 20, 0, true, false);
}
void beatOff(ImageLayer& object) {
    if (PadRumble* rumble = object.shake[0].rumble) rumble->stop();
}
// 0x14033f390 (1008, both ways, x 50/1000 s quicker), 0x14033fae0 (1009, y), 0x140340020 (1010, x).
bool shakeMove(ImageLayer& object, CustomMoveState& state, bool on, bool across, bool down) {
    if (!on) {
        object.customShakeX = object.customShakeY = 0.0f;
        beatOff(object);
        return false;
    }
    ShakeMove m(object, state);
    // 0x140514b14: 50.
    const int quicker = whole(static_cast<float>(static_cast<uint32_t>(state.data) >> 1 & 0xffff) * kMsPerFrame - 50.0f);
    const float x = across ? swing(m, down ? quicker : m.period) : 0.0f;
    const float y = down ? swing(m, m.period) : 0.0f;
    beat(object, state, m);
    object.customShakeX = x * 0.5f;
    object.customShakeY = y * 0.5f;
    advance(object, state);
    return m.runs;
}
// 0x140340560 (1011): it grows and shrinks about the screen's middle.
bool move1011(ImageLayer& object, CustomMoveState& state, bool on) {
    if (!on) {
        zoomTo(object, 1.0f, 0.0f, 0.0f);
        beatOff(object);
        return false;
    }
    ShakeMove m(object, state);
    const int half = m.period / 2;
    const Key keys[] = {{0, half, m.strength / 2, 0}, {half, half * 2, 0, 0}};
    const float v = m.at(keys, m.period);
    beat(object, state, m);
    zoomAboutMiddle(object, v * 0.0078125f + 1.0f);
    advance(object, state);
    return m.runs;
}

// ---- 1015 to 1017 -----------------------------------------------------------------------------------------------------

// 0x1403413c0 (1015, once), 0x140341910 (1016, round): the picture drifts on a way of 7.5 s, its alpha going between 64 and
// 128. The first word: how far, and the 1/1000 s in which it appears; the second: the delay.
bool drift(ImageLayer& object, CustomMoveState& state, bool on, bool round) {
    Place& place = partOf(object, state);
    Image* image = scenePicture(object);
    if (!on || !image) {
        place.put(0.0f, 0.0f);
        // (1016 leaves the alpha alone; the exe writes the corners of a layer, too, where it has none.)
        if (Image* any = dynamic_cast<Image*>(&object); any && !round) any->color.fill((any->color[0] & 0xffffff) | 0x80000000);
        return false;
    }
    const int a = state.data & 0xffff, appears = static_cast<int>(static_cast<uint32_t>(state.data) >> 16), delay = state.more[0] & 0xffff;
    const Key across[] = {{0, 1000, a * 5, 2}, {1000, 3000, a * -10, 0}, {3000, 5000, 0, 1}, {5000, 6000, a * 5, 0}, {6000, 7500, 0, 0}};
    const Key down[] = {{0, 2000, a * -5, 2}, {2000, 2500, a * -2, 0}, {2500, 4500, a * -5, 0}, {4500, 6000, a * 5, 0}, {6000, 7500, 0, 0}};
    if (!round && state.flag6 && clockOf(state) == 0.0f) setClock(state, 450.0f);
    const int ms = msOf(state), t = round ? ms % (delay + 7500) - delay : ms - delay;
    bool runs = true;
    if (t >= 0) {
        const Keyed x = keyed(across, t), y = keyed(down, t);
        place.put(x.value, y.value);
        runs = round || x.running || y.running;
    }
    const int breath = ms % 6000;  // the list at 0x1405169a0
    int v = breath < 0 ? 64 : breath <= 1500 ? betweenWhole(breath, 0, 1500, 64, 128, 1) : betweenWhole(breath, 1500, 3000, 128, 64, 1);
    if (ms < appears) v = v * ms / appears;
    opacity(*image, v);
    advance(object, state);
    return runs;
}

// 0x140341de0 (1017): five beats of a sound, each in a channel of its own.
bool move1017(ImageLayer& object, CustomMoveState& state, bool on) {
    constexpr int kChannels = 5;
    ImageWorld& world = object.world();
    if (!on || !scenePicture(object)) {
        partOf(object, state).put(0.0f, 0.0f);
        for (int i = 0; i < kChannels; ++i) {
            if (world.stopEffect) world.stopEffect(i);
        }
        return false;
    }
    constexpr std::array<float, kChannels> kAt = {48.0019f, 78.0031204f, 156.006241f, 204.00816f, 258.010315f};
    const float before = clockOf(state);
    advance(object, state);
    for (int i = 0; i < kChannels; ++i) {
        if (before < kAt[static_cast<size_t>(i)] && clockOf(state) >= kAt[static_cast<size_t>(i)]) {
            if (world.playEffect) world.playEffect(i, 0x30dda);
            break;
        }
    }
    return true;
}

}  // namespace

// The table of KOUSAI_TOSHI.exe 0x140337aa0.
std::map<int, std::shared_ptr<const CustomMove>> kousaiCustomMoves() {
    std::map<int, std::shared_ptr<const CustomMove>> moves;
    const auto add = [&moves](int id, CustomMove move) { moves[id] = std::make_shared<const CustomMove>(std::move(move)); };
    for (const KeyedMove& m : kKeyedMoves) add(m.id, [m](ImageLayer& o, CustomMoveState& s, bool on) { return keyedMove(o, s, on, m); });
    for (const RoundMove& m : kRoundMoves) add(m.id, [m](ImageLayer& o, CustomMoveState& s, bool on) { return roundMove(o, s, on, m); });
    add(8, [](ImageLayer& o, CustomMoveState& s, bool on) { return bothWays(o, s, on, kKeys8x, kKeys8y, 10.0f, false); });
    add(9, [](ImageLayer& o, CustomMoveState& s, bool on) { return bothWays(o, s, on, kKeys9x, kKeys9y, 14.0f, false); });
    add(16, [](ImageLayer& o, CustomMoveState& s, bool on) { return bothWays(o, s, on, kKeys16x, kKeys16y, 96.0f, true); });
    add(999, move999);
    add(1000, move1000);
    add(1006, move1006);
    add(1008, [](ImageLayer& o, CustomMoveState& s, bool on) { return shakeMove(o, s, on, true, true); });
    add(1009, [](ImageLayer& o, CustomMoveState& s, bool on) { return shakeMove(o, s, on, false, true); });
    add(1010, [](ImageLayer& o, CustomMoveState& s, bool on) { return shakeMove(o, s, on, true, false); });
    add(1011, move1011);
    add(1014, move1014);
    add(1015, [](ImageLayer& o, CustomMoveState& s, bool on) { return drift(o, s, on, false); });
    add(1016, [](ImageLayer& o, CustomMoveState& s, bool on) { return drift(o, s, on, true); });
    add(1017, move1017);
    add(1019, move1019);
    return moves;
}

// In 0x140337aa0, before the function object is made.
bool kousaiRecordsCustomMove(int id, int32_t data, int32_t last, bool ofLayer) {
    if (id >= 1008 && id <= 1011) return data & 1;
    // The others write their number into the list of pictures even for a layer (exe slip): its own record stays empty.
    if (ofLayer) return false;
    if (id == 1001) return last < 0;  // (or in the list at 0x140514e20; no script uses it)
    return (id >= 10 && id <= 15) || id == 999 || (id >= 1003 && id <= 1006) || (id >= 1012 && id <= 1016);
}

// ---- HarmoniaFHD.exe --------------------------------------------------------------------------------------------------

// The table of HarmoniaFHD.exe 0x1402d9f60: three movements beside number 5, which is Kanon.exe's.
void addHarmoniaCustomMoves(std::map<int, std::shared_ptr<const CustomMove>>& moves) {
    const auto add = [&moves](int id, CustomMove move) { moves[id] = std::make_shared<const CustomMove>(std::move(move)); };
    // 0x1402dad20: the second alpha comes in the command's number of frames (0: 3), stays for the 1/1000 s of the script's
    // variable 8002 and goes in those of 8001.
    add(1, [](ImageLayer& object, CustomMoveState& state, bool on) {
        if (!on) return false;
        const ImageWorld& world = object.world();
        const int in = state.data != 0 ? state.data : 3;
        const int stay = world.scriptVariable ? world.scriptVariable(0x1f42) : 0, out = world.scriptVariable ? world.scriptVariable(0x1f41) : 0;
        int v = 200;
        const double t = object.services().motion.time - state.start, goes = static_cast<double>(stay * 60 / 1000 + in);
        if (world.skipsCommands && world.skipsCommands()) v = -1;
        else if (!(t >= static_cast<double>(in))) v = cut(t * 200.0 / static_cast<double>(in));
        else if (t >= goes) v = cut(200.0 - (t - goes) * 200.0 / static_cast<double>(out * 60 / 1000));
        object.alpha2.put(std::max(v, 0));
        return v >= 0;
    });
    // 0x1402dac60, 0x1402dab30: the third part of the position trembles, each time anew when the last way is done.
    add(2, [](ImageLayer& object, CustomMoveState&, bool on) {
        Fader<float>& y = object.place[2].y;
        const auto& random = object.world().random;
        if (on && random && !y.busy()) {
            const int to = random() % 4 - 2, frames = random() % 8 + 2;
            y.glide(static_cast<float>(to), frames, 0);
        }
        return on;
    });
    add(3, [](ImageLayer& object, CustomMoveState&, bool on) {
        Place& place = object.place[2];
        const auto& random = object.world().random;
        if (on && random && !place.y.busy()) {
            const int x = random() % 4 - 2, y = random() % 4 - 2, frames = random() % 8 + 2;
            place.x.glide(static_cast<float>(x) / 1.25f, frames, 0);
            place.y.glide(static_cast<float>(y) / 1.25f, frames, 0);
        }
        return on;
    });
}

}  // namespace nyan::luca
