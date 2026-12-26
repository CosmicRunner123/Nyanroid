#include "nyan/luca/siglus_particle.hpp"

#include "nyan/luca/fiber.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/services.hpp"
#include "nyan/luca/siglus_draw.hpp"
#include "siglus_parts.hpp"

namespace nyan::luca {

using namespace siglus;

// LUNARiA.exe 0x140407d1c.
int siglusRand(Services& services) {
    uint32_t& seed = ImageWorld::of(services).crtRandSeed;
    seed = seed * 0x343fdu + 0x269ec3u;
    return static_cast<int>(seed >> 16 & 0x7fff);
}

int siglusRand(Services& services, int from, int to) {
    const int span = to - from;
    if (span == 0) return from;
    const int r = siglusRand(services);
    return span > 0 ? from + r % (span + 1) : to + r % ((from - to) + 1);
}

// LUNARiA.exe 0x140368590.
void SiglusParticle::attach(std::span<Image* const> pictures) {
    pictures_.assign(pictures.begin(), pictures.end());
    pieces_.resize(pictures.size());
    state_ = Off;
    count_ = 0;
}

// LUNARiA.exe 0x140360cb0.
void SiglusParticle::put(size_t number, int x, int y) {
    pictures_[number]->place[1].put(static_cast<float>(whole(static_cast<float>(x - baseX) * stretchX + static_cast<float>(baseX))),
                                    static_cast<float>(whole(static_cast<float>(y - baseY) * stretchY + static_cast<float>(baseY))));
}

// LUNARiA.exe 0x140360e80. What it asks of fields it has just written itself is left out: the mode a picture is drawn with (+0x4c is 0),
// the cell drawn by lot (+0xac and +0xb0 are 0: the first), and that the centre moves to the picture's middle (+0x90 is 0).
void SiglusParticle::begin(int picture, int count, const Course& course) {
    while (!pictures_.at(0)->open(picture)) Fiber::yield();
    count_ = count;
    stretchX = stretchY = 1.0f;
    gatherX = 960, gatherY = course.gatherY;
    aboutPoint = false;
    onceCount = count;
    fades = shrinks = false;  // `turns` stays (exe)
    alphaPoints = scalePoints = 0;
    alpha = scaleX = scaleY = Shape{};
    for (Image* image : pictures_) image->drop();
    shiftX = shiftY = 0;
    baseX = baseY = 0;
    const auto draw = [this](const Range& range) { return siglusRand(services_, range.from, range.to); };
    for (size_t i = 0; static_cast<int>(i) < count_; ++i) {
        Image& image = *pictures_[i];
        image.init();
        image.asked.init = false;
        while (!image.open(picture)) Fiber::yield();
        if (columns > 0 && rows > 0) showCell(image, 0, columns, rows);
        image.setPlace(gatherX, gatherY);
        Piece& piece = pieces_[i];
        piece.speedX = draw(course.speedX);
        piece.speedY = draw(course.speedY);
        piece.pullX = draw(course.pullX);
        piece.pullY = draw(course.pullY);
        piece.delay = 0;
        piece.length = siglusRand(services_) % 2001 + 11000;
        piece.x = siglusRand(services_) % 1921 - 960;
        piece.y = draw(course.y);
        put(i, piece.x, piece.y);
        piece.scaleX = draw(course.scaleX);
        piece.scaleY = draw(course.scaleY);
        const int middleX = image.canvasWidth() / 2, middleY = image.canvasHeight() / 2;
        SiglusDraw::scaleX(image, piece.scaleX, middleX, middleY);
        SiglusDraw::scaleY(image, piece.scaleY, middleX, middleY);
        piece.angle = draw(course.angle);
        setTurn(image, piece.angle);
        piece.angleTo = 0;
        piece.waiting = piece.wait = 0;
    }
    frames_ = 0;
    since_ = clockNow(services_);
    strength = strength2 = 0xff;
}

// LUNARiA.exe 0x140361ba0.
void SiglusParticle::aim(int from, int to) {
    turns = true;
    for (int i = 0; i < count_; ++i) pieces_[static_cast<size_t>(i)].angleTo = siglusRand(services_, from, to);
}

// LUNARiA.exe 0x140361c40.
void SiglusParticle::spread(int time) {
    for (int i = 0; i < count_; ++i) {
        const int half = time / count_ / 2;
        Piece& piece = pieces_[static_cast<size_t>(i)];
        piece.waiting = 1;
        const int off = siglusRand(services_, -half, half);
        piece.wait = i * time / count_ + off;
    }
}

// LUNARiA.exe 0x140360d70.
void SiglusParticle::start(State state) {
    state_ = state;
    frames_ = 0;
    since_ = clockNow(services_);
    for (size_t i = 0; static_cast<int>(i) < count_; ++i) {
        if (pieces_[i].waiting == 0) pictures_[i]->show(0);
    }
}

// LUNARiA.exe 0x140361d20.
void SiglusParticle::stop() {
    state_ = Off;
    for (Image* image : pictures_) {
        if (image) image->fadeOut(0);
    }
}

// LUNARiA.exe 0x14035c750.
void SiglusParticle::brighten(int level) {
    for (int i = 0; i < count_; ++i) tint(*pictures_[static_cast<size_t>(i)], level, 0xffffff);
}

// LUNARiA.exe 0x14035c7b0.
void SiglusParticle::darken(int level) {
    for (int i = 0; i < count_; ++i) siglus::darken(*pictures_[static_cast<size_t>(i)], level);
}

void SiglusParticle::shiftTo(int x) {
    shiftX = whole(static_cast<float>(x));
    for (int i = 0; i < count_; ++i) pictures_[static_cast<size_t>(i)]->place[2].x.put(static_cast<float>(shiftX));
}

void SiglusParticle::shiftToY(int y) {
    shiftY = whole(static_cast<float>(y));
    for (int i = 0; i < count_; ++i) pictures_[static_cast<size_t>(i)]->place[2].y.put(static_cast<float>(shiftY));
}

// LUNARiA.exe 0x140364950 (one turning point), 0x1403649b0 (two), 0x1402f2560 (none: from `from` to `to`).
int SiglusParticle::along(int t, int length, int points, const Shape& shape) {
    if (length <= t) return shape.to;
    if (t < 0) return shape.from;
    if (points == 0) return SiglusDraw::between(t, 0, length, shape.from, shape.to, SiglusDraw::Linear);
    const int first = length * shape.part / shape.whole;
    if (t <= first) return SiglusDraw::between(t, 0, first, shape.from, shape.middle, SiglusDraw::Linear);
    if (points == 1) return SiglusDraw::between(t, first, length, shape.middle, shape.to, SiglusDraw::Linear);
    const int second = length * shape.part2 / shape.whole2;
    if (t <= second) return SiglusDraw::between(t, first, second, shape.middle, shape.second, SiglusDraw::Linear);
    return SiglusDraw::between(t, second, length, shape.second, shape.to, SiglusDraw::Linear);
}

void SiglusParticle::look(size_t number, int t) {
    Image& image = *pictures_[number];
    const Piece& piece = pieces_[number];

    int shown = 0xff;
    if (alphaPoints == 1 || alphaPoints == 2) {
        shown = along(t, piece.length, alphaPoints, alpha);
    } else if (alphaPoints < 1 && fades) {
        shown = along(t, piece.length, 0, {.from = 0xff});
    }
    const uint32_t product = static_cast<uint32_t>(strength) * static_cast<uint32_t>(shown) / 0xff * strength2 / 0xff;
    setStrength(image, static_cast<int32_t>(std::min(product, 0xffu)));

    int x = 1000, y = 1000;
    if (ownScales) x = piece.scaleX, y = piece.scaleY;
    if (scalePoints == 1 || scalePoints == 2) {
        x = along(t, piece.length, scalePoints, scaleX);
        y = along(t, piece.length, scalePoints, scaleY);
    } else if (scalePoints < 1 && shrinks) {
        x = along(t, piece.length, 0, {.from = piece.scaleX});
        y = along(t, piece.length, 0, {.from = piece.scaleY});
    }
    x = whole(static_cast<float>(x) * stretchX);
    y = whole(static_cast<float>(y) * stretchY);
    const int angle = turns ? along(t, piece.length, 0, {.from = piece.angle, .to = piece.angleTo}) : 0;
    const bool point = aboutPoint || ownScales;
    const int middleX = point ? 0 : image.canvasWidth() / 2, middleY = point ? 0 : image.canvasHeight() / 2;
    SiglusDraw::scaleX(image, x, middleX, middleY);
    SiglusDraw::scaleY(image, y, middleX, middleY);
    setTurn(image, angle, middleX, middleY);
}

// LUNARiA.exe 0x140361da0: it has the three states one after another, each written out.
void SiglusParticle::step() {
    const int now = static_cast<int>(static_cast<int64_t>(static_cast<int32_t>(frames_)) * 1000 / 60);
    const int moved = state_ == Once ? onceCount : state_ == ForEver || state_ == Gather ? count_ : 0;
    for (size_t i = 0; static_cast<int>(i) < moved; ++i) {
        Image& image = *pictures_[i];
        Piece& piece = pieces_[i];
        if (piece.waiting == 1) {
            if (piece.wait >= now) {
                image.fadeOut(0);
                continue;
            }
            piece.waiting = 2;
            image.show(0);
        }
        const int passed = now - piece.delay - piece.wait;
        if (state_ == Once && piece.length - passed < 1) {
            setStrength(image, 0);
            image.fadeOut(0);
            continue;
        }
        const int t = passed % piece.length;
        int x, y;
        if (state_ == Gather) {
            // f32 as the exe has it, though all are whole numbers.
            const auto part = [t](int from, int to) {
                return static_cast<int32_t>(static_cast<uint32_t>(from - to) * static_cast<uint32_t>(t)) / -1000;
            };
            x = whole(static_cast<float>(part(piece.x, gatherX)) + static_cast<float>(piece.x));
            y = whole(static_cast<float>(part(piece.y, gatherY)) + static_cast<float>(piece.y));
        } else {
            const float at = static_cast<float>(t);
            const auto way = [at](int speed, int pull, int from) {
                return whole((static_cast<float>(pull) * at * at * 0.5f / 10000.0f + static_cast<float>(speed) * at / 10.0f) / 10.0f + static_cast<float>(from));
            };
            x = way(piece.speedX, piece.pullX, piece.x);
            y = way(piece.speedY, piece.pullY, piece.y);
        }
        put(i, x, y);
        look(i, t);
    }
    // The next step's time: whole frames, half a frame ahead (0x1404a2810).
    frames_ = static_cast<int64_t>((clockNow(services_) - since_ + 8.33) * 60.0 / 1000.0);
}

// LUNARiA.exe 0x140363980.
void SiglusParticle::skipFrames(int frames) {
    frames_ += frames;
    since_ = clockNow(services_) - static_cast<double>(frames_ * 1000 / 60);
}

// LUNARiA.exe 0x140363a10. 16.666 here, not 16.667 (exe, [0x1404a2a40]).
void SiglusParticle::setTime(int64_t milliseconds) {
    frames_ = whole(static_cast<float>(milliseconds) / 16.666f);
    since_ = clockNow(services_) - static_cast<double>(frames_ * 1000 / 60);
}

}  // namespace nyan::luca
