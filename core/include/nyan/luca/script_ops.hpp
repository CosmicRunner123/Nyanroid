#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/script_file.hpp"

namespace nyan::luca {

// The commands. The numbers and names are the exes' own: tables Kanon.exe 0x140468ee0, LUNARiA.exe 0x140465780 and
// AIR.exe 0x14045fd40 (135 names each), CARTAGRA.exe 0x1404d4060 and SummerPocketsRB.exe 0x1406bc180 (137).
// STARTUP_BETGIN is spelled like that there. LOOPERS.exe numbers them differently (0x140413860, 131 names), so the
// number in a script goes through ScriptDialect::op() first.
enum class Op : int {
    EQU = 0, EQUN = 1, EQUV = 2, ADD = 3, SUB = 4, MUL = 5, DIV = 6, MOD = 7, AND = 8, OR = 9, RANDOM = 10,
    VARSTR = 11, VARSTR_ADD = 12, SET = 13, FLAGCLR = 14, GOTO = 15, ONGOTO = 16, GOSUB = 17, IFY = 18, IFN = 19,
    RETURN = 20, JUMP = 21, FARCALL = 22, FARRETURN = 23, JUMPPOINT = 24, END = 25, STARTUP_BETGIN = 26,
    STARTUP_END = 27, TASKSCRVAR = 28, VARSTR_SET = 29, VARSTR_ALLOC = 30, ARFLAGSET = 31, COLORBG_SET = 32,
    SPLINE_SET = 33, SHAKELIST_SET = 34, SCISSOR_TRIANGLELIST_SET = 35, MESSAGE = 36, MESSAGE_CLEAR = 37,
    MESSAGE_WAIT = 38, MESSAGE_AR_SET = 39, SELECT = 40, CLOSE_WINDOW = 41, FADE_WINDOW = 42, LOG_BEGIN = 43,
    LOG_BREAK = 44, LOG_END = 45, VOICE = 46, VOICE_STOP = 47, WAIT_COUNT = 48, WAIT_TIME = 49, WAIT_TEXTFEED = 50,
    COUNTER_WAIT = 51, FFSTOP = 52, INIT = 53, STOP = 54, IMAGELOAD = 55, IMAGEUPDATE = 56, ARC = 57, MOVE = 58,
    MOVE_SKIP = 59, ROT = 60, PEND = 61, FADE = 62, SCALE = 63, SHAKE = 64, SHAKELIST = 65, BASE = 66, MCMOVE = 67,
    MCARC = 68, MCROT = 69, MCSHAKE = 70, MCFADE = 71, WAIT = 72, WAIT_BSKIP = 73, DRAW = 74, WIPE = 75, FRAMEON = 76,
    FRAMEOFF = 77, FW = 78, SCISSOR = 79, DELAY = 80, RASTER = 81, TONE = 82, SCALECOSSIN = 83, BMODE = 84, SIZE = 85,
    SPLINE = 86, DISP = 87, MASK = 88, FACE = 89, SEPIA = 90, SEPIA_COLOR = 91, CUSTOMMOVE = 92, SWAP = 93,
    ADDCOLOR = 94, SUBCOLOR = 95, SATURATION = 96, CONTRAST = 97, PRIORITY = 98, UVWH = 99, EVSCROLL = 100,
    COLORLEVEL = 101, NEGA = 102, TONECURVE = 103, SKIP_SCOPE_BEGIN = 104, SKIP_SCOPE_END = 105, QUAKE = 106,
    BGM = 107, BGM_WAIT_START = 108, BGM_WAIT_FADE = 109, BGM_PUSH = 110, BGM_POP = 111, BGM_ASYNC_FADE_STOP = 112,
    SE = 113, SE_STOP = 114, SE_WAIT = 115, SE_WAIT_COUNT = 116, SE_WAIT_FADE = 117, VOLUME = 118, MOVIE = 119,
    SETCGFLAG = 120, EX = 121, TROPHY = 122, SETBGMFLAG = 123, TASK = 124, PRINTF = 125, DIALOG = 126, VIB_PLAY = 127,
    VIB_FILE = 128, VIB_STOP = 129, CHAR_VOLUME = 130, SCENE_REPLAY_END = 131, SAVE_THUMBNAIL = 132,
    TEXTURE_PREFETCH = 133, CLOSE_PRELOAD_FILE = 134, CLEAR_UNDO_INFO = 135, BACKJUMP_LOG_RESTORE_POINT = 136,

