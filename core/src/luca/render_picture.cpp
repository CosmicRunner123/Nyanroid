#include "nyan/luca/render_picture.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/common/error.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

// Kanon.exe 0x140287c10.
RenderPicture::RenderPicture(Services& services, int width, int height) : services_(services) { resize(width, height); }

RenderPicture::~RenderPicture() { release(); }

void RenderPicture::release() {
    if (made_ && !store_.expired() && losses_ == services_.textures->losses()) services_.textures->destroyLater(target_);
    if (made_ && !store_.expired()) services_.textures->forgetRender(this);
    made_ = filled_ = false;
    dropPixels();
    target_.id = target_.texture.id = 0;
}

void RenderPicture::resize(int width, int height) {
    release();
    if (width <= 0) width = services_.width;
    if (height <= 0) height = services_.height;
    if (width > 0x7fff || height > 0x7fff) fail("Luca System: a render of a wrong size");
    target_.width = width, target_.height = height;
    target_.texture.width = static_cast<int16_t>(width);
    target_.texture.height = static_cast<int16_t>(height);
    target_.texture.format = kFormatColor;
    target_.texture.render = &target_;
    rest();
}

bool RenderPicture::there() const { return made_ && !store_.expired() && losses_ == services_.textures->losses(); }
bool RenderPicture::filled() const { return filled_ && there(); }

// The picture side as begin() leaves it (Kanon.exe 0x140287f10, 0x14010fac0).
void RenderPicture::rest() {
    params = DrawParams{};
    smooth = 1;  // 0x14010fac0; begin() then turns +0xee5 off (0x140287f10)
    params.mode = kModeOpaque;
    params.pictureId = -1;
    x = y = 0.0f;
    setSource(0.0f, 0.0f, static_cast<float>(target_.width), static_cast<float>(target_.height));
    visible = true;
    steps = 0;
    scale_ = 1.0f;
    turn_ = 0.0f;
}

void RenderPicture::begin(bool reset) {
    if (!there()) {
        TextureStore& store = *services_.textures;
        target_.id = store.newNumber();
        target_.texture.id = store.newNumber();
        services_.host->createTarget(target_);
        store.addRender(this);
        store_ = store.alive();
        losses_ = store.losses();
        made_ = true;
        filled_ = false;
    }
    if (reset) {
        static uint64_t begins = 0;  // CARTAGRA.exe 0x140585a28
        stamp_ = ++begins;
        merge = {};
    }
    services_.canvas->beginPass(&target_);
    if (reset) rest();
}

void RenderPicture::keepPixels() {
    if (!filled()) return;
    kept_ = services_.host->readTarget(target_.id);
    if (kept_.size() != static_cast<size_t>(target_.width) * static_cast<size_t>(target_.height) * 4) dropPixels();
}

void RenderPicture::bringBack() {
    if (kept_.empty()) return;
    services_.host->createTarget(target_);
    services_.host->updatePicture(target_.texture.id, 0, 0, target_.width, target_.height, kept_.data(), target_.width * 4);
    losses_ = services_.textures->losses();
    dropPixels();
}

void RenderPicture::end(bool reset) {
    services_.canvas->endPass();
    filled_ = true;
    if (reset) {
        steps = 0;
        visible = true;
    }
}

void RenderPicture::setSource(float u, float v, float w, float h) {
    // A negative place keeps the one there is, without its fraction.
    sourceX = u < 0.0f ? static_cast<float>(static_cast<int>(sourceX)) : u;
    sourceY = v < 0.0f ? static_cast<float>(static_cast<int>(sourceY)) : v;
    sourceWidth = shownWidth = w;
    sourceHeight = shownHeight = h;
}

void RenderPicture::setPart(float left, float top, float u, float v, float w, float h) {
    setPosition(left, top);
    setSource(u, v, w, h);
}

void RenderPicture::setScale(float scale, float centreX, float centreY) { scale_ = scale, scaleX_ = centreX, scaleY_ = centreY; }

void RenderPicture::setTurn(float degrees, float centreX) { turn_ = degrees, turnX_ = centreX; }

namespace {

// Kanon.exe 0x140113c30.
void fade(DrawParams& p, int alpha) {
    if (alpha >= 0xff) return;
    for (uint32_t& c : p.color) c = (c & 0xffffff) | static_cast<uint32_t>(static_cast<uint8_t>((c >> 24) * static_cast<uint32_t>(alpha) / 0xff)) << 24;
}

}  // namespace

