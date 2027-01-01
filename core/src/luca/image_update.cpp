// A frame of a picture: everything that moves takes its step, and where the picture is then, how large, and with which
// alpha it is drawn. The middle part of class Image (image.hpp): Kanon.exe 0x1401107f0 to 0x140113c30, 0x140119b80,
// 0x140119c80, 0x14011a930.
//
// Compile with -ffp-contract=off, as image_motion.cpp.

#include <algorithm>
#include <cmath>
#include <limits>

#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {
namespace {

// cvttss2si: toward 0, and of NaN and what doesn't fit the smallest int, on every processor.
int wholeInt(float v) { return v >= -2147483648.0f && v < 2147483648.0f ? static_cast<int>(v) : std::numeric_limits<int>::min(); }
float whole(float v) { return static_cast<float>(wholeInt(v)); }

// The two axes: what the exe has twice, once for x and once for y.
enum Axis { kX = 0, kY = 1 };

// A fader as whoever reads it finds it.
template <typename T>
Fader<T>& look(const Image& image, const Fader<T>& fader) {
    Fader<T>& f = const_cast<Fader<T>&>(fader);
    f.look(image.services().motion, image.services().motionRules);
    return f;
}
float at(const Image& image, const Place& place, Axis axis) { return look(image, axis == kX ? place.x : place.y).value(); }
float at(const Arc& arc, Axis axis) { return axis == kX ? arc.x : arc.y; }
float at(const SplinePath& path, Axis axis) { return axis == kX ? path.x : path.y; }
float at(const ShakeList& list, Axis axis) { return axis == kX ? list.x : list.y; }
float shakeAt(const ImageLayer& object, Axis axis) { return axis == kX ? object.shakeX() : object.shakeY(); }
float layerAt(const Layer& layer, Axis axis, bool withShakes) { return axis == kX ? layer.x(withShakes) : layer.y(withShakes); }

int texturePart(const Image& image, Axis axis) {
    if (!image.texture) return 0;
    const PicturePlace& place = image.texture->place();
    return axis == kX ? place.left : place.top;
}

// Kanon.exe 0x140110990 (x), 0x140110a40 (y).
int inset(const Image& image, Axis axis) {
    const int part = texturePart(image, axis);
    if ((image.flip & (axis == kX ? 1 : 2)) == 0) return part;
    const float full = axis == kX ? image.fullWidth : image.fullHeight;
    if (full == 0.0f) {
        if (part == 0) return 0;
        // CARTAGRA.exe 0x14016ab50, 0x14016ac30: a mirrored movie.
        if (image.world().rules.mirroredMovieBySize && image.texture->moving()) return -part;
        if (image.world().rules.early) return -part;  // LITBUS_WIN32.exe 0x451dd0, 0x452180: every one
        // Before the size is read: this may change to the picture of the language.
        const int canvas = axis == kX ? image.canvasWidth() : image.canvasHeight();
        const float size = axis == kX ? image.width : image.height;
        return static_cast<int>((static_cast<float>(canvas) - size) - static_cast<float>(part));
    }
    const float size = axis == kX ? image.width : image.height;
    if (part != 0 || full - size > 0.0f) return static_cast<int>(full - size) - part;
    return part;
}

// What the arcs and the path add.
void addArcs(const Image& image, Axis axis, float& sum) {
    for (const Arc& arc : image.arc) {
        if (arc.frames != 0) sum += at(arc, axis);
    }
    if (image.path.state == SplinePath::Again) sum += at(image.path, axis);
}

// How another picture moves this one: the one it hangs on, or the one it goes with. In Kanon.exe 0x140110af0, 0x140111320,
// 0x140111c60 and 0x1401123f0 alike.
float linkAt(const Image& image, Axis axis) {
    if (const Image* parent = image.parent) {
        float sum = axis == kX ? parent->left() : parent->top();
        // LITBUS_WIN32.exe 0x451dd0, 0x452640 keep the parent's part in.
        if (!image.world().rules.early) sum -= static_cast<float>(texturePart(*parent, axis));
        // Both lie in the same layer: it moves them only once.
        const Layer* layer = parent->layer();
        if (layer && parent->layerIndex == image.layerIndex && parent->layers == image.layers) sum -= layerAt(*layer, axis, true);
        return sum;
    }
    const Image* linked = image.linked;
    if (!linked) return 0.0f;
    float sum;
    if (image.linkedSlot < 0) {
        sum = 0.0f;
        for (size_t i = 0; i < 4; ++i) sum += at(*linked, linked->place[i], axis);
    } else {
        sum = at(*linked, linked->place[static_cast<size_t>(image.linkedSlot)], axis);
    }
    if (!image.linkedShakes) return sum;
    if (!linked->shakesOff) {
        sum += axis == kX ? linked->shake[0].x : linked->shake[0].y;
        sum += axis == kX ? linked->shake[1].x : linked->shake[1].y;
    }
    addArcs(*linked, axis, sum);
    return sum;
}

// The sum of all that places a picture. `start`: the first summand; `screen`: the shift of the whole picture on the screen.
struct Parts {
    float link = 0.0f, layer = 0.0f, shake = 0.0f;
};
Parts partsOf(const Image& image, Axis axis) {
    Parts parts;
    parts.shake = image.shakesOff ? 0.0f : shakeAt(image, axis);
    parts.link = linkAt(image, axis);
    return parts;
}

float placesFrom(const Image& image, Axis axis, float sum) {
    sum -= axis == kX ? image.cameraX : image.cameraY;
    sum += at(image.shakeList, axis);
    sum += at(image, image.nudge, axis);
    const size_t language = static_cast<size_t>(image.services().language);
    if (language < image.languagePlace.size()) sum += image.languagePlace[language][axis];
    for (const Place& place : image.place) sum += at(image, place, axis);
    return sum;
}

// A picture that is not to shake is drawn without what its layer's position has of it. Where a layer's position can come
// without its shakes there is nothing to take off, but two of the exes do it all the same.
float withoutLayerShakes(const Image& image, Axis axis, float sum) {
    const Layer* layer = image.layer();
    const ImageRules& rules = image.world().rules;
    if (image.shakesOff && layer && (!rules.layerShakesLast || rules.unshakenShakesBack)) sum -= shakeAt(*layer, axis);
    return sum;
}

float placeAt(const Image& image, Axis axis, bool withInset) {
    const int part = withInset ? inset(image, axis) : 0;
    Parts parts = partsOf(image, axis);
    const Layer* layer = image.layer();
    if (layer) parts.layer = layerAt(*layer, axis, true);
    const int offset = axis == kX ? image.offsetX : image.offsetY;
    float sum = placesFrom(image, axis, ((static_cast<float>(offset + part) + parts.link) + parts.layer) + parts.shake);
    // Here every exe asks for the layer's position with its shakes and takes them off again.
    if (image.shakesOff && layer) sum -= shakeAt(*layer, axis);
    addArcs(image, axis, sum);
    return sum;
}

float centreAt(const Image& image, Axis axis) {
    const float centre = axis == kX ? image.centreX[image.centreIndex()] : image.centreY[image.centreIndex()];
    if ((image.flip & (axis == kX ? 1 : 2)) == 0) return centre;
    const float full = axis == kX ? image.fullWidth : image.fullHeight;
    if (full != 0.0f) return full - centre;
    // CARTAGRA.exe takes a movie as large as it is drawn.
    if (image.world().rules.mirroredMovieBySize && image.texture && image.texture->moving()) return (axis == kX ? image.width : image.height) - centre;
    if (image.world().rules.early) return (axis == kX ? image.width : image.height) - centre;
    return static_cast<float>(axis == kX ? image.canvasWidth() : image.canvasHeight()) - centre;
}

float drawAt(const Image& image, Axis axis) {
    const int part = inset(image, axis);
    Parts parts = partsOf(image, axis);
    const Layer* layer = image.noLayer ? nullptr : image.layer();
    if (layer) parts.layer = layerAt(*layer, axis, image.shakesOff == 0);
    const float centre = centreAt(image, axis);
    const int offset = axis == kX ? image.offsetX : image.offsetY;
    const ImageWorld& world = image.world();
    float sum = (static_cast<float>(part) - centre) + static_cast<float>(offset);
    sum += axis == kX ? world.shiftX : world.shiftY;
    sum = placesFrom(image, axis, ((sum + parts.link) + parts.layer) + parts.shake);
    const TaskList* tasks = image.services().tasks;
    if (const FiberTask* task = tasks ? tasks->current() : nullptr) sum += axis == kX ? task->x() : task->y();
    sum = withoutLayerShakes(image, axis, sum);
    addArcs(image, axis, sum);
    return image.params.linear ? sum : whole(sum);
}

float leftOrTop(const Image& image, Axis axis) {
    float centre = axis == kX ? image.centreX[image.centreIndex()] : image.centreY[image.centreIndex()];
    if (image.world().rules.mirroredEdgeByCanvas) {
        centre = centreAt(image, axis);
    } else if ((image.flip & (axis == kX ? 1 : 2)) != 0) {
        const float full = axis == kX ? image.fullWidth : image.fullHeight, size = axis == kX ? image.width : image.height;
        centre = (full == 0.0f ? size : full) - centre;
    }
    const float place = placeAt(image, axis, true) - centre;
    return image.params.linear ? place : whole(place);
}

// `placed`: for where it is put, which LITBUS_WIN32.exe asks elsewhere (0x451d50, 0x451d90).
int canvasSize(const Image& image, Axis axis, bool placed) {
    if (image.stateNow() < 5) return 0;
    if (const Canvas* canvas = image.services().canvas) {
        // The exe looks for the number behind the last picture of a row, not for the one that is shown.
        const Canvas::Solid* solid = canvas->solid(image.picture + image.frames.count);
        if (solid && (axis == kX ? solid->width : solid->height) != 0) return static_cast<int>(axis == kX ? image.width : image.height);
    }
    if (image.texture) {
        if (!image.world().rules.early) const_cast<Image&>(image).chooseLanguage();
        // LITBUS_WIN32.exe 0x451cb0, 0x451d10: its cTexture +0x40, +0x42 have the picture's own size (0x4f8860 takes the header's
        // first two numbers). It is the Japanese picture's until the picture is
        // drawn, for only that chooses the language (0x45a590). What places it takes the canvas (+0x58,
        // +0x5a) before them, if there is one.
        const PicturePlace& place = image.texture->place();
        const int canvas = axis == kX ? place.canvasWidth : place.canvasHeight;
        if (image.world().rules.early && !image.texture->moving() && (!placed || canvas == 0)) return axis == kX ? image.texture->width() : image.texture->height();
        return canvas;
    }
    return 0;  // the exe goes on to the size of the picture's own text lines, which nothing ever gives one
}

}  // namespace

