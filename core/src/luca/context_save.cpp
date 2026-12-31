// The small form of a script context: what a save, a step of "undo" and a step of the history keep.
//
// Writer Kanon.exe 0x140181a90, CARTAGRA.exe 0x1401e21f0, LUNARiA.exe 0x14017db40, AIR.exe 0x140183290; reader 0x140186480,
// 0x1401e6aa0, 0x140182610, 0x140187c50. The order of the values is the same in all four; what differs is in SlotFormat and in
// the records' RecordForm. LOOPERS.exe and SummerPocketsRB.exe: not checked in LOOPERS.exe, not checked in SummerPocketsRB.exe
// (SlotFormat says what their files show).
//
// Offsets in the comments are Kanon.exe's context (context.hpp has the others).

#include <algorithm>

#include "context_save_early.hpp"
#include "nyan/common/error.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {

constexpr int kSavedEffects = 16;  // of the 24 records only these are in a state
constexpr int kSavedCalls = 8;
constexpr int kLineLanguages = 3;  // a line has no count of its own: the game's (Kanon.exe 0x140b9dee8)

// Where a volume ends up: the goal of a change that runs, else what it is. Kanon.exe 0x14003d920 (and the same lines inside
// the writer for the effects). The exe asks for "moving, and with a length"; VolumeFade has a length only while it moves.
float endOf(const VolumeFade& volume) { return volume.length != 0.0f ? volume.to : volume.value; }

// A number of a task that is not set is written as -2.
int numberOrUnset(bool set, int value) { return !set || value == Task::kNumberUnset ? -2 : value; }

int32_t wordAt(const Bytes& data, size_t at) { return static_cast<int16_t>(data[at] | data[at + 1] << 8); }

std::u16string textAt(const Bytes& data, size_t at, int32_t count) {
    std::u16string out;
    if (count > 0) {
        for (int32_t i = 0; i < count && at + 2 * static_cast<size_t>(i) + 2 <= data.size(); ++i) {
            out.push_back(static_cast<char16_t>(data[at + 2 * static_cast<size_t>(i)] | data[at + 2 * static_cast<size_t>(i) + 1] << 8));
        }
    } else if (count < 0) {
        const size_t size = std::min(static_cast<size_t>(-count), data.size() - std::min(at, data.size()));
        out = utf8ToUtf16(std::string_view(reinterpret_cast<const char*>(data.data()) + at, size));
    }
    return out;
}

// The texts of all languages from the place of the first one in the script: a state has only that place. Before each text
// stands its length: above 0 in UTF-16 units, below 0 in UTF-8 bytes; a 0 ends the text. Kanon.exe 0x140186480 at
// 0x1401883f0 on. False: the place lies outside of the script.
bool textsAt(const ScriptFile* script, uint32_t offset, int languages, ShownText& out) {
    out = {};
    if (!script || offset == 0) return false;
    const Bytes& data = script->data();
    if (data.size() <= offset || offset + 2 > data.size()) return false;
    size_t at = offset;
    // The place is the text itself or, for an empty one, its length.
    const int32_t first = wordAt(data, at) != 0 && at >= 2 ? wordAt(data, at - 2) : 0;
    out.offset = static_cast<int32_t>(offset);
    out.text[0] = textAt(data, at, first);
    at += first == 0 ? 2 : (first > 0 ? static_cast<size_t>(first) * 2 + 2 : static_cast<size_t>(-first) + 1);
    for (int language = 1; language < languages && language < int(kMostLanguages); ++language) {
        if (at + 2 > data.size()) break;
        const int32_t count = wordAt(data, at);
        at += 2;
        if (count == 0) continue;
        out.text[static_cast<size_t>(language)] = textAt(data, at, count);
        at += count > 0 ? static_cast<size_t>(count) * 2 + 2 : static_cast<size_t>(-count) + 1;
    }
    return true;
}

// The same for a line of the voice collection, whose reader walks the languages in its own way (Kanon.exe 0x140189650 at
// 0x1401898c0 to 0x140189a90, the same in CARTAGRA.exe 0x1401e9dd0, LUNARiA.exe 0x140185850, AIR.exe 0x14018adf0): the first
// language as everywhere; from the second on it takes a text of n UTF-16 units to be n bytes long and steps on from the
// text's length instead of its end, so the second text has half its letters and the third is whatever lies there. The exe
// does not look at the script's end; here a text that would reach past it is empty.
void lineTextsAt(const ScriptFile& script, uint32_t offset, int languages, ShownText& out) {
    const Bytes& data = script.data();
    const auto piece = [&](size_t at, int32_t bytes, bool wide) {
        std::u16string text;
        if (at + static_cast<size_t>(bytes) > data.size()) return text;
        if (!wide) return utf8ToUtf16(std::string_view(reinterpret_cast<const char*>(data.data()) + at, static_cast<size_t>(bytes)));
        for (int32_t i = 0; i + 1 < bytes; i += 2) text.push_back(static_cast<char16_t>(data[at + static_cast<size_t>(i)] | data[at + static_cast<size_t>(i) + 1] << 8));
        return text;
    };
    out = {};
    out.offset = static_cast<int32_t>(offset);
    int32_t length = offset >= 2 ? wordAt(data, offset - 2) : 0;  // the exe reads in front of the script for a place below 2
    int32_t bytes = length < 0 ? -length : length * 2;
    out.text[0] = piece(offset, bytes, length >= 0);
    size_t at = offset;
    for (int language = 1; language < languages && language < int(kMostLanguages); ++language) {
        at += static_cast<size_t>((length < 0 ? 1 : 2) + bytes);
        if (at + 2 > data.size()) break;
        length = wordAt(data, at);
        bytes = length < 0 ? -length : length;
        out.text[static_cast<size_t>(language)] = piece(at + 2, bytes, length >= 0);
    }
}

