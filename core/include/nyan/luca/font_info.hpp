#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// Where a glyph goes on its line, in pixels of the font's size.
struct FontGlyph {
    int16_t bearing = 0;  // from the pen to the left edge of its picture
    int16_t advance = 0;  // from the pen to the next one
    int16_t shift = 0;    // its picture sits that much lower
};

// One font size's description, a file of the archives named *__INFO.PAK (loader Kanon.exe 0x1400f1710, CARTAGRA.exe
// 0x140149740):
//   u16 size, u16 cell, u16 columns, u16 count
//   count x { i8 bearing, i8 advance, i8 shift }
//   u16[65536]                          glyph number by UTF-16 unit, 0 = the font has no such character
//   { i8 bearing, i8 advance }[65536]   the same numbers by character, for characters that aren't full width; not read
// The glyphs' pictures are in one CZ2 file per typeface, at the same place in the typeface's own archive: `columns` of
// them in a row, each size x size pixels in a cell of cell x cell; white, with the glyph's shape in the alpha.
//
// KOUSAI_TOSHI.exe (0x140121bb0) has count x { i16 advance, i16 bearing, i16 shift } in sixteenths of a pixel instead, and its
// pictures are as high as their cells but for a pixel: the characters may reach out of their size.
class FontInfo {
public:
    enum class Form {
        Plain,
        Early,      // LITBUS_WIN32.exe
        Sixteenths  // KOUSAI_TOSHI.exe
    };
    // Bytes missing at the end count as 0, as in the exe. Throws nyan::Error without a header or with 0 columns.
    // Early: the files of LITBUS_WIN32.exe (0x4456a0) have no `columns`; it takes the width of the sheet for that, and
    // columns() is 0. Its glyphs may be one pixel wider than their size, and it does not care for a missing minus.
    explicit FontInfo(ByteSpan data, Form form = Form::Plain);

    int size() const { return size_; }
    int cell() const { return cell_; }
    int columns() const { return columns_; }

    size_t glyphCount() const { return glyphs_.size(); }
    // The glyph for a character; 0 if the font has none.
    uint16_t glyphIndex(char16_t c) const { return map_[c]; }
    // All 0 for a number past the last glyph.
    const FontGlyph& glyph(uint16_t index) const { return index < glyphs_.size() ? glyphs_[index] : kNone; }
    // Its picture's top left corner in the sheet; size() pixels wide and high.
    int sheetX(uint16_t index) const { return index % columns_ * cell_; }
    int sheetY(uint16_t index) const { return index / columns_ * cell_; }

    // How much of the file was read.
    size_t consumed() const { return consumed_; }

private:
    static constexpr FontGlyph kNone{};

    int size_ = 0;
    int cell_ = 0;
    int columns_ = 0;
    std::vector<FontGlyph> glyphs_;
    std::vector<uint16_t> map_;
    size_t consumed_ = 0;
};

}  // namespace nyan::luca
