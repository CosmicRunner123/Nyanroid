// The commands of LITBUS_WIN32.exe, the oldest of the engines: its own list (0x515190 and 0x5164a0) and the switch behind it
// (0x48a270), with the operands in its own order and widths. What a command keeps and shows is mostly what the newer engines do, so
// that the functions of commands_scene.cpp and ScriptSounds stand behind these readers; where the exe does something else it is
// written out here. Addresses without a name are LITBUS_WIN32.exe's; private/docs/luca-trace/litbus-script.md.
//
// "repeat" = the command runs again in the next frame; "waits" = Script::waiting = 1 (0xee893d).

#include <algorithm>
#include <array>
#include <cstdio>
#include <initializer_list>

#include "nyan/common/error.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/litbus_maze.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/early_message_win.hpp"
#include "nyan/luca/tasks/little_busters_games.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/early_select_win.hpp"

namespace nyan::luca {

namespace {

constexpr int op(Op o) { return static_cast<int>(o); }

constexpr EngineVar kVarOpenFrames{30013};
constexpr float kFullVolume = 255.0f;
constexpr double kHeldRewindAfter = 12.0;  // frames
constexpr uint16_t kPictureLbbg = 225;     // LBBG's
constexpr int32_t kVarBackground = 8001;   // the background of the maze, for LBBG and HAIKEI_SET
constexpr uint64_t kDateFormat = 0x79b1a4;
constexpr int kNoPlace = -32768;           // an x or y that the script leaves out

// The commands behind the one that runs, on a light copy of the context (0x491820); the machine's own are run and passed over.
struct Walk {
    explicit Walk(const Context& from) : copy(Context::light(from)) {}

    static constexpr int kStopped = -2;
    int next() {
        while (copy.started) {
            const int command = copy.fetch();
            if (!copy.runOwn()) return command;
        }
        return kStopped;
    }

