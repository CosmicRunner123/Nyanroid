#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::luca {

struct ExeSection {
    std::string name;
    uint64_t address = 0;  // in memory, at the preferred base
    uint32_t size = 0;     // in memory
    uint64_t fileOffset = 0;
    uint32_t fileSize = 0;  // what lies past it is 0 when the exe starts
};

// Where a stretch of the build whose addresses the engine knows stands in another build of the same exe.
struct ExeMove {
    uint64_t first = 0, last = 0;  // the known build's addresses, last not included
    int64_t shift = 0;             // added to them, they are this build's
};

// One resource. Types and ids are numbers or names; a number is written "#16".
struct ExeResource {
    std::string type;
    std::string id;
    uint16_t language = 0;
    uint64_t address = 0;
    uint32_t size = 0;
};

// The exe's version resource (VERSIONINFO).
struct ExeVersion {
    std::array<uint16_t, 4> file{};     // 1.5.0.6 = {1, 5, 0, 6}
    std::array<uint16_t, 4> product{};
    std::vector<std::pair<std::string, std::string>> strings;  // of the first language: ProductName, FileVersion, ...

    std::string text(std::string_view key) const;  // "" if there is none
    std::string fileText() const;                  // "1.5.0.6", as the engine's log prints it
};

// A Windows exe, of 64 or 32 bits, as a file to look things up in: what the engine keeps in the exe (tables, names, pictures,
// shaders) is read from the player's own copy, so none of it is part of Nyanroid. Addresses are the ones the exe is
// linked for. Only the headers are read at the start.
//
// SummerPocketsRB.exe stores its code encrypted; its data sections and resources are plain.
//
// Of some games more than one build is known. The engine names places by their addresses in one of them; for another one,
// read() and its kin look up in a list where the place stands there. What isn't in the list can't be read. An address that
// comes out of the exe itself, from pointer() or here(), is marked as such and needs no list.
class ExeImage {
public:
    // Throws nyan::Error if the file is not an exe for x64 or x86 or its headers are damaged.
    // The list of moved places is the one that belongs to the exe's timestamp, unless another is given.
    ExeImage(std::shared_ptr<RandomAccessFile> file, std::string name, std::span<const ExeMove> moves = {});

    const std::string& name() const { return name_; }
    uint64_t base() const { return base_; }
    uint32_t timestamp() const {
        return timestamp_;
    }  // seconds since 1970, from the linker: tells one build from another
    // 8 or 4 bytes: how far apart the entries of a table of pointers are.
    unsigned pointerSize() const { return pointerSize_; }
    const std::vector<ExeSection>& sections() const { return sections_; }

    // Whether the bytes lie in one section, and the place is known in this build.
    bool contains(uint64_t address, uint64_t length) const;
    // The bytes as they are when the exe starts; throws nyan::Error if they don't lie in one section.
    Bytes read(uint64_t address, size_t length) const;
    uint8_t u8(uint64_t address) const { return read(address, 1)[0]; }
    uint16_t u16(uint64_t address) const { return readLE16(read(address, 2).data()); }
    uint32_t u32(uint64_t address) const { return readLE32(read(address, 4).data()); }
    int32_t i32(uint64_t address) const { return static_cast<int32_t>(u32(address)); }
    uint64_t u64(uint64_t address) const;
    // This build's own address, in the form the functions here take; 0 stays 0.
    // Marks an address as the exe's own, whatever build the lists of moves are for.
    static constexpr uint64_t kHere = uint64_t{1} << 63;
    uint64_t here(uint64_t own) const { return own == 0 || moves_.empty() ? own : own | kHere; }
    // What the file holds of a section.
    Bytes read(const ExeSection& section) const {
        return read(here(section.address), section.size < section.fileSize ? section.size : section.fileSize);
    }
    // An address as the exe stores it, of pointerSize() bytes, ready to be read from.
    uint64_t pointer(uint64_t address) const;
    float f32(uint64_t address) const;
    double f64(uint64_t address) const;
    // The string at the address, up to its 0; throws if it doesn't end in its section. At address 0 there is
    // none: an empty one.
    std::string string(uint64_t address) const;
    // The same for UTF-16, as UTF-8.
    std::string wideString(uint64_t address) const;

    const std::vector<ExeResource>& resources() const { return resources_; }
    // The first resource of this type and id, compared without regard to ASCII case; nullptr if there is none.
    const ExeResource* resource(std::string_view type, std::string_view id) const;
    Bytes read(const ExeResource& resource) const { return read(resource.address, resource.size); }
    // The resource as a file that reads from the exe.
    std::shared_ptr<RandomAccessFile> open(const ExeResource& resource) const;

    // All zeros if the exe has none.
    const ExeVersion& version() const { return version_; }

private:
    // This build's address of a place; nothing if the list doesn't have all of it.
    std::optional<uint64_t> own(uint64_t address, uint64_t length) const;
    const ExeSection* sectionOf(uint64_t address, uint64_t length) const;
    void readResources(uint64_t address, uint32_t size);

    std::shared_ptr<RandomAccessFile> file_;
    std::string name_;
    uint64_t base_ = 0;
    uint32_t timestamp_ = 0;
    unsigned pointerSize_ = 8;
    std::span<const ExeMove> moves_;  // in order; empty for the build the addresses are from
    std::vector<ExeSection> sections_;
    std::vector<ExeResource> resources_;
    ExeVersion version_;
};

// Reads a VERSIONINFO resource; throws nyan::Error if it is damaged.
ExeVersion readExeVersion(ByteSpan data);

// UTF-16 to UTF-8; half a surrogate pair becomes U+FFFD.
std::string utf16ToUtf8(std::u16string_view text);

// ---- Which game an exe is ----

enum class LucaGame { Unknown, Kanon, Cartagra, SummerPocketsRB, Air, Lunaria, Loopers, LittleBusters, Harmonia, SnowGlobe, KousaiToshi };

// How many languages the game knows: the numbers up to which its loops over them run (planetarian_SnowGlobe.exe 0x140095e50).
constexpr int languageCount(LucaGame game) { return game == LucaGame::SnowGlobe ? 5 : 3; }

struct LucaExe {
    LucaGame game = LucaGame::Unknown;
    // A build whose code was read. Any other build of the same game keeps its tables at other addresses, so nothing
    // may be looked up by address there.
    bool knownBuild = false;
    // SummerPocketsRB.exe 2.4.2.3 plays the game's second edition. Data: its plain sections name SCRIPT2.PAK and PARAM2.PAK where every
    // other build's have SCRIPT.PAK and PARAM.PAK.
    bool secondEdition = false;
    bool newerPictures = false;  // the three newer builds of SummerPocketsRB.exe, whose menus' pictures have other numbers
};

// Goes by the product name in the version resource, and by the timestamp for the build.
LucaExe identifyExe(const ExeImage& exe);

// Whether the exe holds the engine's shader archive (resource type "PAK", id 134), as every 64-bit Luca System exe does.
// LITBUS_WIN32.exe, which reads loose files, goes by its product name.
bool isLucaExe(const ExeImage& exe);

// The Luca System exe in the game's folder; "" if there is none. A game folder can hold other exes too.
std::string findLucaExe(const GameFolder& folder);

}  // namespace nyan::luca
