#include "nyan/luca/script_vm.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/script_expression.hpp"

namespace nyan::luca {

namespace {

constexpr int32_t kNone = std::bit_cast<int32_t>(0xCCCCCCCCu);  // "no value" in the exes

int32_t wrap(uint32_t value) { return static_cast<int32_t>(value); }
uint32_t bits(int32_t value) { return static_cast<uint32_t>(value); }
int32_t plus(int32_t a, int32_t b) { return wrap(bits(a) + bits(b)); }
int32_t minus(int32_t a, int32_t b) { return wrap(bits(a) - bits(b)); }
int32_t times(int32_t a, int32_t b) { return wrap(bits(a) * bits(b)); }

// The commands a fetch gives while variable 26021 is set (Kanon.exe 0x1401819d6): waiting for texts and the pictures.
bool showsSomething(int command) {
    return command == -1 || command == 0 || command == 28 || command == 36 || command == 43 || command == 45 ||
           (command >= 53 && command <= 107) || command == 130;
}

// The same in LITBUS_WIN32.exe (0x488fe0), whose commands have other numbers.
bool showsSomethingEarly(int command) {
    return command == -1 || command == 0 || command == 1 || command == 31 || command == 35 || command == 37 ||
           (command >= 42 && command <= 78);
}

char16_t lower(char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 0x20) : c; }

bool sameText(std::u16string_view a, std::u16string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char16_t x, char16_t y) { return lower(x) == lower(y); });
}

// A text that is read from the front.
class Cursor {
public:
    explicit Cursor(std::u16string_view text) : text_(text) {}

    bool atEnd() const { return at_ >= text_.size(); }
    char16_t peek() const { return atEnd() ? u'\0' : text_[at_]; }
    char16_t take() { return atEnd() ? u'\0' : text_[at_++]; }
    size_t position() const { return at_; }
    void seek(size_t position) { at_ = std::min(position, text_.size()); }
    std::u16string_view from(size_t start) const { return text_.substr(start, at_ - start); }
    // Goes past `what` if it is next, without regard to ASCII case.
    bool skip(std::u16string_view what) {
        if (!sameText(text_.substr(at_, what.size()), what)) return false;
        at_ += what.size();
        return true;
    }
    // One sign and digits; without a digit nothing is read and `missing` is the result.
    // Kanon.exe 0x1400c2610 (10), 0x1400c2f90 (16), 0x1400c3280 (2); for UTF-16 0x1400c3190 (16), 0x1400c3420 (2).
    int32_t number(uint32_t base, int32_t missing = 0) {
        const size_t start = at_;
        const bool minus = peek() == u'-';
        if (minus || peek() == u'+') ++at_;
        uint32_t value = 0;
        bool any = false;
        for (; !atEnd(); ++at_, any = true) {
            const char16_t c = lower(peek());
            const uint32_t digit = c >= u'0' && c <= u'9' ? c - u'0' : c >= u'a' && c <= u'f' ? c - u'a' + 10u : 99u;
            if (digit >= base) break;
            value = value * base + digit;
        }
        if (!any) {
            at_ = start;
            return missing;
        }
        return wrap(minus ? 0u - value : value);
    }
    // From an opening bracket to behind the closing one that belongs to it; false, without moving, if there is none.
    // Kanon.exe 0x1401ad120.
    bool skipBracket(char16_t open, char16_t close) {
        if (peek() != open) return false;
        const size_t start = at_;
        for (int depth = 0; !atEnd();) {
            const char16_t c = take();
            if (c == open) ++depth;
            else if (c == close && --depth <= 0) return true;
        }
        at_ = start;
        return false;
    }

private:
    std::u16string_view text_;
    size_t at_ = 0;
};

// Where a name in an expression ends (Kanon.exe 0x1401a48d0; the character comes in lower case).
bool endsName(char16_t c, bool digits) {
    if (digits && c >= u'0' && c <= u'9') return false;
    c = lower(c);
    return (c >= u'{' && c <= u'~') || (c < u'_' && c != u'.' && !(c >= u'@' && c <= u'Z'));
}

enum Operator : uint8_t {
    kNoOperator, kTimes, kOver, kModulo, kPlus, kMinus, kShift, kShiftToo, kEqual, kNotEqual, kGreater, kGreaterEqual,
    kLess, kLessEqual, kAnd, kOr, kXor, kBoth, kEither,
};
constexpr std::array<std::u16string_view, 19> kOperatorTexts = {  // Kanon.exe 0x1400190f0
    u"", u"*", u"/", u"%", u"+", u"-", u"<<", u">>", u"==", u"!=", u">", u">=", u"<", u"<=", u"&", u"|", u"^", u"&&", u"||",
};
constexpr std::array<int, 19> kPriority = {0, 1, 1, 1, 2, 2, 3, 3, 4, 4, 4, 4, 4, 4, 5, 5, 5, 6, 6};  // 0x1404687d0

// The value of an expression. Kanon.exe 0x1401a27c0 (UTF-8) and 0x1401a48f0 (UTF-16), CARTAGRA.exe 0x1402031f0: the
// same source three times, with its peculiarities, for the scripts were written against them:
//   - `>>` shifts to the left like `<<`;
//   - after "a - b * c" the left side comes back as the RIGHT operand: a - b * c + d gives (b * c - a) + d;
//   - a sign or `!` in front of an operand stays until the next calculation, so 1 + -2 * 3 multiplies by -3;
//   - when an operator binds weaker than the last one and nothing is left on the stack, the stack's first place is used
//     again with what it held before.
class Evaluator {
public:
    Evaluator(ScriptVm& vm, Cursor& in) : vm_(&vm), in_(in) {}
    // Without a script: variables, names and functions are no operands then (the exe's object that reads them is empty).
    explicit Evaluator(Cursor& in) : in_(in) { now_.left.value = 0; }

