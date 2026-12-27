#include "nyan/luca/params.hpp"

#include <algorithm>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

// Voices have ids below this, sound effects from it on.
constexpr int kFirstEffect = 200000;
// What the exe has room for, in the options and in the set of characters a voice belongs to.
constexpr int kMaxCharacters = 256;
// The exe has no limit here; this only keeps a damaged table from filling the memory.
constexpr int kMaxVolumeRows = 10000;

std::vector<int16_t> readShorts(TableReader& table, int count) {
    std::vector<int16_t> out;
    for (int i = 0; i < count; ++i) out.push_back(table.i16());
    return out;
}

}  // namespace

uint32_t TableReader::number(size_t size, uint32_t missing) {
    if (remaining() < size) return missing;
    uint32_t v = 0;
    for (size_t i = size; i-- > 0;) v = v << 8 | data_[pos_ + i];
    pos_ += size;
    return v;
}

std::string TableReader::string() {
    std::string out;
    while (pos_ < data_.size()) {
        const uint8_t c = data_[pos_++];
        if (c == 0) break;
        out += static_cast<char>(c);
    }
    return out;
}

std::string TableReader::wideString() {
    std::u16string out;
    while (remaining() >= 2) {
        const char16_t c = static_cast<char16_t>(i16());
        if (c == 0) break;
        out += c;
    }
    return utf16ToUtf8(out);
}

ByteSpan TableReader::bytes(int32_t length) {
    if (length <= 0 || static_cast<size_t>(length) > remaining()) return {};
    const ByteSpan out = data_.subspan(pos_, static_cast<size_t>(length));
    pos_ += static_cast<size_t>(length);
    return out;
}

// ---- _cggallery ----

CgGallery readCgGallery(TableReader& table, bool plain) {
    CgGallery g;
    for (int i = 0; i < 3; ++i) table.i16();
    const int pages = table.i16();
    g.countedPages = plain ? pages : table.i16();
    for (int p = 0; p < pages; ++p) {
        CgGallery::Page page;
        const int slots = table.i16();
        page.slots = readShorts(table, slots);
        for (int i = 0; i < slots && !plain; ++i) page.names.push_back(table.wideString());
        g.pages.push_back(std::move(page));
    }
    const int sets = table.i16();
    for (int s = 0; s < sets; ++s) g.sets.push_back(readShorts(table, table.i16()));
    for (;;) {
        CgGallery::Numbers run;
        run.firstId = table.i32();
        const int count = table.i16();
        if (count == 0) break;
        run.numbers = readShorts(table, count);
        g.numbers.push_back(std::move(run));
    }
    return g;
}

void applyCgGallery(const CgGallery& gallery, GameFiles& files) {
    for (const CgGallery::Numbers& run : gallery.numbers)
        for (size_t i = 0; i < run.numbers.size(); ++i)
            files.setValue(FileKind::Images, image_value::kCgNumber, run.firstId + static_cast<int>(i),
                           run.numbers[i] + 1);
}

int galleryPicture(const CgGallery& gallery, int page, int slot, int number,
                   const std::function<bool(int picture)>& seen) {
    if (page < 0 || page >= static_cast<int>(gallery.pages.size())) return -1;
    const std::vector<int16_t>& slots = gallery.pages[static_cast<size_t>(page)].slots;
    if (slot < 0 || slot >= static_cast<int>(slots.size())) return -1;
    const int value = slots[static_cast<size_t>(slot)];
    if (value >= 0) return number < 1 ? value : -1;
    const size_t setNumber = static_cast<size_t>(~value);
    if (setNumber >= gallery.sets.size()) return -1;
    const std::vector<int16_t>& set = gallery.sets[setNumber];
    if (number < 0) {
        for (int16_t picture : set)
            if (seen(static_cast<uint16_t>(picture))) return static_cast<uint16_t>(picture);
        return -1;
    }
    return number < static_cast<int>(set.size()) ? static_cast<uint16_t>(set[static_cast<size_t>(number)]) : -1;
}

// ---- _voice_param ----

