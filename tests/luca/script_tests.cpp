// Scripts: framing, labels, operands, variables, expressions and the machine's own commands, on made-up scripts.

#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <string_view>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/script_ops.hpp"
#include "nyan/luca/script_vars.hpp"
#include "nyan/luca/script_vm.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

// ---- Writing scripts ----

// The operands of one command.
class Operands {
public:
    Bytes data;

    Operands& u8(int v) { data.push_back(static_cast<uint8_t>(v)); return *this; }
    Operands& i16(int v) { return u8(v & 0xFF).u8(v >> 8 & 0xFF); }
    Operands& i32(int64_t v) { return i16(static_cast<int>(v & 0xFFFF)).i16(static_cast<int>(v >> 16 & 0xFFFF)); }
    Operands& f32(float v) {
        uint32_t bits;
        std::memcpy(&bits, &v, 4);
        return i32(bits);
    }
    // A counted text: UTF-8 has a negative length, UTF-16 a positive one.
    Operands& text(std::string_view s) {
        i16(-static_cast<int>(s.size()));
        if (s.empty()) return *this;
        for (const char c : s) u8(c);
        return u8(0);
    }
    Operands& wide(std::u16string_view s) {
        i16(static_cast<int>(s.size()));
        return s.empty() ? *this : wideNul(s);
    }
    Operands& wideNul(std::u16string_view s) {
        for (const char16_t c : s) i16(c);
        return i16(0);
    }
    Operands& nul(std::string_view s) {
        for (const char c : s) u8(c);
        return u8(0);
    }
    // The offset of a place that Script::mark names, before or later.
    Operands& to(std::string place) {
        labels.emplace_back(data.size(), std::move(place));
        return i32(0);
    }

    std::vector<std::pair<size_t, std::string>> labels;
};

class Script {
public:
    int32_t here() const { return static_cast<int32_t>(data_.size()); }
    void mark(const std::string& place) { places_[place] = here(); }
    int32_t place(const std::string& name) const { return places_.at(name); }

    // Adds a command, with a source line and a text number if they are not below 0. Returns where it starts.
    int32_t add(Op op, const Operands& operands = {}, int line = -1, int textNumber = -1, int moreFlags = 0) {
        const int32_t start = here();
        Operands head;
        head.i16(0).u8(static_cast<int>(op)).u8((line >= 0 ? 1 : 0) | (textNumber >= 0 ? 2 : 0) | moreFlags);
        if (line >= 0) head.i16(line);
        if (textNumber >= 0) head.i16(textNumber);
        const size_t length = head.data.size() + operands.data.size();
        head.data[0] = static_cast<uint8_t>(length);
        head.data[1] = static_cast<uint8_t>(length >> 8);
        data_.insert(data_.end(), head.data.begin(), head.data.end());
        for (const auto& [at, name] : operands.labels) labels_.emplace_back(data_.size() + at, name);
        data_.insert(data_.end(), operands.data.begin(), operands.data.end());
        if (length & 1) data_.push_back(0);
        return start;
    }
    void raw(const Bytes& more) { data_.insert(data_.end(), more.begin(), more.end()); }

    Bytes bytes() const {
        Bytes out = data_;
        for (const auto& [at, name] : labels_) {
            for (size_t i = 0; i < 4; ++i) out[at + i] = static_cast<uint8_t>(places_.at(name) >> (8 * i));
        }
        return out;
    }

private:
    Bytes data_;
    std::map<std::string, int32_t> places_;
    std::vector<std::pair<size_t, std::string>> labels_;
};

using Files = std::vector<std::pair<std::string, Bytes>>;

std::shared_ptr<ScriptLibrary> library(const Files& files) {
    std::vector<std::string> names;
    for (const auto& f : files) names.push_back(f.first);
    return std::make_shared<ScriptLibrary>(names, 1, [files](size_t i) { return files.at(i).second; },
                                           [](size_t i) { return static_cast<uint64_t>(100 + i); });
}

VariableCounts someCounts() {
    VariableCounts c;
    c.bytes = 10; c.shorts = 20; c.ints = 30; c.bits = 40; c.systemBits = 9; c.systemBytes = 3; c.systemShorts = 2; c.systemInts = 2;
    c.parameters = 3; c.temporary = 10; c.engineBits = 45; c.engineBytes = 1; c.engineShorts = 33;
    c.stringVariables = 5; c.constantStrings = 4; c.ownStrings = 2; c.ownStringUnits = 64;
    return c;
}

// Takes note of what reaches it.
class Host : public ScriptHost {
public:
    std::vector<int> commands;
    std::vector<std::string> notes;
    std::map<int32_t, int32_t> gameValues;
    bool through = false;
    std::function<void(ScriptVm&)> onCommand;

    void command(ScriptVm& vm) override {
        commands.push_back(vm.command());
        if (onCommand) onCommand(vm);
    }
    void jumpPoint(ScriptVm& vm) override { notes.push_back("jump point " + std::to_string(vm.operands().i16())); }
    void scriptForTask(ScriptVm&, const std::string& task, int action, const std::u16string& script) override {
        notes.push_back(task + " " + std::to_string(action) + " " + utf16ToUtf8(script));
    }
    void print(ScriptVm&, const std::u16string& text) override { notes.push_back(utf16ToUtf8(text)); }
    void log(const std::string& line) override { notes.push_back("log: " + line); }
    void readFlagsReset() override { notes.push_back("flags reset"); }
    bool runningThrough() override { return through; }
    int32_t gameValue(ScriptVm&, int32_t n) override { return gameValues[n]; }
    void setGameValue(ScriptVm&, int32_t n, int32_t v) override { gameValues[n] = v; }
    std::optional<int32_t> call(ScriptVm&, std::u16string_view name, const std::vector<int32_t>& arguments) override {
        if (name == u"sum2") return 200;
        if (name != u"sum") return {};
        int32_t sum = 0;
        for (const int32_t v : arguments) sum += v;
        return sum;
    }
    std::optional<int32_t> taskValue(ScriptVm&, std::u16string_view task) override {
        return task == u"clock" ? std::optional<int32_t>(12) : std::nullopt;
    }
};

// A machine with one context, running `files`.
struct Bench {
    Host host;
    ScriptMachine machine;
    ScriptVm vm;

    explicit Bench(const Files& files, ScriptDialect dialect = ScriptDialect::older(), VariableCounts counts = someCounts())
        : machine(library(files), dialect, counts, host, 1280, 720), vm(machine, true) {}
    // Runs until the script stops by itself, at most `limit` commands.
    void run(int limit = 1000) {
        vm.running = true;
        while (vm.running && vm.started && vm.notAtEnd && limit-- > 0) {
            vm.fetch();
            vm.run();
        }
    }
};

// Runs one command in a script of its own and gives back the context.
std::unique_ptr<Bench> after(Op op, const Operands& operands, const std::function<void(Bench&)>& before = {},
                             ScriptDialect dialect = ScriptDialect::older()) {
    Script s;
    s.add(op, operands);
    auto bench = std::make_unique<Bench>(Files{{"one", s.bytes()}}, dialect);
    if (before) before(*bench);
    CHECK(bench->vm.load("one"));
    bench->run();
    return bench;
}

// ---- Files ----