    int32_t run(int32_t none = kNone) {
        if (in_.atEnd()) return none;
        walk();
        // What is still open is closed from the inside out.
        while (used_ > 0 && !finished_) {
            if (now_.phase == 3) calculate();
            pop(true);
        }
        if (now_.phase == 3) calculate();
        else now_.left = now_.left.settled();
        return wrong_ || open_ > 0 ? none : now_.left.value;
    }

private:
    static constexpr int kTighter = 1;  // for an operator that binds tighter than the one before
    static constexpr int kBracket = 2;

    struct Side {
        int32_t value = 0;
        bool negated = false;  // `!`
        bool minus = false;
        Side settled() const {
            int32_t v = minus ? wrap(0u - bits(value)) : value;
            if (negated) v = v == 0;
            return {v, false, false};
        }
    };
    struct State {
        Side left, right;
        int phase = 0;  // 0 wants the left operand, 1 an operator, 2 the right operand, 3 has all
        int kind = 0;   // why it was begun: kTighter, kBracket
        uint8_t op = kNoOperator;
    };

    // Kanon.exe 0x1400c1450.
    void calculate() {
        const int32_t a = now_.left.settled().value, b = now_.right.settled().value;
        int32_t v = a;
        switch (now_.op) {
            case kTimes: v = times(a, b); break;
            case kOver: case kModulo:
                if (b == 0) wrong_ = true;
                else if (b == -1) v = now_.op == kOver ? wrap(0u - bits(a)) : 0;  // the exe stops at the smallest number
                else v = now_.op == kOver ? a / b : a % b;
                break;
            case kPlus: v = plus(a, b); break;
            case kMinus: v = minus(a, b); break;
            case kShift: case kShiftToo: v = wrap(bits(a) << (bits(b) & 31u)); break;
            case kEqual: v = a == b; break;
            case kNotEqual: v = a != b; break;
            case kGreater: v = a > b; break;
            case kGreaterEqual: v = a >= b; break;
            case kLess: v = a < b; break;
            case kLessEqual: v = a <= b; break;
            case kAnd: v = a & b; break;
            case kOr: v = a | b; break;
            case kXor: v = a ^ b; break;
            case kBoth: v = a != 0 && b != 0; break;
            case kEither: v = a != 0 || b != 0; break;
            default: break;
        }
        now_.left = {v, false, false};
        now_.right = {};
        now_.phase = 1;
    }

    void push() {
        if (used_ < stack_.size()) stack_[used_++] = now_;
    }
    State& top() { return stack_[used_ > 0 ? used_ - 1 : 0]; }

    // Hands the value to the state below. `closing`: at the end of the text, where a state that waits for its right
    // operand takes it for its left one.
    void pop(bool closing = false) {
        const int32_t v = now_.left.settled().value;
        now_ = top();
        if (used_ > 0) --used_;
        if (now_.phase == 3) {
            now_.right.value = v;
        } else if (now_.phase == 2 && !closing) {
            now_.right.value = v;
            now_.phase = 3;
        } else {
            now_.left.value = v;
            if (!closing) ++now_.phase;
        }
    }

    // An operator of two characters goes before one of one (Kanon.exe 0x1400c1750; the text goes on behind it by the
    // operator's own length, 0x1400c1620).
    uint8_t takeOperator() {
        for (const size_t length : {size_t{2}, size_t{1}}) {
            for (uint8_t i = 1; i < kOperatorTexts.size(); ++i) {
                if (kOperatorTexts[i].size() == length && in_.skip(kOperatorTexts[i])) return i;
            }
        }
        return kNoOperator;
    }

    void walk() {
        while (!in_.atEnd()) {
            while (!in_.atEnd() && in_.peek() < 0x21) in_.take();
            const char16_t c = in_.peek();
            if (c == u')') {
                if (now_.phase == 3) calculate();
                if (used_ == 0) {  // it closes something of the caller's
                    finished_ = true;
                    return;
                }
                if (--open_ < 0) return;
                int kind;
                do {
                    kind = now_.kind;
                    if (now_.phase == 3) calculate();
                    pop();
                } while (kind != kBracket && used_ > 0);
                in_.take();
            }
            if (now_.phase == 0 || now_.phase == 2) {
                if (!operand(c, now_.phase == 0 ? now_.left : now_.right)) {
                    if (open_ != 0) wrong_ = true;
                    return;
                }
                continue;
            }
            const bool full = now_.phase == 3;
            const uint8_t op = takeOperator();
            if (op == kNoOperator) {
                if (open_ == 0) return;
                // Behind a closing bracket anything may follow, else only the next one.
                if ((full ? in_.peek() : c) == u')') continue;
                wrong_ = true;
                return;
            }
            if (!full) {
                now_.op = op;
                now_.phase = 2;
            } else {
                stack(op);
            }
        }
    }

    // One more operator behind two operands.
    void stack(uint8_t op) {
        if (kPriority[op] < kPriority[now_.op]) {
            push();
            now_.left = now_.right;
            now_.kind = kTighter;
        } else if (now_.kind != kTighter || kPriority[op] <= kPriority[now_.op]) {
            calculate();
        } else {
            calculate();
            now_.right = top().left;
            now_.op = top().op;
            calculate();
            if (used_ > 0) --used_;
        }
        now_.op = op;
        now_.phase = 2;
    }

    // One step towards an operand, `c` is next; false if there is none here.
    bool operand(char16_t c, Side& side) {
        const auto is = [&](int32_t value) {
            side.value = value;
            ++now_.phase;
            return true;
        };
        if (c == u'!') { side.negated = true; in_.take(); return true; }
        if (c == u'-') { side.minus = true; in_.take(); return true; }
        if (c == u'+') { in_.take(); return true; }
        if (c >= u'0' && c <= u'9') {
            if (in_.skip(u"0x")) return is(in_.number(16));
            if (in_.skip(u"0b")) return is(in_.number(2));
            return is(in_.number(10));
        }
        if (c == u'(') {
            push();
            now_.phase = 0;
            now_.kind = kBracket;
            now_.left = {};
            ++open_;
            in_.take();
            return true;
        }
        if (vm_ == nullptr) return false;
        if (c == u'#') return in_.take(), is(vm_->read(variableNumber()));
        if (c == u'$') return in_.take(), text(side);
        if (c == u'@') {
            in_.take();
            const std::optional<int32_t> v = function();
            return v && is(*v);
        }
        if (c == u't' && in_.skip(u"task::")) {
            const std::optional<int32_t> v = vm_->host().taskValue(*vm_, name());
            return v && is(*v);
        }
        return false;
    }

