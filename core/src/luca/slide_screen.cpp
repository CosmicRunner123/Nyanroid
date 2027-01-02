#include "nyan/luca/slide_screen.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/input.hpp"

namespace nyan::luca {

namespace {

// cvttss2si.
int cut(float v) {
    if (!(v >= -2147483648.0f && v < 2147483648.0f)) return std::numeric_limits<int32_t>::min();
    return static_cast<int>(v);
}

// Whole numbers that wrap, as the exe's do.
float product(int a, int b) { return static_cast<float>(static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b))); }

// The frames for what is left of the way; at least one.
int framesLeft(float left, float frames, float whole) {
    const int n = cut(left * frames / whole);
    return n == 0 ? 1 : n;
}

constexpr int kFrames = 12;         // of every opening motion, and of a whole screen upwards or downwards
constexpr float kDownFrames = 12.0f;
constexpr float kSideFrames = 16.0f;
constexpr float kFlick = 10.0f;     // pixels a frame: a movement that is quick enough to close the page

}  // namespace

// ---- TaskOffsets

float TaskOffsets::Fade::value() {
    if (stepsWhenAsked) step();
    return fader.value();
}

bool TaskOffsets::Fade::busy() {
    if (stepsWhenAsked) step();
    return fader.busy();
}

void TaskOffsets::Fade::step() { fader.step(services->motion, services->motionRules); }

TaskOffsets::TaskOffsets(const Services& services) {
    for (Fade& fade : x) fade.services = &services;
    for (Fade& fade : y) fade.services = &services;
    drawnX.services = drawnY.services = &services;
}

TaskOffsets& TaskOffsets::of(FiberTask& task, const Services& services) {
    // The task keeps them: its lists of calls end with it, and nothing else of a task can own something.
    struct Keeper {
        std::shared_ptr<TaskOffsets> offsets;
        void operator()() const {}
    };
    for (const auto& call : task.prepareDrawCalls) {
        if (const Keeper* keeper = call.target<Keeper>()) return *keeper->offsets;
    }
    auto made = std::make_shared<TaskOffsets>(services);
    for (size_t i = 0; i < kPairs; ++i) {
        if (task.offsetsX[i] || task.offsetsY[i]) fail("A task's place is moved by something else already");
        task.offsetsX[i] = &made->x[i];
        task.offsetsY[i] = &made->y[i];
    }
    task.drawnX = &made->drawnX;
    task.drawnY = &made->drawnY;
    task.prepareDrawCalls.push_back(Keeper{made});
    return *made;
}

// ---- SlideScreen

SlideRules slideRulesFor(LucaGame game) {
    SlideRules rules;
    switch (game) {
        case LucaGame::KousaiToshi:  // 0x140583a28
        case LucaGame::Harmonia:     // 0x1404eddc0; planetarian_SnowGlobe.exe has 28 in the code (0x140251850)
        case LucaGame::Cartagra:
        case LucaGame::Lunaria:
        // guess, as these are 1920 pixels wide, too: not checked in SummerPocketsRB.exe, not checked in LOOPERS.exe
        case LucaGame::SummerPocketsRB:
        case LucaGame::Loopers:
            rules.strip = 42;
            break;
        case LucaGame::LittleBusters: rules.usesFinger = false; break;
        default: break;
    }
    return rules;
}

SlideScreen::SlideScreen(Services& services) : services_(services), rules_(slideRulesFor(services.game)) {}

FiberTask* SlideScreen::current() const { return services_.tasks->current(); }

TaskOffsets& SlideScreen::offsets() const { return TaskOffsets::of(*current(), services_); }

void SlideScreen::mouseMoved() {
    if (services_.input->pointers.isMouse) services_.input->mouse.moved = true;
}

