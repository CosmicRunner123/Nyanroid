#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/fiber.hpp"

namespace nyan::luca {

enum class FileKind;  // game_files.hpp
enum class LucaGame;  // exe_image.hpp
class Text;           // text_object.hpp
class ScriptVm;       // script_vm.hpp: the script's context, for the slots that only pass it on
class FiberTask;
class FrameClock;
class Task;
class TaskHost;
class TaskList;

// A node of one of the engine's lists (class cObjectLink). Tasks are such nodes, and so are a task's parts: buttons,
// menus, text objects. A part hears about the frame through the task it is linked to.
// "Slot n" is the number of the method in the exe's tables.
class ObjectLink {
public:
    struct List {
        ObjectLink* first = nullptr;
        ObjectLink* last = nullptr;
    };

    ObjectLink() = default;
    virtual ~ObjectLink();  // takes itself out of its list, Kanon.exe 0x1400263f0
    ObjectLink(const ObjectLink&) = delete;
    ObjectLink& operator=(const ObjectLink&) = delete;

    virtual void beforeFibers() {}     // slot 1: before the tasks run in this frame
    virtual void afterOwnerFiber() {}  // slot 2, parts only: their task has run in this frame
    virtual void prepareDraw() {}      // slot 3: changes that need the frame's final values
    virtual void unlink();             // slot 4, Kanon.exe 0x14014a9f0
    virtual void pause() {}            // slot 5
    virtual void resume() {}           // slot 6

    bool linked() const { return linked_; }
    ObjectLink* next() const { return next_; }
    // Never links itself to a list (+0x28).
    bool noAutoLink = false;

protected:
    // Takes the node out of its list; it remembers which one that was. Kanon.exe 0x14014a940.
    void removeFromList();

private:
    friend class FiberTask;
    friend class TaskList;

    List* list_ = nullptr;
    ObjectLink* previous_ = nullptr;
    ObjectLink* next_ = nullptr;
    uint8_t orderMark_ = 0;     // this frame's sort: 1 = a task has claimed it, 2 = its children are placed
    bool messageMark_ = false;  // has had this window message
    bool parentMark_ = false;   // its parent is settled
    bool linked_ = false;
};

// The loader of the game's files, as far as tasks need it.
class FileLoader {
public:
    virtual ~FileLoader() = default;
    // Asks for a file to be read in the background, if it isn't there yet. True when it is there or on its way: false only
    // for ids without a file and while the loader is being emptied. Kanon.exe 0x1400d1220.
    virtual bool request(FileKind kind, int id) = 0;
    // Kanon.exe 0x1400cdd20.
    virtual bool loaded(FileKind kind, int id) = 0;
    // Reads it when nothing else is wanted. Kanon.exe 0x1400d0c90.
    virtual void queue(FileKind kind, int id) = 0;
    // Keeps a file in memory, and lets it go again (Kanon.exe 0x1400cd6e0). Letting go may come without keeping.
    virtual void keep(FileKind kind, int id) = 0;
    virtual void release(FileKind kind, int id) = 0;
    // All files that belong to one: none if it doesn't exist, and for a picture also those it is drawn over and its other languages.
    virtual std::vector<int> filesOf(FileKind /*kind*/, int id) { return {id}; }
};

// The files a task needs before its MAIN begins (class cFileList, at a task's +0xb98).
class FileList {
public:
    struct Entry {
        FileKind kind;
        int id;
    };

    // The exe adds only files that exist, and for a picture also those that belong to it (Kanon.exe 0x1400e85f0); here complete()
    // does that, once the list is written. requestOnly() and allLoaded() do it for themselves.
    void add(FileKind kind, int id) { entries_.push_back({kind, id}); }
    const std::vector<Entry>& entries() const { return entries_; }
    bool empty() const { return entries_.empty(); }
    void complete(FileLoader& loader);

    // Asks for all of them. Kanon.exe 0x1400e7d90.
    void request(FileLoader& loader);
    // Asks again; once all are there they are kept. True while some are missing. Kanon.exe 0x1400e7e80.
    bool wait(FileLoader& loader);
    // Asks for all of them and nothing else. True when all exist (see FileLoader::request). Kanon.exe 0x1400e81c0.
    bool requestOnly(FileLoader& loader) const;
    // Kanon.exe 0x1400e83a0.
    bool allLoaded(FileLoader& loader) const;
    // False between request() and the first wait() that finds everything.
    bool settled() const { return !asked_ || !waiting_; }
    // Lets them go and empties the list. Kanon.exe 0x1400e8b30, 0x1400e7fe0.
    void clear(FileLoader& loader);

private:
    std::vector<Entry> entries_;
    bool asked_ = false;    // +0x50
    bool checked_ = false;  // +0x51
    bool waiting_ = false;  // +0x52
};

// A number that glides from one value to another (class cFadeCore<float>, area screen); a task only reads and resets
// its.
class Glide {
public:
    virtual ~Glide() = default;
    virtual float value() = 0;  // now; the glide has to be stepped by then
    virtual void reset() = 0;   // stands still at 0
};

// What draw() is asked for, from the back to the front. The exes number the steps differently (Kanon.exe,
// CARTAGRA.exe); a frame goes through Scene to Window. LUNARiA.exe and AIR.exe have CARTAGRA.exe's steps less the first
// one, so all their numbers are one smaller.
enum class DrawStep {
    Backdrop,      // -, 0: under the scenario's picture, in every frame (its films). See TaskRules::drawsBackdrop
    Behind,        // 0, 1: asked for by the scenario's picture while it draws itself, see TaskList::drawOldBehind()
    Scene,         // 1, 2: the scenario's picture; the title and the pages that open from it
    MessageUnder,  // 2, 3
    Covered,       // 3, 4: a page that something covers shows the picture taken of it
    SceneOver,     // 4, 5
    SceneTop,      // -, 6
    Message,       // 5, 7: the text, the choices
    MessageOver,   // 6, 8: a film over everything, the end roll
    Menu,          // 7, 9
    Popup,         // 8, 10: dialogs and lists over a menu
    Overlay,       // 9, 11: over all fades
    Window,        // 10, 12: over the window's black bars, too; only for tasks whose drawsOverBars() says so
    InPicture,     // 0xb, 0xd: inside the scenario's picture, see Task::drawInPicture()
};

// A task of the engine (class cFiber): something with a fiber of its own that is closed or started, may have child
// tasks and parts, and is told about every step of a frame. Every one gets one INIT when the engine starts; from then
// on start() and end() open and close it, and its MAIN runs once per opening.
//
// The methods below are the slots of the exe's class in their order; "all" are called for every task, "started" only
// for started ones in the run order. TaskList makes the calls. Differences between the exes are in TaskRules.
class FiberTask : public ObjectLink {
public:
    enum class State { Unmade = 0, Closed = 1, Started = 2 };
    enum class Kind { Fiber = 0, Task = 1 };

