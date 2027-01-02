#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace nyan::luca {

class PadRumble;  // rumble.hpp

// The running movements of pictures and picture layers: what the script's MOVE, SHAKE, ROT, SCALE, ARC, FADE and their
// endless relatives set going. One class for each kind, with the exe's fields and its step for one frame; image_layer.hpp
// puts them together. Nothing here draws or knows about tasks.
//
// Arithmetic is 32-bit float in the exe's order unless a comment says f64. The .cpp has to be compiled with
// -ffp-contract=off: a multiplication and an addition joined into one operation change the last bit.
// Sines and cosines: the exe's own sinf and cosf (Kanon.exe 0x140445c70, 0x140441900) work in f64 and round once, and so
// do the ones here.

// What the exes do differently.
struct MotionRules {
    // The curves of "accelerate" and "decelerate". Kanon.exe 0x1402f3070 sets parabolas, CARTAGRA.exe 0x140355d30 sines.
    enum class Curves : uint8_t { Parabola, Sine };
    // MOVE's kind. Decimal (Kanon.exe): units = easing, tens = 1 or 3 not cut short by skipping, 2 starts again and again.
    // Bits (CARTAGRA.exe): low 4 bits easing, 0x20 not cut short, 0x40 without an end, 0x80 starts again and again.
    enum class MoveKinds : uint8_t { Decimal, Bits };

    // Whole: time goes by in whole frames of 1/60 s, halves of a time are cut to whole frames, and faders, shakes and zooms
    // step in a way of their own (LITBUS_WIN32.exe, motion_whole.cpp).
    enum class Steps : uint8_t { Parts, Whole };

    Steps steps = Steps::Parts;
    Curves curves = Curves::Parabola;
    MoveKinds moveKinds = MoveKinds::Decimal;
    // The scissor's move has curves of its own that halve the length as an integer (Kanon.exe 0x140144300). CARTAGRA.exe
    // 0x1401a0f30 uses the ones of MOVE.
    bool rectOwnCurves = true;
    // An endless turn is so many degrees per 1/60 s; else per frame.
    bool spinByTime = false;
    // While a task holds the scene (TaskRule::HoldsScene), every shake keeps still, the pictures' arcs and waves too, and
    // DELAY does not count down. Else only shakes without an end and the waves stop.
    bool sceneHoldsAll = false;
    // QUAKE's fade-out runs count twice and are part of its runs; else they come on top.
    bool quakeFadesInside = false;
    // While the script waits, any skipping ends a quake, as it does a shake of a fixed length; else only skipping that goes
    // on by itself.
    bool quakeEndsLikeShake = false;
    // Fader: a value set at once, a new rise or fall, or a fall that has waited for the end of a rise, can be cut short
    // again, whatever was set before (CARTAGRA.exe 0x1400308c0, 0x140174520).
    bool newFadesDropKeep = false;

    static MotionRules kanon() { return {}; }
    static MotionRules cartagra();
    static MotionRules air();
    static MotionRules lunaria();
    static MotionRules snowGlobe();
    static MotionRules kousaiToshi();
    static MotionRules littleBusters();
    // LOOPERS.exe: taken from LUNARiA.exe, its nearest neighbour (guess: its code is encrypted, not checked in LOOPERS.exe).
    static MotionRules loopers() { return lunaria(); }
    // SummerPocketsRB.exe: its scripts' MOVE kinds only make sense as bits, and its type information names the same easing
    // functions as CARTAGRA.exe's (Data). The rest is taken from there (guess: its code is encrypted, not checked in
    // SummerPocketsRB.exe).
    static MotionRules summerPockets() { return cartagra(); }
};

// What a step needs to know about the frame: the clock (frame_clock.hpp) and how the player and the script are getting on.
struct MotionFrame {
    double time = 0.0;       // FrameClock::counter(): 1/60 s since the start
    double step = 1.0;       // FrameClock::units(): of this frame
    double firstStep = 1.0;  // FrameClock::unitsPerFrame(): of something that moves for the first time
    double now = 0.0;        // FrameClock::now(): milliseconds, only used to tell one frame from the next

