#pragma once

// The date in the corner of CARTAGRA.exe's scenes (class task::cDateWin, vtable 0x140510898, object 0x14187eef0, constructor
// 0x14001fb70): a strip that fades out to the right, and on it the day the script's variables 6066 (month) and 6067 (day) name. Its
// pictures hold 24 days, one below the other; which day has which line is a list in the exe, read from the player's.

#include <string>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class Engine;

// The days the pictures of DateWin and DateEyeCatch have, by their texts: made in DateWin's constructor in the exe (+0xda0,
// 0x14187fc90), used by both.
class DateLines {
public:
    // Reads them from the player's exe, once. A clear failure if it isn't the known build.
    void read(const Engine& engine);
    int lineOf(int month, int day) const;  // 0x1403c5a00, 0x1403c5ab0; -1: they don't have that day

private:
    std::string format_;             // 0x140510450
    std::vector<std::string> days_;  // line by line
};

class DateWin : public ImageLinkedTask {
public:
    explicit DateWin(Engine& engine);

    // (38 is the base class's: the place alone.)
    void prepareDraw() override;               // 3: 0x1403c6090
    void main() override;                      // 12: 0x1403c5e00
    void draw(DrawStep step) override;         // 18: 0x1403c6100
    void listFiles(FileList& files) override;  // 31: 0x1403c5dc0
    bool rebuild() override;                   // 53: 0x1403c6530

    // How wide the opaque part of the strip is, in 0x1403c6100.
    static int stripWidth(bool english, int month, int day);

private:
    void readVariables();

    int month_ = 0;                  // +0xd98
    int day_ = 0;                    // +0xd9c
    DateLines lines_;                // +0xda0
    ImageList list_;                 // +0xde0
    PicturePointer<Image> strip_;    // +0x1038
    PicturePointer<Image> dates_;    // +0x1070: Japanese and Chinese
    PicturePointer<Image> english_;  // +0x10a8
    // The exe's constructor also notes the time (+0x10e0), which nothing reads.
    bool hadDate_ = false;           // +0x10ec: a date was there when a state came back: it is drawn on meanwhile
    bool readAgain_ = false;         // +0x10ed: the variables are read again once the state is back
};

}  // namespace nyan::luca