    // `tasks` has to outlive the task. Kanon.exe 0x1400c4690, CARTAGRA.exe 0x14011df30.
    explicit FiberTask(TaskList& tasks);
    ~FiberTask() override;

    // ---- slots

    // 5, 6: the task, its parts and its child fibers (not its child tasks) stop drawing and taking input, or go on.
    // Kanon.exe 0x1400c63e0, 0x1400c6480.
    void pause() override;
    void resume() override;
    // 7: starts with a number for the task (a menu's page, whether to load or save). Kanon.exe 0x1400c5440.
    virtual void startWithMode(int mode);
    // 8: START. Does nothing unless the task is closed. Kanon.exe 0x1400c5360, CARTAGRA.exe 0x14011ed30.
    virtual void start();
    // 9: starts, or lets a started task's MAIN begin again from the top. Kanon.exe 0x1400c5450.
    virtual void restart();
    // 10: END. Called from the task's own fiber it only notes the wish; the task ends when the fiber has given the
    // frame back. Kanon.exe 0x1400c54a0, CARTAGRA.exe 0x14011ee70.
    virtual void end();
    virtual void init() {}             // 11: INIT, once, in a fiber; may take several frames
    // The waiting loops of main() in LITBUS_WIN32.exe (+0x9c0): the first pass of one runs in the frame that is there, and only
    // the ones after it wait for the next. A loop that is over by itself lets the next one begin anew (passed()), one that is left
    // from its middle doesn't. 0x4385b0 makes it 0 before main().
    bool waitedOnce = false;
    virtual void main() {}             // 12: MAIN; when it returns the task closes without onEnd()
    virtual void afterAllInits() {}    // 13: once
    virtual void onStart() {}          // 14: first thing in START
    virtual void afterFibers() {}      // 15, started: all tasks have run
    virtual void renderTextures() {}   // 16, shown: drawing into textures of its own, before the frame's picture begins
    virtual void afterCapture() {}     // 17, started: the same moment, after a screen capture
    virtual void draw(DrawStep /*step*/) {}  // 18, visible
    virtual void drawForCapture(DrawStep step) { draw(step); }  // 19. Kanon.exe 0x1400c6030
    virtual void afterScene() {}       // 20, started: the frame's picture is done
    virtual void frameStart() {}       // 21, all
    virtual void frameStartSecond() {}  // 22, all, after every frameStart()
    virtual void afterFibersAll() {}   // 23, all, after every afterFibers()
    virtual void afterSceneAll() {}    // 24, all, after every afterScene()
    virtual void onEnd() {}            // 25: first thing in END
    virtual void resetFields() {}      // 26: the task closes, its own fields go back
    virtual void afterMain() {}        // 27: MAIN has returned (empty in every class of the exes)
    virtual void beforePresent() {}    // 28, all that are started with their parents
    virtual void resetBase() {}        // 29: the same as 26 for the base class
    virtual bool drawsOverBars() { return false; }       // 30: wants DrawStep::Window
    virtual void listFiles(FileList& /*files*/) {}       // 31: the files MAIN needs
    // 32: a window message (number, wParam, lParam) before anybody else gets it; true = used up. Of the exe's tasks
    // only the debug console asks for them.
    virtual bool windowMessage(uint32_t /*message*/, uint64_t /*wParam*/, int64_t /*lParam*/) { return false; }
    // 33 to 36: the files listFiles() names, without starting the task: read them when the loader has nothing better to
    // do; ask for them now; let them go; are they all there? Kanon.exe 0x1400c6520, 0x1400c68f0, 0x1400c6cd0,
    // 0x1400c70b0.
    virtual void queueFiles();
    virtual void requestFiles();
    virtual void releaseFiles();
    virtual bool filesLoaded();

    // ---- state

