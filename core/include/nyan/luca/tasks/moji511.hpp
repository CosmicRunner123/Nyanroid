#pragma once

// Lettering that rises through the middle of the screen while it comes and goes (class cMoji511, Kanon.exe vtable 0x1404a1460, made
// by 0x14001dd40; only Kanon.exe has it). The TASK command's operands: i16 number, 0 = away with it, below 0 = wait until it has
// gone; i16 strip of the sheet, from 0. The strips from 9 on stand still and take the scene's second picture along.

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class Moji511 : public MojiRise {
public:
    explicit Moji511(Engine& engine);  // 0x14001dd40

    void main() override;                      // 12: 0x1403624c0
    void listFiles(FileList& files) override;  // 31: 0x1403624b0
    void writeState(Bytes& out) override;      // 49: 0x14035d3f0
    void readState(ByteReader& in) override;   // 50: 0x14035d440
    bool rebuild() override;                   // 53: 0x1403623b0

private:
    friend struct MojiProbe;  // tests

    void readStrip(ScriptVm& script) override;
    void placeStrip() override;
    void standStill();  // in 0x1403624c0 from 0x140362f17

    int scale_ = 0;  // how many pixels of the screen make one of 640
};

}  // namespace nyan::luca
