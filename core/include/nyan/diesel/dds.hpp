#pragma once

// DirectDraw Surface textures (.dds), as Tokyo Necro's models use them. Mware.dll hands texture files
// to D3DX (D3DXGetImageInfoFromFileInMemory, D3DXCreateTextureFromFileInMemoryEx), which reads DDS;
// its own texture code knows the block formats DXT1, DXT3 and DXT5 (CTexture 0x10010490,
// 0x10010930). This decodes the top level of the first face on the CPU.

#include <string>

#include "nyan/common/bytes.hpp"
#include "nyan/diesel/image.hpp"

namespace nyan::diesel {

bool isDds(ByteSpan data);
// The header's size and pixel format ("DXT1", "DXT3", "DXT5", "A8R8G8B8", ...; "" if unknown) and
// mip count, without decoding.
struct DdsInfo {
    int width = 0, height = 0;
    int mipCount = 1;
    bool cube = false;
    std::string format;
};
bool ddsInfo(ByteSpan data, DdsInfo& info);
// RGBA of the top level. Throws nyan::Error for a format it does not know or a short file.
Image decodeDds(ByteSpan data);

}  // namespace nyan::diesel