    TaskList& tasks() const { return tasks_; }
    const std::string& name() const { return name_; }
    int id() const { return id_; }  // of the parent, plus the number among its fibers; 0 = not registered
    Kind kind() const { return kind_; }
    State state() const { return state_; }
    FiberTask* parent() const { return parent_; }
    const std::vector<FiberTask*>& children() const { return children_; }
    int mode() const { return mode_; }
    // For the start that comes later: a list sets it when an item was chosen that opens this task (item_select_main.cpp).
    void setMode(int mode) { mode_ = mode; }
    bool paused() const { return paused_; }
    bool endAsked() const { return endAsked_; }
    // Started, and all its parents too, up to one that needs none. Kanon.exe 0x1400c5c20, CARTAGRA.exe 0x14011f8f0.
    bool startedWithParents() const;
    // Its files are in memory, or it doesn't wait for them (any more). Kanon.exe 0x1400cb3a0, CARTAGRA.exe 0x140123fd0.
    bool ready() const;
    // It is the task that gets the input, or the nearest parent that takes input is. Kanon.exe 0x1400c74f0.
    bool hasFocus() const;
    // Where the task stands: the sum of its offsets, and its parent's place. `firstOnly`: of the y offsets only the
    // first counts (a state of the drawing, Kanon.exe 0x1405b3c26). Kanon.exe 0x1400c5c60, 0x1400c5d70.
    float x() const;
    float y(bool firstOnly) const;
    float y() const;  // as the drawing is now
    // Runs the task from inside another one's fiber, now; ends it if it asked for that. Leaves no current task, as in
    // the exe. Kanon.exe 0x1400c7570, CARTAGRA.exe 0x140120580.
    void runNested();
    // For its own fiber: end() and give the frame back. Kanon.exe 0x1400c5580.
    void endAndYield();

    // What START has asked for; empty while the task is closed.
    FileList files;
    // Parts made while the engine runs belong to one opening of the task and are unlinked when it closes; parts made in
    // INIT stay. Parts of the third list have fields in the saved scenario (area saves; no task of Kanon.exe has any).
    List parts;       // +0xc00
    List lastingParts;  // +0xc18
    List savedParts;  // +0xc30
    // Functions to call besides the methods: before slot 1, before slot 15, before slot 3 (no task of Kanon.exe has
    // any).
    std::vector<std::function<void()>> beforeFibersCalls;   // +0xd50
    std::vector<std::function<void()>> afterFibersCalls;    // +0xd68
    std::vector<std::function<void()>> prepareDrawCalls;    // +0xd80
    // When the task closes, after its parts have left it: for parts that are plain fields here.
    std::vector<std::function<void()>> closeCalls;

    // What moves the task (+0x178, +0x208 and so on), nullptr where nothing does. They stand still again when it
    // closes. Those that move only what the task draws itself (+0xa78, +0xb08) are its own business, but end with it,
    // too.
    std::array<Glide*, 8> offsetsX = {};
    std::array<Glide*, 8> offsetsY = {};
    Glide* drawnX = nullptr;
    Glide* drawnY = nullptr;

    bool takesInput = false;        // +0xc4c: while it is open it is the one that gets the input
    bool ignoresParent = false;     // +0xc4f: runs whatever its parent does
    bool asksOnce = false;          // +0xda: requests its files every frame instead of keeping them
    bool holdsLoader = false;       // +0xd9: other files have to wait while it works
    bool visible = true;            // +0xc52
    bool wasVisible = true;         // +0xc53: was visible in the picture that is being wiped away
    bool shownBeforeLoad = false;   // +0xc54
    bool fixedY = false;            // +0xc55: stands at y 0
    uint64_t ownKeys = 0;           // +0xc60: keys it reads itself, taken away from the actions while it is open
    int ownWidth = 0;               // +0xc68, 6c: its design size, 0 = the screen's
    int ownHeight = 0;
    int width = 0;                  // +0xc70, 74: the one in use since START
    int height = 0;
    size_t stackSize = 0;           // +0xe0
    // Its picture was taken because something is about to cover it. It shows in this step, instead of what the task
    // would draw itself; with Covered the task doesn't draw in the steps before that, either. +0xbf8, -1 there = no
    // picture.
    std::optional<DrawStep> capturedStep;

protected:
    FiberTask(TaskList& tasks, Kind kind);

private:
    friend class TaskList;

    void body();
    void close();

    TaskList& tasks_;
    Fiber fiber_;                       // +0x30
    std::string name_;                  // +0xa0
    int id_ = 0;                        // +0xc8
    int childCounter_ = 0;              // +0xcc
    FiberTask* parent_ = nullptr;       // +0xd0
    std::vector<FiberTask*> children_;  // +0xe8, in the order they were registered
    bool endAsked_ = false;             // +0xd8
    int mode_ = -1;                     // +0xc48
    bool mainEntered_ = false;          // +0xc4e
    bool paused_ = false;               // +0xc50
    State state_ = State::Unmade;       // +0xd34
    int bootState_ = 0;                 // +0xd38: 2 = INIT is running, 1 = it has returned
    Kind kind_ = Kind::Fiber;           // +0xd3c
};

// Things a started task forbids or changes for everybody else. The engine asks "does any started task ...?".
enum class TaskRule {
    NoSaving,         // +0xda6
    Selection,        // +0xda7: a choice is open
    NoSkipping,       // +0xda8: not with Ctrl, a key or a swipe
    NoSkipMode,       // +0xda9
    NoRewinding,      // +0xdaa
    HoldsScene,       // +0xdaf: the pictures' movements and the script's waits stand still
    PlainMessage,     // +0xdb1: the message window leaves the variable 0x6594 out
    NoLog,            // +0xdb4
    MouseFlicks,      // +0xdb6: a quick movement of the mouse counts like one of a finger
    NoMenus,          // +0xdb7
    KeepsAutoMode,    // +0xdb8: a click does not end auto mode
    NoLanguageChange,  // +0xdbc
    NoButtonHelp,     // +0xdca
    StillMoves,       // +0xdb9: the script's WAIT for the pictures waits for it, too (Kanon.exe 0x1401ef830)
    // +0xdae: while the scenario's picture changes, the old one is drawn anew in every frame (Kanon.exe 0x1401ee790; the
    // answer 0x14107e15e also counts tasks with afterWipe, see Screen::tasksMoveOldSide()).
    OldPictureMoves,
    // +0xdbb: the player can't hide the window to look at the picture (EvScroll::open, Kanon.exe 0x140219010; the answer
    // is 0x14107e166). Only AllOut sets it.
    NoPictureLook,
    OneTextColour,    // LITBUS_WIN32.exe +0x9ed alone: texts and choices that were read look like new ones (0x472970)
};
inline constexpr int kTaskRules = 17;

// A task with the engine's opening phases and what the scenario needs to know about it (class cTask). All tasks a
// player can see are of this kind; the script's TASK command starts those the game's _task file names.
class Task : public FiberTask {
public:
    enum class Phase { None = 0, Open = 1, Run = 2, Close = 3 };

