// The picture commands of LITBUS_WIN32.exe, the oldest of the engines, behind the readers of their operands: what each keeps in the
// records and what it asks of the screen (its class cScript, 0x48dfa0 to 0x490560). They are the commands of commands_scene.cpp, whose
// functions hand over to the ones here (ScreenRules::early), but which entries are written, what a jump leaves out and what is asked
// at all differs at nearly every one. Places are whole numbers of a screen of 1280 x 720. Addresses are LITBUS_WIN32.exe's;
// private/docs/luca-trace/litbus-screen.md.
//
// Group 6 is the face of the message window; it has no record.

#include <array>
#include <cmath>

#include "early_scene.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/system_data.hpp"

namespace nyan::luca {

namespace {

constexpr int kFace = 6;    // the group of the message window's face
constexpr int kGroups = 5;  // the groups that have records

int16_t s16(int v) { return static_cast<int16_t>(v); }

// The kinds of a motion in its records (RecordForm::early).
enum Motion : uint16_t { kMove = 1, kArc = 2, kShake = 4, kFade = 5, kPend = 6, kRaster = 8, kSpline = 9, kSwing = 10, kQuake = 12, kShakeList = 13 };

// Where the next motion goes: the second entry once the first is taken. 0: the first.
template <class Record>
int freeEntry(const Record& r) {
    return r.motion[0].kind != 0 ? 1 : 0;
}

template <class Record>
void keepMotion(Record& r, int at, int kind, int frames, int x, int y, int a, int b) {
    auto& m = r.motion[static_cast<size_t>(at)];
    m.kind = static_cast<uint16_t>(kind), m.frames = static_cast<uint16_t>(frames);
    m.x = s16(x), m.y = s16(y), m.a = s16(a), m.b = s16(b);
}

float radians(int degrees) { return static_cast<float>(degrees) * 3.1415927f / 180.0f; }
float sine(int degrees) { return static_cast<float>(std::sin(static_cast<double>(radians(degrees)))); }
float cosine(int degrees) { return static_cast<float>(std::cos(static_cast<double>(radians(degrees)))); }

}  // namespace

// 0x48e320
void ScriptCommands::EarlyScene::init(int group, int index) {
    if (index < 0) {
        if (group < 0) {
            for (LayerRecord& r : c.records.layers) r.reset();
        } else if (group < kGroups) {
            for (int i = 0; i < 10; ++i) commands.script().resetRecord(picture(group, i));
        }
    } else if (group < 0) {
        if (!isLayer(index)) return;
        c.records.layers[static_cast<size_t>(index)].reset();
    } else if (group != kFace) {
        if (!isPicture(group, index)) return;
        commands.script().resetRecord(picture(group, index));
    }
    if (shown) screen.initPicture(group, index);
}

// 0x48f0d0
void ScriptCommands::EarlyScene::stop(int group, int index) {
    const auto end = [](auto& r) { r.motion[0].kind = r.motion[1].kind = 0; };
    if (group < 0) {
        for (int i = 0; i < 32; ++i) {
            if (index >= 0 && i != index) continue;
            LayerRecord& r = c.records.layers[static_cast<size_t>(i)];
            r.spinFrames = 0;
            end(r);
        }
        if (index > 31) return;
    } else {
        if (index > 9) return;
        for (int i = 0; i < 10; ++i) {
            if ((index < 0 || i == index) && isPicture(group, i)) end(picture(group, i));
        }
    }
    if (shown) screen.stopMoves(group, index, -1);
}

// 0x48dfa0. The exe asks a function here whether there is such a picture; it always says yes (0x513b20). False: again later.
bool ScriptCommands::EarlyScene::load(int group, int index, int number, int layerIndex, int flip, int px, int py) {
    if (group < 0) {
        if (!isLayer(index)) return false;
        LayerRecord& r = layer(index);
        r.picture = number;
        r.x = 640, r.y = 360;
    } else {
        if (index < 0 || index > 9) return false;
        if (isPicture(group, index)) {
            PictureRecord& r = picture(group, index);
            r.picture = static_cast<uint16_t>(number);
            r.x[0] = s16(px), r.y[0] = s16(py);
            r.layer = static_cast<int8_t>(layerIndex), r.flip = static_cast<uint8_t>(flip);
            // A picture that is scaled to nothing at this moment comes back whole.
            const Image& image = screen.picture(group, index);
            if (image.scale.x0 == 0.0f) r.scaleX = 1.0f;
            if (image.scale.y0 == 0.0f) r.scaleY = 1.0f;
            r.motion[0].kind = r.motion[1].kind = 0;
        }
    }
    if (shown) {
        if (isPicture(group, index)) {
            const auto& tint = picture(group, index).tint;
            if (tint != std::array<uint8_t, 3>{0xff, 0xff, 0xff}) screen.tone(group, index, tint[0], tint[1], tint[2]);
        }
        if (!screen.loadPicture(group, index, number, layerIndex, flip, x(px), y(py), 0)) {
            c.repeat();
            return false;
        }
    } else if (group >= 0 && c.read(kVarPictureNotSeen) == 0) {  // 0x491620
        engine.systemData().seePicture(static_cast<int>(engine.files->value(FileKind::Images, image_value::kCgNumber, number)));
    }
    return true;
}

// 0x48e250. A jump asks the screen for it, too.
bool ScriptCommands::EarlyScene::update(int group, int index, int number, int layerIndex, int flip) {
    if (!isPicture(group, index)) return false;
    PictureRecord& r = picture(group, index);
    r.picture = static_cast<uint16_t>(number);
    r.layer = static_cast<int8_t>(layerIndex), r.flip = static_cast<uint8_t>(flip);
    if (c.recordsOnly || screen.updatePicture(group, index, number, layerIndex, flip, kUnset, kUnset, 0)) return true;
    c.repeat();
    return false;
}

// 0x48e7c0
void ScriptCommands::EarlyScene::move(int group, int index, int kind, int frames, int px, int py) {
    if (group < 0) {
        if (!isLayer(index)) return;
        LayerRecord& r = layer(index);
        r.x = s16(px), r.y = s16(py);
    } else if (group < kGroups) {
        if (!isPicture(group, index)) return;
        PictureRecord& r = picture(group, index);
        r.x[0] = s16(px), r.y[0] = s16(py);
    }
    if (shown) screen.move(group, index, 0, kind, frames, x(px), y(py), 0);
}

// 0x48e8a0
void ScriptCommands::EarlyScene::move2(int group, int index, int px, int py) {
    if (group >= 0 && group < kGroups) {
        if (!isPicture(group, index)) return;
        PictureRecord& r = picture(group, index);
        r.x[1] = s16(px), r.y[1] = s16(py);
    }
    if (shown && group >= 0) screen.secondPlace(group, index, x(px), y(py));
}

// 0x48e450: the screen first, for a kept fade starts from what the record still says. An even number of ways leads nowhere.
void ScriptCommands::EarlyScene::fade(int group, int index, int alpha, int frames, int keep, int ways) {
    if (shown) screen.fade(group, index, alpha, frames, keep, ways, 0, 0, 0);
    if (ways != 0 && (ways & 1) == 0) return;
    if (group < 0) {
        if (isLayer(index)) layer(index).alpha = s16(alpha);
    } else if (isPicture(group, index)) {
        picture(group, index).alpha = static_cast<uint8_t>(alpha);
    }
}

// 0x48e660
void ScriptCommands::EarlyScene::scale(int group, int index, int frames, float sx, float sy, int thereAndBack, int mode, int cx, int cy, int startDelay, int easing) {
    if (thereAndBack == 0) {
        if (group < 0) {
            if (!isLayer(index)) return;
            LayerRecord& r = layer(index);
            if (r.motion[0].kind == kSwing || r.motion[0].kind == kSwing + 1) r.motion[0].kind = 0;
            r.scaleX = sx, r.scaleY = sy;
            r.scaleCentreX = s16(cx), r.scaleCentreY = s16(cy);
        } else if (group < kGroups) {
            if (!isPicture(group, index)) return;
            PictureRecord& r = picture(group, index);
            r.scaleX = sx, r.scaleY = sy;
            r.scaleAskedX = static_cast<int32_t>(std::lround(sx * 100.0f)), r.scaleAskedY = static_cast<int32_t>(std::lround(sy * 100.0f));
        }
    }
    if (!shown) return;
    // There and back it has no centre, no delay and no curve, whatever the script gives (0x48e67f).
    if (thereAndBack != 0) screen.scale(group, index, frames, sx, sy, thereAndBack, 0, 0, 0, 0, 0, false, kUnset);
    else screen.scale(group, index, frames, sx, sy, 0, mode, cx, cy, startDelay, easing, false, kUnset);
}

// 0x48e940
void ScriptCommands::EarlyScene::arc(int group, int index, int frames, int from, int to, float rx, float ry, int mode) {
    float wayX = cosine(to) * rx - cosine(from) * rx, wayY = sine(from) * ry - sine(to) * ry;
    const auto further = [](float v) { return v < 0.0f ? v - 0.001f : v > 0.0f ? v + 0.001f : v; };
    wayX = further(wayX), wayY = further(wayY);
    // Half the way on the screen, on the side of its radius.
    float halfX = 0.0f, halfY = 0.0f;
    const auto go = [&](auto& px, auto& py) {
        const auto x0 = static_cast<int>(px), y0 = static_cast<int>(py);
        const int16_t x1 = s16(x0 + static_cast<int>(wayX)), y1 = s16(y0 + static_cast<int>(wayY));
        px = x1, py = y1;
        halfX = std::fabs(static_cast<float>(x(x1) - x(x0)) * 0.5f), halfY = std::fabs(static_cast<float>(y(y1) - y(y0)) * 0.5f);
        if (rx < 0.0f) halfX = -halfX;
        if (ry < 0.0f) halfY = -halfY;
    };
    if (group < 0) {
        if (!isLayer(index)) return;
        LayerRecord& r = layer(index);
        go(r.x, r.y);
    } else if (group < kGroups) {
        if (!isPicture(group, index)) return;
        PictureRecord& r = picture(group, index);
        go(r.x[0], r.y[0]);
    }
    if (!shown) return;
    const auto quarter = [](int degrees) { return degrees == 0 || degrees == 90 || degrees == 180 || degrees == 270; };
    const bool bothRadii = rx != 0.0f && ry != 0.0f;
    if (bothRadii && halfX == 0.0f && halfY != 0.0f) {
        rx = wide(rx), ry = halfY;
    } else if (bothRadii && halfX != 0.0f && halfY == 0.0f) {
        rx = halfX, ry = high(ry);
    } else if (quarter(from) && quarter(to)) {
        // Without a way the radius stays as the script has it, in its own pixels (exe slip).
        if (rx != 0.0f && halfX != 0.0f) rx = halfX * 2.0f;
        if (ry != 0.0f && halfY != 0.0f) ry = halfY * 2.0f;
    } else {
        rx = wide(rx), ry = high(ry);
    }
    screen.arc(group, index, frames, from, to, rx, ry, mode);
}

// 0x48edb0. No record: a shake is over when a save is loaded. `now` begins it in the middle of a transition.
void ScriptCommands::EarlyScene::shake(int group, int index, int length, int swings, int px, int py, int now) {
    if (group >= 0 && group < kGroups && (!isPicture(group, index) || picture(group, index).picture == 0)) return;
    if (shown) screen.shake(group, index, length, swings, wide(static_cast<float>(px)), high(static_cast<float>(py)), now, 0.0f, 0, 0, true, 0);
}

// 0x48f000. The record of a picture gets the kind of a shake (exe slip), so that a loaded game shakes otherwise.
void ScriptCommands::EarlyScene::shakeList(int group, int index, bool forEver, int list) {
    if (forEver) {
        if (group < 0) {
            if (!isLayer(index)) return;
            LayerRecord& r = layer(index);
            r.motion[0].kind = kShakeList, r.motion[0].frames = static_cast<uint16_t>(list);
        } else if (isPicture(group, index)) {
            PictureRecord& r = picture(group, index);
            auto& m = r.motion[static_cast<size_t>(freeEntry(r))];
            m.kind = kShake, m.frames = static_cast<uint16_t>(list);
        }
    }
    if (shown) screen.shakeList(group, index, forEver, list, 0);
}

// 0x48f2c0. In time the record has what is still to come from the start, more than a whole turn if need be.
void ScriptCommands::EarlyScene::rotate(int group, int index, int frames, int dx, int dy, int dz) {
    const auto whole = [](int v) { return s16(v % 360); };
    if (group < 0) {
        if (!isLayer(index)) return;
        LayerRecord& r = layer(index);
        if (frames == 0) {
            r.turn = {whole(r.turn[0] + dx), whole(r.turn[1] - dy), whole(r.turn[2] + dz)};
            if (shown) screen.rotate(group, index, 0, r.turn[0], r.turn[1], r.turn[2]);
            return;
        }
        if (shown) screen.rotate(group, index, frames, dx, dy, dz);
        for (int16_t& v : r.turn) v = whole(v);
        r.turn = {s16(r.turn[0] + dx), s16(r.turn[1] - dy), s16(r.turn[2] + dz)};
        return;
    }
    if (index < 0 || index > 9) return;
    PictureRecord* r = isPicture(group, index) ? &picture(group, index) : nullptr;
    if (frames == 0) {
        if (r) r->turn = s16(r->turn + dz);
        if (shown) screen.rotate(group, index, 0, 0, 0, r ? r->turn : dz);
        return;
    }
    if (shown) screen.rotate(group, index, frames, dx, dy, dz);
    if (r) r->turn = s16(whole(r->turn) + dz);
}

// 0x48f500. Of a swing without an end the record has the third angle alone.
void ScriptCommands::EarlyScene::pend(int group, int index, int frames, int count, int dx, int dy, int dz, int keep) {
    if (count < 1) {
        if (!isLayer(index)) return;
        LayerRecord& r = layer(index);
        r.motion[0].kind = static_cast<uint16_t>(keep != 0 ? kPend + 1 : kPend);
        r.motion[0].frames = static_cast<uint16_t>(frames), r.motion[0].x = s16(dz);
    }
    if (shown && group < 0) screen.pend(group, index, frames, count, dx, dy, dz, keep);
}

// 0x4900b0
void ScriptCommands::EarlyScene::base(int group, int index, int px, int py) {
    if (group >= 0 || !isLayer(index)) return;
    LayerRecord& r = layer(index);
    r.baseX = s16(px), r.baseY = s16(py);
    if (shown) screen.layer(index).asked.baseX = x(px), screen.layer(index).asked.baseY = y(py);
}

// 0x48f590. `index` below 0: all of them.
void ScriptCommands::EarlyScene::moveForEver(int group, int index, int frames, int px, int py, int pause) {
    const auto keep = [&](auto& r) {
        auto& m = r.motion[static_cast<size_t>(freeEntry(r))];
        m.kind = kMove, m.frames = static_cast<uint16_t>(frames);
        m.x = s16(px), m.y = s16(py), m.a = s16(pause);
    };
    if (index > (group < 0 ? 31 : 9)) {
        if (group < 0) return;
    } else if (group < 0) {
        for (int i = index < 0 ? 0 : index; i < (index < 0 ? 32 : index + 1); ++i) keep(layer(i));
    } else {
        for (int i = index < 0 ? 0 : index; i < (index < 0 ? 10 : index + 1); ++i) {
            if (isPicture(group, i)) keep(picture(group, i));
        }
    }
    if (shown && index <= (group < 0 ? 31 : 9)) screen.moveForEver(group, index, frames, x(px), y(py), pause);
}

// 0x48f860
void ScriptCommands::EarlyScene::arcForEver(int group, int index, int frames, int from, int to, float rx, float ry) {
    int slot = 0;
    if (index >= 0) {
        if (index > (group < 0 ? 31 : 9)) return;
        const int px = static_cast<int>(rx), py = static_cast<int>(ry);
        if (group < 0) {
            LayerRecord& r = layer(index);
            keepMotion(r, freeEntry(r), kArc, frames, px, py, from, to);
        } else if (isPicture(group, index)) {
            PictureRecord& r = picture(group, index);
            slot = freeEntry(r);
            keepMotion(r, slot, kArc, frames, px, py, from, to);
        }
    }
    if (shown) screen.arcForEver(group, index, frames, from, to, wide(rx), high(ry), slot, 0);
}

// 0x48fa30
void ScriptCommands::EarlyScene::rotateForEver(int group, int index, int frames) {
    if (group < 0) {
        for (int i = 0; i < 32; ++i) {
            if (index < 0 || i == index) layer(i).spinFrames = s16(frames);
        }
    }
    if (shown) screen.rotateForEver(group, index, frames);
}

// 0x48ee50
void ScriptCommands::EarlyScene::shakeForEver(int group, int index, int length, int swings, int px, int py, int pause) {
    int slot = 0;
    if (group < 0) {
        if (!isLayer(index)) return;  // the exe has no test for it
        keepMotion(layer(index), 0, kShake, length, px, py, swings, pause);
    } else if (group < kGroups) {
        if (!isPicture(group, index) || picture(group, index).picture == 0) return;
        PictureRecord& r = picture(group, index);
        slot = freeEntry(r);
        keepMotion(r, slot, kShake, length, px, py, swings, pause);
    }
    if (shown) screen.shakeForEver(group, index, length, swings, wide(static_cast<float>(px)), high(static_cast<float>(py)), pause, 0.0f, 0, slot);
}

// 0x48fc20
void ScriptCommands::EarlyScene::fadeForEver(int group, int index, int frames, int from, int to, int pause) {
    const auto keep = [&](auto& r) {
        auto& m = r.motion[static_cast<size_t>(freeEntry(r))];
        m.kind = kFade, m.frames = static_cast<uint16_t>(frames);
        m.x = s16(pause), m.a = s16(from), m.b = s16(to);
    };
    if (group < 0) {
        if (!isLayer(index)) return;
        keep(layer(index));
    } else if (isPicture(group, index)) {
        keep(picture(group, index));
    }
    if (shown) screen.fadeForEver(group, index, frames, from, to, pause);
}

// 0x48ffd0
void ScriptCommands::EarlyScene::scissor(int group, int index, int px, int py, int width, int height) {
    if (group >= 0) return;
    for (int i = 0; i < 32; ++i) {
        if (index < 0 || i == index) layer(i).scissor = {s16(px), s16(py), s16(width), s16(height)};
    }
    // In the script's pixels: the layer turns them into the screen's when it draws.
    if (shown && index < 32) screen.scissor(group, index, px, py, width, height, 0);
}

// 0x48fab0
void ScriptCommands::EarlyScene::delay(int group, int index, int frames) {
    if (group < 0) return;
    if (isPicture(group, index)) picture(group, index).delay = s16(frames);
    if (shown) screen.picture(group, index).asked.delay = s16(frames);
}

// 0x48fb20
void ScriptCommands::EarlyScene::raster(int group, int index, int on, int amplitude, int length, int period) {
    if (group < 0 || index < 0 || index > 9) return;
    if (isPicture(group, index)) {
        PictureRecord& r = picture(group, index);
        auto& m = r.motion[static_cast<size_t>(freeEntry(r))];
        m.kind = kRaster, m.frames = static_cast<uint16_t>(length);
        m.x = s16(on), m.a = s16(amplitude), m.b = s16(period);
    }
    if (!shown) return;
    auto& asked = screen.picture(group, index).asked.raster;
    // 0 means that nothing was asked for, so rows are put straight again by STOP alone; of the rest the low byte counts (exe slips).
    asked.on = s16(on) == 0 ? int16_t{-1} : static_cast<int16_t>((on & 0xff) != 0);
    asked.period = s16(period), asked.waveLength = s16(x(length));
    asked.amplitude = static_cast<float>(amplitude);
}

// 0x48ff50
void ScriptCommands::EarlyScene::tone(int group, int index, float r, float g, float b) {
    if (group < 0 || index < 0 || index > 9) return;
    const auto byte = [](float v) { return static_cast<uint8_t>(std::lround(v * 255.0f)); };
    if (isPicture(group, index)) picture(group, index).tint = {byte(r), byte(g), byte(b)};
    if (shown) screen.tone(group, index, byte(r), byte(g), byte(b));
}

// 0x490220: layers only
void ScriptCommands::EarlyScene::swing(int group, int index, int periods, int a, int b, int d, int e, int withSine) {
    if (group >= 0 || !isLayer(index)) return;
    LayerRecord& r = layer(index);
    keepMotion(r, freeEntry(r), withSine != 0 ? kSwing + 1 : kSwing, periods, a, b, d, e);
    if (shown) screen.swingForEver(index, periods, a, d, withSine);
}

// 0x490310: during a jump, too
void ScriptCommands::EarlyScene::blendMode(int group, int index, int mode) {
    if (group < 0 || index < 0 || index > 9) return;
    if (isPicture(group, index)) picture(group, index).blend = static_cast<uint8_t>(mode);
    if (!c.recordsOnly) screen.picture(group, index).asked.mode = static_cast<int8_t>(mode);
}

// 0x490150. What is asked of the layer's INIT is the low byte of the new width (exe slip: none for a width of 256).
void ScriptCommands::EarlyScene::size(int group, int index, int width, int height) {
    if (group >= 0 || !isLayer(index)) return;
    LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
    r.resetLook();
    r.used = true;
    r.width = s16(width), r.height = s16(height);
    if (!shown) return;
    auto& asked = screen.layer(index).asked;
    asked.init = static_cast<uint8_t>(x(width)) != 0;
    asked.width = x(width), asked.height = y(height);
}

// 0x48fd70: pictures only. Once: the record has the place where the path ends.
void ScriptCommands::EarlyScene::spline(int group, int index, int forEver, int path) {
    if (group < 0 || index < 0 || index > 9) return;
    if (isPicture(group, index)) {
        PictureRecord& r = picture(group, index);
        if (forEver == 0) {
            if (const auto list = engine.images->splines.find(path); list != engine.images->splines.end()) {
                for (const SplineEntry& entry : list->second) {
                    if (entry.frames == 0) break;
                    r.x[0] = s16(entry.x), r.y[0] = s16(entry.y);
                }
            }
        } else {
            auto& m = r.motion[static_cast<size_t>(freeEntry(r))];
            m.kind = kSpline, m.frames = static_cast<uint16_t>(path);
        }
    }
    if (!shown) return;
    auto& asked = screen.picture(group, index).asked;
    asked.path = s16(path), asked.pathLoop = static_cast<int8_t>(forEver);
}

// 0x490350: during a jump, too; the first ten layers
void ScriptCommands::EarlyScene::display(int group, int index, int on) {
    if (group >= 0 || index < 0 || index > 9) return;
    layer(index).shown = on != 0;
    if (!c.recordsOnly) screen.layer(index).asked.visible = static_cast<int8_t>(on);
}

// MASK, in the switch 0x48a270: kept, and read by nobody who was found.
void ScriptCommands::EarlyScene::mask(int group, int index, int value) {
    if (isPicture(group, index)) picture(group, index).maskGroup = static_cast<uint8_t>(value & 15);
}

// 0x4903a0. One without an end is kept; the others are only for who sees them now.
void ScriptCommands::EarlyScene::quake(int group, int index, int type, int frames, int amount, int direction, int runs, int fadeRuns) {
    if (index < 0 || index > (group < 0 ? 31 : 9)) return;
    if (runs == 0 && fadeRuns == 0) {
        const auto keep = [&](auto& r) {
            auto& m = r.motion[static_cast<size_t>(freeEntry(r))];
            m.kind = kQuake, m.frames = static_cast<uint16_t>(frames);
            m.x = s16(type), m.y = s16(amount), m.a = s16(direction);
        };
        if (group < 0) keep(layer(index));
        else if (isPicture(group, index)) keep(picture(group, index));
    } else if (commands.script().mayShorten()) {
        return;
    }
    if (!shown) return;
    Shake& shake = group < 0 ? screen.layer(index).shake[0] : screen.picture(group, index).shake[0];
    shake.setQuake(engine.motionRules, type, frames, static_cast<float>(amount) / 10.0f, direction, runs, fadeRuns, 0.0f);
}

}  // namespace nyan::luca
