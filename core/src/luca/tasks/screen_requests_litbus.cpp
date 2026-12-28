// What the commands ask of the scenario's picture in the oldest of the engines, LITBUS_WIN32.exe, where that isn't what
// screen_requests.cpp does: 0x4b6bf0 to 0x4b9a00 (class cScreen). Much of it happens at once there, not with the next DRAW, and
// waits for the other engines' DRAW only since. Groups are 0 to 4, the message window's face is 5 and the extra pictures are 6.

#include <array>
#include <utility>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

// Something that a picture of both sides does, while a change runs: only when it is the same picture there or merely another one
// is shown in its place.
bool goesOn(const Image& image, const Image& old) { return image.asked.update || old.asked.updating || image.picture == old.picture; }

// Degrees a turn starts from, without anything that was under way.
void turnFrom(Turn& turn, float degrees) { turn.set(degrees, 0.0f, 0.0f, 0); }

}  // namespace

// How a kind of LITBUS_WIN32.exe's DRAW is called in the other engines (class Transition), 0x4b5570 and the switch in 0x4b3a70.
// What isn't known there fades plainly.
int transitionOfEarlyKind(int kind) {
    switch (kind - 10000) {
        case 0: return 1;
        case 1: return 2;
        case 2: return 3;
        case 3: return 4;
        case 6: return 7;
        case 7: return 8;
        case 8: return 9;
        case 9: return 10;
        case 14: return 12;
        case 15: return 13;
        case 16: return 14;
        case 17: return 15;
        case 18: return 16;
        case 19: return 17;
        case 21: return 18;
        case 41: return 19;
        case 42: return 20;
        case 43: return 21;
        case 44: return 22;
        case 45: return 23;
        case 46: return 24;
        case 57: return 25;
        case 58: return 26;
        case 59: return 27;
        case 60: return 30;
        case 61: return 31;
        default: return 0;
    }
}

// DRAW. LITBUS_WIN32.exe 0x4b7200, with the old short numbers of the kinds, 0x4b5570.
void Screen::startDrawEarly(int inFrames, int kind, int a, int b) {
    engine_.messageWin().value2110 = 0;
    const int level = askedChange(kind == 10061 ? 1 : 0, false);
    if (transition.running && level == 1) {
        // Only movements, while another change runs: they start at once, on both sides.
        list_.apply();
        for (const std::unique_ptr<DrawNode>& node : oldList_.nodes()) {
            Image* image = node->image();
            if (image && image->asked.updating) image->apply();
        }
    } else if (level != 0 || transition.oldSide < 0) {
        askForAskedPictures();
        transition.param1 = transition.param2 = -1;
        delay = 0;
        echoesTurned = false;
        frames = inFrames;
        switch (kind) {
            case 1: kind = 10021, transition.param1 = 0, transition.param2 = 0x40; break;
            case 2: kind = 10001, transition.param1 = 2; break;
            case 3: kind = 10003, transition.param1 = 2; break;
            case 1001: kind = 10002, frames = 90; break;
            case 1002: kind = 10029, frames = 16; break;  // a number the drawing doesn't know: it fades
            default: break;
        }
        transition.kind = transitionOfEarlyKind(kind);
        if (frames == 0) frames = 1;
        if (a >= 0) transition.param1 = a;
        if (b >= 0) transition.param2 = b;
        beginOpening();
    }
    Image& face = picture(facesGroup(), 0);
    if (face.asked.picture != 0 || face.asked.init || face.anythingAsked()) face.apply();
}

// INIT. LITBUS_WIN32.exe 0x4b6d80. A STOP that is asked for is forgotten, too. The face is left alone.
void Screen::initPictureEarly(int group, int index) {
    const auto picture1 = [&](Image& image) {
        image.asked.tintAsked = false;
        if (image.drawWaits()) image.clearAsked();
        image.asked.init = true;
        image.asked.x[0] = image.asked.y[0] = kUnset;
    };
    const auto layer1 = [&](Layer& l) {
        if (l.anythingAsked()) l.clearAsked();
        l.asked.init = true;
        l.asked.x = l.asked.y = kUnset;
    };
    if (index >= 0) {
        if (group < 0) layer1(layer(index));
        else picture1(picture(group, index));
    } else if (group < 0) {
        for (int i = 0; i < ImageList::kLayers; ++i) layer1(layer(i));
    } else {
        for (int i = 0; i < perGroup(); ++i) picture1(picture(group, i));
    }
}

