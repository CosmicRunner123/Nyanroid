// The scenario's picture, part two: what the commands ask of it, and the start of a DRAW or WIPE.
// Kanon.exe 0x1401f02c0 to 0x1401f5c10 (class cScreen, object 0x1412aa1a0). private/docs/luca-trace/tasks-screen-draw.md has the
// table.

#include "nyan/luca/tasks/screen.hpp"

#include <cmath>
#include <string>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// Kanon.exe 0x1400cd060 without waiting (its last argument is 0 in 0x1401f02c0, 0x1401f04e0 and 0x1401f16d0) and 0x1400cd5c0: a
// file that is there is taken and let go at once, which drops one that nobody else holds; one that isn't is asked for (0x1400d1220).
void takeAndLetGo(Engine& engine, int file) {
    FileLoader& loader = engine.tasks->host().files();
    if (!loader.loaded(FileKind::Images, file)) {
        loader.request(FileKind::Images, file);
        return;
    }
    loader.keep(FileKind::Images, file);
    loader.release(FileKind::Images, file);
}

// The same for a picture and then for the one it lies on (value 1).
void takeAndLetGoBoth(Engine& engine, int picture) {
    takeAndLetGo(engine, picture);
    const int under = static_cast<int>(engine.files->value(FileKind::Images, 1, picture));
    if (under != 0) takeAndLetGo(engine, under);
}

// The picture counts as seen in the gallery, or the one its file names instead (value 0), unless variable 30022 forbids it
// this once. The end of Kanon.exe 0x1401f02c0 and 0x1401f04e0.
void markSeen(Engine& engine, int picture) {
    Script& script = engine.script();
    if (script.variable(kVarPictureNotSeen) == 0) {
        const int as = static_cast<int>(engine.files->value(FileKind::Images, 0, picture));
        script.markCgSeen(as != 0 ? as : picture);
    }
    script.setVariable(kVarPictureNotSeen, 0);
}

// INIT of one picture: nothing is asked of it any more but to go back to its start. STOP's number stays.
void initOne(Image& image) {
    image.asked.toneAsked = false;
    const uint8_t stop = image.asked.stop;
    if (image.drawWaits()) image.clearAsked();
    image.asked.stop = stop;
    image.asked.init = true;
    image.asked.x[0] = image.asked.y[0] = kUnset;
}

void initLayer(Layer& layer, bool keepStop) {
    const uint8_t stop = layer.asked.stop;
    if (layer.anythingAsked()) layer.clearAsked();
    if (keepStop) layer.asked.stop = stop;
    layer.asked.init = true;
    layer.asked.x = layer.asked.y = kUnset;
}

}  // namespace

void Screen::letGoOfAsked(const Image& image) {
    if (image.asked.picture != 0) takeAndLetGoBoth(engine_, image.asked.picture);
}

void Screen::countAsSeen(int picture) { markSeen(engine_, picture); }

// ---- pictures -------------------------------------------------------------------------------------------------------------

// IMAGELOAD. Kanon.exe 0x1401f02c0, CARTAGRA.exe 0x140254dd0.
bool Screen::loadPicture(int group, int index, int number, int layerIndex, int flip, int x, int y, int order) {
    if (rules_.early) return loadPictureEarly(group, index, number, layerIndex, flip, x, y, false);
    if (group < 0) {
        layer(index).askFill(number);
        return true;
    }
    if (!fileThere(number)) askForPicture(number);
    Image& image = picture(group, index);
    image.finishShortMove();
    if (group == extrasGroup()) {
        image.asked.layer = static_cast<int8_t>(layerIndex);
        image.asked.picture = number;
        image.asked.x[0] = x;
        image.asked.y[0] = y;
    } else {
        if (image.asked.picture != 0) takeAndLetGoBoth(engine_, image.asked.picture);
        image.asked.layer = static_cast<int8_t>(layerIndex);
        image.asked.picture = number;
        if (x != kUnset) image.asked.x[0] = x;
        if (y != kUnset) image.asked.y[0] = y;
        image.asked.order = order;
        image.asked.flip = static_cast<int8_t>(flip);
        image.asked.update = false;
        if (image.asked.shown == 0) image.asked.shown = 0xff;
    }
    markSeen(engine_, number);
    return true;
}

// IMAGEUPDATE. Kanon.exe 0x1401f04e0, CARTAGRA.exe 0x140254ff0.
bool Screen::updatePicture(int group, int index, int number, int layerIndex, int flip, int x, int y, int order) {
    if (rules_.early) return loadPictureEarly(group, index, number, layerIndex, flip, x, y, true);
    if (group < 0) {
        layer(index).askFill(number);
        return true;
    }
    if (!fileThere(number)) askForPicture(number);
    Image& image = picture(group, index);
    if (group == extrasGroup()) {
        image.finishShortMove();
        image.asked.layer = static_cast<int8_t>(layerIndex);
        image.asked.picture = number;
        if (x != kUnset) image.asked.x[0] = x;
        if (y != kUnset) image.asked.y[0] = y;
    } else {
        if (x != kUnset || y != kUnset) image.finishShortMove();
        if (image.asked.picture != 0) takeAndLetGoBoth(engine_, image.asked.picture);
        image.asked.picture = number;
        if (layerIndex != kUnset) image.asked.layer = static_cast<int8_t>(layerIndex);
        if (x != kUnset) image.asked.x[0] = x;
        if (y != kUnset) image.asked.y[0] = y;
        image.asked.flip = static_cast<int8_t>(flip);
        image.asked.update = true;
        image.asked.shown = 1;
        if (order != kUnset) image.asked.order = order;
    }
    markSeen(engine_, number);
    return true;
}

