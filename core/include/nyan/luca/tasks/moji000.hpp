#pragma once

// A line of lettering that rises through the middle of the screen: it appears, passes and goes, line after line of a sheet as the
// script asks for them; the last line of a sheet stands still and goes together with the scene's second picture (class cMoji000,
// Kanon.exe vtable 0x1404a0740, object 0x1416eab50, made by 0x14001d820; only Kanon.exe has it). The TASK command's operands: i16
// sheet from 1 on (or 500 more, which is the same), 0 = away with it, below 0 = the script waits until the line has gone; i16 line
// from 0 on.

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class Moji000 : public Task {
public:
    explicit Moji000(Engine& engine);  // 0x14001d820

    void main() override;                              // 12: 0x14035d700
    void draw(DrawStep step) override;                 // 18: 0x14035e7e0
    void listFiles(FileList& files) override;          // 31: 0x14035d620
    void startFromScript(ScriptVm& script) override;   // 38: 0x14035d120
    void writeState(Bytes& out) override;              // 49: 0x14035d3f0
    void readState(ByteReader& in) override;           // 50: 0x14035d440
    bool rebuild() override;                           // 53: 0x14035d500
    void onStateRestored() override;                   // 59: 0x14035d0b0
    void onBackToTitle() override;                     // 67: 0x14035e8c0

private:
    friend struct MojiProbe;  // tests

    bool shortened();  // the script has the input, and the player wants it over
    void put(float y);
    // One frame of the way is over. A state from a save runs without frames up to where the line was.
    void step(float& t);
    void lastLine();   // from 0x14035e14f on
    void passingLine();

    Engine& engine_;
    ImageList list_;                // +0xdf8
    PicturePointer<Image> image_;   // +0x1050
    bool rebuilt_ = false;          // +0x1058: a saved state has started it
    bool fromSave_ = false;         // +0x1059: from a file, not by going back
    int sheet_ = 0;                 // +0x105c: 0 = none
    int line_ = 0;                  // +0x1060
    int shownLine_ = 0;             // +0x1068
    float y_ = 0.0f;                // +0x106c
    float savedY_ = 0.0f;           // +0x1070: how far it had come in the saved state
};

}  // namespace nyan::luca
