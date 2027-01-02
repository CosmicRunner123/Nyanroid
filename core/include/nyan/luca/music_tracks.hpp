#pragma once

// The pieces of music a game has, with their titles: a table every exe puts together when it starts (Kanon.exe 0x1416514f0, 0x80
// bytes each). task::cMusic lists them, task::cBGMSelect lets the player choose one, and the title goes by its first record.

#include <array>
#include <string>
#include <vector>

#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/language.hpp"

namespace nyan::luca {

struct Services;

struct MusicTrack {
    int number = 0;       // +0x00; 0 = none
    float volume = 0.0f;  // +0x04: in dB (Kanon.exe 0x140082050 takes tenths of it)
    std::array<std::u16string, kMostLanguages> title;  // +0x08, by language; an empty one is another's
    // Who wrote it, who sings it. LUNARiA.exe has them in a second table (0x1416e4ec8, 0xf0 bytes each, 0x14001d3e0),
    // KOUSAI_TOSHI.exe in the record (0x14001d3b0), HarmoniaFHD.exe and planetarian_SnowGlobe.exe who wrote it alone; the others none.
    std::array<std::array<std::u16string, kMostLanguages>, 2> credits;
};

// All records, the first of which stands for "none" and is no piece of its own. Read from the player's exe; nyan::Error for one
// whose table isn't known (other builds).
std::vector<MusicTrack> readMusicTracks(const Services& services);

// What the extras list: all but the first. Kanon.exe 0x1410f1f70, put together in 0x1401bc020; CARTAGRA.exe 0x1411f6ce8, 0x14021d960;
// LUNARiA.exe 0x141143090, 0x1401b8ff0; AIR.exe 0x141153e50, 0x1401c0d60.
std::vector<MusicTrack> listedMusicTracks(const Services& services);

// The titles as a list shows them; `use`: a TitleUse. An empty one stays empty.
// Kanon.exe 0x1400818b0, CARTAGRA.exe 0x1400d90f0.
std::array<std::u16string, kMostLanguages> shownTitles(const MusicTrack& track, int use);

}  // namespace nyan::luca
