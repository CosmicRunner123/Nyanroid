// The scenario's picture made from the script's records, for LITBUS_WIN32.exe: when a game is loaded or gone back in, and when a scene
// was jumped over. 0x4bc830 of its class cScript, whole and in its order, with what it does by mistake.
//
// Everything begins anew here, a picture that is shown already as well; only a move that goes round, the endless arcs and the shakes
// of a picture last through it. Addresses are LITBUS_WIN32.exe's; private/docs/luca-trace/litbus-screen.md.

#include "nyan/luca/tasks/script.hpp"

#include <array>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {

constexpr int kGroups = 5, kPerGroup = 10, kLayers = 32;
constexpr int kAgain = 20;  // the kind of a move that goes round

int whole(float v) { return static_cast<int>(v); }

// A record's place on the screen: whole numbers cut towards 0, or parts of a pixel.
struct Places {
    int width, height;
    int x(float v) const { return width * whole(v) / 1280; }
    int y(float v) const { return height * whole(v) / 720; }
    float partX(float v) const { return v * static_cast<float>(width) / 1280.0f; }
    float partY(float v) const { return v * static_cast<float>(height) / 720.0f; }
};

// The first of the two motions of this kind; nullptr: none.
template <class Record>
auto motionOf(const Record& r, int kind) -> decltype(&r.motion[0]) {
    for (const auto& m : r.motion) {
        if (m.kind == kind) return &m;
    }
    return nullptr;
}

void showLayer(Layer& layer, const LayerRecord& r, const Places& at, Screen& screen, int index) {
    layer.reset();       // 0x464960
    layer.clearAsked();  // 0x464b90
    layer.place[0].x.put(static_cast<float>(at.x(r.x)));
    layer.place[0].y.put(static_cast<float>(at.y(r.y)));
    layer.baseX = static_cast<float>(at.x(r.baseX)), layer.baseY = static_cast<float>(at.y(r.baseY));
    auto& asked = layer.asked;
    asked.zoom.x = r.scaleX, asked.zoom.y = r.scaleY;
    asked.zoom.centreX = asked.zoom.fromCentreX = r.scaleCentreX;
    asked.zoom.centreY = asked.zoom.fromCentreY = r.scaleCentreY;
    if (r.width != 0) layer.width = static_cast<float>(at.x(r.width));
    if (r.height != 0) layer.height = static_cast<float>(at.y(r.height));
    screen.rotate(-1, index, 0, r.turn[0], r.turn[1], r.turn[2]);
    screen.rotateForEver(-1, index, r.spinFrames);
    if (r.picture != 0) {
        layer.askFill(r.picture);
        asked.x = at.x(r.x), asked.y = at.y(r.y);
    }
    asked.alphaNow = r.alpha;
    if (const LayerMotion* m = motionOf(r, 1)) {
        layer.setLoopMove(static_cast<int16_t>(m->frames), static_cast<float>(at.x(m->x)), static_cast<float>(at.y(m->y)), 0);
    }
    for (size_t i = 0; i < 4; ++i) asked.scissor[i] = r.scissor[i];
    if (r.width != 0 && r.height != 0) asked.width = at.x(r.width), asked.height = at.y(r.height);
    layer.wave.fader.finishWhole();  // 0x45fb20
    layer.wave.state = 0;
    if (const LayerMotion* m = motionOf(r, 5); m && m->frames != 0) {
        layer.wave.state = 1;
        layer.wave.frames = static_cast<int16_t>(m->frames);
        layer.wave.from = m->a, layer.wave.to = m->b;
        layer.wave.pause = static_cast<int16_t>(m->x);
    }
    asked.visible = r.shown ? 1 : 0;
    layer.apply();  // 0x464eb0
}

