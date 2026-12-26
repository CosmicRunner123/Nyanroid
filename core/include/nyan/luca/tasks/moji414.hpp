#pragma once

// A page of lettering that fills up line by line, in the middle of the screen: each new line is uncovered from its top (class
// cMoji414, Kanon.exe vtable 0x1404a0c80, object 0x1416ecc50, made by 0x14001da30; only Kanon.exe has it). The TASK command's
// operands: i16 first line of the sheet to show, from 1 on, 0 = away with the next picture; i16 last line, the new one.

#include <array>

#include "nyan/luca/tasks/moji_parts.hpp"

namespace nyan::luca {

class Moji414 : public Task {
public:
    explicit Moji414(Engine& engine);  // 0x14001da30

    void main() override;                              // 12: 0x14035fd80
    void draw(DrawStep step) override;                 // 18: 0x140211900
    void listFiles(FileList& files) override;          // 31: 0x14035fd70
    void startFromScript(ScriptVm& script) override;   // 38: 0x14035fa10
    void writeState(Bytes& out) override;              // 49: 0x14035fbb0
    void readState(ByteReader& in) override;           // 50: 0x14035fbf0
    bool rebuild() override;                           // 53: 0x14035fc70
    void onStateRestored() override;                   // 59: 0x14035f9a0
    void onBackToTitle() override;                     // 67: 0x140360a60

    static constexpr int kOlder = 6;  // lines a page can have above its newest one
    struct Place {
        float top;     // of the first line
        float apart;   // from line to line
        float height;  // of a line in the sheet
        float width;
    };

private:
    friend struct MojiProbe;  // tests

    // For a page that begins with line first_. In 0x14035fd80 five times.
    Place measure();
    ImageRef& older(int row);
    // Line `row` of the page; its line of the sheet follows from first_.
    void put(ImageRef& image, const Place& at, int row, float shownHeight);
    void putOlder(const Place& at, int newest);
    void putNewest(const Place& at, int newest, float shownHeight);

    Engine& engine_;
    ImageList list_;                                    // +0xdf8
    PicturePointer<Image> sheet_;                       // +0x1050: never shown itself
    std::array<PicturePointer<ImageRef>, kOlder> older_;  // +0x1058
    PicturePointer<ImageRef> newest_;                   // +0x1088
    double since_ = 0.0;                                // +0x1090: FrameClock::now() when the newest came
    bool rebuilt_ = false;                              // +0x1098: a saved state has started it
    bool fromSave_ = false;                             // +0x1099
    int first_ = -1;                                    // +0x109c: -1 = none
    int last_ = -1;                                     // +0x10a0
    int leaving_ = 0;                                   // +0x10a8: the last line that is still drawn after 0
};

}  // namespace nyan::luca