    Context copy;
};

// 0x48a6d0, 0x48aab0: whether the script pauses before what comes next while the text runs on. At its end nothing pauses it.
bool pausesBefore(int command, std::initializer_list<Op> goesOn) {
    return command != Walk::kStopped && std::none_of(goesOn.begin(), goesOn.end(), [&](Op o) { return command == op(o); });
}

bool isAnyOf(int command, std::initializer_list<Op> list) {
    return std::any_of(list.begin(), list.end(), [&](Op o) { return command == op(o); });
}

float volumeOf(int32_t byte) { return static_cast<float>(byte) / kFullVolume; }

// The texts of a block behind `index` are gone, their numbers 0.
void putText(ShownBlock& shown, int index, const ShownText& text, int32_t number) {
    for (int i = index; i < ShownBlock::kTexts; ++i) {
        shown.texts[static_cast<size_t>(i)] = i == index ? text : ShownText{};
        shown.numbers[static_cast<size_t>(i)] = i == index ? number : 0;
    }
}

bool linesRun(const MessageWin& win) {
    return std::any_of(win.reveals.begin(), win.reveals.end(), [](const TextReveal& r) { return r.running(); });
}

// 0x462880 of the window's picture.
bool windowSeen(const MessageWin& win) {
    const Image& window = win.window;
    return window.stateNow() != -1 && window.visible && (window.alpha.state != Fader<int>::Rising || window.alpha.delay == 0.0f);
}

// 0x491740 and 0x484550: the window closes; it is open and doesn't.
bool closes(const MessageWin& win) { return win.startedWithParents() && win.usesPhases && win.phase() == Task::Phase::Close; }
bool stays(const MessageWin& win) { return win.startedWithParents() && (!win.usesPhases || win.phase() == Task::Phase::Run); }

bool keepsSounding(const SoundRecord& record) { return record.mode == 2 || record.mode == 4; }

}  // namespace

// 0x48a270 with 0x515190 and 0x5164a0 before it, which take the commands they know away from it.
void ScriptCommands::earlyCommand(Context& c) {
    Script& s = script();
    const int command = c.command();
    if (command != op(Op::SE)) c.sounds.picked = 0;
    if (earlySceneCommand(c) || earlyGameCommand(c)) return;
    switch (static_cast<Op>(command)) {
        case Op::MESSAGE: earlyMessage(c); break;
        case Op::MESSAGE_CLEAR:
            if (!s.jumping()) engine_.messageWin().textsOff();
            break;
        case Op::SELECT: earlySelect(c); break;
        case Op::CLOSE_WINDOW: earlyCloseWindow(c); break;
        case Op::LOG_BEGIN: earlyLog(c); break;
        case Op::LOG_END: earlyLogEnd(c); break;
        case Op::VOICE: earlyVoice(c); break;
        case Op::WAIT_COUNT: {  // I frames, I mode = 1
            if (s.jumping()) break;
            const int32_t frames = c.operands().i16();
            c.waits.countMode = c.operands().i16(1);
            if (!s.mayShorten() && frames != 0) {  // 0x490a80
                c.running = false;
                if (frames == -1) {
                    c.notAtEnd = false;
                } else {
                    c.waits.frames = static_cast<double>(frames);
                }
            }
            break;
        }
        case Op::WAIT_TIME: {  // D ms; 0 marks the time
            if (s.jumping()) break;
            const int32_t ms = c.operands().i32();
            if (ms == 0) {
                c.waits.timeBegan = static_cast<int64_t>(engine_.clock->now());
            } else if (!s.mayShorten()) {
                c.running = false;
                c.waits.time = ms;
            }
            break;
        }
        case Op::FFSTOP: earlySkipStop(c); break;
        case Op::BGM: case Op::BGM_WAIT_START: case Op::BGM_WAIT_FADE: case Op::SE: case Op::SE_STOP: case Op::SE_WAIT:
        case Op::VOLUME: case Op::KOEP:
            earlySound(c);
            break;
        case Op::MOVIE: earlyMovie(c); break;
        case Op::SETCGFLAG: setCgFlag(c); break;
        case Op::TROPHY: trophy(c); break;
        case Op::SETBGMFLAG: setMusicFlag(c); break;
        case Op::TASK: {  // 0x491580: the names of `_TASK` from 1 on
            Task* task = s.askedTask(c);
            if (task == nullptr) break;
            TaskList& tasks = *engine_.tasks;
            FiberTask* const before = tasks.current();
            tasks.setCurrent(task);
            task->startFromScript(c);
            tasks.setCurrent(before);
            break;
        }
        default: break;  // EX (0x57) reads its number and does nothing
    }
}

// 0x4894a0, the commands every context runs by itself, asks 0x515190 first: a look ahead reckons fights, matches and the maze, too, in
// its own variables. What a match's dice decide (GMFUNC) is all that leads out of some of the scripts' circles.
bool ScriptCommands::commandAnywhere(ScriptVm& vm) {
    Context* const context = rules_.early ? vm.asContext() : nullptr;
    if (context == nullptr) return false;
    Context& c = *context;
    switch (static_cast<Op>(c.command())) {
        case Op::BTFUNC: {
            OperandReader words = c.operands();
            words.i16();
            const int function = words.i16();
            if (!battleWords.read(function, words)) games->battleFunction(c);
            return true;
        }
        case Op::GMFUNC: games->smallGame(engine_, c); return true;
        case Op::LBFUNC:
            if (LitbusLb* maze = LitbusLb::of(engine_)) maze->runFunction(c);
            return true;
        case Op::DEL_CALLSTACK:  // I so many calls are forgotten
            c.variables.callDepth = std::max(0, c.variables.callDepth - std::max(0, c.operands().i16()));
            return true;
        default: return false;
    }
}

// 0x515190 and 0x5164a0 but for SELECT, FFSTOP and those above: the commands of this game alone.
bool ScriptCommands::earlyGameCommand(Context& c) {
    Script& s = script();
    switch (static_cast<Op>(c.command())) {
        case Op::BATTLE:
            c.running = false;
            games->battle(c);
            return true;
        case Op::BT_ACCESSORY_SELECT:
            if (s.jumping()) {
                endJumpAtChoice(c);
            } else {
                games->chooseAccessory(c);
            }
            return true;
        case Op::PTFUNC:
            if (c.operands().i16() == 0 && c.isMain()) {
                std::array<int32_t, 3> values{};
                for (int32_t& value : values) value = c.value();
                games->partyFunction(c, values[0], values[1], values[2]);
            }
            return true;
        case Op::PT: {
            c.running = false;
            std::array<int32_t, 3> values{};
            for (int32_t& value : values) value = c.value();
            games->party(c, values[0], values[1], values[2]);
            return true;
        }
        case Op::UNDO_CLEAR:
            s.history.clear();
            s.history.place = 0;
            s.marks.canGoBack = false;
            return true;
        case Op::FULLQUAKE_ZOOM: {  // I percent, I frames, B unused, B runs, I and I the centre
            OperandReader& in = c.operands();
            const int32_t percent = in.i16(), frames = in.i16();
            in.s8();
            const int32_t runs = in.s8(), x = in.i16(), y = in.i16();
            if (!s.jumping() && !s.maySkipScene()) engine_.screen().fullQuake(percent, frames, runs, x, y);  // 0x4859b0
            return true;
        }
        // The background of the maze: its record alone; the next DRAW shows it (showBackground()).
        case Op::LBBG: {
            PictureRecord& background = s.mainContext.records.picture(0, 0);
            s.resetRecord(background);
            background.picture = kPictureLbbg;
            c.write(kVarBackground, background.picture);
            return true;
        }
        case Op::HAIKEI_SET: {
            PictureRecord& background = s.mainContext.records.picture(0, 0);
            s.resetRecord(background);
            background.picture = static_cast<uint16_t>(c.read(kVarBackground));
            return true;
        }
        default: return false;
    }
}

// ---- pictures and layers ----------------------------------------------------------------------------------------------

// The cases 42 to 77 of 0x48a270 (WAIT is 61, DRAW and WIPE are in 0x5164a0 and 0x5170b0). Places are whole numbers, sizes hundredths.
bool ScriptCommands::earlySceneCommand(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    const bool busy = !s.jumping() && screen.busy();  // 0x492650
    const auto waitOn = [&] {
        s.waiting = 1;
        c.repeat();
        return true;
    };
    const auto again = [&] {
        c.repeat();
        return true;
    };
    const auto recordOf = [&](int group, int index) -> PictureRecord* {
        return group >= 0 && group < c.records.form().groups && index >= 0 && index < perGroup() ? &c.records.picture(group, index)
                                                                                                 : nullptr;
    };
    const auto layerOf = [&](int index) -> LayerRecord* {
        return index >= 0 && index < static_cast<int>(c.records.layers.size()) ? &c.records.layers[static_cast<size_t>(index)] : nullptr;
    };
    // The place the record has, for an x or y that is left out.
    const auto placeOf = [&](int group, int index) {
        std::array<float, 2> place{};
        if (group < 0) {
            if (const LayerRecord* r = layerOf(index)) place = {static_cast<float>(r->x), static_cast<float>(r->y)};
        } else if (const PictureRecord* r = recordOf(group, index)) {
            place = {r->x[0], r->y[0]};
        }
        return place;
    };
    // The file of a new picture is there, and that of the one this place already waits for.
    const auto filesThere = [&](int group, int index, int picture) {
        const auto there = [&](int id) {
            if (screen.fileThere(id)) return true;
            screen.askForPicture(id);  // 0x4b5930
            c.repeat();
            return false;
        };
        if (!there(picture)) return false;
        if (recordOf(group, index) == nullptr) return true;
        const int asked = screen.picture(group, index).asked.picture;
        return asked == 0 || there(asked);
    };

    switch (static_cast<Op>(c.command())) {
        case Op::INIT: {
            if (busy) return waitOn();
            const int group = in.s8(), index = in.s8(-1);
            initPictures(c, group, index);
            return true;
        }
        case Op::STOP: {
            const int group = in.s8(), index = in.s8();
            stopMoves(c, group, index, 0);
            return true;
        }
        case Op::IMAGELOAD: {
            if (busy) return waitOn();
            const int group = in.s8(), index = in.s8(), picture = in.u16(), layer = in.s8(), flip = in.s8();
            int x = in.i16(kNoPlace), y = in.i16(kNoPlace);
            const bool keep = in.s8() != 0;
            const std::array<float, 2> place = placeOf(group, index);
            if (x == kNoPlace) x = keep ? static_cast<int>(place[0]) : 0;
            if (y == kNoPlace) y = keep ? static_cast<int>(place[1]) : 0;
            if (!s.jumping() && !filesThere(group, index, picture)) return true;
            loadPicture(c, group, index, picture, layer, flip, static_cast<float>(x), static_cast<float>(y), 0, keep);
            return true;
        }
        case Op::IMAGEUPDATE: {
            if (busy) return waitOn();
            const int group = in.s8(), index = in.s8(), picture = in.u16(), layer = in.s8(), flip = in.s8();
            if (!s.jumping() && !filesThere(group, index, picture)) return true;
            updatePicture(c, group, index, picture, layer, flip, kNotGiven, kNotGiven, 0, false);
            return true;
        }
        case Op::ARC: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), from = in.i16(), to = in.i16();
            const float radiusX = in.f32(), radiusY = in.f32();
            arc(c, group, index, frames, from, to, radiusX, radiusY, in.i16());
            return true;
        }
        case Op::MOVE:
        case Op::MOVE_SKIP: {  // the second is MOVE2: the second place, at once; its kind and frames are dropped
            if (busy && !screen.takenOver()) return again();
            const int group = in.s8(), index = in.s8(), kind = in.s8(), frames = in.i16();
            const std::array<float, 2> place = placeOf(group, index);
            const int x = in.i16(static_cast<int16_t>(place[0])), y = in.i16(static_cast<int16_t>(place[1]));
            const auto fx = static_cast<float>(x), fy = static_cast<float>(y);
            if (static_cast<Op>(c.command()) == Op::MOVE) {
                move(c, group, index, 0, kind, frames, fx, fy, 0);
            } else {
                secondPlace(c, group, index, x, y);
            }
            return true;
        }
        case Op::ROT: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), x = in.i16(), y = in.i16(), z = in.i16();
            rotate(c, group, index, frames, x, y, z);
            return true;
        }
        case Op::PEND: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), count = in.i16(), x = in.i16(), y = in.i16(), z = in.i16();
            pend(c, group, index, frames, count, x, y, z, in.i16());
            return true;
        }
        case Op::FADE: {
            const int group = in.s8(), index = in.s8(), alpha = in.u8(), frames = in.i16(), keep = in.s8(), turns = in.s8();
            // Data: a few fade a group far behind the last one. The exe writes behind its pictures then (slip), which shows nothing.
            if (group > engine_.screen().extrasGroup()) return true;
            fade(c, group, index, alpha, frames, keep, turns, 0, 0, 0);
            return true;
        }
        case Op::SCALE: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), x = in.i16(100), y = in.i16(100);
            const int thereAndBack = in.s8(), mode = in.s8(), centreX = in.i16(), centreY = in.i16(), wait = in.i16(), easing = in.s8();
            scale(c, group, index, frames, static_cast<float>(x) / 100.0f, static_cast<float>(y) / 100.0f, thereAndBack, mode, centreX,
                  centreY, wait, easing, 0, kUnset);
            return true;
        }
        case Op::SHAKE: {
            if (busy) return again();  // 0x48afb7, to 0x48a44f
            const int group = in.s8(), index = in.s8(), length = in.i16(), swings = in.i16(), x = in.i16(), y = in.i16(), now = in.s8();
            const PictureRecord* record = recordOf(group, index);
            if (group >= 0 && group < 5 && record != nullptr && record->picture == 0) return true;
            if (record != nullptr && screen.picture(group, index).shakesWaited()) return again();  // 0x462710
            shake(c, group, index, length, swings, x, y, now, 0.0f, 1, 0, true, -1);
            return true;
        }
        case Op::SHAKELIST: {
            const int group = in.s8(), index = in.s8(), on = in.i16(), list = in.i16();
            shakeList(c, group, index, on != 0, list, 0);
            return true;
        }
        case Op::BASE: {
            const int group = in.s8(), index = in.s8(), x = in.i16();
            const LayerRecord* r = layerOf(index);
            base(c, group, index, x, in.i16(r != nullptr ? r->y : int16_t{0}));
            return true;
        }
        case Op::MCMOVE: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), pause = in.i16();
            const std::array<float, 2> place = placeOf(group, index);
            const int x = in.i16(static_cast<int16_t>(place[0])), y = in.i16(static_cast<int16_t>(place[1]));
            moveForEver(c, group, index, frames, static_cast<float>(x), static_cast<float>(y), pause);
            return true;
        }
        case Op::MCARC: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), from = in.i16(), to = in.i16();
            const float radiusX = in.f32(), radiusY = in.f32();
            arcForEver(c, group, index, frames, from, to, radiusX, radiusY, 0);
            return true;
        }
        case Op::MCROT: {
            const int group = in.s8(), index = in.s8();
            rotateForEver(c, group, index, in.i16());
            return true;
        }
        case Op::MCSHAKE: {
            const int group = in.s8(), index = in.s8(), length = in.i16(), swings = in.i16(), x = in.i16(), y = in.i16();
            shakeForEver(c, group, index, length, swings, x, y, in.i16(), 0.0f, 0);
            return true;
        }
        case Op::MCFADE: {
            const int group = in.s8(), index = in.s8(), frames = in.i16(), from = in.u8(), to = in.u8();
            fadeForEver(c, group, index, frames, from, to, in.i16(), 0);
            return true;
        }
        case Op::WAIT: earlyWait(c); return true;
        case Op::DRAW: case Op::WIPE: earlyDraw(c); return true;
        case Op::FW: {  // U the picture of the face (0: it goes), B layer or alpha, B order: 0x4aed30
            const int picture = in.i16(), alpha = in.s8(), order = in.s8();
            if (picture == 0) {
                screen.picture(screen.facesGroup(), 0).init();
            } else if (!s.jumping()) {
                if (!engine_.loader->pictureLoaded(picture)) {
                    engine_.loader->requestPicture(picture);
                    return again();
                }
                if (auto* window = dynamic_cast<EarlyMessageWin*>(&engine_.messageWin())) window->showFace(picture, alpha, order);
            }
            return true;
        }
        case Op::SCISSOR: {
            const int group = in.s8(), index = in.s8(), x = in.i16(), y = in.i16(), width = in.i16();
            scissor(c, group, index, x, y, width, in.i16(), 0);
            return true;
        }
        case Op::DELAY: {
            const int group = in.s8(), index = in.s8();
            delay(c, group, index, in.i16());
            return true;
        }
        case Op::RASTER: {
            const int group = in.s8(), index = in.s8(), on = in.i16(), amplitude = in.i16(), length = in.i16();
            raster(c, group, index, on, amplitude, length, in.i16());
            return true;
        }
        case Op::TONE: {
            const int group = in.s8(), index = in.s8(), r = in.u8(), g = in.u8(), b = in.u8();
            tone(c, group, index, volumeOf(r), volumeOf(g), volumeOf(b));
            return true;
        }
        case Op::SCALECOSSIN: {
            const int group = in.s8(), index = in.s8(), now = in.s8(), runs = in.s8();
            const int periodX = in.i16(), periodY = in.i16(), a = in.i16(), b = in.i16(), d = in.i16(), e = in.i16(), sine = in.i16();
            if (now == 0) {
                swing(c, group, index, periodX << 8 | periodY, a, b, d, e, sine);
            } else if (group < 0 && layerOf(index) != nullptr) {
                screen.layer(index).scale.setQuake(periodX, static_cast<float>(d) / 100.0f, now, runs, 0.0f, 0.0f);  // 0x48b7f1
            }
            return true;
        }
        case Op::BMODE: {
            const int group = in.s8(), index = in.s8();
            blendMode(c, group, index, in.s8());
            return true;
        }
        case Op::SIZE: {
            const int group = in.s8(), index = in.s8(), width = in.i16();
            const LayerRecord* r = layerOf(index);
            layerSize(c, group, index, width, in.i16(r != nullptr ? r->y : int16_t{0}));  // the record's y (exe slip)
            return true;
        }
        case Op::SPLINE: {
            const int group = in.s8(), index = in.s8(), forEver = in.i16();
            spline(c, group, index, forEver, in.i16());
            return true;
        }
        case Op::DISP: {
            const int group = in.s8(), index = in.s8(), on = in.s8();
            if (index < 10) display(c, group, index, on != 0);
            return true;
        }
        case Op::MASK: {
            const int group = in.s8(), index = in.s8();
            mask(c, group, index, in.s8(-1), 0);
            return true;
        }
        case Op::QUAKE: {
            const int group = in.s8(), index = in.s8(), type = in.s8(), frames = in.i16(), amount = in.i16(), direction = in.s8();
            const int runs = in.s8(), fadeRuns = in.s8();
            quake(c, group, index, type, frames, static_cast<float>(amount), direction, runs, fadeRuns, 0.0f, 0);
            return true;
        }
        default: return false;
    }
}

