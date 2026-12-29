// The tasks that begin and end the scenario or stand in for the message window: ExtraBase::playScene, BackToTitle,
// LogVoice. The rest of the game is a stage that takes notes; orders and numbers are read off the exe's functions
// (addresses in the headers), not taken from this code.

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/back_to_title.hpp"
#include "nyan/luca/tasks/cg_gallery.hpp"
#include "nyan/luca/tasks/extra_base.hpp"
#include "nyan/luca/tasks/log_voice.hpp"

namespace {

using namespace nyan;
using namespace nyan::luca;

struct NoFiles final : FileLoader {
    std::vector<int> asked;
    bool request(FileKind, int id) override { return asked.push_back(id), true; }
    bool loaded(FileKind, int) override { return true; }
    void queue(FileKind, int) override {}
    void keep(FileKind, int) override {}
    void release(FileKind, int) override {}
};
struct Host final : TaskHost {
    NoFiles loader;
    FileLoader& files() override { return loader; }
};
struct Watch final : TimeSource {
    double at = 0.0;
    double milliseconds() override { return at; }
    void sleep(int) override {}
};
// Sounds as long as their numbers say: `n` thousandths of a second for sound n.
struct Speaker final : SoundFiles, SoundOutput {
    double now = 0.0;
    int next = 1;
    std::map<int, std::pair<int, double>> playing;
    std::optional<SoundFile> find(const std::vector<SoundArchive>& archives, int id) override {
        SoundFile f;
        f.archive = archives.empty() ? SoundArchive::Voice : archives.front();
        f.number = id;
        return f;
    }
    bool load(const SoundFile&, int) override { return true; }
    int start(const SoundFile&, int id, bool) override { return playing[next] = {id, now}, next++; }
    bool running(int) override { return true; }
    bool ended(int handle) override { return now - playing.at(handle).second >= playing.at(handle).first; }
    OggTags tags(int handle) override { return {1, 48000, playing.at(handle).first * 48, 0, 0}; }
    void setLevel(int, float, float) override {}
    void stop(int handle) override { playing.erase(handle); }
};

// A task that stays open.
struct Stays final : Task {
    using Task::Task;
    void main() override {
        for (;;) Fiber::yield();
    }
};

// Whether a task runs, whatever its parents do.
bool open(const FiberTask& task) { return task.state() == FiberTask::State::Started; }

struct Stage final : LogVoiceStage {
    std::vector<std::string> notes;
    std::map<int32_t, int32_t> variables;
    Fader<int> blackFade, whiteFade;
    Stays titleTask, scriptTask, window, menu, dialogTask, screenTask, saveTask;
    Task* way = nullptr;  // BackToTitle
    FiberTask* behind = nullptr;
    ScriptMachine* machine = nullptr;
    std::unique_ptr<ScriptVm> main, ahead;
    std::unique_ptr<ScriptSounds> scriptSounds;
    int covering = 65001, colour = 65001;
    int answered = -1, replay = 0, letters = 10;
    bool leaves = false, runs = false, finishes = false, moves = false, automatic = false, changed = false;
    std::optional<Question> asked;

    explicit Stage(TaskList& tasks)
        : titleTask(tasks), scriptTask(tasks), window(tasks), menu(tasks), dialogTask(tasks), screenTask(tasks), saveTask(tasks) {
        scriptTask.takesInput = true;
    }

    void note(std::string text) { notes.push_back(std::move(text)); }
    int count(const std::string& text) const { return static_cast<int>(std::count(notes.begin(), notes.end(), text)); }
    // Where a note is; the number of notes if there is none.
    size_t at(const std::string& text) const { return static_cast<size_t>(std::find(notes.begin(), notes.end(), text) - notes.begin()); }

