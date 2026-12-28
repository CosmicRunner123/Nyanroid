// One frame of the script as LITBUS_WIN32.exe goes through it: 0x4bb800, with the loop over the commands 0x4bc4d0 and the skip key
// 0x4ba180. script_frame.cpp has the same for the newer engines, which know more kinds of waits and look at more menus.
// Addresses are LITBUS_WIN32.exe's; private/docs/luca-trace/litbus-script.md.

#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

constexpr double kJumpSliceMs = 61.0;   // whole milliseconds; the frame is given back above that
constexpr double kDialogStands = 120.0;
constexpr double kHeldRewindAfter = 12.0;
constexpr int kKeptEffects = 16;

bool is(int command, Op op) { return command == static_cast<int>(op); }
bool live(const FiberTask& task) { return task.startedWithParents(); }

bool keepsSounding(const SoundRecord& record) { return record.mode == 2 || record.mode == 4; }

// Something was asked for and doesn't sound yet.
bool soundsLoading(SoundPlayer& sound) {
    if (sound.music().starting() || sound.system().starting()) return true;
    for (int i = 0; i < SoundPlayer::kEffects; ++i) {
        if (sound.effect(i).starting()) return true;
    }
    for (int i = 0; i < SoundPlayer::kVoices; ++i) {
        if (sound.voice(i).starting()) return true;
    }
    return false;
}

}  // namespace

// 0x4ba180, slot 17: the skip key is held; when it is let go, the text runs on to the next message.
void Script::earlyFrameStartSecond() {
    if (jumping()) return;
    const bool held = marks.skipKeyHeld;
    marks.skipKeyHeld = false;
    const Keys& keys = engine_.input->keys;
    if ((engine_.images->lookingAtCg || !live(*this)) && !engine_.messageWin().runsDuring[1]) return;
    if ((marks.skipping || keys.isHeld(Action::SkipWhileHeld) || keys.isHeld(bit(Key::Ctrl))) &&
        !keys.isHeld(Action::RewindWhileHeld) && marks.swipe == 0) {
        if (!engine_.motion.skipKeyOff) marks.skipKeyHeld = true;
        return;
    }
    if (!held || !mainContext.notAtEnd) return;
    look.copyLight(mainContext);
    while (look.started) {
        const int command = look.fetch();
        if (look.runOwn()) continue;
        if (is(command, Op::MESSAGE) || is(command, Op::LOG_BEGIN) || is(command, Op::LOG_END)) marks.runMode = RunMarks::kUntilMessage;
        return;
    }
}

// 0x4bc4d0. A jump looks at the time before every command, and no dialog holds the loop up.
void Script::earlyRunCommands() {
    Context& c = mainContext;
    TimeSource& time = engine_.clock->time();
    const double began = time.milliseconds();
    c.running = true;
    while (c.running && c.notAtEnd && c.started) {
        if (engine_.loader->emptying()) return;
        if (jumping() && static_cast<double>(static_cast<int64_t>(time.milliseconds() - began)) > kJumpSliceMs) return;
        const int32_t number = c.textNumber;
        const int script = c.scriptNumber();
        c.running = true;
        c.fetch();
        if (watched) watched(c);
        if (c.textNumber != number || c.scriptNumber() != script) {
            lastNumber = c.textNumber;
            lastScript = c.scriptNumber();
        }
        // A jump ends at the first text that was not read, or anywhere once the player has broken it off.
        if (jumping() && c.textPending && (jumpBrokenOff || !mainTextRead(c))) {
            jumpState = 2;
            jumpEndedAtUnread = true;
            c.next = c.position;
            c.running = false;
            return;
        }
        c.run();
    }
}