// 0x5170b0 before the change begins: the date on the scene, and the background that LBBG or HAIKEI_SET put into the record.
void ScriptCommands::earlyBackground(Context& c) {
    Screen& screen = engine_.screen();
    const uint16_t background = c.records.picture(0, 0).picture;
    Image& date = screen.picture(4, 0);
    const bool place = background < 0xc3 || (background >= 0xc4 && background < 0xc4 + 0x1a);
    if (c.read(1) != 0 && place && !games->hidesDate()) {
        if (!identifyExe(*engine_.exe).knownBuild) {
            fail("Luca System: this build of LITBUS_WIN32.exe is not known, the date's picture can't be found");
        }
        // The month from variable 6002 and the day from 6003, two digits each.
        std::string name = engine_.exe->string(kDateFormat);
        for (const int32_t number : {c.read(6002), c.read(6003)}) {
            const size_t at = name.find("%02d");
            if (at == std::string::npos) fail("Luca System: the exe's name for the date's picture is not what was expected");
            char digits[16];
            std::snprintf(digits, sizeof digits, "%02d", static_cast<int>(number));
            name.replace(at, 4, digits);
        }
        const int picture = engine_.files->find(FileKind::Images, name).value_or(0);
        screen.loadPicture(4, 0, picture, 0, 0, 0, 2, 0);
        date.asked.x[2] = date.asked.y[2] = 16;
    } else if (date.stateNow() != -1) {
        date.asked.toneAsked = false;
        if (date.asked.picture != 0 || date.asked.init || date.anythingAsked()) date.clearAsked();
        date.asked.init = true;
        date.asked.x[0] = date.asked.y[0] = kUnset;
    }
    const Image& back = screen.picture(0, 0);
    if (background != back.picture && back.asked.picture == 0) screen.loadPicture(0, 0, background, 0, 0, kUnset, kUnset, 0);
}