    Fader<int>& black() override { return blackFade; }
    Fader<int>& white() override { return whiteFade; }
    Task& title() override { return titleTask; }
    Task& script() override { return scriptTask; }
    Task& backToTitle() override { return *way; }
    Task& messageWindow() override { return window; }
    Task& systemMenu() override { return menu; }
    Task& dialog() override { return dialogTask; }
    void retakeTitle() override { note("title again"); }
    void chooseScript(FiberTask* page) override { note(page ? "script, then page" : "script"); }
    FiberTask* pageBehind() override { return behind; }
    void forgetMenuPlace() override { note("menu place"); }
    void resetScript() override { note("reset script"); }
    int32_t variable(int32_t number) override { return variables[number]; }
    void setVariable(int32_t number, int32_t value) override { variables[number] = value; }
    int32_t variable(EngineVar variable) override { return variables[variable.number]; }
    void setVariable(EngineVar variable, int32_t value) override { variables[variable.number] = value; }
    void startScript(std::string_view name, std::string_view label) override {
        note("start " + std::string(name) + "/" + std::string(label));
        scriptTask.start();
    }
    void letScriptRun() override { note("run"); }
    void stopRunning() override { note("stop running"); }
    void forbidSaving() override { note("no saving"); }
    void clearPicture(int picture) override { note("clear " + std::to_string(picture)); }
    int coveringPicture() override { return covering; }
    int startColour() override { return colour; }
    void setBackground(int picture) override { note("background " + std::to_string(picture)); }
    void initScene(int groups) override { note("init " + std::to_string(groups)); }
    void resetLayers() override { note("layers"); }
    void commitScene() override { note("commit"); }
    void resetPictures() override { note("pictures"); }
    void stopMusic(int frames) override { note("music off " + std::to_string(frames)); }
    void stopEffects() override { note("effects off"); }
    void playMusic(int number) override { note("music " + std::to_string(number)); }
    void ask(Question question) override {
        asked = question;
        answered = -1;
        dialogTask.start();
    }
    int answer() override { return answered; }
    bool menuWish = false;
    bool dialogLeaves() override { return leaves; }
    bool dialogListRuns() override { return runs; }
    void keepDialog(bool on) override { note(on ? "keep dialog" : "let dialog go"); }
    void forgetWaysBack() override { note("no ways back"); }
    bool systemDataChanged() override { return changed; }
    void saveSystemData() override { note("save system data"); }
    void wakeLists(FiberTask&) override { note("wake lists"); }

    ScriptVm& context() override { return *main; }
    ScriptVm& lookAhead() override { return *ahead; }
    ScriptSounds& sounds() override { return *scriptSounds; }
    Task& screen() override { return screenTask; }
    Task& saveLoad() override { return saveTask; }
    int replayState() override { return replay; }
    bool loading() override { return false; }
    bool finishing() override { return finishes; }
    void stopFinishing() override { finishes = false; }
    void stopNextWhole() override {}
    void askNextWhole() override { note("next whole"); }
    void decide(bool on) override { note(on ? "decide" : "undecided"); }
    void endSkipping() override { note("end skipping"); }
    bool lineMayBeSkipped() override { return true; }
    bool autoMode() override { return automatic; }
    void scriptWaits() override { note("waits"); }
    void goOnAfterLine() override { note("go on"); }
    void prepareState() override { note("state"); }
    void pushHistory() override { note("history"); }
    void endMessageBlock() override { note("end block"); }
    void nextTextPlace() override { note("next place"); }
    void markLogTexts() override { note("texts read"); }
    void forgetVoiceToRepeat() override {}
    void noteInput() override { note("input"); }
    void clearLineTimes() override {}
    int lettersOfLine() override { return letters; }
    void clearWindowTexts() override {}
    void endRestore() override {}
    bool endQuickJump() override { return false; }
    bool picturesPending() override { return false; }
    bool picturesMove() override { return moves; }
    bool windowHidden() override { return false; }
    void readyGoOnSign() override { note("sign"); }
    void drawGoOnSign() override {}
    int windowQuestion() override { return 0; }
    void endWindowQuestion() override {}
    bool jumpBack() override { return false; }
    bool takeMenuWish() override { return std::exchange(menuWish, false); }
    void openManual() override { note("manual"); }
    void openLog(bool withKey) override { note(withKey ? "log by key" : "log"); }
    void quickSave() override { note("quick save"); }
    void refuseQuickLoad() override {}
    bool mayRewind() override { return false; }
    void rewind() override { note("rewind"); }
    double sinceRewind() override { return 1000.0; }
    bool rewindMode() override { return false; }
    bool rewindSwipe() override { return false; }
    bool fastestRewindDue() override { return false; }
    void restartRewindClock() override {}
};

struct Bench {
    Watch watch;
    FrameClock clock{watch};
    Host host;
    TaskList tasks;
    InputRules inputRules;
    Input input;
    Options options;
    Speaker speaker;
    SoundPlayer sound;
    Services services;
    std::unique_ptr<Loader> loader;
    ScriptHost scriptHost;
    std::unique_ptr<ScriptMachine> machine;
    Stays app;  // everything hangs on the first task
    Stage stage;

