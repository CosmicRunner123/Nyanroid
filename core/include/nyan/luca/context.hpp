#pragma once

// The script context as the exes have it: ScriptVm holds what the script machine itself works with, Context adds
// everything the commands and the tasks keep in the same structure: the message on show, its voice, choices, waits,
// sounds, colours, the records of pictures and layers.
//
// Offsets are Kanon.exe's / CARTAGRA.exe's. LUNARiA.exe and AIR.exe: up to +0xb5c as Kanon.exe, from the music's record on
// 0x28 more, +0x1ca4 to +0x1cb0 0x2c more. The structure: Kanon.exe main 0x1414d1db8 (0x25a0 bytes), CARTAGRA.exe
// 0x14164f780, LUNARiA.exe 0x141564af8, AIR.exe 0x141581c38.
//
// Not here, because nothing in the exes uses them: +0x123, +0xb40, +0xb49 to +0xb4d (a second set of marks, never changed),
// the ten 16-bit numbers at +0x1c90 / +0x1bf0, CARTAGRA.exe's +0x5c (never set). Left out: +0x128 and +0x14c, the
// developers' trace. +0xb5c is the place of the context's memory, which here is its own.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include <functional>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/save_file.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/sound_player.hpp"

namespace nyan::luca {

class Engine;
class SaveReader;
class SaveWriter;
class Style;
class TaskList;
enum class LucaGame;

// Variables that belong to the engine and are looked at in more than one place (script.md 13.14 has all of them). Those of
// the machine are in script_vm.hpp. "c" after a number: CARTAGRA.exe only.
inline constexpr EngineVar kVarJumpPointDue{26001};      // 1: a script begins, its jump point is still to come
inline constexpr EngineVar kVarMessageEndsAlone{26002};  // a message ends by itself 120 frames after it is typed
inline constexpr EngineVar kVarTextAtOnce{26004};        // no typing
inline constexpr EngineVar kVarNoQuickSave{26005};       // quick save and quick load are refused, with a notice
inline constexpr EngineVar kVarNoQuickSaveQuietly{26006};
inline constexpr EngineVar kVarNoWayBack{26008};         // nothing to go back to
inline constexpr EngineVar kVarNoLookAhead{26009};
inline constexpr EngineVar kVarNoLog{26010};             // c: the message log is refused
inline constexpr EngineVar kVarNoSkipping{26013};        // waits are not shortened, no run mode begins
inline constexpr EngineVar kVarNoEndActions{26015};      // the script's end asks for no save and clears no pictures
inline constexpr EngineVar kVarAskSaveOnce{26016};       // the end asks for a save only if this script had never ended before
inline constexpr EngineVar kVarMovieNext{26017};         // a film comes next: set at a message's end
inline constexpr EngineVar kVarRunsBehindDialogs{26019};
inline constexpr EngineVar kVarWholeBlockAtOnce{26023};  // a message block is laid out as a whole at its first message
inline constexpr EngineVar kVarPagesAlone{26025};        // the pages of this message follow each other without a click
inline constexpr EngineVar kVarNotOnlyVoiced{26028};     // with kVarReadingAhead: lines without a voice are wanted, too
inline constexpr EngineVar kVarOldPictureMoves{26032};   // the old picture is drawn anew in every frame of a wipe
inline constexpr EngineVar kVarMusicNotHeard{26033};     // BGM doesn't mark the music as heard
inline constexpr EngineVar kVarFullLayersCut{26034};     // a layer as large as the screen cuts pictures like any other
inline constexpr EngineVar kVarHidesMouse{26035};        // the mouse cursor hides by itself while the script has the input
inline constexpr EngineVar kVarPicturesAtOnce{26039};    // DRAW takes all pictures in one frame, however long it takes
inline constexpr EngineVar kVarRunsWhileHidden{26040};   // the script runs on while the window is hidden
inline constexpr EngineVar kVarSystemDataAtEnd{26044};   // c: the end writes the system data and doesn't ask for a save
inline constexpr EngineVar kVarJumpGoal{30003};          // what a jump goes to: 1 choices, 2 jump points
inline constexpr EngineVar kVarNoHistory{30009};         // a message block without a log
inline constexpr EngineVar kVarWindowStaysClosed{30010}; // 1; CLOSE_WINDOW makes it 2, the next MESSAGE 1 again
inline constexpr EngineVar kVarVoiceBase{30011};         // not 0: every voice is replaced by 30011 + 30012
inline constexpr EngineVar kVarVoiceOffset{30012};
// Those from 30001 on are read without a sign, so the exes cast one that can be below 0 to 16 bits: a -1 reads as 65535.
inline constexpr EngineVar kVarTypingSpeed{30020};       // of this message, 16ths of a frame per letter; c: below 0 = not set
inline constexpr EngineVar kVarPictureNotSeen{30022};    // the next CG is not marked as seen
inline constexpr EngineVar kVarVoiceLeast{30024};        // ms a voice has to have played before the next may start; -1 = usual

// A text the script has put on the screen, in all languages. The exe keeps pointers into the script; here it is a copy, with
// the place it came from.
struct ShownText {
    // In the script, of the first language: the text itself, behind its length; an empty text's length. -1: no text.
    int32_t offset = -1;
    std::array<std::u16string, kMostLanguages> text;
    // The exes keep a pointer: what is on show may be from the script that called the one that runs now.
    std::shared_ptr<const ScriptFile> script;

