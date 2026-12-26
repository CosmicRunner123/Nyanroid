#include "nyan/luca/tasks/script.hpp"

// The scenario's ways back and forward: the state a save would hold, the history (a state per message), the undo steps (a
// state before each choice), putting a state back, the jumps to the next and the last choice, and what the looks ahead in the
// script find. Kanon.exe 0x1401fbe30 to 0x140209000; private/docs/luca-trace/tasks-script-state.md has the table.
//
// The exe keeps the states of both rings in slots of one size (0x140b9dee0) and writes into them with a buffer that drops what
// does not fit. Here a slot holds the state's bytes alone; see fitSlot().

#include <algorithm>
#include <cstring>

#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/clear_save.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"

namespace nyan::luca {

namespace {

bool is(int command, Op op) { return command == static_cast<int>(op); }

// The length a state says it has: its first two bytes. A slot of the exe is filled up with zeros behind it.
size_t saidLength(const SavedState& state) {
    if (state.bytes.size() < 2) return 0;
    const int16_t length = static_cast<int16_t>(state.bytes[0] | state.bytes[1] << 8);
    return length > 0 ? static_cast<size_t>(length) : 0;
}

// One entry of a ring as a save has it: as many bytes as it says. Kanon.exe in 0x140203460 and 0x140204150.
void writeEntry(SaveWriter& out, const SavedState& state) {
    const size_t length = saidLength(state);
    const size_t there = std::min(length, state.bytes.size());
    out.bytes(ByteSpan(state.bytes).first(there));
    for (size_t i = there; i < length; ++i) out.u8(0);
}

// The entries of a ring in a save, in the file's order (the newest first): each begins with its own length, which counts
// itself; one that does not fit into what is left ends the list for good, since the place stays. Kanon.exe in 0x140203680 and
// 0x1402043d0. (A length below 0 would move the exe's place backwards; here it is an entry of nothing.)
std::vector<ByteSpan> readEntries(SaveReader& in, int count) {
    std::vector<ByteSpan> entries;
    for (int i = 0; i < count; ++i) {
        SaveReader peek = in;
        const int16_t length = peek.i16();
        if (length <= 0) continue;
        const ByteSpan entry = in.bytes(static_cast<size_t>(length));
        if (!entry.empty()) entries.push_back(entry);
    }
    return entries;
}

// A cover over the screen goes at once, unless it still waits to rise. Written out in Kanon.exe 0x140204610 and 0x140204e60
// for the fader 0x140522230: +0x70 = 0, +0x38 = 1, +0x30 = 0, +0x40 = 0. switchOff() clears two fields more, which stay here.
void coverOff(Fader<int>& cover) {
    if ((cover.state == Fader<int>::Rising && cover.delay != 0.0f) || cover.state == Fader<int>::Off) return;
    const float delay = cover.delay, edgeLength = cover.edgeLength;
    cover.switchOff();
    cover.delay = delay;
    cover.edgeLength = edgeLength;
}

}  // namespace

// What does not fit into a slot of the exe is not written: its buffer has the slot's size and drops every value that would go
// past the end, one by one. Here the state is cut at the slot's size, which is the same as long as no value is dropped in
// the middle; 0x140b9dee0 is the size of the largest state there can be (SavedState::Tasks::Measure), so that never happens
// with the exe's own states.
static void fitSlot(SavedState& state, size_t slotSize) {
    if (slotSize != 0 && state.bytes.size() > slotSize) state.bytes.resize(slotSize);
}

// Kanon.exe 0x140201d00, CARTAGRA.exe 0x140267440, LUNARiA.exe 0x1401ff040, AIR.exe 0x140207b30. The tasks' part is written
// out in the exe as it is in the state's writer (0x140181a90): SavedState::writeTasks().
void Script::prepareState() {
    if (!mainContext.started) return;
    toSave = mainContext;
    SaveWriter out;
    SavedState::writeTasks(engine_, mainContext, out);
    tasksToSave = out.take();
    stateReady = true;
}

// Kanon.exe 0x140202af0, CARTAGRA.exe 0x140268250, LUNARiA.exe 0x1401ffe30, AIR.exe 0x140208870.
void Script::pushHistory() {
    if (mainContext.started) {
        if (!stateReady && !jumping()) toSave = mainContext;
        if (mainContext.undoPending != 0) {
            // What was shaken since the undo state was kept counts for the state that is saved, too. All layers; the pictures
            // without the last group (the loop ends at 0x35c0 = 8 groups of 0xac bytes in Kanon.exe; CARTAGRA.exe 0x3ac0 = 8 of
            // 0xbc, LUNARiA.exe 0x4920 = 9 of 0xd0, AIR.exe 0x3c78 = 9 of 0xac).
            for (size_t i = 0; i < mainContext.records.layers.size(); ++i)
                if (mainContext.records.layers[i].shaken) toSave.records.layers[i].shaken = 1;
            const int groups = mainContext.records.form().groups - 1;
            for (int group = 0; group < groups; ++group)
                for (int index = 0; index < 10; ++index)
                    if (mainContext.records.picture(group, index).shaken) toSave.records.picture(group, index).shaken = 1;
            if (!mainContext.marks.undo) {
                if (mainContext.undoPending == 1) mainContext.historySinceUndo = 0;
                ++mainContext.undoPending;
            } else {
                const int32_t since = mainContext.historySinceUndo;
                pushUndo();
                if (mainContext.undoPending > 1) mainContext.historySinceUndo = since;
            }
        }
        SavedState& slot = history.push();
        if (!stateReady) {
            slot = SavedState::of(engine_, mainContext, SavedState::Tasks::With);
            fitSlot(slot, slotSize);
        } else {
            // The copy that prepareState() made, and behind it what the tasks kept then; the length counts both.
            SaveWriter out;
            SavedState::write(engine_, toSave, out, SavedState::Tasks::Without);
            const bool fits = slotSize == 0 || out.size() + tasksToSave.size() <= slotSize;
            if (!tasksToSave.empty() && fits) out.bytes(tasksToSave);
            if (out.size() >= 2) out.patch16(0, static_cast<uint16_t>(out.size()));
            slot.bytes = out.take();
            fitSlot(slot, slotSize);
        }
        stateReady = false;
        tasksToSave.clear();
        ++mainContext.historySinceUndo;
        mainContext.undoPending = 0;
    }
    mainContext.write(kVarNoWayBack, 0);
    mainContext.write(kVarJumpPointDue, 0);
}

// Kanon.exe 0x140203460, CARTAGRA.exe 0x140268bf0, LUNARiA.exe 0x1402007d0, AIR.exe 0x140209210: how many, then the newest first.
void Script::writeHistory(SaveWriter& out) {
    out.u16(static_cast<uint32_t>(history.count));
    for (int i = 0; i < history.count; ++i) writeEntry(out, history.before(i));
}

// Kanon.exe 0x140203680, CARTAGRA.exe 0x140268e10, LUNARiA.exe 0x1402009f0, AIR.exe 0x140209430. Every entry is read and
// written again, the oldest first, so that its place is found in the script of today (findPlace()); what the tasks kept
// goes behind it as it was.
void Script::readHistory(SaveReader& in) {
    const int16_t said = in.i16();
    if (said < 1) {
        history.place = 0;
        history.count = 0;
        return;
    }
    // The exe counts the entries on from 0x140b9f698 as it stands, into a list of 500 on its stack; the loader has emptied
    // the history before (TODO check: 0x1401e1fb0 does not write 0x140b9f698 itself). Here it always starts at none.
    const std::vector<ByteSpan> entries = readEntries(in, std::min<int>(said, history.size()));
    history.place = history.size() - 1;
    history.count = 0;
    for (SavedState& slot : history.slots) slot.bytes.clear();

    std::array<Context, 2> temp{Context(engine_.scriptMachine(), mainContext.rules()),
                                Context(engine_.scriptMachine(), mainContext.rules())};
    unsigned which = 0;
    const Context* blockStart = nullptr;  // the last entry that began a block of messages: the search goes on from it
    int32_t blockStartPlace = 0;
    int32_t lastLine = 0;
    Bytes tasksPart;  // stays what it was for an entry that has none (the exe's buffer is not emptied)
    for (int i = static_cast<int>(entries.size()) - 1; i >= 0; --i) {
        SavedState& slot = history.push();
        Context& c = temp[which & 1];
        c.line = lastLine;
        SaveReader entry(entries[static_cast<size_t>(i)]);
        SavedState::read(engine_, c, entry, SavedState::Read::Alone, true);
        if (entry.remaining() != 0) {
            const ByteSpan rest = entry.bytes(entry.remaining());
            tasksPart.assign(rest.begin(), rest.end());
        }
        const int32_t place = c.position;
        if (place < blockStartPlace) blockStart = nullptr;
        findPlace(c, blockStart, true);
        SaveWriter out;
        SavedState::write(engine_, c, out, SavedState::Tasks::Without);
        if (!tasksPart.empty() && out.size() >= 2) {
            const uint16_t length = static_cast<uint16_t>(out.data()[0] | out.data()[1] << 8);
            if (slotSize == 0 || out.size() + tasksPart.size() <= slotSize) out.bytes(tasksPart);
            out.patch16(0, static_cast<uint16_t>(length + tasksPart.size()));
        }
        slot.bytes = out.take();
        fitSlot(slot, slotSize);
        if (c.line != 0) lastLine = c.line;
        if (c.shown.what != ShownBlock::kMessage || c.shown.index == 0) {
            blockStart = &c;
            ++which;
            blockStartPlace = place;
        }
    }
}

// Kanon.exe 0x140203ea0, CARTAGRA.exe 0x140269620.
void Script::keepUndoState() {
    if (!mainContext.started || mainContext.undoPending != 0) return;
    pendingState = mainContext;
    pending = SavedState::of(engine_, pendingState, SavedState::Tasks::With);
    fitSlot(pending, slotSize);
    mainContext.undoPending = 1;
    if (stateReady) toSave.undoPending = 1;
}

// Kanon.exe 0x140203f90, CARTAGRA.exe 0x140269710. The state that was kept ready, or the one of this moment. Also without a
// running script while ClearSave is open (0x1410b5be0).
void Script::pushUndo() {
    if (!mainContext.started && !engine_.clearSave().startedWithParents()) return;
    SavedState& slot = undo.push();
    if (mainContext.undoPending == 0) {
        slot = SavedState::of(engine_, mainContext, SavedState::Tasks::With);
        fitSlot(slot, slotSize);
    } else {
        slot = pending;
    }
    mainContext.historySinceUndo = 0;
    toSave.historySinceUndo = 0;
    mainContext.write(kVarJumpPointDue, 0);
}

// Kanon.exe 0x140204150, CARTAGRA.exe 0x140269920, LUNARiA.exe 0x1402014c0, AIR.exe 0x140209f10. A state that is kept ready is
// saved as the newest step, and taken back afterwards.
void Script::writeUndo(SaveWriter& out) {
    if (undo.count == 0 && mainContext.undoPending == 0) {
        out.u32(0);
        return;
    }
    const int32_t wasPending = mainContext.undoPending;
    const int32_t since = mainContext.historySinceUndo;
    if (wasPending != 0) pushUndo();
    out.u16(static_cast<uint32_t>(undo.count));
    for (int i = 0; i < undo.count; ++i) writeEntry(out, undo.before(i));
    if (wasPending != 0) undoBecomesPending();
    mainContext.undoPending = wasPending;
    mainContext.historySinceUndo = since;
}

// Kanon.exe 0x1402043d0, CARTAGRA.exe 0x140269bb0, LUNARiA.exe 0x140201740, AIR.exe 0x14020a1a0. Copied as they are, the
// oldest first; no steps: the writer's four bytes.
void Script::readUndo(SaveReader& in) {
    const int16_t said = in.i16();
    if (said < 1) {
        in.skip(2);
        undo.place = 0;
        undo.count = 0;
        return;
    }
    // As in readHistory(): the exe counts on from 0x140b9deec.
    const std::vector<ByteSpan> entries = readEntries(in, std::min<int>(said, undo.size()));
    undo.place = undo.size() - 1;
    undo.count = 0;
    for (SavedState& slot : undo.slots) slot.bytes.clear();
    for (int i = static_cast<int>(entries.size()) - 1; i >= 0; --i) {
        const ByteSpan entry = entries[static_cast<size_t>(i)];
        SavedState& slot = undo.push();
        slot.bytes.assign(entry.begin(), entry.end());
        fitSlot(slot, slotSize);
    }
}

// Kanon.exe 0x140204610, CARTAGRA.exe 0x140269de0. Back to the last message that has the mark "undo" and allows it
// (variable 26008).
bool Script::goBack(bool stateOnly) {
    ClearSave& clearSave = engine_.clearSave();
    if (clearSave.startedWithParents() && clearSave.dropsUndo) dropUndo();
    SavedState* entry = takeHistory(1);
    while (entry) {
        look.copyLight(mainContext);
        entry->readInto(engine_, look, SavedState::Read::Skip, true);
        if (look.marks.undo && look.read(kVarNoWayBack) == 0) break;
        entry = takeHistory(1);
    }
    if (entry) {
        if (!stateOnly) {
            restore(*entry, false);
        } else {
            entry->readInto(engine_, mainContext, SavedState::Read::Full, true);
        }
        bool again = true;
        if (mainContext.undoPending < 2) {
            if (mainContext.historySinceUndo == 0 && undo.count != 0) {
                look.copyLight(mainContext);
                undo.newest().readInto(engine_, look, SavedState::Read::Skip, true);
                mainContext.historySinceUndo = look.historySinceUndo;
                if (mainContext.undoPending == 0) undo.drop();
            }
            if (mainContext.undoPending == 0) again = false;
        } else {
            mainContext.historySinceUndo = mainContext.undoPending - 1;
        }
        if (again) undoBecomesPending();
    }
    coverOff(engine_.app().waitingSign());
    return entry != nullptr;
}

// Kanon.exe 0x140204c90, CARTAGRA.exe 0x14026a530. When the entries since the newest undo step are used up, that step goes,
// too, and counts as one of `count`; while a state is kept ready (undoPending) its entries come first.
SavedState* Script::takeHistory(int count) {
    if (history.count < 1) return nullptr;
    int32_t pendingLeft = mainContext.undoPending - 1;
    SavedState* last = nullptr;
    int taken = 0;
    while (taken < count) {
        if (history.count == 0) return last;
        last = &history.newest();
        history.drop();
        if (--mainContext.historySinceUndo < 1) {
            if (pendingLeft >= 1) {
                --pendingLeft;
            } else if (undo.count != 0 && taken + 1 < count) {
                look.copyLight(mainContext);
                undo.newest().readInto(engine_, look, SavedState::Read::Alone, true);
                mainContext.historySinceUndo = look.historySinceUndo;
                undo.drop();
                ++taken;
                continue;
            } else {
                mainContext.historySinceUndo = 0;
            }
        }
        ++taken;
    }
    return last;
}

// Kanon.exe 0x140204900, CARTAGRA.exe 0x14026a120. So many entries back, then on to a message one may go back to. With
// nothing left: the jump to the last choice, if the newest undo step is one whose jump point is still to come.
void Script::goBackFromLog(int entries) {
    ClearSave& clearSave = engine_.clearSave();
    if (clearSave.startedWithParents() && clearSave.dropsUndo) dropUndo();
    SavedState* entry = nullptr;
    int32_t wasPending = 0;
    do {
        entry = takeHistory(entries);
        entries = 1;
        if (!entry) {
            if (undo.count != 0) {
                look.copyLight(mainContext);
                undo.newest().readInto(engine_, look, SavedState::Read::Alone, true);
                if (look.read(kVarJumpPointDue) == 1) jumpBack();
            }
            return;
        }
        look.copyLight(mainContext);
        entry->readInto(engine_, look, SavedState::Read::Skip, true);
        wasPending = mainContext.undoPending;
    } while (!look.marks.undo || look.read(kVarNoWayBack) != 0);
    restoredFromLog = true;
    restore(*entry, false);
    engine_.loader->cancel();
    rewindRequest = 1;
    if (wasPending < 2) {
        if (mainContext.historySinceUndo == 0 && undo.count != 0) {
            look.copyLight(mainContext);
            undo.newest().readInto(engine_, look, SavedState::Read::Skip, true);
            mainContext.historySinceUndo = look.historySinceUndo;
            if (mainContext.undoPending == 0) undo.drop();
        }
        if (mainContext.undoPending != 0) undoBecomesPending();
    } else {
        mainContext.historySinceUndo = wasPending - 1;
        mainContext.undoPending = static_cast<int8_t>(wasPending - 1);
    }
}

namespace {

// The exe compares the records as they lie in memory (0xac and 0x74 bytes in Kanon.exe): what a save holds and what it
// doesn't. Floats bit by bit, as memcmp does.
bool sameBits(float a, float b) { return std::memcmp(&a, &b, sizeof a) == 0; }

bool sameRecord(const PictureRecord& a, const PictureRecord& b, const RecordForm& form) {
    return a.save(form) == b.save(form) && a.group == b.group && a.index == b.index && sameBits(a.newScaleX, b.newScaleX) &&
           sameBits(a.newScaleY, b.newScaleY) && sameBits(a.newCentreX, b.newCentreX) && sameBits(a.newCentreY, b.newCentreY) &&
           a.newBlend == b.newBlend && a.newAlpha == b.newAlpha && a.newSepia == b.newSepia && a.newNegative == b.newNegative;
}

bool sameRecord(const LayerRecord& a, const LayerRecord& b, const RecordForm& form) {
    return a.save(form) == b.save(form) && a.used == b.used && a.homeX == b.homeX && a.homeY == b.homeY;
}

bool arcRuns(const Arc& arc) { return arc.frames != 0 || arc.forEver; }

// Kanon.exe: the first 9 of the 32 layers have their timed shakes ended when a state is put back (the loop's count in
// 0x140204e60; the pictures' loop beside it has 9 groups).
constexpr int kLayersCalmed = 9;

}  // namespace

// Kanon.exe 0x140204e60, CARTAGRA.exe 0x14026a720, LUNARiA.exe 0x1402021b0, AIR.exe 0x14020ac80. Read in Kanon.exe; the loops
// over the groups go by Screen::facesGroup(), the others were not compared here.
void Script::restore(const SavedState& state, bool findItsPlace) {
    Screen& screen = engine_.screen();
    rebuildsFromSave = fromSave;
    beforeRestore = mainContext;
    restoring = true;
    // The fiber that runs the commands starts anew.
    if (fiber.created()) fiber.remake();
    mainContext.waits.untilEffectsEnd = false;
    stateReady = false;
    if (marks.runMode == RunMarks::kNextWhole) noteRunModeOver();
    marks.runMode = RunMarks::kNone;
    mainContext.textPending = false;
    mainContext.waits.skipScope = false;
    marks.scopeSkipped = 0;
    marks.skipAsked = false;

    Context old(mainContext);
    state.readInto(engine_, mainContext, SavedState::Read::Full, true);
    if (findItsPlace) findPlace(mainContext, nullptr, true);

    // The part of the script that sets it up runs again, if the script begins with one: the fetch reads at 0 and goes on at
    // the saved place otherwise (`next` stays).
    const int32_t place = mainContext.position;
    mainContext.position = 0;
    mainContext.fetch();
    if (is(mainContext.command(), Op::STARTUP_BETGIN)) {
        while (mainContext.notAtEnd) {
            mainContext.fetch();
            if (is(mainContext.command(), Op::STARTUP_END)) break;
            if (!mainContext.runOwn()) mainContext.run();
        }
    }
    mainContext.position = mainContext.next = place;
    lastNumber = mainContext.textNumber;
    lastScript = mainContext.scriptNumber();
    mainContext.waits.frames = 0.0;
    mainContext.waits.countMode = 0;
    mainContext.started = true;
    stateReady = false;
    if (startedWithParents() && usesPhases && phase() == Phase::Close) {
        runOn();
    } else {
        start();
        valueDd8 = -1;
    }
    // TODO Kanon.exe 0x140204e60 at 0x140205166: [0x141074304] == 1 and [0x141074308] == 0: 0x141074318 = 0x141074304 =
    // 0x141074320 = 0 and 0x140058bf0(.., 0). Not ported: what the object at 0x141074300 is was not looked up (guess: the
    // pad's rumble).

    // Sounds the old records don't name end; the music is looked at below (in the exe after the records' comparison).
    const bool musicDiffers = engine_.scriptSounds().restore(old.sounds.effects, restoredFromLog);

    for (Task* task : engine_.tasks->all()) {
        task->leaveWithPicture = 0;
        task->afterWipe = 0;
        task->onJump();
    }

    // ---- what of the screen has to be made again
    const RecordForm& form = mainContext.records.form();
    const int faces = screen.facesGroup();
    bool scene = false;
    for (int group = 0; group < faces; ++group) {
        for (int index = 0; index < 10; ++index) {
            const PictureRecord& now = mainContext.records.picture(group, index);
            const PictureRecord& was = old.records.picture(group, index);
            Image& image = screen.picture(group, index);
            if (now.picture == was.picture && static_cast<int>(now.picture) == image.picture && now.alpha == was.alpha) {
                if (now.picture != 0 && !sameRecord(now, was, form)) scene = true;
            } else {
                scene = true;
            }
            // A move of the kinds 0 to 9 runs. The exe looks at five of them (+0xaf4 on, 0x30 bytes each).
            for (const Move& move : image.move)
                if (move.kind / 10 == 0 && move.frames != 0) scene = true;
            // TODO Kanon.exe 0x140204e60: the fifth one, +0xbb4 and +0xbb6 of the picture, which ImageLayer has no name for.
        }
    }
    bool faceDiffers = false, anyFace = false;
    for (int index = 0; index < 10; ++index) {
        const PictureRecord& now = mainContext.records.picture(faces, index);
        const PictureRecord& was = old.records.picture(faces, index);
        if (now.picture == was.picture && static_cast<int>(now.picture) == screen.picture(faces, index).picture &&
            now.alpha == was.alpha) {
            if (now.picture != 0 && !sameRecord(now, was, form)) faceDiffers = true;
        } else {
            showsFacesAgain = true;
        }
        if (now.picture != 0) anyFace = true;
    }
    for (size_t i = 0; i < mainContext.records.layers.size(); ++i)
        if (!sameRecord(mainContext.records.layers[i], old.records.layers[i], form)) scene = true;

    for (int i = 0; i < kLayersCalmed; ++i) {
        for (Shake& shake : screen.layer(i).shake)
            if (shake.state == Shake::Timed || shake.state == Shake::TimedUncut) shake.reset();
    }
    for (int group = 0; group <= faces; ++group) {
        for (int index = 0; index < 10; ++index) {
            Image& image = screen.picture(group, index);
            for (Shake& shake : image.shake)
                if (shake.state == Shake::Timed) shake.reset();
            // An alpha that goes there and back and may be cut short (+0x1158, +0x1170: the fader's turns and keep).
            if (image.alpha.turns != 0 && image.alpha.keep == 0) rebuildStep = 1;
        }
    }
    const Fader<int>& cover = engine_.app().blackUnderMenus();  // 0x140522110
    const bool coverOn = (cover.state != Fader<int>::Rising || cover.delay == 0.0f) && cover.state != Fader<int>::Off;
    if (scene || fromSave || coverOn || screen.transition.running) rebuildStep = 1;
    if (musicDiffers) rebuildStep = 1;

    bool sign = anyFace;
    if (engine_.tasks->rebuildAfterLoad()) {
        rebuildStep = 1;
        sign = true;
    }
    for (Task* task : engine_.tasks->all()) {
        if (!task->startedWithParents()) continue;
        if ((task->usesPhases || task->phase() == Phase::Run) && task->scriptWaits && task->ready()) continue;
        rebuildStep = 1;
        break;
    }
    for (Task* task : engine_.tasks->all()) {
        if (task->startedWithParents() && task->showWithPicture != 0) {
            sign = true;
            break;
        }
    }
    if (rewindBegins() || marks.rewindMode == 1) {
        engine_.loader->cancel();
        rewindRequest = 1;
    }

    if (rebuildStep == 0 && !showsFacesAgain) {
        // Nothing but the faces has changed: they are made here and now.
        if (sign) fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules);
        if (sign || faceDiffers) showRecords(false);
        // Shakes and arcs that the state does not know of end (STOP).
        for (int i = 0; i < static_cast<int>(mainContext.records.layers.size()); ++i) {
            Layer& layer = screen.layer(i);
            const bool moves = layer.shake[0].state != Shake::Off || layer.shake[1].state != Shake::Off || arcRuns(layer.arc[0]) ||
                               arcRuns(layer.arc[1]);
            if (moves && !mainContext.records.layers[static_cast<size_t>(i)].shaken) screen.stopMoves(-1, i, 0);
        }
        for (int group = 0; group < faces; ++group) {
            for (int index = 0; index < 10; ++index) {
                Image& image = screen.picture(group, index);
                const bool there = image.stateNow() != -1;
                const bool shakes = image.shake[0].state != Shake::Off || image.shake[1].state != Shake::Off;
                const bool endless = image.shake[0].state == Shake::Endless || image.shake[1].state == Shake::Endless;
                bool moves;
                if (!there || !shakes || endless) {
                    moves = there && (arcRuns(image.arc[0]) || arcRuns(image.arc[1]));
                } else {
                    moves = true;
                }
                if (moves && !mainContext.records.picture(group, index).shaken) screen.stopMoves(group, index, 0);
            }
        }
    }
    if (rebuildStep != 0 && mainContext.read(kVarNoHistory) != old.read(kVarNoHistory)) engine_.messageWin().close(0, false);
    if (marks.rewindMode == 1) marks.rewindMode = 2;
    restoredAt = engine_.clock->counter();
    openingFade = 0;
}