    explicit Bench(LucaGame game = LucaGame::Kanon)
        : tasks(host, 1280, 720), inputRules(InputRules::kanon()), input(inputRules, 1280, 720), sound(speaker, speaker), app(tasks), stage(tasks) {
        input.setOptions(InputOptions{});
        input.readKeysAndTouch(InputFrame{});  // the keys' actions are there after a frame
        services.game = game;
        services.clock = &clock;
        services.tasks = &tasks;
        services.input = &input;
        services.options = &options;
        services.sound = &sound;
        loader = std::make_unique<Loader>(services, Loader::Setup{.threads = 0});
        services.loader = loader.get();
        machine = std::make_unique<ScriptMachine>(
            std::make_shared<ScriptLibrary>(std::vector<std::string>{}, 1, [](size_t) { return Bytes{}; }, [](size_t) { return uint64_t(0); }),
            ScriptDialect::older(), VariableCounts{}, scriptHost, 1280, 720);
        stage.main = std::make_unique<ScriptVm>(*machine, true);
        stage.ahead = std::make_unique<ScriptVm>(*machine);
        stage.scriptSounds = std::make_unique<ScriptSounds>(sound);
        tasks.add(app, "App");
        const std::pair<Task*, const char*> all[] = {{&stage.titleTask, "Title"}, {&stage.scriptTask, "Script"}, {&stage.window, "Window"},
                                                     {&stage.menu, "Menu"},       {&stage.dialogTask, "Dialog"}, {&stage.screenTask, "Screen"},
                                                     {&stage.saveTask, "Saves"}};
        for (const auto& [task, name] : all) add(*task, name);
    }
    ~Bench() { tasks.stop(); }

