#include "nyan/luca/tasks/script.hpp"

// cScript: the second half of Script::showRecords(), Kanon.exe 0x1401fbe30 (CARTAGRA.exe 0x140260ce0, LUNARiA.exe
// 0x1401f8f90, AIR.exe 0x140201bb0), from 0x1401fe838 to its end, and Script::findPlace(), 0x140189fc0. The first half
// (showRecords() itself, script_state.cpp) calls the three parts in the order they stand here. Read in Kanon.exe and compared
// with the other three; what differs is in RecordForm and ScriptRules. Not checked in LOOPERS.exe, not checked in
// SummerPocketsRB.exe.

#include <algorithm>
#include <bit>
#include <memory>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {

// A motion's kind without what stands above it (the slot of a MOVE or SCALE, the wave of a shake): the exe asks the low
// five bits everywhere in this function.
int kindOf(uint16_t kind) { return kind & 0x1f; }
// What stands above them, with the sign of the 16 bits (sar).
int aboveKind(uint16_t kind) { return static_cast<int16_t>(kind) >> 5; }

// Kanon.exe 0x14020b780 with slot 0 (the other slots lie behind the one a picture has): no custom move is asked for.
void askNoCustomMove(ImageLayer& object, int slot) {
    CustomRequest& asked = object.askedCustomAt(slot);
    asked.id = 0;
    asked.move.reset();
    asked.waited = false;
    asked.flag6 = asked.flag7 = false;
    asked.data = 0;
    asked.more = {};
    asked.text.clear();
}
// The three words behind the first one that KOUSAI_TOSHI.exe's records have.
std::array<int32_t, 3> moreOf(const CustomMoveRecord& r, bool two) {
    if (!two) return {};
    return {static_cast<int32_t>(r.data >> 32), static_cast<int32_t>(r.more), static_cast<int32_t>(r.more >> 32)};
}
bool runsWith(const CustomMoveState& live, const CustomMoveRecord& r, bool two) {
    return live.id == static_cast<int16_t>(r.id) && live.data == static_cast<int32_t>(r.data) && (!two || live.more == moreOf(r, two));
}

// The levels of SATURATION and CONTRAST as a picture is asked for them: cvttss2si, then cut to 0..255 (0x1401ff3a0 on).
int level(float v) { return std::clamp(static_cast<int>(v), 0, 255); }

}  // namespace

// The same for a layer: 0x14020b780(layer, 0) for one that is to end.
void Script::showLayerCustom(int index, const LayerRecord& r) {
    Layer& layer = engine_.screen().layer(index);
    const bool two = mainContext.records.form().twoCustomMoves;
    for (int slot = 0; slot < (two ? 2 : 1); ++slot) {
        const CustomMoveRecord& custom = slot == 0 ? r.custom : r.custom2;
        if (custom.id == 0) {
            if (layer.customAt(slot).id != 0) askNoCustomMove(layer, slot);
        } else if (!runsWith(layer.customAt(slot), custom, two)) {
            const int64_t data = two ? static_cast<int64_t>(custom.data) : static_cast<int32_t>(custom.data);
            commands_.customMove(mainContext, -1, index, static_cast<int16_t>(custom.id), data, false, true, slot, moreOf(custom, two));
        }
    }
}

