// How a picture is drawn: the second half of class Image (image.hpp). Kanon.exe 0x140119f30 to 0x140120d90.
//
// Compile with -ffp-contract=off, as image_motion.cpp.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "image_shape.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

uint32_t opaqueness(uint32_t color, uint32_t alpha) { return (color & 0xffffff) | (alpha << 24); }

}  // namespace

// Kanon.exe, everywhere in 0x14011c7e0: the plain rectangle, if no step has moved it yet.
void Image::take(Shape& shape) const {
    if (shape.moved) return;
    const float x0 = drawX(), y0 = drawY();
    const float x1 = x0 + width, y1 = y0 + height;
    shape.p = {x0, y0, 0.0f, x1, y0, 0.0f, x0, y1, 0.0f, x1, y1, 0.0f};
}

float Image::centreFromLeft(float size) const {
    const float c = centreX[centreIndex()];
    if (!(flip & 1)) return c;
    float full = fullWidth;
    if (full == 0.0f) full = world_.rules.mirroredMovieBySize && texture && texture->moving() ? size : static_cast<float>(canvasWidth());
    return full - c;
}

float Image::centreFromTop(float size) const {
    const float c = centreY[centreIndex()];
    if (!(flip & 2)) return c;
    float full = fullHeight;
    if (full == 0.0f) full = world_.rules.mirroredMovieBySize && texture && texture->moving() ? size : static_cast<float>(canvasHeight());
    return full - c;
}

