#include "nyan/luca/siglus_draw.hpp"

#include <algorithm>
#include <utility>

#include "custom_moves_lunaria_parts.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/siglus_particle.hpp"
#include "siglus_parts.hpp"

namespace nyan::luca {

using namespace siglus;

namespace {

// Those that come to an end: the only ones step() finishes and takes away by itself (kind - 5 below 0x15, unsigned).
bool endsByItself(int kind) { return kind >= SiglusDraw::DrawStart && kind <= SiglusDraw::Value; }
int64_t framesUntil(int64_t milliseconds) { return (milliseconds * 60 + 999) / 1000; }
// 16.666 here, not 16.667 (exe, [0x1404a2a40]).
int64_t framesOf(int64_t milliseconds) { return whole(static_cast<float>(milliseconds) / 16.666f); }

}  // namespace

// ---- putting something on it ----------------------------------------------------------------------------------------

// LUNARiA.exe 0x14035dd60.
void SiglusDraw::add(Event event, int64_t delay) {
    event.start = static_cast<int32_t>(time()) + delay;
    event.value = event.from;
    events_.push_back(std::move(event));
}

void SiglusDraw::addCall(std::function<bool(const Event&, int, bool)> call, int length, int64_t delay) {
    Event event;
    event.kind = Call;
    event.target = Picture;
    event.call = std::move(call);
    event.length = length;
    event.centreX = event.centreY = kMiddle;
    add(std::move(event), delay);
}

void SiglusDraw::addAlpha(const ImageList& list, Image& image, int from, int to, int length, int64_t delay, Easing easing) {
    setStrength(image, from);
    Event event;
    event.kind = Transparent;
    event.target = Picture;
    event.number = -1;
    event.image = list.track(image);
    event.from = from;
    event.to = to;
    event.length = length;
    event.easing = easing;
    event.centreX = event.centreY = kMiddle;
    add(std::move(event), delay);
}

namespace {
constexpr int kLarge = 1500, kOwnSize = 1000, kShrinks = 3000;
}

void SiglusDraw::addShrinkX(const ImageList& list, Image& image) {
    Event event;
    event.kind = ScaleX;
    event.target = Picture;
    event.number = -1;
    event.image = list.track(image);
    event.from = kLarge;
    event.to = kOwnSize;
    event.length = kShrinks;
    event.easing = SlowEnd;
    event.centreX = static_cast<int>(image.width) / 2;
    event.centreY = static_cast<int>(image.height) / 2;
    scaleX(image, kLarge, event.centreX, event.centreY);
    add(std::move(event), 0);
}

void SiglusDraw::addShrinkY(const ImageList& list, Image& image) {
    Event event;
    event.kind = ScaleY;
    event.target = Picture;
    event.number = -1;
    event.image = list.track(image);
    event.from = kLarge;
    event.to = kOwnSize;
    event.length = kShrinks;
    event.easing = SlowEnd;
    event.centreX = static_cast<int>(image.width) / 2;
    event.centreY = static_cast<int>(image.height) / 2;
    scaleY(image, kLarge, event.centreX, event.centreY);
    add(std::move(event), 0);
}

void SiglusDraw::addBright(SiglusParticle& particles, int from, int to) {
    particles.brighten(from);
    Event event;
    event.kind = Bright;
    event.target = Particles;
    event.number = -1;
    event.particles = &particles;
    event.from = from;
    event.to = to;
    event.length = 2000;
    event.centreX = event.centreY = kMiddle;
    add(std::move(event), 0);
}

// ---- values ---------------------------------------------------------------------------------------------------------

int SiglusDraw::between(int now, int begin, int end, int from, int to, int easing) {
    if (end <= now) return to;
    if (now < begin) return from;
    const int64_t length = end - begin;
    const int64_t done = now - begin;
    const int64_t way = static_cast<int32_t>(static_cast<uint32_t>(to) - static_cast<uint32_t>(from));
    if (easing == Linear) return static_cast<int>(from + way * done / length);
    if (easing == SlowBegin) return static_cast<int>(way * done * done / length / length + from);
    if (easing == SlowEnd) return static_cast<int>(to - way * (done - length) * (done - length) / length / length);
    return 0;
}

namespace {

void setScale(Image& image, float x, float y, int centreX, int centreY) {
    Zoom& scale = image.scale;
    if (centreX == SiglusDraw::kMiddle) centreX = image.canvasWidth() / 2;
    if (centreY == SiglusDraw::kMiddle) centreY = image.canvasHeight() / 2;
    scale.elapsed = scale.frames = 0.0f;
    scale.breath = scale.swingX = scale.swingY = 0.0f;
    scale.x0 = scale.y0 = scale.x1 = scale.y1 = 0.0f;
    scale.time = scale.limit = 0.0f;
    scale.from = scale.to = scale.now = {x, y, static_cast<float>(centreX), static_cast<float>(centreY)};
    scale.used = true;
    scale.thereAndBack = false;
    scale.keep = 0;
}

}  // namespace

void SiglusDraw::scaleX(Image& image, int thousandths, int centreX, int centreY) {
    setScale(image, static_cast<float>(thousandths) / 1000.0f, image.scale.from.y, centreX, centreY);
}

void SiglusDraw::scaleY(Image& image, int thousandths, int centreX, int centreY) {
    setScale(image, image.scale.from.x, static_cast<float>(thousandths) / 1000.0f, centreX, centreY);
}

void SiglusDraw::scaleBoth(Image& image, int thousandths) {
    const float s = static_cast<float>(thousandths) / 1000.0f;
    setScale(image, s, s, kMiddle, kMiddle);
}

namespace {

// Where an event is in its course: a loop begins again, a turn goes back in its second half.
struct Course {
    int t = 0, begin = 0, end = 0, from = 0, to = 0;
};
Course courseOf(const SiglusDraw::Event& event, int t) {
    if (event.kind >= SiglusDraw::TurnBright) {
        const int length = event.length, both = length * 2;
        t %= both;
        if (t < length) return {t, 0, length, event.from, event.to};
        return {t, length, both, event.to, event.from};
    }
    if (event.kind >= SiglusDraw::LoopBright) t %= event.length;
    return {t, 0, event.length, event.from, event.to};
}

int numberAt(const SiglusDraw::Event& event, int t) {
    const Course c = courseOf(event, t);
    return SiglusDraw::between(c.t, c.begin, c.end, c.from, c.to, event.easing);
}
float placeAt(const SiglusDraw::Event& event, int t) {
    const Course c = courseOf(event, t);
    return lunaria_moves::between(c.t, c.begin, c.end, static_cast<float>(c.from), static_cast<float>(c.to), event.easing);
}

// The kind that does the same once.
int onceOf(int kind) {
    switch (kind) {
        case SiglusDraw::LoopBright: return SiglusDraw::Bright;
        case SiglusDraw::LoopTransparent: return SiglusDraw::Transparent;
        case SiglusDraw::LoopRotateX: return SiglusDraw::RotateX;
        case SiglusDraw::LoopRotateY: return SiglusDraw::RotateY;
        case SiglusDraw::LoopRotateZ: return SiglusDraw::RotateZ;
        case SiglusDraw::LoopScaleX: return SiglusDraw::ScaleX;
        case SiglusDraw::LoopScaleY: return SiglusDraw::ScaleY;
        case SiglusDraw::LoopPat: return SiglusDraw::Pat;
        case SiglusDraw::LoopParts: return SiglusDraw::Parts;
        case SiglusDraw::LoopValue: return SiglusDraw::Value;
        default: break;
    }
    if (kind >= SiglusDraw::TurnBright && kind <= SiglusDraw::TurnValue) return kind - 0x20;
    return kind < SiglusDraw::LoopBright ? kind : 0;
}

int valueNow(Image& image, Fader<float>& fader) {
    fader.look(image.services().motion, image.services().motionRules);
    return whole(fader.value());
}

}  // namespace

// The first half of 0x14035e300. Only some kinds are there for a crowd.
void SiglusDraw::applyToParticles(Event& event, int t) {
    SiglusParticle& crowd = *event.particles;
    const auto fromNow = [&event](int now) {
        if (event.from == kFromNow) event.from = now;
    };
    switch (event.kind) {
        case Close: crowd.stop(); break;
        case Bright: case LoopBright: case TurnBright: crowd.brighten(event.value = numberAt(event, t)); break;
        case Dark: case TurnDark: crowd.darken(event.value = numberAt(event, t)); break;
        case Transparent: fromNow(crowd.strength); [[fallthrough]];
        case TurnTransparent:
            event.value = numberAt(event, t);
            crowd.strength = static_cast<uint8_t>(std::min(event.value, 0xff));
            break;
        case MoveX: fromNow(crowd.shiftX); [[fallthrough]];
        case TurnMoveX: crowd.shiftTo(event.value = numberAt(event, t)); break;
        case MoveY: fromNow(crowd.shiftY); [[fallthrough]];
        case TurnMoveY: crowd.shiftToY(event.value = numberAt(event, t)); break;
        case ScaleX:
            fromNow(whole(crowd.stretchX * 1000.0f));
            crowd.stretchX = static_cast<float>(event.value = numberAt(event, t)) / 1000.0f;
            break;
        case ScaleY:
            fromNow(whole(crowd.stretchX * 1000.0f));  // the one across (exe slip)
            crowd.stretchY = static_cast<float>(event.value = numberAt(event, t)) / 1000.0f;
            break;
        default: break;
    }
}

void SiglusDraw::applyToImage(Event& event, Image& image, int t) {
    if (event.ends == Shows || event.ends == ShowsAndHides || event.ends == ShowsAndDrops) {
        if (!image.hasPicture() || !image.visible || (image.alpha.state == Fader<int>::Rising && image.alpha.delay != 0.0f)) image.show(0);
    }
    const auto fromNow = [&event](auto now) {
        if (event.from == kFromNow) event.from = static_cast<int>(now());
    };
    const auto tenths = [](const Turn& turn) { return whole(turn.nowAngle * 10.0f); };
    // The middle's two halves are looked up apart (exe).
    const auto turnTo = [&](Turn& turn) {
        const int cx = event.centreX == kMiddle ? image.canvasWidth() / 2 : event.centreX;
        const int cy = event.centreY == kMiddle ? image.canvasHeight() / 2 : event.centreY;
        turn.set(static_cast<float>(event.value) / 10.0f, static_cast<float>(cx), static_cast<float>(cy), 0);
    };
    // Loops and turns there and back take `from` as it stands, even kFromNow (exe).
    const bool once = event.kind < LoopBright;
    const int kind = onceOf(event.kind);
    if (once) {
        switch (kind) {
            case Bright: fromNow([&] { return image.params.color2 >> 24; }); break;
            case Dark: fromNow([&] { return image.addColor[0]; }); break;
            case Transparent: fromNow([&] { return image.color[0] >> 24; }); break;
            case MoveX: fromNow([&] { return valueNow(image, image.place[1].x); }); break;
            case MoveX2: fromNow([&] { return valueNow(image, image.place[2].x); }); break;
            case MoveY: fromNow([&] { return valueNow(image, image.place[1].y); }); break;
            case MoveY2: fromNow([&] { return valueNow(image, image.place[2].y); }); break;
            case RotateX: fromNow([&] { return tenths(image.turn[1]); }); break;
            case RotateY: fromNow([&] { return tenths(image.turn[0]); }); break;
            case RotateZ: fromNow([&] { return tenths(image.turn[2]); }); break;
            case ScaleX: fromNow([&] { return whole(image.scale.from.x * 1000.0f); }); break;
            case ScaleY: fromNow([&] { return whole(image.scale.from.y * 1000.0f); }); break;
            case Sepia: fromNow([&] { return image.sepia; }); break;
            default: break;
        }
    }
    switch (kind) {
        case Bright: case Dark: case ColorRate: case Transparent: case RotateX: case RotateY: case RotateZ:
        case ScaleX: case ScaleY: case Sepia: case Pat: case Parts: case Value: event.value = numberAt(event, t); break;
        default: break;
    }
    switch (kind) {
        case DrawStart: image.show(0); break;
        case DrawEnd: image.fadeOut(0); break;
        case Close: image.drop(); break;
        // Every fourth of 60ths of a second counted from the end: 128 or 255.
        case SysBlink: setStrength(image, whole(static_cast<float>(((event.length - t) * 60) / 1000 & 4) * 0.25f * 127.0f + 128.0f)); break;
        case Bright: tint(image, event.value, 0xffffff); break;
        case Dark: darken(image, event.value); break;
        case ColorRate: tint(image, event.value, static_cast<uint32_t>(event.centreX)); break;
        case Transparent: setStrength(image, event.value); break;
        case MoveX: image.place[1].x.put(placeAt(event, t)); break;
        case MoveX2: image.place[2].x.put(placeAt(event, t)); break;
        case MoveY: image.place[1].y.put(placeAt(event, t)); break;
        case MoveY2: image.place[2].y.put(placeAt(event, t)); break;
        case RotateX: turnTo(image.turn[1]); break;  // 0x14035c850
        case RotateY: turnTo(image.turn[0]); break;  // 0x14035c930
        case RotateZ: turnTo(image.turn[2]); break;  // 0x1402e2320
        case ScaleX: scaleX(image, event.value, event.centreX, event.centreY); break;
        case ScaleY: scaleY(image, event.value, event.centreX, event.centreY); break;
        case Sepia: image.sepia = static_cast<uint8_t>(event.value); break;
        case Pat: showCell(image, event.value, event.centreX, event.centreY); break;
        case Parts: {  // 0x14035ca10
            const Part& part = event.parts[event.value];
            image.setSource(static_cast<float>(part.u), static_cast<float>(part.v), static_cast<float>(part.w), static_cast<float>(part.h));
            image.place[2].put(static_cast<float>(part.x), static_cast<float>(part.y));
            break;
        }
        default: break;
    }
}

// LUNARiA.exe 0x14035e300.
void SiglusDraw::apply(Event& event, int64_t now) {
    const int t = static_cast<int>(static_cast<uint32_t>(now) - static_cast<uint32_t>(event.start));
    event.value = 0;
    if (event.target == Particles && event.particles) applyToParticles(event, t);
    // The exe keeps bare pointers; a picture its list has let go of is passed over here.
    if (event.target == Picture && event.image) applyToImage(event, *event.image, t);
}

// ---- a frame --------------------------------------------------------------------------------------------------------

// It is over: in 0x14035f9e0.
void SiglusDraw::end(size_t index) {
    const Event& event = events_[index];
    if (event.target == Picture) {
        Image* const image = event.image.get();
        const int ends = event.ends;
        if (image && (ends == Hides || ends == ShowsAndHides || ends == HidesAndEnds)) image->fadeOut(0);
        if (image && (ends == Drops || ends == ShowsAndDrops)) {
            image->drop();
            image->clear();
        }
        if (image && ends >= Drops && ends <= HidesAndEnds) {
            for (Event& other : events_) {
                if (isFor(other, Any, image)) other.kind = Deleted;
            }
        }
    }
    if (event.target == Particles && event.particles && (event.ends == Drops || event.ends == ShowsAndDrops)) event.particles->stop();
    events_.erase(events_.begin() + static_cast<ptrdiff_t>(index));
}

void SiglusDraw::step(bool finish) {
    if (stopped) return;
    if (finish) finishAsked_ = true;
    if (!events_.empty()) {
        int64_t now = time();
        int64_t limit = -1;  // frames: finishing goes no further
        bool barred;
        if (barredFrom != -1 && barredUntil != -1 && barredFrom < barredUntil) {
            barred = barredFrom <= now && now < barredUntil;
        } else {
            barred = (barredUntil != -1 && now < barredUntil) || (barredFrom != -1 && now >= barredFrom);
            if (!barred) {
                // At the hold for as long as it lasts.
                if (held_ && holdAt_ != -1 && now >= holdAt_ && now < holdAt_ + holdLength_) {
                    barred = true;
                } else {
                    held_ = false;
                }
            }
        }
        if (barred) finish = false;
        if (finish) {
            int64_t mark = -1;
            if (holdAt_ != -1 && now < holdAt_) {
                held_ = true;
                mark = holdAt_;
            }
            if (barredFrom != -1 && now < barredFrom) mark = mark == -1 ? barredFrom : std::min(mark, barredFrom);
            if (mark != -1) limit = framesUntil(mark);
        }
        for (size_t i = 0; i < events_.size();) {
            const int kind = events_[i].kind;
            if (finish && endsByItself(kind)) {
                const int64_t last = static_cast<int32_t>(framesUntil(events_[i].length + events_[i].start));
                frames_ = std::max(frames_, limit == -1 ? last : limit);
                now = static_cast<int64_t>(static_cast<int32_t>(frames_)) * 1000 / 60;
            }
            bool over = kind == Deleted;
            if (kind == Call && events_[i].call) {
                const Event event = events_[i];  // it may add others
                over = !event.call(event, static_cast<int>(now), finish);
                if (i >= events_.size()) break;  // or have cleared it all, where the exe would go wrong
            } else if (kind == Open) {
                Image* const image = events_[i].image.get();
                if (image && image->open(events_[i].from)) {
                    const Event event = events_[i];
                    if (event.call) event.call(event, static_cast<int>(now), false);
                    if (i >= events_.size()) break;
                    over = true;
                }
            } else if (!over && events_[i].start <= now) {
                apply(events_[i], now);
            }
            if (!over && endsByItself(events_[i].kind)) over = events_[i].length + events_[i].start <= now;
            if (over) {
                end(i);
            } else {
                ++i;
            }
        }
    }
    // The next step's time: whole frames, half a frame ahead (0x1404a2810).
    frames_ = static_cast<int64_t>((clockNow(services_) - since_ + 8.33) * 60.0 / 1000.0);
}

// ---- the other slots ------------------------------------------------------------------------------------------------

// LUNARiA.exe 0x14035cd40. That step() was asked to finish stays (exe).
void SiglusDraw::clear() {
    events_.clear();
    restart();
    holdAt_ = barredUntil = barredFrom = -1;
    held_ = stopped = false;
}

bool SiglusDraw::isFor(const Event& event, int kind, const void* target) {
    const void* const its = event.target == Particles ? static_cast<const void*>(event.particles) : static_cast<const void*>(event.image.get());
    return (event.kind == kind || kind == Any) && its == target;
}

bool SiglusDraw::has(int kind, const void* target) const {
    return std::any_of(events_.begin(), events_.end(), [&](const Event& event) { return isFor(event, kind, target); });
}

int SiglusDraw::removeIf(const std::function<bool(const Event&)>& test, bool atEnd) {
    int removed = 0;
    for (size_t i = 0; i < events_.size();) {
        if (!test(events_[i])) {
            ++i;
            continue;
        }
        if (atEnd) apply(events_[i], events_[i].length + events_[i].start);
        events_.erase(events_.begin() + static_cast<ptrdiff_t>(i));
        ++removed;
    }
    return removed;
}

int SiglusDraw::remove(int kind, const void* target, int to) {
    return removeIf([&](const Event& event) { return isFor(event, kind, target) && event.to == to; }, false);
}

int SiglusDraw::remove(int kind, const void* target) {
    return removeIf([&](const Event& event) { return isFor(event, kind, target); }, false);
}

int SiglusDraw::finish(int kind, const void* target, int to) {
    return removeIf([&](const Event& event) { return isFor(event, kind, target) && event.to == to; }, true);
}

// The exe leaves calls and those below as they are here; apply() has nothing to do for them but show the picture (Event::ends).
int SiglusDraw::finish(int kind, const void* target) {
    int removed = 0;
    for (size_t i = 0; i < events_.size();) {
        if (!isFor(events_[i], kind, target)) {
            ++i;
            continue;
        }
        if (events_[i].kind > Call) apply(events_[i], events_[i].length + events_[i].start);
        events_.erase(events_.begin() + static_cast<ptrdiff_t>(i));
        ++removed;
    }
    return removed;
}

int SiglusDraw::removeTurns() {
    return removeIf([](const Event& event) { return event.kind >= 0x27; }, false);
}

int SiglusDraw::removeCalls() {
    return removeIf([](const Event& event) { return event.kind == Call; }, false);
}

void SiglusDraw::retarget(int kind, const void* target, const ImageList& list, Image& image) {
    for (Event& event : events_) {
        if (isFor(event, kind, target)) event.image = list.track(image);
    }
}

void SiglusDraw::retarget(int kind, const void* target, SiglusParticle& particles) {
    for (Event& event : events_) {
        if (isFor(event, kind, target)) event.particles = &particles;
    }
}

SiglusDraw::Event* SiglusDraw::find(int kind, const void* target, int number) {
    for (Event& event : events_) {
        // Any is no wildcard here (exe).
        if (event.kind == kind && isFor(event, kind, target) && (number == kAnyNumber || event.number == number)) return &event;
    }
    return nullptr;
}

SiglusDraw::Event SiglusDraw::copyOf(int kind, const void* target, int number) const {
    const Event* const event = const_cast<SiglusDraw*>(this)->find(kind, target, number);
    return event ? *event : Event{};
}

bool SiglusDraw::move(int kind, const void* target, int number, bool first) {
    Event* const found = find(kind, target, number);
    if (!found) return false;
    Event event = std::move(*found);
    events_.erase(events_.begin() + (found - events_.data()));
    events_.insert(first ? events_.begin() : events_.end(), std::move(event));
    return true;
}

void SiglusDraw::setSince() { since_ = clockNow(services_) - static_cast<double>(time()); }

// LUNARiA.exe 0x140360000.
void SiglusDraw::skipTime(int64_t milliseconds) {
    if (milliseconds != 0) {
        frames_ += framesOf(milliseconds);
    } else {
        int64_t now = time();
        int64_t mark = holdAt_ != -1 && now < holdAt_ ? holdAt_ : -1;
        if (barredFrom != -1 && now < barredFrom) mark = mark == -1 ? barredFrom : std::min(mark, barredFrom);
        if (mark != -1) {
            now = framesUntil(mark);
        } else {
            for (const Event& event : events_) {
                if (endsByItself(event.kind) || event.kind == Call) now = std::max(now, event.length + event.start);
            }
        }
        frames_ = framesOf(now);  // of a mark they are frames already (exe slip)
    }
    setSince();
    Fiber::yield();
}

void SiglusDraw::skipFrames(int frames) {
    frames_ += frames;
    setSince();
    Fiber::yield();
}

void SiglusDraw::setTime(int64_t milliseconds) {
    frames_ = framesOf(milliseconds);
    setSince();
    Fiber::yield();
}

bool SiglusDraw::finished(bool onlyOnce, bool withoutCalls) const {
    if (!onlyOnce) return events_.empty();
    return std::none_of(events_.begin(), events_.end(), [&](const Event& event) { return event.kind < 0x1a && !(withoutCalls && event.kind == Call); });
}

void SiglusDraw::toEnd() {
    int64_t last = 0;
    for (const Event& event : events_) last = std::max(last, event.length + event.start);
    frames_ = static_cast<int32_t>(last * 60 / 1000);
    setSince();
}

// LUNARiA.exe 0x140360500.
void SiglusDraw::wait(int64_t milliseconds, int until, const std::function<void()>& eachFrame) {
    const auto pass = [&] {
        if (eachFrame) eachFrame();
        Fiber::yield();
    };
    if (milliseconds == -1) {
        while (!finished(true, true)) pass();
        return;
    }
    const int64_t begin = static_cast<int32_t>(frames_);
    finishAsked_ = false;
    const int64_t length = framesOf(milliseconds);
    while (frames_ - begin < length) {
        if (until == 1 ? finishAsked_ : finished(until == 2 || until == 3, until != 3)) return;
        pass();
    }
}

void SiglusDraw::waitFor(int kind, const void* target) {
    while (has(kind, target)) Fiber::yield();
}

void SiglusDraw::restart() {
    frames_ = 0;
    since_ = clockNow(services_);
}

bool SiglusDraw::holdAt(int64_t at) {
    if (holdAt_ != -1 && time() < holdAt_) return true;
    setHold(at, 100);
    return false;
}

}  // namespace nyan::luca