    bool skipping = false;     // Kanon.exe 0x140094f70, CARTAGRA.exe 0x1400ece30
    bool hurrying = false;     // skipping that goes on by itself: 0x140095210, 0x1400ed1c0
    bool swiped = false;       // a step of the swipe that skips wants what is going on finished: [0x140583b10], [0x1405c1dec]
    bool taskForbids = false;  // a started task has TaskRule::NoSkipping: 0x14015eb60, 0x1401bbc80
    bool skipKeyOff = false;   // Ctrl means something else: [0x141075710], [0x141075711]
    bool sceneHeld = false;    // a started task has TaskRule::HoldsScene: 0x14015f130, 0x1401bc280
    bool scriptWaits = false;  // [0x1414dffe8], [0x14165d620] is not 0
    // The script runs without showing anything: [0x1414e0010], [0x14165d648]; 1 to 5 while it does. `quiet`: [0x141119778].
    int replay = 0;
    bool quiet = false;
    // The scenario's state is being put back (a load, going back) [0x1414dffcd], and the script runs quickly to a certain
    // place [0x1414db449].
    bool restoring = false;
    bool rushing = false;

    bool replaying() const { return replay >= 1 && replay <= 5; }
    // The exe always asks "(restoring or rushing) and not rushing".
    bool heldByRestoring() const { return restoring && !rushing; }
    // What cuts a fader short, and its second delay. Kanon.exe 0x1400c4640, 0x1400c4600.
    bool mayCut() const { return !taskForbids && !skipKeyOff && (skipping || replay > 0 || quiet); }
    bool mayHurry() const { return !taskForbids && !skipKeyOff && (hurrying || swiped); }
    // The same with whole steps, where a state that is being put back cuts what the others hold.
    // LITBUS_WIN32.exe 0x437d40, 0x437cf0 (there also [0x8bbf64]: the run to the next choice, which `hurrying` has in it).
    bool cutsWhole() const { return !taskForbids && !skipKeyOff && (skipping || heldByRestoring() || swiped); }
    bool hurriesWhole() const { return !taskForbids && !skipKeyOff && (hurrying || heldByRestoring() || swiped); }
};

// ---- Easing ---------------------------------------------------------------------------------------------------------

// Each gives how much of `length` is done after `t` of it. The caller keeps t below length.
// Faders: 1 accelerate, 2 decelerate, 3 both. Kanon.exe 0x1402f5020, CARTAGRA.exe 0x1403578e0.
float fadeEase(const MotionRules& rules, int kind, float t, float length);
// MOVE. Kanon.exe 0x1402f3c80, CARTAGRA.exe 0x140357810.
float moveEase(const MotionRules& rules, int kind, float t, float length);
// SCALE there and back, the way there only (the way back is even: the exe drops the answer). Kanon.exe 0x1402f3e10, CARTAGRA.exe 0x140356ec0.
float scaleEase(const MotionRules& rules, int kind, float t, float length);
// SCALE one way. Kanon.exe 0x14017c0f0, CARTAGRA.exe 0x1401dbca0.
float scaleOneWayEase(const MotionRules& rules, int kind, float t, float length);
// ROT. Kanon.exe 0x140153160, CARTAGRA.exe 0x1401afeb0.
float turnEase(const MotionRules& rules, int kind, float t, float length);
// MOVE with whole steps, of a picture and of a layer: LITBUS_WIN32.exe in 0x458a30, 0x462ef0.
float pictureMoveEaseWhole(int kind, float t, int frames);
float layerMoveEaseWhole(int kind, float t, float length);
// The scissor's move, Kanon.exe 0x140144300.
float rectEase(const MotionRules& rules, int kind, float t, int frames);

// ---- Faders ---------------------------------------------------------------------------------------------------------

