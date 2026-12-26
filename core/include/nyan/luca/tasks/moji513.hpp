#pragma once

// Lettering that rises through the middle of the screen while it comes and goes, in two languages (class cMoji513, Kanon.exe vtable
// 0x1404a19a0, made by 0x14001df70; only Kanon.exe has it). The TASK command's operand: i16 line of the sheet from 1 on, 0 = away
// with it, below 0 = wait until it has gone. The lines from 8 on stand still.

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class Moji513 : public MojiRise {
public:
    explicit Moji513(Engine& engine);  // 0x14001df70

    void main() override;                      // 12: 0x140364800
    void draw(DrawStep step) override;         // 18: 0x140365690
    void listFiles(FileList& files) override;  // 31: 0x1403647f0
    void writeState(Bytes& out) override;      // 49: 0x140364600
    void readState(ByteReader& in) override;   // 50: 0x140364640
    bool rebuild() override;                   // 53: 0x1403646d0

private:
    friend struct MojiProbe;  // tests

    void standStill();  // in 0x140364800 from 0x14036522b

    int scale_;  // 0x140f5cd58, 0x14001e060: how many pixels of the screen make one of 640
};

}  // namespace nyan::luca