// Case 62: I frames, I kind, I and I. Case 63: I kind, I mask, I frames, I unused. In a jump nothing; MESSAGE shows it all.
void ScriptCommands::earlyDraw(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    const bool wipes = c.command() == op(Op::WIPE);
    if (s.jumping()) return;
    int frames = 0, kind = 0, a = -1, b = -1, mask = -1;
    if (wipes) {
        kind = in.i16();
        mask = in.i16();
        frames = in.i16();
    } else {
        frames = in.i16();
        kind = in.i16(-1);
        a = in.i16(-1);
        b = in.i16(-1);
    }
    if (screen.busy() && (wipes || !(frames == 0 && !screen.list().pictureAsked() && screen.takenOver()))) {
        s.waiting = 1;
        c.repeat();
        return;
    }
    if (mask > 0 && !engine_.loader->pictureLoaded(mask)) {
        engine_.loader->requestPicture(mask);
        c.repeat();
        return;
    }
    if (!wipes && c.olderText >= 0) {  // 0x48a653, which WIPE (0x48a78b) has not
        c.machine().readFlags.mark(c.scriptNumber(), c.olderText);
        c.olderText = -1;
    }
    draw(c, frames, 0, kind, a, b, wipes ? std::max(mask, 0) : -1, false);
    if (!s.mayShorten()) {
        c.running = false;
    } else if (pausesBefore(Walk(c).next(), {Op::MESSAGE, Op::LOG_BEGIN, Op::WAIT})) {
        c.running = false;
    }
    if (c.textPending) {
        if (s.mayShorten()) {
            c.machine().readFlags.mark(c.scriptNumber(), c.textNumber);
            s.lastNumber = s.lastScript = -1;
        } else {
            c.olderText = c.textNumber;
        }
    }
    c.textPending = false;
}

// Case 61: I frames = -1 (until nothing moves), I flags (1 for stillMoves(), 2 the player may end it, 4 kept for a picture), B group,
// B index.
void ScriptCommands::earlyWait(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    OperandReader& in = c.operands();
    const int frames = in.i16(-1), flags = in.i16(), group = in.s8(-1), index = in.s8(-1);
    if ((flags & 2) != 0 && s.marks.goOnAnswer == 0) s.marks.goOnAnswer = 1;
    if ((flags & 4) != 0) c.waits.pictureFlag = true;
    if (s.jumping()) return;
    const auto waitOn = [&] {
        s.waiting = 1;
        c.repeat();
    };
    if ((screen.busy() && !screen.takenOver()) || engine_.messageWin().window.fadesOut()) return waitOn();
    if ((flags & 2) != 0 && s.mayShorten()) return;
    const bool pending = screen.anythingPending();
    // 0x48a9ce: 0x44fe50 also counts the picture and the INIT that wait.
    if (Image& face = screen.picture(screen.facesGroup(), 0); face.drawWaits()) {
        face.apply();
        c.running = false;
    }
    const auto drawPending = [&] {
        if (!pending) return;
        c.records.commit();
        draw(c, 0, 0, -1, -1, -1, -1, false);
        c.running = false;
    };
    if (frames < 0) {
        drawPending();
        if (screen.stillMoves(group, index, flags & 1)) return waitOn();
    } else {
        drawPending();
        if (!s.mayShorten()) {
            c.waits.frames = static_cast<double>(frames);
            c.running = false;
        }
    }
    if (s.mayShorten() && !s.restoringOrLoaded() && pausesBefore(Walk(c).next(), {Op::MESSAGE, Op::LOG_BEGIN})) c.running = false;  // 0x48aa78
    s.context().leaveText();
    if ((flags & 2) == 0) s.marks.goOnAnswer = 0;
}

// ---- texts --------------------------------------------------------------------------------------------------------------