// INIT. Kanon.exe 0x1401f0770, CARTAGRA.exe 0x140255280, LUNARiA.exe 0x1401edb30, AIR.exe 0x1401f6380. group kUnset: everything;
// index below 0: all layers (group below 0) or the whole group. Faces are only touched when they show a picture; all layers
// at once lose STOP's number, a single one keeps it (exe).
void Screen::initPicture(int group, int index) {
    if (rules_.early) return initPictureEarly(group, index);
    if (group == kUnset) {
        for (int i = 0; i < ImageList::kLayers; ++i) initLayer(layer(i), false);
        for (int g = 0; g <= facesGroup(); ++g) {
            for (int i = 0; i < perGroup(); ++i) {
                Image& image = picture(g, i);
                if (g != facesGroup() || image.hasPicture()) initOne(image);
            }
        }
        return;
    }
    if (index < 0) {
        if (group < 0) {
            for (int i = 0; i < ImageList::kLayers; ++i) initLayer(layer(i), false);
            return;
        }
        for (int i = 0; i < perGroup(); ++i) {
            Image& image = picture(group, i);
            if (group == facesGroup() && !image.hasPicture()) continue;
            initOne(image);
        }
        return;
    }
    if (group < 0) {
        initLayer(layer(index), true);
        return;
    }
    Image& image = picture(group, index);
    if (group == extrasGroup()) {
        if (image.drawWaits()) image.clearAsked();
        image.asked.init = true;
        image.asked.x[0] = image.asked.y[0] = kUnset;
        return;
    }
    if (group == facesGroup() && !image.hasPicture()) return;
    initOne(image);
}

// FADE. Kanon.exe 0x1401f0bc0, CARTAGRA.exe 0x1402556d0, LUNARiA.exe 0x1401edf90, AIR.exe 0x1401f67d0.
// The exe's order is frames, alpha. A fade while the script hurries is there at once, unless it is kept or goes there and back.
void Screen::fade(int group, int index, int alpha, int inFrames, int keep, int turns, int startDelay, int drop, int easing) {
    if (rules_.early) return fadeEarly(group, index, alpha, inFrames, keep, turns);
    const auto length = [&] {
        return engine_.script().maySkipScene() && keep == 0 && turns == 0 ? int16_t{0} : static_cast<int16_t>(inFrames);
    };
    if (group >= 0) {
        Image& image = picture(group, index);
        if (inFrames == 0) {
            image.asked.alphaNow = static_cast<int16_t>(alpha);
            return;
        }
        image.wave.state = 0;  // and its fader (+0x1388) comes to its end
        image.asked.alpha = static_cast<int16_t>(alpha);
        const int16_t f = length();
        image.asked.dropAfterFade = drop != 0;
        image.asked.alphaFrames = f;
        image.asked.alphaWays = static_cast<uint8_t>(turns);
        image.asked.alphaKeep = keep != 0;
        image.asked.alphaEasing = static_cast<uint8_t>(easing);
        image.asked.alphaDelay = static_cast<float>(startDelay);
        return;
    }
    Layer& l = layer(index);
    if (inFrames == 0) {
        l.asked.alphaNow = static_cast<int16_t>(alpha);
        return;
    }
    if (keep == 0 || turns != 0) {
        if (l.wave.state != 0) l.wave.fader.finish();
        l.wave.state = 0;
        l.asked.alpha = static_cast<int16_t>(alpha);
        l.asked.alphaFrames = length();
        l.asked.alphaWays = static_cast<int8_t>(turns);
        l.asked.alphaKeep = static_cast<int8_t>(keep);
        l.asked.alphaDelay = static_cast<int16_t>(startDelay);
        l.asked.alphaEasing = static_cast<int8_t>(easing);
        return;
    }
    // A kept fade of a layer starts at once, from what the script's record says the layer has.
    l.wave.state = 5;
    l.wave.fader.put(engine_.script().context().records.layers[static_cast<size_t>(index)].alpha);
    if (l.asked.alphaNow >= 0) {
        l.wave.fader.put(l.asked.alphaNow);
        l.asked.alphaNow = -1;
    }
    if (engine_.motionRules.newFadesDropKeep) l.wave.fader.forgetFall();  // CARTAGRA.exe, with each put()
    l.wave.fader.glide(alpha, inFrames, 0);
}

// SATURATION. Kanon.exe 0x1401f5a90: 128 = as it is, cut to 0..255.
void Screen::saturation(int group, int index, float level) {
    if (group < 0) {
        if (static_cast<unsigned>(index) >= static_cast<unsigned>(ImageList::kLayers)) return;
        const auto v = static_cast<int16_t>(static_cast<int>(level * 128.0f));
        layer(index).asked.saturation = v > 0xff ? int16_t{0xff} : v < 0 ? int16_t{0} : v;
        return;
    }
    if (group > facesGroup() || static_cast<unsigned>(index) >= 10u) return;
    const int v = static_cast<int>(level * 128.0f);
    picture(group, index).asked.saturation = v > 0xff ? 0xff : v < 0 ? 0 : v;
}

// CONTRAST. Kanon.exe 0x1401f5b30: a layer's is level * 127 + 128, cut to 0..255; a picture's own function 0x1401236a0.
void Screen::contrast(int group, int index, float level) {
    if (group < 0) {
        if (static_cast<unsigned>(index) >= static_cast<unsigned>(ImageList::kLayers)) return;
        const auto v = static_cast<int16_t>(static_cast<int>(level * 127.0f + 128.0f));
        layer(index).asked.contrast = v > 0xff ? int16_t{0xff} : v < 0 ? int16_t{0} : v;
        return;
    }
    if (group > facesGroup() || static_cast<unsigned>(index) >= 10u) return;
    picture(group, index).askContrast(level);
}

// ---- questions --------------------------------------------------------------------------------------------------------------

// Kanon.exe 0x1401f1030, CARTAGRA.exe 0x1402559f0.
bool Screen::anythingPending() {
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < perGroup(); ++index) {
            if (picture(group, index).drawWaits()) return true;
        }
    }
    for (int i = 0; i < ImageList::kLayers; ++i) {
        if (layer(i).anythingAsked()) return true;
    }
    return sepiaAsked;
}

