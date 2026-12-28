#include "nyan/luca/tasks/script.hpp"

// One frame of the scenario (class cScript): the end of a jump, the rebuild after a state was put back, the waits between two
// commands, and then the commands themselves, in a fiber of their own. Kanon.exe 0x1401f9560 to 0x1401fb960, 0x1401f70a0 and
// 0x14020a510; private/docs/luca-trace/script.md 13.3 to 13.5, tasks-script-frame.md has the table.
//
// The exe runs frame() inside the sound threads' critical section (0x141048358); here all of it is the engine's one thread.

#include "nyan/luca/engine.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/skipping.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/movie.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace {

bool is(int command, Op op) { return command == static_cast<int>(op); }

// 0x1400c5c20 of a task.
bool live(const FiberTask& task) { return task.startedWithParents(); }

constexpr double kJumpSliceMs = 62.0;       // Kanon.exe 0x1404a55b0, CARTAGRA.exe 0x140518280: a jump gives the frame back
constexpr int kJumpSliceCommands = 1000;
constexpr double kDialogStands = 120.0;     // 0x1404a55e8: frames the notice at a jump's end stays
constexpr double kHeldSkipEvery = 12.0;     // 0x1404a5530: frames
constexpr double kNoFramesLeft = 0.0002;    // 0x1404a5380: a count below this is over

// A cover over the screen goes at once, unless it still waits to rise. Written out in Kanon.exe 0x1401f96a0 for the faders
// 0x1405222c0 and 0x140522350: +0x70 = 0, +0x38 = 1, +0x30 = 0, +0x40 = 0. switchOff() clears two fields more, which stay
// here. (script_state.cpp has the same for 0x140522230.)
void coverOff(Fader<int>& cover) {
    if ((cover.state == Fader<int>::Rising && cover.delay != 0.0f) || cover.state == Fader<int>::Off) return;
    const float delay = cover.delay, edgeLength = cover.edgeLength;
    cover.switchOff();
    cover.delay = delay;
    cover.edgeLength = edgeLength;
}

// A sound was asked for and doesn't sound yet. Kanon.exe in 0x1401f96a0, over the list of all sounds (0x1410757b0, which every
// one joins in its constructor 0x140154c50), with the question of 0x140157f80 written out.
bool soundsLoading(SoundPlayer& sound) {
    if (sound.music().starting() || sound.system().starting() || sound.system2().starting()) return true;
    for (int i = 0; i < SoundPlayer::kEffects; ++i) {
        if (sound.effect(i).starting()) return true;
    }
    for (int i = 0; i < SoundPlayer::kVoices; ++i) {
        if (sound.voice(i).starting()) return true;
    }
    return sound.systemVoice(0).starting() || sound.systemVoice(1).starting();
}

bool keepsSounding(const SoundRecord& record) { return record.mode == 2 || record.mode == 4; }

}  // namespace

// Slot 1, Kanon.exe 0x1401f9560, CARTAGRA.exe 0x14025e590.
void Script::beforeFibers() {
    if (jumpState == 1) return;
    tellOthers();  // the window and the menus have looked at the input since the last time
    frame();
    tellOthers();
}

// Slot 15, Kanon.exe 0x1401f9600, CARTAGRA.exe 0x14025e630: a jump runs its commands after the other tasks.
void Script::afterFibers() {
    if (jumpState != 1) return;
    tellOthers();
    frame();
    tellOthers();
}

// The pictures of LITBUS_WIN32.exe ask whether the player hurries when they move, after all the tasks have run (0x4604e4, 0x437d52):
// a task may just have taken the marks back.
void Script::afterFibersAll() {
    if (rules().early) tellOthers();
}

// Kanon.exe 0x1401f5d00 (of the dialog 0x1410b69f0).
bool Script::dialogStops() {
    Dialog& dialog = engine_.dialog();
    return live(dialog) && dialog.kind != Dialog::kNotice && dialog.kind != Dialog::kNoticeDark;
}