// Case 31: U voice, S per language, M the marks, I the picture of the face (below 0: the variable of that number has it).
void ScriptCommands::earlyMessage(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    Screen& screen = engine_.screen();
    ShownBlock& shown = c.shown;
    ShownBlock& saved = s.toSave.shown;

    if (c.read(kVarWindowStaysClosed) == 2) c.write(kVarWindowStaysClosed, 1);
    if (!screen.busy()) {
        c.records.commit();  // 0x48e4f0
        draw(c, 0, 0, -1, -1, -1, -1, false);
    }
    if (m.runMode == RunMarks::kUntilMessage) m.runMode = RunMarks::kNone;
    int32_t voice = c.operands().u16();
    ShownText text = c.readTexts();
    c.marks = c.operands().messageMarks();
    int32_t face = c.operands().i16();
    if (face < 0) face = c.read(-face);
    const auto base = static_cast<uint16_t>(c.read(kVarVoiceBase));
    if (base != 0) voice = base + c.read(kVarVoiceOffset);

    const auto keep = [&] {
        c.voice = voice;
        c.voiceLine = c.line;
    };
    const auto next = [&] { shown.index = std::min(shown.index + 1, ShownBlock::kTexts - 1); };

    if (s.jumping()) {
        shown.what = ShownBlock::kMessage;
        putText(shown, shown.index, text, c.textNumber);
        if (voice != 0) keep();
        const bool noHistory = c.read(kVarNoHistory) != 0;
        if (!s.stateReady && !noHistory) s.prepareState();
        putText(saved, shown.index, text, c.textNumber);
        if (c.marks.finish) {
            if (c.marks.wait || s.stateReady) s.pushHistory();
            c.endBlock();
        } else if (c.marks.cont) {
            next();
            if (s.stateReady) saved.index = s.mainContext.shown.windowFrom + 1;
        } else {
            if (c.marks.wait) {
                if (noHistory) {
                    s.pushHistory();
                } else {
                    s.stateReady = false;
                }
            }
            next();
            shown.windowFrom = shown.index;
            if (noHistory) s.mainContext.voice = 0;
        }
        s.mainContext.leaveText();
        ++s.jumpTexts;
        s.lastNumber = s.lastScript = -1;
        c.write(kVarTypingSpeed, 0);
        c.write(kVarOpenFrames, 0);
        return;
    }

    const auto signOff = [&] { fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules); };  // 0x42f120
    if (!c.machine().readFlags.isRead(s.mainContext.scriptNumber(), c.textNumber)) win.quiet = false;
    if (face != 0 && !engine_.loader->pictureLoaded(face)) {
        signOff();
        engine_.loader->requestPicture(face);
        c.repeat();
        return;
    }
    if (closes(win) || (win.startedWithParents() && win.window.fadesOut() && !s.mayShorten())) {
        c.repeat();
        return;
    }
    if (win.startedWithParents() && windowSeen(win) && linesRun(win) && !s.restoringOrLoaded()) {
        c.repeat();
        return;
    }

    const bool hurries = s.hurries();
    SoundChannel& channel = engine_.sound->voice(0);
    int32_t sounding = voice;
    if (voice == 0 && s.restoringOrLoaded()) sounding = c.voice;
    if (sounding != 0) {
        if (channel.holds(sounding)) {
            if (!hurries) {
                if (!channel.load(sounding)) {
                    signOff();
                    c.repeat();
                    if (win.blockTexts[0].text[0] != shown.texts[0].text[0]) win.textsOff();
                    return;
                }
            } else {
                // (The exe also lets go of the file: the Loader's business.)
                if (c.voice == 0) keep();
                voice = 0;
            }
        }
        if (channel.askedFor()) {
            signOff();
            c.repeat();
            win.textsOff();
            return;
        }
    }
    if (!hurries && !engine_.input->keys.isHeld(Action::RewindWhileHeld) &&
        engine_.input->pointers.rewindAmount(m.swipe != 0) == 0.0f) {
        s.askForVoices(c);  // 0x490570
    }

    shown.what = ShownBlock::kMessage;
    // A state that is put back may hold this text already.
    if (!s.restoringOrLoaded() || shown.index < 1 || shown.numbers[static_cast<size_t>(shown.index) - 1] != c.textNumber ||
        !c.marks.cont) {
        putText(shown, shown.index, text, c.textNumber);
    }
    win.voice = sounding;
    c.running = c.notAtEnd = false;
    if (m.emptyTexts != 0 && text.text[static_cast<size_t>(engine_.language)] != u"\u3000") m.emptyTexts = 0;
    if (voice != 0) keep();
    win.marks = c.marks;
    win.messageFace = face;
    m.goOnAnswer = 0;
    if (c.read(kVarReadingAhead) == 0 || c.voice != 0 || !c.marks.wait || c.read(kVarNoHistory) != 0) {
        win.show(text.text);  // 0x4ae810
    } else {
        // Only voiced lines are wanted, and this one has none.
        m.finishText = 0;
        shown.index = 0;
        c.running = c.notAtEnd = true;
        m.runMode = RunMarks::kNextWhole;
        c.emptyTexts();
        shown.numbers.fill(0);
    }
    if (!s.stateReady && c.read(kVarNoHistory) == 0) s.prepareState();
    putText(saved, shown.index, text, c.textNumber);
    c.textPending = false;
}

// A choice ends a jump: 0x48c952.
void ScriptCommands::endJumpAtChoice(Context& c) {
    engine_.messageWin().close(1, false);
    script().jumpState = 2;
    c.repeat();
}

// Case 33, in 0x5164a0 (the switch behind it has an older one that is never reached): I the variable for the answer, I the choice's
// number, I its id, U the text number of its first item, S per language, I kind (1: with sounds of its own and a time limit of
// 180 frames), I the number of items.
void ScriptCommands::earlySelect(Context& c) {
    Script& s = script();
    if (s.jumping()) {
        endJumpAtChoice(c);
        return;
    }
    MessageWin& win = engine_.messageWin();
    SelectWin& window = engine_.selectWin();
    const SystemData& data = engine_.systemData();
    OperandReader& in = c.operands();
    const int32_t variable = in.i16();
    int32_t number = in.i16();
    c.choice.id = in.i16();
    const int32_t firstText = in.u16();
    const ShownText text = c.readTexts();
    const int32_t kind = in.i16();
    const int32_t items = in.i16();
    if (kind == 1) {
        bool there = true;
        for (const int sound : EarlySelectWin::kTimeSounds) there = engine_.loader->loaded(FileKind::Effects, sound) && there;
        if (!there) {
            for (const int sound : EarlySelectWin::kTimeSounds) engine_.loader->request(FileKind::Effects, sound);
            c.repeat();
            return;
        }
    }
    int32_t& repeat = c.choice.repeat;
    if (!s.restoringOrLoaded() && !s.jumpedBack) {
        // The same choice again and again keeps every answer under a number of its own.
        if (number == c.choice.number) {
            const int last = data.chosen(repeat + number);
            for (int32_t i = 0; i < repeat; ++i) {
                if (data.chosen(i + number) == last) {
                    --repeat;
                    break;
                }
            }
            if (repeat < items) {
                ++repeat;
            } else {
                number = -1;
            }
        } else {
            repeat = 0;
        }
    }
    c.choice.number = number;
    if (number >= 0) {
        const auto place = static_cast<size_t>(number);
        const int group = place < s.choiceGroupPlaces.size() ? static_cast<int8_t>(s.choiceGroupPlaces[place]) : -1;
        number += group < 0 ? repeat : static_cast<int8_t>(c.choice.groupCounts[static_cast<size_t>(group)]);
    }
    s.marks.goOnAnswer = 0;
    win.close(0, false);  // 0x4ae460(0, 0)
    c.shown.what = ShownBlock::kChoice;
    c.shown.texts[0] = text;
    int32_t selected = 0;
    if ((!s.restoringOrLoaded() && !s.jumpedBack) || s.fromSave) {
        if (number >= 0) selected = std::max(0, data.chosen(number));
    } else {
        selected = c.choice.item;
        c.choice.item = 0;
    }
    window.operand = kind;
    window.setup(variable, number, firstText, text.text);
    window.select(selected);
    if (kind == 1) window.limitTime(180);
    if (c.shown.index == 0) win.textsOff();
    win.pageMode = 0;
    c.running = c.notAtEnd = false;
}

