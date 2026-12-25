#pragma once

#include <cstdint>

#include "nyan/common/bytes.hpp"
#include "nyan/common/file_source.hpp"

namespace nyan::luca {

// How a moving picture's movie is made up.
enum class BgMovieLayout : int8_t {
    Plain = 0,      // colours only
    AlphaLeft = 1,  // the left half is the alpha (as a grey picture), the right half the colours
    AlphaTop = 2,   // the upper half is the alpha, the lower half the colours
};

// A picture that moves: the files of BGMOVIE.PAK ("MVT", opened like any other picture, Kanon.exe 0x14029d050,
// CARTAGRA.exe 0x140301500). A WebM movie with a header in front; numbers past the end of the file read as 0:
//   +0x00 "MVT", 0
//   +0x04 i16 width, i16 height       of the picture the movie is drawn into
//   +0x08 i16, i16                    the size to show it at
//   +0x0c i16, i16, i16, i16          as the last four of a CZ picture's header; 0 in every file
//   +0x14 i16                         pictures per second; not what plays, see bgMovieFrameRate()
//   +0x16 i8 loop, i8 layout, i8 how an image is drawn, i8 keep the last picture
//   +0x1a i32 n                       if not 0, n bytes that are skipped, from the next multiple of 512 on; always 0
//   i32 size, the movie
//   i32 size, the same movie smaller, i16 width, i16 height    for slow computers; in no file
struct BgMovie {
    int width = 0, height = 0;
    int shownWidth = 0, shownHeight = 0;
    int anchorX = 0, anchorY = 0;
    int statedRate = 0;
    bool loop = false;
    BgMovieLayout layout = BgMovieLayout::Plain;
    // +0x18: an image that shows the movie is drawn with 1 = add, 2 = screen (Kanon.exe 0x140108240, LUNARiA.exe
    // 0x140102af0, AIR.exe 0x140106e40; CARTAGRA.exe 0x140161780 does not look at it, and none of its files has one).
    int option = 0;
    bool keepLast = false;  // when it ends: the last picture stays (else the picture goes away)
    // Where the movies are in the file; size 0 = there is none.
    uint64_t movieOffset = 0, movieSize = 0;
    uint64_t smallOffset = 0, smallSize = 0;
    int smallWidth = 0, smallHeight = 0;
    uint64_t consumed = 0;  // how much of the file all this takes
};

// True if the data starts with "MVT" (the exe compares three letters).
bool isBgMovie(ByteSpan data);

// Reads the header, and not the movie. Throws nyan::Error if it is no such file.
BgMovie readBgMovie(const RandomAccessFile& file);
BgMovie readBgMovie(ByteSpan data);

// What an exe plays a WebM movie at if the movie's FrameRate says 0 or nothing.
enum class MovieRateRule {
    Thirty,         // Kanon.exe 0x1402a93d0: 30 pictures per second
    FrameDuration,  // LUNARiA.exe 0x1402984f0, CARTAGRA.exe 0x14030de70, AIR.exe 0x1402a9670: what the track's
                    // DefaultDuration comes to. Summer Pockets, too, by the constant it holds for this and Kanon.exe doesn't
                    // (not checked in SummerPocketsRB.exe).
};

// Pictures per second: a whole number in every case. `stated` is the track's FrameRate (0 = none), `duration` its
// DefaultDuration in nanoseconds.
double bgMovieFrameRate(double stated, uint64_t duration, MovieRateRule rule);

// When picture n (from 1) of a movie is due, in milliseconds after the first one was shown (Kanon.exe 0x1402aa7b0,
// CARTAGRA.exe 0x14030f2b0). A looping movie keeps counting.
double bgMovieDueTime(int64_t n, double rate);

// The numbers the exes' pixel shaders turn a movie's Y, U, V (each 0..1) into colours with:
//   y = gain * (Y - black);  R = y + 1.7927 * (V - 0.5);  G = y - 0.2133 * (U - 0.5) - 0.5329 * (V - 0.5);
//   B = y + 2.1124 * (U - 0.5)
// The alpha of a movie with one is the R of its alpha half.
struct MovieColors {
    float black, gain;
    bool plainAlphaLeft;  // with BgMovieLayout::AlphaLeft the alpha is the alpha half's Y as it is
};
inline constexpr float kMovieRedV = 1.7927f, kMovieGreenU = -0.2133f, kMovieGreenV = -0.5329f, kMovieBlueU = 2.1124f;
// From each game's own shader pack.
inline constexpr MovieColors kKanonMovieColors{0.0625f, 1.1644f, false};
inline constexpr MovieColors kCartagraMovieColors{0.064f, 1.1674f, true};
inline constexpr MovieColors kSummerPocketsMovieColors{0.064f, 1.1674f, false};

}  // namespace nyan::luca
