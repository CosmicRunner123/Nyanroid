#include "nyan/luca/tasks/stage.hpp"

// SceneStage, LogVoiceStage and OptionsPage::Host by calling the tasks. Each method stands for one function or variable of the
// exe; the address is in the interface (tasks/scene_stage.hpp, tasks/log_voice.hpp, options_page.hpp). A method whose
// function has no port yet says so once in the log and does nothing: these are the TODOs marked "notYet" below, and
// private/docs/luca-trace/tasks-engine.md lists them.

#include <set>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/tasks/title_menu.hpp"

namespace nyan::luca {

namespace {

class Stage final : public LogVoiceStage {
public:
    explicit Stage(Engine& engine) : e(engine) {}

    // ==== SceneStage ====

    Fader<int>& black() override { return e.app().blackOver(); }
    Fader<int>& white() override { return e.app().whiteOver(); }
    Task& title() override { return e.titleMenu(); }
    Task& script() override { return e.script(); }
    Task& backToTitle() override { return e.backToTitle(); }
    Task& messageWindow() override { return e.messageWin(); }
    Task& systemMenu() override { return e.systemMenu(); }
    Task& dialog() override { return e.dialog(); }
    void retakeTitle() override { e.titleMenu().keepPicture(); }
    void chooseScript(FiberTask* page) override {
        TitleMenu& menu = e.titleMenu();
        menu.chosen = &e.script();
        if (page) menu.pageBehind = static_cast<Task*>(page);
        menu.step = 0;
    }
    FiberTask* pageBehind() override { return e.titleMenu().pageBehind; }
    void forgetMenuPlace() override { e.systemMenu().forgetPlace(); }

    // ---- the script
    void resetScript() override { ctx().reset(); }
    int32_t variable(int32_t number) override { return e.script().variable(number); }
    void setVariable(int32_t number, int32_t value) override { e.script().setVariable(number, value); }
    void startScript(std::string_view name, std::string_view label) override {
        Script& s = e.script();
        s.openingAsked = 0;
        const int number = e.scriptMachine().scripts().numberOf(name);
        if (number >= 0) {
            // ScriptLabels::find(): a label that isn't there gives the script's beginning. The table `_scr_label` is read
            // when it is first asked for (the exe: at its start, 0x140021f20's object).
            if (!labels_) {
                const std::optional<int> id = e.files->find(FileKind::Scripts, "_scr_label");
                labels_ = id ? std::make_unique<ScriptLabels>(e.files->read(FileKind::Scripts, *id)) : std::make_unique<ScriptLabels>();
            }
            s.startAt(number, labels_->find(number, label), false);
        }
        ctx().notAtEnd = false;
        s.look.copyLight(ctx());
        s.findNextText();
    }
    void letScriptRun() override { ctx().notAtEnd = true; }
    // fitted: which marks lie between 0x140583b10 and b17 and between 0x140593b34 and b50 is taken from RunMarks' addresses;
    // the function that does this (in BackToTitle and the pages) was not read again here.
    void stopRunning() override {
        Script& s = e.script();
        if (s.marks.runMode == RunMarks::kNextWhole) s.noteRunModeOver();
        s.marks.runMode = RunMarks::kNone;
        s.marks.autoMode = 0;
        s.marks.finishText = 0;
        s.marks.skipsAll = s.marks.skipAsked = s.marks.skipping = s.marks.alwaysSkips = false;
        s.marks.swipe = s.marks.goOnAnswer = s.marks.emptyTexts = 0;
        s.marks.skipKeyHeld = false;
        s.marks.rewindMode = 0;
        s.updateRunMarks();
    }
    void forbidSaving() override { e.script().marks.mayBeSaved = 0; }