// The states a jump goes through at its end, from 2 on, in 0x4bb800. They are numbered as in script_frame.cpp, where one more lies
// between the third and what is 4 in the exe. True: the frame goes on.
bool Script::earlyEndJump() {
    Context& c = mainContext;
    Screen& screen = engine_.screen();
    Dialog& dialog = engine_.dialog();
    SoundPlayer& sound = *engine_.sound;
    ScriptSounds& sounds = engine_.scriptSounds();

    if (jumpState == 2) {
        // Effects that were to play once and stay, and that the jump has replaced.
        for (int i = 0; i < kKeptEffects; ++i) {
            const auto n = static_cast<size_t>(i);
            if (sound.effect(i).busy() && c.sounds.effects[n].mode != 4 && beforeJump.sounds.effects[n].mode == 4) {
                sound.effect(i).stop(0);
            }
        }
        jumpBrokenOff = false;
        if (sound.music().starting() || screen.busy()) return false;
        engine_.loader->cancel();
        ++jumpState;
        return false;
    }
    if (jumpState == 3) {
        if (engine_.loader->emptying()) return false;
        for (int group = 0; group < c.records.form().groups; ++group) {
            for (int index = 0; index < screen.perGroup(); ++index) {
                const uint16_t picture = c.records.picture(group, index).picture;
                if (picture != 0) screen.askForPicture(picture);
            }
        }
        jumpState = 5;
    }
    if (jumpState == 5) {
        const SelectWin& select = engine_.selectWin();
        if (live(select) && select.holdsJumpEnd) return false;
        if (!showRecords(true)) return false;
        engine_.tasks->forEach([](Task& task) { task.onStateRestored(); });
        commands_.draw(c, 0, 0, -1, -1, -1, -1, false);
        ++jumpState;
        return false;
    }
    if (jumpState == 6) {
        if (screen.busy()) return false;
        startReadingAhead(false);
        jumpState = 7;
    }
    if (jumpState == 7) {
        if (!jumpEndedAtUnread) {
            dialog.end();
        } else {
            dialog.shadeAtOnce(engine_.style->pageShade);
            dialog.ask(Dialog::kButton, dialog.fixedText(FixedText::JumpStopped), -1, 0);
        }
        sounds.musicAfterJump();
        engine_.clock->countNextAsOne();
        jumpState = -1;
    }
    if (jumpState == -1) {
        if (live(dialog) && engine_.clock->counter() - dialog.openedAt > kDialogStands) {
            if (dialog.phase() == Phase::Open) {
                dialog.end();
            } else if (dialog.phase() == Phase::Run) {
                dialog.beginClose();
            }
        }
        if (live(dialog)) return false;
        jumpEndedAtUnread = false;
        jumpState = -2;
        jumpTexts = 0;
        c.next = c.position;
        engine_.messageWin().quiet = false;
        Image& face = screen.picture(screen.facesGroup(), 0);
        face.init();
        face.asked.init = false;
        jumpJustEnded = true;
    }
    return jumpState <= 1;
}