// How much the next DRAW changes: 0 nothing, 1 what is there moves, 2 a picture comes, goes or starts anew. The beginning of
// Kanon.exe 0x1401f1100 and, with other loops, 0x1401f0ec0.
int Screen::askedChange(int least, bool byGroup) {
    int level = least;
    for (int i = 0; i < ImageList::kLayers; ++i) {
        const Layer& l = layer(i);
        if (!l.anythingAsked()) continue;
        if (byGroup) {
            if (level != 2) level = l.asked.init ? 2 : 1;
            if (l.asked.init) break;
        } else {
            level = l.asked.init ? 2 : 1;
            break;
        }
    }
    if (level >= 2) return level;
    const auto changes = [](const Image& image) { return image.asked.init || image.asked.picture != 0; };
    if (byGroup) {
        // Of every group the first picture that waits for the DRAW.
        for (int group = 0; group < rules_.groups; ++group) {
            for (int index = 0; index < perGroup(); ++index) {
                const Image& image = picture(group, index);
                if (!image.drawWaits()) continue;
                if (changes(image)) return 2;
                level = 1;
                break;
            }
        }
    } else {
        // Picture by picture through the groups; the first that waits decides, and after a layer that only moves the first
        // row of pictures is all that is looked at.
        bool done = false;
        for (int index = 0; index < perGroup() && !done; ++index) {
            for (int group = 0; group < rules_.groups; ++group) {
                const Image& image = picture(group, index);
                if (!image.drawWaits()) continue;
                if (changes(image)) return 2;
                level = 1;
                done = true;
                break;
            }
            if (level != 0) done = true;
        }
    }
    for (int index = 0; index < kExtras; ++index) {
        const Image& image = picture(extrasGroup(), index);
        if (!image.drawWaits()) continue;
        return changes(image) ? 2 : 1;
    }
    return level;
}

// Kanon.exe 0x1401f0ec0. The others have it written out where they use it: LUNARiA.exe in 0x1401efdb0, CARTAGRA.exe in 0x140257570.
bool Screen::drawChangesPictures() { return askedChange(0, false) == 2; }

// ---- DRAW and WIPE --------------------------------------------------------------------------------------------------------

void Screen::askForAskedPictures() {
    if (engine_.script().startedWithParents()) return;  // the script asks for its pictures itself
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < perGroup(); ++index) {
            const int asked = picture(group, index).asked.picture;
            if (asked > 0) askForPicture(asked);
        }
    }
}

void Screen::beginOpening() {
    if (startedWithParents()) {
        openAgain();
        step = 0;
    } else {
        start();
    }
    runPhases();  // 0x14015deb0
}

void Screen::callOpened() {
    for (const std::function<void()>& call : opened) call();
    opened.clear();  // 0x14015fc70
}

// The faces don't wait for the picture's change: what is asked of one that keeps its picture comes true now.
void Screen::applyFaces() {
    for (int index = 0; index < perGroup(); ++index) {
        Image& face = picture(facesGroup(), index);
        if (face.asked.picture == 0 && (face.asked.init || face.anythingAsked())) face.apply();
    }
}

// Kanon.exe 0x1401f1100, LUNARiA.exe 0x1401ee350, AIR.exe 0x1401f6b90; CARTAGRA.exe 0x140255ab0 (the same). `param` is not
// looked at (exe).
void Screen::startDraw(int inFrames, int /*param*/, int kind, int a, int b, bool goOnAfter) {
    if (rules_.early) return startDrawEarly(inFrames, kind, a, b);
    goOn = goOnAfter;
    engine_.messageWin().value2110 = 0;
    waitingDraw.there = false;

    // The mosaics, and tasks that come or go with the picture, need at least a change that is drawn.
    int least = kind == 31 || kind == 32 || (kind >= 35 && kind <= 41) ? 1 : 0;
    for (const Task* task : engine_.tasks->all()) {
        if (task->startedWithParents() && (task->leaveWithPicture != 0 || task->showWithPicture != 0 || task->afterWipe != 0)) {
            least = 1;
            break;
        }
    }
    const int level = askedChange(least, true);

    if (transition.running && level == 1) {
        // Only movements, while another change runs: they start at once, on both sides.
        for (int i = 0; i < list_.layerCount(); ++i) layer(i).apply();
        for (const std::unique_ptr<DrawNode>& node : list_.nodes()) {
            if (Image* image = node->image()) image->apply();
        }
        for (const std::unique_ptr<DrawNode>& node : oldList_.nodes()) {
            Image* image = node->image();
            if (image && image->asked.updating) image->apply();
        }
        if (!goOn) {
            callOpened();
            for (Task* task : engine_.tasks->all()) {  // slot 45, without making the task the current one (exe)
                if (task->startedWithParents()) task->onPictureOpening();
            }
        }
        goOn = false;
    } else if (level == 0 && transition.oldSide >= 0) {
        callOpened();
    } else {
        askForAskedPictures();
        if (level == 0 && transition.running) {
            applyFaces();
        } else {
            transition.param1 = transition.param2 = -1;
            delay = 0;
            frames = inFrames;
            transition.kind = kind;
            if (inFrames == 0) frames = 1;
            if (a >= 0) transition.param1 = a;
            if (b >= 0) transition.param2 = b;
            beginOpening();
        }
    }
    applyFaces();
}

// Kanon.exe 0x1401f16d0, CARTAGRA.exe 0x140256080, LUNARiA.exe 0x1401ee940, AIR.exe 0x1401f7150. `param` is not looked at (exe).
void Screen::startWipe(int mask, int /*param*/, int inFrames, int kind, int edge) {
    engine_.messageWin().value2110 = 0;
    transition.ruleMode = kind >= 10 && kind <= 15 ? kind : 10;  // kModeMask1 on
    if (rules_.early) transition.ruleMode = kind >= 8 && kind <= 13 ? kind + 2 : 10;  // LITBUS_WIN32.exe 0x4b7510 has them two lower
    echoesTurned = false;

    bool go = transition.oldSide < 0;
    for (int i = 0; i < ImageList::kLayers && !go; ++i) go = layer(i).anythingAsked();
    for (int group = 0; group < rules_.groups && !go; ++group) {
        for (int index = 0; index < perGroup() && !go; ++index) go = picture(group, index).drawWaits();
    }
    if (!go) {
        // Nothing to wipe: the mask's file is taken and let go.
        takeAndLetGo(engine_, mask);
        return;
    }
    askForAskedPictures();
    maskPicture = mask;
    delay = 0;
    frames = inFrames;
    transition.kind = 18;
    transition.param1 = 0;
    transition.param2 = rules_.wipeTakesEdge ? edge : 0x40;
    if (inFrames == 0) frames = 1;
    beginOpening();
}

