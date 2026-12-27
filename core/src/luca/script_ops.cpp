#include "nyan/luca/script_ops.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <limits>

namespace nyan::luca {

namespace {

constexpr std::array<std::string_view, 137> kNames = {
    "EQU", "EQUN", "EQUV", "ADD", "SUB", "MUL", "DIV", "MOD", "AND", "OR", "RANDOM", "VARSTR", "VARSTR_ADD", "SET",
    "FLAGCLR", "GOTO", "ONGOTO", "GOSUB", "IFY", "IFN", "RETURN", "JUMP", "FARCALL", "FARRETURN", "JUMPPOINT", "END",
    "STARTUP_BETGIN", "STARTUP_END", "TASKSCRVAR", "VARSTR_SET", "VARSTR_ALLOC", "ARFLAGSET", "COLORBG_SET",
    "SPLINE_SET", "SHAKELIST_SET", "SCISSOR_TRIANGLELIST_SET", "MESSAGE", "MESSAGE_CLEAR", "MESSAGE_WAIT",
    "MESSAGE_AR_SET", "SELECT", "CLOSE_WINDOW", "FADE_WINDOW", "LOG_BEGIN", "LOG_BREAK", "LOG_END", "VOICE",
    "VOICE_STOP", "WAIT_COUNT", "WAIT_TIME", "WAIT_TEXTFEED", "COUNTER_WAIT", "FFSTOP", "INIT", "STOP", "IMAGELOAD",
    "IMAGEUPDATE", "ARC", "MOVE", "MOVE_SKIP", "ROT", "PEND", "FADE", "SCALE", "SHAKE", "SHAKELIST", "BASE", "MCMOVE",
    "MCARC", "MCROT", "MCSHAKE", "MCFADE", "WAIT", "WAIT_BSKIP", "DRAW", "WIPE", "FRAMEON", "FRAMEOFF", "FW", "SCISSOR",
    "DELAY", "RASTER", "TONE", "SCALECOSSIN", "BMODE", "SIZE", "SPLINE", "DISP", "MASK", "FACE", "SEPIA", "SEPIA_COLOR",
    "CUSTOMMOVE", "SWAP", "ADDCOLOR", "SUBCOLOR", "SATURATION", "CONTRAST", "PRIORITY", "UVWH", "EVSCROLL",
    "COLORLEVEL", "NEGA", "TONECURVE", "SKIP_SCOPE_BEGIN", "SKIP_SCOPE_END", "QUAKE", "BGM", "BGM_WAIT_START",
    "BGM_WAIT_FADE", "BGM_PUSH", "BGM_POP", "BGM_ASYNC_FADE_STOP", "SE", "SE_STOP", "SE_WAIT", "SE_WAIT_COUNT",
    "SE_WAIT_FADE", "VOLUME", "MOVIE", "SETCGFLAG", "EX", "TROPHY", "SETBGMFLAG", "TASK", "PRINTF", "DIALOG",
    "VIB_PLAY", "VIB_FILE", "VIB_STOP", "CHAR_VOLUME", "SCENE_REPLAY_END", "SAVE_THUMBNAIL", "TEXTURE_PREFETCH",
    "CLOSE_PRELOAD_FILE", "CLEAR_UNDO_INFO", "BACKJUMP_LOG_RESTORE_POINT",
};

constexpr int32_t kNone = std::bit_cast<int32_t>(0xCCCCCCCCu);  // "no value" in the exes

}  // namespace

std::string_view commandName(int op) {
    if (op >= 0 && static_cast<size_t>(op) < kNames.size()) return kNames[static_cast<size_t>(op)];
    if (op == static_cast<int>(Op::LOG_PAUSE)) return "LOG_PAUSE";
    if (op == static_cast<int>(Op::SCRIPTLINE)) return "SCRIPTLINE";
    if (op == static_cast<int>(Op::COUNTER_SET)) return "COUNTER_SET";
    if (op == static_cast<int>(Op::OWN_COUNTER_WAIT)) return "COUNTER_WAIT";
    if (op == static_cast<int>(Op::HAIKEI_SET)) return "HAIKEI_SET";
    return {};
}

std::string_view commandName(Op op) { return commandName(static_cast<int>(op)); }

CommandNames CommandNames::read(const ExeImage& exe) {
    CommandNames out;
    // The data sections, read once: the tables are in one of them and point into the other.
    struct Data {
        uint64_t address;
        Bytes bytes;
    };
    std::vector<Data> data;
    const size_t step = exe.pointerSize();
    for (const ExeSection& s : exe.sections()) {
        if (s.name != ".rdata" && s.name != ".data") continue;
        const uint32_t size = std::min(s.size, s.fileSize);  // the rest is empty when the exe starts
        if (size) data.push_back({s.address, exe.read(s.address, size)});
    }
    // The name (capitals, digits, '_') the pointer at an offset points to, or nothing.
    const auto nameAt = [&](const Data& d, size_t at) -> std::string_view {
        if (at + step > d.bytes.size()) return {};
        uint64_t to = readLE32(&d.bytes[at]);
        if (step == 8) to |= static_cast<uint64_t>(readLE32(&d.bytes[at + 4])) << 32;
        for (const Data& t : data) {
            if (to < t.address || to - t.address >= t.bytes.size()) continue;
            const size_t from = static_cast<size_t>(to - t.address);
            size_t end = from;
            while (end < t.bytes.size() && ((t.bytes[end] >= 'A' && t.bytes[end] <= 'Z') ||
                                            (t.bytes[end] >= '0' && t.bytes[end] <= '9') || t.bytes[end] == '_')) ++end;
            if (end == from || end == t.bytes.size() || t.bytes[end] != 0) return {};
            return {reinterpret_cast<const char*>(&t.bytes[from]), end - from};
        }
        return {};
    };
    // Both tables are lists of pointers that a zero ends. The common one starts with "EQU", "EQUN"; the game's own one
    // ends with "UNKNOWN", which the exe shows for every number above it.
    for (const Data& d : data) {
        for (size_t at = 0; at + step <= d.bytes.size(); at += step) {
            const std::string_view name = nameAt(d, at);
            if (out.common.empty() && name == "EQU" && nameAt(d, at + step) == "EQUN") {
                for (std::string_view n = name; !n.empty(); n = nameAt(d, at += step)) out.common.emplace_back(n);
            } else if (out.game.empty() && name == "UNKNOWN" && nameAt(d, at + step).empty()) {
                size_t first = at;
                while (first >= step && !nameAt(d, first - step).empty()) first -= step;
                for (; first < at; first += step) out.game.emplace_back(nameAt(d, first));
            }
        }
    }
    return out;
}

std::string CommandNames::of(int command) const {
    if (command < 0) return "(end)";
    size_t i = static_cast<size_t>(command);
    if (i < common.size()) return common[i];
    if (common.empty()) return i < kNames.size() ? std::string(kNames[i]) : "command " + std::to_string(command);
    i -= common.size();
    return i < game.size() ? game[i] : "command " + std::to_string(command);
}

Op ScriptDialect::op(int command) const {
    if (command < 0) return static_cast<Op>(command);
    if (command >= commands) {
        const size_t place = static_cast<size_t>(command - commands);
        if (place < own.size() && own[place] != Op::EQU) return own[place];
        return static_cast<Op>(static_cast<int>(Op::OWN_COMMAND) + command - commands);
    }
    if (logPause && command == static_cast<int>(Op::LOG_BREAK)) return Op::LOG_PAUSE;
    if (!counterWaitCommon && command >= static_cast<int>(Op::COUNTER_WAIT)) ++command;
    if (!asyncFadeStop && command >= static_cast<int>(Op::BGM_ASYNC_FADE_STOP)) ++command;
    return static_cast<Op>(command);
}

int ScriptDialect::command(Op op) const {
    // The first number is also what a gap in the table would give, so it is asked back.
    const int guess = static_cast<int>(op);
    if (guess < 0) return guess;
    for (int command = std::max(0, std::min(guess, commands) - 2); command <= guess && command < commands; ++command) {
        if (this->op(command) == op) return command;
    }
    if (op == Op::LOG_PAUSE) return logPause ? static_cast<int>(Op::LOG_BREAK) : -1;
    for (size_t i = 0; i < own.size(); ++i) {
        if (op != Op::EQU && own[i] == op) return commands + static_cast<int>(i);
    }
    return op >= Op::OWN_COMMAND ? commands + guess - static_cast<int>(Op::OWN_COMMAND) : -1;
}

ScriptDialect ScriptDialect::kanon() { return {}; }

ScriptDialect ScriptDialect::cartagra() {
    ScriptDialect d;
    d.commands = 137;
    d.numbersInExpressions = true;
    d.stringsByScript = true;
    d.wideMoveWay = true;
    d.quakeFloats = true;
    d.updateKeepsPlace = true;
    d.moveSkipRunsOn = false;
    d.wipeEdge = true;
    d.uvFloats = true;
    d.stopAllDelay = true;
    d.vibrationMore = true;
    d.replayEndGroups = true;
    d.dialogInMainOnly = true;
    d.letterStrings = false;
    d.ownStrings = OwnStrings::LastToAll;
    return d;
}

ScriptDialect ScriptDialect::summerPockets() {
    // SummerPocketsRB.exe: its scripts decode with CARTAGRA.exe's kind only, and its command table is as long. The own
    // strings are what its messages need (fitted). Not checked in SummerPocketsRB.exe.
    ScriptDialect d = cartagra();
    d.letterStrings = true;
    d.ownStrings = OwnStrings::PerLanguage;
    d.digitsInNames = true;
    return d;
}

ScriptDialect ScriptDialect::air() {
    // AIR.exe, command table 0x14045fd40
    ScriptDialect d = kanon();
    d.stringsByScript = true;
    d.wipeEdge = true;
    d.stopAllDelay = true;
    d.ownStrings = OwnStrings::LastToAll;
    d.own = {Op::EQU, Op::EQU, Op::HAIKEI_SET};
    return d;
}

ScriptDialect ScriptDialect::lunaria() {
    // LUNARiA.exe, command table 0x140465780
    ScriptDialect d = air();
    d.uvFloats = true;
    d.wideCustomMove = true;
    d.own = {};
    return d;
}

ScriptDialect ScriptDialect::loopers() {
    // The numbers are from the exe's table (0x140413860); the operands are LUNARiA.exe's, the nearest in age (guess: not
    // checked in LOOPERS.exe, whose code is encrypted), but for the strings and the times of the builds.
    ScriptDialect d = lunaria();
    d.stringsByScript = false;  // Data: VARSTR has three numbers and VARSTR_SET one text, as in Kanon.exe
    d.ownStrings = OwnStrings::AllToFirst;
    d.buildCounts = true;
    d.commands = 131;
    d.counterWaitCommon = false;
    d.asyncFadeStop = false;
    d.logPause = true;
    d.own = {Op::EQU, Op::EQU, Op::SCRIPTLINE, Op::COUNTER_SET, Op::OWN_COUNTER_WAIT};
    return d;
}

ScriptDialect ScriptDialect::forGame(LucaGame game) {
    switch (game) {
        case LucaGame::Kanon: return kanon();
        case LucaGame::SummerPocketsRB: return summerPockets();
        case LucaGame::Air: return air();
        case LucaGame::Lunaria: return lunaria();
        case LucaGame::Loopers: return loopers();
        default: return cartagra();
    }
}

ScriptDialect ScriptDialect::forCommandCount(int count) {
    ScriptDialect d = count > 135 ? cartagra() : kanon();
    d.commands = count;
    return d;
}

std::u16string ScriptText::str() const {
    if (!utf16) return utf8ToUtf16({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    std::u16string out(bytes.size() / 2, u'\0');
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<char16_t>(readLE16(&bytes[2 * i]));
    return out;
}

std::string ScriptText::utf8() const {
    return utf16 ? utf16ToUtf8(str()) : std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

// ---- reading

void OperandReader::begin() {
    if (bits_ > 0) {
        bits_ = 0;
        ++pos_;
    }
    last_ = pos_;
}

const uint8_t* OperandReader::take(size_t n) {
    begin();
    present_ = n <= data_.size() && pos_ <= data_.size() - n;
    if (!present_) return nullptr;
    const uint8_t* p = data_.data() + pos_;
    pos_ += n;
    return p;
}

int32_t OperandReader::i16(int32_t missing) {
    const uint8_t* p = take(2);
    return p ? static_cast<int16_t>(readLE16(p)) : missing;
}

int32_t OperandReader::u16(int32_t missing) {
    const uint8_t* p = take(2);
    return p ? readLE16(p) : missing;
}

int32_t OperandReader::s8(int32_t missing) {
    const uint8_t* p = take(1);
    return p ? static_cast<int8_t>(*p) : missing;
}

int32_t OperandReader::u8(int32_t missing) {
    const uint8_t* p = take(1);
    return p ? *p : missing;
}

int32_t OperandReader::i32(int32_t missing) {
    const uint8_t* p = take(4);
    return p ? static_cast<int32_t>(readLE32(p)) : missing;
}

int64_t OperandReader::i64(int64_t missing) {
    if (const uint8_t* p = take(8)) return static_cast<int64_t>(readLE32(p) | static_cast<uint64_t>(readLE32(p + 4)) << 32);
    const uint8_t* p = take(4);
    if (!p) return missing;
    uint64_t v = readLE32(p);
    for (int i = 0; i < 4; ++i)
        if (const uint8_t* more = take(1)) v |= static_cast<uint64_t>(*more) << (32 + 8 * i);
    return static_cast<int64_t>(v);
}

int32_t OperandReader::label(int32_t missing) { return i32(missing); }

float OperandReader::f32(float missing) {
    const uint8_t* p = take(4);
    return p ? std::bit_cast<float>(readLE32(p)) : missing;
}

float OperandReader::f32OrMissing(float missing) {
    const uint8_t* p = take(4);
    const float v = p ? std::bit_cast<float>(readLE32(p)) : missing;
    if (p && v == -32768.0f) {  // the exes compare with 0x1404a5a3c / 0x1405187cc
        present_ = false;
        return missing;
    }
    return v;
}

float OperandReader::half(float missing) {
    const uint8_t* p = take(2);
    return halfToFloat(p ? readLE16(p) : floatToHalf(missing));
}

bool OperandReader::bit() {
    present_ = pos_ < data_.size();
    if (!present_) return false;
    if (bits_ == 0) last_ = pos_;
    const bool on = (data_[pos_] >> bits_ & 1) != 0;
    if (++bits_ > 7) {
        bits_ = 0;
        ++pos_;
    }
    return on;
}

// `count` > 0: that many UTF-16 characters; < 0: that many bytes of UTF-8; and a NUL behind them. The exes don't test
// whether the text ends inside the instruction (it does in every script); here it is cut there.
ScriptText OperandReader::countedText(int32_t count) {
    ScriptText out;
    out.utf16 = count > 0;
    if (count == 0 || pos_ >= data_.size()) return out;
    const size_t bytes = count > 0 ? static_cast<size_t>(count) * 2 : static_cast<size_t>(-count);
    const size_t left = data_.size() - pos_;
    out.bytes = data_.subspan(pos_, std::min(bytes, left));
    if (out.utf16 && (out.bytes.size() & 1)) out.bytes = out.bytes.first(out.bytes.size() - 1);
    pos_ += std::min(bytes + (count > 0 ? 2 : 1), left);
    return out;
}

ScriptText OperandReader::text() {
    begin();
    // 0x1401af550: `cursor + 2 < end`, so the two bytes of an empty text at the very end stay unread.
    present_ = pos_ + 2 < data_.size();
    if (!present_) return {};
    const int32_t count = static_cast<int16_t>(readLE16(&data_[pos_]));
    pos_ += 2;
    return countedText(count);
}

ScriptText OperandReader::textToExpand() {
    // The exe takes the length without a test for the end and then reads up to the NUL.
    const uint8_t* p = take(2);
    if (!p) return {};
    const int32_t count = static_cast<int16_t>(readLE16(p));
    if (count == 0) return {};
    const size_t start = last_;
    const ScriptText out = count > 0 ? utf16Text() : utf8Text();
    last_ = start;
    present_ = true;
    return out;
}

ScriptText OperandReader::utf16Text() {
    begin();
    ScriptText out;
    out.utf16 = true;
    present_ = pos_ < data_.size();
    if (!present_) return out;
    size_t to = pos_;
    while (to + 2 <= data_.size() && readLE16(&data_[to]) != 0) to += 2;
    // Without a NUL before the end the exe takes the last character for it (0x1401af258).
    if (to + 2 > data_.size()) {
        out.bytes = data_.subspan(pos_, to - pos_ >= 2 ? to - pos_ - 2 : 0);
        pos_ = data_.size();
        return out;
    }
    out.bytes = data_.subspan(pos_, to - pos_);
    pos_ = to + 2;
    return out;
}

ScriptText OperandReader::utf8Text() {
    begin();
    ScriptText out;
    present_ = pos_ < data_.size();
    if (!present_) return out;
    size_t to = pos_;
    while (to < data_.size() && data_[to] != 0) ++to;  // the exe looks past the end for the NUL
    out.bytes = data_.subspan(pos_, to - pos_);
    pos_ = std::min(to + 1, data_.size());
    return out;
}

ScriptExpression OperandReader::expression() {
    ScriptExpression e;
    const uint8_t* p = take(2);
    if (!p) return e;
    const int32_t count = static_cast<int16_t>(readLE16(p));
    present_ = count != 0;
    if (count == 0) return e;
    const size_t start = last_;
    if (dialect_->numbersInExpressions && count > 0) {
        // CARTAGRA.exe 0x14020ea60: the marks of the numbers. A missing one is 0; any other mark gives the default.
        e.kind = ScriptExpression::Kind::Number;
        switch (count) {
            case 0x7FFE: e.number = i16(); break;
            case 0x7FFD: e.number = i32(); break;
            case 0x7FFC: e.number = static_cast<int32_t>(f32()); break;
            default: e.kind = ScriptExpression::Kind::Missing; break;
        }
        last_ = start;
        present_ = e.kind != ScriptExpression::Kind::Missing;
        return e;
    }
    e.text = countedText(count);
    if (!e.text.empty()) e.kind = ScriptExpression::Kind::Text;
    present_ = !e.text.empty();
    return e;
}

MessageMarks OperandReader::messageMarks() {
    begin();
    MessageMarks m;
    present_ = pos_ < data_.size() && data_[pos_] != 0;  // a zero byte is not consumed
    if (!present_) return m;
    m.undo = bit();
    m.wait = bit();
    m.cont = bit();
    m.finish = bit();
    m.log = bit();
    return m;
}

ByteSpan OperandReader::rest() {
    begin();
    present_ = pos_ < data_.size();
    if (!present_) return {};
    const ByteSpan out = data_.subspan(pos_);
    pos_ = data_.size();
    return out;
}

float halfToFloat(uint16_t half) {
    const uint32_t sign = half & 0x8000u;
    uint32_t v = half ^ sign;
    if (v > 0x3FF) v += 0x1C000;
    if (v > 0x23BFF) v += 0x1C000;
    const uint32_t bits = v < 0x400 ? std::bit_cast<uint32_t>(static_cast<float>(v) * 0x1p-24f) : v << 13;
    return std::bit_cast<float>(bits | sign << 16);
}

uint16_t floatToHalf(float value) {
    if (value == 0.0f) return 0;  // -0 too
    const uint32_t bits = std::bit_cast<uint32_t>(value), sign = bits & 0x80000000u;
    int32_t v = static_cast<int32_t>(bits ^ sign);
    if (v < 0x38800000) v = static_cast<int32_t>(std::bit_cast<float>(v) * 0x1p37f);
    if (v > 0x477FE000 && v < 0x7F800000) v = 0x7F800000;  // too large: infinity
    if (v > 0x7F800000 && v < 0x7F802000) v = 0x7F802000;  // a NaN stays one
    uint32_t h = static_cast<uint32_t>(v) >> 13;
    if (h > 0x23BFF) h -= 0x1C000;
    if (h > 0x3FF) h += 0x4000;
    return static_cast<uint16_t>(h | sign >> 16);
}

// ---- the layouts

namespace {

class Lister {
public:
    Lister(ByteSpan operands, const ScriptDialect& dialect, DecodedOperands& out) : r(operands, dialect), out_(out) {}

    int32_t i16(const char* name, int32_t missing = 0) { return add(OperandType::Int16, name, r.i16(missing)); }
    int32_t u16(const char* name) { return add(OperandType::UInt16, name, r.u16()); }
    int32_t s8(const char* name, int32_t missing = 0) { return add(OperandType::Int8, name, r.s8(missing)); }
    int32_t u8(const char* name) { return add(OperandType::UInt8, name, r.u8()); }
    int32_t i32(const char* name, int32_t missing = 0) { return add(OperandType::Int32, name, r.i32(missing)); }
    void i64(const char* name) {
        const int64_t v = r.i64();
        add(OperandType::Int64, name, static_cast<int32_t>(v));
        out_.list.back().wide = v;
    }
    int32_t label(const char* name, int32_t missing = 0) { return add(OperandType::Label, name, r.label(missing)); }
    int32_t task(const char* name) { return add(OperandType::Task, name, r.i16()); }
    void f32(const char* name, float missing = 0.0f) { addFloat(OperandType::Float, name, r.f32(missing)); }
    void f32OrMissing(const char* name, float missing = 0.0f) { addFloat(OperandType::FloatOrMissing, name, r.f32OrMissing(missing)); }
    void half(const char* name, float missing = 0.0f) { addFloat(OperandType::Half, name, r.half(missing)); }
    void text(const char* name) { addText(OperandType::Text, name, r.text()); }
    void textToExpand(const char* name) { addText(OperandType::TextToExpand, name, r.textToExpand()); }
    void utf16Text(const char* name) { addText(OperandType::Utf16Text, name, r.utf16Text()); }
    void utf8Text(const char* name) { addText(OperandType::Utf8Text, name, r.utf8Text()); }
    void expression(const char* name, int32_t missing = 0) {
        const ScriptExpression e = r.expression();
        add(OperandType::Expression, name, e.kind == ScriptExpression::Kind::Number ? e.number : missing);
        out_.list.back().text = e.text;
    }
    void marks(const char* name) {
        const MessageMarks m = r.messageMarks();
        add(OperandType::Marks, name, (m.undo ? 1 : 0) | (m.wait ? 2 : 0) | (m.cont ? 4 : 0) | (m.finish ? 8 : 0) | (m.log ? 16 : 0));
    }
    void rest(const char* name) {
        const ByteSpan bytes = r.rest();
        add(OperandType::Rest, name, 0);
        out_.list.back().rest = bytes;
    }

    // The last operand's default is something the engine has at the moment the command runs.
    void orNow() {
        if (!out_.list.back().present) out_.list.back().dependsOnState = true;
    }
    bool atEnd() const { return r.atEnd(); }

    // The variable a command works on: its number, or minus a base that an expression's value is added to.
    void variable() {
        if (i16("variable") < 0) expression("variable index");
    }
    // The picture a command works on: group and index (a negative group: one of 32 layers).
    void picture() {
        s8("group");
        s8("index");
    }

    OperandReader r;

private:
    int32_t add(OperandType type, const char* name, int32_t value) {
        Operand o;
        o.type = type;
        o.name = name;
        o.present = r.present();
        o.offset = static_cast<uint32_t>(r.lastOffset());
        o.value = value;
        out_.list.push_back(o);
        return value;
    }
    void addFloat(OperandType type, const char* name, float value) {
        add(type, name, 0);
        out_.list.back().number = value;
    }
    void addText(OperandType type, const char* name, ScriptText value) {
        add(type, name, 0);
        out_.list.back().text = value;
    }

    DecodedOperands& out_;
};

}  // namespace

// Kanon.exe 0x14018b810 (0-35, 125, 126) and 0x14018de40 (the rest) with the functions they call, CARTAGRA.exe
// 0x1401ec030 and 0x1401ee3f0. Commands that read nothing are listed at the end.
DecodedOperands decodeOperands(const ScriptInstruction& in, const ScriptDialect& d) {
    DecodedOperands out;
    Lister l(in.operands, d, out);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const auto many = [&](int32_t count, auto&& one) {
        for (int32_t i = 0; i < count; ++i) one();
    };

    const Op op = d.op(in.command);
    switch (op) {
        // ---- variables and the way through the script
        case Op::EQU: case Op::ADD: case Op::SUB: case Op::AND: case Op::OR:
            l.variable();
            l.expression("value");
            l.i16("variable offset");
            break;
        case Op::EQUN:
            l.variable();
            l.i16("value");
            l.i16("variable offset");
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
        case Op::VARSTR: {
            const int32_t string = l.i16("string variable");
            const int32_t kind = l.i16("kind");
            if (d.stringsByScript) {
                // CARTAGRA.exe: a string variable (up to 100) takes one number for all languages.
                if (kind == 0 && string <= 100) l.i16("string", -1);
                else if (kind == 0) many(d.languages, [&] { l.i16("string"); });
                else if (kind == 1 && string > 100) many(d.languages, [&] { l.utf16Text("text"); });
                else if (kind == 2) l.i16("from string variable");
            } else {
                if (kind == 0) many(d.languages, [&] { l.i16("string", string <= 100 ? -1 : 0); });
                else if (kind == 1 && string > 100) many(d.languages, [&] { l.utf16Text("text"); });
                else if (kind == 2) many(d.languages, [&] { l.i16("from string variable"); });
            }
            break;
        }
        case Op::VARSTR_ADD: {
            if (l.i16("string variable") <= 100) {  // only the scripts' own strings can grow
                l.i16("kind");
                break;
            }
            const int32_t kind = l.i16("kind");
            if (kind == 0) many(d.languages, [&] { l.i16("string"); });
            else if (kind == 1) many(d.languages, [&] { l.utf16Text("text"); });
            else if (kind == 2 && !d.stringsByScript) many(d.languages, [&] { l.i16("from string variable"); });
            break;
        }
        case Op::SET:
            l.variable();
            while (!l.atEnd()) l.u8("value");
            break;
        case Op::FLAGCLR:
            l.i16("from");
            l.i16("to");
            l.i16("value");
            break;
        case Op::GOTO:
            l.label("label");
            break;
        case Op::ONGOTO:
            // The command reads as many pairs as the index says; the others have no meaning.
            l.expression("index");
            while (!l.atEnd()) {
                const size_t before = l.r.position();
                l.textToExpand("script");
                l.label("label", -1);
                if (l.r.position() == before) break;
            }
            break;
        case Op::GOSUB:
            l.i16("call id");
            l.label("label");
            break;
        case Op::IFY: case Op::IFN:
            l.expression("condition");
            l.label("label");  // read only when the jump is taken
            break;
        case Op::JUMP:
            l.textToExpand("script");
            l.label("label");
            break;
        case Op::FARCALL:
            l.i16("call id");
            l.textToExpand("script");
            l.label("label");
            for (int i = 0; i < d.farCallParameters && !l.atEnd(); ++i) l.expression("parameter", kNone);
            break;
        case Op::JUMPPOINT:
            l.i16("kind");  // the main context only
            break;
        case Op::TASKSCRVAR:
            l.utf8Text("task");
            l.s8("action");
            l.textToExpand("script");
            break;
        case Op::VARSTR_SET:
            if (d.stringsByScript) {
                l.textToExpand("script");
                l.i16("string");
                many(3, [&] { l.text("text"); });
            } else {
                l.i16("string");
                l.text("text");
            }
            break;
        case Op::VARSTR_ALLOC:
            l.i16("string variable");
            many(d.languages, [&] { l.i16("size"); });
            break;
        case Op::ARFLAGSET:
            if (l.i16("script") > 0) many(4, [&] { l.i16("texts"); });
            else l.i16("all flags");
            break;
        case Op::COLORBG_SET:
            l.u16("picture");
            l.u8("alpha");
            l.u8("red");
            l.u8("green");
            l.u8("blue");
            l.i16("width");
            l.i16("height");
            break;
        case Op::SPLINE_SET: case Op::SHAKELIST_SET:
            l.i16("number");
            l.rest("data");
            break;
        case Op::SCISSOR_TRIANGLELIST_SET: {
            l.i16("number");
            const int32_t count = l.i16("triangles");
            for (int32_t i = 0; i < count * 3 && !l.atEnd(); ++i) {
                l.i16("x");
                l.i16("y");
            }
            break;
        }
        case Op::PRINTF:
            l.i16("everywhere");
            l.utf16Text("format");
            while (!l.atEnd()) {  // as many as the format asks for
                const size_t before = l.r.position();
                l.expression("value");
                if (l.r.position() == before) break;
            }
            break;
        case Op::DIALOG:
            l.i16("unused");
            l.i16("kind");
            l.text("text");
            break;

        // ---- text
        case Op::MESSAGE:
            l.u16("voice");
            many(d.languages, [&] { l.text("text"); });
            l.marks("marks");
            l.i32("line id");  // the makers' number of the line, times 10; only their debug display shows it
            break;
        case Op::MESSAGE_WAIT:
            l.i16("count");
            l.i16("kind");
            break;
        case Op::SELECT:
            l.i16("answer variable");
            l.i16("choice number");  // the place of its read flags
            l.i16("id");
            l.u16("first text number");
            many(d.languages, [&] { l.text("items"); });
            l.i16("unused");  // kept, but nothing reads it
            l.i16("count");
            break;
        case Op::CLOSE_WINDOW:
            l.i16("frames", 20);
            l.s8("kind");
            break;
        case Op::FADE_WINDOW:
            l.i16("target");
            l.i16("frames");
            break;
        case Op::LOG_BEGIN: {
            l.s8("kind");
            const int32_t voice = l.u16("voice");
            many(voice != 0 ? d.languages : 3, [&] { l.text("text"); });
            l.marks("marks");
            break;
        }
        case Op::LOG_END:
            l.i16("mode");
            l.i16("shortest time");    // the times are in ms
            l.i16("time per letter");
            l.i16("time after");
            break;
        case Op::VOICE:
            if (l.u16("voice") == 0) l.i16("minutes");
            break;
        case Op::WAIT_COUNT:
            l.i16("count");
            l.i16("mode");
            break;
        case Op::WAIT_TIME:
            l.i32("count");
            l.s8("mode", -1);
            break;
        case Op::COUNTER_WAIT:
            l.i16("on");
            l.i16("frames");
            break;
        // LOOPERS.exe's two. Fitted: the times are milliseconds since COUNTER_SET, whose four bytes are 0 in its scripts,
        // as is the second number here.
        case Op::OWN_COUNTER_WAIT:
            l.i16("time");
            l.i16("mode");
            break;
        case Op::COUNTER_SET:
            l.i16("time");
            l.i16("mode");
            break;
        case Op::FFSTOP:
            l.s8("mode");
            break;

        // ---- the screen
        case Op::INIT:
            l.s8("group", kNone);
            l.s8("index", -1);
            break;
        case Op::STOP:
            l.picture();
            l.s8("kind");
            break;
        case Op::IMAGELOAD:
            l.picture();
            l.u16("picture");
            l.s8("layer");
            l.s8("flip");
            l.f32OrMissing("x", -32768.0f);
            l.f32OrMissing("y", -32768.0f);
            l.i16("priority");
            l.s8("keep");
            break;
        case Op::IMAGEUPDATE:
            l.picture();
            l.u16("picture");
            l.s8("layer");
            l.orNow();
            l.s8("flip");
            l.orNow();
            if (d.updateKeepsPlace) {
                l.f32OrMissing("x", nan);
                l.f32OrMissing("y", nan);
            } else {
                l.f32("x", nan);  // the command itself takes -32768 for "not given"
                l.f32("y", nan);
            }
            l.i16("priority");
            l.orNow();
            l.s8("only if loaded");
            break;
        case Op::MOVE:
            l.picture();
            l.s8("slot");
            if (d.wideMoveWay) l.i16("way");
            else l.s8("way");
            l.u16("frames");
            l.f32OrMissing("x");
            l.orNow();
            l.f32OrMissing("y");
            l.orNow();
            l.i16("delay");
            break;
        case Op::MOVE_SKIP:
            l.picture();
            if (!d.moveSkipRunsOn) break;
            [[fallthrough]];
        case Op::ARC: case Op::MCARC:
            l.picture();
            l.u16("frames");
            l.i16("from angle");
            l.i16("to angle");
            l.f32("x radius");
            l.f32("y radius");
            l.i16(op == Op::MCARC ? "pause" : "mode");
            break;
        case Op::ROT:
            l.picture();
            l.u16("frames");
            for (const char* name : {"x angle", "y angle", "z angle"}) l.i16(name);
            break;
        case Op::PEND:
            l.picture();
            l.u16("frames");
            for (const char* name : {"count", "x angle", "y angle", "z angle", "keep when skipping"}) l.i16(name);
            break;
        case Op::FADE:
            l.picture();
            l.u8("alpha");
            l.u16("frames");
            l.s8("keep when skipping");
            l.s8("turns");
            l.i16("delay");
            l.s8("drop");
            l.s8("easing");
            break;
        case Op::SCALE:
            l.picture();
            l.u16("frames");
            l.f32("x scale", 1.0f);
            l.f32("y scale", 1.0f);
            l.s8("there and back");
            l.s8("mode");
            l.i16("centre x");
            l.i16("centre y");
            l.i16("delay");
            l.s8("easing");
            l.s8("live");
            l.s8("centre mode", kNone);
            break;
        case Op::SHAKE:
            l.picture();
            l.u16("frames");
            for (const char* name : {"swings", "x amount", "y amount"}) l.i16(name);
            l.s8("now");
            l.half("vibration");
            l.s8("wave", 1);
            l.i16("delay");
            l.s8("slot", -1);
            l.s8("wait");
            break;
        case Op::SHAKELIST:
            l.picture();
            l.i16("on");
            l.i16("list");
            l.i16("vibration");
            break;
        case Op::BASE:
            l.picture();
            l.i16("x");
            l.i16("y");
            l.orNow();
            break;
        case Op::MCMOVE:
            l.picture();
            l.u16("frames");
            l.i16("pause");
            l.f32OrMissing("x");
            l.orNow();
            l.f32OrMissing("y");
            l.orNow();
            break;
        case Op::MCROT: case Op::DELAY: case Op::PRIORITY:
            l.picture();
            l.i16("value");
            break;
        case Op::MCSHAKE:
            l.picture();
            l.u16("frames");
            for (const char* name : {"swings", "x amount", "y amount", "pause"}) l.i16(name);
            l.half("vibration");
            l.s8("wave");
            break;
        case Op::MCFADE:
            l.picture();
            l.u16("frames");
            l.u8("from alpha");
            l.u8("to alpha");
            l.i16("pause");
            l.s8("while messages hold");
            break;
        case Op::WAIT:
            l.i16("frames", -1);
            l.i16("flags");
            l.s8("group", -1);
            l.s8("index", -1);
            break;
        case Op::WAIT_BSKIP:
            l.i16("count");
            l.i16("mode");
            break;
        case Op::DRAW: {
            const int32_t frames = l.u16("frames");
            l.i16("kind", -1);
            l.i16("parameter");
            if (frames == 0xFFFF) {
                l.s8("group", kNone);
                l.s8("index", kNone);
            }
            l.i16("first", -1);  // these three are read once the screen is free
            l.i16("second", -1);
            l.i16("go on", 1);
            break;
        }
        case Op::WIPE:
            l.i16("kind");
            l.i16("mask picture");
            l.u16("frames");
            l.i16("parameter");
            if (d.wipeEdge) l.i16("mask edge", -1);
            break;
        case Op::SCISSOR:
            l.picture();
            for (const char* name : {"x", "y", "width", "height", "frames"}) l.i16(name);
            break;
        case Op::RASTER:
            l.picture();
            for (const char* name : {"on", "amount", "wave length", "period"}) l.i16(name);
            break;
        case Op::TONE:
            l.picture();
            for (const char* name : {"red", "green", "blue"}) l.half(name);
            break;
        case Op::SCALECOSSIN:
            l.picture();
            l.i16("limit");
            l.s8("kept");
            l.s8("runs");
            for (const char* name : {"centre x", "centre y", "x from", "x to", "y from", "y to", "sine"}) l.i16(name);
            break;
        case Op::BMODE: case Op::DISP: case Op::EVSCROLL: case Op::NEGA: case Op::TONECURVE:
            l.picture();
            l.s8("value");
            break;
        case Op::SIZE:
            l.picture();
            l.i16("width");
            l.i16("height");
            l.orNow();
            break;
        case Op::SPLINE:
            l.picture();
            l.i16("loop");
            l.i16("spline");
            break;
        case Op::MASK:
            l.picture();
            l.s8("mask group", -1);
            l.s8("kind");
            break;
        case Op::FACE:
            l.u16("picture");
            break;
        case Op::SEPIA:
            l.picture();
            l.u8("value");
            break;
        case Op::SEPIA_COLOR:
            for (const char* name : {"red", "green", "blue"}) l.u8(name);
            for (const char* name : {"red offset", "green offset", "blue offset", "red gamma", "green gamma", "blue gamma"}) l.s8(name);
            break;
        case Op::CUSTOMMOVE:
            l.picture();
            l.i16("number");
            if (d.wideCustomMove) l.i64("data");
            else l.i32("data");
            l.s8("reset");
            l.s8("slot");
            break;
        case Op::SWAP:
            l.picture();
            l.s8("second group");
            l.s8("second index");
            break;
        case Op::ADDCOLOR: case Op::SUBCOLOR:
            l.picture();
            for (const char* name : {"red", "green", "blue"}) l.u8(name);
            break;
        case Op::SATURATION: case Op::CONTRAST:
            l.picture();
            l.half("value");
            break;
        case Op::UVWH:
            l.picture();
            for (const char* name : {"x", "y", "width", "height"}) {
                if (d.uvFloats) l.f32(name);
                else l.i16(name);
            }
            break;
        case Op::COLORLEVEL:
            l.picture();
            for (const char* name : {"amount", "red", "green", "blue"}) l.u8(name);
            break;
        case Op::QUAKE:
            l.picture();
            l.s8("kind");
            l.u16("frames");
            if (d.quakeFloats) l.f32("amount");
            else l.half("amount");
            for (const char* name : {"direction", "runs", "fading runs"}) l.s8(name);
            if (d.quakeFloats) {
                l.f32("vibration");
                l.s8("slot", -1);
            } else {
                l.half("vibration");
            }
            break;

        // ---- sound
        case Op::BGM:
            if (l.i32("music") == 0) {
                l.i16("frames");
                l.s8("kill");
            } else {
                l.i16("frames");
                l.s8("mode", 2);
                l.half("volume", 1.0f);
                l.s8("cross fade");
                l.i16("delay");
            }
            break;
        case Op::SE: {
            const int32_t channel = l.s8("channel", -1);
            const int32_t sound = l.i32("sound");
            const bool one = channel >= 0 && channel <= 23;
            if (sound == 0) {  // stops one channel or all
                l.i16("frames");
                l.s8("kill");
                l.s8("hard");
                if (one || d.stopAllDelay) l.i16("delay");
            } else if (one || (channel < 0 && sound > 0)) {
                l.s8("mode");
                l.half("volume", -1.0f);
                l.s8("pan");
                l.i16("fade in");
                l.half("gain");
                l.i16("start");
                l.i16("delay");
                l.i16("end");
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
        case Op::SE_WAIT_COUNT:
            l.s8("channel");
            l.i16("count");
            break;
        case Op::SE_WAIT_FADE:
            l.s8("channel");
            break;
        case Op::VOLUME:
            l.s8("kind");
            l.s8("channel");
            l.half("volume");
            l.u16("frames");
            l.u16("delay");
            break;
        case Op::MOVIE:
            l.textToExpand("movie");
            l.s8("sound goes on");  // 1: it does; 0: the music stops, voices are cut; else: the music stops, voices fade
            l.s8("kind", 3);        // when it can be skipped
            l.u16("picture");       // on show afterwards
            l.half("volume", 1.0f);
            l.i16("fade frames", -1);
            l.i16("unused");
            l.i32("first sound");
            l.i32("second sound");
            break;

        // ---- the rest
        case Op::SETCGFLAG:
            l.i16("picture");
            l.s8("on", 1);
            break;
        case Op::EX:
            l.i16("code");
            l.rest("data");
            break;
        case Op::TROPHY:
            l.i16("trophy");
            break;
        case Op::SETBGMFLAG:
            l.i32("music");
            l.s8("on", 1);
            break;
        case Op::TASK:
            l.task("task");
            l.rest("data");
            break;
        case Op::VIB_PLAY:
            l.f32("strength");
            l.i16("frames");
            many(d.vibrationMore ? 4 : 3, [&] { l.i16("unused"); });
            break;
        case Op::CHAR_VOLUME:
            l.i16("set");
            break;
        case Op::SCENE_REPLAY_END:
            if (d.replayEndGroups) {
                while (l.r.position() + 2 <= in.operands.size()) l.i16("flag group", kNone);
            }
            break;
        case Op::TEXTURE_PREFETCH: {
            l.i16("keep drawing");  // while the pictures are being loaded
            const int32_t count = l.i16("count");
            for (int32_t i = 0; i < count && !l.atEnd(); ++i) l.u16("picture");
            break;
        }
        case Op::CLOSE_PRELOAD_FILE: {
            const int32_t kind = l.i16("kind");
            const int32_t count = l.i16("count");
            for (int32_t i = 0; i < count && !l.atEnd(); ++i) {
                if (kind == 1) l.i32("sound");
                else l.u16("picture");
            }
            break;
        }
        case Op::CLEAR_UNDO_INFO:
            l.picture();
            break;

        // ---- nothing is read
        case Op::RETURN: case Op::FARRETURN: case Op::END: case Op::STARTUP_BETGIN: case Op::STARTUP_END:
        case Op::MESSAGE_CLEAR: case Op::MESSAGE_AR_SET: case Op::HAIKEI_SET: case Op::LOG_BREAK: case Op::VOICE_STOP:
        case Op::WAIT_TEXTFEED: case Op::SKIP_SCOPE_BEGIN: case Op::SKIP_SCOPE_END: case Op::BGM_WAIT_START:
        case Op::BGM_WAIT_FADE: case Op::BGM_PUSH: case Op::BGM_POP: case Op::BGM_ASYNC_FADE_STOP: case Op::VIB_FILE:
        case Op::VIB_STOP: case Op::SAVE_THUMBNAIL:
            break;
        // ---- in the table, but no code for them
        case Op::EQUV: case Op::FRAMEON: case Op::FRAMEOFF: case Op::FW: case Op::BACKJUMP_LOG_RESTORE_POINT:
        default:
            out.known = in.command == ScriptInstruction::kEnd;
            break;
    }
    out.consumed = l.r.position();
    return out;
}

std::string describe(const ScriptInstruction& in, const ScriptDialect& dialect, const CommandNames* names) {
    std::string out = names ? names->of(in.command) : std::string(commandName(dialect.op(in.command)));
    if (out.empty()) out = in.command < 0 ? "(end)" : "command " + std::to_string(in.command);
    const DecodedOperands d = decodeOperands(in, dialect);
    char buffer[64];
    for (const Operand& o : d.list) {
        out += out.back() == ',' || &o != d.list.data() ? ", " : " ";
        if (!o.present) out += "~";  // the default
        switch (o.type) {
            case OperandType::Float: case OperandType::FloatOrMissing: case OperandType::Half:
                std::snprintf(buffer, sizeof buffer, "%g", static_cast<double>(o.number));
                out += buffer;
                break;
            case OperandType::Text: case OperandType::TextToExpand: case OperandType::Utf16Text: case OperandType::Utf8Text:
                out += '"' + o.text.utf8() + '"';
                break;
            case OperandType::Expression:
                out += o.text.empty() ? std::to_string(o.value) : "[" + o.text.utf8() + "]";
                break;
            case OperandType::Rest:
                for (const uint8_t b : o.rest) {
                    std::snprintf(buffer, sizeof buffer, "%02x", b);
                    out += buffer;
                }
                break;
            default:
                out += std::to_string(o.value);
                break;
        }
    }
    return out;
}

}  // namespace nyan::luca
