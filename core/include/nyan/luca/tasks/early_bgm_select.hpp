#pragma once

// The choice of the music of LITBUS_WIN32.exe, the task BGMSelect (class cBGMSelect, vtable 0x7955e4): a small window with the pieces
// that have been heard, over the page that asks. The later games' is BGMSelect (tasks/bgm_select.hpp).

#include <vector>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/music_tracks.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class EarlyBgmSelect : public Task {
public:
    static constexpr int kTitleMusic = 100030;  // [0xf78010], from the constructor of the title: 0x53b280
    static constexpr int kRowHeight = 58, kRows = 11, kTop = 52, kHeight = 638;

    explicit EarlyBgmSelect(Engine& engine);

    // `chosen`: the number of the piece, 0 for none, below 0 for the title's own. 0x49db20.
    void open(int& chosen);

    void beforeFibers() override;  // 1, 0x49dba0: the key for the language
    void main() override;                // 10, 0x49dbb0
    void prepareDraw() override;         // 2, 0x49fb10
    void draw(DrawStep step) override;   // 14, 0x49fb80
    void resetFields() override { shown_ = false; }

    // The list's arithmetic, in rows.
    static float rowAbove(float top);                 // the wheel and PageUp
    static float rowBelow(float top, int rows);
    static float stickSpeed(float stick);             // pixels a frame: 0x49f5e6
    struct Step {
        int cursor = 0;
        int glideTo = -1;  // the list goes there
        bool moved = false;
    };
    static Step stepUp(int cursor, float top);         // 0x49f0a0 on
    static Step stepDown(int cursor, float top, int rows);

private:
    struct Row {
        int piece = 0;  // its place in the exe's table, which is the number shown
    };
    int last() const { return static_cast<int>(rows_.size()) - kRows; }  // the topmost row at the list's end; below 0: no scrolling
    int numberOf(int row) const { return pieces_[static_cast<size_t>(rows_[static_cast<size_t>(row)].piece)].number; }
    int rowOf(int number) const;
    int rowPlaying() const;                            // 0x4a0c20
    void measure();                                    // 9, 0x49da80
    void choose(int row);
    void scrollTo(float top);
    void scrollByFinger();
    void runOut();
    bool ownAsked();
    void useAll();
    void light();
    int left() const { return (width - width_ - 16) / 2; }
    int drawHint(int right, const TouchAreas::Box& cap, uint32_t box, uint32_t ink, int size, std::u16string_view text, TouchAreas::Box& area);

    Engine& engine_;
    std::vector<MusicTrack> pieces_;
    std::vector<Row> rows_;                            // +0xaa8, +0xab0
    SlideScreen slide_;                                // +0xa58
    TaskOffsets::Fade shade_;                          // +0xc88
    TaskOffsets::Fade top_;                            // +0xcf0: the row at the top
    int* chosen_ = nullptr;                            // +0xd80
    int cursor_ = 0;                                   // +0xc84
    int width_ = 0;                                    // +0xd58
    double lightSince_ = 0.0;                          // +0xd60
    float speed_ = 0.0f;                               // +0xd68: the list runs on so fast
    float dragFrom_ = -1.0f, dragFromPixels_ = 0.0f;   // +0xd70, +0xd74
    bool onBar_ = false;                               // +0xd7c
    TouchAreas::Box closeArea_, ownArea_;              // +0x128c, +0x12a4
    int closeBlink_ = 0, ownBlink_ = 0;                // +0x129c, +0x12b4
    bool closes_ = false, takesOwn_ = false;           // +0x12a0, +0x12b8
    bool shown_ = false;                               // +0xc80
};

}  // namespace nyan::luca