// Case 34: I frames = 20 (-1: the texts alone go), B the last page fades with it.
void ScriptCommands::earlyCloseWindow(Context& c) {
    Script& s = script();
    MessageWin& win = engine_.messageWin();
    if (c.read(kVarWindowStaysClosed) == 1) c.write(kVarWindowStaysClosed, 2);
    if (s.jumping() || c.read(kVarReadingAhead) != 0) return;
    // (Here the exe would draw what is asked for while a mark of the window is set, +0x135c. Nothing sets it.)
    if (win.startedWithParents() && windowSeen(win) && linesRun(win)) {
        c.repeat();
        return;
    }
    if (closes(win) || (win.startedWithParents() && win.window.fadesOut() && !s.mayShorten())) return;
    if (!win.startedWithParents() || !windowSeen(win)) return;
    int32_t frames = c.operands().i16(20);
    const bool withPage = c.operands().s8() != 0;
    if (frames == -1) {
        win.textsOff();
        return;
    }
    if (stays(win) && (!win.window.fadesOut() || s.mayShorten())) {
        if (s.mayShorten()) frames = 0;
        win.close(frames, withPage);
    }
    Context ahead = Context::light(c);
    if (ahead.fetch() != op(Op::WAIT)) c.running = false;
}

// Case 35: U voice, S per language: a line that is only heard and kept for the log.
void ScriptCommands::earlyLog(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    MessageWin& win = engine_.messageWin();
    LogVoice& line = engine_.logVoice();
    ShownBlock& shown = c.shown;
    if (line.startedWithParents()) {
        c.repeat();
        return;
    }
    int32_t voice = c.operands().u16();
    if (voice == 0 && engine_.screen().busy()) {
        s.waiting = 1;
        c.repeat();
        return;
    }
    shown.what = ShownBlock::kLogLine;
    const auto place = static_cast<size_t>(shown.index);
    shown.texts[place] = c.readTexts();
    shown.numbers[place] = c.textNumber;
    c.voice = voice;
    if (voice != 0) c.voiceLine = c.line;
    if (shown.texts[place].text[0].empty() && c.read(kVarNoHistory) == 0) c.endBlock();
    if (s.jumping()) {
        line.begin(0, false, false);
        return;
    }
    if (!m.lineMayBeSkipped || !s.mayShorten()) m.skipping = false;
    if (s.restoringOrLoaded()) win.close(-1, false);
    m.emptyTexts = 0;
    if (!s.mayGoBack()) m.rewindMode = 0;
    const int32_t finishes = m.finishText != 0 ? 1 : 0;
    m.finishText = 0;
    const auto swiped = [&] { return engine_.input->pointers.rewindAmount(m.swipe != 0); };
    const auto held = [&] { return engine_.input->keys.isHeld(Action::RewindWhileHeld); };
    if (voice > 0) {
        SoundChannel& first = engine_.sound->voice(0);
        const bool goesBack = s.mayGoBack() && ((held() && engine_.clock->counter() - win.rewindSince >= kHeldRewindAfter) ||
                                                m.rewindMode != 0 || swiped() >= 0.6f);
        if (s.maySkipScene()) {
            voice = -1;
            first.fadeOutStop(8);  // 0x46bc70
        } else if (goesBack) {
            voice = -1;
        } else {
            if (!first.load(voice)) {
                c.repeat();
                m.finishText = finishes;
                return;
            }
            line.play(0, voice);
        }
    }
    c.logTextNumber = c.textNumber;
    c.textPending = false;
    const bool onWindow = win.areas.at(engine_.input->pointers[0].start) == 1;
    if (voice > 0 && !s.maySkipScene() && !held() && (!onWindow || swiped() == 0.0f)) s.askForVoices(c);
    m.finishText = finishes;
    line.begin(voice, false, false);
}

// Case 37: I mode.
void ScriptCommands::earlyLogEnd(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    const auto goesBack = [&] {
        const Input& input = *engine_.input;
        return (input.keys.isHeld(Action::RewindWhileHeld) &&
                engine_.clock->counter() - engine_.messageWin().rewindSince >= kHeldRewindAfter) ||
               m.rewindMode != 0 || input.pointers.rewindAmount(m.swipe != 0) != 0.0f || s.restoringOrLoaded();
    };
    if (!s.jumping() && (goesBack() || m.emptyTexts != 0)) {
        m.emptyTexts = 0;
        c.repeat();
        return;
    }
    engine_.logVoice().finish(c.operands().i16(), 0, 0, 0);
}

// Case 38: U voice; 0: until the voice is over or the player goes on.
void ScriptCommands::earlyVoice(Context& c) {
    Script& s = script();
    const int32_t voice = c.operands().u16();
    SoundChannel& channel = engine_.sound->voice(0);
    const Keys& keys = engine_.input->keys;
    if (voice == 0 && channel.busy()) {
        const bool whole = keys.isPressed(Action::NextWholeMessage);
        if (whole) channel.stop(0);
        s.marks.runMode = whole ? RunMarks::kNextWhole : RunMarks::kNone;
        if (keys.isPressed(Action::GoOn) || engine_.input->mouse.left.clicked() || s.maySkipScene() || s.mayShorten()) {
            channel.stop(0);
        }
        c.repeat();
        s.waiting = 1;
        return;
    }
    if (voice == 0 || s.runsQuietly()) return;
    if (channel.holds(voice)) {
        if (s.hurries()) return;  // (its file is let go: the Loader's business)
        if (!channel.load(voice)) {
            c.repeat();
            return;
        }
    }
    SoundChannel::Request request;
    request.id = voice;
    request.mode = -1;
    channel.play(request);
    if (s.mayShorten()) return;
    // The next two voices are asked for. (0x491200: past choices as the player took them the last time.)
    Walk walk(c);
    int asked = 0;
    for (int next = walk.next(); next != Walk::kStopped; next = walk.next()) {
        if (s.passChoice(walk.copy)) continue;
        if (!isAnyOf(next, {Op::MESSAGE, Op::VOICE})) continue;
        const int32_t following = static_cast<uint16_t>(walk.copy.operands().i16());
        if (following == 0) continue;
        channel.load(following);
        if (++asked == 2) break;
    }
}

// Case 41: B n. In the main context 0x515190; for the others the older one in 0x48a270 does the same but for 4.
void ScriptCommands::earlySkipStop(Context& c) {
    Script& s = script();
    RunMarks& m = s.marks;
    const int32_t n = c.operands().s8();
    if (n == 4 && c.isMain()) {
        if (s.runsQuietly()) {  // 0x5151df: a RETURN with the number behind the 4
            c.returnBy(c.operands().i16());
            return;
        }
        // (falls to the end like every number above 1)
    }
    if (n == -2) {
        c.running = false;
    } else if (n < 2) {
        if (n != -1) {
            m.skipKeyHeld = false;  // 0x8bbf5a
            m.skipping = false;     // 0x8bbf58
        }
        m.finishText = 0;
        m.runMode = RunMarks::kNone;
    }
    m.emptyTexts = 0;
    engine_.messageWin().startsScript = true;
    m.mayBeSaved = 0;
    if (n < 1 || !s.jumping()) return;
    if (!engine_.messageWin().quiet) s.jumpState = 2;
    c.repeat();
}

// ---- sounds ---------------------------------------------------------------------------------------------------------------