// Kanon.exe 0x1401138d0, what a render can have of it: nothing moves it, it has no layer, and its texture is never of format 8.
void RenderPicture::prepare() const {
    params.texture = &target_.texture;
    params.linear = smooth > 0;
    if (scale_ != 1.0f) params.linear = true;
}

DrawParams RenderPicture::prepared(int alpha) const {
    prepare();
    DrawParams p = params;
    fade(p, alpha);
    return p;
}

EffectPicture RenderPicture::view() const {
    prepare();
    return viewAsIs();
}

// What a render has of Kanon.exe 0x140110af0, 0x140111320 (Image::drawX(), drawY()): its place, the scene's shift and the place of the task that draws.
float RenderPicture::drawnAt(bool across) const {
    float at = across ? x : y;
    if (layer) at += across ? layer->x(true) : layer->y(true);
    if (services_.images) at += across ? services_.images->shiftX : services_.images->shiftY;
    if (const FiberTask* task = services_.tasks ? services_.tasks->current() : nullptr) at += across ? task->x() : task->y();
    return params.linear ? at : static_cast<float>(static_cast<int>(at));
}

EffectPicture RenderPicture::viewAsIs() const {
    EffectPicture v;
    v.params = params;
    v.params.texture = &target_.texture;
    v.firstX = v.movesX = v.stillX = x;
    v.firstY = v.movesY = v.stillY = y;
    if (layer) {
        v.stillX += layer->x(true), v.stillY += layer->y(true);
        v.inLayer = true;
        v.layerShakeX = layer->shakeX();
    }
    v.x = drawnAt(true), v.y = drawnAt(false);
    v.width = shownWidth, v.height = shownHeight;
    v.sourceX = sourceX, v.sourceY = sourceY, v.sourceWidth = sourceWidth, v.sourceHeight = sourceHeight;
    v.canvasWidth = target_.width, v.canvasHeight = target_.height;
    v.loaded = filled();
    v.steps = steps;
    v.scaleX = v.scaleY = scale_;
    return v;
}

void RenderPicture::drawPlain(int alpha) const {
    if (!visible || !filled() || !onScreen(*services_.canvas, view())) return;
    const DrawParams p = prepared(alpha);
    services_.canvas->drawRect(p, drawnAt(true), drawnAt(false), shownWidth, shownHeight, sourceX, sourceY, sourceWidth, sourceHeight);
}

// Of Kanon.exe 0x14011c7e0 what a render can have: a scale about a point (scale mode 0) and a turn about a vertical line.
void RenderPicture::draw(int alpha) const {
    if (scale_ == 1.0f && turn_ == 0.0f) return drawPlain(alpha);
    if (!visible || !filled()) return;
    prepare();
    const float x = drawnAt(true), y = drawnAt(false);  // not the plain place
    const float right = x + shownWidth, bottom = y + shownHeight;
    std::array<float, 12> p{x, y, 0.0f, right, y, 0.0f, x, bottom, 0.0f, right, bottom, 0.0f};
    const std::array<float, 12> plain = p;
    bool is3D = false;
    if (scale_ != 1.0f) {
        const float cx = x + scaleX_, cy = y + scaleY_;
        for (size_t i = 0; i < 12; i += 3) {
            p[i] = (p[i] - cx) * scale_ + cx;
            p[i + 1] = (p[i + 1] - cy) * scale_ + cy;
        }
    }
    if (turn_ != 0.0f) {
        const float rad = turn_ * 3.1415927410125732f / 180.0f;
        // (the exe's cosf and sinf work in f64 and round once)
        const float cosine = static_cast<float>(std::cos(static_cast<double>(rad))), sine = static_cast<float>(std::sin(static_cast<double>(rad)));
        const float cx = x + turnX_;
        for (size_t i = 0; i < 12; i += 3) {
            const float d = p[i] - cx;
            p[i] = cosine * d - sine * -0.0f + cx;
            p[i + 2] = sine * d + cosine * -0.0f + 0.0f;
        }
        is3D = true;
    }
    if (p == plain) return drawPlain(alpha);  // Kanon.exe 0x140114380
    DrawParams d = prepared(alpha);
    d.linear = true;
    services_.canvas->drawCorners(d, p, sourceX, sourceY, sourceWidth, sourceHeight, is3D);
}

}  // namespace nyan::luca
