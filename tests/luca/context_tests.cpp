// The script's context: what a reset and the two copies take along, the marks behind a message, and the rings of states. On
// made-up scripts.

#include <memory>
#include <string>
#include <string_view>

#include "check.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/script_file.hpp"
#include "nyan/luca/style.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

void word(Bytes& out, int v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}

void text(Bytes& out, std::string_view s) {
    word(out, -static_cast<int>(s.size()));
    if (s.empty()) return;
    out.insert(out.end(), s.begin(), s.end());
    out.push_back(0);
}

void wide(Bytes& out, std::u16string_view s) {
    word(out, static_cast<int>(s.size()));
    if (s.empty()) return;
    for (const char16_t c : s) word(out, c);
    word(out, 0);
}

// One command with a text number.
void command(Bytes& out, Op op, int textNumber, const Bytes& operands) {
    const size_t length = 6 + operands.size();
    word(out, static_cast<int>(length));
    out.push_back(static_cast<uint8_t>(op));
    out.push_back(2);
    word(out, textNumber);
    out.insert(out.end(), operands.begin(), operands.end());
    if (length & 1) out.push_back(0);
}

struct Host : ScriptHost {
    int valuesReset = 0;
    void taskValuesReset(ScriptVm&) override { ++valuesReset; }
};

struct Bench {
    Host host;
    ScriptMachine machine;

    explicit Bench(const Bytes& script)
        : machine(std::make_shared<ScriptLibrary>(std::vector<std::string>{"one"}, 1, [script](size_t) { return script; },
                                                  [](size_t) { return uint64_t{7}; }),
                  ScriptDialect::older(), counts(), host, 1280, 720) {}

    static VariableCounts counts() {
        VariableCounts c;
        c.bytes = c.shorts = c.ints = c.bits = 8;
        c.engineBits = 45, c.engineBytes = 1, c.engineShorts = 33;
        return c;
    }
};

Bytes twoMessages() {
    Bytes first;
    word(first, 0);  // a voice
    text(first, "abc");
    wide(first, u"de");
    text(first, "");
    first.push_back(0b10101);  // undo, continues, in the log; doesn't wait or finish
    Bytes second;
    word(second, 0);
    for (int i = 0; i < 3; ++i) text(second, "");
    Bytes script;
    command(script, Op::MESSAGE, 40, first);
    command(script, Op::MESSAGE, 41, second);
    return script;
}

void texts() {
    Bench b(twoMessages());
    Context c(b.machine, contextRulesFor(LucaGame::Kanon, Style{}), true);
    CHECK(c.load("one"));
    CHECK_EQ(c.nextTextNumber(), 40);
    c.fetch();
    CHECK_EQ(c.nextTextNumber(), 41);
    c.operands().u16();
    const ShownText shown = c.readTexts();
    CHECK(shown.given());
    CHECK(shown.text[0] == u"abc");
    CHECK(shown.text[1] == u"de");
    CHECK(shown.text[2].empty());
    CHECK_EQ(c.script()->data()[static_cast<size_t>(shown.offset)], 'a');

    const MessageMarks marks = c.marksBehind(shown);
    CHECK(marks.undo && !marks.wait && marks.cont && !marks.finish && marks.log);
    const MessageMarks none = c.marksBehind(ShownText{});
    CHECK(none.undo && none.wait && !none.cont && none.finish && !none.log);
}

// What a reset leaves alone and what not.
void reset() {
    Bench b(twoMessages());
    Context c(b.machine, contextRulesFor(LucaGame::Kanon, Style{}), true);
    c.load("one");
    c.lastTextNumber = 12;
    c.choice.item = 3;
    c.shown.what = ShownBlock::kMessage;
    c.shown.texts[2].text[0] = u"x";
    c.shown.index = 2;
    c.shown.pageFrom = 2;
    c.shown.numbers[2] = 77;
    c.waits.skipScope = true;
    c.waits.frames = 5.0;
    c.sounds.music.id = 9;
    c.records.picture(1, 2).picture = 500;
    c.taskValue(1) = 4;
    c.reset();
    CHECK(!c.script());
    CHECK_EQ(c.lastTextNumber, 12);
    CHECK_EQ(c.choice.item, 3);
    CHECK_EQ(c.shown.what, ShownBlock::kNothing);
    CHECK(c.shown.texts[2].text[0].empty());
    CHECK_EQ(c.shown.index, 0);
    CHECK_EQ(c.shown.pageFrom, 2);
    CHECK_EQ(c.shown.numbers[2], 77);
    CHECK(c.waits.skipScope);
    CHECK(c.waits.frames == 0.0);
    CHECK(c.sounds.music.id != 9);
    CHECK_EQ(c.records.picture(1, 2).picture, 0);
    CHECK_EQ(c.taskValue(1), 4);  // Kanon.exe leaves them to the tasks
    CHECK_EQ(b.host.valuesReset, 0);

    // CARTAGRA.exe takes the tasks' values along, of the main context alone, and unsets the typing speed.
    for (const bool main : {false, true}) {
        Context d(b.machine, contextRulesFor(LucaGame::Cartagra, Style{}), main);
        CHECK_EQ(static_cast<int16_t>(d.variables.read(kVarTypingSpeed)), -1);  // 16 bits, read without a sign
        d.variables.write(kVarTypingSpeed, 30);
        d.taskValue(2) = 6;
        d.reset();
        CHECK_EQ(static_cast<int16_t>(d.variables.read(kVarTypingSpeed)), -1);
        CHECK_EQ(d.taskValue(2), main ? 0 : 6);
        CHECK_EQ(b.host.valuesReset, main ? 1 : 0);
    }
}