// ---- where it is ----------------------------------------------------------------------------------------------------

int Image::canvasWidth() const { return canvasSize(*this, kX, false); }
int Image::canvasHeight() const { return canvasSize(*this, kY, false); }
int Image::placedWidth() const { return canvasSize(*this, kX, true); }
int Image::placedHeight() const { return canvasSize(*this, kY, true); }
float Image::insetX() const { return static_cast<float>(inset(*this, kX)); }
float Image::insetY() const { return static_cast<float>(inset(*this, kY)); }
float Image::drawX() const { return drawAt(*this, kX); }
float Image::drawY() const { return drawAt(*this, kY); }
float Image::placeX(bool withInset) const { return placeAt(*this, kX, withInset); }
float Image::placeY(bool withInset) const { return placeAt(*this, kY, withInset); }
float Image::left() const { return leftOrTop(*this, kX); }
float Image::top() const { return leftOrTop(*this, kY); }

// ---- what it is drawn with ------------------------------------------------------------------------------------------

void Image::prepare() {
    const Layer* in = layer();
    params.texture = texture ? texture->texture() : nullptr;
    params.pictureId = picture;
    params.flip = flip;
    params.color = color;
    params.linear = smooth > 0;
    params.mono = sepia;
    // A picture that moves, grows, shakes or waves keeps the fractions of its place.
    if (smooth < 0) {
        for (const Move& each : move) params.linear = params.linear || each.frames != 0 || each.kind != 0;
    }
    if (scaleX != 1.0f || scaleY != 1.0f) params.linear = true;
    if (hasPicture() && shaking()) params.linear = true;
    if (path.state != SplinePath::Off) params.linear = true;
    if (hasPicture() && (arc[0].frames != 0 || arc[0].forEver || arc[1].frames != 0 || arc[1].forEver)) params.linear = true;
    if (raster.on) params.linear = true;
    if (in) {
        if (in->scaleX != 1.0f || in->scaleY != 1.0f || in->shaking()) params.linear = true;
        if (in->sepia != 0) params.mono = static_cast<uint8_t>(in->sepia);
    }
    if (params.texture && params.texture->format == kFormatIndexed) params.linear = false;
    if (depthStep != 0) {
        params.depthMode = 2;
        if (services().canvas) services().canvas->moveBaseZ(-static_cast<float>(depthStep));
    }
    // Products of amounts where 0x80 is 1, cut like a division by 128.
    int amount = (saturation2 * saturation) >> 7;
    if (in) amount = in->saturation * amount / 128;
    params.saturation = static_cast<uint8_t>(amount > 0xff ? 0xff : amount);
    params.contrast = contrast;
    if (in) params.contrast = static_cast<uint8_t>(in->contrast * contrast / 128);
    if (merging) {
        // Into a render as it is: what makes it brown or stronger comes when the render is drawn.
        params.mono = 0;
        params.contrast = contrast;
    }
}