// Slot 22, Kanon.exe 0x1401f70a0, CARTAGRA.exe 0x14025bff0: the skip key is held; when it is let go, skipping goes on until
// the next message begins.
void Script::frameStartSecond() {
    if (rules().early) return earlyFrameStartSecond();
    Context& c = mainContext;
    MessageWin& win = engine_.messageWin();
    Keys& keys = engine_.input->keys;
    const bool held = marks.skipKeyHeld;
    if (jumping()) return;
    marks.skipKeyHeld = false;
    if (((engine_.images->lookingAtCg && c.read(kVarRunsWhileHidden) == 0) || !live(*this)) && !win.runsDuring[1]) return;
    // CARTAGRA.exe 0x14025bff0 and AIR.exe 0x1401fce90 (not LUNARiA.exe 0x1401f4410) also want that nothing forbids skipping.
    const bool allowed = !rules().forbiddenSkipStopsCtrl ||
                         (!engine_.tasks->anyTask(TaskRule::NoSkipping) && c.read(kVarNoSkipping) == 0);
    if (allowed && ((marks.skipping && marks.lineMayBeSkipped) || keys.isHeld(Action::SkipWhileHeld) || keys.isHeld(bit(Key::Ctrl))) &&
        !keys.isHeld(Action::RewindWhileHeld) && marks.swipe == 0) {
        if (engine_.motion.skipKeyOff) return;  // 0x141075710, 0x141075711
        marks.skipKeyHeld = true;
        return;
    }
    if (!held || !c.notAtEnd || !c.started || !marks.lineMayBeSkipped) return;

    // The key has just been let go: what comes next?
    look.copyLight(c);
    look.next = look.position;
    int command = look.fetch();
    for (;;) {
        if (is(command, Op::END) || command == ScriptInstruction::kEnd) return;
        if (!look.runOwn()) {
            command = look.command();
            if (is(command, Op::MESSAGE)) break;
            if (is(command, Op::LOG_END)) break;
            if (!is(command, Op::LOG_BEGIN)) return;
            // A line that is only logged: one that ends with -1 right away doesn't count.
            const int32_t position = look.position;
            if (!is(look.fetch(), Op::LOG_END)) {
                look.position = position;
                break;
            }
            if (look.operands().i16() != -1) break;
        }
        command = look.fetch();
    }
    if (marks.runMode != RunMarks::kNone || c.read(kVarNoSkipping) == 0) marks.runMode = RunMarks::kUntilMessage;
}

// Kanon.exe 0x14020a510, CARTAGRA.exe 0x140270160: the body of the fiber at +0xdf8.
void Script::commandFiber() {
    while (mainContext.notAtEnd) {
        runCommands();
        Fiber::yield();
    }
}

// Kanon.exe 0x1401fb4b0, CARTAGRA.exe 0x140260420.
void Script::runCommands() {
    if (rules().early) return earlyRunCommands();
    Context& c = mainContext;
    MessageWin& win = engine_.messageWin();
    TimeSource& time = engine_.clock->time();
    c.running = true;
    const double began = time.milliseconds();
    int count = 0;
    while (c.running && c.notAtEnd && c.started) {
        if (jumping()) {
            if (++count >= kJumpSliceCommands) {
                count = 0;
                if (kJumpSliceMs <= time.milliseconds() - began) return;
            }
        } else {
            if (engine_.loader->emptying()) return;
            // A command with a text number doesn't begin while a question is open or the window has something to end.
            if (c.nextTextNumber() >= 0 && c.read(kVarRunsBehindDialogs) == 0 &&
                ((dialogStops() && !live(engine_.saveLoad())) || win.question != MessageWin::kNoQuestion ||
                 (!win.marks.cont && win.quiet))) {
                c.running = false;
                return;
            }
        }
        const int32_t number = c.textNumber;
        const int script = c.scriptNumber();
        c.running = true;
        c.fetch();
        if (watched) watched(c);
        if (c.textNumber != number || c.scriptNumber() != script) {
            lastScript = c.scriptNumber();
            lastNumber = c.textNumber;
        }
        // A jump ends at the first text that was not read, or anywhere once the player has broken it off.
        if (jumping() && c.textPending && c.canStopJump &&
            (jumpBrokenOff ||
             (!mainTextRead(c) && c.read(kVarRunsBehindDialogs) == 0))) {
            const int kind = c.textNumber >> 14 & 3;
            const Style& style = *engine_.style;
            if (c.textNumber < 0 || (kind == 3 ? !style.backAtKind3 : kind == 2 ? !style.backAtKind2 : true)) {
                c.next = c.position;
                jumpState = 2;
                jumpEndedAtUnread = true;
                c.running = false;
                return;
            }
        }
        if (!fromSave) openingFade = 0;
        c.run();
        // (The exe prints a line for its developers when the context's +0x14c is set: 0x14002beb0.)
        if (jumping()) {
            // A command that waits for a sound's channel is run again and again until the jump's 62 ms are over. Nothing happens to
            // the channel before the next frame here, so the frame is given back at once.
            const bool again = !c.running && c.next == c.position;
            c.running = c.notAtEnd = true;
            if (again) return;
        }
    }
}

