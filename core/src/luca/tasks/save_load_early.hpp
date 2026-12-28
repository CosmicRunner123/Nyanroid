#pragma once

// What only LITBUS_WIN32.exe's page to save and load has, see save_load_early.cpp.

#include <array>

#include "nyan/luca/input.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/tasks/save_load.hpp"

namespace nyan::luca {

struct SaveLoad::Early {
    int under = -1;                     // +0x1200: the area under the mouse or the finger, a cell or an arrow
    int rested = -1;                    // +0x1204: the one a finger rests on
    int dragged = -1;                   // +0x1208: the page number along which the pages are dragged
    bool jumps = false;                 // +0x120c: ... for the first time
    TouchAreas cells;                   // +0x1210: the arrows and a page's places
    TouchAreas marks;                   // +0x127c: the page numbers at the foot
    TaskOffsets::Fade mover;            // +0x12e8: which part of the row of pages is seen
    int page = 0;                       // +0x1358
    std::array<int, 11> column{}, row{};  // +0x135c, +0x1388: the cursor of each page
    int decides = 0;                    // +0x13b4: the frame blinks so many frames more
    double lightSince = 0.0;            // +0x13b8
    double arrowsSince = 0.0;           // +0x13c0
    int kept = 0;                       // +0x13d4
    int marksX = 0, marksWidth = 0;     // +0x13ec, +0x13f0
    int dragFrom = 0;                   // +0x13f4
};

}  // namespace nyan::luca