// IMAGELOAD and IMAGEUPDATE (`update`). LITBUS_WIN32.exe 0x4b6bf0 | the end of a move that was under way: 0x45e1f0. The place is
// taken as it comes: "not given" leaves the picture where it is.
bool Screen::loadPictureEarly(int group, int index, int number, int layerIndex, int flip, int x, int y, bool update) {
    if (group < 0) {
        layer(index).askFill(number);
        return true;
    }
    if (!fileThere(number)) askForPicture(number);
    Image& image = picture(group, index);
    image.finishShortMove();
    if (group != extrasGroup()) {
        letGoOfAsked(image);
        image.asked.update = update;
        image.asked.flip = static_cast<int8_t>(flip);
    }
    image.asked.layer = static_cast<int8_t>(layerIndex);
    image.asked.picture = number;
    image.asked.x[0] = x;
    image.asked.y[0] = y;
    countAsSeen(number);
    return true;
}

// FADE. LITBUS_WIN32.exe 0x4b6f80.
void Screen::fadeEarly(int group, int index, int alpha, int inFrames, int keep, int ways) {
    const auto length = [&] { return engine_.script().maySkipScene() && keep == 0 && ways == 0 ? int16_t{0} : static_cast<int16_t>(inFrames); };
    const bool atOnce = keep != 0 && ways == 0;  // a kept fade starts now, from what the record says
    if (group >= 0) {
        Image& image = picture(group, index);
        if (inFrames == 0) {
            image.asked.alphaNow = static_cast<int16_t>(alpha);
        } else if (atOnce) {
            // Nothing moves this fader on in a picture (0x458a30 knows the states 1 and 2 alone): the picture stays as it was (exe slip).
            image.wave.state = 5;
            image.wave.alpha = group < rules_.groups ? engine_.script().context().records.picture(group, index).alpha : 0;
            if (image.asked.alphaNow >= 0) image.wave.alpha = std::exchange(image.asked.alphaNow, int16_t{-1});
        } else {
            image.wave.state = 0;
            image.asked.alpha = static_cast<int16_t>(alpha);
            image.asked.alphaFrames = length();
            image.asked.alphaWays = static_cast<uint8_t>(ways);
            image.asked.alphaKeep = keep != 0;
        }
        return;
    }
    Layer& l = layer(index);
    if (inFrames == 0) {
        l.asked.alphaNow = static_cast<int16_t>(alpha);
    } else if (atOnce) {
        // The exe reads the record of the picture ten places before the layer's number, which for most lies in front of the
        // records (slip). Here it is the layer's own. No script fades a layer so (Data).
        l.wave.state = 5;
        l.wave.fader.put(engine_.script().context().records.layers[static_cast<size_t>(index)].alpha);
        if (l.asked.alphaNow >= 0) l.wave.fader.put(std::exchange(l.asked.alphaNow, int16_t{-1}));
        l.wave.fader.glide(alpha, inFrames, 0);
    } else {
        l.wave.fader.finishWhole();
        l.wave.state = 0;
        l.asked.alpha = static_cast<int16_t>(alpha);
        l.asked.alphaFrames = length();
        l.asked.alphaWays = static_cast<int8_t>(ways);
        l.asked.alphaKeep = static_cast<int8_t>(keep);
    }
}

