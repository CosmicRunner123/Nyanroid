#include "nyan/luca/script_vars.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>

namespace nyan::luca {

namespace {

// The first number of a variable's kind, and its place in there. Division toward zero as in the exe: the numbers just
// below 0 count as places below 0 of the first kind.
struct Place {
    int32_t kind;
    int32_t index;
};
Place placeOf(int32_t number) {
    const int32_t kind = number / 2000 * 2000 + 1;
    return {kind, number - kind};
}

// Arrays of 1, 2 or 4 bits per variable, the lowest bits first. A place below 0 reads as 0 and swallows what is written
// (Kanon.exe 0x140106be0, 0x140106b20). That matters: number 0 is such a place, and scripts use it.
int32_t getBits(const Bytes& data, int32_t index, int width) {
    int32_t out = 0;
    for (int i = 0; i < width; ++i) {
        const int64_t bit = static_cast<int64_t>(index) * width + i;
        if (bit < 0 || static_cast<size_t>(bit >> 3) >= data.size()) continue;
        out |= (data[static_cast<size_t>(bit >> 3)] >> (bit & 7) & 1) << i;
    }
    return out;
}

void setBits(Bytes& data, int32_t index, int width, int32_t value) {
    for (int i = 0; i < width; ++i) {
        const int64_t bit = static_cast<int64_t>(index) * width + i;
        if (bit < 0 || static_cast<size_t>(bit >> 3) >= data.size()) continue;
        uint8_t& byte = data[static_cast<size_t>(bit >> 3)];
        const uint8_t mask = static_cast<uint8_t>(1u << (bit & 7));
        byte = static_cast<uint8_t>((byte & ~mask) | ((value >> i & 1) != 0 ? mask : 0));
    }
}

bool inside(int32_t index, int32_t count) { return index >= 0 && index < count; }
size_t sized(int32_t count) { return static_cast<size_t>(std::max(count, 0)); }

// Variable 30033 is the low half of the call depth, see VariableStore::callDepth.
constexpr int32_t kCallDepthPlace = 32;

// Kind 8001 counts its places in a ring of 4096 and has 1000 of them (Kanon.exe 0x1401055e0).
int32_t shortIndex(int32_t number) { return static_cast<int32_t>((static_cast<uint32_t>(number) + 0xBFu) & 0xFFFu); }

void putBlock(Bytes& out, const uint8_t* data, size_t size) {
    out.push_back(static_cast<uint8_t>(size));
    out.push_back(static_cast<uint8_t>(size >> 8));
    out.insert(out.end(), data, data + size);
}

template <typename T>
Bytes littleEndian(const std::vector<T>& values) {
    Bytes out;
    out.reserve(values.size() * sizeof(T));
    for (const T v : values) {
        for (size_t i = 0; i < sizeof(T); ++i) out.push_back(static_cast<uint8_t>(static_cast<uint32_t>(v) >> (8 * i)));
    }
    return out;
}

template <typename T>
void fromLittleEndian(ByteSpan data, std::vector<T>& values) {
    for (size_t n = 0; n < values.size(); ++n) {
        uint32_t v = 0;
        for (size_t i = 0; i < sizeof(T); ++i) {
            const size_t at = n * sizeof(T) + i;
            if (at < data.size()) v |= static_cast<uint32_t>(data[at]) << (8 * i);
        }
        values[n] = static_cast<T>(v);
    }
}

}  // namespace

VariableCounts VariableCounts::parse(ByteSpan file) {
    VariableCounts c;
    int32_t* const fields[24] = {
        &c.bytes, &c.shorts, &c.ints, &c.bits, &c.pairs, &c.nibbles, &c.systemBits, &c.systemBytes, &c.systemShorts,
        &c.systemInts, &c.parameters, &c.temporary, &c.gameValues, &c.engineBits, &c.engineBytes, &c.engineShorts,
        &c.stringVariables, &c.constantStrings, &c.ownStrings, &c.ownStringUnits, &c.pictureFlags, &c.musicFlags,
        &c.choiceFlags, &c.scriptFlags,
    };
    for (size_t i = 0; i < 24 && 2 * i + 2 <= file.size(); ++i) {
        *fields[i] = static_cast<int16_t>(readLE16(&file[2 * i]));
    }
    return c;
}

VariableCounts VariableCounts::parseLittleBusters(ByteSpan file) {
    VariableCounts c;
    int32_t* const fields[19] = {
        &c.bits, &c.pairs, &c.nibbles, &c.bytes, &c.shorts, &c.ints, &c.systemBits, &c.systemBytes, &c.systemShorts,
        &c.systemInts, &c.parameters, &c.temporary, &c.engineBits, &c.engineBytes /* the 16-bit ones, see below */,
        &c.constantStrings, &c.pictureFlags, &c.musicFlags, &c.choiceFlags, &c.scriptFlags,
    };
    for (size_t i = 0; i < 19 && 2 * i + 2 <= file.size(); ++i) *fields[i] = static_cast<int16_t>(readLE16(&file[2 * i]));
    c.engineShorts = std::exchange(c.engineBytes, 0);
    c.stringVariables = 8;  // 0 to 7, in the code (0x4894a0, case 11)
    c.rules = VariableRules::littleBusters();
    return c;
}

VariableCounts VariableCounts::parseFor(LucaGame game, ByteSpan file) {
    if (game == LucaGame::LittleBusters) return parseLittleBusters(file);
    VariableCounts c = parse(file);
    if (game == LucaGame::KousaiToshi) c.rules = VariableRules::kousaiToshi();
    return c;
}

VariableRules::Renamed VariableRules::engine(EngineVar variable) const {
    if (engineVariables == nullptr) return {variable.number, variable.number};
    for (size_t i = 0; i < engineVariableCount; ++i)
        if (engineVariables[i].variable == variable.number) return engineVariables[i];
    return {variable.number, restKeepsNumbers ? variable.number : 0, 0};
}

// KOUSAI_TOSHI.exe has one more in the middle, 26037 (kVarWindowStaysOpenToo, 0x140204d90); what CARTAGRA.exe has from there on is
// one further: each is read where the other exe reads its own.
VariableRules VariableRules::kousaiToshi() {
    static constexpr Renamed kNumbers[] = {
        {26037, 26038}, {26038, 26039}, {26039, 26040}, {26040, 26041}, {26041, 26042}, {26042, 26043},
        {26043, 26044}, {26044, 26045}, {26045, 26046}, {26046, 26047}, {26047, 26048},
        {kVarWindowStaysOpenToo.number, 26037},
    };
    VariableRules r;
    r.engineVariables = kNumbers;
    r.engineVariableCount = std::size(kNumbers);
    r.restKeepsNumbers = true;
    return r;
}

VariableRules VariableRules::littleBusters() {
    // By what the code does with each of them (LITBUS_WIN32.exe; where it is read stands behind). It also has 26009 (the sign at a
    // text's end stands at the left, 0x4ad4d0), 28013 (only ever set to 0, 0x4ba4f0) and 28014 on (a list of keywords,
    // 0x52fe60), which the newer exes don't have.
    static constexpr Renamed kNumbers[] = {
        {26002, 26001},  // a message ends by itself (0x4aa350)
        {26003, 26002},  // the main loop and the window look at it (0x507970, 0x4ad4d0)
        {26004, 26003},  // no typing (0x4aa350)
        {26005, 26004},  // quick saves are refused with a notice (0x4af890, 0x538670)
        {26007, 26005},  // no saving (0x4a9050, 0x546d70)
        {26008, 26006},  // nothing to go back to (0x42f070 ...)
        {26009, 26007},  // the looks ahead stop (0x4c11a0, 0x4c1310)
        {26011, 26011},  // the picture is not scrolled (0x4ce9e0)
        {26013, 26013},  // no skipping (0x42e960, 0x42eac0)
        {26021, 26008},  // a scene is only looked through (0x488fe0 ...)
        {30001, 0, 1280}, {30002, 0, 720},  // the size the scripts count in: 0x7bfde0, 0x7bfd90 and plain numbers
        {30004, 28001},  // how far a page's text is moved in (0x546dd0)
        {30009, 28002},  // a message block without a log
        {30010, 28003},  // the window stays closed (0x48a270)
        {30011, 28004}, {30012, 28005},  // every voice is replaced (0x48a270, 0x4887b0)
        {30013, 28006},  // the window opens in so many frames (0x4ae270)
        {30014, 28007},  // the gap between two voices (0x49c790)
        {30015, 28008}, {30016, 28009},  // line spacing by language (0x546dd0)
        {30020, 28010},  // typing speed of this message (0x4aa350)
        {30022, 28012},  // the next CG is not marked as seen (0x48dfa0, 0x4b6bf0)
    };
    VariableRules r;
    r.clamps = false;
    r.unsignedFrom = 6405, r.unsignedTo = 6450;
    r.olderEngineKinds = true;
    r.keepsTemporary = true;
    r.engineVariables = kNumbers;
    r.engineVariableCount = std::size(kNumbers);
    return r;
}

VariableStore::VariableStore(const VariableCounts& c) : counts_(c) {
    // The first three kinds have no test against the count when they are read or written, but room for all 2000 numbers.
    bits_.assign(2000 / 8, 0);
    pairs_.assign(2000 * 2 / 8, 0);
    nibbles_.assign(2000 * 4 / 8, 0);
    bytes_.assign(sized(c.bytes), 0);
    shorts_.assign(sized(std::min(c.shorts, 1000)), 0);
    ints_.assign(sized(c.ints), 0);
    systemBits.assign((sized(c.systemBits) + 7) / 8, 0);
    systemBytes.assign(sized(c.systemBytes), 0);
    systemShorts.assign(sized(c.systemShorts), 0);
    systemInts.assign(sized(c.systemInts), 0);
    parameters_.assign(sized(c.parameters) * kCallLevels, 0);
    temporary_.assign(sized(c.temporary), 0);
    engineBits_.assign((sized(c.engineBits) + 7) / 8, 0);
    engineBytes_.assign(sized(c.engineBytes), 0);
    engineShorts_.assign(sized(c.engineShorts), 0);
}

int32_t VariableStore::read(EngineVar variable) const {
    const VariableRules::Renamed v = counts_.rules.engine(variable);
    return v.number != 0 ? read(v.number) : v.value;
}

void VariableStore::write(EngineVar variable, int32_t value) {
    if (const int32_t number = counts_.rules.engine(variable).number; number != 0) write(number, value);
}

int32_t VariableStore::read(int32_t number) const {
    const auto [kind, i] = placeOf(number);
    const auto at = [&](const auto& values) { return static_cast<int32_t>(values[static_cast<size_t>(i)]); };
    switch (kind) {
        case 1: return getBits(bits_, i, 1);
        case 2001: return getBits(pairs_, i, counts_.pairs != 0 ? 2 : 1);
        case 4001: return getBits(nibbles_, i, counts_.nibbles != 0 ? 4 : 1);
        // Signed, unless a mark is set that no exe sets (Kanon.exe 0x1416406a9, 0x1416406aa).
        case 6001: {
            const int32_t v = inside(i, counts_.bytes) ? static_cast<int8_t>(bytes_[static_cast<size_t>(i)]) : 0;
            const bool plain = number >= counts_.rules.unsignedFrom && number <= counts_.rules.unsignedTo;
            return plain && v != -1 ? v & 0xFF : v;
        }
        case 8001: {
            const int32_t place = shortIndex(number);
            return static_cast<size_t>(place) < shorts_.size() ? static_cast<int16_t>(shorts_[static_cast<size_t>(place)]) : 0;
        }
        case 10001: return inside(i, counts_.ints) ? at(ints_) : 0;
        case 12001: return inside(i, counts_.systemBits) ? getBits(systemBits, i, 1) : 0;
        case 14001: return inside(i, counts_.systemBytes) ? at(systemBytes) : 0;
        case 16001: return inside(i, counts_.systemShorts) ? at(systemShorts) : 0;
        case 18001: return inside(i, counts_.systemInts) ? at(systemInts) : 0;
        case 20001:
            // The exe also wants the count of kind 22001 not to be 0 (a slip that no game shows).
            if (callDepth < 0 || callDepth >= kCallLevels || counts_.temporary == 0 || !inside(i, counts_.parameters)) return 0;
            return parameters_[static_cast<size_t>(i * kCallLevels + callDepth)];
        case 22001: return inside(i, counts_.temporary) ? at(temporary_) : 0;
        case 24001: return 0;
        case 26001: return inside(i, counts_.engineBits) ? getBits(engineBits_, i, 1) : 0;
        case 28001:
            if (counts_.rules.olderEngineKinds) return inside(i, counts_.engineShorts) ? at(engineShorts_) : 0;
            return inside(i, counts_.engineBytes) ? at(engineBytes_) : 0;
        case 30001:
            if (counts_.rules.olderEngineKinds) return -1;
            if (i == kCallDepthPlace && counts_.engineShorts > i) return callDepth & 0xFFFF;
            return inside(i, counts_.engineShorts) ? at(engineShorts_) : 0;
        default: return static_cast<int32_t>(0xFFFFFFFFu);
    }
}

void VariableStore::write(int32_t number, int32_t value) {
    const auto [kind, i] = placeOf(number);
    const int32_t v = counts_.rules.clamps ? std::min(std::max(value, minimum(number)), maximum(number)) : value;
    switch (kind) {
        case 1: setBits(bits_, i, 1, v != 0); break;
        case 2001: setBits(pairs_, i, counts_.pairs != 0 ? 2 : 1, v); break;
        case 4001: setBits(nibbles_, i, counts_.nibbles != 0 ? 4 : 1, v); break;
        case 6001: if (inside(i, counts_.bytes)) bytes_[static_cast<size_t>(i)] = static_cast<uint8_t>(v); break;
        case 8001: {
            const auto place = static_cast<size_t>(shortIndex(number));
            if (place < shorts_.size()) shorts_[place] = static_cast<uint16_t>(v);
            break;
        }
        case 10001: if (inside(i, counts_.ints)) ints_[static_cast<size_t>(i)] = v; break;
        case 12001: if (inside(i, counts_.systemBits)) setBits(systemBits, i, 1, v != 0); break;
        case 14001: if (inside(i, counts_.systemBytes)) systemBytes[static_cast<size_t>(i)] = static_cast<uint8_t>(v); break;
        case 16001: if (inside(i, counts_.systemShorts)) systemShorts[static_cast<size_t>(i)] = static_cast<uint16_t>(v); break;
        case 18001: if (inside(i, counts_.systemInts)) systemInts[static_cast<size_t>(i)] = v; break;
        case 20001:
            // Into this level of the call stack and all deeper ones.
            if (!inside(i, counts_.parameters)) break;
            for (int level = std::max(callDepth, 0); level < kCallLevels; ++level) {
                parameters_[static_cast<size_t>(i * kCallLevels + level)] = v;
            }
            break;
        case 22001: if (inside(i, counts_.temporary)) temporary_[static_cast<size_t>(i)] = v; break;
        case 26001: if (inside(i, counts_.engineBits)) setBits(engineBits_, i, 1, v); break;
        case 28001:
            if (counts_.rules.olderEngineKinds) {
                if (inside(i, counts_.engineShorts)) engineShorts_[static_cast<size_t>(i)] = static_cast<uint16_t>(v);
            } else if (inside(i, counts_.engineBytes)) {
                engineBytes_[static_cast<size_t>(i)] = static_cast<uint8_t>(v);
            }
            break;
        case 30001:
            if (counts_.rules.olderEngineKinds) break;
            if (!inside(i, counts_.engineShorts)) break;
            engineShorts_[static_cast<size_t>(i)] = static_cast<uint16_t>(v);
            if (i == kCallDepthPlace) callDepth = static_cast<int32_t>((static_cast<uint32_t>(callDepth) & 0xFFFF0000u) | (static_cast<uint32_t>(v) & 0xFFFFu));
            break;
        default: break;
    }
}

int32_t VariableStore::minimum(int32_t number) {
    switch (placeOf(number).kind) {
        case 1: case 2001: case 4001: case 12001: case 14001: case 16001: case 26001: return 0;
        case 6001: case 28001: return -128;
        case 8001: case 30001: return -32768;
        default: return std::numeric_limits<int32_t>::min();
    }
}

int32_t VariableStore::maximum(int32_t number) {
    switch (placeOf(number).kind) {
        case 1: case 12001: case 26001: return 1;
        case 2001: return 3;
        case 4001: return 7;  // though there is room for 15
        case 6001: return 127;
        case 8001: return 32767;
        case 14001: case 28001: return 255;
        case 16001: case 30001: return 65535;
        default: return std::numeric_limits<int32_t>::max();
    }
}

void VariableStore::clear() {
    for (Bytes* data : {&bits_, &pairs_, &nibbles_, &bytes_, &engineBits_, &engineBytes_}) std::fill(data->begin(), data->end(), 0);
    std::fill(shorts_.begin(), shorts_.end(), 0);
    std::fill(engineShorts_.begin(), engineShorts_.end(), 0);
    std::fill(ints_.begin(), ints_.end(), 0);
    if (!counts_.rules.keepsTemporary) std::fill(temporary_.begin(), temporary_.end(), 0);
    callDepth = 0;
}

void VariableStore::writeState(Bytes& out) const {
    const auto bits = [&](const Bytes& data, int32_t count, int perByte) {
        putBlock(out, data.data(), (sized(count) + static_cast<size_t>(perByte) - 1) / static_cast<size_t>(perByte));
    };
    std::vector<uint16_t> engine = engineShorts_;
    if (engine.size() > kCallDepthPlace) engine[kCallDepthPlace] = static_cast<uint16_t>(callDepth);
    const Bytes ints = littleEndian(ints_), shorts = littleEndian(shorts_), parameters = littleEndian(parameters_),
                engineShorts = littleEndian(engine);
    putBlock(out, ints.data(), ints.size());
    putBlock(out, shorts.data(), shorts.size());
    putBlock(out, bytes_.data(), bytes_.size());
    bits(nibbles_, counts_.nibbles, 2);
    bits(pairs_, counts_.pairs, 4);
    bits(bits_, counts_.bits, 8);
    putBlock(out, parameters.data(), parameters.size());
    bits(engineBits_, counts_.engineBits, 8);
    putBlock(out, engineBytes_.data(), engineBytes_.size());
    putBlock(out, engineShorts.data(), engineShorts.size());
}

void VariableStore::writeWholeState(Bytes& out) const {
    const auto block = [&](int32_t count, Bytes data, size_t room) {
        data.resize(count != 0 ? room : 0);
        putBlock(out, data.data(), data.size());
    };
    block(counts_.ints, littleEndian(ints_), 0x100);
    block(counts_.shorts, littleEndian(shorts_), 2000);
    block(counts_.bytes, bytes_, 2000);
    block(counts_.nibbles, nibbles_, 1000);
    block(counts_.pairs, pairs_, 500);
    block(counts_.bits, bits_, 250);
    block(counts_.parameters, littleEndian(parameters_), 0x400);
    block(counts_.engineBits, engineBits_, 4);
    block(counts_.engineShorts, littleEndian(engineShorts_), 0x40);
}

size_t VariableStore::readState(ByteSpan in, bool whole) {
    clear();
    size_t pos = 0;
    const auto block = [&]() -> ByteSpan {
        if (pos + 2 > in.size()) return {};
        const int32_t length = static_cast<int16_t>(readLE16(&in[pos]));
        pos += 2;
        if (length <= 0 || static_cast<size_t>(length) > in.size() - pos) return {};
        const ByteSpan data = in.subspan(pos, static_cast<size_t>(length));
        pos += data.size();
        return data;
    };
    // An empty block leaves the cleared values.
    const auto bytes = [&](Bytes& data) {
        const ByteSpan from = block();
        std::copy_n(from.begin(), std::min(from.size(), data.size()), data.begin());
    };
    const auto numbers = [&](auto& values) {
        const ByteSpan from = block();
        if (!from.empty()) fromLittleEndian(from, values);
    };
    numbers(ints_);
    numbers(shorts_);
    bytes(bytes_);
    bytes(nibbles_);
    bytes(pairs_);
    bytes(bits_);
    numbers(parameters_);
    bytes(engineBits_);
    if (!whole) bytes(engineBytes_);
    numbers(engineShorts_);
    return pos;
}

// ---- strings

void ScriptStrings::setConstant(int script, int32_t number, std::vector<std::u16string> texts) {
    const int32_t first = dialect_.stringsFromZero ? 0 : 201;
    if (number < first || number - first >= 10000) return;
    const size_t list = dialect_.stringsByScript ? static_cast<size_t>(std::max(script, 0)) : 0;
    if (constants_.size() <= list) constants_.resize(list + 1);
    if (dialect_.stringsByScript) {
        if (script > 0) constants_[list].push_back(std::move(texts));
        return;
    }
    const auto place = static_cast<size_t>(number - first);
    if (constants_[0].size() <= place) constants_[0].resize(place + 1);
    constants_[0][place] = std::move(texts);
}

const std::u16string& ScriptStrings::constant(int script, int32_t number, int language) const {
    static const std::u16string empty;
    const size_t list = dialect_.stringsByScript ? static_cast<size_t>(std::max(script, 0)) : 0;
    const int32_t first = dialect_.stringsFromZero ? 0 : 201;
    if (number < first || list >= constants_.size()) return empty;
    if (!dialect_.stringsByScript && number - first >= counts_.constantStrings) return empty;
    const auto place = static_cast<size_t>(number - first);
    if (place >= constants_[list].size()) return empty;
    const std::vector<std::u16string>& texts = constants_[list][place];
    if (texts.empty()) return empty;
    // Kanon.exe has one text per number: the variable holds another number for each language.
    return texts[std::min(texts.size() - 1, static_cast<size_t>(std::max(language, 0)))];
}

void ScriptStrings::allocate(int32_t variable, const std::vector<int32_t>& sizes) {
    if (variable <= 100 || variable - 101 >= counts_.ownStrings) return;
    const auto languages = static_cast<size_t>(dialect_.languages);
    if (rooms_.empty()) rooms_.resize(static_cast<size_t>(counts_.ownStrings) * languages);
    for (size_t i = 0; i < languages && i < sizes.size(); ++i) {
        Room& room = rooms_[static_cast<size_t>(variable - 101) * languages + i];
        if (room.size != 0) continue;
        room = {used_, sizes[i]};
        used_ += sizes[i] + (dialect_.stringsByScript ? 1 : 0);  // CARTAGRA.exe leaves room for the NUL
    }
}

const ScriptStrings::Room* ScriptStrings::room(int32_t variable, int language) const {
    if (variable <= 100 || variable - 101 >= counts_.ownStrings || language < 0 || language >= dialect_.languages) return nullptr;
    const size_t i = static_cast<size_t>(variable - 101) * static_cast<size_t>(dialect_.languages) + static_cast<size_t>(language);
    return i < rooms_.size() ? &rooms_[i] : nullptr;
}

size_t ScriptStrings::units() const { return static_cast<size_t>(std::max({counts_.ownStringUnits, used_, 0})) + 1; }

StringVariables::StringVariables(const ScriptStrings& strings) : strings_(&strings), units_(strings.units(), u'\0') {}

std::u16string StringVariables::get(int32_t variable, int language) const {
    if (!strings_ || language < 0 || language >= int(kMostLanguages)) return {};
    if (strings_->dialect().stringsFromZero) {
        // LITBUS_WIN32.exe 0x490cb0, for names. In the texts on show (0x490c70) 1 and 2 are no exception; those get 1 and 2 through
        // held().
        if (variable == 1 || variable == 2) return strings_->names[static_cast<size_t>(variable - 1)].at(static_cast<size_t>(language));
        return held(variable, language);
    }
    if (variable > 0 && variable <= strings_->counts().stringVariables) {
        if (variable == 2 || variable == 3) return strings_->names[static_cast<size_t>(variable - 2)].at(static_cast<size_t>(language));
        if (variable < kChoices) {
            const Choice& c = choice(variable);
            const int32_t number = c.numbers[strings_->dialect().stringsByScript ? 0 : static_cast<size_t>(language)];
            const std::u16string& text = strings_->constant(c.script, number, language);
            if (!text.empty()) return text;
        }
    }
    const ScriptStrings::Room* room = strings_->room(variable, language);
    if (!room || static_cast<size_t>(room->offset) >= units_.size()) return {};
    const auto from = static_cast<size_t>(room->offset);
    return units_.substr(from, units_.find(u'\0', from) - from);
}

const std::u16string& StringVariables::held(int32_t variable, int language) const {
    static const std::u16string empty;
    if (!strings_ || variable < 0 || variable >= strings_->counts().stringVariables || language < 0 || language >= int(kMostLanguages)) return empty;
    return strings_->constant(0, choice(variable).numbers[static_cast<size_t>(language)], language);
}

void StringVariables::set(int32_t variable, int language, std::u16string_view text) { put(variable, language, 0, text); }

void StringVariables::append(int32_t variable, int language, std::u16string_view text) {
    const ScriptStrings::Room* room = strings_ ? strings_->room(variable, language) : nullptr;
    if (!room) return;
    size_t length = 0;
    const auto offset = static_cast<size_t>(room->offset);
    while (length < static_cast<size_t>(room->size) && offset + length < units_.size() && units_[offset + length] != 0) ++length;
    put(variable, language, length, text);
}

void StringVariables::put(int32_t variable, int language, size_t from, std::u16string_view text) {
    const ScriptStrings::Room* room = strings_ ? strings_->room(variable, language) : nullptr;
    if (!room || room->size < 0) return;
    if (units_.size() < strings_->units()) units_.resize(strings_->units(), u'\0');
    size_t at = from;
    for (const char16_t c : text) {
        if (at >= static_cast<size_t>(room->size)) break;
        units_[static_cast<size_t>(room->offset) + at++] = c;
    }
    const size_t end = static_cast<size_t>(room->offset) + at;
    if (end < units_.size()) units_[end] = u'\0';
}

// ---- read flags

void ReadFlags::add(int script, const std::array<int32_t, 4>& counts) {
    if (script <= 0) return;
    if (records_.size() <= static_cast<size_t>(script)) records_.resize(static_cast<size_t>(script) + 1);
    Record& r = records_[static_cast<size_t>(script)];
    for (size_t i = 0; i < 4; ++i) {
        const int32_t rounded = (counts[i] + 7) / 8 * 8;
        r.start[i] = rounded != 0 ? total_ : -1;
        r.count[i] = counts[i];
        total_ += rounded;
    }
    flags.resize(sized(total_ + 7) / 8, 0);
}

void ReadFlags::setAll(bool read) { std::fill(flags.begin(), flags.end(), read ? 0xFF : 0x00); }

const ReadFlags::Record* ReadFlags::record(int script) const {
    return script > 0 && static_cast<size_t>(script) < records_.size() ? &records_[static_cast<size_t>(script)] : nullptr;
}

int32_t ReadFlags::bit(int script, int32_t textNumber) const {
    const Record* r = record(script);
    if (!r || textNumber < 0) return -1;
    const auto set = static_cast<size_t>(textNumber >> 14 & 3);
    const int32_t place = textNumber & 0x3FFF;
    return r->start[set] >= 0 && place < r->count[set] ? r->start[set] + place : -1;
}

bool ReadFlags::isRead(int script, int32_t textNumber) const {
    const int32_t i = bit(script, textNumber);
    return i < 0 || (flags[static_cast<size_t>(i >> 3)] >> (i & 7) & 1) != 0;
}

void ReadFlags::mark(int script, int32_t textNumber) {
    const int32_t i = bit(script, textNumber);
    if (i >= 0) flags[static_cast<size_t>(i >> 3)] |= static_cast<uint8_t>(1u << (i & 7));
}

}  // namespace nyan::luca
