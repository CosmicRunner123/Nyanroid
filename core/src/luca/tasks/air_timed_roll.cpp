#include "nyan/luca/tasks/air_timed_roll.hpp"

#include <algorithm>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

namespace {
constexpr int kBlack = 65001;
constexpr int32_t kRollRuns = 0x6593;  // the variable that says so
constexpr int kDarken = 60;
}  // namespace

// 0x14001de60 (cEndRoll900) and 0x14001e090 (cEndRoll995) are the same but for the table.
AirTimedRoll::AirTimedRoll(Engine& engine) : Task(*engine.tasks), engine_(engine) {
    asksOnce = true;                    // +0xda
    rule(TaskRule::NoSaving) = true;    // +0xda6
    rule(TaskRule::NoSkipping) = true;  // +0xda8
    cover_.skips = true;
}

// 0x14035c830 and 0x14035ef30.
void AirTimedRoll::startRoll(ScriptVm& vm) {
    Context& context = *vm.asContext();
    context.running = context.notAtEnd = false;
    context.textPending = false;
    start();
    engine_.script().stopSkipping();
    engine_.script().setVariable(kRollRuns, 1);
}

// 0x1400e6ca0: a picture that the game doesn't have is left out.
void AirTimedRoll::listPictures(FileList& files, std::initializer_list<int> pictures) {
    for (const int picture : pictures) {
        if (engine_.files->has(FileKind::Images, picture)) files.add(FileKind::Images, picture);
    }
}

// Slot 79: the operand first, then the files listFiles() names are asked for.
void AirTimedRoll::scriptCommand(ScriptVm& vm) {
    kind_ = vm.asContext()->operands().i16();
    Task::scriptCommand(vm);
}

// Slot 53: a state that was saved while it ran goes on without it.
bool AirTimedRoll::rebuild() {
    end();
    return false;
}

// Slot 18, step 7 of AIR.exe. (With the developers' switch it writes its step and its counter on the screen.)
void AirTimedRoll::draw(DrawStep step) {
    if (step != DrawStep::MessageOver) return;
    if (cover_.stepOwn(engine_.motion, engine_.motionRules, 1) == 0) return;
    const uint32_t black = static_cast<uint32_t>(std::min(cover_.value(), 0xff)) << 24;
    engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), black, kModeNormal);
}

// Slot 25.
void AirTimedRoll::onEnd() {
    if (cover_.state == Fader<int>::Rising ? cover_.delay == 0.0f : cover_.state != Fader<int>::Off) cover_.switchOff();
}

// Slot 26.
void AirTimedRoll::resetFields() { engine_.script().setVariable(kRollRuns, 0); }

bool AirTimedRoll::screenOpens() { return engine_.screen().opening(); }

void AirTimedRoll::draw(int frames, int kind) { engine_.screen().startDraw(frames, 0, kind, -1, -1, false); }

void AirTimedRoll::load(int index, int picture, int x, int y) { engine_.screen().loadPicture(0, index, picture, 0, 0, x, y, 0); }

void AirTimedRoll::initPictures(std::initializer_list<int> pictures) {
    for (const int index : pictures) engine_.screen().initPicture(0, index);
}

void AirTimedRoll::begin() {
    takesInput = true;
    engine_.tasks->findActive();
    for (int i = 0; i < SoundPlayer::kVoices; ++i) engine_.sound->voice(i).fadeOutStop(8);  // 0x140156870 with (8, 1); the 1 is "for good"
    while (engine_.dialog().startedWithParents()) Fiber::yield();
}

void AirTimedRoll::emptyScene() {
    for (int group = 0; group < 9; ++group) engine_.screen().initPicture(group, -1);
}

void AirTimedRoll::playMusic(int id, int mode, float volume) { engine_.scriptSounds().playMusic(id, mode, volume, 0); }

void AirTimedRoll::allBlack(int frames) {
    engine_.screen().initPicture(0, -1);
    engine_.screen().initPicture(4, -1);
    load(0, kBlack);
    draw(frames);
}

void AirTimedRoll::finish(bool endsMessage) {
    for (;;) {
        if (!screenOpens() && !coverRuns()) break;
        Fiber::yield();
    }
    allBlack(0);
    engine_.scriptSounds().stopMusic(0, false);
    Script& script = engine_.script();
    script.goOn();
    script.startReadingAhead();
    if (endsMessage) engine_.messageWin().end();
    engine_.messageWin().start();
    cover_.put(0);
    if (script.startedWithParents()) {
        const Context& c = script.context();
        if (c.textNumber >= 0) engine_.scriptMachine().readFlags.mark(c.scriptNumber(), c.textNumber);
    }
    // (The music's volume follows the options again, 0x140f8af28: nothing here has changed that.)
    cover_.switchOff();
}

bool AirTimedRoll::coverRuns() {
    cover_.look(engine_.motion, engine_.motionRules);
    return cover_.busy();
}

bool AirTimedRoll::cancelled() { return engine_.input->keys.isPressed(bits(Key::Cancel, Key::X)); }

bool AirTimedRoll::decided() {
    const Context& c = engine_.script().context();
    const int all = engine_.options->skipAll;
    if (all != 1 && !(all == 0 && engine_.scriptMachine().readFlags.isRead(c.scriptNumber(), c.textNumber))) return false;
    return engine_.input->keys.isPressed(bit(Key::Decide)) || engine_.input->pointers.tapped(0);
}

void AirTimedRoll::darken() {
    cover_.put(255);
    cover_.rise(kDarken);
    engine_.sound->music().stop(kDarken);
    engine_.screen().endOpening();
}

}  // namespace nyan::luca