    // What a state has of it: the place less the start of the script that runs now. For a text of another script the exes write what
    // the two happen to be apart in memory, a place that is no good; here it is 0, no text.
    int32_t placeIn(const std::shared_ptr<const ScriptFile>& now) const { return !script || script == now ? offset : 0; }

    bool given() const { return offset >= 0; }
};

// What is on show to be read, and how far the player is in it: a message "block" is a run of MESSAGEs that go on in the same
// window (the mark "cont"), up to 16. Emptied by Context::endBlock().
struct ShownBlock {
    static constexpr int kTexts = 16;
    enum : int32_t {
        kNothing = 0,
        kMessage = 1,          // MESSAGE
        kLogLine = 2,          // LOG_BEGIN
        kChoice = 100,         // SELECT
        kChoiceOfTask = 101,   // a choice made by a task: Context::taskNumber (Kanon.exe 0x14020bb70, CARTAGRA.exe 0x140271090)
        kQuestion = 102,       // cInfoSelect of LITBUS_WIN32.exe (0x54ec00), and its cLb (0x5d70c0): their texts lie in the exe
    };

    int32_t what = kNothing;   // +0x1ca4 / +0x1c08; -1 between a script's START and its first text (Kanon.exe 0x1401f79d0)
    int32_t index = 0;         // +0x1ca8 / +0x1c0c: the text on show
    // - / +0x1c10: CARTAGRA.exe: -1 while a message is shown, = index after a jump or LOG_BEGIN; what a save shows of the
    // block goes by it (0x1403594b0).
    int32_t jumpedTo = -1;
    int32_t windowFrom = 0;    // +0x1cac / +0x1c14: the text the window has begun with
    int32_t pageFrom = 0;      // +0x1cb0 / +0x1c18: the first text of the page on show, set when a page is laid out
    std::array<ShownText, kTexts> texts;     // +0x1cb8 / +0x1c20
    // +0x2438 / +0x23a0: the texts' numbers, for the read flags. They stay when the texts are emptied.
    std::array<int32_t, kTexts> numbers{};
    // - / +0x1c04 (LUNARiA.exe, AIR.exe +0x1ccc): how many texts the state had that was read last. Kanon.exe doesn't keep it.
    int32_t textsRead = 0;
};

// What the script waits for between two commands. Frames are the picture's (FrameClock's step), ms the clock's.
struct ScriptWaits {
    double frames = 0.0;           // +0x2490 / +0x23f8: WAIT_COUNT with mode 2 (see Context::holdFor)
    double pictureFrames = 0.0;    // +0x2498 / +0x2400: WAIT with frames, WAIT_COUNT, WAIT_BSKIP
    bool skipScope = false;        // +0x24a0 / +0x2408: between SKIP_SCOPE_BEGIN and _END
    int32_t skipSwitch = 0;        // +0x24a4 / +0x240c: WAIT_BSKIP runs
    double effectFrames = 0.0;     // +0x24a8 / +0x2410: SE_WAIT_COUNT
    int32_t effectChannel = 0;     // +0x24b0 / +0x2418: its channel, -1 = all
    int32_t countMode = 0;         // +0x24b4 / +0x241c: below 0 = nothing shortens the wait, and all skipping ends
    int64_t timeBegan = 0;         // +0x24b8 / +0x2420: WAIT_TIME, ms
    int32_t time = 0;              // +0x24c0 / +0x2428: ms after timeBegan
    int32_t timeMode = -1;         // +0x24c4 / +0x242c
    bool untilEffectsEnd = false;  // +0x24c8 / +0x2430: until all 24 effect channels are silent. Nothing sets it in K
    bool pictureFlag = false;      // +0x2504 / +0x246c: WAIT's flag 4
    double counterBegan = 0.0;     // +0x2588 / +0x24f0: COUNTER_WAIT's clock, frames
};

// The choice the script is at, and what tells one time at the same choice from the next.
struct ChoiceState {
    int32_t item = 0;       // +0x2480 / +0x23e8: chosen or selected; after going back the one to select again
    int32_t id = -1;        // +0x2500 / +0x2468: SELECT's third operand, to find its place again; -1 = no choice is open
    int32_t number = -1;    // +0x2570 / +0x24d8: the place of its flags
    int32_t repeat = 0;     // +0x256c / +0x24d4: how often the same number has come, added to it (numbers without a group)
    std::array<uint8_t, 100> groupCounts{};  // +0x2507 / +0x246f: the same by group of `_select_count`
    // For looking ahead only (Kanon.exe 0x1401a2560): the last three numbers passed, and how many it were in all.
    int32_t passed = 0;                             // +0x24d0 / +0x2438
    std::array<int32_t, 3> lastPassed{-1, -1, -1};  // +0x24d4 / +0x243c
};

// Everything of a context but the script machine's part and the records of the pictures: what both kinds of copy take over.
struct ContextFields {
    // ---- the message or choice on show
    MessageMarks marks;             // +0xb44 / +0xb44: of the last MESSAGE, or of a choice (the usual ones)
    int32_t makersLine = 0;         // +0xb50 / +0xb50: MESSAGE's last operand, the makers' line number * 10
    bool blockWaited = false;       // +0xb54 / +0xb54: a text of this block had the mark "wait"
    bool windowOnShow = false;      // +0x124 / +0x124: the script has opened the message window and not closed it
    ShownBlock shown;
    int32_t voice = 0;              // +0x2478 / +0x23e0: of the message on show, in VOICE.PAK: what the voice key repeats; 0 = none
    int32_t voiceLine = 0;          // +0x247c / +0x23e4: the source line it stands in
    int32_t logTextNumber = -1;     // +0x24fc / +0x2464: LOG_BEGIN's text, read once the line is over (olderText is +0x24f8)
    bool drawnSinceText = false;    // +0x2575 / +0x24dd: DRAW came after the last message. Nobody reads it in K
    ChoiceState choice;
    int32_t taskNumber = 0;         // +0x2484 / +0x23ec: of the last TASK command's task
    int32_t otherTaskNumber = 0;    // +0x2488 / +0x23f0: the log prefers it when it isn't 0; nothing in the exes sets it

