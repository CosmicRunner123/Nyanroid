#pragma once

#include <string>

#include "nyan/luca/draw.hpp"

namespace nyan::luca {

// Luca System's shader programs as GLSL ES 3.00.
//
// The exes hold 118 shader files in their resources: 108 compiled programs (Shader Model 4) and the 10 vertex layouts, which
// the renderer sets up itself. Many programs are the same code four times, once for each sampler; here the sampler is a
// state of its own, so 6 vertex programs (4 with a 3D form) and 32 pixel programs are left. Each was written from the
// compiled code, instruction by instruction, with its constants to the last digit; the comment above it gives the names the
// exe asks for ("N" = 0..3 = the sampler: 1 linear, 2 wrap).
//
// What GLSL leaves open is settled as Direct3D does it: a load outside a palette or tone curve gives 0, a slot with nothing
// bound gives 0, the logarithm of a negative number ends as 0 in the target.

// Attribute places the vertex programs use.
enum ShaderAttribute { kAttributePosition = 0, kAttributeUv0, kAttributeUv1, kAttributeColor0, kAttributeColor1, kAttributeColor2, kAttributeNormal };

// The constant buffer (0xc0 bytes): the block "Constants" of every program.
struct ShaderConstants {
    float screen[16];       // c0..c3 g_wvp2d, row by row
    float perspective[16];  // c4..c7 g_wvp3d
    float maskWidth[4];     // c8.x g_mask_width
    float sepiaColor[4];    // c9
    float sepiaOffset[4];   // c10
    float sepiaGamma[4];    // c11
};
static_assert(sizeof(ShaderConstants) == 0xc0);

std::string vertexShaderSource(VertexProgram program, bool is3D);
// LITBUS_WIN32.exe's programs (loose files) are Kanon.exe's but for those with a palette, the mask picture's, two of the wipe
// masks and the one for its maze, which reads the second block "Light" (MapLight).
// `shaders`: some of the programs are not the same in all exes (the wipe masks 1 and 2, the movie programs).
std::string pixelShaderSource(PixelProgram program, DrawRules::Shaders shaders);

}  // namespace nyan::luca
