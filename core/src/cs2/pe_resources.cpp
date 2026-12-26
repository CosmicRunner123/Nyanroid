#include "nyan/cs2/pe_resources.hpp"

#include <algorithm>
#include <cstring>
#include <vector>

namespace nyan::cs2 {
namespace {

struct Section {
    uint32_t virtualAddress;
    uint32_t virtualSize;
    uint32_t rawOffset;
    uint32_t rawSize;
};

// ByteReader's part that is needed here, over a file from `base` on.
class Reader {
public:
    Reader(const PagedBytes& file, size_t base, const char* what) : file_(file), base_(base), size_(file.size() - base), what_(what) {}
    size_t pos() const { return pos_; }
    void seek(size_t pos) {
        if (pos > size_) overrun(pos);
        pos_ = pos;
    }
    void skip(size_t n) {
        if (n > size_ - pos_) overrun(pos_);
        pos_ += n;
    }
    uint8_t u8() {
        if (pos_ >= size_) overrun(pos_);
        return file_[base_ + pos_++];
    }
    uint16_t u16() {
        const uint16_t lo = u8();
        return static_cast<uint16_t>(lo | (u8() << 8));
    }
    uint32_t u32() {
        const uint32_t lo = u16();
        return lo | (static_cast<uint32_t>(u16()) << 16);
    }

private:
    [[noreturn]] void overrun(size_t at) const { fail("Unexpected end of " + std::string(what_) + " at offset " + std::to_string(at)); }

    const PagedBytes& file_;
    size_t base_, size_, pos_ = 0;
    const char* what_;
};

class PeImage {
public:
    explicit PeImage(const PagedBytes& image) {
        Reader r(image, 0, "PE image");
        if (r.u16() != 0x5A4D) fail("Not a PE executable (missing MZ)");
        r.seek(0x3C);
        uint32_t peOffset = r.u32();
        r.seek(peOffset);
        if (r.u32() != 0x00004550) fail("Not a PE executable (missing PE signature)");
        r.skip(2);  // machine
        uint16_t sectionCount = r.u16();
        r.skip(12);
        uint16_t optionalSize = r.u16();
        r.skip(2);  // characteristics
        size_t optionalStart = r.pos();
        uint16_t magic = r.u16();
        size_t dataDirOffset;
        if (magic == 0x10B) dataDirOffset = 96;        // PE32
        else if (magic == 0x20B) dataDirOffset = 112;  // PE32+
        else fail("Unknown PE optional header magic");
        r.seek(optionalStart + dataDirOffset - 4);
        uint32_t dirCount = r.u32();
        if (dirCount > 2) {
            r.seek(optionalStart + dataDirOffset + 2 * 8);  // IMAGE_DIRECTORY_ENTRY_RESOURCE
            resourceRva_ = r.u32();
            resourceSize_ = r.u32();
        }
        r.seek(optionalStart + optionalSize);
        for (uint16_t i = 0; i < sectionCount; ++i) {
            r.skip(8);  // name
            Section s{};
            s.virtualSize = r.u32();
            s.virtualAddress = r.u32();
            s.rawSize = r.u32();
            s.rawOffset = r.u32();
            r.skip(16);
            sections_.push_back(s);
        }
    }

    uint32_t resourceRva() const { return resourceRva_; }
    uint32_t resourceSize() const { return resourceSize_; }