// A value that glides (classes cFadeCore<int> and cFadeCore<float>, 0x90 bytes): positions, alpha, the transition of a
// picture. It holds a value that may change from one to another, and may itself rise from 0 and fall to 0.
template <typename T>
class Fader {
public:
    enum State { Off = 0, Rising = 1, Holding = 2, Falling = 3 };
    static constexpr float kNextStep = -1.0f;  // step(): this frame's step, once a frame
    static constexpr float kNoStep = -2.0f;    // step(): look again, no time passes

    // Slot 7, Kanon.exe 0x140024e10; 0x14003d7d0 is the one that first puts itself into its task's list.
    void reset();
    // At once: what the exe writes out wherever a position is set.
    void put(T value);
    // At once, the way FADE and MCFADE do it: a rise or fall is over, too, and the first step after it is of 1/60 s sharp.
    void putAlpha(T value, const MotionRules& rules);
    // Moves what it holds, and whatever ran ends there.
    void nudge(T by);
    // Slot 8: to a value in so many frames; 0 = at once. Kanon.exe 0x140025a70, 0x140025de0, 0x14003d750.
    void glide(T to, int frames, int easing = 0);
    // Slot 9: the same, not cut short by skipping. Kanon.exe 0x140024e50, 0x140025e30.
    void glideKept(T to, int frames, int easing = 0);
    // Slot 10: there and back, `times` ways in all, not cut short. Kanon.exe 0x140024eb0, 0x140025e90.
    void swing(T to, int frames, int times);
    // To 0; frames below 0: as long as the last time. Kanon.exe 0x140024f10, CARTAGRA.exe 0x14002fef0, where it can be cut
    // short whatever was set before (MotionRules::newFadesDropKeep). The one without rules is Kanon.exe's.
    void fall(int frames, int easing = 0);
    // From 0 to what it holds; 0 frames: it is there. Kanon.exe 0x140119a30.
    void rise(int frames) {
        state = frames == 0 ? Holding : Rising;
        edgeElapsed = 0.0f;
        edgeLength = static_cast<float>(frames);
        easing = 0;
        nextStep_ = 1;
    }
    // CARTAGRA.exe 0x140174520: a fall that still waits is forgotten, and it can be cut short again.
    void rise(int frames, const MotionRules& rules) {
        if (rules.newFadesDropKeep) {
            keep = 0;
            forgetFall();
        }
        rise(frames);
    }
    // Off, with its first step still to come: what a picture that has faded out leaves (Kanon.exe 0x14011a930).
    void switchOff() {
        state = Off;
        delay = secondDelay = edgeElapsed = edgeLength = 0.0f;
        nextStep_ = 1;
    }
    // A fall that waits for the end of a rise does not come any more (CARTAGRA.exe does this with every put()).
    void forgetFall() { askedFall_ = -1, askedEasing_ = 0; }
    // To 0 from all that it holds, from the beginning even where it falls already; not while it still waits to rise. The plain colours
    // of LITBUS_WIN32.exe's scenes, 0x432f40.
    void leave(int frames) {
        if (state == Off || (state == Rising && delay != 0.0f)) return;
        state = Falling;
        edgeElapsed = 0.0f;
        if (frames >= 0) edgeLength = static_cast<float>(frames);
        nextStep_ = 1;
        if (edgeLength == 0.0f) state = Off, delay = secondDelay = 0.0f;
    }
    void fall(int frames, const MotionRules& rules, int easing = 0) {
        if (rules.newFadesDropKeep && (state != Falling || frames == 0)) keep = 0;
        fall(frames, easing);
    }
    // Everything that runs is over. Kanon.exe 0x14003d890.
    void finish();
    // The same with whole steps: a fall is over with its next step only. LITBUS_WIN32.exe 0x45fb20.
    void finishWhole() {
        const bool falling = state == Falling;
        finish();
        if (falling) state = Falling;
    }
    // Slot 11, one frame. `skip`: may skipping cut it (1), not (0), or as skips says (-1). Kanon.exe 0x140024fa0,
    // 0x140025ef0, CARTAGRA.exe 0x14002ff60, 0x1400308c0.
    int step(const MotionFrame& frame, const MotionRules& rules, int skip = -1, float dt = kNextStep);
    // Kanon.exe 0x14003e730.
    T value() const;
    // Whoever asks for its value or state has it take this frame's step first (0x14003e730, 0x140023620, 0x140025480,
    // 0x14003d890), until the picture or layer it belongs to has stepped it once itself (0x14003d650).
    void look(const MotionFrame& frame, const MotionRules& rules) {
        if (stepsWhenRead) step(frame, rules);
    }
    int stepOwn(const MotionFrame& frame, const MotionRules& rules, int skip = -1) {
        stepsWhenRead = false;
        return step(frame, rules, skip);
    }

