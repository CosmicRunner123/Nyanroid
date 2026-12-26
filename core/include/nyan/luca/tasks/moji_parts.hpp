#pragma once

// What Kanon.exe's lettering tasks Moji424 to Moji514 have in common. The compiler has written most of it out in every one of
// them; the address names one place where it can be read.

#include <cstdint>

#include "nyan/common/bytes.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class Script;

namespace moji {

// The script waits at the task's command: a tap or a key that goes on passes over the empty texts that follow, and the key for a
// whole message asks for one. Only while the script has the input. In 0x140361940.
void takeGoOn(Engine& engine);
// The skipping of one message ends here. In 0x140361dd0.
void endSkipping(Engine& engine);
// The page to save and load, the writing of saves or the system menu is open. In 0x1403624c0.
bool menuOpen(Engine& engine);
// Waits, frame by frame, until the script has the input (or `anyway`) and no jump runs. In 0x1403624c0.
void waitForScript(Engine& engine, const bool& anyway);
// A new picture of the list; its file is there, since the task has named it in listFiles(). 0x14013b0f0.
PicturePointer<Image> openPicture(ImageList& list, int id);
// Opaque or see-through by `alpha`, the colour as it is in the picture; above 255 is 255, below 0 leaves the alpha.
void setAlpha(Image& image, int alpha);
// 16 bits of a saved state, 0x1400788d0; back again, 0 if they aren't there, 0x14035d440.
void putShort(Bytes& out, int value);
int savedShort(ByteReader& in);

// The scenario's state is back: the task closes and, if the state has something to show, starts again; one that was closed comes with
// the next picture. True: it was closed and is started. In 0x140361cb0.
bool reopen(Engine& engine, Task& task, bool wanted);

// So many frames, or until the player shortens it: `while (wait.goesOn())` runs its body once without giving the frame back, and
// after one frame more each time. In 0x1403624c0.
class Wait {
public:
    Wait(Engine& engine, double frames);
    bool goesOn();
    double elapsed() const;

private:
    Engine& engine_;
    double frames_;
    double since_;
    bool begun_ = false;
};

}  // namespace moji

// A strip of letters that rises slowly while it appears, stands a while and goes: Moji511 and Moji513, which differ in the numbers.
class MojiRise : public Task {
public:
    // The number of the command, 0 = none is shown.
    int number() const { return number_; }

    void draw(DrawStep step) override;            // 18: 0x140211900
    void startFromScript(ScriptVm& script) override;  // 38: 0x140362100, 0x140364360
    void onStateRestored() override;              // 59: 0x14035d0b0
    void onBackToTitle() override;                // 67: 0x14035e8c0

protected:
    struct Course {
        int above;           // how far over its line the strip stands
        float frames;        // of the three parts of the way
        float lastFrames;    // the last part's count goes on to here
    };

    MojiRise(Engine& engine, const Course& course);

    // Slot 53 but for its answer: whether the task was closed before. 0x1403623b0, 0x1403646d0.
    bool showAgain();
    // The command has a second number, the strip (Moji511). 0x140362100.
    virtual void readStrip(ScriptVm& /*script*/) {}

    // The beginning of MAIN: the strip can't be seen yet unless the state of a save brings it back.
    void hideAtFirst();
    // The whole way of a strip that rises. In 0x1403624c0 from 0x14036272b, in 0x140364800 from 0x1403649eb.
    // False: the player has ended its last part.
    bool rise(int scale);
    // A strip that stands: appears within so many frames.
    void appear(float frames);

    Engine& engine_;
    ImageList list_;                  // +0xdf8
    PicturePointer<Image> image_;     // +0x1050
    bool rebuilt_ = false;            // +0x1058: a saved state has started it
    bool fromSave_ = false;           // +0x1059: from a file, not by going back
    int number_ = 0;                  // Moji511 +0x105c, Moji513 +0x1060
    int strip_ = 0;                   // Moji511 +0x1060
    int shown_ = 0;                   // +0x1068: the strip on show, from 0
    float y_ = 0.0f;                  // +0x106c
    float savedY_ = 0.0f;             // +0x1070: how far it had come in the saved state

private:
    // One frame of the way is over. A state from a save runs without frames up to where the strip was.
    void step(float& t);
    // What the exe lays out for the strip at the middle part (Moji511 alone).
    virtual void placeStrip() {}

    Course course_;
};

}  // namespace nyan::luca