    // "#12", or "#12[...]": the value in the brackets is added.
    int32_t variableNumber() {
        const int32_t number = in_.number(10);
        if (in_.peek() != u'[') return number;
        const size_t start = in_.position();
        if (!in_.skipBracket(u'[', u']')) return plus(number, kNone);
        Cursor inner(in_.from(start + 1));
        return plus(number, Evaluator(*vm_, inner).run());
    }

    // "$3.size" ends the expression with the string's length. "$3==$4" and "$3!=\"text\"" give 1 or 0 but are not taken
    // for a finished operand, so nothing useful can follow them outside of brackets.
    bool text(Side& side) {
        const std::u16string first = vm_->strings.get(in_.number(10), 0);
        if (in_.skip(u".size")) {
            side.value = static_cast<int32_t>(first.size());
            return false;
        }
        const bool equal = in_.skip(u"==");
        if (!equal && !in_.skip(u"!=")) return false;
        std::u16string second;
        if (in_.peek() == u'$') {
            in_.take();
            second = vm_->strings.get(in_.number(10), 0);
        } else {
            if (in_.peek() != u'"') return false;
            const size_t quote = in_.position();
            in_.take();
            const size_t start = in_.position();
            while (!in_.atEnd() && in_.peek() != u'"') in_.take();
            second = std::u16string(in_.from(start));
            if (in_.atEnd()) {  // Kanon.exe 0x1401ad000 goes back, and the quote itself is what remains
                in_.seek(quote);
                second = u"\"";
            }
            in_.take();
        }
        side.value = sameText(first, second) == equal;
        return true;
    }

    std::u16string_view name() {
        const size_t start = in_.position();
        const bool digits = vm_->machine().dialect().digitsInNames;
        while (!in_.atEnd() && !endsName(in_.peek(), digits)) in_.take();
        return in_.from(start);
    }

    std::optional<int32_t> function() {
        const std::u16string called(name());
        std::vector<int32_t> arguments;
        if (in_.peek() == u'(') {
            in_.take();
            while (!in_.atEnd()) {
                if (in_.peek() == u')') {
                    in_.take();
                    break;
                }
                const size_t before = in_.position();
                arguments.push_back(Evaluator(*vm_, in_).run());
                if (in_.peek() == u',') in_.take();
                else if (in_.position() == before) break;  // the exe would never come back
            }
        }
        return vm_->host().call(*vm_, called, arguments);
    }

    ScriptVm* vm_ = nullptr;
    Cursor& in_;
    State now_ = {{kNone, false, false}, {}, 0, 0, kNoOperator};
    std::array<State, 32> stack_{};
    size_t used_ = 0;
    int open_ = 0;
    bool wrong_ = false;
    bool finished_ = false;
};

// A number in full-width digits (form 1) or Chinese ones (form 2); Kanon.exe 0x14048d9a0, 0x14048d980.
std::u16string wideNumber(int32_t value, int form) {
    static constexpr std::u16string_view kChinese = u"\u3007\u4E00\u4E8C\u4E09\u56DB\u4E94\u516D\u4E03\u516B\u4E5D";
    std::u16string out;
    for (const char c : std::to_string(value)) {
        if (c == '-') out += u'\uFF0D';
        else out += form == 2 ? kChinese[static_cast<size_t>(c - '0')] : static_cast<char16_t>(u'\uFF10' + (c - '0'));
    }
    return out;
}

std::u16string plainNumber(int32_t value) {
    const std::string text = std::to_string(value);
    return {text.begin(), text.end()};
}

// One "%d", "%04x" ... of PRINTF. Anything else between the two ends is left out.
std::u16string formatted(std::u16string_view specification, int32_t value) {
    std::string form = "%";
    for (const char16_t c : specification.substr(0, specification.size() - 1)) {
        const bool plain = (c >= u'0' && c <= u'9') || c == u'-' || c == u'+' || c == u' ' || c == u'#' || c == u'.';
        if (plain && form.size() < 8) form += static_cast<char>(c);
    }
    form += static_cast<char>(lower(specification.back()));
    std::array<char, 512> out{};
    std::snprintf(out.data(), out.size(), form.c_str(), value);
    return utf8ToUtf16(out.data());
}

}  // namespace

// ---- the values of the game's own code

GameValue GameValueRules::of(int32_t number) const {
    switch (number) {
        case 24001: return GameValue::LaunchFlags;
        case 24002: return GameValue::Demo;
        case 24003: return GameValue::SkipA;
        case 24004: return fourth;
        case 24005: return fifth;
        case 24006: return sixth;
        case 24007: return seventh;
        default: return GameValue::None;
    }
}

GameValueRules GameValueRules::kanon() { return {GameValue::MusicIs100001, GameValue::RunMode}; }
GameValueRules GameValueRules::cartagra() { return {}; }
GameValueRules GameValueRules::lunaria() { return {GameValue::PageRestored, GameValue::None}; }
GameValueRules GameValueRules::air() { return {}; }
GameValueRules GameValueRules::littleBusters() {  // LITBUS_WIN32.exe 0x5137e0
    return {GameValue::MazeState, GameValue::None, GameValue::Three, GameValue::MazeCell};
}

// Fitted, not checked in LOOPERS.exe: its one script that reads 24006 leaves a sound out when it is set, right after the
// text before it, which is what LUNARiA's scripts do with theirs.
GameValueRules GameValueRules::loopers() { return lunaria(); }