    bool gliding() const { return length != 0.0f; }
    // Kanon.exe asks this wherever something waits for a fader.
    bool busy() const { return state == Rising || state == Falling || (state == Holding && length != 0.0f); }

    int state = Off;            // +0x30
    T held{};                   // +0x34
    float delay = 0.0f;         // +0x3c
    float secondDelay = 0.0f;   // +0x40: also cut by a swipe, unless `keep`
    bool skips = false;         // +0x50
    int easing = 0;             // +0x5c
    int turns = 0;              // +0x60
    float speed = 0.0f;         // +0x64: of the next step alone, if above 1
    float elapsed = 0.0f;       // +0x68
    float length = 0.0f;        // +0x6c
    float edgeElapsed = 0.0f;   // +0x70: of the rise or fall
    float edgeLength = 0.0f;    // +0x74
    int keep = 0;               // +0x78: 1 = not cut short by skipping
    bool stepsWhenRead = true;  // +0x7c
    T from{}, to{};             // +0x80, +0x84
    bool holdsWhileRestoring = true;  // +0x88: set by the constructors of all that pictures and layers have

private:
    int stepWhole(const MotionFrame& frame, int skip, float dt);

    int nextStep_ = 0;          // +0x38
    double last_ = -1.0;        // +0x48
    int askedFall_ = -1;        // +0x54
    int askedEasing_ = 0;       // +0x58
};
extern template class Fader<int>;
extern template class Fader<float>;

// The two faders of one position.
struct Place {
    Fader<float> x, y;

    void put(float px, float py) { x.put(px), y.put(py); }
    void nudge(float dx, float dy) { x.nudge(dx), y.nudge(dy); }
};

// ---- MOVE -----------------------------------------------------------------------------------------------------------

// One stop of a list of stops. frames < 0: jump there and end.
struct MoveKey {
    float frames = -1.0f;
    float x = 0.0f, y = 0.0f;
    float kind = 0.0f;
};

// What a kind means beside the easing.
struct MoveMode {
    bool cuttable = true;        // skipping ends it
    bool endsInReplay = false;   // so does a replay
    bool runsRestoring = false;  // it goes on while the state is being put back
    bool again = false;          // it starts again and again
    bool waited = true;          // WAIT waits for its end
};
MoveMode moveMode(const MotionRules& rules, int kind);

// One movement of a pair of values (0x30 bytes): a position, or the scissor's corner or size. It shows the start in its
// first frame and the end one frame after the last.
struct Move {
    // What stands in its way in this frame.
    enum class Hold : uint8_t {
        None,
        Delayed,  // the layer's DELAY runs: only the next stop is taken up
        Paused,   // the picture's task is paused: skipping still ends it
    };

    float fromX = 0.0f, fromY = 0.0f;  // +0x00
    float toX = 0.0f, toY = 0.0f;      // +0x08
    std::span<const MoveKey> keys;     // +0x10: the stops still to come
    float elapsed = 0.0f;              // +0x18
    int16_t frames = 0;                // +0x1c: 0 = no movement
    int16_t kind = 0;                  // +0x1e
    float delay = 0.0f;                // +0x20
    int8_t againDelay = 0;             // +0x24: before each new start

