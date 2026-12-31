// The second half of commands_flow.cpp: MOVIE, SCENE_REPLAY_END and the commands behind it, the pad's vibration, the games' own
// commands, and what the script machine asks its host (ScriptHost). Cases of the big switch: Kanon.exe 0x14018de40, CARTAGRA.exe
// 0x1401ee3f0, LUNARiA.exe 0x140189c80, AIR.exe 0x14018f3b0.
//
// Addresses without a name are Kanon.exe's. LOOPERS.exe and SummerPocketsRB.exe can't be read: nothing here is checked in
// LOOPERS.exe or in SummerPocketsRB.exe. private/docs/luca-trace/tasks-commands-flow.md.

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/error.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/config_file.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/title_menu.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

constexpr EngineVar kVarFilmStarted{26003};     // MOVIE sets it; the main loop and the message window look at it
constexpr EngineVar kVarFilmStartedToo{26038};  // the same, for the message window alone

// The scene is only what the records say from now on: nothing but one picture, at group 0, index 0. In MOVIE, written out twice.
void recordsOfOnePicture(Script& script, Context& c, int picture) {
    for (int group = 0; group < c.records.form().groups; ++group) {
        for (int index = 0; index < c.records.form().perGroup; ++index) script.resetRecord(c.records.picture(group, index));
    }
    for (LayerRecord& layer : c.records.layers) layer.reset(true);
    c.records.picture(0, 0).picture = static_cast<uint16_t>(picture);
}

// The exes compare names without regard to ASCII case.
bool sameName(std::string_view a, std::string_view b) {
    const auto lower = [](char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + 32) : ch; };
    return std::ranges::equal(a, b, {}, lower, lower);
}

}  // namespace

// ---- 119: films ---------------------------------------------------------------------------------------------------------------

// Case 119 MOVIE: S name, B sounds, B kind = 3, U picture, H volume = 1, I frames = -1, I value, D sound, D sound. The same in
// all four exes but for the number of picture groups.
void ScriptCommands::movie(Context& c) {
    Script& s = script();
    Screen& screen = engine_.screen();
    Movie::Command film;
    film.name = utf16ToUtf8(c.expandedText());
    OperandReader& in = c.operands();
    film.sounds = in.s8(0);
    film.kind = in.s8(3);
    film.picture = in.u16();
    film.volume = in.half(1.0f);
    film.skipFrames = in.i16(-1);
    film.value = in.i16();
    film.effects[0] = in.i32();
    film.effects[1] = in.i32();
    c.write(kVarMovieNext, 0);
    if (s.jumping()) {
        recordsOfOnePicture(script(), c, film.picture);
        return;
    }
    // A film ends skipping that is for read texts only, if the text it stands behind was not read.
    if (engine_.options->skipAll == 0 && !mainTextRead(s.context(), c.textNumber)) s.stopSkipping();
    if (film.effects[0] != 0) {
        // The second sound is only looked at when there is a first one.
        SoundChannel& effects = engine_.sound->effect(0);
        const bool first = effects.load(film.effects[0]);
        const bool second = film.effects[1] == 0 || effects.load(film.effects[1]);
        if (!first || !second) {
            c.repeat();
            return;
        }
    }
    if (film.kind == 5 && s.maySkipScene()) {
        // Passed over: only the picture behind it is shown. (The exe lets go of the sounds' files here, 0x140156c30.)
        if (!screen.fileThere(film.picture)) {
            screen.askForPicture(film.picture);
            c.repeat();
            return;
        }
        if (film.picture != 0) {
            recordsOfOnePicture(script(), c, film.picture);
            screen.showPicture(film.picture, 1);
        }
        s.context().leaveText();  // 0x1402081b0
    } else {
        s.endJumpBack();  // 0x140207130
        if (FilmTask* own = filmTask(film.name)) {
            own->playFilm(film.name, film.picture);  // 0x14008c190
            c.notAtEnd = false;
        } else {
            c.write(kVarFilmStarted, 1);
            c.write(kVarFilmStartedToo, 1);
            engine_.movie().play(film);
        }
    }
    c.running = false;
}

// 0x140079100: the map 0x140f637e0 / 0x140fff390, by names without regard to ASCII case.
FilmTask* ScriptCommands::filmTask(const std::string& name) const {
    for (const auto& [film, task] : filmTasks) {
        if (sameName(film, name)) return task;
    }
    return nullptr;
}

