#include "nyan/luca/tasks/stage.hpp"

// SceneStage, LogVoiceStage and OptionsPage::Host by calling the tasks. Each method stands for one function or variable of the
// exe; the address is in the interface (tasks/scene_stage.hpp, tasks/log_voice.hpp, options_page.hpp).

#include <cmath>
#include <string>

#include "nyan/common/error.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/font_store.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/rumble.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/system_data.hpp"
#include "nyan/luca/text_object.hpp"
#include "nyan/luca/tasks/app.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/log_voice.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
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
    int32_t variable(EngineVar variable) override { return e.script().variable(variable); }
    void setVariable(EngineVar variable, int32_t value) override { e.script().setVariable(variable, value); }
    void startScript(std::string_view name, std::string_view label) override {
        Script& s = e.script();
        s.openingAsked = 0;
        const int number = e.scriptMachine().scripts().numberOf(name);
        if (number >= 0) {
            // ScriptLabels::find(): a label that isn't there gives the script's beginning. The table `_scr_label` is read
            // when it is first asked for (the exe: at its start, 0x140021f20's object).
            if (!labels_) {
                const std::optional<int> id = e.files->find(FileKind::Scripts, "_scr_label");
                labels_ = id ? std::make_unique<ScriptLabels>(e.files->read(FileKind::Scripts, *id), e.scriptMachine().dialect().labelsFromFirst ? 1 : 0) : std::make_unique<ScriptLabels>();
            }
            s.startAt(number, labels_->find(number, label), false);
        }
        ctx().notAtEnd = false;
        s.look.copyLight(ctx());
        s.findNextText();
    }
    void letScriptRun() override { ctx().notAtEnd = true; }
    // In Kanon.exe 0x140021f20: 0x140095c80 written out. The auto mode (0x140583b08) stays.
    void stopRunning() override { e.script().stopSkipping(); }
    void forbidSaving() override { e.script().marks.mayBeSaved = 0; }

    // ---- the picture
    void clearPicture(int picture) override { e.screen().showPicture(picture, 0); }
    int coveringPicture() override { return e.screen().coveringPicture(); }
    int startColour() override { return e.script().startColour; }  // Kanon.exe 0x1414dffc4, AIR.exe 0x14158ff34
    // AIR.exe [0x141582770]+0x4c in 0x140305f1b: the first record of the main context's pictures, as Script's own loop
    // does it at the start of a scenario.
    void setBackground(int picture) override { ctx().records.picture(0, 0).picture = static_cast<uint16_t>(picture); }
    void initScene(int groups) override {
        ScriptCommands& commands = e.script().commands();
        commands.initPictures(ctx(), -1, -1);
        for (int group = 0; group < groups; ++group) commands.initPictures(ctx(), group, -1);
    }
    void resetLayers() override {
        for (int i = 0; i < 32; ++i) e.screen().layer(i).reset();
    }
    void commitScene() override { e.script().commands().draw(ctx(), 0, 0, -1, -1, -1, -1, false); }
    // In Kanon.exe 0x1401bb570 (CARTAGRA.exe 0x14021cdd0, LUNARiA.exe 0x1401b8530, AIR.exe 0x1401c01c0): the pictures of
    // the groups and the faces, which follow each other up to the extras (90 in Kanon.exe and CARTAGRA.exe, 100 in LUNARiA.exe
    // and AIR.exe); the extras and the old side stay. Each: 0x140110610, +0xf59 = 0, 0x1401102d0.
    void resetPictures() override {
        Screen& screen = e.screen();
        for (int group = 0; group <= screen.facesGroup(); ++group) {
            for (int i = 0; i < screen.perGroup(); ++i) {
                Image& image = screen.picture(group, i);
                image.init();
                image.asked.init = false;
                image.clearAsked();
            }
        }
    }

    // ---- sounds
    void stopMusic(int frames) override { e.scriptSounds().stopMusic(frames, false); }
    // In Kanon.exe 0x1401bb570: 0x1401558a0(effect, 0) for each of the 24, and of the main context's record (0x1414d29c8
    // on) the first eight bytes, the eight at +0x98 and the byte at +0xa8 = 0; CARTAGRA.exe +0x90 and +0xa0, its record
    // being 8 bytes shorter. The volume and endMs stay.
    void stopEffects() override {
        for (int i = 0; i < SoundPlayer::kEffects; ++i) {
            e.sound->effect(i).stop(0);
            SoundRecord& record = ctx().sounds.effects[static_cast<size_t>(i)];
            record.id = record.mode = 0;
            record.pan = 0;
            record.gain = 0;
            record.sounded = false;
        }
    }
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
    // 0x1410b89d5, 0x1410b89d6: the dialog's list (+0x1e60) between its start and its decision, or in an item's callback.
    bool dialogListRuns() override { return e.dialog().list.running || e.dialog().list.inCallback; }
    void keepDialog(bool on) override { e.dialog().staysAnswered = on; }
    void forgetWaysBack() override { e.script().forgetWaysBack(); }
    bool systemDataChanged() override { return e.saveDataMan().systemDataChanged(); }  // 0x1401e5010
    // In Kanon.exe 0x1401bb570 at its end: the box without a fade, then SaveDataMan's function for the caller's fiber.
    void saveSystemData() override {
        Dialog& d = e.dialog();
        // LITBUS_WIN32.exe 0x49d280 has other words for it, on a PC.
        d.ask(Dialog::kNoticeAtOnce, d.fixedText(e.game == LucaGame::LittleBusters ? FixedText::SystemDataSaving : FixedText::SystemDataSavingBox));
        e.saveDataMan().writeSystemData(false);
    }
    void wakeLists(FiberTask& page) override { wakePageLists(page); }

    // ==== LogVoiceStage ====

    ScriptVm& context() override { return ctx(); }
    ScriptVm& lookAhead() override { return e.script().look; }
    ScriptSounds& sounds() override { return e.scriptSounds(); }
    Task& screen() override { return e.screen(); }
    Task& saveLoad() override { return e.saveLoad(); }

    int replayState() override { return e.script().jumpState; }
    bool loading() override { return e.messageWin().quiet; }
    bool finishing() override { return e.script().marks.runMode != 0 || e.script().marks.finishText != 0; }
    bool finishesText() override { return e.script().marks.finishText != 0; }
    void stopFinishing() override { e.script().marks.runMode = 0, e.script().marks.finishText = 0; }
    void stopNextWhole() override { e.script().marks.runMode = RunMarks::kNone; }
    void askNextWhole() override { e.script().setRunMode(RunMarks::kNextWhole); }
    void decide(bool on) override { e.script().marks.emptyTexts = on ? 1 : 0; }
    void endSkipping() override {
        Script& s = e.script();
        // Whatever mode ran, the next message is to be whole (a truth value in the exes: Kanon.exe 0x1401ba450).
        const int mode = s.marks.runMode != RunMarks::kNone ? RunMarks::kNextWhole : RunMarks::kNone;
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
    // In Kanon.exe 0x1401ba450 at 0x1401bafb0 on: the block's next text, unless the last message had the mark "finish"
    // (ctx+0xb47, the fourth of 0x1401b03b0's marks) or the block is full.
    void nextTextPlace() override {
        Context& c = ctx();
        if (!c.marks.finish && c.shown.index + 1 < ShownBlock::kTexts) ++c.shown.index;
    }
    void markLogTexts() override {
        Context& c = ctx();
        ReadFlags& flags = e.scriptMachine().readFlags;
        if (c.logTextNumber >= 0) flags.mark(c.scriptNumber(), c.logTextNumber);
        if (c.olderText >= 0) flags.mark(c.scriptNumber(), c.olderText);
        c.logTextNumber = c.olderText = -1;
    }
    void forgetVoiceToRepeat() override { ctx().voice = 0; }
    void noteInput() override { e.script().noteInput(); }
    // 0x1414dffec, 0x1414dfff0 (the script's +0xf09c, +0xf0a0) = -1: no text was seen last.
    void clearLineTimes() override { e.script().lastNumber = e.script().lastScript = -1; }
    bool atFirstTextPlace() override { return ctx().shown.index == 0; }
    void maySkipThisFrame() override { e.messageWin().runsDuring[1] = true; }
    // In Kanon.exe 0x1401b9d60: the task's own text (+0xe40) gets a box of the task's width (+0xc70) for 16 lines, the
    // block's text on show in the language in use is laid out in it (0x1401634b0 with -1), the lines' characters without
    // ruby (line +2) are added up, and the text gives everything back (its slot 4).
    int lettersOfLine() override {
        const Context& c = ctx();
        Text text(e);
        text.create(e.logVoice().width, 0x10, 0, 0);
        text.setText(c.shown.texts[static_cast<size_t>(c.shown.index)].text[static_cast<size_t>(e.options->language)], -1);
        int letters = 0;
        for (int i = 0; i < text.lineCount; ++i) letters += text.line(i).mainGlyphs;
        text.unlink();
        return letters;
    }
    // 0x140162c90 for the three texts of the message window (0x1411186d0, 0x560 bytes each).
    void clearWindowTexts() override {
        for (int language = 0; language < languageCount(e.game); ++language) e.messageWin().texts[language].clear();
    }
    void endRestore() override { e.script().endRestore(); }
    // In Kanon.exe 0x1401ba450 at 0x1401ba5f0: the dialog ends, and what follows is 0x140208460(script, 1) written out.
    bool endQuickJump() override {
        Script& s = e.script();
        if (!s.jumpedBack) return false;
        e.dialog().end();
        s.jumpedBack = false;
        s.startReadingAhead(true);
        return true;
    }

    bool picturesPending() override { return e.screen().anythingPending(); }
    bool picturesMove() override { return e.screen().stillMoves(-1, -1, 0); }
    bool windowHidden() override { return e.images->lookingAtCg; }
    void readyGoOnSign() override { e.messageWin().readySign(); }
    void drawGoOnSign() override { e.messageWin().drawSignAlone(); }  // the drawing in Kanon.exe 0x1401bb170

    int windowQuestion() override { return e.messageWin().question; }
    void endWindowQuestion() override { e.messageWin().question = 0; }
    bool jumpBack() override { return e.script().jumpBack(); }
    // CARTAGRA.exe 0x141234cf1 (the message window's +0x2801) in 0x14021baf0.
    bool takeMenuWish() override {
        MessageWin::Asked& asked = e.messageWin().asked;
        if (asked.menu == 0) return false;
        asked.menu = 0;
        return true;
    }
    // Slot 8 of the task 0x1410f1fa0 (task::Manual).
    void openManual() override {
        if (Task* manual = e.findTask("task::Manual")) manual->start();
    }
    void openLog(bool withKey) override { e.messageLog().open(withKey); }
    void quickSave() override { e.saveDataMan().quickSave(); }  // 0x1401e1f20
    // CARTAGRA.exe 0x1402141f0(dialog, 9, 0x1410e6540), Kanon.exe's text 0x141034e30.
    void refuseQuickLoad() override {
        Dialog& d = e.dialog();
        d.ask(Dialog::kButton, d.fixedText(FixedText::QuickLoadForbidden));
    }
    bool mayRewind() override { return e.script().mayGoBack(); }
    void rewind() override { e.script().goBack(false); }
    double sinceRewind() override { return e.clock->counter() - e.messageWin().rewindSince; }
    bool rewindMode() override { return e.script().marks.rewindMode != 0; }
    // In CARTAGRA.exe 0x14021baf0 (LUNARiA.exe 0x1401b73d0, AIR.exe 0x1401bf070): rewinding at a set speed runs (0x14125b5b0
    // != 0.0), or the finger swipes back (0x14030a970, LUNARiA.exe 0x140295120, AIR.exe 0x1402a6120; "a swipe already runs"
    // is the mark 0x1405c1dc0 there).
    bool rewindSwipe() override {
        return e.messageWin().fastRewindFor != 0.0 || e.input->pointers.rewindAmount(e.script().marks.swipe != 0) != 0.0f;
    }
    // CARTAGRA.exe 0x14021baf0 at its key for rewinding at a set speed: 0x14021b0f0(0x14125b5b0) <= 0x14125b5b8.
    bool fastestRewindDue() override {
        const MessageWin& window = e.messageWin();
        return skipStepMs(window.fastRewindFor, e.options->skipSpeed, skipCurveFor(e.game)) <= window.fastRewindClock;
    }
    void restartRewindClock() override { e.messageWin().fastRewindClock = 0.0; }  // 0x14125b5b8 = 0.0

private:
    Context& ctx() { return e.script().context(); }

    // CARTAGRA.exe 0x14002cad0 at 0x14002e1a0: every part of the running task (the page; its list +0xb70, Kanon.exe's
    // +0xc00) that is a cItemSelect.
    void wakePageLists(FiberTask& page) {
        for (ObjectLink* part = page.parts.first; part != nullptr; part = part->next()) {
            if (auto* list = dynamic_cast<ItemSelect*>(part)) list->wakeAgain();
        }
    }

    Engine& e;
    std::unique_ptr<ScriptLabels> labels_;
};