    // From where the place is now; below 1 frame at once. startDelay below 0 leaves the delay there is.
    // Kanon.exe 0x140143cc0, CARTAGRA.exe 0x1401a0840.
    void set(Place& place, float x, float y, int inFrames, int startDelay);
    // The same, and a movement without a kind gets the plain one of the bits (1), as CARTAGRA.exe has it: a picture's arc
    // that ends shifts a plain move there, too. Use this one.
    void set(Place& place, const MotionRules& rules, float x, float y, int inFrames, int startDelay);
    // Again and again; 0 frames end such a movement (where it is). Kanon.exe 0x140143e50, CARTAGRA.exe 0x1401a0a40.
    void setAgain(const Place& place, const MotionRules& rules, float x, float y, int inFrames, int pause);
    // The stops, elapsed, frames and kind; the delay stays (exe).
    void clear();
    bool running() const { return frames > 0 || !keys.empty(); }

    // One frame of a position. True when skipping, or a replay, ends it now: its owner puts the end where it belongs.
    // `follows`: the owner follows skipping; `wholePixels`: pictures without smooth positions.
    // Kanon.exe 0x140143f10 (layers), 0x140122940 (pictures), CARTAGRA.exe 0x1401a0b10, 0x14017e180.
    bool step(const MotionFrame& frame, const MotionRules& rules, double dt, bool follows, Hold hold, bool wholePixels, Place& place);

private:
    friend struct RectMove;
    bool wait(const MotionFrame& frame, double& dt);
    bool advance(const MotionFrame& frame, const MotionRules& rules, double dt);
};

// The scissor's two moves: its corner and its size (+0x1110, +0x1140).
struct RectMove {
    Move corner, size;

    // One frame; true when skipping cut one of them short: the exe then finishes the layer's POSITION move, and this one goes
    // on in the next frame. `delayed`: a DELAY runs. Kanon.exe 0x140144300, CARTAGRA.exe 0x1401a0f30.
    bool step(const MotionFrame& frame, const MotionRules& rules, double dt, bool follows, bool delayed, std::array<int16_t, 4>& rect);
};

// ---- ARC, MCARC -----------------------------------------------------------------------------------------------------

// A part of an ellipse as an offset to the position; two for each picture and layer add up.
struct Arc {
    bool forEver = false;      // +0x00
    int8_t keep = 0;           // +0x01: ARC's mode if it is 1 or 3 (not cut short by skipping), else 0
    int8_t stopAtStart = 0;    // +0x02: a ring that ends when it is back at the start; -1 = it is
    int16_t frames = 0;        // +0x04: 0 = none
    float elapsed = 0.0f;      // +0x08
    float from = 0.0f, to = 0.0f;  // +0x0c: degrees
    float x = 0.0f, y = 0.0f;  // +0x14: what it adds now
    float radiusX = 0.0f, radiusY = 0.0f;  // +0x1c
    float pause = 0.0f, pauseLeft = 0.0f;  // +0x24: pictures only, between two rounds

    // The offset after `degrees`, with the exe's push of 0.001 away from 0.
    void place(float degrees);
    // Skipping: the step that follows ends it.
    void cut() {
        if (!keep && !forEver) elapsed = static_cast<float>(frames);
    }
};
using Arcs = std::array<Arc, 2>;

// One frame of a layer's arcs; one that ends is added to the position. In Kanon.exe 0x14013e300.
void stepLayerArcs(Arcs& arcs, const MotionFrame& frame, Place& place);
// Of a picture's: in whole frames, and a move that runs beside it is shifted, too. In Kanon.exe 0x14011a930.
// `skipped`: skipping shows the end of one that may be cut in this frame.
void stepPictureArcs(Arcs& arcs, const MotionFrame& frame, double dt, Move& move, Place& place, bool skipped = true);

// ---- ROT, PEND, MCROT -----------------------------------------------------------------------------------------------

