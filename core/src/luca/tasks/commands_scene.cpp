// The script's commands 53 to 106: pictures and layers. Each one changes the context's records, which a save keeps and the
// screen is made from again, and asks the Screen for the same unless a jump runs or the context only keeps records.
//
// Addresses are Kanon.exe's first, then CARTAGRA.exe's, LUNARiA.exe's and AIR.exe's where they were looked up. "Exe slip" marks
// what the exes do by mistake and the port does with them. private/docs/luca-trace/tasks-commands-scene.md has the table of
// functions and what was compared; screen.md 14 and screen-commands.md the commands and their operands.
//
// LUNARiA.exe's functions: initPictures 0x140193f40, loadPicture 0x140192ac0, updatePicture 0x1401939b0, move 0x140195180,
// stopMoves 0x140196590, arc 0x1401958a0, rotate 0x140196720, pend 0x140196a80, fade 0x1401944c0, scale 0x140194b00, shake
// 0x140195ff0, shakeList 0x140196490, base 0x1401985c0, moveForEver 0x140196b60, arcForEver 0x140196f70, rotateForEver
// 0x1401971a0, shakeForEver 0x1401961e0, fadeForEver 0x1401977e0, scissor 0x140197d00, delay 0x140197590, raster 0x140197640,
// tone 0x140197c20, swing 0x140198830, swingLimited 0x140198990, blendMode 0x140198a30, layerSize 0x140198680, spline
// 0x140197a30, display 0x140198a90, mask 0x1401992e0, sepia 0x1401993a0, saturation 0x140199e70, contrast 0x140199f40,
// priority 0x14019a010, source 0x14019a070, followsScroll 0x14019a1b0, colourLevel 0x14019a230, negative 0x14019a310,
// toneCurve 0x14019a420, quake 0x140199930.

#include "nyan/luca/tasks/script.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
#include <functional>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "early_scene.hpp"

namespace nyan::luca {

namespace {

// The record of a picture; nullptr for a place the records don't have (the extra pictures, and what lies beyond).
PictureRecord* pictureRecord(Context& c, int group, int index) {
    if (group < 0 || group >= c.records.form().groups || index < 0 || index >= c.records.form().perGroup) return nullptr;
    return &c.records.picture(group, index);
}

LayerRecord* layerRecord(Context& c, int index) {
    if (index < 0 || index > 31) return nullptr;
    return &c.records.layers[static_cast<size_t>(index)];
}

// A picture's record goes back to its start, and so does the record of the picture that is its mask (+0x78 from 100 on).
void resetWithMask(Script& script, Context& c, int group, int index) {
    PictureRecord& record = c.records.picture(group, index);
    if (record.mask >= 100) {
        if (PictureRecord* mask = pictureRecord(c, record.mask - 100, index)) script.resetRecord(*mask);
    }
    script.resetRecord(record);
}

// Kanon.exe 0x1404a5904 to 0x1404a5914: places that stand for an edge or the middle of the screen (screen.md 2).
constexpr float kMiddle = 32763.0f, kBottom = 32764.0f, kRight = 32765.0f, kTop = 32766.0f, kLeft = 32767.0f;
constexpr float kNoPlace = -32768.0f;

float orNotGiven(int64_t v) { return v != kUnset ? static_cast<float>(v) : kNotGiven; }

// Lengths from the script's pixels to the screen's, by variables 30001 and 30002 as they are for the scenario, whichever context
// runs. Kanon.exe 0x1401ad340 and 0x1401ad3d0, CARTAGRA.exe 0x14020dca0.
float screenX(const ImageWorld& world, float x) {
    return static_cast<float>(world.width()) * x / static_cast<float>(static_cast<int16_t>(world.scriptWidth));
}
float screenY(const ImageWorld& world, float y) {
    return static_cast<float>(world.height()) * y / static_cast<float>(static_cast<int16_t>(world.scriptHeight));
}

// A place as IMAGELOAD, IMAGEUPDATE and MOVE get it, from the script's pixels to the screen's, in whole pixels or "not given";
// 32763 to 32767 stand for the edges and the middle and go by the values of picture `id`. Inlined in Kanon.exe 0x140196b50,
// 0x140197a20 and 0x140199590. int16 * int16 as 32 bits, divisions truncating, the rest in 64 bits.
enum class Places { Load, Update, Move };
void toScreenPlace(Engine& engine, int id, float& x, float& y, Places kind) {
    ImageWorld& world = *engine.images;
    auto value = [&](int number) { return engine.files->value(FileKind::Images, number, id); };
    const int W = world.width(), H = world.height();
    const int sw = static_cast<int16_t>(world.scriptWidth), sh = static_cast<int16_t>(world.scriptHeight);
    if (kind == Places::Move) {
        // MOVE has no "not given" here: every result is taken as it comes.
        if (x == kLeft) {
            x = static_cast<float>(-((sw * static_cast<int16_t>(value(image_value::kExtraX))) / W));
        } else if (x == kRight) {
            const int shift = (sw * static_cast<int16_t>(value(image_value::kExtraX))) / W;
            x = static_cast<float>((static_cast<int64_t>(-shift) + W) - value(image_value::kWidth));
        } else if (x == kMiddle) {
            const int shift = (sw * static_cast<int16_t>(value(image_value::kExtraX))) / W;
            x = static_cast<float>((W - value(image_value::kWidth)) / 2 + static_cast<int64_t>(-shift));
        } else {
            x = static_cast<float>(world.toScreenX(x));
        }
        if (y == kTop) {
            y = static_cast<float>(-((sh * static_cast<int16_t>(value(image_value::kExtraY))) / H));
        } else if (y == kBottom) {
            const int shift = (sh * static_cast<int16_t>(value(image_value::kExtraY))) / H;
            y = static_cast<float>((static_cast<int64_t>(-shift) + H) - value(image_value::kHeight));
        } else if (y == kMiddle) {
            const int shift = (sh * static_cast<int16_t>(value(image_value::kExtraY))) / H;
            y = static_cast<float>((H - value(image_value::kHeight)) / 2 + static_cast<int64_t>(-shift));
        } else {
            y = static_cast<float>(world.toScreenY(y));
        }
        return;
    }
    const int extraY = image_value::kExtraX;  // where kExtraY belongs: exe slip of these two
    if (x == kLeft) {
        x = orNotGiven(-((sw * static_cast<int16_t>(value(image_value::kExtraX))) / W));
    } else if (x == kRight) {
        const int shift = (sw * static_cast<int16_t>(value(image_value::kExtraX))) / W;
        x = orNotGiven((static_cast<int64_t>(-shift) + W) - value(image_value::kWidth));
    } else if (x == kMiddle) {
        const int shift = (sw * static_cast<int16_t>(value(image_value::kExtraX))) / W;
        x = orNotGiven((W - value(image_value::kWidth)) / 2 + static_cast<int64_t>(-shift));
    } else if (kind == Places::Load || !std::isnan(x)) {
        x = orNotGiven(world.toScreenX(x));
    }
    if (y == kTop) {
        y = orNotGiven(-((sh * static_cast<int16_t>(value(image_value::kExtraY))) / H));
    } else if (y == kBottom) {
        const int shift = (sh * static_cast<int16_t>(value(extraY))) / H;
        y = orNotGiven((static_cast<int64_t>(-shift) + H) - value(image_value::kHeight));
    } else if (y == kMiddle) {
        const int shift = (sh * static_cast<int16_t>(value(extraY))) / H;
        y = orNotGiven((H - value(image_value::kHeight)) / 2 + static_cast<int64_t>(-shift));
    } else if (kind == Places::Load) {
        y = orNotGiven(world.toScreenY(y));
    } else if (kind == Places::Update) {
        // Asks x where it means y (exe slip, 0x140197e91): a y without an x stays in the script's pixels, and an x without a y
        // makes a y of the smallest number there is (the conversion of "not given").
        if (!std::isnan(x)) y = std::isnan(y) ? static_cast<float>(INT32_MIN) : orNotGiven(world.toScreenY(y));
    }
}

// The picture at group * perGroup() + index of the screen's row, as the exe counts: the extra pictures follow the faces. nullptr outside
// of the row, where the exe reads other memory.
Image* screenPicture(Screen& screen, int group, int index) {
    const int n = group * screen.perGroup() + index, extras = screen.extrasGroup() * screen.perGroup();
    if (n < 0 || n >= extras + Screen::kExtras) return nullptr;
    return n >= extras ? &screen.picture(screen.extrasGroup(), n - extras) : &screen.picture(n / screen.perGroup(), n % screen.perGroup());
}

}  // namespace

// MOVE2 of LITBUS_WIN32.exe, 0x48e8a0: a second place, which is added to the first.
void ScriptCommands::secondPlace(Context& c, int group, int index, int x, int y) { EarlyScene(*this, c).move2(group, index, x, y); }

// ---- the conditions every command asks ------------------------------------------------------------------------------

namespace {
// The script stops for this frame and says that it waits (0x1414dffe8 = 1): Kanon.exe 0x14018e238.
void waitForScreen(Script& script, Context& c) {
    script.waiting = 1;
    c.repeat();
}
}  // namespace

// The game's own commands, asked before the big switch. Kanon.exe 0x1402f8800, CARTAGRA.exe 0x14035bcd0, LUNARiA.exe 0x1402e4b40:
// the EX alone (the same in all four); AIR.exe 0x1402f7520 has HAIKEI_SET, too.
//
// EX 998 ends a demonstration (0x140593b42): a jump gets the state 2, else the script stops. Its operand is read with any EX, so
// that one would be gone for the switch, whose case for EX is empty. While a scene is only looked through (26021) nothing here counts.
//
// HAIKEI_SET: the picture whose number stands in variable 8002, or in 8001 when that is 0, becomes the background (picture 0 of
// group 0), alone: its record starts anew with the picture's number, and layer 0 goes back to its start.
bool ScriptCommands::ownCommand(Context& c) {
    if (c.read(kVarReadingAhead) != 0) return false;
    Script& s = script();
    if (c.command() == static_cast<int>(Op::EX)) {
        if (c.operands().i16(0) == 998 && engine_.titleMenu().demo) {
            if (s.jumping()) {
                s.jumpState = 2;
                c.next = c.position;
            } else {
                c.started = false;
            }
            c.running = false;
        }
        return false;
    }
    if (engine_.game == LucaGame::Harmonia) return harmoniaCommand(c);
    if (c.command() != static_cast<int>(Op::HAIKEI_SET)) return false;

    constexpr int32_t kVarBackground = 8002, kVarBackgroundKept = 8001;
    const int32_t locked = c.read(101);
    auto number = static_cast<uint16_t>(c.read(kVarBackground));  // 16 bits are looked at
    if (number == 0) number = static_cast<uint16_t>(c.read(kVarBackgroundKept));
    // The records looked at are the main context's, whichever context runs the command.
    ScreenRecords& records = s.context().records;
    PictureRecord& background = records.picture(0, 0);
    Screen& screen = engine_.screen();

    // The picture and layer 0 go back on the screen; the picture is asked for unless it is asked for already.
    const auto show = [&]() -> bool {
        screen.initPicture(-1, 0);
        records.layers[0].reset(true);  // AIR.exe 0x1401b5710(layer, 1)
        const int asked = screen.picture(0, 0).asked.picture;
        if (asked != 0 && asked == background.picture) return false;
        if (!s.jumping()) screen.loadPicture(0, 0, background.picture, 0, 0, kUnset, kUnset, 0);
        return true;
    };

    if (number != background.picture) {
        s.resetRecord(background);
        background.picture = number;
        if (c.isMain() && screen.picture(0, 0).picture != number) show();
        return true;
    }
    // The picture is there already. With nothing in picture 0 of group 2 and a number above 134 the kept one takes its place.
    if (records.picture(2, 0).picture != 0 || static_cast<uint16_t>(number - 1) <= 0x85) return true;
    number = static_cast<uint16_t>(c.read(kVarBackgroundKept));
    if (locked != 0 || number == 0 || number == background.picture) return true;
    s.resetRecord(background);
    background.picture = number;
    if (!c.isMain()) return true;
    bool forget = s.jumping();
    if (screen.picture(0, 0).picture != number && show()) forget = true;
    if (forget) c.write(kVarBackground, 0);
    return true;
}

// HarmoniaFHD.exe's own commands, 0x1402d9ad0. True: the command is done.
bool ScriptCommands::harmoniaCommand(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    const int command = c.machine().dialect().commands;
    if (c.command() == static_cast<int>(Op::CLOSE_WINDOW)) {
        // At one line of one script no more saving from here on; the command itself goes on. The script's name is in the exe.
        constexpr uint64_t kScript = ExeImage::kHere | 0x14047fab8;
        constexpr uint64_t kLine = ExeImage::kHere | 0x1402d9f05;  // in the code: 0x1402d9eff
        constexpr int32_t kVarNoSaving = 26007;
        const ExeImage& exe = *engine_.exe;
        if (c.isMain() && identifyExe(exe).knownBuild && c.line == exe.i32(kLine) &&
            c.machine().scripts().nameOf(c.scriptNumber()) == exe.string(kScript)) {
            c.write(kVarNoSaving, 1);
        }
        return false;
    }
    if (c.command() == command) {  // EF_001010: the picture of a number, and on top of it the one with a letter more
        if (!c.isMain()) return true;
        const auto [plain, behind] = harmoniaPictures(engine_, c.operands().i16(0));
        // Both files are in memory first. 0x1401e7a50, 0x1401e7b40
        if (!s.jumping() && !(screen.fileThere(plain) && screen.fileThere(behind))) {
            screen.askForPicture(plain);
            screen.askForPicture(behind);
            c.repeat();
            return true;
        }
        loadPicture(c, 3, 0, behind, 0, 0, 0.0f, 0.0f, 0, false);
        loadPicture(c, 3, 1, plain, 0, 0, 0.0f, 0.0f, 0, false);
        return true;
    }
    if (c.command() == command + 1) {  // FULLQUAKE_ZOOM: layer 0 grows and shrinks, at once
        OperandReader& in = c.operands();
        const int32_t percent = in.i16(), frames = in.i16();
        in.s8();
        const int32_t runs = in.s8(), x = in.i16(), y = in.i16();
        const float vibration = in.f32();
        if (!s.jumping() && !s.maySkipScene()) screen.fullQuakeNow(percent, frames, runs, x, y, vibration);
        return true;
    }
    return false;
}

// 53 INIT. Kanon.exe 0x140197f60, CARTAGRA.exe 0x1401f8ba0, LUNARiA.exe 0x140193f40, AIR.exe 0x1401996e0: the same but for the
// number of groups (RecordForm::groups).
void ScriptCommands::initPictures(Context& c, int group, int index) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).init(group, index);
    Script& s = script();
    const int groups = c.records.form().groups;  // the extra pictures are group `groups`: they have no record
    const bool replay = c.isMain() && s.jumping();
    bool all = group == kUnset;

    auto announce = [&](int g, int i) {
        // Tasks that have drawn into this picture are told that it goes (cTask slot 76).
        if (const PictureRecord* record = pictureRecord(c, g, i); record && record->picture != 0) engine_.tasks->layersSwapped(g, i, true);
    };
    auto resetGroup = [&](int g) {
        for (int i = 0; i < perGroup(); ++i) resetWithMask(s, c, g, i);
    };

    if (replay && !all && group >= 0) {
        // The exe looks at the main context's records here whatever group and index are; outside of them it reads other memory.
        if (index >= 0) announce(group, index);
        else for (int i = 0; i < perGroup(); ++i) announce(group, i);
    }
    if (all) {
        if (replay) {
            for (int g = 0; g < groups; ++g) {
                for (int i = 0; i < perGroup(); ++i) announce(g, i);
            }
        }
        for (LayerRecord& layer : c.records.layers) layer.reset();
        for (int g = 0; g < groups; ++g) resetGroup(g);
    } else if (index >= 0) {
        if (group < 0) {
            if (index > 31) return;
            c.records.layers[static_cast<size_t>(index)].reset();
        } else if (group != groups) {
            if (group > groups - 1 || index >= perGroup()) return;
            resetWithMask(s, c, group, index);
        }
    } else if (group < 0) {
        for (LayerRecord& layer : c.records.layers) layer.reset();
    } else if (group <= groups - 1) {
        resetGroup(group);
    }

    if (c.isMain() && !s.jumping() && !c.recordsOnly) engine_.screen().initPicture(group, index);
}

