// DDS (the format D3DX reads): a 128-byte header ("DDS ", DDSURFACEDESC2) and the surfaces, largest
// first. Block formats: DXT1 (colour, 1-bit alpha when the first colour is not above the second),
// DXT2/DXT3 (explicit 4-bit alpha) and DXT4/DXT5 (interpolated alpha); other formats by their bit
// masks.

#include "nyan/diesel/dds.hpp"

#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::diesel {

namespace {

constexpr uint32_t kFourCC = 0x4;
constexpr uint32_t kRgb = 0x40;
constexpr uint32_t kLuminance = 0x20000;
constexpr uint32_t kAlphaPixels = 0x1;
constexpr uint32_t kAlphaOnly = 0x2;

uint32_t fourcc(const char* s) {
    return static_cast<uint32_t>(static_cast<uint8_t>(s[0])) | (static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 8) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 16) | (static_cast<uint32_t>(static_cast<uint8_t>(s[3])) << 24);
}

struct Header {
    uint32_t width, height, mips, pfFlags, fourCC, bits, rMask, gMask, bMask, aMask, caps2;
};

bool readHeader(ByteSpan d, Header& h) {
    if (d.size() < 128 || std::memcmp(d.data(), "DDS ", 4) != 0) return false;
    const uint8_t* p = d.data() + 4;
    h.height = readLE32(p + 8);
    h.width = readLE32(p + 12);
    h.mips = readLE32(p + 24);
    h.pfFlags = readLE32(p + 76);
    h.fourCC = readLE32(p + 80);
    h.bits = readLE32(p + 84);
    h.rMask = readLE32(p + 88);
    h.gMask = readLE32(p + 92);
    h.bMask = readLE32(p + 96);
    h.aMask = readLE32(p + 100);
    h.caps2 = readLE32(p + 108);
    return true;
}

std::string formatName(const Header& h) {
    if (h.pfFlags & kFourCC) {
        char s[5] = {static_cast<char>(h.fourCC), static_cast<char>(h.fourCC >> 8), static_cast<char>(h.fourCC >> 16),
                     static_cast<char>(h.fourCC >> 24), 0};
        return s;
    }
    if (h.pfFlags & kRgb) {
        if (h.bits == 32) return h.aMask ? "A8R8G8B8" : "X8R8G8B8";
        if (h.bits == 24) return "R8G8B8";
        if (h.bits == 16) return h.aMask == 0x8000 ? "A1R5G5B5" : h.aMask == 0xf000 ? "A4R4G4B4" : h.gMask == 0x7e0 ? "R5G6B5" : "X1R5G5B5";
        return "RGB" + std::to_string(h.bits);
    }
    if (h.pfFlags & kLuminance) return h.bits == 16 ? "A8L8" : "L8";
    if (h.pfFlags & kAlphaOnly) return "A8";
    return "";
}

void colour565(uint16_t c, uint8_t out[3]) {
    out[0] = static_cast<uint8_t>(((c >> 11) & 31) * 255 / 31);
    out[1] = static_cast<uint8_t>(((c >> 5) & 63) * 255 / 63);
    out[2] = static_cast<uint8_t>((c & 31) * 255 / 31);
}

// One 4 x 4 colour block (8 bytes); `dxt1` allows the transparent fourth colour.
void colourBlock(const uint8_t* b, bool dxt1, uint8_t px[16][4]) {
    uint16_t c0 = readLE16(b), c1 = readLE16(b + 2);
    uint8_t c[4][4];
    colour565(c0, c[0]);
    colour565(c1, c[1]);
    c[0][3] = c[1][3] = 255;
    if (c0 > c1 || !dxt1) {
        for (int k = 0; k < 3; ++k) {
            c[2][k] = static_cast<uint8_t>((2 * c[0][k] + c[1][k]) / 3);
            c[3][k] = static_cast<uint8_t>((c[0][k] + 2 * c[1][k]) / 3);
        }
        c[2][3] = c[3][3] = 255;
    } else {
        for (int k = 0; k < 3; ++k) c[2][k] = static_cast<uint8_t>((c[0][k] + c[1][k]) / 2);
        c[2][3] = 255;
        c[3][0] = c[3][1] = c[3][2] = 0;
        c[3][3] = 0;
    }
    uint32_t bits = readLE32(b + 4);
    for (int i = 0; i < 16; ++i) std::memcpy(px[i], c[(bits >> (2 * i)) & 3], 4);
}

int shiftOf(uint32_t mask) {
    if (!mask) return 0;
    int s = 0;
    while (!(mask & 1)) {
        mask >>= 1;
        ++s;
    }
    return s;
}

uint8_t channel(uint32_t v, uint32_t mask) {
    if (!mask) return 255;
    uint32_t m = mask >> shiftOf(mask);
    return static_cast<uint8_t>(((v & mask) >> shiftOf(mask)) * 255 / m);
}

}  // namespace