// Kanon.exe 0x1401fe838 to 0x1401ffa55, inside 0x1401fbe30: the body of the second loop over the pictures from the test in
// front of the scale on, for a record that has a picture. (What comes before it, the source, the order and the alpha from
// 0x1401fe739 on, is showRecords()' own.) Everything is asked of the picture for the next DRAW, as the commands would ask it.
void Script::showPictureRest(int group, int index) {
    Screen& screen = engine_.screen();
    const PictureRecord& r = mainContext.records.picture(group, index);
    Image& image = screen.picture(group, index);
    ImageWorld& world = *engine_.images;

    // The scale (0x1401fe83a): not when the picture stays, a kept scale runs and goes to what the record says.
    const bool centre = mainContext.records.form().keepsScaleCentre;  // CARTAGRA.exe, LUNARiA.exe: the centre counts, too
    const Zoom& zoom = image.scale;
    if ((image.picture != r.picture && !image.asked.update) || (zoom.frames == 0.0f && zoom.quake == 0.0f && zoom.breath == 0.0f) ||
        zoom.keep == 0 || zoom.to.x != r.scaleX || zoom.to.y != r.scaleY ||
        (centre && (zoom.to.centreX != static_cast<float>(r.scaleCentreX) || zoom.to.centreY != static_cast<float>(r.scaleCentreY)))) {
        image.asked.zoom.centreMode = static_cast<int16_t>(world.rules.zoomCentre(r.centreMode));  // +0xfb0
        image.asked.zoom.x = r.scaleX;               // +0xfb4
        image.asked.zoom.y = r.scaleY;
        for (const PictureMotion& m : r.motion) {
            const int cx = static_cast<int>(m.a), cy = static_cast<int>(m.b);
            if (kindOf(m.kind) == 5) {
                // SCALE mode 2, breathing for ever: 0x140124120 written out, with "keep" 2.
                image.askZoom(static_cast<int16_t>(m.frames), m.x, m.y, 2, cx, cy, 0, static_cast<int8_t>(aboveKind(m.kind)), kUnset);
            } else if (kindOf(m.kind) == 6) {
                // SCALE mode 3, there and back for ever. One that runs already between the same two sizes goes on.
                if (zoom.keep == 3 && zoom.from.x == r.scaleX && zoom.from.y == r.scaleY && zoom.to.x == m.x && zoom.to.y == m.y) {
                    image.asked.zoom.x = image.asked.zoom.y = -1.0f;
                } else {
                    // The record's size at once, then the movement (0x1401fece8, 0x1401fed9c).
                    image.askZoom(0, r.scaleX, r.scaleY, 0, cx, cy, 0, aboveKind(m.kind), kUnset);
                    image.askZoom(static_cast<int16_t>(m.frames), m.x, m.y, 3, cx, cy, 0, aboveKind(m.kind), kUnset);
                }
            }
        }
        if (centre) {  // behind the movements: LUNARiA.exe 0x1401fc493, CARTAGRA.exe 0x1402646b1; in the screen's pixels
            image.asked.zoom.centreX = static_cast<float>(world.toScreenX(static_cast<int>(r.scaleCentreX)));
            image.asked.zoom.centreY = static_cast<float>(world.toScreenY(static_cast<int>(r.scaleCentreY)));
        }
    }

    image.asked.turn[2] = r.turn;                    // +0x1004 (0x1401ff23c)
    image.asked.flip = static_cast<int8_t>(r.flip);  // +0xf5b
    image.asked.toneAsked = true;                    // +0x108c
    image.asked.tone = r.tone;                       // +0x1014
    image.asked.mode = static_cast<int8_t>(r.blend);  // +0x108d
    image.asked.delay = r.delay;                     // +0x1086
    screen.mask(group, index, r.maskGroup, r.maskKind ? 1 : 0);  // 0x1401f5670
    image.asked.shown = r.shown ? 1 : 0;             // +0x1095
    image.asked.sepia = r.sepia;                     // +0x1096
    image.asked.negative = r.negative ? 1 : 0;       // +0x1090
    // As SATURATION and CONTRAST ask it (0x1401f5a90, 0x1401f5b30), without the cut to 16 bits.
    image.asked.saturation = level(halfToFloat(r.saturation) * 128.0f);          // +0x10c0
    image.asked.contrast = level(halfToFloat(r.contrast) * 127.0f + 128.0f);     // +0x10c4
    image.asked.curve = r.curve;                     // +0x1093
    image.asked.levelColor = static_cast<uint32_t>(r.level[0]) | static_cast<uint32_t>(r.level[1]) << 8 |
                             static_cast<uint32_t>(r.level[2]) << 16 | static_cast<uint32_t>(r.level[3]) << 24;  // +0x10b8
    image.asked.level = true;                        // +0x108f

    // The custom move (0x1401ff4a5). One that runs already with the same number and data: the picture only counts as
    // updated (+0xfad).
    const bool two = mainContext.records.form().twoCustomMoves;
    for (int slot = 0; slot < (two ? 2 : 1); ++slot) {
        const CustomMoveRecord& custom = slot == 0 ? r.custom : r.custom2;
        const int64_t data = mainContext.records.form().wideCustomMoves ? static_cast<int64_t>(custom.data) : static_cast<int32_t>(custom.data);
        if (custom.id == 0) {
            if (image.customAt(slot).id != 0) askNoCustomMove(image, slot);
        } else if (runsWith(image.customAt(slot), custom, two)) {
            image.asked.update = true;
        } else {
            commands_.customMove(mainContext, group, index, custom.id, data, false, true, slot, moreOf(custom, two));  // 0x1402f8890
        }
    }

    image.asked.clip = r.scissor;  // +0x1618

    // MCSHAKE of either slot, or none (0x1401ff59b). The sizes go from the script's pixels to the screen's as fractions:
    // (a * W) / the script's width, without cutting.
    for (int slot = 0; slot < 2; ++slot) {
        const PictureMotion& m = r.motion[static_cast<size_t>(slot)];
        if (kindOf(m.kind) == 7) {
            const float x = (m.a * static_cast<float>(world.width())) / static_cast<float>(static_cast<int16_t>(world.scriptWidth));
            const float y = (m.b * static_cast<float>(world.height())) / static_cast<float>(static_cast<int16_t>(world.scriptHeight));
            screen.shakeForEver(group, index, static_cast<int16_t>(m.frames), static_cast<int16_t>(static_cast<int>(m.x)),
                                x, y, static_cast<int16_t>(static_cast<int>(m.y)), 0.0f,
                                static_cast<int16_t>(aboveKind(m.kind)), slot);
        } else {
            screen.endShakeForEver(group, index, slot);
        }
    }

    // RASTER (0x1401ff7ab): the first of the two motions that is one; none puts it off and starts its clock anew.
    {
        const PictureMotion* found = nullptr;
        for (const PictureMotion& m : r.motion)
            if (kindOf(m.kind) == 11) {
                found = &m;
                break;
            }
        if (found)
            image.setRaster(static_cast<uint8_t>(static_cast<int>(found->a)) != 0, found->x, static_cast<int16_t>(found->frames),
                            static_cast<int16_t>(static_cast<int>(found->y)), false);
        else
            image.setRaster(false, 0.0f, 0, 0, true);
    }
    // MCFADE (0x1401ff85b).
    {
        const PictureMotion* found = nullptr;
        for (const PictureMotion& m : r.motion)
            if (kindOf(m.kind) == 8) {
                found = &m;
                break;
            }
        if (found) image.setWave(found->frames, static_cast<int>(found->x), static_cast<int>(found->y), static_cast<int>(found->a));
        else image.setWave(0, 0, 0, 0);
    }
    // SPLINE for ever (0x1401ff900): the path it is on already goes on; none ends it.
    {
        const PictureMotion* found = nullptr;
        for (const PictureMotion& m : r.motion)
            if (kindOf(m.kind) == 12) {
                found = &m;
                break;
            }
        if (!found) {
            image.path.reset(0.0f, 0.0f);  // 0x140159570
        } else if (image.path.list != found->frames) {
            image.asked.pathLoop = 1;                                   // +0x1094
            image.asked.path = static_cast<int16_t>(found->frames);     // +0x1098
        }
    }
    // The second page (kind 17; 0x1401ff9b1). The exe hands the frames over as a whole number in r8d, and 0x140124270 puts
    // those bits into the float it keeps (+0x1418): kept as it is. Its answer (the file is not there yet) is not looked at.
    {
        const PictureMotion* found = nullptr;
        for (const PictureMotion& m : r.motion)
            if (kindOf(m.kind) == 17) {
                found = &m;
                break;
            }
        if (found) image.askPages(static_cast<int>(found->x), std::bit_cast<float>(static_cast<uint32_t>(found->frames)));
        else image.askPages(0, 0.0f);
    }
    image.asked.flag1288 = r.scrolls ? 1 : 0;  // +0x1289, record +0x84 bit 2
}

