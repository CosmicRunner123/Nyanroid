#include "nyan/luca/tasks/script.hpp"

// cScript: the second half of Script::showRecords(), Kanon.exe 0x1401fbe30 (CARTAGRA.exe 0x140260ce0, LUNARiA.exe
// 0x1401f8f90, AIR.exe 0x140201bb0), from 0x1401fe838 to its end, and Script::findPlace(), 0x140189fc0. The first half
// (showRecords() itself, script_state.cpp) calls the three parts in the order they stand here. Read in Kanon.exe; what was compared with the other
// exes is said at each function. Not checked in LOOPERS.exe, not checked in SummerPocketsRB.exe.

#include <algorithm>
#include <bit>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {

// A motion's kind without what stands above it (the slot of a MOVE or SCALE, the wave of a shake): the exe asks the low
// five bits everywhere in this function.
int kindOf(uint16_t kind) { return kind & 0x1f; }
// What stands above them, with the sign of the 16 bits (sar).
int aboveKind(uint16_t kind) { return static_cast<int16_t>(kind) >> 5; }

// Kanon.exe 0x14020b780 with slot 0 (the other slots lie behind the one a picture has): no custom move is asked for.
void askNoCustomMove(ImageLayer& object) {
    CustomRequest& asked = object.askedCustom;
    asked.id = 0;
    asked.move.reset();
    asked.waited = false;
    asked.flag6 = asked.flag7 = false;
    asked.data = 0;
    asked.text.clear();
}

// The levels of SATURATION and CONTRAST as a picture is asked for them: cvttss2si, then cut to 0..255 (0x1401ff3a0 on).
int level(float v) { return std::clamp(static_cast<int>(v), 0, 255); }

}  // namespace

// Kanon.exe 0x1401fe838 to 0x1401ffa55, inside 0x1401fbe30: the body of the second loop over the pictures from the test in
// front of the scale on, for a record that has a picture. (What comes before it, the source, the order and the alpha from
// 0x1401fe739 on, is showRecords()' own.) Everything is asked of the picture for the next DRAW, as the commands would ask it.
void Script::showPictureRest(int group, int index) {
    Screen& screen = engine_.screen();
    const PictureRecord& r = mainContext.records.picture(group, index);
    Image& image = screen.picture(group, index);
    ImageWorld& world = *engine_.images;

    // The scale (0x1401fe83a): not when the picture stays, a kept scale runs and goes to what the record says.
    const Zoom& zoom = image.scale;
    if ((image.picture != r.picture && !image.asked.update) || (zoom.frames == 0.0f && zoom.quake == 0.0f && zoom.breath == 0.0f) ||
        zoom.keep == 0 || zoom.to.x != r.scaleX || zoom.to.y != r.scaleY) {
        image.asked.zoom.centreMode = r.centreMode;  // +0xfb0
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
    if (r.custom.id == 0) {
        if (image.custom.id != 0) askNoCustomMove(image);
    } else if (image.custom.id == r.custom.id && image.custom.data == static_cast<int32_t>(r.custom.data)) {
        image.asked.update = true;
    } else {
        commands_.customMove(mainContext, group, index, r.custom.id, static_cast<int32_t>(r.custom.data), false, true, 0);  // 0x1402f8890
    }

    image.asked.clip = r.scissor;  // +0x1618

    // MCSHAKE of either slot, or none (0x1401ff59b). The sizes go from the script's pixels to the screen's as fractions:
    // (a * W) / the script's width, without cutting.
    for (int slot = 0; slot < 2; ++slot) {
        const PictureMotion& m = r.motion[static_cast<size_t>(slot)];
        if (kindOf(m.kind) == 7) {
            const float x = (m.a * static_cast<float>(world.width())) / static_cast<float>(static_cast<int16_t>(world.scriptWidth));
            const float y = (m.b * static_cast<float>(world.height())) / static_cast<float>(static_cast<int16_t>(world.scriptHeight));
            // TODO(luca, wanted from Screen): shakeForEver() takes whole pixels; the exe hands over the fractions x and y here
            // (0x1401ff648). They are whole numbers whenever the screen is as large as the script's (Kanon.exe, AIR.exe).
            screen.shakeForEver(group, index, static_cast<int16_t>(m.frames), static_cast<int16_t>(static_cast<int>(m.x)),
                                static_cast<int>(x), static_cast<int>(y), static_cast<int16_t>(static_cast<int>(m.y)), 0.0f,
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
        for (int index = 0; index < 10; ++index) {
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
                    // TODO(luca, wanted from Arc): the exe asks for the arc's mode byte (+0x01) == 3; the port's Arc keeps only
                    // "not cut by skipping" (mode 1 or 3), so an arc of mode 1 with the same numbers is left alone here.
                    if (!arc.forEver && arc.keep && same) continue;
                    const float ry = static_cast<float>(world.toScreenY(m.b)), rx = static_cast<float>(world.toScreenX(m.a));
                    image.askArc(static_cast<int16_t>(m.frames), static_cast<int>(m.x), static_cast<int>(m.y), rx, ry, slot, 3);  // 0x140123410
                } else {
                    image.askArc(0, 0, 0, 0.0f, 0.0f, slot, 0);
                }
            }

            // The picture it hangs on (record +0x78, groups 1 to 7): the one of the same number in that group, or, if that
            // has no picture, the one before it (0x1402008f3). 0x14020b6b0: with all its parts, without its shakes.
            if (r.mask != 0 && r.mask < 8) {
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

}  // namespace nyan::luca