// 55 IMAGELOAD. Kanon.exe 0x140196b50, CARTAGRA.exe 0x1401f7730, LUNARiA.exe 0x140192ac0, AIR.exe 0x1401982d0.
// The five switches Kanon.exe 0x141642768 to 6c (sepia, negative, tone curve, tone and blend mode go back with a new picture) are on
// in all four exes and nothing turns them off; of the three behind them (0x141642774 to 76) CARTAGRA.exe's own start clears the
// second (0x140355d30): ScriptRules::loadKeepsSecondPlace.
bool ScriptCommands::loadPicture(Context& c, int group, int index, int picture, int layer, int flip, float x, float y, int order,
                                 bool /*keepPlace*/) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).load(group, index, picture, layer, flip, static_cast<int>(x), static_cast<int>(y));
    Script& s = script();
    Screen& screen = engine_.screen();
    ImageWorld& world = *engine_.images;
    int pictureBefore = 0;

    if (group < 0) {
        LayerRecord* record = layerRecord(c, index);
        if (!record) return false;
        record->used = true;
        record->picture = picture;  // a plain colour's number
        record->x = static_cast<int16_t>(static_cast<int16_t>(world.scriptWidth) / 2);
        record->y = static_cast<int16_t>(static_cast<int16_t>(world.scriptHeight) / 2);
    } else {
        if (index < 0 || index >= perGroup()) return false;
        // The extra pictures have no record; the exe writes the first part of one behind the records all the same (exe slip).
        if (PictureRecord* r = pictureRecord(c, group, index)) {
            pictureBefore = r->picture;
            if (r->mask >= 100) {
                if (PictureRecord* mask = pictureRecord(c, r->mask - 100, index)) s.resetRecord(*mask);
            }
            r->shown = true;     // +0x84 bit 2
            r->updated = false;   // bit 0x10
            if (r->newSepia >= 0) {
                r->sepia = static_cast<uint8_t>(r->newSepia);
                r->newSepia = -1;
            } else {
                r->sepia = 0;
            }
            if (r->newNegative >= 0) {
                r->negative = (r->newNegative & 1) != 0;
                r->newNegative = -1;
            } else {
                r->negative = false;
            }
            r->curve = 0;
            r->tone = {kHalfOne, kHalfOne, kHalfOne};
            r->blend = 0;
            r->maskKind = false;  // bit 8
            r->source[2] = r->source[3] = 0.0f;
            r->scissor = {};
            // "Is it a picture": a std::function (Kanon.exe 0x140572878), see ScriptRules::recordsNoPicture.
            if (picture == rules_.recordsNoPicture) {
                r->picture = 0;
                r->x = {x, 0.0f, 0.0f};
                r->y = {y, 0.0f, 0.0f};
                r->order = static_cast<int16_t>(order);
                r->layer = static_cast<int8_t>(layer);
                r->flip = static_cast<uint8_t>(flip & 0x1f);
                r->alpha = 255;
                r->custom = {};
            } else {
                r->picture = static_cast<uint16_t>(picture);
                r->x = {x, 0.0f, 0.0f};
                r->y = {y, 0.0f, 0.0f};
                r->order = static_cast<int16_t>(order);
                r->layer = static_cast<int8_t>(layer);
                r->flip = static_cast<uint8_t>(flip & 0x1f);
                if (r->newAlpha < 0) r->alpha = 255;
                // Where the record keeps the scale's centre, that goes back or is taken with it, half by half: LUNARiA.exe
                // 0x140192ac0 (+0x68, +0x6a), CARTAGRA.exe 0x1401f7730 (+0x5c, +0x5e).
                const bool centre = c.records.form().keepsScaleCentre;
                const auto take = [centre](float& scale, float& next, int16_t& middle, float nextMiddle) {
                    const bool given = !std::isnan(next);
                    scale = given ? next : 1.0f;
                    if (centre) middle = given ? static_cast<int16_t>(static_cast<int>(nextMiddle)) : int16_t{0};
                    next = kNotGiven;
                };
                take(r->scaleX, r->newScaleX, r->scaleCentreX, r->newCentreX);
                take(r->scaleY, r->newScaleY, r->scaleCentreY, r->newCentreY);
                if (rules_.loadKeepsSecondPlace) r->x[1] = r->y[1] = kNotGiven;
                r->centreMode = r->newBlend == kUnset ? 0 : static_cast<uint8_t>(r->newBlend & 0xf);  // +0xa0
                r->custom = {};
                r->delay = 0;
            }
            r->motion[0].kind = 0;
            r->motion[1].kind = 0;
        }
    }

    if (s.jumping() || c.recordsOnly) {
        if (group < 0) return true;
        // A CG counts as seen, unless variable 30022 says no; the variable is for one picture.
        if (c.read(kVarPictureNotSeen) == 0) {
            engine_.systemData().seePicture(static_cast<int>(engine_.files->value(FileKind::Images, image_value::kCgNumber, picture)));
        }
        c.write(kVarPictureNotSeen, 0);
        if (pictureBefore != 0) engine_.tasks->layersSwapped(group, index, s.jumping());
        return true;
    }

    int px = kUnset, py = kUnset;
    if (group >= 0) {
        // The tone the record has goes to the new picture. The exe reads the main context's record here.
        if (const PictureRecord* r = pictureRecord(s.context(), group, index)) {
            const float red = halfToFloat(r->tone[0]), green = halfToFloat(r->tone[1]), blue = halfToFloat(r->tone[2]);
            if (red != 1.0f || green != 1.0f || blue != 1.0f) screen.tone(group, index, red, green, blue);
        }
        // The values of the picture the record has now: for the extra pictures the exe reads behind the records (exe slip; 0 here).
        const PictureRecord* r = pictureRecord(c, group, index);
        const int id = r ? r->picture : 0;
        toScreenPlace(engine_, id, x, y, Places::Load);
    }
    if (!std::isnan(y)) py = static_cast<int>(y);
    if (!std::isnan(x)) px = static_cast<int>(x);
    if (screen.loadPicture(group, index, picture, layer, flip, px, py, order)) return true;
    c.repeat();
    return false;
}

// 56 IMAGEUPDATE. Kanon.exe 0x140197a20, CARTAGRA.exe 0x1401f8600.
bool ScriptCommands::updatePicture(Context& c, int group, int index, int picture, int layer, int flip, float x, float y, int order,
                                   bool /*onlyIfShown*/) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).update(group, index, picture, layer, flip);
    if (group < 0 || index < 0 || index >= perGroup()) return false;
    const int extras = c.records.form().groups;
    if (picture != rules_.recordsNoPicture && group == extras) return false;
    // With no picture the exe writes into the place behind the records for an extra picture (exe slip).
    PictureRecord* r = pictureRecord(c, group, index);
    if (r) {
        r->picture = picture == rules_.recordsNoPicture ? uint16_t{0} : static_cast<uint16_t>(picture);
        r->layer = static_cast<int8_t>(layer);
        r->flip = static_cast<uint8_t>(flip & 0x1f);
        r->order = static_cast<int16_t>(order);
        if (!std::isnan(x)) r->x[0] = x;
        if (!std::isnan(y)) r->y[0] = y;
        r->shown = true;
        r->updated = true;
    }
    if (script().jumping() || c.recordsOnly) return true;

    toScreenPlace(engine_, r ? r->picture : 0, x, y, Places::Update);
    int px = kUnset, py = kUnset;
    if (!std::isnan(y)) py = static_cast<int>(y);
    if (!std::isnan(x)) px = static_cast<int>(x);
    if (engine_.screen().updatePicture(group, index, picture, layer, flip, px, py, order)) return true;
    c.repeat();
    return false;
}

// 58 MOVE. Kanon.exe 0x140199590, CARTAGRA.exe 0x1401f9ce0, AIR.exe 0x14019ae60. Kinds 20 to 29 go round for ever, 30 to 39 are kept as a motion with
// their kind; everything else is only where it ends, so a save made during a move has the end. In CARTAGRA.exe, whose kinds are bits
// (MotionRules::MoveKinds), 0x80 goes round and 0x40 without it is kept; the rest of the function is the same.
void ScriptCommands::move(Context& c, int group, int index, int slot, int kind, int frames, float x, float y, int delay, bool atOnce) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).move(group, index, kind, frames, static_cast<int>(x), static_cast<int>(y));
    const uint16_t length = static_cast<uint16_t>(frames);
    const bool bits = engine_.motionRules.moveKinds == MotionRules::MoveKinds::Bits;
    const bool round = bits ? (kind & 0x80) != 0 : static_cast<unsigned>(kind - 20) < 10;
    const bool kept = bits ? !round && (kind & 0x40) != 0 : static_cast<unsigned>(kind - 30) < 10;
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        if (round) {
            // Which of the two: the exe asks the PICTURE record group * 10 + index, which for a layer lies before the pictures'
            // records, in other memory (exe slip). Here the first one is free. Data: no script of the four games moves a layer.
            LayerMotion& m = r->motion[0];
            m.kind = 1, m.frames = length;
            m.a = static_cast<int16_t>(static_cast<int>(x)), m.b = static_cast<int16_t>(static_cast<int>(y));
            m.x = 0.0f;
        } else if (kept) {
            LayerMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
            m.kind = static_cast<uint16_t>(static_cast<int16_t>(slot) << 5 | 2), m.frames = length;
            m.a = static_cast<int16_t>(static_cast<int>(x)), m.b = static_cast<int16_t>(static_cast<int>(y));
            m.x = static_cast<float>(kind), m.y = static_cast<float>(delay);
        } else {
            r->used = true;
            r->x = static_cast<int16_t>(static_cast<int>(x)), r->y = static_cast<int16_t>(static_cast<int>(y));
        }
    } else if (group < engine_.screen().facesGroup()) {
        if (index < 0 || index >= perGroup()) return;
        PictureRecord& r = c.records.picture(group, index);
        if (round || kept) {
            PictureMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
            m.kind = round ? 1 : static_cast<uint16_t>(static_cast<int16_t>(slot) << 5 | 2);
            m.frames = length, m.a = x, m.b = y;
            m.x = round ? 0.0f : static_cast<float>(kind);
            if (kept) m.y = static_cast<float>(delay);
        } else if (slot >= 0 && slot < 3) {
            // Another slot would write into the fields behind the places (exe slip; the operand is never out of 0 to 2).
            r.x[static_cast<size_t>(slot)] = x, r.y[static_cast<size_t>(slot)] = y;
        }
    }
    if (script().jumping() || c.recordsOnly) return;

    if (group < 0) {
        x = static_cast<float>(engine_.images->toScreenX(x));
        y = static_cast<float>(engine_.images->toScreenY(y));
    } else {
        const PictureRecord* r = pictureRecord(c, group, index);
        toScreenPlace(engine_, r ? r->picture : 0, x, y, Places::Move);
    }
    engine_.screen().move(group, index, slot, kind, frames, static_cast<int>(x), static_cast<int>(y), delay, atOnce);
}

// 54 STOP. Kanon.exe 0x14019a930, CARTAGRA.exe 0x1401fb010, AIR.exe 0x14019c220.
void ScriptCommands::stopMoves(Context& c, int group, int index, int kind) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).stop(group, index);
    auto stopLayer = [](LayerRecord& r) { r.spinFrames = 0, r.motion[0].kind = 0, r.motion[1].kind = 0; };
    auto stopPicture = [](PictureRecord& r) { r.motion[0].kind = 0, r.motion[1].kind = 0, r.shaken = 0; };
    if (index < 0) {
        if (group < 0) {
            // The mark "shaken" that is cleared is that of layer `index`, which is below 0 here: none of them (exe slip).
            for (LayerRecord& r : c.records.layers) stopLayer(r);
        } else {
            for (int i = 0; i < perGroup(); ++i) {
                if (PictureRecord* r = pictureRecord(c, group, i)) stopPicture(*r);
            }
        }
    } else if (group < 0) {
        if (index > 31) return;
        LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
        stopLayer(r);
        r.shaken = 0;
    } else {
        if (index >= perGroup()) return;
        if (PictureRecord* r = pictureRecord(c, group, index)) stopPicture(*r);
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().stopMoves(group, index, kind);
}