void framing() {
    Script s;
    s.add(Op::GOTO, Operands().i32(0x1234), 77, 0x4005);
    const int32_t odd = s.add(Op::SEPIA, Operands().u8(1).u8(2).u8(3));
    const int32_t last = s.here();
    s.raw({0, 0, 125, 4, 9, 9, 9});  // length 0: to the end of the file
    const ScriptFile f(3, "a", s.bytes(), 11, 22);

    ScriptInstruction in = f.at(0);
    CHECK_EQ(in.command, 15);
    CHECK(in.hasLine() && in.hasTextNumber() && in.canStopJump());
    CHECK_EQ(in.line, 77);
    CHECK_EQ(in.textNumber, 0x4005);
    CHECK_EQ(in.operands.size(), 4u);
    CHECK_EQ(in.next, odd);
    in = f.at(odd);
    CHECK_EQ(in.operands.size(), 3u);  // the filling byte doesn't belong to them
    CHECK_EQ(in.next, last);
    in = f.at(last);
    CHECK_EQ(in.command, 125);
    CHECK(!in.canStopJump());
    CHECK_EQ(in.operands.size(), 3u);
    CHECK_EQ(in.next, f.size());
    CHECK_EQ(f.at(f.size()).command, ScriptInstruction::kEnd);
    CHECK(throws([&] { f.at(-2); }));
    const ScriptFile bad(1, "b", Bytes{2, 0, 0, 0});
    CHECK(throws([&] { bad.at(0); }));

    const std::string text = "\r\nstart:0(1),Second:-12(40)\r\n\r\nx:7(1),x:8(2)";
    const ScriptLabels labels(ByteSpan(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
    CHECK_EQ(labels.scripts(), 4u);
    CHECK_EQ(labels.of(1).size(), 2u);
    CHECK_EQ(labels.find(1, "second"), -12);
    CHECK_EQ(labels.find(1, ""), 0);
    CHECK_EQ(labels.find(2, "start"), 0);
    CHECK_EQ(labels.find(3, "X"), 7);  // the first one counts
    CHECK_EQ(labels.find(9, "x"), 0);

    const ScriptBuildTimes times = ScriptBuildTimes::parse(Operands().i16(3).i32(1000).i32(2000).data);
    CHECK_EQ(times.languages, 3);
    CHECK_EQ(times.of(1), 1000);
    CHECK_EQ(times.of(2), 2000);
    CHECK_EQ(times.of(3), 0);
    CHECK_EQ(times.of(0), 0);

    const auto lib = library({{"First", {}}, {"second", s.bytes()}});
    CHECK_EQ(lib->numberOf("FIRST"), 1);
    CHECK_EQ(lib->numberOf("third"), -1);
    CHECK_EQ(lib->nameOf(2), std::string("second"));
    CHECK_EQ(lib->script(2)->fileValue(), 101u);
    CHECK(lib->script(0) == nullptr && lib->script(3) == nullptr);
}

// ---- Operands ----

void readers() {
    const ScriptDialect older = ScriptDialect::older(), newer = ScriptDialect::newer();
    const Bytes data = Operands().i16(-3).u8(200).u8(200).i32(-70000).f32(1.5f).i16(0x3E00).data;
    OperandReader r(data, older);
    CHECK_EQ(r.i16(), -3);
    CHECK_EQ(r.u8(), 200);
    CHECK_EQ(r.s8(), -56);
    CHECK_EQ(r.i32(), -70000);
    CHECK(r.f32() == 1.5f);
    CHECK(r.half() == 1.5f);
    CHECK(r.atEnd());
    CHECK_EQ(r.i16(9), 9);
    CHECK(!r.present());

    // What does not fit is missing and leaves its bytes to the next one.
    const Bytes two = {5, 6};
    OperandReader small(two, older);
    CHECK_EQ(small.i32(77), 77);
    CHECK_EQ(small.u8(), 5);
    CHECK_EQ(small.i16(-1), -1);
    CHECK_EQ(small.u8(), 6);

    // A counted text needs more than its length behind the cursor: the last empty one is not read.
    const Bytes texts = Operands().text("ab").wide(u"cd").text("").data;
    OperandReader t(texts, older);
    CHECK_EQ(t.text().utf8(), std::string("ab"));
    CHECK(t.text().str() == u"cd");
    CHECK(t.text().empty());
    CHECK_EQ(t.position(), texts.size() - 2);
    CHECK(t.textToExpand().empty());
    CHECK(t.atEnd());

    // Bits, lowest first; the next whole byte closes them.
    const Bytes bits = {0x05, 7};
    OperandReader b(bits, older);
    CHECK(b.bit());
    CHECK(!b.bit());
    CHECK(b.bit());
    CHECK_EQ(b.u8(), 7);

    // Expressions: only the newer kind has numbers, only the older one UTF-16 texts.
    const Bytes numbers = Operands().i16(0x7FFE).i16(-5).i16(0x7FFD).i32(100000).i16(0x7FFC).f32(-2.9f).i16(12).data;
    OperandReader e(numbers, newer);
    CHECK_EQ(e.expression().number, -5);
    CHECK_EQ(e.expression().number, 100000);
    CHECK_EQ(e.expression().number, -2);
    CHECK(e.expression().kind == ScriptExpression::Kind::Missing);
    CHECK(e.atEnd());
    const Bytes wide = Operands().wide(u"1+2").text("#5").i16(0).data;
    OperandReader w(wide, older);
    CHECK(w.expression().text.str() == u"1+2");
    CHECK(w.expression().text.str() == u"#5");
    CHECK(w.expression().kind == ScriptExpression::Kind::Missing);

    CHECK(halfToFloat(0x0000) == 0.0f);
    CHECK(halfToFloat(0x3C00) == 1.0f);
    CHECK(halfToFloat(0xC100) == -2.5f);
    CHECK(halfToFloat(0x0001) == 1.0f / 16777216.0f);
    for (int h = 0; h < 0x7C00; ++h) {
        if (floatToHalf(halfToFloat(static_cast<uint16_t>(h))) != h) {
            CHECK_EQ(h, -1);
            break;
        }
    }
}

DecodedOperands decoded(Op op, const Operands& operands, const ScriptDialect& dialect) {
    Script s;
    s.add(op, operands);
    static std::vector<std::unique_ptr<ScriptFile>> kept;  // the operands point into the file
    kept.push_back(std::make_unique<ScriptFile>(1, "x", s.bytes()));
    return decodeOperands(kept.back()->at(0), dialect);
}

void layouts() {
    const ScriptDialect older = ScriptDialect::older(), newer = ScriptDialect::newer();
    CHECK_EQ(commandName(0), std::string_view("EQU"));
    CHECK_EQ(commandName(124), std::string_view("TASK"));
    CHECK_EQ(commandName(500), std::string_view(""));

    // MOVE's fourth operand is wider in the newer kind.
    DecodedOperands d = decoded(Op::MOVE, Operands().u8(1).u8(2).u8(0).u8(3).i16(60).f32(10).f32(20).i16(4), older);
    CHECK_EQ(d.list.size(), 8u);
    CHECK_EQ(d.integer(3), 3);
    CHECK_EQ(d.integer(4), 60);
    CHECK(d.number(6) == 20.0f);
    CHECK_EQ(d.consumed, 16u);
    d = decoded(Op::MOVE, Operands().u8(1).u8(2).u8(0).i16(300).i16(60).f32(10).f32(20).i16(4), newer);
    CHECK_EQ(d.integer(3), 300);
    CHECK_EQ(d.consumed, 17u);

    // SE with sound 0 stops a channel or all of them; only the newer kind has a delay for all.
    const Operands stopAll = Operands().u8(-1).i32(0).i16(30).u8(1).u8(0).i16(12);
    CHECK_EQ(decoded(Op::SE, stopAll, older).consumed, 9u);
    CHECK_EQ(decoded(Op::SE, stopAll, newer).consumed, 11u);
    CHECK_EQ(decoded(Op::SE, Operands().u8(3).i32(0).i16(30).u8(1).u8(0).i16(12), older).consumed, 11u);
    CHECK_EQ(decoded(Op::SE, Operands().u8(-1).i32(77).u8(2), older).list.size(), 10u);   // on any free channel
    CHECK_EQ(decoded(Op::SE, Operands().u8(-1).i32(-5).i16(30), newer).consumed, 5u);     // neither
    CHECK_EQ(decoded(Op::SE, Operands().u8(30).i32(77).i16(30), older).consumed, 5u);

    // A negative variable number takes an expression, a missing operand its default.
    d = decoded(Op::EQU, Operands().i16(-6001).text("#1").text("5"), older);
    CHECK_EQ(d.list.size(), 4u);
    CHECK(d.present(1) && !d.present(3));
    CHECK_EQ(d.integer(3), 0);

    // Strings: one text, or a script's name and one text per language.
    d = decoded(Op::VARSTR_SET, Operands().i16(201).wide(u"a"), older);
    CHECK_EQ(d.list.size(), 2u);
    d = decoded(Op::VARSTR_SET, Operands().text("one").i16(201).wide(u"a").wide(u"b").wide(u"c"), newer);
    CHECK_EQ(d.list.size(), 5u);
    CHECK(d.list[4].text.str() == u"c");

    CHECK(!decoded(Op::CLEAR_UNDO_INFO, {}, older).known);
    CHECK(decoded(Op::CLEAR_UNDO_INFO, {}, newer).known);
    CHECK_EQ(ScriptDialect::forCommandCount(135).stringsByScript, false);
    CHECK_EQ(ScriptDialect::forCommandCount(137).stringsByScript, true);
    CHECK(ScriptDialect::forGame(LucaGame::SummerPocketsRB).ownStrings == OwnStrings::PerLanguage);
    CHECK_EQ(ScriptDialect::kanon().commands, 135);
    CHECK_EQ(ScriptDialect::cartagra().commands, 137);
}

// What the other games' commands have of the two above, and what only they have.
void games() {
    const ScriptDialect kanon = ScriptDialect::kanon(), cartagra = ScriptDialect::cartagra(), air = ScriptDialect::air(),
                        lunaria = ScriptDialect::lunaria(), loopers = ScriptDialect::loopers();
    // MOVE's fourth operand has 16 bits only in CARTAGRA's kind, UVWH's are floats there and in LUNARiA, WIPE's fifth is
    // missing only in Kanon.
    const Operands move = Operands().u8(1).u8(2).u8(0).i16(300).i16(60).f32(10).f32(20).i16(4);
    const Operands uvwh = Operands().u8(1).u8(2).f32(1).f32(2).f32(3).f32(4);
    for (const ScriptDialect& d : {kanon, air, lunaria, loopers}) CHECK_EQ(decoded(Op::MOVE, move, d).consumed, 16u);
    CHECK_EQ(decoded(Op::MOVE, move, cartagra).consumed, 17u);
    CHECK(decoded(Op::UVWH, uvwh, lunaria).number(2) == 1.0f);
    CHECK(decoded(Op::UVWH, uvwh, cartagra).number(5) == 4.0f);
    CHECK(decoded(Op::UVWH, uvwh, air).number(2) != 1.0f);
    CHECK_EQ(decoded(Op::WIPE, {}, kanon).list.size() + 1, decoded(Op::WIPE, {}, air).list.size());

    // HarmoniaFHD.exe's own two commands.
    const ScriptDialect harmonia = ScriptDialect::harmonia();
    CHECK_EQ(decoded(static_cast<Op>(harmonia.command(Op::EF_001010)), Operands().i16(7), harmonia).integer(0), 7);
    const DecodedOperands shake =
        decoded(static_cast<Op>(harmonia.command(Op::FULLQUAKE_ZOOM)), Operands().i16(120).i16(30).u8(0).u8(4).i16(960).i16(540).f32(0.5f), harmonia);
    CHECK_EQ(shake.consumed, 14u);
    CHECK_EQ(shake.integer(3), 4);
    CHECK(shake.number(6) == 0.5f);

    // CUSTOMMOVE's data: 8 bytes in LUNARiA's kind, taken as soon as four are left (LUNARiA.exe 0x1401aa930).
    const Operands custom = Operands().u8(1).u8(2).i16(5).i32(7).i32(9).u8(1);
    CHECK_EQ(decoded(Op::CUSTOMMOVE, custom, lunaria).consumed, 13u);
    CHECK_EQ(decoded(Op::CUSTOMMOVE, custom, air).consumed, 10u);

    // Strings by script in all but Kanon.exe and LOOPERS.exe.
    CHECK(air.stringsByScript && lunaria.stringsByScript && !loopers.stringsByScript && !kanon.stringsByScript);
    CHECK_EQ(decoded(Op::VARSTR, Operands().i16(1).i16(0).i16(201).i16(202).i16(203), loopers).consumed, 10u);
    CHECK_EQ(decoded(Op::VARSTR, Operands().i16(1).i16(0).i16(201).i16(202).i16(203), lunaria).consumed, 6u);

    // LOOPERS.exe's numbers: LOG_PAUSE for LOG_BREAK, no COUNTER_WAIT and no BGM_ASYNC_FADE_STOP in the table.
    CHECK(loopers.op(44) == Op::LOG_PAUSE);
    CHECK(loopers.op(50) == Op::WAIT_TEXTFEED && loopers.op(51) == Op::FFSTOP);
    CHECK(loopers.op(110) == Op::BGM_POP && loopers.op(111) == Op::SE);
    CHECK(loopers.op(130) == Op::SAVE_THUMBNAIL);
    CHECK(loopers.op(131) == Op::OWN_COMMAND);
    CHECK(loopers.op(134) == Op::COUNTER_SET && loopers.op(135) == Op::OWN_COUNTER_WAIT);
    CHECK_EQ(loopers.command(Op::LOG_BREAK), -1);
    CHECK_EQ(loopers.command(Op::COUNTER_WAIT), -1);
    CHECK_EQ(loopers.command(Op::BGM_ASYNC_FADE_STOP), -1);
    CHECK_EQ(std::string(commandName(loopers.op(135))), "COUNTER_WAIT");
    for (const ScriptDialect& d : {kanon, cartagra, air, lunaria, loopers}) {
        for (int i = 0; i < d.commands + 5; ++i) CHECK_EQ(d.command(d.op(i)), i);
    }
    const auto own = [&](int command, const Operands& operands) { return decoded(static_cast<Op>(command), operands, loopers); };
    CHECK_EQ(own(135, Operands().i16(1500).i16(0)).integer(0), 1500);
    CHECK_EQ(own(135, Operands().i16(1500).i16(0)).consumed, 4u);
    CHECK_EQ(own(134, Operands().i32(0)).consumed, 4u);
    CHECK(!own(133, {}).known);

    // AIR's own command: no operands.
    CHECK(air.op(137) == Op::HAIKEI_SET && lunaria.op(137) != Op::HAIKEI_SET);
    CHECK(decoded(static_cast<Op>(137), {}, air).known);

    // The variables from 24001 on: five are the same everywhere, two are not.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Air, LucaGame::Lunaria}) {
        const GameValueRules r = gameValueRulesFor(game);
        CHECK(r.of(24000) == GameValue::None && r.of(24001) == GameValue::LaunchFlags && r.of(24002) == GameValue::Demo);
        CHECK(r.of(24003) == GameValue::SkipA && r.of(24004) == GameValue::SkipB && r.of(24005) == GameValue::Six);
        CHECK(r.of(24008) == GameValue::None);
        CHECK(r.of(24006) == (game == LucaGame::Kanon ? GameValue::MusicIs100001 : game == LucaGame::Lunaria ? GameValue::PageRestored : GameValue::None));
        CHECK(r.of(24007) == (game == LucaGame::Kanon ? GameValue::RunMode : GameValue::None));
    }
    CHECK(gameValueRulesFor(LucaGame::SummerPocketsRB).of(24006) == GameValue::ClearedRoutes);
    CHECK_EQ(gameValueRulesFor(LucaGame::SummerPocketsRB).routes.size(), size_t{7});
}

// LOOPERS has `_build_count` instead of `_build_time`: a 16-bit number for each script, and no number of languages.
void buildCounts() {
    Script s;
    s.add(Op::JUMPPOINT, Operands().i16(1));
    const Files files{{"one", s.bytes()}, {"two", s.bytes()}, {"_build_count", Operands().i16(7).i16(40000).data},
                      {"_build_time", Operands().i16(1).i32(70000).data}};
    Bench p(files, ScriptDialect::loopers());
    p.machine.boot();
    CHECK_EQ(p.machine.dialect().languages, 3);
    CHECK_EQ(p.machine.scripts().script("one")->buildTime(), 7);
    CHECK_EQ(p.machine.scripts().script("two")->buildTime(), 40000);
    CHECK_EQ(p.machine.scripts().script("_build_count")->buildTime(), 0);
    Bench u(files, ScriptDialect::lunaria());
    u.machine.boot();
    CHECK_EQ(u.machine.dialect().languages, 1);
    CHECK_EQ(u.machine.scripts().script("one")->buildTime(), 70000);
    CHECK_EQ(u.machine.scripts().script("two")->buildTime(), 0);
}

// ---- Variables ----

void variables() {
    Bytes file;
    for (int i = 0; i < 24; ++i) {
        file.push_back(static_cast<uint8_t>(i + 1));
        file.push_back(0);
    }
    const VariableCounts all = VariableCounts::parse(file);
    CHECK_EQ(all.bytes, 1);
    CHECK_EQ(all.bits, 4);
    CHECK_EQ(all.gameValues, 13);
    CHECK_EQ(all.scriptFlags, 24);
    CHECK_EQ(VariableCounts::parse(ByteSpan(file).first(5)).ints, 0);

    VariableStore v(someCounts());
    const auto kept = [&](int32_t number, int32_t value) {
        v.write(number, value);
        return v.read(number);
    };
    CHECK_EQ(kept(1, 5), 1);
    CHECK_EQ(kept(2, 0), 0);
    CHECK_EQ(kept(1999, 1), 1);  // no test against the count
    CHECK_EQ(kept(6001, 300), 127);
    CHECK_EQ(kept(6002, -300), -128);
    CHECK_EQ(kept(6011, 5), 0);  // behind the last one
    CHECK_EQ(kept(8001, 40000), 32767);
    CHECK_EQ(kept(8020, -9), -9);
    CHECK_EQ(kept(8021, 5), 0);
    CHECK_EQ(kept(10030, -2000000000), -2000000000);
    CHECK_EQ(kept(12009, 7), 1);
    CHECK_EQ(kept(12010, 7), 0);
    CHECK_EQ(kept(14001, -1), 0);
    CHECK_EQ(kept(14001, 999), 255);
    CHECK_EQ(kept(16001, 70000), 65535);
    CHECK_EQ(kept(18002, 123456789), 123456789);
    CHECK_EQ(kept(22010, 4), 4);
    CHECK_EQ(kept(26045, 9), 1);
    CHECK_EQ(kept(28001, -1), 255);
    CHECK_EQ(kept(30001, -1), 65535);
    CHECK_EQ(kept(0, 1), 0);  // number 0 is nothing
    CHECK_EQ(kept(-5, 1), 0);
    CHECK_EQ(kept(24001, 1), 0);
    CHECK_EQ(v.read(40001), -1);
    CHECK(VariableStore::isGameValue(24001) && !VariableStore::isGameValue(26000));

    // Without a count of their own the kinds of two and four bits keep one.
    CHECK_EQ(kept(2001, 3), 1);
    VariableCounts small = someCounts();
    small.pairs = 8;
    small.nibbles = 5;
    VariableStore s(small);
    s.write(2003, 9);
    s.write(4002, 15);
    CHECK_EQ(s.read(2003), 3);
    CHECK_EQ(s.read(2002), 0);
    CHECK_EQ(s.read(4002), 7);

    // Parameters belong to a level of the call stack; writing one sets all deeper ones too.
    v.write(20001, 5);
    v.callDepth = 2;
    v.write(20001, 6);
    CHECK_EQ(v.read(20001), 6);
    v.callDepth = 1;
    CHECK_EQ(v.read(20001), 5);
    v.callDepth = 7;
    CHECK_EQ(v.read(20001), 6);
    CHECK_EQ(kept(30033, 3), 3);  // the call depth itself
    CHECK_EQ(v.callDepth, 3);

    // A state holds everything but the system data and the temporary ones.
    Bytes state;
    v.writeState(state);
    CHECK_EQ(state.size(), 10u * 2 + 120 + 40 + 10 + 0 + 0 + 5 + 96 + 6 + 1 + 66);
    VariableStore back(someCounts());
    back.write(22001, 1);
    back.write(12002, 1);
    CHECK_EQ(back.readState(state), state.size());
    CHECK_EQ(back.read(1), 1);
    CHECK_EQ(back.read(6002), -128);
    CHECK_EQ(back.read(8020), -9);
    CHECK_EQ(back.read(10030), -2000000000);
    CHECK_EQ(back.read(26045), 1);
    CHECK_EQ(back.read(30001), 65535);
    CHECK_EQ(back.read(22001), 0);
    CHECK_EQ(back.read(12002), 1);
    CHECK_EQ(back.callDepth, 0);  // comes from elsewhere
    back.callDepth = 7;
    CHECK_EQ(back.read(20001), 6);
    // From a game with fewer variables: what is missing is 0.
    VariableStore more(small);
    more.readState(Bytes{4, 0, 1, 0, 0, 0, 2, 0, 3, 0});
    CHECK_EQ(more.read(10001), 1);
    CHECK_EQ(more.read(10002), 0);
    CHECK_EQ(more.read(8001), 3);
    CHECK_EQ(more.read(6001), 0);
}

void random() {
    // Numbers for two seeds, from a separate model of the exe's instructions.
    RandomGenerator r(1);
    for (const int32_t want : {1918555006, 112432890, 300889431}) CHECK_EQ(r.next(), want);
    RandomGenerator zero(0);
    CHECK_EQ(zero.next(), 0);  // the seeding by multiplication never leaves 0
    RandomGenerator late(4357);
    int32_t last = 0;
    for (int i = 0; i < 1000; ++i) last = late.next();
    CHECK_EQ(last, 1309179303);
    bool inside = true, low = false, high = false;
    for (int i = 0; i < 1000; ++i) {
        const int32_t n = late.between(3, -3);
        inside &= n >= -3 && n <= 3;
        low |= n == -3;
        high |= n == 3;
    }
    CHECK(inside && low && high);
    RandomGenerator a(9), b(9);
    CHECK_EQ(a.between(5, 5), 5);  // draws nothing
    CHECK_EQ(a.next(), b.next());
}

// ---- Expressions ----

void expressions() {
    Bench bench({});
    ScriptVm& vm = bench.vm;
    vm.write(1, 1);
    vm.write(6001, 7);
    vm.write(6002, -4);
    vm.write(6003, 2);
    vm.write(10001, 100);
    constexpr int32_t kNone = static_cast<int32_t>(0xCCCCCCCCu);
    const std::pair<std::u16string_view, int32_t> table[] = {
        {u"5", 5},
        {u" -5 ", -5},
        {u"0x1F", 31},
        {u"0b101", 5},
        {u"1+2*3", 7},
        {u"2*3+1", 7},
        {u"(1+2)*3", 9},
        {u"((1+2) )*3", 9},   // a space behind a closing bracket
        {u"10-4-3", 3},
        {u"7/2", 3},
        {u"-7/2", -3},
        {u"7%4", 3},
        {u"1<<4", 16},
        {u"1>>4", 16},          // the same as <<
        {u"6&3|8", 10},
        {u"5^1", 4},
        {u"3>2", 1},
        {u"3>=4", 0},
        {u"3<4&&2!=2", 0},
        {u"3<4||2!=2", 1},
        {u"1+2==3", 1},
        {u"#6001", 7},
        {u"#6001+#6002", 3},
        {u"-#6002", 4},
        {u"!#1", 0},
        {u"!0+1", 2},
        {u"!(#6001==7)", 0},
        {u"-(2+3)", -5},
        {u"#6001[#6003]", 2},   // variable 6001 + 2
        {u"#6001[1]*2", -8},
        {u"#10001[(1+1)-2]", 100},
        {u"1+-2*3", -5},
        // The operands change places behind a tighter operator ...
        {u"10-2*3+1", -3},
        // ... and the stack's first place is used a second time.
        {u"1+2*3+4==11", 0},
        {u"1+(2*3)+4==11", 1},
        {u"@sum(1,2+3,#6001)", 13},
        {u"@sum(1,(2+3)*2)+1", 12},
        {u"@sum+1", 1},
        {u"task::clock*2", 24},
        {u"4/0", kNone},
        {u"", kNone},
        {u"(1+2", kNone},
        {u"(1 2)", kNone},
        {u"@other(1)", kNone},
        {u"abc", kNone},
        {u"5 abc", 5},
        {u"5)+1", 5},
        {u"2147483647+1", static_cast<int32_t>(0x80000000u)},
    };
    for (const auto& [text, value] : table) {
        const int32_t got = vm.evaluate(text);
        if (got != value) std::printf("  %s: %d, not %d\n", utf16ToUtf8(text).c_str(), got, value);
        CHECK(got == value);
    }

    // Without a script (the widths of choices): the values and places are Kanon.exe's 0x1400c0340.
    const std::tuple<std::u16string_view, int32_t, size_t> plain[] = {
        {u"120]abc", 120, 3}, {u"10-2*3+4]abc", 0, 8}, {u"1 + -2 * 3]abc", -5, 10}, {u"!0+4]abc", 5, 4}, {u"0x20>>1]abc", 64, 7},
        {u"7/0]abc", 0, 3},   {u"(5]abc", 0, 2},       {u"", 0, 0},                 {u"]abc", 0, 0},     {u"$94*2]abc", 0, 0},
    };
    for (const auto& [text, value, end] : plain) {
        size_t used = 99;
        CHECK_EQ(plainExpression(text, used), value);
        CHECK_EQ(used, end);
    }

    bench.machine.strings.names[0] = {u"Abc", u"English", u""};
    CHECK_EQ(vm.evaluate(u"$2==\"aBC\""), 1);
    CHECK_EQ(vm.evaluate(u"$2!=\"abc\""), 0);
    CHECK_EQ(vm.evaluate(u"$2==\"ab\""), 0);
    CHECK_EQ(vm.evaluate(u"$2!=$3"), 1);
    CHECK_EQ(vm.evaluate(u"$2.size"), 3);
    // All four exes give these: the operand is not taken for finished, so an operator ends the expression and a number
    // behind a sign replaces the result; within brackets all is as it should be.
    CHECK_EQ(vm.evaluate(u"$2==\"abc\"&&0"), 1);
    CHECK_EQ(vm.evaluate(u"$2==\"abc\"*0"), 1);
    CHECK_EQ(vm.evaluate(u"$2==\"abc\"+4"), 4);
    CHECK_EQ(vm.evaluate(u"($2==\"abc\")"), 1);
    CHECK_EQ(vm.evaluate(u"($2==\"abc\")&&0"), 0);
    CHECK_EQ(vm.evaluate(u"0||$2==\"abc\"&&0"), 0);
    CHECK_EQ(vm.evaluate(u"($2==\")"), 0);        // no second quote: the first one is the text
    CHECK_EQ(vm.evaluate(u"($2==\"abc)"), kNone);
    CHECK_EQ(vm.evaluate(u"$2.size+1"), 3);  // what follows is not looked at

    // A digit ends a function's name, but for the engine that has such names.
    CHECK_EQ(vm.evaluate(u"@sum2(1,2)"), 0);
    ScriptDialect digits = ScriptDialect::newer();
    digits.digitsInNames = true;
    Bench other({}, digits);
    CHECK_EQ(other.vm.evaluate(u"@sum2(1,2)"), 200);
    CHECK_EQ(other.vm.evaluate(u"@sum(1,2)"), 3);

    bench.host.gameValues[24003] = 44;
    CHECK_EQ(vm.evaluate(u"#24003"), 44);

    // Texts with forms in them.
    CHECK(vm.expand(u"plain") == u"plain");
    CHECK(vm.expand(u"a$(2)b$(2,1)c") == u"aAbcbEnglishc");
    CHECK(vm.expand(u"$v(1+2)|$V(-12)|$V2(305)|$V7(1)|") == u"3|\uFF0D\uFF11\uFF12|\u4E09\u3007\u4E94||");
    CHECK(vm.expand(u"\uFF0A\uFF22!") == u"Abc!");
    CHECK(vm.expand(u"\uFF0A!") == u"\uFF0A!");
    CHECK(vm.expand(u"$$(2)$") == u"$$(2)$");
    CHECK(vm.expand(u"$v+") == u"0+");
}

// ---- Commands ----

void numbers() {
    const auto one = [](Op op, const Operands& operands, int32_t number, int32_t before = 0, ScriptDialect dialect = ScriptDialect::older()) {
        const auto bench = after(op, operands, [&](Bench& b) {
            b.vm.write(number, before);
            b.vm.write(6001, 3);
        }, dialect);
        return bench->vm.read(number);
    };
    CHECK_EQ(one(Op::EQU, Operands().i16(10001).text("#6001*2"), 10001), 6);
    CHECK_EQ(one(Op::EQU, Operands().i16(10001).i16(0).i16(4), 10005, 9), 0);  // no value: 0; with an offset
    CHECK_EQ(one(Op::EQU, Operands().i16(-10001).text("#6001").text("8"), 10004), 8);  // variable 10001 + 3
    CHECK_EQ(one(Op::EQU, Operands().i16(10001).i16(0x7FFD).i32(70000), 10001, 0, ScriptDialect::newer()), 70000);
    CHECK_EQ(one(Op::EQUN, Operands().i16(10001).i16(-9).i16(1), 10002), -9);
    CHECK_EQ(one(Op::ADD, Operands().i16(10001).text("5"), 10001, 7), 12);
    CHECK_EQ(one(Op::SUB, Operands().i16(10001).text("5"), 10001, 7), 2);
    CHECK_EQ(one(Op::MUL, Operands().i16(10001).text("5"), 10001, 7), 35);
    CHECK_EQ(one(Op::DIV, Operands().i16(10001).text("2"), 10001, -7), -3);
    CHECK_EQ(one(Op::DIV, Operands().i16(10001).text("0"), 10001, 7), 0);
    CHECK_EQ(one(Op::MOD, Operands().i16(10001).text("4"), 10001, 7), 3);
    CHECK_EQ(one(Op::AND, Operands().i16(10001).text("6"), 10001, 3), 2);
    CHECK_EQ(one(Op::OR, Operands().i16(10001).text("6"), 10001, 3), 7);
    for (int i = 0; i < 20; ++i) {
        const int32_t n = one(Op::RANDOM, Operands().i16(10001).text("9").text("5").i16(2), 10003);
        CHECK(n >= 5 && n <= 9);
    }
    auto b = after(Op::SET, Operands().i16(6002).u8(1).u8(2).u8(200));
    CHECK_EQ(b->vm.read(6002), 1);
    CHECK_EQ(b->vm.read(6003), 2);
    CHECK_EQ(b->vm.read(6004), 127);
    b = after(Op::FLAGCLR, Operands().i16(3).i16(5).i16(1));
    CHECK_EQ(b->vm.read(2), 0);
    CHECK_EQ(b->vm.read(3) + b->vm.read(4) + b->vm.read(5), 3);
    CHECK_EQ(b->vm.read(6), 0);
}

void flow() {
    // GOTO, GOSUB and RETURN, IFY and IFN, ONGOTO.
    Script s;
    s.add(Op::EQU, Operands().i16(10001).text("1"));
    s.add(Op::GOSUB, Operands().i16(7).to("sub"));
    s.add(Op::ADD, Operands().i16(10001).text("10"));
    s.add(Op::IFY, Operands().text("#10001==111").to("on"));
    s.add(Op::EQU, Operands().i16(10002).text("99"));  // jumped over
    s.mark("on");
    s.add(Op::ONGOTO, Operands().text("1").text("").to("wrong").text("").to("chosen"));
    s.mark("wrong");
    s.add(Op::EQU, Operands().i16(10003).text("99"));  // jumped over
    s.mark("chosen");
    s.add(Op::IFN, Operands().text("1").to("wrong"));  // stays
    s.add(Op::ONGOTO, Operands().text("5").text("").to("wrong"));  // more than there are: stays
    s.add(Op::EQU, Operands().i16(10004).text("5"));
    s.add(Op::GOTO, Operands().to("end"));
    s.mark("sub");
    s.add(Op::ADD, Operands().i16(10001).text("100"));
    s.add(Op::RETURN);
    s.mark("end");
    s.add(Op::END);

    Bench b({{"x", s.bytes()}});
    CHECK(b.vm.load("X"));
    b.run();
    CHECK_EQ(b.vm.read(10001), 111);
    CHECK_EQ(b.vm.read(10002), 0);
    CHECK_EQ(b.vm.read(10003), 0);
    CHECK_EQ(b.vm.read(10004), 5);
    CHECK(!b.vm.running && !b.vm.started);
    CHECK_EQ(b.vm.variables.callDepth, 0);
    CHECK(!b.vm.load("nothing"));

    // Eight calls fit into each other; the ninth stops the script.
    Script deep;
    deep.mark("again");
    deep.add(Op::ADD, Operands().i16(10001).text("1"));
    deep.add(Op::GOSUB, Operands().i16(1).to("again"));
    Bench d({{"deep", deep.bytes()}});
    d.vm.load("deep");
    d.run();
    CHECK_EQ(d.vm.read(10001), 9);
    CHECK_EQ(d.vm.variables.callDepth, 8);
    CHECK(d.host.notes == std::vector<std::string>{"log: SCRSTACK OVER"});
    CHECK(!d.vm.running);
}

// JUMP runs the STARTUP part of the script it goes to, FARCALL does not.
void scripts() {
    Script first, second;
    first.add(Op::STARTUP_BETGIN);
    first.add(Op::EQU, Operands().i16(10001).text("1"));
    first.add(Op::MESSAGE);
    first.add(Op::STARTUP_END);
    first.add(Op::EQU, Operands().i16(20001).text("44"));
    first.add(Op::FARCALL, Operands().i16(12).text("second").to("part of the second").text("5").text("#20001+1"));
    first.add(Op::EQU, Operands().i16(10005).text("#20001"));
    first.add(Op::JUMP, Operands().text("SEC$(101)").i32(0));
    second.add(Op::STARTUP_BETGIN);
    second.add(Op::ADD, Operands().i16(10002).text("1"));
    second.add(Op::STARTUP_END);
    second.add(Op::EQU, Operands().i16(10003).text("#10003+10"));
    second.add(Op::END);
    first.mark("part of the second");
    const int32_t part = second.here();
    second.add(Op::EQU, Operands().i16(10004).text("#20001*1000+#20002*10+#10002"));
    second.add(Op::FARRETURN);
    Bytes one = first.bytes();
    {
        // The label is an offset in the other script.
        const ScriptFile f(1, "first", one);
        int32_t at = 0;
        while (f.at(at).command != static_cast<int>(Op::FARCALL)) at = f.at(at).next;
        const size_t label = static_cast<size_t>(at) + 4 + 2 + 2 + 7;
        for (size_t i = 0; i < 4; ++i) one[label + i] = static_cast<uint8_t>(part >> (8 * i));
    }
    const Files files{{"first", one}, {"second", second.bytes()}};
    Bench b(files);
    b.machine.strings.allocate(101, {8, 8, 8});
    b.vm.strings.set(101, 0, u"ond");
    CHECK(b.vm.load("first"));
    CHECK_EQ(b.vm.read(10001), 1);  // the STARTUP part has run
    // Only the start of the part and the message are no business of the machine's.
    CHECK((b.host.commands == std::vector<int>{static_cast<int>(Op::STARTUP_BETGIN), static_cast<int>(Op::MESSAGE)}));
    b.run();
    // Each parameter is stored before the next one is worked out, so "#20001" is already the call's own first one: 6 and
    // not 45. The STARTUP part didn't run.
    CHECK_EQ(b.vm.read(10004), 5060);
    CHECK_EQ(b.vm.read(10005), 44);
    CHECK_EQ(b.vm.read(10002), 1);
    CHECK_EQ(b.vm.read(10003), 10);
    CHECK_EQ(b.vm.jumps, 2);
    CHECK_EQ(b.vm.scriptNumber(), 2);

    // Another context only goes past the STARTUP part.
    ScriptVm other(b.machine);
    CHECK(other.load("second"));
    CHECK_EQ(other.read(10002), 0);
    other.fetch();
    CHECK_EQ(other.command(), static_cast<int>(Op::EQU));

    // A copy goes on where the other one was, but the main context stays the main one.
    ScriptVm copy(b.machine);
    copy = b.vm;
    CHECK(!copy.isMain());
    CHECK_EQ(copy.read(10004), 5060);
    CHECK_EQ(copy.position, b.vm.position);
    b.vm = other;
    CHECK(b.vm.isMain());
    CHECK_EQ(b.vm.read(10004), 0);

    // Back into a script that has changed since: the place behind the call with the same number.
    Script changed;
    changed.add(Op::EQU, Operands().i16(10001).text("1"));
    changed.add(Op::GOSUB, Operands().i16(8).i32(0));
    changed.add(Op::GOSUB, Operands().i16(9).i32(0));
    changed.mark("behind");
    changed.add(Op::RETURN);
    Bench c({{"changed", changed.bytes()}});
    c.vm.load("changed");
    c.vm.fetch();
    c.vm.calls[0] = {1, 9, 0, 1234, 100};
    c.vm.variables.callDepth = 1;
    c.vm.fetch();  // any command
    ScriptVm& vm = c.vm;
    vm.position = vm.next = changed.place("behind");
    vm.fetch();
    vm.run();
    CHECK_EQ(vm.position, changed.place("behind"));
    vm.calls[0] = {1, 9, 0, 0, 100};  // the same build: the stored place
    vm.variables.callDepth = 1;
    vm.next = changed.place("behind");
    vm.fetch();
    vm.run();
    CHECK_EQ(vm.position, 0);
    vm.next = changed.place("behind");
    vm.running = vm.started = true;
    vm.fetch();
    vm.run();  // nothing to return to
    CHECK(!vm.running && !vm.started);
}

void strings() {
    const auto older = [](Op op, const Operands& operands, const std::function<void(Bench&)>& before = {}) {
        return after(op, operands, [&](Bench& b) {
            b.machine.strings.allocate(101, {8, 8, 8});
            b.machine.strings.allocate(102, {4, 4, 4});
            if (before) before(b);
        });
    };
    // One table for all scripts and one text for all languages.
    auto b = older(Op::VARSTR, Operands().i16(1).i16(0).i16(202).i16(-1).i16(201), [](Bench& bench) {
        bench.machine.strings.setConstant(0, 201, {u"first"});
        bench.machine.strings.setConstant(0, 202, {u"second"});
    });
    CHECK(b->vm.strings.get(1, 0) == u"second");
    CHECK(b->vm.strings.get(1, 1) == u"second");
    CHECK(b->vm.strings.get(1, 2) == u"first");
    CHECK(b->vm.strings.get(4, 0).empty());
    // The script's own strings: the last text goes into the first language; what doesn't fit is cut off.
    b = older(Op::VARSTR, Operands().i16(102).i16(1).wideNul(u"a").wideNul(u"b").wideNul(u"abcdefgh"));
    CHECK(b->vm.strings.get(102, 0) == u"abcd");
    CHECK(b->vm.strings.get(102, 1).empty());
    b = older(Op::VARSTR_ADD, Operands().i16(101).i16(1).wideNul(u"12").wideNul(u"34").wideNul(u"5"), [](Bench& bench) {
        bench.vm.strings.set(101, 0, u"ab");
    });
    CHECK(b->vm.strings.get(101, 0) == u"ab12345");
    b = after(Op::VARSTR, Operands().i16(77).i16(0).i16(201));
    CHECK_EQ(b->host.notes.size(), 1u);  // no such variable

    // A table for each script, with a text per language.
    Script set, use;
    set.add(Op::VARSTR_SET, Operands().text("use").i16(201).wide(u"one").wide(u"two").wide(u"three"));
    set.add(Op::VARSTR_SET, Operands().text("other").i16(201).wide(u"x").wide(u"y").wide(u"z"));
    use.add(Op::VARSTR, Operands().i16(1).i16(0).i16(201));
    use.add(Op::VARSTR, Operands().i16(2 + 2).i16(2).i16(1));
    use.add(Op::VARSTR, Operands().i16(101).i16(1).wideNul(u"a").wideNul(u"b").wideNul(u"c"));
    use.add(Op::VARSTR, Operands().i16(102).i16(2).i16(1));
    use.add(Op::VARSTR_ADD, Operands().i16(102).i16(1).wideNul(u"!").wideNul(u"?").wideNul(u"."));
    const Files files{{"_VARSTR", set.bytes()}, {"use", use.bytes()}, {"other", {}}};
    for (const OwnStrings own : {OwnStrings::LastToAll, OwnStrings::PerLanguage}) {
        ScriptDialect dialect = ScriptDialect::newer();
        dialect.ownStrings = own;
        Bench n(files, dialect);
        n.machine.boot();
        n.machine.strings.allocate(101, {8, 8, 8});
        n.machine.strings.allocate(102, {8, 8, 8});
        ScriptVm vm(n.machine, true);
        vm.load("use");
        while (vm.notAtEnd) {
            vm.fetch();
            vm.run();
        }
        CHECK(vm.strings.get(1, 1) == u"two");
        CHECK(vm.strings.get(4, 2) == u"three");
        const bool each = own == OwnStrings::PerLanguage;
        CHECK(vm.strings.get(101, 0) == (each ? u"a" : u"c"));
        CHECK(vm.strings.get(101, 1) == (each ? u"b" : u"c"));
        // VARSTR_ADD has a text for each language in both (CARTAGRA.exe 0x140200c50, its fourth argument).
        CHECK(vm.strings.get(102, 0) == u"one!");
        CHECK(vm.strings.get(102, 1) == u"two?");
        CHECK(vm.strings.get(102, 2) == u"three.");
        // The number of a constant string is taken for that of a variable, and there is none.
        const std::u16string before = vm.strings.get(102, 0);
        CHECK(vm.strings.get(201, 0).empty() && before == u"one!");
    }

    // A star and a letter in full width stand for a string variable, but not in CARTAGRA.exe 0x140201030.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::Air, LucaGame::Lunaria, LucaGame::SummerPocketsRB,
                                LucaGame::Loopers}) {
        Bench n({}, ScriptDialect::forGame(game));
        n.machine.strings.names[0][0] = u"Ann";
        CHECK(n.vm.expand(u"-\uFF0A\uFF22-") == (game == LucaGame::Cartagra ? u"-\uFF0A\uFF22-" : u"-Ann-"));
        CHECK(n.vm.expand(u"$(2)") == u"Ann");
    }
}

