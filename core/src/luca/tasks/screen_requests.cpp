// The scenario's picture, part two: what the commands ask of it, and the start of a DRAW or WIPE.
// Kanon.exe 0x1401f02c0 to 0x1401f5c10 (class cScreen, object 0x1412aa1a0). private/docs/luca-trace/tasks-screen-draw.md has the
// table, and the list of what is not ported yet.
//
// TODO, not ported (Kanon.exe): scale 0x1401f1950, move 0x1401f1de0, arc 0x1401f2180, shake 0x1401f24b0, quake 0x1401f29e0,
// shakeList 0x1401f2b90, arcForEver 0x1401f2ca0, shakeForEver 0x1401f2ff0, endShakeForEver 0x1401f3230, stopMoves 0x1401f32c0,
// rotate 0x1401f3980, pend 0x1401f4140, rotateForEver 0x1401f4780, tone 0x1401f4a60, scissor 0x1401f4d50 (with 0x1401f5c10),
// display 0x1401f53b0, mask 0x1401f5670, sepia 0x1401f56d0, customMove 0x1401f5720.

#include "nyan/luca/tasks/screen.hpp"

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// Kanon.exe 0x1400cd060 and 0x1400cd5c0 one after the other, for a picture and then for the one it lies on (value 1): the
// data is taken and let go at once.
// fitted: taken as "keep, then release", which drops a file nobody else holds. Whether 0x1400cd060 waits for the file here
// (its last argument) was not read.
void takeAndLetGo(Engine& engine, int picture) {
    FileLoader& loader = engine.tasks->host().files();
    loader.keep(FileKind::Images, picture);
    loader.release(FileKind::Images, picture);
    const int under = static_cast<int>(engine.files->value(FileKind::Images, 1, picture));
    if (under != 0) {
        loader.keep(FileKind::Images, under);
        loader.release(FileKind::Images, under);
    }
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

// ---- pictures -------------------------------------------------------------------------------------------------------------

// IMAGELOAD. Kanon.exe 0x1401f02c0, CARTAGRA.exe 0x140254dd0.
bool Screen::loadPicture(int group, int index, int number, int layerIndex, int flip, int x, int y, int order) {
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
        if (image.asked.picture != 0) takeAndLetGo(engine_, image.asked.picture);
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
        if (image.asked.picture != 0) takeAndLetGo(engine_, image.asked.picture);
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
    if (group == kUnset) {
        for (int i = 0; i < ImageList::kLayers; ++i) initLayer(layer(i), false);
        for (int g = 0; g <= facesGroup(); ++g) {
            for (int i = 0; i < 10; ++i) {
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
        for (int i = 0; i < 10; ++i) {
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

// FADE. Kanon.exe 0x1401f0bc0, LUNARiA.exe 0x1401edf90, AIR.exe 0x1401f67d0; CARTAGRA.exe 0x1402556d0 was not compared.
// The exe's order is frames, alpha. A fade while the script hurries is there at once, unless it is kept or goes there and back.
void Screen::fade(int group, int index, int alpha, int inFrames, int keep, int turns, int startDelay, int drop, int easing) {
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

// Kanon.exe 0x1401f1030, CARTAGRA.exe 0x14025a930.
bool Screen::anythingPending() {
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < 10; ++index) {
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
            for (int index = 0; index < 10; ++index) {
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
        for (int index = 0; index < 10 && !done; ++index) {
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

// Kanon.exe 0x1401f0ec0, CARTAGRA.exe 0x14025a790. No partner was found in LUNARiA.exe and AIR.exe.
bool Screen::drawChangesPictures() { return askedChange(0, false) == 2; }

// ---- DRAW and WIPE --------------------------------------------------------------------------------------------------------

void Screen::askForAskedPictures() {
    if (engine_.script().startedWithParents()) return;  // the script asks for its pictures itself
    for (int group = 0; group < rules_.groups; ++group) {
        for (int index = 0; index < 10; ++index) {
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
    for (int index = 0; index < 10; ++index) {
        Image& face = picture(facesGroup(), index);
        if (face.asked.picture == 0 && (face.asked.init || face.anythingAsked())) face.apply();
    }
}

// Kanon.exe 0x1401f1100, LUNARiA.exe 0x1401ee350, AIR.exe 0x1401f6b90; CARTAGRA.exe 0x140255ab0 was not compared. `param` is not
// looked at (exe).
void Screen::startDraw(int inFrames, int /*param*/, int kind, int a, int b, bool goOnAfter) {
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

// Kanon.exe 0x1401f16d0, CARTAGRA.exe 0x140256080 (not compared). `param` is not looked at (exe).
void Screen::startWipe(int mask, int /*param*/, int inFrames, int kind) {
    engine_.messageWin().value2110 = 0;
    transition.ruleMode = kind >= 10 && kind <= 15 ? kind : 10;  // kModeMask1 on

    bool go = transition.oldSide < 0;
    for (int i = 0; i < ImageList::kLayers && !go; ++i) go = layer(i).anythingAsked();
    for (int group = 0; group < rules_.groups && !go; ++group) {
        for (int index = 0; index < 10 && !go; ++index) go = picture(group, index).drawWaits();
    }
    if (!go) {
        // Nothing to wipe: the mask's file is taken and let go.
        FileLoader& loader = engine_.tasks->host().files();
        loader.keep(FileKind::Images, mask);     // 0x1400cd060; fitted: see takeAndLetGo()
        loader.release(FileKind::Images, mask);  // 0x1400cd5c0
        return;
    }
    askForAskedPictures();
    maskPicture = mask;
    delay = 0;
    frames = inFrames;
    transition.kind = 18;
    transition.param1 = 0;
    transition.param2 = 0x40;
    if (inFrames == 0) frames = 1;
    beginOpening();
}

}  // namespace nyan::luca