// ---- what moves the pictures ------------------------------------------------------------------------------------------------

// SCALE. Kanon.exe 0x1401f1950, CARTAGRA.exe 0x140256310, LUNARiA.exe 0x1401eebc0, AIR.exe 0x1401f73d0. The exe's order is frames,
// x, y, thereAndBack, mode ... A zoom there and back starts at once on the new side alone. Else it waits for the next DRAW,
// unless it is `live` while a transition runs, or the first zoom of a layer in so many frames: those start at once on both sides.
void Screen::scale(int group, int index, int inFrames, float x, float y, int thereAndBack, int mode, int centreX, int centreY,
                   int startDelay, int easing, bool live, int centreMode) {
    const MotionFrame& motion = engine_.motion;
    if (thereAndBack != 0) {
        Zoom& zoom = group < 0 ? layer(index).scale : picture(group, index).scale;
        if (centreMode != kUnset) zoom.centreMode = engine_.images->rules.zoomCentre(centreMode);
        zoom.set(motion, engine_.motionRules, x, y, static_cast<float>(centreX), static_cast<float>(centreY), inFrames, startDelay, easing,
                 thereAndBack != 0, mode);
        return;
    }
    const bool layerNow = !rules_.layerScaleWaits && group < 0 && inFrames > 0 && layer(index).asked.zoom.x < 0.0f;
    if (layerNow || (live && transition.running)) {
        if (group < 0) {
            for (Layer* l : {&layer(index), &oldLayer(index)}) {
                if (centreMode != kUnset) l->scale.centreMode = engine_.images->rules.zoomCentre(centreMode);
                l->scale.set(motion, engine_.motionRules, x, y, static_cast<float>(centreX), static_cast<float>(centreY), inFrames, startDelay, easing,
                             false, mode);
            }
        } else {
            // The centre of a picture's is what the caller gave as easing and centre mode (exe).
            for (Image* image : {&picture(group, index), &oldPicture(group, index)}) {
                image->scale.set(motion, engine_.motionRules, x, y, static_cast<float>(easing), static_cast<float>(centreMode), inFrames, 0, 0, false,
                                 mode);
            }
        }
        return;
    }
    if (group < 0) {
        layer(index).askZoom(inFrames, x, y, mode, centreX, centreY, startDelay, easing, centreMode);
        if (live) oldLayer(index).askZoom(inFrames, x, y, mode, centreX, centreY, startDelay, easing, centreMode);
        return;
    }
    picture(group, index).askZoom(inFrames, x, y, mode, centreX, centreY, startDelay, easing, centreMode);
}

// MOVE. Kanon.exe 0x1401f1de0, CARTAGRA.exe 0x1402567a0, LUNARiA.exe 0x1401ef050, AIR.exe 0x1401f7860. The exe's order is slot,
// kind, frames, x, y, delay. 0 frames: the place for the next DRAW. A layer has one move, whatever the slot.
void Screen::move(int group, int index, int slot, int kind, int inFrames, int x, int y, int startDelay, bool atOnce) {
    if (rules_.early) return moveEarly(group, index, kind, inFrames, x, y);
    const auto ask = [&](MoveRequest& request) {
        request.kind = static_cast<int16_t>(kind);
        request.frames = static_cast<float>(inFrames);
        request.x = static_cast<float>(x);
        request.y = static_cast<float>(y);
        request.delay = static_cast<float>(startDelay);
    };
    if (group < 0) {
        Layer& l = layer(index);
        const bool shortened = rules_.layerMoveKeptByBit ? (kind & 0x20) == 0 : kind / 10 == 0;
        if (inFrames == 0 || (shortened && engine_.script().mayShorten())) {
            if (l.gliding()) l.finishMove();
            l.asked.x = x;
            l.asked.y = y;
        } else {
            ask(l.askedMove[0]);
        }
        return;
    }
    const auto at = static_cast<size_t>(slot);
    if (group == extrasGroup()) {
        Image& image = picture(group, index);
        // An extra picture of which nothing else is asked moves at once.
        if (image.asked.picture == 0 && !image.asked.init && !image.anythingAsked() && inFrames != 0) {
            image.move[0].kind = static_cast<int16_t>(kind);
            image.moveTo(x, y, inFrames, startDelay);
            return;
        }
        if (inFrames == 0) {
            image.asked.x.at(at) = x;
            image.asked.y.at(at) = y;
        } else {
            ask(image.askedMove.at(at));
        }
        return;
    }
    Image& image = picture(group, index);
    if (image.asked.picture == 0) image.finishMove(slot);
    if (inFrames == 0) {
        // The layer asked is the one of the picture's index, not the picture's layer (exe).
        if (layer(index).gliding()) image.finishMove();
        image.asked.x.at(at) = x;
        image.asked.y.at(at) = y;
        return;
    }
    ask(image.askedMove.at(at));
    Image& old = oldPicture(group, index);
    if (transition.running && (image.asked.update || old.asked.updating)) {
        // A picture that only shows another one goes on moving on both sides.
        ask(old.askedMove.at(at));
        old.apply();
        image.apply();
    } else if (atOnce) {
        image.apply();
    }
}