    // Kanon.exe 0x14015dd30, CARTAGRA.exe 0x1401bae50.
    explicit Task(TaskList& tasks);

    // 8. Kanon.exe 0x14015e050, CARTAGRA.exe 0x1401bb180.
    void start() override;
    // 12: one step of the phases per frame until they are over. Kanon.exe 0x14015de40, CARTAGRA.exe 0x1401baf70.
    void main() override;
    // 18: hands InPicture on to drawInPicture(). Kanon.exe 0x14015e220.
    void draw(DrawStep step) override;
    // 29. Kanon.exe 0x14015e1e0, CARTAGRA.exe 0x1401bb310.
    void resetBase() override;

    // 37: one step of the phases, now. Kanon.exe 0x14015e040, CARTAGRA.exe 0x1401bb170.
    virtual void runPhases();
    // 38: START by the script's TASK command, whose operands wait in the script. Kanon.exe 0x14015e250.
    virtual void startFromScript(ScriptVm& script);
    // 39 (App, system menu and title only) and 40 (system menu only) belong to those classes.
    // 41 to 43: one frame of a phase; true = come back in the next frame. Going on takes a frame, unless the method
    // ends with the base class's one ("return Task::onOpen();"), which goes straight on.
    virtual bool onOpen() { return goOn(); }
    virtual bool onContinue() { return goOn(); }
    virtual bool onClose() { return goOn(); }
    virtual void drawInPicture() {}      // 44: drawing inside the scenario's own picture
    virtual void onPictureOpening() {}   // 45: a new scenario picture begins to appear
    // 46: every frame of it. Kanon.exe 0x14015e230
    virtual void onPictureFrame() {
        if (visible) wasVisible = true;
    }
    virtual void onPictureShown() {}     // 47: the new picture takes over
    virtual void onWipeDone() {}         // 48: the old one is gone
    virtual void writeState(Bytes& /*out*/) {}      // 49: the scenario's state for a save
    virtual void readState(ByteReader& /*in*/) {}   // 50
    // LITBUS_WIN32.exe has those two for every task (its slots 38 and 39), without a length, so each takes exactly what it wrote;
    // and once more, when all of them are through, slots 40 and 41.
    virtual void writeStateLate(Bytes& /*out*/) {}
    virtual void readStateLate(ByteReader& /*in*/) {}
    virtual void writeSave(Bytes& /*out*/) {}       // 51: the rest of a save file
    virtual void readSave(ByteReader& /*in*/) {}    // 52
    // 53: after a load, once the fields are back; true = not done, call again in the next frame.
    virtual bool rebuild() { return false; }
    virtual void unusedAfterLoad() {}    // 54 (called by a broadcast nobody listens to)
    virtual void onJump() {}             // 55: the scenario jumps (load, undo): drop what belongs to the old scene
    virtual void onSleep() {}            // 56: the machine goes to sleep (not: the app is paused, Engine::suspend())
    virtual void onWake() {}             // 57: it is back, and so are the sound devices
    virtual void onScriptInit() {}       // 58
    virtual void onStateRestored() {}    // 59: last step of a load
    virtual void writeConfig(Bytes& /*out*/) {}      // 62: config.dat, a block of its own
    virtual void readConfig(ByteReader& /*in*/) {}   // 63
    virtual void writeSystem(Bytes& /*out*/) {}      // 64: the system data
    virtual void readSystem(ByteReader& /*in*/) {}   // 65
    virtual void onScenarioStart() {}    // 66: the scenario starts from a new place
    virtual void onBackToTitle() {}      // 67
    virtual void afterBackToTitle() {}   // see TaskRules; CARTAGRA.exe 68: right after the other for the same task
    virtual void onLanguageChange() {}   // 68 (CARTAGRA.exe 69, and so on)
    virtual void onMinimisedChange() {}  // 70: the window was minimised or came back
    virtual void onNewLine() {}          // 71: the message window has a new line
    virtual void unusedBroadcast() {}    // 72 (called by a broadcast nobody listens to)
    virtual void onMessageStart() {}     // 73
    virtual void onMessageClear() {}     // 74
    virtual void onSkipAsked() {}        // 75: the player wants the message, the wait or the movement to be over
    virtual void onLayersSwapped(int /*a*/, int /*b*/) {}  // 76: two picture layers were exchanged
    virtual void onLongStep(int /*step*/, int /*percent*/) {}  // 77: a long piece of work gives a frame back
    virtual void onAppMain() {}          // CARTAGRA.exe only, its 79 (empty in every class)
    // 78: the walk ahead has come to a TASK command for this task (Script::askForCommand()); the plain one queues its files.
    // Kanon.exe 0x14015e260.
    virtual void scriptCommand(ScriptVm& script);
    // 80: Script::findPlace() (Kanon.exe 0x140189fc0) has come to this task's TASK command, which stands in `look`; `into` is
    // the state whose place it is. Only cCustomSelectBase does something (Kanon.exe 0x14020c390, CARTAGRA.exe 0x140271460): it
    // reads its choice from `look` and gives the first text of it to `into`.
    virtual void scriptCommandAhead(ScriptVm& /*into*/, ScriptVm& /*look*/) {}
    // 81 (wanted by MessageLog, Kanon.exe 0x14003a740 at 0x14003cbd0): the task's part of the history as lines of the
    // message log: it lays them out in `into`; a line's user[0] is its voice or 0. `context` is the history's entry.
    virtual void writeLog(Text& /*into*/, ScriptVm& /*context*/, int /*language*/) {}
    // 82. Kanon.exe 0x140023ce0.
    virtual void setStartedInScript(bool started) { startedInScript = started; }