    // Only in LOOPERS.exe, with numbers of our own: the first is in its table, the others are commands of its game.
    // Its COUNTER_WAIT is another command than the common one, with other operands.
    LOG_PAUSE = 256, SCRIPTLINE = 257, COUNTER_SET = 258, OWN_COUNTER_WAIT = 259,
    AUTOMODE_WAIT = 277,   // Only in KOUSAI_TOSHI.exe, number 137: goes on once the automatic mode lets it
    EF_001010 = 278,       // HarmoniaFHD.exe's own, 0x1402d9ad0: two pictures found by a number in their names
    HAIKEI_SET = 260,  // AIR.exe's own, 0x1402f7520: takes the picture on show as the background
    // Only in LITBUS_WIN32.exe, with numbers of our own.
    TALKNAME_SET = 261, BTFUNC = 262, BATTLE = 263, KOEP = 264, BT_ACCESSORY_SELECT = 265, UNDO_CLEAR = 266, PTFUNC = 267,
    PT = 268, GMFUNC = 269, GM = 270, DEL_CALLSTACK = 271, FULLQUAKE_ZOOM = 272, LBFUNC = 273, LBBG = 274,
    SAYAVOICETEXT = 275, UNKNOWN = 276,
    // The game's own commands (CommandNames::game): OWN_COMMAND + the place in that list, but for those that have a
    // number above.
    OWN_COMMAND = 512,
};

// The name of a command, "" if it has none here (the game's own ones).
std::string_view commandName(Op op);
std::string_view commandName(int op);

// The names as the player's exe holds them, the ones of its own game included.
struct CommandNames {
    std::vector<std::string> common;  // by number
    std::vector<std::string> game;    // the numbers after them (Kanon.exe 0x140468ec0, CARTAGRA.exe 0x1404d44b0,
                                      // LUNARiA.exe 0x140465760, AIR.exe 0x140460180, LOOPERS.exe 0x140413820)

