#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/random.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vars.hpp"

namespace nyan::luca {

class Context;  // context.hpp: a ScriptVm with everything else the exe keeps in a context
class ScriptMachine;
class ScriptVm;

// Variables the machine itself looks at.
inline constexpr EngineVar kVarReadingAhead{26021};  // not 0: the fetch gives only commands that show something
inline constexpr EngineVar kVarScreenWidth{30001};   // the size the scripts' coordinates are for
inline constexpr EngineVar kVarScreenHeight{30002};

// What the rest of the engine does for the script machine. The plain versions do nothing, for tests and for contexts that
// only look at a script.
class ScriptHost {
public:
    virtual ~ScriptHost() = default;

    // Runs a command the machine has no code for (all but 0-25, 28-35, 125 and 126; also EQUV and the game's own
    // ones). Its operands wait in vm.operands(). To wait it calls vm.repeat().
    virtual void command(ScriptVm& /*vm*/) {}
    // The same for the commands of a game that work in every context, so also where somebody looks ahead. False: it is none.
    virtual bool commandAnywhere(ScriptVm& /*vm*/) { return false; }
    // JUMPPOINT in the main context, its operand unread: takes note of the place for the way back, or, while a jump runs
    // through the script, ends the jump here (then it calls vm.repeat()). Kanon.exe in 0x14018b810, case 24.
    virtual void jumpPoint(ScriptVm& /*vm*/) {}
    // END. True: the context stays at the command instead of ending (a jump that ran into the end of the scenario; the
    // host has called vm.repeat() then). Kanon.exe 0x14018de40 and 0x14018b810, case 25; CARTAGRA.exe also marks the
    // last choice as made here.
    virtual bool atEnd(ScriptVm& /*vm*/) { return false; }
    // TASKSCRVAR: a script name for a task. `action` is 0 to 5 as in the script.
    virtual void scriptForTask(ScriptVm& /*vm*/, const std::string& /*task*/, int /*action*/, const std::u16string& /*script*/) {}
    // PRINTF and DIALOG, for the developers: a line for the log, a message box (which ends the context).
    virtual void print(ScriptVm& /*vm*/, const std::u16string& /*text*/) {}
    virtual void dialog(ScriptVm& /*vm*/, int /*kind*/, const std::u16string& /*text*/) {}
    // What the exe writes into its log: the call stack too deep and so on.
    virtual void log(const std::string& /*line*/) {}

    // The main context has left a text: it counts as read now (Kanon.exe 0x140189ec0).
    virtual void textLeft(ScriptVm& /*vm*/) {}
    // Another script is about to begin: the character volumes go back to the first set (Kanon.exe in 0x14019ee50).
    virtual void scriptBegins(ScriptVm& /*vm*/) {}
    // ARFLAGSET with script 0 has changed every read flag; an open message log shows them.
    virtual void readFlagsReset() {}
    // A jump runs through the script, or the scenario is hidden: every command counts then, whatever variable 26021
    // says (Kanon.exe 0x140095c60, CARTAGRA.exe 0x1400edd80).
    virtual bool runningThrough() { return false; }
    // A jump through the script runs (LITBUS_WIN32.exe 0xee8964).
    virtual bool jumping() { return false; }

