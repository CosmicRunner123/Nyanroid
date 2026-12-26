// LUNARiA.exe's own CUSTOMMOVEs: the table in 0x1402e4bd0 makes one function object for each number, 77 in all
// (std::function<bool(cImageLayerBase*, void*, bool, int)>; the last number is the slot, always the first: the layer has
// room for one, +0xef8). Most of them walk a list of keys (time in 1/1000 s, value, easing) and put the value into the
// third part of the position, +0x270.
//
// What a move keeps between frames is the float at +0xf20, counted in frames from 0: CustomMoveState::work holds its bits
// here (Kanon.exe has an int there, +0xcdc, and the same reset to 0 when a move is set: LUNARiA.exe 0x1401346d0).
//
// PORTED SO FAR: see lunariaCustomMoves() at the end. Each was run whole against the exe's body in the interpreter on
// random clocks, steps and skipping (private/tests/luca/custom_moves_game_tests.cpp).
// TODO(custom moves of LUNARiA.exe): the other 63, by number and address of the body:
//   3 0x1402e6b60, 4 0x1402e6de0, 11 0x1402e7740, 13 0x1402e7c50, 16 0x1402e83d0, 18 0x1402e88d0, 24 0x1402e9080,
//   25 0x1402e9300, 26 0x1402e94d0, 100 0x1402e9d00, 200 0x1402e9f80, 201 0x1402ea3b0, 202 0x1402eaaa0,
//   203 and 1200 0x1402ea7e0, 204 0x1402ead60, 205 0x1402eb020, 206 0x1402eb2e0 (and a second function object, see the
//   notes), 221 0x1402ecb10, 222 0x1402ecc90, 223 0x1402ecf10, 224 0x1402eddf0, 225 0x1402ed190, 226 0x1402ed400,
//   227 0x1402ed7b0, 228 0x1402edb60, 229/239/241/243/245/247 0x1402ee260, 230 0x1402ee4a0, 233 0x1402ee660,
//   234 0x1402ee850, 235/237/240/242/244/246 0x1402eea40, 236 0x1402eec20, 238 0x1402eed50, 248 0x1402eeee0,
//   249 0x1402ef170, 266 0x1402ef4c0, 267 0x1402ef6f0, 1000 0x1402f2120, 1001 0x1402eb9f0, 1004 0x1402eb5a0,
//   1005 0x1402eb7b0, and those whose body lies in the function object's own call (their addresses are in
//   private/docs/luca-trace/tasks-effects.md): 20, 231, 232, 250 to 265, 1002, 1003.
// Until then lunariaCustomMoves() leaves these numbers out, and a script that asks for one gets no movement.
//
// LOOPERS' table lies in encrypted code (not checked in LOOPERS.exe); nothing here is used for it.

#include <bit>
#include <cstdint>
#include <span>

#include "nyan/luca/image_layer.hpp"

