#include "nyan/ig/image.hpp"

#include <cstring>

#include "nyan/common/error.hpp"
#include "stb_image.h"

namespace nyan::ig {

namespace {

// D3DX9_43's BMP reader (X:0x100da837 -> the DIB parser X:0x100d7446; private notes
// innocentgrey-trace/draw-layer.md 6.5), for the BI_RGB 24- and 32-bit files Flowers ships.
// The fail()s here and in decodeImage are C, Nyanroid's checks: no installed picture meets them, and on the PC a
// file D3DX cannot read is no fault (the texture stays empty, L:0x10003b83; GDI+'s retry fails the same way). Only
// the renderer (which then draws nothing for the picture, as that empty texture) and nyan-cli call this.
Image decodeBmp(ByteSpan d) {
    // X:0x100da837: at least 14 bytes, "BM", bfSize no larger than the data; then the DIB from byte 14.
    if (d.size() < 54) fail("BMP: too short");
    if (readLE32(&d[2]) > d.size()) fail("BMP: bfSize is larger than the file");
    const uint32_t headerSize = readLE32(&d[14]);
    if (headerSize < 40) fail("BMP: header of " + std::to_string(headerSize) + " bytes is not supported");
    const int32_t width = static_cast<int32_t>(readLE32(&d[18]));
    const int32_t rawHeight = static_cast<int32_t>(readLE32(&d[22]));
    const uint16_t planes = readLE16(&d[26]);
    const uint16_t bits = readLE16(&d[28]);
    const uint32_t compression = readLE32(&d[30]);
    const uint32_t colours = readLE32(&d[46]);  // biClrUsed
    if (planes != 1) fail("BMP: " + std::to_string(planes) + " planes");  // X:0x100d7556
    if (compression != 0) fail("BMP: compression " + std::to_string(compression) + " is not supported");
    if (bits != 24 && bits != 32) fail("BMP: " + std::to_string(bits) + " bits per pixel is not supported");
    if (width <= 0 || rawHeight == 0 || width > 16384 || rawHeight > 16384 || rawHeight < -16384) fail("BMP: bad size");
    // bfOffBits is not read: the pixels follow the header and the colour table, biClrUsed entries of 4 bytes for
    // 16 bits and more (X:0x100d7527..0x100d7548). Every Flowers BMP has bfOffBits 54 = 14 + 40 + 0 (6.8).
    const uint64_t dataAt = 14 + uint64_t{headerSize} + uint64_t{colours} * 4;
    const bool bottomUp = rawHeight > 0;
    const int height = bottomUp ? rawHeight : -rawHeight;
    const size_t stride = (static_cast<size_t>(width) * bits / 8 + 3) & ~size_t{3};  // rows padded to 4 bytes
    if (dataAt > d.size() || stride * height > d.size() - dataAt) fail("BMP: pixel data runs past the end");
    const uint8_t* pixels = &d[static_cast<size_t>(dataAt)];
    const int bpp = bits / 8;
    // The format D3DX reports (X:0x100d793c..0x100d79b2): 24 bits R8G8B8, which D3D9Layer's format map turns into
    // an A8R8G8B8 texture with alpha 1.0 (the R8G8B8 decoder's fld1, X:0x100d3b71); 32 bits X8R8G8B8, unless some
    // pixel's fourth byte is non-zero (the scan X:0x100d7a5d..0x100d7aad, every pixel of every row), which makes
    // it A8R8G8B8 with that byte as straight alpha. An X8R8G8B8 texture samples alpha 1.0.
    bool alpha = false;
    if (bits == 32) {
        for (int y = 0; y < height && !alpha; ++y) {
            const uint8_t* row = pixels + stride * static_cast<size_t>(y);
            for (int x = 0; x < width; ++x) {
                if (row[4 * x + 3] != 0) {
                    alpha = true;
                    break;
                }
            }
        }
    }
    Image img;
    img.width = width;
    img.height = height;
    img.format = bits == 24 ? "BMP 24" : alpha ? "BMP 32 alpha" : "BMP 32";
    img.rgba.resize(static_cast<size_t>(width) * height * 4);
    for (int y = 0; y < height; ++y) {
        // Bottom-up rows are copied top row first (X:0x100d8013..0x100d8031).
        const uint8_t* row = pixels + stride * static_cast<size_t>(bottomUp ? height - 1 - y : y);
        uint8_t* out = &img.rgba[static_cast<size_t>(y) * width * 4];
        for (int x = 0; x < width; ++x, row += bpp, out += 4) {
            out[0] = row[2];
            out[1] = row[1];
            out[2] = row[0];
            out[3] = alpha ? row[3] : 255;
        }
    }
    return img;
}

}  // namespace

Image decodeImage(ByteSpan data) {
    if (data.size() >= 2 && data[0] == 'B' && data[1] == 'M') return decodeBmp(data);
    static const uint8_t kPng[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (data.size() >= 8 && std::memcmp(data.data(), kPng, 8) == 0) {
        // D3DX's PNG reader (libpng 1.0.18, X:0x100d9996; draw-layer.md 6.6): RGBA A8R8G8B8, grey + alpha A8L8 (L
        // in R, G and B), RGB X8R8G8B8 (filler 0xff), straight alpha, no gamma change for the gAMA values Flowers
        // has. stb_image gives the same texels; the format names the PNG's channels (`n`: 1 grey, 2 grey + alpha,
        // 3 RGB, 4 RGBA) so that a renderer knows which textures have no alpha channel.
        int w = 0, h = 0, n = 0;
        uint8_t* px = stbi_load_from_memory(data.data(), static_cast<int>(data.size()), &w, &h, &n, 4);
        if (!px) fail(std::string("PNG: ") + stbi_failure_reason());
        Image img;
        img.width = w;
        img.height = h;
        img.format = n == 1 ? "PNG grey" : n == 2 ? "PNG grey alpha" : n == 3 ? "PNG RGB" : "PNG";
        img.rgba.assign(px, px + static_cast<size_t>(w) * h * 4);
        stbi_image_free(px);
        return img;
    }
    fail("Not a BMP or PNG picture");
}

}  // namespace nyan::ig
