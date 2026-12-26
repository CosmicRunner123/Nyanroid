#pragma once

// A page of lettering that fills up line by line (class cMoji512, Kanon.exe vtable 0x1404a1700, made by 0x14001de30; only Kanon.exe
// has it). The TASK command's operands: i16 first line of the sheet to show, 0 = away with the next picture, below 0 = wait until the
// newest line has stood for the second one; i16 last line, which fades in, or milliseconds (5500 if not given).

#include <array>

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class Moji512 : public Task {
public:
    explicit Moji512(Engine& engine);  // 0x14001de30

    void main() override;                              // 12: 0x1403639a0
    void draw(DrawStep step) override;                 // 18: 0x140211900
    void listFiles(FileList& files) override;          // 31: 0x140363990
    void startFromScript(ScriptVm& script) override;   // 38: 0x1403634b0
    void writeState(Bytes& out) override;              // 49: 0x1403637d0
    void readState(ByteReader& in) override;           // 50: 0x140363810
    bool rebuild() override;                           // 53: 0x140363890
    void onStateRestored() override;                   // 59: 0x140363490
    void onBackToTitle() override;                     // 67: 0x140364340

    static constexpr int kLines = 9;
    struct Place {
        int top;       // of the first line
        float apart;   // from line to line
        float height;  // of a line in the sheet
        float width;
    };

private:
    friend struct MojiProbe;  // tests

    // For a page that begins with this line. In 0x1403639a0 four times.
    Place place(int firstLine) const;
    // Line `row` of the page, `line` of the sheet from 1 on.
    void put(Image& image, const Place& at, int row, int line);
    // Those above the newest one; `show`: they are there at once.
    void putOlder(const Place& at, int newest, bool show);

    Engine& engine_;
    ImageList list_;                                  // +0xdf8
    PicturePointer<Image> sheet_;                     // +0x1050: never shown itself
    std::array<PicturePointer<Image>, kLines> older_;  // +0x1058
    PicturePointer<Image> newest_;                    // +0x10a0
    double since_ = 0.0;                              // +0x10a8: FrameClock::now() when the newest came
    bool rebuilt_ = false;                            // +0x10b0
    bool fromSave_ = false;                           // +0x10b1
    int first_ = -1;                                  // +0x10b4: -1 = none
    int last_ = -1;                                   // +0x10b8
    int leaving_ = 0;                                 // +0x10c0: the last line that is still drawn after 0
};

}  // namespace nyan::luca
