#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::ig {

// One file in an IGA archive.
struct IgaEntry {
    std::string name;     // as stored (UTF-16 units in the file, here UTF-8)
    uint64_t offset = 0;  // where its data starts in the archive file
    uint32_t size = 0;
};

// An Innocent Grey "IGA0" archive (bgimage.iga, script.iga, voice.iga, ...), as Himorogi.dll's
// iga::IGAFileSystem reads it (open at 0x1001c7b0):
//   +0 "IGA0", +4 u32 (never read), +8 u16 version, +0xA u16, +0xC u32 (never read);
//   at 0x10 a varint byte count and that many bytes of index: varint triples (name offset in
//   characters, data offset, size); then a varint byte count and that many bytes of names, one
//   varint per UTF-16 unit, name i running from its offset to the next entry's.
// A varint (0x1001ae20) is big-endian groups of 7 bits: v = (v << 7) | byte until bit 0 of a byte
// is set; the value is v >> 1. Data offsets count from the end of the names.
// Versions 1 and 2 use this layout; version 2 also scrambles each entry's data (unscramble()).
// Himorogi has a second, older layout for other versions (u32 counts, NUL-terminated UTF-16 names);
// no Flowers archive uses it, and it is not read here.
class IgaArchive {
public:
    // Reads the index; throws nyan::Error if the file is not an IGA0 archive of version 1 or 2.
    IgaArchive(std::shared_ptr<RandomAccessFile> file, std::string name);

    const std::string& name() const { return name_; }
    uint16_t version() const { return version_; }
    uint64_t dataBase() const { return dataBase_; }
    const std::vector<IgaEntry>& entries() const { return entries_; }
    const RandomAccessFile& file() const { return *file_; }

    // The entry of this name, compared without regard to ASCII case; nullptr if none.
    const IgaEntry* find(std::string_view name) const;

    // The entry's data as the game sees it (unscrambled).
    Bytes read(const IgaEntry& entry) const;
    // `length` bytes of the entry's data from `offset`, unscrambled.
    void readAt(const IgaEntry& entry, uint64_t offset, void* dst, size_t length) const;
    // The entry's data as a file, unscrambled as it is read (movies stream from it).
    std::shared_ptr<RandomAccessFile> open(const IgaEntry& entry) const;

private:
    std::shared_ptr<RandomAccessFile> file_;
    std::string name_;
    uint16_t version_ = 0;
    uint64_t dataBase_ = 0;
    std::vector<IgaEntry> entries_;
    std::unordered_map<std::string, size_t> byLowerName_;
};

// True if the file starts with "IGA0".
bool isIgaArchive(const RandomAccessFile& file);

// Undoes version 2's scrambling of `n` bytes that start `index` bytes into an entry: byte i of an
// entry is XORed with key[(i + 1) & 0x3FF] of a 1024-byte table holding k + 1 at k (Himorogi.dll
// 0x1001c4b0, table built at 0x1001b100), which is (i + 2) & 0xFF.
void unscramble(uint8_t* data, size_t n, uint64_t index);

// Reads one varint at `p` (Himorogi.dll 0x1001ae20). Advances `p`; throws nyan::Error past `end`.
uint32_t readVarint(const uint8_t*& p, const uint8_t* end);

}  // namespace nyan::ig