void Image::prepare(int withAlpha) {
    prepare();
    if (withAlpha >= 0xff) return;
    for (uint32_t& corner : params.color) {
        const uint32_t alpha = ((corner >> 24) * static_cast<uint32_t>(withAlpha)) / 0xff;
        corner = (corner & 0xffffff) | (alpha << 24);
    }
}

int Image::alphaNow(int base) const {
    if (!hasPicture() || !visible) return 0;
    if (wave.state == 0 && world_.wholeAlpha) return 0xff;
    const int ofLayer = static_cast<uint32_t>(layerAlpha) > 0xff ? 0xff : layerAlpha;
    int now = (wave.state == 0 ? look(*this, alpha).value() : wave.alpha) * ofLayer * base / 0xfe01;
    if (list.next) now = now * list.alpha / 0xff;
    return look(*this, alpha2).value() * now / 0xff;
}

bool Image::fadesOut() const {
    return hasPicture() && look(*this, alpha).keep == 0 && alpha.state == Fader<int>::Falling && visible;
}

bool Image::moving() const {
    if (!hasPicture() || !visible) return false;
    if (alpha.edgeLength != 0.0f && alpha.secondDelay == 0.0f && alpha.keep == 0) return true;
    for (const Move& each : move) {
        if (moveMode(services().motionRules, each.kind).waited && each.running()) return true;
    }
    if (custom.move && custom.waited) return true;
    for (const Arc& each : arc) {
        if (each.frames != 0 && !each.forEver && !each.keep) return true;
    }
    // LITBUS_WIN32.exe 0x462710 waits for a picture's timed shakes, never for its quakes.
    const auto timed = [](const Shake& each) { return each.state == Shake::Timed; };
    if (world_.rules.early ? timed(shake[0]) || timed(shake[1]) : shakesWaited()) return true;
    if ((scale.frames != 0.0f && scale.keep == 0) || scale.quake != 0.0f) return true;
    if (path.state == SplinePath::Once || shake[0].dying || shake[1].dying) return true;
    // A movie that plays once, or one that lies behind the picture as its second part.
    if (!texture) return false;
    const bool second = extras && texture + 1 < extras + textures.size() && texture[1].playsOnce();
    return (texture->playsOnce() || second) && !services().motion.skipping && shown;
}