// TODO Options +0xc8 (Kanon.exe 0x140514d88) == 1, "jumps go to choices only": Options (config_file.hpp) has no field for it
// yet, and MessageWin::jumpsToChoicesOnly(), which stands for the same, is private and answers false. Until the field is
// there this answers false, too: jump points at a scenario's start then count like choices.
static bool jumpsToChoicesOnly(Engine&) { return false; }

// Kanon.exe 0x140205f40, CARTAGRA.exe 0x14026b6d0: back to the newest undo step, with the history entries since it. With the
// option "jumps go to choices only" the beginnings of scenarios are passed over.
void Script::restoreUndo() {
    if (undo.count == 0 && mainContext.undoPending != 0) pushUndo();
    if (marks.mayBeSaved == 0 || undo.count <= 0) return;
    int32_t entries = mainContext.historySinceUndo;
    if (mainContext.undoPending > 1) {
        if (pendingState.historySinceUndo == 0) {
            entries = entries - 1 + mainContext.undoPending;
        } else {
            entries += pendingState.historySinceUndo;
        }
    }
    mainContext.undoPending = 0;
    SavedState* step = nullptr;
    do {
        step = &undo.newest();
        for (int i = 0; i < entries && history.count != 0; ++i) history.drop();
        look.copyLight(mainContext);
        step->readInto(engine_, look, SavedState::Read::Alone, true);
        entries = look.historySinceUndo;
        if (look.undoPending > 1) entries = entries - 1 + look.undoPending;
        undo.drop();
    } while (jumpsToChoicesOnly(engine_) && look.jumpPointKind == 2 && undo.count != 0);
    jumpedBack = true;
    restore(*step, true);
    endRestore();
    engine_.messageWin().close(-1, false);
}

