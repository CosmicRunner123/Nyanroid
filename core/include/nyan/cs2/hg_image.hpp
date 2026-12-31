#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::cs2 {

// Decoded pixels: tightly packed RGBA8, top-down rows, straight (non-premultiplied) alpha.
struct RgbaImage {
    uint32_t width = 0;
    uint32_t height = 0;
    Bytes pixels;
};

// Named point/rect attached to an HG-3 frame (tag "ats####"), e.g. where a manpu sprite goes.
struct HgAttribute {
    uint32_t id;
    int32_t x, y;
    uint32_t width, height;
    uint32_t color;  // 0xAARRGGBB
};

enum class HgEncoding { Standard, Jpeg, JpegWithAlpha, WebP, Unsupported };

struct HgFrame {
    uint32_t id = 0;
    // Condensed image (transparent borders cropped away).
    uint32_t width = 0, height = 0;
    uint32_t bitDepth = 32;
    // Placement of the condensed image inside the full canvas.
    int32_t offsetX = 0, offsetY = 0;
    uint32_t totalWidth = 0, totalHeight = 0;
    bool transparent = false;
    // Anchor point used when drawing in-game.
    int32_t baseX = 0, baseY = 0;
    std::vector<HgAttribute> attributes;

    HgEncoding encoding = HgEncoding::Unsupported;
    std::string unsupportedTag;  // set when encoding == Unsupported

    // Location of the encoded pixel data inside the file (internal use).
    struct Standard {
        size_t dataOffset = 0;
        uint32_t compressedData = 0, decompressedData = 0;
        uint32_t compressedCmd = 0, decompressedCmd = 0;
    } standard;
    size_t blobOffset = 0, blobLength = 0;           // img_jpg / img_wbp payload
    size_t alphaOffset = 0;                          // img_al payload
    uint32_t alphaCompressed = 0, alphaDecompressed = 0;
};

// An HG-2 or HG-3 image file. Parsing only reads frame headers; pixels are
// decoded on demand per frame (from any thread).
class HgImage {
public:
    static HgImage parse(Bytes data);
    // The same image, reading its frame headers now and a frame's data when it is decoded: an
    // animation's file can be 14 MB, its frames 200 KB each. Small files are read whole.
    static HgImage open(std::shared_ptr<const RandomAccessFile> file);

    int version() const { return version_; }  // 2 or 3
    const std::vector<HgFrame>& frames() const { return frames_; }

    // Decodes a frame's condensed image (width x height).
    RgbaImage decode(size_t frameIndex) const;
    // Decodes a frame and places it on its full transparent canvas (totalWidth x totalHeight).
    RgbaImage decodeFull(size_t frameIndex) const;

private:
    template <class Reader>
    static void parseFrames(HgImage& img, Reader& r);
    template <class Reader>
    static void parseHg3(HgImage& img, Reader& r);
    template <class Reader>
    static void parseHg2(HgImage& img, Reader& r, uint32_t type);

    Bytes data_;
    std::shared_ptr<const RandomAccessFile> file_;  // instead of data_
    int version_ = 0;
    std::vector<HgFrame> frames_;
};

// The order of the colours in a game's JPEG pictures. Many engines exchange red and blue after
// the JPEG decoder (Witch's Garden's cs2.exe of 2012, 0x5b534b), so their files are ordinary JPEGs;
// others copy the decoder's bytes as they are (Nekopara's 0x6a1330), so theirs hold blue
// first. `exe` is the engine's program: true if it has the exchange.
bool exchangesJpegColours(ByteSpan exe);
// For every picture decoded from now on; blue first until it is called.
void setJpegRedFirst(bool redFirst);

// Core of the standard HG encoding: zero-run expansion + weighted-table/delta
// reconstruction. Returns BGR(A) rows, bottom-up, each padded to a 4-byte stride.
Bytes hgProcessImage(ByteSpan rleData, ByteSpan rleCmd, uint32_t width, uint32_t height, uint32_t depthBytes);

// The engine's stretch of 32-bit pixels to w x h (kcImage's blit with a size change: grisaia.exe
// 0x53cc50; Cyanotype's cs2.exe 0x58d090). Growing on either axis, or shrinking by up to 4 times:
// bilinear in 1/32768 steps (grisaia.exe 0x53d270, Cyanotype 0x58d8d0, REBELLIONS.exe 0x5564a0):
// source x = dx * ((srcW << 15) / w), the four pixels from (x >> 15, y >> 15) (one past the right or
// bottom edge takes the first pixel, grisaia.exe 0x53c870), each weighted ((1 - fy)(1 - fx) ... in
// 15 bits, truncated), straight colour; four opaque pixels give 255, four clear ones leave the pixel
// clear. Shrinking more than 4 times averages a block per pixel: `blocks` (the 2.6.1.76 and later
// exes, Cyanotype 0x58d700) a fixed block of (int)(src / dst) pixels from (int)(d * src / dst) in
// float; otherwise (2.6.1.74 and before, grisaia.exe 0x53d810) the span from the last pixel's end
// to src * (d + 1) / dst. The same size copies.
RgbaImage stretchImage(const RgbaImage& src, uint32_t w, uint32_t h, bool blocks);
// A load's resize (native 730: grisaia.exe 0x50bf60 -> 0x5bfa60 -> kcImage 0x5441a0; Cyanotype
// 0x5594e0 -> 0x64be20 -> 0x594db0): every part to a canvas of canvasW x canvasH; with f = the new
// canvas / the part's (float), the frame becomes (int)(size x f + 0.5) (stretchImage), and the
// canvas, the frame's offset and the base point likewise; attribute points and sizes (int)(v x f).
// A pixel buffer of n bytes, its contents unspecified: one given back with recyclePixels when one
// is large enough (sparing a fresh large buffer's page faults, several ms for a 4K picture).
Bytes takePixels(size_t n);
void recyclePixels(Bytes&& b);
// The engine's image blur (kcImage, applied once when the image loads; grisaia.exe 0x544f60).
// The frame first grows by the radii into its canvas where there is room (left/right x, top/bottom
// y), the new area transparent. Then rows, then columns, go through a tent kernel of radius r:
// weight(d) = ((r + 1 - |d|) * 256 + r / 2) / (r + 1), the window padded with its end pixels.
// Within a window, transparent and see-through taps take the average colour of the window's
// non-transparent pixels in proportion to their transparency, so edges don't darken; alpha is
// blurred with the same weights. Sums scale by 65536 / (r + 1) and round at bit 23.
void blurImage(RgbaImage& img, int32_t& offX, int32_t& offY, int32_t canvasW, int32_t canvasH, int32_t rx, int32_t ry);
void resizeAtLoad(RgbaImage& px, int32_t& offsetX, int32_t& offsetY, int32_t& baseX, int32_t& baseY, int32_t& canvasW,
                  int32_t& canvasH, std::vector<HgAttribute>* attributes, int32_t toW, int32_t toH, bool blocks);

}  // namespace nyan::cs2
