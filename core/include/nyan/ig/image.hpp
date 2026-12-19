#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::ig {

// A picture decoded to 8-bit RGBA, top row first.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    // How the file stored it: "BMP 24", "BMP 32" (no alpha: an X8R8G8B8 texture), "BMP 32 alpha", "PNG",
    // "PNG RGB", "PNG grey", "PNG grey alpha" (a renderer keeps no alpha channel for "BMP 32", "PNG RGB" and
    // "PNG grey").
    std::string format;
};

// Decodes a Flowers picture as D3D9Layer.dll hands it to D3DX (D3DXLoadSurfaceFromFileInMemory; private
// notes innocentgrey-trace/draw-layer.md): PNG (straight alpha, libpng's channels) or BMP (BITMAPINFOHEADER,
// BI_RGB, 24 or 32 bits). A 24-bit BMP is opaque; a 32-bit one too unless some pixel's fourth byte is non-zero,
// which makes that byte straight alpha (D3DX9_43 0x100d7a5d..0x100d7aad). Throws nyan::Error for anything else.
Image decodeImage(ByteSpan data);

}  // namespace nyan::ig
