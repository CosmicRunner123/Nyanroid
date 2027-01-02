#include "nyan/luca/save_file.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string_view>
#include <system_error>
#include <utility>

#include "nyan/luca/lzw.hpp"
#include "nyan/luca/md5.hpp"
#include "nyan/luca/save_stream.hpp"
#include "exe_sort.hpp"

namespace nyan::luca {

namespace {

constexpr std::string_view kMagic = "SAVEDATA";

// "data001"
std::string baseName(int number) {
    char name[16];
    std::snprintf(name, sizeof name, "data%03d", number);
    return name;
}

bool sameWithoutCase(std::string_view text, std::string_view upper) {
    if (text.size() != upper.size()) return false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i] >= 'a' && text[i] <= 'z' ? static_cast<char>(text[i] - 0x20) : text[i];
        if (c != upper[i]) return false;
    }
    return true;
}

}  // namespace

SlotFormat slotFormatFor(LucaGame game) {
    switch (game) {
        case LucaGame::KousaiToshi: return SlotFormat::kousaiToshi();
        case LucaGame::Cartagra: return SlotFormat::cartagra();
        case LucaGame::SummerPocketsRB: return SlotFormat::summerPockets();
        case LucaGame::SnowGlobe: return SlotFormat::snowGlobe();
        case LucaGame::Air: return SlotFormat::air();
        case LucaGame::Lunaria: return SlotFormat::lunaria();
        case LucaGame::Loopers: return SlotFormat::loopers();
        case LucaGame::LittleBusters: return SlotFormat::littleBusters();
        case LucaGame::Harmonia: return SlotFormat::harmonia();
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return SlotFormat::kanon();
}

SaveRules saveRulesFor(LucaGame game, std::string title) {
    switch (game) {
        case LucaGame::KousaiToshi:  // 0x1402c4ae0
        case LucaGame::Cartagra: return SaveRules::cartagra(std::move(title));
        case LucaGame::SummerPocketsRB: return SaveRules::summerPockets(std::move(title));
        case LucaGame::SnowGlobe: return SaveRules::snowGlobe(std::move(title));
        case LucaGame::Air: return SaveRules::air(std::move(title));
        case LucaGame::Lunaria: return SaveRules::lunaria(std::move(title));
        case LucaGame::Loopers: return SaveRules::loopers(std::move(title));
        case LucaGame::LittleBusters: return SaveRules::littleBusters(std::move(title));
        case LucaGame::Harmonia:  // 0x140277820
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return SaveRules::kanon(std::move(title));
}

std::string saveContentName(int number) { return baseName(number) + ".dat"; }
std::string saveInfoName(int number) { return baseName(number) + ".info"; }
std::string savePictureName(int number, SaveCheck check) { return baseName(number) + (check == SaveCheck::Md5 ? ".png" : ".thm"); }

Bytes packSaveFile(ByteSpan content, bool compress, SaveCheck check) {
    const Bytes packed = compress ? lzwPack(content) : Bytes(content.begin(), content.end());
    SaveWriter out;
    out.string(kMagic);
    if (check == SaveCheck::Md5) {
        out.bytes(md5(packed));
    } else {
        out.u64(saveHash(packed));
    }
    out.bytes(packed);
    return out.take();
}

std::optional<Bytes> unpackSaveFile(ByteSpan file, SaveCheck check) {
    if (file.size() < 8) return std::nullopt;
    SaveReader in(file);
    if (!sameWithoutCase(in.string(), kMagic)) return std::nullopt;
    ByteSpan packed;
    if (check == SaveCheck::Md5) {
        const ByteSpan sum = in.bytes(16);
        packed = file.subspan(in.pos());
        const auto is = md5(packed);
        if (!std::equal(sum.begin(), sum.end(), is.begin(), is.end())) return std::nullopt;
    } else {
        const uint64_t value = in.u64();
        packed = file.subspan(in.pos());
        if (value == 0 || value != saveHash(packed)) return std::nullopt;
    }
    if (!isLzw(packed)) return Bytes(packed.begin(), packed.end());
    try {
        return lzwUnpack(packed);
    } catch (const Error&) {
        return std::nullopt;  // packed wrongly, not damaged later: the check value was right
    }
}

// ---- A slot's content ----

Bytes writeSlotContent(const SlotContent& content, bool withVersion) {
    SaveWriter out;
    const auto state = [&](const Bytes& bytes) {
        if (SaveReader(bytes).u16() != bytes.size()) fail("Save data: a state doesn't begin with its length");
        out.bytes(bytes);
    };
    if (withVersion) out.string(content.version);
    state(content.state);
    out.u16(static_cast<uint32_t>(content.undo.size()));
    if (content.undo.empty()) out.u16(0);  // the exe writes this 0 as an int
    for (const Bytes& undo : content.undo) state(undo);
    out.u16(static_cast<uint32_t>(content.history.size()));
    for (const Bytes& message : content.history) state(message);
    out.bytes(content.tasks);
    return out.take();
}

SlotContent readSlotContent(ByteSpan content, bool withVersion) {
    SaveReader in(content);
    const auto states = [&](int count) {
        std::vector<Bytes> list;
        for (int i = 0; i < count; ++i) {
            SaveReader ahead = in;
            const int length = ahead.i16();
            const ByteSpan bytes = in.bytes(length > 0 ? static_cast<size_t>(length) : 0);
            if (bytes.empty()) break;
            list.emplace_back(bytes.begin(), bytes.end());
        }
        return list;
    };
    SlotContent slot;
    if (withVersion) slot.version = in.string();
    std::vector<Bytes> first = states(1);
    if (!first.empty()) slot.state = std::move(first.front());
    const int undo = in.i16();
    if (undo < 1) in.u16();
    slot.undo = states(undo);
    slot.history = states(in.i16());
    const ByteSpan tasks = in.bytes(in.remaining());
    slot.tasks.assign(tasks.begin(), tasks.end());
    return slot;
}

// ---- The folder ----

std::filesystem::path FolderSaveStorage::pathOf(const std::string& name) const {
    if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\") != std::string::npos) return {};
    return folder_ / name;
}

Bytes FolderSaveStorage::read(const std::string& name) const {
    const std::filesystem::path path = pathOf(name);
    if (path.empty()) return {};
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    Bytes data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return in.bad() ? Bytes{} : data;
}

bool FolderSaveStorage::write(const std::string& name, ByteSpan data) {
    const std::filesystem::path path = pathOf(name);
    if (path.empty()) return false;
    std::error_code error;
    std::filesystem::create_directories(folder_, error);
    std::filesystem::path unfinished = path;
    unfinished += ".tmp";
    std::ofstream out(unfinished, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    out.close();
    if (out) {
        std::filesystem::rename(unfinished, path, error);
        if (!error) return true;
    }
    std::filesystem::remove(unfinished, error);
    return false;
}

bool FolderSaveStorage::exists(const std::string& name) const {
    const std::filesystem::path path = pathOf(name);
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(path, error);
}

bool FolderSaveStorage::remove(const std::string& name) {
    const std::filesystem::path path = pathOf(name);
    std::error_code error;
    return !path.empty() && std::filesystem::remove(path, error);
}

// ---- One save ----

SaveState SaveFile::readInfo(SaveStorage& storage, const SaveRules& rules, int thisYear) {
    info_ = {};
    const Bytes file = storage.read(saveInfoName(number_));
    if (file.empty()) return state_ = SaveState::Missing;
    std::optional<SaveInfo> info;
    Bytes record;
    if (rules.info.plainRecord) {
        info = readSaveInfoRecord(file, record);
    } else {
        info = readSaveInfo(file, rules.info);
    }
    if (!info) return state_ = SaveState::Broken;

    const std::string content = saveContentName(number_);
    const std::string oldest = baseName(number_);
    if (storage.exists(oldest)) {
        const Bytes data = storage.read(oldest);
        if (data.empty() || storage.write(content, data)) storage.remove(oldest);
    }
    const bool withoutPicture =
        (number_ == save_number::kSystem && !rules.systemHasPicture) || (number_ == save_number::kVoiceCollection && rules.voiceCollection);
    const bool complete = storage.exists(content) && (withoutPicture || storage.exists(savePictureName(number_, rules.check)));
    if (!complete) return state_ = SaveState::Broken;

    info_ = std::move(*info);
    if (rules.info.plainRecord) record_ = std::move(record);
    return state_ = saveInfoFits(info_, rules.title, thisYear, rules.info) ? SaveState::Valid : SaveState::Broken;
}

bool SaveFile::write(SaveStorage& storage, const SaveRules& rules,
                     const std::array<SaveInfo::Page, SaveInfo::kLanguages>& pages, ByteSpan content, ByteSpan picture,
                     bool compress, const SaveDate& now) {
    info_ = {};
    info_.title = rules.title;
    info_.pages = pages;
    info_.date = now;
    // The .info comes last: it is what makes the save count.
    bool written = storage.write(saveContentName(number_), packSaveFile(content, compress, rules.check));
    if (!picture.empty()) written = storage.write(savePictureName(number_, rules.check), picture) && written;
    if (rules.info.plainRecord) {
        putSaveInfoRecord(info_, record_, number_ != save_number::kSystem && number_ != save_number::kVoiceCollection);
        written = storage.write(saveInfoName(number_), saveInfoRecordFile(record_)) && written;
    } else {
        written = storage.write(saveInfoName(number_), writeSaveInfo(info_, rules.info)) && written;
    }
    state_ = SaveState::Valid;
    return written;
}

bool SaveFile::setComment(SaveStorage& storage, const SaveRules& rules, std::u16string_view comment) {
    info_.comment = comment.substr(0, SaveInfo::kCommentLength);
    return storage.write(saveInfoName(number_), writeSaveInfo(info_, rules.info));
}

std::optional<Bytes> SaveFile::load(const SaveStorage& storage, const SaveRules& rules) {
    if (state_ != SaveState::Valid) return std::nullopt;
    const Bytes file = storage.read(saveContentName(number_));
    if (file.empty()) return std::nullopt;
    std::optional<Bytes> content = unpackSaveFile(file, rules.check);
    if (!content) state_ = SaveState::Broken;
    return content;
}

void SaveFile::remove(SaveStorage& storage, const SaveRules& rules) {
    storage.remove(saveInfoName(number_));
    storage.remove(saveContentName(number_));
    storage.remove(savePictureName(number_, rules.check));
    state_ = SaveState::Missing;
}

// CARTAGRA.exe sorts them in 0x14024a020 with 0x14024a190, 0x14024a360 and 0x14024a590.
int newestSave(const std::vector<SaveFile>& saves, int last) {
    std::vector<const SaveFile*> valid;
    for (const SaveFile& save : saves) {
        if (save.state() == SaveState::Valid && save.number() <= last) valid.push_back(&save);
    }
    if (valid.empty()) return -1;
    exeSort(valid, [](const SaveFile* a, const SaveFile* b) { return a->info().date < b->info().date; });
    return valid.back()->number();
}

}  // namespace nyan::luca