// ARC. Kanon.exe 0x1401f2180, CARTAGRA.exe 0x140256b70, LUNARiA.exe 0x1401ef3e0, AIR.exe 0x1401f7c50. While the script hurries an
// arc that is not kept is left out: the place its record has is asked for instead.
void Screen::arc(int group, int index, int inFrames, int from, int to, float radiusX, float radiusY, int mode) {
    if (rules_.early) return arcEarly(group, index, inFrames, from, to, radiusX, radiusY, mode);
    const bool shown = !engine_.script().mayShorten() || mode != 0;
    ScreenRecords& records = engine_.script().context().records;
    const ImageWorld& world = *engine_.images;
    if (group < 0) {
        Layer& l = layer(index);
        if (!shown) {
            const LayerRecord& record = records.layers.at(static_cast<size_t>(index));
            l.asked.x = world.toScreenX(static_cast<int>(record.x));
            l.asked.y = world.toScreenY(static_cast<int>(record.y));
        } else if (!transition.running) {
            l.askArc(inFrames, from, to, radiusX, radiusY, 0, mode);
        } else {
            l.setArc(inFrames, from, to, radiusX, radiusY, 0, mode);
            oldLayer(index).setArc(inFrames, from, to, radiusX, radiusY, 0, mode);
        }
        return;
    }
    Image& image = picture(group, index);
    if (!shown) {
        const PictureRecord& record = records.picture(group, index);
        image.asked.x[0] = world.toScreenX(record.x[0]);
        image.asked.y[0] = world.toScreenY(record.y[0]);
        return;
    }
    Image& old = oldPicture(group, index);
    // During a transition it starts at once on both sides, unless the picture is a new one that neither side is changing.
    if (!transition.running || (!image.asked.update && !old.asked.updating && image.picture != old.picture)) {
        image.askArc(inFrames, from, to, radiusX, radiusY, 0, mode);
    } else {
        image.setArc(inFrames, from, to, radiusX, radiusY, 0, mode);
        old.setArc(inFrames, from, to, radiusX, radiusY, 0, mode);
    }
}

// SHAKE. Kanon.exe 0x1401f24b0, CARTAGRA.exe 0x140256ea0, LUNARiA.exe 0x1401ef710, AIR.exe 0x1401f7fc0. slot below 0: the first
// of the two that nothing is asked of; none free: nothing is written. With a transition under way a layer's starts at once on
// both sides; a picture's does when this is the last SHAKE for it (`last`), and on the old side only if the picture is the
// same there or only shows another one, and the scenario is not being put back.
void Screen::shake(int group, int index, int length, int swings, float x, float y, int now, float vibration, int wave, int startDelay,
                   bool last, int slot) {
    if (rules_.early) return shakeEarly(group, index, length, swings, x, y, now);
    const auto freeSlot = [](const std::array<ShakeRequest, 2>& requests) {
        int free = 0;
        while (free < 2 && requests[static_cast<size_t>(free)].frames >= 0) ++free;
        return free;
    };
    const auto ask = [&](ShakeRequest& request) {
        request.frames = static_cast<int16_t>(length);
        request.count = static_cast<int16_t>(swings);
        request.x = x;
        request.y = y;
        request.uncut = static_cast<int16_t>(now);
        request.motor = vibration;
        request.wave = static_cast<int16_t>(wave);
        request.delay = static_cast<int16_t>(startDelay);
    };
    if (group < 0) {
        Layer& l = layer(index);
        Layer& old = oldLayer(index);
        if (slot < 0) slot = freeSlot(l.asked.shake);
        if (static_cast<unsigned>(slot) < 2u) {
            ask(l.asked.shake[static_cast<size_t>(slot)]);
            if (length == 0 || !transition.running) return;
            ask(old.asked.shake[static_cast<size_t>(slot)]);
        } else if (length == 0) {
            return;
        }
        if (!transition.running) return;
        l.apply();
        old.apply();
        return;
    }
    Image& image = picture(group, index);
    if (slot < 0) slot = freeSlot(image.asked.shake);
    if (static_cast<unsigned>(slot) < 2u) ask(image.asked.shake[static_cast<size_t>(slot)]);
    if (length == 0 || !last || !transition.running) return;
    Image& old = oldPicture(group, index);
    const Script& script = engine_.script();
    if (!script.restoring && !script.fromSave &&
        (image.asked.update || image.asked.updating || old.asked.updating || image.picture == old.picture)) {
        if (transition.oldSide == kStill) transition.oldSide = kStillAsked;
        if (!old.hasPicture()) return;  // 0x140032170
        if (static_cast<unsigned>(slot) < 2u) ask(old.asked.shake[static_cast<size_t>(slot)]);
        image.apply();
        old.apply();
        return;
    }
    image.apply();
}

// QUAKE. Kanon.exe 0x1401f29e0, CARTAGRA.exe 0x1402573d0, LUNARiA.exe 0x1401efc10, AIR.exe 0x1401f8500. The exe's order is type,
// frames, amount, direction, runs, fadeRuns, vibration, slot. A picture's has no vibration.
void Screen::quake(int group, int index, int type, int inFrames, float amount, int direction, int runs, int fadeRuns,
                   float vibration, int slot) {
    if (group < 0) {
        Layer& l = layer(index);
        l.askQuake(type, inFrames, amount, direction, runs, fadeRuns, vibration, static_cast<unsigned>(slot));
        if (inFrames != 0 && transition.running && updates) {
            Layer& old = oldLayer(index);
            old.askQuake(type, inFrames, amount, direction, runs, fadeRuns, vibration, static_cast<unsigned>(slot));
            l.apply();
            old.apply();
        }
        return;
    }
    auto& q = picture(group, index).asked.quake;
    q.frames = static_cast<int16_t>(inFrames);
    q.direction = static_cast<int16_t>(direction);
    q.runs = static_cast<int16_t>(runs);
    q.fadeRuns = static_cast<int16_t>(fadeRuns);
    q.slot = static_cast<int8_t>(slot);
    q.size = amount;
    q.type = static_cast<int8_t>(type);
}

