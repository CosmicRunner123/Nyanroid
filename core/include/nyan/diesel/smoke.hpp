#pragma once

// Slow Damage's smoke ribbons (slow_damage_en.exe's SQSmoke, object 0xcbc bytes): the layers'
// random walks and parameter tweens, the node simulation and the ribbon geometry, as the exe makes
// them. The natives (core/src/diesel/natives_smoke.cpp) drive it; nothing here reads the script VM.

#include <array>
#include <cstdint>
#include <vector>

#include "nyan/diesel/particle.hpp"
#include "nyan/diesel/random.hpp"
#include "nyan/diesel/sprite_geometry.hpp"
#include "nyan/diesel/tween.hpp"

namespace nyan::diesel {

// One node of the ribbons (0x44 bytes, the vector at +0xc8; create sizes it to 0x10000 nodes): its
// place, its wind offset, the side vector and half widths the draw makes, its texture coordinates,
// the fade-in term and alpha the simulation makes, and its colour bytes (R, G, B, A: Mware's
// vertices are R8G8B8A8). Saved as raw bytes.
struct SmokeNode {
    std::array<float, 3> pos{};    // +0x00
    std::array<float, 3> off{};    // +0x0c: wind drift
    std::array<float, 3> side{};   // +0x18
    std::array<float, 2> width{};  // +0x24
    std::array<float, 2> uv{};     // +0x2c: u, v
    float spread = 0.0f;           // +0x34: (1 - g)^8
    float alpha = 0.0f;            // +0x38
    uint32_t unused = 0;           // +0x3c: never written
    std::array<uint8_t, 4> color{};  // +0x40
};
static_assert(sizeof(SmokeNode) == 0x44, "SmokeNode is the exe's 0x44-byte node");

// A noise key's random walk (0x14 bytes, then its tween: 0x40 in all): when the tween rests, the
// update sends it towards a random value in [min, max] over a random time in [minTime, maxTime].
struct SmokeNoise {
    float min = 0.0f, max = 0.0f;
    uint32_t minTime = 3000, maxTime = 5000;
    int32_t tempo = 0x11;
    Tween value{1, 1.0f};
};

// One layer (0x4b0 bytes; defaults from addLayer 0x4100f0).
struct SmokeLayer {
    uint32_t first = 0, count = 0;  // +0x0 / +0x4: its nodes this frame
    // +0x08 width_noise, +0x48 break_y_noise, +0x88 amp_y_noise, +0xc8 width_phase_noise,
    // +0x108 phase_noise, +0x148 wind_noise.
    enum Noise { WidthNoise, BreakYNoise, AmpYNoise, WidthPhaseNoise, PhaseNoise, WindNoise, kNoises };
    std::array<SmokeNoise, kNoises> noise;
    Tween swing{1, 0.0f};  // +0x188: re-rolled to [0, 0.5] over 3 .. 5 s
    Tween width{1, 400.0f}, waveX{1, 1.5f}, waveY{1, 2.5f}, breakY{1, 0.5f}, spreadX{1, 0.09f}, ampY{1, 45.0f},
        speedY{1, 3.0f}, tickness{1, 3.0f};  // +0x1b4 .. +0x2e8
    Tween color{3, 1.0f, 1.0f, 1.0f};        // +0x314 (a Vector4D tween; w stays 1)
    Tween length{1, 1024.0f};                // +0x370
    int32_t alphaTempo = 1;                  // +0x39c (its curve +0x3a0)
    Tween phaseShift{1, 0.0f}, fade{1, 1.0f}, tailLength{1, 16.0f};  // +0x3c8, +0x3f4, +0x420
    int32_t tailAlphaTempo = 2;              // +0x44c (its curve +0x450)
    Tween wind{1, 0.0f};                     // +0x478
    float baseUv = 0.0f;                     // +0x4a4
    float phase = 0.0f;                      // +0x4a8
    float scroll = 0.0f;                     // +0x4ac

    SmokeLayer();
    std::vector<Tween*> tweens();  // every tween, the noises' too (setTimeScale)
};

// The layers' curves (std::functions the layer keeps, made by 0x40fcb0 / 0x40fed0 from alpha_tempo
// and tail_alpha_tempo): the alpha along a ribbon of `len` nodes at node `i`, and the tail's.
float smokeAlphaCurve(int32_t tempo, float len, float i);
float smokeTailCurve(int32_t tempo, float len, float i);

// What the draw sees (0x40db10): the matrix from the smoke's space to clip space, the direction the
// sides are crossed with, the rotation and the smoke's fade.
struct SmokeView {
    Mat4 toClip;
    std::array<float, 3> viewDir{0.0f, 0.0f, -1.0f};
    Mat4 rotation;  // RotationZXY of the negated angles
    float fade = 1.0f;
};

struct SmokeSystem {
    static constexpr uint32_t kNodes = 0x10000;
    std::vector<SmokeNode> nodes;  // +0xc8 (empty until create)
    uint32_t used = 0;             // +0xd4
    MwareRandom random;            // +0xd8
    std::vector<SmokeLayer> layers;  // +0xcb0
    float pictureHeight = 0.0f;    // +0xc90

    // create's part (0x40c460): the nodes zeroed, none used.
    void reset();
    // The layers' part of the update (0x40d3e0): the noises re-rolled and the tweens stepped, then
    // each layer simulated over `dt` ms in the colour `tint` (the smoke's colour). `windCounter` is
    // the exe's process-wide round robin (0x640138).
    void update(const FrameClock& clock, float dt, const std::array<float, 3>& tint, uint32_t& windCounter);
    // The simulation of one layer (0x40cbc0).
    void simulate(SmokeLayer& l, float dt, const std::array<float, 3>& tint);
    // The draw (0x40db10): each layer's nodes get their sides, widths, alphas and texture
    // coordinates, then each pair of nodes a quad (clip space; triangles 0 1 2, 2 1 3 of the exe's
    // corners).
    void build(const SmokeView& view, std::vector<ParticleVertex>& out);
};

}  // namespace nyan::diesel
