#pragma once

#include <cstdint>
#include <optional>

#include "nyan/common/file_source.hpp"

namespace nyan::diesel {

// An ASF (Windows Media) file's picture size and length from its header, without decoding: what
// the host needs for a movie sprite's size and SQSprite's movie times. Media Foundation's source
// reader gives the duration as the File Properties Object's play duration less its preroll
// (MF_PD_DURATION, which Mware reads at open: Mware.dll 0x1006d070) and the frame size of the video
// stream (Mware +0xb4 / +0xb8).
struct AsfInfo {
    int width = 0, height = 0;   // the first video stream's (0 if none)
    uint32_t videoCodec = 0;     // its FOURCC ('WMV3', 'WVC1', ...)
    bool hasAudio = false;
    uint64_t playDuration = 0;   // 100 ns units
    uint64_t prerollMs = 0;
    // MF_PD_DURATION: 100 ns units.
    int64_t duration() const {
        int64_t d = static_cast<int64_t>(playDuration) - static_cast<int64_t>(prerollMs) * 10000;
        return d > 0 ? d : 0;
    }
};

// nullopt if the file does not start with an ASF header.
std::optional<AsfInfo> readAsfInfo(const RandomAccessFile& file);

// The same from an AVI file's header list (RIFF 'AVI '; sweet pool's movies, VC-1 in AVI, which its
// Mware of 2017 plays through DirectShow): the first video stream's size (its strf
// BITMAPINFOHEADER, else the main header's) and FOURCC, whether an audio stream is listed, and the
// video stream's length (strh dwLength x dwScale / dwRate) as the play duration with no preroll.
// The duration as DirectShow's AVI source reports it is taken to be that (Fitted: Mware's DirectShow
// player, CMovieDirectShow, not traced). nullopt if the file is not RIFF AVI.
std::optional<AsfInfo> readAviInfo(const RandomAccessFile& file);
// Either: ASF, else AVI.
std::optional<AsfInfo> readMovieInfo(const RandomAccessFile& file);

}  // namespace nyan::diesel
