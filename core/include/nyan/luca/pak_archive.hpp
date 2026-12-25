#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::luca {

// One file in a PAK archive. File number i of the archive has the id firstId() + i.
struct PakEntry {
    std::string name;     // as stored (UTF-8), without the archive's name prefix; "" if hasNames() is false
    uint64_t offset = 0;  // where its data starts in the archive file
    uint32_t length = 0;  // 0 = an empty slot: the archive says nothing about this id
};

// A table with one little-endian value per file, stored in the archive's header (class cPak's "extension").
struct PakExtension {
    int id = 0;     // what the values are: see FileKind's managers in game_files.hpp
    int bytes = 0;  // per file: 1, 2, 4 or 8
    Bytes data;     // count() * bytes
};

// What the archives of placed pictures keep per file: six words, of which the exe uses four.
// [0], [1] = the picture's width and height, [4], [5] = two more values (0 in every archive so far).
using PakPictureInfo = std::array<int16_t, 6>;

// A Luca System archive (SCRIPT.PAK, BGCG.PAK, VOICE.PAK, ...), as the exe's header parser reads it
// (Kanon.exe 0x1400ea040, CARTAGRA.exe 0x1401411f0):
//   u32 header length, u32 count, u32 first id, u32 block size, u32 offset of the name prefix, 12 bytes that are
//   skipped, i8 number of extensions, u8 flags, then {u8 id, u8 bytes per file, u32 offset} per extension; up to the
//   next multiple of 4; u32 offset of the names, then {u32 block, u32 length} per file, and with flag bit 0 the six
//   words of PakPictureInfo per file.
// Offsets count from the start of the header, and a file's data starts at block * block size. The names are strings
// ended by a 0, one after another; flag bit 1 says they are UTF-8, which every archive so far has set.
// The data itself is neither packed nor encrypted.
class PakArchive {
public:
    // Reads the header only; throws nyan::Error if it is damaged.
    PakArchive(std::shared_ptr<RandomAccessFile> file, std::string name);

    const std::string& name() const { return name_; }
    const RandomAccessFile& file() const { return *file_; }
    uint32_t headerLength() const { return headerLength_; }
    uint32_t firstId() const { return firstId_; }
    uint32_t blockSize() const { return blockSize_; }
    uint8_t flags() const { return flags_; }
    // Put in front of the names when files are looked up by name; only the archive of small parts has one.
    const std::string& namePrefix() const { return namePrefix_; }

    size_t count() const { return entries_.size(); }
    bool hasNames() const { return hasNames_; }
    const std::vector<PakEntry>& entries() const { return entries_; }
    // The number of the file with this name (without the prefix), compared without regard to ASCII case; the last one
    // if there are several, as in the exe's name map.
    std::optional<size_t> find(std::string_view name) const;

    const std::vector<PakExtension>& extensions() const { return extensions_; }
    const PakExtension* extension(int id) const;  // nullptr if the archive doesn't have it
    // The value of file `index`, zero-extended; 0 if the archive doesn't have the extension.
    uint64_t extensionValue(int id, size_t index) const;
    // Empty, or one per file.
    const std::vector<PakPictureInfo>& pictureInfo() const { return pictureInfo_; }

    // The file's data. Reading is safe from several threads at once.
    Bytes read(size_t index) const;
    // The same as a file that reads from the archive (sounds and movies stream from it).
    std::shared_ptr<RandomAccessFile> open(size_t index) const;

private:
    const PakEntry& entry(size_t index) const;

    std::shared_ptr<RandomAccessFile> file_;
    std::string name_;
    std::string namePrefix_;
    uint32_t headerLength_ = 0;
    uint32_t firstId_ = 0;
    uint32_t blockSize_ = 0;
    uint8_t flags_ = 0;
    bool hasNames_ = false;
    std::vector<PakEntry> entries_;
    std::vector<PakExtension> extensions_;
    std::vector<PakPictureInfo> pictureInfo_;
    std::unordered_map<std::string, size_t> byLowerName_;
};

// A part of a file as a file of its own.
std::shared_ptr<RandomAccessFile> openPart(std::shared_ptr<const RandomAccessFile> file, uint64_t offset,
                                           uint64_t length);

}  // namespace nyan::luca
