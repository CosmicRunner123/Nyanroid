#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/engine_var.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/script_ops.hpp"

namespace nyan::luca {

// What the exes do differently with their variables.
struct VariableRules {
    // Values outside a kind's range become its smallest or largest one; else the upper bits are cut off (LITBUS_WIN32.exe
    // 0x44b960).
    bool clamps = true;
    // Bytes of the kind 6001 with these numbers are read without a sign, but for 255, which stays -1 (LITBUS_WIN32.exe 0x44bc20).
    int32_t unsignedFrom = 0, unsignedTo = -1;
    // The older numbers of the engine's own variables: 26001.. bits, 28001.. 16-bit numbers and no kind 30001.
    bool olderEngineKinds = false;

    // clear() leaves the kind 22001 as it is (LITBUS_WIN32.exe 0x44b640).
    bool keepsTemporary = false;

    // An engine variable that has another number, or a fixed value instead of one (number 0).
    struct Renamed {
        int32_t variable;
        int32_t number;
        int32_t value = 0;
    };
    // nullptr: all have the numbers they are named by. Else those that are not in the list are always 0.
    const Renamed* engineVariables = nullptr;
    size_t engineVariableCount = 0;
    // Those that are not in the list have the numbers they are named by, too.
    bool restKeepsNumbers = false;

    Renamed engine(EngineVar variable) const;

    static VariableRules littleBusters();
    static VariableRules kousaiToshi();
};

// How many of each kind of variable a game has: `_varnum` of SCRIPT.PAK, 24 numbers of 16 bits, a missing one is 0
// (Kanon.exe in 0x140085a50, CARTAGRA.exe in 0x1400dd350). In the file's order; the 13th is read and dropped there.
struct VariableCounts {
    int32_t bytes = 0;         // 6001..
    int32_t shorts = 0;        // 8001..
    int32_t ints = 0;          // 10001..
    int32_t bits = 0;          // 1..
    int32_t pairs = 0;         // 2001.., two bits each
    int32_t nibbles = 0;       // 4001.., four bits each
    int32_t systemBits = 0;    // 12001..: these four belong to the system data, not to a save
    int32_t systemBytes = 0;   // 14001..
    int32_t systemShorts = 0;  // 16001..
    int32_t systemInts = 0;    // 18001..
    int32_t parameters = 0;    // 20001..: what FARCALL was given, per level of the call stack
    int32_t temporary = 0;     // 22001..: not saved
    int32_t gameValues = 0;    // 24001..: read from the game's own code; the exe drops this number
    int32_t engineBits = 0;    // 26001..: the engine's own (26021 = reading ahead ...)
    int32_t engineBytes = 0;   // 28001..
    int32_t engineShorts = 0;  // 30001..: 30001, 30002 = the size of the screen the scripts are written for
    int32_t stringVariables = 0;   // string variables 1.. that hold the number of a constant string
    int32_t constantStrings = 0;   // VARSTR_SET, numbers 201..
    int32_t ownStrings = 0;        // string variables 101.. with room for a text
    int32_t ownStringUnits = 0;    // that room, in 16-bit units
    int32_t pictureFlags = 0;      // which CGs have been seen
    int32_t musicFlags = 0;
    int32_t choiceFlags = 0;       // which item was chosen, by the number of the choice
    int32_t scriptFlags = 0;       // which scripts were played to their end

    static VariableCounts parse(ByteSpan file);
    // LITBUS_WIN32.exe (in 0x506de0): 19 numbers in another order, and its rules.
    static VariableCounts parseLittleBusters(ByteSpan file);
    static VariableCounts parseFor(LucaGame game, ByteSpan file);

    VariableRules rules;  // not in the file
};

// The variables of one script context. A number says the kind: 2000 numbers for each, from 1, 2001, 4001 ... on.
// Numbers outside a game's counts read as 0 and swallow what is written.
// Kanon.exe 0x1401055e0 (read), 0x140105a70 (write); CARTAGRA.exe 0x14015eae0, 0x14015ef80.
class VariableStore {
public:
    VariableStore() : VariableStore(VariableCounts{}) {}
    explicit VariableStore(const VariableCounts& counts);

    int32_t read(int32_t number) const;
    void write(int32_t number, int32_t value);  // see VariableRules::clamps
    int32_t read(EngineVar variable) const;
    void write(EngineVar variable, int32_t value);

    // 24001..26000: values the game's own code gives. The store knows nothing of them (reading gives 0).
    static bool isGameValue(int32_t number) { return number >= 24000 && number < 26000; }
    // What a kind of variable can hold (Kanon.exe 0x140106d70, 0x140106ca0).
    static int32_t minimum(int32_t number);
    static int32_t maximum(int32_t number);

    // For a new game and before a state is read: everything but the system data and FARCALL's parameters
    // (Kanon.exe 0x1401054a0).
    void clear();

    // The variables' part of a script state: ten blocks of {u16 length, bytes} (Kanon.exe 0x140105eb0).
    void writeState(Bytes& out) const;
    // LITBUS_WIN32.exe 0x44bfe0: nine blocks (no engine bytes), each with all the room its kind has in the exe, whatever the
    // game's count is; a kind the game has nothing of is empty.
    void writeWholeState(Bytes& out) const;
    // Returns how many bytes it took. Lengths that don't fit the game's counts are cut or filled up with zeros
    // (Kanon.exe 0x140106100). The exe clears the store first; so does this.
    // whole: the blocks of writeWholeState() (LITBUS_WIN32.exe 0x44c340).
    size_t readState(ByteSpan in, bool whole = false);

    // How many calls are open; chooses the parameters. The exe keeps it right behind variable 30032, so in a game with
    // 33 engine shorts it is variable 30033 too, and gets into a state's last block.
    int32_t callDepth = 0;

