// LITBUS_WIN32.exe's script machine: its list of commands, its operands, its expressions with two ranks, its variables and the way
// through its scripts, on made-up scripts.

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <set>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/script_expression.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_reach.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/little_busters_games.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

const ScriptDialect kDialect = ScriptDialect::littleBusters();

// A script of this exe; places are given as numbers.
class Maker {
public:
    Bytes data;

    Maker& u8(int v) { data.push_back(static_cast<uint8_t>(v)); return *this; }
    Maker& i16(int v) { return u8(v & 0xFF).u8(v >> 8 & 0xFF); }
    Maker& i32(int v) { return i16(v & 0xFFFF).i16(v >> 16 & 0xFFFF); }
    Maker& text(std::string_view s) {
        for (const char c : s) u8(c);
        return u8(0);
    }
    Maker& wide(std::u16string_view s) {
        for (const char16_t c : s) i16(c);
        return i16(0);
    }
    // Begins a command; the one before gets its length.
    Maker& op(Op op, int textNumber = -1) {
        close();
        start_ = data.size();
        i16(0).u8(kDialect.command(op)).u8(textNumber >= 0 ? 2 : 0);
        if (textNumber >= 0) i16(textNumber);
        return *this;
    }
    int here() {
        close();
        return static_cast<int>(data.size());
    }
    Bytes done() {
        close();
        return data;
    }

private:
    void close() {
        if (start_ == kNone) return;
        const size_t length = data.size() - start_;
        data[start_] = static_cast<uint8_t>(length);
        data[start_ + 1] = static_cast<uint8_t>(length >> 8);
        if (length & 1) data.push_back(0);
        start_ = kNone;
    }
    static constexpr size_t kNone = static_cast<size_t>(-1);
    size_t start_ = kNone;
};

VariableCounts counts() {
    Bytes file;
    for (const int n : {40, 9, 8, 531, 20, 7, 9, 3, 2, 2, 20, 30, 17, 17, 6, 10, 10, 10, 10}) {
        file.push_back(static_cast<uint8_t>(n));
        file.push_back(static_cast<uint8_t>(n >> 8));
    }
    return VariableCounts::parseLittleBusters(file);
}

class Host : public ScriptHost {
public:
    std::vector<std::string> notes;
    bool jumps = false;

    void command(ScriptVm& vm) override { notes.push_back("command " + std::to_string(vm.command())); }
    bool jumping() override { return jumps; }
    bool runningThrough() override { return jumps; }
    bool atEnd(ScriptVm& vm) override {
        if (!jumps) return false;
        notes.push_back("jump ends");
        vm.repeat();
        return true;
    }
    void log(const std::string& line) override { notes.push_back("log: " + line); }
};

struct Bench {
    Host host;
    ScriptMachine machine;
    ScriptVm vm;

    explicit Bench(const std::vector<std::pair<std::string, Bytes>>& files)
        : machine(library(files), kDialect, counts(), host, 1920, 1080), vm(machine, true) {}
    static std::shared_ptr<ScriptLibrary> library(const std::vector<std::pair<std::string, Bytes>>& files) {
        std::vector<std::string> names;
        for (const auto& f : files) names.push_back(f.first);
        return std::make_shared<ScriptLibrary>(names, 1, [files](size_t i) { return files.at(i).second; }, [](size_t) { return 0u; });
    }
    void run(int limit = 100) {
        vm.running = true;
        while (vm.running && vm.started && vm.notAtEnd && limit-- > 0) {
            vm.fetch();
            vm.run();
        }
    }
};

void commandList() {
    CHECK_EQ(kDialect.commands, 107);
    CHECK(kDialect.op(31) == Op::MESSAGE);
    CHECK(kDialect.op(104) == Op::HAIKEI_SET);
    CHECK_EQ(kDialect.command(Op::JUMP), 20);
    CHECK_EQ(kDialect.command(Op::FULLQUAKE_ZOOM), 101);
    CHECK_EQ(kDialect.command(Op::SEPIA), -1);
    for (int i = 0; i < kDialect.commands; ++i) {
        CHECK_EQ(kDialect.command(kDialect.op(i)), i);
    }
}

