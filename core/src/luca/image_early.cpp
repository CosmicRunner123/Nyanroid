// A picture of an engine that counts in whole frames (ImageRules::early): LITBUS_WIN32.exe. What the next DRAW takes over, and a
// frame of it. What it shares with the others is in image.cpp and image_update.cpp.
//
// Compile with -ffp-contract=off, as image_update.cpp.

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"

namespace nyan::luca {
namespace {

// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int, on every processor.
int wholeInt(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
float whole(float v) { return static_cast<float>(wholeInt(v)); }

}  // namespace

// ---- what the next DRAW takes over ----------------------------------------------------------------------------------

// LITBUS_WIN32.exe 0x45ed00. One that runs as it is asked for goes on, unless the picture has left where it began.
void Image::moveAgainEarly(int inFrames, float x, float y, int pauseFrames) {
    Move& m = move[0];
    if (inFrames == 0) {
        if (m.kind != 20) return;
        m.elapsed = 0.0f;
        m.frames = m.kind = 0;
        m.againDelay = 0;
        return;
    }
    if (asked.picture != 0) {
        askedMove[0].frames = static_cast<float>(inFrames);
        askedMove[0].kind = 20;
        askedMove[0].x = x;
        askedMove[0].y = y;
        asked.loopPause = static_cast<int8_t>(pauseFrames);
        m.kind = 20;
        m.elapsed = 0.0f;
        return;
    }
    const float nowX = place[0].x.value(), nowY = place[0].y.value();
    if (m.kind == 20 && m.frames == inFrames && m.fromX == nowX && m.fromY == nowY && m.againDelay == pauseFrames) return;
    m.kind = 20;
    m.elapsed = 0.0f;
    m.frames = static_cast<int16_t>(inFrames);
    m.fromX = nowX;
    m.fromY = nowY;
    m.toX = x;
    m.toY = y;
    m.againDelay = static_cast<int8_t>(pauseFrames);
}

// LITBUS_WIN32.exe 0x450030. In the exe's order.
void Image::applyEarly() {
    Asked& a = asked;
    const MotionRules& rules = services().motionRules;
    const auto put = [](int& from, Fader<float>& to) {
        if (from != kUnset) to.put(static_cast<float>(std::exchange(from, kUnset)));
    };
    // The exe also has a place for the last two slots, which nothing asks for.
    for (size_t i = 0; i < 4; ++i) put(a.x[i], place[i].x), put(a.y[i], place[i].y);
    if (a.alphaNow >= 0) alpha.putAlpha(std::exchange(a.alphaNow, int16_t{-1}), rules);
    if (a.alpha >= 0) {
        if (a.alphaWays == 0) {
            alpha.glide(a.alpha, a.alphaFrames, 0);
        } else {
            alpha.swing(a.alpha, a.alphaFrames, a.alphaWays);
            alpha.keep = a.alphaKeep;
        }
        a.alpha = -1;
        a.alphaFrames = 0;
        a.alphaWays = 0;
        a.alphaKeep = false;
    }
    if (a.tintAsked) {
        const uint32_t rgb = a.tint[0] | static_cast<uint32_t>(a.tint[1]) << 8 | static_cast<uint32_t>(a.tint[2]) << 16;
        for (uint32_t& corner : color) corner = (corner & 0xff000000) | rgb;
        a.tintAsked = false;
    }
    if (a.mode >= 0) params.mode = std::exchange(a.mode, int8_t{-1}) == 1 ? kModeAdd : kModeNormal;
    for (size_t i = 0; i < turn.size(); ++i) {
        if (a.turn[i] == kUnset) continue;
        turn[i].set(static_cast<float>(std::exchange(a.turn[i], kUnset)), 0.0f, 0.0f, 0);
        a.turnFrames[i] = 0;
    }
    if (a.zoom.x >= 0.0f && a.zoom.y >= 0.0f) {
        // Growing one way only, a picture keeps the other coordinate of its corners as it is.
        a.zoom.centreMode = a.zoom.y == 1.0f && a.zoom.x != 1.0f ? 1 : a.zoom.x == 1.0f && a.zoom.y != 1.0f ? 2 : 0;
        a.zoom.centreX = a.zoom.centreY = a.zoom.fromCentreX = a.zoom.fromCentreY = 0.0f;
        a.zoom.delay = a.zoom.easing = 0;
        takeScale(a.zoom);
        scale.delay = 0;
    }
    for (size_t i = 0; i < 2; ++i) {
        if (a.shake[i].frames < 0) continue;
        const bool shakes = a.shake[i].x != 0.0f || a.shake[i].y != 0.0f;
        takeShake(a.shake[i], shake[i]);
        if (shakes) shake[i].waveTime = 1.0f, shake[i].wave = 1;
    }
    if (MoveRequest& m = askedMove[0]; moveAsked(m.kind)) {
        const int frames = static_cast<int>(m.frames);
        if (m.kind == 20) {
            moveAgainEarly(frames, m.x, m.y, a.loopPause);
        } else {
            move[0].kind = m.kind;
            moveSlotTo(0, m.x, m.y, frames, -1);
        }
        m.kind = noMove();
        m.frames = m.delay = -1.0f;
    }
    for (EndlessRequest& e : a.endless) {
        if (e.kind == 7) e.wave = 1;
        if (e.kind == 1) {
            moveAgainEarly(e.frames, e.x, e.y, 0);
            e.kind = -1;
        }
    }
    takeEndless();
    if (a.stop != 0) {
        for (Shake& s : shake) {
            if (a.updating && s.state == Shake::Endless) s.dying = true;
            else s.reset();
        }
        raster.on = false;
        raster.amplitude.put(0.0f);
        raster.period = raster.waveLength = 0;
        raster.start = services().motion.time;
        stopEndless();
        a.stop = 0;
    }
    if (a.maskIndex != kUnset) {
        maskIndex = static_cast<int16_t>(std::exchange(a.maskIndex, kUnset));
        maskKind = std::exchange(a.maskKind, int16_t{0});
    }
}

// ---- one frame ------------------------------------------------------------------------------------------------------

// LITBUS_WIN32.exe 0x45e160. Its kind and its delay stay.
void Image::finishMoveEarly() {
    const MotionFrame& frame = services().motion;
    Move& m = move[0];
    if (m.frames != 0 && !frame.restoring && !frame.rushing) {
        if (asked.picture != 0) {
            asked.x[0] = static_cast<int>(m.toX);
            asked.y[0] = static_cast<int>(m.toY);
        } else {
            place[0].put(m.toX, m.toY);
        }
    }
    m.elapsed = 0.0f;
    m.frames = 0;
    m.keys = {};
}

// MOVE and its stops, in LITBUS_WIN32.exe 0x458a30.
void Image::stepMoveEarly(int step, bool still) {
    const MotionFrame& frame = services().motion;
    Move& m = move[0];
    if (m.frames == 0 && !m.keys.empty()) {
        const MoveKey key = m.keys.front();
        if (key.frames < 0.0f) {
            place[0].put(key.x, key.y);
            m.keys = {};
        } else {
            moveSlotTo(0, key.x, key.y, static_cast<int>(key.frames), -1);
            m.kind = static_cast<int16_t>(static_cast<int>(key.kind));
            m.keys = m.keys.subspan(1);
        }
    }
    if (m.frames <= 0) return;
    if (m.kind / 10 == 0 && !frame.taskForbids && followsSkipping && (frame.skipping || frame.heldByRestoring() || frame.swiped)) {
        finishMoveEarly();
        return;
    }
    if (still) return;  // 0x4590fd
    if (m.delay != 0.0f) {
        const int left = static_cast<int>(m.delay);
        m.delay = static_cast<float>(std::max(0, left - step));
        step -= left;
    }
    if (step <= 0) return;
    const float length = static_cast<float>(m.frames);
    const float done = pictureMoveEaseWhole(m.kind, m.elapsed, m.frames);
    place[0].put(((m.toX - m.fromX) * done) / length + m.fromX, ((m.toY - m.fromY) * done) / length + m.fromY);
    m.elapsed += static_cast<float>(step);
    if (m.elapsed <= length) return;
    m.elapsed = 0.0f;
    if (m.kind / 10 == 2) {
        place[0].put(whole(m.fromX), whole(m.fromY));
        m.delay = static_cast<float>(m.againDelay);
    } else {
        m.frames = 0;
        place[0].put(whole(m.toX), whole(m.toY));
    }
}

// What moves while it waits for nothing. False: the frame ends here. In LITBUS_WIN32.exe 0x458a30. With its paused task
// (0x458d23) only its waits, its move, its cells and its film stand still; the film's next part is due as the pause ends (0x459469).
bool Image::stepMotionsEarly(int step, bool still) {
    const MotionFrame& frame = services().motion;
    const MotionRules& rules = services().motionRules;
    if (wait != 0.0f) {
        if (!still) wait = std::max(0.0f, wait - static_cast<float>(step));
        return true;
    }
    if (delay != 0.0f) {
        if (wave.state == 1) wave.alpha = wave.from;
        if (!still) delay = std::max(0.0f, delay - static_cast<float>(step));
        return true;
    }
    stepMoveEarly(step, still);
    if (list.next && still) list.until = frame.now;
    else if (!(list.next ? stepList() : stepCells(still))) return false;
    stepPictureArcs(arc, frame, step, move[0], place[0], false);
    wave.runsWhileHeld = true;
    wave.step(frame, rules, step);
    for (Shake& each : shake) each.step(frame, rules);
    if (path.step(frame)) {
        if (path.state != SplinePath::Again) place[0].put(path.x, path.y);
        if (path.state < 0) path.reset();
    }
    scale.step(frame, rules);
    return true;
}

// LITBUS_WIN32.exe 0x458a30. A picture stands still with its paused task (+0x46a, task +0x9e8); only the batting practice pauses.
int Image::updateEarly() {
    const MotionFrame& frame = services().motion;
    const MotionRules& rules = services().motionRules;
    merged = nullptr;
    maskMerge.render = nullptr;
    if (updated) {
        updated = false;
        return alphaNow(0xff);
    }
    if (!hasPicture() || !visible) return 0;
    if (updatedAt == frame.time) return alphaNow(0xff);
    if (alpha.state == Fader<int>::Rising && alpha.edgeElapsed == 0.0f) {
        alpha.stepOwn(frame, rules, followsSkipping);
        // One whose rise waits is not there yet, and nothing of it moves.
        if (alpha.value() == 0) return 0;
    }
    updatedAt = frame.time;
    layerAlpha = 0xff;
    if (Layer* const in = layer()) layerAlpha = in->giveTo(*this) * layerAlpha / 0xff;
    int step = drawnAt != 0.0 ? static_cast<int>(frame.step) : 1;
    if (speed > 1) step *= speed;
    speed = 0;
    if (drawnAt == frame.now) step = 0;

    if (followsSkipping && frame.cutsWhole()) {
        const bool all = frame.hurrying || frame.restoring || frame.rushing || frame.swiped;
        for (Fader<int>* each : {&alpha, &alpha2})
            if (each->keep == 0 || all) each->finishWhole();
        wait = 0.0f;
        cells.changed = 0.0;
        for (Arc& each : arc) each.cut();
    }
    stepPictures(standsStill);
    if (!stepMotionsEarly(step, standsStill)) return 0;

    if (scaleOff == 0) takeScaleNow();
    scale2.step(frame, rules);
    shakeList.step(frame);
    alpha.stepOwn(frame, rules, followsSkipping);
    alpha2.stepOwn(frame, rules, followsSkipping);
    if (alpha.state == Fader<int>::Off || (alpha.state == Fader<int>::Rising && alpha.delay != 0.0f)) {
        visible = false;
        move[0].frames = 0;
        move[0].elapsed = 0.0f;
        move[0].keys = {};
        if (leavesAtEnd) drop();
        else hide();
    }
    for (Turn& each : turn) each.step(frame, rules);
    return 1;
}

}  // namespace nyan::luca
