#pragma once

// The full screen that says which day begins (class task::cDateEyeCatch, CARTAGRA.exe vtable 0x140510468, object 0x14187de10,
// constructor 0x14001f970): a background fades in, then the day is written on it, a cell of its sheet after another, and two
// seconds later the scene goes on under it. The variables 6066 and 6067 hold month and day. SummerPocketsRB.exe has a task of the
// same name (not checked in SummerPocketsRB.exe).

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/tasks/date_win.hpp"

namespace nyan::luca {

class Engine;

class DateEyeCatch : public Task {
public:
    explicit DateEyeCatch(Engine& engine);

    void main() override;                               // 12: 0x1403c4ec0
    void draw(DrawStep step) override;                  // 18: 0x140276b40 (the exe has one body for several classes)
    void listFiles(FileList& files) override;           // 31: 0x1403c4d30
    // 53: 0x140213530
    bool rebuild() override {
        end();
        return false;
    }
    void startFromScript(ScriptVm& script) override;    // 38: 0x1403c4bb0
    void scriptCommand(ScriptVm& script) override;      // 80: 0x1403c4c00

private:
    void filesOfDay(FileList& files, int month, int day);  // 0x1403c4d90
    bool goesOn();  // the player wants it over: written out three times in MAIN

    Engine& engine_;
    DateLines lines_;                // the exe looks into DateWin's
    ImageList list_;                 // +0xd70
    PicturePointer<Image> ground_;   // +0xfc8
    PicturePointer<Image> day_;      // +0x1000
    PicturePointer<Image> english_;  // +0x1038
    // Two more of these, +0x1070 and +0x10a8, are never given a picture.
};

}  // namespace nyan::luca