    // Looks for the tables in the exe's data; both lists stay empty if they are not there.
    static CommandNames read(const ExeImage& exe);
    std::string of(int command) const;
};

// What VARSTR does with the texts it is given for one of the scripts' own strings, one per language.
enum class OwnStrings : uint8_t {
    AllToFirst,   // Kanon.exe: each goes into the first language's room, so the last one stays there
    LastToAll,    // CARTAGRA.exe, LUNARiA.exe, AIR.exe: each goes into all rooms
    PerLanguage,  // each into its own language's. Not read anywhere: what the scripts of Summer Pockets RB need, whose
                  // messages show such strings in three languages. The other two have no script that does this.
};

// How the exes differ in the commands' numbers and in what they read behind a command. There are two families: Kanon.exe,
// AIR.exe, LUNARiA.exe and CARTAGRA.exe; the others are given as what they have of the two. SummerPocketsRB.exe's and LOOPERS.exe's code cannot
// be read: what their scripts settle is noted at their functions, the rest is not checked in those exes.
struct ScriptDialect {
    // LITBUS_WIN32.exe is older than the others and has another list, not theirs with a few left out: what each of its numbers
    // means. Empty in the others.
    std::span<const Op> table{};
    int commands = 135;               // names in the exe's table; the game's own commands follow
    bool counterWaitCommon = true;    // COUNTER_WAIT and BGM_ASYNC_FADE_STOP are in the table; without them the numbers
    bool asyncFadeStop = true;        // after them are one less each
    bool logPause = false;            // number 44 is LOG_PAUSE instead of LOG_BREAK
    std::array<Op, 5> own{};          // the game's own commands that have an Op, by their place; EQU: none
    bool numbersInExpressions = false;  // an expression can be a number instead of a text (CARTAGRA.exe 0x14020ea60)
    bool stringsByScript = false;     // VARSTR_SET names a script and has a text per language; VARSTR takes one number
    bool wideMoveWay = false;         // MOVE's fourth operand has 16 bits instead of 8
    bool quakeFloats = false;         // QUAKE's sizes are floats instead of half floats, and it has one more operand
    bool updateKeepsPlace = false;    // IMAGEUPDATE's place knows the value for "not given"
    bool moveSkipRunsOn = true;       // MOVE_SKIP goes on into ARC's code (a missing break in Kanon.exe)
    bool wipeEdge = false;            // WIPE has a fifth operand, how wide the mask's edge is
    bool uvFloats = false;            // UVWH's operands are floats instead of 16-bit numbers
    int customMoveBytes = 4;          // CUSTOMMOVE's data: 8 in LUNARiA.exe (0x1401aa930), 16 in KOUSAI_TOSHI.exe (0x1401f15e0)
    bool moveMark = false;            // MOVE has one more operand (KOUSAI_TOSHI.exe, its case 58)
    bool stopOneDelay = true;         // SE has a delay when it stops a single channel; not in HarmoniaFHD.exe, its case 113
    bool stopAllDelay = false;        // SE has a delay when it stops all channels, not only for a single one
    bool stopNamesSound = false;      // SE_STOP has SE's operands of a stop, with the sound's number (KOUSAI_TOSHI.exe, its case 114)
    bool vibrationMore = false;       // VIB_PLAY has one more operand, the frames before it starts, and lasts four frames at least
    bool replayEndGroups = false;     // SCENE_REPLAY_END lists sets of read flags
    bool dialogInMainOnly = false;    // DIALOG does nothing in other contexts
    // Two full-width characters, a star and a letter, stand for a string variable in texts with "$(..)" forms. Missing in
    // CARTAGRA.exe 0x140201030 only; the pattern is among the texts of the other five exes.
    bool letterStrings = true;
    // `_build_time` is called `_build_count`, has a 16-bit number for each script and no number of languages: LOOPERS.exe
    // has this name instead of the other, and its archive the file.
    bool buildCounts = false;
    // A function's name can hold digits. They end it in Kanon.exe 0x1401a48d0 and CARTAGRA.exe 0x140205540, whose
    // scripts call none; SummerPocketsRB.exe lists names with digits, and its scripts call them.
    bool digitsInNames = false;
    OwnStrings ownStrings = OwnStrings::AllToFirst;

    // ---- LITBUS_WIN32.exe alone; its operands are in script_ops_litbus.cpp
    // Expressions and names are UTF-8 and the texts on show UTF-16, up to a NUL and without a length in front.
    bool plainTexts = false;
    // Expressions have two ranks of operators (script_expression_early.cpp); an empty one is 0.
    bool twoRanks = false;
    // The place of the next command counts only above 0 (0x488fe0); a script that is loaded keeps the text's number and the
    // number of its build, and none begins with a STARTUP part (0x490880, 0x4907a0).
    bool simpleLoads = false;
    // What is fetched while a scene is only looked through: another list (0x488fe0).
    bool looksAtOlderList = false;
    // The scripts' constant strings count from 0 instead of 201, and so do the variables that hold one (0 to 7, 0x4894a0); names
    // can hold "$1" (0x490cb0): 1 and 2 are the player's two names.
    bool stringsFromZero = false;
    // FARCALL's values go into 20011 on (table 0x79b260) and are worked out before the first is stored.
    int32_t farCallFirst = 20001;
    // RETURN and FARRETURN have an operand: below 0 they only forget all open calls (0x515190).
    bool returnForgets = false;
    // ONGOTO has labels only (0x4894a0).
    bool plainOnGoto = false;
    // ARFLAGSET lists many scripts, from a first number on (0x4894a0).
    bool flagSetsAsList = false;
    // JUMP ends the frame's run unless a jump through the script runs (0x4894a0).
    bool jumpEndsRun = false;
    // The scripts always count in the size of VariableRules::engineVariables' 30001 and 30002, whichever context runs them.
    bool fixedSize = false;