    // Variables 24001 to 26000 belong to the game's own code; GameValueRules says what they are. Writing one does nothing
    // in the four exes that can be read.
    virtual int32_t gameValue(ScriptVm& /*vm*/, int32_t /*number*/) { return 0; }
    virtual void setGameValue(ScriptVm& /*vm*/, int32_t /*number*/, int32_t /*value*/) {}
    // The main context was reset, and with it the values that tasks keep in it (Context::taskValues): the parts that own them
    // go back, too (their slot 20). CARTAGRA.exe 0x1401de760 alone does this.
    virtual void taskValuesReset(ScriptVm& /*vm*/) {}
    // `@name(1,2)` and `task::name` in expressions; nothing if there is no such function or task. Neither Kanon.exe nor
    // CARTAGRA.exe has functions. The name is given as written; the exe compares without regard to ASCII case.
    // CARTAGRA.exe 0x1402031f0 also knows "task::name.isRunning" when no task has that whole name: whether the task
    // `name` runs. The dot arrives here as part of the name. No script of any game uses `task::`.
    virtual std::optional<int32_t> call(ScriptVm& /*vm*/, std::u16string_view /*name*/, const std::vector<int32_t>& /*arguments*/) { return {}; }
    virtual std::optional<int32_t> taskValue(ScriptVm& /*vm*/, std::u16string_view /*task*/) { return {}; }
};

// What the variables from 24001 on give to the scripts. Kanon.exe 0x1402f4090, CARTAGRA.exe 0x140357a70, LUNARiA.exe
// 0x1402df970, AIR.exe 0x1402f3dd0.
enum class GameValue : uint8_t {
    None,           // 0
    LaunchFlags,    // the flags the exe was started with (Kanon.exe 0x141034f28)
    Demo,           // 1 with launch flag 0x80, the launch parameter for a demo, or a debug switch (0x140593b42)
    SkipA,          // 1 while the text is being skipped, Kanon.exe 0x140094f70, CARTAGRA.exe 0x1400ece30
    SkipB,          // the same, asked as 0x140095210 / 0x1400ed1c0 does
    Six,            // always 6
    MusicIs100001,  // 1 while this music is the current one (0x140f44128)
    RunMode,        // 0x140bf6818
    Three,          // always 3 (LITBUS_WIN32.exe)
    MazeCell,       // LITBUS_WIN32.exe 0xa65ab0: which cell of the maze lies at the place in the variables 6073 and 6074
    MazeState,      // the variable 6076 on of that cell
    PageRestored,   // 1 if the first page of the message window was laid out while the engine was going back to an
                    // earlier state or a saved one (LUNARiA.exe 0x1411a27e8, set in 0x14034f1e0)
    ClearedRoutes,  // how many of the variables GameValueRules::routes are set (SummerPocketsRB.exe)
};

struct GameValueRules {
    // 24001 to 24005 are the same in all four; what 24006 and 24007 are.
    GameValue sixth = GameValue::None;
    GameValue seventh = GameValue::None;
    // LITBUS_WIN32.exe 0x5137e0 has others for these two, too.
    GameValue fourth = GameValue::SkipB;
    GameValue fifth = GameValue::Six;
    std::vector<int32_t> routes{};

    // `number` as in the script, 24001 being the first.
    GameValue of(int32_t number) const;

    static GameValueRules kanon();
    static GameValueRules cartagra();
    static GameValueRules lunaria();
    static GameValueRules air();
    static GameValueRules loopers();
    static GameValueRules summerPockets();
    static GameValueRules littleBusters();
};
GameValueRules gameValueRulesFor(LucaGame game);

// The lists some scripts hold for others: the engine runs them when it starts.
struct ScriptTables {
    // COLORBG_SET: a picture number that stands for a plain colour; the size is in the screen's pixels.
    struct Colour {
        int32_t picture = 0;
        uint32_t colour = 0;  // red in the lowest byte, alpha in the highest: a vertex colour
        int32_t width = 0;
        int32_t height = 0;
    };
    std::vector<Colour> colours;
    // SPLINE_SET, SHAKELIST_SET: the operands' bytes by number, 0 to 999. (The exe also copies the byte behind them.)
    std::map<int32_t, Bytes> splines;
    std::map<int32_t, Bytes> shakes;
    // TALKNAME_SET (LITBUS_WIN32.exe 0x9c2550): the names of who talks, by number.
    std::map<int32_t, std::u16string> talkNames;
    // SCISSOR_TRIANGLELIST_SET: x, y, three times per triangle, in the screen's pixels.
    std::vector<std::vector<float>> triangles;
};

// What all script contexts of a game share.
class ScriptMachine {
public:
    // `screenWidth`, `screenHeight`: the size the engine draws in (Kanon.exe 0x140507e00, 0x140507e04).
    ScriptMachine(std::shared_ptr<ScriptLibrary> scripts, const ScriptDialect& dialect, const VariableCounts& counts,
                  ScriptHost& host, int screenWidth, int screenHeight);

    // Reads `_build_time` and runs the scripts that hold the engine's tables, in the exe's order. Files that are not
    // there are left out (Kanon.exe in 0x1401f60c0, CARTAGRA.exe in 0x14025ac70, LUNARiA.exe in 0x1401f3470, AIR.exe in
    // 0x1401fbc90). Before the first context is made.
    void boot();
    // The same for `_ARFLAG`: how many texts each script has. Forgets what has been read (Kanon.exe in 0x14015a540,
    // CARTAGRA.exe in 0x1401b7290, LUNARiA.exe in 0x140155620, AIR.exe in 0x14015b0c0).
    void resetReadFlags();