// Kanon.exe 0x140206250 (CARTAGRA.exe: not paired here).
void Script::dropUndo() {
    if (marks.mayBeSaved == 0 || undo.count <= 0) return;
    mainContext.undoPending = 0;
    undo.drop();
}

// Kanon.exe 0x1402062a0, CARTAGRA.exe 0x14026b970: the newest undo step, or the state that is kept ready, is the beginning of
// a scenario.
bool Script::undoIsScenarioStart() {
    if (marks.mayBeSaved == 0 || (undo.count <= 0 && mainContext.undoPending == 0)) return false;
    const SavedState& step = undo.count != 0 ? undo.newest() : pending;
    step.readInto(engine_, look, SavedState::Read::Alone, true);
    findPlace(look, nullptr, true);
    look.next = mainContext.position;
    look.fetch();
    return look.jumpPointKind == 2;
}

// Kanon.exe 0x1402063e0, CARTAGRA.exe 0x14026bad0.
bool Script::mayJumpBack() {
    if (!jumpsToChoicesOnly(engine_)) return undo.count > 0;
    for (int back = 0; back < undo.count; ++back) {
        undo.before(back).readInto(engine_, look, SavedState::Read::Alone, true);
        findPlace(look, nullptr, true);
        look.next = mainContext.position;
        look.fetch();
        if (look.jumpPointKind == 1) return true;
    }
    return false;
}

