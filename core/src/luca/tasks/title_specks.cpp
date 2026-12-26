#include "nyan/luca/tasks/title_specks.hpp"

#include <cmath>

#include "nyan/luca/draw.hpp"

namespace nyan::luca {

// Every address here is CARTAGRA.exe's.
namespace {

constexpr float kPi = 3.1415927410125732f;          // 0x140518260
constexpr float kQuarter = 1.5707963705062866f;     // 0x1405180b0
constexpr double kPiWide = 3.1415927410125732;      // 0x140518180: the float's value
constexpr float kFullSize = 70.0f;                  // 0x140518534: pixels; the picture's cells lie so far apart, too
constexpr int kCell = 70;
constexpr int kBatch = 2200;

// The largest whole width of a kind (0: 0x140517fb8, 1: 0x140517fe8).
float ofKind(int kind, float width) {
    if (kind == 0) return width * 0.4f;
    if (kind == 1) return width * 0.6f;
    return width;
}

float radians(int degrees) { return static_cast<float>(degrees) * kPi / 180.0f; }

}  // namespace

// Along its angle, faster the larger it is. (The angles are measured upwards, the screen's y goes down.)
void TitleSpeck::blow() {
    const float now = size * speed;
    speedX = std::cos(angle) * now;
    speedY = std::sin(angle) * -now;
}

void TitleSpeck::chooseCell() {
    swingX = std::cos(angle + kQuarter);
    swingY = std::sin(angle + kQuarter);
    sourceSize = kind == 1 ? 40.0f : kind == 2 ? 16.0f : kFullSize;
    sourceY = (kFullSize - sourceSize) * 0.5f;
    sourceX = static_cast<float>(kind * kCell) + sourceY;
}

void TitleSpeck::place(const Frame& frame, int newKind, int time, int percentFrom, int percentTo, bool rises) {
    kind = newKind;
    swingTime = 10000;
    swing = 4.0f;
    speed = static_cast<float>(frame.height) * 1000.0f / 600.0f * 60.0f / static_cast<float>(time) / 3.0f * 0.9f;
    const int from = static_cast<int>(static_cast<float>(percentFrom) / 100.0f * 1000.0f);
    const int to = static_cast<int>(static_cast<float>(percentTo) / 100.0f * 1000.0f);
    size = static_cast<float>(frame.random->between(from, to)) / 1000.0f;
    angle = radians(frame.random->next() % 20 + 260);
    blow();
    x = static_cast<float>(frame.random->between(0, frame.width));
    y = static_cast<float>(frame.random->between(0, frame.height));
    used = true;
    alpha.put(255);
    if (rises) alpha.rise(60);
    chooseCell();
    since = frame.now;
}

void TitleSpeck::step(const Frame& frame) {
    if (!used || frame.now - since < 0.0) return;
    float half = ofKind(kind, size * kFullSize) * 0.5f;
    x = static_cast<float>(static_cast<double>(speedX) * frame.units + static_cast<double>(x));
    y = static_cast<float>(static_cast<double>(speedY) * frame.units + static_cast<double>(y));
    const float edge = y - half;
    if (speedY <= 0.0f ? edge < 0.0f : static_cast<float>(frame.height) <= edge) used = false;
    if (!used) {
        // Along the top and then down the right side, as if that were one line.
        const int at = frame.random->between(0, frame.width + frame.height);
        if (at < frame.width) {
            y = -kFullSize;
            x = static_cast<float>(at);
            angle = radians(280 - frame.random->next() % 20);
        } else {
            y = static_cast<float>(at - frame.width);
            x = static_cast<float>(frame.width + kCell);
            angle = radians(frame.random->next() % 20 + 260);
        }
        blow();
        used = true;
        since = frame.now;
        chooseCell();
    }
    const double time = frame.now - since;
    const float swung = std::sin(static_cast<float>((time + time) * kPiWide / static_cast<double>(swingTime))) * swing * size;
    width = height = ofKind(kind, size * kFullSize) * sourceSize / kFullSize;
    half = ofKind(kind, size * kFullSize) * 0.5f;
    top = width * 0.5f + (swung * swingY + (y - half));
    left = width * 0.5f + ((x - half) + swung * swingX);
}

bool TitleSpeck::colour(double now, int alphaNow, uint32_t& argb) const {
    if (!used || now - since < 0.0) return false;
    const uint32_t strength = kind > 1 ? 0xff : 0xdc;
    uint32_t a = 0xff * (static_cast<uint32_t>(alphaNow) * strength / 0xff) / 0xff;
    if (a > 0xff) a = 0xff;
    argb = a << 24 | 0xffffff;
    return true;
}

void TitleSpecks::place(const TitleSpeck::Frame& frame, RandomGenerator& choice) {
    for (int i = 0; i < kCount; ++i) {
        TitleSpeck& speck = specks_[static_cast<size_t>(i)];
        if (i < 250) {
            // Of every kind.
            int kind = choice.next() % 3;
            if (kind == 0) kind = (choice.next() % 6) & 2;
            if (kind == 1) kind = choice.next() % 2 + 1;
            speck.place(frame, kind, kind == 2 ? 25000 : kind == 1 ? 17000 : 12500, kind == 0 ? 30 : 60, 100, true);
        } else if (i < 370) {
            speck.place(frame, 1, 19000, 40, 80, true);
        } else {
            speck.place(frame, 2, 27000, 50, 70, true);
        }
    }
}

void TitleSpecks::step(const TitleSpeck::Frame& frame) {
    for (TitleSpeck& speck : specks_) speck.step(frame);
}

void TitleSpecks::fall(int frames, const MotionRules& rules) {
    for (TitleSpeck& speck : specks_) speck.alpha.fall(frames, rules);
}

void TitleSpecks::fadeOut(int frames, const MotionFrame& motion, const MotionRules& rules) {
    for (TitleSpeck& speck : specks_) {
        speck.alpha.look(motion, rules);
        speck.alpha.put(speck.alpha.value());
        speck.alpha.fall(frames, rules);
    }
}

void TitleSpecks::draw(Canvas& canvas, DrawParams& params, double now, const MotionFrame& motion, const MotionRules& rules) {
    canvas.beginBatch(params, params.texture, kBatch);
    for (TitleSpeck& speck : specks_) {
        speck.alpha.look(motion, rules);
        uint32_t argb = 0;
        if (!speck.colour(now, speck.alpha.value(), argb)) continue;
        canvas.batchRect(params, argb, argb, argb, argb, speck.left, speck.top, speck.width, speck.height, speck.sourceX, speck.sourceY,
                         speck.sourceSize, speck.sourceSize);
    }
    canvas.endBatch(params);
}

}  // namespace nyan::luca
