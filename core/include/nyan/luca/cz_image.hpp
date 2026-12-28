#pragma once

#include <array>
#include <cstdint>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// The header of a Luca System picture ("CZ0" to "CZ5", class cCz), read at Kanon.exe 0x140262060, CARTAGRA.exe
// 0x1402c6000:
//   +0x00 "CZ0".."CZ5" and a 0    how the pixels are packed (CzImage)
//   +0x04 i32                     header length L; a field that would end after it reads as 0
//   +0x08 i16, i16                size of the stored pixels; the width is often rounded up to a multiple of 8
//   +0x0c i8, i8, i8, i8          bits per pixel (a negative number means the same), 0, kind, skipped
//   +0x10 i16, i16                where the picture sits in its canvas
//   +0x14 i16, i16                the size to show: the stored one without the rounding
//   +0x18 i16, i16                size of the canvas
//   +0x1c i16, i16                a point of the canvas that placing counts from (a figure's middle, say)
//   +0x20 i16, i16                0 in every file, never used
//   +L    palette, R G B A:       16 colours for 4 bits, 256 for 8 bits, else none
//   then the pixels, packed
// Font sheets have the first 0x12 bytes only.
struct CzHeader {
    int version = 0;      // the digit in the string
    uint32_t length = 0;  // L
    int width = 0, height = 0;
    int depth = 0;  // as stored, with its sign
    int kind = 0;   // 2: the palette is B G R A; 3, 4, 6: as above. Other palette pictures the exe can't use. (CzRules)
    int left = 0, top = 0;
    int shownWidth = 0, shownHeight = 0;
    int canvasWidth = 0, canvasHeight = 0;
    int anchorX = 0, anchorY = 0;

    int bitsPerPixel() const { return depth < 0 ? -depth : depth; }
};

// What the exe's texture holds (cTexture +0x78 has the same numbers).
enum class CzFormat : int8_t {
    Color = 0x20,  // R G B A
    Indexed = 8,   // one byte per pixel, a number in the palette
    Indexed4 = 4,  // the same, from 4 bits
    Alpha = -8,    // the same, white in every colour of the palette: neighbours may be blended before the palette
                   // is looked up. The exe's font loader treats the (Indexed) font sheets as this, too.
};

// A picture with the very bytes the exe puts in its textures (Kanon.exe 0x14029e9a0, CARTAGRA.exe 0x1403031e0): nothing
// is multiplied by alpha, scaled or cut up. An indexed picture is a texture of numbers plus one of 256 x 1 colours, so
// only the colour looked up may be filtered, not the number (but see Alpha).
struct CzImage {
    CzHeader header;
    CzFormat format = CzFormat::Color;
    Bytes pixels;                          // top row first, width * height * (4 or 1) bytes without padding
    std::array<uint8_t, 0x400> palette{};  // 256 times R G B A; all 0 for Color
    size_t consumed = 0;                   // how much of the data the picture took: its whole file, in the games

    size_t bytesPerPixel() const { return format == CzFormat::Color ? 4 : 1; }
};

// LITBUS_WIN32.exe, whose class cCz is older (0x4e4aa0, 0x4e4c90, 0x4e4e40, 0x4e5780, textures 0x4f8860), reads the kinds
// differently:
//   CZ0 to CZ3 only. CZ2 has the blocks of CZ1 and a row filter that adds whole numbers of 32 bits (no file of the game).
//   8 bits: kind 0 has a palette B G R A, whose alpha is 255 everywhere if it is 0 everywhere; kind 3 one as above, and
//   the picture counts as Alpha if the palette is all black, all white or a ramp of greys with alpha.
//   4 bits: kinds 0 and 3 (no file either).
struct CzRules {
    bool early = false;
};

// True if the data starts with "CZ0" to "CZ5" (in any case, as the exe compares it).
bool isCz(ByteSpan data);

// Reads the header alone; `data` may be the first 0x40 bytes of the file. Throws nyan::Error if it is no CZ picture.
CzHeader readCzHeader(ByteSpan data);

// Decodes a picture on up to `threads` threads (this one included; small ones take one). `into` may hold an older
// picture, whose memory is used again. Throws nyan::Error on damaged data and on kinds the exe can't use.
void decodeCz(ByteSpan data, CzImage& into, unsigned threads = 1, CzRules rules = {});
CzImage decodeCz(ByteSpan data, unsigned threads = 1, CzRules rules = {});

}  // namespace nyan::luca