    size_t rvaToOffset(uint32_t rva) const {
        for (const auto& s : sections_) {
            uint32_t extent = std::max(s.virtualSize, s.rawSize);
            if (rva >= s.virtualAddress && rva < s.virtualAddress + extent) {
                return static_cast<size_t>(rva - s.virtualAddress) + s.rawOffset;
            }
        }
        fail("PE RVA out of range");
    }

private:
    uint32_t resourceRva_ = 0;
    uint32_t resourceSize_ = 0;
    std::vector<Section> sections_;
};

// Reads a UTF-16 length-prefixed resource name, returning it as ASCII (non-ASCII -> '?').
std::string readResourceName(Reader& r, size_t offset) {
    r.seek(offset);
    uint16_t len = r.u16();
    std::string s;
    for (uint16_t i = 0; i < len; ++i) {
        uint16_t ch = r.u16();
        s += ch < 0x80 ? static_cast<char>(ch) : '?';
    }
    return s;
}

// Returns the offset-in-resource-section of the child entry matching `name`
// (or the first entry when name is empty), with its high "is directory" bit preserved.
std::optional<uint32_t> findChild(Reader& r, size_t dirOffset, const std::string& name) {
    r.seek(dirOffset + 12);
    uint16_t namedCount = r.u16();
    uint16_t idCount = r.u16();
    size_t entriesStart = r.pos();
    for (uint32_t i = 0; i < static_cast<uint32_t>(namedCount) + idCount; ++i) {
        r.seek(entriesStart + i * 8);
        uint32_t nameField = r.u32();
        uint32_t target = r.u32();
        if (name.empty()) return target;
        if (nameField & 0x80000000) {
            size_t save = r.pos();
            std::string entryName = readResourceName(r, nameField & 0x7FFFFFFF);
            r.seek(save);
            if (entryName == name) return target;
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<Bytes> findPeResource(const PagedBytes& image, const std::string& type, const std::string& name) {
    PeImage pe(image);
    if (pe.resourceRva() == 0) return std::nullopt;
    size_t base = pe.rvaToOffset(pe.resourceRva());
    if (base >= image.size()) fail("PE resource section out of range");
    Reader r(image, base, "PE resources");

    auto typeEntry = findChild(r, 0, type);
    if (!typeEntry || !(*typeEntry & 0x80000000)) return std::nullopt;
    auto nameEntry = findChild(r, *typeEntry & 0x7FFFFFFF, name);
    if (!nameEntry || !(*nameEntry & 0x80000000)) return std::nullopt;
    auto langEntry = findChild(r, *nameEntry & 0x7FFFFFFF, "");
    if (!langEntry || (*langEntry & 0x80000000)) return std::nullopt;

    r.seek(*langEntry);
    uint32_t dataRva = r.u32();
    uint32_t dataSize = r.u32();
    size_t offset = pe.rvaToOffset(dataRva);
    if (offset + dataSize > image.size()) fail("PE resource data out of range");
    Bytes out(dataSize);
    for (uint32_t i = 0; i < dataSize; ++i) out[i] = image[offset + i];
    return out;
}

uint64_t peFileVersion(const RandomAccessFile& f) {
    try {
        if (f.size() < 0x40) return 0;
        Bytes dos = f.readAt(0, 0x40);
        if (dos[0] != 'M' || dos[1] != 'Z') return 0;
        uint32_t pe = readLE32(&dos[0x3C]);
        Bytes coff = f.readAt(pe, 24);
        if (std::memcmp(coff.data(), "PE\0\0", 4) != 0) return 0;
        uint16_t sections = static_cast<uint16_t>(coff[6] | (coff[7] << 8));
        uint16_t optSize = static_cast<uint16_t>(coff[20] | (coff[21] << 8));
        const Bytes optional = f.readAt(pe + 24, optSize);
        const Bytes table = f.readAt(pe + 24 + optSize, static_cast<size_t>(sections) * 40);
        const auto fixedInfo = [](const Bytes& data) -> uint64_t {
            for (size_t k = 0; k + 16 <= data.size(); k += 4) {
                if (readLE32(&data[k]) != 0xFEEF04BD) continue;
                return (static_cast<uint64_t>(readLE32(&data[k + 8])) << 32) | readLE32(&data[k + 12]);
            }
            return 0;
        };
        // `size` bytes at a virtual address, empty if the file does not hold them.
        const auto at = [&](uint64_t rva, uint32_t size) -> Bytes {
            for (uint16_t i = 0; i < sections; ++i) {
                const uint8_t* sec = &table[i * 40];
                const uint32_t va = readLE32(sec + 12), rawSize = readLE32(sec + 16), rawOff = readLE32(sec + 20);
                if (rva < va || rva - va + size > rawSize) continue;
                const uint64_t from = rawOff + (rva - va);
                return from + size <= f.size() ? f.readAt(from, size) : Bytes{};
            }
            return {};
        };
        // PE32: the resource directory is data directory 2.
        if (optional.size() >= 96 + 3 * 8 && optional[0] == 0x0B && optional[1] == 0x01) {
            const uint32_t root = readLE32(&optional[96 + 2 * 8]);
            uint32_t node = 0;
            bool found = root != 0;
            for (int level = 0; found && level < 3; ++level) {  // type, name, language
                found = false;
                const Bytes head = at(static_cast<uint64_t>(root) + node, 16);
                if (head.empty()) break;
                const uint32_t count = (head[12] | (head[13] << 8)) + (head[14] | (head[15] << 8));
                const Bytes entries = at(static_cast<uint64_t>(root) + node + 16, count * 8);
                for (uint32_t i = 0; i * 8 + 8 <= entries.size(); ++i) {
                    if (level == 0 && readLE32(&entries[i * 8]) != 16) continue;
                    const uint32_t to = readLE32(&entries[i * 8 + 4]);
                    if ((to >> 31) != (level < 2 ? 1u : 0u)) break;
                    node = to & 0x7FFFFFFF;
                    found = true;
                    break;
                }
            }
            if (found) {
                const Bytes entry = at(static_cast<uint64_t>(root) + node, 16);
                if (!entry.empty()) {
                    const uint32_t size = std::min<uint32_t>(readLE32(&entry[4]), 0x10000);
                    if (uint64_t v = fixedInfo(at(readLE32(&entry[0]), size))) return v;
                }
            }
        }
        for (uint16_t i = 0; i < sections; ++i) {
            const uint8_t* sec = &table[i * 40];
            if (std::memcmp(sec, ".rsrc", 5) != 0) continue;
            uint32_t rawSize = readLE32(sec + 16), rawOff = readLE32(sec + 20);
            if (static_cast<uint64_t>(rawOff) + rawSize > f.size()) return 0;
            if (uint64_t v = fixedInfo(f.readAt(rawOff, rawSize))) return v;
        }
    } catch (const std::exception&) {
    }
    return 0;
}

}  // namespace nyan::cs2