// Kanon.exe 0x14011c7e0, its first half; CARTAGRA.exe 0x1401776a0, LUNARiA.exe 0x140117ab0, AIR.exe 0x14011bac0.
void Image::turnShape(Shape& shape) {
    const bool keepDepth = world_.rules.turnsKeepDepth;
    const double now = services().motion.time;

    // Where the stored part sits in its canvas. (Not insetX(): that one takes a canvas without a size of its own for the full one.)
    const auto inset = [this](int stored, bool mirrored, float full, float size) {
        if (!mirrored) return stored;
        if (full == 0.0f) return -stored;
        return stored != 0 || 0.0f < full - size ? static_cast<int>(full - size) - stored : 0;
    };
    const TextureRef* t = texture;
    const float hx = static_cast<float>(inset(t ? t->place().left : 0, flip & 1, fullWidth, width));
    const float hy = static_cast<float>(inset(t ? t->place().top : 0, flip & 2, fullHeight, height));
    const float cx = centreFromLeft(width), cy = centreFromTop(height);

    const Layer* in = layer();
    const bool byLayer = in && !noLayer;  // it moves with its layer
    const bool scaled = scaleOff == 0 && (scaleX != 1.0f || scaleY != 1.0f);

    // KOUSAI_TOSHI.exe 0x140155830: zoomed first and placed then. What has been turned before is lost.
    const auto zoomInPlace = [&](float sx, float sy) {
        const float x0 = ((insetX() - cx) - scaleCentreX) * sx, y0 = ((insetY() - cy) - scaleCentreY) * sy;
        const float x1 = width * sx + x0, y1 = sy * height + y0;
        const float px = placeX(false), py = placeY(false);
        const auto toX = [&](float x) { return (x + px) + scaleCentreX; };
        const auto toY = [&](float y) { return (y + py) + scaleCentreY; };
        shape.p = {toX(x0), toY(y0), 0.0f, toX(x1), toY(y0), 0.0f, toX(x0), toY(y1), 0.0f, toX(x1), toY(y1), 0.0f};
    };
    if (distance == 0.0f) {
        if (flip & 4) {
            take(shape);
            shape.turn(drawX() + width * 0.5f, drawY() + height * 0.5f, 1.5707964f);
            shape.moved = true;
        }
        if (scaled) {
            take(shape);
            const float x = (drawX() + scaleCentreX + cx) - hx, y = (drawY() + scaleCentreY + cy) - hy;
            if (scaleMode == Zoom::BeforeTurn) shape.scale(x, y, scaleX, scaleY);
            if (scaleMode == Zoom::InPlace) zoomInPlace(scaleX, scaleY);
            shape.moved = true;
        }
        for (size_t axis = 0; axis < 3; ++axis) {
            const Turn& r = turn[axis];
            if (r.nowAngle == 0.0f) continue;
            take(shape);
            const float x = (drawX() + r.nowCentreX + cx) - hx, y = (drawY() + r.nowCentreY + cy) - hy;
            if (axis == 2) {
                shape.turn(x, y, radians(r.nowAngle));
            } else {
                shape.tilt(axis, x, y, 0.0f, radians(r.nowAngle), keepDepth);
                shape.is3D = true;
            }
            shape.moved = true;
        }
        if (spinFrames != 0) {
            take(shape);
            shape.turn((left() + cx) - hx, (top() + cy) - hy, radians(spun(now, spinStart, spinFrames)));
            shape.moved = true;
        }
        if (scaled) {
            take(shape);
            float x = scaleCentreX, y = scaleCentreY;
            if (scaleMode != Zoom::Given) x = (drawX() + scaleCentreX + cx) - hx, y = (drawY() + scaleCentreY + cy) - hy;
            if (scaleMode == Zoom::AfterTurn || scaleMode == Zoom::Given) shape.scale(x, y, scaleX, scaleY);
            shape.moved = true;
        }
        if (byLayer) {
            if (scaleOff == 0 && (in->scaleX != 1.0f || in->scaleY != 1.0f) && in->scaleMode == Zoom::InPlace) {
                // One whose corners stand already keeps its place on the screen in them and gets the layer's on top (exe slip).
                const float lx = in->x(), ly = in->y();
                if (!shape.moved) {
                    const float x0 = drawX() - lx, y0 = drawY() - ly, x1 = x0 + width, y1 = y0 + height;
                    shape.p = {x0, y0, 0.0f, x1, y0, 0.0f, x0, y1, 0.0f, x1, y1, 0.0f};
                }
                shape.scale(in->scaleCentreX + in->baseX, in->scaleCentreY + in->baseY, in->scaleX, in->scaleY);
                for (size_t i = 0; i < 12; i += 3) shape.p[i] = shape.p[i] + lx, shape.p[i + 1] = shape.p[i + 1] + ly;
                shape.moved = true;
            }
            if (scaleOff == 0 && (in->scaleX != 1.0f || in->scaleY != 1.0f) && in->scaleMode == Zoom::BeforeTurn) {
                take(shape);
                shape.scale(in->x() + in->baseX + in->scaleCentreX, in->y() + in->baseY + in->scaleCentreY, in->scaleX, in->scaleY);
                shape.moved = true;
            }
            // Here the exe has one more turn of the layer (+0xd88 about +0xd8c, +0xd90). Nothing ever gives it an angle: in the
            // whole code only the layer's reset writes it, with 0.
        }
    } else {
        // A picture with a distance is drawn smaller. No picture of the known games has one (screen.md 13.4).
        const auto nearlyOne = [](float s, double by) { return std::fabs(1.0 - static_cast<double>(s)) < by ? 1.0f : s; };
        if (!byLayer) {
            if (scaled) {
                const float sx = nearlyOne(scaleX / distance, 0.0001), sy = nearlyOne(scaleY / distance, 0.0001);
                if (sx != 1.0f || sy != 1.0f) {
                    take(shape);
                    if (scaleMode == Zoom::BeforeTurn)
                        shape.scale((drawX() + scaleCentreX + cx) - hx, (drawY() + scaleCentreY + cy) - hy, sx, sy);
                    if (scaleMode == Zoom::InPlace) zoomInPlace(sx, sy);
                    shape.moved = true;
                }
            }
        } else {
            const float layerX = in->scaleX, layerY = in->scaleY;
            float sx = layerX / distance, sy = sx;  // the horizontal one for both (exe)
            if (scaleY != 1.0f) sy = (scaleY * layerY) / distance;
            if (scaleX != 1.0f) sx = (scaleX * layerX) / distance;
            sx = nearlyOne(sx, 0.0002), sy = nearlyOne(sy, 0.0002);
            const float ox = in->x() + in->baseX + in->scaleCentreX, oy = in->y() + in->baseY + in->scaleCentreY;
            float x = placeX(false), y = placeY(false);
            const bool wholeX = x - static_cast<float>(static_cast<int>(x)) == 0.0f, wholeY = y - static_cast<float>(static_cast<int>(y)) == 0.0f;
            if (in->scaleMode == Zoom::BeforeTurn) x = layerX * (x - ox) + ox, y = layerY * (y - oy) + oy;
            const bool still = !gliding() && scale.frames == 0.0f && scale.quake == 0.0f && scale.breath == 0.0f &&
                               !(stateNow() != -1 && (arc[0].frames != 0 || arc[0].forEver || arc[1].frames != 0 || arc[1].forEver)) &&
                               !(stateNow() != -1 && shaking());
            if ((still && layerX == 1.0f) || wholeX) x = std::round(x);
            if ((still && layerY == 1.0f) || wholeY) y = std::round(y);
            const float x0 = (insetX() - cx) * sx + x, y0 = (insetY() - cy) * sy + y;
            const float x1 = sx * width + x0, y1 = sy * height + y0;
            shape.p = {x0, y0, 0.0f, x1, y0, 0.0f, x0, y1, 0.0f, x1, y1, 0.0f};
            for (size_t axis = 0; axis < 3; ++axis) {
                float ax = placeX(false) + turn[axis].nowCentreX, ay = placeY(false) + turn[axis].nowCentreY;
                if (in->scaleMode == Zoom::BeforeTurn) ax = (ax - ox) * layerX + ox, ay = layerY * (ay - oy) + oy;
                if (axis == 2) shape.turn(ax, ay, radians(turn[axis].nowAngle));
                else shape.tilt(axis, ax, ay, 0.0f, radians(turn[axis].nowAngle), keepDepth);
            }
            shape.moved = true;
        }
    }

    if (in) {  // whatever noLayer says: a merged picture is turned with its layer when the render is drawn
        if (in->spinFrames != 0) {
            take(shape);
            shape.turn(in->x() + in->baseX, in->y() + in->baseY, radians(spun(now, in->spinStart, in->spinFrames)));
            shape.moved = true;
        }
        for (size_t axis = 0; axis < 3; ++axis) {
            const float angle = in->turn[axis].nowAngle;
            if (std::fmod(angle, 360.0f) == 0.0f) continue;
            take(shape);
            const float x = in->x() + in->baseX, y = in->y() + in->baseY;
            if (axis == 2) {
                shape.turn(x, y, radians(angle));
            } else {
                shape.tilt(axis, x, y, in->baseZ + 0.0f, radians(angle), keepDepth);
                shape.is3D = true;
            }
            shape.moved = true;
        }
    }
    if (byLayer && scaleOff == 0 && (in->scaleX != 1.0f || in->scaleY != 1.0f)) {
        take(shape);
        float x = in->scaleCentreX, y = in->scaleCentreY;
        if (in->scaleMode != Zoom::Given) x = in->x() + in->baseX + in->scaleCentreX, y = in->y() + in->baseY + in->scaleCentreY;
        if (in->scaleMode == Zoom::AfterTurn || in->scaleMode == Zoom::Given) shape.scale(x, y, in->scaleX, in->scaleY);
        shape.moved = true;
    }
    if (scale2.now.x != 1.0f || scale2.now.y != 1.0f) {
        take(shape);
        float x = scale2.now.centreX, y = scale2.now.centreY;
        if (scale2.centreMode != Zoom::Given) x = (drawX() + scale2.now.centreX + cx) - hx, y = (drawY() + scale2.now.centreY + cy) - hy;
        // The exe asks for the mode of the FIRST scale here; it is never another than these three.
        if (scaleMode >= Zoom::BeforeTurn && scaleMode <= Zoom::Given) shape.scale(x, y, scale2.now.x, scale2.now.y);
        shape.moved = true;
    }
    if (world_.zoom != 1.0f) {
        take(shape);
        shape.scale(world_.zoomX, world_.zoomY, world_.zoom, world_.zoom);
        shape.moved = true;
    }
    if (shape.moved) {
        // The screen's shift is in the place already: a slip of the exe.
        for (size_t i = 0; i < 12; i += 3) shape.p[i] = shape.p[i] + world_.shiftX, shape.p[i + 1] = shape.p[i + 1] + world_.shiftY;
    }
}