void SlideScreen::slideIn(int askedStrip) {
    const int screen = services_.height;
    if (FiberTask* now = current()) {
        TaskOffsets& own = offsets();
        // The run list's first task is the program itself (0x1410441d0, Kanon.exe 0x140247e40): a page opened from it slides in
        // over what stands there, which stays where it is, as do the dialogs.
        parent = now->parent();
        parentIsRoot = parent == nullptr || parent == services_.tasks->first();
        if (parentIsRoot) parent = nullptr;
        task = now;
        own.y[0].fader.put(static_cast<float>(screen));
        if (parentIsRoot) {
            own.y[0].fader.glide(0.0f, kFrames);
            mover = &own;
        } else {
            mover = &TaskOffsets::of(*parent, services_);
            home = mover->y[0].value();
            mover->y[0].fader.glide(home - static_cast<float>(screen), kFrames);
        }
        level = 1;
        services_.clock->countNextAsOne();
    }
    side = 0;
    strip = askedStrip == 0 ? rules_.strip : askedStrip;
    state = Opening;
    pair = 1;
    services_.tasks->link(*this);
    width = 0;
    height = screen;
    open = true;
}

void SlideScreen::slideDeeper(int askedStrip) {
    const int screen = services_.height;
    FiberTask* now = current();
    if (!task) {
        if (!now) {
            open = true;
            return;
        }
        task = now;
        mover = &offsets();
        state = Resting;
        home = 0.0f;
        parent = nullptr;
        parentIsRoot = false;
    }
    ++level;
    if (askedStrip != 0) strip = askedStrip;
    if (strip == 0) strip = rules_.strip;
    mover->y[0].fader.glide(home - product(level, screen), kFrames);
    if (now) {
        TaskOffsets& own = offsets();
        if (level > 1) {
            own.drawnY.fader.glide(product(level - 1, screen), kFrames);
            parent = now->parent();
            parentIsRoot = parent && parent == services_.tasks->first();
            if (parentIsRoot) parent = nullptr;
        } else {
            own.drawnY.fader.glide(product(level, screen) - home, kFrames);
        }
    }
    deepening = true;
    open = true;
}

void SlideScreen::slideInAlone(int askedStrip) {
    const int screen = services_.height;
    FiberTask* now = current();
    TaskOffsets& own = offsets();
    // The page behind it may stand elsewhere, or move.
    own.y[6].fader.put(-(now->parent() ? now->parent()->y() : 0.0f));
    height = screen;
    task = now;
    mover = &own;
    own.y[0].fader.put(static_cast<float>(screen));
    home = own.y[0].value();
    own.y[0].fader.glide(0.0f, kFrames);
    level = 1;
    services_.clock->countNextAsOne();
    strip = askedStrip == 0 ? rules_.strip : askedStrip;
    state = Opening;
    pair = 1;
    open = true;
    services_.tasks->link(*this);
}

// Kanon.exe 0x1402a6b90: the first pointer is in a box of the running task.
bool SlideScreen::pressedIn(int left, int top, int w, int h) const {
    if (FiberTask* now = current()) {
        TaskOffsets& own = offsets();
        left = cut((own.drawnX.value() + now->x()) + static_cast<float>(left));
        top = cut((own.drawnY.value() + now->y()) + static_cast<float>(top));
    }
    const Point at = services_.input->pointers[0].position;
    return static_cast<float>(left) <= at.x && at.x < static_cast<float>(left + w) && static_cast<float>(top) <= at.y &&
           at.y < static_cast<float>(h + top);
}

void SlideScreen::rest(bool mayPull) {
    Pointers& pointers = services_.input->pointers;
    FiberTask* now = current();
    if (GuideButtons::anyBusy(services_)) return;
    if (now) {
        for (ObjectLink* part = now->parts.first; part; part = part->next()) {
            const auto* list = dynamic_cast<SlidingList*>(part);
            if (list && list->holdsSlide()) return;
        }
    }
    if (deepening) {
        pointers.use();
        if (mover->x[0].busy() || mover->y[0].busy()) return;
        deepening = false;
    }
    if (!mayPull || !mayBePulled) return;
    if (!pointers[0].pressed || pointers[0].used) return;
    // One after the other as in the exe, where a place in two of them lets go at once.
    if (side < 0 && pressedIn((side - (level - 1) * width) + services_.width, 0, -side, services_.height)) ++state;
    if (side > 0 && pressedIn((level - 1) * width, 0, side, services_.height)) ++state;
    if (strip != 0 && pressedIn(0, 0, services_.width, strip)) ++state;
}

