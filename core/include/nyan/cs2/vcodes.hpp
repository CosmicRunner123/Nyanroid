#pragma once

#include <optional>
#include <string>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::cs2 {

// Decrypted codes embedded in a CatSystem2 executable's resources.
struct VCodes {
    std::string vcode;   // V_CODE: game validation
    std::string vcode2;  // V_CODE2: KIF archive table-of-contents key
    std::string sourceFile;  // executable the codes were read from
    // That executable's .cstl reader adds line breaks between a message's parts (CstlJoin): its
    // `\n` strings sit right after the "cstl" file type (Amakano 2, Cyanotype, Happiness 2; not in
    // Nekopara's, Love's Sweet Garnish's or Yukikoi's).
    bool cstlBreaks = false;
    // That executable reads the language tables of text ids (its UTF-16 `language_%s.txt`, the
    // language's table: Love's Sweet Garnish 0x530e20, Nekopara, Amakano 2, Cyanotype, Happiness 2,
    // Yukikoi; not Hatsumira's, Fruit's or the Amakano 1 engines'). See Game::feTextIds_.
    bool languageTables = false;
    uint64_t fileVersion = 0;  // that executable's (peFileVersion)
    bool jpegRedFirst = false;  // that executable exchanges red and blue of JPEG pictures (exchangesJpegColours)

    // Seed used to unobfuscate KIF entry file names.
    uint32_t tocSeed() const;
};

// Extracts V_CODE/V_CODE2 from an executable image. Returns nullopt if the
// image has no V_CODE resources (e.g. a launcher rather than the engine).
std::optional<VCodes> readVCodes(const RandomAccessFile& executable);

// Scans a game folder's .exe/.bin files for the CatSystem2 executable's codes.
// Without `traits` only the codes and the file's name are filled in, for which little of each
// file is read; the rest needs the whole executable.
std::optional<VCodes> findVCodes(const GameFolder& folder, bool traits = true);

// CRC-32 variant CatSystem2 uses to turn a V_CODE string into a 32-bit seed.
uint32_t vcodeSeed(std::string_view code);

}  // namespace nyan::cs2
