#pragma once

#include <cstdint>
#include <optional>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::diesel {

// An Ogg Vorbis file's sample rate and length (the identification header's rate, the last page's
// granule position), without decoding: what the headless host needs for SQSound's times.
struct OggInfo {
    uint32_t sampleRate = 0;
    int64_t samples = 0;
    uint32_t channels = 0;
    // Length in milliseconds (rounded down).
    uint32_t milliseconds() const {
        return sampleRate ? static_cast<uint32_t>(samples * 1000 / sampleRate) : 0;
    }
};

// nullopt if the data is not an Ogg Vorbis stream.
std::optional<OggInfo> readOggInfo(ByteSpan data);

// The same from a FLAC stream's STREAMINFO block (its rate, channels and total samples; 0 samples
// when the encoder left the total unknown). nullopt if the data is not FLAC.
std::optional<OggInfo> readFlacInfo(ByteSpan data);

// Ogg Vorbis, else FLAC (Mware picks the decoder by the file's extension, ".flac" for libFLAC).
std::optional<OggInfo> readSoundInfo(ByteSpan data);
// The same without reading the file whole: FLAC's first 42 bytes; for Ogg the pages up to the
// identification header and the pages that end the file (the whole file only when those do not run
// to its end, e.g. bytes after the last page). Equal to readSoundInfo(file.readAll()).
std::optional<OggInfo> readSoundInfo(const RandomAccessFile& file);

}  // namespace nyan::diesel
