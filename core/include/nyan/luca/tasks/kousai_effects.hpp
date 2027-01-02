#pragma once

// The effects of KOUSAI_TOSHI.exe alone: the scene that goes under one colour (cAllFadeOut), a flash (cFlash), a time of day that slides in
// (cTimeDisp), pieces that drift over the picture (cWeatherC) and a picture that moves from a packed file (cDZPlay). Every one is one of the
// scenario's pictures.

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "nyan/luca/image_list.hpp"
#include "nyan/luca/image_motion.hpp"
#include "nyan/luca/siglus_draw.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

class AllFadeOut : public ImageLinkedTask {
public:
    explicit AllFadeOut(Engine& engine);
    // 38: 0x1403b67b0: u16 picture of one colour (0: black), u16 ms, i16 how it is mixed (1). It takes the first free place of the last group
    // that has one.
    void startFromScript(ScriptVm& script) override;
    void main() override;               // 13: 0x1403b6b70
    void draw(DrawStep step) override;  // 18: 0x1403b6eb0

private:
    void emptyScene(Context& context);

    int colour_ = 0;  // +0xe20
    int frames_ = 0;  // +0xe24
    int mode_ = 0;    // +0xe28
    Fader<int> alpha_;  // +0xd98
};

class KousaiFlash : public ImageLinkedTask {
public:
    explicit KousaiFlash(Engine& engine);
    // 38: 0x1403c0f10: the place, then u8 red, green, blue (255), u8 how strong (192), i32 ms (300), u8 easing (0), u8 the step it is drawn in
    // (13: in the picture), u8 1 = added (0).
    void startFromScript(ScriptVm& script) override;
    void main() override;               // 13: 0x1403c0fe0
    void draw(DrawStep step) override;  // 18: 0x1403c12b0

    // How strong it is after so many ms; -1: it is over.
    static int strengthAt(int now, int ms, int strength, int easing);

private:
    ImageList list_;  // +0xd98
    int red_ = 0, green_ = 0, blue_ = 0, strength_ = 0;  // +0xff8
    int ms_ = 0;                                         // +0x1008
    int easing_ = 0, step_ = 0, added_ = 0;              // +0x100c
};

class TimeDisp : public ImageLinkedTask {
public:
    explicit TimeDisp(Engine& engine);
    void listFiles(FileList& files) override;         // 31: 0x1403caf50
    void startFromScript(ScriptVm& script) override;  // 38: 0x1403caf80: the place, i32 (kept, read by nobody), a text of four digits
    void main() override;                             // 13: 0x1403cb2a0
    void prepareDraw() override;                      // 3: 0x1403cbf60
    void draw(DrawStep step) override;
    bool rebuild() override;                          // 53: 0x1403cbf70
    void resetFields() override;                      // 26: 0x1403cbfd0

private:
    ImageList list_;                  // +0xd98
    SiglusDraw timeline_;             // +0x1020
    std::array<int, 4> digits_{};     // +0x107c: not in a state
};

// Pieces of a sheet of four that come up, drift with a sway, fade and come up elsewhere (0xb0 bytes, 0x1403c65e0 to 0x1403c75b0). The class
// has more ways to move and to choose cells; here are those the one task that has it asks for.
class KousaiDrift {
public:
    struct Piece {  // 0x58 bytes
        int state = 0;                   // +0x00: 0 hasn't come yet, 1 comes, 2 is there, 3 goes
        int x = 0, y = 0;                // +0x04
        int periodX = 0, periodY = 0;    // +0x0c: ms for 1000 pixels
        int age = 0;                     // +0x14
        int swayTimeX = 0, swayTimeY = 0;  // +0x18
        int swayX = 0, swayY = 0;        // +0x20
        int swayAge = 0;                 // +0x28
        int scale = 0;                   // +0x2c: thousandths
        int life = 0;                    // +0x34
        int length = 0, time = 0;        // +0x38: of this state, ms
    };
    explicit KousaiDrift(Services& services) : services_(services) {}

    // 0x1403c6740, what the task writes, 0x1403c65e0 and 0x1403c67f0. Pieces of an earlier run stay as they were, but the first.
    void begin(Image* const* pictures, int count, int cell, int periodX, int periodY, int swayTime, int sway, int scale);
    void step(float ms);  // 0x1403c6d90
    void place();         // 0x1403c6f40

    const std::vector<Piece>& pieces() const { return pieces_; }

private:
    void roll(int number, int state);  // 0x1403c67f0

    Services& services_;
    std::vector<Image*> pictures_;
    int cell_ = 0;
    int periodX_ = 0, periodY_ = 0, swayTime_ = 0, sway_ = 0, scale_ = 0;
    std::vector<Piece> pieces_;  // +0x68
};

class WeatherC : public ImageLinkedTask {
public:
    explicit WeatherC(Engine& engine);
    void init() override;                             // 12: 0x1403cc570
    void listFiles(FileList& files) override;         // 31: 0x1403cc680
    void startFromScript(ScriptVm& script) override;  // 38: 0x1403cc690: the place, then five i32: how many, how fast, where to, 1, 255
    void main() override;                             // 13: 0x1403cc880
    void draw(DrawStep step) override;

    static constexpr int kPictures = 54;

private:
    ImageList list_;  // +0xd98
    std::array<Image*, kPictures> pictures_{};  // +0xff0
    std::array<KousaiDrift, 4> drifts_;         // +0x13c0
    std::array<std::unique_ptr<TaskValue>, 5> values_;  // +0x16d8
};

// A frame of a packed picture that moves: what it changes of the one before, one byte for each pixel. 0x1403b8d70.
struct DzFrame {
    // Unpacks all its parts into `pixels`, which holds the frame before; `palette`: 256 x B, G, R, A. False: damaged, what was unpacked
    // until then stays.
    static bool unpack(std::span<const uint8_t> file, std::span<uint8_t> pixels, std::span<uint8_t> palette);
};

class DZPlay : public ImageLinkedTask {
public:
    explicit DZPlay(Engine& engine);
    void scriptCommand(ScriptVm& script) override;    // 80: 0x1403b9390
    void startFromScript(ScriptVm& script) override;  // 38: 0x1403b93e0: the place, u16 file, i32 frames per second, i32 stays at its end
    void main() override;                             // 13: 0x1403b9450
    void draw(DrawStep step) override;                // 18: 0x1403b9ad0
    void writeState(Bytes& out) override;             // 49: 0x1403b9b00
    void readState(ByteReader& in) override;          // 50: 0x1403b9b50
    void resetFields() override;                      // 26: 0x1403b9c60

    static constexpr int kWidth = 1920, kHeight = 1080;

private:
    struct Canvas8 {
        std::vector<uint8_t> pixels;            // the lowest row first
        std::array<uint8_t, 1024> palette{};
    };
    void show(int which);

    int file_ = 0, rate_ = 0, stays_ = 0;  // +0xdb8
    int playing_ = 0;                      // +0xdc4: the file that is on
    bool atEnd_ = false;                   // +0xdc8: after a load it begins with its last frame
    ImageList list_;                       // +0xdd8
    std::array<Image*, 2> pictures_{};     // +0x1030
    std::array<Canvas8, 2> canvases_;      // +0x1040
    int shown_ = -1;                       // +0x1050
};

}  // namespace nyan::luca