void reading() {
    // A text counts as read when the context goes on from it, or jumps away.
    Script s;
    s.add(Op::MESSAGE, {}, 5, 0);
    s.add(Op::MESSAGE, {}, 6, 1);
    s.add(Op::EQU, Operands().i16(10001).text("1"), 7);
    s.add(Op::MESSAGE, {}, -1, 2);
    s.add(Op::JUMP, Operands().text("texts").i32(0));
    Script flags;
    flags.add(Op::ARFLAGSET, Operands().i16(1).i16(3).i16(1).i16(0).i16(0));
    Bench b({{"texts", s.bytes()}, {"_arflag", flags.bytes()}});
    b.machine.resetReadFlags();
    CHECK_EQ(b.machine.readFlags.count(), 16);  // 3 and 1, each in whole bytes
    b.vm.load("texts");
    const auto read = [&](int n) { return b.machine.readFlags.isRead(1, n); };
    CHECK_EQ(b.vm.fetch(), static_cast<int>(Op::MESSAGE));
    CHECK_EQ(b.vm.line, 5);
    CHECK(!read(0));
    b.vm.fetch();
    CHECK(read(0) && !read(1));
    b.vm.fetch();
    CHECK_EQ(b.vm.textNumber, 1);
    CHECK_EQ(b.vm.line, 7);
    CHECK(read(1) && !read(2));
    b.vm.fetch();
    CHECK_EQ(b.vm.line, 7);  // a command without a line keeps the last one
    b.vm.fetch();
    b.vm.run();
    CHECK(read(2));
    CHECK_EQ(b.vm.textNumber, -1);

    // Another context marks nothing.
    b.machine.resetReadFlags();
    ScriptVm other(b.machine);
    other.load("texts");
    other.fetch();
    other.fetch();
    CHECK(!read(0));

    // While something looks ahead only the commands that show something are given out, unless the game runs through
    // the script to get somewhere.
    b.vm.write(kVarReadingAhead, 1);
    b.vm.next = 0;
    b.vm.fetch();
    b.vm.fetch();
    CHECK_EQ(b.vm.textNumber, 1);
    b.vm.fetch();
    CHECK_EQ(b.vm.command(), static_cast<int>(Op::EQU));  // a number is among them ...
    b.vm.fetch();
    b.vm.fetch();
    CHECK_EQ(b.vm.command(), -1);  // ... the jump is not
    b.host.through = true;
    b.vm.next = b.vm.position;
    CHECK_EQ(b.vm.command(), -1);
}