// The script is the one the state was made with: the command's source line is taken from it.
void lineFromScript(Context& into) {
    const ScriptFile* file = into.script().get();
    if (file && into.scriptNumber() > 0 && into.machine().scripts().buildTimes().of(into.scriptNumber()) == into.buildTime &&
        file->fileValue() == into.fileValue) {
        const Bytes& data = file->data();
        const size_t at = static_cast<size_t>(into.position);
        if (at + 6 <= data.size() && (data[at + 3] & 1) != 0) into.line = wordAt(data, at + 4);  // +0x2c
    }
}

}  // namespace

// ------------------------------------------------------------------------------------------------- the parts' values

int32_t& TaskValue::in(Context& context) const { return context.taskValue(place_); }

void TaskValue::writeState(SaveWriter& out, Context& context) { out.u32(static_cast<uint32_t>(in(context))); }

void TaskValue::readState(SaveReader& in, Context& context) { this->in(context) = in.i32(0); }

// ------------------------------------------------------------------------------------------------------- the place

void ScriptVm::putAt(int number, int32_t at, int32_t text) {
    if (number != number_ || !script_) {
        // The exe takes the name and the data of whatever number stands there (0x1400cf050, 0x1400cd060); a number without
        // a script has neither.
        script_ = number >= 0 ? machine_->scripts().script(number) : nullptr;
    }
    number_ = number;
    notAtEnd = started = true;  // +0x121, +0x122
    position = next = at;       // +0x20, +0x24
    textNumber = lastTextNumber = text;  // +0x40, +0x44
    olderText = -1;             // +0x24f8
}

// The script alone, for a line of the voice collection: the place and the text numbers stay (Kanon.exe 0x140189650 up to
// 0x1401897a0; the same condition as in putAt).
void ScriptVm::takeScript(int number) {
    if (number != number_ || !script_) script_ = number >= 0 ? machine_->scripts().script(number) : nullptr;
    number_ = number;
}

// --------------------------------------------------------------------------------------------------------- writing

StateWorld stateWorldOf(Engine& engine) {
    StateWorld world;
    world.format = slotFormatFor(engine.game);
    world.version = engine.saveDataMan().version();
    world.replaying = engine.script().jumping();
    world.tasks = engine.tasks;
    world.beforeRecords = [&engine](Context& context) { engine.script().commands().startupEnds(context); };
    // Kanon.exe 0x140186480 at 0x1401880a0. A game without sets has only states of set 0.
    world.volumeSetChanges = [&engine](Context&, int32_t from, int32_t to) {
        if (!engine.script().gameVolumeSets.empty()) engine.script().commands().changeVolumeSet(from, to);
    };
    world.windowGone = [&engine](Context&) { engine.messageWin().closeAfterLoad(); };
    return world;
}

SavedState SavedState::of(Engine& engine, Context& context, Tasks tasks) {
    SaveWriter out;
    write(engine, context, out, tasks);
    return {out.take()};
}

void SavedState::write(Engine& engine, Context& context, SaveWriter& out, Tasks tasks) {
    write(stateWorldOf(engine), context, out, tasks);
}

void SavedState::writeTasks(Engine& engine, Context& context, SaveWriter& out) { writeTasks(stateWorldOf(engine), context, out); }