// Data: a test menu among its scripts calls 24006 the number of what has been cleared; the days are told in three ways by it.
// Data: which are counted. The script that leads through the game asks for 24006 right after it has set one of these seven, each at the
// end of a route, and never after any other; the most it asks for is 7.
// Not checked in SummerPocketsRB.exe: its scripts also read 24007 to 24011 and 24013, which nothing here knows.
GameValueRules GameValueRules::summerPockets() {
    GameValueRules rules = cartagra();
    rules.sixth = GameValue::ClearedRoutes;
    rules.routes = {12003, 12004, 12005, 12006, 12573, 12574, 12575};
    return rules;
}

GameValueRules gameValueRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi:  // 0x1403335b0
        case LucaGame::SnowGlobe:    // 0x1402fc810
        case LucaGame::Harmonia:     // 0x1402d6500
        case LucaGame::Cartagra: return GameValueRules::cartagra();
        case LucaGame::Lunaria: return GameValueRules::lunaria();
        case LucaGame::Air: return GameValueRules::air();
        case LucaGame::Loopers: return GameValueRules::loopers();
        case LucaGame::SummerPocketsRB: return GameValueRules::summerPockets();
        case LucaGame::LittleBusters: return GameValueRules::littleBusters();
        default: return GameValueRules::kanon();
    }
}

// ---- the machine

ScriptMachine::ScriptMachine(std::shared_ptr<ScriptLibrary> scripts, const ScriptDialect& dialect, const VariableCounts& counts,
                             ScriptHost& host, int screenWidth, int screenHeight)
    : scripts_(std::move(scripts)), dialect_(dialect), counts_(counts), host_(&host), screenWidth_(screenWidth), screenHeight_(screenHeight) {
    dialect_.farCallParameters = counts.parameters;
    strings = ScriptStrings(counts_, dialect_);
}

void ScriptMachine::runFile(std::string_view name) {
    ScriptVm vm(*this);
    if (!vm.load(name)) return;
    while (vm.notAtEnd) {
        vm.fetch();
        vm.runOwn();
    }
}

void ScriptMachine::boot() {
    // Kanon.exe reads this file after the others, and LOOPERS.exe names it behind them; the other three read it first.
    // Only the rooms for the scripts' own strings (VARSTR_ALLOC) depend on it, and those two games have none.
    if (const auto file = scripts_->script(dialect_.buildCounts ? "_build_count" : "_build_time")) {
        ScriptBuildTimes times = dialect_.buildCounts ? ScriptBuildTimes::parseCounts(file->data()) : ScriptBuildTimes::parse(file->data());
        if (!dialect_.buildCounts) dialect_.languages = std::clamp(times.languages, 1, int(kMostLanguages));
        scripts_->setBuildTimes(std::move(times));
    }
    const auto names = strings.names;
    strings = ScriptStrings(counts_, dialect_);
    strings.names = names;
    tables = {};
    static constexpr std::array<std::string_view, 5> kScripts = {"_VARSTR", "_SPLINE", "_SHAKELIST", "_COLORBG", "_SCISSOR_TRIANGLELIST"};
    for (const std::string_view name : dialect_.tableScripts.empty() ? std::span<const std::string_view>(kScripts) : dialect_.tableScripts) {
        runFile(name);
    }
}

void ScriptMachine::resetReadFlags() {
    readFlags = {};
    runFile("_ARFLAG");
    readFlags.setAll(false);
}

// ---- a context: its place