// ---- 131, 132: scenes played again ---------------------------------------------------------------------------------------------

// Case 131 SCENE_REPLAY_END: I group ... Empty in Kanon.exe, LUNARiA.exe and AIR.exe; CARTAGRA.exe 0x1401f72f5.
void ScriptCommands::sceneReplayEnd(Context& c) {
    if (!c.machine().dialect().replayEndGroups) return;
    Script& s = script();
    if (engine_.messageWin().window.fades()) {
        c.repeat();
        return;
    }
    engine_.systemData().playScript(c.scriptNumber());
    const Task* endings = engine_.findTask("task::EndingList");
    if (endings != nullptr && endings->startedWithParents()) {
        // The scene was started from the list of endings: it is over.
        if (s.jumping()) {
            s.jumpState = 2;
            c.repeat();
            return;
        }
        c.running = false;
        c.started = false;
        return;
    }
    // For each choice that is named what the player took there last, and then the same for the last choice of all.
    constexpr int32_t kAny = static_cast<int32_t>(0xcccccccc);
    for (;;) {
        const int32_t choice = c.operands().i16(kAny);
        noteLastChoice(choice == kAny ? std::nullopt : std::optional<int32_t>(choice));
        if (choice == kAny) return;
    }
}

// CARTAGRA.exe, written out in 131 and in END (0x1401ec030, case 25): back through the undo steps to the newest one that stands at
// a SELECT, of this number if there is one; its item counts as the one taken before the script's end.
void ScriptCommands::noteLastChoice(std::optional<int32_t> choice) {
    Script& s = script();
    for (int back = 0; back < s.undo.count; ++back) {
        const SavedState& state = s.undo.before(back);
        s.look.copyLight(s.context());
        state.readInto(engine_, s.look, SavedState::Read::Alone, false);
        s.look.next = s.look.position;
        if (s.look.fetch() != static_cast<int>(Op::SELECT)) continue;
        s.look.operands().i16();
        const int32_t number = s.look.operands().i16();
        if (choice && number != *choice) continue;
        engine_.systemData().chooseBeforeEnd(number, s.look.choice.item);
        return;
    }
}

// Case 132 SAVE_THUMBNAIL: empty in all four exes.
void ScriptCommands::saveThumbnail(Context& /*c*/) {}

// ---- 133, 134: files ahead of time ---------------------------------------------------------------------------------------------

// Case 133 TEXTURE_PREFETCH: I on, I count, U picture ...: the pictures are made ready for the renderer. on != 0, or the message
// window is there: with frames meanwhile; else the picture stands still once the files are read. The list is 0x1410b5ac0
// (0x14001f380 adds, 0x14001f570 goes on with it, 0x1400202b0 empties it).
void ScriptCommands::prefetchTexture(Context& c) {
    Script& s = script();
    if (!s.jumping()) {
        Screen& screen = engine_.screen();
        if (screen.busy() && !screen.transition.running) {
            s.waiting = 1;  // 0x14018e238
            c.repeat();
            return;
        }
        OperandReader& in = c.operands();
        const bool frames = in.i16() != 0;
        GameFiles& files = *engine_.files;
        if (prefetched_.empty()) {
            const int32_t count = in.i16();
            const auto add = [&](int picture) {
                if (picture == 0 || !files.has(FileKind::Images, picture)) return;
                for (const Prefetched& p : prefetched_) {
                    if (p.picture == picture) return;
                }
                prefetched_.emplace_back();
                prefetched_.back().picture = picture;
            };
            const auto value = [&](int which, int picture) { return static_cast<int>(files.value(FileKind::Images, which, picture)); };
            for (int32_t i = 0; i < count; ++i) {
                const int picture = in.u16();
                if (!files.has(FileKind::Images, picture)) continue;
                add(picture);
                // With it the picture it lies on and the one below that, or else its forms in the other languages.
                if (const int base = value(image_value::kBase, picture)) {
                    add(base);
                    add(value(image_value::kBase, base));
                } else {
                    for (int k = 1; k < value(image_value::kLanguages, picture); ++k) add(picture + k);
                }
            }
        }
        if (prefetched_.empty()) return;
        if (!s.maySkipScene()) {
            bool reading = false;
            for (const Prefetched& p : prefetched_) {
                if (!engine_.loader->pictureLoaded(p.picture)) {
                    engine_.loader->requestPicture(p.picture);
                    reading = true;
                }
            }
            if (reading) {
                c.repeat();
                return;
            }
            const ImageRef& box = engine_.messageWin().window;
            const bool boxThere = box.stateNow() != -1 && box.visible &&
                                  !(box.alpha.state == Fader<int>::Rising && box.alpha.delay != 0.0f);  // 0x140032170
            for (Prefetched& p : prefetched_) {
                if (p.done) continue;
                // The exe has a thread that decodes and looks every millisecond whether half the frame is over; here the
                // pictures are made one by one, with the same limit between them.
                p.done = engine_.textures->open(p.texture, p.picture);
                const FrameClock& clock = *engine_.clock;
                const bool due = (boxThere || frames) && clock.sinceStep() >= clock.millisecondsPerFrame() * 0.5;
                if (!p.done || (due && &p != &prefetched_.back())) {
                    c.repeat();
                    return;
                }
            }
        }
    }
    prefetched_.clear();
}