void tables() {
    Script colours, splines, shakes, triangles;
    colours.add(Op::COLORBG_SET, Operands().u8(0x4C).u8(0xFE).u8(255).u8(1).u8(2).u8(3).i16(0).i16(100));
    splines.add(Op::SPLINE_SET, Operands().i16(4).u8(1).u8(2).u8(3));
    splines.add(Op::SPLINE_SET, Operands().i16(1000).u8(1));
    shakes.add(Op::SHAKELIST_SET, Operands().i16(0).i16(9));
    triangles.add(Op::SCISSOR_TRIANGLELIST_SET, Operands().i16(0).i16(1).i16(1).i16(2).i16(3).i16(4).i16(5).i16(6));
    triangles.add(Op::SCISSOR_TRIANGLELIST_SET, Operands().i16(5).i16(0));
    Bench b({{"_COLORBG", colours.bytes()}, {"_SPLINE", splines.bytes()}, {"_SHAKELIST", shakes.bytes()},
             {"_SCISSOR_TRIANGLELIST", triangles.bytes()}, {"_build_time", Operands().i16(3).i32(5).data}});
    b.machine.boot();
    const ScriptTables& t = b.machine.tables;
    CHECK_EQ(t.colours.size(), 1u);
    CHECK_EQ(t.colours[0].picture, 0xFE4C);
    CHECK_EQ(t.colours[0].colour, 0xFF030201u);
    CHECK_EQ(t.colours[0].width, 1280);  // 0 is the whole screen
    CHECK_EQ(t.colours[0].height, 100);
    CHECK_EQ(t.splines.size(), 1u);
    CHECK((t.splines.at(4) == Bytes{1, 2, 3}));
    CHECK((t.shakes.at(0) == Bytes{9, 0}));
    CHECK_EQ(t.triangles.size(), 1u);
    CHECK((t.triangles[0] == std::vector<float>{1, 2, 3, 4, 5, 6}));
    CHECK_EQ(b.host.notes.size(), 1u);  // the triangle list out of order
    CHECK_EQ(b.machine.scripts().buildTimes().of(1), 5);
}

