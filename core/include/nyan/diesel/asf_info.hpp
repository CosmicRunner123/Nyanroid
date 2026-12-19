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
// BITMAPINFOHEADER, else the main header's) and FOURCC, whether an audio stream is listed, and as
// the play duration (no preroll) the longest stream's end, (dwStart + dwLength) x dwScale / dwRate.
// Mware's CMovieDirectShow open (Mware.dll 0x10019760) builds the graph (File Stream Filter, the
// Default AVI Splitter, its CGrabRenderer, IGraphBuilder::Render of the source's output pin, so the
// audio stream is rendered too) and keeps the filter graph's IMediaSeeking (IID 36b73880-...,
// at +0x24) GetDuration (vtable +0x28), asked with no SetTimeFormat before it (so 100 ns units),
// divided by 10000 (__alldiv: ms truncated) at +0x58, which its vtable +0x44 (0x100066a0) answers.
// What Windows' filter graph answers there is not in the exe or Mware: DirectShow documents the
// graph's duration as its longest stream's, each taken here as the AVI splitter reads it from
// its stream header (Fitted: quartz.dll not traced; in sweet pool's data only the movies with sound
// differ, their audio about 0.1 s longer than the picture). MovieClock::durationMs truncates to ms
// the same way. Togainu no Chi's Mware plays its AVIs through Media Foundation instead
// (togainunochi.exe's Mware.dll: the open at 0x10096c01 makes an IMFSourceReader with
// MFCreateSourceReaderFromByteStream, asks it GetPresentationAttribute (vtable +0x30) of
// MF_SOURCE_READER_MEDIASOURCE (-1) for MF_PD_DURATION and keeps PropVariantToInt64 of it at +0x3c;
// the duration getter 0x10097400 answers __alldiv(+0x3c, 10000), ms truncated, as MovieClock). The
// value Media Foundation's AVI source gives is taken from the header the same way (Fitted:
// mfsrcsnk.dll not traced). nullopt if the file is not RIFF AVI.
std::optional<AsfInfo> readAviInfo(const RandomAccessFile& file);
// Either: ASF, else AVI.
std::optional<AsfInfo> readMovieInfo(const RandomAccessFile& file);

}  // namespace nyan::diesel
