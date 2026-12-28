#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

// The picture of a save (dataNNN.thm): the frame on show, made small by the exe's own scaler and kept as a PNG.
// How the frame is caught, without the black bars of a window: withoutLetterbox() and toDib24() in draw.hpp.

// Pixels as a PNG holds them: rows from the top, without padding.
struct ThumbnailImage {
    int width = 0, height = 0;
    int channels = 3;  // 3: R G B, 4: R G B A, 1: a place in the palette
    Bytes pixels;
    std::vector<std::array<uint8_t, 4>> palette;  // one channel only: R G B A

    bool empty() const { return pixels.empty(); }
};

// How large the saves' pictures are, which is all the games differ in: a constant in each game's own definitions. The
// pages that show saves draw them in this size too.
struct ThumbnailRules {
    int width = 0, height = 0;

    static ThumbnailRules kanon();          // 222 x 125, Kanon.exe 0x1402f3070
    static ThumbnailRules cartagra();       // 328 x 184, CARTAGRA.exe 0x140355d30
    static ThumbnailRules summerPockets();  // Data: 320 x 180, by the files it writes
    static ThumbnailRules air();            // 222 x 125, AIR.exe 0x1402f1e50
    static ThumbnailRules lunaria();        // 408 x 230, LUNARiA.exe 0x1402de920
    // fitted: 368 x 208, the frame its save page has for a slot without a save. That frame is just as large as the
    // thumbnails in Kanon, AIR, LUNARiA and Summer Pockets (not checked in LOOPERS.exe, no save of it at hand).
    static ThumbnailRules loopers();
    static ThumbnailRules littleBusters();  // 228 x 128, LITBUS_WIN32.exe 0x513180
};
ThumbnailRules thumbnailRulesFor(LucaGame game);  // Kanon's for an unknown one

// The exe's scaler: a windowed sine with three lobes, first the rows, then the columns, each channel held between the
// smallest and the largest value of the pixels it stands for. `from` has three channels, in any order. With the size
// it has already the picture stays as it is. Kanon.exe 0x14025dbe0, CARTAGRA.exe 0x1402c1780, LUNARiA.exe 0x140254fd0,
// AIR.exe 0x14025e3f0.
ThumbnailImage scaleThumbnail(const ThumbnailImage& from, int width, int height);

// The bitmap file the exe keeps the frame in (24 bits, rows from the bottom, B G R) as an image, and its rows
// alone, as toDib24() makes them.
ThumbnailImage fromDib24(ByteSpan rows, int width, int height);

// A PNG as the exe has libpng write it: eight bits a channel, not interlaced, for each row the filter whose
// differences are the smallest, compressed with zlib's level 6, IDAT chunks of 8192 bytes and nothing else. Kanon.exe
// 0x14025b1b0, CARTAGRA.exe 0x1402beb30, LUNARiA.exe 0x140252270, AIR.exe 0x14025b770.
// Data: with zlib 1.3.1 a file from the PC (SummerPocketsRB.exe) comes out byte for byte. Other zlibs, as Android's,
// may pack the same rows otherwise; what is read back is the same.
Bytes writeThumbnail(const ThumbnailImage& image);

// The other way round: what the exe reads back with libpng (Kanon.exe 0x140286f00, CARTAGRA.exe 0x1402ea000,
// LUNARiA.exe 0x140276a70, AIR.exe 0x1402877a0). Fails (nyan::Error) where the exe has no picture: on what is no PNG, is
// cut off before the end of the last row's chunk or doesn't unpack. Like the exe it takes little notice of the chunks'
// own check values.
// Also on what the exe could read but nothing writes: other than eight bits a channel, grey or interlaced pictures.
ThumbnailImage readThumbnail(ByteSpan png);

}  // namespace nyan::luca