// SHAKELIST. Kanon.exe 0x1401f2b90, CARTAGRA.exe 0x140257570, LUNARiA.exe 0x1401efdb0, AIR.exe 0x1401f86a0 (the three have
// drawChangesPictures() written out in it). A layer's starts at once on both sides when a transition runs or the next DRAW
// would change pictures, unless the scenario is being put back.
void Screen::shakeList(int group, int index, bool forEver, int list, int vibration) {
    if (rules_.early) return shakeListEarly(group, index, forEver, list);
    if (group >= 0) {
        Image& image = picture(group, index);
        if (forEver) {
            image.asked.shakeListAgain = list;
        } else {
            image.asked.shakeList = list;
            image.asked.shakeListMotor = vibration;
        }
        return;
    }
    Layer& l = layer(index);
    if (forEver) {
        l.asked.shakeListAgain = list;
        return;
    }
    l.asked.shakeList = list;
    l.asked.shakeListMotor = vibration;  // the exe keeps it as a float here (+0x10c4)
    if (!transition.running && !drawChangesPictures()) return;
    const Script& script = engine_.script();
    if (script.restoring || script.fromSave) return;
    Layer& old = oldLayer(index);
    old.asked.shakeList = list;
    old.apply();
    l.apply();
}

// MCARC. Kanon.exe 0x1401f2ca0, CARTAGRA.exe 0x1402577f0, LUNARiA.exe 0x1401f0030, AIR.exe 0x1401f8920. index below 0: all layers,
// or the ten pictures of the group. A layer's is always its first; an extra picture gets `pause` as the slot and no pause (exe).
void Screen::arcForEver(int group, int index, int inFrames, int from, int to, float radiusX, float radiusY, int slot, int pause) {
    const auto one = [&](int at) {
        Image& image = picture(group, at);
        Image& old = oldPicture(group, at);
        image.askEndlessArc(inFrames, from, to, radiusX, radiusY, slot, pause);
        if (transition.running && (image.asked.update || old.asked.updating || image.picture == old.picture)) {
            old.askEndlessArc(inFrames, from, to, radiusX, radiusY, slot, pause);
            image.apply();
            old.apply();
        }
    };
    if (index < 0) {
        if (group < 0) {
            for (int i = 0; i < ImageList::kLayers; ++i) layer(i).askEndlessArc(inFrames, from, to, radiusX, radiusY, 0);
        } else {
            for (int i = 0; i < perGroup(); ++i) one(i);
        }
        return;
    }
    if (group < 0) {
        layer(index).askEndlessArc(inFrames, from, to, radiusX, radiusY, 0);
    } else if (group == extrasGroup()) {
        picture(group, index).askEndlessArc(inFrames, from, to, radiusX, radiusY, pause, 0);
    } else {
        one(index);
    }
}

// MCSHAKE. Kanon.exe 0x1401f2ff0, CARTAGRA.exe 0x140257b40, LUNARiA.exe 0x1401f0390, AIR.exe 0x1401f8c80.
void Screen::shakeForEver(int group, int index, int length, int swings, float x, float y, int pause, float vibration, int wave,
                          int slot) {
    const auto ask = [&](EndlessRequest& request) {
        request.kind = 7;
        request.frames = static_cast<int16_t>(length);
        request.count = static_cast<int16_t>(swings);
        request.x = x;
        request.y = y;
        request.pause = static_cast<int16_t>(pause);
        request.motor = vibration;
        request.wave = static_cast<int16_t>(wave);
    };
    const auto at = static_cast<size_t>(slot);
    if (group < 0) {
        ask(layer(index).asked.endless.at(at));
        return;
    }
    Image& image = picture(group, index);
    ask(image.asked.endless.at(at));
    Image& old = oldPicture(group, index);
    const Script& script = engine_.script();
    // LITBUS_WIN32.exe 0x4b8690 does it while a state is put back, too.
    if (transition.running && (rules_.early || (!script.restoring && !script.fromSave)) &&
        (image.asked.update || old.asked.updating || image.picture == old.picture)) {
        ask(old.asked.endless.at(at));
        image.apply();
        old.apply();
    }
}

// Kanon.exe 0x1401f3230, CARTAGRA.exe 0x140257d80, LUNARiA.exe 0x1401f05c0, AIR.exe 0x1401f8eb0: both shakes of a layer, one of a
// picture.
void Screen::endShakeForEver(int group, int index, int slot) {
    if (group < 0) {
        Layer& l = layer(index);
        for (Shake& shake : l.shake) shake.reset();
        return;
    }
    picture(group, index).shake.at(static_cast<size_t>(slot)).reset();
}

// STOP. Kanon.exe 0x1401f32c0, CARTAGRA.exe 0x140257e10, LUNARiA.exe 0x1401f0650, AIR.exe 0x1401f8f40 (loops written out). The
// number asked for is the kind plus one, 1 for a kind below 0; with a transition under way of the old side, too. index below
// 0: all layers, or the ten pictures of the group.
void Screen::stopMoves(int group, int index, int kind) {
    const auto stop = static_cast<uint8_t>(kind >= 0 ? kind + 1 : 1);
    const auto ofLayer = [&](int i) {
        layer(i).asked.stop = stop;
        if (transition.running) oldLayer(i).asked.stop = stop;
    };
    const auto ofPicture = [&](int i) {
        picture(group, i).asked.stop = stop;
        if (transition.running) oldPicture(group, i).asked.stop = stop;
    };
    if (index < 0) {
        if (group < 0) {
            for (int i = 0; i < ImageList::kLayers; ++i) ofLayer(i);
        } else {
            for (int i = 0; i < perGroup(); ++i) ofPicture(i);
        }
    } else if (group < 0) {
        ofLayer(index);
    } else {
        ofPicture(index);
    }
}