void SavedState::write(const StateWorld& world, Context& context, SaveWriter& out, Tasks tasks) {
    if (world.format.earlyForm) return writeEarlyState(world, context, out, tasks);
    const SlotFormat& format = world.format;
    const bool measure = tasks == Tasks::Measure;
    const VariableCounts& counts = context.variables.counts();
    const size_t start = out.size();

    out.u16(0);  // the length, known at the end
    if (format.version) out.string(world.version);
    out.u8(static_cast<uint32_t>(format.languages));
    {
        Bytes variables;
        context.variables.writeState(variables);  // 0x140105eb0
        out.bytes(variables);
    }

    // Which constant string each string variable holds. The first entry of the exe's table is not used.
    if (counts.stringVariables > 0) {
        out.u16(static_cast<uint32_t>(counts.stringVariables + 1));
        for (int32_t i = 1; i <= counts.stringVariables; ++i) {
            const StringVariables::Choice choice = i < StringVariables::kChoices ? context.strings.choice(i) : StringVariables::Choice{};
            if (format.stringNumbers == 3) {
                for (size_t l = 0; l < static_cast<size_t>(format.languages); ++l) out.u16(static_cast<uint32_t>(choice.numbers[l]));
            } else {
                out.u16(static_cast<uint32_t>(choice.script));
                out.u16(static_cast<uint32_t>(choice.numbers[0]));
            }
        }
    }
    // The strings the script has put together, every language of each.
    if (measure) {
        out.u16(static_cast<uint32_t>(counts.ownStringUnits * 2));
        if (counts.ownStringUnits != 0) out.bytes(Bytes(static_cast<size_t>(counts.ownStringUnits) * 2, 0));
    } else if (counts.ownStringUnits == 0) {
        out.u16(0);
    } else {
        out.u16(static_cast<uint32_t>(counts.ownStrings));
        for (int32_t i = 0; i < counts.ownStrings; ++i) {
            for (int language = 0; language < format.languages; ++language) out.string16(context.strings.get(101 + i, language));  // 0x14019f2a0
        }
    }

    out.u16(static_cast<uint32_t>(context.scriptNumber()));           // +0
    out.u24(static_cast<uint32_t>(context.position));                 // +0x20
    out.u16(static_cast<uint32_t>(context.lastTextNumber));           // +0x44
    out.u16(static_cast<uint32_t>(context.historySinceUndo));         // +0x24e8
    out.u8(static_cast<uint32_t>(context.undoPending));               // +0x2506
    out.u8(kSavedCalls);
    for (int i = 0; i < kSavedCalls; ++i) {                           // +0x60, 0x18 each
        const ScriptVm::Call& call = context.calls[static_cast<size_t>(i)];
        out.u16(static_cast<uint32_t>(call.script));
        out.u16(static_cast<uint32_t>(call.id));
        out.u24(static_cast<uint32_t>(call.position));
        out.u32(static_cast<uint32_t>(call.buildTime));
        out.u64(call.fileValue);
    }
    out.u16(static_cast<uint32_t>(context.variables.callDepth));      // the variables' +0x3d20

    if (!measure) {
        context.records.write(out);
    } else {
        // The exe fills up to 8 layers and 14 pictures (LUNARiA.exe 30). Only the length of a measured state is ever used;
        // the filling here has the exe's lengths and zeros for its bytes.
        const auto fill = static_cast<size_t>(format.measuredPictures);
        SaveWriter records;
        context.records.write(records);
        const Bytes& bytes = records.data();
        const RecordForm& form = context.records.form();
        const size_t layers = bytes[0], layerEntry = 1 + static_cast<size_t>(form.layerSize);
        const size_t picturesAt = 2 + layers * layerEntry;
        const size_t pictures = bytes[picturesAt], pictureEntry = 2 + static_cast<size_t>(form.pictureSize);
        out.u8(static_cast<uint32_t>(std::max<size_t>(layers, 8)));
        out.u8(static_cast<uint32_t>(form.layerSize));
        out.bytes(ByteSpan(bytes).subspan(2, layers * layerEntry));
        for (size_t i = layers; i < 8; ++i) out.bytes(Bytes(layerEntry, 0));
        out.u8(static_cast<uint32_t>(std::max(pictures, fill)));
        out.u8(static_cast<uint32_t>(form.pictureSize));
        out.bytes(ByteSpan(bytes).subspan(picturesAt + 2, pictures * pictureEntry));
        for (size_t i = pictures; i < fill; ++i) out.bytes(Bytes(pictureEntry, 0));
    }

    // ---- sounds
    const SoundRecord& music = context.sounds.music;
    out.u16(static_cast<uint32_t>(music.id == 0 ? 0 : music.id - 100000));  // +0xb60
    out.u8(static_cast<uint32_t>(music.mode));                              // +0xb64
    out.half(endOf(music.volume));                                          // +0xb68
    int effects = 0;
    for (int i = 0; i < kSavedEffects; ++i) {
        if (context.sounds.effects[static_cast<size_t>(i)].id != 0) effects = i + 1;
    }
    out.u8(static_cast<uint32_t>(effects));
    for (int i = 0; i < effects; ++i) {                                     // +0xc10, 0xb0 each
        const SoundRecord& effect = context.sounds.effects[static_cast<size_t>(i)];
        if (effect.id == 0) {
            out.bytes(Bytes(9, 0));
            continue;
        }
        out.u24(static_cast<uint32_t>(effect.id));
        out.u8(static_cast<uint32_t>(effect.mode));
        out.half(endOf(effect.volume));
        out.u8(static_cast<uint32_t>(effect.pan));
        out.half(effect.gain);
    }
    if (measure) {
        for (int i = effects; i < kSavedEffects; ++i) out.bytes(Bytes(8, 0));  // the exe's filling is one byte short
    }
    out.u8(static_cast<uint32_t>(context.volumeSet));                       // +0xb58

    // ---- the message or choice on show
    out.bit(context.marks.undo);    // +0xb44
    out.bit(context.marks.wait);
    out.bit(context.marks.cont);
    out.bit(context.marks.finish);
    out.bit(context.marks.log);     // +0xb48
    out.u8(static_cast<uint32_t>(context.shown.what));                      // +0x1ca4
    int texts = 0;
    while (texts < ShownBlock::kTexts && context.shown.texts[static_cast<size_t>(texts)].given()) ++texts;
    out.u8(static_cast<uint32_t>(texts));
    for (int i = 0; i < texts; ++i) {
        out.u24(static_cast<uint32_t>(context.shown.texts[static_cast<size_t>(i)].placeIn(context.script())));   // +0x1cb8, less the script's start
        out.u16(static_cast<uint32_t>(context.shown.numbers[static_cast<size_t>(i)]));        // +0x2438
    }
    if (measure) {
        for (int i = texts; i < ShownBlock::kTexts; ++i) out.bytes(Bytes(5, 0));
    }
    out.u8(static_cast<uint32_t>(context.shown.index));                     // +0x1ca8
    out.u8(static_cast<uint32_t>(context.shown.windowFrom));                // +0x1cac
    out.u16(static_cast<uint32_t>(context.voice));                          // +0x2478
    out.u8(static_cast<uint32_t>(context.choice.id));                       // +0x2500
    out.u16(static_cast<uint32_t>(context.choice.item));                    // +0x2480
    // The script's build time as the game's list has it now (0x140b9f660), not the context's own copy.
    out.u32(static_cast<uint32_t>(context.machine().scripts().buildTimes().of(context.scriptNumber())));
    out.u64(context.fileValue);                                             // +0x24f0
    out.u16(static_cast<uint32_t>(context.choice.number));                  // +0x2570
    out.u8(static_cast<uint32_t>(context.choice.repeat));                   // +0x256c
    const int groups = std::min<int>(world.choiceGroups, static_cast<int>(context.choice.groupCounts.size()));
    out.u8(static_cast<uint32_t>(world.choiceGroups));
    for (int i = 0; i < groups; ++i) out.u8(context.choice.groupCounts[static_cast<size_t>(i)]);  // +0x2507
    for (int i = groups; i < world.choiceGroups; ++i) out.u8(0);
    out.u8(context.jumpPointKind);                                          // +0x2505
    out.u16(static_cast<uint32_t>(context.taskNumber));                     // +0x2484
    out.u16(static_cast<uint32_t>(context.otherTaskNumber));                // +0x2488
    for (const uint32_t tone : {context.sepia.color, context.sepia.offset, context.sepia.gamma}) {  // +0x2578, 7c, 80
        out.u8(tone);
        out.u8(tone >> 8);
        out.u8(tone >> 16);
    }

    if (tasks != Tasks::Without) writeTasks(world, context, out, measure);

    // The length. A byte of bits that is still open counts.
    const size_t length = format.lengthFromBufferStart ? out.size() : out.size() - start;
    out.patch16(start, static_cast<uint16_t>(length));
}