namespace {

// 0x4339f0.
void clearRecord(SoundRecord& record) {
    record = SoundRecord{};
    record.volume.set(1.0f);
}

}  // namespace

// 0x432d30: a script's effect ends, at once or fading.
void ScriptCommands::earlyStopEffect(int channel, int32_t frames) {
    if (channel < 0 || channel >= SoundPlayer::kEffects) return;
    SoundChannel& effect = engine_.sound->effect(channel);
    if (!script().jumping() && frames != 0) {
        effect.fadeOut(frames);
    } else {
        effect.stop(0);
    }
    clearRecord(engine_.scriptSounds().effects[static_cast<size_t>(channel)]);
}

void ScriptCommands::earlySound(Context& c) {
    Script& s = script();
    SoundPlayer& player = *engine_.sound;
    ScriptSounds& sounds = engine_.scriptSounds();
    OperandReader& in = c.operands();
    const bool jumps = s.jumping();
    const auto again = [&](bool waits) {
        if (waits) s.waiting = 1;
        c.repeat();
    };
    const auto confirmed = [&] {
        return engine_.input->keys.isPressed(Action::GoOn) || engine_.input->pointers.tapped(0);
    };
    // Another stop behind this one happens in the same frame.
    const auto stopsFollow = [&] {
        c.running = false;
        Context ahead = Context::light(c);
        const int next = ahead.fetch();
        if (next == op(Op::SE)) {
            ahead.operands().s8();
            c.running = ahead.operands().i32() == 0;
        } else if (next == op(Op::SE_STOP)) {
            c.running = true;
        }
    };

    prepareSounds(c);
    switch (static_cast<Op>(c.command())) {
        case Op::BGM: {  // D id, I frames, B mode = 2, C volume = 255, B cross fade
            int32_t id = in.i32();
            const int32_t frames = in.i16();
            const int32_t mode = in.s8(2) == 2 ? 2 : 0;
            int32_t volume = in.u8(255);
            const bool cross = in.s8() != 0;
            Context ahead = Context::light(c);  // 0x48cbe6: right behind it, not past the machine's own commands
            while (ahead.fetch() == op(Op::VOLUME)) {
                OperandReader& then = ahead.operands();
                const int32_t target = then.s8(), channel = then.s8(), level = then.u8(), length = then.i16();
                if (target == 0 && channel == 0 && length == 0) volume = level;
            }
            if (jumps) {
                sounds.music.id = id;
                sounds.music.mode = mode;
                sounds.music.volume.set(1.0f);
                return;
            }
            if (id < 0) id = c.read(-id);
            SoundChannel& channel = player.music();
            if (id == 0) {
                // 0x432940. Below 0 frames: until the fade that runs already is over, or the player goes on.
                int32_t length = frames;
                if (frames < 0) {
                    if (!(s.hasFocus() && confirmed()) && !s.mayShorten() && channel.allFadingOut()) return again(true);
                    length = 0;
                } else if (s.mayShorten()) {
                    length = 0;
                }
                const bool fades = length != 0 && !(sounds.music.id != 0 && s.maySkipScene());
                if (channel.busy()) fades ? channel.fadeOut(length) : channel.stop(0);
                sounds.music.id = 0;
            } else if (mode == 0) {
                sounds.playMusic(id, 0, 1.0f);
            } else if (cross) {
                sounds.crossFadeMusic(id, volumeOf(volume), 0);  // 0x48cdb3: the frames are not used
            } else {
                sounds.playMusic(id, mode, volumeOf(volume));
                if (frames != 0) {  // 0x48cd8c
                    sounds.music.volume.set(0.0f);
                    sounds.music.volume.fadeTo(volumeOf(volume), frames);
                }
            }
            c.running = false;
            Walk after(c);
            for (int next = after.next(); next != Walk::kStopped; next = after.next()) {
                if (next == op(Op::VOLUME)) c.running = true;
                break;
            }
            return;
        }
        case Op::BGM_WAIT_START: {
            const SoundChannel& music = player.music();
            if (!jumps && music.busy() && music.position() < 0.0 && !music.requested()) again(false);
            return;
        }
        case Op::BGM_WAIT_FADE: {
            if (jumps) return;
            SoundChannel& music = player.music();
            if (s.mayShorten()) {
                if (music.busy()) music.stop(0);
            } else if (music.busy() && music.allFadingOut()) {
                again(true);
            }
            return;
        }
        case Op::SE: earlyEffect(c); return;
        case Op::SE_STOP: {  // I which = -1, I frames
            const int32_t which = in.i16(-1);
            int32_t frames = in.i16();
            if (s.mayShorten()) frames = 0;
            for (int i = 0; i < SoundPlayer::kEffects; ++i) {
                const bool named = (i < 16 && sounds.effects[static_cast<size_t>(i)].id == which) || player.effect(i).id() == which;
                if (which < 0 ? i >= 16 : which < 1000 ? i == which : named) earlyStopEffect(i, frames);
            }
            stopsFollow();
            return;
        }
        case Op::SE_WAIT: {  // B channel (below 0: any), D id = -1
            const int32_t which = in.s8();
            const int32_t id = in.i32(-1);
            for (int i = 0; i < SoundPlayer::kEffects; ++i) {
                SoundChannel& effect = player.effect(i);
                if (!effect.busy() || (which >= 0 && i != which)) continue;
                if (effect.id() != id && !(which >= 0 && id == -1)) continue;
                if (s.mayShorten()) effect.stop(0);
                again(true);
            }
            return;
        }
        case Op::VOLUME: {  // B target (0 the music, 1 effects), B channel (below 0: 0 to 15), C volume, I frames
            const int32_t target = in.s8(), channel = in.s8();
            const float volume = volumeOf(in.u8());
            const int32_t frames = in.i16();
            if (target == 0) {
                if (!s.mayShorten() && !jumps && player.music().starting()) return again(false);
                sounds.music.volume.fadeTo(volume, frames);
            } else if (target == 1) {
                const int first = channel < 0 ? 0 : channel, end = channel < 0 ? 16 : channel + 1;
                for (int i = first; i < std::min<int>(end, SoundPlayer::kEffects); ++i) {
                    sounds.effects[static_cast<size_t>(i)].volume.fadeTo(volume, frames);
                }
            }
            if (!jumps) {  // 0x48d74d
                Context ahead = Context::light(c);
                c.running = ahead.fetch() == op(Op::VOLUME);
            }
            return;
        }
        case Op::KOEP: {  // I channel (0: a free one, below 0: the variable of that number), D id (0: stops, below 0: waits)
            int32_t channel = in.i16();
            const int32_t id = in.i32();
            if (channel == 0) {
                if (id > 0) channel = sounds.pickEffect(0);
            } else if (channel < 0) {
                channel = c.read(-channel);
            }
            channel &= 7;
            SoundChannel& effect = player.effect(channel);
            if (id == 0) {
                const int32_t frames = in.i16();
                earlyStopEffect(channel, s.mayShorten() ? 0 : frames);
            } else if (id < 0) {
                if (effect.busy() && !s.mayShorten() && !engine_.input->keys.isPressed(bit(Key::Decide)) &&
                    !engine_.input->pointers.tapped(0)) {
                    again(true);
                }
            } else if (!s.runsQuietly()) {
                if (effect.busy()) {
                    earlyStopEffect(channel, 0);
                    return again(false);
                }
                if (!effect.load(id)) return again(false);
                sounds.playEffect({channel, id, 0, 1.0f, 0, 0.0f, 0, 0});
            }
            return;
        }
        default: return;
    }
}