// Case 134 CLOSE_PRELOAD_FILE: I kind, I count, then U picture ... (kind 0) or D sound ... (kind 1: music, effects, then voices).
// A file that is in memory is taken and let go of, which frees it unless somebody else has it (0x1400cd060, 0x1400cd5c0).
void ScriptCommands::closePreloadedFile(Context& c) {
    const int32_t kind = c.operands().i16();
    const int32_t count = c.operands().i16();
    const auto close = [&](FileKind files, int id) {
        if (!engine_.loader->loaded(files, id)) return;
        engine_.loader->keep(files, id);
        engine_.loader->release(files, id);
    };
    if (kind == 0) {
        for (int32_t i = 0; i < count; ++i) {
            const int picture = c.operands().u16();
            if (engine_.files->has(FileKind::Images, picture)) close(FileKind::Images, picture);
        }
    } else if (kind == 1) {
        for (int32_t i = 0; i < count; ++i) {
            const int sound = c.operands().i32();
            for (FileKind files : {FileKind::Music, FileKind::Effects, FileKind::Voices}) {
                if (!engine_.files->has(files, sound)) continue;
                close(files, sound);
                break;
            }
        }
    }
}

// Case 135 CLEAR_UNDO_INFO of CARTAGRA.exe (0x1401f5b7c); Kanon.exe, LUNARiA.exe and AIR.exe have no such command. In spite of its
// name it empties the records of pictures: B group (0 to 7), B index, below 0 all ten.
void ScriptCommands::clearUndoInfo(Context& c) {
    const int32_t group = c.operands().s8();
    const int32_t index = c.operands().s8();
    // (A group below 0 passes the exe's test, too, and would write in front of the records; no script has one.)
    if (group < 0 || group >= 8 || index >= engine_.screen().perGroup()) return;
    for (int i = index < 0 ? 0 : index; i < (index < 0 ? 10 : index + 1); ++i) script().resetRecord(c.records.picture(group, i));
}

// ---- 24, 25, 28 and the developers' two: what the machine hands on (0x14018b810, CARTAGRA.exe 0x1401ec030) ---------------------

// A jump has come to its end: this command runs again when the screen is back.
void ScriptCommands::endJumpHere(Context& c) {
    engine_.messageWin().close(1, false);  // 0x1401db360
    script().jumpState = 2;
    c.repeat();
}

// Case 24 JUMPPOINT: I kind; 0 = the beginning of a scenario. Only of the main context (ScriptVm::runOwn). (The exes also ask the
// option +0xc8, 0x140514d88, "jumps go to choices only": nothing in them sets it.)
void ScriptCommands::jumpPoint(ScriptVm& vm) {
    Context* c = vm.asContext();
    if (c == nullptr) return;
    Script& s = script();
    // Outside of a jump, or while there are more of them to pass, it is a place to go back to.
    if (s.runsQuietly() && !(s.jumpsLeft != 0 && --s.jumpsLeft > 0)) {
        endJumpHere(*c);
        return;
    }
    if (s.jumpedBack) {
        s.endJumpBack();
        s.startReadingAhead(true);
    }
    c->jumpPointKind = c->operands().i16() == 0 ? 2 : 1;
    s.keepUndoState();
}

