#include "nyan/luca/ogg_tags.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::luca {

namespace {

constexpr size_t kPageHeader = 27;  // up to the table of segment lengths

struct Page {
    uint8_t flags = 0;       // 1 = goes on with the packet of the page before
    int64_t granule = -1;    // samples up to the end of the last packet that ends on this page; -1 = none ends
    ByteSpan segments;       // lengths
    ByteSpan data;
    size_t end = 0;          // where the next page starts
};

// Reads the page at `pos`; false if there is none.
bool readPage(ByteSpan file, size_t pos, Page& page) {
    if (pos > file.size() || file.size() - pos < kPageHeader) return false;
    const uint8_t* p = file.data() + pos;
    if (std::memcmp(p, "OggS", 4) != 0) return false;
    page.flags = p[5];
    page.granule = static_cast<int64_t>(static_cast<uint64_t>(readLE32(p + 6)) |
                                        (static_cast<uint64_t>(readLE32(p + 10)) << 32));
    const size_t segments = p[26];
    if (file.size() - pos - kPageHeader < segments) return false;
    page.segments = file.subspan(pos + kPageHeader, segments);
    size_t length = 0;
    for (uint8_t s : page.segments) length += s;
    const size_t start = pos + kPageHeader + segments;
    if (file.size() - start < length) return false;
    page.data = file.subspan(start, length);
    page.end = start + length;
    return true;
}

char lowerAscii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// Moves `text` behind `prefix` if it starts with it.
bool skipPrefix(std::string_view& text, std::string_view prefix, bool withCase) {
    if (text.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (withCase ? text[i] != prefix[i] : lowerAscii(text[i]) != lowerAscii(prefix[i])) return false;
    }
    text.remove_prefix(prefix.size());
    return true;
}

}  // namespace

int32_t readDecimal(std::string_view& text, int32_t none) {
    std::string_view rest = text;
    uint32_t sign = 1;
    if (!rest.empty() && (rest.front() == '-' || rest.front() == '+')) {
        if (rest.front() == '-') sign = ~0u;
        rest.remove_prefix(1);
    }
    if (rest.empty() || rest.front() < '0' || rest.front() > '9') return none;
    uint32_t value = 0;  // wraps like the exe's 32-bit register
    while (!rest.empty() && rest.front() >= '0' && rest.front() <= '9') {
        value = value * 10 + static_cast<uint32_t>(rest.front() - '0');
        rest.remove_prefix(1);
    }
    text = rest;
    return static_cast<int32_t>(value * sign);
}

void readLoopComment(std::string_view comment, int32_t& loopStart, int32_t& loopEnd, OggRules rules) {
    std::string_view text = comment;
    if (skipPrefix(text, "LOOPSTART=", rules.early)) loopStart = readDecimal(text, 0);
    if (skipPrefix(text, "LOOPEND=", rules.early)) loopEnd = readDecimal(text, 0);
}

OggTags readOggTags(ByteSpan ogg, OggRules rules) {
    OggTags tags;
    // The first two packets: what the sound is, and the comments. The first has a page of its own.
    Bytes packets[2];
    int packet = 0;
    size_t pos = 0;
    Page page;
    while (packet < 2) {
        if (!readPage(ogg, pos, page)) fail("Damaged Ogg file: its headers end too soon");
        size_t at = 0;
        for (uint8_t s : page.segments) {
            const uint8_t* part = page.data.data() + at;
            if (packet < 2) packets[packet].insert(packets[packet].end(), part, part + s);
            at += s;
            if (s < 255) ++packet;
        }
        pos = page.end;
    }
    if (packets[0].size() < 30 || std::memcmp(packets[0].data(), "\x01vorbis", 7) != 0) fail("Not an Ogg Vorbis file");
    tags.channels = packets[0][11];
    tags.sampleRate = static_cast<int>(readLE32(packets[0].data() + 12));

    if (packets[1].size() < 7 || std::memcmp(packets[1].data(), "\x03vorbis", 7) != 0) {
        fail("Damaged Ogg file: no comment header");
    }
    ByteReader in(packets[1], "the Ogg comments");
    in.skip(7);
    in.skip(in.u32());  // the encoder's name
    const uint32_t count = in.u32();
    for (uint32_t i = 0; i < count; ++i) {
        const ByteSpan text = in.span(in.u32());
        // The exe takes a comment as a string that a 0 ends.
        const auto* chars = reinterpret_cast<const char*>(text.data());
        readLoopComment(std::string_view(chars, strnlen(chars, text.size())), tags.loopStart, tags.loopEnd, rules);
    }

    // The last page on which a packet ends says how long the sound is. Searching for it from the back would be wrong:
    // one of the games' voices has the letters of a page's start in the middle of its data.
    while (readPage(ogg, pos, page)) {
        if (0 <= page.granule) tags.samples = page.granule;
        pos = page.end;
    }
    return tags;
}

ByteSpan pickOggFile(ByteSpan file, int deviceRate, OggRules rules) {
    // Kanon.exe 0x14028df30..0x14028e1ca.
    if (file.size() < 6 || std::memcmp(file.data(), "OGGPAK", 6) != 0) return file;
    size_t pos = 0;
    while (pos < file.size() && file[pos] != 0) ++pos;
    pos = std::min(pos + 1, file.size());
    const auto dividesBoth = [&](int rate, float by) {
        return std::fmod(static_cast<float>(rate), by) == 0.0f && std::fmod(static_cast<float>(deviceRate), by) == 0.0f;
    };
    ByteSpan last;
    while (file.size() - pos >= 4) {
        const int rate = static_cast<int>(readLE32(file.data() + pos));
        pos += 4;
        if (rate == 0) break;
        size_t length = 0;
        if (file.size() - pos >= 4) {
            length = readLE32(file.data() + pos);
            pos += 4;
        }
        last = {};
        if (length <= file.size() - pos) {
            last = file.subspan(pos, length);
            pos += length;
        }
        if (rate == deviceRate) break;
        if (rules.early) continue;
        if ((rate < deviceRate && dividesBoth(rate, 48000.0f)) || dividesBoth(rate, 44100.0f)) break;
    }
    return last;
}

}  // namespace nyan::luca