    // ---- the picture
    void clearPicture(int picture) override { e.screen().showPicture(picture, 0); }
    int coveringPicture() override { return e.screen().coveringPicture(); }
    int startColour() override { return notYet("AIR.exe 0x14158ff34: the colour a scene begins with", 65001); }
    void setBackground(int) override { notYet("AIR.exe [0x141582770]+0x4c: the main context's background record"); }
    void initScene(int groups) override {
        ScriptCommands& commands = e.script().commands();
        commands.initPictures(ctx(), -1, 0);
        for (int group = 0; group < groups; ++group) commands.initPictures(ctx(), group, 0);
    }
    void resetLayers() override {
        for (int i = 0; i < 32; ++i) e.screen().layer(i).reset();
    }
    void commitScene() override { e.script().commands().draw(ctx(), 0, 0, -1, -1, -1, -1, false); }
    void resetPictures() override { notYet("Kanon.exe 0x140110610, 0x1401102d0 for every picture of the scene and their INIT marks"); }

    // ---- sounds
    void stopMusic(int frames) override { e.scriptSounds().stopMusic(frames, false); }
    void stopEffects() override { notYet("the 24 effects end and the main context's records (0x1414d29c8 on) are emptied"); }
    void playMusic(int number) override {
        if (number != 0) e.scriptSounds().playMusic(number, 2, 1.0f);
    }

    // ---- questions
    void ask(Question question) override {
        Dialog& d = e.dialog();
        const FixedText text = question == Question::ToTitle  ? FixedText::AskToTitle
                               : question == Question::ToPage ? FixedText::AskToPage
                                                              : FixedText::AskEndPlayback;
        d.shadeAtOnce(e.style->pageShade);
        d.ask(Dialog::kQuestion, d.fixedText(text));
    }
    int answer() override { return e.dialog().answer; }
    bool dialogLeaves() override { return e.dialog().leaving; }
    bool dialogListRuns() override { return notYet("the dialog's list +0x185, +0x186", false); }
    void keepDialog(bool on) override { e.dialog().staysAnswered = on; }
    void forgetWaysBack() override {
        Script& s = e.script();
        s.history.clear();
        s.undo.clear();
        s.jumpedBack = false;
        ctx().voice = 0;
        notYet("0x1414db440 and 0x1414dffcc = 0 (the script's marks beside the ways back)");
    }
    bool systemDataChanged() override { return !SystemData::same(e.app().systemDataBytes(), e.app().systemDataWritten()); }
    // The exe shows a box meanwhile (0x1401b3710(dialog, 6, 0x141035730)) and has SaveDataMan's thread write (0x1401e2450).
    // Here the file is written at once, so there is no meanwhile. TODO: SaveDataMan's function, once that task is written.
    void saveSystemData() override { e.app().writeSystemData(); }
    void wakeLists(FiberTask&) override { notYet("CARTAGRA.exe 0x140293990 for every list of the page"); }

    // ==== LogVoiceStage ====

    ScriptVm& context() override { return ctx(); }
    ScriptVm& lookAhead() override { return e.script().look; }
    ScriptSounds& sounds() override { return e.scriptSounds(); }
    Task& screen() override { return e.screen(); }
    Task& saveLoad() override { return e.saveLoad(); }

    int replayState() override { return e.script().jumpState; }
    bool loading() override { return e.messageWin().quiet; }
    bool finishing() override { return e.script().marks.runMode != 0 || e.script().marks.finishText != 0; }
    void stopFinishing() override { e.script().marks.runMode = 0, e.script().marks.finishText = 0; }
    void askNextWhole() override { e.script().setRunMode(RunMarks::kNextWhole); }
    void decide(bool on) override { e.script().marks.emptyTexts = on ? 1 : 0; }
    void endSkipping() override {
        Script& s = e.script();
        const int mode = s.marks.runMode;
        s.stopSkipping();
        s.setRunMode(mode);
        s.marks.finishText = mode;
    }
    bool lineMayBeSkipped() override { return e.script().marks.lineMayBeSkipped; }
    bool autoMode() override { return e.script().marks.autoMode != 0; }
    void scriptWaits() override { e.script().waiting = 1; }
    void goOnAfterLine() override { e.script().goOn(); }