// The jump's states from 2 on (Kanon.exe 0x1401f96a0, the first part). True: the frame goes on.
bool Script::endJump() {
    Context& c = mainContext;
    Screen& screen = engine_.screen();
    Dialog& dialog = engine_.dialog();
    SoundPlayer& sound = *engine_.sound;

    if (jumpState == 2) {
        // Sounds that were to play once and stay, and that the jump has replaced.
        for (int i = 0; i < 16; ++i) {
            const size_t n = static_cast<size_t>(i);
            if (sound.effect(i).busy() && c.sounds.effects[n].mode != 4 && beforeJump.sounds.effects[n].mode == 4) {
                sound.effect(i).stop(0);
            }
        }
        jumpBrokenOff = false;
        if (screen.busy()) return false;
        engine_.loader->cancel();
        ++jumpState;
        return false;
    }
    if (jumpState == 3) {
        if (engine_.loader->emptying()) return false;
        const int groups = c.records.form().groups;
        for (int group = 0; group < groups; ++group) {
            for (int index = 0; index < engine_.screen().perGroup(); ++index) {
                const uint16_t picture = c.records.picture(group, index).picture;
                if (picture != 0) screen.askForPicture(picture);
            }
        }
        ++jumpState;
    }
    if (jumpState == 4) jumpState = 5;
    if (jumpState == 5) {
        SelectWin& select = engine_.selectWin();
        if (live(select) && select.holdsJumpEnd) return false;
        c.records.takeScales();
        if (!showRecords(true)) return false;
        const auto tellTasks = [&] { engine_.tasks->forEach([](Task& task) { task.onStateRestored(); }); };
        if (rules().tasksFirstAfterJump) tellTasks();
        commands_.draw(c, 0, 0, -1, -1, -1, -1, false);
        ++jumpState;
        if (!rules().tasksFirstAfterJump) tellTasks();
        return false;
    }
    if (jumpState == 6) {
        if (screen.busy()) return false;
        jumpState = 7;
        engine_.clock->countNextAsOne();
        startReadingAhead(false);
    }
    if (jumpState == 7) {
        // Does the script go on by itself behind this place?
        look = c;
        while (look.started) {
            look.fetch();
            if (!look.runOwn()) break;
        }
        if (!jumpEndedAtUnread || !look.started || (engine_.style->value2616 && is(c.command(), Op::JUMPPOINT))) {
            dialog.end();
        } else {
            if (live(dialog)) return true;  // the state stays 7 until the jump's own dialog is gone
            dialog.shadeAtOnce(engine_.style->pageShade);
            dialog.ask(Dialog::kButton, dialog.fixedText(FixedText::JumpStopped), -1, 0);
        }
        engine_.scriptSounds().musicAfterJump();
        engine_.clock->countNextAsOne();
        jumpState = -1;
    }
    if (jumpState == -1) {
        if (engine_.clock->counter() - dialog.openedAt > kDialogStands && live(dialog)) {
            if (dialog.phase() == Phase::Open) {
                dialog.end();
            } else if (dialog.phase() == Phase::Run) {
                dialog.beginClose();
            }
        }
        if (live(dialog)) return false;
        jumpState = -2;
        jumpTexts = 0;
        jumpEndedAtUnread = false;
        c.next = c.position;
        c.waits.frames = 0.0;
        c.waits.pictureFrames = 0.0;
        engine_.messageWin().quiet = false;
        // The first face (0x1413c0710): gone, and not asked to begin anew.
        Image& face = screen.picture(screen.facesGroup(), 0);
        face.init();
        face.asked.init = false;
        coverOff(engine_.app().blackOver());
        coverOff(engine_.app().whiteOver());
        marks.windowBusy = 0;
        jumpJustEnded = true;
        jumpsLeft = 0;
    }
    return jumpState <= 1;
}