// Kanon.exe 0x1401ffa5a to 0x140200cc0, inside 0x1401fbe30: the third loop over the pictures. For every record with a
// picture: its turn, the move that starts again and again, MOVE's kinds 30 to 39, the two arcs, the picture it hangs on
// and its list of shakes. What runs already as the record says is left alone. Not everything: the faces alone.
void Script::showMotions(bool everything) {
    Screen& screen = engine_.screen();
    ImageWorld& world = *engine_.images;
    const int groups = mainContext.records.form().groups;  // Kanon.exe: 9, the faces are the last
    for (int group = 0; group < groups; ++group) {
        if (!everything && group < groups - 1) continue;
        for (int index = 0; index < engine_.screen().perGroup(); ++index) {
            const PictureRecord& r = mainContext.records.picture(group, index);
            if (r.picture == 0) continue;
            Image& image = screen.picture(group, index);
            const PictureMotion& m0 = r.motion[0];
            const PictureMotion& m1 = r.motion[1];

            screen.rotate(group, index, 0, 0, 0, r.turn);  // 0x1401ffb4f

            // A move that starts again and again (kind 1), of slot 0 or 1 (0x1401ffb54).
            bool again = false;
            if (kindOf(m0.kind) == 1) {
                const Move& mv = image.move[0];
                if (mv.fromX == static_cast<float>(recordX(group, index, static_cast<int>(r.x[0]))) &&
                    mv.fromY == static_cast<float>(recordY(group, index, static_cast<int>(r.y[0]))) &&
                    mv.toX == static_cast<float>(recordX(group, index, static_cast<int>(m0.a))) &&
                    mv.toY == static_cast<float>(recordY(group, index, static_cast<int>(m0.b)))) {
                    image.asked.x[0] = image.asked.y[0] = kUnset;  // it runs already: the place is not asked for again
                } else {
                    askPosition(group, index, 0);
                    const float y = static_cast<float>(world.toScreenY(m0.b)), x = static_cast<float>(world.toScreenX(m0.a));
                    image.askMoveAgain(static_cast<int16_t>(m0.frames), x, y, static_cast<int8_t>(static_cast<int>(m0.x)));  // 0x140123860
                }
                again = true;
            } else if (kindOf(m1.kind) == 1) {
                // The second motion: slot 1's move and place are looked at, but against the first motion's goal (record +0x00,
                // +0x04: exe slip, 0x1401ffdf1), and the place asked for anew is slot 0's.
                const Move& mv = image.move[1];
                if (mv.fromX == static_cast<float>(recordX(group, index, static_cast<int>(r.x[1]))) &&
                    mv.fromY == static_cast<float>(recordY(group, index, static_cast<int>(r.y[1]))) &&
                    mv.toX == static_cast<float>(recordX(group, index, static_cast<int>(m0.a))) &&
                    mv.toY == static_cast<float>(recordY(group, index, static_cast<int>(m0.b)))) {
                    image.asked.x[1] = image.asked.y[1] = kUnset;
                } else {
                    askPosition(group, index, 0);
                    const float y = static_cast<float>(world.toScreenY(m1.b)), x = static_cast<float>(world.toScreenX(m1.a));
                    image.askMoveAgain(static_cast<int16_t>(m1.frames), x, y, static_cast<int8_t>(static_cast<int>(m1.x)));
                }
                again = true;
            }

            // MOVE's kinds 30 to 39 (kind 2, the slot above it; 0x1401fff1a, the second motion's 0x140200334). The move's
            // kind is the motion's x, its delay the motion's y, which goes through the same sum as a place's y (exe).
            const auto askKept = [&](const PictureMotion& m, bool second) {
                const size_t slot = static_cast<size_t>(aboveKind(m.kind));
                // The exe goes on behind its arrays for a slot it doesn't have.
                if (slot >= image.move.size() || slot >= r.x.size()) fail("Luca System: a record's move has no such slot");
                const Move& mv = image.move[slot];
                // The second motion's test takes the place's y through the sum for x (exe slip, 0x140200419).
                const int fromY = second ? recordX(group, index, static_cast<int>(r.y[slot])) : recordY(group, index, static_cast<int>(r.y[slot]));
                if (mv.fromX == static_cast<float>(recordX(group, index, static_cast<int>(r.x[slot]))) && mv.fromY == static_cast<float>(fromY) &&
                    mv.toX == static_cast<float>(recordX(group, index, static_cast<int>(m.a))) &&
                    mv.toY == static_cast<float>(recordY(group, index, static_cast<int>(m.b)))) {
                    image.asked.x[slot] = image.asked.y[slot] = kUnset;
                    return;
                }
                MoveRequest& asked = image.askedMove[slot];
                asked.kind = static_cast<int16_t>(static_cast<int>(m.x));                             // +0xbe6
                asked.frames = static_cast<float>(m.frames);                                          // +0xbe0
                asked.x = static_cast<float>(recordX(group, index, static_cast<int>(m.a)));            // +0xbc8
                asked.y = static_cast<float>(recordY(group, index, static_cast<int>(m.b)));            // +0xbcc
                asked.delay = static_cast<float>(recordY(group, index, static_cast<int>(m.y)));        // +0xbe8
            };
            if (kindOf(m0.kind) == 2) askKept(m0, false);
            else if (kindOf(m1.kind) == 2) askKept(m1, true);
            else if (!again) image.askMoveAgain(0, 0.0f, 0.0f, 0);  // 0x1402005e0: no move that starts again

            // The arcs (0x1402001b6, 0x14020077f). Both slots ask the FIRST motion's kind, as a whole number: 3 = for ever,
            // 4 = ARC's mode 3; slot 1 then takes the second motion's values (exe).
            for (int slot = 0; slot < 2; ++slot) {
                const PictureMotion& m = r.motion[static_cast<size_t>(slot)];
                const Arc& arc = image.arc[static_cast<size_t>(slot)];
                const bool same = arc.frames == static_cast<int>(m.frames) && arc.from == m.x && arc.to == m.y && arc.radiusX == m.a &&
                                  arc.radiusY == m.b;
                if (m0.kind == 3) {
                    if (arc.forEver && same) continue;
                    const float ry = static_cast<float>(world.toScreenY(m.b)), rx = static_cast<float>(world.toScreenX(m.a));
                    image.askEndlessArc(static_cast<int16_t>(m.frames), static_cast<int>(m.x), static_cast<int>(m.y), rx, ry, slot, 0);  // 0x1401238c0
                } else if (m0.kind == 4) {
                    if (!arc.forEver && arc.keep == 3 && same) continue;
                    const float ry = static_cast<float>(world.toScreenY(m.b)), rx = static_cast<float>(world.toScreenX(m.a));
                    image.askArc(static_cast<int16_t>(m.frames), static_cast<int>(m.x), static_cast<int>(m.y), rx, ry, slot, 3);  // 0x140123410
                } else {
                    image.askArc(0, 0, 0, 0.0f, 0.0f, slot, 0);
                }
            }

            // The picture it hangs on (record +0x78, group 1 to the one before the faces: 7 in Kanon.exe and CARTAGRA.exe, 8 in
            // LUNARiA.exe and AIR.exe): the one of the same number in that group, or, if that has no picture, the one before it
            // (0x1402008f3). 0x14020b6b0: with all its parts, without its shakes. A number below 0 would read in front of the
            // exe's arrays; here records.picture() refuses it.
            if (r.mask != 0 && r.mask < groups - 1) {
                Image* other = nullptr;
                if (mainContext.records.picture(r.mask, index).picture != 0) other = &screen.picture(r.mask, index);
                else if (index != 0 && mainContext.records.picture(r.mask, index - 1).picture != 0) other = &screen.picture(r.mask, index - 1);
                if (other) {
                    image.asked.linked = other;       // +0x15f8
                    image.asked.linkedSlot = -1;      // +0x15f0
                    image.asked.linkedShakes = false;  // +0x1605
                }
            }

            // SHAKELIST for ever (kind 16, the first motion alone; 0x140200c07).
            if (m0.kind == 16) screen.shakeList(group, index, true, m0.frames, 0);
        }
    }
}

