#pragma once

// Mware's morph blend and lip level, as pure functions (model_morph.cpp; used by the SQModel /
// SQModelCharacter natives and the sound natives).

#include <array>
#include <cstdint>
#include <vector>

namespace nyan::diesel {

using MorphPositions = std::vector<std::array<float, 3>>;

// Mware's morphing vertex shader (Mware.dll's vs_2_0 programs with g_MorphingWeight): the position
// is lerp(src, dst, w) = src + w (dst - src) when 0 < w, else the mesh's own (`base`). Vertices a
// stream lacks are the base's.
MorphPositions blendMorph(const MorphPositions& base, const MorphPositions& src, const MorphPositions& dst, float w);

// The lip level of one buffer of 16-bit PCM (Mware.dll 0x1007c8c0): each channel's RMS of s / 32768
// in dB (20 log10, -96 for silence), the channels' mean as dB x 0.00862069 + 0.82758623 within
// 0 .. 1. `frames` interleaved frames of `channels` samples.
float lipLevel(const int16_t* pcm, int frames, int channels);

}  // namespace nyan::diesel
