#pragma once

// The choices of LITBUS_WIN32.exe (task::cSelectWin at 0xeee520, vtable 0x796994): bars on a staircase, up to sixteen, in one column or
// two for the keys, and a kind with a time limit (its sounds, and a frame of lamps that go on one after the other). What it does with
// the script is SelectWin's; the older window has a loop, a drawing and a list of its own.
// Addresses without a name are LITBUS_WIN32.exe's.

#include <array>
#include <string>

#include "nyan/luca/image.hpp"
#include "nyan/luca/language.hpp"
#include "nyan/luca/tasks/early_select.hpp"
#include "nyan/luca/tasks/select_win.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class EarlySelectWin final : public SelectWin {
public:
    explicit EarlySelectWin(Engine& engine) : SelectWin(engine), row_(engine), lamps_(engine), sign_(engine), icons_(engine), texts_{Text(engine), Text(engine)} {}

    static constexpr std::array<int, 2> kTimeSounds = {0x314fb, 0x314fd};  // it ticks; the time is over

    bool setup(int32_t variable, int32_t number, int32_t firstText, const std::array<std::u16string, kMostLanguages>& texts) override;  // 0x4c4de0
    void select(int32_t answer) override;   // in 0x5164a0, case 33
    void limitTime(int frames) override;    // the same
    bool notChoosing() override;            // 0x4a89a0
    int itemCount() override { return rows_; }
    int cursorPlace() override { return cursor_; }
    // The middle of a row as it was last drawn, where a finger finds it.
    Point middleOf(int row) const {
        const Box& box = boxes_[static_cast<size_t>(row)];
        return {box.x + box.w * 0.5f, box.y + box.h * 0.5f};
    }

    void prepareDraw() override {}
    void init() override;                         // slot 9, 0x609270
    void main() override;                         // slot 10, 0x4c24d0
    void onStart() override;                      // slot 12, 0x4c2340
    void afterFibers() override;                  // slot 13, 0x609fc0
    void draw(DrawStep step) override;            // slot 14, 0x4c49f0
    void drawForCapture(DrawStep step) override;
    void onEnd() override;                        // slot 20, 0x4c4b70
    bool open() override;                         // slot 62, 0x4c4c80
    bool clearItems() override;                   // slot 64, 0x4c4d70

private:
    struct Box {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    void begin();
    void settleMouse();
    // One turn of the loop. True: MAIN goes on to its end.
    bool turn();
    void tap(bool& tapped);
    void dragOverRows();
    bool moveByKeys(bool& again);
    bool menusAndAnswer(bool tapped);  // true: an answer was taken
    bool take();
    void jumpsAndSaving();
    void askToJump(FixedText text, bool forward);
    void jumpForward();
    void autoOrBack();
    void leave();
    void writeAnswer();
    void noteAnswer();                 // 0x4c5df0
    void pushStates();
    void putMouse();                   // 0x4c5e30
    void moveTo(int cursor);
    bool hides() const;
    bool usable(int row);              // 0x47c650
    bool answerRead();                 // 0x46f200
    int answer() const { return cursor_ >= 0 && cursor_ < static_cast<int>(answers_.size()) ? answers_[static_cast<size_t>(cursor_)] : -1; }
    int rowUnder(const std::array<Box, early_select::kRows>& boxes, Point point, int preferred) const;  // 0x4ff6f0
    int fingerOver(const std::array<Box, early_select::kRows>& boxes, int preferred) const;             // 0x4ff580
    void drawRow(int index, int alpha);  // 0x60a130
    // The three pieces of a bar, from this column of the picture. 0x60ab10, 0x60adb0, 0x60b060.
    void drawBar(int column, int top, int end, int height, int x, int y, int width, int alpha, uint32_t colour);
    void drawTimeSign(int alpha);        // 0x609590

    Image row_;                       // +0x1230: the pieces of the bars
    Image lamps_, sign_;              // +0xee58, +0x130d0: the time limit's
    Image icons_;
    std::array<Text, 2> texts_;       // +0xa58
    std::array<uint32_t, 4> palette_{};  // +0x1220: can't be chosen, can be, was chosen before
    std::array<int, early_select::kRows + 1> answers_{};   // +0xd9f0; behind the last one what the time limit answers
    std::array<int, early_select::kRows> rowOf_{};         // +0xda30: the row of an answer
    std::array<bool, early_select::kRows> usable_{};       // +0xda70
    std::array<Box, early_select::kRows> boxes_{}, largeBoxes_{};  // +0xdab0, +0xdbc0
    bool capturing_ = false;          // 0x9be2aa
    int left_ = 0;                    // +0xd9a0: frames since the answer, 20 to 0
    int finger_ = 0;                  // +0xd9a4: 1 it rests on a row, 2 it draws them up or down
    int rows_ = 0;                    // +0xd9a8
    int pieces_ = 0;                  // +0xd9ac
    int cursor_ = 0;                  // +0xd9c4
    int hovered_ = -1;                // +0xd9c8: the row under the mouse; -2 it has moved, beside them
    double hoverUntil_ = 0.0;         // +0xd9d0
    int glow_ = 0;                    // +0xd9dc: degrees; below 0 it waits
    int timeLeft_ = 0, timeWhole_ = 0;  // +0xd9e8, +0xd9ec
    int keyColumns_ = 1, perColumn_ = 1;  // +0xdcd0, +0xdcd4
    int mouseWaits_ = 0;              // +0xdcf0: 1 it will be put on the row under the cursor
};

}  // namespace nyan::luca