// The settings' pages (options_page.hpp has the exe's addresses).
class OptionsHost final : public OptionsPage::Host {
public:
    explicit OptionsHost(Engine& engine) : e(engine) {}

    // The dialog 0x1410b69f0 with its text 0x141035930 over a dimmed screen (0x140032880), waited for (0x14024b790). It comes
    // from below.
    bool askForDefaults() override {
        Dialog& d = e.dialog();
        d.shadeAtOnce(e.style->pageShade);
        d.askWithButton(Dialog::kQuestion, d.fixedText(FixedText::AskDefaults));
        d.slideY = static_cast<float>(e.app().height);
        d.fromBelow = true;
        while (d.startedWithParents()) Fiber::yield();
        return d.answer == 1;
    }
    bool asks() override { return e.dialog().startedWithParents(); }  // 0x1400c5c20
    // Kanon.exe at 0x140046060 (CARTAGRA.exe 0x1400494e0, LUNARiA.exe 0x140040890, AIR.exe 0x14003f990, each near its end): the
    // box "please wait" over the menus' shade, and once both stand the glyphs are read within one frame (0x1400f0e70; asked for
    // before, 0x1400f11b0; here they may come later still). The second font has a box of its own only if the first one's has gone.
    void changeFonts(bool first, bool second) override {
        Dialog& d = e.dialog();
        const auto change = [&](int face, bool chinese) {
            e.fonts->requestFace(face, chinese);
            if (!chinese || !shadeStands()) {
                raiseShade();
                d.ask(Dialog::kNotice, d.fixedText(FixedText::ChangingFonts));
            }
            e.input->pointers.use(0);
            do Fiber::yield();
            while (shadeMoves() || (d.startedWithParents() && d.boxFade.state == Fader<int>::Rising) || !e.fonts->ready());
            e.fonts->setFace(face, chinese);
            e.clock->countNextAsOne();
        };
        if (first) change(e.options->font, false);
        if (second) change(e.options->secondFont, true);
        if (first || second) endBox();
    }
    // Dialog 9 with 0x141036e20 at 0x140045ff0. The sound device is the host's here: nothing else changes.
    void soundOutputChanged() override {
        Dialog& d = e.dialog();
        raiseShade();
        d.ask(Dialog::kButton, d.fixedText(FixedText::SoundOutputLater));
        e.input->pointers.use(0);
        while (d.startedWithParents()) Fiber::yield();
        e.clock->countNextAsOne();
        endBox();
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
    void playMenuVoice(int event, int character) override { e.playMenuVoice(event, character); }
    // Kanon.exe 0x14003f4f0 near its end: the first record that doesn't run (there is one here) gets 20 frames, without
    // loops or a pause, felt under the system menu, too.
    void tryRumble() override {
        e.fillSettings();
        if (!e.rumble().running()) e.rumble().start(20, 0, 0, 0, true, false);
    }
    // The table 0x140508140 behind 0x140093890: the settings of a new player.
    const Options& startValues() override {
        if (!start_) {
            start_ = std::make_unique<Options>(
                optionsRulesFor(e.game, static_cast<int>(e.app().voices().characters.size()), static_cast<int>(e.language)).defaults);
        }
        return *start_;
    }
    // The page's +0x6680 is task::ManualHelp, a child of the options.
    bool hasHelp() override { return e.findTask("task::ManualHelp") != nullptr; }
    void openHelp(int page) override {
        Task* help = e.findTask("task::ManualHelp");
        if (!help) return;
        help->startWithMode(page);
        while (help->startedWithParents()) Fiber::yield();
    }
    const OptionsPage::Texts& hintTexts(int hint) override {
        Dialog& d = e.dialog();
        switch (hint) {
            case OptionsPage::kDecide: return d.fixedText(FixedText::HintSampleVoice);  // 0x1410363b0
            case OptionsPage::kHelp: return d.fixedText(FixedText::HintControls);       // 0x141036430
            default: return d.fixedText(FixedText::HintDefaults);                       // 0x141036330
        }
    }
    bool hasManual() override { return e.findTask("task::Manual") != nullptr; }

private:
    // The shade behind the menus' boxes (0x1405221a0, CARTAGRA.exe 0x1405a0040): it holds 255 and rises to it in 12 frames.
    void raiseShade() {
        Fader<int>& shade = e.app().menuShade();
        shade.put(255);
        shade.rise(12, e.motionRules);
    }
    // 0x140025480: it rises or falls. 0x140023620: it is there, even if it only just goes.
    bool shadeMoves() {
        Fader<int>& shade = e.app().menuShade();
        shade.look(e.motion, e.motionRules);
        return shade.busy();
    }
    bool shadeStands() {
        Fader<int>& shade = e.app().menuShade();
        shade.look(e.motion, e.motionRules);
        return shade.value() != 0 && shade.state != Fader<int>::Falling;
    }
    void endBox() {
        e.dialog().end();
        e.input->keys.useHeldFromNextFrame();  // 0x141074428
        e.app().menuShade().fall(12, e.motionRules);
    }

    Engine& e;
    std::unique_ptr<Options> start_;
};

}  // namespace