// 57 ARC: along a part of an ellipse, from one angle to another (degrees). Kanon.exe 0x140199c80 (1820 bytes), CARTAGRA.exe
// 0x1401fa3c0, LUNARiA.exe 0x1401958a0, AIR.exe 0x14019b550: the same but for the records' sizes and the number of groups. Read in
// the machine code; the decompiler loses the sines and the tests at the end.
// mode 0, 1: the record's place moves by the arc's whole way at once. 2, 3: the place stays and the record keeps the movement
// (kind 3 or 4). No script of the six games has the command (Data), but MOVE_SKIP (59) runs into it in Kanon.exe, LUNARiA.exe
// and AIR.exe.
void ScriptCommands::arc(Context& c, int group, int index, int frames, int from, int to, float radiusX, float radiusY, int mode) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).arc(group, index, frames, from, to, radiusX, radiusY, mode);
    // The exe's sinf and cosf (0x140445c70, 0x140441900) work in f64 and round once.
    const auto cosine = [](float v) { return static_cast<float>(std::cos(static_cast<double>(v))); };
    const auto sine = [](float v) { return static_cast<float>(std::sin(static_cast<double>(v))); };
    const float pi = 3.14159274f;
    const float endAngle = static_cast<float>(to) * pi / 180.0f, startAngle = static_cast<float>(from) * pi / 180.0f;
    // The way from the start to the end, pushed away from 0 by a thousandth. The first test's addend is negative and the second
    // comes after it, so a way between -0.001 and 0 becomes positive (as the exe has it).
    float wayX = cosine(endAngle) * radiusX - cosine(startAngle) * radiusX;
    if (0.0f > wayX) wayX += -0.001f;
    if (wayX > 0.0f) wayX += 0.001f;
    float wayY = sine(startAngle) * radiusY - sine(endAngle) * radiusY;
    if (0.0f > wayY) wayY += -0.001f;
    if (wayY > 0.0f) wayY += 0.001f;

    // The way as a part of the radius, in whole numbers: 1 for anything from one radius on, and 1 again for less (0 becomes 1).
    const auto part = [](float way, float radius) {
        float v = 1.0f;
        if (radius != 0.0f) v = static_cast<float>(static_cast<int>(way / radius * 1000.0f) / 1000);
        return v == 0.0f ? 1.0f : v;
    };
    const ImageWorld& world = *engine_.images;
    float stepX = 0.0f, stepY = 0.0f;  // how far the record's place went on the screen, by that part; with the radius's sign
    if (group < 0) {
        if (static_cast<unsigned>(index) > 31) return;
        LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
        const int oldX = r.x, oldY = r.y;
        r.used = true;
        if (mode <= 1) {
            r.x = static_cast<int16_t>(r.x + static_cast<int16_t>(static_cast<int>(wayX)));
            r.y = static_cast<int16_t>(r.y + static_cast<int16_t>(static_cast<int>(wayY)));
        }
        const float partX = part(wayX, radiusX), partY = part(wayY, radiusY);
        stepX = std::fabs(static_cast<float>(world.toScreenX(static_cast<int>(r.x)) - world.toScreenX(oldX)) / partX);  // 0x140078c10
        stepY = std::fabs(static_cast<float>(world.toScreenY(static_cast<int>(r.y)) - world.toScreenY(oldY)) / partY);  // 0x140078d00
        if (0.0f > radiusX) stepX = -stepX;
        if (0.0f > radiusY) stepY = -stepY;
        if (mode >= 2) {
            LayerMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
            m.kind = mode != 2 ? 4 : 3, m.frames = static_cast<uint16_t>(frames);
            m.x = static_cast<float>(from), m.y = static_cast<float>(to);
            m.a = static_cast<int16_t>(static_cast<int>(radiusX)), m.b = static_cast<int16_t>(static_cast<int>(radiusY));
        }
        r.shaken = 1;
    } else if (group < c.records.form().groups) {
        if (static_cast<unsigned>(index) >= static_cast<unsigned>(perGroup())) return;
        PictureRecord& r = c.records.picture(group, index);
        const int oldX = static_cast<int>(r.x[0]), oldY = static_cast<int>(r.y[0]);
        if (mode <= 1) {
            r.x[0] = static_cast<float>(static_cast<int>(wayX)) + r.x[0];
            r.y[0] = static_cast<float>(static_cast<int>(wayY)) + r.y[0];
        }
        const float partX = part(wayX, radiusX), partY = part(wayY, radiusY);
        stepX = std::fabs(static_cast<float>(world.toScreenX(r.x[0]) - world.toScreenX(oldX)) / partX);  // 0x1401ad4f0, 0x140078c10
        stepY = std::fabs(static_cast<float>(world.toScreenY(r.y[0]) - world.toScreenY(oldY)) / partY);  // 0x1401ad460, 0x140078d00
        if (0.0f > radiusX) stepX = -stepX;
        if (0.0f > radiusY) stepY = -stepY;
        if (mode >= 2) {
            PictureMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
            m.kind = mode != 2 ? 4 : 3, m.frames = static_cast<uint16_t>(frames);
            m.x = static_cast<float>(from), m.y = static_cast<float>(to);
            m.a = static_cast<float>(static_cast<int>(radiusX)), m.b = static_cast<float>(static_cast<int>(radiusY));
            m.unused &= 0xffff0000u;  // +0x14, 16 bits
        }
        r.shaken = 1;
    }
    if (script().jumping() || c.recordsOnly) return;

    // The radii for the screen (0x14019a213 on). Where the place moved along one axis only, the radius of that axis becomes the
    // step when the two are closer than half the radius. As the exe has it: in the second case the x radius stays in the script's
    // pixels when it is not replaced, and the y radius is converted twice then.
    float rx = radiusX, ry = radiusY;
    const bool both = rx != 0.0f && ry != 0.0f;
    if (stepX == 0.0f && stepY != 0.0f) {
        rx = screenX(world, rx);
        ry = ry * 0.5f > std::fabs(ry - stepY) ? stepY : screenY(world, ry);
    } else if (stepX != 0.0f && stepY == 0.0f && (both || std::abs(to - from) < 360)) {
        if (rx * 0.5f > std::fabs(rx - stepX)) {
            rx = stepX;
        } else {
            ry = screenY(world, ry);
        }
        ry = screenY(world, ry);
    } else {
        rx = screenX(world, rx);
        ry = screenY(world, ry);
    }
    engine_.screen().arc(group, index, frames, from, to, rx, ry, mode);  // 0x1401f2180
}

// 59 MOVE_SKIP: the move that runs is at its end now. In the switch: Kanon.exe 0x14018f96c.
void ScriptCommands::finishMove(Context& c, int group, int index) {
    if (!c.isMain() || script().jumping()) return;
    Screen& screen = engine_.screen();
    if (group < 0) {
        if (index >= 0 && index < 32) screen.layer(index).finishMove();  // 0x140143da0
    } else if (Image* image = screenPicture(screen, group, index)) {
        image->finishMove();  // 0x140122e40
    }
}

namespace {
// As the exe's 16-bit remainder: of the value as int, kept in 16 bits.
int16_t turned(int degrees) { return static_cast<int16_t>(degrees % 360); }
}  // namespace

// 60 ROT. Kanon.exe 0x14019aae0, CARTAGRA.exe 0x1401fb190, AIR.exe 0x14019c3a0.
void ScriptCommands::rotate(Context& c, int group, int index, int frames, int x, int y, int z) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).rotate(group, index, frames, x, y, z);
    const bool live = !script().jumping() && !c.recordsOnly;
    Screen& screen = engine_.screen();
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        r->used = true;
        if (frames == 0) {
            r->turn = {turned(x), turned(-y), turned(z)};
            if (live) screen.rotate(group, index, 0, r->turn[0], r->turn[1], r->turn[2]);
        } else {
            if (live) screen.rotate(group, index, frames, x, y, z);
            // The record adds the turn to what it has, whatever the layer was turned to before (exe slip).
            r->turn = {turned(r->turn[0] + x), turned(r->turn[1] - y), turned(r->turn[2] + z)};
        }
    } else if (index >= 0 && index < perGroup()) {
        PictureRecord* r = pictureRecord(c, group, index);  // the exe has no test for the group
        if (frames == 0) {
            if (r) r->turn = static_cast<int16_t>(z);
            if (live) screen.rotate(group, index, 0, 0, 0, z);
        } else {
            if (live) screen.rotate(group, index, frames, x, y, z);
            if (r) r->turn = static_cast<int16_t>(z);
        }
        if (r) r->turn = turned(r->turn);
    }
}

// 61 PEND. Kanon.exe 0x14019ae40, CARTAGRA.exe 0x1401fb4f0, AIR.exe 0x14019c700. One without an end is kept in the LAYER's record of that index, for a
// picture too (the exe has no test for the group).
void ScriptCommands::pend(Context& c, int group, int index, int frames, int count, int x, int y, int z, int keep) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).pend(group, index, frames, count, x, y, z, keep);
    if (count < 1) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        r->used = true;
        r->motion[0].kind = keep != 0 ? 10 : 9;
        r->motion[0].frames = static_cast<uint16_t>(frames);
        r->motion[0].a = static_cast<int16_t>(z);
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().pend(group, index, frames, count, x, y, z, keep);
}

// 62 FADE. Kanon.exe 0x1401984e0, CARTAGRA.exe 0x1401f9030, AIR.exe 0x140199b80. The screen first, then the record.
void ScriptCommands::fade(Context& c, int group, int index, int alpha, int frames, int keep, int turns, int delay, int drop, int easing) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).fade(group, index, alpha, frames, keep, turns);
    if (!script().jumping() && !c.recordsOnly) engine_.screen().fade(group, index, alpha, frames, keep, turns, delay, drop, easing);
    if (turns == 0 || (turns & 1) != 0) {
        if (group < 0) {
            if (LayerRecord* r = layerRecord(c, index)) r->used = true, r->alpha = static_cast<int16_t>(alpha);
            return;
        }
        if (group > engine_.screen().facesGroup() - 1 || index < 0 || index >= perGroup()) return;
        PictureRecord& r = c.records.picture(group, index);
        r.alpha = static_cast<uint8_t>(alpha);
        r.newAlpha = static_cast<int16_t>(alpha);
        if (drop != 0) script().resetRecord(r);
    } else if (drop != 0) {
        // No test for the place here (exe slip).
        if (PictureRecord* r = pictureRecord(c, group, index)) script().resetRecord(*r);
    }
}

// 63 SCALE. Kanon.exe 0x140198f10, CARTAGRA.exe 0x1401f9690, AIR.exe 0x14019a810. centreX, centreY in the script's pixels.
void ScriptCommands::scale(Context& c, int group, int index, int frames, float x, float y, int thereAndBack, int mode, int centreX,
                           int centreY, int delay, int easing, int live, int centreMode) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).scale(group, index, frames, x, y, thereAndBack, mode, centreX, centreY, delay, easing);
    Screen& screen = engine_.screen();
    if (thereAndBack != 0) {
        // Only on the screen, at once; Context::recordsOnly is not asked.
        if (!script().jumping()) {
            screen.scale(group, index, frames, x, y, thereAndBack, mode, centreX, centreY, delay, easing, live != 0, centreMode);
        }
        return;
    }
    const uint16_t length = static_cast<uint16_t>(frames);
    const int16_t cx = static_cast<int16_t>(centreX), cy = static_cast<int16_t>(centreY);
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        if (r->motion[0].kind == 13 || r->motion[0].kind == 14) r->motion[0].kind = 0;  // a SCALECOSSIN ends
        LayerMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
        if (mode == 2 || mode == 3) {
            m.kind = static_cast<uint16_t>(static_cast<int16_t>(easing) << 5 | (mode == 2 ? 5 : 6));
            m.x = x, m.y = y, m.frames = length, m.a = cx, m.b = cy;
            if (mode == 3) r->scaleCentreX = cx, r->scaleCentreY = cy;
        } else {
            for (LayerMotion& old : r->motion) {
                if ((old.kind & 0x1f) == 6) old.kind = 0, old.a = old.b = 0, old.x = old.y = 0.0f;
            }
            r->scaleX = x, r->scaleY = y, r->scaleCentreX = cx, r->scaleCentreY = cy;
            if (centreMode != kUnset) r->centreMode = static_cast<uint8_t>(centreMode & 0xf);
        }
        r->used = true;
    } else if (group < screen.facesGroup() + 1) {
        if (index < 0 || index >= perGroup()) return;
        PictureRecord& r = c.records.picture(group, index);
        // Which of the two motions: the exe asks the LAYER's record of this index (exe slip).
        PictureMotion& m = r.motion[c.records.layers[static_cast<size_t>(index)].motion[0].kind != 0 ? 1 : 0];
        if (mode == 2 || mode == 3) {
            m.kind = static_cast<uint16_t>(static_cast<int16_t>(easing) << 5 | (mode == 2 ? 5 : 6));
            m.x = x, m.y = y, m.frames = length, m.a = static_cast<float>(centreX), m.b = static_cast<float>(centreY);
            if (mode == 3) r.newCentreX = static_cast<float>(centreX), r.newCentreY = static_cast<float>(centreY);
        } else {
            for (PictureMotion& old : r.motion) {
                if ((old.kind & 0x1f) == 6) old.kind = 0, old.a = old.b = 0.0f, old.x = old.y = 0.0f;
            }
            r.newScaleX = x, r.newScaleY = y;
            r.newCentreX = static_cast<float>(centreX), r.newCentreY = static_cast<float>(centreY);
            if (centreMode != kUnset) r.centreMode = static_cast<uint8_t>(centreMode & 0xf);
        }
    }
    if (!script().jumping() && !c.recordsOnly) {
        ImageWorld& world = *engine_.images;
        screen.scale(group, index, frames, x, y, 0, mode, world.toScreenX(centreX), world.toScreenY(centreY), delay, easing, live != 0,
                     centreMode);
    }
}

// 64 SHAKE. Kanon.exe 0x14019a3a0, CARTAGRA.exe 0x1401faaf0, AIR.exe 0x14019bc80. The record keeps only that something was shaken.
void ScriptCommands::shake(Context& c, int group, int index, int length, int swings, int x, int y, int now, float vibration, int wave,
                           int delay, bool last, int slot) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).shake(group, index, length, swings, x, y, now);
    Screen& screen = engine_.screen();
    if (group >= 0 && group < screen.facesGroup()) {
        if (index < 0 || index >= perGroup()) return;
        PictureRecord& r = c.records.picture(group, index);
        if (r.picture == 0 && screen.picture(group, index).stateNow() == -1) return;
        r.shaken = 1;
    }
    if (group == -1) {
        if (LayerRecord* r = layerRecord(c, index)) r->shaken = 1;
    }
    if (script().jumping() || c.recordsOnly) return;
    ImageWorld& world = *engine_.images;
    const float sx = world.partX(x);  // 0x140138c90
    const float v = (static_cast<float>(world.height()) * vibration) / static_cast<float>(static_cast<int>(static_cast<int16_t>(world.scriptHeight)));
    const float sy = world.partY(y);  // 0x140138d20
    screen.shake(group, index, length, swings, sx, sy, now, v, wave, delay, last, slot);
}

// 65 SHAKELIST. Kanon.exe 0x14019a840, CARTAGRA.exe 0x1401faf20, AIR.exe 0x14019c130.
void ScriptCommands::shakeList(Context& c, int group, int index, bool forEver, int list, int vibration) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).shakeList(group, index, forEver, list);
    if (forEver) {
        if (group < 0) {
            if (LayerRecord* r = layerRecord(c, index)) {  // the exe has no test for the index
                r->used = true;
                r->motion[0].kind = 16, r->motion[0].frames = static_cast<uint16_t>(list);
            }
        } else if (group < engine_.screen().facesGroup()) {
            if (PictureRecord* r = pictureRecord(c, group, index)) {
                PictureMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
                m.kind = 16, m.frames = static_cast<uint16_t>(list);
            }
        }
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().shakeList(group, index, forEver, list, vibration);
}

// 66 BASE: the point a layer turns and grows about. Kanon.exe 0x14019cd10, CARTAGRA.exe 0x1401fd140, AIR.exe 0x14019e340.
void ScriptCommands::base(Context& c, int group, int index, int x, int y) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).base(group, index, x, y);
    if (group >= 0) return;
    LayerRecord* r = layerRecord(c, index);
    if (!r) return;
    r->used = true;
    r->baseX = static_cast<int16_t>(x), r->baseY = static_cast<int16_t>(y);
    if (!script().jumping() && !c.recordsOnly) {
        Layer& layer = engine_.screen().layer(index);
        const int sy = engine_.images->toScreenY(y);
        layer.asked.baseX = engine_.images->toScreenX(x);
        layer.asked.baseY = sy;
    }
}

// 67 MCMOVE: there and back for ever, from now on. Kanon.exe 0x14019af10, CARTAGRA.exe 0x1401fb5c0, AIR.exe 0x14019c7d0.
void ScriptCommands::moveForEver(Context& c, int group, int index, int frames, float x, float y, int delay) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).moveForEver(group, index, frames, static_cast<int>(x), static_cast<int>(y), delay);
    const uint16_t length = static_cast<uint16_t>(frames);
    auto keepLayer = [&](LayerRecord& r) {
        r.used = true;
        LayerMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
        m.kind = 1, m.frames = length;
        m.a = static_cast<int16_t>(static_cast<int>(x)), m.b = static_cast<int16_t>(static_cast<int>(y));
        m.x = static_cast<float>(delay);
    };
    auto keepPicture = [&](PictureRecord& r) {
        PictureMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
        m.kind = 1, m.frames = length, m.a = x, m.b = y, m.x = static_cast<float>(delay);
    };
    if (index < 0) {
        if (group < 0) {
            for (LayerRecord& r : c.records.layers) keepLayer(r);
        } else {
            for (int i = 0; i < perGroup(); ++i) {
                if (PictureRecord* r = pictureRecord(c, group, i)) keepPicture(*r);  // the exe has no test for the group
            }
        }
    } else if (group < 0) {
        if (index > 31) return;
        keepLayer(c.records.layers[static_cast<size_t>(index)]);
    } else if (index < perGroup()) {
        if (PictureRecord* r = pictureRecord(c, group, index)) keepPicture(*r);
    }
    if (script().jumping() || c.recordsOnly) return;

    // The pause between the rounds reaches the screen for the pictures of the groups only; a layer and an extra picture go round
    // without one, though a layer's record has it (exe slip: 0 is handed on, Kanon.exe 0x14019b1d8, CARTAGRA.exe 0x1401fb888).
    Screen& screen = engine_.screen();
    const float sy = static_cast<float>(engine_.images->toScreenY(y)), sx = static_cast<float>(engine_.images->toScreenX(x));
    if (index < 0) {
        if (group < 0) {
            for (int i = 0; i < 32; ++i) screen.layer(i).setLoopMove(frames, sx, sy, 0);  // 0x140143e50
        } else {
            for (int i = 0; i < perGroup(); ++i) {
                if (Image* image = screenPicture(screen, group, i)) image->moveAgain(frames, sx, sy, delay);  // 0x1401236e0
            }
        }
    } else if (group < 0) {
        screen.layer(index).setLoopMove(frames, sx, sy, 0);
    } else if (group == screen.extrasGroup()) {
        if (index < Screen::kExtras) screen.picture(group, index).moveAgain(frames, sx, sy, 0);
    } else if (Image* image = screenPicture(screen, group, index)) {
        image->moveAgain(frames, sx, sy, delay);
    }
}