// A turn about one axis (0x58 bytes).
struct Turn {
    float angle = 0.0f, centreX = 0.0f, centreY = 0.0f;        // +0x00: where the turn began
    float to = 0.0f, toCentreX = 0.0f, toCentreY = 0.0f;       // +0x0c
    float elapsed = 0.0f, frames = 0.0f;                       // +0x18
    int easing = 0;                                            // +0x20
    int delay = 0;                                             // +0x24
    float nowAngle = 0.0f, nowCentreX = 0.0f, nowCentreY = 0.0f;  // +0x30: what is drawn, degrees
    int swing = 0;                                             // +0x3c: frames of one swing, 0 = none
    int swingsDone = 0;                                        // +0x40
    int swings = 0;                                            // +0x44: 0 = for ever
    float swingAngle = 0.0f;                                   // +0x48
    float rest = 0.0f;                                         // +0x4c
    bool keep = false;                                         // +0x50
    float spin = 0.0f;                                         // +0x54: endless turn, degrees

    // Kanon.exe 0x1401530f0, CARTAGRA.exe 0x1401afe40.
    void set(float degrees, float cx, float cy, int inFrames);
    // PEND, inlined in a layer's apply (Kanon.exe 0x1401413b0).
    void pend(int inFrames, int count, float amount, bool kept);
    // STOP: a swinging one goes back to its rest angle.
    void stopSwing();
    // Kanon.exe 0x140153160, CARTAGRA.exe 0x1401afeb0.
    void step(const MotionFrame& frame, const MotionRules& rules);
};

// ---- SCALE, SCALECOSSIN ---------------------------------------------------------------------------------------------

// Zooming (0x90 bytes).
struct Zoom {
    // Where the centre is and whether the zoom comes before or after the turns.
    // InPlace, KOUSAI_TOSHI.exe's 0 (its other three are one higher, ImageRules::zoomCentresFromOne): the picture is zoomed about
    // the centre while it still lies at the origin and is brought to its place afterwards.
    enum Centre { BeforeTurn = 0, AfterTurn = 1, Given = 2, InPlace = 3 };

    struct Values {
        float x = 1.0f, y = 1.0f;
        float centreX = 0.0f, centreY = 0.0f;
        bool operator==(const Values&) const = default;
    };
    Values from, to;            // +0x00, +0x10
    float elapsed = 0.0f, frames = 0.0f;  // +0x20
    int easing = 0;             // +0x28
    int delay = 0;              // +0x2c
    int centreMode = BeforeTurn;  // +0x38
    bool used = false;          // +0x3c: set() was called
    bool thereAndBack = false;  // +0x3d
    int8_t keep = 0;            // +0x3e: 1 = not cut short by skipping
    Values now;                 // +0x40
    float breath = 0.0f;        // +0x50: breathing for ever, a quarter of its period
    float swingX = 0.0f, swingY = 0.0f;   // +0x54: SCALECOSSIN, quarter periods
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;  // +0x5c: the two ends of either
    bool withSine = false;      // +0x6c: SCALECOSSIN starts in the middle, not at an end
    float time = 0.0f, limit = 0.0f;      // +0x70
    float quake = 0.0f, quakeScale = 0.0f;  // +0x78: quarter period, size
    int16_t runs = 0, fadeRuns = 0, framesDone = 0, framesAll = 0;  // +0x80

    // `mode` 2 = breathe between the present size and the given one, for ever. Kanon.exe 0x14017beb0, CARTAGRA.exe 0x1401dba60.
    void set(const MotionFrame& frame, float sx, float sy, float cx, float cy, int inFrames, int startDelay, int ease, bool back, int mode);
    // As the exe's rules have it: with whole steps a new way does not begin where the zoom is now (LITBUS_WIN32.exe 0x484990).
    void set(const MotionFrame& frame, const MotionRules& rules, float sx, float sy, float cx, float cy, int inFrames, int startDelay,
             int ease, bool back, int mode) {
        if (rules.steps == MotionRules::Steps::Whole) setWhole(frame, sx, sy, cx, cy, inFrames, startDelay, ease, back, mode);
        else set(frame, sx, sy, cx, cy, inFrames, startDelay, ease, back, mode);
    }
    float vibration = 0.0f;                 // +0x88: the pad's while it quakes
    PadRumble* rumble = nullptr;            // as Shake's