// ------------------------------------------------------------------------------------------- one line of the log

// Kanon.exe 0x140185b50, CARTAGRA.exe 0x1401e61f0, LUNARiA.exe 0x140181d00, AIR.exe 0x1401873b0. Its only caller measures
// with it (Kanon.exe 0x1401f7c00: SHRINK_VC_SIZE in the log); no exe of the six writes a line into a file.
void SavedState::writeLine(Engine& engine, Context& context, SaveWriter& out, bool measure) {
    writeLine(slotFormatFor(engine.game), context, out, measure);
}

void SavedState::writeLine(const SlotFormat& format, Context& context, SaveWriter& out, bool measure) {
    out.u16(static_cast<uint32_t>(context.scriptNumber()));  // +0
    // The text's number: of the command, or, between two commands that have one, of the text on show; of the first one
    // while the block has a log of its own (variable 30009 is 0).
    int32_t number = context.textNumber;  // +0x40
    if (number < 0) {
        number = context.variables.read(kVarNoHistory) == 0 ? context.shown.numbers[0]
                                                            : context.shown.numbers[static_cast<size_t>(context.shown.index)];
    }
    out.u16(static_cast<uint32_t>(number));
    out.u8(static_cast<uint32_t>(context.shown.what));  // +0x1ca4
    // Up to the last text that has letters: unlike the whole state, which stops at the first text that is not there.
    int texts = 0;
    for (int i = 0; i < ShownBlock::kTexts; ++i) {
        if (!context.shown.texts[static_cast<size_t>(i)].text[0].empty()) texts = i + 1;
    }
    out.u8(static_cast<uint32_t>(texts));
    const ScriptFile* script = context.script().get();
    const int64_t size = script ? static_cast<int64_t>(script->data().size()) : 0;
    for (int i = 0; i < texts; ++i) {
        // A text that does not lie in the script (an emptied one among the others) has the place 0.
        const int32_t offset = context.shown.texts[static_cast<size_t>(i)].placeIn(context.script());
        out.u24(offset >= 0 && offset < size ? static_cast<uint32_t>(offset) : 0);
        out.u16(static_cast<uint32_t>(context.shown.numbers[static_cast<size_t>(i)]));  // +0x2438
    }
    if (measure) {
        for (int i = texts; i < ShownBlock::kTexts; ++i) out.bytes(Bytes(5, 0));
    }
    out.u8(static_cast<uint32_t>(context.shown.index));       // +0x1ca8
    out.u8(static_cast<uint32_t>(context.shown.windowFrom));  // +0x1cac
    out.u16(static_cast<uint32_t>(context.voice));            // +0x2478
    out.u16(static_cast<uint32_t>(context.choice.item));      // +0x2480
    out.u32(static_cast<uint32_t>(context.machine().scripts().buildTimes().of(context.scriptNumber())));  // 0x140b9f660
    // Kanon.exe, LUNARiA.exe and AIR.exe have no file value here, although the reader below asks for one: see there.
    if (format.lineFileValue) out.u64(context.fileValue);  // CARTAGRA.exe +0x2458
    out.u8(static_cast<uint32_t>(context.variables.read(kVarNoHistory)));
}

