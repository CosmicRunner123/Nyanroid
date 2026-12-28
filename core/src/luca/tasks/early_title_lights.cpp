// The lights of LITBUS_WIN32.exe's title: early_title_lights.hpp. Addresses are that exe's.

#include "nyan/luca/tasks/early_title_lights.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace nyan::luca {

namespace {

constexpr float kFastMs = 149.0f;  // 0x95
constexpr int kNextLength = 2500;  // 0x9c4

// 0x7ba4b0: the quarter each light crosses the middle in, for four throws: 0 right and down, 1 right and up, 2 left and up, 3 left
// and down.
constexpr std::array<std::array<uint8_t, 8>, 4> kQuarters{{{0, 2, 1, 3, 0, 2, 1, 3}, {1, 3, 2, 0, 1, 3, 2, 0}, {2, 0, 3, 1, 2, 0, 3, 1}, {3, 1, 0, 2, 3, 1, 0, 2}}};

int sizeAt(int own, int depth, int width) { return (((own * depth * 3) / 4) / 600 + own / 4) * width / 960; }

bool nearPlane(int depth) { return depth >= 0x122 && depth <= 0x136; }

int depthOf(float z) {
    const float depth = z + 300.0f;
    return static_cast<int>(depth < 0.0f ? 0.0f : 600.0f <= depth ? 600.0f : depth);
}

}  // namespace

void EarlyTitleLights::begin(int howMany, double now, int passed, int stepLength) {
    count = howMany;
    step.fill(0);
    start.fill(now - passed);
    length.fill(stepLength);
}

void EarlyTitleLights::newPoints(RandomGenerator& random, bool whole, int first, int amount, bool central) {
    if (whole) first = 0, amount = kPoints;
    for (auto& way : points) {
        for (int i = first; i < first + amount; ++i) {
            Point& p = way[static_cast<size_t>(i)];
            p.x = static_cast<float>(random.next() % 800 - 400);
            p.y = static_cast<float>(random.next() % 600 - 300);
            p.z = static_cast<float>(random.next() % 700 - 350);
        }
    }
    if (!central) return;
    const auto& quarters = kQuarters[static_cast<size_t>(random.next() & 3)];
    for (size_t i = 0; i < points.size(); ++i) {
        Point &in = points[i][3], &middle = points[i][4], &out = points[i][5];
        const auto away = [](float v) { return v < 0.0f ? v - 80.0f : v + 80.0f; };
        in.x = away(static_cast<float>(random.next() % 600 - 300));
        in.y = away(static_cast<float>(random.next() % 480 - 240));
        if (in.z > 0.0f) in.z *= 0.8f;
        const bool right = quarters[i] == 0 || quarters[i] == 1, down = quarters[i] == 0 || quarters[i] == 3;
        in.x = right ? std::fabs(in.x) : -std::fabs(in.x);
        in.y = down ? std::fabs(in.y) : -std::fabs(in.y);
        in.x *= 1.2f, in.y *= 1.2f, in.z *= 1.2f;
        middle.x *= 0.08f, middle.y *= 0.08f, middle.z *= 0.08f;
        out = {-in.x, -in.y, -in.z};
    }
}

void EarlyTitleLights::narrow(double now) {
    for (auto& way : points)
        for (Point& p : way) p.x *= 0.1f, p.y *= 0.1f, p.z = p.z * 0.2f - 150.0f;
    narrowedAt = now;
}

int EarlyTitleLights::timeOf(int light, double now) const {
    const size_t i = static_cast<size_t>(light);
    return static_cast<int>(static_cast<int64_t>(now - start[i]) * 1000 / std::max(length[i], 1));
}