// ROT. Kanon.exe 0x1401f3980, CARTAGRA.exe 0x140258550, LUNARiA.exe 0x1401f0d90, AIR.exe 0x1401f9680. A layer turns about three
// axes, a picture in its plane only (z). A picture that only shows another one turns at once on both sides while a transition
// runs. index below 0: all layers, or the ten pictures of the group.
void Screen::rotate(int group, int index, int inFrames, int x, int y, int z) {
    if (rules_.early) return rotateEarly(group, index, inFrames, x, y, z);
    if (group < 0) {
        // Turned in time, the y axis goes the other way round.
        const std::array<int, 3> degrees{x, inFrames == 0 ? y : -y, z};
        const auto ask = [&](Layer& l, size_t axis) {
            l.asked.turn[axis] = degrees[axis];
            l.asked.turnFrames[axis] = inFrames;
        };
        if (index < 0) {
            // Only about the x axis: the loop over the layers counts with the index itself, so that the other two axes go to a
            // layer 32 (slip, in all four exes).
            for (int i = 0; i < ImageList::kLayers; ++i) ask(layer(i), 0);
        } else {
            for (size_t axis = 0; axis < 3; ++axis) ask(layer(index), axis);
        }
        return;
    }
    const auto one = [&](int at) {
        Image& image = picture(group, at);
        if (inFrames != 0 && transition.running && image.asked.update) {
            image.turn[2].set(static_cast<float>(z), 0.0f, 0.0f, inFrames);
            oldPicture(group, at).turn[2].set(static_cast<float>(z), 0.0f, 0.0f, inFrames);
        } else {
            image.asked.turn[2] = z;
            image.asked.turnFrames[2] = inFrames;
        }
    };
    if (index < 0) {
        for (int i = 0; i < perGroup(); ++i) one(i);
    } else {
        one(index);
    }
}

// PEND: layers only. Kanon.exe 0x1401f4140, CARTAGRA.exe 0x140258d80, LUNARiA.exe 0x1401f15c0, AIR.exe 0x1401f9eb0 (Layer::askPend
// written out). An axis with 0 degrees is left as it is. With a count the frames are those of one way: half of both.
void Screen::pend(int group, int index, int inFrames, int count, int x, int y, int z, int keep) {
    if (rules_.early) return group < 0 ? pendEarly(index, inFrames, count, x, y, z, keep != 0) : void();
    if (group >= 0) return;
    const std::array<int, 3> degrees{x, y, z};
    const int oneWay = count == 0 ? inFrames : inFrames / 2;
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (degrees[axis] == 0) continue;
        const float amount = static_cast<float>(degrees[axis]);
        if (index < 0) {
            if (axis != 0) break;  // the same slip as in rotate()
            for (int i = 0; i < ImageList::kLayers; ++i) layer(i).askPend(axis, oneWay, count / 2, amount, keep != 0);
        } else {
            layer(index).askPend(axis, oneWay, count / 2, amount, keep != 0);
        }
    }
}

// MCROT. Kanon.exe 0x1401f4780, CARTAGRA.exe 0x1402593a0, LUNARiA.exe 0x1401f1bf0, AIR.exe 0x1401fa2a0. index below 0: all layers,
// or the ten pictures of the group.
void Screen::rotateForEver(int group, int index, int inFrames) {
    if (rules_.early) return rotateForEverEarly(group, index, inFrames);
    if (group < 0) {
        if (index >= 0) {
            layer(index).asked.spinFrames = inFrames;
        } else {
            for (int i = 0; i < ImageList::kLayers; ++i) layer(i).asked.spinFrames = inFrames;
        }
        return;
    }
    const auto spin = static_cast<int16_t>(inFrames);
    if (group == extrasGroup() || index >= 0) {
        picture(group, index).asked.spinFrames = spin;
    } else {
        for (int i = 0; i < perGroup(); ++i) picture(group, i).asked.spinFrames = spin;
    }
}

// TONE: pictures only. Kanon.exe 0x1401f4a60, CARTAGRA.exe 0x140259630, LUNARiA.exe 0x1401f1e80, AIR.exe 0x1401fa530. For the next
// DRAW, as 16-bit floats. While a transition runs the three levels, cut to whole numbers, become the picture's colour
// instead (exe).
void Screen::tone(int group, int index, float r, float g, float b) {
    if (rules_.early) return toneEarly(group, index, static_cast<int>(r), static_cast<int>(g), static_cast<int>(b));
    if (group < 0) return;
    Image& image = picture(group, index);
    if (transition.running) {
        image.setColor(-1, static_cast<int>(r), static_cast<int>(g), static_cast<int>(b));
        return;
    }
    // The conversion is written out in the function; a -0 keeps its sign there.
    const auto half = [](float v) { return v == 0.0f && std::signbit(v) ? uint16_t{0x8000} : floatToHalf(v); };
    image.asked.toneAsked = true;
    image.asked.tone = {half(r), half(g), half(b)};
}

// A layer's scissor for the next DRAW: at once, or moved there in so many frames (corner and size are two plain moves).
// Kanon.exe 0x1401f5c10, CARTAGRA.exe 0x14025a6a0, LUNARiA.exe 0x1401f2fd0, AIR.exe 0x1401fb6a0. The exe also keeps the frames
// as whole numbers at +0x118c and +0x11bc and for the size at +0x11b8; Layer has the one field for all of them.
static void askScissor(Layer& l, int16_t x, int16_t y, int16_t width, int16_t height, int inFrames) {
    if (inFrames == 0) {
        l.asked.scissor2 = {x, y, width, height};
        return;
    }
    auto& r = l.asked.rectMove;
    r.kind = r.sizeKind = l.world().rules.moveKindsFromOne ? int16_t{1} : int16_t{0};
    r.x = static_cast<float>(x);
    r.y = static_cast<float>(y);
    r.w = static_cast<float>(width);
    r.h = static_cast<float>(height);
    r.frames = static_cast<float>(inFrames);
}

// SCISSOR. Kanon.exe 0x1401f4d50, CARTAGRA.exe 0x140259910, LUNARiA.exe 0x1401f2170, AIR.exe 0x1401fa810. The four numbers are
// 16 bits each in the exe. Pictures of the groups only (not faces, not extras), and at once with the DRAW; index below 0: all
// layers, or the ten pictures of the group.
void Screen::scissor(int group, int index, int x, int y, int width, int height, int inFrames) {
    if (rules_.early) return group < 0 ? scissorEarly(index, x, y, width, height) : void();
    const auto x16 = static_cast<int16_t>(x), y16 = static_cast<int16_t>(y);
    const auto w16 = static_cast<int16_t>(width), h16 = static_cast<int16_t>(height);
    if (group >= 0) {
        if (group >= rules_.groups) return;
        if (index >= 0) {
            picture(group, index).asked.clip = {x16, y16, w16, h16};
        } else {
            for (int i = 0; i < perGroup(); ++i) picture(group, i).asked.clip = {x16, y16, w16, h16};
        }
        return;
    }
    if (index >= 0) {
        askScissor(layer(index), x16, y16, w16, h16, inFrames);
    } else {
        for (int i = 0; i < ImageList::kLayers; ++i) askScissor(layer(i), x16, y16, w16, h16, inFrames);
    }
}

