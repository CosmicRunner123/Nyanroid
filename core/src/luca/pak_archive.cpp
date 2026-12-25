#include "nyan/luca/pak_archive.hpp"

#include <algorithm>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

constexpr size_t kFirstRead = 0x800;  // what the exe reads before it knows the header's length (0x1400e92e0)
constexpr int kMaxExtensions = 8;     // the header struct has room for as many

class PartFile final : public RandomAccessFile {
public:
    PartFile(std::shared_ptr<const RandomAccessFile> file, uint64_t offset, uint64_t length)
        : file_(std::move(file)), offset_(offset), length_(length) {}
    uint64_t size() const override { return length_; }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > length_ || length > length_ - offset) fail("Read past the end of a file in an archive");
        if (length) file_->readAt(offset_ + offset, dst, length);
    }

private:
    std::shared_ptr<const RandomAccessFile> file_;
    uint64_t offset_;
    uint64_t length_;
};

}  // namespace

std::shared_ptr<RandomAccessFile> openPart(std::shared_ptr<const RandomAccessFile> file, uint64_t offset,
                                           uint64_t length) {
    if (offset > file->size() || length > file->size() - offset) fail("A part lies outside its file");
    return std::make_shared<PartFile>(std::move(file), offset, length);
}

PakArchive::PakArchive(std::shared_ptr<RandomAccessFile> file, std::string name)
    : file_(std::move(file)), name_(std::move(name)) {
    // The exe reads zeros where a header is too short; here a damaged header is an error, because nothing useful can
    // come of it. Data that lies past the end of the file is reported when it is read, so that an archive that was
    // copied only in part still gives what it has.
    const uint64_t fileSize = file_->size();
    if (fileSize < 0x24) fail(name_ + ": too short for a PAK archive");
    Bytes header = file_->readAt(0, static_cast<size_t>(std::min<uint64_t>(fileSize, kFirstRead)));
    headerLength_ = readLE32(header.data());
    if (headerLength_ < 0x24 || headerLength_ > fileSize) fail(name_ + ": not a PAK archive (header length)");
    if (headerLength_ > header.size()) header = file_->readAt(0, headerLength_);
    header.resize(headerLength_);

    const std::string what = name_ + "'s header";
    ByteReader r(header, what);
    r.skip(4);
    const uint32_t count = r.u32();
    firstId_ = r.u32();
    blockSize_ = r.u32();
    const uint32_t prefixAt = r.u32();
    r.skip(12);
    const int extensionCount = static_cast<int8_t>(r.u8());
    flags_ = r.u8();
    if (count > headerLength_ / 8) fail(name_ + ": not a PAK archive (number of files)");
    if (extensionCount < 0 || extensionCount > kMaxExtensions)
        fail(name_ + ": not a PAK archive (number of extensions)");

    struct Table {
        int id, bytes;
        uint32_t at;
    };
    std::vector<Table> tables;
    for (int i = 0; i < extensionCount; ++i) {
        Table t{};
        t.id = static_cast<int8_t>(r.u8());
        t.bytes = static_cast<int8_t>(r.u8());
        t.at = r.u32();
        tables.push_back(t);
    }
    r.seek((r.pos() + 3) & ~size_t{3});
    const uint32_t namesAt = r.u32();

    entries_.resize(count);
    for (PakEntry& e : entries_) {
        e.offset = static_cast<uint64_t>(r.u32()) * blockSize_;
        e.length = r.u32();
    }
    if (flags_ & 1) {
        pictureInfo_.resize(count);
        for (PakPictureInfo& info : pictureInfo_)
            for (int16_t& word : info) word = static_cast<int16_t>(r.u16());
    }

    auto cString = [&](size_t& at) {
        const size_t start = at;
        while (at < header.size() && header[at] != 0) ++at;
        if (at >= header.size()) fail(name_ + ": a name runs past the end of the header");
        return std::string(reinterpret_cast<const char*>(header.data()) + start, at++ - start);
    };
    if (prefixAt != 0) {
        size_t at = prefixAt;
        namePrefix_ = cString(at);
    }
    hasNames_ = namesAt != 0;
    if (hasNames_) {
        size_t at = namesAt;
        byLowerName_.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            entries_[i].name = cString(at);
            byLowerName_[toLowerAscii(entries_[i].name)] = i;
        }
    }

    // As 0x1400ea2f0 takes them over: a table without an offset, with another size per file or past the end of the
    // header doesn't count.
    for (const Table& t : tables) {
        if (t.at == 0 || (t.bytes != 1 && t.bytes != 2 && t.bytes != 4 && t.bytes != 8)) continue;
        const uint64_t length = static_cast<uint64_t>(count) * static_cast<uint64_t>(t.bytes);
        if (t.at > headerLength_ || length > headerLength_ - t.at) continue;
        PakExtension e;
        e.id = t.id;
        e.bytes = t.bytes;
        e.data.assign(header.begin() + t.at, header.begin() + t.at + static_cast<ptrdiff_t>(length));
        extensions_.push_back(std::move(e));
    }
}

std::optional<size_t> PakArchive::find(std::string_view name) const {
    auto it = byLowerName_.find(toLowerAscii(std::string(name)));
    if (it == byLowerName_.end()) return std::nullopt;
    return it->second;
}

const PakExtension* PakArchive::extension(int id) const {
    for (const PakExtension& e : extensions_)
        if (e.id == id) return &e;
    return nullptr;
}

uint64_t PakArchive::extensionValue(int id, size_t index) const {
    const PakExtension* e = extension(id);
    if (!e || index >= entries_.size()) return 0;
    uint64_t value = 0;
    for (int b = e->bytes; b-- > 0;)
        value = value << 8 | e->data[index * static_cast<size_t>(e->bytes) + static_cast<size_t>(b)];
    return value;
}

const PakEntry& PakArchive::entry(size_t index) const {
    if (index >= entries_.size()) fail(name_ + " has no file number " + std::to_string(index));
    const PakEntry& e = entries_[index];
    if (e.offset > file_->size() || e.length > file_->size() - e.offset)
        fail(name_ + ": file number " + std::to_string(index) + " lies past the end of the archive");
    return e;
}

Bytes PakArchive::read(size_t index) const {
    const PakEntry& e = entry(index);
    return e.length ? file_->readAt(e.offset, e.length) : Bytes();
}

std::shared_ptr<RandomAccessFile> PakArchive::open(size_t index) const {
    const PakEntry& e = entry(index);
    return openPart(file_, e.offset, e.length);
}

}  // namespace nyan::luca
