#pragma once

// Effects of LITBUS_WIN32.exe that stay over or under the scene while its lines go on: gas, small moving pictures, a duel.
// What they have in common: tasks/litbus_effect.hpp.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Image;
class ImageRef;

// Gas: a layer of it behind the scene's pictures and one over them, which change with the scene's picture; and a burst of it that
// flies up. class cGas.
class LitbusGas final : public LitbusEffect {
public:
    explicit LitbusGas(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x5d2a50
    void listFiles(FileList& list) override;
    void onStart() override;                          // 0x5d2b90
    void main() override;                             // 0x5d2c10
    void beforeFibers() override;                     // 0x5d2be0
    void prepareDraw() override;                      // 0x5d3530
    void draw(DrawStep step) override;                // 0x5d3900
    void drawForCapture(DrawStep step) override;      // 0x5d3930
    void onPictureShown() override;                   // 0x5d3df0
    void onEnd() override;                            // 0x5d3e20
    void writeState(Bytes& out) override;             // 0x5d3f40
    void readState(ByteReader& in) override;          // 0x5d40a0
    bool rebuild() override;                          // 0x5d4190, 0x5d41e0

private:
    struct Layers {
        int over = 0, behind = 0;            // which kind of each, 0 = none
        int behindFrom = 0, alpha = 0;       // how strong the one behind begins, and how strong both become
        bool operator==(const Layers&) const = default;
    };
    void takeAsked();  // 0x5d42a0
    void drawLayers(DrawStep step, const Layers& layers);  // 0x5d3960
    void drawBehind(float x, bool lower, int alpha);
    void drawOver(bool second);
    bool burst();      // the first half of 0x5d2c10
    bool hurriedOn() const;

    ImageList list_;
    PicturePointer<Image> over_, behind_;  // +0xb2c, +0xb30
    Fader<int> overAlpha_, behindAlpha_;   // +0xa5c, +0xac4
    Layers now_, before_, asked_;          // +0xb94, +0xbc4, +0xbac
    int askedFrames_ = 0, frames_ = 0;     // +0xbbc, +0xba4
    bool isAsked_ = false;                 // +0xba8
    int burst_ = 0;                        // +0xa58: 1 the script waits for its end, 2 only for its beginning
    int64_t burstSince_ = 0;               // +0xb58
    float overLeft_ = 0.0f, overRight_ = 0.0f, overY_ = 0.0f;         // +0xb40
    float behindLow_ = 0.0f, behindHigh_ = 0.0f, behindY_ = 0.0f;     // +0xb4c
    float burstHeight_ = 0.0f;             // in +0xb60
};

// A small picture that changes to others in a rhythm the script gives. class cAnime.
class LitbusAnime final : public LitbusEffect {
public:
    explicit LitbusAnime(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x5ce450
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5ce620, 0x5ce2c0
    void listFiles(FileList& list) override;          // 0x5ce2c0
    void onStart() override;                          // 0x5ce6e0
    void main() override;                             // 0x5ce740
    void draw(DrawStep step) override;                // 0x5cee70
    bool rebuild() override;                          // 0x499c60

private:
    struct Shown {
        int picture = 0, alpha = 0, ms = 0;
    };
    struct Flash {
        int alpha = 0, frames = 0;
    };
    void showNext(const Shown& next);

    ImageList list_;
    Image* image_ = nullptr;      // +0xb78
    std::vector<Shown> shown_;    // the bytes at +0xba0
    std::vector<Flash> flashes_;  // the bytes at +0x24e0
    size_t nextShown_ = 0, nextFlash_ = 0;
    Fader<int> white_;            // +0x3df8
    bool runs_ = false;           // +0xb7c
    int64_t since_ = 0;           // +0xb98
    int wait_ = 0;                // +0xb90
    int flashAlpha_ = 0, flashFrames_ = 0;  // +0x3e60, +0x3e70
    int x_ = 0, y_ = 0;           // +0x24d0
    float angle_ = 0.0f;          // +0x24b8
    float zoom_ = 0.0f;           // +0x24bc, 0 = none
    int zoomX_ = 0, zoomY_ = 0, zoomFrames_ = 0, zoomEasing_ = 0;  // +0x24c0
    int count_ = 0;               // +0x24dc
};

// A duel in the wind: the scene comes near, somebody runs past with his shadows, hits flash. class cTokikazeSentou.
class LitbusTokikazeSentou final : public LitbusEffect {
public:
    explicit LitbusTokikazeSentou(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x6078e0, 0x607b50
    void filesAhead(OperandReader& in, FileList& list) override { listWith(asked_, int{in.i16()}, list); }  // 0x607a20
    void listFiles(FileList& list) override;          // 0x607780 and what 0x607b50 opens
    void onStart() override;                          // 0x608ac0
    void main() override;                             // 0x608c70
    bool rebuild() override { return Task::rebuild(); }  // 0x438fb0: a load does not end it
    void beforeFibers() override;                     // 0x608ad0
    void draw(DrawStep step) override;                // 0x6091a0

    // How the stage of the duel is seen (0x1045a8c, 0x1045af4, 0x1045b5c); the engine's own picture 201 is drawn with them.
    std::array<Fader<float>, 3> stage;

private:
    void comeNear(int easing, int picture);  // 0x607c55, 0x608143
    void shadows(int from, int to, bool leave);
    void storyStepsStage();

    ImageList list_;
    Fader<int> flash_;     // +0xb94
    int mode_ = 0;         // +0xbfc
    int asked_ = 0;        // the mode whose files are listed
    int64_t since_ = 0;    // +0xc08
    int hits_ = 0;         // +0xc10
    bool stageHangs_ = false;  // +0x1a of the three
};

}  // namespace nyan::luca
