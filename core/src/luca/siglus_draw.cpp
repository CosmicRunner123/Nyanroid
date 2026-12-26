#include "nyan/luca/siglus_draw.hpp"

#include <algorithm>
#include <utility>

#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

void SiglusDraw::clear() {
    events_.clear();
    frames_ = 0;
    since_ = services_.clock->now();
}

void SiglusDraw::add(Event event, int64_t delay) {
    event.start = now() + delay;
    events_.push_back(std::move(event));
}

void SiglusDraw::addCall(std::function<bool(const Event&, int, bool)> call, int length, int64_t delay) {
    Event event;
    event.kind = Call;
    event.call = std::move(call);
    event.length = length;
    add(std::move(event), delay);
}

void SiglusDraw::addAlpha(const ImageList& list, Image& image, int from, int to, int length, int64_t delay, Easing easing) {
    image.setAlpha(std::min(from, 255));
    Event event;
    event.kind = Alpha;
    event.image = list.track(image);
    event.from = from;
    event.to = to;
    event.length = length;
    event.easing = easing;
    add(std::move(event), delay);
}

namespace {
constexpr int kLarge = 1500, kOwnSize = 1000, kShrinks = 3000;
}

void SiglusDraw::addShrinkX(const ImageList& list, Image& image) {
    Event event;
    event.kind = ScaleX;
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
    setScale(image, s, s, image.canvasWidth() / 2, image.canvasHeight() / 2);
}

// 0x14035e300.
void SiglusDraw::apply(const Event& event, int64_t now) {
    Image* const image = event.image.get();
    if (!image) return;
    const int value = between(static_cast<int>(now) - static_cast<int>(event.start), 0, event.length, event.from, event.to, event.easing);
    if (event.kind == Alpha) image->setAlpha(std::min(value, 255));
    if (event.kind == ScaleX) scaleX(*image, value, event.centreX, event.centreY);
    if (event.kind == ScaleY) scaleY(*image, value, event.centreX, event.centreY);
}

void SiglusDraw::step(bool finish) {
    int64_t time = now();
    for (size_t i = 0; i < events_.size();) {
        // Of those here only the calls have no end of their own.
        const bool ends = events_[i].kind != Call;
        if (finish && ends) {
            const int64_t last = ((events_[i].length + events_[i].start) * 60 + 999) / 1000;
            frames_ = std::max(frames_, last);
            time = now();
        }
        bool over;
        if (ends) {
            const Event& event = events_[i];
            if (event.start <= time) apply(event, time);
            over = event.length + event.start <= time;
        } else {
            const Event event = events_[i];  // it may add others
            over = !event.call(event, static_cast<int>(time), finish);
        }
        if (over) {
            events_.erase(events_.begin() + static_cast<ptrdiff_t>(i));
        } else {
            ++i;
        }
    }
    // The next step's time: whole frames, half a frame ahead (0x1404a2810).
    frames_ = static_cast<int64_t>((services_.clock->now() - since_ + 8.33) * 60.0 / 1000.0);
}

}  // namespace nyan::luca
