#include "nyan/cs2/stage.hpp"

#include <chrono>
#include <cmath>
#include <ctime>
#include <optional>
#include <utility>

#include "nyan/cs2/emote_player.hpp"
#include "nyan/cs2/mersenne_twister.hpp"
#include "nyan/cs2/particle.hpp"

namespace nyan::cs2 {

namespace {
// Unseeded, the exe's generator seeds itself with 4357 (0x1105) at its first draw.
constexpr uint32_t kDefaultSeed = 4357;
MersenneTwister& generator() {
    static MersenneTwister mt(kDefaultSeed);
    return mt;
}
std::optional<uint32_t>& fixedSeed() {
    static std::optional<uint32_t> seed;
    return seed;
}
}  // namespace

void seedRandom(uint32_t seed) { generator() = MersenneTwister(seed); }

void seedRandomFromClock() {
    if (fixedSeed()) return seedRandom(*fixedSeed());
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    seedRandom(static_cast<uint32_t>(ms + tm.tm_sec + tm.tm_min + tm.tm_hour + tm.tm_mday + (tm.tm_mon + 1) + (tm.tm_year + 1900)));
}

void fixRandomSeed(uint32_t seed) {
    fixedSeed() = seed;
    seedRandom(seed);
}

int32_t weekday(int32_t year, int32_t month, int32_t day) {
    if (month < 3) {
        year -= 1;
        month += 13;
    } else {
        month += 1;
    }
    const int32_t days = day - 429 + static_cast<int32_t>(year * 365.25) - static_cast<int32_t>(month * -30.6) + year / 400 - year / 100;
    return (days % 7 + 1) % 7;
}

int32_t randomBetween(int32_t lo, int32_t hi) {
    const uint32_t range = static_cast<uint32_t>(hi) - static_cast<uint32_t>(lo) + 1u;
    const uint32_t r = generator().next();
    // A range of 2^32 (lo = INT_MIN, hi = INT_MAX) divides by zero in the exe; any draw here.
    return static_cast<int32_t>(static_cast<uint32_t>(lo) + (range ? r % range : r));
}

namespace {
constexpr float kPi = 3.14159265358979f;
}  // namespace

float easeCurve(float p, int ease) {
    if (ease == 1) return std::sin(kPi / 2 * p);
    if (ease == 2) return 1 - std::cos(kPi / 2 * p);
    if (ease == 3) return (1 - std::cos(kPi * p)) / 2;
    return p;
}

float addedValue(const std::vector<Motion>& motions, Motion::Kind kind, int axis, uint64_t now) {
    float sum = 0;
    for (const Motion& m : motions) {
        if (m.kind == kind) sum += m.a[axis] * (easeCurve(m.phase(now), static_cast<int>(m.a[5])) - 1.0f);
    }
    return sum;
}

namespace {

// The motion scripts' triangle wave (native 42): over each period 0 -> 1 -> 0 -> -1 -> 0.
float triangle(float x, float period) {
    x = std::fabs(x);
    period = std::fabs(period);
    if (period <= 0) return 0;
    float m = x > 0 ? std::fmod(x, period) : 0;
    float q = period * 0.25f;
    float s = m > 0 ? std::fmod(m, q) / q : 0;
    if (q > m) return s;
    if (2 * q > m) return 1 - s;
    if (3 * q > m) return -s;
    return s - 1;
}

// The engine's spline (sscript native 320, kcs motSpline/mcSpline): Forsythe-Malcolm-Moler's
// cubic spline through (x[i], y[i]) -- end conditions from the cubics through the four end
// points, plain when there are three points, a line for two -- evaluated as
// y[i] + b[i] u + c[i] u^2 + d[i] u^3 with u = x - x[i] on the segment the time falls in.
float fmmSpline(const std::vector<float>& x, const std::vector<float>& y, float t) {
    const size_t n = x.size();
    if (n == 0) return 0;
    if (n == 1) return y[0];
    std::vector<float> b(n), c(n), d(n);
    if (n < 3) {
        b[0] = b[1] = (x[1] != x[0]) ? (y[1] - y[0]) / (x[1] - x[0]) : 0;
    } else {
        const size_t nm1 = n - 1;
        d[0] = x[1] - x[0];
        c[1] = d[0] != 0 ? (y[1] - y[0]) / d[0] : 0;
        for (size_t i = 1; i < nm1; ++i) {
            d[i] = x[i + 1] - x[i];
            b[i] = 2 * (d[i - 1] + d[i]);
            c[i + 1] = d[i] != 0 ? (y[i + 1] - y[i]) / d[i] : 0;
            c[i] = c[i + 1] - c[i];
        }
        b[0] = -d[0];
        b[nm1] = -d[n - 2];
        c[0] = c[nm1] = 0;
        if (n > 3) {
            auto q = [](float a, float s) { return s != 0 ? a / s : 0.0f; };
            c[0] = q(c[2], x[3] - x[1]) - q(c[1], x[2] - x[0]);
            c[nm1] = q(c[n - 2], x[nm1] - x[n - 3]) - q(c[n - 3], x[n - 2] - x[n - 4]);
            c[0] = q(c[0] * d[0] * d[0], x[3] - x[0]);
            c[nm1] = q(-c[nm1] * d[n - 2] * d[n - 2], x[nm1] - x[n - 4]);
        }
        for (size_t i = 1; i < n; ++i) {
            float tt = b[i - 1] != 0 ? d[i - 1] / b[i - 1] : 0;
            b[i] -= tt * d[i - 1];
            c[i] -= tt * c[i - 1];
        }
        c[nm1] = b[nm1] != 0 ? c[nm1] / b[nm1] : 0;
        for (size_t k = n - 1; k-- > 0;) c[k] = b[k] != 0 ? (c[k] - d[k] * c[k + 1]) / b[k] : 0;
        b[nm1] = d[n - 2] != 0 ? (y[nm1] - y[n - 2]) / d[n - 2] + d[n - 2] * (c[n - 2] + 2 * c[nm1]) : 0;
        for (size_t i = 0; i < nm1; ++i) {
            b[i] = d[i] != 0 ? (y[i + 1] - y[i]) / d[i] - d[i] * (c[i + 1] + 2 * c[i]) : 0;
            d[i] = d[i] != 0 ? (c[i + 1] - c[i]) / d[i] : 0;
            c[i] = 3 * c[i];
        }
        c[nm1] = 3 * c[nm1];
        d[nm1] = d[n - 2];
    }
    // motSpline: the first key past t, then back one; past the end, the last key.
    size_t i = 0;
    while (i < n && !(t < x[i])) ++i;
    if (i >= n) return y[n - 1];
    if (i > 0) --i;
    float u = t - x[i];
    return y[i] + u * (b[i] + u * (c[i] + u * d[i]));
}
}

std::array<float, 9> rotation3x3(float degX, float degY, float degZ) {
    constexpr float kRad = kPi / 180.0f;
    const float cx = std::cos(degX * kRad), sx = std::sin(degX * kRad);
    const float cy = std::cos(degY * kRad), sy = std::sin(degY * kRad);
    const float cz = std::cos(degZ * kRad), sz = std::sin(degZ * kRad);
    const float a[3][3] = {{cy, 0, -sy}, {sx * sy, cx, sx * cy}, {cx * sy, -sx, cx * cy}};  // Rx * Ry
    std::array<float, 9> m;
    for (size_t i = 0; i < 3; ++i) {
        m[i * 3] = a[i][0] * cz - a[i][1] * sz;
        m[i * 3 + 1] = a[i][0] * sz + a[i][1] * cz;
        m[i * 3 + 2] = a[i][2];
    }
    return m;
}

float planePerspective(float z) {
    const float d = 1000.0f - z;
    return d > 0 ? 1000.0f / d : 0.0f;
}

std::array<float, 4> rotation2x2(float degX, float degY, float degZ) {
    constexpr float kRad = kPi / 180.0f;
    float cx = std::cos(degX * kRad), sx = std::sin(degX * kRad);
    float cy = std::cos(degY * kRad), sy = std::sin(degY * kRad);
    float cz = std::cos(degZ * kRad), sz = std::sin(degZ * kRad);
    // Rows 0 and 1 of Rx * Ry (Rx = [1 0 0; 0 cx sx; 0 -sx cx], Ry = [cy 0 -sy; 0 1 0; sy 0 cy]),
    // times the first two columns of Rz = [cz sz 0; -sz cz 0; 0 0 1].
    float r00 = cy, r01 = 0, r10 = sx * sy, r11 = cx;
    return {r00 * cz - r01 * sz, r00 * sz + r01 * cz, r10 * cz - r11 * sz, r10 * sz + r11 * cz};
}

namespace {
// cs2.exe 0x583710 (vectors) / 0x5836a0 (the opacity): from a at k = 0 to b at k = n, linearly.
float afterLerp(float a, float b, int32_t k, int32_t n) {
    if (k <= 0) return a;
    if (k >= n) return b;
    return (b - a) * (static_cast<float>(k) / static_cast<float>(n)) + a;
}
// 0x583960: the distance between two snapshots' positions, z included.
float afterDistance(const AfterSnap& p, const AfterSnap& q) {
    const float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
    return static_cast<float>(std::sqrt(static_cast<double>(dy * dy + dx * dx + dz * dz)));
}
// The way from one snapshot to another (_CIatan2 on the float differences, kept as a float).
float afterAngle(const AfterSnap& to, const AfterSnap& from) {
    return static_cast<float>(std::atan2(static_cast<double>(to.y - from.y), static_cast<double>(to.x - from.x)));
}
// The snapshot's matrix times a z turn (0x57cb90: D3DXMatrixRotationZ multiplied on the right).
void afterTurn(AfterSnap& s, float radians) {
    const float c = std::cos(radians), sn = std::sin(radians);
    const float m00 = s.m00 * c - s.m01 * sn, m01 = s.m00 * sn + s.m01 * c;
    const float m10 = s.m10 * c - s.m11 * sn, m11 = s.m10 * sn + s.m11 * c;
    const float m20 = s.m20 * c - s.m21 * sn, m21 = s.m20 * sn + s.m21 * c;
    s.m00 = m00, s.m01 = m01, s.m10 = m10, s.m11 = m11, s.m20 = m20, s.m21 = m21;
}
// Modes 4 / 5 (0x4e6c90): the first part of a side (the size made whole, cut) and the strip after
// it: an odd size n splits as n / 2 and 1, an even one as n / 2 - 1 and 2.
struct AfterSplit {
    int32_t head, strip;
};
AfterSplit afterSplit(float size) {
    const int32_t n = static_cast<int32_t>(size);
    const bool odd = (n & 1) != 0;
    return {odd ? n / 2 : n / 2 - 1, odd ? 1 : 2};
}
constexpr float kAfterHalfPi = 1.57079637f;  // 0x898ed0
constexpr float kAfterFar = 100000.0f;       // the side a split leaves whole
void afterCrop(AfterDraw& d, bool columns, float from, float to) {
    d.crop = true;
    d.x0 = columns ? from : -kAfterFar;
    d.x1 = columns ? to : kAfterFar;
    d.y0 = columns ? -kAfterFar : from;
    d.y1 = columns ? kAfterFar : to;
    d.ox = columns ? from : 0;
    d.oy = columns ? 0 : from;
}
}  // namespace

bool afterCopy(const AfterImage& a, int32_t k, const AfterSnap& prev, const AfterSnap& cur, const AfterSnap& next,
               float w, float h, AfterDraw& out, std::optional<float> way) {
    const int32_t n = a.steps();
    if (k < 1 || k > n) return false;
    out = AfterDraw{};
    AfterSnap s = cur;
    // The opacity byte, cut to a whole number (0x6ac450, _ftol).
    s.alpha = std::trunc(afterLerp(cur.alpha, static_cast<float>(a.alpha), k, n));
    switch (a.mode) {
    case 0:
        // Only every interval-th snapshot has a copy (0x4ea3c0); the scale goes to S times its own.
        if (k % a.every() != 0) return false;
        s.scaleX = afterLerp(cur.scaleX, a.scaleX * cur.scaleX, k, n);
        s.scaleY = afterLerp(cur.scaleY, a.scaleY * cur.scaleY, k, n);
        break;
    case 1:
    case 2:
    case 3: {
        if (a.mode != 1 && k == n) return false;  // the loops stop before N (0x4e8dd0 / 0x4e9140)
        s.scaleX = afterLerp(cur.scaleX, a.scaleX, k, n);
        s.scaleY = afterLerp(cur.scaleY, a.scaleY, k, n);
        if (a.mode == 1 && k % 2 == 0) break;  // mode 1's snapshots on the interval
        afterTurn(s, way.value_or(afterAngle(next, prev)));
        float d = afterDistance(next, prev);
        if (a.mode == 2) d *= 0.5f;  // 0x4e9008: times 0.5 (0x967afc)
        s.scaleX = (w + d) / w;
        break;
    }
    case 4:
    case 5: {
        const bool columns = a.mode == 5;
        const AfterSplit sp = afterSplit(columns ? w : h);
        const float head = static_cast<float>(sp.head), strip = static_cast<float>(sp.strip);
        afterTurn(s, way.value_or(afterAngle(cur, prev)) - kAfterHalfPi);
        s.scaleX = afterLerp(cur.scaleX, a.scaleX, k, n);
        s.scaleY = afterLerp(cur.scaleY, a.scaleY, k, n);
        if (k < n) {
            s.baseY = strip * 0.5f;
            s.scaleY = (strip + afterDistance(next, prev)) / strip;
            afterCrop(out, columns, head, head + strip);
        } else {
            // The rest: from head + strip, (size - (head - strip)) long (0x4e6e6e), a little past
            // the surface's end.
            s.baseY = 0;
            afterCrop(out, columns, head + strip, head + strip + ((columns ? w : h) - (head - strip)));
        }
        break;
    }
    default:
        // No update runs for another mode (0x4e70c0's switch): its copies stay hidden.
        return false;
    }
    out.xf = s;
    return true;
}

std::optional<float> afterWay(const AfterSnap& to, const AfterSnap& from, const AfterSnap& nextTo, const AfterSnap& nextFrom, float part) {
    const float way = afterAngle(to, from);
    auto stands = [](const AfterSnap& p, const AfterSnap& q) { return p.x == q.x && p.y == q.y; };
    if (stands(to, from) || stands(nextTo, nextFrom)) return way;
    const float bend = std::remainder(afterAngle(nextTo, nextFrom) - way, 2 * kPi);
    if (std::fabs(bend) > kPi / 6) return std::nullopt;
    return way + bend * part;
}

AfterDraw afterHead(const AfterImage& a, const AfterSnap& s0, const AfterSnap& s1, float w, float h, std::optional<float> way) {
    AfterDraw out;
    out.xf = s0;
    if (!a.splits()) return out;
    const bool columns = a.mode == 5;
    const AfterSplit sp = afterSplit(columns ? w : h);
    afterTurn(out.xf, way.value_or(afterAngle(s1, s0)) - kAfterHalfPi);
    afterCrop(out, columns, 0, static_cast<float>(sp.head));
    return out;
}

float defaultDepth(Layer layer, int32_t i, int32_t mplFaceFrom) {
    switch (layer) {
    case Layer::Bg: return 10.0f * static_cast<float>(i);
    case Layer::Cg: return 10.0f * static_cast<float>(i * 3 + 6);
    case Layer::Fg: return 10.0f * static_cast<float>(i * 3 + 7);
    case Layer::Eg: return 10.0f * static_cast<float>(i * 3 + 8);
    case Layer::Fw: return 10.0f * static_cast<float>(i + 99);
    // E-mote bank n: a layer of its own among the planes, just under plane n; the window face banks
    // over the window (sscript 0x0c559b / Nekopara 0x0c0d61).
    case Layer::Mpl: return i < mplFaceFrom ? 4500.0f + 1000.0f * static_cast<float>(i) : 60100.0f;
    }
    return 0;
}

float Tween::at(Moment m) const {
    if (m.part <= 0 || !moves(m.frame)) return static_cast<float>(value(m.frame));
    auto curve = [&](float t) { return ease == 4 ? 1 - std::fabs(2 * t - 1) : easeCurve(t, ease); };
    const float k = static_cast<float>(m.frame - start), n = static_cast<float>(frames);
    // (There and back: the way between the two frames' own places, so that no frame's peak is passed.)
    const float c = ease == 4 ? curve(k / n) + (curve((k + 1) / n) - curve(k / n)) * m.part : curve((k + m.part) / n);
    return static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * c;
}

float Motion::phase(Moment m) const {
    // (In time a loop is taken round by its whole frames: between the last of them and the first it runs
    // on to its end.)
    if (m.frame < start || period == 0 || (m.frame == start && m.part <= 0)) return 0;
    uint64_t t = m.frame - start;
    if (loop) t %= period;
    else if (t >= period) return 1;
    // A motion of one frame is a jump.
    if (m.part > 0 && period > 1) return (static_cast<float>(t) + m.part) / static_cast<float>(period);
    return static_cast<float>(t) / static_cast<float>(period);
}

namespace {
// A wave between two frames is on the way from the one's value to the other's: a jolt whose
// swings take about a frame would otherwise show its peaks, which the game never does.
template <class Wave>
float swing(float part, const Wave& wave) {
    const float w = wave(uint64_t{0});
    return part > 0 ? w + (wave(uint64_t{1}) - w) * part : w;
}
}  // namespace

MotionState evaluate(const std::vector<Motion>& motions, Moment moment) {
    const uint64_t now = moment.frame;
    const float part = moment.part;
    MotionState s;
    for (const Motion& m : motions) {
        if (m.kind == Motion::Kind::None) continue;
        // Not started yet (`delay`): only a settle (the eased tail of mrot/mscale) and the relative
        // motions already show, holding the old value.
        // A one-shot angle spline too: its end is already in the object's angle, so before it
        // starts it adds the way back to where the object was (the exe holds the old angle).
        const bool heldTurn = m.kind == Motion::Kind::Path && m.a[3] == 2 && !m.loop;
        if (now < m.start && m.kind != Motion::Kind::Settle && m.kind != Motion::Kind::AddPos &&
            m.kind != Motion::Kind::AddScale && !heldTurn) {
            continue;
        }
        // Finished one-shot motions hold their end state (phase clamps to 1): a 0->90 degree
        // arc leaves the object raised, while full arcs and shakes end back at zero offset.
        float p = m.phase(moment);
        switch (m.kind) {
        case Motion::Kind::Move:
            s.hasPos = true;
            s.x = m.a[0] + (m.a[2] - m.a[0]) * p;
            s.y = m.a[1] + (m.a[3] - m.a[1]) * p;
            break;
        case Motion::Kind::Arc: {
            // motArc: along a circle from the start angle, the angle running linearly to the end:
            // x + rx (cos a - cos a0), y - ry (sin a - sin a0).
            float a0 = m.a[0] * kPi / 180.0f;
            float a = (m.a[0] + (m.a[1] - m.a[0]) * p) * kPi / 180.0f;
            s.dx += m.a[2] * (std::cos(a) - std::cos(a0));
            s.dy -= m.a[3] * (std::sin(a) - std::sin(a0));
            s.dz += m.a[4] * (std::cos(a) - std::cos(a0));  // motArc.kcs 0x0002f7, mcArc.kcs 0x0002b6
            break;
        }
        case Motion::Kind::ScaleCos: {
            // One full cosine cycle per period: from -> to -> from. Paired planes started half a
            // path apart (Fruit's highway lamp posts) then match in size at the same screen spot.
            // (Between frames from the one's size to the other's: a cycle of a few frames has no peak there.)
            const float k = swing(part, [&](uint64_t on) { return (1.0f - std::cos(2.0f * kPi * m.phase(now + on))) / 2.0f; });
            s.scaleX *= (m.a[0] + (m.a[2] - m.a[0]) * k) / 100.0f;
            s.scaleY *= (m.a[1] + (m.a[3] - m.a[1]) * k) / 100.0f;
            break;
        }
        case Motion::Kind::SwingScale: {
            // mcScaleCos.kcs: from + (to - from) (cos(2 pi t / P + pi) + 1) / 2, from -> to -> from; mcScaleSin.kcs the
            // same with sin(2 pi t / P), from halfway up to `to`, down to `from` and back. Each axis has its own P
            // (none, 0: it stays at `from`; fitted, the scripts then divide by 0). Added to the scale.
            auto wave = [&](float cycle) {
                const auto n = static_cast<uint64_t>(std::max(0.0f, cycle));
                if (n == 0) return 0.0f;
                return swing(part, [&](uint64_t on) {
                    const float a = 2.0f * kPi * static_cast<float>((now + on - m.start) % n) / static_cast<float>(n);
                    return ((m.a[5] != 0 ? std::sin(a) : -std::cos(a)) + 1.0f) / 2.0f;
                });
            };
            s.addScaleX += m.a[0] + (m.a[2] - m.a[0]) * wave(static_cast<float>(m.period));
            s.addScaleY += m.a[1] + (m.a[3] - m.a[1]) * wave(m.a[4]);
            break;
        }
        case Motion::Kind::Rotate: {
            // mcRot: one full turn every |period| frames on each axis, the period's sign giving the
            // direction.
            auto turn = [&](float signedPeriod) {
                float period = std::fabs(signedPeriod);
                if (period < 1) return 0.0f;
                // (Turned by more than 30 degrees a frame it is a flicker, not a turn: held.)
                float t = std::fmod(static_cast<float>(now - m.start) + (period >= 12 ? part : 0.0f), period);
                return 360.0f * t / period * (signedPeriod < 0 ? -1.0f : 1.0f);
            };
            s.rotation += turn(m.a[0]);
            s.rotX += turn(m.a[1]);
            s.rotY += turn(m.a[2]);
            break;
        }
        case Motion::Kind::Shake: {
            // motShake: the motion engine's triangle wave (native 42) with period 2 * frames / count,
            // so <count> straight half-swings out and back over the shake (a sharp jolt, not a sine).
            // An mcShake with a hold (a[3]) runs its cycle over frames + hold and is still after the
            // sway (mcShake.kcs: t = time mod (frames + hold), the wave while t < frames).
            const float cycle = static_cast<float>(m.period);
            const float frames = std::max(1.0f, cycle - m.a[3]);
            const float w = swing(part, [&](uint64_t on) {
                const float t = m.phase(now + on) * cycle;
                return m.a[2] > 0 && t < frames ? triangle(t, 2.0f * frames / m.a[2]) : 0.0f;
            });
            s.dx += m.a[0] * w;
            s.dy += m.a[1] * w;
            s.dz += m.a[4] * w;
            break;
        }
        case Motion::Kind::AddPos:
        case Motion::Kind::AddScale: {
            float k = easeCurve(p, static_cast<int>(m.a[5])) - 1.0f;
            if (m.kind == Motion::Kind::AddPos) {
                s.dx += m.a[0] * k;
                s.dy += m.a[1] * k;
            } else {
                s.addScaleX += m.a[0] * k;
                s.addScaleY += m.a[1] * k;
            }
            break;
        }
        case Motion::Kind::Settle: {
            // The curves of Tween::ease (motAScaleN as motAMoveN).
            float e = easeCurve(p, static_cast<int>(m.a[5]));
            s.scaleX *= m.a[0] + (1.0f - m.a[0]) * e;
            s.scaleY *= m.a[1] + (1.0f - m.a[1]) * e;
            s.rotation += m.a[2] * (1.0f - p);
            s.rotX += m.a[3] * (1.0f - p);
            s.rotY += m.a[4] * (1.0f - p);
            break;
        }
        case Motion::Kind::Path: {
            if (m.keys.empty()) break;
            uint64_t total = 0;
            for (const auto& k : m.keys) total += static_cast<uint64_t>(std::max(0.0f, k[0]));
            uint64_t t = now - m.start;
            if (m.loop && total > 0) t %= total;
            bool spline = m.a[0] != 0;
            if (spline) {
                // motSpline: from where the object was (time 0) through each key at its running
                // time. mcSpline: the loop's points twice over (from the last key at time 0), run
                // through once, then round its second lap: past x[N-2], t = t mod P + P with P the
                // time of the middle point.
                std::vector<float> xs, px, py;
                auto add = [&](float x, const std::array<float, 3>& k) { xs.push_back(x), px.push_back(k[1]), py.push_back(k[2]); };
                float tx = 0;
                if (m.loop) {
                    add(0, m.keys.back());
                    for (int lap = 0; lap < 2; ++lap) {
                        for (const auto& k : m.keys) add(tx += std::max(0.0f, k[0]), k);
                    }
                } else {
                    add(0, {0, m.a[1], m.a[2]});
                    for (const auto& k : m.keys) add(tx += std::max(0.0f, k[0]), k);
                }
                float tf = now < m.start ? 0.0f : static_cast<float>(now - m.start);
                if (m.loop && xs.size() >= 3) {
                    float lapEnd = xs[xs.size() - 2], period = xs[(xs.size() - 1) / 2];
                    if (period > 0 && tf >= std::floor(lapEnd)) tf = std::fmod(tf, period) + period;
                }
                if (part > 0 && now >= m.start) {
                    // (To a point given one frame, or none, it jumps.)
                    size_t next = 1;
                    while (next < xs.size() && xs[next] <= tf) ++next;
                    if (next < xs.size() && xs[next] - xs[next - 1] > 1) tf += part;
                }
                if (m.a[3] == 2) {
                    // motSpline_r / mcSpline_r: the angle (degrees from where the object was) on
                    // axis a[4]; a one-shot's end (a[2]) is already in the object's own angle.
                    const float v = fmmSpline(xs, px, tf) - (m.loop ? 0.0f : m.a[2]);
                    if (m.a[4] == 0) s.rotX += v;
                    else if (m.a[4] == 1) s.rotY += v;
                    else s.rotation += v;
                    break;
                }
                if (m.a[3] != 0) {
                    s.setScaleX = fmmSpline(xs, px, tf) / 100.0f;
                    s.setScaleY = fmmSpline(xs, py, tf) / 100.0f;
                    break;
                }
                s.hasPos = true;
                s.x = fmmSpline(xs, px, tf);
                s.y = fmmSpline(xs, py, tf);
                break;
            }
            // Walk the steps: a spline goes from the previous point to its own over its frames; a
            // quake sits at each point for its frames.
            auto point = [&](size_t i) {
                size_t n = m.keys.size();
                return std::array<float, 2>{m.keys[(i + n) % n][1], m.keys[(i + n) % n][2]};
            };
            std::array<float, 2> from = spline ? point(m.keys.size() - 1) : std::array<float, 2>{0, 0};
            std::array<float, 2> at = spline ? point(m.keys.size() - 1) : std::array<float, 2>{0, 0};
            bool done = true;
            for (size_t i = 0; i < m.keys.size(); ++i) {
                uint64_t f = static_cast<uint64_t>(std::max(0.0f, m.keys[i][0]));
                auto to = point(i);
                if (t < f) {
                    float u = static_cast<float>(t) / static_cast<float>(f);
                    if (spline) {
                        // Catmull-Rom through the loop's points.
                        auto p0 = point(static_cast<long>(i) - 2), p1 = from, p2 = to, p3 = point(i + 1);
                        for (int c = 0; c < 2; ++c) {
                            at[c] = 0.5f * (2 * p1[c] + (-p0[c] + p2[c]) * u + (2 * p0[c] - 5 * p1[c] + 4 * p2[c] - p3[c]) * u * u +
                                            (-p0[c] + 3 * p1[c] - 3 * p2[c] + p3[c]) * u * u * u);
                        }
                    } else {
                        // motQuake holds each key's offset for its frames: jumps, not slides.
                        at = to;
                    }
                    done = false;
                    break;
                }
                t -= f;
                from = to;
                at = to;
            }
            (void)done;
            if (spline) {
                s.hasPos = true;
                s.x = at[0];
                s.y = at[1];
            } else {
                s.dx += at[0];
                s.dy += at[1];
            }
            break;
        }
        case Motion::Kind::Pendulum: {
            // motPend runs `period` frames and then ends; mcPend repeats.
            uint64_t t = now - m.start;
            if (!m.loop && t >= m.period) break;
            const float w = swing(part, [&](uint64_t on) {
                return triangle(static_cast<float>(m.loop ? (t + on) % static_cast<uint64_t>(std::max(1.0f, m.a[0])) : t + on), m.a[0]);
            });
            s.rotation += std::sin(w * kPi / 2) * m.a[1];
            break;
        }
        case Motion::Kind::ScaleSaw: {
            auto saw = [&](float from, float to, float len) {
                uint64_t cycle = static_cast<uint64_t>(std::max(1.0f, len));
                float t = static_cast<float>((now - m.start) % cycle) + (cycle > 1 ? part : 0.0f);
                return (from + (to - from) * t / static_cast<float>(cycle)) / 100.0f;
            };
            s.setScaleX = saw(m.a[0], m.a[2], m.a[4]);
            s.setScaleY = saw(m.a[1], m.a[3], m.a[5]);
            break;
        }
        case Motion::Kind::Fade: {
            // mcFade: t = elapsed mod (P + hold); k = |triangle(t, 2P)| (0 -> 1 -> 0 over P) while
            // t < P, else 0; opacity round(from + (to - from) k), clamped.
            uint64_t cycle = static_cast<uint64_t>(std::max<uint32_t>(1, m.period)) + static_cast<uint64_t>(std::max(0.0f, m.a[2]));
            const float k = swing(part, [&](uint64_t on) {
                const uint64_t ti = (now + on - m.start) % cycle;
                return ti < m.period ? std::fabs(triangle(static_cast<float>(ti), 2.0f * static_cast<float>(m.period))) : 0.0f;
            });
            s.fineAlpha = std::clamp(m.a[0] + (m.a[1] - m.a[0]) * k, 0.0f, 255.0f);
            s.setAlpha = std::clamp(static_cast<int32_t>(std::lround(m.a[0] + (m.a[1] - m.a[0]) * k)), 0, 255);
            break;
        }
        case Motion::Kind::Disp: {
            // mcDisp (mot.int): t = elapsed mod the sum; shown from the start, each phase whose end
            // t has reached turns it over (`if (acc + d > t) break; acc += d; disp = 1 - disp`).
            const uint64_t ti = (now - m.start) % std::max<uint64_t>(1, m.period);
            float acc = 0;
            int32_t disp = 1;
            for (const auto& k : m.keys) {
                if (acc + k[0] > static_cast<float>(ti)) break;
                acc += k[0];
                disp = 1 - disp;
            }
            s.setVisible = disp;
            break;
        }
        case Motion::Kind::CFade: {
            // mcCFade (mot.int): t = elapsed mod P; k = |triangle(t, 2P)|; each byte of the
            // object's colour (blue, green, red, alpha) round(from + (to - from) k), clamped. The
            // alpha byte is the opacity mcFade and pAlpha write.
            const float k = swing(part, [&](uint64_t on) {
                const uint64_t ti = (now + on - m.start) % std::max<uint64_t>(1, m.period);
                return std::fabs(triangle(static_cast<float>(ti), 2.0f * static_cast<float>(m.period)));
            });
            uint32_t c = 0;
            for (size_t b = 0; b < 4 && b < m.keys.size(); ++b) {
                const auto& ch = m.keys[b];
                const int32_t v = std::clamp(static_cast<int32_t>(std::lround(ch[0] + (ch[1] - ch[0]) * k)), 0, 255);
                c |= static_cast<uint32_t>(v) << (8 * b);
            }
            s.hasColor = true;
            s.color = c;
            s.setAlpha = static_cast<int32_t>(c >> 24);
            s.fineAlpha = m.keys.size() > 3 ? std::clamp(m.keys[3][0] + (m.keys[3][1] - m.keys[3][0]) * k, 0.0f, 255.0f) : 0.0f;
            break;
        }
        case Motion::Kind::None: break;
        }
    }
    return s;
}

bool motionMoves(const Motion& m, uint64_t frame, bool turns) {
    if (frame < m.start || !m.active(frame)) return false;
    switch (m.kind) {
    case Motion::Kind::None:
    case Motion::Kind::Disp: return false;
    case Motion::Kind::Path: return m.a[0] != 0 && (turns || m.a[3] == 0);  // (a quake only jumps)
    case Motion::Kind::ScaleCos:
    case Motion::Kind::SwingScale:
    case Motion::Kind::ScaleSaw:
    case Motion::Kind::AddScale:
    case Motion::Kind::Settle:
    case Motion::Kind::Pendulum: return turns;
    case Motion::Kind::Rotate:
        return turns && std::any_of(m.a, m.a + 3, [](float period) { return std::fabs(period) >= 12; });
    default: return true;
    }
}

bool drawsOutside(const Stage& stage, float from, float to, int32_t mplFaceFrom) {
    auto out = [&](float depth) { return depth < from || depth >= to; };
    auto plane = [&](int32_t n) {
        auto p = stage.planes.find(n);
        if (p != stage.planes.end() && !p->second.visible && p->second.motions.empty()) return false;
        return out(p != stage.planes.end() && !std::isnan(p->second.depth) ? p->second.depth : defaultPlaneDepth(n));
    };
    for (const auto& [n, p] : stage.planes) {
        if (n != kCameraPlane && plane(n)) return true;
    }
    for (size_t l = 0; l < stage.layers.size(); ++l) {
        const bool bank = l == static_cast<size_t>(Layer::Mpl);
        for (const auto& [i, img] : stage.layers[l]) {
            if (!bank ? plane(img.plane) : i < mplFaceFrom && out(std::isnan(img.depth) ? defaultDepth(Layer::Mpl, i, mplFaceFrom) : img.depth))
                return true;
        }
    }
    return std::any_of(stage.particles.begin(), stage.particles.end(), [&](const auto& p) { return p.second.effect && out(p.second.depth); });
}

std::vector<MosaicLevel> mosaicLevels(const Transition& tr, int32_t width, int32_t height) {
    const bool there = tr.kind == Transition::Kind::FadeMosaic;
    const uint32_t n = there ? tr.frames : tr.frames / 2;
    std::vector<MosaicLevel> out{{1, 0, 0, 255, width, height}};
    for (uint32_t i = 1; i < n; ++i) {
        const float at = static_cast<float>(i) / static_cast<float>(n);
        const auto block = static_cast<int32_t>(at * (static_cast<float>(tr.mosaic) - 1.0f) + 1.0f);
        if (block == out.back().block) continue;
        out.push_back({block, i, 0, there ? 255 - static_cast<int32_t>(at * 255.0f) : 255, (width - 1 + block) / block + 1,
                       (height - 1 + block) / block + 1});
    }
    if (there) return out;
    // The way back, last first: each takes the mirrored one's time after the first half. The two change places in
    // pairs, so the middle one of an odd count keeps the time it had, and comes as soon as the one before it would.
    const size_t count = out.size();
    std::vector<MosaicLevel> back = out;
    for (size_t k = 0; k < count / 2; ++k) {
        back[k].time = out[count - 1 - k].time + n;
        back[count - 1 - k].time = out[k].time + n;
    }
    for (size_t k = count; k-- > 0;) {
        back[k].picture = 1;
        out.push_back(back[k]);
    }
    return out;
}

int32_t mosaicLevelAt(const std::vector<MosaicLevel>& levels, uint32_t t) {
    for (size_t k = 0; k < levels.size(); ++k) {
        if (t < levels[k].time) return static_cast<int32_t>(k == 0 ? 0 : k - 1);
    }
    // Past the last: `rwmos` keeps showing what it showed, `rfmos` nothing of the old screen.
    if (levels.empty() || levels.back().picture == 0) return -1;
    return static_cast<int32_t>(levels.size()) - 2;
}

bool moves(const Stage& stage, uint64_t frame) {
    const Transition& tr = stage.transition;
    if (tr.active(frame) && frame >= tr.start + tr.delay && tr.frames > 1 && tr.kind != Transition::Kind::FadeMosaic && tr.kind != Transition::Kind::Mosaic) return true;
    if (std::any_of(stage.planeFades.begin(), stage.planeFades.end(), [&](const Transition& f) { return f.active(frame) && f.frames > 1; }))
        return true;
    auto any = [&](const auto& object, uint64_t at, bool turns) {
        return object.x.moves(at) || object.y.moves(at) || object.alpha.moves(at) ||
               std::any_of(object.motions.begin(), object.motions.end(), [&](const Motion& m) { return motionMoves(m, at, turns); });
    };
    for (const auto& [n, p] : stage.planes) {
        // (Its images may show through another plane's window, whatever it is itself: they are asked below.)
        if (n != kCameraPlane && !p.visible && p.motions.empty()) continue;
        if (any(p, frame, true) || (p.raster && p.wave.dir >= 0 && !p.shape.empty())) return true;
        // The afterimages of a plane that stands go on to where it is.
        for (int32_t k = p.after.count > 0 ? p.after.steps() : 0; k > 0; --k) {
            const auto back = static_cast<uint64_t>(k);
            if (frame >= back && any(p, frame - back, true)) return true;
        }
    }
    for (size_t l = 0; l < stage.layers.size(); ++l) {
        const bool bank = l == static_cast<size_t>(Layer::Mpl);
        for (const auto& [i, img] : stage.layers[l]) {
            if (!img.visible && img.motions.empty()) continue;
            if (any(img, frame, bank)) return true;
            if (!bank) continue;
            if (img.scaleX.moves(frame) || img.scaleY.moves(frame) || img.emoteFading(frame)) return true;
            // The pose, where it was foreseen (ScenePlayer::foreseeEmotes).
            const EmoteAhead* way = img.emotePlayer ? img.emotePlayer->ahead(frame) : nullptr;
            if (way && way->moves) return true;
        }
    }
    // The particles, where they were foreseen (ScenePlayer::foreseeParticles).
    return std::any_of(stage.particles.begin(), stage.particles.end(), [&](const auto& o) {
        const ParticleLayer& p = o.second;
        if (!p.effect) return false;
        const ParticleAhead* way = p.effect->ahead(frame);
        return p.alpha.moves(frame) || (way && way->moves && p.alpha.value(frame) > 0);
    });
}

void setImageMode(StageImage& img, uint8_t mode, bool eachFrame) {
    img.filter = mode;
    // Only an object the slot has loaded (record +288) is marked.
    if (eachFrame && (!img.parts.empty() || img.solid)) img.filterPending = true;
}

void loadImageMode(StageImage& img) {
    img.filterApplied = img.filter ? std::string(1, static_cast<char>('0' + img.filter)) : std::string();
    img.filterPending = false;
}

void stepImageMode(StageImage& img) {
    if (!std::exchange(img.filterPending, false)) return;
    if (img.filter == 0) loadImageMode(img);
    else if (!img.parts.empty()) img.filterApplied += static_cast<char>('0' + img.filter);
}

int32_t loadSide(int32_t side, float scale) {
    const float p = static_cast<float>(side) * scale;  // the product in float, then + 0.5 and floor
    return static_cast<int32_t>(std::floor(static_cast<double>(p + 0.5f)));
}

float recordScale(const StageImage& img, uint64_t frame, int axis) {
    const float r = axis == 0 ? img.recordScaleX : img.recordScaleY;
    if (!std::isnan(r)) return r;
    return static_cast<float>((axis == 0 ? img.scaleX : img.scaleY).value(frame)) / 100.0f;
}

ImageLoad imageLoad(const StageImage& img, uint64_t frame, bool resizeAfterBlur) {
    ImageLoad l;
    if (img.loadPending) {
        l.scaleX = recordScale(img, frame, 0);
        l.scaleY = recordScale(img, frame, 1);
        l.blurX = img.blurX, l.blurY = img.blurY;
    } else {
        l.scaleX = img.loadScaleX, l.scaleY = img.loadScaleY;
        l.blurX = img.loadBlurX, l.blurY = img.loadBlurY;
    }
    const int32_t cw = img.loadCanvasW, ch = img.loadCanvasH;
    if (cw <= 0 || ch <= 0) return l;
    // sscript resizes when either scale is not 1 (Fruit 0x06ebf1..0x06ec76).
    if (l.scaleX != 1.0f || l.scaleY != 1.0f) {
        l.width = loadSide(cw, l.scaleX);
        l.height = loadSide(ch, l.scaleY);
        if (l.width <= 0 || l.height <= 0) {
            l.empty = true;
            l.width = l.height = 0;
            return l;
        }
    }
    if (resizeAfterBlur && (l.blurX > 0 || l.blurY > 0)) {
        // The canvas the first resize left (kcImage's (int)(canvas x f + 0.5), the blur keeps it).
        int32_t w = cw, h = ch;
        if (l.width > 0) {
            const float fx = static_cast<float>(l.width) / static_cast<float>(cw);
            const float fy = static_cast<float>(l.height) / static_cast<float>(ch);
            const float px = static_cast<float>(cw) * fx, py = static_cast<float>(ch) * fy;
            w = static_cast<int32_t>(px + 0.5f), h = static_cast<int32_t>(py + 0.5f);
        }
        const int32_t w2 = loadSide(w, l.scaleX), h2 = loadSide(h, l.scaleY);
        if (w2 <= 0 || h2 <= 0) l.empty = true;
        else if (w2 != w || h2 != h) l.width2 = w2, l.height2 = h2;
    }
    return l;
}

}  // namespace nyan::cs2