EarlyTitleLights::Point EarlyTitleLights::onCurve(int light, int milliseconds) const {
    const float t = static_cast<float>(milliseconds) / 1000.0f;
    const float square = t * t, cube = square * t;
    const std::array<float, 4> w{((square * 3.0f - cube) - t * 3.0f + 1.0f) / 6.0f, ((cube * 3.0f - square * 6.0f) + 4.0f) / 6.0f,
                                 ((square * 3.0f - cube * 3.0f) + t * 3.0f + 1.0f) / 6.0f, cube / 6.0f};
    const auto& way = points[static_cast<size_t>(light)];
    const int from = std::max(step[static_cast<size_t>(light)], 0);
    Point sum;
    for (int i = 0; i < 4; ++i) {
        const Point& p = way[static_cast<size_t>((from + i) % kPoints)];
        const float part = w[static_cast<size_t>(i)];
        sum.x += p.x * part, sum.y += p.y * part, sum.z += p.z * part;
    }
    return sum;
}

EarlyTitleLights::Spot EarlyTitleLights::fly(int light, const Frame& frame, RandomGenerator& random) {
    const size_t i = static_cast<size_t>(light);
    if (frame.fast) start[i] -= kFastMs;
    const Point at = onCurve(light, timeOf(light, frame.now));
    const float away = 400.0f - at.z;
    const int depth = depthOf(at.z);
    Spot spot;
    spot.x = (static_cast<float>(frame.width) * (at.x * 800.0f / away)) / 800.0f + static_cast<float>(frame.width / 2);
    spot.y = (static_cast<float>(frame.height) * (at.y * 700.0f / away)) / 600.0f + static_cast<float>(frame.height / 2);
    spot.width = sizeAt(frame.pictureWidth, depth, frame.width);
    spot.height = sizeAt(frame.pictureHeight, depth, frame.width);
    spot.alpha = depth * 0x37 / 600 + 200;
    spot.leavesRing = nearPlane(depth);

    if (frame.now - start[i] >= length[i]) {
        if (++step[i] >= kPoints) step[i] = 0;
        start[i] = frame.now;
        length[i] = kNextLength;
        if (light == 0) {
            if (step[0] == 8) newPoints(random, false, 16, 16, false);
            if (step[0] == 24) newPoints(random, false, 0, 16, true);
        }
    }
    return spot;
}

EarlyTitleLights::Spot EarlyTitleLights::flyRound(const Frame& frame) {
    if (frame.fast) start[0] -= kFastMs, narrowedAt -= kFastMs;
    const Point at = onCurve(0, timeOf(0, frame.now));
    const float turn = ((-135.0f - static_cast<float>(static_cast<int>(frame.now - narrowedAt)) * 360.0f / 3800.0f) * 6.28318548f) / 360.0f;
    const float away = 400.0f - at.z;
    const int depth = depthOf(at.z);
    const float x = std::cos(turn) * 70.0f + at.x * 800.0f / away;
    const float y = std::sin(turn) * 50.0f + at.y * 700.0f / away;
    Spot spot;
    spot.x = static_cast<float>(static_cast<int>(x) * frame.width / 800 + frame.width * 0x339 / 960);
    spot.y = static_cast<float>(static_cast<int>(y) * frame.height / 600 + 0x25d);
    spot.width = sizeAt(frame.pictureWidth, depth, frame.width);
    spot.height = sizeAt(frame.pictureHeight, depth, frame.width);
    spot.alpha = depth * 0x37 / 600 + 200;
    spot.leavesRing = nearPlane(depth);
    if (frame.now - start[0] >= length[0]) {
        if (++step[0] >= kPoints) step[0] = 0;
        start[0] = frame.now;
        length[0] = 1000;
    }
    return spot;
}

bool EarlyTitleLights::grow(int ring, RingSpot& out) {
    Ring& r = rings[static_cast<size_t>(ring)];
    if (r.length == 0) return false;
    out.x = static_cast<float>(r.x), out.y = static_cast<float>(r.y);
    out.radius = static_cast<float>(r.age) * 1.875f * 2.0f;
    out.alpha = r.age > 0x1e ? std::min((r.length - r.age) * 0xff / (r.length - 0x1e), 0xff) : 0xff;
    if (++r.age >= r.length) r.length = 0;
    return true;
}

}  // namespace nyan::luca