// ---- one frame ------------------------------------------------------------------------------------------------------

void Image::takeShownSize(const PicturePlace& place) {
    ownWidth = place.shownWidth;
    ownHeight = place.shownHeight;
    sourceWidth = width = static_cast<float>(place.shownWidth);
    sourceHeight = height = static_cast<float>(place.shownHeight);
}

void Image::takeAnchor(int x, int y) {
    // Where each language has its own, all of them get this one (CARTAGRA.exe 0x140175600).
    const size_t used = world_.rules.anchorPerLanguage ? centreX.size() : 1;
    for (size_t i = 0; i < used; ++i) {
        centreX[i] = static_cast<float>(x);
        centreY[i] = static_cast<float>(y);
    }
}

// The alpha that was asked for with a delay of its own. In Kanon.exe 0x14011a930, CARTAGRA.exe 0x140175600.
void Image::startWaitingAlpha() {
    const MotionFrame& frame = services().motion;
    if (asked.alphaWaiting < 0 || asked.alphaDelay == 0.0f) return;
    asked.alphaDelay = static_cast<float>(static_cast<double>(asked.alphaDelay) - frame.step);
    if (asked.alphaDelay > 0.0f) return;
    if (asked.alphaWays == 0) {
        alpha.glide(asked.alphaWaiting, asked.alphaFrames);
    } else {
        alpha.swing(asked.alphaWaiting, asked.alphaFrames, asked.alphaWays);
    }
    if (!asked.alphaKeep && frame.skipping) look(*this, alpha).finish();
    alpha.keep = asked.alphaKeep;
    dropAfterFade = asked.dropAfterFade;
    asked.alphaWaiting = -1;
    asked.alphaFrames = 0;
    asked.alphaWays = 0;
    asked.alphaKeep = false;
    asked.alphaDelay = 0.0f;
}