    Phase phase() const { return phase_; }
    // Started, and still in the phase that opens it: the message window and the script wait for the screen then. Kanon.exe
    // 0x140060910.
    bool opening() const { return startedWithParents() && usesPhases && phase_ == Phase::Open; }
    // The order in which the tasks were made (+0xdd0).
    int number() const { return number_; }
    // The script may go on past the TASK command that started it. Kanon.exe 0x14015e160, CARTAGRA.exe 0x1401bb290.
    bool scriptMayGoOn() const;
    bool& rule(TaskRule rule) { return rules[static_cast<size_t>(rule)]; }

    bool usesPhases = false;          // +0xd98; set by the class, or by the first runPhases() from outside
    bool scriptWaits = true;          // +0xdad: the script waits until the task's files are there
    bool survivesEndAll = false;      // +0xda5
    bool commandsInOrder = false;     // +0xdb2: TASK commands for it wait for the reader
    // What the looks ahead in the script make of its TASK commands. +0xdc7 / CARTAGRA.exe +0xd37: they go past them for the next
    // picture and the next voices. +0xdc8 / +0xd38: a message block, or a line without a window, goes on over them.
    bool overPictures = false, overMessages = false;
    // +0xdb3: the looks ahead for the next text stop at its TASK command, as at a choice. cCustomSelectBase sets it (Kanon.exe
    // 0x14020ba10); read by 0x1402072a0, 0x1402079f0, 0x1402081c0 and the message window's slot 12.
    bool stopsLooks = false;
    // +0xdcc: its TASK command counts as a choice for "next choice" (Kanon.exe 0x1402081c0). cCustomSelectBase sets it, too.
    bool countsAsChoice = false;
    // Only CARTAGRA.exe, +0xd3e, its choices, the plain ones and its own screens: skipping is not ended by a click or a question over it.
    bool skippingGoesOn = false;
    bool drawsInPicture = false;      // +0xdc0: draws inside the scenario's picture; the tasks of the game itself do
    bool hasPictureDrawer = false;    // +0xc51: cScreen has been given its two drawing objects
    uint8_t pictureLayer = 0;         // +0xc56: where in the picture
    uint8_t pictureGroup = 8;         // +0xc57
    int16_t pictureOrder = 0;         // +0xc58
    bool startedInScript = false;     // +0xdc3: open as far as the scenario's state goes
    int arrayIndex = 0;               // +0xdd4: n of "Name[n]" in the _task file
    // Hiding and showing together with the next picture (DRAW): 1 asked, 2 at the wipe's end. +0xdbd, +0xdbe
    uint8_t leaveWithPicture = 0;
    uint8_t showWithPicture = 0;
    uint8_t afterWipe = 0;            // +0xdbf: 1 hide, 2 end
    // +0xdc2: the pair of numbers a load brings back is copied into the ones in use before rebuild().
    bool hasNumbers = false;
    std::array<int, 2> numbers = {0, 0};       // +0xdf8, fc
    std::array<int, 2> savedNumbers = {0, 0};  // +0xe08, 0c
    // ---- for the scenario's state in a save (SavedState, context_save.cpp; Kanon.exe 0x140181a90, 0x140186480)
    // The pair is a picture's group and index; with them goes a third number, and a mark that the three are set. A number
    // that isn't set is 0xcccccccc.
    static constexpr int kNumberUnset = static_cast<int>(0xcccccccc);
    int thirdNumber = 0;              // +0xe00
    bool numbersSet = false;          // +0xe04
    int savedThirdNumber = 0;         // +0xe10
    bool savedNumbersSet = false;     // +0xe14: nothing in the state's reader sets it
    bool savedMark = false;           // +0xc4d: only saved and restored
    bool startedInState = false;      // +0xdc4: what startedInScript was in the state that was read last
    bool tookInputInState = false;    // +0xdc5: what takesInput was in it
    // ---- for the TASK command (commands_flow.cpp, case 124 of Kanon.exe 0x14018de40)
    // +0xdc1 / CARTAGRA.exe +0xd31: a class's own mark (no class of Kanon.exe sets it): a TASK command reaches startFromScript()
    // only while numbersSet is 0 and no state is being put back; else the script waits at it until scriptMayGoOn().
    bool commandOnlyOnce = false;
    bool inFirstCommand = false;      // +0xe07 / +0xd7f: set around startFromScript() in that case
    bool waitedStart = false;         // CARTAGRA.exe +0xbc5 (see ScriptRules::startsWaitedTaskAgain): its fifth bit in a state
    bool rebuilding = false;          // +0xdf0: the last rebuild() was not done
    // +0xdd8 / +0xd4c: how far the task is; each class counts its own steps. A START and a reset put it and holdsScript to 0.
    int32_t step = 0;
    // +0xddc: while it isn't 0 the script runs no commands: cScript's frame looks at the message window's and the screen's
    // (Kanon.exe 0x1401f96a0: 0x14111842c, 0x1412aaf7c).
    int32_t holdsScript = 0;
    // The phase Run is over, onClose() runs from the next step on: cScript writes +0xd9c = 3 into the dialog of a jump that
    // has stood for 120 frames (Kanon.exe 0x1401f96a0).
    void beginClose() { phase_ = Phase::Close; }
    // A task that was closing runs on: cScript writes +0xd9c = 2 into itself when a state is put back while it closes
    // (Kanon.exe 0x140204e60).
    void runOn() { phase_ = Phase::Run; }
    std::array<bool, kTaskRules> rules = {};

protected:
    // The opening phase begins again with the next step: cScreen writes +0xd9c = 1 when it is asked for another picture
    // while it is open (Kanon.exe 0x1401edcf0, 0x1401f1100).
    void openAgain() { phase_ = Phase::Open; }
    // What the plain phase methods do: this phase is over, and the next one begins in the same frame.
    bool goOn() {
        straightOn_ = true;
        return false;
    }

private:
    friend class TaskList;