// Kanon.exe 0x140200c9e to 0x1402015ec, inside 0x1401fbe30: the layers once more, for the moves that never end; then every
// layer that something is asked of takes it, and the scene is committed. Only when everything is shown.
void Script::showLayerMotions() {
    Screen& screen = engine_.screen();
    ImageWorld& world = *engine_.images;
    for (int index = 0; index < 32; ++index) {
        const LayerRecord& r = mainContext.records.layers[static_cast<size_t>(index)];
        Layer& layer = screen.layer(index);
        const LayerMotion& m0 = r.motion[0];
        const LayerMotion& m1 = r.motion[1];

        // The arcs (0x140200cd0, 0x140200ef8). Here each slot asks its own motion's kind; but whether slot 1's arc runs
        // already is asked with the first motion's numbers (exe slip, 0x140200f1d and 0x140201014).
        const auto arcOf = [&](const LayerMotion& m, int slot) {
            const Arc& arc = layer.arc[static_cast<size_t>(slot)];
            const int kind = kindOf(m.kind);
            if (kind != 3 && kind != 4) {
                layer.askEndlessArc(0, 0, 0, 0.0f, 0.0f, slot);
                return;
            }
            // For kind 4 the exe asks for "for ever" and mode 3 together, which no arc is (0x140200dda): it always starts anew.
            if (arc.forEver && (kind == 3 || arc.keep == 3) && arc.frames == static_cast<int16_t>(m0.frames) && arc.from == m0.x &&
                arc.to == m0.y && arc.radiusX == static_cast<float>(m0.a) && arc.radiusY == static_cast<float>(m0.b))
                return;
            const float ry = static_cast<float>(world.toScreenY(static_cast<int>(m.b)));
            const float rx = static_cast<float>(world.toScreenX(static_cast<int>(m.a)));
            const int frames = static_cast<int16_t>(m.frames), from = static_cast<int>(m.x), to = static_cast<int>(m.y);
            if (kind == 3) layer.askEndlessArc(frames, from, to, rx, ry, slot);
            else layer.askArc(frames, from, to, rx, ry, slot, 3);
        };
        arcOf(m0, 0);
        arcOf(m1, 1);

        // MCSHAKE (kind 7) and QUAKE for ever (kind 15), 0x140201122. A second MCSHAKE counts only behind a first one.
        const auto shakeOf = [&](const LayerMotion& m, int slot) {
            screen.shakeForEver(-1, index, static_cast<int16_t>(m.frames), static_cast<int>(m.x), world.partX(m.a), world.partY(m.b),
                                static_cast<int>(m.y), 0.0f, aboveKind(m.kind), slot);
        };
        const auto quakeOf = [&](const LayerMotion& m, unsigned slot) {
            layer.askQuake(m.a, static_cast<int16_t>(m.frames), static_cast<float>(m.b) / 100.0f, static_cast<int>(m.x), 0, 0,
                           m.y / 100.0f, slot);
        };
        if (kindOf(m0.kind) == 7) {
            shakeOf(m0, 0);
            if (kindOf(m1.kind) == 7) shakeOf(m1, 1);
        } else if (m0.kind == 15 || m1.kind == 15) {
            if (m1.kind == 15) quakeOf(m1, 1);
            else layer.shake[1].reset();
            if (m0.kind == 15) quakeOf(m0, 0);
            else layer.shake[0].reset();
        } else {
            screen.endShakeForEver(-1, index, 0);
        }

        // SHAKELIST for ever (0x140201368); -1 ends the one there is.
        screen.shakeList(-1, index, true, m0.kind == 16 ? static_cast<int16_t>(m0.frames) : -1, 0);

        // SCALECOSSIN (0x14020139f): kind 13 with the cosine, 14 with the sine; 13 goes before 14, slot 0 before slot 1. None:
        // asked for with nothing.
        const LayerMotion* swing = m0.kind == 13 ? &m0 : m1.kind == 13 ? &m1 : m0.kind == 14 ? &m0 : m1.kind == 14 ? &m1 : nullptr;
        if (swing) {
            const int both = static_cast<int16_t>(swing->frames);
            layer.askSwing(both >> 8, both & 0xff, static_cast<float>(swing->a) / 100.0f, swing->x / 100.0f, swing->kind == 14 ? 1 : 0);
        } else {
            layer.askSwing(0, 0, 0.0f, 0.0f, 0);
        }

        // PEND about z (0x1402014b5), of the first motion alone: kind 9 for ever, 10 so many times and it stays.
        if (m0.kind == 9) layer.askPend(2, static_cast<int16_t>(m0.frames), -1, static_cast<float>(m0.a), false);
        else if (m0.kind == 10) layer.askPend(2, static_cast<int16_t>(m0.frames), m0.b, static_cast<float>(m0.a), true);
        else layer.askPend(2, 0, 0, 0.0f, false);
    }

    for (int index = 0; index < 32; ++index) {
        Layer& layer = screen.layer(index);
        if (!layer.anythingAsked()) continue;  // 0x1401410f0
        layer.apply();                         // 0x1401413b0
        layer.prepare();                       // 0x14013eef0
    }
    // Not while a loaded place is built up step by step (0x1402015b3), in CARTAGRA.exe not in a jump either.
    if (rebuildStep == 0 && (jumpState == 0 || !rules().showsWithoutDrawInJump))
        commands_.draw(mainContext, 0, 0, -1, -1, -1, -1, false);  // 0x140198630
}