    // ---- going on and going back
    // +0x24e8 / +0x2450: in a state of the undo ring: how many entries of the history lie behind it. In the main context: how
    // many have come since the newest one.
    int32_t historySinceUndo = 0;
    // +0x2505 / +0x246d: what kind of place this state is: 1 a choice or a JUMPPOINT with another operand than 0, 2 the
    // beginning of a scenario (JUMPPOINT 0), 0 neither.
    uint8_t jumpPointKind = 0;
    int32_t undoPending = 0;        // +0x2506 / +0x246e: 0 = no undo state is kept ready, else 1 + the history entries since
    bool placeUnsure = false;       // +0x2574 / +0x24dc: a text of the state that was read lies outside of its script
    bool recordsOnly = false;       // +0x2576 / +0x24de: commands change the records and nothing on the screen
    ScriptWaits waits;
    int32_t voicesToPass = 0;       // +0x24cc / +0x2434: counted down by reading ahead, 0 or 3 at its start; nothing asks for it

    // ---- sounds: what the script last said about each channel. The main context's are ScriptSounds' (sound_player.hpp).
    SoundRecords sounds;            // +0xb60, +0xc10, +0x24e0 / +0xb88, +0xc30, +0x2448
    int32_t volumeSet = 0;          // +0xb58 / +0xb58: which of the sets of character volumes counts (CHAR_VOLUME)

