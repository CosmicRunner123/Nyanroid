#include "nyan/luca/tasks/script.hpp"

// What the scenario's walks ahead do with one command: the files it will need are asked for, choices are passed, the next voices
// are looked for. The walks themselves are in script_state2.cpp (readAheadSome), message_win.cpp and commands_flow.cpp.
//
// Addresses: Kanon.exe / CARTAGRA.exe / LUNARiA.exe / AIR.exe; all four were read and do the same but for the sizes of their
// records. Not checked in LOOPERS.exe, not checked in SummerPocketsRB.exe.
// private/docs/luca-trace/tasks-script-ahead.md.

#include <cstdint>
#include <optional>
#include <string>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/ev_scroll.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

bool is(int command, Op op) { return command == static_cast<int>(op); }

// 0x140154e90, then 0x1400d0b70: a sound of the archive its number belongs to; one of no length is none. (0x14020d960 in
// CARTAGRA.exe and 0x1401b0cb0 in AIR.exe are both in one.)
void queueSound(Engine& engine, int id) {
    const std::optional<FileKind> kind = engine.files->soundKind(id);
    if (kind && engine.files->length(*kind, id) > 0) engine.loader->queue(*kind, id);
}

// The walk ends here: the context stands at this command and has no script any more.
void stopWalk(Context& walker) {
    walker.next = walker.position;
    walker.running = false;
    walker.notAtEnd = false;
    walker.started = false;
    walker.forgetNumber();
}

}  // namespace

// 0x1401a2560 / 0x140202fa0 / 0x14019e880 / 0x1401a4ad0. SELECT: the walker's variable gets the item that was taken the last time
// (the first one if there was none), and the walk goes on: false. True: the walk ends here, for one of three reasons: a
// demonstration's end, a choice that is among the last three passed (the script goes round), or a TASK command whose task wants them in
// order (Task::commandsInOrder); it gets the command first.
bool Script::passChoice(Context& walker, bool forFiles) {
    if (rules().early) {
        if (earlyPassGame(walker, forFiles)) {
            stopWalk(walker);
            return true;
        }
    } else if (walker.read(kVarReadingAhead) == 0 && is(walker.command(), Op::EX)) {
        const OperandReader operands = walker.operands();
        if (walker.operands().i16() == 998 && engine_.titleMenu().demo) {  // 0x140593b42
            // The title comes next: its files and those of its pages are queued (slot 33).
            TitleMenu& title = engine_.titleMenu();
            title.queueFiles();
            for (FiberTask* child : title.children()) child->queueFiles();
            stopWalk(walker);
            return true;
        }
        walker.operands() = operands;
    }

    if (is(walker.command(), Op::SELECT)) {
        OperandReader& in = walker.operands();
        const int32_t variable = in.i16();
        int32_t number = in.i16();
        // (The exe goes on reading, a number and a text, and does nothing with them.)
        ChoiceState& choice = walker.choice;
        choice.number = number;
        // A choice that comes more than once has a flag for each time.
        const int8_t place = number >= 0 && static_cast<size_t>(number) < choiceGroupPlaces.size()
                                 ? static_cast<int8_t>(choiceGroupPlaces[static_cast<size_t>(number)])
                                 : int8_t{-1};
        if (place >= 0) {
            const size_t group = static_cast<size_t>(place);
            if (group < choice.groupCounts.size()) number += static_cast<int8_t>(choice.groupCounts[group]);
        } else if (number > -1) {
            number += choice.repeat;
        }
        for (const int32_t last : choice.lastPassed) {
            if (last != number) continue;
            stopWalk(walker);
            return true;
        }
        const int32_t item = engine_.systemData().chosen(number);  // 0x14015da70, 0x140507dc8 of them; -1 = none
        walker.write(variable, item < 0 ? 0 : item);
        choice.lastPassed[static_cast<size_t>(choice.passed % 3)] = number;
        ++choice.passed;
        return false;
    }

    if (is(walker.command(), Op::TASK)) {
        const OperandReader operands = walker.operands();
        const int32_t number = walker.operands().i16();
        Task* const task = number > 0 ? engine_.tasks->byScriptNumber(number) : nullptr;
        if (task && task->commandsInOrder) {
            task->scriptCommand(walker);  // slot 78
            stopWalk(walker);
            return true;
        }
        walker.operands() = operands;
    }
    return false;
}