ScriptVm::ScriptVm(ScriptMachine& machine, bool main)
    : variables(machine.counts()), strings(machine.strings), machine_(&machine), main_(main), operands_({}, machine.dialect()) {
    random.seed(static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
}

void ScriptVm::reset() {
    number_ = -1;
    script_.reset();
    instruction_ = {};
    command_ = 0;
    operands_ = OperandReader({}, machine_->dialect());
    position = 0;
    next = -1;
    running = notAtEnd = started = false;
    textNumber = lastTextNumber = olderText = -1;
    textPending = hasTextNumber = false;
    jumps = 0;
    calls = {};
    variables.clear();
    strings = StringVariables(machine_->strings);
}

bool ScriptVm::load(std::string_view name, bool setUp) {
    const int number = machine_->scripts().numberOf(name);
    if (machine_->dialect().simpleLoads) return loadPlainly(number);
    return number >= 0 && load(number, setUp);
}

// LITBUS_WIN32.exe 0x490880 by name, 0x4907a0 by number. Without such a script the one before goes on.
bool ScriptVm::loadPlainly(int number) {
    bool found = number >= 0;
    if (found && (number != number_ || !script_)) {
        number_ = number;
        script_ = machine_->scripts().script(number);
        found = script_ != nullptr;
    }
    if (!started) position = next = 0;
    notAtEnd = started = true;
    if (!script_) running = false;
    return found;
}

bool ScriptVm::load(int number, bool setUp) {
    if (machine_->dialect().simpleLoads) return loadPlainly(number);
    if (number >= 0 && number != number_) {
        std::shared_ptr<const ScriptFile> file = machine_->scripts().script(number);
        if (!file) return false;
        number_ = number;
        script_ = std::move(file);
        textNumber = lastTextNumber = -1;
        buildTime = script_->buildTime();
        fileValue = script_->fileValue();
    }
    if (!started) position = next = 0;
    host().scriptBegins(*this);
    if (position == 0) {
        const bool runs = isMain() && setUp;
        notAtEnd = true;
        if (fetch() == static_cast<int>(Op::STARTUP_BETGIN)) {
            if (runs) run();
            while (notAtEnd && fetch() != static_cast<int>(Op::STARTUP_END)) {
                if (runs) run();
            }
        } else {
            position = next = 0;
        }
    }
    notAtEnd = started = true;
    return true;
}

void ScriptVm::leaveText() {
    if (!isMain()) return;
    if (olderText >= 0) {
        machine_->readFlags.mark(number_, olderText);
        olderText = -1;
    }
    if (textPending) {
        machine_->readFlags.mark(number_, textNumber);
        textPending = false;
    }
    host().textLeft(*this);
}

int ScriptVm::fetch() {
    const ScriptDialect& dialect = machine_->dialect();
    const int32_t least = dialect.simpleLoads ? 1 : 0;
    if (textPending && position != next && next >= least) leaveText();
    while (true) {
        if (next >= least) position = next;
        if (!script_ || position >= script_->size()) {
            notAtEnd = false;
            return command_ = ScriptInstruction::kEnd;
        }
        instruction_ = script_->at(position);
        command_ = static_cast<int>(dialect.op(instruction_.command));
        if (instruction_.hasLine()) line = instruction_.line;
        hasTextNumber = textPending = instruction_.hasTextNumber();
        if (hasTextNumber) textNumber = lastTextNumber = instruction_.textNumber;
        canStopJump = instruction_.canStopJump();
        next = instruction_.next;
        operands_ = OperandReader(instruction_.operands, dialect);
        if (host().runningThrough() || read(kVarReadingAhead) == 0) return command_;
        if (dialect.looksAtOlderList ? showsSomethingEarly(instruction_.command) : showsSomething(command_)) return command_;
    }
}

void ScriptVm::stop() { running = started = false; }

void ScriptVm::push(int32_t id) {
    int32_t& depth = variables.callDepth;
    if (depth >= 0 && static_cast<size_t>(depth) < calls.size()) {
        calls[static_cast<size_t>(depth)] = {number_, id, next, buildTime, fileValue};
    }
    ++depth;
}

void ScriptVm::returnBy(int32_t number) {
    if (number < 0) {
        variables.callDepth = 0;
        return;
    }
    // A jump that comes out of the scenario ends here, as at END.
    if (variables.callDepth == 0 && isMain() && host().jumping() && host().atEnd(*this)) return;
    returnFromCall();
}

void ScriptVm::returnFromCall() {
    int32_t& depth = variables.callDepth;
    if (depth == 0) return stop();
    if (--depth < 0 || static_cast<size_t>(depth) >= calls.size()) {
        host().log("SCRSTACK UNDER!");
        running = false;
        depth = 0;
        return;
    }
    const Call call = calls[static_cast<size_t>(depth)];
    if (number_ != call.script) load(call.script);
    position = next = call.position;
    // A state from another build of the script: the place is looked for by the call's own number.
    // LITBUS_WIN32.exe knows it by the count of builds alone.
    const bool counts = machine_->dialect().simpleLoads;
    const std::shared_ptr<const ScriptFile> file = counts ? nullptr : machine_->scripts().script(call.script);
    if (counts ? call.buildTime != buildTime : call.buildTime != buildTime || call.fileValue != (file ? file->fileValue() : 0)) {
        const int32_t found = findCall(number_, call.id);
        if (found >= 0) position = next = found;
    }
    if (call.id < 0) running = notAtEnd = false;
}

int32_t ScriptVm::findCall(int script, int32_t id) const {
    ScriptVm search(*machine_);
    if (!search.load(script)) return -1;
    while (search.notAtEnd) {
        const int command = search.fetch();
        const bool call = command == static_cast<int>(Op::GOSUB) || command == static_cast<int>(Op::FARCALL);
        if (call && search.operands_.i16() == id) return search.next;
    }
    return -1;
}

// ---- operands and variables

int32_t ScriptVm::value(int32_t missing) {
    const ScriptExpression e = operands_.expression();
    switch (e.kind) {
        case ScriptExpression::Kind::Number: return e.number;
        case ScriptExpression::Kind::Text: return machine_->dialect().twoRanks ? evaluatePlain(e.text.utf8()) : evaluate(e.text.str());
        default: return missing;
    }
}

std::u16string ScriptVm::expandedText() {
    const ScriptText text = operands_.textToExpand();
    return machine_->dialect().stringsFromZero ? expandNumbers(text.str()) : expand(text.str());
}

// "$3" stands for the string that variable 3 holds, 1 and 2 for the player's names (LITBUS_WIN32.exe 0x491ab0, 0x469f80 and
// 0x490cb0, in 0x4894a0's case 20).
std::u16string ScriptVm::expandNumbers(std::u16string_view text) {
    std::u16string out;
    Cursor in(text);
    while (!in.atEnd()) {
        const char16_t c = in.take();
        if (c == u'$') out += strings.get(in.number(10), 0);
        else out += c;
    }
    return out;
}

int32_t ScriptVm::evaluatePlain(std::string_view text) {
    return evaluateTwoRanks(text, [this](int32_t number) { return read(number); }, [this](const char* what) { host().log(what); });
}

// A variable's number; below 0 an expression follows, and the number is added to its value.
int32_t ScriptVm::variableOperand() {
    const int32_t number = operands_.i16();
    return number < 0 ? minus(value(), number) : number;
}

int32_t ScriptVm::read(int32_t number) {
    return VariableStore::isGameValue(number) ? host().gameValue(*this, number) : variables.read(number);
}

void ScriptVm::write(int32_t number, int32_t value) {
    if (VariableStore::isGameValue(number)) host().setGameValue(*this, number, value);
    else variables.write(number, value);
}

int32_t ScriptVm::evaluate(std::u16string_view text) {
    if (machine_->dialect().twoRanks) return evaluatePlain(utf16ToUtf8(text));
    Cursor in(text);
    return Evaluator(*this, in).run();
}

int32_t plainExpression(std::u16string_view text, size_t& used) {
    Cursor in(text);
    const int32_t value = Evaluator(in).run(0);
    used = in.position();
    return value;
}

// "$(3)", "$(3,1)": a string variable, in the first or another language. "$v(..)", "$V(..)", "$V2(..)": a number in
// plain, full-width or Chinese digits. "*A" to "*Z" in full-width characters: string variables 1 to 26 (not in CARTAGRA.exe). What was put in
// is not looked at again, nor is the character behind another "$".
std::u16string ScriptVm::expand(std::u16string_view text) {
    std::u16string out;
    Cursor in(text);
    const bool letters = machine_->dialect().letterStrings;
    size_t done = 0;  // up to here the text is in `out`
    const auto replace = [&](size_t from, const std::u16string& by) {
        out += text.substr(done, from - done);
        out += by;
        done = in.position();
    };
    while (!in.atEnd()) {
        const size_t start = in.position();
        const char16_t c = in.take();
        if (letters && c == u'\uFF0A' && in.peek() >= u'\uFF21' && in.peek() <= u'\uFF3A') {
            const int32_t variable = in.take() - 0xFF20;
            replace(start, strings.get(variable, 0));
            continue;
        }
        if (c != u'$' || in.atEnd()) continue;
        const char16_t form = in.take();
        if (form == u'(') {
            const int32_t variable = in.number(10);
            int32_t language = 0;
            if (in.peek() == u',') {
                in.take();
                language = in.number(10);
            }
            while (!in.atEnd() && in.take() != u')') {}
            replace(start, strings.get(variable, language));
        } else if (form == u'v' || form == u'V') {
            const int32_t digits = form == u'V' ? in.number(10, 1) : 0;
            int32_t number = 0;
            if (in.peek() == u'(') {
                const size_t bracket = in.position();
                in.skipBracket(u'(', u')');
                number = evaluate(in.from(bracket));  // with its brackets
            }
            replace(start, digits == 0 ? plainNumber(number) : digits == 1 || digits == 2 ? wideNumber(number, digits) : std::u16string());
        }
    }
    return out += text.substr(done);
}

// ---- commands

void ScriptVm::run() {
    if (!runOwn()) host().command(*this);
}

void ScriptVm::setString() {
    const ScriptDialect& dialect = machine_->dialect();
    const VariableCounts& counts = machine_->counts();
    const int32_t variable = operands_.i16();
    if (dialect.stringsFromZero) {  // LITBUS_WIN32.exe 0x4894a0, case 11
        if (variable >= counts.stringVariables) return host().log("VARSTR: no string variable " + std::to_string(variable));
        for (int language = 0; variable >= 0 && language < dialect.languages; ++language) {
            std::array<int32_t, kMostLanguages>& numbers = strings.choice(variable).numbers;
            const int32_t string = operands_.i16(-1);
            numbers[static_cast<size_t>(language)] = string != -1 ? string : language > 0 ? numbers[0] : 0;
        }
        return;
    }
    const int32_t kind = operands_.i16();
    const auto isChoice = [&](int32_t n) { return n >= 1 && n <= counts.stringVariables && n < StringVariables::kChoices; };

    if (isChoice(variable)) {  // it holds the number of a constant string
        StringVariables::Choice& choice = strings.choice(variable);
        if (dialect.stringsByScript) {
            if (kind == 0) {
                choice.script = number_;
                choice.numbers[0] = operands_.i16(-1);
            } else if (kind == 2) {
                const int32_t from = operands_.i16();
                if (isChoice(from)) choice = strings.choice(from);
            }
            return;
        }
        // Kanon.exe has a kind 2 here too, but its test lets no variable through.
        for (int language = 0; kind == 0 && language < dialect.languages; ++language) {
            const int32_t string = operands_.i16(-1);
            choice.numbers[static_cast<size_t>(language)] = string != -1 ? string : language > 0 ? choice.numbers[0] : 0;
        }
        return;
    }
    if (!machine_->strings.isOwn(variable)) return host().log("VARSTR: no string variable " + std::to_string(variable));

    const auto set = [&](int language, const std::u16string& text) {
        if (dialect.ownStrings == OwnStrings::AllToFirst) return strings.set(variable, 0, text);
        if (dialect.ownStrings == OwnStrings::PerLanguage) return strings.set(variable, language, text);
        for (int i = 0; i < dialect.languages; ++i) strings.set(variable, i, text);
    };
    if (dialect.stringsByScript && kind == 2) {
        const int32_t from = operands_.i16();
        for (int i = 0; isChoice(from) && i < dialect.languages; ++i) strings.set(variable, i, strings.get(from, i));
        return;
    }
    for (int language = 0; language < dialect.languages; ++language) {
        if (kind == 0) {
            // The number of a constant string, taken for that of a variable: Kanon.exe reads behind its table,
            // CARTAGRA.exe finds nothing and empties the string. No script does this.
            const int32_t string = operands_.i16();
            if (dialect.stringsByScript && string > 200 && string - 201 < counts.constantStrings) strings.set(variable, language, u"");
        } else if (kind == 1) {
            set(language, operands_.utf16Text().str());
        } else if (kind == 2) {
            const int32_t from = operands_.i16();
            if (isChoice(from)) set(language, strings.get(from, 0));
        }
    }
}

void ScriptVm::appendToString() {
    const ScriptDialect& dialect = machine_->dialect();
    const VariableCounts& counts = machine_->counts();
    const int32_t variable = operands_.i16(), kind = operands_.i16();
    if (!machine_->strings.isOwn(variable)) return host().log("VARSTR_ADD: no string variable " + std::to_string(variable));
    const auto isChoice = [&](int32_t n) { return n >= 1 && n <= counts.stringVariables; };
    for (int language = 0; language < dialect.languages; ++language) {
        if (kind == 0) {
            const int32_t from = operands_.i16();
            if (!dialect.stringsByScript) continue;
            // CARTAGRA.exe takes a string variable here, and appends it as often as there are languages. The number of
            // a constant string it takes for that of a variable too, which finds something only among the own strings.
            if (from > 200 && from - 201 < counts.constantStrings) strings.append(variable, language, strings.get(from, language));
            for (int i = 0; isChoice(from) && i < dialect.languages; ++i) strings.append(variable, i, strings.get(from, i));
        } else if (kind == 1) {
            const std::u16string text = operands_.utf16Text().str();
            strings.append(variable, dialect.ownStrings == OwnStrings::AllToFirst ? 0 : language, text);
        } else if (kind == 2 && !dialect.stringsByScript) {
            const int32_t from = operands_.i16();
            if (isChoice(from)) strings.append(variable, 0, strings.get(from, 0));
        }
    }
}

void ScriptVm::setConstantString() {
    int script = 0;
    if (machine_->dialect().stringsByScript) script = machine_->scripts().numberOf(utf16ToUtf8(expandedText()));
    const int32_t string = operands_.i16();
    if (machine_->dialect().stringsFromZero && (string < 0 || string >= machine_->counts().constantStrings)) return;
    std::vector<std::u16string> texts;
    for (int i = 0; i < (machine_->dialect().stringsByScript ? 3 : 1); ++i) texts.push_back(operands_.text().str());
    machine_->strings.setConstant(script, string, std::move(texts));
}

float ScriptVm::toScreenX(float x) {
    const int width = isMain() || machine_->dialect().fixedSize ? static_cast<int16_t>(read(kVarScreenWidth)) : machine_->screenWidth();
    return static_cast<float>(machine_->screenWidth()) * x / static_cast<float>(width);
}

float ScriptVm::toScreenY(float y) {
    const int height = isMain() || machine_->dialect().fixedSize ? static_cast<int16_t>(read(kVarScreenHeight)) : machine_->screenHeight();
    return static_cast<float>(machine_->screenHeight()) * y / static_cast<float>(height);
}

bool ScriptVm::runOwn() {
    if (command_ == ScriptInstruction::kEnd) {
        stop();
        return true;
    }
    OperandReader& in = operands_;
    switch (static_cast<Op>(command_)) {
        // ---- numbers. The arithmetic wraps at 32 bits.
        case Op::EQU: case Op::EQUN: {
            const int32_t variable = variableOperand();
            const int32_t v = command_ == static_cast<int>(Op::EQU) ? value() : in.i16();
            const int32_t place = plus(variable, in.i16());
            if (place != 0 || command_ == static_cast<int>(Op::EQUN)) write(place, v);
            return true;
        }
        case Op::ADD: case Op::SUB: case Op::AND: case Op::OR: case Op::MUL: case Op::DIV: case Op::MOD: {
            const Op op = static_cast<Op>(command_);
            const bool plainPlace = op == Op::MUL || op == Op::DIV || op == Op::MOD;
            const int32_t variable = plainPlace ? in.i16() : variableOperand();
            const int32_t b = value();
            const int32_t place = plus(variable, in.i16());
            const int32_t a = read(place);
            int32_t v = 0;
            switch (op) {
                case Op::ADD: v = plus(a, b); break;
                case Op::SUB: v = minus(a, b); break;
                case Op::AND: v = a & b; break;
                case Op::OR: v = a | b; break;
                case Op::MUL: v = times(a, b); break;
                case Op::DIV: v = b != 0 ? static_cast<int32_t>(int64_t{a} / b) : 0; break;
                default: v = b != 0 ? static_cast<int32_t>(int64_t{a} % b) : 0; break;
            }
            write(place, v);
            return true;
        }
        case Op::RANDOM: {
            const int32_t variable = variableOperand();
            const int32_t from = value(), to = value();
            const int32_t drawn = random.between(from, to);
            write(plus(variable, in.i16()), drawn);
            return true;
        }
        case Op::SET: {
            int32_t variable = variableOperand();
            for (int32_t v = in.u8(-1); v >= 0; v = in.u8(-1)) write(variable++, v);
            return true;
        }
        case Op::FLAGCLR: {
            const int32_t from = in.i16(), to = in.i16(), v = in.i16();
            for (int32_t i = from; i <= to; ++i) write(i, v);
            return true;
        }

        // ---- strings
        case Op::VARSTR: setString(); return true;
        case Op::VARSTR_ADD: appendToString(); return true;
        case Op::VARSTR_SET: setConstantString(); return true;
        case Op::VARSTR_ALLOC: {
            const int32_t variable = in.i16();
            std::vector<int32_t> sizes;
            for (int i = 0; i < machine_->dialect().languages; ++i) sizes.push_back(in.i16());
            machine_->strings.allocate(variable, sizes);
            return true;
        }

        // ---- the way through the scripts
        case Op::GOTO: next = in.label(); return true;
        case Op::IFY: case Op::IFN:
            if ((value() != 0) == (command_ == static_cast<int>(Op::IFY))) next = in.label();
            return true;
        case Op::ONGOTO: {
            int32_t index = value();
            if (index < 0) index = plus(index, 0x100);
            if (index < 0) {
                next = 0;
                return true;
            }
            std::u16string script;
            int32_t label = -1;
            if (machine_->dialect().plainOnGoto) {
                for (int32_t i = 0; i <= index; ++i) {
                    label = in.atEnd() ? 0 : in.label();
                    if (label == 0 && in.atEnd()) break;  // nothing but zeros would come
                }
                if (label > 0) next = label;
                return true;
            }
            for (int32_t i = 0; i <= index; ++i) {
                script = expandedText();
                label = in.label(-1);
                if (in.atEnd() && i < index) {  // the exe goes on reading; nothing but defaults comes
                    script.clear();
                    label = -1;
                    break;
                }
            }
            if (label < 0) return true;
            if (!script.empty()) load(utf16ToUtf8(script));
            next = label;
            return true;
        }
        case Op::GOSUB:
            push(in.i16());
            next = in.label();
            if (variables.callDepth > kCallLevels) {
                --variables.callDepth;
                host().log("SCRSTACK OVER");
                stop();
            }
            return true;
        case Op::RETURN: case Op::FARRETURN:
            if (machine_->dialect().returnForgets) {
                returnBy(in.i16());
            } else {
                returnFromCall();
            }
            return true;
        case Op::JUMP: {
            const std::u16string script = expandedText();
            leaveText();
            const int32_t label = in.label();
            position = next = 0;
            load(utf16ToUtf8(script));
            if (label != 0) next = label;
            position = next;
            ++jumps;
            textNumber = lastTextNumber = -1;
            if (machine_->dialect().jumpEndsRun && !host().jumping()) running = false;
            return true;
        }
        case Op::FARCALL: {
            const bool early = machine_->dialect().farCallFirst != 20001;
            const int32_t id = in.i16();
            const std::u16string script = early ? in.utf8Text().str() : expandedText();
            const int32_t label = in.label();
            push(id);
            if (early) {  // LITBUS_WIN32.exe in 0x515190: worked out at the new depth, all before the first is written
                std::vector<int32_t> values;
                while (values.size() < 10) {
                    const ScriptExpression e = in.expression();
                    if (e.kind == ScriptExpression::Kind::Missing) break;
                    values.push_back(evaluatePlain(e.text.utf8()));
                }
                for (size_t i = 0; i < values.size(); ++i) write(machine_->dialect().farCallFirst + static_cast<int32_t>(i), values[i]);
            }
            for (int32_t i = 0; !early && i < machine_->counts().parameters; ++i) {
                const int32_t v = value(kNone);
                if (v == kNone) break;
                write(20001 + i, v);
            }
            if (variables.callDepth >= kCallLevels) {
                --variables.callDepth;
                host().log("SCRSTACK OVER");
                stop();
            }
            load(utf16ToUtf8(script));  // the position is not 0 here, so the script's first part does not run
            position = next = label;
            ++jumps;
            textNumber = 0;
            return true;
        }
        case Op::JUMPPOINT:
            if (isMain()) host().jumpPoint(*this);
            return true;
        case Op::END:
            if (!host().atEnd(*this)) stop();
            return true;
        case Op::TASKSCRVAR: {
            const std::string task = in.utf8Text().utf8();
            const int32_t action = in.s8();
            host().scriptForTask(*this, task, action, expandedText());
            return true;
        }

        // ---- tables for the rest of the engine
        case Op::TALKNAME_SET: {
            const int32_t number = in.i16();
            machine_->tables.talkNames[number] = in.text().str();
            return true;
        }
        case Op::ARFLAGSET: {
            if (machine_->dialect().flagSetsAsList) {
                const int32_t before = in.i16(), scripts = in.i16();
                for (int32_t i = 1; i <= scripts; ++i) {
                    std::array<int32_t, 4> counts{};
                    for (int32_t& n : counts) n = in.i16();
                    machine_->readFlags.add(before + i, counts);
                }
                return true;
            }
            const int32_t script = in.i16();
            if (script > 0) {
                std::array<int32_t, 4> counts{};
                for (int32_t& n : counts) n = in.i16();
                machine_->readFlags.add(script, counts);
            } else {
                machine_->readFlags.setAll(in.i16() != 0);
                host().readFlagsReset();
            }
            return true;
        }
        case Op::COLORBG_SET: {
            ScriptTables::Colour c;
            c.picture = in.u16();
            const uint32_t alpha = bits(in.u8()), red = bits(in.u8()), green = bits(in.u8()), blue = bits(in.u8());
            c.colour = alpha << 24 | blue << 16 | green << 8 | red;
            c.width = static_cast<int32_t>(toScreenX(static_cast<float>(in.i16())) + 0.5f);
            c.height = static_cast<int32_t>(toScreenY(static_cast<float>(in.i16())) + 0.5f);
            if (c.width == 0) c.width = machine_->screenWidth();
            if (c.height == 0) c.height = machine_->screenHeight();
            machine_->tables.colours.push_back(c);
            return true;
        }
        case Op::SPLINE_SET: case Op::SHAKELIST_SET: {
            const int32_t number = in.i16();
            const ByteSpan data = in.rest();
            auto& table = command_ == static_cast<int>(Op::SPLINE_SET) ? machine_->tables.splines : machine_->tables.shakes;
            if (number >= 0 && number < 1000) table[number] = Bytes(data.begin(), data.end());
            return true;
        }
        case Op::SCISSOR_TRIANGLELIST_SET: {
            const int32_t number = in.i16(), count = in.i16();
            std::vector<float> points;
            for (int32_t i = 0; i < count * 3; ++i) {
                points.push_back(toScreenX(static_cast<float>(in.i16())));
                points.push_back(toScreenY(static_cast<float>(in.i16())));
            }
            auto& triangles = machine_->tables.triangles;
            if (static_cast<int32_t>(triangles.size()) == number) triangles.push_back(std::move(points));
            else host().log("SCISSOR_TRIANGLELIST_SET: number " + std::to_string(number) + " is not the next one");
            // All four exes have no break here and go on into ARFLAGSET without operands: all read flags would be
            // cleared. None of the four games has such a list, and the file is run before the system data is read for
            // the second time, so nobody sees it; it is left out.
            return true;
        }

        // ---- for the developers
        case Op::PRINTF: {
            const bool everywhere = in.i16() != 0;
            const std::u16string format = in.utf16Text().str();
            if (!everywhere && !isMain()) return true;
            std::u16string out;
            for (size_t i = 0; i < format.size(); ++i) {
                const size_t end = format[i] == u'%' ? format.find_first_of(u"duxDUX", i + 1) : std::u16string::npos;
                if (end == std::u16string::npos) {
                    out += format[i];
                    continue;
                }
                out += formatted(std::u16string_view(format).substr(i + 1, end - i), value());
                i = end;
            }
            host().print(*this, out);
            return true;
        }
        case Op::DIALOG: {
            if (machine_->dialect().dialogInMainOnly && !isMain()) return true;
            in.i16();
            const int32_t kind = in.i16();
            const std::u16string text = in.text().str();
            if (kind != 0 && kind != 2 && kind != 8) return true;
            host().dialog(*this, kind, text);
            running = notAtEnd = false;
            return true;
        }
        default: return host().commandAnywhere(*this);
    }
}

}  // namespace nyan::luca
