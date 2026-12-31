#pragma once

// The small window over the options in which the player ticks what the shortcut menu of the message window offers (class
// task::cShortcutMenuMinimum, CARTAGRA.exe vtable 0x14050daa0, object 0x141819c50, 0x7830 bytes; a child of the options).
// Only CARTAGRA.exe has it. It is built like the list of languages of the other games (tasks/language_list.hpp), which
// CARTAGRA.exe doesn't have. The row "shortcut menu" of the options' first page starts it (0x140372430, set at 0x14036808b).

#include <array>
#include <cstdint>
#include <functional>

#include "nyan/luca/guide_buttons.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/item_select.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"
#include "nyan/luca/text_object.hpp"

namespace nyan::luca {

class Engine;

class ShortcutMenuMinimum : public Task {
public:
    static constexpr int kItems = 13;      // the switches Options::own[1..13] (0x14059f4d8 to e4)
    static constexpr int kMost = 4;        // so many can be ticked: the others can't be chosen then (0x14037c300)
    // The picture of row i is the strip number kStrip[kKind[i]] of the message window's picture of shortcuts.
    static constexpr std::array<int, kItems> kKind{12, 0, 1, 2, 7, 8, 3, 4, 5, 9, 10, 11, 6};     // 0x140518b70, c10, c80, 6
    static constexpr std::array<int, kItems> kStrip{1, 2, 3, 6, 7, 8, 12, 4, 5, 9, 10, 11, 0};    // 0x14037a5ad; [12]: see .cpp

    explicit ShortcutMenuMinimum(Engine& engine);

    void prepareDraw() override;        // 3, CARTAGRA.exe 0x14037ba50
    void init() override;               // 11, 0x140360720
    void main() override;               // 12, 0x14037a1c0
    void draw(DrawStep step) override;  // 18, 0x14037bbc0
    void resetFields() override;        // 26, 0x1403626b0

    // How many of the switches are on. In 0x14037c300.
    static int ticked(const int* switches);
    // An item can be chosen: it is ticked, or fewer than kMost are. 0x14037c300.
    static bool usable(const int* switches, int item);
    // A colour over another one: `over` as strong as its alpha, the rest of `under`. 0x140362910.
    static uint32_t mixed(uint32_t under, uint32_t over);

    // The places of what draw() draws, from the place of the rows; of the shade over the options; of a row's box.
    struct Rect {
        int x = 0, y = 0, w = 0, h = 0;
    };
    struct Layout {
        Rect titleBox, window, line;
        int titleY = 0;
        float hintX = 0.0f, hintY = 0.0f;
    };
    static Layout layout(const Rect& rows, int width, int titleWidth, int titleHeight, int hintGap, bool hintOver);
    static std::array<Rect, 5> shadeRects(int width, int height, const Rect& page, int row);
    static std::array<int, 2> markPlace(int width, int left, int top, int height);

    // The options are on show with their second page, whose sample of the texts stays lighter.
    static bool overOptionsNow(Engine& engine);
    static void drawShadeOverOptions(Engine& engine, int shade, const std::function<int()>& now);

private:
    int* switches() const;
    void openParts();
    void addRows();
    void drawRow(ItemSelect::Item& item, ItemSelect::Cursor& cursor, int number);  // 0x14037b540
    void playSound(int sound);                                                    // 0x1403626d0, 0x1400f4ec0
    ItemSelect::Box rows() const;                                                 // 0x140031380 and what follows it
    void drawShade(int shade);

    Engine& engine_;
    SlideScreen slide_;        // +0xd70
    ItemSelect list_;          // +0xde0
    GuideButtons hint_;        // +0x3478
    Image tick_;               // +0x3f50
    LanguageTexts title_;      // +0x6048
    AskedFader<int> shade_;    // +0x77a0: black over everything behind the window
    int columnWidth_ = 0;
    bool open_ = false;        // +0x7828
    bool overOptions_ = false; // +0x7829: the options are open on their second page, which stays lighter than the rest
};

}  // namespace nyan::luca