    void stepPhases();

    Phase phase_ = Phase::None;  // +0xd9c
    bool straightOn_ = false;    // +0xdf1
    int number_ = 0;             // +0xdd0
};

// Where the exes differ. The defaults are Kanon.exe's. LOOPERS.exe and SummerPocketsRB.exe can't be read: theirs come
// from their method tables and the sizes of their functions.
struct TaskRules {
    // Every task is told afterBackToTitle() right after onBackToTitle(). CARTAGRA.exe 0x1401bbfc0, LUNARiA.exe
    // 0x14015a400, AIR.exe 0x14015fd10; Kanon.exe (0x14015eea0) and LOOPERS.exe have no such method.
    bool afterBackToTitle = false;
    // Every task draws DrawStep::Backdrop before the scenario's picture, in every frame. Only CARTAGRA.exe
    // (0x14031b270) and SummerPocketsRB.exe; LUNARiA.exe and AIR.exe have SceneTop, but not this one.
    bool drawsBackdrop = false;
    // When a page opens, its open children come before it at once. LUNARiA.exe (0x1400c4230) and LOOPERS.exe only go by
    // the run order, which has them behind the page from the next frame on.
    bool childTakesInput = true;
    // After a load only a task that the script has started takes its saved numbers back. CARTAGRA.exe 0x1401bba50; the others
    // (Kanon.exe 0x14015e930) give them to every task that has numbers.
    bool numbersOnlyIfStarted = false;
    // The old side of a transition has what the tasks draw at DrawStep::Message, too, in front of all their scenes.
    // LITBUS_WIN32.exe 0x472550.
    bool oldPictureHasMessage = false;

    static TaskRules kanon() { return {}; }
    static TaskRules cartagra() { return {true, true, true, true}; }
    static TaskRules summerPockets() { return {true, true, true, true}; }
    static TaskRules air() { return {true, false, true}; }
    static TaskRules lunaria() { return {true, false, false}; }
    static TaskRules loopers() { return {false, false, false}; }
    // LITBUS_WIN32.exe 0x4386e0, 0x439640, 0x439c50. Its phases 1 to 8 (0x4398f0) are our Scene, Covered, SceneOver, Message,
    // Menu, Popup, Overlay and Window.
    static TaskRules littleBusters() { return {false, false, false, false, true}; }
};
TaskRules taskRulesFor(LucaGame game);  // Kanon's for an unknown one

// What the tasks need from the rest of the engine. All hooks have a plain version, for tests.
class TaskHost {
public:
    virtual ~TaskHost() = default;
    virtual FileLoader& files() = 0;
    // The state of the drawing that every task may expect when its draw() is called. Kanon.exe 0x140271860.
    virtual bool drawsIntoRender() const { return false; }  // Kanon.exe 0x1405b3c26
    virtual void resetDrawState() {}
    // Draws the picture a task was captured into (capturedStep). Kanon.exe 0x140119f30.
    virtual void drawCaptured(FiberTask& /*task*/) {}
    // The scenario is being run through without showing anything (a load, a jump). Kanon.exe 0x140095bf0.
    virtual bool scenarioHidden() { return false; }
    // Makes the objects that draw the task inside the scenario's two pictures. Kanon.exe 0x14015e330.
    virtual void makePictureDrawer(Task& /*task*/) {}
    // The offset that is added to everything drawn (Kanon.exe 0x140b9d67c, 0x140b9d680).
    virtual std::array<float, 2> drawOffset() { return {0.0f, 0.0f}; }
    virtual void setDrawOffset(std::array<float, 2> /*offset*/) {}
};

// All tasks, the order they run in, and everything the engine does for them in a frame (the exe's functions around
// cFiber and cTask, and its global variables).
//
// The run order is rebuilt in every frame. It holds the first task (App) and its children in the order they were
// registered, and behind each OPEN task that task's own children. The last open task in it that takes input is the
// active one: the only one that gets the player's input.
class TaskList {
public:
    TaskList(TaskHost& host, int screenWidth, int screenHeight, TaskRules rules = {});