void expressions() {
    std::map<int32_t, int32_t> variables{{1, 1}, {5, 50}, {8, 80}, {12, -3}};
    std::vector<std::string> log;
    const auto value = [&](std::string_view text) {
        return evaluateTwoRanks(text, [&](int32_t n) { return variables[n]; }, [&](const char* line) { log.push_back(line); });
    };
    CHECK_EQ(value(""), 0);
    CHECK_EQ(value("2+3*4"), 14);
    CHECK_EQ(value("(2+3)*4"), 20);
    CHECK_EQ(value("20-3-4"), 13);
    CHECK_EQ(value("7,9"), 7);
    // && and || bind as tightly as *, comparisons as loosely as +.
    CHECK_EQ(value("1==1&&2==2"), 0);  // (1 == (1 && 2)) == 2
    CHECK_EQ(value("3==1&&2"), 0);
    CHECK_EQ(value("1+1==2"), 1);
    CHECK_EQ(value("2==1+1"), 1);  // (2 == 1) + 1
    CHECK_EQ(value("5==1+1"), 1);
    CHECK_EQ(value("1<<4>>2"), 4);
    CHECK_EQ(value("-16>>2"), -4);
    CHECK_EQ(value("6&3|8"), 10);
    CHECK_EQ(value("3<>4"), 1);
    CHECK_EQ(value("3=>3"), 1);
    CHECK_EQ(value("4=<3"), 0);
    CHECK_EQ(value("-(2+3)*-2"), 10);
    CHECK_EQ(value("!0+!7"), 1);
    CHECK_EQ(value("!"), 1);
    CHECK_EQ(value("2*-3"), -6);
    CHECK_EQ(value("#5"), 50);
    CHECK_EQ(value("#5[1+2]"), 80);
    CHECK_EQ(value("#5[#1[0]+2]+1"), 81);
    CHECK_EQ(value("?12+?7"), 1);
    CHECK_EQ(value("7/2*2"), 6);
    CHECK_EQ(value("-7/2"), -3);
    CHECK(log.empty());
    CHECK_EQ(value("7/0+1"), 1);
    CHECK_EQ(value("(2+3"), 5);
    CHECK_EQ(log.size(), size_t{2});
}

void operands() {
    Maker m;
    m.op(Op::MESSAGE).i16(12).wide(u"ab").wide(u"").u8(3).i16(-5);
    m.op(Op::SE).u8(2).i32(100).u8(1);
    m.op(Op::SE).u8(255).i32(0).i16(30);
    m.op(Op::FARCALL).i16(4).text("next").i32(40).text("1").text("2+2");
    m.op(Op::MOVE).u8(1).u8(2).u8(0).i16(10).i16(-32768).i16(6);
    m.op(Op::EQU).i16(-1000).text("#1").text("3");
    const ScriptFile f(1, "a", m.done());
    int32_t at = 0;
    const auto next = [&] {
        const ScriptInstruction in = f.at(at);
        at = in.next;
        const DecodedOperands d = decodeOperands(in, kDialect);
        CHECK(d.known);
        CHECK_EQ(d.consumed, in.operands.size());
        return d;
    };
    DecodedOperands d = next();
    CHECK_EQ(d.list.size(), size_t{5});
    CHECK(d.list[1].text.str() == u"ab");
    CHECK(d.list[2].present && d.list[2].text.empty());
    CHECK_EQ(d.list[3].value, 7);  // undo (always), wait and cont, not finish
    CHECK_EQ(d.list[4].value, -5);
    d = next();
    CHECK_EQ(d.list[3].value, 255);  // the volume that is not given
    d = next();
    CHECK_EQ(d.list.size(), size_t{3});
    CHECK_EQ(d.list[2].value, 30);
    d = next();
    CHECK_EQ(d.list.size(), size_t{5});
    d = next();
    CHECK(!d.list[4].present && d.list[5].present);
    d = next();
    CHECK(d.list[2].present);

    // The marks: a byte with two of the three; without one, wait and finish.
    const Bytes two = {6}, none = {0};
    OperandReader r(two, kDialect);
    MessageMarks marks = r.messageMarks();
    CHECK(!marks.wait && marks.cont && marks.finish);
    OperandReader r2(none, kDialect);
    marks = r2.messageMarks();
    CHECK(marks.wait && !marks.cont && marks.finish);
}

