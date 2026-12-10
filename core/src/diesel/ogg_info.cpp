#include "nyan/diesel/ogg_info.hpp"

#include <algorithm>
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

namespace {

// The largest Ogg page: a 27-byte header, 255 lacing values, 255 segments of 255 bytes.
constexpr uint64_t kMaxOggPage = 27 + 255 + 255 * 255;

// The page header at `o` as readOggInfo reads it (its segment table within `b`).
struct OggPage {
    int64_t granule = 0;
    size_t body = 0, next = 0;
};
std::optional<OggPage> oggPageAt(ByteSpan b, size_t o) {
    if (o + 27 > b.size() || std::memcmp(b.data() + o, "OggS", 4) != 0) return std::nullopt;
    size_t segments = b[o + 26];
    if (o + 27 + segments > b.size()) return std::nullopt;
    OggPage p;
    p.granule = static_cast<int64_t>(readLE32(b.data() + o + 6)) | (static_cast<int64_t>(readLE32(b.data() + o + 10)) << 32);
    p.body = o + 27 + segments;
    p.next = p.body;
    for (size_t i = 0; i < segments; ++i) p.next += b[o + 27 + i];
    return p;
}

// readOggInfo over the file's head and tail (a file larger than two pages): the identification
// header from the pages that start the file, the length from the walk over the pages that end it,
// started at the first page header in the last two pages' worth of bytes from which the pages run
// on to the file's end, as readOggInfo's walk ends there. nullopt where that does not hold.
std::optional<OggInfo> readOggEnds(const RandomAccessFile& f, ByteSpan head) {
    OggInfo info;
    for (size_t o = 0;;) {
        auto p = oggPageAt(head, o);
        if (!p || p->body + 16 > head.size()) return std::nullopt;
        if (std::memcmp(head.data() + p->body, "\x01vorbis", 7) == 0) {
            info.channels = head[p->body + 11];
            info.sampleRate = readLE32(head.data() + p->body + 12);
            break;
        }
        o = p->next;
    }
    if (info.sampleRate == 0) return std::nullopt;
    const uint64_t size = f.size();
    const uint64_t tailStart = size - 2 * kMaxOggPage;
    Bytes tail = f.readAt(tailStart, static_cast<size_t>(size - tailStart));
    const size_t n = tail.size();
    for (size_t start = 0; start + 27 <= n; ++start) {
        if (std::memcmp(tail.data() + start, "OggS", 4) != 0) continue;
        std::optional<int64_t> samples;
        size_t o = start;
        while (o < n) {
            auto p = oggPageAt(tail, o);
            if (!p) break;
            if (p->granule >= 0) samples = p->granule;
            o = p->next;
        }
        // Where readOggInfo's walk stops at the end: past it, at a header (or its segment table)
        // cut by it.
        size_t left = o < n ? n - o : 0;
        bool atEnd = left == 0 || std::memcmp(tail.data() + o, "OggS", std::min<size_t>(left, 4)) == 0;
        if (atEnd && samples) {
            info.samples = *samples;
            return info;
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<OggInfo> readSoundInfo(const RandomAccessFile& f) {
    const uint64_t size = f.size();
    Bytes head = f.readAt(0, static_cast<size_t>(std::min<uint64_t>(size, 4096)));
    if (head.size() >= 4 && std::memcmp(head.data(), "fLaC", 4) == 0) return readFlacInfo(head);
    if (head.size() < 4 || std::memcmp(head.data(), "OggS", 4) != 0) return std::nullopt;  // neither
    if (size > 2 * kMaxOggPage) {
        if (auto ogg = readOggEnds(f, head)) return ogg;
    }
    return readOggInfo(f.readAll());
}

}  // namespace nyan::diesel
