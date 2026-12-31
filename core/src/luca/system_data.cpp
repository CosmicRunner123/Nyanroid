#include "nyan/luca/system_data.hpp"

#include <algorithm>
#include <utility>

#include "nyan/luca/save_stream.hpp"

namespace nyan::luca {

namespace {

// {u32 size, bytes}: how all of it is kept.
void writeSized(SaveWriter& out, ByteSpan bytes) {
    out.u32(static_cast<uint32_t>(bytes.size()));
    out.bytes(bytes);
}

ByteSpan readSized(SaveReader& in) {
    const uint32_t size = in.u32();
    return in.bytesOrRest(size);
}

void addFlags(Bytes& to, size_t at, size_t size, ByteSpan from) {
    size = std::min(size, from.size());
    for (size_t i = 0; i < size && at + i < to.size(); ++i) to[at + i] |= from[i];
}

void copy(Bytes& to, ByteSpan from) { std::copy_n(from.begin(), std::min(from.size(), to.size()), to.begin()); }

// The exes copy bytes here: a file cut short may end within a number.
template <typename T>
void copyNumbers(std::vector<T>& to, ByteSpan from) {
    for (size_t i = 0; i < to.size() * sizeof(T) && i < from.size(); ++i) {
        const auto shift = static_cast<uint32_t>(8 * (i % sizeof(T)));
        T& value = to[i / sizeof(T)];
        value = static_cast<T>((static_cast<uint32_t>(value) & ~(uint32_t{0xff} << shift)) | static_cast<uint32_t>(from[i]) << shift);
    }
}

size_t flagBytes(int32_t count) { return count > 0 ? (static_cast<size_t>(count) + 7) / 8 : 0; }

}  // namespace

SystemDataRules systemDataRulesFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi: return SystemDataRules::kousaiToshi();
        case LucaGame::Cartagra: return SystemDataRules::cartagra();
        case LucaGame::SummerPocketsRB: return SystemDataRules::summerPockets();
        case LucaGame::SnowGlobe: return SystemDataRules::snowGlobe();
        case LucaGame::Air: return SystemDataRules::air();
        case LucaGame::Lunaria: return SystemDataRules::lunaria();
        case LucaGame::Loopers: return SystemDataRules::loopers();
        case LucaGame::LittleBusters: return SystemDataRules::littleBusters();
        case LucaGame::Harmonia: return SystemDataRules::harmonia();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return SystemDataRules::kanon();
}

std::array<std::array<std::u16string, kMostLanguages>, 2> systemDataNames(const ExeImage& exe, LucaGame game) {
    std::array<std::array<std::u16string, kMostLanguages>, 2> names;
    if (!identifyExe(exe).knownBuild) return names;
    const SystemDataRules rules = systemDataRulesFor(game);
    for (size_t which = 0; which < names.size(); ++which) {
        for (size_t language = 0; language < names[which].size(); ++language) {
            if (const uint64_t at = rules.names[which][language]) names[which][language] = utf8ToUtf16(exe.wideString(at));
        }
        if (rules.earlyForm) names[which][1] = names[which][2] = names[which][0];  // one language
    }
    return names;
}

SystemData::SystemData(const VariableCounts& counts, std::vector<std::u16string> namesWithoutFile, bool earlyForm, size_t languages)
    : counts_(counts),
      earlyForm_(earlyForm),
      languages_(languages),
      namesWithoutFile_(std::move(namesWithoutFile)),
      pictures_(kPictureBytes),
      music_(kMusicBytes),
      scripts_(kScriptBytes),
      choices_(kChoices),
      endingChoices_(kChoices) {
    counts_.choiceFlags = std::clamp(counts_.choiceFlags, 0, static_cast<int32_t>(kChoices));
}

bool SystemData::flag(const Bytes& flags, int number, int count) {
    const size_t bit = static_cast<size_t>(number) - 1;
    return number >= 1 && number <= count && bit / 8 < flags.size() && (flags[bit / 8] >> bit % 8 & 1) != 0;
}

void SystemData::setFlag(Bytes& flags, int number, int count) {
    const size_t bit = static_cast<size_t>(number) - 1;
    if (number >= 1 && number <= count && bit / 8 < flags.size()) flags[bit / 8] |= static_cast<uint8_t>(1 << bit % 8);
}