// 68 MCARC: round and round for ever. Kanon.exe 0x14019b2f0, CARTAGRA.exe 0x1401fb990, AIR.exe 0x14019cba0.
void ScriptCommands::arcForEver(Context& c, int group, int index, int frames, int from, int to, float radiusX, float radiusY, int pause) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).arcForEver(group, index, frames, from, to, radiusX, radiusY);
    int which = 0;
    if (index >= 0) {
        if (group < 0) {
            if (index > 31) return;
            LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
            r.used = true;
            // The screen gets 0 for a layer, whichever motion the record takes (exe).
            LayerMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
            m.kind = 3, m.frames = static_cast<uint16_t>(frames);
            m.x = static_cast<float>(from), m.y = static_cast<float>(to);
            m.a = static_cast<int16_t>(static_cast<int>(radiusX)), m.b = static_cast<int16_t>(static_cast<int>(radiusY));
        } else {
            if (index >= perGroup()) return;
            if (PictureRecord* r = pictureRecord(c, group, index)) {  // the exe has no test for the group
                which = r->motion[0].kind != 0 ? 1 : 0;
                PictureMotion& m = r->motion[static_cast<size_t>(which)];
                m.kind = 3, m.frames = static_cast<uint16_t>(frames);
                m.x = static_cast<float>(from), m.y = static_cast<float>(to);
                m.a = static_cast<float>(static_cast<int>(radiusX)), m.b = static_cast<float>(static_cast<int>(radiusY));
                m.unused = (m.unused & 0xffff0000u) | static_cast<uint16_t>(pause);  // +0x14: the pause, which nothing reads
            }
        }
    }
    if (!script().jumping() && !c.recordsOnly) {
        const float rx = screenX(*engine_.images, radiusX), ry = screenY(*engine_.images, radiusY);  // 0x1401ad340, 0x1401ad3d0
        engine_.screen().arcForEver(group, index, frames, from, to, rx, ry, which, pause);
    }
}

// 69 MCROT: a layer spins, one turn in so many frames. Kanon.exe 0x14019b500 (not in the decompiler's output: read in the machine
// code), CARTAGRA.exe 0x1401fbba0.
void ScriptCommands::rotateForEver(Context& c, int group, int index, int frames) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).rotateForEver(group, index, frames);
    if (group < 0) {
        if (index >= 0) {
            // No test for the index above 31 (exe slip).
            if (LayerRecord* r = layerRecord(c, index)) r->used = true, r->spinFrames = static_cast<int16_t>(frames);
        } else {
            for (LayerRecord& r : c.records.layers) r.used = true, r.spinFrames = static_cast<int16_t>(frames);
        }
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().rotateForEver(group, index, frames);
}

// 70 MCSHAKE. Kanon.exe 0x14019a590, CARTAGRA.exe 0x1401fac70, AIR.exe 0x14019be80. For a picture only if its record has one; the vibration goes on as
// the script gives it.
void ScriptCommands::shakeForEver(Context& c, int group, int index, int length, int swings, int x, int y, int pause, float vibration,
                                  int wave) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).shakeForEver(group, index, length, swings, x, y, pause);
    Screen& screen = engine_.screen();
    const bool picture = group >= 0 && group < screen.facesGroup();
    if (picture) {
        const PictureRecord* r = pictureRecord(c, group, index);
        if (!r || r->picture == 0) return;
    }
    int which = 0;
    if (group < 0) {
        if (LayerRecord* r = layerRecord(c, index)) {  // the exe has no test for the index
            which = r->motion[0].kind != 0 ? 1 : 0;
            r->used = true;
            LayerMotion& m = r->motion[static_cast<size_t>(which)];
            m.frames = static_cast<uint16_t>(length), m.x = static_cast<float>(swings);
            m.a = static_cast<int16_t>(x), m.b = static_cast<int16_t>(y), m.y = static_cast<float>(pause);
            m.kind = static_cast<uint16_t>(7 | static_cast<int16_t>(wave) << 4);
        }
    } else if (picture) {
        PictureRecord& r = c.records.picture(group, index);
        which = r.motion[0].kind != 0 ? 1 : 0;
        PictureMotion& m = r.motion[static_cast<size_t>(which)];
        m.frames = static_cast<uint16_t>(length), m.x = static_cast<float>(swings);
        m.a = static_cast<float>(x), m.b = static_cast<float>(y), m.y = static_cast<float>(pause);
        m.kind = static_cast<uint16_t>(7 | static_cast<int16_t>(wave) << 4);
    }
    if (!script().jumping() && !c.recordsOnly) {
        const float sx = engine_.images->partX(x), sy = engine_.images->partY(y);  // 0x140138c90, 0x140138d20
        screen.shakeForEver(group, index, length, swings, sx, sy, pause, vibration, wave, which);
    }
}

// 71 MCFADE: the alpha goes up and down for ever. Kanon.exe 0x14019bb40, CARTAGRA.exe 0x1401fc1f0, AIR.exe 0x14019d400.
void ScriptCommands::fadeForEver(Context& c, int group, int index, int frames, int from, int to, int pause, int flag) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).fadeForEver(group, index, frames, from, to, pause);
    const uint8_t held = static_cast<uint8_t>(flag);
    if (group < 0) {
        if (index < 0 || index > 31) return;
        LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
        r.used = true;
        LayerMotion& m = r.motion[r.motion[0].kind != 0 ? 1 : 0];
        m.kind = 8, m.frames = static_cast<uint16_t>(frames);
        m.x = static_cast<float>(from), m.y = static_cast<float>(to);
        m.a = static_cast<int16_t>(pause), m.b = held;
    } else if (index >= 0 && index < perGroup()) {
        if (PictureRecord* r = pictureRecord(c, group, index)) {  // the exe has no test for the group
            PictureMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
            m.kind = 8, m.frames = static_cast<uint16_t>(frames);
            m.x = static_cast<float>(from), m.y = static_cast<float>(to);
            m.a = static_cast<float>(pause), m.b = static_cast<float>(held);
        }
    }
    if (script().jumping() || c.recordsOnly || frames == 0) return;
    // The flag doesn't reach the screen: it is put to 0 there.
    if (group < 0) {
        auto& wave = engine_.screen().layer(index).asked.wave;
        wave.state = 1, wave.frames = static_cast<int16_t>(frames), wave.from = static_cast<int16_t>(from);
        wave.to = static_cast<int16_t>(to), wave.pause = static_cast<int16_t>(pause), wave.runsWhileHeld = false;
    } else if (Image* image = screenPicture(engine_.screen(), group, index)) {
        auto& wave = image->asked.wave;
        wave.on = 1, wave.frames = static_cast<int16_t>(frames), wave.from = static_cast<int16_t>(from);
        wave.to = static_cast<int16_t>(to), wave.pause = static_cast<int16_t>(pause), wave.runsWhileHeld = false;
    }
}

// 79 SCISSOR. Kanon.exe 0x14019c050, CARTAGRA.exe 0x1401fc720, AIR.exe 0x14019d930.
void ScriptCommands::scissor(Context& c, int group, int index, int x, int y, int width, int height, int frames) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).scissor(group, index, x, y, width, height);
    const std::array<int16_t, 4> rect{static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width), static_cast<int16_t>(height)};
    if (group < 0) {
        if (index < 0) {
            for (LayerRecord& r : c.records.layers) r.used = true, r.scissor = rect;
        } else if (index < 32) {
            LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
            r.used = true, r.scissor = rect;
        }
    } else if (group < engine_.screen().facesGroup() && index >= 0) {
        if (index < perGroup()) {
            c.records.picture(group, index).scissor = rect;
        } else {
            for (int i = 0; i < perGroup(); ++i) c.records.picture(group, i).scissor = rect;
            index = perGroup();  // so the screen's part takes the first picture of the next group (exe slip)
        }
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().scissor(group, index, x, y, width, height, frames);
}

// 80 DELAY. Kanon.exe 0x14019b900 (read in the machine code), CARTAGRA.exe 0x1401fbfa0, AIR.exe 0x14019d1b0. A layer's is in no record.
void ScriptCommands::delay(Context& c, int group, int index, int frames) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).delay(group, index, frames);
    if (group >= 0) {
        if (PictureRecord* r = pictureRecord(c, group, index)) r->delay = static_cast<int16_t>(frames);  // no test in the exe
    }
    if (script().jumping() || c.recordsOnly) return;
    Screen& screen = engine_.screen();
    if (group == screen.extrasGroup()) {
        if (index >= 0 && index < Screen::kExtras) screen.picture(group, index).asked.delay = static_cast<int16_t>(frames);
    } else if (group >= 0) {
        if (Image* image = screenPicture(screen, group, index)) image->asked.delay = static_cast<int16_t>(frames);
    } else if (index >= 0 && index < 32) {
        screen.layer(index).asked.delay = static_cast<int16_t>(frames);
    }
}

// 81 RASTER: a picture's lines sway. Kanon.exe 0x14019b9a0, CARTAGRA.exe 0x1401fc050, AIR.exe 0x14019d260.
void ScriptCommands::raster(Context& c, int group, int index, int on, int amplitude, int length, int period) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).raster(group, index, on, amplitude, length, period);
    if (group >= 0) {
        if (on == 0 && amplitude == 0 && length == 0 && period == 0) {
            // All four 0: it ends, in the first of the two motions whatever that holds, and with no test for the index.
            if (PictureRecord* r = pictureRecord(c, group, index)) {
                PictureMotion& m = r->motion[0];
                m.kind = 11, m.a = 0.0f, m.x = 0.0f, m.frames = 0, m.y = 0.0f;
            }
        } else {
            if (index < 0 || index >= perGroup()) return;
            if (PictureRecord* r = pictureRecord(c, group, index)) {
                PictureMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
                m.kind = 11, m.a = static_cast<float>(on), m.x = static_cast<float>(amplitude);
                m.frames = static_cast<uint16_t>(static_cast<int16_t>(length)), m.y = static_cast<float>(period);
            }
        }
    }
    if (script().jumping() || c.recordsOnly) return;
    const int waveLength = engine_.images->toScreenX(length);  // 0x140078c10
    if (group < 0) return;
    if (Image* image = screenPicture(engine_.screen(), group, index)) {
        image->asked.raster.amplitude = static_cast<float>(amplitude);
        image->asked.raster.on = static_cast<int16_t>(on);
        image->asked.raster.waveLength = static_cast<int16_t>(waveLength);
        image->asked.raster.period = static_cast<int16_t>(period);
    }
}

// 82 TONE. Kanon.exe 0x14019bf70, CARTAGRA.exe 0x1401fc630, AIR.exe 0x14019d840.
void ScriptCommands::tone(Context& c, int group, int index, float r, float g, float b) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).tone(group, index, r, g, b);
    if (group < 0 || index < 0 || index >= perGroup()) return;
    if (PictureRecord* record = pictureRecord(c, group, index)) {  // the exe has no test for the group
        record->tone = {floatToHalf(r), floatToHalf(g), floatToHalf(b)};  // 0x1401396c0
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().tone(group, index, r, g, b);
}

// 83 SCALECOSSIN without a limit: the scale swings for ever. Kanon.exe 0x14019cf60, CARTAGRA.exe 0x1401fd330, AIR.exe 0x14019e530. Layers only.
void ScriptCommands::swing(Context& c, int group, int index, int periods, int a, int b, int d, int e, int sine) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).swing(group, index, periods, a, b, d, e, sine);
    if (group >= 0) return;
    LayerRecord* r = layerRecord(c, index);
    if (!r) return;
    r->used = true;
    LayerMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
    m.kind = sine != 0 ? 14 : 13;
    m.frames = static_cast<uint16_t>(static_cast<int16_t>(periods));
    m.a = static_cast<int16_t>(a), m.b = static_cast<int16_t>(b);
    m.x = static_cast<float>(d), m.y = static_cast<float>(e);
    if (script().jumping() || c.recordsOnly) return;
    auto& asked = engine_.screen().layer(index).asked;
    const float to = static_cast<float>(d) / 100.0f, from = static_cast<float>(a) / 100.0f;
    asked.swingX = periods >> 8, asked.swingY = periods & 0xff;
    asked.swingSine = sine;
    asked.swing = 1;
    asked.swingTo = to, asked.swingFrom = from;
}

// 83 SCALECOSSIN with a limit: only on the screen. Kanon.exe 0x14019d0a0 (read in the machine code), CARTAGRA.exe 0x1401fd480.
void ScriptCommands::swingLimited(Context& c, int group, int index, int limit, int periods, int a, int /*b*/, int d, int /*e*/,
                                  int sine) {
    if (group >= 0 || index < 0 || index > 31) return;
    if (script().jumping() || c.recordsOnly) return;
    auto& asked = engine_.screen().layer(index).asked;
    asked.swingX = periods >> 8, asked.swingY = periods & 0xff;
    asked.swingSine = sine;
    asked.swing = 1;
    asked.swingLimit = limit;
    asked.swingFrom = static_cast<float>(a) / 100.0f;
    asked.swingTo = static_cast<float>(d) / 100.0f;
}

// 84 BMODE. Kanon.exe 0x14019d140 (read in the machine code), CARTAGRA.exe 0x1401fd540. The screen is asked in a jump, too.
void ScriptCommands::blendMode(Context& c, int group, int index, int mode) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).blendMode(group, index, mode);
    if (group < 0 || index < 0 || index >= perGroup()) return;
    if (PictureRecord* r = pictureRecord(c, group, index)) r->blend = static_cast<uint8_t>(mode & 7);  // no test for the group
    if (c.recordsOnly) return;
    if (Image* image = screenPicture(engine_.screen(), group, index)) image->asked.mode = static_cast<int8_t>(mode);
}

// 85 SIZE: a layer starts anew with another size. Kanon.exe 0x14019cdc0, CARTAGRA.exe 0x1401fd1f0, AIR.exe 0x14019e3f0.
void ScriptCommands::layerSize(Context& c, int group, int index, int width, int height) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).size(group, index, width, height);
    if (group >= 0) return;
    LayerRecord* r = layerRecord(c, index);
    if (!r) return;
    // Everything but the place, the base and the word at +0x30 goes back, as in the record's reset.
    const int16_t x = r->x, y = r->y, baseX = r->baseX, baseY = r->baseY;
    r->reset();
    r->x = x, r->y = y, r->baseX = baseX, r->baseY = baseY;
    r->used = true;
    r->width = static_cast<int16_t>(width), r->height = static_cast<int16_t>(height);
    if (script().jumping() || c.recordsOnly) return;
    auto& asked = engine_.screen().layer(index).asked;
    const int h = engine_.images->toScreenY(height), w = engine_.images->toScreenX(width);
    asked.init = true;
    asked.width = w, asked.height = h;
}

