#include "nyan/luca/font_info.hpp"

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

// The exe's reader: a value that doesn't fit in what is left is 0 and takes nothing.
struct LenientReader {
    ByteSpan data;
    size_t pos = 0;

    uint8_t u8() { return pos < data.size() ? data[pos++] : uint8_t{0}; }
    uint16_t u16() {
        if (data.size() - pos < 2) return 0;
        const uint16_t v = readLE16(&data[pos]);
        pos += 2;
        return v;
    }
};

}  // namespace

// Kanon.exe 0x1400f1710, CARTAGRA.exe 0x140149740 (the same).
FontInfo::FontInfo(ByteSpan data, Form form) {
    const bool early = form == Form::Early;
    if (data.size() < (early ? 6u : 8u)) fail("Font info: the header is missing");
    LenientReader in{data};
    size_ = in.u16();
    cell_ = in.u16();
    if (!early) columns_ = in.u16();
    glyphs_.resize(in.u16());
    if (columns_ == 0 && !early) fail("Font info: the sheet has no columns");
    // The exe cuts wider advances down to this.
    const int widest = early ? size_ + 1 : size_ + (size_ * 4 + 0x11) / 0x23;
    for (FontGlyph& g : glyphs_) {
        if (form == Form::Sixteenths) {
            g.advance = static_cast<int16_t>(in.u16());
            g.bearing = static_cast<int16_t>(in.u16());
            g.shift = static_cast<int16_t>(in.u16());
            continue;
        }
        g.bearing = static_cast<int8_t>(in.u8());
        g.advance = static_cast<int8_t>(in.u8());
        if (widest < g.advance) g.advance = static_cast<int16_t>(widest);
        g.shift = static_cast<int8_t>(in.u8());
    }
    map_.resize(0x10000);
    for (uint16_t& index : map_) index = in.u16();
    // A font without the full-width minus uses the mathematical one.
    if (!early && map_[0xff0d] == 0 && map_[0x2212] != 0) map_[0xff0d] = map_[0x2212];
    consumed_ = in.pos;
}

}  // namespace nyan::luca
