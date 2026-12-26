// What LUNARiA.exe's custom moves have in line again and again: the lists of keys, the move's clock, and the writes that
// put a value into a fader or the scale. For custom_moves_lunaria.cpp (numbers up to 206, 999) and custom_moves_lunaria2.cpp
// (from 207 on).
#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <span>

#include "nyan/luca/image_layer.hpp"

namespace nyan::luca::lunaria_moves {

// One key of a list: from `start` to `end` (1/1000 s) the value goes from what the last key left to `value`.
struct Key {
    int32_t start, end, value, easing;
};

// LUNARiA.exe 0x140368460: the value at `t` between two keys.
inline float between(int t, int start, int end, float from, float to, int easing) {
    if (t >= end) return to;
    if (t <= start) return from;
    const int length = end - start, passed = t - start;
    if (easing == 0) return (to - from) * static_cast<float>(passed) / static_cast<float>(length) + from;
    if (easing == 1) return (to - from) * static_cast<float>(passed) * static_cast<float>(passed) / static_cast<float>(length) / static_cast<float>(length) + from;
    if (easing == 2) {
        const float back = static_cast<float>(passed - length);
        return to - (to - from) * back * back / static_cast<float>(length) / static_cast<float>(length);
    }
    return 0.0f;
}

struct Keyed {
    float value;
    bool running;
};

// The walk through a list that every keyed move has in line (LUNARiA.exe 0x1402e6660, 0x1402e7040): before a key begins
// the last value stays; behind the last key the move is over. The first key's `start` counts, too (222).
// `first`: the value before the first key (128 for the zooms, 80 for one list of number 100).
inline Keyed keyed(std::span<const Key> keys, int t, int first = 0) {
    int start = keys.empty() ? 0 : keys[0].start, last = first;
    for (size_t i = 0; i < keys.size(); ++i) {
        const Key& k = keys[i];
        if (t < start) return {static_cast<float>(last), true};
        if (t <= k.end) return {between(t, start, k.end, static_cast<float>(last), static_cast<float>(k.value), k.easing), true};
        last = k.value;
        if (i + 1 < keys.size()) start = keys[i + 1].start;
    }
    return {static_cast<float>(last), false};
}

// The move's own clock: frames since it was set, as a float (+0xf20).
inline float clockOf(const CustomMoveState& state) { return std::bit_cast<float>(state.work); }
inline void setClock(CustomMoveState& state, float v) { state.work = std::bit_cast<int32_t>(v); }

// The place in the list for this frame. [0x1404a2a44] = 16.667: frames to 1/1000 s.
inline int keyTimeNow(const CustomMoveState& state) {
    const int t = static_cast<int>(clockOf(state) * 16.667f);
    return t < 0 ? 0 : t;
}
// The head of the moves that skipping ends: it jumps to the end (`frames` = the list's length in frames).
inline int keyTime(ImageLayer& object, CustomMoveState& state, float frames) {
    if (object.services().motion.skipping && clockOf(state) < frames) setClock(state, frames);
    return keyTimeNow(state);
}

// The tail: the clock goes on by this frame's step, in f64 ([0x141787330]).
inline void advance(ImageLayer& object, CustomMoveState& state) {
    setClock(state, static_cast<float>(static_cast<double>(clockOf(state)) + object.services().motion.step));
}
// The tail of the moves that go round: the same, and back to 0 after `period` frames (fmod, LUNARiA.exe 0x14043f220).
inline void advanceRound(ImageLayer& object, CustomMoveState& state, double period) {
    setClock(state, static_cast<float>(std::fmod(static_cast<double>(clockOf(state)) + object.services().motion.step, period)));
}

// What a fader shows now becomes what it holds (LUNARiA.exe 0x14003faf0, then the writes of put()).
inline void settle(ImageLayer& object, Fader<float>& fader) {
    fader.look(object.services().motion, object.services().motionRules);
    fader.put(fader.value());
}

// The scale is `size` about the screen's middle at once, and nothing of it moves any more (the writes to +0x728..+0x79f
// that LUNARiA.exe 0x1402ea7e0 and its like have in line).
inline void zoomAboutMiddle(ImageLayer& object, float size) {
    Zoom& z = object.scale;
    const float cx = static_cast<float>(object.services().width / 2), cy = static_cast<float>(object.services().height / 2);
    z.from = z.to = z.now = {size, size, cx, cy};
    z.elapsed = z.frames = 0.0f;
    z.used = true, z.thereAndBack = false, z.keep = 0;
    z.breath = z.swingX = z.swingY = 0.0f;
    z.x0 = z.y0 = z.x1 = z.y1 = 0.0f;
    z.time = z.limit = 0.0f;
}

}  // namespace nyan::luca::lunaria_moves
