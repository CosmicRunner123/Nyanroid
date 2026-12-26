#pragma once

// AIR.exe's flashes (class task::cFlash, vtable 0x1404999a0, 0xf00 bytes): red or white comes over the scene within six frames, the
// scene behind it may change, and the colour goes again. The exe has two of them, task::Flash (0x1417a21b0) and task::Flash_CHAR
// (0x1417a30b0); the second one, which its code tells by its address, puts a character of the third group of pictures up while all
// is covered.

#include <cstdint>
#include <string>

#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;

class Flash : public Task {
public:
    enum class Which { Plain, Character };
    Flash(Engine& engine, Which which);  // 0x140361f90

    // ---- slots
    void beforeFibers() override;                     // 1: 0x140362ab0
    void main() override;                             // 12: 0x1403627e0
    void draw(DrawStep step) override;                // 18: 0x140362d10
    void resetFields() override;                      // 26: 0x140363210
    // 38: a text, the colour; i16 kind; of Flash an s8, whether the scene changes; of Flash_CHAR a text, the picture's name, and an
    // i16, its place; s8 whether the script goes on at once. 0x140362230.
    void startFromScript(ScriptVm& script) override;
    bool rebuild() override;                          // 53: 0x1401b69f0
    void onScriptInit() override;                     // 58: 0x1401bff30

    // How far from the middle a place is, for a screen this wide. 0x140363230.
    static int placeOffset(int place, int screenWidth);

private:
    // What the exe has in letters: the two colours, and parts of the names of the characters that stand elsewhere.
    struct Names {
        std::string red, white;
        std::string lower, left, right;
    };
    void readNames();
    void changeScene(bool atOnce);
    void drawScene();

    Engine& engine_;
    const Which which_;
    Names names_;
    Fader<int> fader_;     // +0xdf8
    int32_t alpha_ = 0;    // +0xe88
    // (+0xe8c, +0xe8d: whether a run mode or the key to skip was on at the start; nothing reads them.)
    bool canBeCut_ = false;     // +0xe8e: nothing in the exe sets it
    std::string colour_;        // +0xe90
    int32_t kind_ = 0;          // +0xeb8: 98 goes within 30 frames, 99 within 6, others at once
    bool changesScene_ = false;  // +0xebc
    bool goes_ = false;          // +0xebd: the second half
    bool goesOn_ = false;        // +0xebe
    std::string pictureName_;    // +0xec0
    int32_t picture_ = 0;        // +0xee8
    int32_t place_ = 0;          // +0xeec
    int32_t down_ = 0;           // +0xef0
    int32_t aside_ = 0;          // +0xef4
};

}  // namespace nyan::luca