// Case 81: B channel = -1 (one of 16 to 23 that is free), D id. An id: B mode, C volume = 255, B pan, I fade in. No id: I frames,
// the effect stops, or all of them without a channel.
void ScriptCommands::earlyEffect(Context& c) {
    Script& s = script();
    SoundPlayer& player = *engine_.sound;
    ScriptSounds& sounds = engine_.scriptSounds();
    OperandReader& in = c.operands();
    const bool jumps = s.jumping();
    uint32_t& picked = c.sounds.picked;
    int32_t channel = in.s8(-1);
    const int32_t id = in.i32();
    const auto pick = [&](uint32_t& taken) {
        const int free = sounds.pickEffect(taken);
        taken |= 1u << (free & 31);
        return free;
    };
    if (channel < 0 && id > 0) channel = pick(picked);

    if (channel < 0 || channel >= SoundPlayer::kEffects) {
        if (id == 0) {
            const int32_t frames = in.i16();
            const int32_t length = s.mayShorten() ? 0 : frames;
            for (int i = 0; i < SoundPlayer::kEffects; ++i) earlyStopEffect(i, length);
            if (jumps) {
                picked = 0;
            } else {
                c.waits.untilEffectsEnd = true;
                c.running = false;
            }
        }
        if (!c.running) picked = 0;
        return;
    }
    SoundChannel& effect = player.effect(channel);
    SoundRecord& record = sounds.effects[static_cast<size_t>(channel)];
    if (id == 0) {
        const int32_t frames = in.i16();
        earlyStopEffect(channel, s.mayShorten() ? 0 : frames);
        if (!jumps) {
            c.running = false;
            Context ahead = Context::light(c);
            const int next = ahead.fetch();
            if (next == op(Op::SE)) {
                ahead.operands().s8();
                c.running = ahead.operands().i32() == 0;
            } else if (next == op(Op::SE_STOP)) {
                c.running = true;
            }
        }
        if (!c.running) picked = 0;
        return;
    }

    const int32_t mode = in.s8();
    int32_t volume = in.u8(255);
    const int32_t pan = in.s8();
    const int32_t fadeIn = in.i16();
    if (jumps && mode != 2 && mode != 4) {
        if (keepsSounding(record)) earlyStopEffect(channel, 0);
    } else {
        // Its channel is free and its file there, and so it is with the effects right behind it: they start together.
        bool waits = false;
        if (effect.busy()) {
            earlyStopEffect(channel, 0);
            waits = true;
        }
        if (!jumps) {
            if (!effect.load(id)) waits = true;
            bool once = mode == 1;
            c.running = false;
            uint32_t taken = picked;
            Context ahead = Context::light(c);
            for (;;) {
                const int next = ahead.fetch();  // 0x48d1a8: the machine's own commands end it, too
                if (next == op(Op::SE)) {
                    OperandReader& then = ahead.operands();
                    int32_t other = then.s8();
                    const int32_t otherId = then.i32(), otherMode = then.s8();
                    if (other < 0 && id > 0) other = pick(taken);
                    if (otherId == 0 || otherMode != mode) break;
                    if (other >= 0 && other < SoundPlayer::kEffects && player.effect(other).busy()) {
                        earlyStopEffect(other, 0);
                        waits = true;
                    }
                    if (!effect.load(otherId)) waits = true;
                    c.running = true;
                    if (once) {
                        if (otherMode == 1) break;
                        c.running = false;
                    }
                    once = otherMode == 1;
                    continue;
                }
                if (once) {
                    c.running = false;
                    break;
                }
                if (next == op(Op::SE_STOP) || next == op(Op::VOLUME)) {
                    c.running = true;
                    continue;
                }
                if (isAnyOf(next, {Op::MESSAGE, Op::WIPE, Op::WAIT, Op::DRAW})) {
                    c.running = true;
                    break;
                }
                const bool shows = next >= op(Op::INIT) && next <= op(Op::TASK);  // 42 to 90 in the exe's own numbers
                if (!shows) break;
            }
        }
        if (waits) {
            c.repeat();
            picked = 0;
            return;
        }
    }
    if (fadeIn != 0 && !s.mayShorten()) effect.setFadeIn(static_cast<int>(static_cast<double>(fadeIn) * 1000.0 / 60.0));
    // What sounds once isn't begun while a scene is skipped, and what holds the script not while the text runs on, either.
    const bool drops = (mode == 0 || mode == 1) && ((mode == 1 && s.marks.runMode != RunMarks::kNone) || s.maySkipScene());
    if (drops) {
        clearRecord(record);  // (its file is let go: the Loader's business)
    } else {
        sounds.playEffect({channel, id, mode, volumeOf(volume), pan, 0.0f, 0, 0});
    }
    if (!c.running) picked = 0;
}

// Case 85: S name, B its sounds go on, B kind (1: skipping passes over it), U the picture behind it, I volume = 255, I frames,
// I and I two effects.
void ScriptCommands::earlyMovie(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    Movie::Command film;
    film.name = utf16ToUtf8(c.expandedText());
    OperandReader& in = c.operands();
    film.sounds = in.s8();
    film.kind = in.s8();
    film.picture = in.u16();
    film.volume = volumeOf(in.i16(255));
    film.skipFrames = in.i16();
    film.effects[0] = in.i16();
    film.effects[1] = in.i16();
    const auto records = [&] {
        for (int group = 0; group < c.records.form().groups; ++group) {
            for (int i = 0; i < perGroup(); ++i) s.resetRecord(c.records.picture(group, i));
        }
        for (LayerRecord& layer : c.records.layers) layer.reset();
        c.records.picture(0, 0).picture = static_cast<uint16_t>(film.picture);
    };
    if (s.jumping()) return records();
    if (engine_.options->skipAll == 0 && !c.machine().readFlags.isRead(s.mainContext.scriptNumber(), c.textNumber) &&
        film.kind != 1) {
        s.stopSkipping();
    }
    if (film.effects[0] != 0) {
        SoundChannel& effects = engine_.sound->effect(0);
        const bool first = effects.load(film.effects[0]);
        const bool second = film.effects[1] == 0 || effects.load(film.effects[1]);
        if (!first || !second) {
            c.repeat();
            return;
        }
    }
    if (film.kind == 1 && s.mayShorten()) {
        if (!screen.fileThere(film.picture)) {
            screen.askForPicture(film.picture);
            c.repeat();
            return;
        }
        if (film.picture != 0) {
            records();
            screen.showPicture(film.picture, 1);
        }
        s.mainContext.leaveText();
    } else {
        engine_.movie().play(film);  // 0x50dc80
    }
    c.running = false;
}

}  // namespace nyan::luca