VoiceTable readVoiceTable(TableReader& table, bool languageCount) {
    VoiceTable v;
    const int characters = table.i32();
    const int languages = languageCount ? table.i32() : 3;
    if (characters < 0 || characters > kMaxCharacters)
        fail("The voice table has " + std::to_string(characters) + " characters");
    std::unordered_map<std::string, int> plain;  // only the names of characters that are not versions
    for (int c = 0; c < characters; ++c) {
        VoiceTable::Character character;
        for (int l = 0; l < languages && table.remaining() > 0; ++l) {
            std::string name = table.string();
            if (!name.empty()) character.names.push_back(std::move(name));
        }
        v.characters.push_back(character);
        if (character.names.empty()) continue;  // gets no place in the list of parents either
        const std::string first = toLowerAscii(character.names[0]);
        v.numbers[first] = c;
        int parent = -1;
        const size_t split = first.find('\\');
        if (split == std::string::npos) {
            plain[first] = c;
        } else {
            // Only a character that came before can be a parent.
            if (auto it = plain.find(first.substr(0, split)); it != plain.end()) parent = it->second;
            v.numbers[first.substr(split + 1)] = c;
        }
        v.parents.push_back(parent);
    }
    for (;;) {
        VoiceTable::Run run;
        run.firstId = table.i32(-1);
        const int32_t count = table.i32(-1);
        if (run.firstId < 0 || count < 0) break;
        run.quarterDb = table.bytes(count);
        run.characters = table.bytes(table.i32());
        run.extraWaits = table.bytes(table.i32());
        v.runs.push_back(run);
    }
    return v;
}

VoiceTable readVoiceRuns(TableReader& table, int characters) {
    VoiceTable v;
    v.roomMade = true;
    v.characters.resize(static_cast<size_t>(characters));
    v.parents.assign(static_cast<size_t>(characters), -1);
    for (;;) {
        VoiceTable::Run run;
        run.firstId = table.i32(-1);
        const int32_t count = table.i32(-1);
        if (run.firstId < 0 || count < 0) return v;
        run.quarterDb = table.bytes(count);
        run.characters = table.bytes(table.i32());
        v.runs.push_back(run);
    }
}

void applyVoiceTable(const VoiceTable& table, GameFiles& files) {
    for (FileKind kind : {FileKind::Voices, FileKind::Effects}) {
        if (table.roomMade) break;
        if (!table.characters.empty())
            files.defineValues(kind, sound_value::kCharacters, static_cast<int>(table.characters.size()));
        files.defineValues(kind, sound_value::kExtraWait, -16);
    }
    for (const VoiceTable::Run& run : table.runs) {
        // LITBUS_WIN32.exe stores every run with the voices.
        const FileKind kind = table.roomMade || run.firstId < kFirstEffect ? FileKind::Voices : FileKind::Effects;
        files.setValues(kind, sound_value::kQuarterDb, run.firstId, run.quarterDb);
        files.setValues(kind, sound_value::kCharacters, run.firstId, run.characters);
        files.setValues(kind, sound_value::kExtraWait, run.firstId, run.extraWaits);
    }
}

// ---- _char_volume ----

std::vector<std::vector<int8_t>> readCharacterVolumes(TableReader& table, int characters) {
    // Each row overwrites the start of the one before, so a row that is cut off keeps the rest of it.
    std::vector<int8_t> row(static_cast<size_t>(std::max(characters, 0)), 0);
    auto overwrite = [&] {
        const int32_t count = table.i32();
        for (int32_t i = 0; i < count && table.remaining() > 0; ++i) {
            const int8_t value = table.i8();
            if (static_cast<size_t>(i) < row.size()) row[static_cast<size_t>(i)] = value;
        }
    };
    const int32_t rows = table.i32();
    if (rows > kMaxVolumeRows) fail("The table of character volumes has " + std::to_string(rows) + " rows");
    overwrite();
    std::vector<std::vector<int8_t>> out;
    for (int32_t r = 0; r < rows; ++r) {
        overwrite();
        out.push_back(row);
    }
    return out;
}

// ---- Single sounds and movies ----

std::vector<SoundVolume> readSoundVolumes(TableReader& table) {
    std::vector<SoundVolume> out;
    while (table.remaining() >= 4) {
        const uint32_t v = static_cast<uint32_t>(table.i32());
        out.push_back({static_cast<int>(v & 0xFFFFFF), static_cast<int8_t>(v >> 24)});
    }
    return out;
}

std::vector<MovieVolume> readMovieVolumes(TableReader& table, bool aliases) {
    std::vector<MovieVolume> out;
    for (;;) {
        MovieVolume m;
        m.name = table.string();
        if (m.name.empty()) return out;
        if (aliases) {
            m.alias = m.name;
            if (std::string name = table.string(); !name.empty()) m.name = std::move(name);
        }
        m.quarterDb = table.i8();
        out.push_back(std::move(m));
    }
}

std::vector<ScriptEffects> readScriptEffects(TableReader& table) {
    std::vector<ScriptEffects> out;
    for (;;) {
        ScriptEffects s;
        s.script = table.string();
        if (s.script.empty()) return out;
        const int count = table.i16();
        for (int i = 0; i < count && table.remaining() > 0; ++i) s.ids.push_back(table.i32());
        out.push_back(std::move(s));
    }
}

std::vector<int32_t> readSampleVoiceVolumes(TableReader& table, int characters) {
    std::vector<int32_t> out;
    for (int c = 0; c < characters; ++c) out.push_back(table.i32());
    return out;
}

}  // namespace nyan::luca
