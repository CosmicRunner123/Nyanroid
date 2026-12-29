// The look at a picture that is higher than the screen, of the oldest exe: LITBUS_WIN32.exe's cEvScroll (vtable 0x796cb8, 0xc10
// bytes). It has no way to scroll sideways for a picture of the scenario, no run-out behind the finger, and it leaves the
// picture's own place alone.
//
// Compile with -ffp-contract=off, as ev_scroll.cpp.

#include <algorithm>
#include <cmath>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr int32_t kVarNoScroll = 26011;
constexpr int kHeldLong = 320;  // ms
constexpr int kGlideBack = 6;   // frames
// Places in the list of keys at 0x88e654: 0x88e674, 0x88e74c.
constexpr size_t kStickPlace = 8;
constexpr size_t kWheelUpPlace = 62;

float larger(float movement, float mean) { return std::abs(movement) < std::abs(mean) ? mean : movement; }

void smooth(Image& picture, bool on) { picture.smooth = on ? 1 : 0, picture.params.linear = on; }

}  // namespace

// 0x4ceda4: the exe reads the stick as a byte; 48 steps from the middle are nothing, the next 80 go up to 6 pixels a frame.
float EvScroll::stickEarly(float stick) {
    const float v = stick * 128.0f;
    if (0.0f <= v ? v < 48.0f : v > -48.0f) return 0.0f;
    if (0.0f < v) return ((v - 48.0f) * 6.0f) / 80.0f;
    return ((-v - 48.0f) * -6.0f) / 80.0f;
}

// 0x4ce720. The way counts the picture's file alone, not its scale.
void EvScroll::setTallEarly(Image* picture, int y0) {
    startX_ = 0.0f;
    minY_ = 0.0f;
    if (!picture || picture->canvasHeight() <= height) {
        scrolls_ = 0;
        maxY_ = 0.0f;
        end();
        return;
    }
    picture_ = picture;
    scrolls_ = 2;
    maxY_ = static_cast<float>(picture->canvasHeight() - height);
    startY_ = static_cast<float>(engine_.files->value(FileKind::Images, image_value::kStartY, picture->picture));
    picture->cameraY = startY_;
    if (y0 != kNone) startY_ = static_cast<float>(y0);
    put(y_, startY_);
    savedY_[0] = -static_cast<float>(y0);  // with no start given, too (exe)
}

// 0x4ce8c0
void EvScroll::openEarly(int mode) {
    if (startedWithParents()) return;
    look_ = mode;
    start();
    Pointers& fingers = engine_.input->pointers;
    for (int i = 0; i < 2; ++i) {
        if (fingers[i].down || fingers[i].tap) fingers[i].usedTap = true;
    }
    if (look_ == 1) engine_.images->lookingAtCg = true;
    if (look_ == 2) changed_ = true;
    put(zoom_, 0.0f);
    zoomAtPinch_ = 0.0f;
    cursorWasOff_ = engine_.input->mouse.cursorMode != 0 || !fingers.isMouse;
    engine_.input->setCursor(1);
}

// 0x4d005f: the scale and the point of the screen a zoom below 0 shrinks about, before the picture's centre is taken off it.
EvScroll::ZoomedOut EvScroll::zoomedOutEarly(int width, int height, int w, int h, float x, float zoom, float y, float startX,
                                             float startY, float shiftX, float shiftY) {
    const float placeX = (zoom + 1.0f) * (-x - shiftX), placeY = (zoom + 1.0f) * (-y - shiftY);
    float a = static_cast<float>(width) / static_cast<float>(w);
    const float b = static_cast<float>(height) / static_cast<float>(h);
    float cx = static_cast<float>(w / 2), cy = static_cast<float>(h / 2);
    if (a < 1.0f && b < 2.0f) cx = startX, cy = startY;
    else if (b < a) a = b, cy = 0.0f;
    else if (w <= width) cx = 0.0f;
    return {placeX, placeY, cx, cy, zoom * (1.0f - a) + 1.0f};
}

