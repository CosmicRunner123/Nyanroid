#include "nyan/cs2/kcs_code.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "nyan/common/zlib_util.hpp"

namespace nyan::cs2 {
namespace {

// Operands per opcode, as the kcs interpreter reads them; -1 for a
// byte that is no opcode (stepped over alone, as the disassembler does).
constexpr std::array<int8_t, 256> kOperands = [] {
    std::array<int8_t, 256> t{};
    t.fill(-1);
    for (int op = 0x01; op <= 0x24; ++op) t[op] = 2;  // arithmetic, comparisons, assignments
    t[0x00] = 0;
    t[0x08] = t[0x0c] = 1;                                          // not, lnot
    for (int op = 0x16; op <= 0x1a; ++op) t[op] = 1;                // inc, dec, inc2, dec2, neg
    for (int op = 0x25; op <= 0x29; ++op) t[op] = 1;                // push, pop, jz, jnz, jmp
    t[0x2a] = t[0x2b] = t[0x2c] = 2;                                // call, callidx, ret
    t[0x2d] = 0;                                                    // drop
    t[0x2e] = t[0x2f] = 1;                                          // pushaddr, pushref
    t[0x30] = 2;
    t[0x31] = t[0x32] = 1;                                          // alloc, free
    t[0x33] = 0;                                                    // switch
    t[0x34] = 2;                                                    // case
    t[0x35] = 3;                                                    // caserng
    for (int op = 0x36; op <= 0x3a; ++op) t[op] = 1;                // conversions
    t[0x3b] = t[0x3c] = 0;                                          // halt, clr
    t[0x3d] = 1;                                                    // local
    t[0x3e] = 2;                                                    // index
    t[0x41] = 2;                                                    // line
    t[0x42] = 1;
    t[0x43] = 2;                                                    // send
    t[0x44] = 1;                                                    // unsend
    return t;
}();

struct Instruction {
    uint8_t op;
    uint8_t type[3];
    int32_t value[3];
};

// The code's instructions in order (bytes that are no opcode skipped, as the disassembler does).
std::vector<Instruction> instructions(ByteSpan kcs) {
    std::vector<Instruction> out;
    if (kcs.size() < 0x34 || std::memcmp(kcs.data(), "KCS\0", 4) != 0) return out;
    const uint32_t codeAt = readLE32(kcs.data() + 4 + 2 * 4), codeSize = readLE32(kcs.data() + 4 + 3 * 4);
    if (codeAt < 0x34 || codeAt > kcs.size()) return out;
    Bytes code;
    try {
        code = zlibInflatePrefix(kcs.subspan(codeAt), codeSize);
    } catch (...) {
        return out;
    }
    for (size_t ip = 0; ip < code.size();) {
        const uint8_t op = code[ip];
        const int8_t args = kOperands[op];
        if (args < 0) {
            ++ip;
            continue;
        }
        if (ip + 1 + 5 * static_cast<size_t>(args) > code.size()) break;
        Instruction in{op, {}, {}};
        for (int a = 0; a < args && a < 3; ++a) {
            in.type[a] = code[ip + 1 + 5 * a];
            in.value[a] = static_cast<int32_t>(readLE32(&code[ip + 2 + 5 * a]));
        }
        out.push_back(in);
        ip += 1 + 5 * static_cast<size_t>(args);
    }
    return out;
}

// An operand that is a number in the code (neither the stack, 0x40, nor memory, 0x10).
bool immediate(const Instruction& in, int a) { return (in.type[a] & 0x50) == 0; }

// The script's string constants as (VM address, bytes): the data after the code starts with a table
// of (offset in the data, VM address) pairs, which ends where the first string begins. The
// addresses are small in a main.kcs (Nekopara's from 0xb8), large in an sscript.kcs.
std::vector<std::pair<int32_t, std::string>> stringConstants(ByteSpan kcs) {
    std::vector<std::pair<int32_t, std::string>> out;
    if (kcs.size() < 0x34 || std::memcmp(kcs.data(), "KCS\0", 4) != 0) return out;
    const uint32_t codeAt = readLE32(kcs.data() + 4 + 2 * 4), codeSize = readLE32(kcs.data() + 4 + 3 * 4);
    const uint32_t end = readLE32(kcs.data() + 4 + 9 * 4);
    if (codeAt < 0x34 || codeAt > kcs.size() || end < codeAt || end - codeAt < codeSize || end > 64u * 1024 * 1024) return out;
    try {
        const Bytes all = zlibInflatePrefix(kcs.subspan(codeAt), end - codeAt);
        if (all.size() < static_cast<size_t>(codeSize) + 8) return out;
        const uint8_t* data = all.data() + codeSize;
        const size_t size = all.size() - codeSize;
        const size_t table = std::min<size_t>(readLE32(data), size);
        for (size_t o = 0; o + 8 <= table; o += 8) {
            const uint32_t off = readLE32(data + o), vm = readLE32(data + o + 4);
            if (off >= size) break;
            const char* str = reinterpret_cast<const char*>(data + off);
            out.emplace_back(static_cast<int32_t>(vm), std::string(str, strnlen(str, size - off)));
        }
    } catch (...) {
        out.clear();
    }
    return out;
}

// The string constant a `push` pushes, null for anything else.
const std::string* pushedConstant(const std::vector<std::pair<int32_t, std::string>>& strings, const Instruction& in) {
    if (in.op != 0x25 || !immediate(in, 0)) return nullptr;
    for (const auto& [vm, text] : strings) {
        if (vm == in.value[0]) return &text;
    }
    return nullptr;
}

}  // namespace

size_t kcsNativeCallSites(ByteSpan kcs, int32_t native) {
    size_t n = 0;
    for (const Instruction& in : instructions(kcs)) n += in.op == 0x2b && in.value[0] == native;
    return n;
}

bool kcsHasString(ByteSpan kcs, std::string_view text) {
    if (kcs.size() < 0x34 || std::memcmp(kcs.data(), "KCS\0", 4) != 0) return false;
    const uint32_t codeAt = readLE32(kcs.data() + 4 + 2 * 4), codeSize = readLE32(kcs.data() + 4 + 3 * 4);
    const uint32_t end = readLE32(kcs.data() + 4 + 9 * 4);
    if (codeAt < 0x34 || codeAt > kcs.size() || end < codeAt || end - codeAt < codeSize || end > 64u * 1024 * 1024) return false;
    try {
        const Bytes all = zlibInflatePrefix(kcs.subspan(codeAt), end - codeAt);
        if (all.size() < codeSize) return false;
        const std::string_view data(reinterpret_cast<const char*>(all.data()) + codeSize, all.size() - codeSize);
        return data.find(std::string("\0", 1) + std::string(text) + std::string("\0", 1)) != std::string_view::npos;
    } catch (...) {
        return false;
    }
}

size_t kcsStringPushSites(ByteSpan kcs, std::string_view text) {
    if (kcs.size() < 0x34 || std::memcmp(kcs.data(), "KCS\0", 4) != 0) return 0;
    const uint32_t codeAt = readLE32(kcs.data() + 4 + 2 * 4), codeSize = readLE32(kcs.data() + 4 + 3 * 4);
    const uint32_t end = readLE32(kcs.data() + 4 + 9 * 4);
    if (codeAt < 0x34 || codeAt > kcs.size() || end < codeAt || end - codeAt < codeSize || end > 64u * 1024 * 1024) return 0;
    std::vector<int32_t> addresses;
    try {
        const Bytes all = zlibInflatePrefix(kcs.subspan(codeAt), end - codeAt);
        if (all.size() < codeSize) return 0;
        const uint8_t* data = all.data() + codeSize;
        const size_t size = all.size() - codeSize;
        // The data starts with a table of (offset in the data, VM address) pairs, one per string
        // constant; the code pushes the address.
        for (size_t o = 0; o + 8 <= size; o += 8) {
            const uint32_t off = readLE32(data + o), vm = readLE32(data + o + 4);
            if (off >= size || vm <= 0x10000 || vm >= 0x1000000) break;
            const char* str = reinterpret_cast<const char*>(data + off);
            const size_t len = strnlen(str, size - off);
            if (std::string_view(str, len) == text) addresses.push_back(static_cast<int32_t>(vm));
        }
    } catch (...) {
        return 0;
    }
    if (addresses.empty()) return 0;
    size_t n = 0;
    for (const Instruction& in : instructions(kcs)) {
        n += in.op == 0x25 && immediate(in, 0) && std::find(addresses.begin(), addresses.end(), in.value[0]) != addresses.end();
    }
    return n;
}

int32_t kcsMotionParameters(ByteSpan kcs) {
    const std::vector<Instruction> code = instructions(kcs);
    int32_t n = 0;
    for (size_t i = 0; i + 1 < code.size(); ++i) {
        const Instruction& mul = code[i];
        const Instruction& index = code[i + 1];
        if (mul.op == 0x03 && immediate(mul, 0) && immediate(mul, 1) && mul.value[0] == 4 && mul.value[1] >= 0 &&
            mul.value[1] < 64 && index.op == 0x3e && static_cast<uint32_t>(index.value[0]) == 0x8000009cu) {
            n = std::max(n, mul.value[1] + 1);
        }
    }
    return n;
}

size_t kcsCaseSites(ByteSpan kcs, int32_t value) {
    size_t n = 0;
    for (const Instruction& in : instructions(kcs)) n += in.op == 0x34 && immediate(in, 0) && in.value[0] == value;
    return n;
}

bool kcsSkipTestReadsAutoNumber(ByteSpan kcs) {
    const std::vector<Instruction> code = instructions(kcs);
    auto memory = [](const Instruction& in, int a) { return (in.type[a] & 0x50) == 0x10; };
    // `push 12`, `callidx 285`: is the Force Skip key (key action 12) held.
    auto keyAsk = [&](size_t i) {
        return code[i].op == 0x25 && immediate(code[i], 0) && code[i].value[0] == 12 && code[i + 1].op == 0x2b &&
               code[i + 1].value[0] == 285;
    };
    for (size_t i = 0; i + 4 < code.size(); ++i) {
        if (code[i].op != 0x33) continue;
        bool cases = code[i + 4].op != 0x34;
        for (int k = 0; k < 3; ++k) cases = cases && code[i + 1 + k].op == 0x34 && code[i + 1 + k].value[0] == k;
        if (!cases) continue;
        size_t end = i + 4, asks = 0, last = 0;
        for (; end + 1 < code.size() && !(code[end].op == 0x2c && code[end].value[0] == 0 && code[end].value[1] == 0); ++end) {
            if (keyAsk(end)) ++asks, last = end;
        }
        if (asks < 2) continue;  // another switch on 0 / 1 / 2
        for (size_t k = last + 2; k + 1 < end; ++k) {
            if (code[k].op == 0x0c && memory(code[k], 0) && code[k + 1].op == 0x0d && memory(code[k + 1], 0)) return true;
        }
        return false;
    }
    return false;
}

std::vector<std::pair<uint32_t, int32_t>> kcsGlobalStringReads(ByteSpan kcs) {
    // push <key>, local, push <size>, callidx 254 (the global record into a buffer), jz, push <var>,
    // local, callidx 276 (the buffer into the string variable).
    std::vector<std::pair<uint32_t, int32_t>> out;
    const std::vector<Instruction> code = instructions(kcs);
    for (size_t i = 7; i < code.size(); ++i) {
        const Instruction& set = code[i];
        if (set.op != 0x2b || set.value[0] != 276) continue;
        if (code[i - 1].op != 0x3d || code[i - 2].op != 0x25 || !immediate(code[i - 2], 0) || code[i - 3].op != 0x27 ||
            code[i - 4].op != 0x2b || code[i - 4].value[0] != 254 || code[i - 5].op != 0x25 || code[i - 6].op != 0x3d ||
            code[i - 7].op != 0x25 || !immediate(code[i - 7], 0)) {
            continue;
        }
        const uint32_t key = static_cast<uint32_t>(code[i - 7].value[0]);
        if ((key & 0xffffff00u) != 0x30000000u) continue;
        out.emplace_back(key, code[i - 2].value[0]);
    }
    return out;
}

std::optional<std::string> kcsChoiceSaveComment(ByteSpan sscript) {
    const auto strings = stringConstants(sscript);
    const std::vector<Instruction> code = instructions(sscript);
    auto stateIs = [&](size_t i, int32_t v) {
        return code[i].op == 0x13 && (code[i].type[0] & 0x50) == 0x10 && immediate(code[i], 1) && code[i].value[1] == v;
    };
    for (size_t i = 0; i + 2 < code.size(); ++i) {
        if (!stateIs(i, 15) || !stateIs(i + 1, 3) || code[i + 1].value[0] != code[i].value[0]) continue;
        // The two `lor`, the `jz`, the message buffer pushed, the text, `callidx 14`.
        for (size_t j = i + 3; j < code.size() && j < i + 12; ++j) {
            if (code[j].op != 0x2b || code[j].value[0] != 14) continue;
            if (const std::string* text = pushedConstant(strings, code[j - 1])) return *text;
            break;
        }
    }
    return std::nullopt;
}

std::optional<std::string> kcsStringSettingDefault(ByteSpan main, std::string_view path) {
    const auto strings = stringConstants(main);
    std::vector<int32_t> keys;
    for (const auto& [vm, text] : strings) {
        if (text == path) keys.push_back(vm);
    }
    if (keys.empty()) return std::nullopt;
    const std::vector<Instruction> code = instructions(main);
    const std::string* copied = nullptr;
    for (size_t i = 0; i < code.size(); ++i) {
        // strcpy (native 13); LSG's main.kcs copies this default with native 1063 (0x005d8a).
        if (i > 0 && code[i].op == 0x2b && (code[i].value[0] == 13 || code[i].value[0] == 1063)) {
            if (const std::string* text = pushedConstant(strings, code[i - 1])) copied = text;
        }
        if (code[i].op == 0x25 && immediate(code[i], 0) && std::find(keys.begin(), keys.end(), code[i].value[0]) != keys.end()) {
            if (copied) return *copied;
            return std::nullopt;
        }
    }
    return std::nullopt;
}

}  // namespace nyan::cs2
