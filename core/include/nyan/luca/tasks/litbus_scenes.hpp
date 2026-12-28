#pragma once

// What LITBUS_WIN32.exe lays over a scene or does to it with a few pictures: a heartbeat, the sea, doves, noise, an explosion, two
// sickles. What they have in common: tasks/litbus_effect.hpp.

#include <array>
#include <cstdint>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"

namespace nyan::luca {

class Image;
class ImageRef;

// A heart beats: the scene grows and shrinks again with a sound, once or again and again, in half of its kinds with a dark blue
// over it. class cHeart.
class LitbusHeart final : public LitbusEffect {
public:
    explicit LitbusHeart(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x54d9e0
    void listFiles(FileList& list) override;          // 0x54d9b0
    void onStart() override;                          // 0x54db70
    void main() override;                             // 0x54dba0
    void draw(DrawStep step) override;                // 0x54e510
    void onEnd() override;                            // 0x54e580
    void writeState(Bytes& out) override;             // 0x54e6a0
    void readState(ByteReader& in) override;          // 0x54e780
    bool rebuild() override;                          // 0x54e840

private:
    void put(int kind, int ms);
    void zoomTo(float by);  // layer 0 about the middle of the screen
    float zoomNow() const;
    bool goesOn() const { return kind_ >= 2; }

    Fader<int> dark_;          // +0xadc
    int ms_ = 0, half_ = 0, kind_ = 0;  // +0xac8, acc, ad0
    int beat_ = 0;             // +0xad8
    float depth_ = 0.0f;       // +0xb44
    bool beats_ = false;       // +0xb54
    struct {                   // +0xb48
        bool beats = false;
        int kind = 0, ms = 0;
    } saved_;
};

// Under water: one picture, light over it, then white. class cSea.
class LitbusSea final : public LitbusEffect {
public:
    explicit LitbusSea(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x55a4f0
    void listFiles(FileList& list) override;          // 0x55a430
    void main() override;                             // 0x55a550
    void beforeFibers() override { waits(); }         // 0x55a540
    void draw(DrawStep step) override;                // 0x55a970

private:
    ImageList list_;
    Fader<int> white_;  // +0xb10
};

// Three doves fly across the sky. class cHato.
class LitbusHato final : public LitbusEffect {
public:
    explicit LitbusHato(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x54ce10
    void listFiles(FileList& list) override;          // 0x54ce90
    void main() override;                             // 0x54cfb0
    void draw(DrawStep step) override;                // 0x54d860
    bool rebuild() override;                          // 0x54d880

private:
    ImageList list_;
};

// A screen without a picture: noise that brightens and darkens over a last one. class cNoise2513.
class LitbusNoise2513 final : public LitbusEffect {
public:
    explicit LitbusNoise2513(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x5583d0
    void listFiles(FileList& list) override;          // 0x558260
    void main() override;                             // 0x558410
    bool rebuild() override { return Task::rebuild(); }  // 0x438fb0: a load does not end it
    void beforeFibers() override { wholeKey(); }      // 0x54a140
    void draw(DrawStep step) override;                // 0x558ad0
    void resetFields() override;                      // the noise is gone until main() has it again

private:
    ImageList list_;
    std::array<Image*, 3> noises_{};  // +0xb0c
    ImageRef* noise_ = nullptr;       // +0xb18
    int64_t since_ = 0;               // +0xb30
};

// Noise over the scene until the script takes it away. class cNoise0518.
class LitbusNoise0518 final : public LitbusEffect {
public:
    explicit LitbusNoise0518(Engine& engine);
    void startFromScript(ScriptVm& script) override;  // 0x5fe7c0
    void filesAhead(OperandReader& in, FileList& list) override;  // 0x5d4f20
    void listFiles(FileList& list) override;          // 0x5fe6b0
    void onStart() override;                          // 0x5fe930
    void main() override;                             // 0x5fe970
    void prepareDraw() override;                      // 0x5feb50
    void draw(DrawStep step) override;                // 0x5d6170
    bool rebuild() override;                          // 0x5feb90

private:
    ImageList list_;
    std::array<Image*, 3> noises_{};  // +0xb18
    PicturePointer<ImageRef> noise_;  // +0xb24
    int64_t since_ = 0;               // +0xb10
    int kind_ = 0;                    // +0xb08
};

// An explosion: a flash, the screen jumps, and smoke goes by for a long time. class cBakuha.
class LitbusBakuha final : public LitbusEffect {
public:
    explicit LitbusBakuha(Engine& engine);
    void listFiles(FileList& list) override;    // 0x5cefc0
    void onStart() override { hold(); }         // 0x5cf090
    void main() override;                       // 0x5cf0a0
    void draw(DrawStep step) override;          // 0x5cf6c0
    void onPictureShown() override;             // 0x5cf710
    void fadeAway(int frames);                  // 0x5cf730: the player walks on in the maze

private:
    ImageList list_;
    PicturePointer<Image> smoke_;  // +0xa58
    Fader<int> there_;             // +0xb10
};

// Two sickles come flying at the player. class cKama.
class LitbusKama final : public LitbusEffect {
public:
    explicit LitbusKama(Engine& engine);
    void listFiles(FileList& list) override;  // 0x5d44a0
    void onStart() override { hold(); }       // 0x5cf090
    void main() override;                     // 0x5d4560
    bool rebuild() override { return Task::rebuild(); }  // 0x438fb0: a load does not end it
    void prepareDraw() override;              // 0x5d4c70
    void draw(DrawStep step) override;        // 0x54d860

private:
    void comeFlying(Image& sickle, int x, int y, float from, float to, int startDelay);

    ImageList list_;
    PicturePointer<Image> right_, left_;  // +0xb08, +0xb0c
    int64_t since_ = 0;                   // +0xb18
};

}  // namespace nyan::luca
