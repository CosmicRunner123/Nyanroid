#pragma once

// The effects that lie in a scene of HarmoniaFHD.exe: a sandstorm (cSandStorm), white flashes with a sound at odd times
// (cSionaHorrorFlash), a torn screen (cCollapseNoise) and a picture out of focus (cSoftFilter). Only that exe has them.

#include <array>
#include <limits>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class SandStorm : public ImageLinkedTask {
public:
    explicit SandStorm(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 37: 0x140351880: the place, then i16 mode (1)
    void main() override;                             // 11: 0x1403518c0
    void prepareDraw() override;                      // 3: 0x140352850
    void draw(DrawStep step) override;                // 17: 0x140352b10

    static constexpr int kPictures = 22;

private:
    int mode_ = 0;  // +0xe28: 1 = thin
    ImageList list_;  // +0xe30
    std::array<Image*, kPictures> pictures_{};  // +0x1088
};

class SionaHorrorFlash : public ImageLinkedTask {
public:
    explicit SionaHorrorFlash(Engine& engine);
    // 37 (0x140352c30) is the base's
    void listFiles(FileList& files) override;  // 30: 0x140352c40
    void onStart() override;                   // 13: 0x140352c60
    void main() override;                      // 11: 0x140352d00
    void draw(DrawStep step) override;         // 17: 0x140353010
    void resetFields() override;               // 25: 0x140353090

private:
    double since_ = 0.0;                                      // +0xe18: ms
    double kept_ = std::numeric_limits<double>::quiet_NaN();  // +0xe20: how long it had waited when it was closed
    int step_ = 0;                                            // +0xe28
    int wait_ = 0;                                            // +0xe2c: ms
    Fader<int> light_;                                        // +0xe30
    RandomGenerator random_;                                  // +0xec0
    int which_ = 0;                                           // +0x1888: of two channels in turn
};

class CollapseNoise : public ImageLinkedTask {
public:
    explicit CollapseNoise(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 37: 0x14033f2b0: the place, then i16 kind (1)
    void main() override;                             // 11: 0x14033f420
    void prepareDraw() override;                      // 3: 0x14033f870
    void draw(DrawStep step) override;                // 17: 0x14033ff00
    void writeState(Bytes& out) override;             // 48: 0x140340250
    void readState(ByteReader& in) override;          // 49: 0x140340270

private:
    static constexpr int kLines = 32, kBoxes = 100;
    struct Line {
        Fader<int> place;
        int alpha = 0;  // +0x90
    };
    struct Box {
        int x = 0, y = 0, width = 0, height = 0, alpha = 0;
        double until = 0.0;  // FrameClock::counter()
    };
    void setKind(int kind);
    void moveLines(std::array<Line, kLines>& lines, int count, int size);

    RandomGenerator random_;               // +0xe30
    int kind_ = 0;                         // +0x17f8
    int across_ = 0, upright_ = 0;         // +0x17fc, +0x1800
    int boxes_ = 0;                        // +0x1804
    int sizeFrom_ = 0, sizeTo_ = 0;        // +0x1808
    std::array<Line, kLines> uprightLines_;  // +0x18a0
    std::array<Line, kLines> acrossLines_;   // +0x2ba0
    std::array<Box, kBoxes> box_{};          // +0x3ea0
};

class SoftFilter : public ImageLinkedTask {
public:
    using ImageLinkedTask::ImageLinkedTask;
    void startFromScript(ScriptVm& script) override;  // 37: 0x140353180: the place, then i16 group (0)
    void main() override;                             // 11: 0x1403531c0
    void draw(DrawStep step) override;                // 17: 0x140353210
    bool rebuild() override;                          // 52: 0x140353720

private:
    int group_ = 0;  // +0xe18
};

}  // namespace nyan::luca