// 86 SPLINE: along a list of SPLINE_SET. Kanon.exe 0x14019bd80, CARTAGRA.exe 0x1401fc440, AIR.exe 0x14019d650. Pictures only.
void ScriptCommands::spline(Context& c, int group, int index, int forEver, int path) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).spline(group, index, forEver, path);
    if (group < 0 || index < 0 || index >= perGroup()) return;
    PictureRecord* r = pictureRecord(c, group, index);  // the exe has no test for the group
    if (forEver == 0) {
        // Once: the record has the place where the path ends, the last entry before the one with 0 frames.
        int x = 0, y = 0;
        if (auto list = engine_.images->splines.find(path); list != engine_.images->splines.end()) {
            for (const SplineEntry& entry : list->second) {
                if (entry.frames == 0) break;
                x = entry.x, y = entry.y;
            }
        }
        if (r) r->x[0] = static_cast<float>(x) + r->x[0], r->y[0] = static_cast<float>(y) + r->y[0];
    } else if (r) {
        PictureMotion& m = r->motion[r->motion[0].kind != 0 ? 1 : 0];
        m.kind = 12, m.frames = static_cast<uint16_t>(path);
    }
    if (script().jumping() || c.recordsOnly) return;
    Screen& screen = engine_.screen();
    Image* image = screenPicture(screen, group, index);
    if (!image) return;
    image->asked.pathLoop = static_cast<int8_t>(forEver);
    image->asked.path = static_cast<int16_t>(path);
    // While a change of the picture runs and this picture only got another one, the old side goes the same way, at once.
    if (screen.transition.running && (image->asked.updating || image->asked.update) && group <= screen.facesGroup()) {
        Image& old = screen.oldPicture(group, index);
        old.asked.pathLoop = static_cast<int8_t>(forEver);
        old.asked.path = static_cast<int16_t>(path);
        old.apply();  // 0x14010d430
    }
}

// 87 DISP. Kanon.exe 0x14019d1a0, CARTAGRA.exe 0x1401fd5a0, AIR.exe 0x14019e7a0. The screen is asked in a jump, too.
void ScriptCommands::display(Context& c, int group, int index, bool on) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).display(group, index, on);
    if (group < 0) {
        if (index >= 0 && index < 32) {
            LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
            r.shown = on, r.used = true;
        } else {
            for (LayerRecord& r : c.records.layers) r.shown = on, r.used = true;
        }
    } else {
        // Only where the record has a picture. The exe has no test for the group.
        auto set = [&](int i) {
            if (PictureRecord* r = pictureRecord(c, group, i); r && r->picture != 0) r->shown = on;
        };
        if (index >= 0 && index < perGroup()) set(index);
        else for (int i = 0; i < perGroup(); ++i) set(i);
    }
    if (!c.recordsOnly) engine_.screen().display(group, index, on);
}

// 88 MASK: another picture cuts this one. Kanon.exe 0x14019d980 (read in the machine code), CARTAGRA.exe 0x1401fddc0.
void ScriptCommands::mask(Context& c, int group, int index, int maskGroup, int kind) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).mask(group, index, maskGroup);
    Screen& screen = engine_.screen();
    if (group < 0 || group > screen.facesGroup() || index < 0 || index >= perGroup()) return;
    PictureRecord& r = c.records.picture(group, index);
    r.maskGroup = static_cast<uint8_t>(maskGroup & 0xf);
    r.maskKind = (kind & 1) != 0;
    if (c.recordsOnly) return;
    Image& image = screen.picture(group, index);
    if (maskGroup >= 0 && maskGroup <= 9) {
        image.asked.maskIndex = kind != 0 ? maskGroup : -1;
        image.asked.maskKind = static_cast<int16_t>(kind);
    } else {
        image.asked.maskIndex = kUnset;
    }
}

// 90 SEPIA. Kanon.exe 0x14019da40 (its beginning and end read in the machine code, the rest taken from screen.md 14), CARTAGRA.exe
// 0x1401fde80. The screen is asked in a jump, too.
void ScriptCommands::sepia(Context& c, int group, int index, int level) {
    if (group < 0) {
        if (index >= 0 && index < 32) {
            LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
            r.sepia = static_cast<uint8_t>(level), r.used = true;
        } else {
            for (LayerRecord& r : c.records.layers) r.sepia = static_cast<uint8_t>(level), r.used = true;
        }
    } else {
        auto set = [&](int i) {
            if (PictureRecord* r = pictureRecord(c, group, i)) r->sepia = static_cast<uint8_t>(level), r->newSepia = static_cast<int16_t>(level);
        };
        if (index >= 0 && index < perGroup()) set(index);
        else for (int i = 0; i < perGroup(); ++i) set(i);
    }
    if (!c.recordsOnly) engine_.screen().sepia(group, index, level);
}

// 93 SWAP: two pictures change places, on the screen and in the MAIN context's records, whichever context runs and also in a
// jump. In the switch: Kanon.exe 0x1401911b4; the pictures with 0x14010c750. The whole record goes over, with what is not saved.
void ScriptCommands::swapPictures(Context& /*c*/, int group1, int index1, int group2, int index2) {
    Screen& screen = engine_.screen();
    Image* a = screenPicture(screen, group1, index1);
    Image* b = screenPicture(screen, group2, index2);
    if (a && b) a->swapWith(*b);
    Context& main = script().context();
    PictureRecord* ra = pictureRecord(main, group1, index1);
    PictureRecord* rb = pictureRecord(main, group2, index2);
    if (ra && rb) std::swap(*ra, *rb);
}

// 96 SATURATION, 97 CONTRAST. Kanon.exe 0x14019e510, 0x14019e5e0; CARTAGRA.exe 0x1401fe9a0, 0x1401fea70; AIR.exe 0x14019fb10, 0x14019fbe0. The records keep the
// 16-bit floats.
void ScriptCommands::saturation(Context& c, int group, int index, float level) {
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        r->saturation = floatToHalf(level), r->used = true;
    } else {
        if (index < 0 || index >= perGroup()) return;
        if (PictureRecord* r = pictureRecord(c, group, index)) r->saturation = floatToHalf(level);  // no test for the group
    }
    if (!script().jumping() && !c.recordsOnly) engine_.screen().saturation(group, index, level);
}

void ScriptCommands::contrast(Context& c, int group, int index, float level) {
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        r->contrast = floatToHalf(level), r->used = true;
        // A layer's goes to the screen even if the context only keeps records (0x14019e672 has no test of +0x2576).
        if (!script().jumping()) engine_.screen().contrast(group, index, level);
    } else if (index >= 0 && index < perGroup()) {
        if (PictureRecord* r = pictureRecord(c, group, index)) r->contrast = floatToHalf(level);
        if (!script().jumping() && !c.recordsOnly) engine_.screen().contrast(group, index, level);
    }
}

// 98 PRIORITY: the order within the group. Kanon.exe 0x14019e6b0 (read in the machine code), CARTAGRA.exe 0x1401feb40.
void ScriptCommands::priority(Context& c, int group, int index, int order) {
    if (group < 0 || index < 0 || index >= perGroup()) return;
    if (PictureRecord* r = pictureRecord(c, group, index)) r->order = static_cast<int16_t>(order);  // no test for the group
    if (script().jumping() || c.recordsOnly || group >= engine_.screen().facesGroup()) return;
    // As 16 bits without a sign: an order below 0 is asked for as a large one.
    engine_.screen().picture(group, index).asked.order = static_cast<uint16_t>(order);
}

// 99 UVWH: the part of the picture that is shown. Kanon.exe 0x14019e710, AIR.exe 0x14019fd10: whole numbers, of which a picture's record keeps the size
// alone. CARTAGRA.exe 0x1401feba0 (no function of its own in the lists: it has no unwind data): four f32, all kept, which stand for
// parts of the picture's size (RecordForm::sourceAsFloats, ImageRules::sourceInParts).
void ScriptCommands::source(Context& c, int group, int index, float x, float y, float width, float height) {
    const bool parts = c.records.form().sourceAsFloats;
    if (!parts) {
        x = static_cast<int16_t>(x), y = static_cast<int16_t>(y);
        width = static_cast<int16_t>(width), height = static_cast<int16_t>(height);
    }
    if (group < 0) {
        if (LayerRecord* r = layerRecord(c, index)) {
            r->width = static_cast<int16_t>(static_cast<int>(width)), r->height = static_cast<int16_t>(static_cast<int>(height));
        }
    } else if (index >= 0 && index < perGroup()) {
        if (PictureRecord* r = pictureRecord(c, group, index)) {  // no test for the group
            if (parts) r->source = {x, y, width, height};
            else r->source[2] = width, r->source[3] = height;
        }
    }
    if (script().jumping() || c.recordsOnly) return;
    Screen& screen = engine_.screen();
    if (group < 0) {
        // The size as it is, not from the script's pixels to the screen's.
        if (index < 0 || index > 31) return;
        screen.layer(index).asked.width = static_cast<int>(width), screen.layer(index).asked.height = static_cast<int>(height);
    } else if (group < screen.facesGroup() + 1 && index >= 0 && index < perGroup()) {
        screen.picture(group, index).asked.source = {x, y, width, height};
    }
}

// 100 EVSCROLL: the picture goes along when the scene is looked at (EvScroll). Kanon.exe 0x14019e840, CARTAGRA.exe 0x1401fece0, AIR.exe 0x14019fde0.
void ScriptCommands::followsScroll(Context& c, int group, int index, bool on) {
    if (group < 0 || index < 0 || index >= perGroup()) return;
    if (PictureRecord* r = pictureRecord(c, group, index)) r->scrolls = on;  // no test for the group
    if (script().jumping() || c.recordsOnly || group >= engine_.screen().facesGroup()) return;
    engine_.screen().picture(group, index).asked.flag1288 = on ? 1 : 0;
}

// 101 COLORLEVEL. Kanon.exe 0x14019e8c0, CARTAGRA.exe 0x1401fed60, LUNARiA.exe 0x14019a230, AIR.exe 0x14019fe60.
void ScriptCommands::colourLevel(Context& c, int group, int index, int amount, int r, int g, int b) {
    if (group < 0 || index < 0 || index >= perGroup()) return;
    if (PictureRecord* record = pictureRecord(c, group, index)) {  // no test for the group
        record->level = {static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b), static_cast<uint8_t>(amount)};
    }
    if (script().jumping() || c.recordsOnly || group >= engine_.screen().facesGroup() + 1) return;
    auto& asked = engine_.screen().picture(group, index).asked;
    asked.level = true;
    asked.levelColor = rules_.levelColour(amount, r, g, b);
}

// 102 NEGA. Kanon.exe 0x14019e9a0, CARTAGRA.exe 0x1401fee50, AIR.exe 0x14019ff40.
// The records keep the lowest bit of the operand, the pictures take any number but 0.
void ScriptCommands::negative(Context& c, int group, int index, int on) {
    const bool lowest = (on & 1) != 0;
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        r->negative = lowest, r->used = true;
    } else if (index >= 0 && index < perGroup()) {
        if (PictureRecord* r = pictureRecord(c, group, index)) r->negative = lowest, r->newNegative = static_cast<int16_t>(on);
    }
    if (script().jumping() || c.recordsOnly) return;
    Screen& screen = engine_.screen();
    if (group < 0) {
        screen.layer(index).asked.negative = static_cast<int8_t>(on);
    } else if (group < screen.facesGroup() + 1 && index >= 0 && index < perGroup()) {
        screen.picture(group, index).asked.negative = static_cast<int8_t>(on);
    }
}

// 103 TONECURVE. Kanon.exe 0x14019eaa0 (read in the machine code), CARTAGRA.exe 0x1401fef50.
void ScriptCommands::toneCurve(Context& c, int group, int index, int number) {
    if (group < 0 || index < 0 || index >= perGroup()) return;
    if (PictureRecord* r = pictureRecord(c, group, index)) r->curve = static_cast<uint8_t>(number);  // no test for the group
    if (script().jumping() || c.recordsOnly || group > engine_.screen().facesGroup()) return;
    engine_.screen().picture(group, index).asked.curve = static_cast<uint8_t>(number);
}

// 106 QUAKE. Kanon.exe 0x14019dff0, CARTAGRA.exe 0x1401fe410, which has a slot as an operand of its own (ScriptRules::quakeHasSlot):
// from 0 on it says which of the record's motions is taken, too. Below 0, as Kanon.exe always has it, the slot is the motion's.
// One without an end (runs and fadeRuns 0) is kept as a motion; an amount of 0 ends those; one with an end only marks the record.
void ScriptCommands::quake(Context& c, int group, int index, int type, int frames, float amount, int direction, int runs, int fadeRuns,
                           float vibration, int slot) {
    if (engine_.screen().rules().early) return EarlyScene(*this, c).quake(group, index, type, frames, static_cast<int>(amount), direction, runs, fadeRuns);
    const uint16_t length = static_cast<uint16_t>(frames);
    int which = std::max(slot, 0);
    if (which > 1) return;  // the exe would write behind the two motions (exe slip); no script does
    if (group < 0) {
        LayerRecord* r = layerRecord(c, index);
        if (!r) return;
        if (amount == 0.0f) {
            const int v = static_cast<int16_t>(static_cast<int>(vibration * 100.0f));
            const int16_t a = static_cast<int16_t>(static_cast<int>(amount * 100.0f));
            for (LayerMotion& m : r->motion) {
                if (m.kind != 15) continue;
                r->used = true;
                m.kind = 0, m.frames = length, m.a = static_cast<int16_t>(type), m.b = a;
                m.x = static_cast<float>(direction), m.y = static_cast<float>(v);
            }
        } else if (runs == 0 && fadeRuns == 0) {
            const float a = amount * 100.0f, v = vibration * 100.0f;
            // The second motion only if the first is a quake already; else the first, whatever it holds.
            if (slot < 0) which = r->motion[0].kind == 15 ? 1 : 0;
            r->used = true;
            LayerMotion& m = r->motion[static_cast<size_t>(which)];
            m.kind = 15, m.frames = length, m.a = static_cast<int16_t>(type), m.b = static_cast<int16_t>(static_cast<int>(a));
            m.x = static_cast<float>(direction);
            m.y = static_cast<float>(static_cast<int>(static_cast<int16_t>(static_cast<int>(v))));
            r->shaken = 1;
        } else {
            if (script().maySkipScene()) return;
            r->shaken = 1;
        }
    } else {
        if (index < 0 || index >= perGroup()) return;
        vibration = 0.0f;  // a picture's quake has none
        PictureRecord* r = pictureRecord(c, group, index);  // the exe has no test for the group
        if (amount == 0.0f) {
            const float a = amount * 100.0f;
            if (r) {
                for (PictureMotion& m : r->motion) {
                    if (m.kind != 15) continue;
                    m.kind = 0, m.frames = length, m.a = static_cast<float>(type), m.b = a;
                    m.x = static_cast<float>(direction), m.y = 0.0f;
                }
            }
        } else if (runs != 0 || fadeRuns != 0) {
            if (script().maySkipScene()) return;
            if (r) r->shaken = 1;
        } else if (r) {
            const float a = amount * 100.0f;
            if (slot < 0) which = r->motion[0].kind != 0 ? 1 : 0;
            PictureMotion& m = r->motion[static_cast<size_t>(which)];
            m.kind = 15, m.frames = length, m.a = static_cast<float>(type), m.b = a;
            m.x = static_cast<float>(direction), m.y = 0.0f;
        }
    }
    if (script().jumping() || c.recordsOnly) return;
    engine_.screen().quake(group, index, type, frames, amount, direction, runs, fadeRuns, vibration, which);
}