// A row of pictures and two pages in turn. In Kanon.exe 0x14011a930, CARTAGRA.exe 0x140175600.
//
// The exe asks a function for each picture id what skipping does to its row ([0x140521aa8]); its answer is always 0, nothing.
void Image::stepPictures(bool still) {
    const MotionFrame& frame = services().motion;
    TextureStore* const store = services().textures;
    TextureRef* const refs = const_cast<TextureRef*>(extras);
    // The exe would go round for ever with a time below 0.
    const bool early = world_.rules.early;
    if (frames.count != 0 && !still && !world_.framesStandStill && frames.frames > 0 && (early || look(*this, alpha).value() != 0)) {
        frames.elapsed = static_cast<float>(static_cast<double>(frames.elapsed) + frame.step);
        const float each = static_cast<float>(frames.frames);
        if (each <= frames.elapsed && texture) {
            do {
                frames.elapsed -= each;
                if (++frames.now == frames.count) frames.now = frames.loop != 0 ? 0 : static_cast<int16_t>(frames.count - 1);
            } while (each <= frames.elapsed);
            const bool quiet = frame.restoring || frame.rushing;
            if (hasPicture() && refs && store && (!quiet || (frames.loop != 0 && !early)) && store->show(refs[0], frames.now)) {
                const PicturePlace& place = refs[0].place();
                if (ownWidth != place.shownWidth || ownHeight != place.shownHeight) takeShownSize(place);
                takeAnchor(place.anchorX, place.anchorY);
                for (int8_t i = 1; i < languages; ++i) store->show(refs[i], frames.now);
            }
        }
    }
    if (pages.count != 0 && !still) {
        pages.elapsed = static_cast<float>(static_cast<double>(pages.elapsed) + frame.step);
        if (static_cast<float>(static_cast<int>(pages.frames)) <= pages.elapsed) {
            pages.elapsed = 0.0f;
            if (texture) {
                if (++pages.now == pages.count) pages.now = 0;
                texture = &extras[pages.now * 2];
                const PicturePlace& place = texture->place();
                if (place.hasAnchor) {
                    takeShownSize(place);
                    takeAnchor(place.anchorX, place.anchorY);
                }
            }
        }
    }
}

