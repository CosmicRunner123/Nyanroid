// The small form of a script context as LITBUS_WIN32.exe, the engine's oldest version, writes it: context_save.cpp has the later exes'.
//
// Writer 0x4861a0, reader 0x487620. No version, no built strings, no marks, no file values; numbers have other widths, and
// the tasks write one behind the other without a length. Offsets are those of its context.

#include <algorithm>
#include <cmath>
#include <vector>

#include "context_save_early.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

namespace {

constexpr int kStrings = 8, kCalls = 8, kEffects = 16;
constexpr float kFullVolume = 255.0f;  // of the script's BGM and SE; 1 in the later exes' scripts

// The goal of a change that runs, else what it is (written out twice in 0x4861a0; 0x4b6a90 and its like in the sounds).
uint32_t endOf(const VolumeFade& volume) {
    return static_cast<uint32_t>(std::lround((volume.length != 0.0f ? volume.to : volume.value) * kFullVolume));
}

uint32_t u24(SaveReader& in) {  // here three bytes are enough
    if (in.remaining() < 3) return 0;
    uint32_t value = in.u8();
    value |= static_cast<uint32_t>(in.u8()) << 8;
    return value | static_cast<uint32_t>(in.u8()) << 16;
}

// Two texts, one behind the other, each with a 0 at its end. The state has the place of the first.
bool textsAt(const ScriptFile* script, uint32_t offset, ShownText& out) {
    out = {};
    if (!script || static_cast<int32_t>(offset) <= 0 || offset >= script->data().size()) return false;
    const Bytes& data = script->data();
    out.offset = static_cast<int32_t>(offset);
    size_t at = offset;
    for (size_t language = 0; language < 2; ++language) {
        for (; at + 2 <= data.size(); at += 2) {
            const auto letter = static_cast<char16_t>(data[at] | data[at + 1] << 8);
            if (letter == 0) break;
            out.text[language] += letter;
        }
        at += 2;
    }
    return true;
}

void forEachTask(const StateWorld& world, const std::function<void(Task&)>& call) {
    if (world.tasks) world.tasks->forEach(call);
}

}  // namespace

void writeEarlyTasks(const StateWorld& world, SaveWriter& out) {
    for (const auto part : {&Task::writeState, &Task::writeStateLate}) {  // slots 38 and 40
        forEachTask(world, [&](Task& task) {
            Bytes own;
            (task.*part)(own);
            out.bytes(own);
        });
    }
}