    // `_scr_label` has no line in front of the first script's (ScriptLabels).
    bool labelsFromFirst = false;
    // The scripts with the engine's tables, in the order they run at the start; empty: the newer exes' (ScriptMachine::boot).
    std::span<const std::string_view> tableScripts{};

    int languages = 3;                // the first number of `_build_time`
    int farCallParameters = 0;        // `_varnum`[10]: how many values FARCALL takes at most

    // What a number in a script means; the number itself if nothing is known about it.
    Op op(int command) const;
    // The number a command has in the scripts, -1 if it has none.
    int command(Op op) const;

    static ScriptDialect kanon();
    static ScriptDialect cartagra();
    static ScriptDialect harmonia();
    static ScriptDialect snowGlobe();
    static ScriptDialect kousaiToshi();
    static ScriptDialect older() { return kanon(); }     // the two under their first names
    static ScriptDialect newer() { return cartagra(); }
    static ScriptDialect summerPockets();
    static ScriptDialect lunaria();
    static ScriptDialect air();
    static ScriptDialect loopers();
    static ScriptDialect littleBusters();
    static ScriptDialect forCommandCount(int count);   // by the length of the exe's command table
    static ScriptDialect forGame(LucaGame game);
};

// A text as the script stores it.
struct ScriptText {
    ByteSpan bytes;      // without the NUL at its end
    bool utf16 = false;  // else UTF-8

    bool empty() const { return bytes.empty(); }
    std::u16string str() const;
    std::string utf8() const;
};

// An expression as the script stores it: nothing (the command's default counts), a text for the evaluator, or a number.
struct ScriptExpression {
    enum class Kind : uint8_t { Missing, Text, Number };
    Kind kind = Kind::Missing;
    ScriptText text;
    int32_t number = 0;
};

// MESSAGE's and LOG_BEGIN's marks (Kanon.exe 0x1401b03b0, CARTAGRA.exe 0x140210cc0).
struct MessageMarks {
    bool undo = true;
    bool wait = true;
    bool cont = false;
    bool finish = true;
    bool log = false;
};

// Reads operands one after another. One that does not fit any more is missing: its default is returned and nothing is
// consumed, so whatever follows may still fit. Addresses: Kanon.exe / CARTAGRA.exe.
class OperandReader {
public:
    OperandReader(ByteSpan operands, const ScriptDialect& dialect) : data_(operands), dialect_(&dialect) {}

    int32_t i16(int32_t missing = 0);      // 0x1401ae740 / 0x14020f0f0
    int32_t u16(int32_t missing = 0);      // 0x1401b0140 / 0x140210a50
    int32_t s8(int32_t missing = 0);       // 0x1401ae7b0 / 0x14020f160
    int32_t u8(int32_t missing = 0);       // 0x1401ae070 / 0x14020e910
    int32_t i32(int32_t missing = 0);      // 0x1401adcd0 / 0x14020e980
    // LUNARiA.exe 0x1401aa930. It asks only for four bytes to be there; what lies behind the operands reads as 0 here.
    int64_t i64(int64_t missing = 0);
    int32_t label(int32_t missing = 0);    // 0x1401ae000 / 0x14020e8a0: an offset in the script
    float f32(float missing = 0.0f);       // 0x1401add40 / 0x14020e9f0
    // As f32(), but -32768 also stands for "not given" (0x1401addb0 / 0x14020e5c0).
    float f32OrMissing(float missing);
    // A 16-bit float; the default goes through that form too (0x1401adae0 / 0x14020e3d0, read by 0x1401394a0).
    float half(float missing = 0.0f);
    bool bit();                            // 0x1401b01b0 / 0x140210ac0: lowest first, 0 past the end
    ScriptExpression expression();         // 0x1401ae0e0 / 0x14020ea60
    ScriptText text();                     // 0x1401af550 / 0x14020fe90: counted
    ScriptText textToExpand();             // 0x14019fb60 / 0x140201030, their first part: with a length, up to its NUL
    ScriptText utf16Text();                // 0x1401af200 / 0x14020fb40: up to and past its NUL
    ScriptText utf8Text();                 // 0x1401af470 / 0x14020fdd0: up to and past its NUL
    MessageMarks messageMarks();
    ByteSpan rest();                       // every byte left