bool isDds(ByteSpan data) { return data.size() >= 4 && std::memcmp(data.data(), "DDS ", 4) == 0; }

bool ddsInfo(ByteSpan data, DdsInfo& info) {
    Header h;
    if (!readHeader(data, h)) return false;
    info.width = static_cast<int>(h.width);
    info.height = static_cast<int>(h.height);
    info.mipCount = h.mips ? static_cast<int>(h.mips) : 1;
    info.cube = (h.caps2 & 0x200) != 0;
    info.format = formatName(h);
    return true;
}

Image decodeDds(ByteSpan data) {
    Header h;
    if (!readHeader(data, h)) throw Error("dds: no header");
    if (h.width == 0 || h.height == 0 || h.width > 16384 || h.height > 16384) throw Error("dds: bad size");
    Image img;
    img.width = static_cast<int>(h.width);
    img.height = static_cast<int>(h.height);
    img.rgba.assign(static_cast<size_t>(img.width) * img.height * 4, 0);
    const uint8_t* src = data.data() + 128;
    const size_t left = data.size() - 128;
    const int w = img.width, hgt = img.height;
    if (h.pfFlags & kFourCC) {
        const bool d1 = h.fourCC == fourcc("DXT1");
        const bool d3 = h.fourCC == fourcc("DXT2") || h.fourCC == fourcc("DXT3");
        const bool d5 = h.fourCC == fourcc("DXT4") || h.fourCC == fourcc("DXT5");
        if (!d1 && !d3 && !d5) throw Error("dds: format " + formatName(h));
        const int bw = (w + 3) / 4, bh = (hgt + 3) / 4;
        const size_t blockSize = d1 ? 8 : 16;
        if (static_cast<size_t>(bw) * bh * blockSize > left) throw Error("dds: short file");
        for (int by = 0; by < bh; ++by) {
            for (int bx = 0; bx < bw; ++bx) {
                const uint8_t* b = src + (static_cast<size_t>(by) * bw + bx) * blockSize;
                uint8_t px[16][4];
                colourBlock(d1 ? b : b + 8, d1, px);
                if (d3) {
                    for (int i = 0; i < 16; ++i) {
                        uint8_t a = (b[i / 2] >> ((i & 1) * 4)) & 15;
                        px[i][3] = static_cast<uint8_t>(a * 17);
                    }
                } else if (d5) {
                    uint8_t a[8];
                    a[0] = b[0];
                    a[1] = b[1];
                    if (a[0] > a[1]) {
                        for (int k = 1; k < 7; ++k) a[k + 1] = static_cast<uint8_t>(((7 - k) * a[0] + k * a[1]) / 7);
                    } else {
                        for (int k = 1; k < 5; ++k) a[k + 1] = static_cast<uint8_t>(((5 - k) * a[0] + k * a[1]) / 5);
                        a[6] = 0;
                        a[7] = 255;
                    }
                    uint64_t bits = 0;
                    for (int k = 0; k < 6; ++k) bits |= static_cast<uint64_t>(b[2 + k]) << (8 * k);
                    for (int i = 0; i < 16; ++i) px[i][3] = a[(bits >> (3 * i)) & 7];
                }
                for (int i = 0; i < 16; ++i) {
                    int x = bx * 4 + (i & 3), y = by * 4 + i / 4;
                    if (x < w && y < hgt) std::memcpy(&img.rgba[(static_cast<size_t>(y) * w + x) * 4], px[i], 4);
                }
            }
        }
        return img;
    }
    const uint32_t bpp = h.bits / 8;
    if (bpp < 1 || bpp > 4) throw Error("dds: format " + formatName(h));
    if (static_cast<size_t>(w) * hgt * bpp > left) throw Error("dds: short file");
    const bool lum = (h.pfFlags & kLuminance) != 0;
    const bool alphaOnly = (h.pfFlags & kAlphaOnly) != 0 && !(h.pfFlags & kRgb);
    const bool hasAlpha = (h.pfFlags & (kAlphaPixels | kAlphaOnly)) != 0 && h.aMask != 0;
    for (size_t i = 0; i < static_cast<size_t>(w) * hgt; ++i) {
        uint32_t v = 0;
        for (uint32_t k = 0; k < bpp; ++k) v |= static_cast<uint32_t>(src[i * bpp + k]) << (8 * k);
        uint8_t* o = &img.rgba[i * 4];
        if (alphaOnly) {
            o[0] = o[1] = o[2] = 0;
            o[3] = channel(v, h.aMask ? h.aMask : 0xff);
        } else if (lum) {
            o[0] = o[1] = o[2] = channel(v, h.rMask ? h.rMask : 0xff);
            o[3] = hasAlpha ? channel(v, h.aMask) : 255;
        } else {
            o[0] = channel(v, h.rMask);
            o[1] = channel(v, h.gMask);
            o[2] = channel(v, h.bMask);
            o[3] = hasAlpha ? channel(v, h.aMask) : 255;
        }
    }
    return img;
}

}  // namespace nyan::diesel