    // ---- the screen
    // +0x2578 / +0x24e0: SEPIA_COLOR; the next DRAW hands it to the screen. A saved state has three bytes of each.
    SepiaTone sepia;

    // ---- the tasks
    // +0xb20 / +0xb20: 32-bit variables that tasks keep with the script (the exe's cScrVar: six text tasks of Cartagra, two
    // effects of LUNARiA). Their places are given out in the order the tasks make them; see Script::newTaskValue().
    std::vector<int32_t> taskValues;

    // ---- the game's version, of the save that was loaded and of the state in it. Not in Kanon.exe. Nothing compares them.
    std::string saveVersion;        // - / +0xb64, at most 15 bytes
    std::string stateVersion;       // - / +0xb74
};

// Where the exes' contexts differ.
struct ContextRules {
    RecordForm records;
    // What SEPIA_COLOR is at the beginning (Style::sepia; Kanon.exe 0x141642778).
    SepiaTone sepia;
    // A context that was reset or copied has no typing speed of its own: variable 30020 is -1. CARTAGRA.exe 0x1401de760,
    // 0x1401defa0, 0x1401e0d90; else it is 0 after a reset and a copy has the original's.
    bool typingSpeedUnset = false;
    // Resetting the main context resets the tasks' values, too. CARTAGRA.exe 0x1401de760.
    bool resetsTaskValues = false;
    // The words the dictionary knows of what is being said stand in so many variables from this one on, and go with the message
    // block. LITBUS_WIN32.exe 0x490df0, [0xf5e92c].
    int sceneWords = 0, sceneWordCount = 0;
};
ContextRules contextRulesFor(LucaGame game, const Style& style);

class Context : public ScriptVm, public ContextFields {
public:
    // Kanon.exe 0x14015db40, CARTAGRA.exe 0x1401baba0, LUNARiA.exe 0x1401590a0, AIR.exe 0x14015e9b0.
    Context(ScriptMachine& machine, const ContextRules& rules, bool main = false);

    // The full copy. Which context is the main one stays, and so does the memory: whoever points at a record of this context
    // (the sound channels at the volumes) goes on doing so. Kanon.exe 0x14017f1a0, CARTAGRA.exe 0x1401defa0, LUNARiA.exe
    // 0x14017b070, AIR.exe 0x140180100.
    Context(const Context& other);
    Context& operator=(const Context& other);
    // The light copy: the records of layers and pictures stay as they are. For walks that only look at the script.
    // Kanon.exe 0x140180a50, CARTAGRA.exe 0x1401e0d90, LUNARiA.exe 0x14017cad0, AIR.exe 0x140181ec0.
    void copyLight(const Context& other);
    // A new context with a light copy.
    static Context light(const Context& other);

    // Back to no script and no scene; hides ScriptVm::reset(), which is its first part.
    // Kanon.exe 0x14017ea70, CARTAGRA.exe 0x1401de760, LUNARiA.exe 0x14017a930, AIR.exe 0x14017fa20.
    void reset();
    // The music's record alone (Kanon.exe in 0x1401f7410: a start that isn't a new game).
    void resetMusic() { sounds.music = {}; }