void SystemData::clearFlag(Bytes& flags, int number, int count) {
    const size_t bit = static_cast<size_t>(number) - 1;
    if (number >= 1 && number <= count && bit / 8 < flags.size()) flags[bit / 8] &= static_cast<uint8_t>(~(1 << bit % 8));
}

int SystemData::item(const Bytes& choices, int choice) const {
    return choice >= 0 && choice < counts_.choiceFlags ? choices[static_cast<size_t>(choice)] - 1 : -1;
}

void SystemData::setItem(Bytes& choices, int choice, int item) {
    if (choice >= 0 && choice < counts_.choiceFlags && item >= -1) {
        const uint32_t value = static_cast<uint32_t>(item) + 1;
        choices[static_cast<size_t>(choice)] = static_cast<uint8_t>(earlyForm_ ? value & 0xf : value);  // LITBUS_WIN32.exe 0x4713e0
    }
}

ByteSpan SystemData::front(ByteSpan data) {
    SaveReader in(data);
    return in.bytes(in.u32());
}

Bytes SystemData::write(const Parts& parts, ByteSpan front) {
    SaveWriter out;
    writeSized(out, front);  // the later exes: 0

    const VariableStore& v = parts.variables;
    writeSized(out, v.systemBits);
    writeSized(out, v.systemBytes);
    out.u32(static_cast<uint32_t>(v.systemShorts.size() * 2));
    for (uint16_t value : v.systemShorts) out.u16(value);
    out.u32(static_cast<uint32_t>(v.systemInts.size() * 4));
    for (int32_t value : v.systemInts) out.u32(static_cast<uint32_t>(value));

    writeSized(out, pictures_);
    writeSized(out, music_);

    int scripts = 0;
    while (parts.readFlags.record(scripts + 1)) ++scripts;
    out.u16(static_cast<uint32_t>(scripts));
    for (int script = 1; script <= scripts; ++script) {
        const ReadFlags::Record& record = *parts.readFlags.record(script);
        out.string(parts.scripts.nameOf(script));
        for (size_t set = 0; set < record.count.size(); ++set) {
            const size_t size = flagBytes(record.count[set]);
            writeSized(out, size > 0 ? ByteSpan(parts.readFlags.flags).subspan(static_cast<size_t>(record.start[set]) / 8, size)
                                     : ByteSpan{});
        }
    }

    const size_t choices = static_cast<size_t>(counts_.choiceFlags);
    if (earlyForm_) {
        Bytes packed(earlyChoiceBytes());  // the lower half of a byte is the first of two
        for (size_t i = 0; i < choices; ++i) packed[i / 2] |= static_cast<uint8_t>((choices_[i] & 0xf) << (i % 2 * 4));
        writeSized(out, packed);
        for (size_t which : {1, 0}) {  // 0xb28378, then 0xb28364
            const std::u16string name = parts.names[which].empty() ? std::u16string() : parts.names[which][0];
            out.u8(kEarlyNameUnits * 2);
            for (size_t i = 0; i < kEarlyNameUnits; ++i) out.u16(i < name.size() ? name[i] : u'\0');
        }
    } else {
        out.u32(static_cast<uint32_t>(choices));
        out.bytes(ByteSpan(choices_).first(choices));
        out.bytes(ByteSpan(endingChoices_).first(choices));
        out.u8(static_cast<uint32_t>(languages_));
    }
    for (size_t language = 0; !earlyForm_ && language < languages_; ++language) {
        for (size_t which : {1, 0}) {  // string variable 3 comes first
            const std::vector<std::u16string>& names = parts.names[which];
            std::u16string_view name = language < names.size() ? std::u16string_view(names[language]) : std::u16string_view{};
            name = name.substr(0, 63);  // the length is a signed byte
            out.u8(static_cast<uint32_t>(name.size() * 2));
            for (char16_t c : name) out.u16(c);
        }
    }

    writeSized(out, scripts_);
    out.u32(0);  // records of the engine's tasks would follow, as in config.dat; no task has one
    out.u32(0);
    known_ = true;
    return out.take();
}

void SystemData::reset() {
    for (Bytes* flags : {&pictures_, &music_, &scripts_, &choices_, &endingChoices_}) std::fill(flags->begin(), flags->end(), uint8_t{0});
    known_ = false;
}