// The first round over the pictures: everything but what the last DRAW of this has to be over for.
void showPicture(Engine& engine, Screen& screen, const PictureRecord& r, int group, int index, const Places& at) {
    Image& image = screen.picture(group, index);
    // What outlives the picture's end: the exe keeps the bytes and puts them back.
    const auto arcs = image.arc;
    const auto shakes = image.shake;
    const Move going = image.move[0];
    image.init();  // 0x451bf0
    image.asked.init = false;
    image.clearAsked();
    if (going.kind == kAgain) {
        Move& m = image.move[0];
        const int8_t againDelay = m.againDelay;
        m = going;
        m.againDelay = againDelay;
    }
    image.shake = shakes;
    image.arc = arcs;
    if (r.picture == 0) {
        screen.initPicture(group, index);  // 0x4b6d80
        return;
    }
    auto& asked = image.asked;
    asked.picture = r.picture;
    asked.layer = r.layer;
    asked.flip = static_cast<int8_t>(r.flip);
    asked.x[0] = at.x(r.x[0]), asked.y[0] = at.y(r.y[0]);
    asked.x[2] = at.x(r.x[1]), asked.y[2] = at.y(r.y[1]);  // MOVE2's
    asked.alphaNow = r.alpha;
    asked.zoom.x = r.scaleX, asked.zoom.y = r.scaleY;
    asked.turn[2] = r.turn;
    asked.tint = r.tint;
    asked.tintAsked = true;
    asked.mode = static_cast<int8_t>(r.blend);
    asked.delay = r.delay;
    for (size_t i = 0; i < 2; ++i) {
        const PictureMotion& m = r.motion[i];
        if (m.kind == 4) {
            screen.shakeForEver(group, index, static_cast<int16_t>(m.frames), whole(m.a), at.partX(m.x), at.partY(m.y), whole(m.b), 0.0f, 0,
                                static_cast<int>(i));
        } else {
            image.shake[i].reset();  // 0x46ad20
        }
    }
    // The wave's length stays in the script's pixels here, where RASTER takes it by the screen's width (exe slip).
    image.raster.on = false;
    image.raster.amplitude.put(0.0f);
    image.raster.period = image.raster.waveLength = 0;
    if (const PictureMotion* m = motionOf(r, 8)) {
        image.raster.on = whole(m->x) != 0;
        image.raster.period = static_cast<int16_t>(whole(m->b));
        image.raster.waveLength = static_cast<int16_t>(m->frames);
        image.raster.amplitude.put(m->a);
    }
    image.raster.start = engine.motion.time;
    image.wave.state = 0;
    if (const PictureMotion* m = motionOf(r, 5); m && m->frames != 0) {
        image.wave.state = 1;
        image.wave.frames = static_cast<int16_t>(m->frames);
        image.wave.from = static_cast<int16_t>(whole(m->a)), image.wave.to = static_cast<int16_t>(whole(m->b));
        image.wave.pause = static_cast<int16_t>(whole(m->x));
    }
    if (const PictureMotion* m = motionOf(r, 9)) image.setPath(static_cast<int16_t>(m->frames), -1);  // 0x45f050
    else image.path.reset();                                                                         // 0x46e170
    if (const PictureMotion* m = motionOf(r, 14); m && whole(m->a) != 0) {
        image.askPages(whole(m->a), static_cast<int16_t>(m->frames));  // 0x4f7980
    } else {
        image.askPages(0, 0.0f);
    }
}

// The second one, when the pictures have been asked for: what moves, and on whom a picture hangs.
void showPictureMotions(Screen& screen, const PictureRecord& r, int group, int index, const Places& at) {
    if (r.picture == 0) return;
    Image& image = screen.picture(group, index);
    image.asked.alphaNow = r.alpha;
    image.askZoom(0, r.scaleX, r.scaleY, 0, 0, 0, 0, 0, kUnset);
    screen.rotate(group, index, 0, 0, 0, r.turn);
    if (const PictureMotion* m = motionOf(r, 1)) {
        image.moveAgain(static_cast<int16_t>(m->frames), static_cast<float>(at.x(m->x)), static_cast<float>(at.y(m->y)), whole(m->a));
    } else if (image.move[0].kind == kAgain) {
        image.moveAgain(0, 0.0f, 0.0f, 0);
    }
    for (size_t i = 0; i < 2; ++i) {
        const PictureMotion& m = r.motion[i];
        const bool goesRound = m.kind == 2;
        image.askEndlessArc(goesRound ? static_cast<int16_t>(m.frames) : 0, whole(m.a), whole(m.b), static_cast<float>(at.x(m.x)),
                            static_cast<float>(at.y(m.y)), static_cast<int>(i), 0);  // 0x45ee60
    }
    if (r.parent != 0) image.parent = &screen.picture(r.parent, index);
}