// ---- One picture ----------------------------------------------------------------------------------------------------

// Kanon.exe 0x140121f30, CARTAGRA.exe 0x14017d520.
void Image::chooseLanguage() {
    if (languages == 0 || extra != 0 || !extras) return;
    const int language = static_cast<int>(services().language);
    const TextureRef* now = extras + (language < languages ? language : languages - 1);
    const bool whole = width == static_cast<float>(ownWidth) && height == static_cast<float>(ownHeight) && sourceX == 0.0f && sourceY == 0.0f &&
                       sourceWidth == width && sourceHeight == height;
    if (whole && texture != now && frames.count == 0) {
        const PicturePlace& place = now->place();
        ownWidth = place.shownWidth, ownHeight = place.shownHeight;
        width = sourceWidth = static_cast<float>(ownWidth);
        height = sourceHeight = static_cast<float>(ownHeight);
        const size_t at = world_.rules.anchorPerLanguage ? static_cast<size_t>(now - extras) : 0;
        centreX[at] = static_cast<float>(place.anchorX), centreY[at] = static_cast<float>(place.anchorY);
    }
    texture = now;
}

// Is any of it in its clip, or without one on the screen? Kanon.exe 0x1401070e0, CARTAGRA.exe 0x140160590, LUNARiA.exe
// 0x1401019b0, AIR.exe 0x140105ca0. The order counts: asked for its place when it is mirrored, and for the height of its
// canvas, the picture goes over to the one of the player's language, and its size with it. So the place is asked for twice.
bool Image::usable() const {
    if (width == 0.0f || height == 0.0f) return false;
    const Canvas& canvas = *services().canvas;
    const auto& clip = params.clip;
    int x0 = 0, y0 = 0, x1 = canvas.width(), y1 = canvas.height();
    if (clip[2] != 0 && clip[3] != 0) {
        x0 = clip[0], y0 = clip[1];
        if (canvas.origin().task) {
            x0 = static_cast<int>(canvas.origin().x + static_cast<float>(x0));
            y0 = static_cast<int>(canvas.origin().y + static_cast<float>(y0));
        }
        x1 = clip[2] + x0, y1 = clip[3] + y0;
    }
    if (!(drawX() < static_cast<float>(x1)) || !(drawY() < static_cast<float>(y1))) return false;
    if (!(static_cast<float>(x0) <= drawX() + width) || !(static_cast<float>(y0) <= drawY() + height)) return false;
    return sourceY < static_cast<float>(ofRender_ ? ofRender_->height() : canvasHeight());
}

EffectPicture Image::view() {
    prepare();
    if (ofRender_) params.texture = ofRender_->texture();
    return viewAsLeft();
}