    ScriptLibrary& scripts() { return *scripts_; }
    const ScriptDialect& dialect() const { return dialect_; }
    const VariableCounts& counts() const { return counts_; }
    ScriptHost& host() const { return *host_; }
    int screenWidth() const { return screenWidth_; }
    int screenHeight() const { return screenHeight_; }

    ScriptStrings strings;
    ReadFlags readFlags;
    ScriptTables tables;

private:
    void runFile(std::string_view name);

    std::shared_ptr<ScriptLibrary> scripts_;
    ScriptDialect dialect_;
    VariableCounts counts_;
    ScriptHost* host_;
    int screenWidth_, screenHeight_;
};

// One context of the script machine: a place in a script, a call stack and a set of variables. The exe has five: the
// scenario's own ("main"), a copy to look ahead with, a copy for menus and undo, and two for the scripts of its start.
// What a context also carries in the exe, the state of pictures, sounds and the message window, belongs to those areas.
// Offsets in Kanon.exe's structure are given as +0x...; functions as Kanon.exe / CARTAGRA.exe.
class ScriptVm {
public:
    // A copy takes over everything but which context is the main one (Kanon.exe 0x140180a50).
    explicit ScriptVm(ScriptMachine& machine, bool main = false);
    ScriptVm(const ScriptVm&) = default;
    ScriptVm& operator=(const ScriptVm&) = default;
    virtual ~ScriptVm() = default;

    // For ScriptHost's functions, which get this class: in a running game every context is a Context but the one that runs
    // the scripts with the engine's tables (nullptr).
    virtual Context* asContext() { return nullptr; }

    ScriptMachine& machine() const { return *machine_; }
    ScriptHost& host() const { return machine_->host(); }
    bool isMain() const { return main_.is; }

    // ---- the place

    // Back to no script and empty variables (0x14017ea70 / 0x1401de760). The system variables stay.
    void reset();
    // Goes to another script. `setUp`: the main context runs the part between STARTUP_BETGIN and STARTUP_END at its
    // beginning; without it, and in every other context, it is skipped. Both only if the position is 0. A context that has
    // ended starts at 0, others keep their place. False if there is no such script (then nothing changes).
    // 0x14019ee50 / 0x1401ff290.
    bool load(int number, bool setUp = true);
    bool load(std::string_view name, bool setUp = true);
    const std::shared_ptr<const ScriptFile>& script() const { return script_; }
    int scriptNumber() const { return number_; }  // +0; -1 after a reset
    // The number alone becomes 0, "no scenario"; the script stays. cScript writes it at the end of its MAIN and, for the context
    // that reads ahead, in its END (Kanon.exe 0x1401f7c00, 0x1401f9410).
    void forgetNumber() { number_ = 0; }

    int32_t position = 0;  // +0x20: the current command
    int32_t next = -1;     // +0x24: the one to fetch; below 0: the current one again
    bool running = false;   // +0x120: a command clears it to end this frame's run
    bool notAtEnd = false;  // +0x121
    bool started = false;   // +0x122

    int32_t line = 0;             // +0x2c: source line of the last command that has one
    int32_t textNumber = -1;      // +0x40: of the last command that has one, -1 after a change of script
    int32_t lastTextNumber = -1;  // +0x44
    bool textPending = false;     // +0x48: the text of the current command counts as read once the script goes on
    int32_t olderText = -1;       // +0x24f8: one more text that is waiting for that
    bool hasTextNumber = false;   // +0x49
    bool canStopJump = true;      // +0x4a: a jump through the script may end at this command
    int32_t jumps = 0;            // +0x24e4: how often JUMP or FARCALL changed the script