    void add(Task& task, const char* name, Task* parent = nullptr) {
        tasks.setCurrent(parent ? parent : &app);
        tasks.add(task, name);
        tasks.setCurrent(nullptr);
    }
    void boot() {
        while (tasks.bootStep()) {}
        app.start();
    }
    void frame() {
        watch.at += 1000.0 / 60.0;
        speaker.now = watch.at;
        clock.step();
        services.motion.time = clock.counter();
        services.motion.step = services.motion.firstStep = 1.0;
        SoundFrame at;
        at.now = watch.at;
        at.frames = clock.counter();
        sound.update(at);
        tasks.sort();
        tasks.setCurrent(nullptr);
        tasks.frameStart();
        tasks.beforeFibers();
        tasks.runFibers();
        tasks.afterFibers();
    }
    template <typename F>
    int until(F done, int limit = 400) {
        int n = 0;
        while (!done() && n < limit) frame(), ++n;
        CHECK(n < limit);
        return n;
    }
};

struct Page final : ExtraBase {
    using ExtraBase::ExtraBase;
    SceneCall call;
    int after = 0;
    bool done = false;
    int all = 200, left = 200;
    int total(int) override { return all; }
    int unseen(int) override { return left; }
    void afterPlaying() override { ++after; }
    void main() override {
        playScene(call);
        done = true;
        for (;;) Fiber::yield();
    }
    using ExtraBase::percentSeen;
};

void pages() {
    Bench b;
    Page page(b.services);
    page.stage = &b.stage;
    CHECK_EQ(page.percentSeen(0), 0);
    page.left = 199;
    CHECK_EQ(page.percentSeen(0), 1);  // half a percent is something
    page.left = 101;
    CHECK_EQ(page.percentSeen(0), 49);
    page.left = 0;
    CHECK_EQ(page.percentSeen(0), 100);

    b.add(page, "Page");
    b.boot();
    page.listFiles(page.files);
    CHECK_EQ(page.files.entries().size(), 3u);
    page.files.clear(b.host.loader);
    b.stage.menu.start();
    b.frame();
    page.listFiles(page.files);
    CHECK(page.files.empty());  // the menu has them

    page.playMusic(5);
    page.playMusic(-1);
    CHECK_EQ(b.stage.notes.front(), "music 5");
    CHECK_EQ(b.stage.notes.back(), "music " + std::to_string(extraRulesFor(LucaGame::Kanon).music));

    // CARTAGRA.exe 0x14002dec0: one of three.
    Bench c(LucaGame::Cartagra);
    Page other(c.services);
    other.stage = &c.stage;
    other.playMusic(-1);
    c.stage.variables[12003] = 1;
    other.playMusic(-1);
    c.stage.variables[12004] = 1;
    other.playMusic(-1);
    c.stage.variables[12003] = 0, c.stage.variables[12005] = 1;
    other.playMusic(-1);
    CHECK(c.stage.notes == (std::vector<std::string>{"music 100017", "music 100026", "music 100026", "music 100037"}));
}

// A scene on top of the title and the page, and the way back.
void sceneAndBack(LucaGame game) {
    Bench b(game);
    BackToTitle way(b.services);
    way.stage = &b.stage;
    b.stage.way = &way;
    b.add(way, "Way");
    Page page(b.services);
    page.stage = &b.stage;
    b.add(page, "Page", &b.stage.titleTask);
    b.boot();
    page.call.variable = 12000, page.call.value = 7;
    page.call.script = "one", page.call.label = "two";
    bool prepared = false;
    page.call.prepare = [&] { prepared = b.stage.count("reset script") == 1 && b.stage.count("start one/two") == 0; };
    b.stage.titleTask.start();
    b.frame();
    page.start();
    b.frame();
    CHECK(page.scenePlaying());
    CHECK(b.stage.notes.empty());  // it goes dark first
    b.until([&] { return b.stage.count("start one/two") == 1; });
    CHECK(prepared);
    CHECK_EQ(b.stage.variables[12000], 7);
    CHECK_EQ(b.stage.variables[26015], 1);  // played from a page
    CHECK_EQ(b.stage.variables[26007], 1);  // not to be saved
    CHECK_EQ(b.stage.variables[26005], 1);
    CHECK(b.stage.at("reset script") < b.stage.at("start one/two"));
    CHECK_EQ(b.stage.count("run"), 0);  // it stands still at first
    CHECK(b.until([&] { return b.stage.count("run") == 1; }) >= 19);  // 20 frames
    for (int i = 0; i < 5; ++i) b.frame();
    CHECK_EQ(b.stage.count("stop running"), 0);

    // The player goes back: the question is about the page, not the title.
    way.start();
    b.frame();
    b.frame();
    CHECK(b.stage.asked == SceneStage::Question::ToPage);
    b.stage.answered = 1, b.stage.leaves = true;
    b.until([&] { return page.done; });
    CHECK(!page.scenePlaying());
    CHECK(!open(b.stage.scriptTask));
    CHECK(!open(way));
    CHECK(open(b.stage.titleTask));
    CHECK_EQ(page.after, 1);
    CHECK_EQ(b.stage.variables[26015], 0);
    CHECK_EQ(b.stage.count("pictures"), 0);  // only on the way to the title
    CHECK(b.stage.at("no ways back") < b.stage.at("stop running"));
    CHECK(b.stage.at("stop running") < b.stage.at("title again"));
    const int groups = game == LucaGame::Air || game == LucaGame::Lunaria ? 9 : 8;
    CHECK_EQ(b.stage.count("init " + std::to_string(groups)), 1);
    CHECK_EQ(b.stage.count("wake lists"), game == LucaGame::Cartagra ? 1 : 0);
    CHECK(b.stage.notes.back().starts_with("music "));
}

// A scenario chosen on a page: the title and the page close.
void sceneForGood() {
    Bench b;
    Page page(b.services);
    page.stage = &b.stage;
    b.add(page, "Page", &b.stage.titleTask);
    b.boot();
    page.call.script = "one";
    page.call.forGood = page.call.mayBeSaved = page.call.backToPage = true;
    b.stage.titleTask.start();
    b.frame();
    page.start();
    b.until([&] { return b.stage.count("script, then page") == 1; });
    b.frame();
    CHECK(!page.done);
    CHECK(!open(page));
    CHECK(!open(b.stage.titleTask));
    CHECK(open(b.stage.scriptTask));
    CHECK_EQ(b.stage.variables[26015], 0);
    CHECK_EQ(b.stage.variables[26007], 0);
}

// The music fades with the picture in every exe.
void backToTitleEarly() {
    Bench b(LucaGame::LittleBusters);
    BackToTitle way(b.services);
    way.stage = &b.stage;
    b.stage.way = &way;
    b.add(way, "Way");
    b.boot();
    way.start();
    b.frame();
    b.frame();
    b.stage.answered = 1, b.stage.leaves = true;
    b.until([&] { return b.stage.count("pictures") == 1; });
    CHECK_EQ(b.stage.count("music off 20"), 1);
}

void backToTitle() {
    Bench b;
    BackToTitle way(b.services);
    way.stage = &b.stage;
    b.stage.way = &way;
    b.add(way, "Way");
    b.boot();
    b.stage.scriptTask.start();
    b.stage.window.start();
    way.start();
    b.frame();
    b.frame();
    CHECK(b.stage.asked == SceneStage::Question::ToTitle);
    CHECK_EQ(b.stage.count("keep dialog"), 1);
    // No: everything goes on when the dialog has closed.
    b.stage.answered = 0, b.stage.leaves = true;
    b.frame();
    CHECK(open(way));
    b.stage.dialogTask.end();
    b.frame();
    b.frame();
    CHECK(!open(way));
    CHECK(open(b.stage.scriptTask));

    b.stage.notes.clear();
    b.stage.changed = true;
    way.start();
    b.frame();
    b.frame();
    b.stage.answered = 1;
    const int frames = b.until([&] { return b.stage.count("pictures") == 1; });
    CHECK(frames >= 30 && frames <= 33);  // it goes dark in half a second
    b.frame();
    CHECK(!open(way) && !open(b.stage.scriptTask) && !open(b.stage.window) && !open(b.stage.dialogTask));
    CHECK_EQ(b.stage.count("music off 20"), 1);
    CHECK_EQ(b.stage.count("clear 65001"), 1);
    CHECK(b.stage.notes.back() == "save system data");

    // CARTAGRA.exe 0x14021cdd0 has a question of its own if its variable 30021 is set.
    Bench c(LucaGame::Cartagra);
    BackToTitle other(c.services);
    other.stage = &c.stage;
    c.add(other, "Way");
    c.boot();
    c.stage.variables[30021] = 1;
    other.start();
    c.frame();
    c.frame();
    CHECK(c.stage.asked == SceneStage::Question::ToPageOfVariable);
}

struct Line {
    Bench b;
    LogVoice line;
    explicit Line(LucaGame game = LucaGame::Kanon) : b(game), line(b.services) {
        line.stage = &b.stage;
        b.add(line, "Line");
        b.boot();
        b.stage.scriptTask.start();
        b.stage.main->running = b.stage.main->notAtEnd = true;
        b.frame();
        b.tasks.findActive();
    }
    void begin(int voice, bool endsAtOnce = false) {
        line.play(0, voice);
        line.begin(voice, endsAtOnce, false);
    }
    void press(Action action) {
        b.input.keys.pressed = b.input.keys.of(action);
        b.input.keys.used = 0;
        b.input.active = true;
    }
};

// LITBUS_WIN32.exe 0x49c600, 0x49c790.
void earlyLines() {
    const auto ends = [](Line& l, int most = 200) { return l.b.until([&] { return !open(l.line); }, most); };
    {
        // It waits for the pictures whatever comes next when the player wanted the last line to be over.
        Line l(LucaGame::LittleBusters);
        l.b.stage.finishes = l.b.stage.moves = true;
        l.begin(200);
        l.b.frame();
        CHECK_EQ(l.b.stage.count("input"), 0);
        l.b.stage.moves = false;
        l.b.frame();
        CHECK_EQ(l.b.stage.count("input"), 1);
        CHECK(!l.b.stage.finishes);
        // Mode 1: over with the voice; no shortest time.
        l.line.finish(1, 0, 0, 0);
        CHECK(!l.b.stage.main->running);
        CHECK(ends(l) <= 15);
        CHECK_EQ(l.b.stage.count("go on"), 1);
        CHECK_EQ(l.b.stage.count("next place"), 1);
        CHECK_EQ(l.b.stage.count("texts read"), 1);
    }
    {
        // Mode 0 only asks the script to go on; LOG_END then puts the line into the log and ends the task.
        Line l(LucaGame::LittleBusters);
        l.begin(1);
        l.b.frame();
        l.press(Action::GoOn);
        l.b.frame();
        CHECK(open(l.line));
        CHECK_EQ(l.b.stage.count("decide"), 1);
        l.line.finish(0, 0, 0, 0);
        CHECK(!open(l.line));
        CHECK(l.b.stage.at("undecided") < l.b.stage.at("history"));
        CHECK_EQ(l.b.stage.count("end block"), 1);
    }
    {
        // Mode 2: the player goes on.
        Line l(LucaGame::LittleBusters);
        l.begin(1);
        l.b.frame();
        l.line.finish(2, 0, 0, 0);
        for (int i = 0; i < 100; ++i) l.b.frame();
        CHECK(open(l.line));
        l.press(Action::NextWholeMessage);
        l.b.frame();
        CHECK(!open(l.line));
        CHECK_EQ(l.b.stage.count("next whole"), 1);
    }
    {
        // While the script runs through without showing anything the line is over at once.
        Line l(LucaGame::LittleBusters);
        l.b.stage.replay = 1;
        l.begin(1);
        l.line.finish(2, 0, 0, 0);
        CHECK(!open(l.line));
        CHECK_EQ(l.b.stage.count("next place"), 1);
        CHECK_EQ(l.b.stage.count("history"), 1);
    }
}

void lines() {
    earlyLines();
    // LOG_END's reading time: letters * wait * 12 / 16 and quarters of a second; or the script's numbers.
    {
        Line l;
        l.begin(100);
        CHECK(!l.b.stage.main->running);  // the script stands still until the line is open
        l.b.frame();
        CHECK(l.b.stage.main->notAtEnd);
        l.b.options.characterWait = 3, l.b.options.baseWait = 4;
        l.b.stage.letters = 11;
        l.line.finish(2, 0, 0, 0);
        CHECK_EQ(l.line.readingTime(), 24 + 60);  // 11 * 3 * 12 / 16 = 24, 4 * 15
        CHECK(!l.b.stage.main->running);
        l.line.finish(2, 1000, 50, 0);
        CHECK_EQ(l.line.readingTime(), 33 + 60);  // 11 * 50 * 60 / 1000, 1000 * 60 / 1000
        l.b.stage.letters = 0;
        l.line.finish(3, 16, 1, 0);  // 16 ms are no frame
        CHECK_EQ(l.line.readingTime(), 1);
        CHECK_EQ(l.b.stage.count("sign"), 1);
        // Modes 2 and 3 wait for the player.
        for (int i = 0; i < 100; ++i) l.b.frame();
        CHECK(open(l.line));
        CHECK_EQ(l.b.stage.count("go on"), 0);
        l.press(Action::GoOn);
        l.b.frame();
        CHECK(!open(l.line));
        CHECK_EQ(l.b.stage.count("go on"), 1);
        CHECK_EQ(l.b.stage.count("input"), 2);  // the line opens, the line is over
        CHECK_EQ(l.b.stage.count("end block"), 1);
        CHECK(l.b.stage.at("history") < l.b.stage.at("go on"));
    }
    // Mode 1: over with the voice, but not before `least`, and `rest` after it.
    {
        Line l;
        l.begin(200);  // 12 frames long
        l.b.frame();
        l.line.finish(1, 0, 0, 0);
        const int frames = l.b.until([&] { return !open(l.line); });
        CHECK(frames >= 11 && frames <= 15);
    }
    {
        Line l;
        l.begin(200);
        l.b.frame();
        l.line.finish(1, 1000, 0, 500);
        const int frames = l.b.until([&] { return !open(l.line); });
        CHECK(frames >= 88 && frames <= 92);  // 60 and then 30
    }
    // Mode 2 with auto mode: when the line can have been read.
    {
        Line l;
        l.b.stage.automatic = true;
        l.b.stage.letters = 0;
        l.begin(1);
        l.b.frame();
        l.line.finish(2, 1000, 0, 0);
        const int frames = l.b.until([&] { return !open(l.line); });
        CHECK(frames >= 58 && frames <= 64);
    }
    // Mode 0: the script itself waits at LOG_END.
    {
        Line l;
        l.begin(1);
        l.b.frame();
        l.b.stage.main->position = 40;
        l.line.finish(0, 500, 0, 0);
        CHECK_EQ(l.b.stage.main->next, 40);  // once more in the next frame
        CHECK_EQ(l.b.stage.count("waits"), 1);
        for (int i = 0; i < 30; ++i) l.b.frame();
        l.b.stage.main->next = -1;
        l.line.finish(0, 500, 0, 0);
        CHECK_EQ(l.b.stage.main->next, -1);
        CHECK_EQ(l.b.stage.count("history"), 1);
        CHECK(!open(l.line));
    }
    // While the save menu is open the voice waits.
    {
        Line l;
        l.b.stage.saveTask.start();
        l.begin(5000);
        CHECK(l.line.voiceToCome());
        for (int i = 0; i < 3; ++i) l.b.frame();
        CHECK(l.b.speaker.playing.empty());
        l.b.stage.saveTask.end();
        for (int i = 0; i < 4; ++i) l.b.frame();
        CHECK(!l.line.voiceToCome());
        CHECK_EQ(l.b.speaker.playing.size(), 1u);
    }
    // The menus' keys work meanwhile.
    {
        Line l;
        l.begin(5000);
        l.b.frame();
        l.line.finish(1, 0, 0, 0);
        l.press(Action::QuickSave);
        l.b.frame();
        CHECK_EQ(l.b.stage.count("quick save"), 1);
        l.b.input.keys.pressed = l.b.input.keys.held = bit(Key::Up);
        l.b.frame();
        CHECK_EQ(l.b.stage.count("log by key"), 1);
        l.b.input.keys.pressed = l.b.input.keys.held = bit(Key::PadY);
        l.b.frame();
        CHECK_EQ(l.b.stage.count("log"), 1);
        // Not with another key held.
        l.b.input.keys.held |= bit(Key::Space);
        l.b.frame();
        CHECK_EQ(l.b.stage.count("log"), 1);
        CHECK(open(l.line));
    }
    // The system menu, by its key or because it was asked for: in CARTAGRA.exe it fulfils the wish either way, the others know none.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        const bool cartagra = game == LucaGame::Cartagra;
        Line l(game);
        l.begin(5000);
        l.b.frame();
        l.line.finish(1, 0, 0, 0);
        l.b.stage.menuWish = true;
        l.b.frame();
        CHECK(open(l.b.stage.menu) == cartagra);
        CHECK(l.b.stage.menuWish == !cartagra);
    }
    {
        Line l(LucaGame::Cartagra);
        l.begin(5000);
        l.b.frame();
        l.line.finish(1, 0, 0, 0);
        l.b.stage.menuWish = true;
        l.press(Action::SystemMenu);
        l.b.frame();
        CHECK(open(l.b.stage.menu));
        CHECK(!l.b.stage.menuWish);
    }
}

// Which pages of the gallery count for the total: Kanon.exe 0x140076470, AIR.exe 0x140076a50.
void galleryTotal() {
    CHECK_EQ(CGGallery::countedPages(false, 3, 4), 4);
    CHECK_EQ(CGGallery::countedPages(true, 3, 4), 3);
    CHECK_EQ(CGGallery::countedPages(true, 4, 4), 4);
}

}  // namespace

namespace luca_tests {

void sceneTasksTests() {
    pages();
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Lunaria, LucaGame::Air}) sceneAndBack(game);
    sceneForGood();
    backToTitleEarly();
    backToTitle();
    lines();
    galleryTotal();
}

}  // namespace luca_tests