// Kanon.exe 0x140189650, CARTAGRA.exe 0x1401e9dd0, LUNARiA.exe 0x140185850, AIR.exe 0x14018adf0.
void SavedState::readLine(Engine&, Context& into, SaveReader& in) { readLine(into, in); }

void SavedState::readLine(Context& into, SaveReader& in) {
    into.takeScript(in.u16());
    into.lastTextNumber = into.textNumber = in.u16();  // +0x44, +0x40
    const ScriptFile* script = into.script().get();
    const uint32_t size = script ? static_cast<uint32_t>(script->data().size()) : 0;
    into.shown.what = in.i8();  // +0x1ca4
    const int texts = in.i8();
    // CARTAGRA.exe +0x1c04. LUNARiA.exe's and AIR.exe's readers of a line leave theirs (+0x1ccc) as it was, Kanon.exe has
    // none; nothing in those three reads it between a line and the next whole state.
    into.shown.textsRead = texts;
    for (int i = 0; i < texts; ++i) {
        if (i >= ShownBlock::kTexts) {
            in.u24();  // the exe's slip: it leaves the number of such a text where it is
            continue;
        }
        if (in.remaining() >= 4) {
            const uint32_t offset = in.u24();
            // A place outside of the script leaves the text that was there.
            if (offset != 0 && offset < size) {
                ShownText& text = into.shown.texts[static_cast<size_t>(i)];
                lineTextsAt(*script, offset, kLineLanguages, text);
                text.script = into.script();
            }
        }
        into.shown.numbers[static_cast<size_t>(i)] = in.u16();  // +0x2438
    }
    for (int i = std::max(texts, 0); i < ShownBlock::kTexts; ++i) into.shown.texts[static_cast<size_t>(i)] = {};
    // The line's own byte for the text on show is passed over: it is the number of texts, 15 at most.
    in.u8();
    into.shown.index = std::min<int32_t>(texts, ShownBlock::kTexts - 1);  // +0x1ca8
    into.shown.windowFrom = in.i8();                                        // +0x1cac
    if (into.shown.index < into.shown.windowFrom) into.shown.windowFrom = 0;
    into.voice = in.u16();                                                  // +0x2478
    into.choice.item = in.i16();                                            // +0x2480
    into.buildTime = static_cast<int32_t>(in.u32());                        // +0x24ec
    // The writer has no file value but in CARTAGRA.exe. The exe's reader takes eight bytes if they are there, so a line that something else
    // follows in the same data reads that as its file value; a line at the end of its data gets 0.
    into.fileValue = in.u64();                                              // +0x24f0
    into.variables.write(kVarNoHistory, in.i8());
    into.choice.id = -1;                                                    // +0x2500
}