// Slot 2, 0x4cff60
void EvScroll::prepareDrawEarly() {
    for (Fader<float>* fader : {&x_, &y_, &zoom_, &zoomedX_, &zoomedY_}) fader->stepOwn(engine_.motion, engine_.motionRules);
    if (!picture_ || (!changed_ && !glidesBack_)) return;
    Image& p = *picture_;
    Zoom& s = p.scale2;
    if (read(zoom_) < 0.0f) {
        const ZoomedOut out = zoomedOutEarly(width, height, p.placedWidth(), p.placedHeight(), read(x_), read(zoom_), read(y_),
                                             startX_, startY_, shiftX_, shiftY_);
        p.cameraY = 0.0f;
        put(p.place[0].y, 0.0f);
        p.setPlace3(out.placeX, out.placeY);
        s.from = {out.scale, out.scale, out.centreX - p.centreX[0], out.centreY - p.centreY[0]};
        s.to = s.now = s.from;
        s.breath = s.swingX = s.swingY = 0.0f;
        s.x0 = s.y0 = s.x1 = s.y1 = 0.0f;
        s.time = s.limit = 0.0f;
        s.elapsed = s.frames = 0.0f;
        s.used = true, s.thereAndBack = false, s.keep = 0;
        return;
    }
    p.setPlace3(0.0f, 0.0f);
    p.cameraY = read(y_);
    put(p.place[0].y, 0.0f);
    smooth(p, read(y_) != startY_);
    plain(s);
}

// 0x4848e0
void EvScroll::plain(Zoom& s) {
    s.from = s.to = s.now = {};
    s.elapsed = s.frames = 0.0f;
    s.delay = 0;
    s.centreMode = 0;
    s.used = s.thereAndBack = false;
    s.keep = 0;
    s.breath = s.swingX = s.swingY = 0.0f;
    s.quake = 0.0f;
}

// 0x4ceb20 to 0x4cf07b. dx, dy: how far this frame; false: the stick sideways ends the look.
bool EvScroll::readMovementEarly(float& dx, float& dy) {
    Keys& keys = engine_.input->keys;
    Pointers& fingers = engine_.input->pointers;
    const Pointer& f0 = fingers[0];
    const Pointer& f1 = fingers[1];
    float keyX = 0.0f, keyY = 0.0f;
    const bool fast = (~keys.used & keys.held & bit(Key::Ctrl)) != 0;
    const bool padY = (~keys.used & keys.held & bit(Key::PadY)) != 0;
    if (!padY) {
        const uint64_t pressed = ~keys.used & keys.pressed, held = ~keys.used & keys.held;
        if (look_ == 1 && (pressed & bits(Key::StickLeft, Key::StickRight)) != 0) return false;
        const auto arrow = [&](Key key, float sign) {
            if ((pressed & bit(key)) != 0) keyY = fast ? sign * 10.0f : sign;
            else if (keys.heldFor(bit(key)) >= kHeldLong && (held & bit(key)) != 0) keyY = fast ? sign * 10.0f : sign * 0.5f;
            else return false;
            return true;
        };
        if (!arrow(Key::Up, -1.0f) && !arrow(Key::Down, 1.0f)) {
            keyX = keys.stickXUsed ? 0.0f : stickEarly(keys.stick().x);
            keyY = keys.stickYUsed ? 0.0f : stickEarly(keys.stick().y);
        }
        dx = keyX, dy = keyY;
    }
    const bool oneFinger = !f1.down || f1.used;
    const float mx = f0.used ? 0.0f : larger(f0.movement.x, f0.mean.x), my = f0.used ? 0.0f : larger(f0.movement.y, f0.mean.y);
    const bool on = f0.down && !f0.used;
    const float wayX = on ? f0.drag.x - f0.previousDrag.x : 0.0f, wayY = on ? f0.drag.y - f0.previousDrag.y : 0.0f;
    if (oneFinger && std::abs(my) < std::abs(mx) && wayX != 0.0f) dragging_ = 0, dx = -wayX;
    if (oneFinger && std::abs(mx) < std::abs(my) && wayY != 0.0f) dragging_ = 0, dy = -wayY;
    if (!(0.0f < read(zoom_))) return true;
    // Zoomed in (the zoom never gets above 0, so this stays unused).
    dx = keyX, dy = keyY;
    if (oneFinger && wayX != 0.0f) {
        dx = -wayX;
        if (f0.steady) dragging_ = 0;
    }
    if (!padY && oneFinger && wayY != 0.0f) {
        dy = -wayY;
        if (f0.steady) dragging_ = 0;
    }
    return true;
}