    // Kanon.exe 0x14017cfb0.
    void setQuake(int inFrames, float size, int times, int fade, float cx, float cy, float motor = 0.0f);
    // Kanon.exe 0x14017c0f0, CARTAGRA.exe 0x1401dbca0.
    void step(const MotionFrame& frame, const MotionRules& rules);
    // Its values are all 1.
    bool plain() const { return from.x == 1.0f && to.x == 1.0f && from.y == 1.0f && to.y == 1.0f; }
    bool endless() const { return breath != 0.0f || swingX != 0.0f || swingY != 0.0f; }

private:
    void setWhole(const MotionFrame& frame, float sx, float sy, float cx, float cy, int inFrames, int startDelay, int ease, bool back, int mode);
    void stepWhole(const MotionFrame& frame);
};

// ---- SHAKE, MCSHAKE, QUAKE ------------------------------------------------------------------------------------------

// A shaking offset (0x88 bytes); two for each picture and layer add up. One with a vibration starts the pad's (rumble.hpp).
struct Shake {
    enum State { Off = 0, Timed = 1, TimedUncut = 2, Endless = 3, Quake = 4 };

    float x = 0.0f, y = 0.0f;              // +0x00: what it adds now
    int state = Off;                       // +0x08
    float sizeX = 0.0f, sizeY = 0.0f;      // +0x0c
    float baseX = 0.0f, baseY = 0.0f;      // +0x14
    int length = 0;                        // +0x1c
    float elapsed = 0.0f;                  // +0x20
    float waveTime = 0.0f;                 // +0x24
    int pause = 0;                         // +0x28: Endless, between two runs
    float halfPeriod = 0.0f;               // +0x2c
    float phaseX = 0.0f, phaseY = 0.0f;    // +0x30
    int8_t family = 0;                     // +0x38
    int8_t direction = 0;                  // +0x39: compared, never written (exe)
    float amount = 0.0f;                   // +0x3c: QUAKE's
    int16_t runs = 0, fadeRuns = 0, allRuns = 0;  // +0x40
    float total = 0.0f;                    // +0x48
    bool dying = false;                    // +0x4c
    int dieLength = 0;                     // +0x50
    double dieStart = 0.0;                 // +0x58
    float restX = 0.0f, restY = 0.0f;      // +0x60
    float swings = 0.0f;                   // +0x68
    float vibration = 0.0f;                // +0x6c
    double last = -1.0;                    // +0x70
    double delay = 0.0;                    // +0x78
    int wave = 1;                          // +0x80
    int8_t skipTest = 0;                   // +0x84: 1 = only real skipping ends it, 2 = nothing does
    PadRumble* rumble = nullptr;           // the pad's; whoever makes the picture or layer sets it. May stay nullptr

    // SHAKE. Kanon.exe 0x140154070, CARTAGRA.exe 0x1401b0e40.
    void set(bool uncut, int frames, int count, float sx, float sy, float motor, int waveKind, int startDelay);
    // MCSHAKE: goes on as it is when nothing changes. Kanon.exe 0x140154310, CARTAGRA.exe 0x1401b10a0.
    void setEndless(int frames, int count, float sx, float sy, int pauseFrames, float motor, int waveKind);
    // QUAKE. type: the wave family, + 100 * skipTest; dir 0 to 7 clockwise from up. Kanon.exe 0x140154630, CARTAGRA.exe 0x1401b13d0.
    void setQuake(const MotionRules& rules, int type, int frames, float size, int dir, int times, int fade, float motor);
    // It swings out. Kanon.exe 0x1401544b0, CARTAGRA.exe 0x1401b1250.
    void letDie(const MotionFrame& frame, const MotionRules& rules);
    // Kanon.exe 0x1401545a0, CARTAGRA.exe 0x1401b1340. Does nothing to one that was never set.
    void reset();
    // Kanon.exe 0x140153840, CARTAGRA.exe 0x1401b0620.
    void step(const MotionFrame& frame, const MotionRules& rules);

