#pragma once

// The picture commands of LITBUS_WIN32.exe, for commands_scene.cpp and for what makes the screen from the records:
// commands_scene_litbus.cpp.

#include <cstdint>

#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {

// What the functions below share: where the records are, and whether the screen hears of the command at all (0xee8964 below 1).
struct ScriptCommands::EarlyScene {
    ScriptCommands& commands;
    Context& c;
    Engine& engine;
    Screen& screen;
    bool shown;

    EarlyScene(ScriptCommands& owner, Context& context)
        : commands(owner), c(context), engine(owner.engine_), screen(owner.engine_.screen()),
          shown(!owner.script().jumping() && !context.recordsOnly) {}

    PictureRecord& picture(int group, int index) { return c.records.picture(group, index); }
    LayerRecord& layer(int index) {
        LayerRecord& r = c.records.layers[static_cast<size_t>(index)];
        r.used = true;
        return r;
    }
    static bool isPicture(int group, int index) { return group >= 0 && group < 5 && index >= 0 && index < 10; }
    static bool isLayer(int index) { return index >= 0 && index < 32; }

    // The script's 1280 x 720 on the screen: whole numbers cut towards 0, or parts of a pixel.
    int x(int v) const { return engine.images->width() * v / 1280; }
    int y(int v) const { return engine.images->height() * v / 720; }
    float wide(float v) const { return static_cast<float>(engine.images->width()) * v / 1280.0f; }
    float high(float v) const { return static_cast<float>(engine.images->height()) * v / 720.0f; }

    void init(int group, int index);  // 0x48e320
    void stop(int group, int index);  // 0x48f0d0
    bool load(int group, int index, int number, int layerIndex, int flip, int px, int py);  // 0x48dfa0
    bool update(int group, int index, int number, int layerIndex, int flip);  // 0x48e250
    void move(int group, int index, int kind, int frames, int px, int py);  // 0x48e7c0
    void move2(int group, int index, int px, int py);  // 0x48e8a0
    void fade(int group, int index, int alpha, int frames, int keep, int ways);  // 0x48e450
    void scale(int group, int index, int frames, float sx, float sy, int thereAndBack, int mode, int cx, int cy, int startDelay, int easing);  // 0x48e660
    void arc(int group, int index, int frames, int from, int to, float rx, float ry, int mode);  // 0x48e940
    void shake(int group, int index, int length, int swings, int px, int py, int now);  // 0x48edb0
    void shakeList(int group, int index, bool forEver, int list);  // 0x48f000
    void rotate(int group, int index, int frames, int dx, int dy, int dz);  // 0x48f2c0
    void pend(int group, int index, int frames, int count, int dx, int dy, int dz, int keep);  // 0x48f500
    void base(int group, int index, int px, int py);  // 0x4900b0
    void moveForEver(int group, int index, int frames, int px, int py, int pause);  // 0x48f590
    void arcForEver(int group, int index, int frames, int from, int to, float rx, float ry);  // 0x48f860
    void rotateForEver(int group, int index, int frames);  // 0x48fa30
    void shakeForEver(int group, int index, int length, int swings, int px, int py, int pause);  // 0x48ee50
    void fadeForEver(int group, int index, int frames, int from, int to, int pause);  // 0x48fc20
    void scissor(int group, int index, int px, int py, int width, int height);  // 0x48ffd0
    void delay(int group, int index, int frames);  // 0x48fab0
    void raster(int group, int index, int on, int amplitude, int length, int period);  // 0x48fb20
    void tone(int group, int index, float r, float g, float b);  // 0x48ff50: each 0 to 1
    void swing(int group, int index, int periods, int a, int b, int d, int e, int withSine);  // 0x490220
    void blendMode(int group, int index, int mode);  // 0x490310
    void size(int group, int index, int width, int height);  // 0x490150
    void spline(int group, int index, int forEver, int path);  // 0x48fd70
    void display(int group, int index, int on);  // 0x490350
    void mask(int group, int index, int value);  // in 0x48a270
    void quake(int group, int index, int type, int frames, int amount, int direction, int runs, int fadeRuns);  // 0x4903a0
};

}  // namespace nyan::luca