    const VariableCounts& counts() const { return counts_; }

    // The four kinds of the system data, for its reader and writer: bits (lowest first), bytes, shorts, ints.
    Bytes systemBits, systemBytes;
    std::vector<uint16_t> systemShorts;
    std::vector<int32_t> systemInts;

private:
    static constexpr int kCallLevels = 8;

    VariableCounts counts_;
    Bytes bits_, pairs_, nibbles_, bytes_, engineBits_, engineBytes_;
    std::vector<uint16_t> shorts_, engineShorts_;
    std::vector<int32_t> ints_, parameters_, temporary_;
};

// What all contexts know about strings: the constant ones, and where the scripts' own ones have their room.
class ScriptStrings {
public:
    ScriptStrings() = default;
    ScriptStrings(const VariableCounts& counts, const ScriptDialect& dialect) : counts_(counts), dialect_(dialect) {}

    // VARSTR_SET. Kanon.exe: `texts` has one text for all languages, and `script` doesn't count. CARTAGRA.exe: a text
    // per language, appended to the script's list whatever the number is; the scripts give them in order from 201 on.
    void setConstant(int script, int32_t number, std::vector<std::u16string> texts);
    // VARSTR_ALLOC: room for own string 101.., per language. Only the first call for a string counts.
    void allocate(int32_t variable, const std::vector<int32_t>& sizes);

    const std::u16string& constant(int script, int32_t number, int language) const;

    struct Room {
        int32_t offset = 0;
        int32_t size = 0;
    };
    // nullptr if `variable` is not an own string.
    const Room* room(int32_t variable, int language) const;
    bool isOwn(int32_t variable) const { return variable > 100 && variable - 101 < counts_.ownStrings; }
    // Units a context needs for all own strings.
    size_t units() const;

    const VariableCounts& counts() const { return counts_; }
    const ScriptDialect& dialect() const { return dialect_; }

    // String variables 2 and 3 are the two names the player can give, per language: they belong to the system data
    // (Kanon.exe 0x141079b48, CARTAGRA.exe 0x14117e8e8), so commands that choose a string for these two have no effect.
    std::array<std::array<std::u16string, kMostLanguages>, 2> names;

private:
    VariableCounts counts_;
    ScriptDialect dialect_;
    std::vector<std::vector<std::vector<std::u16string>>> constants_;  // by script (Kanon.exe: one list), place, language
    std::vector<Room> rooms_;  // (variable - 101) * languages + language
    int32_t used_ = 0;         // Kanon.exe 0x14170c750
};

// The string variables of one context: 1.. hold the number of a constant string, 101.. are texts.
class StringVariables {
public:
    StringVariables() = default;
    explicit StringVariables(const ScriptStrings& strings);

    // Empty if there is no such string. Kanon.exe 0x14019f2a0, CARTAGRA.exe 0x140200100.
    std::u16string get(int32_t variable, int language) const;
    // LITBUS_WIN32.exe 0x490c70: the constant string that a variable from 0 on holds.
    const std::u16string& held(int32_t variable, int language) const;
    // Into an own string, cut at its size; other numbers are ignored. Kanon.exe 0x14019f7c0, CARTAGRA.exe 0x1402003c0.
    void set(int32_t variable, int language, std::u16string_view text);
    // Behind what is there. Kanon.exe 0x14019f9c0, CARTAGRA.exe 0x140200c50.
    void append(int32_t variable, int language, std::u16string_view text);

    // Which constant string a variable holds: its number per language (Kanon.exe), or the script it belongs to and one
    // number (CARTAGRA.exe: only [0] of the numbers is used).
    struct Choice {
        int32_t script = 0;
        std::array<int32_t, kMostLanguages> numbers{};
    };
    static constexpr int kChoices = 100;
    Choice& choice(int32_t variable) { return choices_.at(static_cast<size_t>(variable)); }
    const Choice& choice(int32_t variable) const { return choices_.at(static_cast<size_t>(variable)); }

private:
    void put(int32_t variable, int language, size_t from, std::u16string_view text);

    const ScriptStrings* strings_ = nullptr;
    std::vector<Choice> choices_ = std::vector<Choice>(kChoices);
    std::u16string units_;  // all own strings in one piece, as in the exe: a full one's NUL is the next one's first unit
};

// Which texts have been read. A text's number holds one of four sets of its script and its place in there
// (`_arflag` says how large they are; a set begins at a whole byte).
class ReadFlags {
public:
    // The flags of one script.
    struct Record {
        std::array<int32_t, 4> start = {-1, -1, -1, -1};  // -1: the set is empty
        std::array<int32_t, 4> count = {0, 0, 0, 0};
    };

    // ARFLAGSET (Kanon.exe 0x14015d260, CARTAGRA.exe 0x1401ba2d0).
    void add(int script, const std::array<int32_t, 4>& counts);
    // ARFLAGSET with no script: forgets or sets everything.
    void setAll(bool read);

    const Record* record(int script) const;
    bool known(int script, int32_t textNumber) const { return bit(script, textNumber) >= 0; }
    // A text without a flag counts as read (Kanon.exe 0x14015a960, CARTAGRA.exe 0x1401b76c0).
    bool isRead(int script, int32_t textNumber) const;
    void mark(int script, int32_t textNumber);  // Kanon.exe 0x14015a9d0, CARTAGRA.exe 0x1401b7730

    // How many bits all scripts have, and the flags themselves for the system data, lowest bit first.
    int32_t count() const { return total_; }
    Bytes flags;

private:
    int32_t bit(int script, int32_t textNumber) const;

    std::vector<Record> records_;  // by script number
    int32_t total_ = 0;            // Kanon.exe 0x141079b38
};

}  // namespace nyan::luca
