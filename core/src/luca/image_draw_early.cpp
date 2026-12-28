// How a picture is turned, scaled and drawn with ImageRules::early: LITBUS_WIN32.exe 0x45a960, with what it does by mistake. What the
// later engines have in image_draw.cpp, in another order and with fewer kinds. Addresses are LITBUS_WIN32.exe's.
//
// Compile with -ffp-contract=off, as image_motion.cpp.

#include <cmath>
#include <cstdint>
#include <utility>

#include "image_shape.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

// Two amounts about a point, or one of them: the kinds 0 to 2 and, about a point of the screen, 3 to 5.
template <class Shape>
void scaleAs(Shape& shape, int mode, float x, float y, float sx, float sy) {
    if (mode < 0 || mode > 5) return;
    for (size_t i = 0; i < 12; i += 3) {
        if (mode % 3 != 2) shape.p[i] = (shape.p[i] - x) * sx + x;
        if (mode % 3 != 1) shape.p[i + 1] = (shape.p[i + 1] - y) * sy + y;
    }
}
bool aboutScreen(int mode) { return mode >= 3 && mode <= 5; }

float spunBy(double now, double start, int frames) {
    return (static_cast<float>(static_cast<int>(now - start)) / static_cast<float>(frames)) * 360.0f;
}

}  // namespace

void Image::turnShapeEarly(Shape& shape) {
    const double now = services().motion.time;
    const auto inset = [](int stored, bool mirrored, float full, float size) {
        if (!mirrored) return stored;
        if (full == 0.0f) return -stored;
        return stored != 0 || 0.0f < full - size ? static_cast<int>(full - size) - stored : 0;
    };
    const float hx = static_cast<float>(inset(texture ? texture->place().left : 0, flip & 1, fullWidth, width));
    const float hy = static_cast<float>(inset(texture ? texture->place().top : 0, flip & 2, fullHeight, height));
    // The picture's own centre, mirrored or not.
    const float cx = centreX[centreIndex()], cy = centreY[centreIndex()];

    for (size_t axis = 0; axis < 3; ++axis) {
        const Turn& r = turn[axis];
        if (r.nowAngle == 0.0f) continue;
        take(shape);
        const float x = (drawX() + r.nowCentreX + cx) - hx, y = (drawY() + r.nowCentreY + cy) - hy;
        if (axis == 2) shape.turn(x, y, radians(r.nowAngle));
        else shape.tilt(axis, x, y, 0.0f, radians(r.nowAngle), false), shape.is3D = true;
        shape.moved = true;
    }
    if (flip & 4) {
        take(shape);
        shape.turn(drawX() + width * 0.5f, drawY() + height * 0.5f, 1.5707964f);
        shape.moved = true;
    }
    if (spinFrames != 0) {
        take(shape);
        shape.turn((left() + cx) - hx, (top() + cy) - hy, radians(spunBy(now, spinStart, spinFrames)));
        shape.moved = true;
    }
    if (scaleOff == 0 && (scaleX != 1.0f || scaleY != 1.0f)) {
        take(shape);
        float x = scaleCentreX, y = scaleCentreY;
        if (!aboutScreen(scaleMode)) x = (drawX() + scaleCentreX + cx) - hx, y = (drawY() + scaleCentreY + cy) - hy;
        scaleAs(shape, scaleMode, x, y, scaleX, scaleY);
        shape.moved = true;
    }
    if (const Layer* in = layer()) {
        // (One more turn of the layer comes first in the exe, +0x14c about +0x150, +0x154: nothing but its reset writes it.)
        if (scaleOff == 0 && (in->scaleX != 1.0f || in->scaleY != 1.0f)) {
            if (!shape.moved) {  // here from the place without the screen's shift
                const float x0 = left(), y0 = top(), x1 = width + x0, y1 = height + y0;
                shape.p = {x0, y0, 0.0f, x1, y0, 0.0f, x0, y1, 0.0f, x1, y1, 0.0f};
            }
            float x = in->scaleCentreX, y = in->scaleCentreY;
            if (!aboutScreen(in->scaleMode)) x = in->baseX + in->x() + in->scaleCentreX, y = in->baseY + in->y() + in->scaleCentreY;
            scaleAs(shape, in->scaleMode, x, y, in->scaleX, in->scaleY);
            shape.moved = true;
        }
        const float x = in->baseX + in->x(), y = in->baseY + in->y();
        if (in->spinFrames != 0) {
            take(shape);
            shape.turn(x, y, radians(spunBy(now, in->spinStart, in->spinFrames)));
            shape.moved = true;
        }
        for (size_t axis = 0; axis < 3; ++axis) {
            const float angle = in->turn[axis].nowAngle;
            if (std::fmod(angle, 360.0f) == 0.0f) continue;
            take(shape);
            if (axis == 2) shape.turn(x, y, radians(angle));
            else shape.tilt(axis, x, y, in->baseZ + 0.0f, radians(angle), false), shape.is3D = true;
            shape.moved = true;
        }
    }
    if (scale2.now.x != 1.0f || scale2.now.y != 1.0f) {
        take(shape);
        float x = scale2.now.centreX, y = scale2.now.centreY;
        if (!aboutScreen(scale2.centreMode)) x = (drawX() + scale2.now.centreX + cx) - hx, y = (drawY() + scale2.now.centreY + cy) - hy;
        scaleAs(shape, scaleMode, x, y, scale2.now.x, scale2.now.y);  // by the FIRST scale's kind (exe)
        shape.moved = true;
    }
    if (shape.moved) {
        // The screen's shift is in the place already (exe).
        for (size_t i = 0; i < 12; i += 3) shape.p[i] = shape.p[i] + world_.shiftX, shape.p[i + 1] = shape.p[i + 1] + world_.shiftY;
    }
}