// Case 25 END, and the test in front of it in 0x14018de40.
bool ScriptCommands::atEnd(ScriptVm& vm) {
    Context* c = vm.asContext();
    if (c == nullptr) return false;
    Script& s = script();
    if (c == &s.context() && s.jumping()) {
        if (c->read(kVarRunsBehindDialogs) == 0) {
            s.jumpState = 2;
            c->repeat();
        } else {
            endJumpHere(*c);
        }
        return true;
    }
    if (c == &s.readAhead) engine_.titleMenu().queueFiles();  // 0x140313180: the title comes next
    // CARTAGRA.exe alone: the choice before the end is what the list of endings answers with.
    if (c == &s.context() && rules_.endingsAnswerChoices) noteLastChoice(std::nullopt);
    return false;
}

std::optional<size_t> Script::namedTaskValue(std::string_view name) const {
    for (const auto& [known, place] : taskValueNames) {
        if (sameName(known, name)) return place;
    }
    return {};
}

// Case 28 TASKSCRVAR: the named values that tasks keep with the script (0x1414e2600, CARTAGRA.exe 0x14165fbd0). Kanon.exe's and
// AIR.exe's list is always empty; no script of the four has the command. The value's slots 15 to 19.
void ScriptCommands::scriptForTask(ScriptVm& vm, const std::string& task, int action, const std::u16string& text) {
    Context* c = vm.asContext();
    if (c == nullptr) return;
    const std::optional<size_t> place = script().namedTaskValue(task);
    if (!place) return;
    const int32_t value = c->evaluate(text);
    int32_t& kept = c->taskValue(*place);
    switch (action) {
        case 2: kept = static_cast<int32_t>(static_cast<uint32_t>(kept) + static_cast<uint32_t>(value)); break;
        case 3: kept = static_cast<int32_t>(static_cast<uint32_t>(kept) - static_cast<uint32_t>(value)); break;
        case 4: kept |= value; break;
        case 5: kept &= value; break;
        default: kept = value; break;
    }
}

// PRINTF: the exe writes it into its log (0x1401a8190).
void ScriptCommands::print(ScriptVm& /*vm*/, const std::u16string& text) { engine_.log(utf16ToUtf8(text)); }

// DIALOG: kind 0 a message, 2 one of kind 9, 8 as it is. The caller has already ended the context.
void ScriptCommands::dialog(ScriptVm& /*vm*/, int kind, const std::u16string& text) {
    // The exe reads a text per language; the machine hands on the first alone, which then stands for the others, too.
    engine_.dialog().ask(kind == 2 ? 9 : kind, LanguageStrings{text, {}, {}});
}

void ScriptCommands::log(const std::string& line) { engine_.log(line); }

// The end of 0x140189ec0 (CARTAGRA.exe 0x1401ea620): the text last seen is forgotten, unless a line of the log is being shown.
void ScriptCommands::textLeft(ScriptVm& /*vm*/) {
    // LITBUS_WIN32.exe 0x488750 doesn't ask for the line.
    if (engine_.game != LucaGame::LittleBusters && engine_.logVoice().startedWithParents()) return;
    script().lastNumber = script().lastScript = -1;
}

// ---- the characters' volumes ------------------------------------------------------------------------------------------------------

// The player's volumes go back into the set they are of, and those of another set become the ones in use. The same in CHAR_VOLUME,
// in 0x14019ee50 and in the reader of a state (0x140186480).
void ScriptCommands::changeVolumeSet(int32_t from, int32_t to) {
    Script& s = script();
    const auto row = [](std::vector<std::vector<int8_t>>& sets, int32_t i) -> std::vector<int8_t>& {
        if (i < 0 || static_cast<size_t>(i) >= sets.size()) fail("Luca System: a set of character volumes the game has not");
        return sets[static_cast<size_t>(i)];
    };
    const size_t characters = static_cast<size_t>(std::max(0, engine_.style->voiceVolumes));  // cDefine +0x458, 0x1416405a8
    if (s.playerQuarterDb.size() < characters) s.playerQuarterDb.resize(characters);
    if (s.gameQuarterDb.size() < characters) s.gameQuarterDb.resize(characters);
    std::vector<int8_t>& old = row(s.playerVolumeSets, from);
    for (size_t i = 0; i < std::min(old.size(), characters); ++i) old[i] = static_cast<int8_t>(s.playerQuarterDb[i]);
    const std::vector<int8_t>& game = row(s.gameVolumeSets, to);
    const std::vector<int8_t>& player = row(s.playerVolumeSets, to);
    for (size_t i = 0; i < std::min(game.size(), characters); ++i) {
        s.gameQuarterDb[i] = game[i];
        // The exe reads the player's row without looking at its length; both rows are as long (params.hpp).
        if (i < player.size()) s.playerQuarterDb[i] = player[i];
    }
}

