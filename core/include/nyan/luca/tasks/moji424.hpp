#pragma once

// One line of lettering out of a sheet, over a picture that fades in with it (class cMoji424, Kanon.exe vtable 0x1404a11c0, made by
// 0x14001dc40; only Kanon.exe has it). The TASK command's operands: i16 line from 1 on, 0 = away with the next picture, below 0 =
// wait until the line has stood for the second one, i16 milliseconds.

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class Moji424 : public Task {
public:
    explicit Moji424(Engine& engine);  // 0x14001dc40

    void main() override;                              // 12: 0x140361dd0
    void draw(DrawStep step) override;                 // 18: 0x140362000
    void listFiles(FileList& files) override;          // 31: 0x140361dc0
    void startFromScript(ScriptVm& script) override;   // 38: 0x140361940
    void writeState(Bytes& out) override;              // 49: 0x140361c40
    void readState(ByteReader& in) override;           // 50: 0x140361c60
    bool rebuild() override;                           // 53: 0x140361cb0
    void onStateRestored() override;                   // 59: 0x14035e8e0
    void onBackToTitle() override;                     // 67: 0x1403620e0

private:
    friend struct MojiProbe;  // tests

    Engine& engine_;
    ImageList list_;               // +0xdf8
    PicturePointer<Image> image_;  // +0x1050
    double since_ = 0.0;           // +0x1058: FrameClock::now() when it came
    bool rebuilt_ = false;         // +0x1060
    int line_ = -1;                // +0x1064: -1 = none
    int leaving_ = 0;              // +0x1068: the one that is still drawn after line 0
};

}  // namespace nyan::luca