// RASTER. The place is added twice, once with the screen's shift and once without: right only for a picture at 0, 0, as those that
// fill the screen are (exe).
void Image::drawRowsEarly(int withAlpha) {
    if (!usable()) return;
    Canvas& canvas = *services().canvas;
    prepare();
    if (ofRender_) params.texture = ofRender_->texture();
    canvas.beginBatch(params, params.texture, static_cast<int>(height) * 2);
    const int passed = static_cast<int>(services().motion.time - raster.start), period = raster.period;
    const float quarter = static_cast<float>(period) * 0.25f;
    const float t = static_cast<float>(passed % period) * kShapePi;
    float amplitude = raster.amplitude.value();
    if (passed < period / 4) amplitude = (static_cast<float>(passed) * amplitude) / quarter;
    const uint32_t c = (color[0] & 0xffffff) | ((color[0] >> 24) * static_cast<uint32_t>(withAlpha) / 0xff) << 24;
    float row = 0.0f;
    for (int i = 0; row < height; row = static_cast<float>(++i)) {
        const float off = sine(t / quarter + (row * kShapePi) / static_cast<float>(raster.waveLength)) * amplitude;
        const float y = drawY() + (top() + row), x = drawX() + (off + left());
        canvas.batchRect(params, c, c, c, c, x, y, width, 1.0f, sourceX, sourceY + row, width, 1.0f);
    }
    canvas.endBatch(params);
}

