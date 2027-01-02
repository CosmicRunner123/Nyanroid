#pragma once

// Lines without the message window (class task::cLogVoice, Kanon.exe vtable from 0x1401b9b10, object 0x1410ebe50): a voice
// over the pictures, or a text that only goes into the log. The script's LOG_BEGIN opens the task, LOG_END says how long
// the line stays, and the task lets the script go on. It also has the keys meanwhile that the message window has else.

#include <cstdint>

#include "nyan/luca/services.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/scene_stage.hpp"

namespace nyan::luca {

class ScriptSounds;  // sound_player.hpp
class ScriptVm;      // script_vm.hpp

// What it needs of the script and of the menus. As in SceneStage every method is one thing of the exe; addresses are
// Kanon.exe's.
class LogVoiceStage : public SceneStage {
public:
    virtual ScriptVm& context() = 0;    // the main one, 0x1414d1db8
    virtual ScriptVm& lookAhead() = 0;  // 0x1414d8e98
    virtual ScriptSounds& sounds() = 0;
    virtual Task& screen() = 0;    // Screen, 0x1412aa1a0
    virtual Task& saveLoad() = 0;  // SaveLoad, 0x141101b60

    // ---- how the script runs
    virtual int replayState() = 0;  // 0x1414e0010: 1 to 5 = it runs through without showing anything, above 0 = quietly
    virtual bool loading() = 0;     // 0x141119778
    virtual bool finishing() = 0;   // 0x140bf6818 or 0x140583b10 isn't 0: the player wants the lines to be over
    virtual bool finishesText() { return false; }  // only the second of them
    virtual void stopFinishing() = 0;       // both = 0
    // "Show the next message whole": 0x14008bdc0(1), which tells all tasks onSkipAsked().
    virtual void askNextWhole() = 0;
    virtual void stopNextWhole() = 0;       // LITBUS_WIN32.exe 0x8bbf68 = 0
    virtual void decide(bool on) = 0;       // 0x140593b3c
    // Lines that haven't been read end skipping: 0x140095c80, then 0x14008bdc0 and 0x140583b10 with what 0x140bf6818 was.
    virtual void endSkipping() = 0;
    virtual bool lineMayBeSkipped() = 0;    // 0x140583aaf
    virtual bool autoMode() = 0;            // 0x140583b08
    virtual void scriptWaits() = 0;         // 0x1414dffe8 = 1: it waits for time or sound
    // The script's line is over, it runs on: 0x140201b00.
    virtual void goOnAfterLine() = 0;

    // ---- the line and the ways back
    virtual void prepareState() = 0;     // 0x140201d00: what the tasks keep in a save
    virtual void pushHistory() = 0;      // 0x140202af0
    virtual void endMessageBlock() = 0;  // 0x1401a1270
    virtual void nextTextPlace() = 0;    // ctx+0x1ca8 + 1, at most 15, unless ctx+0xb47
    virtual void markLogTexts() = 0;     // the texts ctx+0x24fc and +0x24f8 count as read (0x14015a9d0), and both = -1
    virtual void forgetVoiceToRepeat() = 0;  // ctx+0x2478 = 0
    virtual void noteInput() = 0;            // 0x140f396a0 = now: Script::noteInput()
    virtual void clearLineTimes() = 0;       // 0x1414dffec, f0 = -1
    virtual bool atFirstTextPlace() { return true; }  // ctx+0x1ca8 is 0
    virtual int lettersOfLine() = 0;  // of the text as it is laid out in the task's width: 0x140162440, 0x1401634b0
    virtual void clearWindowTexts() = 0;     // the three of MessageWin, 0x140162c90 for 0x1411186d0 on
    virtual void endRestore() = 0;           // 0x1402068c0
    // A quick jump arrives here: 0x1414db448 = 0, the dialog and the loader stop, the copy for menus is set up from the
    // main context. In 0x1401ba450. False if there was none.
    virtual bool endQuickJump() = 0;

    // The player may skip during this frame though no window shows a line: KOUSAI_TOSHI.exe 0x1412d3e11 = 1.
    virtual void maySkipThisFrame() {}