void SavedState::writeTasks(const StateWorld& world, Context& context, SaveWriter& out, bool measure) {
    if (world.format.earlyForm) return writeEarlyTasks(world, out);
    static const std::vector<Task*> none;
    const std::vector<Task*>& list = world.tasks ? world.tasks->gameTasks() : none;      // 0x1410b5970, count 0x1410b5980
    const std::vector<Task*>& byNumber = world.tasks ? world.tasks->scriptTasks() : none;  // 0x1410b5a30

    out.u16(static_cast<uint32_t>(list.size()));
    if (measure) {
        out.bit(false);
        for (size_t i = 0; i < list.size() * static_cast<size_t>(world.format.taskBits); ++i) out.bit(false);
    } else {
        out.bit(context.windowOnShow);  // +0x124
        for (const Task* task : list) {
            // Open as far as the scenario goes: it runs, with its parents, and the script is not being run through; or the
            // state it was read from said so.
            const FiberTask* parent = task->parent();
            const bool runs = !world.replaying && task->state() == FiberTask::State::Started &&
                              (!parent || task->ignoresParent || parent->startedWithParents());  // 0x1400c5c20
            out.bit(runs || task->startedInScript);  // +0xdc3
            out.bit(task->takesInput);               // +0xc4c
            out.bit(task->savedMark);                // +0xc4d
            out.bit(task->shownBeforeLoad);          // +0xc54
            if (world.format.taskBits > 4) out.bit(task->waitedStart);  // CARTAGRA.exe +0xbc5
        }
    }

    for (Task* task : byNumber) {
        if (!task) continue;
        if (task->hasNumbers) {  // +0xdc2
            if (world.replaying) {  // those of the state that is being put back: +0xe08, 0c, 10 with +0xe14
                out.u8(static_cast<uint32_t>(numberOrUnset(task->savedNumbersSet, task->savedNumbers[0])));
                out.u8(static_cast<uint32_t>(numberOrUnset(task->savedNumbersSet, task->savedNumbers[1])));
                out.u16(static_cast<uint32_t>(numberOrUnset(task->savedNumbersSet, task->savedThirdNumber)));
            } else {  // +0xdf8, fc, +0xe00 with +0xe04
                out.u8(static_cast<uint32_t>(numberOrUnset(task->numbersSet, task->numbers[0])));
                // The second one is the exe's slip: its byte as it is, unless it is unset and the mark is off, too.
                out.u8(!task->numbersSet && task->numbers[1] == Task::kNumberUnset ? 0xfeu : static_cast<uint32_t>(task->numbers[1]));
                out.u16(static_cast<uint32_t>(numberOrUnset(task->numbersSet, task->thirdNumber)));
            }
        }
        SaveWriter own;
        for (ObjectLink* part = task->savedParts.first; part; part = part->next()) {  // +0xc30, slot 7
            if (auto* saved = dynamic_cast<SavedPart*>(part)) saved->writeState(own, context);
        }
        Bytes bytes = own.take();
        task->writeState(bytes);  // slot 49
        out.u16(static_cast<uint32_t>(bytes.size()));
        out.bytes(bytes);
    }
}

// --------------------------------------------------------------------------------------------------------- reading

void SavedState::read(Engine& engine, Context& into, SaveReader& in, Read mode, bool tellParts) {
    read(stateWorldOf(engine), into, in, mode, tellParts);
}

void SavedState::readInto(Engine& engine, Context& context, Read mode, bool tellParts) const {
    SaveReader in(bytes);
    read(engine, context, in, mode, tellParts);
}