// 0x4cf0b4 to 0x4cf508
bool EvScroll::scrollEarly(float dx, float dy) {
    const auto rest = [this](Fader<float>& at) {
        const float v = read(at);
        put(at, v - (v - static_cast<float>(static_cast<int>(v))));
    };
    const auto keepInside = [this](Fader<float>& at) {
        if (read(at) < minY_) put(at, minY_);  // one pair of limits for both ways (exe)
        if (maxY_ < read(at)) put(at, maxY_);
    };
    const bool sideways = scrolls_ == 1 || scrolls_ == 3, upright = scrolls_ == 2 || scrolls_ == 3;
    if (!picture_) return sideways || upright;
    Image& p = *picture_;
    if (sideways && read(zoom_) <= 0.0f) {
        if (dx != 0.0f) {
            changed_ = true;
            put(x_, read(x_) + dx);
            keepInside(x_);
            smooth(p, true);
        } else if (changed_) {
            rest(x_);
            p.setPlace3(0.0f, 0.0f);
            smooth(p, false);
        }
    }
    if (upright && read(zoom_) <= 0.0f) {
        if (dy != 0.0f) {
            // The picture's own place counts along for the limits.
            changed_ = true;
            Fader<float>& own = p.place[0].y;
            const float to = read(y_) + dy;
            put(y_, to - read(own));
            keepInside(y_);
            const float back = read(own);
            put(y_, back + read(y_));
            smooth(p, true);
        } else if (changed_) {
            rest(y_);
            smooth(p, true);
        }
    }
    if (0.0f < read(zoom_)) {
        const auto along = [&](Fader<float>& at, float by, int canvas, int screen) {
            if (by == 0.0f) return;
            put(at, read(at) + by);
            if (read(at) < 0.0f) put(at, 0.0f);
            const float most = static_cast<float>(canvas) * (read(zoom_) + 1.0f) - static_cast<float>(screen);
            if (most < read(at)) put(at, most);
        };
        along(zoomedX_, dx, p.placedWidth(), width);
        along(zoomedY_, dy, p.placedHeight(), height);
    }
    return sideways || upright;
}

// 0x4cf50b to 0x4cf949: two fingers, then the pad, the wheel, PageUp and PageDown.
void EvScroll::zoomEarly(bool scrollsNow) {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const Pointers& fingers = input.pointers;
    const Pointer& f0 = fingers[0];
    const Pointer& f1 = fingers[1];
    // Between the whole picture (-1) and as it is (0).
    const auto keepBetween = [&](float from, bool allowed) {
        if (!(from < 0.0f || (from == 0.0f && read(zoom_) < 0.0f))) return put(zoom_, 0.0f);
        if (!allowed) return put(zoom_, 0.0f);
        if (read(zoom_) < -1.0f) put(zoom_, -1.0f);
        if (0.0f < read(zoom_)) put(zoom_, 0.0f);
    };
    if (f1.down && !f1.used && scrolls_ >= 1 && scrolls_ <= 3) {
        if (f1.pressed) {
            if (zoomAtPinch_ == 0.0f) zoomedX_ = x_, zoomedY_ = y_;
            zoomAtPinch_ = read(zoom_);
            zooming_ = true;
        }
        const float by = f0.used || !f0.down ? 0.0f : fingers.pinch(300.0f, 200.0f, 10.0f);
        if (by != 0.0f) {
            changed_ = true;
            put(zoom_, by + zoomAtPinch_);
            keepBetween(zoomAtPinch_, scrollsNow);
        }
    } else if (zooming_ && (!f0.down || f0.used)) {
        if (picture_) {
            picture_->setPlace3(0.0f, 0.0f);
            smooth(*picture_, false);
        }
        zooming_ = false;
        zoomAtPinch_ = read(zoom_);
    }

    const uint64_t held = ~keys.used & keys.held;
    float by = 0.0f;
    if (zoomByStick && (held & bit(Key::PadY)) != 0) {
        const float v = keys.stickYUsed ? 0.0f : keys.stick().y * 128.0f;
        if (0.0f < v) by = v < 32.0f ? 0.0f : (v - 32.0f) / 96.0f;
        else if (v < 0.0f) by = v > -32.0f ? 0.0f : (-v - 32.0f) / -96.0f;
        by = by / -5.0f;
    }
    if (input.mouse.wheel != 0) by = static_cast<float>(input.mouse.wheel) / 6.0f;
    if ((held & bit(Key::PageUp)) != 0) by = -0.1f;
    if ((held & bit(Key::PageDown)) != 0) by = 0.1f;
    if (by != 0.0f) {
        if (!zooming_) {
            zooming_ = changed_ = true;
            zoomAtPinch_ = read(zoom_);
        }
        put(zoom_, read(zoom_) + by);
        keepBetween(zoomAtPinch_, scrolls_ != 0);
    }
    if (picture_ && read(zoom_) != 0.0f) smooth(*picture_, true);
}

