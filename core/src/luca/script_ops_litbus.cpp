// LITBUS_WIN32.exe's commands: their numbers and what stands behind each of them. The tables of names are at 0x768f90 (0 to 90) and
// 0x768f30 (91 to 106); the operands are what 0x515190, 0x5164a0, 0x4894a0 and 0x48a270 read, which ask in this order.
#include <array>
#include <cstdint>

#include "nyan/luca/script_ops.hpp"
#include "script_lister.hpp"

namespace nyan::luca {

namespace {

// IMAGEUPDATE is spelled IMAGEUPADTE there, LOG_BEGIN is LOG, MOVE_SKIP MOVE2, QUAKE SG_QUAKE, BGM_WAIT_START BGM_WAITSTART and
// BGM_WAIT_FADE BGM_WAITFADE.
constexpr std::array<Op, 107> kCommands = {
    Op::EQU, Op::EQUN, Op::EQUV, Op::ADD, Op::SUB, Op::MUL, Op::DIV, Op::MOD, Op::AND, Op::OR,                          // 0
    Op::RANDOM, Op::VARSTR, Op::SET, Op::FLAGCLR, Op::GOTO, Op::ONGOTO, Op::GOSUB, Op::IFY, Op::IFN, Op::RETURN,        // 10
    Op::JUMP, Op::FARCALL, Op::FARRETURN, Op::JUMPPOINT, Op::END, Op::VARSTR_SET, Op::TALKNAME_SET, Op::ARFLAGSET,      // 20
    Op::COLORBG_SET, Op::SPLINE_SET,                                                                                    // 28
    Op::SHAKELIST_SET, Op::MESSAGE, Op::MESSAGE_CLEAR, Op::SELECT, Op::CLOSE_WINDOW, Op::LOG_BEGIN, Op::LOG_PAUSE,      // 30
    Op::LOG_END, Op::VOICE, Op::WAIT_COUNT,                                                                             // 37
    Op::WAIT_TIME, Op::FFSTOP, Op::INIT, Op::STOP, Op::IMAGELOAD, Op::IMAGEUPDATE, Op::ARC, Op::MOVE, Op::MOVE_SKIP,    // 40
    Op::ROT,                                                                                                            // 49
    Op::PEND, Op::FADE, Op::SCALE, Op::SHAKE, Op::SHAKELIST, Op::BASE, Op::MCMOVE, Op::MCARC, Op::MCROT, Op::MCSHAKE,   // 50
    Op::MCFADE, Op::WAIT, Op::DRAW, Op::WIPE, Op::FRAMEON, Op::FRAMEOFF, Op::FW, Op::SCISSOR, Op::DELAY, Op::RASTER,    // 60
    Op::TONE, Op::SCALECOSSIN, Op::BMODE, Op::SIZE, Op::SPLINE, Op::DISP, Op::MASK, Op::QUAKE, Op::BGM,                 // 70
    Op::BGM_WAIT_START,                                                                                                 // 79
    Op::BGM_WAIT_FADE, Op::SE, Op::SE_STOP, Op::SE_WAIT, Op::VOLUME, Op::MOVIE, Op::SETCGFLAG, Op::EX, Op::TROPHY,      // 80
    Op::SETBGMFLAG,                                                                                                     // 89
    Op::TASK, Op::BTFUNC, Op::BATTLE, Op::KOEP, Op::BT_ACCESSORY_SELECT, Op::UNDO_CLEAR, Op::PTFUNC, Op::PT,            // 90
    Op::GMFUNC, Op::GM,                                                                                                 // 98
    Op::DEL_CALLSTACK, Op::FULLQUAKE_ZOOM, Op::LBFUNC, Op::LBBG, Op::HAIKEI_SET, Op::SAYAVOICETEXT, Op::UNKNOWN,        // 100
};

constexpr int kLanguages = 2;

// In 0x4b9d00, between `_select_count` and `_build_count`.
constexpr std::array<std::string_view, 5> kTableScripts = {"_VARSTR", "_SPLINE", "_QUAKE", "_TALKNAME", "_COLORBG"};

}  // namespace

ScriptDialect ScriptDialect::littleBusters() {
    ScriptDialect d;
    d.table = kCommands;
    d.commands = static_cast<int>(kCommands.size());
    d.letterStrings = false;  // its texts have other forms, which the text on show takes apart (0x475ae0 on)
    d.buildCounts = true;     // 16 bits for each script, no number of languages in front (0x4b9d00)
    d.languages = kLanguages;
    d.plainTexts = true;
    d.twoRanks = true;
    d.simpleLoads = true;
    d.looksAtOlderList = true;
    d.stringsFromZero = true;
    d.farCallFirst = 20011;
    d.returnForgets = true;
    d.plainOnGoto = true;
    d.flagSetsAsList = true;
    d.jumpEndsRun = true;
    d.fixedSize = true;
    d.labelsFromFirst = true;
    d.tableScripts = kTableScripts;
    return d;
}

void listEarlyOperands(Lister& l, Op op, const ScriptInstruction& in) {
    const auto many = [&](int32_t count, auto&& one) {
        for (int32_t i = 0; i < count; ++i) one();
    };
    const auto numbers = [&](std::initializer_list<const char*> names) {
        for (const char* name : names) l.i16(name);
    };
    // A text per language.
    const auto texts = [&](const char* name) { many(kLanguages, [&] { l.utf16Text(name); }); };

    switch (op) {
        // ---- variables and the way through the script: 0x4894a0
        case Op::EQU: case Op::ADD: case Op::SUB: case Op::AND: case Op::OR:
            l.variable();
            l.expression("value");
            l.i16("variable offset");
            break;
        case Op::EQUN:
            l.variable();
            numbers({"value", "variable offset"});
            break;
        case Op::MUL: case Op::DIV: case Op::MOD:
            l.i16("variable");
            l.expression("value");
            l.i16("variable offset");
            break;
        case Op::RANDOM:
            l.variable();
            l.expression("from");
            l.expression("to");
            l.i16("variable offset");
            break;
        case Op::VARSTR:
            if (l.i16("string variable") < 8) many(kLanguages, [&] { l.i16("string", -1); });
            break;
        case Op::SET:
            l.variable();
            while (!l.atEnd()) l.u8("value");
            break;
        case Op::FLAGCLR: numbers({"from", "to", "value"}); break;
        case Op::GOTO: l.label("label"); break;
        case Op::ONGOTO:
            l.expression("index");
            while (l.r.position() + 4 <= in.operands.size()) l.label("label");  // as many as the index says
            break;
        case Op::GOSUB:
            l.i16("call id");
            l.label("label");
            break;
        case Op::IFY: case Op::IFN:
            l.expression("condition");
            l.label("label");  // read only when the jump is taken
            break;
        case Op::RETURN: case Op::FARRETURN: l.i16("forget all calls"); break;  // below 0
        case Op::JUMP:
            l.textToExpand("script");
            l.label("label");
            break;
        case Op::FARCALL:
            l.i16("call id");
            l.utf8Text("script");
            l.label("label");
            for (int i = 0; i < 10 && !l.atEnd(); ++i) l.expression("parameter");
            break;
        case Op::JUMPPOINT: l.i16("kind"); break;  // the main context only
        case Op::VARSTR_SET: case Op::TALKNAME_SET:
            l.i16("string");
            l.utf16Text("text");
            break;
        case Op::ARFLAGSET: {
            l.i16("number before the first script");
            const int32_t count = l.i16("scripts");
            for (int32_t i = 0; i < count && !l.atEnd(); ++i) many(4, [&] { l.i16("texts"); });
            break;
        }
        case Op::COLORBG_SET:
            l.u16("picture");
            for (const char* name : {"alpha", "red", "green", "blue"}) l.u8(name);
            numbers({"width", "height"});
            break;
        case Op::SPLINE_SET: case Op::SHAKELIST_SET:
            l.i16("number");
            l.rest("data");
            break;

        // ---- text
        case Op::MESSAGE:
            l.u16("voice");
            texts("text");
            l.marks("marks");
            l.i16("sound");  // below 0: the variable of that number holds it
            break;
        case Op::SELECT:
            numbers({"answer variable", "choice number", "id"});
            l.u16("first text number");
            texts("items");
            numbers({"kind", "count"});
            break;
        case Op::CLOSE_WINDOW:
            l.i16("frames", 20);
            l.s8("kind");
            break;
        case Op::LOG_BEGIN:
            l.u16("voice");
            texts("text");
            break;
        case Op::LOG_END: l.i16("mode"); break;
        case Op::VOICE: l.u16("voice"); break;
        case Op::WAIT_COUNT:
            l.i16("count");
            l.i16("mode", 1);
            break;
        case Op::WAIT_TIME: l.i32("count"); break;
        case Op::FFSTOP:
            // While the script is run through, 4 is a RETURN with its operand; that one is not looked for otherwise.
            if (l.s8("mode") == 4) l.i16("forget all calls");
            break;

        // ---- the screen. Places are 16-bit numbers and sizes hundredths.
        case Op::INIT:
            l.s8("group");
            l.s8("index", -1);
            break;
        case Op::STOP: l.picture(); break;
        case Op::IMAGELOAD:
            l.picture();
            l.u16("picture");
            l.s8("layer");
            l.s8("flip");
            l.place("x");
            l.place("y");
            l.s8("keep");
            break;
        case Op::IMAGEUPDATE:
            l.picture();
            l.u16("picture");
            l.s8("layer");
            l.s8("flip");
            break;
        case Op::ARC: case Op::MCARC:
            l.picture();
            numbers({"frames", "from angle", "to angle"});
            l.f32("x radius");
            l.f32("y radius");
            if (op == Op::ARC) l.i16("mode");
            break;
        case Op::MOVE: case Op::MOVE_SKIP:
            l.picture();
            l.s8("way");
            l.i16("frames");
            l.place("x");
            l.orNow();
            l.place("y");
            l.orNow();
            break;
        case Op::ROT:
            l.picture();
            numbers({"frames", "x angle", "y angle", "z angle"});
            break;
        case Op::PEND:
            l.picture();
            numbers({"frames", "count", "x angle", "y angle", "z angle", "keep when skipping"});
            break;
        case Op::FADE:
            l.picture();
            l.u8("alpha");
            l.i16("frames");
            l.s8("keep when skipping");
            l.s8("turns");
            break;
        case Op::SCALE:
            l.picture();
            l.i16("frames");
            l.i16("x scale", 100);
            l.i16("y scale", 100);
            l.s8("there and back");
            l.s8("mode");
            numbers({"centre x", "centre y", "delay"});
            l.s8("easing");
            break;
        case Op::SHAKE:
            l.picture();
            numbers({"frames", "swings", "x amount", "y amount"});
            l.s8("now");
            break;
        case Op::SHAKELIST:
            l.picture();
            numbers({"on", "list"});
            break;
        case Op::BASE:
            l.picture();
            numbers({"x", "y"});
            l.orNow();
            break;
        case Op::MCMOVE:
            l.picture();
            numbers({"frames", "pause"});
            l.place("x");
            l.orNow();
            l.place("y");
            l.orNow();
            break;
        case Op::MCROT: case Op::DELAY:
            l.picture();
            l.i16("value");
            break;
        case Op::MCSHAKE:
            l.picture();
            numbers({"frames", "swings", "x amount", "y amount", "pause"});
            break;
        case Op::MCFADE:
            l.picture();
            l.i16("frames");
            l.u8("from alpha");
            l.u8("to alpha");
            l.i16("pause");
            break;
        case Op::WAIT:
            l.i16("frames", -1);
            l.i16("flags");
            l.s8("group", -1);
            l.s8("index", -1);
            break;
        case Op::DRAW:
            l.i16("frames");
            for (const char* name : {"kind", "first", "second"}) l.i16(name, -1);
            break;
        case Op::WIPE: numbers({"kind", "mask picture", "frames", "unused"}); break;
        case Op::FW:
            l.i16("number");
            l.s8("first");
            l.s8("second");
            break;
        case Op::SCISSOR:
            l.picture();
            numbers({"x", "y", "width", "height"});
            break;
        case Op::RASTER:
            l.picture();
            numbers({"on", "amount", "wave length", "period"});
            break;
        case Op::TONE:
            l.picture();
            for (const char* name : {"red", "green", "blue"}) l.u8(name);
            break;
        case Op::SCALECOSSIN:
            l.picture();
            l.s8("kept");
            l.s8("runs");
            numbers({"limit", "centre x", "centre y", "x from", "x to", "y from", "y to"});
            break;
        case Op::BMODE: case Op::DISP:
            l.picture();
            l.s8("value");
            break;
        case Op::SIZE:
            l.picture();
            numbers({"width", "height"});
            l.orNow();
            break;
        case Op::SPLINE:
            l.picture();
            numbers({"loop", "spline"});
            break;
        case Op::MASK:
            l.picture();
            l.s8("value", -1);
            break;
        case Op::QUAKE:
            l.picture();
            l.s8("kind");
            numbers({"frames", "amount"});
            for (const char* name : {"direction", "runs", "fading runs"}) l.s8(name);
            break;
        case Op::FULLQUAKE_ZOOM:  // 0x4859b0 gets the second, the fourth twice and the last two
            numbers({"unused", "frames"});
            l.s8("unused");
            l.s8("runs");
            numbers({"centre x", "centre y"});
            break;

        // ---- sound
        case Op::BGM:
            l.i32("music");  // below 0: the variable of that number holds it
            l.i16("frames");
            l.s8("mode", 2);
            l.u8("volume");
            if (!l.r.present()) l.setLast(255);
            l.s8("cross fade");
            break;
        case Op::SE: {
            const int32_t channel = l.s8("channel", -1);
            const int32_t sound = l.i32("sound");
            if (sound == 0) {
                l.i16("frames");
            } else if (channel <= 23 && (channel >= 0 || sound > 0)) {
                l.s8("mode");
                l.u8("volume");
                if (!l.r.present()) l.setLast(255);
                l.s8("pan");
                l.i16("fade in");
            }
            break;
        }
        case Op::SE_STOP:
            l.i16("channel", -1);
            l.i16("frames");
            break;
        case Op::SE_WAIT:
            l.s8("channel");
            l.i32("sound", -1);
            break;
        case Op::VOLUME:
            l.s8("kind");
            l.s8("channel");
            l.u8("volume");
            l.i16("frames");
            break;
        case Op::KOEP: {
            l.i16("channel");  // 0: a free one, below 0: the variable of that number holds it
            if (l.i32("sound") == 0) l.i16("frames");
            break;
        }
        case Op::MOVIE:
            l.utf8Text("movie");
            l.s8("sound goes on");
            l.s8("kind");
            l.u16("picture");
            l.i16("volume", 255);
            numbers({"fade frames", "first sound", "second sound"});
            break;

        // ---- the rest
        case Op::SETCGFLAG: l.i16("picture"); break;
        case Op::EX:
            l.i16("code");
            l.rest("data");
            break;
        case Op::TROPHY: l.i16("trophy"); break;
        case Op::SETBGMFLAG: l.i32("music"); break;
        case Op::TASK:
            l.task("task");
            l.rest("data");
            break;
        case Op::DEL_CALLSTACK: l.i16("calls"); break;

        // ---- the games in the game: 0x515190 and 0x5164a0
        case Op::BTFUNC: {
            l.i16("answer variable");
            const int32_t function = l.i16("function");
            if (function == 0) {  // the names of the 142 things a fighter can have, each with three numbers
                many(142, [&] {
                    for (const char* name : {"kind", "first value", "second value"}) l.s8(name);
                    texts("name");
                });
            } else if (function == 1) {
                many(746, [&] { texts("text"); });
            } else if (function == 100 || function == 101 || function == 103 || function == 300) {
                l.i16("value");
            } else if (function == 102 || function == 201) {
                many(3, [&] { l.i16("value"); });
            }
            break;
        }
        case Op::BATTLE: l.rest("data"); break;  // cBattle takes them itself (0x56c1a0)
        case Op::BT_ACCESSORY_SELECT:
            numbers({"answer variable", "unused", "id"});
            if (l.i16("own last item") == 0) l.expression("thing");
            else texts("last item");
            break;
        case Op::PTFUNC:
            if (l.i16("function") == 0) many(3, [&] { l.expression("value"); });
            break;
        case Op::PT: many(3, [&] { l.expression("value"); }); break;
        case Op::GMFUNC:
            if (l.i16("function") == 100) many(2, [&] { l.expression("value"); });
            break;
        case Op::LBFUNC: l.i16("function"); break;

        // ---- nothing is read
        case Op::END: case Op::MESSAGE_CLEAR: case Op::BGM_WAIT_START: case Op::BGM_WAIT_FADE: case Op::UNDO_CLEAR: case Op::LBBG:
        case Op::HAIKEI_SET:
            break;
        // ---- in the tables, but no code for them: EQUV, LOG_PAUSE, FRAMEON, FRAMEOFF, GM, SAYAVOICETEXT, UNKNOWN
        default:
            if (in.command != ScriptInstruction::kEnd) l.unknown();
            break;
    }
}

}  // namespace nyan::luca