// MOVE. LITBUS_WIN32.exe 0x4b78e0. The new move waits for the DRAW, but the old one ends where it was going at once.
void Screen::moveEarly(int group, int index, int kind, int inFrames, int x, int y) {
    const auto ask = [&](MoveRequest& request) {
        request.kind = static_cast<int16_t>(kind);
        request.frames = static_cast<float>(inFrames);
        request.x = static_cast<float>(x);
        request.y = static_cast<float>(y);
    };
    if (group < 0) {
        Layer& l = layer(index);
        if (inFrames != 0 && !(kind / 10 == 0 && engine_.script().mayShorten())) {
            ask(l.askedMove[0]);
        } else {
            l.asked.x = x;
            l.asked.y = y;
        }
        return;
    }
    Image& image = picture(group, index);
    if (group == extrasGroup()) {
        if (inFrames != 0 && !image.drawWaits()) {
            image.move[0].kind = static_cast<int16_t>(kind);
            image.moveTo(x, y, inFrames, -1);
        } else if (inFrames != 0) {
            ask(image.askedMove[0]);
        } else {
            image.asked.x[0] = x;
            image.asked.y[0] = y;
        }
        return;
    }
    image.finishMove();
    if (inFrames == 0) {
        image.asked.x[0] = x;
        image.asked.y[0] = y;
        return;
    }
    ask(image.askedMove[0]);
    Image& old = oldPicture(group, index);
    if (!transition.running || !goesOn(image, old)) return;
    ask(old.askedMove[0]);
    image.apply();
    old.apply();
}

// MOVE2: a second place that is added to the first. LITBUS_WIN32.exe 0x4b7b70; it is the third of the four parts (0x450030).
void Screen::secondPlace(int group, int index, int x, int y) {
    if (group < 0) return;
    Image& image = picture(group, index);
    image.asked.x[2] = x;
    image.asked.y[2] = y;
}

// ARC. LITBUS_WIN32.exe 0x4b7be0. A layer's starts at once, and so does a kept one (any mode but 0) of a picture.
void Screen::arcEarly(int group, int index, int inFrames, int from, int to, float radiusX, float radiusY, int mode) {
    const int keep = mode != 0 ? 1 : 0;
    const bool leftOut = keep == 0 && engine_.script().mayShorten();
    const ScreenRecords& records = engine_.script().context().records;
    const ImageWorld& world = *engine_.images;
    if (group < 0) {
        Layer& l = layer(index);
        if (leftOut) {
            const LayerRecord& r = records.layers.at(static_cast<size_t>(index));
            l.place[0].x.put(static_cast<float>(world.toScreenX(static_cast<int>(r.x))));
            l.place[0].y.put(static_cast<float>(world.toScreenY(static_cast<int>(r.y))));
        } else {
            l.setArc(inFrames, from, to, radiusX, radiusY, 0, keep);
        }
        return;
    }
    Image& image = picture(group, index);
    if (leftOut) {
        const PictureRecord& r = records.picture(group, index);
        image.asked.x[0] = world.toScreenX(static_cast<int>(r.x[0]));
        image.asked.y[0] = world.toScreenY(static_cast<int>(r.y[0]));
        return;
    }
    if (keep != 0 || image.asked.picture == 0 || image.asked.update) image.setArc(inFrames, from, to, radiusX, radiusY, 0, keep);
    else image.askArc(inFrames, from, to, radiusX, radiusY, 0, 0);
    Image& old = oldPicture(group, index);
    if (transition.running && goesOn(image, old)) old.setArc(inFrames, from, to, radiusX, radiusY, 0, keep);
}

// SHAKE. LITBUS_WIN32.exe 0x4b7f20. A layer has room for one that waits (what would be the second lies on other fields and is
// never free), and only the new side's starts at once while a change runs.
void Screen::shakeEarly(int group, int index, int length, int swings, float x, float y, int now) {
    const auto ask = [&](std::array<ShakeRequest, 2>& requests, size_t room) {
        for (size_t i = 0; i < room; ++i) {
            ShakeRequest& r = requests[i];
            if (r.frames >= 0) continue;
            r = {};
            r.frames = static_cast<int16_t>(length);
            r.count = static_cast<int16_t>(swings);
            r.x = x;
            r.y = y;
            r.uncut = static_cast<int16_t>(now);
            return;
        }
    };
    if (group < 0) {
        Layer& l = layer(index);
        ask(l.asked.shake, 1);
        if (length != 0 && transition.running) l.apply();
        return;
    }
    Image& image = picture(group, index);
    ask(image.asked.shake, 2);
    if (length == 0 || !transition.running) return;
    Image& old = oldPicture(group, index);
    if (goesOn(image, old)) {
        if (transition.oldSide == kStill) transition.oldSide = kStillAsked;
        const bool comes = old.alpha.state == Fader<int>::Rising && old.alpha.delay != 0.0f;
        if (!old.hasPicture() || !old.visible || comes) return;
        ask(old.asked.shake, 2);
        image.apply();
        old.apply();
        return;
    }
    image.apply();
}

