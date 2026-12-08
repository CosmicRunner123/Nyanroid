#include "nyan/diesel/ogg_info.hpp"

#include <cstring>

namespace nyan::diesel {

std::optional<OggInfo> readOggInfo(ByteSpan b) {
    OggInfo info;
    bool haveHeader = false;
    size_t o = 0;
    while (o + 27 <= b.size() && std::memcmp(b.data() + o, "OggS", 4) == 0) {
        int64_t granule = static_cast<int64_t>(readLE32(b.data() + o + 6)) |
                          (static_cast<int64_t>(readLE32(b.data() + o + 10)) << 32);
        size_t segments = b[o + 26];
        if (o + 27 + segments > b.size()) break;
        size_t body = o + 27 + segments, size = 0;
        for (size_t i = 0; i < segments; ++i) size += b[o + 27 + i];
        if (!haveHeader && body + 16 <= b.size() && std::memcmp(b.data() + body, "\x01vorbis", 7) == 0) {
            info.channels = b[body + 11];
            info.sampleRate = readLE32(b.data() + body + 12);
            haveHeader = true;
        }
        if (granule >= 0) info.samples = granule;
        o = body + size;
    }
    if (!haveHeader || info.sampleRate == 0) return std::nullopt;
    return info;
}

std::optional<OggInfo> readFlacInfo(ByteSpan b) {
    // "fLaC", then the first metadata block, which is always STREAMINFO (type 0, 34 bytes).
    if (b.size() < 8 + 34 || std::memcmp(b.data(), "fLaC", 4) != 0 || (b[4] & 0x7f) != 0) return std::nullopt;
    const uint8_t* s = b.data() + 8;
    OggInfo info;
    info.sampleRate = (static_cast<uint32_t>(s[10]) << 12) | (static_cast<uint32_t>(s[11]) << 4) | (s[12] >> 4);
    info.channels = ((s[12] >> 1) & 7) + 1;
    info.samples = (static_cast<int64_t>(s[13] & 0x0f) << 32) | (static_cast<int64_t>(s[14]) << 24) |
                   (static_cast<int64_t>(s[15]) << 16) | (static_cast<int64_t>(s[16]) << 8) | s[17];
    if (info.sampleRate == 0) return std::nullopt;
    return info;
}

std::optional<OggInfo> readSoundInfo(ByteSpan b) {
    if (auto ogg = readOggInfo(b)) return ogg;
    return readFlacInfo(b);
}

}  // namespace nyan::diesel