    Context* asContext() override { return this; }
    const ContextRules& rules() const { return rules_; }

    // What the script last said about every layer and picture: +0xb28, +0xb38 (and +0xb30, the same memory).
    ScreenRecords records;

    // ---- texts and messages

    // The next operands: one text per language. Kanon.exe 0x1401af550 for each.
    ShownText readTexts();
    // The marks behind the last language of a text in the script. Kanon.exe 0x140189520, CARTAGRA.exe 0x1401e9cb0.
    MessageMarks marksBehind(const ShownText& text) const;
    // The first text of the run on show whose texts all went on to the next without a wait: where the log begins a block that
    // stays in the window. In Kanon.exe 0x14003a740.
    int firstOfRun() const;
    // The byte that holds them, 0 = none: a caller without defaults (Kanon.exe in 0x1402f6b50).
    uint8_t markByteBehind(const ShownText& text) const;
    // A message block is over. Kanon.exe 0x1401a1270, CARTAGRA.exe 0x1402025b0, LUNARiA.exe 0x14019ded0, AIR.exe 0x1401a38d0.
    void endBlock();
    uint32_t endedBlocks = 0;  // how many there were: the dictionary forgets which word was chosen (the exe writes that itself)
    void emptyTexts();  // its first part: the 16 texts alone
    // The text number of the instruction that comes next, -1 if it has none. Kanon.exe 0x140181a10, CARTAGRA.exe 0x1401e2170.
    int32_t nextTextNumber() const;

    // The script stops for this frame, and for `frames` more. withPicture: they count with what is left of the other count
    // (which is 0 then), and the script is marked as waiting meanwhile; else the count for itself. -1: stops as at its end.
    // Kanon.exe 0x14019f240, CARTAGRA.exe 0x1401ff680.
    void holdFor(int32_t frames, bool withPicture);

    // One of the tasks' own values; 0 as long as nobody wrote it.
    int32_t& taskValue(size_t place);

private:
    void afterCopy();

    ContextRules rules_;
};

// A part of a task that keeps a value in the scenario's state: the parts of a task's third list (FiberTask::savedParts).
// Slots 7 and 8 of the exe's parts. `context` is the one that is written; reading goes into the exe's "current context"
// (Kanon.exe 0x140b9ded8, CARTAGRA.exe 0x140be10f8), which the writer sets and the reader doesn't: whoever runs or restores a context
// has set it to that one before (Kanon.exe 0x1401f5e80, 0x140208570, 0x14018b810, 0x140181a90). Here it is the one that is read.
class SavedPart : public ObjectLink {
public:
    virtual void writeState(SaveWriter& out, Context& context) = 0;
    virtual void readState(SaveReader& in, Context& context) = 0;
};

// A 32-bit variable that a task keeps with the script (class cScrVar<int>: CARTAGRA.exe vtable 0x1405117c0, LUNARiA.exe
// 0x14049e948). `place` comes from Script::newTaskValue(). The task links it into its savedParts.
class TaskValue final : public SavedPart {
public:
    explicit TaskValue(size_t place) : place_(place) {}