// 0x4cfdf3, 0x4d0400
void EvScroll::givePictureBackEarly() {
    Image& p = *picture_;
    p.setPlace3(0.0f, 0.0f);
    smooth(p, false);
    p.cameraY = 0.0f;
    put(p.place[0].y, savedY_[0]);
    Zoom& s = p.scale2;
    const int easing = s.easing, mode = s.centreMode, delay = s.delay;
    plain(s);
    s.easing = easing, s.centreMode = mode, s.delay = delay, s.used = true;
}

// Slot 10, 0x4ce9e0
void EvScroll::mainEarly() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    Pointers& fingers = input.pointers;
    Pointer& f0 = fingers[0];
    Pointer& f1 = fingers[1];
    const auto variable = [&] { return engine_.script().context().read(kVarNoScroll); };
    glidesBack_ = false;
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        // (The exe also stands still while [0xa64dfc] is set, which nothing that was read does.)
        if (waits || sceneHeld()) continue;
        if (f1.down && !f1.used && (f0.down || f0.tap || f0.flick.x != 0.0f || f0.flick.y != 0.0f)) f0.usedFlick = true;
        if (variable() == 0) {
            float dx = 0.0f, dy = 0.0f;
            if (picture_ && (scrolls_ == 1 || scrolls_ == 2) && !readMovementEarly(dx, dy)) {
                keys.used |= keys.held;
                break;
            }
            if (!f0.down || f0.used) dragging_ = -1;
            zoomEarly(scrollEarly(dx, dy));
        }

        if (look_ != 1 || sceneHeld()) continue;
        if (fingers.tapped(0) || fingers.tapped(1)) {
            if (!fingers.isMouse) cursorWasOff_ = true;
            fingers.use(0);
            fingers.use(1);
            break;
        }
        const Mouse& mouse = input.mouse;
        const uint64_t pressed = ~keys.used & keys.pressed;
        const bool noKey = (pressed & rules_.leaveKeys) == 0 && (scrolls_ == 2 || (pressed & bits(Key::Up, Key::Down)) == 0) &&
                           (!mouse.right.pressed || mouse.right.used) && (!mouse.middle.pressed || mouse.middle.used) &&
                           (scrolls_ != 0 || (pressed & bit(Key::PageUp)) == 0);
        if (noKey) {
            const bool wheelEnds = keys.assigned[kWheelUpPlace] == rules_.hideWindowNumber && read(zoom_) == 0.0f && 0 < mouse.wheel;
            const bool anyStick = (pressed & bits(Key::StickUp, Key::StickDown, Key::StickLeft, Key::StickRight)) != 0;
            const bool stickScrolls = picture_ && keys.assigned[kStickPlace] != rules_.hideWindowNumber;
            if (!wheelEnds && (stickScrolls || !anyStick)) continue;
        }
        if ((pressed & bit(Key::Ctrl)) != 0) continue;
        if ((pressed & bit(Key::Decide)) != 0) cursorWasOff_ = true;
        keys.used |= keys.held;
        input.mouse.useAll();
        input.mouse.ignorePosition = true;
        break;
    }

    if (changed_ && (read(x_) != startX_ || read(y_) != startY_ || read(zoom_) != 0.0f)) {
        if (picture_) {
            x_.glide(startX_, kGlideBack, 0);
            y_.glide(startY_, kGlideBack, 0);
            if (read(zoom_) != 0.0f) {
                zoom_.glide(0.0f, kGlideBack, 0);
                zoomedX_.glide(startX_, kGlideBack, 0);
                zoomedY_.glide(startX_, kGlideBack, 0);  // the x start for y, too (exe)
            }
        }
        changed_ = false;
        glidesBack_ = true;
        const auto busy = [this](Fader<float>& fader) {
            fader.look(engine_.motion, engine_.motionRules);
            return fader.busy();
        };
        while (busy(x_) || busy(y_) || busy(zoom_)) Fiber::yield();
    }
    if (variable() == 0 && picture_) givePictureBackEarly();
    engine_.images->lookingAtCg = false;
    if (!cursorWasOff_) input.setCursor(0);
    else input.hideCursor();
    cursorWasOff_ = false;
}

// Slot 20, 0x4d0400
void EvScroll::onEndEarly() {
    if (picture_) {
        givePictureBackEarly();
        put(zoom_, 0.0f);
        zoomAtPinch_ = 0.0f;
        for (Fader<float>* fader : {&x_, &zoomedX_, &y_, &zoomedY_}) put(*fader, 0.0f);
        startX_ = startY_ = 0.0f;
        scrolls_ = 0;
        changed_ = false;
        picture_ = nullptr;
    }
    engine_.images->lookingAtCg = false;
    if (!cursorWasOff_) engine_.input->setCursor(0);
    cursorWasOff_ = false;
}

}  // namespace nyan::luca
