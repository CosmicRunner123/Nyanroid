// The movements of an engine that counts in whole frames (MotionRules::Steps::Whole): LITBUS_WIN32.exe. What the others share
// with it is in image_motion.cpp; here is what it steps in a way of its own.
//
// Compile with -ffp-contract=off, as image_motion.cpp.
#include "nyan/luca/image_motion.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

namespace nyan::luca {
namespace {

constexpr float kPi = 3.14159274f;

float sine(float x) { return static_cast<float>(std::sin(static_cast<double>(x))); }
float cosine(float x) { return static_cast<float>(std::cos(static_cast<double>(x))); }
// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int, on every processor.
int wholeInt(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
float whole(float v) { return static_cast<float>(wholeInt(v)); }

float sineIn(float t, int length) {
    const float all = static_cast<float>(length);
    return (1.0f - std::fabs(sine(((all - t) * kPi) / static_cast<float>(length * 2)))) * all;
}
float sineOut(float t, int length) { return std::fabs(sine((t * kPi) / static_cast<float>(length * 2))) * static_cast<float>(length); }
float mix(float from, float to, float done, float length) { return ((to - from) * done) / length + from; }

// SCALE's "accelerate" and "decelerate" are sines three times over: the others' numbers for these.
int tripled(int kind) { return kind == 1 ? 3 : kind == 2 ? 4 : 0; }

// SCALE there and back.
float bothWays(int kind, bool back, float t, float half) {
    const MotionRules rules = MotionRules::littleBusters();
    // On the way back the two are changed over.
    return scaleOneWayEase(rules, tripled(!back ? kind : kind == 1 ? 2 : kind == 2 ? 1 : 0), t, half);
}

}  // namespace

MotionRules MotionRules::littleBusters() {
    MotionRules rules;
    rules.steps = Steps::Whole;
    rules.curves = Curves::Sine;
    rules.rectOwnCurves = false;
    rules.layerScalesAtOnce = false;
    return rules;
}

// LITBUS_WIN32.exe 0x43b410 (float), 0x4362d0 (int): a value changes in numbers of its own kind, and a way there and back
// begins anew where it turns, whether text is skipped or not.
template <typename T>
int Fader<T>::stepWhole(const MotionFrame& frame, int skip, float dt) {
    if (dt == kNoStep) {
        dt = 0.0f;
    } else {
        if (dt < 0.0f) dt = static_cast<float>(nextStep_);
        if (last_ == frame.time) return state;
        if (dt == 0.0f) dt = static_cast<float>(frame.step);
    }
    nextStep_ = 0;
    if (speed > 1.0f) dt = speed * dt;
    speed = 0.0f;
    last_ = frame.time;
    const bool follows = skip == -1 ? skips : skip != 0;
    const auto waits = [dt](float& left, bool cut) {
        if (left == 0.0f) return false;
        left -= dt;
        if (left > 0.0f && !cut) return true;
        left = 0.0f;
        return false;
    };
    const bool cut = follows && frame.cutsWhole(), hurry = follows && frame.hurriesWhole();

    if (state == Rising || state == Falling) {
        if (waits(secondDelay, keep != 1 && hurry)) return state;
        if (waits(delay, cut)) return state;
        edgeElapsed += edgeElapsed == 0.0f ? 1.0f : dt;
        if (keep != 1 && cut) edgeElapsed = edgeLength;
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
        const int frames = std::exchange(askedFall_, -1);
        fall(frames, std::exchange(askedEasing_, 0));
    }
    if (state != Holding || length == 0.0f) return state;
    if (waits(secondDelay, hurry)) return state;
    if (waits(delay, cut)) return state;
    elapsed += dt;
    if (keep == 0 && cut) elapsed = length;
    if (turns != 0 && length <= elapsed) {
        elapsed = 0.0f;
        --turns;
        const T back = from;
        from = to;
        if constexpr (std::is_same_v<T, int>) to = back;
        else to = whole(back);
    }
    if (length <= elapsed) {
        held = to;
        length = 0.0f;
        keep = 0;
        return state;
    }
    const int all = static_cast<int>(length);
    if constexpr (std::is_same_v<T, int>) {
        const int t = static_cast<int>(elapsed), half = all / 2;
        int done = t;
        switch (easing) {
            case 1: done = static_cast<int>(sineIn(static_cast<float>(t), all)); break;
            case 2: done = static_cast<int>(sineOut(static_cast<float>(t), all)); break;
            case 3:
                done = t < half ? static_cast<int>(sineIn(static_cast<float>(t), half))
                                : static_cast<int>(sineOut(static_cast<float>(t - half), half) + static_cast<float>(half));
                break;
            default: break;
        }
        held = static_cast<int>(static_cast<unsigned>(to - from) * static_cast<unsigned>(done)) / all + from;
    } else {
        const float h = static_cast<float>(all / 2);
        float done = elapsed;
        switch (easing) {
            case 1: done = sineIn(elapsed, all); break;
            case 2: done = sineOut(elapsed, all); break;
            case 3: done = elapsed < h ? sineIn(elapsed, all / 2) : sineOut(elapsed - h, all / 2) + h; break;
            default: break;
        }
        held = mix(from, to, done, length);
    }
    return state;
}
template int Fader<int>::stepWhole(const MotionFrame&, int, float);
template int Fader<float>::stepWhole(const MotionFrame&, int, float);

// MOVE of a picture, in LITBUS_WIN32.exe 0x458a30 (0x459153), and of a layer, in 0x462ef0.
float pictureMoveEaseWhole(int kind, float t, int frames) {
    const float length = static_cast<float>(frames);
    switch (kind % 10) {
        case 1: return sineIn(t, frames);
        case 2: return sineOut(t, frames);
        case 3: {
            const float half = static_cast<float>(frames / 2);
            return t < half ? sineIn(t, frames / 2) : sineOut(t - half, frames / 2) + half;
        }
        case 4: {
            const float r = t / length, square = r * r;
            return (square * square) * length;
        }
        case 5: {
            const float r = (length - t) / length, left = 1.0f - (1.0f - r * r);
            return (1.0f - left * left) * length;
        }
        default: return t;
    }
}

float layerMoveEaseWhole(int kind, float t, float length) {
    const auto in = [](float at, float all) { return (1.0f - std::fabs(sine(((all - at) * kPi) / (all * 2.0f)))) * all; };
    const auto out = [](float at, float all) { return std::fabs(sine((at * kPi) / (all * 2.0f))) * all; };
    switch (kind % 10) {
        case 1: return in(t, length);
        case 2: return out(t, length);
        case 3: {
            const float half = length * 0.5f;
            return t < half ? in(t, half) : out(t - half, half) + half;
        }
        default: return t;
    }
}

// LITBUS_WIN32.exe 0x484990: a new way starts from where the last one began or ended, not from where it is.
void Zoom::setWhole(const MotionFrame& frame, float sx, float sy, float cx, float cy, int inFrames, int startDelay, int ease, bool back, int mode) {
    if (mode == 2) {
        breath = static_cast<float>(inFrames) * 0.25f;
        x0 = std::min(from.x, sx);
        x1 = std::max(from.x, sx);
        y0 = std::min(from.y, sy);
        y1 = std::max(from.y, sy);
        time = swingX = swingY = 0.0f;
        return;
    }
    breath = swingX = swingY = 0.0f;
    x0 = y0 = x1 = y1 = 0.0f;
    time = 0.0f;
    if (inFrames == 0 || (frame.skipping && mode == 0)) {
        from = to = {sx, sy, cx, cy};
        elapsed = frames = 0.0f;
    } else {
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
    keep = mode != 0 ? 1 : 0;
}

// LITBUS_WIN32.exe 0x484b90.
void Zoom::stepWhole(const MotionFrame& frame) {
    const auto between = [this](float done, float length) {
        now = {mix(from.x, to.x, done, length), mix(from.y, to.y, done, length), mix(from.centreX, to.centreX, done, length),
               mix(from.centreY, to.centreY, done, length)};
    };
    const auto wave = [this](float (*function)(float), float quarter) {
        return function(((time + quarter + quarter) * kPi) / (quarter * 2.0f)) * 0.5f + 0.5f;
    };
    const bool cut = keep == 0 && frame.skipping;
    const float step = static_cast<float>(frame.step);

    now = from;
    if (plain()) {
        frames = 0.0f;
    } else {
        if (frames != 0.0f) {
            const float t = elapsed - static_cast<float>(delay);
            elapsed += step;
            const bool over = frames <= t || cut || frame.replay > 0 || (keep == 0 && frame.heldByRestoring());
            if (over && !thereAndBack) {
                from = now = to;
                frames = 0.0f;
            } else if (over) {
                // The centre's y goes where its x belongs (exe), and is drawn as the y it is.
                to.x = from.x;
                to.y = from.y;
                to.centreX = from.centreY;
                frames = 0.0f;
            } else if (!thereAndBack) {
                if (t >= 0.0f) between(scaleOneWayEase(MotionRules::littleBusters(), tripled(easing), t, frames), frames);
            } else {
                const float half = whole(frames * 0.5f);
                if (half <= t) {
                    if (frames - t >= 0.0f) between(bothWays(easing, true, frames - t, half), half);
                } else if (t >= 0.0f) {
                    between(bothWays(easing, false, t, half), half);
                }
            }
        }
        // Breathing stops here, too, as long as the scale it began from is not 1.
        if (frame.replay < 1) return;
    }

    if (breath != 0.0f) {
        time += step;
        const float at = wave(&cosine, breath);
        now = {(x1 - x0) * at + x0, (y1 - y0) * at + y0, from.centreX, from.centreY};
    }
    if (swingX != 0.0f) {
        time += step;
        const auto function = withSine ? &sine : &cosine;
        now.x = wave(function, swingX) * (x1 - x0) + x0;
        if (swingY != 0.0f) now.y = wave(function, swingY) * (y1 - y0) + y0;
        now.centreX = from.centreX;
        now.centreY = from.centreY;
    }
    if (quake != 0.0f) {
        time += step;
        framesDone = std::min(framesAll, static_cast<int16_t>(framesDone + static_cast<int>(frame.step)));
        const float round = whole(quake * 4.0f);
        if (round <= time || cut) {
            --runs;
            time -= round;
            if (runs <= -fadeRuns || cut) {
                quake = 0.0f;
                now.x = now.y = 1.0f;
            }
        }
        if (quake != 0.0f) {
            const float size = wave(&cosine, quake) * (quakeScale - 1.0f) + 1.0f;
            now = {size, size, from.centreX, from.centreY};
        }
    }
}

// The wave at `t`: LITBUS_WIN32.exe 0x46a7a0 has two of them.
float Shake::atWhole(int t, float phase, float half) const {
    const float at = static_cast<float>(t);
    if (wave == 1) return sine(((at + phase) * kPi) / half);
    if (wave != 0) return 0.0f;
    const float period = half * 2.0f;
    float m = std::fmod((period * 3.0f) * 0.25f + at + phase, period);
    if (period * 0.5f <= m) m = period - m;
    return static_cast<float>(1.0 - static_cast<double>(m * 2.0f) / static_cast<double>(period * 0.5f));
}

// LITBUS_WIN32.exe 0x46adc0: the wave is one frame on when it begins, and the runs that die away count twice.
void Shake::setQuakeWhole(int type, int frames, float size, int dir, int times, int fade) {
    const float half = static_cast<float>(frames) * 0.5f;
    // The same quake goes on: only one of no length gets here, the exe compares the half period with four times itself.
    if (state == Quake && times == 0 && fade == 0 && type == family && half * 4.0f == halfPeriod && size == amount && dir == direction && runs == 0) return;
    family = static_cast<int8_t>(type);
    direction = static_cast<int8_t>(dir);
    amount = size;
    state = Quake;
    runs = allRuns = static_cast<int16_t>(times);
    fadeRuns = static_cast<int16_t>(static_cast<int16_t>(fade) * 2);
    halfPeriod = half;
    length = static_cast<int>(half);
    elapsed = total = 0.0f;
    waveTime = 1.0f;

    static constexpr int kX[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int kY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const float each = size * 0.5f;
    const auto sized = [each](int sign) { return sign == 0 ? 0.0f : sign < 0 ? -each : each; };
    const bool known = dir >= 0 && dir < 8;
    sizeX = known ? sized(kX[dir]) : 0.0f;
    sizeY = known ? sized(kY[dir]) : 0.0f;
    baseX = baseY = phaseX = phaseY = 0.0f;
    if (type == 0) {
        if (sizeX != 0.0f) {
            baseX = sizeX;
            phaseX = half * 0.5f;
        }
        if (sizeY != 0.0f) {
            baseY = sizeY;
            phaseY = half * 0.5f;
        }
    }
    wave = 1;
    last = -1.0;
}

// LITBUS_WIN32.exe 0x46a950. Its state 5, a path of offsets from a table (0x46b020), is set by nothing in the exe.
void Shake::stepWhole(const MotionFrame& frame) {
    if (last == frame.time) return;
    last = frame.time;
    x = y = 0.0f;
    const float step = static_cast<float>(frame.step);
    if (state == Timed || state == TimedUncut) {
        if (state == Timed && frame.skipping) {
            elapsed = static_cast<float>(length);
            state = Off;
            return;
        }
        elapsed += step;
        waveTime += step;
        if (static_cast<float>(length) <= elapsed) {
            state = Off;
            return;
        }
        const int t = static_cast<int>(waveTime);
        const float half = whole(halfPeriod);  // only an endless one keeps its fraction
        x = baseX + atWhole(t, phaseX, half) * sizeX;
        y = baseY + atWhole(t, phaseY, half) * sizeY;
    } else if (state == Endless) {
        if (frame.rushing) return;
        elapsed += step;
        waveTime += step;
        // A round below 1 would never end in the exe.
        const float round = static_cast<float>(pause + length);
        if (round > 0.0f) {
            while (round <= elapsed) elapsed -= round;
        }
        const int t = elapsed < static_cast<float>(length) ? static_cast<int>(elapsed) : 0;
        x = baseX + atWhole(t, phaseX, halfPeriod) * sizeX;
        y = baseY + atWhole(t, phaseY, halfPeriod) * sizeY;
        // STOP: it goes on until it is back in the middle.
        if (dying && std::fabs(x) < 0.1f && std::fabs(y) < 0.1f) reset();
    } else if (state == Quake) {
        const bool ends = runs != 0 || fadeRuns != 0;
        if (ends && frame.skipping) {
            state = Off;
            return;
        }
        elapsed += step;
        total += step;
        waveTime += step;
        if (static_cast<float>(length) <= elapsed) {
            if (ends && --runs <= -fadeRuns) {
                state = Off;
                return;
            }
            elapsed = 0.0f;
        }
        const int t = static_cast<int>(waveTime);
        const float half = whole(halfPeriod);
        if (sizeX != 0.0f) x = atWhole(t, phaseX, half) * sizeX + baseX;
        if (sizeY != 0.0f) y = atWhole(t, phaseY, half) * sizeY + baseY;
    }
}

}  // namespace nyan::luca
