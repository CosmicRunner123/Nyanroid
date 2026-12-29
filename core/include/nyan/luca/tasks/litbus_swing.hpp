#pragma once

// A small game of LITBUS_WIN32.exe: two gauges rise and fall, and the player stops both at once; how high they stand decides what
// becomes of it. class cMgNA. Addresses without a name are LITBUS_WIN32.exe's.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class LitbusSwing final : public LitbusEffect {
public:
    explicit LitbusSwing(Engine& engine);
    void startFromScript(ScriptVm& script) override;                   // 38: i16 mode, 0x592260
    void filesOfWalk(Context& walker, FileList& list) override;  // slot 60: 0x5923e0
    void listFiles(FileList& files) override { listFor(files, mode_, result()); }  // 0x591d90
    void onStart() override;             // 0x592510
    bool onOpen() override;              // 0x592560
    bool onContinue() override;          // 0x593250
    bool onClose() override { goOn(); return false; }  // 0x554120
    void draw(DrawStep step) override;   // 0x594530
    void writeState(Bytes& out) override;       // 0x5946c0
    void readState(ByteReader& in) override;    // 0x5947b0
    void writeStateLate(Bytes& out) override;   // 0x594750
    void readStateLate(ByteReader& in) override;  // 0x594860
    bool rebuild() override;             // 0x5948e0

    // ---- arithmetic
    static constexpr int kTop = 300;
    // One gauge: up to its top and down again in a time that is drawn anew each time.
    struct Gauge {
        int value = 0;             // 0 to 301; shown up to 300
        int height = kTop + 1;     // +4
        int passed = 0;            // +8, 1/60 s
        int period = 0;            // +0xc
        int shown() const { return value < kTop ? value : kTop; }
        void step(int units, RandomGenerator& random);  // 0x591c40
    };
    // What the player has made of it, 0 to 4, 0 is best: 0x593715.
    static int resultOf(int first, int second);

private:
    static constexpr int kPictures = 5;

    void listFor(FileList& files, int mode, int32_t result) const;  // 0x591db0
    int32_t result() const;
    void titles();          // the pictures' places at the beginning
    void standing();        // all of it as it is after a load
    void showGauge(Image& gauge, const Gauge& of, int x);
    bool stopped() const;   // the key, or a finger
    void openResult();      // phase 100
    void fly();             // phase 102
    void turnBy(Image& image, float degrees);  // about its middle and the foot of the first one

    std::vector<int32_t> heights_;     // little_busters::kResultHeights
    RandomGenerator random_;           // 0x102be50
    int mode_ = 0;                     // +0xd1c: 0 the game, 1 what comes of it, 2 after a load
    int phase_ = 0;                    // +0x9fc
    int pause_ = 0;                    // +0xd20: frames
    int count_ = 0;                    // +0xd24
    int pictures_ = 4;                 // +0xd18
    bool drawn_ = false;               // +0xd98
    int saved_ = 0;                    // +0xd9c
    Gauge first_, second_;             // +0xda0, +0xdb0
    FileList filesOfResult_;           // +0xa58
    ImageList sheets_, back_, front_;  // +0xac8, +0xb78, +0xc28
    Fader<int> flash_;                 // +0xd30

    std::array<Image*, kPictures> scene_{};       // +0xce4
    Image *left_ = nullptr, *right_ = nullptr;    // +0xcdc, +0xce0
    Image *title_ = nullptr, *help_ = nullptr;    // +0xcf8, +0xcfc
    std::array<Image*, 2> frame_{}, cover_{}, gauge_{};  // +0xd00, +0xd08, +0xd10
};

}  // namespace nyan::luca