void writeEarlyState(const StateWorld& world, Context& context, SaveWriter& out, SavedState::Tasks tasks) {
    const bool measure = tasks == SavedState::Tasks::Measure;
    const size_t start = out.size();
    out.u16(0);
    {
        Bytes variables;
        context.variables.writeWholeState(variables);  // 0x44bfe0
        out.bytes(variables);
    }
    out.u16(kStrings);
    for (int i = 0; i < kStrings; ++i) {  // +0x1858, 0xc each
        for (size_t language = 0; language < 2; ++language) out.u16(static_cast<uint32_t>(context.strings.choice(i).numbers[language]));
    }
    out.u16(static_cast<uint32_t>(context.scriptNumber()));    // +0x34
    out.u32(static_cast<uint32_t>(context.position));          // +0x38
    out.u16(static_cast<uint32_t>(context.lastTextNumber));    // +0x54
    out.u16(static_cast<uint32_t>(context.historySinceUndo));  // +0x17cc
    out.u8(static_cast<uint32_t>(context.undoPending));        // +0x17e2
    out.u8(kCalls);
    for (int i = 0; i < kCalls; ++i) {                         // +0x64, 0x10 each: 0x4922d0
        const ScriptVm::Call& call = context.calls[static_cast<size_t>(i)];
        out.u32(static_cast<uint32_t>(call.script));
        out.u16(static_cast<uint32_t>(call.id));
        out.u32(static_cast<uint32_t>(call.position));
        out.u16(static_cast<uint32_t>(call.buildTime));
    }
    out.u16(static_cast<uint32_t>(context.variables.callDepth));  // the variables' +0x3cf4

    SaveWriter records;
    context.records.write(records);
    if (!measure) {
        out.bytes(records.data());
    } else {
        // Filled up to 8 layers and 14 pictures; only the length counts (see SavedState::write()).
        const Bytes& bytes = records.data();
        const RecordForm& form = context.records.form();
        const size_t layers = bytes[0], picturesAt = 2 + layers * (1 + static_cast<size_t>(form.layerSize)), pictures = bytes[picturesAt];
        const size_t fill = (8 - std::min<size_t>(layers, 8)) * (1 + static_cast<size_t>(form.layerSize)) +
                            (14 - std::min<size_t>(pictures, 14)) * (2 + static_cast<size_t>(form.pictureSize));
        out.bytes(bytes);
        out.bytes(Bytes(fill, 0));
    }

    const SoundRecord& music = context.sounds.music;
    out.u16(static_cast<uint32_t>(music.id == 0 ? 0 : music.id - 100000));  // +0xae0
    out.u8(static_cast<uint32_t>(music.mode));                              // +0xae4
    out.u8(endOf(music.volume));                                            // +0xb04
    int effects = 0;
    for (int i = 0; i < kEffects; ++i) {
        if (context.sounds.effects[static_cast<size_t>(i)].id != 0) effects = i + 1;
    }
    out.u8(static_cast<uint32_t>(effects));
    for (int i = 0; i < effects; ++i) {  // +0xb58, 0x78 each
        const SoundRecord& effect = context.sounds.effects[static_cast<size_t>(i)];
        if (effect.id == 0) {
            out.bytes(Bytes(6, 0));
            continue;
        }
        out.u24(static_cast<uint32_t>(effect.id));
        out.u8(static_cast<uint32_t>(effect.mode));
        out.u8(endOf(effect.volume));
        out.u8(static_cast<uint32_t>(effect.pan));
    }
    if (measure) out.bytes(Bytes(static_cast<size_t>(kEffects - effects) * 5, 0));  // one byte short each, as in the later exes

    // ---- the message or choice on show: up to the last text that is there
    out.u8(static_cast<uint32_t>(context.shown.what));  // +0x16c0
    int texts = 0;
    for (int i = 0; i < ShownBlock::kTexts; ++i) {
        if (context.shown.texts[static_cast<size_t>(i)].given()) texts = i + 1;
    }
    out.u8(static_cast<uint32_t>(texts));
    for (int i = 0; i < texts; ++i) {
        const ShownText& text = context.shown.texts[static_cast<size_t>(i)];
        out.u32(text.given() ? static_cast<uint32_t>(text.placeIn(context.script())) : 0);                 // +0x16cc, less the script's start
        out.u16(static_cast<uint32_t>(context.shown.numbers[static_cast<size_t>(i)]));  // +0x174c
    }
    if (measure) out.bytes(Bytes(static_cast<size_t>(ShownBlock::kTexts - texts) * 6, 0));
    out.u8(static_cast<uint32_t>(context.shown.index));       // +0x16c4
    out.u8(static_cast<uint32_t>(context.shown.windowFrom));  // +0x16c8
    out.u16(static_cast<uint32_t>(context.voice));            // +0x178c
    out.u8(static_cast<uint32_t>(context.choice.id));         // +0x17dc
    out.u16(static_cast<uint32_t>(context.choice.item));      // +0x1794
    out.u16(static_cast<uint32_t>(context.machine().scripts().buildTimes().of(context.scriptNumber())));  // 0x9c34f8
    out.u16(static_cast<uint32_t>(context.choice.number));    // +0x184c
    out.u8(static_cast<uint32_t>(context.choice.repeat));     // +0x1848
    out.u8(static_cast<uint32_t>(world.choiceGroups));        // 0x9c34f4
    for (int i = 0; i < world.choiceGroups; ++i) {            // +0x17e3
        out.u8(static_cast<size_t>(i) < context.choice.groupCounts.size() ? context.choice.groupCounts[static_cast<size_t>(i)] : 0u);
    }

    if (tasks == SavedState::Tasks::With) writeEarlyTasks(world, out);
    out.patch16(start, static_cast<uint16_t>(out.size() - start));
}