// SHAKELIST. LITBUS_WIN32.exe 0x4b8200. A layer's is asked of the old side, too, and waits there for its next request.
void Screen::shakeListEarly(int group, int index, bool forEver, int list) {
    if (group >= 0) {
        Image& image = picture(group, index);
        (forEver ? image.asked.shakeListAgain : image.asked.shakeList) = list;
        return;
    }
    if (forEver) {
        layer(index).asked.shakeListAgain = list;
        return;
    }
    if (transition.running) oldLayer(index).asked.shakeList = list;
    layer(index).asked.shakeList = list;
}

// MCMOVE. LITBUS_WIN32.exe 0x4b82d0: at once. Layers and the extra pictures go on without a pause.
void Screen::moveForEver(int group, int index, int inFrames, int x, int y, int pause) {
    const int first = index < 0 ? 0 : index;
    const int end = index >= 0 ? index + 1 : group < 0 ? ImageList::kLayers : perGroup();
    for (int i = first; i < end; ++i) {
        if (group < 0) layer(i).setLoopMove(inFrames, static_cast<float>(x), static_cast<float>(y), 0);
        else picture(group, i).moveAgain(inFrames, static_cast<float>(x), static_cast<float>(y), group == extrasGroup() ? 0 : pause);
    }
}

// ROT. LITBUS_WIN32.exe 0x4b8a30. With frames it starts at once, from what the record says; up and down count the other way
// round then. A picture turns in its plane alone, and starts from the turn of the LAYER of its number (slip).
void Screen::rotateEarly(int group, int index, int inFrames, int x, int y, int z) {
    const auto& records = engine_.script().context().records.layers;
    const bool skipping = engine_.script().mayShorten();
    if (group < 0) {
        const std::array<int, 3> degrees{x, inFrames == 0 ? y : -y, z};
        for (size_t axis = 0; axis < 3; ++axis) {
            // For all layers: after the first axis the exe goes on with a layer that isn't there (slip).
            if (index < 0 && axis != 0) break;
            const int first = index < 0 ? 0 : index, end = index < 0 ? ImageList::kLayers : index + 1;
            for (int i = first; i < end; ++i) {
                Layer& l = layer(i);
                if (inFrames == 0) {
                    l.asked.turn[axis] = degrees[axis];
                    l.asked.turnFrames[axis] = 0;
                    continue;
                }
                if (degrees[axis] == 0) continue;
                const int from = records[static_cast<size_t>(i)].turn[axis];
                const auto to = static_cast<float>(from + degrees[axis]);
                turnFrom(l.turn[axis], index >= 0 && skipping ? to : static_cast<float>(from));
                if (index < 0 || !skipping) l.turn[axis].set(to, 0.0f, 0.0f, inFrames);
            }
        }
        return;
    }
    const int first = index < 0 ? 0 : index, end = index < 0 ? perGroup() : index + 1;
    for (int i = first; i < end; ++i) {
        Image& image = picture(group, i);
        if (inFrames == 0) {
            image.asked.turn[2] = z;
            image.asked.turnFrames[2] = 0;
            continue;
        }
        if (z == 0) continue;
        const int from = records[static_cast<size_t>(i)].turn[2];
        const auto to = static_cast<float>(from + z);
        turnFrom(image.turn[2], index < 0 && skipping ? to : static_cast<float>(from));
        if (index >= 0 || !skipping) image.turn[2].set(to, 0.0f, 0.0f, inFrames);
    }
}

