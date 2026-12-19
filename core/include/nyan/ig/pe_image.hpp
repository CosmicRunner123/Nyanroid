#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::ig {

// A 32-bit PE file (FLOWERS.exe, plugin/Script.dll, ...) held whole, for the engine to read the
// game's own tables and constants out of. Written for the Flowers modules: PE32 i386 only.
class PeImage {
public:
    struct Section {
        std::string name;
        uint32_t virtualAddress = 0;  // RVA
        uint32_t virtualSize = 0;
        uint32_t fileOffset = 0;
        uint32_t fileSize = 0;
    };

    // Parses the headers; nullopt if `image` is not a PE32 file.
    static std::optional<PeImage> parse(Bytes image);

    const Bytes& bytes() const { return image_; }
    uint32_t imageBase() const { return imageBase_; }
    uint32_t timestamp() const { return timestamp_; }  // PE header, seconds since 1970 (UTC)
    const std::vector<Section>& sections() const { return sections_; }
    const Section* section(const std::string& name) const;

    // The file offset of a virtual address, or nullopt outside the file's sections.
    std::optional<size_t> offsetOf(uint32_t va) const;
    std::optional<uint32_t> read32(uint32_t va) const;
    std::optional<uint8_t> read8(uint32_t va) const;
    // The NUL-terminated ASCII string at a virtual address ("" outside the file).
    std::string asciiAt(uint32_t va) const;

    struct Export {
        std::string name;
        uint32_t address = 0;  // virtual address
        uint32_t ordinal = 0;
    };
    // The export directory's named functions, in name order.
    std::vector<Export> exports() const;
    // The functions a DLL's delay-load imports name from `dll` (compared without case), in table
    // order; ordinal imports as "#<n>".
    std::vector<std::string> delayImports(const std::string& dll) const;
    // The same for the ordinary import directory (IMAGE_IMPORT_DESCRIPTOR).
    std::vector<std::string> imports(const std::string& dll) const;
    // Every run of at least `minLength` printable ASCII UTF-16 units ending in a NUL unit, as the
    // module would pass L"..." strings.
    std::vector<std::string> wideStrings(size_t minLength) const;

private:
    Bytes image_;
    struct Directory {
        uint32_t rva = 0, size = 0;
    };
    uint32_t imageBase_ = 0;
    uint32_t timestamp_ = 0;
    std::vector<Directory> directories_;
    std::vector<Section> sections_;
};

}  // namespace nyan::ig
