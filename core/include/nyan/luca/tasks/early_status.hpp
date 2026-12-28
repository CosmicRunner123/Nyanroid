#pragma once

// The page of the fighters in LITBUS_WIN32.exe, the task Status (class cStatus, vtable 0x79f7bc, object 0xf6f510): a tab for each one
// who is in the ranking, with portrait, title, seven numbers and what he or she owns. The system menu opens it. No later game has one.

#include <array>
#include <string>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;
struct BattleWords;

class EarlyStatus : public Task {
public:
    static constexpr int kFighters = 10;

    explicit EarlyStatus(Engine& engine);

    void init() override;                 // 9, 0x535cc0, and 0x56b2b0 for the words
    void onStart() override;              // 12, 0x535eb0
    void main() override;                 // 10, 0x535f20
    void prepareDraw() override;          // 13, 0x537050
    void draw(DrawStep step) override;    // 14, 0x537260
    void resetFields() override { shown_ = false; }

private:
    int fighter() const { return fighters_[static_cast<size_t>(page_)]; }
    int32_t variable(int number) const;
    BattleWords& words() const;
    void openPictures();
    void change(int direction);           // 0x537830; 0: at once, else the new portrait comes from this side
    void fillTexts();
    void giveIcons();
    void turn(int by);
    void drawNumber(int x, int y, int value);  // 0x537700
    bool portraitMoves() const;           // 0x462840

    Engine& engine_;
    ImageList pictures_, portraits_;                   // +0xa58, +0xb08
    TouchAreas tabAreas_;                              // +0xbb8
    SlideScreen slide_;                                // +0xc24
    GuideButtons hints_;                               // +0xc70
    bool shown_ = false;                               // +0xdd8
    PicturePointer<Image> sheet_, tabSheet_;           // +0xddc, +0xde0
    PicturePointer<Image> panel_, glass_;              // +0xde4, +0xde8
    std::array<PicturePointer<ImageRef>, kFighters> tabs_;  // +0xdf4
    PicturePointer<ImageRef> lit_;                     // +0xe1c
    PicturePointer<Image> now_, before_;               // +0xe24, +0xe28: portraits
    PicturePointer<Image> names_, ranks_, digits_;     // +0xe2c, +0xe30, +0xe20
    std::array<Text, 2> titles_, things_;              // +0xe38, +0x1528: by language
    Image letters_;                                    // of the things' small pictures
    std::array<int, kFighters> fighters_{};            // +0x1c18: who has a tab
    int count_ = 0;                                    // +0x1c40
    int page_ = 0;                                     // +0x1c44, kept for the next time
};

}  // namespace nyan::luca