// Kanon.exe 0x140206540, CARTAGRA.exe 0x14026bc40: that step is the beginning of a scenario whose jump point is still to come.
// (The exe reads the state twice.)
bool Script::undoWaitsForJumpPoint() {
    if (marks.mayBeSaved == 0 || (undo.count <= 0 && mainContext.undoPending == 0)) return false;
    const SavedState& step = undo.count != 0 ? undo.newest() : pending;
    step.readInto(engine_, look, SavedState::Read::Alone, true);
    step.readInto(engine_, look, SavedState::Read::Alone, true);
    findPlace(look, nullptr, true);
    look.next = mainContext.position;
    look.fetch();
    return look.read(kVarJumpPointDue) != 0 && look.jumpPointKind == 2;
}

// Kanon.exe 0x1402066d0, CARTAGRA.exe 0x14026bde0: the newest undo step is taken off and kept ready instead.
void Script::undoBecomesPending() {
    if (undo.count == 0) return;
    const SavedState& step = undo.newest();
    undo.drop();
    if (!restoring && !fromSave) mainContext.undoPending = 1;
    pending = step;
    pending.readInto(engine_, pendingState, SavedState::Read::Alone, true);
}

// Kanon.exe 0x1402068c0, CARTAGRA.exe 0x14026bff0: the message or choice that a state was put back for is on show.
void Script::endRestore() {
    const Input& input = *engine_.input;
    const bool rewindsOn = (input.keys.isHeld(Action::RewindWhileHeld) || input.pointers.rewindAmount(marks.swipe != 0) != 0.0f ||
                            marks.rewindMode != 0) &&
                           marks.canGoBack && mainContext.read(kVarNoWayBack) == 0;
    // guess: the exe sets no second operand for 0x1402a5ed0 here (dl is what the code before left); the other callers pass
    // "a swipe runs" (0x140593b34 != 0).
    if (!restoring || rewindsOn || jumpedBack) {
        if (rewindRequest == 1) rewindRequest = 2;
    } else {
        // Reading ahead starts again at this place: as startReadingAhead(), but with no voices to pass.
        // TODO Kanon.exe 0x1402068c0: [0x140633c9c] = 5 under the loader's lock (0x141048358): "the loader is being reset",
        // which holds requests back for five of its turns. The port's Loader has no such count.
        readAheadRestarted = true;
        readAhead = mainContext;
        readAhead.next = readAhead.position;
        readAhead.voicesToPass = 0;
        readAhead.choice.passed = 0;
        readAhead.notAtEnd = readAhead.started = true;
        readAhead.choice.lastPassed = {-1, -1, -1};
        readAheadIsNew = true;
        rewindRequest = 0;
    }
    restoredFromLog = restoring = false;
    fromSave = false;
    for (Task* task : engine_.tasks->scriptTasks())
        if (task) task->startedInState = false;
}