    // ---- making tasks

    // Makes the task known by its name; its parent is the current task. A second call gives it one more parent, after
    // which it runs whatever its parents do. Kanon.exe 0x1400c4ef0, CARTAGRA.exe 0x14011e8c0.
    void registerTask(FiberTask& task, std::string_view name);
    // The same for a cTask, which also joins the list the broadcasts go through. In the exe this is written out at
    // every place (CARTAGRA.exe 0x1401bd270).
    void add(Task& task, std::string_view name);
    // The game's own tasks (Kanon.exe 0x1402f62f0, CARTAGRA.exe 0x140358d90 register them) come into that list with
    // numberGameTasks(), which also gives them the numbers the script's TASK command uses: `names` is the _task file of
    // SCRIPT.PAK, names ended by a 0. Kanon.exe 0x140180d40.
    void addGameTask(Task& task, std::string_view name);
    void numberGameTasks(ByteSpan names);
    // From 1 on; nullptr for a number without a task. Kanon.exe 0x1410b5a30.
    Task* byScriptNumber(int number) const;
    const std::vector<Task*>& scriptTasks() const { return scriptTasks_; }
    // The game's own tasks in the order they were added: the order of their bits in a saved state. Kanon.exe 0x1410b5970.
    const std::vector<Task*>& gameTasks() const { return gameTasks_; }

    const std::vector<Task*>& all() const { return tasks_; }
    FiberTask* first() const { return static_cast<FiberTask*>(run_.first); }

    // The task whose method is being called; new parts belong to it. Kanon.exe 0x140633c58.
    FiberTask* current() const { return current_; }
    void setCurrent(FiberTask* task) { current_ = task; }
    // The task that gets the input, nullptr if none does. Kanon.exe 0x140633c40.
    FiberTask* active() const { return active_; }
    // All INITs are done. Kanon.exe 0x140633c34.
    bool running() const { return running_; }
    // Keys the open tasks read themselves. Kanon.exe 0x140633c38.
    uint64_t ownKeys() const { return ownKeys_; }
    bool loaderHeld() const { return loaderHeld_; }
    // Tasks are being rebuilt after a load. Kanon.exe 0x140593b5b.
    bool rebuilding() const { return rebuilding_; }
    int screenWidth() const { return screenWidth_; }
    int screenHeight() const { return screenHeight_; }
    TaskHost& host() const { return host_; }
    const TaskRules& rules() const { return rules_; }

    // Links a part to the current task, unless it is in a list already. Kanon.exe 0x14014a8a0, CARTAGRA.exe
    // 0x1401a7550.
    void link(ObjectLink& object);
    // Links it to a list of the caller's.
    void link(ObjectLink& object, ObjectLink::List& list);

    // ---- one frame, in this order (see runFrame)

    // Runs the INITs, one turn of one task per call. True while there is more to do. Kanon.exe 0x1400c75c0.
    bool bootStep();
    // Rebuilds the run order and finds the active task. Kanon.exe 0x1402b89d0 and 0x1400c5840.
    void sort();
    void frameStart();      // slots 21, 22
    void beforeFibers();    // slot 1
    void runFibers();       // every started task runs until it gives the frame back; slot 2 of its parts
    void afterFibers();     // slots 15, 23
    void prepareDraw();     // slots 3, 16. Kanon.exe 0x1400c7710
    void afterCapture();    // slot 17
    void draw(DrawStep step);  // slot 18. Kanon.exe 0x1400c77d0, CARTAGRA.exe 0x1401207e0
    void afterScene();      // slots 20, 24
    void beforePresent();   // slot 28

    // ---- questions and broadcasts

    // Kept until the next forgetAnswers() (twice a frame), except for the first two. Kanon.exe 0x14015eaa0 to
    // 0x14015f390; Selection 0x14015eb00.
    bool anyTask(TaskRule rule);
    void forgetAnswers() { answers_.fill(-1); }

    // The parents and the active task again, after something was opened or closed. Kanon.exe 0x1400c5bc0.
    void settleParents();
    // Kanon.exe 0x1400c7a10, CARTAGRA.exe 0x140120a20, LUNARiA.exe 0x1400c4230.
    void findActive();

    // The script may go on: every task but `except` lets it. Kanon.exe 0x14015e500, 0x14015e5a0.
    bool scriptMayGoOn(const Task* except = nullptr) const;
    // Kanon.exe 0x14015e670.
    void endAll();
    // The same for the game's own tasks only: the exe's function gets the list, and a page that has played a scene gives it
    // 0x1410b5970 (Kanon.exe 0x140021f20, CARTAGRA.exe 0x1411ba800).
    void endGameTasks();
    // Every frame of a change of the scenario's picture. Kanon.exe 0x14015e730.
    void pictureFrame();
    // Draws the tasks as they were in the old picture. Kanon.exe 0x14015e820.
    void drawOldPicture(const Task* except = nullptr);
    // DrawStep::Behind belongs to the scenario's picture: the new one asks for it with draw() (Kanon.exe 0x1401e6fa0),
    // the one that is being wiped away with this. Kanon.exe 0x1401e7080, CARTAGRA.exe 0x14024bfa0.
    void drawOldBehind();
    // After a load, once a frame until it returns false. Kanon.exe 0x14015e930, CARTAGRA.exe 0x1401bba50.
    bool rebuildAfterLoad();
    // The same for the tasks whose rebuild() was not done the last time (Task::rebuilding), once a frame: the first step of
    // cScript's rebuild. True while one is left. Kanon.exe in 0x1401f96a0, CARTAGRA.exe in 0x14025e6d0.
    bool rebuildUnfinished();
    // Offers a window message to the open tasks, from the first one down. Kanon.exe 0x1400c79b0.
    bool windowMessage(uint32_t message, uint64_t wParam, int64_t lParam);