void SavedState::read(const StateWorld& world, Context& into, SaveReader& outer, Read mode, bool tellParts) {
    if (world.format.earlyForm) {
        readEarlyState(world, into, outer, mode);
        lineFromScript(into);
        return;
    }
    const SlotFormat& format = world.format;
    const VariableCounts& counts = into.variables.counts();
    const bool skip = mode == Read::Skip;

    into.placeUnsure = false;  // +0x2574
    // The state's own bytes: its length less the two of the length. One that doesn't fit is empty, and `outer` stays behind
    // the length.
    const size_t size = static_cast<size_t>(static_cast<int16_t>(outer.u16()) - 2);
    const size_t begin = outer.pos();
    SaveReader in = outer.sub(size <= outer.remaining() ? size : 0);

    if (format.version) into.stateVersion = in.string().substr(0, 15);
    const int languages = in.i8();
    into.variables.clear();                                 // 0x1401054a0
    in.skip(into.variables.readState(in.rest()));           // 0x140106100

    // The string variables' numbers: as many entries as the game has. More are not passed over (the writer's count is one
    // more than it writes, and that one is dropped here in the same way).
    const int entries = std::min<int>(in.i16(), counts.stringVariables);
    for (int i = 0; i < entries; ++i) {
        StringVariables::Choice none;
        StringVariables::Choice& choice = i + 1 < StringVariables::kChoices ? into.strings.choice(i + 1) : none;
        if (format.stringNumbers == 3) {
            // One number per language of the state; languages it doesn't have get the first one's.
            for (int language = 0; language < languages; ++language) {
                const int32_t number = in.i16();
                if (language < int(kMostLanguages)) choice.numbers[static_cast<size_t>(language)] = number;
            }
            for (int language = std::max(languages, 0); language < format.languages; ++language) choice.numbers[static_cast<size_t>(language)] = choice.numbers[0];
        } else {
            choice.script = in.i16();
            choice.numbers[0] = in.i16();
        }
    }
    const int strings = in.i16();
    for (int i = 0; i < strings; ++i) {
        std::u16string first;
        for (int language = 0; language < languages; ++language) {
            const std::u16string text = in.string16();
            if (language == 0) first = text;
            if (language < int(kMostLanguages)) into.strings.set(101 + i, language, text);  // 0x14019f7c0
        }
        for (int language = std::max(languages, 0); language < format.languages; ++language) into.strings.set(101 + i, language, first);
    }

    const int script = in.u16();
    const int32_t position = static_cast<int32_t>(in.u24());
    into.putAt(script, position, in.u16());
    into.logTextNumber = -1;                    // +0x24fc
    into.historySinceUndo = in.i16();           // +0x24e8
    into.undoPending = in.u8();                 // +0x2506

    const int calls = in.u8();
    for (int i = 0; i < calls; ++i) {
        ScriptVm::Call call;
        call.script = in.u16();
        call.id = in.i16();
        call.position = static_cast<int32_t>(in.u24());
        call.buildTime = static_cast<int32_t>(in.u32());
        call.fileValue = in.u64();
        if (i < kSavedCalls && !skip) into.calls[static_cast<size_t>(i)] = call;
    }
    if (calls != 0) into.variables.callDepth = in.i16();

    if (skip) {
        ScreenRecords::skip(in);
    } else {
        if (mode == Read::Full && world.beforeRecords) world.beforeRecords(into);  // 0x1402f60b0
        into.records.read(in);
    }

    // ---- sounds. A state that is only looked at leaves them as they are.
    if (skip) {
        in.skip(2);
        in.skip(1);
        in.skip(2);
    } else {
        SoundRecord& music = into.sounds.music;
        const int id = in.i16();
        music.id = id == 0 ? 0 : id + 100000;
        music.mode = in.i8();
        const float volume = in.half();
        // A change that runs towards this volume goes on; anything else stands at it from now on.
        if (!(music.volume.length != 0.0f && music.volume.to == volume)) music.volume.set(volume);
    }
    if (!skip) {
        for (int i = 0; i < kSavedEffects; ++i) {
            const int ease = into.sounds.effects[static_cast<size_t>(i)].volume.ease;
            into.sounds.effects[static_cast<size_t>(i)] = {};
            into.sounds.effects[static_cast<size_t>(i)].volume.ease = ease;
        }
    }
    const int effects = in.u8();
    for (int i = 0; i < effects; ++i) {
        if (i >= kSavedEffects || skip) {
            in.u24();  // each value for itself, for a state that ends in between
            in.skip(1);
            in.skip(2);
            in.skip(1);
            in.skip(2);
            continue;
        }
        SoundRecord& effect = into.sounds.effects[static_cast<size_t>(i)];
        effect.id = static_cast<int>(in.u24());
        effect.mode = in.i8();
        effect.volume.set(in.half());
        effect.pan = in.i8();
        effect.gain = in.half();
    }
    const int volumeSet = in.i8();
    // Any other context keeps the one it has: so a state of the history that is read and written again has another number.
    if (into.isMain() && into.volumeSet != volumeSet) {
        if (world.volumeSetChanges) world.volumeSetChanges(into, into.volumeSet, volumeSet);
        into.volumeSet = volumeSet;
    }

    // ---- the message or choice on show
    into.marks.undo = in.bit();    // 0x1401b0c90
    into.marks.wait = in.bit();
    into.marks.cont = in.bit();
    into.marks.finish = in.bit();
    into.marks.log = in.bit();
    into.shown.what = in.i8();
    into.emptyTexts();
    const int texts = in.i8();
    into.shown.textsRead = texts;  // CARTAGRA.exe +0x1c04, LUNARiA.exe and AIR.exe +0x1ccc; Kanon.exe has no such field
    for (int i = 0; i < texts; ++i) {
        if (i >= ShownBlock::kTexts) {
            in.u24();
            in.skip(2);
            continue;
        }
        ShownText& text = into.shown.texts[static_cast<size_t>(i)];
        const bool there = in.remaining() >= 4;
        const uint32_t offset = in.u24();
        if (!there || !textsAt(into.script().get(), offset, languages, text)) {
            into.placeUnsure = true;
            text = {};
        }
        text.script = into.script();
        into.shown.numbers[static_cast<size_t>(i)] = in.u16();
        // A state that is only looked at has the marks of its last text from the script itself.
        if (i == texts - 1 && skip && (into.shown.what == ShownBlock::kMessage || into.shown.what == ShownBlock::kLogLine) && text.given()) {
            into.marks = into.marksBehind(text);  // 0x1401b03b0
        }
    }
    into.shown.index = std::min<int32_t>(in.i8(), ShownBlock::kTexts - 1);  // +0x1ca8
    into.shown.windowFrom = in.i8();                                         // +0x1cac
    if (into.shown.index < into.shown.windowFrom) into.shown.windowFrom = 0;
    into.voice = in.u16();                                                   // +0x2478
    {
        const int id = in.u8();
        into.choice.id = id == 0xff ? -1 : id;                               // +0x2500
    }
    into.choice.item = in.i16();                                             // +0x2480
    into.buildTime = static_cast<int32_t>(in.u32());                         // +0x24ec
    into.fileValue = in.u64();                                               // +0x24f0
    if (skip) {
        in.skip(2);
        in.skip(1);
        for (int i = in.u8(); i > 0; --i) in.skip(1);
    } else {
        into.choice.number = in.i16();                                       // +0x2570
        into.choice.repeat = in.u8();                                        // +0x256c
        const int groups = in.u8();
        for (int i = 0; i < groups; ++i) {
            const uint8_t count = in.u8();
            if (i < world.choiceGroups && i < static_cast<int>(into.choice.groupCounts.size())) into.choice.groupCounts[static_cast<size_t>(i)] = count;
        }
        for (int i = std::min(groups, world.choiceGroups); i < world.choiceGroups && i < static_cast<int>(into.choice.groupCounts.size()); ++i) {
            into.choice.groupCounts[static_cast<size_t>(i)] = 0;
        }
    }
    into.jumpPointKind = in.u8();                                            // +0x2505
    into.taskNumber = in.i16();                                              // +0x2484
    into.otherTaskNumber = in.i16();                                         // +0x2488
    for (uint32_t* tone : {&into.sepia.color, &into.sepia.offset, &into.sepia.gamma}) {
        uint32_t value = *tone & 0xff000000;
        value |= in.u8();
        value |= static_cast<uint32_t>(in.u8()) << 8;
        value |= static_cast<uint32_t>(in.u8()) << 16;
        *tone = value;
    }

    if (mode != Read::Full) {
        // `outer` goes on at the tasks' part.
        if (size <= outer.remaining() + (outer.pos() - begin)) outer.seek(begin + in.pos());
    } else {
        const int count = in.u16();
        const std::vector<Task*> none;
        const std::vector<Task*>& list = world.tasks ? world.tasks->gameTasks() : none;
        const std::vector<Task*>& byNumber = world.tasks ? world.tasks->scriptTasks() : none;

        into.windowOnShow = in.atEnd() ? false : in.bit();  // +0x124
        if (!into.windowOnShow && into.isMain() && world.windowGone) world.windowGone(into);
        for (int i = 0; i < count; ++i) {
            const bool started = in.bit(), tookInput = in.bit(), mark = in.bit(), shown = in.bit();
            const bool waited = format.taskBits > 4 ? in.bit() : false;
            if (static_cast<size_t>(i) >= list.size()) continue;
            Task& task = *list[static_cast<size_t>(i)];
            task.startedInScript = task.startedInState = started;  // +0xdc3, +0xdc4
            task.tookInputInState = tookInput;                     // +0xdc5
            task.savedMark = mark;                                 // +0xc4d
            task.shownBeforeLoad = shown;                          // +0xc54
            if (format.taskBits > 4) task.waitedStart = waited;
        }
        for (Task* task : byNumber) {
            if (!task) continue;
            if (task->hasNumbers) {
                const auto unset = [](int value) { return value == -2 ? Task::kNumberUnset : value; };
                const int group = task->savedNumbers[0] = unset(in.i8());  // +0xe08
                const int index = task->savedNumbers[1] = unset(in.i8());  // +0xe0c
                // The picture it belongs to is not in the state: it isn't open either.
                // (The exe looks at place group * 10 + index, whatever the two are.)
                const int64_t place = int64_t{group} * 10 + index;
                if (group < 0 || index < 0 || place >= int64_t{into.records.form().groups} * 10 ||
                    into.records.picture(static_cast<int>(place / into.records.form().perGroup), static_cast<int>(place % into.records.form().perGroup)).picture == 0) {
                    task->startedInScript = false;
                }
                task->savedThirdNumber = unset(in.i16());                 // +0xe10
            }
            const size_t own = in.u16();
            if (own == 0) continue;
            SaveReader part = in.sub(own <= in.remaining() ? own : 0);
            if (tellParts) {
                for (ObjectLink* link = task->savedParts.first; link; link = link->next()) {  // slot 8
                    if (auto* saved = dynamic_cast<SavedPart*>(link)) saved->readState(part, into);
                }
            }
            ByteReader rest(part.rest(), "a task's part of a saved state");
            task->readState(rest);  // slot 50
        }
    }

    lineFromScript(into);
}

}  // namespace nyan::luca