// Without preparing: its place is cut to whole pixels or not (params.linear) as the last drawing left it. The exes ask for the places
// of a picture that will be merged like this.
EffectPicture Image::viewAsLeft() {
    EffectPicture v;
    v.params = params;
    v.x = drawX(), v.y = drawY();
    v.width = width, v.height = height;
    v.sourceX = sourceX, v.sourceY = sourceY, v.sourceWidth = sourceWidth, v.sourceHeight = sourceHeight;
    // Without going over to the picture of the player's language, which the two do by the way: the exes do not ask here.
    const auto variants = std::exchange(languages, int8_t{0});
    v.canvasWidth = ofRender_ ? ofRender_->width() : canvasWidth();
    v.canvasHeight = ofRender_ ? ofRender_->height() : canvasHeight();
    languages = variants;
    v.loaded = shown;
    v.steps = steps;
    v.firstX = place[0].x.value(), v.firstY = place[0].y.value();
    for (size_t i = 0; i < 4; ++i) v.movesX = v.movesX + place[i].x.value(), v.movesY = v.movesY + place[i].y.value();
    v.stillX = left(), v.stillY = top();
    v.scaling = scale.frames != 0.0f || scale.breath != 0.0f || scale.quake != 0.0f;
    v.scaleX = scaleX, v.scaleY = scaleY;
    v.shakesOff = shakesOff != 0;
    v.shakeX = {shake[0].x, shake[1].x}, v.shakeY = {shake[0].y, shake[1].y};
    v.inLayer = layers && layerIndex > 0;  // layer 0 does not count (exe)
    if (v.inLayer) v.layerShakeX = layer()->shakeX();
    return v;
}

void Image::drawRect() {
    if (stateNow() < 5 || !usable() || !shown) return;
    prepare();
    if (ofRender_) params.texture = ofRender_->texture();
    const float y = drawY(), x = drawX();
    services().canvas->drawRect(params, x, y, width, height, sourceX, sourceY, sourceWidth, sourceHeight);
}

void Image::drawPlain(int withAlpha) {
    if (stateNow() < 5 || !usable() || !shown) return;
    prepare(withAlpha);
    if (ofRender_) params.texture = ofRender_->texture();
    const float y = drawY(), x = drawX();
    services().canvas->drawRect(params, x, y, width, height, sourceX, sourceY, sourceWidth, sourceHeight);
}

// Kanon.exe 0x140113e10, CARTAGRA.exe 0x14016e740. DISP is not looked at (exe).
void Image::drawRect(const std::array<uint32_t, 4>& corners) {
    if (stateNow() < 5 || !usable()) return;
    prepare();
    if (maskMerge.render) {
        EffectPicture m;
        if (maskView(m)) world_.effects->drawMasked(view(), corners, m, static_cast<MaskKind>(maskKind), maskMerge);
        return;
    }
    const float y = drawY(), x = drawX();
    if (!merged) {
        services().canvas->drawRect(params, x, y, width, height, sourceX, sourceY, sourceWidth, sourceHeight, corners);
        return;
    }
    DrawParams p = merged->params;
    p.texture = merged->texture();
    p.depthMode = -1;
    p.clipKind = params.clipKind, p.clip = params.clip, p.clipTriangles = params.clipTriangles;
    const float rx = std::max(0.0f, static_cast<float>(mergedX)), ry = std::max(0.0f, static_cast<float>(mergedY));
    services().canvas->drawRect(p, x, y, width, height, (x - rx) + merged->sourceX, (y - ry) + merged->sourceY, width, height, corners);
}

void Image::drawCorners(int withAlpha, const std::array<float, 12>& points, bool is3D) {
    if (!shown || stateNow() < 5) return;
    Shape plain;
    take(plain);
    if (std::memcmp(points.data(), plain.p.data(), sizeof(points)) == 0) return drawPlain(withAlpha);
    prepare(withAlpha);
    if (ofRender_) params.texture = ofRender_->texture();
    params.linear = true;
    services().canvas->drawCorners(params, points, sourceX, sourceY, sourceWidth, sourceHeight, is3D);
}

void Image::drawStrip(int withAlpha, float x, float y, float u, float v, int w, int h) {
    if (stateNow() < 5) return;
    EffectPicture at;  // 0x1401072d0: usable() for a strip of this size at the place of the four movements alone
    at.params.clip = params.clip;
    for (size_t i = 0; i < 4; ++i) at.x = at.x + place[i].x.value(), at.y = at.y + place[i].y.value();
    at.width = static_cast<float>(w), at.height = static_cast<float>(h);
    at.canvasHeight = 1;
    if (!onScreen(*services().canvas, at) || !(sourceY < static_cast<float>(ofRender_ ? ofRender_->height() : canvasHeight()))) return;
    prepare(withAlpha);
    if (ofRender_) params.texture = ofRender_->texture();
    services().canvas->drawRect(params, x, y, at.width, at.height, u, v, at.width, at.height);
}

// ---- With everything that changes its shape -------------------------------------------------------------------------

// The quake of a group of pictures: the owner's scale, about the point that is as far from the owner as this picture is.
void Image::followQuake() {
    if (!quakeOwner || !quakeOwner->leadsQuake) return;
    const Image& o = *quakeOwner;
    if (!leadsQuake) {
        quakeX = -place[0].x.value() - o.cameraX;
        quakeY = -place[0].y.value() - o.cameraY;
        leadsQuake = true;  // of a follower: the distance is known (the exe uses one flag for both)
    }
    scale2 = o.scale2;
    scale2.from.centreX = scale2.from.centreX + quakeX;
    scale2.from.centreY = scale2.from.centreY + quakeY;
    scale2.step(services().motion, services().motionRules);
    cameraX = o.cameraX + quakeX, cameraY = o.cameraY + quakeY;
    place[0] = o.place[0];
    place[3] = o.place[3];
}

