#pragma once

// Pieces of one picture, one on show at a time, that fade over into each other: what Kanon.exe's lettering tasks Moji269 and
// Moji415 have in common beyond moji_parts.hpp. The compiler has written it out in both.

#include <vector>

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class MojiPieces : public Task {
public:
    void main() override;                              // 12: 0x14035f0c0, 0x140360fb0
    void draw(DrawStep step) override;                 // 18: 0x140211900
    void listFiles(FileList& files) override;          // 31: 0x14035f0b0, 0x140360fa0
    void writeState(Bytes& out) override;              // 49: 0x14035ef30, 0x140360e20
    void readState(ByteReader& in) override;           // 50: 0x14035ef50, 0x140360e40
    bool rebuild() override;                           // 53: 0x14035efa0, 0x140360e90
    void onStateRestored() override;                   // 59: 0x14035e8e0
    void onBackToTitle() override;                     // 67: 0x14035f980, 0x1403618d0

    // Where a piece stands, and where it lies in the picture.
    struct Place {
        int x, y, u, v, width, height;
    };

protected:
    MojiPieces(Engine& engine, int sheet, int pieces, int fadeFrames);

    // Of piece `index` from 0 on, for the language of now.
    virtual Place place(int index) const = 0;
    // The player can end the fade the task opens with, too (Moji269).
    virtual bool hurriesOpening() const { return false; }

    // The command with a number above 0: this piece from now on. While the task runs the one before goes as it comes.
    void showPiece(int number);
    // The command with number 0: away with the next picture.
    void leave();
    // Fades that run are at their end.
    void finishFades();
    // A key or a tap for it, or the player skips.
    bool hurried() const;

    friend struct MojiProbe;  // tests

    Image& piece(int number);  // from 1 on
    void placeAll();

    Engine& engine_;
    ImageList list_;                             // +0xdf8
    std::vector<PicturePointer<Image>> pieces_;  // +0x1050
    double since_ = 0.0;    // Moji269 +0x1068: FrameClock::now() when the piece came. Moji415 has it and never uses it (+0x1090)
    bool rebuilt_ = false;  // +0x1070 / +0x1098: a saved state has started it
    int number_ = -1;       // +0x1074 / +0x109c: the piece on show, -1 = none

private:
    int sheet_;
    int fadeFrames_;
};

}  // namespace nyan::luca