    // The wave at `t`, about -1 to 1. Kanon.exe 0x140153570, CARTAGRA.exe 0x1401b0350.
    float at(int t, float phase, float half) const;
    bool skipNow(const MotionFrame& frame, const MotionRules& rules) const;
    // WAIT waits for it. Kanon.exe 0x140138de0, CARTAGRA.exe 0x140193fe0.
    bool waited() const { return skipTest != 2 && (state == Timed || (state == Quake && allRuns != 0)); }

private:
    float atWhole(int t, float phase, float half) const;
    void setQuakeWhole(int type, int frames, float size, int dir, int times, int fade);
    void stepWhole(const MotionFrame& frame);
    void dieOut(const MotionFrame& frame, const MotionRules& rules, bool endless);
};

// SHAKELIST: offsets one after the other from a table of the scripts.
struct ShakeList {
    // One entry of a list of SHAKELIST_SET. Its x and y are script pixels there (s16) and screen pixels here:
    // (W * x) / script width, H and height for y, without cutting (Kanon.exe 0x140138c90, 0x140138d20).
    struct Key {
        int16_t frames = 0;
        float x = 0.0f, y = 0.0f;
    };

    float x = 0.0f, y = 0.0f;   // +0x64: what it adds now
    bool active = false;        // its kind 7
    bool again = false;

    float vibration = 0.0f;       // +0x108: with it the pad's follows the size of the shake, which is full at this many pixels
    PadRumble* rumble = nullptr;  // as Shake's

    // The list without its end mark (frames 0). An empty one changes nothing. Kanon.exe 0x140152530, CARTAGRA.exe 0x1401af380.
    void set(std::vector<Key> keys, bool loop, float motor = 0.0f);
    // Kanon.exe 0x140152980, CARTAGRA.exe 0x1401af730.
    void step(const MotionFrame& frame);
    // Kanon.exe 0x1401528c0, 0x140152460.
    void stop();

private:
    void move(const MotionFrame& frame);

    std::vector<Key> keys_;
    size_t next_ = 0;
    bool moving_ = false;
    float elapsed_ = 0.0f;
    int16_t frames_ = 0;
    float fromX_ = 0.0f, fromY_ = 0.0f, toX_ = 0.0f, toY_ = 0.0f;
};

// ---- MCFADE ---------------------------------------------------------------------------------------------------------

// A layer's alpha going up and down for ever (+0xe48). While state is not 0 its fader is the layer's alpha. State 5 is a
// FADE that starts at once and is not cut short: it gives its fader back when it is done.
struct LayerWave {
    int16_t state = 0;
    int16_t frames = 0;
    int16_t from = 0, to = 0;
    int16_t pause = 0;
    bool runsWhileHeld = false;
    double until = 0.0;   // +0xe60
    Fader<int> fader;     // +0xe68

    // In Kanon.exe 0x14013e300, CARTAGRA.exe 0x14019a350.
    void step(const MotionFrame& frame, const MotionRules& rules, Fader<int>& alpha);
};

// A picture's (+0x1364).
struct PictureWave {
    int16_t state = 0;
    int16_t frames = 0;
    int16_t from = 0, to = 0;
    int16_t pause = 0;
    bool runsWhileHeld = false;  // +0x1379
    double time = 0.0;           // +0x1380
    int alpha = 0;               // the fader +0x1388

    // In Kanon.exe 0x14011a930, CARTAGRA.exe 0x140175600.
    void step(const MotionFrame& frame, const MotionRules& rules, double dt);
};

}  // namespace nyan::luca
