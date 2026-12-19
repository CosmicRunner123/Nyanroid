#include "nyan/ig/pe_image.hpp"

#include <cctype>
#include <cstring>

namespace nyan::ig {

std::optional<PeImage> PeImage::parse(Bytes image) {
    if (image.size() < 0x40 || image[0] != 'M' || image[1] != 'Z') return std::nullopt;
    const uint32_t pe = readLE32(&image[0x3c]);
    if (pe > image.size() || image.size() - pe < 24 || std::memcmp(&image[pe], "PE\0\0", 4) != 0) return std::nullopt;
    const uint16_t sectionCount = readLE16(&image[pe + 6]);
    const uint16_t optionalSize = readLE16(&image[pe + 20]);
    const size_t optional = pe + 24;
    if (image.size() < optional + 32 || readLE16(&image[optional]) != 0x10b) return std::nullopt;  // PE32 only
    PeImage out;
    out.timestamp_ = readLE32(&image[pe + 8]);
    out.imageBase_ = readLE32(&image[optional + 28]);
    if (optionalSize >= 96 && image.size() >= optional + 96) {
        const uint32_t count = readLE32(&image[optional + 92]);
        for (uint32_t i = 0; i < count && i < 16 && optional + 96 + 8 * (i + 1) <= image.size(); ++i) {
            out.directories_.push_back({readLE32(&image[optional + 96 + 8 * i]), readLE32(&image[optional + 100 + 8 * i])});
        }
    }
    const size_t table = optional + optionalSize;
    if (table + size_t{40} * sectionCount > image.size()) return std::nullopt;
    for (uint16_t i = 0; i < sectionCount; ++i) {
        const uint8_t* s = &image[table + size_t{40} * i];
        Section sec;
        sec.name.assign(reinterpret_cast<const char*>(s), strnlen(reinterpret_cast<const char*>(s), 8));
        sec.virtualSize = readLE32(s + 8);
        sec.virtualAddress = readLE32(s + 12);
        sec.fileSize = readLE32(s + 16);
        sec.fileOffset = readLE32(s + 20);
        out.sections_.push_back(sec);
    }
    out.image_ = std::move(image);
    return out;
}

const PeImage::Section* PeImage::section(const std::string& name) const {
    for (const auto& s : sections_) {
        if (s.name == name) return &s;
    }
    return nullptr;
}

std::optional<size_t> PeImage::offsetOf(uint32_t va) const {
    if (va < imageBase_) return std::nullopt;
    const uint32_t rva = va - imageBase_;
    for (const auto& s : sections_) {
        if (rva >= s.virtualAddress && rva - s.virtualAddress < s.fileSize) {
            const size_t off = size_t{s.fileOffset} + (rva - s.virtualAddress);
            if (off < image_.size()) return off;
        }
    }
    return std::nullopt;
}

std::optional<uint32_t> PeImage::read32(uint32_t va) const {
    auto off = offsetOf(va);
    if (!off || *off + 4 > image_.size()) return std::nullopt;
    return readLE32(&image_[*off]);
}

std::optional<uint8_t> PeImage::read8(uint32_t va) const {
    auto off = offsetOf(va);
    if (!off) return std::nullopt;
    return image_[*off];
}

std::string PeImage::asciiAt(uint32_t va) const {
    auto off = offsetOf(va);
    std::string out;
    if (!off) return out;
    for (size_t i = *off; i < image_.size() && image_[i] != 0; ++i) out += static_cast<char>(image_[i]);
    return out;
}

std::vector<PeImage::Export> PeImage::exports() const {
    std::vector<Export> out;
    if (directories_.empty() || directories_[0].rva == 0) return out;
    const uint32_t dir = imageBase_ + directories_[0].rva;
    auto base = read32(dir + 16), count = read32(dir + 24), functions = read32(dir + 28), names = read32(dir + 32),
         ordinals = read32(dir + 36);
    if (!base || !count || !functions || !names || !ordinals) return out;
    for (uint32_t i = 0; i < *count; ++i) {
        auto nameRva = read32(imageBase_ + *names + 4 * i);
        auto ordOff = offsetOf(imageBase_ + *ordinals + 2 * i);
        if (!nameRva || !ordOff || *ordOff + 2 > image_.size()) break;
        const uint16_t index = readLE16(&image_[*ordOff]);
        auto fn = read32(imageBase_ + *functions + 4 * index);
        if (!fn) break;
        out.push_back({asciiAt(imageBase_ + *nameRva), imageBase_ + *fn, *base + index});
    }
    return out;
}

std::vector<std::string> PeImage::delayImports(const std::string& dll) const {
    std::vector<std::string> out;
    if (directories_.size() <= 13 || directories_[13].rva == 0) return out;
    auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    // IMAGE_DELAYLOAD_DESCRIPTOR: attributes, name, module handle, IAT, INT, ... (32 bytes); RVAs
    // when attribute bit 0 is set (MSVC 2008), virtual addresses otherwise.
    for (uint32_t d = imageBase_ + directories_[13].rva;; d += 32) {
        auto attributes = read32(d), name = read32(d + 4), names = read32(d + 16);
        if (!attributes || !name || !names || *name == 0) break;
        const uint32_t rebase = (*attributes & 1) ? imageBase_ : 0;
        if (lower(asciiAt(rebase + *name)) != lower(dll)) continue;
        for (uint32_t i = 0;; ++i) {
            auto thunk = read32(rebase + *names + 4 * i);
            if (!thunk || *thunk == 0) break;
            if (*thunk & 0x80000000u) out.push_back("#" + std::to_string(*thunk & 0xffff));
            else out.push_back(asciiAt(rebase + *thunk + 2));
        }
    }
    return out;
}

std::vector<std::string> PeImage::imports(const std::string& dll) const {
    std::vector<std::string> out;
    if (directories_.size() <= 1 || directories_[1].rva == 0) return out;
    auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    // IMAGE_IMPORT_DESCRIPTOR: OriginalFirstThunk (the names), TimeDateStamp, ForwarderChain, Name, FirstThunk (20
    // bytes, RVAs); a zero entry ends the table. Without OriginalFirstThunk the IAT holds the names.
    for (uint32_t d = imageBase_ + directories_[1].rva;; d += 20) {
        auto originalThunk = read32(d), name = read32(d + 12), firstThunk = read32(d + 16);
        if (!originalThunk || !name || !firstThunk || *name == 0) break;
        if (lower(asciiAt(imageBase_ + *name)) != lower(dll)) continue;
        const uint32_t names = *originalThunk ? *originalThunk : *firstThunk;
        for (uint32_t i = 0;; ++i) {
            auto thunk = read32(imageBase_ + names + 4 * i);
            if (!thunk || *thunk == 0) break;
            if (*thunk & 0x80000000u) out.push_back("#" + std::to_string(*thunk & 0xffff));
            else out.push_back(asciiAt(imageBase_ + *thunk + 2));
        }
    }
    return out;
}

std::vector<std::string> PeImage::wideStrings(size_t minLength) const {
    std::vector<std::string> out;
    std::string run;
    for (size_t i = 0; i + 1 < image_.size(); i += 2) {
        const uint8_t lo = image_[i], hi = image_[i + 1];
        if (hi == 0 && lo >= 0x20 && lo < 0x7f) {
            run += static_cast<char>(lo);
            continue;
        }
        if (hi == 0 && lo == 0 && run.size() >= minLength) out.push_back(run);
        run.clear();
    }
    return out;
}

}  // namespace nyan::ig