    // Whether the last operand was there (for f32OrMissing(): and was not -32768).
    bool present() const { return present_; }
    size_t lastOffset() const { return last_; }  // where the last operand starts
    bool atEnd() const { return pos_ >= data_.size(); }
    // The bytes read so far; a byte that some bits were taken from counts as read.
    size_t position() const { return bits_ > 0 ? pos_ + 1 : pos_; }
    const ScriptDialect& dialect() const { return *dialect_; }

private:
    void begin();                   // closes an open group of bits
    const uint8_t* take(size_t n);  // nullptr if they do not fit
    ScriptText countedText(int32_t count);

    ByteSpan data_;
    const ScriptDialect* dialect_;
    size_t pos_ = 0;
    size_t last_ = 0;
    int bits_ = 0;  // how many bits of the byte at pos_ are used up
    bool present_ = true;
};

float halfToFloat(uint16_t half);        // Kanon.exe 0x1401394a0
uint16_t floatToHalf(float value);       // Kanon.exe 0x1401adae0, its first part

enum class OperandType : uint8_t {
    Int16, UInt16, Int8, UInt8, Int32, Int64, Label, Float, FloatOrMissing, Half,
    Expression,       // evaluated when the command runs
    Text,             // counted text
    TextToExpand,     // the same; "$(..)" forms in it are replaced when the command runs
    Utf16Text, Utf8Text,
    Marks,            // MessageMarks as bits: 1 undo, 2 wait, 4 cont, 8 finish, 16 log
    Task,             // number of a task, from 1
    Rest,             // all bytes left
};

struct Operand {
    OperandType type = OperandType::Int16;
    const char* name = "";     // what it is for
    bool present = true;       // false: not in the instruction; value and number hold the command's default
    bool dependsOnState = false;  // not present, and the default is something the engine has at that moment
    uint32_t offset = 0;       // in the instruction's operands
    int64_t wide = 0;          // Int64; `value` is its lower half
    int32_t value = 0;         // integers, labels, marks, an expression that is a number
    float number = 0.0f;       // floats
    ScriptText text;           // texts, an expression that is a text
    ByteSpan rest;
};

// An instruction's operands in order, the missing ones filled in with the command's defaults.
struct DecodedOperands {
    std::vector<Operand> list;
    size_t consumed = 0;   // bytes the exe reads
    bool known = true;     // false: no reader for this command in this dialect

    int32_t integer(size_t i) const { return i < list.size() ? list[i].value : 0; }
    float number(size_t i) const { return i < list.size() ? list[i].number : 0.0f; }
    bool present(size_t i) const { return i < list.size() && list[i].present; }
};

// Takes an instruction apart as the engine's own code reads it. Only the commands 0-10, 13, 16, 18, 19, 22 and 125 hold
// expressions: the operands of all others are complete here (but for the texts of type TextToExpand).
// Which optional operands are there can depend on the values before them, never on the engine's state, with two
// exceptions that are noted at the commands: IFY/IFN's label and WAIT_* are always listed.
DecodedOperands decodeOperands(const ScriptInstruction& instruction, const ScriptDialect& dialect);

// One line of text for logs: command name and operands.
std::string describe(const ScriptInstruction& instruction, const ScriptDialect& dialect, const CommandNames* names = nullptr);

}  // namespace nyan::luca
