#pragma once

// AIR.exe's end roll task::cEndRoll900 (0x14179d920, vtable 0x140498d88): eight pictures one after the other. Each is there at
// once, then opens: two white halves lie over it, and all three glide to the side or up and down, by which a white strip is left
// beside the picture. In it two pictures of text come and go before everything fades out. The script's operand says which picture
// is the last: 0, 1 or 2.

#include "nyan/luca/tasks/air_timed_roll.hpp"

namespace nyan::luca {

class EndRoll900 : public AirTimedRoll {
public:
    explicit EndRoll900(Engine& engine);

    void beforeFibers() override;                     // 1: 0x14035cb20
    void main() override;                             // 12: 0x14035ce90
    void listFiles(FileList& files) override;         // 31: 0x14035c9c0
    void startFromScript(ScriptVm& script) override;  // 38: 0x14035c830

private:
    // What a step is made of. Each sets the time until the next.
    void runStep();                     // the switch in 0x14035ce90
    void showPicture(int picture);      // at once, and the next step a frame later
    void coverSides(int left, int right);   // white halves over the picture, by their x
    void coverEnds(int top, int bottom);    // the same by their y
    void glide(int x, int y);           // the picture and the halves, by as much
    void showText(int picture);
    void clear(std::initializer_list<int> pictures, float wait, int kind = -1);
    void drawFor(float wait, int kind = -1);  // DRAW over that time
    void waitFor(float wait);
    void leave(bool markTexts);

    int shiftX_ = 0;     // +0x118c: how far the picture glides
    int shiftY_ = 0;     // +0x1190
    float timer_ = 0.0f;  // +0x1194: 1/60 s since it began
};

}  // namespace nyan::luca
