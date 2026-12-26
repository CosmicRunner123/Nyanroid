#pragma once

// The end roll of Kanon.exe (class task::cKanon_EndRoll, vtable 0x1404a04a0, object 0x1416e87b0, 0x23a0 bytes): the script's
// TASK command starts it. Two long pictures with the names rise past to a piece of music; then a card with 35 falling petals
// stays for the length of a second piece. A key ends each half on its own, a tap or the decide key only when the text the
// script stands at was read before. Only Kanon.exe has it.

#include <array>
#include <cstdint>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/task.hpp"

namespace nyan::luca {

class Engine;
class Image;

// The petals of its second half: where they are and how they turn, without their pictures.
struct EndRollPetals {
    static constexpr int kCount = 35;

    // The exe keeps the place, the speeds and the size in the task (+0x1430, 0x1c bytes each), the rest on MAIN's stack.
    struct Petal {
        float x = 0.0f, y = 0.0f;
        float speedX = 0.0f, speedY = 0.0f;  // for each 1/60 s
        float size = 0.0f;
        float centreX = 0.0f, centreY = 0.0f;  // what it turns around: parts of its width and height
        std::array<float, 3> spin{};         // degrees for each 1/60 s, about x, y and z
        std::array<float, 3> angle{};        // how far it has turned (the exe has it in the picture: ImageLayer::turn)

        float height() const { return (size + 2.0f) * 38.0f / 10.0f; }
        float width() const { return height() * 121.0f / 161.0f; }
    };

    std::array<Petal, kCount> petals;
    int width = 0, height = 0;  // the task's
    RandomGenerator* places = nullptr;  // +0x19d4: where they begin, how fast and how large
    RandomGenerator* turns = nullptr;   // 0x141506220: how they turn

    void chooseTurns();       // before the second half, for all
    void place(int i);        // anywhere on the screen
    // One frame of it. startY: where one that has left the screen comes in again; spins: how many different speeds it may
    // turn with.
    void fall(int i, double units, float startY, int spins);
    // The part of a frame that lies behind the end of a phase: the exe counts it in float.
    void fallOver(int i, float units);

private:
    void moveOrReturn(int i, float x, float y, float startY, int spins);
};

class KanonEndRoll : public Task {
public:
    explicit KanonEndRoll(Engine& engine);  // 0x140358590
    ~KanonEndRoll() override;

    // ---- slots
    void beforeFibers() override;                        // 1: 0x140358ee0, the keys that end it
    void main() override;                                // 12: 0x1403591c0
    void draw(DrawStep step) override;                   // 18: 0x14035cc70
    void onEnd() override;                               // 25: 0x14035cf20
    void resetFields() override;                         // 26: 0x14035cfb0
    void listFiles(FileList& files) override;            // 31: 0x140358e70
    void startFromScript(ScriptVm& script) override;     // 38: 0x1403588a0. Operands: i16 with a wait, then i16 its ms
    bool rebuild() override;                             // 53: 0x1401b2410
    void scriptCommand(ScriptVm& script) override;       // 78: 0x140358a40

private:
    friend struct KanonEndRollProbe;  // tests

    void playMusic(int id);  // 0x14035cfd0
    void skipNow();          // written out twice in slot 1
    void endBlock();
    bool fadesRun();
    bool screenOpens();
    void emptyScene();

    // MAIN's parts.
    void names();
    bool namesStep();  // the switch of the first loop
    void betweenHalves();
    void card();
    void showCard();
    void cardStep(int& phaseFrames, float& elapsed);
    void leave();
    void applyPetal(int i);

    Engine& engine_;
    ImageList list_;     // +0xdf8
    ImageList spare_;    // +0x1050: nothing is ever put into it
    std::array<Image*, EndRollPetals::kCount> petalImages_{};  // +0x12a8
    Image* card_ = nullptr;   // +0x13c0
    Image* petal_ = nullptr;  // +0x13f8: the picture they all show
    EndRollPetals petals_;    // +0x1430
    int withWait_ = 0;        // +0x1804: the first operand
    bool cardShown_ = false;  // +0x1808: the list is drawn
    int waitMs_ = 0;          // +0x180c: how long the script's music goes on before the names come
    bool goOn_ = false;       // +0x1810: the next step comes when the wait is over
    bool secondHalf_ = false;  // +0x1811
    bool skipped_ = false;    // +0x1812: the player ended the second half
    bool stops_ = false;      // +0x1813: ends the second half at once. Nothing sets it
    Fader<int> black_;        // +0x18b0: over the message. Nothing but its end is ever asked of it
    Fader<int> white_;        // +0x1940: the same, for the player's way out of the first half
    float wait_ = 0.0f;       // +0x19d0: in 1/60 s
    RandomGenerator places_;  // +0x19d4
    RandomGenerator turns_;   // 0x141506220, which nobody else uses
    bool phaseRuns_ = false;  // +0x239c
    // +0xddc: 0 to 4 and 100 to 102 of the names, 0 to 2 of the card, below 0 = over.
    int step_ = 0;
};

}  // namespace nyan::luca