// RASTER: row for row, each moved sideways along a wave.
void Image::drawRows(int withAlpha) {
    if (!usable()) return;
    Canvas& canvas = *services().canvas;
    const double now = services().motion.time;
    prepare();
    if (ofRender_) params.texture = ofRender_->texture();
    canvas.beginBatch(params, params.texture, static_cast<int>(height) * 2);
    const float quarter = static_cast<float>(raster.period) * 0.25f;
    const double t = std::fmod(now - raster.start, static_cast<double>(raster.period)) * static_cast<double>(kShapePi);
    const uint32_t alpha0 = (color[0] >> 24) * static_cast<uint32_t>(withAlpha) / 0xff;
    const uint32_t c = opaqueness(color[0], alpha0);
    // The wave grows in the first quarter of the first period.
    float amplitude = raster.amplitude.value();
    const double passed = now - raster.start;
    if (passed < static_cast<double>(raster.period / 4))
        amplitude = static_cast<float>((static_cast<double>(amplitude) * passed) / static_cast<double>(quarter));
    float row = 0.0f;
    for (int i = 0; row < height; row = static_cast<float>(++i)) {
        const double wave = t / static_cast<double>(quarter) + static_cast<double>((row * kShapePi) / static_cast<float>(raster.waveLength));
        const float off = sine(static_cast<float>(wave)) * amplitude;
        const float y = drawY() + row, x = drawX() + off;
        canvas.batchRect(params, c, c, c, c, x, y, width, 1.0f, sourceX, row + sourceY, width, 1.0f);
    }
    canvas.endBatch(params);
}

// 3D only where the caller says so.
void Image::drawShape(int withAlpha, const Shape& shape, bool mayBe3D) {
    if (shape.moved) drawCorners(withAlpha, shape.p, mayBe3D && shape.is3D);
    else drawPlain(withAlpha);
}

// The picture comes (alpha.state Rising) or goes. The kinds beside 0 are the wipes of picture_effects.hpp, with the picture's own
// alpha as if it stood still. (Beside 0 only the title's start sets one: 11 in Kanon.exe, 0x14031f200, 10 in AIR.exe,
// 0x14031f880. CARTAGRA.exe and LUNARiA.exe set nothing but 0; CARTAGRA.exe has a kind 14 more, a rule picture.)
void Image::drawAppearing(int withAlpha, Shape& shape) {
    const bool comes = alpha.state == Fader<int>::Rising;
    const float length = alpha.edgeLength, passed = alpha.edgeElapsed;
    const float time = comes ? passed : length - passed;
    const int frames = static_cast<int>(length);
    PictureEffects* fx = world_.effects;
    // (The wipes ask for the place before each strip and prepare the picture with it. So where the last drawing had it on fractions
    // and this one has not, the exe's first strip lies a part of a pixel beside the others, in this one frame. Not done here.)
    // Without an alpha at all nothing is drawn (exe).
    if (alpha.state != Fader<int>::Off) switch (fx || appearing == 7 ? appearing : 0) {
    case 3: comes ? fx->softFromLeft(view(), time, frames) : fx->softFromRight(view(), time, frames); break;
    case 4: comes ? fx->softFromRight(view(), time, frames) : fx->softFromLeft(view(), time, frames); break;
    case 5: fx->softAppear(view(), time, frames); break;
    case 6: fx->softFromBottom(view(), time, frames); break;
    case 7: {  // squeezed towards its middle, at full alpha
        const float top = drawY();
        take(shape);
        const float middle = height * 0.5f + top;
        const float part = comes ? passed : length - static_cast<float>(static_cast<int>(passed));
        for (size_t i = 1; i < 12; i += 3) shape.p[i] = ((shape.p[i] - middle) * part) / length + middle;
        drawCorners(0xff, shape.p, false);
        break;
    }
    case 8: fx->randomRows(view(), time, frames); break;
    case 10: fx->columnsFromLeft(view(), time, frames, false); break;
    case 11: fx->rowsFromTop(view(), time, frames, false); break;
    case 12: fx->columnsFromRight(view(), time, frames, false); break;
    case 13: fx->rowsFromBottom(view(), time, frames, false); break;
    default: drawShape(withAlpha, shape, !comes); break;
    }
    if (!comes && leaving) drawnAt = 0.0, leaving = false;
}

// Kanon.exe 0x14011c7e0, CARTAGRA.exe 0x1401776a0, LUNARiA.exe 0x140117ab0, AIR.exe 0x14011bac0.
int Image::drawTurned(int base) {
    if (world_.rules.early) return drawTurnedEarly(base);
    if (stateNow() == -1 || !visible || neverDrawn || !shown) return 0;
    int a = alphaNow(base);
    if (merging || (extra != 0 && a != 0)) a = 0xff;
    if (onlyLanguage >= 0 && onlyLanguage != static_cast<int>(services().language)) return a;
    followQuake();
    drawnAt = services().motion.now;

    Shape shape;
    turnShape(shape);
    cornersMoved = shape.moved;

    if (raster.on && raster.period != 0) {
        drawRows(a);
    } else if (alpha.edgeLength == 0.0f || alpha.edgeElapsed != 0.0f) {
        // (The exe's table of drawers for single picture ids, 0x1405b3c30, is empty in all games: nothing writes it.)
        if (alpha.state == Fader<int>::Rising || alpha.state == Fader<int>::Falling || alpha.state == Fader<int>::Off) drawAppearing(a, shape);
        else drawShape(a, shape, true);
    } else if (alpha.state == Fader<int>::Falling) {
        // The first frame of a fall.
        drawShape(a, shape, false);
        a = alpha2.value();
    }
    // (Here the exe draws the picture's own text lines, 0x140124700. Nothing ever gives a picture one.)
    return a;
}