void copies() {
    Bench b(twoMessages());
    const ContextRules rules = contextRulesFor(LucaGame::Kanon, Style{});
    Context a(b.machine, rules, true);
    a.load("one");
    a.fetch();
    a.shown.index = 4;
    a.records.picture(0, 0).picture = 100;

    Context full(b.machine, rules);
    full = a;
    CHECK(!full.isMain());
    CHECK_EQ(full.shown.index, 4);
    CHECK_EQ(full.records.picture(0, 0).picture, 100);
    CHECK_EQ(full.nextTextNumber(), 41);

    Context light(b.machine, rules);
    light.records.picture(0, 0).picture = 7;
    light.copyLight(a);
    CHECK_EQ(light.shown.index, 4);
    CHECK_EQ(light.records.picture(0, 0).picture, 7);
    light.fetch();  // walks on by itself
    CHECK_EQ(light.position, a.next);
    CHECK_EQ(a.nextTextNumber(), 41);
}

void waits() {
    Bench b(twoMessages());
    Context c(b.machine, contextRulesFor(LucaGame::Kanon, Style{}), true);
    c.load("one");
    c.running = true;
    c.waits.frames = 2.0;
    c.holdFor(10, true);
    CHECK(!c.running);
    CHECK(c.waits.pictureFrames == 12.0);
    CHECK(c.waits.frames == 0.0);
    c.holdFor(10, false);
    CHECK(c.waits.frames == 10.0);
    c.holdFor(-1, false);
    CHECK(!c.notAtEnd);
}

// A SCALE counts from the next DRAW on; the faces, the last group, wait for the commit behind it.
void scales() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Lunaria}) {
        ScreenRecords r(recordFormFor(game));
        const int faces = r.form().groups - 1;
        for (const int group : {1, faces}) {
            r.picture(group, 0).newScaleX = 2.0f;
            r.picture(group, 0).newCentreX = 33.7f;
        }
        r.takeScales();
        CHECK(r.picture(1, 0).scaleX == 2.0f);
        CHECK(r.picture(1, 0).scaleY == 1.0f);
        CHECK_EQ(r.picture(1, 0).scaleCentreX, game == LucaGame::Lunaria ? 33 : 0);
        CHECK(r.picture(1, 0).newScaleX != r.picture(1, 0).newScaleX);
        CHECK(r.picture(faces, 0).scaleX == 1.0f);
        r.commit();
        CHECK(r.picture(faces, 0).scaleX == 2.0f);
    }
}

void ring() {
    StateRing r(3);
    for (uint8_t i = 1; i <= 5; ++i) r.push().bytes = {i};
    CHECK_EQ(r.count, 3);
    CHECK_EQ(r.newest().bytes[0], 5);
    CHECK_EQ(r.before(2).bytes[0], 3);
    r.drop();
    CHECK_EQ(r.newest().bytes[0], 4);
    r.drop();
    r.drop();
    r.drop();
    CHECK_EQ(r.count, 0);
    r.push().bytes = {9};
    CHECK_EQ(r.count, 1);
    CHECK_EQ(r.newest().bytes[0], 9);
}

// A text number of -1 is the script's first text, -2 the one the context stands at.
void textsRead() {
    Bench b(twoMessages());
    Context c(b.machine, contextRulesFor(LucaGame::Kanon, Style{}), true);
    c.load("one");
    const int script = c.scriptNumber();
    b.machine.readFlags.add(script, {4, 0, 0, 0});
    c.textNumber = -1;  // before the first text
    CHECK(b.machine.readFlags.isRead(script, -1));
    CHECK(!mainTextRead(c));
    CHECK(!mainTextRead(c, -1) && !mainTextRead(c, 2) && mainTextRead(c, 4));
    b.machine.readFlags.mark(script, 0);
    CHECK(mainTextRead(c) && mainTextRead(c, -1) && !mainTextRead(c, 1));
    c.textNumber = 1;
    CHECK(!mainTextRead(c));
}