// 0x4bb800.
void Script::earlyFrame() {
    Context& c = mainContext;
    MessageWin& win = engine_.messageWin();
    Screen& screen = engine_.screen();
    SoundPlayer& sound = *engine_.sound;
    ScriptSounds& sounds = engine_.scriptSounds();
    const FrameClock& clock = *engine_.clock;
    const Keys& keys = engine_.input->keys;
    const auto signOff = [&] { fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules); };  // 0x42f120
    const auto waitOn = [&] { waiting = 1; };

    if (!scriptWaits) return;
    if (live(engine_.systemMenu()) || live(engine_.messageLog())) return;
    ranCommands = false;
    waitedBefore = waiting != 0;
    waiting = 0;
    if (engine_.loader->urgentWaiting()) {
        if (jumpJustEnded) {
            win.startsScript = true;
            marks.mayBeSaved = 0;
        }
        return signOff();
    }
    jumpJustEnded = false;
    if (placeToFind) {
        if (!findPlace(c)) return signOff();
        placeToFind = false;
    }
    if (!jumping() && (soundsLoading(sound) || engine_.loader->emptying())) return signOff();

    // ---- after a state was put back
    if (rebuildStep != 0) {
        if (!engine_.tasks->scriptMayGoOn()) return signOff();
        if (rebuildStep == 1) {
            if (live(engine_.movie())) return;
            if (!showRecords(true)) return signOff();
            commands_.draw(c, 0, 0, -1, -1, -1, -1, false);
            ++rebuildStep;
        }
        if (rebuildStep == 2) {
            if (screen.busy()) {
                if (restoringOrLoaded()) win.textsOff();
                return signOff();
            }
            ++rebuildStep;
        }
        if (rebuildStep == 3) {
            signOff();
            // The music of a save waits until the old one has faded out.
            if (!(fromSave && sound.music().allFadingOut())) {
                sounds.keepMusic(false, true, 0);
                rebuildStep = 0;
            }
        }
    }

    // ---- the jump
    if (engine_.loader->emptying()) return;
    if (jumpState != 0 && jumpState != -2) {
        marks.skipKeyHeld = false;
        if (jumpState != 1 && !earlyEndJump()) return;
    }
    if (!jumping()) {
        // ---- the sounds the records name
        bool there = true;
        for (int i = 0; i < kKeptEffects; ++i) {
            const SoundRecord& record = c.sounds.effects[static_cast<size_t>(i)];
            if (record.id != 0 && keepsSounding(record) && !sound.effect(i).load(record.id)) there = false;
        }
        if (!there) {
            if (restoringOrLoaded()) win.textsOff();
            return signOff();
        }
        if (sounds.keepEffects(fromSave)) return signOff();
    }
    if (jumpState == -2) jumpState = 0;
    ranCommands = true;
    if (waitForReadAhead) {
        if (readAhead.notAtEnd) return signOff();
        waitForReadAhead = false;
    }

    if (!c.started) return;
    if (!jumping()) {
        if (!engine_.tasks->scriptMayGoOn(&screen)) return;
        if (win.window.fadesOut()) return waitOn();
        Fader<int>& black = engine_.app().blackUnderMenus();
        black.look(engine_.motion, engine_.motionRules);
        if (black.busy() || screen.holdsScript != 0) return;

        // ---- the waits
        ScriptWaits& w = c.waits;
        if (w.frames != 0.0 || w.time != 0) {
            if (engine_.tasks->anyTask(TaskRule::HoldsScene)) return;
            const bool goesOn = keys.isPressedAlone(Action::GoOn) || keys.isPressedAlone(Action::NextWholeMessage) ||
                                engine_.input->pointers.tapped(0) || restoringOrLoaded() ||
                                (keys.isHeld(Action::RewindWhileHeld) && clock.counter() - win.rewindSince > kHeldRewindAfter) ||
                                mayShorten();
            if (goesOn) {
                w.frames = 0.0;
                w.time = 0;
                if (w.countMode == 1 && sound.music().allFadingOut()) sound.music().stop(0);
                w.countMode = 0;
                return;
            }
        }
        if (live(engine_.logVoice()) ? marks.lineMayBeSkipped && mayShorten() : mayShorten()) {
            if (w.frames != 0.0) w.frames = 1.0;
            w.time = 0;
        }
        if (c.notAtEnd) {
            if (w.frames > 0.0) {
                w.frames -= clock.units();
                if (w.frames < 0.0) w.frames = 0.0;
                w.countMode = 0;  // already after the first frame of the wait (exe slip)
                return waitOn();
            }
            // (The time stays set; it is over from then on.)
            if (w.time > 0 && clock.now() < static_cast<double>(w.timeBegan + w.time)) return;
        }
        if (w.untilEffectsEnd) {
            for (int i = 0; i < SoundPlayer::kEffects; ++i) {
                if (sound.effect(i).busy()) return;
            }
            w.untilEffectsEnd = false;
        }
        if (sounds.waitForOnce() || win.holdsScript != 0) return waitOn();
    }

    // ---- the commands. A dialog or a question of the window holds up all of them, whether they have a text or not.
    if (win.question != MessageWin::kNoQuestion || (!win.marks.cont && win.quiet) || dialogStops()) return;
    if (waitForScreen) {
        if (screen.busy()) return;
        waitForScreen = false;
    }
    if (!c.notAtEnd) return;
    win.rule(TaskRule::NoSaving) = false;
    if (c.position == -1) c.position = 0;
    if (c.next == -1) c.next = 0;
    // (Before a WAIT the texts of a finished message go here in a game whose 0xf5e900 isn't 0: 0x513c40 leaves it 0.)
    if (jumping() || win.quiet) {
        runCommands();
    } else {
        fiber.run();
    }
    if (nextNumber == -2) {
        nextNumber = nextScript = -1;
        return;
    }
    if (jumping() || win.quiet || !c.started || nextNumber == -3 || win.holdsScript != 0) return;
    findNextText();
}

}  // namespace nyan::luca