namespace {
// Kanon.exe's picture of the date: the name is a format in the player's exe with one number of two digits.
constexpr uint64_t kKanonDateFormat = 0x14048d950;
// AIR.exe has two of them, for a day of variable 6003 below 16 and from 16 on, and a picture that comes with it (0x14019a1df).
constexpr uint64_t kAirDateFormat = 0x140485c78, kAirDateFormatFrom16 = 0x140485c68;
constexpr uint16_t kAirSecondPicture = 0x634a;

std::string dateName(const std::string& format, int32_t number) {
    const size_t at = format.find("%02d");
    if (at == std::string::npos || format.find('%') != at || format.find('%', at + 1) != std::string::npos) {
        fail("Luca System: the exe's name for the date's picture is not what was expected");
    }
    char digits[16];
    std::snprintf(digits, sizeof digits, "%02d", number);
    return format.substr(0, at) + digits + format.substr(at + 4);
}
}  // namespace

// HarmoniaFHD.exe 0x1402da990: a number's two pictures. Their names are formats in the player's exe; -1 for one that isn't there.
std::pair<int, int> harmoniaPictures(Engine& engine, int number) {
    constexpr uint64_t kPlain = ExeImage::kHere | 0x14047faa0, kBehind = ExeImage::kHere | 0x14047fae0;
    if (!identifyExe(*engine.exe).knownBuild) fail("Luca System: this build of HarmoniaFHD.exe is not known, a picture's name can't be found");
    const auto find = [&](uint64_t format) {
        return engine.files->find(FileKind::Images, dateName(engine.exe->string(format), number)).value_or(-1);
    };
    return {find(kPlain), find(kBehind)};
}

// DRAW and WIPE: the records take what was said since the last one, and the screen begins to change. Kanon.exe 0x140198630,
// CARTAGRA.exe 0x1401f9180, LUNARiA.exe 0x140194610, AIR.exe 0x140199cd0. Kanon.exe's and AIR.exe's were read line by line; the others'
// differences are those screen.md 15.4 names (ScriptRules: slowWhenPicturesGo, slowExceptFrames, alwaysSetsSepia, datePicture).
void ScriptCommands::draw(Context& c, int frames, int param, int kind, int a, int b, int mask, bool goOn) {
    Script& s = script();
    Screen& screen = engine_.screen();

    if (rules_.slowWhenPicturesGo && frames != rules_.slowExceptFrames) {
        // A picture of group 1 goes (INIT, no new one) while the background stays: 30 frames.
        bool slow = false;
        for (int i = 0; i < perGroup(); ++i) {
            const Image& image = screen.picture(1, i);
            if (image.picture != 0 && image.asked.init && image.asked.picture == 0) slow = true;
        }
        const Image& back = screen.picture(0, 0);
        if (back.asked.picture != 0 && back.picture != back.asked.picture) slow = false;
        if (slow) frames = 30;
    }

    // A picture goes with the next change, as by INIT; a STOP that is asked of it stays.
    const auto takeAway = [](Image& image) {
        if (image.stateNow() == -1) return;
        const uint8_t stop = image.asked.stop;
        image.asked.toneAsked = false;
        if (image.asked.picture != 0 || image.asked.init || image.anythingAsked()) image.clearAsked();
        image.asked.init = true;
        image.asked.x[0] = kUnset, image.asked.y[0] = kUnset;
        image.asked.stop = stop;
    };
    if (rules_.datePicture == ScriptRules::DatePicture::Kanon) {
        // The date on the scene: picture 0 of group 5, on layer 2, while variable 1 is set and the background is one of the
        // game's places (numbers 1 to 0x74, 0x7b, 0x7c).
        const uint16_t background = c.records.picture(0, 0).picture;
        PictureRecord& record = c.records.picture(5, 0);
        Image& image = screen.picture(5, 0);
        if (c.read(1) != 0 && (static_cast<uint16_t>(background - 1) < 0x74 || (background > 0x7a && background < 0x7d))) {
            if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: this build of Kanon.exe is not known, the date's picture can't be found");
            const std::string name = dateName(engine_.exe->string(kKanonDateFormat), c.read(6001));
            const int id = engine_.files->find(FileKind::Images, name).value_or(-1);
            if (id > 0 && image.picture != id) {
                if (s.jumpState != 1) {
                    screen.stopMoves(-1, -1, 0);
                    screen.loadPicture(5, 0, id, 2, 0, 0, 0, 0);
                }
                record.picture = static_cast<uint16_t>(id);
            }
        } else {
            takeAway(image);
            record.picture = 0;
        }
    } else if (rules_.datePicture == ScriptRules::DatePicture::Air) {
        // The same in AIR.exe: picture 0 of group 6 while variable 70 is set and the background is 1 to 0x78 or 1001 to 1006.
        // Variable 6003 is the day: below 16 of one month, else of the month before. With variable 100 a second picture, 0 of
        // group 1 on layer 3, comes with it and the date stands 64 lines lower.
        const uint16_t background = c.records.picture(0, 0).picture;
        const bool place = static_cast<uint16_t>(background - 1) <= 0x77 || (background >= 0x3e9 && background <= 0x3ee);
        PictureRecord& record = c.records.picture(6, 0);
        Image& image = screen.picture(6, 0);
        if (c.read(70) != 0 && place) {
            if (!identifyExe(*engine_.exe).knownBuild) fail("Luca System: this build of AIR.exe is not known, the date's picture can't be found");
            const int32_t day = c.read(6003);
            const std::string name = dateName(engine_.exe->string(day < 16 ? kAirDateFormat : kAirDateFormatFrom16), day);
            const int id = engine_.files->find(FileKind::Images, name).value_or(-1);
            if (id > 0 && image.picture != id) {
                if (s.jumpState != 1) {
                    screen.stopMoves(-1, -1, 0);
                    screen.loadPicture(6, 0, id, 2, 0, -10, c.read(100) != 0 ? 54 : -10, 0);
                    if (image.asked.picture == 0) image.finishMove(2);  // (never: loadPicture() has just asked for one)
                    if (screen.layer(0).gliding()) image.finishMove();
                    image.asked.x[2] = image.asked.y[2] = 16;
                }
                record.picture = static_cast<uint16_t>(id);
            }
        } else {
            takeAway(image);
            record.picture = 0;
        }
        Image& second = screen.picture(1, 0);
        PictureRecord& secondRecord = c.records.picture(1, 0);
        if (c.read(100) != 0 && place) {
            if (second.picture != kAirSecondPicture) {
                if (s.jumpState != 1) screen.loadPicture(1, 0, kAirSecondPicture, 3, 0, 0, 0, 0);
                secondRecord.picture = kAirSecondPicture;
            }
        } else {
            takeAway(second);
            secondRecord.picture = 0;
        }
    }

    if (rules_.datePicture == ScriptRules::DatePicture::LittleBusters) {  // LITBUS_WIN32.exe 0x5170b0 does no more than this
        earlyBackground(c);
        if (s.jumpState == 1) return;
        if (mask < 0) screen.startDraw(frames, param, kind, a, b, goOn);
        else screen.startWipe(mask, param, frames, kind, b);
        return;
    }

    if (rules_.drawCommits) c.records.takeScales();

    if (s.jumpState == 1 || c.recordsOnly) {
        c.write(kVarPictureNotSeen, 0);
    } else {
        // The colours of SEPIA_COLOR, when they are not the ones in use (the exe's test: the colour differs, or all four bytes
        // of the offsets do).
        const SepiaTone& now = engine_.canvas->sepia();
        auto byte = [](uint32_t word, int n) { return static_cast<uint8_t>(word >> (8 * n)); };
        bool differs = c.sepia.color != now.color;
        if (!differs) {
            differs = true;
            for (int n = 0; n < 4; ++n) differs = differs && byte(c.sepia.offset, n) != byte(now.offset, n);
        }
        if (differs || rules_.alwaysSetsSepia) screen.askSepiaTone(c.sepia);
        if (mask < 0) screen.startDraw(frames, param, kind, a, b, goOn);
        else screen.startWipe(mask, param, frames, kind, b);
    }
    // The exe's last loop takes the places and the alpha of all 90 records once more: a part of commit(), which every caller ran
    // just before (0x140198d70), so that only what the date's picture changed is left for it.
    if (rules_.drawCommits) c.records.commit();
}

// 74 DRAW. In the switch: Kanon.exe 0x14018e884.
void ScriptCommands::draw(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    if (s.jumping()) {
        c.records.commit();  // 0x140198d70
        draw(c, 0, 0, -1, -1, -1, -1, false);
        return;
    }
    int frames = in.u16();
    const int kind = in.i16(-1), param = in.i16();
    // 0xffff frames: only one picture or layer (or one group, or all layers) takes what is asked of it, at once.
    bool one = false;
    int group = kUnset, index = kUnset;
    if (frames == 0xffff) {
        one = true;
        group = in.s8(kUnset), index = in.s8(kUnset);
        frames = 0;  // the exe takes a register here that holds 0 at this point (0x14018e8f0)
    }
    if (screen.busy() && !(frames == 0 && !screen.list().pictureAsked() && screen.takenOver())) {
        waitForScreen(s, c);
        return;
    }
    if (c.olderText >= 0) {
        c.machine().readFlags.mark(c.scriptNumber(), c.olderText);
        c.olderText = -1;
    }
    const int a = in.i16(-1), b = in.i16(-1), goOn = in.i16(1);
    c.running = goOn != 0;
    c.records.commit();

    bool goesOn = true;  // LAB_18eca7 is reached with +0x120 as it is; else it becomes 1
    if (!s.runsQuietly() && one && group != kUnset) {
        auto applyLayer = [&](int i) {
            Layer& layer = screen.layer(i);
            if (layer.asked.init) layer.reset();  // 0x140140870
            layer.apply();                        // 0x1401413b0
        };
        auto applyPicture = [&](Image* image) {
            if (!image) return;
            if (image->asked.init) image->init();              // 0x140107710
            if (image->asked.picture != 0) screen.load(*image);  // 0x140355680
            image->apply();                                    // 0x14010d430
        };
        if (group < 0) {
            if (index != kUnset) {
                if (index >= 0 && index < 32) applyLayer(index);
            } else {
                for (int i = 0; i < 32; ++i) applyLayer(i);
            }
        } else if (index != kUnset) {
            applyPicture(screenPicture(screen, group, index));
        } else {
            for (int i = 0; i < perGroup(); ++i) applyPicture(screenPicture(screen, group, i));
        }
    } else {
        s.mayShorten();  // asked and not used
        draw(c, frames, param, kind, a, b, -1, c.running);
        if (s.mayShorten() && !s.runsQuietly()) {
            // Skipping: the script runs on in this frame only if a message, a wait or a voice comes next.
            goesOn = false;
            s.look = c;
            bool found = true;
            do {
                if (!s.look.started) {
                    found = false;
                    break;
                }
                s.look.fetch();
            } while (s.look.runOwn());
            if (found) {
                const int next = s.look.command();
                if (next == 124) {
                    // TASK: a task that lets messages go on over it. The exe hands the running context to 0x1401ae4e0 here, not
                    // the one that looked ahead: the task's number is read behind this command's own operands (exe slip, kept).
                    const Task* task = s.askedTask(c);
                    if (task && task->overMessages) c.running = false;
                } else if (!(next == 36 || next == 37 || next == 43 || next == 48 || next == 72 || next == 113)) {
                    c.running = false;
                }
            }
        } else {
            c.running = false;
            goesOn = false;
            if (frames == 0 && !s.runsQuietly()) {
                // At once and a MESSAGE next: no frame passes between them.
                s.look = c;
                s.look.fetch();
                if (!s.look.runOwn() && s.look.command() == 36) goesOn = true;
            }
        }
    }
    if (goesOn) c.running = true;

    if (c.textPending) {
        // The text before this picture counts as read: now when skipping, else once the picture has been shown.
        if (!s.mayShorten()) {
            c.olderText = c.textNumber;
        } else {
            c.machine().readFlags.mark(c.scriptNumber(), c.textNumber);
            s.lastNumber = -1, s.lastScript = -1;  // 0x14017e980
        }
    }
    c.textPending = false;
    c.drawnSinceText = true;
    // The faces of the message window take what is asked of them.
    for (int i = 0; i < perGroup(); ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        if (face.asked.init) face.init();
        else if (face.drawWaits()) face.apply();  // 0x14010d0b0, 0x14010d430
    }
}

// 75 WIPE: the change goes by a mask picture. In the switch: Kanon.exe 0x14018edb9.
void ScriptCommands::wipe(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    if (s.jumping()) {
        c.records.commit();
        draw(c, 0, 0, -1, -1, -1, -1, false);
        return;
    }
    if (screen.busy()) {
        s.waiting = 1;
        c.repeat();
        return;
    }
    const int kind = in.i16(), mask = in.i16(), frames = in.u16(), param = in.i16();
    const int edge = rules_.wipeHasEdge ? in.i16(-1) : -1;  // how wide the mask's soft edge is; Transition makes the width of it
    if (mask != 0 && !engine_.loader->pictureLoaded(mask)) {
        engine_.loader->requestPicture(mask);  // 0x1400d10a0
        c.repeat();                            // 0x14018dee2
        return;
    }
    if (c.olderText >= 0) {
        c.machine().readFlags.mark(c.scriptNumber(), c.olderText);
        c.olderText = -1;
    }
    c.records.commit();
    draw(c, frames, param, kind, -1, edge, mask, false);
    if (!s.mayShorten()) {
        c.running = false;
    } else {
        Context ahead = Context::light(c);
        bool found = true;
        do {
            if (!ahead.started) {
                found = false;
                break;
            }
            ahead.fetch();
        } while (ahead.runOwn());
        const int next = ahead.command();
        if (found && !(next == 36 || next == 43 || next == 72)) c.running = false;
    }
    if (c.textPending) {
        if (s.mayShorten()) {
            c.machine().readFlags.mark(c.scriptNumber(), c.textNumber);
            s.lastNumber = -1, s.lastScript = -1;
        } else {
            c.olderText = c.textNumber;
        }
    }
    c.textPending = false;
}