// Kanon.exe 0x1401f96a0, CARTAGRA.exe 0x14025e6d0, LUNARiA.exe 0x1401f68a0, AIR.exe 0x1401ff430.
void Script::frame() {
    if (rules().early) return earlyFrame();
    Context& c = mainContext;
    MessageWin& win = engine_.messageWin();
    Screen& screen = engine_.screen();
    SoundPlayer& sound = *engine_.sound;
    ScriptSounds& sounds = engine_.scriptSounds();
    FrameClock& clock = *engine_.clock;
    Keys& keys = engine_.input->keys;
    Pointers& pointers = engine_.input->pointers;

    // 0x140095ce0: the sign that waits for the player goes.
    const auto signOff = [&] { fadeWaitingSign(engine_.app().waitingSign(), engine_.motionRules); };
    const auto stillLoading = [&] {
        if (rebuildStep == 0) signOff();
    };

    if (!scriptWaits) return;  // +0xdad: MAIN has let the commands run
    if (live(engine_.systemMenu()) || live(engine_.messageLog()) || !c.started) return;
    if (engine_.images->lookingAtCg && c.read(kVarRunsWhileHidden) == 0) return;
    if (live(engine_.saveDataMan())) return;

    ranCommands = false;
    waitedBefore = waiting != 0;
    waiting = 0;
    if (engine_.loader->urgentWaiting()) {
        if (jumpJustEnded) {
            win.startsScript = true;
            marks.mayBeSaved = 0;
        }
        return stillLoading();
    }
    jumpJustEnded = false;
    if (placeToFind) {
        if (!findPlace(c)) return stillLoading();
        placeToFind = false;
    }

    if (jumpState != 0 && jumpState != -2) {
        // (With the developers' launch flag 2 (0x141034f28) the decide and cancel keys break a jump off here: jumpBrokenOff = 1
        // and the dialog ends. Not ported: only that switch reaches it.)
        marks.skipKeyHeld = false;
        if (jumpState != 1 && !endJump()) return;
    }

    if (!jumping()) {
        if (soundsLoading(sound)) return stillLoading();
        if (engine_.loader->emptying()) return stillLoading();

        // ---- after a state was put back: the tasks, the screen, the music
        if (rebuildStep != 0) {
            clock.countNextAsOne();
            if (!engine_.tasks->scriptMayGoOn()) return;
            if (rebuildStep == 1) {
                if (engine_.tasks->rebuildUnfinished()) return;
                if (live(engine_.movie())) return;
                if (rules().rebuildWaitsForPictures && !askForPictures(c)) return;  // behind the tasks and the film in all three exes
                if (rules().rebuildWaitsForPictures ? screen.busy() : screen.opening()) {
                    screen.endOpening();
                    FiberTask* const current = engine_.tasks->current();
                    engine_.tasks->setCurrent(&screen);
                    screen.prepareDraw();
                    engine_.tasks->setCurrent(current);
                }
                if (!showRecords(true)) return signOff();
                commands_.draw(c, 0, 0, -1, -1, -1, -1, false);
                ++rebuildStep;
            }
            if (rebuildStep == 2) {
                if (screen.busy()) {
                    if (!restoringOrLoaded()) return signOff();
                    if (rules().rebuildWaitsForPictures) {
                        // CARTAGRA.exe, LUNARiA.exe, AIR.exe: the change ends whatever it is.
                        screen.endOpening();
                        screen.runNested();
                        if (screen.busy()) return signOff();
                    } else {
                        if (screen.opening()) screen.endNow = true;
                        screen.runNested();
                        if (screen.opening()) return signOff();
                    }
                }
                screen.endNow = false;
                ++rebuildStep;
            }
            if (rebuildStep == 3) {
                signOff();
                if (!sounds.keepMusic(rebuildsFromSave, restoredFromLog, beforeRestore.sounds.music.id)) {
                    rebuildStep = 0;
                    showsFacesAgain = false;
                    restoredAt = clock.counter();
                    coverOff(engine_.app().blackOver());
                    coverOff(engine_.app().whiteOver());
                }
            }
        }
        if (showsFacesAgain) {
            if (!showRecords(false)) return signOff();
            showsFacesAgain = false;
        }

        // ---- a script has begun: its jump point
        if ((c.read(kVarJumpGoal) & 2) != 0 && c.read(kVarJumpPointDue) == 1) {
            const bool back = jumpedBack;
            if (back) {
                c.undoPending = 0;
                endJumpBack();
            }
            const bool mayGo = !back && jumpState < 1 && !win.quiet && jumpsLeft != 0;
            if (!engine_.style->value2611) {
                if (mayGo) startJump(jumpsLeft);
            } else {
                look.copyLight(c);
                do {
                    if (!look.started) break;
                    look.fetch();
                } while (is(look.command(), Op::CHAR_VOLUME));
                if (is(look.command(), Op::JUMPPOINT)) {
                    if (mayGo) startJump(jumpsLeft + 1);
                } else {
                    c.jumpPointKind = 2;
                    keepUndoState();
                    if (mayGo) startJump(jumpsLeft);
                }
                c.write(kVarJumpPointDue, 0);
            }
        }

        // ---- the sounds the records name
        bool soundsThere = !engine_.loader->emptying();
        if (soundsThere) {
            for (int i = 0; i < 16; ++i) {
                const SoundRecord& record = c.sounds.effects[static_cast<size_t>(i)];
                if (record.id != 0 && keepsSounding(record) && !sound.effect(i).load(record.id)) soundsThere = false;
            }
        }
        if (!soundsThere) {
            if (restoringOrLoaded()) {
                win.textsOff();
                return signOff();
            }
            return signOff();
        }
        if (sounds.keepEffects(rebuildsFromSave)) return signOff();

        // ---- a scope that may be skipped as a whole
        if (c.waits.skipScope && marks.scopeSkipped == 0) {
            if (mayShorten() || keys.isPressed(bit(Key::Decide)) || pointers.tapped(0)) marks.scopeSkipped = 1;
        }
        if (waitForReadAhead) {
            // (The exe also asks for the reader's +0x123, which nothing ever sets.)
            if (readAhead.notAtEnd) return signOff();
            waitForReadAhead = false;
        }
        if (!engine_.tasks->scriptMayGoOn(&screen)) return;
        if (win.window.fadesOut()) {
            if (restoringOrLoaded() && win.window.visible) {
                if (win.window.leavesAtEnd) {
                    win.window.drop();
                } else {
                    win.window.hide();
                }
            }
            waiting = 1;
            return;
        }
        Fader<int>& black = engine_.app().blackUnderMenus();
        black.look(engine_.motion, engine_.motionRules);
        if (black.busy()) return;  // 0x140025480
        if (screen.holdsScript != 0) return;

        // "Go on": the keys for it alone, a tap, a state that is being put back, the fastest skip held for 12 frames, or
        // the test for skipping that the wait wants.
        const auto wantsOn = [&](bool (Script::*skips)()) {
            if (keys.isPressedAlone(Action::GoOn) || keys.isPressedAlone(Action::NextWholeMessage)) return true;
            if (pointers.tapped(0)) return true;
            if (restoringOrLoaded()) return true;
            if (keys.isHeld(Action::FastestSkipWhileHeld) && clock.counter() - win.rewindSince > kHeldSkipEvery) return true;
            return (this->*skips)();
        };
        const bool forbidden = c.read(kVarNoSkipping) != 0;
        ScriptWaits& w = c.waits;
        SoundChannel& music = sound.music();

        // ---- the waits by count and by time may be ended by the player
        if ((w.frames != 0.0 || w.time != 0 || w.pictureFrames != 0.0) && !forbidden) {
            if (engine_.tasks->anyTask(TaskRule::HoldsScene)) return;  // 0x14015f130
            if (w.countMode >= 0 && hasFocus()) {
                bool ended = false;
                if (w.skipSwitch != 0 && marks.runMode == RunMarks::kNextWhole) {
                    // WAIT_BSKIP while the text runs on
                    if (wantsOn(&Script::maySkipScene)) {
                        w.frames = 0.0;
                        if (hasFocus() && (w.time == 0 ? w.countMode == 2 : w.timeMode == 0)) marks.emptyTexts = 1;
                        w.time = 0;
                        if (w.countMode == 1 && music.allFadingOut()) music.stop(0);
                        w.skipSwitch = 0;
                        ended = true;
                    }
                } else if (!win.textOnShow || !win.pageWaits()) {
                    if (wantsOn(&Script::mayShorten)) {
                        w.frames = 0.0;
                        if (hasFocus()) {
                            if (w.time == 0) {
                                if (w.countMode == 2 && marks.emptyTexts == 0) {
                                    marks.emptyTexts = 1;
                                    if (win.textOnShow && !win.marks.wait && win.marks.cont && win.signOnShow) marks.emptyTexts = 2;
                                }
                            } else if (w.timeMode == 0) {
                                marks.emptyTexts = 1;
                            }
                        }
                        w.time = 0;
                        if (w.countMode == 1) {
                            if (music.allFadingOut()) music.stop(0);
                            if (music.someFadingOut()) music.endCrossFade();
                        }
                        ended = true;
                    }
                }
                if (ended) {
                    w.countMode = 0;
                    if (w.pictureFrames != 0.0) waiting = 1;
                    w.pictureFrames = 0.0;
                    return;
                }
            }
        }

        // ---- SE_WAIT_COUNT
        bool wait = false;
        if (w.effectFrames > 0.0 && !forbidden) {
            if (engine_.tasks->anyTask(TaskRule::HoldsScene)) return;
            if (wantsOn(&Script::mayShorten)) w.effectFrames = 0.0;
            bool silent = true;
            if (w.effectChannel < 0) {
                for (int i = 0; i < SoundPlayer::kEffects; ++i) silent = silent && !sound.effect(i).busy();
            } else {
                silent = !sound.effect(w.effectChannel).busy();
            }
            if (silent) w.effectFrames = 0.0;
            if (c.notAtEnd) {
                w.effectFrames -= clock.units();
                if (w.effectFrames < 0.0) w.effectFrames = 0.0;
                waiting = 1;
                wait = true;
            }
        }

        if (w.countMode < 0) {
            // A wait that nothing shortens ends every kind of skipping.
            marks.skipKeyHeld = false;
            setRunMode(RunMarks::kNone);
            marks.fastestSkip = false;  // CARTAGRA.exe 0x1405b1d85; the others never set it
            marks.finishText = 0;
            marks.skipping = false;
            marks.skipAsked = false;
        } else if ((live(engine_.logVoice()) ? marks.lineMayBeSkipped && mayShorten() : mayShorten()) && !forbidden) {
            // While skipping a count is one frame long.
            if (w.frames != 0.0) w.frames = clock.unitsPerFrame();
            if (w.pictureFrames != 0.0) w.pictureFrames = clock.unitsPerFrame();
            w.time = 0;
        }
        if (c.notAtEnd) {
            if (w.frames > 0.0) {
                w.frames -= clock.units();
                if (w.frames < kNoFramesLeft) w.frames = 0.0;
                if (w.frames == 0.0) w.countMode = 0;
                wait = true;
            }
            if (w.pictureFrames > 0.0) {
                w.pictureFrames -= clock.units();
                if (w.pictureFrames < kNoFramesLeft) w.pictureFrames = 0.0;
                if (w.pictureFrames == 0.0) w.countMode = 0;
                waiting = 1;
                return;
            }
        }
        if (wait) return;

        // ---- WAIT_TIME, SE_WAIT, and the sounds that hold the script
        if (c.notAtEnd && w.time > 0) {
            if (clock.now() < static_cast<double>(w.timeBegan + w.time)) return;
            if (w.timeMode > 0) marks.emptyTexts = 0;
            w.time = 0;
            w.timeMode = -1;
        }
        if (w.untilEffectsEnd) {
            for (int i = 0; i < SoundPlayer::kEffects; ++i) {
                if (sound.effect(i).busy()) return;
            }
            w.untilEffectsEnd = false;
        }
        if (sounds.waitForOnce()) {
            waiting = 1;
            return;
        }
        if (win.holdsScript != 0) {
            waiting = 1;
            return;
        }

        // ---- what a command with a text number waits for
        const bool hasText = c.nextTextNumber() >= 0;
        if (c.read(kVarRunsBehindDialogs) == 0 && dialogStops() && hasText) return;
        if (waitForScreen) {
            if (screen.busy()) return;
            waitForScreen = false;
        }
        if (c.read(kVarRunsBehindDialogs) == 0 && (win.question != MessageWin::kNoQuestion || (!win.marks.cont && win.quiet)) &&
            hasText) {
            return;
        }
    }

    // ---- the commands
    if (jumpState == -2) jumpState = 0;
    if (screen.busy() && !screen.transition.running) return;  // 0x1414c9fd8
    ranCommands = true;
    if (!c.notAtEnd) return;
    win.rule(TaskRule::NoSaving) = false;  // 0x1411183f6
    if (c.position == -1) c.position = 0;
    if (c.next == -1) c.next = 0;
    if (jumpState < 1 && !win.quiet) {
        fiber.run();
    } else {
        runCommands();
    }
    if (nextNumber == -2) {
        nextNumber = nextScript = -1;
        return;
    }
    if (jumpState > 0 || win.quiet || !c.started || nextNumber == -3 || win.holdsScript != 0) return;
    findNextText();
}

}  // namespace nyan::luca
