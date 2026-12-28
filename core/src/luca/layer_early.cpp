// The scene's layers of an engine that counts in whole frames (ImageRules::early): LITBUS_WIN32.exe. What it shares with the
// others is in image_layer.cpp. Its layers have no faders in their position, no moving scissor, one shake and one arc.
//
// Compile with -ffp-contract=off, as image_layer.cpp.
#include "nyan/luca/image_layer.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "nyan/luca/image.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {
namespace {

constexpr float kPi = 3.14159274f;

float sine(float x) { return static_cast<float>(std::sin(static_cast<double>(x))); }
float cosine(float x) { return static_cast<float>(std::cos(static_cast<double>(x))); }
// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int.
int cut(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
float whole(float v) { return static_cast<float>(static_cast<int>(v)); }

}  // namespace

// LITBUS_WIN32.exe 0x464eb0. In the exe's order.
void Layer::applyEarly() {
    const MotionRules& motionRules = services().motionRules;
    Asked& a = asked;
    if (std::exchange(a.init, false)) reset();
    const auto take = [](int& from, float& to) {
        if (from != kUnset) to = static_cast<float>(std::exchange(from, kUnset));
    };
    if (a.x != kUnset) place[0].x.put(static_cast<float>(std::exchange(a.x, kUnset)));
    if (a.y != kUnset) place[0].y.put(static_cast<float>(std::exchange(a.y, kUnset)));
    take(a.baseX, baseX), take(a.baseY, baseY), take(a.baseZ, baseZ);
    take(a.width, width), take(a.height, height);

    if (a.scissor[0] != kUnset) {  // LITBUS_WIN32.exe 0x4668c0
        const bool shape = a.scissor[0] >= 1 && a.scissor[0] <= 10 && a.scissor[2] == 0 && a.scissor[3] == 0;
        clipShape = shape ? a.scissor[0] : 0;
        for (size_t i = 0; i < 4; ++i) scissor[i] = shape ? int16_t{0} : static_cast<int16_t>(a.scissor[i]);
        a.scissor.fill(kUnset);
    }
    if (a.alphaNow >= 0) alpha.putAlpha(std::exchange(a.alphaNow, int16_t{-1}), motionRules);
    if (a.alpha >= 0) {
        if (a.alphaWays == 0) {
            alpha.glide(a.alpha, a.alphaFrames, 0);
        } else {
            alpha.swing(a.alpha, a.alphaFrames, a.alphaWays);
            alpha.keep = a.alphaKeep;
        }
        a.alpha = -1;
        a.alphaFrames = 0;
        a.alphaWays = a.alphaKeep = 0;
    }
    for (size_t i = 0; i < 3; ++i) {
        if (a.turn[i] == kUnset) continue;
        turn[i].set(static_cast<float>(std::exchange(a.turn[i], kUnset)), 0.0f, 0.0f, 0);
        a.turnFrames[i] = 0;
    }
    takeScale(a.zoom);
    if (a.fill >= 0) fill = std::exchange(a.fill, -1);
    if (a.shake[0].frames >= 0) {
        takeShake(a.shake[0], shake[0]);
        shake[0].waveTime = 1.0f;
        shake[0].wave = 1;
    }

    MoveRequest& m = askedMove[0];
    if (moveAsked(m.kind)) {
        if (m.kind == 20) setLoopMove(cut(m.frames), m.x, m.y, a.loopPause);
        else setMove(m.kind, m.x, m.y, cut(m.frames), -1);
        m.kind = noMove();
        m.frames = m.delay = -1.0f;
    }
    for (EndlessRequest& e : a.endless) {
        // Both for the one shake: the second takes the first one's place.
        if (e.kind == 7) shake[0].setEndless(e.frames, e.count, e.x, -e.y, e.pause, 0.0f, 1);
        if (e.kind == 1) setLoopMove(e.frames, e.x, e.y, 0);
        e.kind = -1;
    }
    if (a.wave.state >= 0) {
        if (a.wave.frames == 0) {
            wave.fader.finishWhole();
            wave.state = 0;
        } else if (wave.state == 0 || wave.frames != a.wave.frames || wave.from != a.wave.from || wave.to != a.wave.to ||
                   wave.pause != a.wave.pause) {
            wave.from = a.wave.from;
            wave.to = a.wave.to;
            wave.pause = a.wave.pause;
            wave.state = a.wave.state;
            wave.frames = a.wave.frames;
        }
        a.wave.state = -1;
    }
    if (a.arc[0].frames >= 0) {
        // Its place starts as the one that was asked for has it.
        arc[0] = a.arc[0];
        arc[0].elapsed = 0.0f;
        arc[0].stopAtStart = 0;
        a.arc[0].frames = -1;
    }

    if (a.stop != 0) {
        shake[0].reset();
        scale.breath = scale.swingX = scale.swingY = 0.0f;
        scale.withSine = false;
        shakeList.stop();
        shakeList.again = false;
        spinFrames = 0;
        for (Turn& t : turn) t.stopSwing();
        a.stop = 0;
        const int8_t keep = arc[0].keep;
        arc[0] = {};
        arc[0].keep = keep;
    }
    if (a.visible >= 0) visible = std::exchange(a.visible, int8_t{-1}) != 0;
    if (a.shakeList >= 0) {
        shakeList.set(shakeKeys(a.shakeList), false);
        a.shakeList = kUnset;
    }
    if (a.shakeListAgain >= 0) shakeList.set(shakeKeys(a.shakeListAgain), true);
    if (a.shakeListAgain == -1) shakeList.stop();
    a.shakeListAgain = kUnset;
}

// LITBUS_WIN32.exe 0x462ef0.
void Layer::updateEarly() {
    const MotionFrame& frame = services().motion;
    const MotionRules& motionRules = services().motionRules;
    int step = lastUpdate_ == 0.0 ? 1 : static_cast<int>(frame.step);
    if (lastUpdate_ == frame.now) step = 0;
    if (followsSkipping && (frame.skipping || frame.restoring || frame.rushing)) {
        if (alpha.keep == 0 || frame.hurrying || frame.restoring || frame.rushing) alpha.finishWhole();
        wait = 0.0f;
        arc[0].cut();
    }
    shake[0].step(frame, motionRules);
    shakeList.step(frame);
    lastUpdate_ = frame.now;
    if (wait == 0.0f) {
        Move& m = move[0];
        if (m.elapsed == 0.0f && !m.keys.empty()) {
            const MoveKey key = m.keys.front();
            if (key.frames < 0.0f) {
                place[0].put(key.x, key.y);
                m.keys = {};
            } else {
                const int frames = cut(key.frames);
                if (frames < 1) {
                    place[0].put(key.x, key.y);
                } else {
                    m.fromX = place[0].x.value(), m.fromY = place[0].y.value();
                    m.toX = key.x, m.toY = key.y;
                    m.frames = static_cast<int16_t>(frames);
                }
                m.kind = static_cast<int16_t>(cut(key.kind));
                m.keys = m.keys.subspan(1);
            }
        }
        if (m.frames > 0) {
            if (m.kind / 10 == 0 && !frame.taskForbids && followsSkipping &&
                (frame.skipping || frame.heldByRestoring() || frame.swiped)) {
                finishMove();
            } else if (m.delay != 0.0f) {
                m.delay = std::max(0.0f, m.delay - static_cast<float>(step));
            } else {
                const float length = static_cast<float>(m.frames);
                const float done = layerMoveEaseWhole(m.kind, m.elapsed, length);
                place[0].put(((m.toX - m.fromX) * done) / length + m.fromX, ((m.toY - m.fromY) * done) / length + m.fromY);
                m.elapsed += static_cast<float>(frame.step);
                if (length < m.elapsed) {
                    m.elapsed = 0.0f;
                    if (m.kind / 10 == 2) {
                        place[0].put(whole(m.fromX), whole(m.fromY));
                        m.delay = static_cast<float>(m.againDelay);
                    } else {
                        m.frames = 0;
                        place[0].put(whole(m.toX), whole(m.toY));
                    }
                }
            }
        }
        stepLayerArcs(arc, frame, place[0]);
    }
    if (baseFollows) baseX = place[0].x.value(), baseY = place[0].y.value();
    for (Turn& t : turn) t.step(frame, motionRules);
    scale.step(frame, motionRules);
    if (scale.plain() && !scale.endless() && scale.quake == 0.0f) {  // LITBUS_WIN32.exe 0x485870
        scaleX = scaleY = 1.0f;
        scaleCentreX = width * 0.5f;
        scaleCentreY = height * 0.5f;
    } else {
        scaleX = scale.now.x;
        scaleY = scale.now.y;
        scaleCentreX = whole(scale.now.centreX);
        scaleCentreY = whole(scale.now.centreY);
    }
    scaleMode = scale.centreMode;
    alpha.stepOwn(frame, motionRules);
    wave.runsWhileHeld = true;
    wave.step(frame, motionRules, alpha);
}

// LITBUS_WIN32.exe 0x463990. A scissor goes with the layer's shake alone, a layer as large as the screen is never cut, and it is
// scaled after it is turned.
void Layer::prepareEarly() {
    updateEarly();
    const float screenW = static_cast<float>(world_.width()), screenH = static_cast<float>(world_.height());
    float rx = x(), ry = y(), w = width, h = height;
    if (scissor[2] != 0 && scissor[3] != 0) {
        rx = scissor[0], ry = scissor[1], w = scissor[2], h = scissor[3];
        if (w != screenW || h != screenH) {
            rx = (shake[0].x + 0.0f) + rx;
            ry = (shake[0].y + 0.0f) + ry;
        }
    }
    bool withCorners = false, turned = false;
    if (w != screenW || h != screenH) {
        const auto makeCorners = [&] {
            if (!withCorners) corners = {rx, ry, 0.0f, w + rx, ry, 0.0f, rx, h + ry, 0.0f, w + rx, h + ry, 0.0f};
            withCorners = true;
        };
        const auto turnCorners = [&](float degrees) {
            makeCorners();
            const float cx = baseX + x(), cy = baseY + y();
            const float angle = (degrees * kPi) / 180.0f, c = cosine(angle), s = sine(angle);
            for (size_t i = 0; i < 12; i += 3) {
                const float dx = corners[i] - cx, dy = corners[i + 1] - cy;
                corners[i] = (dx * c - dy * s) + cx;
                corners[i + 1] = (dx * s + dy * c) + cy;
            }
            turned = true;
        };
        if (spinFrames != 0) {
            const int since = static_cast<int>(services().motion.time - spinStart);
            turnCorners((static_cast<float>(since) / static_cast<float>(spinFrames)) * 360.0f);
        }
        if (std::fmod(turn[2].nowAngle, 360.0f) != 0.0f) turnCorners(turn[2].nowAngle);
        if (scaleX != 1.0f || scaleY != 1.0f) {
            makeCorners();
            const bool given = scaleMode >= 3 && scaleMode <= 5;
            const float cx = given ? scaleCentreX : x() + baseX, cy = given ? scaleCentreY : y() + baseY;
            const int axes = scaleMode >= 0 && scaleMode <= 5 ? scaleMode % 3 : -1;  // 0 both, 1 only x, 2 only y
            for (size_t i = 0; i < 12; i += 3) {
                if (axes == 0 || axes == 1) corners[i] = (corners[i] - cx) * scaleX + cx;
                if (axes == 0 || axes == 2) corners[i + 1] = (corners[i + 1] - cy) * scaleY + cy;
            }
            rx = corners[0], ry = corners[1];
            w = corners[3] - rx, h = corners[7] - ry;
        }
    }
    if (!turned) {
        if (w == screenW && h == screenH) {
            rx = ry = 0.0f;
        } else {
            if (rx < 0.0f) w = w + rx, rx = 0.0f;
            if (ry < 0.0f) h = h + ry, ry = 0.0f;
            if (w != screenW && screenW < w + rx) w = screenW - rx;
            if (h != screenH && screenH < h + ry) h = screenH - ry;
        }
    }
    clipX = rx, clipY = ry, clipW = w, clipH = h;
    cornersUsed = withCorners;
}

// LITBUS_WIN32.exe 0x4642a0, 0x466a90, 0x466b00, 0x466b60. Every picture gets the layer's region, an empty one, too.
int Layer::giveToEarly(Image& image) {
    DrawParams& p = image.params;
    p.clipTriangles.clear();
    p.clipKind = 0;
    p.clip = {};
    const auto give = [&](int kind, int cx, int cy, int cw, int ch) {
        if (image.noLayerClip != 0) return;
        p.clipKind = kind;
        p.clip = {static_cast<int16_t>(cx), static_cast<int16_t>(cy), static_cast<int16_t>(cw), static_cast<int16_t>(ch)};
    };
    if (clipShape == 3) {
        const int radius = scaleX != 1.0f || scaleY != 1.0f ? cut(scaleX * 148.0f) : 148;
        give(3, cut(baseX + x()), cut(baseY + y()), radius, radius);
    } else if (clipShape == 4) {
        float left = x(), top = y();
        if (scaleX != 1.0f) left = (left - baseX) * scaleX + baseX;
        if (scaleY != 1.0f) top = (top - baseY) * scaleY + baseY;
        give(4, cut(left) + 150, cut(top) + 150, cut(scaleX * 150.0f), cut(scaleY * 150.0f));
    } else if (clipShape != 0) {
        give(clipShape, cut(x()), cut(y()), 0, 0);
    } else if (cornersUsed) {
        if (image.noLayerClip == 0) {
            p.clipKind = 11;
            for (size_t i = 0; i < 12; i += 3) p.clipTriangles.push_back({corners[i], corners[i + 1], corners[i + 2]});
        }
    } else if (clipW != 0.0f && clipH != 0.0f &&
               (clipW != static_cast<float>(world_.width()) || clipH != static_cast<float>(world_.height()))) {
        give(0, cut(clipX), cut(clipY), cut(clipW) + 1, cut(clipH) + 1);
    }
    image.clipFromLayer = p.clipKind != 0 || p.clip[2] != 0;
    alpha.look(services().motion, services().motionRules);
    if (wave.state != 0) wave.fader.look(services().motion, services().motionRules);
    return alphaNow();
}

// LITBUS_WIN32.exe 0x465d40.
bool Layer::movingEarly() const {
    if (turn[0].frames != 0.0f || turn[0].swings >= 1) return true;
    for (size_t i = 1; i < 3; ++i)
        if (turn[i].frames != 0.0f || (turn[i].swings >= 1 && !turn[i].keep)) return true;
    if (gliding()) return true;
    if (arc[0].frames != 0 && !arc[0].forEver && !arc[0].keep) return true;
    if ((scale.frames != 0.0f && scale.keep == 0) || scale.quake != 0.0f) return true;
    if (shake[0].state == Shake::Timed) return true;
    return shakeList.active && !shakeList.again;
}

}  // namespace nyan::luca