void SystemData::read(ByteSpan data, const Parts& parts) {
    const bool first = !std::exchange(known_, true);
    SaveReader in(data);
    in.skip(in.u32());

    VariableStore& v = parts.variables;
    addFlags(v.systemBits, 0, v.systemBits.size(), readSized(in));
    const ByteSpan bytes = readSized(in);
    const ByteSpan shorts = readSized(in);
    const ByteSpan ints = readSized(in);
    if (first) {
        copy(v.systemBytes, bytes);
        copyNumbers(v.systemShorts, shorts);
        copyNumbers(v.systemInts, ints);
    }

    addFlags(pictures_, 0, pictures_.size(), readSized(in));
    addFlags(music_, 0, music_.size(), readSized(in));

    const int scripts = in.i16();
    for (int i = 0; i < scripts; ++i) {
        const std::string name = in.string();
        if (name.empty()) break;
        const ReadFlags::Record* record = parts.readFlags.record(parts.scripts.numberOf(name));
        for (size_t set = 0; set < 4; ++set) {
            const ByteSpan flags = readSized(in);
            if (record && record->start[set] >= 0) {
                addFlags(parts.readFlags.flags, static_cast<size_t>(record->start[set]) / 8, flagBytes(record->count[set]), flags);
            }
        }
    }

    if (earlyForm_) {
        const ByteSpan chosen = readSized(in);
        for (size_t i = 0; first && i < choices_.size() && i / 2 < chosen.size(); ++i) choices_[i] = chosen[i / 2] >> (i % 2 * 4) & 0xf;
        if (!first) return;
        for (size_t which : {1, 0}) {
            // The bytes go over the start of the name that is there, whose room is 10 letters.
            const int size = in.i8();
            const ByteSpan bytes = in.bytes(size > 0 ? static_cast<size_t>(size) : 0);
            std::vector<std::u16string>& names = parts.names[which];
            if (names.empty()) names.resize(1);
            std::u16string name = names[0];
            name.resize(kEarlyNameRoom);
            for (size_t i = 0; i + 1 < bytes.size() && i / 2 < name.size(); i += 2) name[i / 2] = static_cast<char16_t>(readLE16(&bytes[i]));
            // One language: whoever asks for another gets the same (0x490cb0).
            names.assign(names.size(), name.substr(0, name.find(u'\0')));
        }
        copy(scripts_, in.bytes(in.u32()));
        return;
    }
    if (const uint32_t choices = in.u32()) {
        const ByteSpan chosen = in.bytesOrRest(choices);
        const ByteSpan beforeEnd = in.bytesOrRest(choices);
        if (first) {
            copy(choices_, chosen);
            copy(endingChoices_, beforeEnd);
        }
    }
    if (!first) return;

    const int languages = in.i8();
    for (int language = 0; language < languages; ++language) {
        for (size_t which : {1, 0}) {
            const int size = in.i8();
            const ByteSpan name = in.bytes(size > 0 ? static_cast<size_t>(size) : 0);
            // The exes ask for the count here, not for the language: with the three they write no name is ever taken.
            if (size <= 0 || languages >= static_cast<int>(languages_)) continue;
            std::vector<std::u16string>& names = parts.names[which];
            if (names.size() < languages_) names.resize(languages_);
            std::u16string text;
            for (size_t i = 0; i + 1 < name.size(); i += 2) text.push_back(static_cast<char16_t>(readLE16(&name[i])));
            names[static_cast<size_t>(language)] = std::move(text);
        }
    }
    for (size_t language = static_cast<size_t>(std::max(languages, 0)); language < languages_; ++language) {
        for (std::vector<std::u16string>& names : parts.names) {
            if (language < names.size()) names[language] = language < namesWithoutFile_.size() ? namesWithoutFile_[language] : u"";
        }
    }
    copy(scripts_, in.bytes(in.u32()));
}

bool SystemData::same(ByteSpan a, ByteSpan b) {
    const auto rest = [](ByteSpan data) {
        SaveReader in(data);
        in.skip(in.u32());
        return in.bytes(in.remaining());
    };
    const ByteSpan x = rest(a), y = rest(b);
    return std::equal(x.begin(), x.end(), y.begin(), y.end());
}

}  // namespace nyan::luca
