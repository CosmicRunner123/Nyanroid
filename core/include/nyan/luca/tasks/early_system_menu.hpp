#pragma once

// The menu of the running story in LITBUS_WIN32.exe (class task::cSystemMenu, vtable 0x79fa0c, object 0xf711d0): six pictures in a
// row and three below over a dark veil. The later exes have lists (cItemSelect) for it; here it has a cursor of its own.
//
// Left out, as only a developers' build shows them (0x8bbf6c == 2): the buttons 9 (volumes of the voices) and 10 (a connection to
// a PC).

#include <array>

#include "nyan/luca/tasks/system_menu.hpp"
#include "nyan/luca/input.hpp"

namespace nyan::luca {

class EarlySystemMenu : public SystemMenu {
public:
    enum Row { Save, Load, Status, Keyword, Options, Title, QuickSave, QuickLoad, Exit, kRows };
    static constexpr int kFirstRow = 6;  // so many in the upper one, +0xd38

    explicit EarlySystemMenu(Engine& engine) : SystemMenu(engine) {}

    // Where the arrow keys lead to from `row`: along a row and round its ends, or to the other one. In 0x539540.
    static int along(int row, int by);
    static int across(int row);

    void forgetPlace() override { cursor_ = -1; }  // 0x53ad10
    void cursorAfterOptions() override {}
    void quickSaveGone() override { buttons_[QuickLoad].usable = false; }  // in 0x4a3f50

    void beforeFibers() override;  // 1, 0x49dba0: the key for the language
    void init() override;               // 9, 0x538570
    void onStart() override;            // 12, 0x538670
    void main() override;               // 10, 0x539290
    void draw(DrawStep step) override;  // 14, 0x53a6a0
    void afterCapture() override {}
    void afterScene() override {}
    void onEnd() override;              // 20, 0x53ace0
    void onLanguageChange() override {}

private:
    struct Button {
        Image* plain = nullptr;
        Image* lit = nullptr;
        int x = 0, y = 0;
        bool usable = true;
        FiberTask* task = nullptr;
        int mode = -1;  // below 0: without
    };

    bool choose();  // 0x539540: false if the menu is to close
    void moveTo(int row);
    void glowLater();
    void mouseToCursor();  // 0x53ad20

    std::array<Button, kRows> buttons_;  // +0xb14
    TouchAreas areas_;                   // +0xc54
    int cursor_ = 0;                     // +0xc40, kept from one opening to the next
    double glowSince_ = 0.0;             // +0xc48
    int blink_ = 0;                      // +0xc50
};

}  // namespace nyan::luca
