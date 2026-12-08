#pragma once

#include <cstdint>
#include <memory>

#include "nyan/common/bytes.hpp"

namespace nyan::media {

// A sound file held in memory decoded with FFmpeg (the build's demuxers and decoders: FLAC;
// cmake/ffmpeg.cmake), read in order with sample-exact seeks: what the Diesel mixer uses for the
// files stb_vorbis cannot read (Mware decodes FLAC with libFLAC, its CSoundFlacDecoder).
class AudioDecoder {
public:
    // Nullptr if the build has no FFmpeg or the data has no sound stream it can decode.
    static std::unique_ptr<AudioDecoder> open(std::shared_ptr<const Bytes> data);
    ~AudioDecoder();
    AudioDecoder(const AudioDecoder&) = delete;
    AudioDecoder& operator=(const AudioDecoder&) = delete;

    int channels() const { return channels_; }
    int sampleRate() const { return sampleRate_; }
    int64_t frames() const { return frames_; }  // the length in sample frames, 0 if unknown

    // Up to `frames` frames, interleaved at channels() floats each; 0 at the end.
    int read(float* out, int frames);
    // The next read starts at frame `at`. False if it cannot.
    bool seek(int64_t at);

private:
    AudioDecoder() = default;
    struct Impl;
    std::unique_ptr<Impl> impl_;
    int channels_ = 0, sampleRate_ = 0;
    int64_t frames_ = 0;
};

}  // namespace nyan::media