    int32_t& in(Context& context) const;
    void writeState(SaveWriter& out, Context& context) override;  // CARTAGRA.exe 0x1403cc980, LUNARiA.exe 0x14035c090
    void readState(SaveReader& in, Context& context) override;    // CARTAGRA.exe 0x1403cc930, LUNARiA.exe 0x14035c040

private:
    size_t place_;
};

// What the writer and the reader of a state look at outside of the context: global variables of the exe, and the calls the
// reader makes into other tasks. SavedState's functions with an Engine fill it from the engine (stateWorldOf()).
struct StateWorld {
    SlotFormat format;
    std::string version;       // the game's ("1.0.0.0"), where SlotFormat::version; CARTAGRA.exe 0x1417bf2f8
    // How many groups `_select_count` of SCRIPT.PAK has in all (Kanon.exe 0x140b9dee4, CARTAGRA.exe 0x140be1104). No game has
    // the file, and nothing in the port reads it yet: 0.
    int choiceGroups = 0;
    bool replaying = false;    // Script::jumping(): Kanon.exe 0x1414e0010 is 1 to 5
    TaskList* tasks = nullptr; // nullptr: a state has no tasks
    // ---- the reader's calls; an empty one is left out
    // Read::Full, before the records: Kanon.exe 0x1402f60b0 (ScriptCommands::startupEnds).
    std::function<void(Context&)> beforeRecords;
    // The main context gets another set of character volumes: the exe saves the players' volumes of the old set and takes
    // those of the new one (Kanon.exe 0x140186480 at 0x1401880a0 on: the tables 0x140508ab8 and 0x140515638).
    std::function<void(Context&, int32_t from, int32_t to)> volumeSetChanges;
    // Read::Full into the main context, and the state has no message window on show: MessageWin::closeAfterLoad().
    std::function<void(Context&)> windowGone;
};
StateWorld stateWorldOf(Engine& engine);

// The small form of a context ("shrunk" in the exe's log): what a save, a step of "undo" and a step of the history keep. It
// begins with its own length as u16, which counts itself; the format is in saves.md 6.1 and SlotFormat (save_file.hpp).
struct SavedState {
    Bytes bytes;

    bool empty() const { return bytes.empty(); }

    enum class Tasks {
        Without,  // 0
        With,     // 1: and what the script's tasks keep
        Measure,  // 4: as large as a state can get, for the size that the exe writes in its log (SHRINK_SIZE)
    };
    // Kanon.exe 0x140181a90, CARTAGRA.exe 0x1401e21f0, LUNARiA.exe 0x14017db40, AIR.exe 0x140183290.
    static SavedState of(Engine& engine, Context& context, Tasks tasks);
    static void write(Engine& engine, Context& context, SaveWriter& out, Tasks tasks);
    // The tasks' part alone, behind a state without it: Kanon.exe in 0x140181a90 and 0x140201d00, CARTAGRA.exe 0x140267440.
    static void writeTasks(Engine& engine, Context& context, SaveWriter& out);

    enum class Read {
        Skip = -1,  // only as much as it takes to know where the state ends
        Alone = 0,  // without the tasks: `in` stands at their part afterwards
        Full = 1,
    };
    // Kanon.exe 0x140186480, CARTAGRA.exe 0x1401e6aa0, LUNARiA.exe 0x140182610, AIR.exe 0x140187c50. `in` stands behind the
    // state afterwards. tellParts: the parts that tasks keep in a state read theirs, too (slot 8 of FiberTask::savedParts).
    static void read(Engine& engine, Context& into, SaveReader& in, Read mode, bool tellParts);
    void readInto(Engine& engine, Context& context, Read mode, bool tellParts) const;

    // The shortest form, for a collection of voices that no menu leads to: script, text number, what is on show, the texts.
    // Kanon.exe 0x140185b50, 0x140189650; CARTAGRA.exe 0x1401e61f0, 0x1401e9dd0.
    // LUNARiA.exe 0x140181d00, 0x140185850; AIR.exe 0x1401873b0, 0x14018adf0. measure: filled up to 16 texts.
    static void writeLine(Engine& engine, Context& context, SaveWriter& out, bool measure);
    static void readLine(Engine& engine, Context& into, SaveReader& in);
    static void writeLine(const SlotFormat& format, Context& context, SaveWriter& out, bool measure);
    static void readLine(Context& into, SaveReader& in);

    // The same without an Engine: what the functions above do.
    static void write(const StateWorld& world, Context& context, SaveWriter& out, Tasks tasks);
    static void writeTasks(const StateWorld& world, Context& context, SaveWriter& out, bool measure = false);
    static void read(const StateWorld& world, Context& into, SaveReader& in, Read mode, bool tellParts);
};

}  // namespace nyan::luca
