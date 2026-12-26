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
#include <cmath>
#include <cstdint>
#include <span>

#include "custom_moves_lunaria_parts.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"

namespace nyan::luca {

namespace {

using namespace lunaria_moves;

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

// Number 4, LUNARiA.exe 0x1402e6de0 (list at 0x140495ac8): as the plain ones, but skipping does not end it.
constexpr Key kKeys4[] = {{0, 100, -50, 2}, {100, 200, 0, 0}};
bool move4(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    settle(object, place.x);
    if (!on) {
        place.y.put(0.0f);
        return false;
    }
    const Keyed k = keyed(kKeys4, keyTimeNow(state));
    place.y.put(k.value);
    advance(object, state);
    return k.running;
}

// The moves that go round until something else is asked: the list's value goes into the x or y of the third position, and
// the clock starts again after `period` frames. They never end by themselves. When they are taken away (`on` false) the
// value goes back to 0, at once or in `fadeFrames` frames, and the clock is left below 0 as the mark that this is under
// way; the move then says "not over" as long as the value is not 0.
// LUNARiA.exe 0x1402e6b60 (number 3), 0x1402e7740 (11), 0x1402e7c50 (13), 0x1402e83d0 (16), 0x1402e88d0 (18).
struct RoundMove {
    int id;
    std::span<const Key> keys;
    double period;
    bool across;         // x instead of y
    bool zeroesOther;    // the other of the two is put to 0 each frame
    int fadeFrames;      // -1: at once
    bool waitsForGlide;  // number 18: while a MOVE moves the picture (slot 7) it does nothing
};
bool roundMove(ImageLayer& object, CustomMoveState& state, bool on, const RoundMove& m) {
    Place& place = object.place[2];
    Fader<float>& moved = m.across ? place.x : place.y;
    const float clock = clockOf(state);
    const float value = keyed(m.keys, keyTimeNow(state)).value;
    if (on) {
        if (m.waitsForGlide && object.gliding()) return true;
        moved.put(value);
        if (m.zeroesOther) (m.across ? place.y : place.x).put(0.0f);
        advanceRound(object, state, m.period);
        return true;
    }
    if (clock >= 0.0f) {
        if (m.fadeFrames < 0) moved.put(0.0f);
        else moved.glide(0.0f, m.fadeFrames, 0);
        setClock(state, static_cast<float>(-object.services().motion.step));
    }
    place.x.stepOwn(object.services().motion, object.services().motionRules);
    place.y.stepOwn(object.services().motion, object.services().motionRules);
    return moved.value() != 0.0f;
}
// Number 3 and 25, list at 0x1404955f8.
constexpr Key kKeys3[] = {{0, 50, 2, 0}, {50, 100, 0, 0}, {100, 150, -2, 0}, {150, 200, 0, 0}};
// Number 11, list at 0x140495948.
constexpr Key kKeys11[] = {{0, 250, 15, 2}, {250, 500, 0, 2}};
// Number 13, list at 0x1404958c8.
constexpr Key kKeys13[] = {{0, 400, 8, 2}, {400, 800, 0, 2}};
// Number 16, list at 0x140495878.
constexpr Key kKeys16[] = {{0, 750, 15, 2}, {750, 1500, 0, 1}, {1500, 2250, -15, 2}, {2250, 3000, 0, 1}};
// Number 18, list at 0x140495798.
constexpr Key kKeys18[] = {{0, 225, 15, 2}, {225, 450, 0, 1}, {450, 675, -15, 2}, {675, 900, 0, 1}};
const RoundMove kRoundMoves[] = {
    {3, kKeys3, 12.0, true, true, -1, false},   {11, kKeys11, 30.0, false, true, 7, false}, {13, kKeys13, 48.0, false, false, 12, false},
    {16, kKeys16, 180.0, true, true, 45, false}, {18, kKeys18, 54.0, true, true, 13, true},
};

// Number 20, LUNARiA.exe 0x1402f1cc0 (the function object's own call): the picture lies turned by 180 degrees about its z
// axis, every frame anew, and never ends. (Turn::set(180, 0, 0, 0) in line.)
bool move20(ImageLayer& object, CustomMoveState&, bool) {
    object.turn[2].set(180.0f, 0.0f, 0.0f, 0);
    return true;
}

// Number 24, LUNARiA.exe 0x1402e9080 (lists at 0x140495698 and 0x140495598): x and y each by a list of its own, 18 frames.
constexpr Key kKeys24x[] = {{0, 30, -5, 2}, {40, 70, -5, 2}, {80, 130, 5, 2}, {160, 210, -5, 2}, {220, 260, 0, 2}};
constexpr Key kKeys24y[] = {{0, 30, 0, 2}, {40, 70, 0, 2}, {60, 80, -2, 2}, {130, 150, -4, 2}, {270, 290, 0, 2}};
bool move24(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    if (!on) {
        place.put(0.0f, 0.0f);
        return false;
    }
    const int t = keyTime(object, state, 18.0f);
    const Keyed x = keyed(kKeys24x, t), y = keyed(kKeys24y, t);
    place.put(x.value, y.value);
    advance(object, state);
    return x.running || y.running;
}

// Number 25, LUNARiA.exe 0x1402e9300: number 20's turn and number 3's shaking across (its list, round in 12 frames); the y
// stays what it shows. It does not ask whether it is being taken away, and never ends.
bool move25(ImageLayer& object, CustomMoveState& state, bool) {
    Place& place = object.place[2];
    object.turn[2].set(180.0f, 0.0f, 0.0f, 0);
    const float value = keyed(kKeys3, keyTimeNow(state)).value;
    settle(object, place.y);
    place.x.put(value);
    advanceRound(object, state, 12.0);
    return true;
}

// Number 26, LUNARiA.exe 0x1402e94d0 (list at 0x140495518): turned by 180 degrees and going down and up, round in 180
// frames. Taken away, the turn is 0 again, and the move is over at once. [0x1404a2c28] = 3000: a clock that large starts
// again at 0.
constexpr Key kKeys26[] = {{0, 1500, 50, 2}, {1500, 3000, 0, 0}};
bool move26(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    if (!on) {
        object.turn[2].set(0.0f, 0.0f, 0.0f, 0);
        settle(object, place.x);
        place.y.put(0.0f);
        return false;
    }
    if (clockOf(state) >= 3000.0f) setClock(state, 0.0f);
    const float value = keyed(kKeys26, keyTimeNow(state)).value;
    settle(object, place.x);
    place.y.put(value);
    object.turn[2].set(180.0f, 0.0f, 0.0f, 0);
    advanceRound(object, state, 180.0);
    return true;
}

// Number 100, LUNARiA.exe 0x1402e9d00: number 5's hop (list at 0x1404954a8, which also says when it is over), and across
// a second list (0x140495418) that starts from 80. Both values are taken times 1920 and divided by it ([0x1404a2c20]).
constexpr Key kKeys100x[] = {{0, 200, 0, 2}, {0, 0, 0, 0}, {0, 200, 10, 2}, {200, 400, 0, 0}, {450, 650, 10, 2}, {650, 850, 0, 0}, {900, 1100, 10, 2}, {1100, 1300, 0, 0}};
bool move100(ImageLayer& object, CustomMoveState& state, bool on) {
    Place& place = object.place[2];
    if (!on) {
        place.put(0.0f, 0.0f);
        return false;
    }
    const int t = keyTime(object, state, 12.0f);
    const Keyed y = keyed(kKeys5, t);
    const float x = keyed(kKeys100x, t, 80).value;
    place.x.put(x * 1920.0f / 1920.0f);
    place.y.put(y.value * 1920.0f / 1920.0f);
    advance(object, state);
    return y.running;
}

// The zooms, LUNARiA.exe 0x1402eaaa0 (number 202), 0x1402ea7e0 (203, 1200), 0x1402ead60 (204), 0x1402eb020 (205),
// 0x1402eb2e0 (206): the picture's scale about the screen's middle by a list that starts from 128 = size 1
// ([0x1404a25d0] = 1/128). Skipping does not end them. Taken away, the size is 1.
bool zoomMove(ImageLayer& object, CustomMoveState& state, bool on, std::span<const Key> keys) {
    if (!on) {
        zoomAboutMiddle(object, 1.0f);
        return false;
    }
    const Keyed k = keyed(keys, keyTimeNow(state), 128);
    zoomAboutMiddle(object, k.value * 0.0078125f);
    advance(object, state);
    return k.running;
}
// Numbers 200, 203 and 1200, list at 0x1404952c8.
constexpr Key kZoom203[] = {{0, 50, 188, 0}, {50, 100, 128, 0}, {100, 150, 188, 0}, {150, 200, 128, 0}, {200, 250, 158, 0}, {250, 300, 128, 0}};
// Numbers 201 and 202, list at 0x1404953c8.
constexpr Key kZoom202[] = {{0, 50, 158, 0}, {50, 100, 128, 0}, {100, 150, 143, 0}, {150, 200, 128, 0}};
// Number 204, list at 0x140495338.
constexpr Key kZoom204[] = {{0, 50, 188, 0}, {50, 100, 128, 0}, {100, 150, 188, 0}, {150, 200, 128, 0}, {200, 250, 188, 0}, {250, 300, 128, 0}, {300, 350, 158, 0}, {350, 400, 128, 0}};
// Number 205, list at 0x1404951d8.
constexpr Key kZoom205[] = {{0, 50, 178, 0},    {50, 100, 128, 0},  {100, 150, 178, 0}, {150, 200, 128, 0}, {200, 250, 178, 0}, {250, 300, 128, 0}, {300, 350, 178, 0},
                            {350, 400, 128, 0}, {400, 450, 178, 0}, {450, 500, 128, 0}, {500, 550, 160, 0}, {550, 600, 128, 0}, {550, 600, 144, 0}, {600, 650, 128, 0}};
// Number 206, list at 0x140495148.
constexpr Key kZoom206[] = {{0, 35, 188, 0}, {35, 70, 128, 0}, {70, 105, 188, 0}, {105, 140, 128, 0}, {140, 175, 188, 0}, {175, 210, 128, 0}, {210, 245, 158, 0}, {245, 280, 128, 0}};
struct ZoomMove {
    int id;
    std::span<const Key> keys;
};
const ZoomMove kZoomMoves[] = {{202, kZoom202}, {203, kZoom203}, {204, kZoom204}, {205, kZoom205}, {206, kZoom206}, {1200, kZoom203}};

// Numbers 200 and 201, LUNARiA.exe 0x1402e9f80 and 0x1402ea3b0: the zooms of 203 and 202 with the pad's rumble: a beat of
// 20 frames when the move begins and each time its clock passes a multiple of 50 frames ([0x1404a2ab4], [0x1404a28b0]).
// This is the exe's question whether a beat is due in this frame.
bool beatDue(float clock, double step) {
    return clock == 0.0f || static_cast<int>(clock / 50.0f) != static_cast<int>((static_cast<double>(clock) + step) / 50.0);
}
// TODO(pad rumble): the beat itself is not ported, since the pad's rumble record is not there yet (wanted.md: PadRumble;
// LUNARiA.exe's record is 0x1410c85d0). What the exe does at 0x1402ea25f..0x1402ea362 once a beat is due: nothing while
// skipping goes on by itself (0x140094e90), while [0x140599178] is set and 0x1402953d0(0x1416c56a0) says more than 0.2
// (not read what that is), or with the rumble option [0x140516a3c] at 0. Else a running rumble is stopped (0x140057610)
// and a new one starts: 20 frames, no loops, pause 20, also under the system menu, strength 0x140276950(record, 1.0);
// `strengths` (for the option at 3 or more, at 2, at 1) is written into the record first and overwritten by that call.
// When the move is taken away the record is stopped the same way.
void beat(ImageLayer&, const float* /*strengths*/) {}
void beatOff(ImageLayer&) {}
constexpr float kBeat200[] = {1.0f, 0.7f, 0.4f};     // [0x1404a26b8], [0x1404a2678], [0x1404a2630]
constexpr float kBeat201[] = {0.75f, 0.525f, 0.3f};  // [0x1404a268c], [0x1404a2648], [0x1404a2620]
bool beatingZoom(ImageLayer& object, CustomMoveState& state, bool on, std::span<const Key> keys, const float* strengths) {
    if (!on) {
        zoomAboutMiddle(object, 1.0f);
        beatOff(object);
        return false;
    }
    const Keyed k = keyed(keys, keyTimeNow(state), 128);
    zoomAboutMiddle(object, k.value * 0.0078125f);
    if (beatDue(clockOf(state), object.services().motion.step)) beat(object, strengths);
    advance(object, state);
    return k.running;
}

// Number 999, LUNARiA.exe 0x1402f1860 (the function object's own call): the picture's centre, about which it turns and
// is scaled, comes from the command's parameter: x in its low 16 bits, y in the next 16, both with sign. Only for a
// picture of the scene (its layer there, +0xd11, is not below 0); it never ends, and is over at once when taken away.
// TODO(layers): on a layer the exe writes the same two floats to its +0x1108 and +0x110c and asks its +0xd11; what a
// layer has there was not read (guess: no script sets 999 on a layer). A layer gets nothing here.
bool move999(ImageLayer& object, CustomMoveState& state, bool on) {
    Image* picture = dynamic_cast<Image*>(&object);
    if (!on || !picture || picture->inScene.layer < 0) return false;
    picture->centreX[0] = static_cast<float>(static_cast<int16_t>(state.data));
    picture->centreY[0] = static_cast<float>(state.data >> 16);
    advance(object, state);
    return true;
}

}  // namespace

// The table of LUNARiA.exe 0x1402e4bd0, as far as it is ported (see the TODO at the top).
std::map<int, std::shared_ptr<const CustomMove>> lunariaCustomMoves() {
    std::map<int, std::shared_ptr<const CustomMove>> moves;
    // (Number 0 is no move: it ends the one there is. 0x1402e4bd0, case 0.)
    for (const KeyedMove& m : kKeyedMoves)
        moves[m.id] = std::make_shared<const CustomMove>([m](ImageLayer& object, CustomMoveState& state, bool on) { return keyedMove(object, state, on, m.keys, m.frames, m.across); });
    for (const RoundMove& m : kRoundMoves)
        moves[m.id] = std::make_shared<const CustomMove>([m](ImageLayer& object, CustomMoveState& state, bool on) { return roundMove(object, state, on, m); });
    for (const ZoomMove& m : kZoomMoves)
        moves[m.id] = std::make_shared<const CustomMove>([m](ImageLayer& object, CustomMoveState& state, bool on) { return zoomMove(object, state, on, m.keys); });
    moves[4] = std::make_shared<const CustomMove>(move4);
    moves[5] = std::make_shared<const CustomMove>(move5);
    moves[20] = std::make_shared<const CustomMove>(move20);
    moves[24] = std::make_shared<const CustomMove>(move24);
    moves[25] = std::make_shared<const CustomMove>(move25);
    moves[26] = std::make_shared<const CustomMove>(move26);
    moves[100] = std::make_shared<const CustomMove>(move100);
    moves[200] = std::make_shared<const CustomMove>([](ImageLayer& object, CustomMoveState& state, bool on) { return beatingZoom(object, state, on, kZoom203, kBeat200); });
    moves[201] = std::make_shared<const CustomMove>([](ImageLayer& object, CustomMoveState& state, bool on) { return beatingZoom(object, state, on, kZoom202, kBeat201); });
    moves[999] = std::make_shared<const CustomMove>(move999);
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
