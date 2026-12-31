#pragma once

// The way out of the program (class task::cExit, Kanon.exe vtable 0x140496888, object 0x1416360f0): asks, lets the picture
// fade away and closes the window. App starts it when the window is to be closed, the system menu with its last entry.

#include <array>
#include <cstdint>

#include "nyan/luca/language.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Dialog;
class Engine;

struct ExitRules {
    // Where the exe has its questions: Japanese, English, Chinese; 0 = none.
    std::array<uint64_t, kMostLanguages> question{};         // "do you want to quit"
    std::array<uint64_t, kMostLanguages> unsavedQuestion{};  // the same, with the hint that something isn't saved
    bool plainNeverCool = false;  // KOUSAI_TOSHI.exe: the plain question is always in brown (0x14128f091)
    // CARTAGRA.exe: no hint, but with Options::askToSaveOnExit it offers the quick save: the question and its three answers.
    bool offersSave = false;  // 0x1403344a0
    std::array<uint64_t, kMostLanguages> saveQuestion{};
    std::array<uint64_t, kMostLanguages> save{}, dontSave{}, cancel{};
    int sound = 0;      // of SYSSE.PAK, when it is asked for; 0 = none
    bool fades = true;  // false: gone at once (the exe waits 100 ms, then closes the window)
    int narrowButton = 0, narrowStep = 0;  // Dialog::buttonWidth and ::buttonStep for the three
};
ExitRules exitRulesFor(LucaGame game);

class Exit : public Task {
public:
    explicit Exit(Engine& engine);

    // startWithMode(): 1 doesn't ask.
    static constexpr int kWithoutQuestion = 1;

    // ---- slots
    void init() override;          // 11: Kanon.exe 0x1402d14b0, CARTAGRA.exe 0x140334470, LUNARiA.exe 0x1402b2930, AIR.exe 0x1402d03c0
    void beforeFibers() override;  // 1: Kanon.exe 0x1402d14c0, CARTAGRA.exe 0x140334480
    // 12: Kanon.exe 0x1402d14e0, CARTAGRA.exe 0x1403344a0, LUNARiA.exe 0x1402b2960, AIR.exe 0x1402d03f0
    void main() override;
    void onStart() override;       // 14: Kanon.exe 0x1400799a0, CARTAGRA.exe 0x1400d0480, LUNARiA.exe 0x140078ea0, AIR.exe 0x140079e80
    void resetFields() override;   // 26: Kanon.exe 0x1402d1c50, CARTAGRA.exe 0x140334ef0

private:
    friend struct ExitProbe;  // tests

    // The scenario runs, and what the player would lose can be saved.
    bool unsaved();
    bool mayQuit();     // asks; false: the player stays
    bool askToSave(Dialog& dialog);
    void quickSave();
    void useInput();

    Engine& engine_;
    ExitRules rules_;
};

}  // namespace nyan::luca