    // The call stack; variables.callDepth says how much of it is in use.
    struct Call {
        int32_t script = 0;
        int32_t id = 0;        // a number the call has in its script, to find it again in a newer version; < 0: stop there
        int32_t position = 0;  // where to go on
        int32_t buildTime = 0;
        uint64_t fileValue = 0;
    };
    // The exe has room for 8. A ninth GOSUB is reported and stopped, but only after it was written (over the fields
    // behind the stack); here it goes into a ninth place.
    static constexpr int kCallLevels = 8;
    std::array<Call, kCallLevels + 1> calls{};
    int32_t buildTime = 0;   // +0x24ec, of the script
    uint64_t fileValue = 0;  // +0x24f0

    // A saved state's place (context_save.cpp; Kanon.exe in 0x140186480, CARTAGRA.exe in 0x1401e6aa0): this script, whether
    // there is one of that number or not, the command at `at` next, both text numbers `text`, the texts that wait to count
    // as read forgotten; started and not at its end.
    void putAt(int number, int32_t at, int32_t text);
    // The script alone, as a line of the voice collection changes it (context_save.cpp; Kanon.exe in 0x140189650).
    void takeScript(int number);

    // ---- running

    // Reads the next command and returns its number, -1 at the end of the script. 0x1401816c0 / 0x1401e1e10.
    int fetch();
    const ScriptInstruction& instruction() const { return instruction_; }
    int command() const { return command_; }  // +0x28; as an Op, which is the number in the script but for LOOPERS
    // Runs the command that was fetched: here, or in ScriptHost::command(). 0x14018de40 / 0x1401ee3f0, the first part.
    void run();
    // The machine's own commands; false if this is none of them. 0x14018b810 / 0x1401ec030.
    bool runOwn();
    // RETURN with its number, where that ends every call (ScriptDialect::returnForgets). LITBUS_WIN32.exe in 0x515190.
    void returnBy(int32_t number);
    // For commands that wait: the script stops for this frame and this command runs again in the next one.
    void repeat() {
        running = false;
        next = position;
    }
    // The main context goes on past a text: marks it as read. 0x140189ec0 / 0x1401ea620.
    void leaveText();

    // ---- operands, for the commands that run elsewhere

    OperandReader& operands() { return operands_; }
    // An expression's value; `missing` if it is not there. 0x1401ae0e0 / 0x14020ea60.
    int32_t value(int32_t missing = 0);
    // A text with its "$(..)" forms replaced. 0x14019fb60 / 0x140201030.
    std::u16string expandedText();

    // ---- variables

    VariableStore variables;
    StringVariables strings;
    RandomGenerator random;

    int32_t read(int32_t number);
    void write(int32_t number, int32_t value);
    int32_t read(EngineVar variable) const { return variables.read(variable); }
    void write(EngineVar variable, int32_t value) { variables.write(variable, value); }
    // Evaluates a text. 0xcccccccc if it is empty or wrong. 0x1401a27c0, 0x1401a48f0 / 0x1402031f0.
    int32_t evaluate(std::u16string_view text);
    std::u16string expand(std::u16string_view text);
    // From the size the script's coordinates are for (its variables 30001 and 30002) to the screen's. Kanon.exe
    // 0x1401ad340, 0x1401ad3d0; contexts other than the main one count in the screen's pixels.
    float toScreenX(float x);
    float toScreenY(float y);

private:
    struct MainMark {
        bool is = false;
        explicit MainMark(bool main) : is(main) {}
        MainMark(const MainMark&) {}
        MainMark& operator=(const MainMark&) { return *this; }
    };

    int32_t variableOperand();
    bool loadPlainly(int number);
    int32_t evaluatePlain(std::string_view text);
    std::u16string expandNumbers(std::u16string_view text);
    void setString();
    void appendToString();
    void setConstantString();
    void push(int32_t id);
    void returnFromCall();
    void stop();
    // Behind the GOSUB or FARCALL with this id, -1 if the script has none. 0x14018b4b0 / 0x1401eba90.
    int32_t findCall(int script, int32_t id) const;

    ScriptMachine* machine_;
    MainMark main_;
    int number_ = -1;
    std::shared_ptr<const ScriptFile> script_;
    ScriptInstruction instruction_;
    int command_ = 0;
    OperandReader operands_;
};

// The value of an expression that has numbers, signs, brackets and operators only, as ScriptVm::evaluate() works it out; 0 if it
// is empty or wrong. `used`: how far it was read. Kanon.exe 0x1400c0340 without an object for the other operands.
int32_t plainExpression(std::u16string_view text, size_t& used);

}  // namespace nyan::luca