    // ---- the picture
    virtual bool picturesPending() = 0;  // changes that aren't drawn yet, 0x1401f1030
    virtual bool picturesMove() = 0;     // 0x1401ef830(screen, -1, -1, 0)
    virtual bool windowHidden() = 0;     // 0x140593b2c
    virtual void readyGoOnSign() = 0;    // 0x140353570
    virtual void drawGoOnSign() = 0;     // where the line is, 0x1401bb170

    // ---- menus and keys, as in the message window
    // What the question in front of the window is about: 0x14111977c, 3 = back to the last choice.
    virtual int windowQuestion() = 0;
    virtual void endWindowQuestion() = 0;  // = 0
    virtual bool jumpBack() = 0;           // 0x140208cb0
    virtual bool takeMenuWish() = 0;       // CARTAGRA.exe 0x141234cf1: a double click asks for the system menu; = 0 then
    virtual void openManual() = 0;         // 0x1410f1fa0
    // 0x140033130, which keeps `withKey` in 0x140be38c8: false after a flick and the pad's Y.
    virtual void openLog(bool withKey) = 0;
    virtual void quickSave() = 0;          // 0x1401e1f20
    virtual void refuseQuickLoad() = 0;    // CARTAGRA.exe 0x1402141f0(dialog, 9, 0x1410e6540)
    virtual bool mayRewind() = 0;          // 0x140095c10
    virtual void rewind() = 0;             // one line back, 0x140204610(script, 0)
    virtual double sinceRewind() = 0;      // now - 0x141119788
    virtual bool rewindMode() = 0;         // 0x140593b50
    // CARTAGRA.exe: a swipe goes back (0x14125b5b0, 0x14030a970).
    virtual bool rewindSwipe() = 0;
    // CARTAGRA.exe: the time for the next step of the fastest rewinding has come (0x14125b5b8 >= 0x14021b0f0), and its clock
    // = 0 after a step.
    virtual bool fastestRewindDue() = 0;
    virtual void restartRewindClock() = 0;
};

struct LogVoiceRules {
    // Going back by a swipe holds the line as its voice does. CARTAGRA.exe, LUNARiA.exe, AIR.exe.
    bool rewindSwipeHolds = false;
    // The key for the fastest rewinding works. The same three.
    bool fastestRewind = false;
    // The menus' keys follow the tasks' rules and the script's variables (CARTAGRA.exe 0x14021baf0).
    bool menusAsk = false;
    // KOUSAI_TOSHI.exe 0x1401fee10, 0x1401ff150, 0x1401ff840: a line that goes on is one as any other, which the script waits for, and it
    // takes the block's next text; the history gets those with the mark "finish". What the player does while the pictures of a line
    // that was to be over are still moving counts.
    bool linesGoOn = false;
    // planetarian_SnowGlobe.exe 0x1401c51a0: the system menu is refused with the quick saves (26005) instead of by its own variable, and a
    // double click never asks for it.
    bool menuWithQuickSaves = false;
    // LITBUS_WIN32.exe 0x49c790: the line waits for the voice alone, no time of the voice's own is added to the script's gap, which
    // is another variable; neither help nor quick load, and the wheel opens log and menu if it turns pages.
    bool early = false;
};
LogVoiceRules logVoiceRulesFor(LucaGame game);

class LogVoice : public Task {
public:
    explicit LogVoice(Services& services);

    // The marks of a text's operands (+0xe30 to e34): LOG_BEGIN sets them.
    struct Marks {
        bool undo = true;
        bool wait = true;
        bool goesOn = false;  // the text belongs to a message that is still on the screen
        bool finish = true;
        bool log = false;
    };
    Marks marks;

    // ---- the script's commands
    // LOG_BEGIN, after its texts and marks. `endsAtOnce`: LOG_END with a mode below 0 is the next command; `tasksBetween`:
    // TASK commands stand between. Kanon.exe 0x1401b9b60, CARTAGRA.exe 0x14021b290, LUNARiA.exe 0x1401b6b00, AIR.exe
    // 0x1401be780. From the script's fiber.
    void begin(int voice, bool endsAtOnce, bool tasksBetween);
    // Before it: plays the line's voice, or keeps it until the save menu is closed. Returns the channel.
    // Kanon.exe 0x1401bb300 with ScriptSounds::logVoice().
    int play(int channel, int voice);
    // LOG_BREAK: the script goes on by itself no more. Kanon.exe 0x1401b9d00, CARTAGRA.exe 0x14021b440.
    void breakRun();
    // LOG_BREAK waits for this: the voice is still to come (+0xe39).
    bool voiceToCome() const { return playLater_; }
    // LOG_END. mode 0: over after `least`; 1: with the voice; 2, 3: when the player goes on, 3 with a sign for it; below 0: 0,
    // and the voice sounds on. least, rest: ms, since the beginning and after the voice; perLetter: ms, 0 = as the options
    // say. Kanon.exe 0x1401b9d60, CARTAGRA.exe 0x14021b4a0, LUNARiA.exe 0x1401b6d00, AIR.exe 0x1401be990.
    void finish(int mode, int least, int perLetter, int rest);

