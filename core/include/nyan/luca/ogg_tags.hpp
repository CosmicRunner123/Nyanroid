#pragma once

#include <cstdint>
#include <string_view>

#include "nyan/common/bytes.hpp"

namespace nyan::luca {

// What a sound file says about itself in its headers: how it is stored, how long it is and where it loops. The exe asks
// its Vorbis library for all of this when a sound starts (Kanon.exe 0x14028dbe0, CARTAGRA.exe 0x1402f1fb0, LUNARiA.exe
// 0x14027d2a0, AIR.exe 0x14028ddb0); here it is read from the pages, without decoding anything.
struct OggTags {
    int channels = 0;
    int sampleRate = 0;
    int64_t samples = 0;  // of one channel: the granule position of the last page

    // The numbers of the comments LOOPSTART= and LOOPEND=, 0 if there is none. A sound only loops when the script or
    // the engine asks for it; without a comment the whole file is the loop.
    int32_t loopStart = 0;
    int32_t loopEnd = 0;

    // Where a looping sound goes back to loopStart. A LOOPEND= below 1 counts as the end of the file.
    int64_t loopEndSample() const { return loopEnd < 1 ? samples : loopEnd; }
};

// LITBUS_WIN32.exe 0x4f44f0: of a set of files only one with the device's very rate is taken before the last, and the names of
// the comments count with their case. (A LOOPEND= below 0 ends nothing there; here it is the end of the file, as elsewhere.)
// It also plays through WASAPI, where 0x5024c0 works out both sides for a pan and then writes the plain volume over them: no
// pan is heard. (guess: an option in its menu that takes the other way, with a pan, isn't looked at.)
struct OggRules {
    bool early = false;
};

// Throws nyan::Error if the data isn't one Ogg Vorbis stream.
OggTags readOggTags(ByteSpan ogg, OggRules rules = {});

// Takes the loop points out of one comment ("NAME=value"), as the exe does for each comment in turn: letters count
// without regard to case, and what follows a LOOPSTART= number is looked at for LOOPEND= once more, so one comment can
// hold both. Later comments win.
void readLoopComment(std::string_view comment, int32_t& loopStart, int32_t& loopEnd, OggRules rules = {});

// The engine's text to number function for these comments: an optional sign, then decimal digits up to the first other
// character; `text` is left behind what was read. No digits: `none`. Kanon.exe 0x1400c2610.
int32_t readDecimal(std::string_view& text, int32_t none);

// A sound file may also be a set of Ogg files with different sample rates: "OGGPAK", text up to a 0, then
// {u32 rate, u32 length, the file} until a rate of 0. The exe takes the first one whose rate is the device's, or that
// divides evenly together with the device's rate by 48000 (only if it is lower) or by 44100; otherwise the last one.
// Every sound of Little Busters! is such a set, of 44100 and 48000; no file of the other games. Returns `file` itself if it isn't such a set.
ByteSpan pickOggFile(ByteSpan file, int deviceRate, OggRules rules = {});

}  // namespace nyan::luca
