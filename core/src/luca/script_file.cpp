#include "nyan/luca/script_file.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"
#include "nyan/luca/lzw.hpp"

namespace nyan::luca {

namespace {

char lowerAscii(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

std::string lowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = lowerAscii(c);
    return out;
}

bool equalsNoCase(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) { return lowerAscii(x) == lowerAscii(y); });
}

}  // namespace

ScriptFile::ScriptFile(int number, std::string name, Bytes data, int32_t buildTime, uint64_t fileValue)
    : number_(number), name_(std::move(name)), data_(std::move(data)), buildTime_(buildTime), fileValue_(fileValue) {
    if (data_.size() > INT32_MAX) fail(name_ + ": too long for a script");
}

ScriptInstruction ScriptFile::at(int32_t offset) const {
    if (offset < 0) fail(name_ + ": instruction before the start of the script");
    ScriptInstruction in;
    in.offset = offset;
    in.next = offset;
    if (offset >= size()) return in;  // 0x1401819df: command -1

    ByteReader r(data_, "script");
    r.seek(static_cast<size_t>(offset));
    const int32_t length = static_cast<int16_t>(r.u16());  // movsx: negative lengths would go backwards
    in.command = r.u8();
    in.flags = r.u8();
    if (in.hasLine()) in.line = static_cast<int16_t>(r.u16());
    if (in.hasTextNumber()) in.textNumber = r.u16();

    // 0x1401817d1: 0 means "up to the end"; an odd length is padded to an even one.
    const int32_t whole = length == 0 ? size() - offset : length;
    in.next = offset + (length == 0 ? whole : length + (length & 1));
    const size_t begin = r.pos();
    // The exe does not test the length either; no script has one that is shorter than its head or too long.
    if (whole < static_cast<int32_t>(begin) - offset || whole > size() - offset)
        fail(name_ + ": instruction at " + std::to_string(offset) + " has a bad length");
    in.operands = ByteSpan(data_).subspan(begin, static_cast<size_t>(offset + whole) - begin);
    return in;
}

ScriptLabels::ScriptLabels(ByteSpan file, int firstLine) {
    lines_.resize(static_cast<size_t>(std::max(0, firstLine)));
    Bytes unpacked;
    if (isLzw(file)) {
        unpacked = lzwUnpack(file);
        file = unpacked;
    }
    std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    while (!text.empty()) {
        const size_t eol = text.find('\n');
        std::string_view line = text.substr(0, eol);
        text = eol == std::string_view::npos ? std::string_view() : text.substr(eol + 1);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        // Text up to ':' is the label, a decimal number (0x1400c2610, a sign allowed) its offset; the rest up to and
        // with ',' is passed over.
        std::vector<Label> labels;
        while (!line.empty()) {
            const size_t colon = line.find(':');
            if (colon == std::string_view::npos) break;
            Label l;
            l.name = std::string(line.substr(0, colon));
            line.remove_prefix(colon + 1);
            bool negative = false;
            if (!line.empty() && (line[0] == '-' || line[0] == '+')) {
                negative = line[0] == '-';
                line.remove_prefix(1);
            }
            uint32_t v = 0;
            while (!line.empty() && line[0] >= '0' && line[0] <= '9') {
                v = v * 10 + static_cast<uint32_t>(line[0] - '0');
                line.remove_prefix(1);
            }
            l.offset = static_cast<int32_t>(negative ? 0u - v : v);
            labels.push_back(std::move(l));
            const size_t comma = line.find(',');
            line = comma == std::string_view::npos ? std::string_view() : line.substr(comma + 1);
        }
        lines_.push_back(std::move(labels));
    }
}

const std::vector<ScriptLabels::Label>& ScriptLabels::of(int number) const {
    static const std::vector<Label> none;
    return number >= 0 && static_cast<size_t>(number) < lines_.size() ? lines_[static_cast<size_t>(number)] : none;
}

int32_t ScriptLabels::find(int number, std::string_view label) const {
    if (label.empty()) return 0;
    for (const Label& l : of(number)) {
        if (equalsNoCase(l.name, label)) return l.offset;
    }
    return 0;
}

ScriptBuildTimes ScriptBuildTimes::parse(ByteSpan file) {
    ScriptBuildTimes out;
    ByteReader r(file, "_build_time");
    if (r.remaining() < 2) return out;
    out.languages = static_cast<int16_t>(r.u16());
    while (r.remaining() >= 4) out.times.push_back(r.i32());
    return out;
}

ScriptBuildTimes ScriptBuildTimes::parseCounts(ByteSpan file) {
    ScriptBuildTimes out;
    ByteReader r(file, "_build_count");
    while (r.remaining() >= 2) out.times.push_back(r.u16());
    return out;
}

ScriptLibrary::ScriptLibrary(std::vector<std::string> names, int firstNumber, std::function<Bytes(size_t)> read,
                             std::function<uint64_t(size_t)> fileValue)
    : names_(std::move(names)), first_(firstNumber), read_(std::move(read)), fileValue_(std::move(fileValue)) {
    for (size_t i = 0; i < names_.size(); ++i) byLowerName_.emplace(lowerAscii(names_[i]), first_ + static_cast<int>(i));
    loaded_.resize(names_.size());
}

int ScriptLibrary::numberOf(std::string_view name) const {
    const auto it = byLowerName_.find(lowerAscii(name));
    return it == byLowerName_.end() ? -1 : it->second;
}

std::string ScriptLibrary::nameOf(int number) const {
    const int64_t i = static_cast<int64_t>(number) - first_;
    return i >= 0 && i < static_cast<int64_t>(names_.size()) ? names_[static_cast<size_t>(i)] : std::string();
}

std::shared_ptr<const ScriptFile> ScriptLibrary::script(int number) {
    const int64_t i = static_cast<int64_t>(number) - first_;
    if (i < 0 || i >= static_cast<int64_t>(names_.size())) return nullptr;
    auto& slot = loaded_[static_cast<size_t>(i)];
    if (!slot) {
        slot = std::make_shared<ScriptFile>(number, names_[static_cast<size_t>(i)], read_(static_cast<size_t>(i)),
                                            times_.of(number), fileValue_ ? fileValue_(static_cast<size_t>(i)) : 0);
    }
    return slot;
}

void ScriptLibrary::setBuildTimes(ScriptBuildTimes times) {
    times_ = std::move(times);
    for (auto& s : loaded_) s.reset();  // they carry their build time; the machine reads this file before any script
}

std::u16string utf8ToUtf16(std::string_view text) {
    std::u16string out;
    out.reserve(text.size());
    const auto byte = [&](size_t i) -> uint32_t { return i < text.size() ? static_cast<uint8_t>(text[i]) : 0u; };
    for (size_t i = 0; i < text.size();) {
        const uint32_t b = byte(i);
        if (b < 0x80) {
            out += static_cast<char16_t>(b);
            i += 1;
        } else if (b < 0xE0) {
            out += static_cast<char16_t>((b & 0x3F) << 6 | (byte(i + 1) & 0x3F));
            i += 2;
        } else {
            out += static_cast<char16_t>(((b & 0x0F) << 6 | (byte(i + 1) & 0x3F)) << 6 | (byte(i + 2) & 0x3F));
            i += 3;
        }
    }
    return out;
}

}  // namespace nyan::luca