    void sleep();             // 56, started. Kanon.exe 0x14015eda0
    void wake();              // 57, started. Kanon.exe 0x14015ee20
    void backToTitle();       // 67, all. Kanon.exe 0x14015eea0, CARTAGRA.exe 0x1401bbfc0
    void languageChanged();   // 68, started. Kanon.exe 0x14015eef0
    void minimisedChanged();  // 70, all. Kanon.exe 0x14015ef70
    // The game's window is minimised: what runFrame() was last told. Kanon.exe 0x140ba2880, CARTAGRA.exe 0x140be5488, LUNARiA.exe
    // 0x140ba7ecc, AIR.exe 0x140bad288.
    bool windowMinimised = false;
    void layersSwapped(int a, int b, bool scriptLoading);  // 76. Kanon.exe 0x14015f010
    // Calls something for every task with that task as the current one: the other broadcasts (45, 47 to 55, 58, 59, 62
    // to 66, 71 to 75, 77), which their areas make.
    void forEach(const std::function<void(Task&)>& call);
    void forEachStarted(const std::function<void(Task&)>& call);

    // For the end of the program: gives every fiber's stack back, the last registered task first. Call it before the
    // tasks are destroyed: an unfinished MAIN has objects on its stack that may use the task's fields.
    void stop();

private:
    friend class FiberTask;
    friend class Task;

    // Puts `task` in front of `before`, or at the end.
    void insert(ObjectLink& object, ObjectLink* before);
    void placeChildren(FiberTask& parent);
    void settleChildren(FiberTask& parent);
    bool offerMessage(FiberTask& task, uint32_t message, uint64_t wParam, int64_t lParam);
    template <typename F>
    void overParts(FiberTask& task, F call);
    void forget(FiberTask& task);

    TaskHost& host_;
    TaskRules rules_;
    int screenWidth_;
    int screenHeight_;
    std::vector<FiberTask*> everything_;  // Kanon.exe 0x141048130: in the order they were registered
    std::vector<Task*> tasks_;            // Kanon.exe 0x14107e0b0
    std::vector<Task*> gameTasks_;        // Kanon.exe 0x1410b5970
    std::vector<Task*> scriptTasks_;
    ObjectLink::List run_;                // Kanon.exe 0x1410441d0
    FiberTask* current_ = nullptr;
    FiberTask* active_ = nullptr;
    FiberTask* booting_ = nullptr;  // Kanon.exe 0x140633c50
    int idCounter_ = 0;             // Kanon.exe 0x140633c48
    int numberCounter_ = 0;         // Kanon.exe 0x14107e140
    uint64_t ownKeys_ = 0;
    bool running_ = false;
    bool loaderHeld_ = false;  // Kanon.exe 0x140633c4c
    bool rebuilding_ = false;
    std::array<int8_t, kTaskRules> answers_;
};

// The parts of a frame that aren't tasks, in the order runFrame calls them. Kanon.exe 0x1402b7310 from 0x1402b89d0 on,
// CARTAGRA.exe 0x14031b270.
class FrameHost {
public:
    virtual ~FrameHost() = default;

    enum class Capture { None, Scene, SceneAndMessage };  // up to DrawStep::SceneTop, or to Message

    // The window's title and the mouse cursor; true = the window is minimised.
    virtual bool beginFrame() { return false; }
    virtual void soundTick() {}  // twice a frame. Kanon.exe 0x140157d20
    virtual void readMouse() {}  // before the run order is made. Kanon.exe 0x1402840c0
    // Keys and pad, then touch, then what they mean for skipping. Kanon.exe 0x14014ac70, 0x1402a3350, 0x140095770.
    virtual void readKeysAndTouch(uint64_t /*ownKeys*/) {}
    // Any other input ends skipping and rewinding (Kanon.exe 0x1402b9190 on).
    virtual void endSkipByInput() {}
    // The tasks have run, the drawing hasn't begun (CARTAGRA.exe 0x14031b270: a click ends skipping only here).
    virtual void afterTasks() {}
    // The app went to sleep, or came back: true once each.
    virtual bool wentToSleep() { return false; }
    virtual bool wokeUp() { return false; }  // the host has made the sound devices again
    // A picture of the scene is wanted (for a save, or for a menu to stand in front of).
    virtual Capture captureAsked() { return Capture::None; }
    virtual void beginCapture() {}
    virtual void endCapture() {}
    virtual void beginScene() {}
    // Draws the capture, if there is one. In the frame it was made in it stands for the steps it holds. True = done;
    // false = there is none, or it is still fading in (CARTAGRA.exe then has the tasks draw their Backdrop).
    virtual bool drawCapture() { return false; }
    // What the frame puts between the tasks: before Menu the scene's fades, before Popup the shade behind pop-ups,
    // before Overlay the fades over everything, before Window the picture goes into the window.
    virtual void beforeStep(DrawStep /*step*/) {}
    virtual void endScene() {}
    virtual void housekeeping() {}  // the config file when something has changed, a wanted screenshot
    virtual void present() {}       // waits for the display. Kanon.exe 0x1402719a0
};

// One turn of the main loop. `minimised` keeps the window's state between frames; start with false.
void runFrame(TaskList& tasks, FrameHost& host, FrameClock& clock, bool& minimised);

}  // namespace nyan::luca