// Kanon.exe 0x14011a4e0, CARTAGRA.exe 0x1401751b0, LUNARiA.exe 0x140115780, AIR.exe 0x140119780.
int Image::drawUnmasked(int base) {
    if (stateNow() == -1 || !visible) return 0;
    if (const Layer* in = layer(); !world_.rules.early && in && ((in->hiddenWithCg && world_.lookingAtCg) || !in->visible)) return 0;
    Canvas& canvas = *services().canvas;
    update(0xff);
    fullWidth = fullHeight = 0.0f;
    chooseLanguage();
    if (!world_.rules.early && (scale2.now.x != 1.0f || scale2.now.y != 1.0f))  // black behind a quake that shrinks the picture
        canvas.fillRectAtTask(0.0f, 0.0f, static_cast<float>(services().width), static_cast<float>(services().height), 0xff000000, kModeNormal);
    const int a = drawTurned(base);
    if (extra != 0 && texture) {
        const TextureRef* const own = texture;
        const float w = width, h = height, sw = sourceWidth, sh = sourceHeight;
        const int mode = params.mode;
        // One of the parts, as large as it is, at the picture's place.
        const auto part = [&](const TextureRef* shownPart) {
            fullWidth = width, fullHeight = height;
            texture = shownPart;
            ownWidth = shownPart->place().shownWidth, ownHeight = shownPart->place().shownHeight;
            width = sourceWidth = static_cast<float>(ownWidth);
            height = sourceHeight = static_cast<float>(ownHeight);
            drawTurned(base);
        };
        if (extra2 == 0) {
            canvas.clipShape(0, 0, 0, 0, 0);
            params.mode = params.mono != 0 ? kModeSepiaKeepAlpha : kModeKeepAlpha;
            part(own + (languages != 0 ? static_cast<int>(services().language) : 0) + 1);
            params.mode = mode;
        } else {
            part(own + 1);
            part(own + 2);
        }
        texture = own;
        ownWidth = own->place().shownWidth, ownHeight = own->place().shownHeight;
        width = w, height = h;
        sourceWidth = static_cast<float>(static_cast<int>(sw)), sourceHeight = static_cast<float>(static_cast<int>(sh));  // without a fraction (exe)
    }
    return a;
}

// ---- Masks and merged pictures --------------------------------------------------------------------------------------

// The mask: a picture, one of an array of them, or what a task of the script draws in its place (LUNARiA.exe, AIR.exe,
// CARTAGRA.exe).
const RenderPicture* Image::maskTask() const {
    if (maskIndex < 0) return nullptr;
    if (maskIsTask && world_.maskTask) return world_.maskTask(maskIndex);
    return maskRender;
}

// The picture; nullptr without a mask, and when a task draws it.
Image* Image::maskPicture() const {
    if (maskIndex < 0 || !mask || maskTask()) return nullptr;
    return static_cast<MaskKind>(maskKind) == MaskKind::Item && maskItems ? maskItems[maskIndex] : mask;
}

bool Image::maskView(EffectPicture& out, bool prepared) {
    if (const RenderPicture* task = maskTask()) {
        // On whole pixels until it is prepared: a render's begin leaves the smoothing off, and preparing puts it on (+0xf63 is 1,
        // Kanon.exe 0x14010fac0).
        out = prepared ? task->view() : task->viewAsIs();
    } else if (Image* picture = maskPicture()) {
        out = prepared ? picture->view() : picture->viewAsLeft();
    } else {
        return false;
    }
    return true;
}