// PEND: layers only, at once. LITBUS_WIN32.exe 0x4b90c0. With a count the frames are those of one way: half of both.
void Screen::pendEarly(int index, int inFrames, int count, int x, int y, int z, bool keep) {
    const std::array<int, 3> degrees{x, y, z};
    const int oneWay = count == 0 ? inFrames : inFrames / 2;
    for (size_t axis = 0; axis < 3; ++axis) {
        if (index < 0 && axis != 0) break;  // the same slip as in rotateEarly()
        if (degrees[axis] == 0) continue;
        const int first = index < 0 ? 0 : index, end = index < 0 ? ImageList::kLayers : index + 1;
        for (int i = first; i < end; ++i) layer(i).turn[axis].pend(oneWay, count / 2, static_cast<float>(degrees[axis]), keep);
    }
}

// MCROT, at once. LITBUS_WIN32.exe 0x4b9200. A picture that spins as it is told goes on where it is; a layer begins anew.
void Screen::rotateForEverEarly(int group, int index, int inFrames) {
    const double now = engine_.motion.time;
    const auto spin = static_cast<int16_t>(inFrames);
    if (group < 0) {
        const int first = index < 0 ? 0 : index, end = index < 0 ? ImageList::kLayers : index + 1;
        for (int i = first; i < end; ++i) layer(i).spinFrames = spin, layer(i).spinStart = now;
        return;
    }
    const int first = index < 0 ? 0 : index, end = index < 0 ? perGroup() : index + 1;
    for (int i = first; i < end; ++i) {
        Image& image = picture(group, i);
        if (image.spinFrames == spin) continue;
        image.spinFrames = spin;
        image.spinStart = now;
    }
}

// MCFADE, for the next DRAW. LITBUS_WIN32.exe 0x4b94e0: one without frames is not even asked for.
void Screen::fadeForEver(int group, int index, int inFrames, int from, int to, int pause) {
    if (inFrames == 0) return;
    if (group < 0) {
        auto& wave = layer(index).asked.wave;
        wave.state = 1;
        wave.frames = static_cast<int16_t>(inFrames), wave.from = static_cast<int16_t>(from);
        wave.to = static_cast<int16_t>(to), wave.pause = static_cast<int16_t>(pause);
        return;
    }
    auto& wave = picture(group, index).asked.wave;
    wave.on = 1;
    wave.frames = static_cast<int16_t>(inFrames), wave.from = static_cast<int16_t>(from);
    wave.to = static_cast<int16_t>(to), wave.pause = static_cast<int16_t>(pause);
}

// TONE: the colour a picture is multiplied with. LITBUS_WIN32.exe 0x4b9590.
void Screen::toneEarly(int group, int index, int r, int g, int b) {
    if (group < 0) return;
    Image& image = picture(group, index);
    if (transition.running) {
        image.setColor(-1, r, g, b);
        return;
    }
    image.asked.tint = {static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b)};
    image.asked.tintAsked = true;
}

// SCISSOR: layers only. LITBUS_WIN32.exe 0x4b9610.
void Screen::scissorEarly(int index, int x, int y, int width, int height) {
    const int first = index < 0 ? 0 : index, end = index < 0 ? ImageList::kLayers : index + 1;
    for (int i = first; i < end; ++i) layer(i).asked.scissor = {x, y, width, height};
}

// FULLQUAKE_ZOOM: layer 0 grows and shrinks, for the picture that is shown. LITBUS_WIN32.exe 0x5164a0, case 0x516efe.
void Screen::fullQuake(int percent, int inFrames, int runs, int centreX, int centreY) {
    if (engine_.motion.replaying() || engine_.script().maySkipScene()) return;
    layer(0).scale.setQuake(inFrames, static_cast<float>(percent) / 100.0f, runs, runs, static_cast<float>(centreX), static_cast<float>(centreY));
}

// SCALECOSSIN: the scale of a layer swings for ever, from now on. LITBUS_WIN32.exe 0x4b9700: both lengths in one number.
void Screen::swingForEver(int index, int periods, int from, int to, int sine) {
    Zoom& z = layer(index).scale;
    z.time = 0.0f;
    z.swingX = static_cast<float>(periods >> 8) * 0.25f;
    z.swingY = static_cast<float>(periods & 0xff) * 0.25f;
    z.x0 = z.y0 = static_cast<float>(from) / 100.0f;
    z.x1 = z.y1 = static_cast<float>(to) / 100.0f;
    z.withSine = sine != 0;
}

}  // namespace nyan::luca