// Kanon.exe 0x140207130, CARTAGRA.exe 0x14026c820: the notice of the jump back goes (0x1410b69f0, the dialog; its slot 10).
void Script::endJumpBack() {
    if (jumpedBack) engine_.dialog().end();
    jumpedBack = false;
}

// Kanon.exe 0x140207170, CARTAGRA.exe 0x14026c860.
bool Script::readHistoryEntry(Context& into, int i) {
    const int back = history.count - i - 1;
    if (back >= 0) {
        history.before(back).readInto(engine_, into, SavedState::Read::Skip, false);
        return true;
    }
    if (back == -1) {
        if (!mainContext.started) return false;
        into = mainContext;
    }
    return true;
}

// Kanon.exe 0x140208cb0, CARTAGRA.exe 0x14026e5c0: "previous choice". CARTAGRA.exe has one more branch here and in pushUndo(),
// for a state from another memory (context +0x5c), which no code sets: not ported.
bool Script::jumpBack() {
    if (undo.count < 1 && mainContext.undoPending == 0) return false;
    rewindRequest = 0;
    readsHistoryAhead = false;
    Screen& screen = engine_.screen();
    if (screen.transition.running) {
        // The change of the picture that runs ends with this step.
        if (screen.opening()) screen.endNow = true;
        FiberTask* const current = engine_.tasks->current();
        engine_.tasks->setCurrent(&screen);
        screen.prepareDraw();
        engine_.tasks->setCurrent(current);
    }
    screen.forgetOldPicture();
    screen.keepOldPicture(true, false);
    restoreUndo();
    rebuildStep = 1;
    startReadingAhead();
    return true;
}