// In 0x14019ee50 / 0x1401ff290: another script begins with the first set. Only where the game has sets (0x14164276e).
void ScriptCommands::scriptBegins(ScriptVm& vm) {
    Context* c = vm.asContext();
    if (c == nullptr || script().gameVolumeSets.empty()) return;
    if (c->isMain()) changeVolumeSet(c->volumeSet, 0);
    c->volumeSet = 0;
}

// The end of case 31 (ARFLAGSET without a script): the message on show gets the colour of a text that was read, or not.
void ScriptCommands::readFlagsReset() {
    MessageWin& win = engine_.messageWin();
    if (!win.textOnShow) return;
    // The flags are all alike now; the exe has this loop twice, for each of the two.
    const Bytes& flags = script().context().machine().readFlags.flags;
    const int entry = !flags.empty() && flags[0] != 0 ? 2 : 1;
    for (int language = 0; language < languageCount(engine_.game); ++language) {
        Text& text = win.texts[language];
        TextLine& name = win.names[static_cast<size_t>(language)];
        // 0x1401ade30 (CARTAGRA.exe 0x14020e6a0, LUNARiA.exe 0x1401ab250, AIR.exe 0x1401b1a10), only if the text has a name.
        TextGlyph* glyphs = text.nameState != 0 ? const_cast<TextGlyph*>(text.glyphs(name)) : nullptr;
        for (int i = 0; glyphs != nullptr && i < name.glyphs; ++i) {
            glyphs[i].marks = static_cast<uint8_t>((glyphs[i].marks & ~TextGlyph::kPalette) | (entry & TextGlyph::kPalette));
        }
        for (int line = 0; line < text.lineCount; ++line) text.setLinePalette(line, entry);
    }
}

// 0x140095c60, CARTAGRA.exe 0x1400edd80. While the first scripts run there is no Script here yet; in the exe its marks are still 0.
bool ScriptCommands::jumping() { return engine_.hasScript() && script().jumping(); }
bool ScriptCommands::runningThrough() { return engine_.hasScript() && script().runsQuietly(); }

// ---- values from 24001 on, and the tasks' ------------------------------------------------------------------------------------------

// Kanon.exe 0x1402f4090, CARTAGRA.exe 0x140357a70, LUNARiA.exe 0x1402df970, AIR.exe 0x1402f3dd0.
int32_t ScriptCommands::gameValue(ScriptVm& vm, int32_t number) {
    Script& s = script();
    switch (gameValueRulesFor(engine_.game).of(number)) {
        // The developers' command line sets the flags (0x141034f28); there is none here. 0x80 of them or a launch parameter means a
        // demo, too.
        case GameValue::LaunchFlags:
        case GameValue::None: return 0;
        case GameValue::Demo: return engine_.titleMenu().demo ? 1 : 0;  // 0x140593b42
        case GameValue::SkipA: return s.mayShorten() ? 1 : 0;
        case GameValue::SkipB: return s.maySkipScene() ? 1 : 0;
        case GameValue::Six: return 6;
        case GameValue::MusicIs100001: return engine_.sound->music().id() == 100001 ? 1 : 0;
        case GameValue::RunMode: return s.marks.runMode;
        // LITBUS_WIN32.exe 0x5137e0.
        case GameValue::Three: return 3;
        case GameValue::MazeCell: return mazeCell(vm).value_or(0);
        case GameValue::MazeState: {
            const std::optional<int32_t> value = mazeCell(vm);
            return value ? vm.read(6076 + *value) : 0;
        }
        case GameValue::ClearedRoutes: {
            const std::vector<int32_t> routes = gameValueRulesFor(engine_.game).routes;
            return static_cast<int32_t>(std::count_if(routes.begin(), routes.end(), [&](int32_t route) { return vm.read(route) != 0; }));
        }
        case GameValue::PageRestored: return engine_.messageWin().pageRestored ? 1 : 0;
    }
    return 0;
}

