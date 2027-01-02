#pragma once

// planetarian_SnowGlobe.exe's own effects in the scene: two kinds of snow and a view through a slit that opens and closes. Each stands in
// the place of one of the scenario's pictures (ImageLinkedTask).

#include <cstdint>
#include <memory>
#include <vector>

#include "nyan/luca/image.hpp"
#include "nyan/luca/random.hpp"
#include "nyan/luca/tasks/image_linked.hpp"

namespace nyan::luca {

// What a flake's step needs beside the flake.
struct SnowFrame {
    double now = 0.0;    // 0x1418f4d40
    double units = 1.0;  // 0x1418f4d70
    int width = 0, height = 0;
    RandomGenerator* random = nullptr;
};

// task::cSnow1 (vtable 0x1404af8b0): 45 turning flakes that cross the picture.
class PlanetSnow1 : public ImageLinkedTask {
public:
    // One of them (0x128 bytes in the exe). Its sway has a width of 0 there and is left out, but for the random number it takes.
    struct Flake {
        bool used = false;              // +0x01
        float x = 0, y = 0;             // +0x90: of its middle
        float speedX = 0, speedY = 0;   // +0x98
        float left = 0, top = 0;        // +0xa8
        float size = 0;                 // +0xb0: as it is drawn
        double born = 0.0;              // +0xd0
        float speed = 0;                // +0xd8: of one of full size
        float from = 0, to = 0;         // +0xdc: degrees its path may have
        float sizeFrom = 0, sizeTo = 0;  // +0x100
        float scale = 0;                // +0x108
        float turn = 0, turnSpeed = 0;  // +0x120: degrees

        void place(const SnowFrame& frame, int angleFrom, int angleTo, int percentFrom, int percentTo);  // 0x140370c60
        void step(const SnowFrame& frame);                                                                // 0x140371010
        // x, y, z of the four corners. In 0x140371540.
        std::array<float, 12> corners() const;

    private:
        void blow(int degrees);
        void chooseScale(const SnowFrame& frame);
    };

    explicit PlanetSnow1(Engine& engine);

    void prepareDraw() override;                // 3: 0x140370900
    void main() override;                       // 12: 0x140370590
    void draw(DrawStep step) override;          // 18: 0x140370980
    void drawAt(float x, float y);              // 0x1403709a0: wanted by others | CGGallery
    void resetFields() override;                // 26: 0x140370a80
    void listFiles(FileList& files) override;   // 31: 0x140370580

private:
    SnowFrame frame();

    RandomGenerator random_;     // 0x1418edf9c
    bool hidden_ = false;        // +0x1078: the script wasn't running when it began
    Image picture_;              // +0x1a48
    std::vector<Flake> flakes_;  // [+0x3c98]
};

// task::cSnow2: 200 flakes that come towards the viewer.
class PlanetSnow2 : public ImageLinkedTask {
public:
    struct Flake {                      // 0x138 bytes
        Fader<int> alpha;               // +0x08
        float x = 0, y = 0;             // +0x90
        float speedX = 0, speedY = 0;   // +0x98
        float left = 0, top = 0;        // +0xa8
        float swingX = 0, swingY = 0;   // +0xb8
        double born = 0.0;              // +0xd0
        float speed = 0;                // +0xe0

        void place(const SnowFrame& frame, int mode);  // 0x140372190
        void step(const SnowFrame& frame);             // in 0x140371a50
        // Its corners and colour now; false: nothing is seen of it. 0x1403724d0
        bool look(const SnowFrame& frame, int alphaNow, std::array<float, 12>& corners, uint32_t& argb) const;
    };

    explicit PlanetSnow2(Engine& engine);

    void prepareDraw() override;                        // 3: 0x140371a50
    void main() override;                               // 12: 0x140371950
    void draw(DrawStep step) override;                  // 18: 0x140371eb0
    void drawAt(float x, float y);                      // 0x140371ec0: wanted by others | CGGallery
    void startFading();                                 // as the gallery starts it: by itself, with mode 1
    void resetFields() override;                        // 26: 0x140371fa0
    void listFiles(FileList& files) override;           // 31: 0x140371910
    void startFromScript(ScriptVm& script) override;    // 38: 0x140371920: the place, then i16: 1 = the flakes fade in

private:
    SnowFrame frame();

    RandomGenerator random_;     // 0x1418f1c40
    int mode_ = 0;               // +0x1070
    Image picture_;              // +0x1a48
    std::vector<Flake> flakes_;  // [+0x3c98]
};

// task::cEffect02: layer 3 of the scene is seen through a slit that opens around an upright line (x) or a level one (y); before it opens
// the line itself is drawn.
class PlanetSlit : public ImageLinkedTask {
public:
    explicit PlanetSlit(Engine& engine) : ImageLinkedTask(engine) {}

    void prepareDraw() override;                        // 3: 0x14036ad80
    void init() override;                               // 11: 0x140369ce0
    void main() override;                               // 12: 0x14036a250
    void draw(DrawStep step) override;                  // 18: 0x14036ada0
    void resetFields() override { lastMode_ = -1; }     // 26: 0x14036b3e0
    // The place, then i16 what to do: 1 and 3 open around x, 2 and 4 around y, 5 closes; anything else closes around x. For all but 5 an
    // i16 follows, the line's place. 0x140369d90
    void startFromScript(ScriptVm& script) override;    // 38
    bool rebuild() override;                            // 53: 0x14036b110

private:
    int32_t& kept(const std::unique_ptr<TaskValue>& value);
    float now(Fader<float>& fader);
    void open(float line, int lineDelay, int lineFrames, float half, int halfDelay);
    void cut(int x, int y, int w, int h);

    std::unique_ptr<TaskValue> mode_, x_, y_;  // +0x1028, +0x1170, +0x1208
    int lastMode_ = -1;                        // +0x10c0
    Fader<float> line_;                        // +0x12a0: how long the line is
    Fader<float> half_;                        // +0x1328: half the slit
};

}  // namespace nyan::luca