// 72 WAIT: for so many frames, or (below 0) until nothing moves. In the switch: Kanon.exe 0x14018ef4b. What is asked of the
// screen is drawn first, as by a DRAW without frames.
void ScriptCommands::wait(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    const int frames = in.i16(-1), flags = in.i16(), group = in.s8(-1), index = in.s8(-1);
    if ((flags & 2) != 0 && s.marks.goOnAnswer == 0) s.marks.goOnAnswer = 1;  // the player may end it
    if ((flags & 4) != 0) c.waits.pictureFlag = true;
    if (s.jumping()) {
        c.records.commit();  // 0x140198d70
        return;
    }
    auto waitOn = [&] {
        s.waiting = 2;
        c.repeat();
    };
    if ((screen.busy() && !screen.takenOver()) || engine_.messageWin().window.fadesOut()) return waitOn();  // 0x140138e70
    if ((flags & 2) != 0 && s.mayShorten()) return;

    const bool pending = screen.anythingPending();  // 0x1401f1030
    // Whoever waits for a new picture is told now (0x1414ccf50).
    {
        std::vector<std::function<void()>> calls;
        calls.swap(screen.opened);
        for (auto& call : calls) call();
    }
    // The files of the pictures that are asked for: -1 some picture, 1 only plain colours, 0 none.
    int asked = 0;
    bool allThere = true;
    for (int g = 0; g < screen.facesGroup(); ++g) {
        for (int i = 0; i < perGroup(); ++i) {
            const int picture = screen.picture(g, i).asked.picture;
            if (picture < Screen::kWhite) {
                if (picture != 0) {
                    asked = -1;
                    if (!screen.fileThere(picture)) {
                        screen.askForPicture(picture);
                        allThere = false;
                    }
                }
            } else if (asked == 0) {
                asked = 1;
            }
        }
    }
    if (c.marks.cont) {
        for (int i = 0; i < perGroup(); ++i) {
            const int picture = screen.picture(screen.facesGroup(), i).asked.picture;
            if (picture != 0 && !screen.fileThere(picture)) {
                screen.askForPicture(picture);
                allThere = false;
            }
        }
    }
    if (asked < 0 && !allThere) {
        c.repeat();
        return;
    }
    if (asked != 0 || allThere) {
        // The pictures are put into their places when all their textures are made, or at once when skipping.
        bool ready = true;
        for (int g = 0; g < screen.facesGroup(); ++g) {
            for (int i = 0; i < perGroup(); ++i) {
                const int picture = screen.picture(g, i).asked.picture;
                if (picture == 0 || !engine_.files->has(FileKind::Images, picture)) continue;
                if (!engine_.textures->hasPicture(picture)) ready = false;
                const int base = static_cast<int>(engine_.files->value(FileKind::Images, image_value::kBase, picture));
                if (!engine_.textures->hasPicture(base)) ready = false;
            }
        }
        if (ready || s.maySkipScene()) {
            for (int g = 0; g < screen.facesGroup(); ++g) {
                for (int i = 0; i < perGroup(); ++i) screen.load(screen.picture(g, i));  // 0x140355680
            }
        }
    }
    for (int i = 0; i < perGroup(); ++i) {
        Image& face = screen.picture(screen.facesGroup(), i);
        if (face.asked.picture == 0 && face.drawWaits()) {
            face.apply();
            c.running = false;
        }
    }
    auto drawPending = [&] {
        if (!pending) return;
        if (!screen.busy() || screen.takenOver()) {
            c.records.commit();
            draw(c, 0, 0, -1, -1, -1, -1, false);
        }
        c.running = false;
    };
    if (frames < 0) {
        s.waiting = 2;
        drawPending();
        if (screen.stillMoves(group, index, flags & 1)) return waitOn();
        s.waiting = 0;
    } else {
        if (rules_.waitEndsFinishing && s.marks.runMode == RunMarks::kFinish && engine_.messageWin().following().onlyEnd) {
            s.setRunMode(RunMarks::kNone);
        }
        drawPending();
        if (!s.mayShorten()) {
            if (c.marks.cont) c.waits.countMode = 2;
            c.waits.pictureFrames = static_cast<double>(frames) + c.waits.frames;
            c.waits.frames = 0.0;
            c.waits.skipSwitch = 0;
            c.running = false;
        }
    }
    if (c.marks.cont) engine_.messageWin().takeFaces();  // 0x1401dcfe0
    if (s.mayShorten() && !s.restoringOrLoaded() && !s.runsQuietly()) {
        // Skipping: the script runs on in this frame only if a message, a line or a wait comes next.
        s.look = c;
        bool found = true;
        do {
            if (!s.look.started) {
                found = false;
                break;
            }
            s.look.fetch();
        } while (s.look.runOwn());
        if (found) {
            const int next = s.look.command();
            if (next == 124) {
                // The exe hands the running context to 0x1401ae4e0 here, not the one that looked ahead: the task's number is
                // read behind this command's own operands (exe slip, kept).
                const Task* task = s.askedTask(c);
                if (task && task->overMessages) c.running = false;
            } else if (!(next == 36 || next == 43 || next == 72)) {
                c.running = false;
            }
        }
    }
    s.context().leaveText();  // 0x1402081b0
    if ((flags & 2) == 0) s.marks.goOnAnswer = 0;
}

// 73 WAIT_BSKIP. In the switch: Kanon.exe 0x14018f548.
void ScriptCommands::waitSkippable(Context& c) {
    Script& s = script();
    if (s.jumping()) return;
    OperandReader& in = c.operands();
    const int frames = in.i16(), mode = in.i16();
    c.waits.countMode = mode;
    bool skips = s.maySkipScene();
    if (c.waits.countMode < 0) {
        // Nothing shortens this wait: every kind of skipping ends, and what is held now doesn't count.
        s.marks.skipKeyHeld = false;
        s.setRunMode(RunMarks::kNone);
        s.marks.finishText = 0;
        s.marks.skipping = false;
        s.marks.fastestSkip = false;  // not in Kanon.exe, where nothing ever sets it
        s.marks.skipAsked = false;
        engine_.input->keys.use(~uint64_t{0});  // 0x14003e280
        engine_.input->pointers.use(0);         // 0x1402a6970
        skips = false;
        c.running = false;
    }
    if (frames != 0 && !skips) {
        c.holdFor(frames, true);  // 0x14019f240
        c.waits.skipSwitch = 1;
        c.running = false;
    }
}

// 92 CUSTOMMOVE: a movement the exe has under a number. Kanon.exe 0x1402f8890, CARTAGRA.exe 0x14035bd60, AIR.exe 0x1402f78c0:
// they know number 5 alone (the other numbers only stand in the record); what differs in CARTAGRA.exe is in the record's
// setCustomMove(). LUNARiA.exe 0x1402e4bd0 has a list of its own.
int ScriptCommands::perGroup() const { return engine_.screen().perGroup(); }

void ScriptCommands::customMove(Context& c, int group, int index, int id, int64_t data, bool reset, bool rebuilding, int slot, std::array<int32_t, 3> more) {
    Screen& screen = engine_.screen();
    const RecordForm& form = c.records.form();
    PictureRecord* picture = group >= 0 ? pictureRecord(c, group, index) : nullptr;
    LayerRecord* layer = group < 0 ? layerRecord(c, index) : nullptr;
    // The exe writes outside its records for a group or an index it doesn't have.
    if (!picture && !layer) fail("Luca System: CUSTOMMOVE for a picture that is not there");
    if (rules_.customMoveTwice) {
        // KOUSAI_TOSHI.exe 0x140337aa0. The movements are custom_moves_kousai.cpp's. A number taken away clears the record's data,
        // one that is not recorded its id only.
        if (slot < 0 || slot > 1) fail("Luca System: CUSTOMMOVE for a slot that is not there");
        const auto record = [&](auto& r) {
            if (id == 0) r.setCustomMove(slot, 0, form);
            else (slot == 0 ? r.custom : r.custom2).id = kousaiRecordsCustomMove(id, static_cast<int32_t>(data), more[2], layer != nullptr) ? static_cast<uint16_t>(id) : uint16_t{0};
        };
        if (picture) record(*picture);
        else record(*layer);
        if (id == 0 || id == 26) {
            screen.customMove(group, index, 0, 0, false, false, slot);
        } else if (engine_.images->customMoves.contains(id)) {
            screen.customMove(group, index, id, data, false, rebuilding, slot, false, more);
        } else if ((id >= 1001 && id <= 1018) && unreadMoves_.insert(id).second) {
            // No script of the game uses 1001 to 1005, 1007, 1012, 1013 and 1018.
            engine_.log("Luca System: the movement " + std::to_string(id) + " of this game is left out, the picture rests");
        }
        return;
    }
    if (rules_.customMoveList) {
        // LUNARiA.exe 0x1402e4bd0. The movements are ImageWorld::customMoves (custom_moves_lunaria.cpp).
        const CustomMoveRecording recorded = lunariaCustomMoveRecording(id, data);
        const auto number = static_cast<uint16_t>(id);
        if (picture) {
            picture->setCustomMove(slot, recorded != CustomMoveRecording::None ? number : uint16_t{0}, form);
        } else {
            layer->setCustomMove(slot, recorded == CustomMoveRecording::PicturesAndLayers ? number : uint16_t{0}, form);
            // The exe counts from group -1: a whole group too early. What falls in front of the records is left out.
            if (recorded == CustomMoveRecording::PicturesOnly && index >= perGroup()) {
                if (PictureRecord* other = pictureRecord(c, index / perGroup() - 1, index % perGroup())) other->setCustomMove(slot, number, form);
            }
        }
        if (!lunariaHasCustomMove(id)) return;
        if (engine_.game != LucaGame::Lunaria && id > 206 && id != 1200) {
            // Data: LOOPERS has 207 to 220 and Summer Pockets REFLECTION BLUE 207 and 208, movements of their own in code that
            // can't be read. The picture rests. Not checked in LOOPERS.exe, SummerPocketsRB.exe.
            if (unreadMoves_.insert(id).second) engine_.log("Luca System: the movement " + std::to_string(id) + " of this game is not known, the picture rests");
            return;
        }
        // While empty texts are passed over (0x140599184) there is no 224.
        if (id == 224 && script().marks.emptyTexts != 0) return;
        // "reset" is not handed on; "rebuilding" not by 0 and 14; WAIT waits for 202 and 203 alone.
        screen.customMove(group, index, id, id == 0 ? 0 : data, false, rebuilding && id != 0 && id != 14, slot, id == 202 || id == 203);
        return;
    }
    if (picture) picture->setCustomMove(slot, static_cast<uint16_t>(id), form);
    else layer->setCustomMove(slot, static_cast<uint16_t>(id), form);
    if (id == 0) {
        screen.customMove(group, index, 0, 0, false, false, 0);
    } else if (id == 5) {
        screen.customMove(group, index, 5, data, reset, rebuilding, slot);
    }
}

// ---- the switch -----------------------------------------------------------------------------------------------------