// Kanon.exe 0x140201b00, CARTAGRA.exe 0x140267090: the text on show counts as read, and the script runs on.
void Script::goOn() {
    mainContext.started = true;
    // The exe sets the flag in the record of the main context's script that the context keeps (0x1414d1e08), by 0x14015d9a0;
    // ReadFlags::mark() finds the same record by the script's number and does nothing for a text without a flag.
    if (mainContext.textNumber >= 0) mainContext.machine().readFlags.mark(mainContext.scriptNumber(), mainContext.textNumber);
    lastNumber = lastScript = -1;
    mainContext.notAtEnd = true;
    if (!jumping()) findNextText();
    mainContext.drawnSinceText = false;
}

// Kanon.exe 0x140207250, CARTAGRA.exe 0x14026c960.
void Script::findNextText() {
    look.copyLight(mainContext);
    findNextText(look, nextNumber, nextScript);
}

// Kanon.exe 0x140206a90, CARTAGRA.exe 0x14026c180: the message log is to be opened after the rewind key was held.
void Script::mayReadHistoryAhead(bool always) {
    if (rewindRequest != 2 && !always) return;
    readsHistoryAhead = true;
    historyPlace = history.count + 1;
    rewindRequest = 3;
}

// Kanon.exe 0x1402083e0, CARTAGRA.exe 0x14026dcd0.
void Script::startReadingAhead() {
    readAheadRestarted = true;
    engine_.loader->cancel();
    readAhead = mainContext;
    readAhead.notAtEnd = readAhead.started = true;
    readAhead.voicesToPass = mayShorten() ? 0 : 3;
    readAhead.choice.passed = 0;
    readAhead.choice.lastPassed = {-1, -1, -1};
    readAheadIsNew = true;
    rewindRequest = 0;
}

// Kanon.exe 0x140208460, CARTAGRA.exe 0x14026dd60.
void Script::startReadingAhead(bool forgetRequests) {
    readAheadRestarted = true;
    if (forgetRequests) engine_.loader->cancel();
    readAhead = mainContext;
    readAhead.next = readAhead.position;
    readAhead.voicesToPass = 0;
    readAhead.choice.passed = 0;
    readAhead.notAtEnd = readAhead.started = true;
    readAhead.choice.lastPassed = {-1, -1, -1};
    readAheadIsNew = true;
    rewindRequest = 0;
}

}  // namespace nyan::luca