// The page follows the finger. False: it has let go, or it isn't its page any more.
bool SlideScreen::pull(bool mayPull) {
    const Pointer& finger = services_.input->pointers[0];
    const Pointer& second = services_.input->pointers[1];
    if (!mayPull || !finger.down || finger.used) return false;
    if (second.down && !second.used) return true;
    TaskOffsets::Fade& x = mover->x[static_cast<size_t>(pair)];
    TaskOffsets::Fade& y = mover->y[static_cast<size_t>(pair)];
    const bool follows = finger.steady && !finger.usedDrag;
    if (side < 0) {
        if (follows) x.fader.put(finger.drag.x);
        if (0.0f < x.value()) x.fader.put(0.0f);
    }
    if (side > 0) {
        if (follows) x.fader.put(finger.drag.x);
        if (x.value() < 0.0f) x.fader.put(0.0f);
    }
    if (strip != 0) {
        if (follows) y.fader.put(finger.usedDragY ? 0.0f : finger.drag.y);
        if (y.value() < 0.0f) y.fader.put(0.0f);
        const float screen = static_cast<float>(services_.height);
        if (screen < y.value()) y.fader.put(screen);
    }
    return true;
}

// The finger is gone: a page that was pulled for more than a third of the way, or quickly, goes on, any other comes back.
bool SlideScreen::letGo() {
    Pointers& pointers = services_.input->pointers;
    const Pointer& finger = pointers[0];
    // Of the last movement and the mean of the last three the larger one; the movement if they are the same.
    const auto larger = [](float movement, float mean) { return std::fabs(movement) < std::fabs(mean) ? mean : movement; };
    TaskOffsets::Fade& x = mover->x[static_cast<size_t>(pair)];
    TaskOffsets::Fade& y = mover->y[static_cast<size_t>(pair)];
    const auto sideways = [&](float way, float sign) {
        const float speed = sign * larger(finger.movement.x, finger.mean.x);
        const bool far = way > static_cast<float>(width / 3);
        if (!finger.used ? (far ? !(speed < 0.0f) : speed > kFlick) : far) {
            slideBack();
            return;
        }
        if (way != 0.0f) x.fader.glide(0.0f, cut(way * kSideFrames / static_cast<float>(width)));
        if (x.busy()) {
            ++state;
        } else {
            mouseMoved();
            state = Resting;
        }
    };
    if (side < 0) sideways(-x.value(), -1.0f);
    if (side > 0) sideways(x.value(), 1.0f);
    if (strip == 0) return false;

    if (rules_.usesFinger && y.value() != 0.0f) pointers.use();
    const float way = y.value();
    const float speed = larger(finger.movement.y, finger.mean.y);
    const bool far = static_cast<float>(height / 3) < way;
    if (!finger.used ? (far ? !(speed < 0.0f) : speed > kFlick) : far) {
        slideBack();
        return false;
    }
    if (way != 0.0f) y.fader.glide(0.0f, cut(way * kDownFrames / static_cast<float>(height)));
    if (y.busy()) {
        ++state;
        return false;
    }
    return true;
}

bool SlideScreen::springBack() {
    const size_t i = static_cast<size_t>(pair);
    return !(side != 0 && mover->x[i].busy()) && !(strip != 0 && mover->y[i].busy());
}

// It is out. What was pushed out at the top for it stands where it was, a page of its own stays below the screen.
bool SlideScreen::slidOut() {
    if (side != 0) {
        if (mover->x[0].busy() || mover->x[1].busy()) return false;
        const float out = static_cast<float>(side < 0 ? -width : width);
        mover->x[0].fader.put(!task || parentIsRoot ? out : 0.0f);
    }
    if (strip != 0) {
        if (mover->y[0].busy() || mover->y[1].busy()) return false;
        if (!parent && !parentIsRoot) {
            mover->y[0].fader.put(home);
            --level;
        } else {
            mover->y[0].fader.put(!task || parentIsRoot ? static_cast<float>(height) + home : home);
        }
    }
    return true;
}

// The level is gone: the pages above it take its place.
bool SlideScreen::slidOneBack() {
    if (side != 0) {
        if (mover->x[1].busy()) return false;
        --level;
        mover->x[1].fader.put(0.0f);
        mover->x[0].fader.put(product(level, side < 0 ? width : -width));
    }
    if (strip != 0) {
        if (mover->y[1].busy()) return false;
        --level;
        mover->y[1].fader.put(0.0f);
        mover->y[0].fader.put(home - product(height, level));
        offsets().drawnY.fader.put(product(level - 1, height));
    }
    return true;
}