void variables() {
    const VariableCounts c = counts();
    CHECK_EQ(c.bits, 40);
    CHECK_EQ(c.shorts, 20);
    CHECK_EQ(c.systemBits, 9);
    CHECK_EQ(c.parameters, 20);
    CHECK_EQ(c.temporary, 30);
    CHECK_EQ(c.engineShorts, 17);
    CHECK_EQ(c.engineBytes, 0);
    CHECK_EQ(c.constantStrings, 6);
    VariableStore v(c);
    // Nothing is held within a kind's range; the upper bits go.
    v.write(2001, 7);
    CHECK_EQ(v.read(2001), 3);
    v.write(4001, 0x1F);
    CHECK_EQ(v.read(4001), 15);
    v.write(6001, 200);
    CHECK_EQ(v.read(6001), -56);
    v.write(6405, 200);
    CHECK_EQ(v.read(6405), 200);
    v.write(6405, 255);
    CHECK_EQ(v.read(6405), -1);
    v.write(6451, 200);
    CHECK_EQ(v.read(6451), -56);
    v.write(8001, 0x18000);
    CHECK_EQ(v.read(8001), -32768);
    v.write(1, 5);
    CHECK_EQ(v.read(1), 1);
    v.write(28001, 40000);
    CHECK_EQ(v.read(28001), 40000);
    CHECK_EQ(v.read(30001), -1);

    // The engine's variables by the names they have in the newer exes.
    v.write(EngineVar{26008}, 1);
    CHECK_EQ(v.read(26006), 1);
    v.write(28002, 7);
    CHECK_EQ(v.read(EngineVar{30009}), 7);
    CHECK_EQ(v.read(EngineVar{30001}), 1280);
    v.write(EngineVar{26019}, 1);  // it has no such one
    CHECK_EQ(v.read(EngineVar{26019}), 0);
    CHECK_EQ(v.read(26019), 0);
    v.write(22001, 9);
    v.clear();
    CHECK_EQ(v.read(22001), 9);
    CHECK_EQ(v.read(28002), 0);
}

void flow() {
    Maker one, two;
    one.op(Op::EQUN).i16(8001).i16(3).i16(0);
    one.op(Op::FARCALL).i16(1).text("TWO").i32(0).text("#8001").text("#20011+1");
    const int back = one.here();
    one.op(Op::EQUN).i16(8005).i16(77).i16(0);
    one.op(Op::RETURN).i16(-1);  // only forgets the calls
    one.op(Op::EQUN).i16(8006).i16(78).i16(0);
    one.op(Op::JUMP).text("t$3").i32(0);
    two.op(Op::ADD).i16(8001).text("#20011+#20012*10").i16(1);
    two.op(Op::ONGOTO).text("#8009").i32(0).i32(1000);
    two.op(Op::FARRETURN);
    Maker strings;
    strings.op(Op::VARSTR_SET).i16(0).wide(u"none");
    strings.op(Op::VARSTR_SET).i16(5).wide(u"wo");
    strings.op(Op::VARSTR_SET).i16(6).wide(u"too far");
    Maker names;
    names.op(Op::TALKNAME_SET).i16(3).wide(u"Somebody");
    Maker colours;
    colours.op(Op::COLORBG_SET).i16(9).u8(255).u8(1).u8(2).u8(3).i16(640).i16(0);
    Maker flags;
    flags.op(Op::ARFLAGSET).i16(1).i16(1).i16(9).i16(0).i16(1).i16(0);
    Bench b({{"ONE", one.done()}, {"TWO", two.done()}, {"_VARSTR", strings.done()}, {"_TALKNAME", names.done()},
             {"_COLORBG", colours.done()}, {"_ARFLAG", flags.done()}});
    b.machine.boot();
    b.machine.resetReadFlags();
    CHECK(b.machine.tables.talkNames.at(3) == u"Somebody");
    CHECK_EQ(b.machine.tables.colours.at(0).colour, 0xFF030201u);
    CHECK_EQ(b.machine.tables.colours.at(0).width, 960);  // whichever context runs it
    CHECK_EQ(b.machine.tables.colours.at(0).height, 1080);
    CHECK(b.machine.readFlags.known(2, 8) && !b.machine.readFlags.known(2, 9) && !b.machine.readFlags.known(1, 0));
    CHECK_EQ(b.machine.readFlags.count(), 24);

    b.vm.strings = StringVariables(b.machine.strings);
    b.vm.strings.choice(3).numbers = {5, 0, 0};
    CHECK(b.vm.load("one"));
    b.vm.textNumber = 12;
    b.run();
    // The second value was worked out before the first was stored.
    CHECK_EQ(b.vm.read(8002), 3 + 10);
    CHECK_EQ(b.vm.read(8005), 77);
    CHECK_EQ(b.vm.read(8006), 78);
    // JUMP goes on in the next frame.
    CHECK_EQ(b.vm.scriptNumber(), 2);
    CHECK(!b.vm.running && b.vm.started);
    CHECK_EQ(b.vm.position, 0);
    CHECK_EQ(b.vm.textNumber, -1);
    CHECK(b.host.notes.empty());
    // At its end there is nobody to return to.
    b.run();
    CHECK(!b.vm.started);

    // The same in a jump: it runs on, and ends where the scenario would.
    b.vm.started = false;
    b.host.jumps = true;
    CHECK(b.vm.load("one"));
    b.run();
    CHECK_EQ(b.host.notes.size(), size_t{1});
    CHECK(b.vm.started && !b.vm.running);

    // Another build of a script: the place is looked for by the call's number.
    b.host.jumps = false;
    b.vm.started = false;
    b.vm.variables.callDepth = 0;
    CHECK(b.vm.load("ONE"));
    b.vm.fetch(), b.vm.run(), b.vm.fetch(), b.vm.run();
    CHECK_EQ(b.vm.calls[0].position, back);
    b.vm.calls[0].position = 2;
    b.vm.calls[0].buildTime = 5;
    b.vm.next = 0;  // stays: nothing comes before a place above 0
    while (b.vm.scriptNumber() == 2) b.vm.fetch(), b.vm.run();
    CHECK_EQ(b.vm.next, back);

    // Without the script it names JUMP goes on in the old one.
    CHECK(!b.vm.load("three"));
    CHECK_EQ(b.vm.scriptNumber(), 1);
}

