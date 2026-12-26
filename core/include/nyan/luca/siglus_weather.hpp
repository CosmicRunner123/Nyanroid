#pragma once

// Pictures that come up somewhere on the screen, fall and fade, again and again (class task::cSiglusWeather, LUNARiA.exe vtable
// 0x14049eca0, 0xa0 bytes, 0x140363ab0 to 0x14036494f and 0x14035aa40 to 0x14035ab10). The task Fragment has eleven of them. Only LUNARiA.exe
// has it.
//
// Use: attach() pictures, set `picture`, `columns` and `rows`, begin(); from then on step() once a frame.

#include <span>
#include <vector>

namespace nyan::luca {

struct Services;
class Image;

class SiglusWeather {
public:
    // One of them (0x10 bytes).
    struct Piece {
        int cell = 0;                // +0x00
        float x = 0.0f, y = 0.0f;    // +0x04: where it came up
        float age = 0.0f;            // +0x0c: frames
    };

    explicit SiglusWeather(Services& services) : services_(services) {}  // 0x14035aa40
    virtual ~SiglusWeather() = default;

    // The pictures it moves; they belong to the caller and outlive it. `columns` and `rows` become 1. 0x14035aa70.
    void attach(std::span<Image* const> pictures);
    // Takes `count` of them, shows cell `cell` of the picture in each and puts it somewhere on the screen. Falls one screen
    // pixel in periodY / 1000 thousandths of a second (below 0: up; 0: it stays); scales in 1/1000. Waits for files, frame by frame: only
    // in a task's fiber. 0x140363ab0; it takes another number, too, and does not look at it.
    void begin(int count, int cell, int periodY, int scaleX, int scaleY);
    // Once a frame. Slot 0, 0x140364200.
    virtual void step();

    // ---- set by the owner before begin()
    int picture = 0;               // +0x1c
    int columns = 1, rows = 1;     // +0x14: of the sheet the picture is

    int count() const { return count_; }
    std::span<Image* const> pictures() const { return pictures_; }
    const std::vector<Piece>& pieces() const { return pieces_; }

private:
    // Where it comes up, by lot.
    void place(int number);

    Services& services_;
    std::vector<Image*> pictures_;  // +0x08, +0x10
    int count_ = 0;                 // +0x20
    // +0x24 (how cells are chosen: 0 fixed), +0x2c (up to which), +0x44 (periodX) are always 0 here, begin() writes them.
    int cell_ = 0;                  // +0x28
    int periodY_ = 0;               // +0x48
    int scaleX_ = 0, scaleY_ = 0;   // +0x68; +0x4c (6000), +0x50 to +0x60: read by nobody
    int right_ = 0, left_ = 0;      // +0x70: where a piece comes in again
    int bottom_ = 0, top_ = 0;      // +0x78
    double frames_ = 0.0;           // +0x80: since attach()
    std::vector<Piece> pieces_;     // +0x88
};

}  // namespace nyan::luca