// The cells of a sheet. False: the picture is gone or hidden, the frame ends here.
// In Kanon.exe 0x14011a930, CARTAGRA.exe 0x140175600.
bool Image::stepCells(bool still) {
    if (cells.width == 0 && cells.height == 0) return true;
    const int all = canvasWidth(), each = cells.width != 0 ? cells.width : all;
    // The exe divides by the canvas of a picture that has none.
    const int perRow = each != 0 ? all / each : 0;
    int row = cells.now, column = 0;
    if (perRow > 1) {
        row = cells.now / perRow;
        column = cells.now % perRow;
    }
    if (cells.now >= 0) {
        setSource(static_cast<float>(column * cells.width), static_cast<float>(row * cells.height), static_cast<float>(cells.width),
                  static_cast<float>(cells.height));
    }
    if (still) return true;  // LITBUS_WIN32.exe 0x458d23
    const double now = services().motion.now;
    if (cells.changed != 0.0 && std::fabs(now - cells.changed) < static_cast<double>(cells.ms) && cells.ms != 0) return true;
    const auto stayAtLast = [this] {
        cells.now = static_cast<int8_t>(cells.last);
        if (cells.loop == 0) cells.first = cells.last = 0;
    };
    if (cells.first < cells.last) {
        ++cells.now;
        if (cells.last < cells.now) {
            if (cells.loop == 1) {
                cells.now = static_cast<int8_t>(cells.first);
            } else if (cells.atEnd == 1) {
                drop();
                return false;
            } else if (cells.atEnd == 2) {
                cells.first = cells.last = cells.width = cells.height = 0;
                if (visible) leavesAtEnd ? drop() : hide();
                return false;
            } else {
                stayAtLast();
            }
        }
    } else if (cells.first > cells.last) {
        --cells.now;
        if (cells.now < cells.last) {
            if (cells.loop == 1) {
                cells.now = static_cast<int8_t>(cells.first);
            } else {
                stayAtLast();
            }
        }
    }
    cells.changed = std::trunc(now);  // whole milliseconds
    return true;
}

// The list of parts. False as above, and also with a key that shows no part (exe).
// In Kanon.exe 0x14011a930, CARTAGRA.exe 0x140175600.
bool Image::stepList() {
    const MotionFrame& frame = services().motion;
    const bool hurries = followsSkipping &&
                         (frame.skipping || frame.heldByRestoring() || (world_.rules.early ? frame.swiped : world_.skipsOneText && world_.skipsOneText()));
    if (!(0.0 <= frame.now - list.until) && !hurries) return true;
    const ListKey& key = *list.next;
    const ListPart* const part = key.part >= 0 && list.parts ? &list.parts[list.firstPart + key.part] : nullptr;
    list.until = frame.now + static_cast<double>(key.ms);
    list.alpha = key.alpha;
    if (part) {
        setSource(part->x, part->y, part->width, part->height);
        if (list.sized) setSize(part->shownWidth, part->shownHeight);
        takeAnchor(part->anchorX, part->anchorY);
    }
    // With sizes, a key without a part does not move the picture either.
    if (part || (!list.sized && !world_.rules.early)) {
        offsetX = key.x;
        offsetY = key.y;
    }
    if (key.last == 0) {
        list.next = &key + 1;
    } else if (list.again) {
        list.next = list.again;
    } else {
        list.next = nullptr;
        list.parts = nullptr;
        if (list.hideAtEnd != 0) {
            visible = false;
            if (leavesAtEnd) drop();
            list.hideAtEnd = 0;
            return false;
        }
        // The exe has forgotten the table by now, and asks for it.
        if (!list.sized && !world_.rules.early) return true;
    }
    return part != nullptr || (!list.sized && !list.parts && !world_.rules.early);
}