// 0x1401a1380 / 0x1402026d0 / 0x14019dfe0 / 0x1401a39e0. The records it writes are the walker's own: they say which picture a SCALE
// would be about. In the exe a group or a place that the game has not is written wherever it falls; here it is passed over.
bool Script::askForCommand(Context& walker) {
    if (passChoice(walker)) return true;
    const int command = walker.command();
    if (walker.read(kVarReadingAhead) == 0) {
        if (is(command, Op::EX)) return true;
        if (engine_.game == LucaGame::Harmonia && command == walker.machine().dialect().command(Op::EF_001010)) {  // HarmoniaFHD.exe 0x1402da210
            const auto [plain, behind] = harmoniaPictures(engine_, walker.operands().i16(0));
            engine_.screen().queuePicture(plain);
            engine_.screen().queuePicture(behind);
            return true;
        }
        if (walker.runOwn()) return true;
    }
    if (rules().early && earlyAskForCommand(walker)) return true;

    Loader& loader = *engine_.loader;
    ScreenRecords& records = walker.records;
    const int groups = records.form().groups;
    const auto isPlace = [&](int group, int index) { return group >= 0 && group < groups && index >= 0 && index < records.form().perGroup; };
    const auto isLayer = [&](int index) { return index >= 0 && index < static_cast<int>(records.layers.size()); };
    OperandReader& in = walker.operands();

    switch (static_cast<Op>(command)) {
    case Op::MESSAGE: {
        const int32_t voice = in.i16();
        if (walker.voicesToPass != 0 && voice != 0) --walker.voicesToPass;
        for (int i = 0; i < walker.machine().dialect().languages; ++i) in.text();
        in.s8();
        break;
    }
    case Op::LOG_BEGIN:
    case Op::BGM_PUSH:
    case Op::BGM_POP:
    case Op::SAVE_THUMBNAIL:
        break;
    case Op::INIT: {
        const int group = in.s8(), index = in.s8(-1);
        if (group < 0) {
            if (index < 0) {
                for (LayerRecord& layer : records.layers) layer.reset(true);  // 0x1401b11d0(.., 1)
            } else if (isLayer(index)) {
                records.layers[static_cast<size_t>(index)].reset(true);
            }
        } else if (index < 0) {
            for (int i = 0; i < records.form().perGroup && group < groups; ++i) resetRecord(records.picture(group, i));
        } else if (isPlace(group, index)) {
            resetRecord(records.picture(group, index));
        }
        break;
    }
    case Op::IMAGELOAD:
    case Op::IMAGEUPDATE: {
        const int group = in.s8(), index = in.s8(), picture = in.u16();
        if (group < 0) break;
        engine_.screen().queuePicture(picture);  // 0x1401ee070
        // The exe asks for no more than 0 or above: a place beyond the tenth is one of the next group's.
        if (index < 0) break;
        const int at = group * records.form().perGroup + index;
        if (at < groups * records.form().perGroup) records.picture(at / records.form().perGroup, at % records.form().perGroup).picture = static_cast<uint16_t>(picture);
        break;
    }
    case Op::SCALE: {
        const int group = in.s8(), index = in.s8();
        in.u16();
        const float x = in.f32(1.0f), y = in.f32(1.0f);  // 0x1404a53c8
        const int thereAndBack = in.s8();
        in.s8();
        int centreX = in.i16(), centreY = in.i16();
        // Only a layer's record gets anything. The edges and the middle go by the size of the picture that the record of the
        // group -1 names: memory that isn't a record, 0 here (as in the command itself, commands_scene.cpp).
        if (group != -1 || thereAndBack != 0 || !isLayer(index)) break;
        if (centreX == 0x7fff || centreX == 0x7ffd || centreX == 0x7ffb) centreX = 0;
        if (centreY == 0x7ffe || centreY == 0x7ffc || centreY == 0x7ffb) centreY = 0;
        LayerRecord& layer = records.layers[static_cast<size_t>(index)];
        layer.used = true;
        layer.scaleX = x;
        layer.scaleY = y;
        layer.scaleCentreX = static_cast<int16_t>(centreX);
        layer.scaleCentreY = static_cast<int16_t>(centreY);
        break;
    }
    case Op::WIPE:
        in.i16();
        loader.queue(FileKind::Images, in.i16());  // the mask
        break;
    case Op::FW:
        loader.queue(FileKind::Images, in.i16());
        break;
    case Op::BGM: {
        int32_t music = in.i32();
        if (music < 0) music = walker.read(-music);
        if (music != 0) loader.queue(FileKind::Music, music);
        break;
    }
    case Op::SE:
        in.s8();
        queueSound(engine_, in.i32());
        break;
    case Op::VIB_FILE:
        queueSound(engine_, in.i32());
        break;
    case Op::MOVIE: {
        const std::string name = utf16ToUtf8(walker.expandedText());
        // All four exes read other operands here than the command itself does (exe slip): the bytes for the sounds and the kind
        // as the picture, the film's value and the lower half of the first sound's number as the two sounds. So what is asked for
        // is seldom what the film needs.
        const int picture = in.u16();
        engine_.screen().queuePicture(picture);
        in.i16();
        in.i16();
        in.i16();
        const int first = in.i16(), second = in.i16();
        queueSound(engine_, first);
        queueSound(engine_, second);
        if (FilmTask* const film = commands_.filmTask(name)) {  // 0x140079100
            FileList files;
            film->listFilmFiles(files, name);
            files.complete(loader);
            for (const FileList::Entry& entry : files.entries()) loader.queue(entry.kind, entry.id);  // 0x1400e80d0
        }
        break;
    }
    case Op::TASK: {
        const int32_t number = in.i16();
        Task* const task = number > 0 ? engine_.tasks->byScriptNumber(number) : nullptr;
        if (task && !task->commandsInOrder) task->scriptCommand(walker);  // slot 78: the plain one queues its files
        break;
    }
    case Op::CLOSE_PRELOAD_FILE: {
        // The files are to be let go of, but the walk asks for them.
        const int32_t kind = in.i16(), count = in.i16();
        if (kind == 0) {
            for (int32_t i = 0; i < count; ++i) loader.queue(FileKind::Images, in.u16());
        } else if (kind == 1) {
            for (int32_t i = 0; i < count; ++i) {
                const int sound = in.i32();
                for (const FileKind files : {FileKind::Music, FileKind::Effects, FileKind::Voices}) {
                    if (!engine_.files->has(files, sound)) continue;
                    loader.queue(files, sound);
                    break;
                }
            }
        }
        break;
    }
    default:
        return walker.runOwn();
    }
    return true;
}