    void prepareState() override { e.script().prepareState(); }
    void pushHistory() override { e.script().pushHistory(); }
    void endMessageBlock() override { ctx().endBlock(); }
    void nextTextPlace() override { notYet("ctx+0x1ca8 + 1, at most 15, unless ctx+0xb47"); }
    void markLogTexts() override {
        Context& c = ctx();
        ReadFlags& flags = e.scriptMachine().readFlags;
        if (c.logTextNumber >= 0) flags.mark(c.scriptNumber(), c.logTextNumber);
        if (c.olderText >= 0) flags.mark(c.scriptNumber(), c.olderText);
        c.logTextNumber = c.olderText = -1;
    }
    void forgetVoiceToRepeat() override { ctx().voice = 0; }
    void clearLineTimes() override { notYet("0x1414dffec, 0x1414dfff0 = -1"); }
    int lettersOfLine() override { return notYet("0x140162440, 0x1401634b0: the line laid out in the task's width", 0); }
    void clearWindowTexts() override { notYet("0x140162c90 for the message window's three texts (0x1411186d0 on)"); }
    void endRestore() override { e.script().endRestore(); }
    bool endQuickJump() override { return notYet("in 0x1401ba450: a quick jump arrives", false); }

    bool picturesPending() override { return e.screen().anythingPending(); }
    bool picturesMove() override { return e.screen().stillMoves(-1, -1, 0); }
    bool windowHidden() override { return e.images->lookingAtCg; }
    void readyGoOnSign() override { e.messageWin().readySign(); }
    void drawGoOnSign() override { notYet("0x1401bb170: the sign where the line is"); }

    int windowQuestion() override { return e.messageWin().question; }
    void endWindowQuestion() override { e.messageWin().question = 0; }
    bool jumpBack() override { return e.script().jumpBack(); }
    bool takeMenuWish() override { return notYet("CARTAGRA.exe 0x141234cf1: a double click asks for the system menu", false); }
    void openManual() override { notYet("0x1410f1fa0: the manual opens"); }
    void openLog(bool withKey) override { e.messageLog().open(withKey); }
    void quickSave() override { notYet("0x1401e1f20: SaveDataMan's quick save"); }
    void refuseQuickLoad() override { notYet("CARTAGRA.exe 0x1402141f0(dialog, 9, 0x1410e6540)"); }
    bool mayRewind() override { return e.script().mayGoBack(); }
    void rewind() override { e.script().goBack(false); }
    double sinceRewind() override { return e.clock->counter() - e.messageWin().rewindSince; }
    bool rewindMode() override { return e.script().marks.rewindMode != 0; }
    bool rewindSwipe() override { return notYet("CARTAGRA.exe 0x14125b5b0, 0x14030a970: a swipe goes back", false); }
    bool fastestRewindDue() override { return notYet("CARTAGRA.exe 0x14125b5b8 >= 0x14021b0f0", false); }
    void restartRewindClock() override { notYet("CARTAGRA.exe 0x14125b5b8 = 0"); }

private:
    Context& ctx() { return e.script().context(); }

    // TODO, one per caller: the exe's function or variable behind a method of the stage that has no port yet.
    void notYet(const char* what) {
        if (told_.insert(what).second) e.log(std::string("Luca System: not ported yet, left out: ") + what);
    }
    template <typename T>
    T notYet(const char* what, T answer) {
        notYet(what);
        return answer;
    }

    Engine& e;
    std::set<std::string> told_;
    std::unique_ptr<ScriptLabels> labels_;
};

// The settings' pages (options_page.hpp has the exe's addresses).
class OptionsHost final : public OptionsPage::Host {
public:
    explicit OptionsHost(Engine& engine) : e(engine) {}