// DISP. Kanon.exe 0x1401f53b0, CARTAGRA.exe 0x140259eb0, LUNARiA.exe 0x1401f27c0, AIR.exe 0x1401fadb0. index below 0: the ten
// pictures of the group; a layer's number that is none: all layers.
void Screen::display(int group, int index, bool on) {
    if (group >= 0) {
        if (index >= 0) {
            picture(group, index).asked.shown = on;
        } else {
            for (int i = 0; i < perGroup(); ++i) picture(group, i).asked.shown = on;
        }
        return;
    }
    if (static_cast<unsigned>(index) < static_cast<unsigned>(ImageList::kLayers)) {
        layer(index).asked.visible = on;
    } else {
        for (int i = 0; i < ImageList::kLayers; ++i) layer(i).asked.visible = on;
    }
}

// MASK: pictures and faces. Kanon.exe 0x1401f5670, CARTAGRA.exe 0x14025a130, LUNARiA.exe 0x1401f2a40, AIR.exe 0x1401fb030. Kind 0
// takes the mask away (-1); a group that is none leaves it as it is.
void Screen::mask(int group, int index, int maskGroup, int kind) {
    if (static_cast<unsigned>(group) > static_cast<unsigned>(facesGroup()) || static_cast<unsigned>(index) >= 10u) return;
    Image& image = picture(group, index);
    if (static_cast<unsigned>(maskGroup) < 10u) {
        image.asked.maskKind = static_cast<int16_t>(kind);
        image.asked.maskIndex = kind != 0 ? maskGroup : -1;
    } else {
        image.asked.maskIndex = kUnset;
    }
}

// SEPIA. Kanon.exe 0x1401f56d0, CARTAGRA.exe 0x14025a190, LUNARiA.exe 0x1401f2aa0, AIR.exe 0x1401fb090. Of the layers only the
// first ten (exe).
void Screen::sepia(int group, int index, int level) {
    if (group < 0) {
        if (static_cast<unsigned>(index) < 10u) layer(index).asked.sepia = static_cast<int16_t>(level);
        return;
    }
    picture(group, index).asked.sepia = static_cast<int16_t>(level);
}

// CUSTOMMOVE. Kanon.exe 0x1401f5720, CARTAGRA.exe 0x14025a1e0, LUNARiA.exe 0x1401f2af0, AIR.exe 0x1401fb0e0. id 0 ends the one there
// is. Nothing is done in the first two states of a jump. The exe's caller hands the movement itself over; here it is looked up
// by its number in ImageWorld::customMoves.
// The object has room for one movement: a slot other than 0 falls on the fields behind it in the exe (slip); the port has slot 0
// for all. Only KOUSAI_TOSHI.exe has two (0x14022fe20). `reset`: a picture is dropped when the movement is over (flag7). `rebuilding` is only kept (flag6).
// `waited`: WAIT waits for its end.
void Screen::customMove(int group, int index, int id, int64_t data, bool reset, bool rebuilding, int slot, bool waited,
                        std::array<int32_t, 3> more) {
    const int jump = engine_.script().jumpState;
    if (jump == 1 || jump == 2) return;
    if (group >= rules_.groups || static_cast<unsigned>(index) >= (group < 0 ? static_cast<unsigned>(ImageList::kLayers) : 10u)) return;
    const bool drops = reset && rules_.customMoveDrops;
    if (engine_.game != LucaGame::KousaiToshi) slot = 0;
    if (slot < 0 || slot > 1) fail("Luca System: a custom move in a slot that no picture has");
    std::shared_ptr<const CustomMove> movement;
    if (id != 0) {
        const auto found = engine_.images->customMoves.find(id);
        if (found == engine_.images->customMoves.end())
            fail("Luca System: custom move " + std::to_string(id) + " is not known for this game");
        movement = found->second;
    }
    const auto ask = [&](CustomRequest& request) {
        request.id = id;
        request.move = movement;
        request.data = static_cast<int32_t>(data);
        request.more = more;
        request.waited = waited;
        request.flag6 = rebuilding;
        request.flag7 = drops;
        request.text.clear();
    };
    if (group < 0) {
        Layer& l = layer(index);
        ask(l.askedCustomAt(slot));
        if (!transition.running) return;
        Layer& old = oldLayer(index);
        ask(old.askedCustomAt(slot));
        l.apply();
        old.apply();
        return;
    }
    Image& image = picture(group, index);
    if (image.asked.update) {
        // The picture only shows another one: at once. What there is ends with its next frame.
        if (!movement && image.customAt(slot).move) {
            image.customAt(slot).ended = true;
        } else {
            image.setCustom(id, movement, static_cast<int32_t>(data), {}, waited, drops, rebuilding, slot, more);
        }
        return;
    }
    ask(image.askedCustomAt(slot));
    if (image.asked.updating && transition.running) {
        // Only the old side takes it at once (exe).
        Image& old = oldPicture(group, index);
        ask(old.askedCustomAt(slot));
        old.apply();
    }
}

// FULLQUAKE_ZOOM: both pictures of a change that runs get it. HarmoniaFHD.exe 0x1402d9be0.
void Screen::fullQuakeNow(int percent, int inFrames, int runs, int centreX, int centreY, float vibration) {
    const auto set = [&](Layer& l) {
        l.scale.setQuake(inFrames, static_cast<float>(percent) / 100.0f, runs, runs, static_cast<float>(centreX), static_cast<float>(centreY), vibration);
    };
    set(layer(0));
    if (transition.running && updates) set(oldLayer(0));  // 0x141497018, 0x141497019
}

}  // namespace nyan::luca