SkipCurve skipCurveFor(LucaGame game, bool window) {
    // not checked in LOOPERS.exe: LUNARiA.exe's.
    if (game == LucaGame::Lunaria || game == LucaGame::Air || game == LucaGame::Loopers) return {0, 150, 350, true};
    SkipCurve curve;
    if (window) curve.firstWait = 0;
    return curve;
}

// CARTAGRA.exe 0x14021b0f0. sin is the exe's 0x1404a7c60 (double), sinf 0x1404a8540; the constants 0x140518180 (the float
// pi as a double), 0x140518260 (pi), 0x140517f78 (0.0625), 0x140517f88 (0.125), 0x140518060 (1.0), 0x140518240 (3.0).
double skipStepMs(double heldMs, int speed, const SkipCurve& curve) {
    const float v = static_cast<float>(speed);
    const float slowest = static_cast<float>(curve.slowest);
    const double first = static_cast<double>(curve.firstWait);
    const double since = heldMs - first;
    const double past = 0.0 > since ? 0.0 : since;                        // maxsd
    const double whole = static_cast<double>(curve.quickerFor);
    const double x = whole < past ? whole : past;                          // minsd
    const float q = v * slowest * 0.125f;
    const double wave = std::sin((whole - x) * 3.1415927410125732 / static_cast<double>(curve.quickerFor * 2));
    const float part = static_cast<float>(x) / static_cast<float>(curve.quickerFor);
    const float e = curve.squared ? part * part : 1.0f - std::fabs(static_cast<float>(wave));
    const float w = std::fabs(std::sin(v * 3.14159274f * 0.0625f)) * slowest;
    const float step = slowest - e * ((w + (q + q)) / 3.0f);
    if (first > heldMs) return static_cast<double>(static_cast<float>(curve.firstWait));
    return static_cast<double>(step);
}

std::unique_ptr<LogVoiceStage> makeStage(Engine& engine) {
    engine.menuVoice = [&engine](int event) { engine.playMenuVoice(event); };
    // What every text is filled with unless it says otherwise (cText +0x2e8, which 0x140161e30 points to 0x1414d1db8).
    engine.fonts->fill.variable = [&engine](int number, int language) { return engine.script().context().strings.get(number, language); };
    engine.fonts->fill.value = [&engine](std::u16string_view expression) { return engine.script().context().evaluate(expression); };
    engine.fonts->fill.variableValue = [&engine](int number) { return engine.script().context().read(number); };
    // (The two menus are made after this; no text is drawn before them.)
    engine.fonts->skips = [&engine] { return engine.script().rewindGoesOn(); };
    engine.fonts->logMoves = [&engine] { return engine.systemMenu().atRest(); };
    engine.fonts->choiceMoves = [&engine] { return engine.messageLog().atRest(); };
    return std::make_unique<Stage>(engine);
}
std::unique_ptr<OptionsPage::Host> makeOptionsHost(Engine& engine) { return std::make_unique<OptionsHost>(engine); }

}  // namespace nyan::luca