void Image::drawAppearingEarly(int withAlpha, Shape& shape) {
    const bool comes = alpha.state == Fader<int>::Rising;
    const int frames = static_cast<int>(alpha.edgeLength);
    const float passed = alpha.edgeElapsed;
    const float time = static_cast<float>(static_cast<int>(comes ? passed : static_cast<float>(frames) - passed));
    PictureEffects* fx = world_.effects;
    if (alpha.state != Fader<int>::Off) switch (fx || appearing == 6 ? appearing : 0) {
    case 3: comes ? fx->softFromLeft(view(), time, frames) : fx->softFromRight(view(), time, frames); break;
    case 4: comes ? fx->softFromRight(view(), time, frames) : fx->softFromLeft(view(), time, frames); break;
    case 5:
        if (comes) fx->softAppear(view(), time, frames);
        else drawShape(withAlpha, shape, true);
        break;
    case 6: {  // squeezed towards its middle, at full alpha
        const float y0 = drawY();
        take(shape);
        const float middle = height * 0.5f + y0, length = static_cast<float>(frames);
        const float part = comes ? passed : static_cast<float>(frames - static_cast<int>(passed));
        for (size_t i = 1; i < 12; i += 3) shape.p[i] = ((shape.p[i] - middle) * part) / length + middle;
        drawCorners(0xff, shape.p, false);
        break;
    }
    case 7: fx->randomRows(view(), time, frames); break;
    case 8: fx->columnsFromLeft(view(), time, frames, false); break;
    case 9: fx->rowsFromTop(view(), time, frames, false); break;
    case 10: fx->columnsFromRight(view(), time, frames, false); break;
    case 11: fx->rowsFromBottom(view(), time, frames, false); break;
    default: drawShape(withAlpha, shape, !comes); break;
    }
    if (!comes && leaving) drawnAt = 0.0, leaving = false;
}

int Image::drawTurnedEarly(int base) {
    if (stateNow() == -1 || !visible || neverDrawn) return 0;
    drawnAt = services().motion.now;
    Shape shape;
    turnShapeEarly(shape);
    cornersMoved = shape.moved;
    int a = alphaNow(base);
    if (extra != 0 && a != 0) a = 0xff;
    if (own) {
        // Without RASTER and without wipes, of which not even the first frame of its leaving is seen: those would draw the texture it
        // has not (exe). Only its place, its look and its alpha go over to the render, which is drawn as it is.
        if (raster.on && raster.period != 0) return a;
        if (alpha.edgeLength != 0.0f && alpha.edgeElapsed == 0.0f) return alpha.state == Fader<int>::Falling ? alpha2.value() : a;
        const int mode = std::exchange(params.mode, kModeOpaque);
        sourceX = sourceY = 0.0f;
        sourceWidth = static_cast<float>(own->render.width()), sourceHeight = static_cast<float>(own->render.height());
        drawShape(a, shape, true);
        params.mode = mode;
        return a;
    }
    if (raster.on && raster.period != 0) {
        drawRowsEarly(a);
    } else if (alpha.edgeLength != 0.0f && alpha.edgeElapsed == 0.0f) {
        if (alpha.state == Fader<int>::Falling) {
            drawShape(a, shape, false);
            a = alpha2.value();
        }
    } else if (alpha.state == Fader<int>::Holding) {
        drawShape(a, shape, true);
    } else {
        drawAppearingEarly(a, shape);
    }
    return a;
}

// 0x45a0a0, its middle: the render with the picture and its part, with the picture's alpha and clip. Its layer turns it no more.
void Image::showMergedEarly() {
    DrawParams p = merged->params;
    p.texture = merged->texture();
    p.depthMode = -1;
    p.linear = true;
    p.color.fill(static_cast<uint32_t>(mergedAlpha) << 24 | 0xffffff);
    p.clipKind = params.clipKind, p.clip = params.clip, p.clipTriangles = params.clipTriangles;
    // The render stands on the screen like a picture: with the shift that is in it already (exe).
    float x = merged->x + world_.shiftX, y = merged->y + world_.shiftY;
    const TaskList* tasks = services().tasks;
    if (const FiberTask* task = tasks ? tasks->current() : nullptr) x += task->x(), y += task->y();
    EffectPicture at;
    at.params.clip = p.clip;
    at.x = x, at.y = y, at.width = merged->shownWidth, at.height = merged->shownHeight, at.sourceY = merged->sourceY;
    at.canvasHeight = merged->height();
    if (!onScreen(*services().canvas, at)) return;
    services().canvas->drawRect(p, x, y, merged->shownWidth, merged->shownHeight, merged->sourceX, merged->sourceY,
                                merged->sourceWidth, merged->sourceHeight);
}

}  // namespace nyan::luca