// RETURN as FFSTOP 4 uses it: with a number below 0 only the calls are forgotten, else the script stops where nothing called it.
void returnsBy() {
    Maker one;
    one.op(Op::EQUN).i16(8001).i16(3).i16(0);
    Bench b({{"ONE", one.done()}});
    CHECK(b.vm.load("one"));
    b.vm.running = b.vm.notAtEnd = b.vm.started = true;
    b.vm.variables.callDepth = 2;
    b.vm.returnBy(-1);
    CHECK_EQ(b.vm.variables.callDepth, 0);
    CHECK(b.vm.notAtEnd && b.vm.running);
    b.vm.returnBy(0);
    CHECK(!b.vm.started && !b.vm.running);
}

// The marks behind a message's texts, which have no lengths here: the last one in its script, too.
void marksBehindTexts() {
    Maker one;
    one.op(Op::MESSAGE).i16(7).wide(u"abc").wide(u"de").u8(0b11).i16(0);
    one.op(Op::MESSAGE).i16(0).wide(u"").wide(u"f").u8(0b1).i16(0);
    Bench b({{"ONE", one.done()}});
    Context c(b.machine, contextRulesFor(LucaGame::LittleBusters, Style{}), true);
    CHECK(c.load("one"));
    for (const bool first : {true, false}) {
        c.fetch();
        CHECK_EQ(c.operands().u16(), first ? 7 : 0);
        const ShownText shown = c.readTexts();
        CHECK(shown.text[0] == (first ? u"abc" : u"") && shown.text[1] == (first ? u"de" : u"f"));
        const MessageMarks behind = c.marksBehind(shown), read = c.operands().messageMarks();
        CHECK(behind.wait == read.wait && behind.cont == read.cont && behind.finish == read.finish);
    }

    // The words of what is being said go with it.
    for (int i = 0; i < 5; ++i) c.variables.write(28013 + i, 5 + i);
    const uint32_t blocks = c.endedBlocks;
    c.endBlock();
    CHECK_EQ(c.endedBlocks, blocks + 1);
    for (int i = 0; i < 5; ++i) CHECK_EQ(c.variables.read(28013 + i), i == 0 ? 5 : 0);
}

// What stands for the games as long as nobody plays them.
void noGames() {
    const LittleBustersGames games;
    CHECK(!games.hidesDate());
    const ScriptRules rules = scriptRulesFor(LucaGame::LittleBusters);
    CHECK(rules.early && !rules.drawCommits && !rules.menusStopSkipping && !rules.runModesSkipScene && !rules.menuStopsGoingBack);
    CHECK(!scriptRulesFor(LucaGame::Kanon).early && scriptRulesFor(LucaGame::Cartagra).drawCommits);
}

