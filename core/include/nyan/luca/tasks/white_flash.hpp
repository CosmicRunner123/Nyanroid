#pragma once

// The white flash of Kanon.exe (class task::cWhiteFlash, vtable 0x1404a2180, object 0x141709bc0, 0x1120 bytes): white comes over the
// scene and goes again, once or several times, and with it a picture may be laid over the scene for the length of the flash or take
// a place in it while all is white. The script's TASK command starts it. None of Kanon's scripts does (Data: their TASK commands).

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class Image;

class WhiteFlash : public Task {
public:
    explicit WhiteFlash(Engine& engine);  // 0x14001e340
    ~WhiteFlash() override;

    enum Kind : int { kCovering = 0, kAdded = 1, kAddedMore = 2 };  // 255 at its height; 96 and 128, added to the scene

    // ---- slots
    void main() override;                             // 12: 0x140367de0
    void draw(DrawStep step) override;                // 18: 0x140368970
    void resetFields() override;                      // 26: 0x140368a40
    // 38: s8 times, s8 kind, i16 frames up, i16 frames down, i16 at once (0: with the next picture of the scene), i16 group (left out
    // or -2: no picture), i16 index, i16 picture, i16 whether the scene gets it, i16 x, i16 y, s8 whether the scene's own picture
    // shines first. 0x140367760.
    void startFromScript(ScriptVm& script) override;
    bool rebuild() override;                          // 53: 0x140368a70
    void scriptCommand(ScriptVm& script) override;    // 78: 0x140367a80

private:
    friend struct WhiteFlashProbe;  // tests

    static constexpr int kNoGroup = -2;

    bool hasPicture() const { return group_ != kNoGroup; }
    void waitForFade();
    void changeRecords();  // the scene's place is emptied and gets the picture
    void drawScene();
    void openPicture(Image& image, int picture);
    void flash();          // one of them
    void flashTwice();     // the same with two pictures, one while it comes and one while it goes

    Engine& engine_;
    int times_ = 0;               // +0xdf8
    int kind_ = kCovering;        // +0xdfc
    int framesUp_ = 0;            // +0xe00
    int framesDown_ = 0;          // +0xe04
    int picture_ = 0;             // +0xe0c
    int group_ = 0;               // +0xe10
    int index_ = 0;               // +0xe14
    int intoScene_ = 0;           // +0xe18
    int x_ = 0, y_ = 0;           // +0xe1c, +0xe20
    bool sceneShinesFirst_ = false;  // +0xe24
    Image* first_ = nullptr;      // +0xe28
    Image* second_ = nullptr;     // +0xe30
    ImageList list_;              // +0xe38
    Fader<int> white_;            // +0x1090
};

}  // namespace nyan::luca