bool SlideScreen::step(bool mayPull) {
    if (!mover) return false;
    if (current()) {
        TaskOffsets& own = offsets();
        own.drawnX.stepsWhenAsked = false;
        own.drawnX.step();
        own.drawnY.stepsWhenAsked = false;
        own.drawnY.step();
    }
    bool over = false;
    switch (state) {
        case Opening:
            if (mover->x[0].busy() || mover->y[0].busy()) break;
            if (rules_.usesFinger) services_.input->pointers.use();
            over = true;
            break;
        case Resting: rest(mayPull); break;
        case Pulled:
            if (!pull(mayPull)) over = letGo();
            break;
        case SpringBack: over = springBack(); break;
        case SlidingOut: over = slidOut(); break;
        case SlidingBack: over = slidOneBack(); break;
        default: break;
    }
    if (over) {
        mouseMoved();
        state = Resting;
    }
    if (state != Resting || (side != 0 && mover->x[0].busy()) || (strip != 0 && mover->y[0].busy())) return true;
    if (!current()) return false;
    TaskOffsets& own = offsets();
    return own.drawnX.busy() || own.drawnY.busy();
}

void SlideScreen::slideOut() {
    if (state == SlidingOut || !mover) {
        open = false;
        return;
    }
    TaskOffsets::Fade& x1 = mover->x[1];
    TaskOffsets::Fade& y0 = mover->y[0];
    TaskOffsets::Fade& y1 = mover->y[1];
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    if (side != 0) {
        const float at = x1.value();
        const int n = framesLeft(side < 0 ? w + at : w - at, kSideFrames, w);
        if (!task) {
            // The exe takes the faders of y for it.
            y0.fader.put(at + home);
            y0.fader.glide(side < 0 ? home - w : w + home, n);
        } else {
            x1.fader.put(at);
            x1.fader.glide(static_cast<float>(side < 0 ? -width : width), n);
        }
    }
    if (strip != 0) {
        const float at = y1.value();
        const int n = framesLeft(h - at, kDownFrames, h);
        if (!parent && !parentIsRoot) {
            y0.fader.put(y0.value() + y1.value());
            y1.fader.put(0.0f);
            y0.fader.glide(home, n);
        } else if (!task) {
            y0.fader.put(at + home);
            y0.fader.glide(h + home, n);
        } else {
            y1.fader.put(at);
            y1.fader.glide(h, n);
        }
    }
    open = false;
    state = SlidingOut;
}

void SlideScreen::slideBack() {
    if (level < 2) {
        slideOut();
        open = false;
        return;
    }
    if (state == SlidingBack || !mover) {
        open = false;
        return;
    }
    TaskOffsets::Fade& x = mover->x[1];
    TaskOffsets::Fade& y = mover->y[1];
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    if (side != 0) {
        const float at = x.value();
        x.fader.put(at);
        x.fader.glide(static_cast<float>(side < 0 ? -width : width), framesLeft(h - at, kSideFrames, w));  // the height: a slip of the exe
    }
    if (strip != 0) {
        const float at = y.value();
        y.fader.put(at);
        y.fader.glide(h, framesLeft(h - at, kDownFrames, h));
    }
    state = SlidingBack;
    if (FiberTask* now = current()) {
        for (ObjectLink* part = now->parts.first; part; part = part->next()) {
            if (auto* list = dynamic_cast<SlidingList*>(part)) list->slidBack(*this, level);
        }
    }
    open = false;
}

void SlideScreen::unlink() {
    TaskOffsets* own = current() ? &offsets() : nullptr;
    if (side != 0) {
        if (mover) {
            mover->x[0].fader.put(0.0f);
            mover->x[1].fader.put(0.0f);
        }
        if (own) own->x[0].fader.put(0.0f);
    }
    if (strip != 0) {
        if (mover) {
            mover->y[0].fader.put(home);
            mover->y[1].fader.put(0.0f);
        }
        if (own) own->y[0].fader.put(0.0f);
    }
    task = nullptr;
    side = strip = 0;
    pair = 1;
    state = Resting;
    mover = nullptr;
    width = height = 0;
    home = 0.0f;
    open = false;
    removeFromList();
}

}  // namespace nyan::luca