void rest() {
    auto b = after(Op::PRINTF, Operands().i16(0).wideNul(u"n=%d, %04x%").text("5*5").text("255"));
    CHECK(b->host.notes == std::vector<std::string>{"n=25, 00ff%"});
    b = after(Op::TASKSCRVAR, Operands().nul("Clock").u8(-1).text("$(2)x"), [](Bench& bench) {
        bench.machine.strings.names[0][0] = u"Ann";
    });
    CHECK(b->host.notes == std::vector<std::string>{"Clock -1 Annx"});
    b = after(Op::JUMPPOINT, Operands().i16(3));
    CHECK(b->host.notes == std::vector<std::string>{"jump point 3"});
    b = after(Op::ARFLAGSET, Operands().i16(0).i16(1));
    CHECK(b->host.notes == std::vector<std::string>{"flags reset"});
    // What the machine does not do itself goes on to the host.
    b = after(Op::BGM, Operands().i16(3));
    CHECK(b->host.commands == std::vector<int>{static_cast<int>(Op::BGM)});
}

// Both only in CARTAGRA.exe (0x1402292f0, 0x140246cc0).
void savesByGame() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria, LucaGame::Air, LucaGame::Cartagra}) {
        const bool cartagra = game == LucaGame::Cartagra;
        CHECK(saveLoadRulesFor(game).placesBeforeMouse == cartagra);
        CHECK(saveDataManRulesFor(game).noQuickSaveInEndings == cartagra);
        // The mark of a broken save: the others' two numbers follow from the screen's width, CARTAGRA.exe's archive has its own
        // (0x1402282d7).
        CHECK(saveLoadRulesFor(game).brokenPicture == (cartagra ? 0xf82b : 0));
    }
}