// Which cell of the maze lies where the player is, by the variables 6073 (x) and 6074 (y); -1 = none, nothing outside of the map.
std::optional<int32_t> ScriptCommands::mazeCell(ScriptVm& vm) {
    const int32_t x = vm.read(6073), y = vm.read(6074);
    if (x < 0 || x >= 20 || y < 0 || y >= 20) return {};
    const auto* pictures = engine_.images ? dynamic_cast<const LittleBustersPictures*>(engine_.images->ownPictures) : nullptr;
    return pictures ? pictures->view().cellAt(x, y) : -1;
}

// Empty in the exes that can be read.
void ScriptCommands::setGameValue(ScriptVm& /*vm*/, int32_t /*number*/, int32_t /*value*/) {}

// CARTAGRA.exe 0x1401de760 asks slot 20 of each value (0x1403cc9b0): it takes what it was made with, which is 0 for all six;
// Context::reset() has done that already.
void ScriptCommands::taskValuesReset(ScriptVm& /*vm*/) {}

// No exe that can be read has functions (their lists, Kanon.exe 0x140f637d0's neighbours, are never filled); SummerPocketsRB.exe
// lists 62 names. TODO(S): not to be found out without its code; the evaluator then takes the call as wrong.
std::optional<int32_t> ScriptCommands::call(ScriptVm& /*vm*/, std::u16string_view /*name*/, const std::vector<int32_t>& /*arguments*/) {
    return {};
}

// `task::name` in 0x1401a27c0 / 0x1402031f0; CARTAGRA.exe knows `task::name.isRunning`, too, for a task instead of a value.
std::optional<int32_t> ScriptCommands::taskValue(ScriptVm& vm, std::u16string_view task) {
    const std::string name = utf16ToUtf8(task);
    if (Context* c = vm.asContext()) {
        if (const std::optional<size_t> place = script().namedTaskValue(name)) return c->taskValue(*place);
    }
    if (!rules_.taskValuesKnowRunning) return {};
    const size_t dot = name.find('.');
    if (dot == std::string::npos || !sameName(std::string_view(name).substr(dot), ".isRunning")) return {};
    // 0x140208aa0 looks in 0x1411ba908, where 0x1401e10a0 puts the game's own tasks (0x1411ba800) and no other one: a page of the
    // menus (Music, its VolumeSetting ...) is not found by its name, and the expression goes on without a value.
    for (const Task* own : engine_.tasks->gameTasks()) {
        if (sameName(own->name(), std::string_view(name).substr(0, dot))) return own->startedWithParents() ? 1 : 0;
    }
    return {};
}

// ---- LOOPERS.exe's own commands ----------------------------------------------------------------------------------------------------------
// (ownCommand(), with AIR.exe's HAIKEI_SET, is in commands_scene.cpp.) LOOPERS.exe's code can't be read; what is known of the four comes
// from its scripts, versions-script.md 6. LOG_PAUSE and SCRIPTLINE stand in no script of the game. TODO: what they do is unknown.

// COUNTER_SET: two numbers, 0 in every script. fitted: a clock starts here.
void ScriptCommands::ownCounterSet(Context& c) { c.waits.counterBegan = engine_.clock->counter(); }

// COUNTER_WAIT as LOOPERS.exe has it: I time, I 0. Data: fifteen in a row in one script ask for 1500 to 6325, now more, now less than the
// one before, and each for a few hundred more than its line's voice has milliseconds: so ms, and counted anew from the end of the last
// one. guess: what ends it early is as in Kanon.exe's COUNTER_WAIT (51); not checked in LOOPERS.exe.
void ScriptCommands::ownCounterWait(Context& c) {
    Script& s = script();
    const double now = engine_.clock->counter();
    const double units = c.operands().i16() * 60.0 / 1000.0;
    if (now - c.waits.counterBegan < units && !s.mayShorten() && !s.jumping()) {
        c.repeat();
        s.waiting = 1;
        return;
    }
    c.waits.counterBegan = now;
}

}  // namespace nyan::luca