namespace nyan::luca {

namespace {

// One key of a list: from `start` to `end` (1/1000 s) the value goes from what the last key left to `value`.
struct Key {
    int32_t start, end, value, easing;
};

// LUNARiA.exe 0x140368460: the value at `t` between two keys.
float between(int t, int start, int end, float from, float to, int easing) {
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
// the last value stays; behind the last key the move is over. The first key counts from 0 whatever its `start` says.
Keyed keyed(std::span<const Key> keys, int t) {
    int start = 0, last = 0;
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
float clockOf(const CustomMoveState& state) { return std::bit_cast<float>(state.work); }
void setClock(CustomMoveState& state, float v) { state.work = std::bit_cast<int32_t>(v); }

// The head of every keyed move: skipping jumps to the end (`frames` = the list's length in frames); the place in the list
// for this frame. [0x1404a2a44] = 16.667: frames to 1/1000 s.
int keyTime(ImageLayer& object, CustomMoveState& state, float frames) {
    if (object.services().motion.skipping && clockOf(state) < frames) setClock(state, frames);
    const int t = static_cast<int>(clockOf(state) * 16.667f);
    return t < 0 ? 0 : t;
}

// The tail: the clock goes on by this frame's step, in f64 ([0x141787330]).
void advance(ImageLayer& object, CustomMoveState& state) {
    setClock(state, static_cast<float>(static_cast<double>(clockOf(state)) + object.services().motion.step));
}

// What a fader shows now becomes what it holds (LUNARiA.exe 0x14003faf0, then the writes of put()).
void settle(ImageLayer& object, Fader<float>& fader) {
    fader.look(object.services().motion, object.services().motionRules);
    fader.put(fader.value());
}

// The plain keyed moves: the list's value goes into the y of the third position (or its x), and the other of the two stays
// where it is; when the move ends the value goes to 0. `frames`: the list's length, to which skipping jumps.
// Down: LUNARiA.exe 0x1402e6660 (number 1) and, with other lists, 0x1402e68e0, 0x1402e7220, 0x1402e74b0, 0x1402e79c0,
// 0x1402e7eb0, 0x1402e8640, 0x1402e8b60, 0x1402e97e0, 0x1402e9a70. Across: 0x1402e8140, 0x1402e8df0.
bool keyedMove(ImageLayer& object, CustomMoveState& state, bool on, std::span<const Key> keys, float frames, bool across) {
    Place& place = object.place[2];
    Fader<float>& moved = across ? place.x : place.y;
    settle(object, across ? place.y : place.x);
    if (!on) {
        moved.put(0.0f);
        return false;
    }
    const Keyed k = keyed(keys, keyTime(object, state, frames));
    moved.put(k.value);
    advance(object, state);
    return k.running;
}

// Number 1, LUNARiA.exe 0x1402e6660 (list at 0x140495b28): 20 down in 12 frames, slowing, and back evenly in 12 more.
constexpr Key kKeys1[] = {{0, 200, 20, 2}, {200, 400, 0, 0}};
// Number 2, LUNARiA.exe 0x1402e68e0 (list at 0x140495af8).
constexpr Key kKeys2[] = {{0, 500, 50, 2}, {500, 1000, 0, 0}};
// Number 6, LUNARiA.exe 0x1402e7220 (list at 0x140495a08).
constexpr Key kKeys6[] = {{0, 250, -50, 2}, {250, 500, 0, 1}, {500, 750, -50, 2}, {750, 1000, 0, 1}};
// Number 7, LUNARiA.exe 0x1402e74b0 (list at 0x140495a58).
constexpr Key kKeys7[] = {{0, 100, -50, 2}, {100, 200, 0, 1}, {200, 300, -50, 2}, {300, 400, 0, 1}, {400, 500, -50, 2}, {500, 600, 0, 1}};
// Number 12, LUNARiA.exe 0x1402e79c0 (list at 0x140495978).
constexpr Key kKeys12[] = {{0, 56, 30, 2}, {56, 112, 0, 0}, {112, 168, 30, 2}, {168, 224, 0, 0}, {224, 280, 30, 2}, {280, 336, 0, 0}, {336, 392, 30, 2}, {392, 448, 0, 0}};
// Number 14, LUNARiA.exe 0x1402e7eb0 (list at 0x1404958f8).
constexpr Key kKeys14[] = {{0, 250, 20, 2}, {250, 500, 0, 2}, {500, 750, 20, 2}, {750, 1000, 0, 2}};
// Number 17, LUNARiA.exe 0x1402e8640 (list at 0x140495728).
constexpr Key kKeys17[] = {{0, 266, 30, 1}, {266, 532, -30, 2}, {532, 798, 30, 1}, {798, 1064, -30, 2}, {1064, 1330, 30, 1}, {1330, 1596, 0, 2}};
// Number 19, LUNARiA.exe 0x1402e8b60 (list at 0x1404956f8).
constexpr Key kKeys19[] = {{0, 150, -20, 2}, {150, 300, 0, 0}};
// Number 27, LUNARiA.exe 0x1402e97e0 (list at 0x140495548).
constexpr Key kKeys27[] = {{0, 200, 15, 2}, {200, 400, 0, 0}, {450, 650, 15, 2}, {650, 850, 0, 0}};
// Number 28, LUNARiA.exe 0x1402e9a70 (list at 0x140495438).
constexpr Key kKeys28[] = {{0, 200, 10, 2}, {200, 400, 0, 0}, {450, 650, 10, 2}, {650, 850, 0, 0}, {900, 1100, 10, 2}, {1100, 1300, 0, 0}};
// Number 15, LUNARiA.exe 0x1402e8140 (list at 0x1404957e8).
constexpr Key kKeys15[] = {{0, 75, 7, 0}, {75, 150, 0, 0}, {150, 225, -7, 0}, {225, 300, 0, 0}, {300, 375, 7, 0}, {375, 450, 0, 0}, {450, 525, -7, 0}, {525, 600, 0, 0}};
// Number 21 and 22, LUNARiA.exe 0x1402e8df0 (list at 0x140495648).
constexpr Key kKeys21[] = {{0, 25, 22, 0}, {25, 50, 0, 0}, {50, 75, -22, 0}, {75, 100, 0, 0}};

struct KeyedMove {
    int id;
    std::span<const Key> keys;
    float frames;
    bool across;
};
const KeyedMove kKeyedMoves[] = {
    {1, kKeys1, 24.0f, false},  {2, kKeys2, 60.0f, false},   {6, kKeys6, 60.0f, false},   {7, kKeys7, 36.0f, false},
    {12, kKeys12, 27.0f, false}, {14, kKeys14, 60.0f, false}, {17, kKeys17, 96.0f, false}, {19, kKeys19, 18.0f, false},
    {27, kKeys27, 51.0f, false}, {28, kKeys28, 78.0f, false}, {15, kKeys15, 36.0f, true},  {21, kKeys21, 6.0f, true},
    {22, kKeys21, 6.0f, true},  // (a function object of its own with the body of 21)
};

// Number 5, LUNARiA.exe 0x1402e7040 (list at 0x1404954a8): a hop of 12 frames, up by 25 at once and back in steps. Its x
// goes to 0 while it runs. The value is taken times 1920 and divided by 1920 ([0x1404a2c20] both times).
constexpr Key kKeys5[] = {{0, 20, -25, 0}, {20, 60, -20, 0}, {60, 100, -30, 0}, {100, 140, -20, 0}, {140, 180, -25, 0}, {180, 200, 0, 0}};
bool move5(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    if (!on) {
        settle(object, place.x);
        place.y.put(0.0f);
        return false;
    }
    const Keyed k = keyed(kKeys5, keyTime(object, state, 12.0f));
    place.x.put(0.0f);
    place.y.put(k.value * 1920.0f / 1920.0f);
    advance(object, state);
    return k.running;
}

}  // namespace

// The table of LUNARiA.exe 0x1402e4bd0, as far as it is ported (see the TODO at the top).
std::map<int, std::shared_ptr<const CustomMove>> lunariaCustomMoves() {
    std::map<int, std::shared_ptr<const CustomMove>> moves;
    // (Number 0 is no move: it ends the one there is. 0x1402e4bd0, case 0.)
    for (const KeyedMove& m : kKeyedMoves)
        moves[m.id] = std::make_shared<const CustomMove>([m](ImageLayer& object, CustomMoveState& state, bool on) { return keyedMove(object, state, on, m.keys, m.frames, m.across); });
    moves[5] = std::make_shared<const CustomMove>(move5);
    return moves;
}

// LUNARiA.exe 0x1402e4bd0: which numbers are written into the picture's record of the scene (the i16 at +0x58 of the
// record, or of a layer's), so that a saved game sets them again. Any other number clears what was there.
bool lunariaCustomMoveIsRecorded(int id, int64_t data) {
    switch (id) {
    case 3: case 11: case 13: case 16: case 18: case 20: case 25: case 26:
    case 221: case 222: case 228: case 236:
    case 250: case 251: case 252: case 253: case 254: case 255: case 256: case 257: case 258: case 259: case 260: case 261:
    case 262: case 263: case 264: case 266: case 267:
    case 1003: case 1004: case 1005:
        return true;
    case 1001: return data < 100;
    default: return false;
    }
}

}  // namespace nyan::luca