void strings() {
    Maker m;
    m.op(Op::VARSTR).i16(0).i16(4);
    m.op(Op::VARSTR).i16(7).i16(-1).i16(2);
    m.op(Op::VARSTR).i16(8).i16(1);
    Bench b({{"a", m.done()}});
    for (int i = 0; i < 6; ++i) b.machine.strings.setConstant(0, i, {std::u16string(1, static_cast<char16_t>(u'a' + i))});
    b.machine.strings.names[1][0] = u"Name";
    b.vm.strings = StringVariables(b.machine.strings);
    b.vm.load("a");
    b.run(3);
    CHECK(b.vm.strings.held(0, 0) == u"e" && b.vm.strings.held(0, 1) == u"e");
    CHECK(b.vm.strings.held(7, 0) == u"a" && b.vm.strings.held(7, 1) == u"c");
    CHECK(b.vm.strings.held(2, 0) == u"a");
    CHECK(b.vm.strings.get(2, 0) == u"Name");  // in names alone
    CHECK_EQ(b.host.notes.size(), size_t{1});
}

void onlyLooking() {
    Maker m;
    m.op(Op::EQUN).i16(8001).i16(1).i16(0);
    m.op(Op::BGM).i32(1);
    m.op(Op::GOTO).i32(0);
    m.op(Op::FADE).u8(0).u8(0).u8(0);
    m.op(Op::QUAKE);
    m.op(Op::WAIT_COUNT).i16(1);
    m.op(Op::CLOSE_WINDOW);
    m.op(Op::MESSAGE, 3).i16(0);
    Bench b({{"a", m.done()}});
    b.vm.load("a");
    b.vm.write(EngineVar{26021}, 1);
    std::vector<int> seen;
    while (b.vm.notAtEnd) seen.push_back(kDialect.command(static_cast<Op>(b.vm.fetch())));
    const std::vector<int> wanted = {1, 78, 51, 77, 31, -1};
    CHECK(seen == wanted);
}

}  // namespace

// What a macro leaves behind a condition of numbers alone is no part of the story; a call from elsewhere makes it one.
void constantConditions() {
    Maker m;
    m.op(Op::IFN).text("(4==6)").i32(0);
    const int never = m.here();
    m.op(Op::EQUN).i16(1).i16(1);
    m.op(Op::GOTO).i32(0);
    const int always = m.here();
    m.op(Op::IFN).text("(#1==1)").i32(0);
    const int sometimes = m.here();
    m.op(Op::EQUN).i16(2).i16(1);
    m.op(Op::IFY).text("1").i32(0);
    const int passedOver = m.here();
    m.op(Op::EQUN).i16(3).i16(1);
    const int last = m.here();
    m.op(Op::RETURN).i16(-1);
    m.op(Op::JUMP).text("MADE").i32(never);
    const int behindEnd = m.here();
    m.op(Op::END);
    Bytes data = m.done();
    const auto label = [&](int at, int to) {  // the label is the last of the command
        const size_t end = static_cast<size_t>(at) + data[static_cast<size_t>(at)];
        for (size_t i = 0; i < 4; ++i) data[end - 4 + i] = static_cast<uint8_t>(to >> (8 * i));
    };
    const ScriptFile first(1, "other", data);
    label(0, always);
    label(always, last);
    for (int at = never; at < last; at = first.at(at).next) {
        if (kDialect.op(first.at(at).command) == Op::GOTO) label(at, last);
        if (kDialect.op(first.at(at).command) == Op::IFY) label(at, last);
    }
    const ScriptFile script(1, "other", data);
    CHECK_EQ(constantCondition(script.at(0), kDialect).value_or(-1), 0);
    CHECK(!constantCondition(script.at(always), kDialect));
    const std::set<int32_t> away = behindConstants(script, kDialect, {});
    CHECK(away.count(never) == 1);
    CHECK(away.count(passedOver) == 1);
    CHECK(away.count(always) == 0);
    CHECK(away.count(sometimes) == 0);
    CHECK(away.count(last) == 0);
    CHECK(away.count(behindEnd) == 0);  // no condition keeps it away: nothing leads to it at all
    CHECK(behindConstants(script, kDialect, {never}).count(never) == 0);
    std::map<std::string, std::set<int32_t>> called;
    addCalledPlaces(script, kDialect, called);
    CHECK(called["made"].count(never) == 1);
}

void scriptEarlyTests() {
    commandList();
    expressions();
    operands();
    variables();
    flow();
    returnsBy();
    marksBehindTexts();
    noGames();
    strings();
    onlyLooking();
    constantConditions();
}

}  // namespace luca_tests