    void beforeFibers() override;  // Kanon.exe 0x1401ba360
    bool heardWhilePicturesMove();  // KOUSAI_TOSHI.exe, in 0x1401fee10 and 0x1401ff840: true = no more waiting for them
    void main() override;          // Kanon.exe 0x1401ba450, CARTAGRA.exe 0x14021baf0, LUNARiA.exe 0x1401b73d0, AIR.exe 0x1401bf070
    void draw(DrawStep step) override;     // Kanon.exe 0x1401bb170
    void resetFields() override;           // Kanon.exe 0x1401bb2d0
    // 53: it ends when a state is put back; the scenario starts it again if it is to be there. Kanon.exe 0x1401b2410, CARTAGRA.exe
    // 0x140213530, LUNARiA.exe 0x1401af870, AIR.exe 0x1401b69f0.
    bool rebuild() override {
        end();
        return false;
    }
    void onJump() override { end(); }      // Kanon.exe 0x1401bb2f0

    // ---- wanted by others
    // The line is over because the script jumps away from it: as when the player goes on, but the script doesn't run on, and
    // the task ends. Written out where it is needed: LUNARiA.exe 0x1402f9d8e (ChapterSelect).
    void endForJump();
    // FFSTOP: +0xe38 = 0 (Kanon.exe 0x1410ecc88, in the cases 52 of the big switch).
    void forgetFinishing() { wasFinishing_ = false; }
    // 0x140593b28 = Options::baseWait * 15: written by SelectWin's START (Kanon.exe 0x1402120a0) | SelectWin.
    void setReadingTime(int frames) { readingTime_ = frames; }

    // Set by the engine before the first frame.
    LogVoiceStage* stage = nullptr;

    // LOG_END's reading time in frames, at least 1 (Kanon.exe 0x140593b28).
    int readingTime() const { return readingTime_; }

private:
    enum class Next { Wait, Over, Menus };

    double now() const;
    bool goOnPressed() const;    // action 1
    bool nextWholePressed() const;  // action 2
    bool scriptHasFocus() const;
    bool somethingGoesOn() const;  // Kanon.exe 0x1401bb0f0
    bool quiet() const { return stage->replayState() > 0 || stage->loading(); }
    bool runsThrough() const { return stage->replayState() >= 1 && stage->replayState() <= 5; }
    // One frame of the open line. False: it is over.
    bool frame();
    Next followVoice();
    bool playerGoesOn();
    void menus();
    void otherKeys();
    void leaveLine();
    // LITBUS_WIN32.exe's own: 0x49c600, 0x49c790.
    void earlyFinish(int mode);
    void earlyMain();
    bool earlyFrame();

    Services& services_;
    LogVoiceRules rules_;
    int state_ = 0;              // +0xdf8: 1 open, 2 the player has pressed something, 3 LOG_END has come
    double lastActive_ = 0.0;    // +0xe00: something was going on
    int mode_ = 0;               // +0xe08: 0 until LOG_END has come
    int voice_ = 0;              // +0xe0c
    int channel_ = 0;            // +0xe10
    int least_ = 0;              // +0xe14, frames
    int rest_ = 0;               // +0xe18
    double began_ = 0.0;         // +0xe20
    double voiceHeard_ = 0.0;    // +0xe28: last time the voice sounded
    bool keepsVoice_ = false;    // +0xe35
    bool endsAtOnce_ = false;    // +0xe36
    bool tasksBetween_ = false;  // +0xe37
    bool wasFinishing_ = false;  // +0xe38
    bool playLater_ = false;     // +0xe39
    int readingTime_ = 0;
};

}  // namespace nyan::luca