// What moves while the picture waits for nothing. False: the frame ends here.
// In Kanon.exe 0x14011a930, CARTAGRA.exe 0x140175600.
bool Image::stepMotions(double dt) {
    const MotionFrame& frame = services().motion;
    const MotionRules& rules = services().motionRules;
    const auto countDown = [dt](float& left) { left = std::max(0.0f, static_cast<float>(static_cast<double>(left) - dt)); };
    const bool held = world_.rules.heldScenesHoldPictures && frame.sceneHeld;
    if (wait != 0.0f) {
        if (!held) countDown(wait);
        return true;
    }
    if (delay != 0.0f) {
        if (wave.state == 1) wave.alpha = wave.from;
        if (!held) countDown(delay);
        return true;
    }
    for (int slot = 0; slot < 4; ++slot) {
        const size_t i = static_cast<size_t>(slot);
        if (move[i].step(frame, rules, dt, followsSkipping, Move::Hold::None, smooth == 0, place[i])) finishMove(slot);
    }
    if (!(list.next ? stepList() : stepCells())) return false;
    if (!held) {
        stepPictureArcs(arc, frame, dt, move[0], place[0]);
        wave.step(frame, rules, dt);
        for (Shake& each : shake) each.step(frame, rules);
    }
    if (path.step(frame)) {
        if (path.state != SplinePath::Again) place[0].put(path.x, path.y);
        if (path.state < 0) path.reset();
    }
    scale.step(frame, rules);
    return true;
}

int Image::update(int /*base*/) {
    if (world_.rules.early) return updateEarly();
    const MotionFrame& frame = services().motion;
    const MotionRules& rules = services().motionRules;
    merged = nullptr;
    maskMerge.render = nullptr;
    if (updated) {
        updated = false;
        return alphaNow(0xff);
    }
    if (!hasPicture() || !visible) return 0;
    startWaitingAlpha();
    if (updatedAt == frame.time) return alphaNow(0xff);
    // One that has just begun to rise shows its first step at once.
    if (alpha.state == Fader<int>::Rising && alpha.edgeElapsed == 0.0f) alpha.stepOwn(frame, rules, followsSkipping);
    updatedAt = frame.time;
    layerAlpha = 0xff;
    if (Layer* const in = layer()) layerAlpha = in->giveTo(*this) * layerAlpha / 0xff;
    double dt = drawnAt > 0.0 ? frame.step : frame.firstStep;
    if (speed > 1) dt *= speed;
    speed = 0;
    if (drawnAt == frame.now) dt = 0.0;

    if (hasCustom()) {
        const bool dropsAtEnd = custom.move && custom.flag7;
        stepCustom();
        if (!custom.move && dropsAtEnd) drop();
    }
    if (followsSkipping && !frame.skipKeyOff && !frame.taskForbids && frame.skipping) {
        if (alpha.keep == 0) look(*this, alpha).finish();
        if (alpha2.keep == 0) look(*this, alpha2).finish();
        wait = 0.0f;
        cells.changed = 0.0;
        for (Arc& each : arc) each.cut();
    }
    // In the exe a picture also stands still here while the running task has a flag set (`paused`, task +0xdb0): moves,
    // rows, cells and lists. No class of the four readable exes sets it (not checked in LOOPERS.exe, not checked in
    // SummerPocketsRB.exe).
    stepPictures();
    if (!(world_.allStandStill && world_.allStandStill()) && !stepMotions(dt)) return 0;

    if (scaleOff == 0) takeScaleNow();
    scale2.step(frame, rules);
    shakeList.step(frame);
    if (delay == 0.0f) {
        alpha.stepOwn(frame, rules, followsSkipping);
        alpha2.stepOwn(frame, rules, followsSkipping);
    }
    for (Place& each : place) {
        each.x.stepOwn(frame, rules, followsSkipping);
        each.y.stepOwn(frame, rules, followsSkipping);
    }
    if (alpha.state == Fader<int>::Off && alpha.delay == 0.0f) {  // it has faded out
        visible = false;
        move[0].frames = 0;
        move[0].elapsed = 0.0f;
        move[0].keys = {};
        if (leavesAtEnd) {
            drop();
        } else {
            hide();
            alpha.switchOff();
        }
    }
    for (Turn& each : turn) each.step(frame, rules);
    if (dropAfterFade && !look(*this, alpha).busy() && alpha.value() == 0) drop();
    if (const Layer* in = layer(); in && !negative && in->negative != layerNegative) setNegative(in->negative, true);
    return 1;
}

}  // namespace nyan::luca