// 0x14019eb00 / 0x1401fefc0 / 0x14019a480 / 0x1401a00b0: the next two voices from `from` on, up to a choice, a task that the looks
// for pictures don't pass, or the tenth message without a voice in a row. (The exe puts them into a queue of their own, 0x1401ad580;
// the Loader has one for all that is wanted later.)
void Script::askForVoices(const Context& from) {
    if (rules().early) return earlyAskForVoices(from);
    Context walker = Context::light(from);
    walker.notAtEnd = true;
    int voices = 0, silent = 0;
    while (walker.started && walker.notAtEnd) {
        const int command = walker.fetch();
        if (walker.runOwn()) continue;
        if (is(command, Op::SELECT)) return;
        if (is(command, Op::TASK)) {
            const Task* const task = askedTask(walker);
            if (!task || !task->overPictures) return;
        }
        // (Behind a TASK it takes the command's second operand for the task's number, exe slip.)
        if (passChoice(walker)) continue;
        if (!is(command, Op::MESSAGE) && !is(command, Op::LOG_BEGIN)) continue;
        const int32_t voice = walker.operands().i16();
        if (voice != 0) {
            queueSound(engine_, voice);
            if (++voices == 2) return;
            silent = 0;
        } else if (is(command, Op::MESSAGE) && ++silent == 10) {
            return;
        }
    }
}

// 0x1401dde30 / 0x140242ea0 / 0x1401db4a0 / 0x1401e3230: a film comes before the next text, choice or task.
bool Script::movieComesNext() {
    look = mainContext;  // 0x140180a50
    for (;;) {
        const int command = look.fetch();
        if (command < 0 || is(command, Op::END) || is(command, Op::MESSAGE)) return false;
        if (look.runOwn()) continue;
        if (is(command, Op::SELECT) || is(command, Op::LOG_BEGIN) || is(command, Op::TASK)) return false;
        if (is(command, Op::MOVIE)) return true;
    }
}

// In 0x1401cae30 / 0x14022d630 / 0x1401c8020 / 0x1401cfe30: the state a save begins with, behind the game's version where the saves
// have one.
void Script::lookAtSave(ByteSpan content) {
    SaveReader in(content);
    if (slotFormatFor(engine_.game).version) look.saveVersion = in.string();
    SavedState::read(engine_, look, in, SavedState::Read::Full, true);  // 0x140186480(.., 1, 1)
    fromSave = true;         // 0x1414db449
    rebuildsFromSave = true;
    engine_.screen().evScroll().reset();  // 0x140218a90 of 0x1414cbde0, at the start of 0x1401fbbe0: the large picture is let go
    askForPictures(look);
}

// Reading ahead begins anew from the script's place, with the answer the cursor stands on. Kanon.exe twice in SelectWin's slot 12.
void Script::readAheadAnew() {
    readAheadRestarted = true;  // 0x140bd23aa
    engine_.loader->cancel();
    readAhead = mainContext;
    readAhead.notAtEnd = readAhead.started = true;
    readAhead.voicesToPass = mayShorten() ? 0 : 3;
    readAhead.choice.passed = 0;
    readAhead.choice.lastPassed = {-1, -1, -1};
    readAheadIsNew = true;      // 0x1414e000d
    rewindRequest = 0;          // 0x1414dffd0
    // (0x140593b54 = 0: nothing else in the exe writes or reads it.)
}

}  // namespace nyan::luca