void showMotionsOf(Engine& engine, Layer& layer, const LayerRecord& r, const Places& at, Screen& screen, int index) {
    const LayerMotion &first = r.motion[0], &second = r.motion[1];
    // An arc of the first motion runs at once, that of the second waits for a DRAW; without a second one the first is gone again
    // (exe slip).
    const auto take = [&](Arc& arc, const LayerMotion& m) {
        const int8_t keep = arc.keep;
        arc = {};
        arc.keep = keep;
        arc.forEver = static_cast<uint8_t>(m.frames) != 0;
        arc.frames = static_cast<int16_t>(m.frames);
        arc.from = m.a, arc.to = m.b;
        arc.radiusX = static_cast<float>(at.x(m.x)), arc.radiusY = static_cast<float>(at.y(m.y));
    };
    const auto end = [](Arc& arc) { arc.forEver = false, arc.frames = 0; };
    if (first.kind == 2 && first.frames != 0) take(layer.arc[0], first);
    else end(layer.arc[0]);
    if (second.kind == 2 && second.frames != 0) {
        take(layer.asked.arc[0], second);
    } else if (second.kind == 2) {
        end(layer.asked.arc[0]);
    } else {
        end(layer.arc[0]);
    }

    if (first.kind == 4) {
        auto& endless = layer.asked.endless[0];
        endless.kind = 7;
        endless.frames = static_cast<int16_t>(first.frames);
        endless.count = first.a;
        endless.x = at.partX(first.x), endless.y = at.partY(first.y);
        endless.pause = first.b;
    } else if (first.kind == 12 && first.b == 0) {
        // A tenth of what SG_QUAKE makes of the same number (exe slip).
        layer.shake[0].setQuake(engine.motionRules, whole(first.x), static_cast<int16_t>(first.frames), first.y / 100.0f, first.a, 0,
                                0, 0.0f);
        layer.shake[1].reset();
    } else {
        layer.shake[0].reset();
    }

    const LayerMotion* swing = first.kind == 10 ? &first : second.kind == 10 ? &second : first.kind == 11 ? &first : nullptr;
    if (swing) {
        screen.swingForEver(index, static_cast<int16_t>(swing->frames), whole(swing->x), swing->a, swing->kind == 11);
    } else {
        Zoom& z = layer.scale;
        z.swingX = z.swingY = z.x0 = z.y0 = z.x1 = z.y1 = z.time = 0.0f;
        z.withSine = false;
    }

    // Kind 6 swings twice as fast here as PEND had it (exe slip).
    if (first.kind == 6) {
        if (const int degrees = whole(first.x); degrees != 0) layer.turn[2].pend(static_cast<int16_t>(first.frames) / 2, 0, static_cast<float>(degrees), false);
    } else if (first.kind == 7) {
        screen.pend(-1, index, static_cast<int16_t>(first.frames), whole(first.y), 0, 0, whole(first.x), 1);
    }
    layer.asked.shakeListAgain = first.kind == 13 ? static_cast<int16_t>(first.frames) : -1;
}

}  // namespace

// False: a file is missing; it is asked for, and nothing has changed.
bool Script::showEarlyRecords() {
    Screen& screen = engine_.screen();
    const ScreenRecords& records = mainContext.records;
    const Places at{engine_.images->width(), engine_.images->height()};

    screen.evScroll().reset();  // 0x4ce510
    bool there = true;
    const auto need = [&](int picture) {
        if (screen.fileThere(picture)) return;
        screen.askForPicture(picture);
        there = false;
    };
    const auto each = [&](auto&& one) {
        for (int group = 0; group < kGroups; ++group) {
            for (int index = 0; index < kPerGroup; ++index) one(records.picture(group, index), group, index);
        }
    };
    each([&](const PictureRecord& r, int, int) {
        if (r.picture != 0) need(r.picture);
        if (r.motion[0].kind == 14) need(whole(r.motion[0].a));
    });
    if (!there) return false;

    for (int i = 0; i < kLayers; ++i) showLayer(screen.layer(i), records.layers[static_cast<size_t>(i)], at, screen, i);
    // (The exe lets go of the pictures that aren't the records' here, before the round that does it with all of them.)
    each([&](const PictureRecord& r, int group, int index) { showPicture(engine_, screen, r, group, index, at); });
    commands().draw(mainContext, 0, 0, -1, -1, -1, -1, false);  // 0x5170b0
    each([&](const PictureRecord& r, int group, int index) { showPictureMotions(screen, r, group, index, at); });
    for (int i = 0; i < kLayers; ++i) showMotionsOf(engine_, screen.layer(i), records.layers[static_cast<size_t>(i)], at, screen, i);
    return true;
}

}  // namespace nyan::luca
