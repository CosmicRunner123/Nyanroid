#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/rumble.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdlib>
#include <type_traits>
#include <utility>

namespace nyan::luca {
namespace {

constexpr float kPi = 3.14159274f;

float sine(float x) { return static_cast<float>(std::sin(static_cast<double>(x))); }
float cosine(float x) { return static_cast<float>(std::cos(static_cast<double>(x))); }

// (float)(int): the exe cuts most end positions to whole pixels.
// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int, on every processor.
int wholeInt(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
float whole(float v) { return static_cast<float>(wholeInt(v)); }
int16_t toShort(float v) { return static_cast<int16_t>(wholeInt(v)); }

// Time is added in f64 and kept in f32.
float later(float time, double by) { return static_cast<float>(static_cast<double>(time) + by); }

float sineIn(float t, float length) { return (1.0f - std::fabs(sine(((length - t) * kPi) / (length + length)))) * length; }
float sineOut(float t, float length) { return std::fabs(sine((t * kPi) / (length + length))) * length; }
float sineIn3(float t, float length) { return sineIn(sineIn(sineIn(t, length), length), length); }
float sineOut3(float t, float length) { return sineOut(sineOut(sineOut(t, length), length), length); }

float accelerate(const MotionRules& rules, float t, float length) {
    if (rules.curves == MotionRules::Curves::Sine) return sineIn(t, length);
    return (((t * t) / length) / length) * length;
}

float decelerate(const MotionRules& rules, float t, float length) {
    if (rules.curves == MotionRules::Curves::Sine) return sineOut(t, length);
    return (1.0f - (((t - length) * (t - length)) / length) / length) * length;
}

float slowFastSlow(const MotionRules& rules, float t, float half) {
    return t < half ? accelerate(rules, t, half) : decelerate(rules, t - half, half) + half;
}

float fastSlowFast(const MotionRules& rules, float t, float half) {
    return t < half ? decelerate(rules, t, half) : accelerate(rules, t - half, half) + half;
}

// Two that are parabolas in every exe and divide by a length cut to whole frames.
float squareIn(float t, float divisor, float length) { return (t / divisor) * (t / divisor) * length; }
float squareOut(float t, float divisor, float length) {
    const float left = (divisor - t) / divisor;
    return (1.0f - left * left) * length;
}

float mix(float from, float to, float done, float length) { return ((to - from) * done) / length + from; }

}  // namespace

MotionRules MotionRules::cartagra() {
    MotionRules rules;
    rules.curves = Curves::Sine;
    rules.moveKinds = MoveKinds::Bits;
    rules.rectOwnCurves = false;
    rules.spinByTime = true;
    rules.sceneHoldsAll = true;
    rules.quakeFadesInside = true;
    rules.quakeEndsLikeShake = true;
    rules.newFadesDropKeep = true;
    return rules;
}

// Both compared with the exe's own functions on random inputs (tests/luca/motion_tests.cpp has some of the answers).
MotionRules MotionRules::air() {
    MotionRules rules;
    rules.spinByTime = true;
    return rules;
}

MotionRules MotionRules::lunaria() { return {}; }

// planetarian_SnowGlobe.exe: MOVE's kinds are bits, yet the curves are parabolas (0x1402fc6a0). A scissor goes by MOVE's (0x14014bb10),
// a turn by the time (0x14015bf90), a quake's fading runs come on top (0x14015d480) and any skipping ends it (0x14015c6f0), and the
// faders forget that they were not to be cut short (0x140027420, 0x14011f600). A scene that is held does not stop everything.
MotionRules MotionRules::snowGlobe() {
    MotionRules rules;
    rules.moveKinds = MoveKinds::Bits;
    rules.rectOwnCurves = false;
    rules.spinByTime = true;
    rules.quakeEndsLikeShake = true;
    rules.newFadesDropKeep = true;
    return rules;
}

// KOUSAI_TOSHI.exe, the same in its own functions: 0x140333440, 0x14017f4a0, 0x14018e530, 0x14018fab0, 0x14018ecf0, 0x14004df60.
MotionRules MotionRules::kousaiToshi() { return snowGlobe(); }

// ---- Easing ---------------------------------------------------------------------------------------------------------

float fadeEase(const MotionRules& rules, int kind, float t, float length) {
    switch (kind) {
        case 1: return accelerate(rules, t, length);
        case 2: return decelerate(rules, t, length);
        case 3: return slowFastSlow(rules, t, length * 0.5f);
        default: return t;
    }
}

float moveEase(const MotionRules& rules, int kind, float t, float length) {
    if (rules.moveKinds == MotionRules::MoveKinds::Bits) {
        switch (kind & 0xf) {
            case 2: return accelerate(rules, t, length);
            case 3: return decelerate(rules, t, length);
            default: return t;
        }
    }
    switch (kind % 10) {
        case 1: return accelerate(rules, t, length);
        case 2: return decelerate(rules, t, length);
        case 3:
        case 7: return slowFastSlow(rules, t, length * 0.5f);
        case 4: return squareIn(t, whole(length), length);
        case 5: return squareOut(t, whole(length), length);
        case 6: return fastSlowFast(rules, t, length * 0.5f);
        default: return t;
    }
}

float scaleEase(const MotionRules& rules, int kind, float t, float length) {
    switch (kind) {
        case 1: return accelerate(rules, t, length);
        case 2: return decelerate(rules, t, length);
        case 3: return sineIn3(t, length);
        case 4: return sineOut3(t, length);
        case 6:
        case 10: return slowFastSlow(rules, t, length * 0.5f);
        case 7: {
            const float half = length * 0.5f;
            return t < half ? squareIn(t, whole(half), half) : squareOut(t - half, whole(half), half) + half;
        }
        default: return t;
    }
}

float scaleOneWayEase(const MotionRules& rules, int kind, float t, float length) {
    switch (kind) {
        case 1: return accelerate(rules, t, length);
        case 2: return decelerate(rules, t, length);
        case 3: return sineIn3(t, length);
        case 4: return sineOut3(t, length);
        case 6: return fastSlowFast(rules, t, length * 0.5f);
        case 7:
        case 10: return slowFastSlow(rules, t, length * 0.5f);
        default: return t;
    }
}

float turnEase(const MotionRules& rules, int kind, float t, float length) {
    const bool sines = rules.curves == MotionRules::Curves::Sine;
    if (kind == 1) return sines ? sineIn3(t, length) : accelerate(rules, t, length);
    if (kind == 2) return sines ? sineOut3(t, length) : decelerate(rules, t, length);
    return t;
}

float rectEase(const MotionRules& rules, int kind, float t, int frames) {
    const float length = static_cast<float>(frames);
    if (!rules.rectOwnCurves) return moveEase(rules, kind, t, length);
    const float half = static_cast<float>(frames / 2);
    switch (kind % 10) {
        case 1: return accelerate(rules, t, length);
        case 2: return decelerate(rules, t, length);
        case 3:
        case 7: return slowFastSlow(rules, t, half);
        case 4: return squareIn(t, length, length);
        case 5: return squareOut(t, length, length);
        case 6: return fastSlowFast(rules, t, half);
        default: return t;
    }
}

// ---- Faders ---------------------------------------------------------------------------------------------------------

template <typename T>
void Fader<T>::reset() {
    state = Off;
    held = from = to = T{};
    delay = secondDelay = 0.0f;
    easing = turns = keep = 0;
    speed = elapsed = length = edgeElapsed = edgeLength = 0.0f;
    nextStep_ = 0;
    last_ = -1.0;
    askedFall_ = -1;
    askedEasing_ = 0;
}

template <typename T>
void Fader<T>::put(T value) {
    held = value;
    state = Holding;
    delay = secondDelay = 0.0f;
    elapsed = length = 0.0f;
    from = to = T{};
}

template <typename T>
void Fader<T>::putAlpha(T value, const MotionRules& rules) {
    put(value);
    easing = 0;
    edgeElapsed = edgeLength = 0.0f;
    nextStep_ = 1;
    if (rules.newFadesDropKeep) {
        keep = 0;
        askedFall_ = -1;
        askedEasing_ = 0;
    }
}

template <typename T>
void Fader<T>::nudge(T by) {
    held = by + held;
    state = Holding;
    elapsed = length = 0.0f;
    from = to = T{};
}

template <typename T>
void Fader<T>::glide(T target, int frames, int ease) {
    if (state == Off) state = Holding;
    if (frames != 0) {
        from = held;
        to = target;
        elapsed = 0.0f;
        easing = ease;
        length = static_cast<float>(frames);
    } else {
        held = target;
        length = 0.0f;
    }
    turns = 0;
}

template <typename T>
void Fader<T>::glideKept(T target, int frames, int ease) {
    glide(target, frames, ease);
    if (frames != 0) keep = 1;
}

template <typename T>
void Fader<T>::swing(T target, int frames, int times) {
    if (state == Off) state = Holding;
    if (frames == 0) {
        held = target;
        length = 0.0f;
        return;
    }
    from = held;
    to = target;
    elapsed = 0.0f;
    easing = 0;
    length = static_cast<float>(frames);
    turns = times > 1 ? times - 1 : 0;
    keep = 1;
}

template <typename T>
void Fader<T>::fall(int frames, int ease) {
    if (state == Rising) {
        askedFall_ = frames;
        askedEasing_ = ease;
        return;
    }
    if (state == Falling) {
        if (frames != 0) return;
        edgeLength = 0.0f;
    } else if (frames >= 0) {
        edgeLength = static_cast<float>(frames);
    }
    state = Falling;
    edgeElapsed = 0.0f;
    nextStep_ = 1;
    if (edgeLength == 0.0f) state = Off;
    easing = ease;
}

template <typename T>
void Fader<T>::finish() {
    delay = secondDelay = 0.0f;
    if (state == Off) return;
    if (state != Holding) edgeElapsed = edgeLength = 0.0f;
    if (state == Falling) {
        state = Off;
        return;
    }
    state = Holding;
    if (length != 0.0f && turns == 0) {
        held = to;
        length = 0.0f;
    }
}

template <typename T>
int Fader<T>::step(const MotionFrame& frame, const MotionRules& rules, int skip, float dt) {
    if (rules.steps == MotionRules::Steps::Whole) return stepWhole(frame, skip, dt);
    if (dt == kNoStep) {
        dt = 0.0f;
    } else {
        if (dt < 0.0f) dt = static_cast<float>(nextStep_);
        if (last_ == frame.time) return state;
        if (dt == 0.0f) dt = static_cast<float>(frame.step);
    }
    nextStep_ = 0;
    if (speed > 1.0f) dt *= speed;
    speed = 0.0f;
    last_ = frame.time;
    const bool follows = skip == -1 ? skips : skip != 0;

    // True while it still has to wait.
    const auto waits = [dt](float& left, bool cut) {
        if (left == 0.0f) return false;
        left -= dt;
        if (left > 0.0f && !cut) return true;
        left = 0.0f;
        return false;
    };

    if (state == Rising || state == Falling) {
        if (waits(secondDelay, keep != 1 && follows && frame.mayHurry())) return state;
        if (waits(delay, follows && frame.mayCut())) return state;
        if (holdsWhileRestoring && frame.heldByRestoring()) return state;
        edgeElapsed += edgeElapsed == 0.0f ? static_cast<float>(frame.firstStep) : dt;
        if (follows && keep != 1 && frame.mayCut()) edgeElapsed = edgeLength;
        if (edgeLength <= edgeElapsed) {
            edgeElapsed = edgeLength = 0.0f;
            if (++state > Falling) {
                state = Off;
                delay = 0.0f;
            }
        }
    }
    if (state != Holding) return state;

    if (askedFall_ >= 0) {
        // Its first step is in the next frame.
        const int frames = std::exchange(askedFall_, -1);
        fall(frames, std::exchange(askedEasing_, 0));
        if (rules.newFadesDropKeep) keep = 0;
        return state;
    }
    if (length == 0.0f) return state;
    if (waits(secondDelay, follows && frame.mayHurry())) return state;
    if (waits(delay, follows && frame.mayCut())) return state;
    elapsed += dt;
    if (follows && keep == 0 && frame.mayCut()) elapsed = length;
    if (turns != 0 && length <= elapsed) {
        std::swap(from, to);
        --turns;
        elapsed = follows && frame.mayCut() ? length : 0.0f;
    }
    if (length <= elapsed) {
        held = to;
        length = 0.0f;
        keep = 0;
        return state;
    }
    const float done = fadeEase(rules, easing, elapsed, length);
    if constexpr (std::is_same_v<T, int>) {
        held = static_cast<int>((static_cast<float>(to - from) * done) / length + static_cast<float>(from));
    } else {
        held = mix(from, to, done, length);
    }
    return state;
}

template <typename T>
T Fader<T>::value() const {
    const float v = static_cast<float>(held);
    switch (state) {
        case Rising: return edgeLength == 0.0f ? held : static_cast<T>((edgeElapsed * v) / edgeLength);
        case Holding: return held;
        case Falling: return edgeLength == 0.0f ? held : static_cast<T>(v - (v * edgeElapsed) / edgeLength);
        default: return T{};
    }
}

template class Fader<int>;
template class Fader<float>;

// ---- MOVE -----------------------------------------------------------------------------------------------------------

MoveMode moveMode(const MotionRules& rules, int kind) {
    MoveMode mode;
    if (rules.moveKinds == MotionRules::MoveKinds::Bits) {
        mode.cuttable = (kind & 0xe0) == 0;
        mode.endsInReplay = (kind & 0x60) != 0;
        mode.runsRestoring = (kind & 0xa0) != 0;
        mode.again = (kind & 0x80) != 0;
        mode.waited = (kind & 0xa0) == 0;
    } else {
        mode.cuttable = kind / 10 == 0;
        mode.endsInReplay = (kind >= 10 && kind < 20) || (kind >= 30 && kind < 40);
        mode.runsRestoring = kind / 10 != 0;
        mode.again = kind >= 20 && kind < 30;
        mode.waited = kind < 10;
    }
    return mode;
}

void Move::set(Place& place, float x, float y, int inFrames, int startDelay) {
    if (inFrames < 1) {
        place.put(x, y);
        return;
    }
    fromX = place.x.value();
    fromY = place.y.value();
    toX = x;
    toY = y;
    elapsed = 0.0f;
    frames = static_cast<int16_t>(inFrames);
    if (startDelay >= 0) delay = static_cast<float>(startDelay);
}

void Move::set(Place& place, const MotionRules& rules, float x, float y, int inFrames, int startDelay) {
    set(place, x, y, inFrames, startDelay);
    if (inFrames >= 1 && kind == 0 && rules.moveKinds == MotionRules::MoveKinds::Bits) kind = 1;
}

void Move::setAgain(const Place& place, const MotionRules& rules, float x, float y, int inFrames, int pause) {
    const int16_t again = rules.moveKinds == MotionRules::MoveKinds::Bits ? 0x80 : 20;
    if (inFrames == 0) {
        if (kind != again) return;
        elapsed = 0.0f;
        frames = kind = 0;
        delay = 0.0f;
        againDelay = 0;
        return;
    }
    kind = again;
    elapsed = 0.0f;
    frames = static_cast<int16_t>(inFrames);
    fromX = place.x.value();
    fromY = place.y.value();
    toX = x;
    toY = y;
    againDelay = static_cast<int8_t>(pause);
}

void Move::clear() {
    keys = {};
    elapsed = 0.0f;
    frames = kind = 0;
}

bool Move::wait(const MotionFrame& frame, double& dt) {
    if (delay > 0.0f && !frame.heldByRestoring()) {
        const double left = delay;
        delay = static_cast<float>(left - dt);
        if (delay > 0.0f) return true;
        delay = 0.0f;
        dt = std::max(0.0, dt - left);
    }
    return dt == 0.0;
}

bool Move::advance(const MotionFrame& frame, const MotionRules& rules, double dt) {
    if (frame.heldByRestoring() && !moveMode(rules, kind).runsRestoring) return false;
    elapsed = later(elapsed, dt);
    if (elapsed <= static_cast<float>(frames)) return false;
    elapsed = 0.0f;
    return true;
}

bool Move::step(const MotionFrame& frame, const MotionRules& rules, double dt, bool follows, Hold hold, bool wholePixels, Place& place) {
    if (frames == 0 && !keys.empty()) {
        const MoveKey key = keys.front();
        if (key.frames < 0.0f) {
            place.put(key.x, key.y);
            keys = {};
        } else {
            set(place, rules, key.x, key.y, static_cast<int>(key.frames), -1);
            kind = toShort(key.kind);
            keys = keys.subspan(1);
        }
    }
    if (frames <= 0 || hold == Hold::Delayed) return false;
    const MoveMode mode = moveMode(rules, kind);
    if ((mode.cuttable && !frame.taskForbids && follows && frame.skipping) || (mode.endsInReplay && frame.replaying())) return true;
    if (hold == Hold::Paused || wait(frame, dt)) return false;

    const float length = static_cast<float>(frames);
    const float done = moveEase(rules, kind, elapsed, length);
    place.put(mix(fromX, toX, done, length), mix(fromY, toY, done, length));
    if (wholePixels) place.put(whole(place.x.held), whole(place.y.held));
    if (!advance(frame, rules, dt)) return false;
    if (mode.again) {
        place.put(whole(fromX), whole(fromY));
        delay = static_cast<float>(againDelay);
    } else {
        place.put(whole(toX), whole(toY));
        frames = kind = 0;
    }
    return false;
}

bool RectMove::step(const MotionFrame& frame, const MotionRules& rules, double dt, bool follows, bool delayed, std::array<int16_t, 4>& rect) {
    bool cut = false;
    for (int part = 0; part < 2; ++part) {
        Move& move = part == 0 ? corner : size;
        const auto put = [&rect, part](float a, float b) {
            rect[static_cast<size_t>(part * 2)] = toShort(a);
            rect[static_cast<size_t>(part * 2 + 1)] = toShort(b);
        };
        if (move.elapsed == 0.0f && !move.keys.empty()) {
            // The exe reads the stop's frames and x as the two values.
            put(move.keys.front().frames, move.keys.front().x);
            move.keys = {};
        }
        if (move.frames <= 0 || delayed) continue;
        const MoveMode mode = moveMode(rules, move.kind);
        if ((mode.cuttable && !frame.taskForbids && follows && frame.skipping) ||
            (!rules.rectOwnCurves && mode.endsInReplay && frame.replaying())) {
            cut = true;
            continue;
        }
        double left = dt;
        if (move.wait(frame, left)) continue;
        const float length = static_cast<float>(move.frames);
        const float done = rectEase(rules, move.kind, move.elapsed, move.frames);
        put(mix(move.fromX, move.toX, done, length), mix(move.fromY, move.toY, done, length));
        if (!move.advance(frame, rules, left)) continue;
        if (mode.again) {
            put(move.fromX, move.fromY);
            move.delay = static_cast<float>(move.againDelay);
        } else {
            put(move.toX, move.toY);
            move.frames = move.kind = 0;
            // One that ran on while the state was being put back leaves its delay behind in CARTAGRA.exe.
            if (rules.rectOwnCurves) move.delay = 0.0f;
        }
    }
    return cut;
}

// ---- ARC, MCARC -----------------------------------------------------------------------------------------------------

void Arc::place(float degrees) {
    const auto away = [](float v) { return v < 0.0f ? v - 0.001f : v > 0.0f ? v + 0.001f : v; };
    const float start = (from * kPi) / 180.0f;
    const float now = (degrees * kPi) / 180.0f;
    x = away(cosine(now) * radiusX - cosine(start) * radiusX);
    y = away(sine(start) * radiusY - sine(now) * radiusY);
}

namespace {

// The arc ends: what it added, in whole pixels, stays in the position.
std::pair<float, float> endArc(Arc& arc, Place& place) {
    arc.place(arc.to);
    const std::pair<float, float> offset{whole(arc.x), whole(arc.y)};
    place.nudge(offset.first, offset.second);
    arc.frames = 0;
    arc.x = arc.y = 0.0f;
    arc.stopAtStart = 0;
    return offset;
}

}  // namespace

void stepLayerArcs(Arcs& arcs, const MotionFrame& frame, Place& place) {
    if (frame.rushing) return;
    for (Arc& arc : arcs) {
        if (arc.frames == 0) continue;
        const float length = static_cast<float>(arc.frames);
        arc.elapsed = later(arc.elapsed, frame.step);
        const float t = arc.elapsed < length ? arc.elapsed : length;
        arc.place(mix(arc.from, arc.to, t, length));
        if (arc.stopAtStart != 0 && static_cast<int>(arc.x) == 0 && static_cast<int>(arc.y) == 0) {
            arc.forEver = false;
            arc.elapsed = length;
        }
        if (arc.elapsed < length) continue;
        if (arc.forEver) {
            arc.elapsed -= length;
        } else {
            endArc(arc, place);
        }
    }
}

void stepPictureArcs(Arcs& arcs, const MotionFrame& frame, double dt, Move& move, Place& place, bool skipped) {
    for (Arc& arc : arcs) {
        if (arc.pauseLeft != 0.0f) arc.pauseLeft = std::max(0.0f, static_cast<float>(static_cast<double>(arc.pauseLeft) - dt));
    }
    if (frame.rushing) return;
    for (Arc& arc : arcs) {
        if (arc.frames == 0 || arc.pauseLeft != 0.0f) continue;
        arc.elapsed = later(arc.elapsed, dt);
        int t = static_cast<int>(arc.elapsed);
        if (t > arc.frames || (skipped && !arc.keep && !arc.forEver && frame.skipping)) t = arc.frames;
        arc.place(((arc.to - arc.from) * static_cast<float>(t)) / static_cast<float>(arc.frames) + arc.from);
        if (arc.stopAtStart != 0 && std::fabs(arc.x) < 0.1f && std::fabs(arc.y) < 0.1f) {
            // Of both (exe).
            for (Arc& each : arcs) each.stopAtStart = -1;
        }
    }
    for (Arc& arc : arcs) {
        if (arc.frames == 0 || arc.pauseLeft != 0.0f) continue;
        const float length = static_cast<float>(arc.frames);
        if (arc.forEver && arc.stopAtStart == 0) {
            if (arc.elapsed >= length) {
                arc.elapsed -= length;
                arc.pauseLeft = arc.pause;
            }
        } else if (arc.elapsed >= length || arc.stopAtStart < 0) {
            const auto [dx, dy] = endArc(arc, place);
            if (move.kind != 0) {  // the exe asks the kind, not whether it runs
                move.fromX += dx;
                move.fromY += dy;
                move.toX += dx;
                move.toY += dy;
            }
        }
    }
}

// ---- ROT, PEND, MCROT -----------------------------------------------------------------------------------------------

void Turn::set(float degrees, float cx, float cy, int inFrames) {
    if (swings != 0) {
        angle = rest;
        swings = 0;
    }
    if (inFrames == 0) {
        angle = degrees;
        centreX = cx;
        centreY = cy;
        frames = 0.0f;
    } else {
        elapsed = 0.0f;
        easing = delay = 0;
        frames = static_cast<float>(inFrames);
    }
    to = degrees;
    toCentreX = cx;
    toCentreY = cy;
    nowAngle = angle;
    keep = false;
}

void Turn::pend(int inFrames, int count, float amount, bool kept) {
    keep = kept && inFrames != 0;
    if (swings == 0 && swing == 0) {
        rest = nowAngle;
    } else if (count < 1) {
        angle = to = rest;
    }
    if (count < 1) {
        swing = inFrames;
        swings = 0;
        frames = 0.0f;
    } else {
        swing = inFrames / count;
        swings = count * 2;
    }
    swingAngle = amount;
    swingsDone = 0;
}

void Turn::stopSwing() {
    keep = false;
    if (swings == 0 && swing == 0) {
        rest = nowAngle;
    } else {
        angle = to = rest;
    }
    swing = swingsDone = swings = 0;
    swingAngle = 0.0f;
    frames = 0.0f;
}

void Turn::step(const MotionFrame& frame, const MotionRules& rules) {
    if (frames == 0.0f && (swings != 0 || swing != 0)) {
        frames = static_cast<float>(swing);
        to = (swingsDone & 1) != 0 ? rest - swingAngle : rest + swingAngle;
        if (swingsDone == 0) frames = rules.steps == MotionRules::Steps::Whole ? whole(frames * 0.5f) : frames * 0.5f;
        ++swingsDone;
        if (swings > 0 && swings <= swingsDone) {
            to = rest;
            frames = static_cast<float>(swing / 2);
            if (frames == 0.0f) frames = 1.0f;
            swings = swing = 0;
        }
        toCentreX = centreX;
        toCentreY = centreY;
        elapsed = 0.0f;
    } else if (spin != 0.0f) {
        nowAngle = rules.spinByTime ? static_cast<float>(static_cast<double>(spin) * frame.step + static_cast<double>(nowAngle)) : spin + nowAngle;
        while (nowAngle > 360.0f) nowAngle -= 360.0f;
        while (nowAngle < 0.0f) nowAngle += 360.0f;
        nowCentreX = centreX;
        nowCentreY = centreY;
        return;
    }

    nowAngle = angle;
    nowCentreX = centreX;
    nowCentreY = centreY;
    if ((angle != 0.0f || to != 0.0f) && frames != 0.0f) {
        const float t = elapsed - static_cast<float>(delay);
        elapsed = later(elapsed, frame.step);
        if (frames <= t || (frame.skipping && (!keep || (swings == 0 && rules.steps == MotionRules::Steps::Parts)))) {
            frames = 0.0f;
            angle = nowAngle = static_cast<float>(static_cast<int>(to) % 360);
            centreX = nowCentreX = toCentreX;
            centreY = nowCentreY = toCentreY;
        } else if (t >= 0.0f) {
            const float done = turnEase(rules, easing, t, frames);
            nowAngle = mix(angle, to, done, frames);
            nowCentreX = mix(centreX, toCentreX, done, frames);
            nowCentreY = mix(centreY, toCentreY, done, frames);
        }
    }
    if (swings > 0 && frame.skipping && !keep) {
        angle = to = rest;
        swings = 0;
        // LITBUS_WIN32.exe 0x4699b0 leaves the swing's length: the picture then swings without end.
        if (rules.steps == MotionRules::Steps::Parts) swing = 0;
    }
}

// ---- SCALE, SCALECOSSIN ---------------------------------------------------------------------------------------------

void Zoom::set(const MotionFrame& frame, float sx, float sy, float cx, float cy, int inFrames, int startDelay, int ease, bool back, int mode) {
    if (mode == 2) {
        breath = static_cast<float>(inFrames) * 0.25f;
        x0 = std::min(from.x, sx);
        x1 = std::max(from.x, sx);
        y0 = std::min(from.y, sy);
        y1 = std::max(from.y, sy);
        time = limit = 0.0f;
        swingX = swingY = 0.0f;
        return;
    }
    breath = swingX = swingY = 0.0f;
    x0 = y0 = x1 = y1 = 0.0f;
    time = limit = 0.0f;
    if (inFrames == 0 || (frame.skipping && mode == 0)) {
        from = to = {sx, sy, cx, cy};
        elapsed = frames = 0.0f;
    } else {
        if (frames != 0.0f) {
            // From where it is now; in its last frame from where it was going.
            const Values& at = elapsed < frames - 1.0f ? now : to;
            from.x = at.x;
            from.y = at.y;
        }
        delay = startDelay;
        elapsed = 0.0f;
        easing = ease;
        frames = static_cast<float>(inFrames);
        to = {sx, sy, cx, cy};
        if (sx == 1.0f && sy == 1.0f) {
            to.centreX = from.centreX;
            to.centreY = from.centreY;
        }
        if (from.x == 1.0f && from.y == 1.0f) {
            from.centreX = to.centreX;
            from.centreY = to.centreY;
        }
    }
    now = from;
    thereAndBack = back;
    if (back) frames += frames;
    used = true;
    keep = static_cast<int8_t>(mode);
}

void Zoom::setQuake(int inFrames, float size, int times, int fade, float cx, float cy, float motor) {
    if (rumble && vibration != 0.0f) rumble->stop();
    vibration = motor;
    if (rumble && motor != 0.0f) rumble->startList(static_cast<int>(motor));  // the strength as the length (exe)
    fadeRuns = static_cast<int16_t>(fade);
    runs = static_cast<int16_t>(times);
    time = 0.0f;
    framesDone = 0;
    quake = static_cast<float>(inFrames) * 0.25f;
    quakeScale = size;
    framesAll = toShort((quake * 4.0f) * static_cast<float>(times));
    from.centreX = cx;
    from.centreY = cy;
}

void Zoom::step(const MotionFrame& frame, const MotionRules& rules) {
    if (rules.steps == MotionRules::Steps::Whole) return stepWhole(frame);
    const auto between = [this](float done, float length) {
        now = {mix(from.x, to.x, done, length), mix(from.y, to.y, done, length), mix(from.centreX, to.centreX, done, length),
               mix(from.centreY, to.centreY, done, length)};
    };
    // Between 0 and 1, up and down, a quarter of the way being `quarter`.
    const auto wave = [this](float (*function)(float), float quarter) {
        return function(((time + quarter + quarter) * kPi) / (quarter + quarter)) * 0.5f + 0.5f;
    };

    now = from;
    if (plain()) {
        frames = 0.0f;
    } else {
        if (frames != 0.0f) {
            const float t = elapsed - static_cast<float>(delay);
            // Only there and back goes on while the state is being put back.
            if (thereAndBack || !frame.heldByRestoring() || keep != 0) elapsed = later(elapsed, frame.step);
            const bool over = frames <= t || (keep == 0 && frame.skipping) || frame.replaying();
            if (!thereAndBack) {
                if (over) {
                    from = now = to;
                    frames = 0.0f;
                } else if (t >= 0.0f) {
                    between(scaleOneWayEase(rules, easing, t, frames), frames);
                }
            } else {
                const float half = frames * 0.5f;
                if (over) {
                    // The centre's y goes where its x belongs (exe).
                    to.x = from.x;
                    to.y = from.y;
                    to.centreX = from.centreY;
                    frames = 0.0f;
                } else if (half <= t) {
                    // The way back has no easing: the exe asks for it and drops the answer.
                    if (frames - t >= 0.0f) between(frames - t, half);
                } else if (t >= 0.0f) {
                    between(scaleEase(rules, easing, t, half), half);
                }
            }
        }
        // SCALECOSSIN and a quake only run while nothing is zoomed.
        if (!frame.replaying() && breath == 0.0f) return;
    }

    if (breath != 0.0f) {
        time = later(time, frame.step);
        const float at = cosine(((breath + time + breath) * kPi) / (breath + breath)) * 0.5f + 0.5f;
        now = {(x1 - x0) * at + x0, (y1 - y0) * at + y0, from.centreX, from.centreY};
    }
    if (swingX != 0.0f) {
        time = later(time, frame.step);
        const auto function = withSine ? &sine : &cosine;
        now.x = wave(function, swingX) * (x1 - x0) + x0;
        if (swingY != 0.0f) now.y = wave(function, swingY) * (y1 - y0) + y0;
        now.centreX = from.centreX;
        now.centreY = from.centreY;
        if (limit != 0.0f && limit < time) swingX = swingY = limit = 0.0f;
    }
    if (quake != 0.0f) {
        time = later(time, frame.step);
        framesDone = std::min(framesAll, static_cast<int16_t>(static_cast<int>(static_cast<double>(framesDone) + frame.step)));
        const float round = whole(quake * 4.0f);
        const bool cut = keep == 0 && frame.skipping;
        if (round <= time || cut) {
            --runs;
            time -= round;
            if (runs <= -fadeRuns || cut) {
                quake = 0.0f;
                now.x = now.y = 1.0f;
            }
        }
        if (quake != 0.0f) {
            const float size = (cosine(((quake + time + quake) * kPi) / (quake + quake)) * 0.5f + 0.5f) * (quakeScale - 1.0f) + 1.0f;
            now = {size, size, from.centreX, from.centreY};
        }
    }
    if (vibration != 0.0f) {
        if (quake == 0.0f) {
            if (rumble) rumble->stop();
            vibration = 0.0f;
        } else if (rumble) {
            if (!rumble->running()) rumble->startList(0);
            rumble->setStrength((std::max(now.x, now.y) - 1.0f) / vibration);
        }
    }
}

// ---- SHAKE, MCSHAKE, QUAKE ------------------------------------------------------------------------------------------

void Shake::set(bool uncut, int frames, int count, float sx, float sy, float motor, int waveKind, int startDelay) {
    state = uncut ? TimedUncut : Timed;
    swings = static_cast<float>(count);
    halfPeriod = static_cast<float>(frames) / static_cast<float>(count);
    if (halfPeriod < 2.0f) halfPeriod = 2.0f;
    sizeX = sx;
    sizeY = sy;
    if (rumble && vibration != 0.0f) rumble->stop();
    vibration = std::isnan(motor) ? 0.0f : std::fabs(motor);
    if (rumble && rumble->noShakes) vibration = 0.0f;
    if (rumble && vibration != 0.0f) rumble->startShake(0);
    elapsed = waveTime = 0.0f;
    length = frames;
    baseX = baseY = 0.0f;
    phaseX = phaseY = 0.0f;
    wave = waveKind;
    family = 0;
    last = -1.0;
    delay = startDelay;
}

void Shake::setEndless(int frames, int count, float sx, float sy, int pauseFrames, float motor, int waveKind) {
    if (waveKind >= 3 && waveKind <= 5) frames *= 2;
    state = Endless;
    dying = false;
    swings = std::max(1.0f, static_cast<float>(count));
    const float half = std::max(1.0f, static_cast<float>(frames) / swings);
    if (halfPeriod != half || sizeX != sx || sizeY != sy || length != frames || pause != pauseFrames) {
        // It ends the vibration of the shake before it, and never starts one of its own (exe).
        if (rumble && vibration != 0.0f) rumble->stop();
        vibration = std::isnan(motor) ? 0.0f : std::fabs(motor);
        halfPeriod = half;
        sizeX = sx;
        sizeY = sy;
        length = frames;
        elapsed = waveTime = 0.0f;
        pause = pauseFrames;
        baseX = baseY = 0.0f;
        phaseX = phaseY = 0.0f;
        wave = waveKind;
    }
    last = -1.0;
    family = 0;
    delay = 0.0;
}

void Shake::setQuake(const MotionRules& rules, int type, int frames, float size, int dir, int times, int fade, float motor) {
    if (rules.steps == MotionRules::Steps::Whole) return setQuakeWhole(type, frames, size, dir, times, fade);
    const float half = static_cast<float>(frames) * 0.5f;
    skipTest = static_cast<int8_t>(type / 100);
    type %= 100;
    // Meant to let the same quake go on, but `direction` is never written and the half period is not half * 4: only one of
    // no length gets here (exe).
    if (state == Quake && times == 0 && fade == 0 && type == family && half * 4.0f == halfPeriod && size == amount && dir == direction && runs == 0) return;

    amount = size;
    halfPeriod = half;
    state = Quake;
    family = static_cast<int8_t>(type);
    if (rules.quakeFadesInside) {
        runs = allRuns = static_cast<int16_t>(times);
        fadeRuns = static_cast<int16_t>(static_cast<int16_t>(fade) * 2);
    } else {
        runs = allRuns = static_cast<int16_t>(static_cast<int16_t>(times) + static_cast<int16_t>(fade));
        fadeRuns = static_cast<int16_t>(fade);
    }
    elapsed = waveTime = total = 0.0f;
    length = static_cast<int>(half);

    // From up, clockwise.
    static constexpr int kX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int kY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const float each = size * 0.5f;
    const auto sized = [each](int sign) { return sign == 0 ? 0.0f : sign < 0 ? -each : each; };
    const bool known = dir >= 0 && dir < 8;
    sizeX = known ? sized(kX[dir]) : 0.0f;
    sizeY = known ? sized(kY[dir]) : 0.0f;
    baseX = baseY = 0.0f;
    phaseX = phaseY = 0.0f;
    if (type == 0) {
        if (sizeX != 0.0f) {
            baseX = sizeX;
            phaseX = half * 0.5f;
        }
        if (sizeY != 0.0f) {
            baseY = sizeY;
            phaseY = half * 0.5f;
        }
    } else if (type == 1) {
        halfPeriod = static_cast<float>(frames);
        length = frames;
    }
    if (rumble && vibration != 0.0f) rumble->stop();
    vibration = std::isnan(motor) ? 0.0f : motor;
    if (rumble && rumble->noShakes) vibration = 0.0f;
    if (rumble && vibration != 0.0f) rumble->startShake(static_cast<int>(halfPeriod));
    wave = 1;
    delay = 0.0;
    last = -1.0;
}

bool Shake::skipNow(const MotionFrame& frame, const MotionRules& rules) const {
    if (skipTest == 1) return frame.skipping;
    if (skipTest == 2) return false;
    const bool endsSoon = state == Timed || (rules.quakeEndsLikeShake && state == Quake);
    return !frame.scriptWaits || (!frame.swiped && !endsSoon) ? frame.hurrying : frame.skipping;
}

void Shake::letDie(const MotionFrame& frame, const MotionRules& rules) {
    if (rules.steps == MotionRules::Steps::Whole) {  // LITBUS_WIN32.exe in 0x450030: only one without an end waits
        if (state == Endless) dying = true;
        else reset();
        return;
    }
    if (state == Off || skipNow(frame, rules)) {
        reset();
        return;
    }
    const float left = std::fabs(sizeX) <= std::fabs(sizeY) ? (std::fabs(y) * halfPeriod) / std::fabs(sizeY)
                                                            : (std::fabs(x) * halfPeriod) / std::fabs(sizeX);
    // With both sizes 0 the exe divides 0 by 0 and gets INT_MIN frames: over at once.
    dieLength = std::isfinite(left) ? static_cast<int>((left * 4.0f) / 5.0f) : 0;
    restX = x;
    restY = y;
    dying = true;
    dieStart = frame.time;
}

void Shake::reset() {
    if (halfPeriod == 0.0f) return;
    x = y = 0.0f;
    state = Off;
    sizeX = sizeY = 0.0f;
    baseX = baseY = 0.0f;
    length = 0;
    elapsed = waveTime = 0.0f;
    halfPeriod = 0.0f;
    dying = false;
    if (rumble && vibration != 0.0f) rumble->release();
    vibration = 0.0f;
    skipTest = 0;
}

float Shake::at(int t, float phase, float half) const {
    // Up and down in straight lines, over `period`: 0 at both ends of it, half a period in the middle.
    const auto fold = [](float at, float period) {
        const float m = std::fmod(at, period);
        return period * 0.5f <= m ? period - m : m;
    };
    const float at = static_cast<float>(t);
    if (family != 0) {
        const float middle = half * 0.5f;
        switch (wave) {
            case 0:
            case 3: {
                const float m = fold(at + phase + half * 0.25f, half);
                return static_cast<float>(1.0 - (static_cast<double>(m) + static_cast<double>(m)) / static_cast<double>(middle));
            }
            case 1:
            case 4: return sine(((at + phase) * kPi) / middle);
            case 2:
            case 5: return cosine(((at + phase) * kPi) / middle);
            default: return 0.0f;
        }
    }
    switch (wave) {
        case 0: {
            const float period = half + half;
            const float m = fold((period * 3.0f) * 0.25f + at + phase, period);
            return static_cast<float>(1.0 - (static_cast<double>(m) + static_cast<double>(m)) / static_cast<double>(period * 0.5f));
        }
        case 1: return sine(((at + phase) * kPi) / half);
        case 2: return cosine(((at + phase) * kPi) / half);
        case 3: return fold(at + phase, half) / (half * 0.5f);
        case 4: return sine(((at + phase + (half * 3.0f) * 0.25f) * kPi) / (half * 0.5f)) * 0.5f + 0.5f;
        case 5: return cosine(((at + phase + (half * 3.0f) * 0.25f) * kPi) / (half * 0.5f)) * 0.5f + 0.5f;
        default: return 0.0f;
    }
}

void Shake::dieOut(const MotionFrame& frame, const MotionRules& rules, bool endless) {
    const double since = frame.time - dieStart;
    const float parts = static_cast<float>((static_cast<double>(dieLength) - since) / 2.5);
    if (endless ? parts > 1.0f : parts != 0.0f) {
        restX -= restX / parts;
        restY -= restY / parts;
    } else {
        restX = restY = 0.0f;
    }
    x = restX;
    y = restY;
    const bool seen = std::fabs(restX) >= 0.1f || std::fabs(restY) >= 0.1f;
    if (!seen || since >= static_cast<double>(dieLength) || skipNow(frame, rules)) reset();
}

void Shake::step(const MotionFrame& frame, const MotionRules& rules) {
    if (rules.steps == MotionRules::Steps::Whole) return stepWhole(frame);
    if (last == frame.time) return;
    last = frame.time;
    if (rules.sceneHoldsAll && frame.sceneHeld) return;
    x = y = 0.0f;
    if (delay != 0.0) {
        delay -= frame.step;
        if (delay >= 0.0) return;
        delay = 0.0;
    }

    const auto end = [this] {
        x = y = 0.0f;
        state = Off;
        dying = false;
    };
    if (state == Timed || state == TimedUncut) {
        if (state == Timed && skipNow(frame, rules)) {
            elapsed = static_cast<float>(length);
            end();
        } else {
            if (dying) {
                dieOut(frame, rules, false);
            } else {
                elapsed = later(elapsed, frame.step);
                waveTime = later(waveTime, frame.step);
                if (static_cast<float>(length) <= elapsed) end();
                if (state != Off) {
                    const int t = static_cast<int>(waveTime);
                    x = at(t, phaseX, halfPeriod) * sizeX;
                    y = at(t, phaseY, halfPeriod) * sizeY;
                }
            }
            if (state != Off) {
                x += baseX;
                y += baseY;
            }
        }
    } else if (state == Endless) {
        if (dying) {
            dieOut(frame, rules, true);
        } else {
            if (!frame.rushing && !frame.sceneHeld) {
                elapsed = later(elapsed, frame.step);
                waveTime = later(waveTime, frame.step);
            }
            // A round below 1 would never end in the exe.
            const float round = static_cast<float>(pause + length);
            if (length != 0 && round > 0.0f) {
                while (round <= elapsed) elapsed -= round;
            }
            const int t = elapsed < static_cast<float>(length) ? static_cast<int>(elapsed) : 0;
            x = at(t, phaseX, halfPeriod) * sizeX + baseX;
            y = at(t, phaseY, halfPeriod) * sizeY + baseY;
        }
    } else if (state == Quake) {
        if ((runs != 0 || fadeRuns != 0) && skipNow(frame, rules)) {
            end();
        } else if (dying) {
            dieOut(frame, rules, false);
        } else {
            total = later(total, frame.step);
            elapsed = later(elapsed, frame.step);
            waveTime = later(waveTime, frame.step);
            bool over = false;
            if (static_cast<float>(length) <= elapsed) {
                if (runs != 0 || fadeRuns != 0) {
                    --runs;
                    over = runs <= -fadeRuns;
                }
                if (!over) elapsed = 0.0f;
            }
            const int t = static_cast<int>(waveTime);
            if (sizeX != 0.0f) x = at(t, phaseX, halfPeriod) * sizeX + baseX;
            if (sizeY != 0.0f) y = at(t, phaseY, halfPeriod) * sizeY + baseY;
            if (!over && fadeRuns != 0 && runs <= fadeRuns) {
                const float fading = static_cast<float>(fadeRuns * length);
                const float left = rules.quakeFadesInside
                                       ? (fading - total) / fading
                                       : (fading - (total - (static_cast<float>(allRuns * length) - fading))) / fading;
                x *= left;
                y *= left;
                over = !(left > 0.0f);
            }
            if (over) end();
        }
    }
    if (state == Off) {
        if (rumble && vibration != 0.0f) rumble->release();
        vibration = 0.0f;
        skipTest = 0;
    }
}

void ShakeList::set(std::vector<Key> keys, bool loop, float motor) {
    if (keys.empty()) return;
    if (rumble) {
        if (vibration != 0.0f) rumble->stop();
        vibration = rumble->noShakeLists ? 0.0f : motor;
        if (vibration != 0.0f) {
            int all = 0;
            for (const Key& key : keys) all += key.frames;
            rumble->startList(all);
        }
    }
    keys_ = std::move(keys);
    next_ = 0;
    moving_ = false;
    fromX_ = fromY_ = toX_ = toY_ = 0.0f;
    active = true;
    again = loop;
}

void ShakeList::stop() {
    x = y = 0.0f;
    active = false;
    if (rumble && vibration != 0.0f) rumble->stop();
    vibration = 0.0f;
}

void ShakeList::step(const MotionFrame& frame) {
    if (!active) {
        if (vibration != 0.0f) stop();
        return;
    }
    move(frame);
    // The larger way of the two in whole pixels.
    if (active && vibration != 0.0f && rumble)
        rumble->setStrength(static_cast<float>(std::max(std::abs(static_cast<int>(x)), std::abs(static_cast<int>(y)))) / vibration);
}

void ShakeList::move(const MotionFrame& frame) {
    if (moving_) {
        elapsed_ = later(elapsed_, frame.step);
        const float length = static_cast<float>(frames_);
        if (elapsed_ < length && !frame.skipping) {
            x = mix(fromX_, toX_, elapsed_, length);
            y = mix(fromY_, toY_, elapsed_, length);
            return;
        }
        moving_ = false;
    }
    x = toX_;
    y = toY_;
    elapsed_ = 0.0f;
    if (next_ == keys_.size()) {
        if (!again) {
            x = y = 0.0f;
            active = false;  // the vibration ends in the next frame (exe)
            return;
        }
        next_ = 0;
    }
    const Key& key = keys_[next_++];
    frames_ = key.frames;
    fromX_ = toX_;
    fromY_ = toY_;
    toX_ = key.x;
    toY_ = key.y;
    moving_ = true;
}

// ---- MCFADE ---------------------------------------------------------------------------------------------------------

void LayerWave::step(const MotionFrame& frame, const MotionRules& rules, Fader<int>& alpha) {
    if (!runsWhileHeld && frame.sceneHeld) return;
    const auto still = [&] {
        fader.stepOwn(frame, rules);
        return !fader.busy();
    };
    switch (state) {
        case 1:
            fader.putAlpha(from, rules);
            fader.glide(to, frames / 2);
            state = 2;
            [[fallthrough]];
        case 2:
            if (!still()) return;
            fader.glide(from, frames / 2);
            state = 3;
            [[fallthrough]];
        case 3:
            if (!still()) return;
            state = 4;
            until = frame.time + pause;
            [[fallthrough]];
        case 4:
            if (frame.time < until) return;
            fader.glide(to, frames / 2);
            state = 2;
            return;
        case 5:
            if (!still()) return;
            alpha = fader;
            state = 0;
            return;
        default: return;
    }
}

void PictureWave::step(const MotionFrame& frame, const MotionRules&, double dt) {
    if (state == 0 || (!runsWhileHeld && frame.sceneHeld)) return;
    if (state == 1) {
        time = 0.0;
        state = 2;
    }
    time += dt;
    // A round below 1 would never end in the exe.
    const double round = pause + frames;
    if (round > 0.0) {
        while (round <= time) time -= round;
    }
    if (static_cast<double>(frames) <= time) {
        alpha = from;
        return;
    }
    const float length = static_cast<float>(frames);
    float m = std::fmod(static_cast<float>(static_cast<int>(time)), length);
    if (length * 0.5f <= m) m = length - m;
    alpha = from - static_cast<int>(static_cast<float>(to - from) * ((m * -2.0f) / length));
}

}  // namespace nyan::luca