void readEarlyState(const StateWorld& world, Context& into, SaveReader& outer, SavedState::Read mode) {
    const bool skip = mode == SavedState::Read::Skip;
    into.placeUnsure = false;  // +0x1850
    // The exe counts the length from the start of the buffer the state lies in, and all states begin one.
    const size_t size = static_cast<size_t>(static_cast<int16_t>(outer.u16()) - 2);
    const size_t begin = outer.pos();
    SaveReader in = outer.sub(size <= outer.remaining() ? size : 0);

    into.variables.clear();                                 // 0x44b640
    in.skip(into.variables.readState(in.rest(), true));     // 0x44c340
    const int strings = std::min<int>(in.i16(), kStrings);  // more are not passed over
    for (int i = 0; i < strings; ++i) {
        std::array<int32_t, kMostLanguages>& numbers = into.strings.choice(i).numbers;
        for (size_t language = 0; language < 2; ++language) numbers[language] = in.i16();
        numbers[2] = numbers[0];
    }

    const int script = in.u16();
    const auto position = static_cast<int32_t>(in.u32());
    into.putAt(script, position, 0);
    into.fetch();  // 0x488fe0(0): the command there, for its line
    into.next = into.position;
    into.textNumber = into.lastTextNumber = in.u16();  // +0x54
    into.logTextNumber = -1;                           // +0x17d4, +0x17d8
    into.historySinceUndo = in.i16();                  // +0x17cc
    into.undoPending = in.u8();                        // +0x17e2
    const int calls = in.u8();
    for (int i = 0; i < calls; ++i) {  // 0x492140; one that isn't kept: 0x492220
        ScriptVm::Call call;
        call.script = static_cast<int32_t>(in.u32());
        call.id = in.i16();
        call.position = static_cast<int32_t>(in.u32());
        call.buildTime = in.i16();
        if (i < kCalls && !skip) into.calls[static_cast<size_t>(i)] = call;
    }
    if (calls != 0) into.variables.callDepth = in.i16();

    if (skip) {
        ScreenRecords::skip(in);
        in.skip(2);
        in.skip(1);
        in.skip(1);
    } else {
        if (mode == SavedState::Read::Full && world.beforeRecords) world.beforeRecords(into);
        into.records.read(in);
        SoundRecord& music = into.sounds.music;
        const int id = in.i16();
        music.id = id == 0 ? 0 : id + 100000;
        music.mode = in.i8();
        music.volume.set(static_cast<float>(in.u8()) / kFullVolume);  // a change that runs ends
        for (int i = 0; i < kEffects; ++i) {
            SoundRecord& effect = into.sounds.effects[static_cast<size_t>(i)];
            const int ease = effect.volume.ease;
            effect = {};
            effect.volume.ease = ease;
            effect.volume.set(1.0f);
        }
    }
    const int effects = in.u8();
    for (int i = 0; i < effects; ++i) {
        SoundRecord none;
        SoundRecord& effect = i < kEffects && !skip ? into.sounds.effects[static_cast<size_t>(i)] : none;
        effect.id = static_cast<int>(u24(in));
        effect.mode = in.i8();
        effect.volume.set(static_cast<float>(in.u8()) / kFullVolume);
        effect.pan = in.i8();
    }

    into.shown.what = in.i8();
    into.emptyTexts();
    const int texts = in.i8();
    into.shown.textsRead = texts;
    for (int i = 0; i < texts; ++i) {
        const uint32_t offset = in.u32();
        const int32_t number = in.u16();
        if (i >= ShownBlock::kTexts) continue;
        ShownText& text = into.shown.texts[static_cast<size_t>(i)];
        // A question's text lies in the exe, and what was written is no place in the script: the command says it once more.
        if (!textsAt(into.script().get(), offset, text) && into.shown.what != ShownBlock::kQuestion) into.placeUnsure = true;
        text.script = into.script();
        into.shown.numbers[static_cast<size_t>(i)] = number;
    }
    into.shown.index = std::min<int32_t>(in.i8(), ShownBlock::kTexts - 1);  // +0x16c4
    into.shown.windowFrom = in.i8();                                         // +0x16c8
    if (into.shown.index < into.shown.windowFrom) into.shown.windowFrom = 0;
    into.voice = in.u16();                                                   // +0x178c
    const int id = in.u8();
    into.choice.id = id == 0xff ? -1 : id;                                   // +0x17dc
    into.choice.item = in.i16();                                             // +0x1794
    into.buildTime = in.i16();                                               // +0x17d0
    into.fileValue = into.script() ? into.script()->fileValue() : 0;         // it has none to compare
    if (skip) {
        in.skip(2);
        in.skip(1);
        for (int i = in.u8(); i > 0; --i) in.skip(1);
    } else {
        into.choice.number = in.i16();  // +0x184c
        into.choice.repeat = in.u8();   // +0x1848
        const int groups = in.u8();
        const int room = std::min<int>(world.choiceGroups, static_cast<int>(into.choice.groupCounts.size()));
        for (int i = 0; i < groups; ++i) {
            const uint8_t count = in.u8();
            if (i < room) into.choice.groupCounts[static_cast<size_t>(i)] = count;
        }
        for (int i = groups; i < room; ++i) into.choice.groupCounts[static_cast<size_t>(i)] = 0;
    }

    if (mode != SavedState::Read::Full) {
        if (size <= outer.remaining() + (outer.pos() - begin)) outer.seek(begin + in.pos());
        return;
    }
    ByteReader rest(in.rest(), "the tasks' part of a saved state");
    for (const auto part : {&Task::readState, &Task::readStateLate}) {  // slots 39 and 41
        forEachTask(world, [&](Task& task) { (task.*part)(rest); });
    }
}

}  // namespace nyan::luca