// Draws the picture into a render, whole and opaque, and at the place it has to its mask.
void Image::mergeUnderMask(const EffectPicture& m) {
    EffectPicture me = viewAsLeft();
    const auto draw = [this, &me](const PictureEffects::MergeDraw& how) {
        const std::array<uint32_t, 4> colors = color;
        const DrawParams kept = params;
        const std::array<Place, 5> places = place;
        const int8_t ownShakes = shakesOff;
        for (uint32_t& c : color) c |= 0xff000000;
        params.mode = kModeCopy;
        params.clipKind = 0, params.clip = {}, params.clipTriangles.clear();
        merging = true;
        // Both stand still meanwhile where the exe does this; the mask's place is asked for afterwards.
        Image* const picture = maskPicture();
        const int8_t itsShakes = picture ? picture->shakesOff : int8_t{0};
        float left = how.left, top = how.top;
        if (world_.effects->rules().mergedShakes != EffectRules::MergedShakes::Stay) {
            // (CARTAGRA.exe lets both shake under a small mask, even if they are not to.)
            shakesOff = how.shakesOff ? 1 : 0;
            if (picture) picture->shakesOff = shakesOff, left = picture->drawX(), top = picture->drawY();
        }
        if (how.moved) {
            place[0].x.put(place[0].x.held - left);
            place[0].y.put(place[0].y.held - top);
        }
        const std::array<float, 2> at{drawX(), drawY()};
        drawUnmasked(0xff);
        place = places;
        shakesOff = ownShakes;
        if (picture) picture->shakesOff = itsShakes;
        params.clipKind = kept.clipKind, params.clip = kept.clip, params.clipTriangles = kept.clipTriangles;
        params.mode = kept.mode;
        merging = false;
        color = colors;
        me.x = drawX(), me.y = drawY();  // asked for again: the drawing has prepared it
        return at;
    };
    // The exes merge under every kind but Fixed. Kind None gets here with a mask that a task of the script draws; mergeForMask()
    // refuses it and makes no difference between the others.
    const MaskKind kind = static_cast<MaskKind>(maskKind);
    MergeOf of;
    of.picture = this->picture;
    if (const RenderPicture* task = maskTask()) {
        of.mask = -1;  // a render's begin takes its number away (Kanon.exe 0x140287f10)
        if (maskIsTask && world_.maskTask) of.maskStamp = task->stamp();
    } else if (const Image* picture = maskPicture()) {
        of.mask = picture->picture;
    }
    of.maskIsTask = maskIsTask;
    of.steady = static_cast<uint16_t>(frames.count) < 2 && !(texture && texture->moving());
    of.tone = hasToneTable ? 0x100u + toneTableLife : curve;
    of.language = static_cast<int>(services().language);
    of.versions = languages != 0;
    world_.effects->mergeForMask(maskMerge, me, m, kind == MaskKind::None ? MaskKind::Below : kind, draw, of);
}

// A half transparent picture with a part: both are drawn into a render, which is then drawn with the alpha.
// Kanon.exe 0x1401214e0, CARTAGRA.exe 0x14017cac0, LUNARiA.exe 0x14011cc80, AIR.exe 0x140120c60.
void Image::mergeWithParts() {
    if (extra == 0 || extra2 != 0 || merged) return;
    mergedScaled = false;
    update(0xff);
    const PictureEffects::PartsPlace part = world_.effects->partsPlace(viewAsLeft(), scale.now.x, scale.now.y);
    const std::array<uint32_t, 4> colors = color;
    const DrawParams kept = params;
    const int8_t ownScale = scaleOff;
    merged = world_.effects->mergeParts(
        part,
        [&](const PictureEffects::PartsPlace& at) {
            for (uint32_t& c : color) c |= 0xff000000;
            params.mode = kModeCopy;
            params.clipKind = 0, params.clip = {}, params.clipTriangles.clear();
            merging = true;
            update(0xff);
            if (at.scaleLater) scaleOff = 1;
            else if (!world_.effects->rules().partsMustFit && !world_.rules.early) scaleOff = 0;  // CARTAGRA.exe and LITBUS_WIN32.exe leave it
            mergedScaled = at.scaleLater;
            drawUnmasked(0xff);
            scaleOff = ownScale;
            params.clipKind = kept.clipKind, params.clip = kept.clip, params.clipTriangles = kept.clipTriangles;
            params.mode = kept.mode;
            merging = false;
        },
        [this] { return cornersMoved; });
    color = colors;
    if (!merged) return;
    merged->params.mode = kept.mode;
    // Of a picture whose corners were moved the render keeps no place: it is as large as the screen.
    mergedX = cornersMoved ? 0 : static_cast<int>(drawX()), mergedY = cornersMoved ? 0 : static_cast<int>(drawY());
    mergedWidth = part.width, mergedHeight = part.height;
    mergedAlpha = static_cast<uint8_t>(static_cast<uint32_t>(alphaNow(0xff)) * (color[0] >> 24) / 0xff);
}