// What the games' exes do with skip mode and at a restore.
void rulesByGame() {
    const ScriptRules kanon = scriptRulesFor(LucaGame::Kanon), air = scriptRulesFor(LucaGame::Air);
    const ScriptRules lunaria = scriptRulesFor(LucaGame::Lunaria), cartagra = scriptRulesFor(LucaGame::Cartagra);
    CHECK(lunaria.skipModeRunsAtOnce && !kanon.skipModeRunsAtOnce && !air.skipModeRunsAtOnce && !cartagra.skipModeRunsAtOnce);
    CHECK(kanon.layersCalmed == 9 && cartagra.layersCalmed == 9 && lunaria.layersCalmed == 10 && air.layersCalmed == 10);
    CHECK(air.restoreStopsShakeLists && !kanon.restoreStopsShakeLists && !lunaria.restoreStopsShakeLists && !cartagra.restoreStopsShakeLists);
    // COLORLEVEL: the amount stops at 255 everywhere, the colours only in CARTAGRA.exe.
    for (const ScriptRules& rules : {kanon, air, lunaria, cartagra}) {
        CHECK(rules.levelColour(0x80, 0x11, 0x22, 0x33) == 0x80332211u);
        CHECK(rules.levelColour(300, 0x11, 0x22, 0x33) == 0xff332211u);
    }
    CHECK(cartagra.levelColour(0x80, 0x180, 0x100, 0xff) == 0x80ffffffu);
    CHECK(kanon.levelColour(0x80, 0x180, 0x100, 0x20) == 0x80210180u);
}

// Where the log begins a block whose texts went on from one to the next without a wait.
void runs() {
    // Texts 0 and 1 go on, 2 waits, 3 goes on; `last`: the third's text in the last language.
    const auto script = [](std::string_view last) {
        Bytes out;
        for (int i = 0; i < 4; ++i) {
            Bytes b;
            word(b, 0);
            text(b, "abc");
            wide(b, u"de");
            text(b, i == 1 ? last : std::string_view("f"));
            b.push_back(i == 2 ? 0b10011 : 0b10101);
            command(out, Op::MESSAGE, i, b);
        }
        return out;
    };
    const auto first = [&](std::string_view last, int index) {
        Bench b(script(last));
        Context c(b.machine, contextRulesFor(LucaGame::Kanon, Style{}), true);
        c.load("one");
        for (size_t i = 0; i < 4; ++i) {
            c.fetch();
            c.operands().u16();
            c.shown.texts[i] = c.readTexts();
        }
        c.shown.index = c.shown.windowFrom = index;
        return c.firstOfRun();
    };
    CHECK_EQ(first("f", 2), 0);
    CHECK_EQ(first("f", 3), 3);  // the one before waits
    CHECK_EQ(first("", 2), 2);   // an empty text in the last language ends the search
    CHECK_EQ(first("", 1), 0);
}

void marks() {
    RunMarks all;
    all.runMode = RunMarks::kFinish;
    all.skipping = all.skipAsked = all.skipsAll = all.alwaysSkips = all.fastestSkip = all.skipKeyHeld = true;
    all.rewindMode = all.fastestRewind = all.finishText = all.emptyTexts = all.goOnAnswer = all.swipe = 1;
    all.autoMode = all.swipeStep = all.scopeSkipped = all.windowBusy = 1;
    RunMarks m = all;
    m.stop();
    CHECK(m.runMode == RunMarks::kNone && !m.skipping && !m.skipAsked && !m.skipsAll && !m.alwaysSkips && !m.fastestSkip && !m.skipKeyHeld);
    CHECK_EQ(m.rewindMode | m.fastestRewind | m.finishText | m.emptyTexts | m.goOnAnswer | m.swipe, 0);
    CHECK_EQ(m.autoMode & m.swipeStep & m.scopeSkipped & m.windowBusy, 1);
    for (const bool keeps : {false, true}) {
        m = all;
        m.choicesBegin(keeps);
        CHECK(m.runMode == RunMarks::kNone && !m.skipping && m.fastestSkip == keeps && m.rewindMode == 0 && m.fastestRewind == 0);
        CHECK(m.skipAsked && m.skipKeyHeld && m.finishText == 1 && m.swipe == 1);
    }
}

}  // namespace

void contextTests() {
    runs();
    marks();
    textsRead();
    rulesByGame();
    texts();
    reset();
    copies();
    waits();
    scales();
    ring();
}

}  // namespace luca_tests