// Kanon.exe 0x140189fc0, CARTAGRA.exe 0x1401ea6a0, LUNARiA.exe 0x140186180, AIR.exe 0x14018b730: the place of a state is looked
// for by the number of its text, since the script may have been changed after the state was made. The script is walked from its
// beginning (behind STARTUP_END), or from `before`, an older state of the same script, one command after the other: no jump is
// followed. What is found goes into `c`: the place, the texts on show, the voice. The exe exchanges the main context's record
// of the read flags (0x1414d1e08) meanwhile; here the flags are looked up by the script's number.
bool Script::findPlace(Context& c, const Context* before, bool onlyIfChanged) {
    Context look(c.machine(), c.rules());  // 0x14015db40
    if (!look.load(c.scriptNumber())) return false;  // 0x14019ee50
    ScriptLibrary& scripts = c.machine().scripts();
    const auto scriptFile = scripts.script(c.scriptNumber());
    const uint64_t fileValue = scriptFile ? scriptFile->fileValue() : 0;  // 0x1400cf9c0 with 11
    const ScriptBuildTimes& times = scripts.buildTimes();  // 0x140b9f660, with a place more than times.size() (0x140b9f668)
    const int32_t buildTime = times.of(c.scriptNumber());
    const bool timeKnown = c.scriptNumber() > 0 && static_cast<size_t>(c.scriptNumber()) <= times.times.size();
    // The exe answers -1 here and 1 at the end; nobody tells the two apart.
    if (onlyIfChanged && timeKnown && c.buildTime == buildTime && !c.placeUnsure && c.fileValue == fileValue) return true;
    // LITBUS_WIN32.exe 0x4887b0 asks every time, and knows nothing of the file.
    const bool early = rules().early;
    if (early && timeKnown && c.buildTime == buildTime && !c.placeUnsure) return true;

    ShownBlock& shown = c.shown;
    int n = 0;  // the text of the block that comes next
    if (before && before->scriptNumber() == c.scriptNumber() && before->textNumber < c.textNumber) {
        if (shown.index != 0) {
            n = std::max(before->shown.index - 1, 0);
            if (n != 0) shown.texts = before->shown.texts;
        }
        look.position = look.next = before->next;
    }
    if (n == 0) c.emptyTexts();
    if (!before && c.textNumber == 0xffff) c.textNumber = shown.numbers.at(static_cast<size_t>(shown.index));

    const auto is = [](int command, Op op) { return command == static_cast<int>(op); };
    const auto placeHere = [&] { c.position = c.next = look.position; };
    // The next text belongs to the same block unless this one has the mark "finish". The 16th is written over.
    const auto textIsOver = [&](const MessageMarks& marks) {
        if (marks.finish) n = 0;
        else if (n + 1 < ShownBlock::kTexts) ++n;
    };
    const bool byNumber = rules().findsTextsByNumber;
    int found = 0;
    for (;;) {
        const int command = look.fetch();  // 0x1401816c0
        OperandReader& in = look.operands();
        if (is(command, Op::MESSAGE)) {
            if (byNumber && c.choice.id != -1) continue;
            int32_t voice = in.u16();
            const ShownText text = look.readTexts();
            const MessageMarks marks = in.messageMarks();  // 0x1401b03b0
            // The state's variables, not those of the walk. The first is cut to 16 bits.
            if (const uint16_t base = static_cast<uint16_t>(c.read(kVarVoiceBase)); base != 0) voice = base + c.read(kVarVoiceOffset);
            if (byNumber) {
                for (int i = 0; i < shown.textsRead; ++i) {
                    if (look.textNumber != shown.numbers.at(static_cast<size_t>(i))) continue;
                    shown.texts.at(static_cast<size_t>(i)) = text;
                    if (i == 0) c.voice = voice;
                    if (c.textNumber == look.textNumber) {
                        if (voice != 0) c.voice = voice;
                        c.voiceLine = look.line;
                        placeHere();
                    }
                    ++found;
                }
                if (found >= shown.textsRead && (shown.textsRead != 0 || rules().noTextEndsSearch)) break;
                continue;
            }
            shown.texts[static_cast<size_t>(n)] = text;
            for (size_t i = static_cast<size_t>(n) + 1; i < shown.texts.size(); ++i) shown.texts[i] = {};
            if (n == 0) c.voice = 0;
            shown.numbers[static_cast<size_t>(n)] = look.textNumber;
            textIsOver(marks);
            if (voice != 0) {
                c.voice = voice;
                c.voiceLine = look.line;
            }
            if (look.textNumber == c.textNumber) {
                placeHere();
                if (c.choice.id == -1) break;
            } else if (c.choice.id == -1 && c.textNumber <= look.textNumber && !marks.cont) {
                // The number is gone: the end of the block that has a later one.
                placeHere();
                break;
            }
        } else if (is(command, Op::LOG_BEGIN)) {
            if (!early) in.s8();  // read and dropped; not in LITBUS_WIN32.exe's
            const int32_t voice = in.u16();
            shown.texts[static_cast<size_t>(n)] = look.readTexts();
            // The number that is looked for, not the line's own (exe, 0x14018af49).
            if (!byNumber) shown.numbers[static_cast<size_t>(n)] = c.textNumber;
            textIsOver(in.messageMarks());
            if (look.textNumber == c.textNumber) {
                if (voice != 0) c.voiceLine = look.line;
                c.voice = voice;
                placeHere();
                if (c.choice.id == -1) break;
            }
        } else if (is(command, Op::LOG_END)) {
            n = 0;
        } else if (is(command, Op::SELECT)) {
            if (shown.what != ShownBlock::kChoice) continue;
            in.i16();
            in.i16();
            const int32_t id = in.i16();
            in.u16();
            if (c.choice.id < 0 || c.choice.id != id) continue;
            shown.texts[0] = look.readTexts();
            placeHere();
            break;
        } else if (is(command, Op::TASK) && !early) {
            if (look.textNumber != c.textNumber) continue;
            if (look.textPending) placeHere();
            if (Task* task = askedTask(look)) task->scriptCommandAhead(c, look);  // 0x1401ae4e0, slot 80
            break;
        } else if (look.textPending && look.textNumber == c.textNumber) {
            placeHere();
            // A script whose last command has the number that is looked for, and no SELECT with the choice's: the exe comes back
            // to the end for ever. No script ends so (END has no number), and here it is over.
            if (c.choice.id == -1 || command < 0) break;
        } else if (command < 0) {
            break;  // the end: the state keeps its place
        }
    }
    c.buildTime = buildTime;
    c.fileValue = fileValue;
    c.placeUnsure = false;
    return true;
}

// Kanon.exe 0x1401ae4e0, CARTAGRA.exe 0x14020ee60: the task that a TASK command names, by its number from 1 on; the number is
// kept in the context. nullptr (and nothing kept) if there is none. A missing number names none.
Task* Script::askedTask(ScriptVm& vm) {
    OperandReader& in = vm.operands();
    const int32_t number = in.i16();
    if (!in.present() || number < 1) return nullptr;
    Task* task = engine_.tasks->byScriptNumber(number);
    if (task) {
        if (Context* context = vm.asContext()) context->taskNumber = number;
    }
    return task;
}

}  // namespace nyan::luca