    // The dialog 0x1410b69f0 with its text 0x141035930 over a dimmed screen (0x140032880), waited for (0x14024b790).
    bool askForDefaults() override {
        Dialog& d = e.dialog();
        d.shadeAtOnce(e.style->pageShade);
        d.ask(Dialog::kQuestion, d.fixedText(FixedText::AskDefaults));
        while (d.startedWithParents()) Fiber::yield();
        return d.answer == 1;
    }
    bool asks() override { return e.dialog().startedWithParents(); }  // 0x1400c5c20
    // Kanon.exe 0x1400f11b0, 0x1400f0e70 at 0x140046060: the box "please wait" (dialog 5 with 0x1410359b0) while the glyphs
    // are read, the shade 0x1405221a0 behind it.
    void changeFonts(bool first, bool second) override {
        Dialog& d = e.dialog();
        d.ask(Dialog::kNotice, d.fixedText(FixedText::ChangingFonts));
        if (first) e.fonts->requestFace(e.options->font, false);
        if (second) e.fonts->requestFace(e.options->secondFont, true);
        do Fiber::yield();
        while (!e.fonts->ready());
        if (first) e.fonts->setFace(e.options->font, false);
        if (second) e.fonts->setFace(e.options->secondFont, true);
        d.end();
    }
    // Dialog 9 with 0x141036e20 at 0x140045ff0. The sound device is the host's here: nothing else changes.
    void soundOutputChanged() override {
        Dialog& d = e.dialog();
        d.ask(Dialog::kButton, d.fixedText(FixedText::SoundOutputLater));
    }
    // The exe has one variable for both (0x140514d64); then every task makes its texts new (0x14015eef0).
    void languageChanged() override {
        e.fonts->setLanguage(e.options->language);
        e.tasks->languageChanged();
    }
    int languageAt(int index) override {
        const std::vector<Language> all = e.languages();
        return index >= 0 && static_cast<size_t>(index) < all.size() ? static_cast<int>(all[static_cast<size_t>(index)]) : e.options->language;
    }
    void settingsChanged() override { e.app().buildSettings(false); }  // 0x1402cead0(0)
    // TODO Kanon.exe 0x1402f2dd0 (sound.md 11.5): the menus' voices; ItemSelect::playVoice waits for the same function.
    void playMenuVoice(int, int) override {}
    // TODO Kanon.exe 0x140286cb0 (strength 1, 20 frames): the pads' vibration records are not ported (framework.md 8).
    void tryRumble() override { e.host->vibrate(0.0f); }
    // The table 0x140508140 behind 0x140093890: the settings of a new player.
    const Options& startValues() override {
        if (!start_) {
            start_ = std::make_unique<Options>(
                optionsRulesFor(e.game, static_cast<int>(e.app().voices().characters.size()), static_cast<int>(e.language)).defaults);
        }
        return *start_;
    }
    // TODO: the page's task with help (page +0x6680, ManualHelp) is not written yet.
    bool hasHelp() override { return false; }
    void openHelp(int) override {}
    const OptionsPage::Texts& hintTexts(int hint) override {
        if (hints_.empty()) {
            if (!e.exe || !identifyExe(*e.exe).knownBuild) fail("Luca System: the settings' hints can't be read from this build of the exe");
            // 0x141036330, 0x1410363b0, 0x141036430: the three that follow each other in the exe's table.
            for (const FixedText text : {FixedText::HintDefaults, FixedText::HintSampleVoice, FixedText::HintControls}) hints_.push_back(fixedText(*e.exe, text));
        }
        return hints_.at(static_cast<size_t>(hint));
    }
    bool hasManual() override { return e.findTask("task::Manual") != nullptr; }

private:
    Engine& e;
    std::unique_ptr<Options> start_;
    std::vector<OptionsPage::Texts> hints_;
};

}  // namespace

std::unique_ptr<LogVoiceStage> makeStage(Engine& engine) { return std::make_unique<Stage>(engine); }
std::unique_ptr<OptionsPage::Host> makeOptionsHost(Engine& engine) { return std::make_unique<OptionsHost>(engine); }

}  // namespace nyan::luca