// Where the run after a load ends: at a command that lets the script go on, and in Cartagra at a TASK that waits, too.
void standsAfterLoad() {
    const SaveLoadRules kanon = saveLoadRulesFor(LucaGame::Kanon), cartagra = saveLoadRulesFor(LucaGame::Cartagra);
    const auto waitsAt = [](Op op, int text) {
        Script s;
        if (text >= 0) s.add(Op::PRINTF, Operands().i16(0).wideNul(u"x"), 1, text);
        s.add(op, Operands().i16(3));
        auto bench = std::make_unique<Bench>(Files{{"one", s.bytes()}});
        CHECK(bench->vm.load("one"));
        bench->host.onCommand = [](ScriptVm& vm) { vm.repeat(); };
        bench->run();
        return bench;
    };
    const auto task = waitsAt(Op::TASK, 5), silent = waitsAt(Op::TASK, -1), music = waitsAt(Op::BGM, 5);
    CHECK(!loadedScriptStands(kanon, task->vm));
    CHECK(loadedScriptStands(cartagra, task->vm));
    CHECK(!loadedScriptStands(cartagra, silent->vm));  // no text yet
    CHECK(!loadedScriptStands(cartagra, music->vm));
    task->vm.running = true;  // it was not the command that ended the run
    CHECK(!loadedScriptStands(cartagra, task->vm));
    task->vm.next = task->vm.position + 4;
    CHECK(loadedScriptStands(kanon, task->vm));
}

}  // namespace

void scriptTests() {
    framing();
    readers();
    layouts();
    games();
    buildCounts();
    variables();
    random();
    expressions();
    numbers();
    flow();
    scripts();
    strings();
    reading();
    tables();
    rest();
    savesByGame();
    standsAfterLoad();
}

}  // namespace luca_tests