// Kanon.exe 0x14011fd80, CARTAGRA.exe 0x14017ace0, LUNARiA.exe 0x14011b210, AIR.exe 0x14011f050.
// The drawers for single picture ids are left out, of which there are none (drawTurned()).
void Image::prepareDraw() {
    if (stateNow() == -1 || !visible) {
        // LITBUS_WIN32.exe 0x45cbc0 marks (+0x57a) one that is not seen, too, and only its draw takes the mark away: one that is shown
        // and has not been asked to draw while it was hidden moves on with its first draw, not before (0x458a30).
        if (world_.rules.early) updated = true;
        return;
    }
    // Movies: one that is hidden is told so, one that is shown goes on (below). The parts stand behind the picture and its versions.
    const auto movie = [this](int number) {
        TextureRef* t = texture ? const_cast<TextureRef*>(texture + number) : nullptr;  // of its own or of another picture (ImageRef)
        return t && t->moving() ? t : nullptr;
    };
    const int firstPart = languages != 0 ? languages : 1;
    if (TextureRef* t = movie(0)) t->setInUse(shown);
    if (TextureRef* t = extra != 0 || extra2 != 0 ? movie(firstPart) : nullptr) t->setInUse(shown);
    if (!shown) return;
    update(0xff);
    updated = true;
    const int a = static_cast<int>(static_cast<uint32_t>(alphaNow(0xff)) * (color[0] >> 24) / 0xff);
    if (stateNow() == -1 || !visible || !shown) return;  // the update can hide or drop it
    if (TextureRef* t = movie(0); t && !services().textures->update(*t)) return drop();  // it has ended
    if (TextureRef* t = extra != 0 ? movie(firstPart) : nullptr) services().textures->update(*t);
    if (TextureRef* t = extra2 != 0 ? movie(firstPart + 1) : nullptr) services().textures->update(*t);
    if (own) return own->prepare();  // neither mask nor parts: LITBUS_WIN32.exe 0x45cbc0
    PictureEffects* fx = world_.effects;
    if (!fx) return;
    EffectPicture m;
    if (static_cast<MaskKind>(maskKind) != MaskKind::Fixed && maskView(m, false)) {
        // The mask moves on first; the picture's own update has been done.
        if (Image* picture = maskPicture()) picture->update(0xff);
        update(0xff);
        maskView(m, false);
        mergeUnderMask(m);
        return;
    }
    if (extra != 0 && extra2 == 0 && a != 0xff && a != 0) return mergeWithParts();
    const Layer* in = layer();
    if (world_.rules.early || !in || !raster.on || raster.period == 0 || in->spinFrames == 0) return;
    // Rows cannot be turned: they are drawn upright into a render, which is then turned with the layer.
    RenderPicture* render = fx->nextRender(false);
    if (!render) return;  // Kanon.exe writes behind its last render here
    render->begin();
    drawRows(a);
    render->end();
    render->params.mode = params.mode;
    merged = render;
    mergedX = mergedY = mergedWidth = mergedHeight = 0;
    mergedAlpha = static_cast<uint8_t>(a);
}

// The render the picture was merged into, with what is the picture's own: its clip, sepia and amounts; its layer turns it (its place
// was drawn with the layer's already) and gives it its alpha once more (exe).
void Image::showMerged(int base) {
    if (world_.rules.early) return showMergedEarly();
    Image shownRender(services());
    Image& r = shownRender;
    r.ofRender_ = merged;
    r.state = 5;
    r.show();
    r.place[0].put(merged->x, merged->y);
    r.width = merged->shownWidth, r.height = merged->shownHeight;
    r.sourceX = merged->sourceX, r.sourceY = merged->sourceY, r.sourceWidth = merged->sourceWidth, r.sourceHeight = merged->sourceHeight;
    r.params.mode = merged->params.mode;
    r.params.depthMode = -1;
    r.params.linear = false;  // begin() put it off; the render's place is cut to whole pixels where only the screen's shift moves it

    // The clip rectangle is widened to the part that was drawn.
    r.params.clipKind = params.clipKind;
    r.params.clip = params.clip;
    r.params.clipTriangles = params.clipTriangles;
    const float place = std::min(0.0f, static_cast<float>(mergedX));
    float w = width + place;
    if (w == sourceWidth + place && w < static_cast<float>(mergedWidth)) r.params.clip[2] = static_cast<int16_t>(static_cast<int>(w));
    if (height == sourceHeight && height < static_cast<float>(mergedHeight)) r.params.clip[3] = static_cast<int16_t>(static_cast<int>(height));

    r.layers = layers, r.layerIndex = layerIndex;
    r.noLayer = true;
    r.sepia = sepia;
    r.saturation = saturation2;  // over `saturation`, which is written to the same place first: a slip of the exe
    r.contrast = contrast;
    r.setColor(static_cast<int>(mergedAlpha) * base / 0xff, 0xff, 0xff, 0xff);
    if (mergedScaled) {
        Zoom::Values now = scale.now;
        if (world_.rules.mergedScaleSeesAnchor) {
            const TextureRef* t = texture;
            now.centreX = (now.centreX + centreFromLeft(w)) - static_cast<float>(t ? t->place().left : 0);
            now.centreY = (now.centreY + centreFromTop(height)) - static_cast<float>(t ? t->place().top : 0);
        }
        r.scale.from = r.scale.to = r.scale.now = now;
        r.scale.used = true;
    }
    r.draw(0xff);
}

// Kanon.exe 0x140119f30, CARTAGRA.exe 0x140174a30, LUNARiA.exe 0x1401151d0, AIR.exe 0x140119150.
int Image::draw(int base) {
    updated = false;
    if (stateNow() == -1 || !visible || !shown) return drawUnmasked(base);
    if (maskMerge.render || maskKind != 0) {
        if (usable()) {
            const EffectPicture me = view();
            services().canvas->applyClip(params);
            const uint32_t all = static_cast<uint32_t>(world_.wholeAlpha ? 0xff : base);
            std::array<uint32_t, 4> c = params.color;
            const uint32_t own = static_cast<uint32_t>(alphaNow(0xff));
            for (uint32_t& x : c) x = opaqueness(x, static_cast<uint8_t>(((x >> 24) * own / 0xff) * all / 0xff));
            EffectPicture m;
            if (maskView(m) && world_.effects) world_.effects->drawMasked(me, c, m, static_cast<MaskKind>(maskKind), maskMerge);
        }
        return alphaNow(0xff);
    }
    if (merged) {
        showMerged(base);
        return alphaNow(0xff);
    }
    return drawUnmasked(base);
}

}  // namespace nyan::luca
