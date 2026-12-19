#include "nyan/ig/iga_archive.hpp"

#include <algorithm>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::ig {

namespace {

// Lower-cases ASCII letters only.
std::string lowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

// Appends one UTF-16 unit as UTF-8 (a lone surrogate becomes U+FFFD; no Flowers name has one).
void appendUtf16Unit(std::string& out, uint32_t u) {
    if (u >= 0xD800 && u <= 0xDFFF) u = 0xFFFD;
    if (u < 0x80) {
        out += static_cast<char>(u);
    } else if (u < 0x800) {
        out += static_cast<char>(0xC0 | (u >> 6));
        out += static_cast<char>(0x80 | (u & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (u >> 12));
        out += static_cast<char>(0x80 | ((u >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (u & 0x3F));
    }
}

// An entry's bytes as a file of their own, unscrambled as they are read.
class EntryFile final : public RandomAccessFile {
public:
    EntryFile(std::shared_ptr<RandomAccessFile> file, uint64_t offset, uint32_t size, bool scrambled)
        : file_(std::move(file)), offset_(offset), size_(size), scrambled_(scrambled) {}
    uint64_t size() const override { return size_; }
    void readAt(uint64_t offset, void* dst, size_t length) const override {
        if (offset > size_ || length > size_ - offset) fail("Read past the end of an archive entry");
        file_->readAt(offset_ + offset, dst, length);
        if (scrambled_) unscramble(static_cast<uint8_t*>(dst), length, offset);
    }

private:
    std::shared_ptr<RandomAccessFile> file_;
    uint64_t offset_;
    uint32_t size_;
    bool scrambled_;
};

}  // namespace

uint32_t readVarint(const uint8_t*& p, const uint8_t* end) {
    // Himorogi.dll 0x1001ae20: accumulates into a 32-bit register, so longer values wrap.
    uint32_t v = 0;
    while (p < end) {
        const uint8_t b = *p++;
        v = (v << 7) | b;
        if (b & 1) return v >> 1;
    }
    fail("IGA archive: varint runs past its table");
}

void unscramble(uint8_t* data, size_t n, uint64_t index) {
    for (size_t i = 0; i < n; ++i) data[i] ^= static_cast<uint8_t>(index + i + 2);
}

bool isIgaArchive(const RandomAccessFile& file) {
    if (file.size() < 16) return false;
    uint8_t magic[4];
    file.readAt(0, magic, 4);
    return std::memcmp(magic, "IGA0", 4) == 0;
}

IgaArchive::IgaArchive(std::shared_ptr<RandomAccessFile> file, std::string name)
    : file_(std::move(file)), name_(std::move(name)) {
    // Every fail() in this file is C, Nyanroid's check on an archive's layout or a read past an entry: the four
    // installs' archives pass them and Nyanroid's own reads stay inside their entries, so no game reaches one.
    // A failure here stops the game folder from opening (GameFiles), before any game runs.
    const uint64_t fileSize = file_->size();
    if (fileSize < 16) fail(name_ + ": too short for an IGA archive");
    uint8_t head[16];
    file_->readAt(0, head, 16);
    if (std::memcmp(head, "IGA0", 4) != 0) fail(name_ + ": not an IGA archive");
    // 0x1001c837: the version is the low word at +8; only 1 and 2 take the varint layout.
    version_ = readLE16(head + 8);
    if (version_ != 1 && version_ != 2) fail(name_ + ": IGA version " + std::to_string(version_) + " is not supported");

    // The two tables, each a varint byte count (at most 5 bytes) and the bytes.
    auto readTable = [&](uint64_t at, Bytes& out) -> uint64_t {
        uint8_t lenBytes[5] = {};
        const size_t got = static_cast<size_t>(std::min<uint64_t>(5, fileSize - std::min(at, fileSize)));
        if (got == 0) fail(name_ + ": index runs past the end of the file");
        file_->readAt(at, lenBytes, got);
        const uint8_t* p = lenBytes;
        const uint32_t count = readVarint(p, lenBytes + got);
        const uint64_t start = at + static_cast<uint64_t>(p - lenBytes);
        if (start + count > fileSize) fail(name_ + ": index runs past the end of the file");
        out.resize(count);
        if (count) file_->readAt(start, out.data(), count);
        return start + count;
    };
    Bytes index, names;
    const uint64_t namesAt = readTable(16, index);
    dataBase_ = readTable(namesAt, names);

    std::vector<uint32_t> values;
    for (const uint8_t *p = index.data(), *end = p + index.size(); p < end;) values.push_back(readVarint(p, end));
    if (values.size() % 3 != 0) fail(name_ + ": index is not a list of triples");
    std::vector<uint32_t> chars;
    for (const uint8_t *p = names.data(), *end = p + names.size(); p < end;) chars.push_back(readVarint(p, end));

    const size_t count = values.size() / 3;
    entries_.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const uint32_t nameStart = values[3 * i];
        const uint32_t nameEnd = i + 1 < count ? values[3 * (i + 1)] : static_cast<uint32_t>(chars.size());
        if (nameStart > nameEnd || nameEnd > chars.size()) fail(name_ + ": a name lies outside the name table");
        IgaEntry e;
        for (uint32_t c = nameStart; c < nameEnd; ++c) appendUtf16Unit(e.name, chars[c]);
        e.offset = dataBase_ + values[3 * i + 1];
        e.size = values[3 * i + 2];
        if (e.offset > fileSize || e.size > fileSize - e.offset) fail(name_ + ": " + e.name + " lies past the end of the file");
        byLowerName_.emplace(lowerAscii(e.name), entries_.size());
        entries_.push_back(std::move(e));
    }
}

const IgaEntry* IgaArchive::find(std::string_view name) const {
    auto it = byLowerName_.find(lowerAscii(name));
    return it == byLowerName_.end() ? nullptr : &entries_[it->second];
}

void IgaArchive::readAt(const IgaEntry& entry, uint64_t offset, void* dst, size_t length) const {
    if (offset > entry.size || length > entry.size - offset) fail(name_ + ": read past the end of " + entry.name);
    file_->readAt(entry.offset + offset, dst, length);
    if (version_ == 2) unscramble(static_cast<uint8_t*>(dst), length, offset);
}

Bytes IgaArchive::read(const IgaEntry& entry) const {
    Bytes out(entry.size);
    if (entry.size) readAt(entry, 0, out.data(), out.size());
    return out;
}

std::shared_ptr<RandomAccessFile> IgaArchive::open(const IgaEntry& entry) const {
    return std::make_shared<EntryFile>(file_, entry.offset, entry.size, version_ == 2);
}

}  // namespace nyan::ig