// Cases 53 to 106 of Kanon.exe 0x14018de40 (CARTAGRA.exe 0x1401ee3f0, LUNARiA.exe 0x140189c80, AIR.exe 0x14018f3b0).
bool ScriptCommands::sceneCommand(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    // The picture's file has to be in memory first, and the one that is still asked of the place.
    auto filesThere = [&](int group, int index, int picture) {
        if (!screen.fileThere(picture)) {
            screen.askForPicture(picture);
            c.repeat();
            return false;
        }
        // For a layer the exe looks at the place group * 10 + index before the pictures (exe slip).
        if (Image* image = screenPicture(screen, group, index); image && image->asked.picture != 0 && !screen.fileThere(image->asked.picture)) {
            screen.askForPicture(image->asked.picture);
            c.repeat();
            return false;
        }
        return true;
    };

    switch (c.command()) {
    case 53: {  // INIT
        if (screen.busy() && !s.jumping()) return waitForScreen(s, c), true;
        const int group = in.s8(kUnset), index = in.s8(-1);
        initPictures(c, group, index);
        return true;
    }
    case 54: {  // STOP
        const int group = in.s8(), index = in.s8(), kind = in.s8();
        stopMoves(c, group, index, kind);
        return true;
    }
    case 55: {  // IMAGELOAD
        const int group = in.s8();
        if (group != screen.facesGroup() && screen.busy() && !s.jumping()) return waitForScreen(s, c), true;
        const int index = in.s8(), picture = in.u16(), layer = in.s8(), flip = in.s8();
        float x = in.f32OrMissing(kNoPlace), y = in.f32OrMissing(kNoPlace);
        const int order = in.i16(), keep = in.s8();
        // Not given: 0, or with `keep` where the record has it.
        const LayerRecord* lr = group < 0 ? layerRecord(c, index) : nullptr;
        const PictureRecord* pr = group >= 0 ? pictureRecord(c, group, index) : nullptr;
        if (x == kNoPlace) {
            x = 0.0f;
            if (keep != 0) x = group < 0 ? (lr ? static_cast<float>(lr->x) : 0.0f) : (pr ? pr->x[0] : 0.0f);
        }
        if (y == kNoPlace) {
            y = 0.0f;
            if (keep != 0) y = group < 0 ? (lr ? static_cast<float>(lr->y) : 0.0f) : (pr ? pr->y[0] : 0.0f);
        }
        if (!s.jumping() && !filesThere(group, index, picture)) return true;
        loadPicture(c, group, index, picture, layer, flip, x, y, order, keep != 0);
        return true;
    }
    case 56: {  // IMAGEUPDATE
        if (screen.busy() && !s.jumping()) return waitForScreen(s, c), true;
        const int group = in.s8(), index = in.s8(), picture = in.u16();
        // What is not given stays as the record has it. For a layer the exe reads these from memory that isn't a record.
        const PictureRecord* pr = group >= 0 ? pictureRecord(c, group, index) : nullptr;
        const int layer = in.s8(pr ? pr->layer : 0), flip = in.s8(pr ? pr->flip & 0x1f : 0);
        float x = in.f32(kNotGiven), y = in.f32(kNotGiven);
        if (x == kNoPlace) x = kNotGiven;
        if (y == kNoPlace) y = kNotGiven;
        int order = in.i16(pr ? pr->order : 0);
        if (order == 0x7fff) order = pr ? pr->order : 0;
        const int onlyIfShown = in.s8();
        if (!s.jumping() && !filesThere(group, index, picture)) return true;
        if (onlyIfShown != 0) {
            const Image* image = screenPicture(screen, group, index);
            if (image && image->picture == 0) return true;
        }
        updatePicture(c, group, index, picture, layer, flip, x, y, order, onlyIfShown != 0);
        return true;
    }
    case 58: {  // MOVE
        if (!s.jumping() && screen.busy() && !screen.takenOver()) return c.repeat(), true;
        const int group = in.s8(), index = in.s8(), slot = in.s8();
        const bool bits = engine_.motionRules.moveKinds == MotionRules::MoveKinds::Bits;  // CARTAGRA.exe reads 16 bits
        const int kind = bits ? in.i16() : in.s8(), frames = in.u16();
        float x0 = 0.0f, y0 = 0.0f;  // what the record has
        if (group < 0) {
            if (const LayerRecord* r = layerRecord(c, index)) x0 = static_cast<float>(r->x), y0 = static_cast<float>(r->y);
        } else if (const PictureRecord* r = pictureRecord(c, group, index)) {
            x0 = r->x[0], y0 = r->y[0];
        }
        const float x = in.f32OrMissing(x0), y = in.f32OrMissing(y0);
        const int delay = in.i16();
        const bool atOnce = engine_.game == LucaGame::KousaiToshi && in.s8() != 0;
        move(c, group, index, slot, kind, frames, x, y, delay, atOnce);
        return true;
    }
    case 59: {  // MOVE_SKIP
        if (c.isMain() && !s.jumping()) {
            const int group = in.s8(), index = in.s8();
            finishMove(c, group, index);
        }
        // Kanon.exe, LUNARiA.exe and AIR.exe then run on into ARC, which reads its operands behind these two.
        if (!rules_.moveSkipEnds) goto arcOperands;
        return true;
    }
    case 57:  // ARC
    arcOperands : {
        const int group = in.s8(), index = in.s8(), frames = in.u16(), from = in.i16(), to = in.i16();
        const float radiusX = in.f32(), radiusY = in.f32();
        const int mode = in.i16();
        arc(c, group, index, frames, from, to, radiusX, radiusY, mode);
        return true;
    }
    case 60: {  // ROT
        const int group = in.s8(), index = in.s8(), frames = in.u16(), x = in.i16(), y = in.i16(), z = in.i16();
        rotate(c, group, index, frames, x, y, z);
        return true;
    }
    case 61: {  // PEND
        const int group = in.s8(), index = in.s8(), frames = in.u16(), count = in.i16(), x = in.i16(), y = in.i16(), z = in.i16();
        const int keep = in.i16();
        pend(c, group, index, frames, count, x, y, z, keep);
        return true;
    }
    case 62: {  // FADE
        const int group = in.s8(), index = in.s8(), alpha = in.u8(), frames = in.u16(), keep = in.s8(), turns = in.s8();
        const int delay = in.i16(), drop = in.s8(), easing = in.s8();
        fade(c, group, index, alpha, frames, keep, turns, delay, drop, easing);
        return true;
    }
    case 63: {  // SCALE
        const int group = in.s8(), index = in.s8(), frames = in.u16();
        const float x = in.f32(1.0f), y = in.f32(1.0f);
        const int thereAndBack = in.s8(), mode = in.s8();
        int centreX = in.i16(), centreY = in.i16();
        // 0x7fff and 0x7ffe: the left and the upper edge; 0x7ffd, 0x7ffc: the right and the lower one; 0x7ffb: the middle. By the
        // size of the picture the record has; for a layer the exe reads that from memory that isn't a record (0 here).
        const PictureRecord* pr = group >= 0 ? pictureRecord(c, group, index) : nullptr;
        const int id = pr ? pr->picture : 0;
        if (centreX == 0x7fff) centreX = 0;
        if (centreX == 0x7ffd) centreX = static_cast<int>(engine_.files->value(FileKind::Images, image_value::kWidth, id));
        if (centreX == 0x7ffb) centreX = static_cast<int>(engine_.files->value(FileKind::Images, image_value::kWidth, id) / 2);
        if (centreY == 0x7ffe) {
            centreY = 0;
        } else {
            if (centreY == 0x7ffc) centreY = static_cast<int>(engine_.files->value(FileKind::Images, image_value::kHeight, id));
            if (centreY == 0x7ffb) centreY = static_cast<int>(engine_.files->value(FileKind::Images, image_value::kHeight, id) / 2);
        }
        const int delay = in.i16(), easing = in.s8(), live = in.s8(), centreMode = in.s8(engine_.images->rules.zoomCentresFromOne ? 1 : kUnset);
        scale(c, group, index, frames, x, y, thereAndBack, mode, centreX, centreY, delay, easing, live, centreMode);
        return true;
    }
    case 64: {  // SHAKE
        const int group = in.s8(), index = in.s8(), length = in.u16(), swings = in.i16(), x = in.i16(), y = in.i16(), now = in.s8();
        const float vibration = in.half();
        const int wave = in.s8(1), delay = in.i16(), slot = in.s8(-1), wait = in.s8();
        if (rules_.shakeWaitsForScreen && now == 0 && !s.jumping() && screen.busy()) return c.repeat(), true;
        if (group >= 0 && group < screen.facesGroup()) {
            // A picture that shows nothing and gets nothing: no shake.
            const PictureRecord* pr = pictureRecord(c, group, index);
            if (pr && pr->picture == 0 && screen.picture(group, index).stateNow() == -1) return true;
        }
        if (wait != 0) {
            // Until the shakes of this picture are over, or a STOP is asked of it. 0x140196b20: pictures up to the faces only.
            Image* image = group >= 0 && group <= screen.facesGroup() ? screenPicture(screen, group, index) : nullptr;
            if (image && image->shakesWaited() && image->asked.stop == 0) return c.repeat(), true;
        }
        // Is the next command a SHAKE of the same picture? Then this one isn't the last of its row.
        bool last = true;
        {
            Context ahead = Context::light(c);
            ahead.fetch();
            if (!ahead.runOwn() && ahead.command() == 64) {
                const int nextGroup = ahead.operands().s8(), nextIndex = ahead.operands().s8();
                if (nextGroup == group && nextIndex == index) last = false;
            }
        }
        shake(c, group, index, length, swings, x, y, now, vibration, wave, delay, last, slot);
        return true;
    }
    case 65: {  // SHAKELIST
        if (rules_.shakeListNotWhenSkipping && s.maySkipScene(false)) return true;
        const int group = in.s8(), index = in.s8(), on = in.i16(), list = in.i16(), vibration = in.i16();
        shakeList(c, group, index, on != 0, list, vibration);
        return true;
    }
    case 66: {  // BASE
        const int group = in.s8(), index = in.s8(), x = in.i16();
        const LayerRecord* r = layerRecord(c, index);  // the exe has no test for the index
        const int y = in.i16(r ? r->y : 0);
        base(c, group, index, x, y);
        return true;
    }
    case 67: {  // MCMOVE
        const int group = in.s8(), index = in.s8(), frames = in.u16(), delay = in.i16();
        float x0 = 0.0f, y0 = 0.0f;  // what the record has
        if (group < 0) {
            if (const LayerRecord* r = layerRecord(c, index)) x0 = static_cast<float>(r->x), y0 = static_cast<float>(r->y);
        } else if (const PictureRecord* r = pictureRecord(c, group, index)) {
            x0 = r->x[0], y0 = r->y[0];
        }
        const float x = in.f32OrMissing(x0), y = in.f32OrMissing(y0);
        moveForEver(c, group, index, frames, x, y, delay);
        return true;
    }
    case 68: {  // MCARC
        const int group = in.s8(), index = in.s8(), frames = in.u16(), from = in.i16(), to = in.i16();
        const float radiusX = in.f32(), radiusY = in.f32();
        const int pause = in.i16();
        arcForEver(c, group, index, frames, from, to, radiusX, radiusY, pause);
        return true;
    }
    case 69: {  // MCROT
        const int group = in.s8(), index = in.s8(), frames = in.i16();
        rotateForEver(c, group, index, frames);
        return true;
    }
    case 70: {  // MCSHAKE
        const int group = in.s8(), index = in.s8(), length = in.u16(), swings = in.i16(), x = in.i16(), y = in.i16(), pause = in.i16();
        const float vibration = in.half();
        const int wave = in.s8();
        shakeForEver(c, group, index, length, swings, x, y, pause, vibration, wave);
        return true;
    }
    case 71: {  // MCFADE
        const int group = in.s8(), index = in.s8(), frames = in.u16(), from = in.u8(), to = in.u8(), pause = in.i16(), flag = in.s8();
        fadeForEver(c, group, index, frames, from, to, pause, flag != 0);
        return true;
    }
    case 79: {  // SCISSOR
        const int group = in.s8(), index = in.s8(), x = in.i16(), y = in.i16(), width = in.i16(), height = in.i16(), frames = in.i16();
        // The exes pass one more value on the stack, 0 (1 in CARTAGRA.exe), that no function was seen to read.
        scissor(c, group, index, x, y, width, height, frames);
        return true;
    }
    case 80: {  // DELAY
        const int group = in.s8(), index = in.s8(), frames = in.i16();
        delay(c, group, index, frames);
        return true;
    }
    case 81: {  // RASTER
        const int group = in.s8(), index = in.s8(), on = in.i16(), amplitude = in.i16(), length = in.i16(), period = in.i16();
        raster(c, group, index, on, amplitude, length, period);
        return true;
    }
    case 82: {  // TONE
        const int group = in.s8(), index = in.s8();
        const float r = in.half(), g = in.half(), b = in.half();
        tone(c, group, index, r, g, b);
        return true;
    }
    case 83: {  // SCALECOSSIN
        const int group = in.s8(), index = in.s8(), limit = in.i16(), now = in.s8(), runs = in.s8();
        const int periodX = in.i16(), periodY = in.i16(), a = in.i16(), b = in.i16(), d = in.i16(), e = in.i16(), sine = in.i16();
        if (now == 0) {
            const int periods = periodX << 8 | periodY;
            if (limit == 0) swing(c, group, index, periods, a, b, d, e, sine);
            else swingLimited(c, group, index, limit, periods, a, b, d, e, sine);
        } else if (group < 0) {
            // A layer's scale quakes at once, jump or not, `now` times and `runs` more to fade out (0x14019061b to 0x140190668).
            // With periodX frames each and by d hundredths; the other operands count for nothing.
            if (index >= 0 && index < 32) {
                screen.layer(index).scale.setQuake(periodX, static_cast<float>(d) / 100.0f, now, runs, 0.0f, 0.0f);
            }
        }
        return true;
    }
    case 84: {  // BMODE
        const int group = in.s8(), index = in.s8(), mode = in.s8();
        blendMode(c, group, index, mode);
        return true;
    }
    case 85: {  // SIZE
        const int group = in.s8(), index = in.s8(), width = in.i16();
        const LayerRecord* r = layerRecord(c, index);  // the exe has no test for the index
        const int height = in.i16(r ? r->y : 0);
        layerSize(c, group, index, width, height);
        return true;
    }
    case 86: {  // SPLINE
        const int group = in.s8(), index = in.s8(), forEver = in.i16(), path = in.i16();
        spline(c, group, index, forEver, path);
        return true;
    }
    case 87: {  // DISP
        const int group = in.s8(), index = in.s8(), on = in.s8();
        display(c, group, index, on != 0);
        return true;
    }
    case 88: {  // MASK
        const int group = in.s8(), index = in.s8(), maskGroup = in.s8(-1), kind = in.s8();  // not given: no mask
        mask(c, group, index, maskGroup, kind);
        return true;
    }
    case 89: {  // FACE
        if (c.isMain()) {
            const int picture = in.u16();
            loadPicture(c, screen.facesGroup(), 0, picture, 9, 0, 0.0f, 0.0f, 0, false);
            engine_.messageWin().takeFaces();  // 0x1401dcfe0
        }
        return true;
    }
    case 90: {  // SEPIA
        const int group = in.s8(), index = in.s8(), level = in.u8();
        sepia(c, group, index, level);
        return true;
    }
    case 91: {  // SEPIA_COLOR: for the next DRAW
        if (c.isMain()) {
            auto low = [](uint32_t& word, int b0, int b1, int b2) {
                word = (word & 0xff000000u) | (static_cast<uint32_t>(b0) & 0xff) | (static_cast<uint32_t>(b1) & 0xff) << 8 |
                       (static_cast<uint32_t>(b2) & 0xff) << 16;
            };
            const int r = in.u8(), g = in.u8(), b = in.u8();
            low(c.sepia.color, r, g, b);
            const int o0 = in.s8(), o1 = in.s8(), o2 = in.s8();
            low(c.sepia.offset, o0, o1, o2);
            const int g0 = in.s8(), g1 = in.s8(), g2 = in.s8();
            low(c.sepia.gamma, g0, g1, g2);
        }
        return true;
    }
    case 93: {  // SWAP
        const int group1 = in.s8(), index1 = in.s8(), group2 = in.s8(), index2 = in.s8();
        swapPictures(c, group1, index1, group2, index2);
        return true;
    }
    case 94:    // ADDCOLOR
    case 95: {  // SUBCOLOR: read and dropped (Kanon.exe 0x140020d80, an empty function)
        in.s8(), in.s8(), in.u8(), in.u8(), in.u8();
        return true;
    }
    case 96: {  // SATURATION
        const int group = in.s8(), index = in.s8();
        saturation(c, group, index, in.half());
        return true;
    }
    case 97: {  // CONTRAST
        const int group = in.s8(), index = in.s8();
        contrast(c, group, index, in.half());
        return true;
    }
    case 98: {  // PRIORITY
        const int group = in.s8(), index = in.s8(), order = in.i16();
        priority(c, group, index, order);
        return true;
    }
    case 99: {  // UVWH
        const int group = in.s8(), index = in.s8();
        if (c.records.form().sourceAsFloats) {
            const float x = in.f32(), y = in.f32(), width = in.f32(), height = in.f32();
            source(c, group, index, x, y, width, height);
        } else {
            const int x = in.i16(), y = in.i16(), width = in.i16(), height = in.i16();
            source(c, group, index, static_cast<float>(x), static_cast<float>(y), static_cast<float>(width), static_cast<float>(height));
        }
        return true;
    }
    case 100: {  // EVSCROLL
        const int group = in.s8(), index = in.s8(), on = in.s8();
        followsScroll(c, group, index, on != 0);
        return true;
    }
    case 101: {  // COLORLEVEL
        const int group = in.s8(), index = in.s8(), amount = in.u8(), r = in.u8(), g = in.u8(), b = in.u8();
        colourLevel(c, group, index, amount, r, g, b);
        return true;
    }
    case 102: {  // NEGA
        const int group = in.s8(), index = in.s8(), on = in.s8();
        negative(c, group, index, on);
        return true;
    }
    case 103: {  // TONECURVE
        const int group = in.s8(), index = in.s8(), number = in.s8();
        toneCurve(c, group, index, number);
        return true;
    }
    case 104:  // SKIP_SCOPE_BEGIN
        c.waits.skipScope = true;
        if (c.isMain() && s.marks.runMode != RunMarks::kNone) s.marks.scopeSkipped = 2;
        return true;
    case 105:  // SKIP_SCOPE_END
        c.waits.skipScope = false;
        if (c.isMain()) s.marks.scopeSkipped = 0;
        return true;
    case 106: {  // QUAKE
        const int group = in.s8(), index = in.s8(), type = in.s8(), frames = in.u16();
        // CARTAGRA.exe in the switch (0x1401f0dcd): both sizes as f32 in the script's pixels, and by its height (0x14020dca0); then the slot.
        const auto size = [&]() { return rules_.quakeHasSlot ? screenY(*engine_.images, in.f32()) : in.half(); };
        const float amount = size();
        const int direction = in.s8(), runs = in.s8(), fadeRuns = in.s8();
        const float vibration = size();
        const int slot = rules_.quakeHasSlot ? in.s8(-1) : -1;
        quake(c, group, index, type, frames, amount, direction, runs, fadeRuns, vibration, slot);
        return true;
    }
    case 74:  // DRAW
        draw(c);
        return true;
    case 75:  // WIPE
        wipe(c);
        return true;
    case 76:  // FRAMEON
    case 77:  // FRAMEOFF
    case 78:  // FW: the switch has them and does nothing but say "no command"
        return false;
    case 72:  // WAIT
        wait(c);
        return true;
    case 73:  // WAIT_BSKIP
        waitSkippable(c);
        return true;
    case 92: {  // CUSTOMMOVE; the same in all four but for the group in AIR.exe and the data's width in LUNARiA.exe
        const int group = in.s8(), index = in.s8(), id = in.i16();
        const int64_t data = rules_.customMoveList || rules_.customMoveTwice ? in.i64() : in.i32();
        const int64_t behind = rules_.customMoveTwice ? in.i64() : 0;
        const bool reset = in.s8() != 0;
        const int slot = in.s8();
        if (index < 0 || index >= (group < 0 ? 32 : perGroup()) || group > screen.extrasGroup()) fail("Luca System: CUSTOMMOVE for a picture that is not there");
        // The body of a person keeps going while its picture changes.
        if (group == rules_.customMoveGroup) screen.picture(group, index).asked.updating = true;
        // The data goes into the record before the id. A slot other than 0 falls on the fields behind in the exe (the record has
        // room for one); the port keeps the data of slot 0 only.
        {
            const RecordForm& form = c.records.form();
            if (PictureRecord* record = pictureRecord(c, group, index)) record->setCustomData(slot, static_cast<uint64_t>(data), static_cast<uint64_t>(behind), form);
            else if (LayerRecord* layer = group < 0 ? layerRecord(c, index) : nullptr) layer->setCustomData(slot, static_cast<uint64_t>(data), static_cast<uint64_t>(behind), form);
        }
        customMove(c, group, index, id, data, reset, false, slot,
                   {static_cast<int32_t>(data >> 32), static_cast<int32_t>(behind), static_cast<int32_t>(behind >> 32)});
        if (reset) {
            if (PictureRecord* record = pictureRecord(c, group, index)) s.resetRecord(*record);  // 0x140181510
        }
        return true;
    }
    // @@next
    default:
        return false;
    }
}

}  // namespace nyan::luca
