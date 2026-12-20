#pragma once

// Tokyo Necro's model shading values as Mware.dll's scene effect (RCDATA 106, a D3DX fx_2_0 effect)
// takes them: every SQModel is drawn with Technique_FullsetShading_Substance (TokyoNecro_en.exe
// sets technique 0x30 on the scene model, CSceneModel vtable +0x10c, in 0x4eb960, 0x4edf10 and the
// loadModel native 0x48e7d0), lit by the scene's light (g_vLight, g_LightColor) and by the point
// lights, which Technique_FullsetShading_SceneDegree_Light adds up into a light buffer first
// (CSceneManagerDX9 0x10065de0). These helpers make the parameters; the renderer's model shaders
// do what the effect's compiled shaders do with them.

#include <array>

#include "nyan/diesel/model.hpp"
#include "nyan/diesel/model_draw.hpp"

namespace nyan::diesel {

// A colour as TokyoNecro_en.exe composes it for Mware (0x4f1970 makes (r, g, b, 1), 0x4f1990
// multiplies all four by the power).
std::array<float, 4> scaledColor(float r, float g, float b, float power);

// The .mtl description's Substance parameters (0x4eb960 and Mware's effect setters 0x1006bcd0 ..
// 0x1006c9a0): g_DiffuseColor_Color (r, g, b, 1) x power, so its alpha is the power;
// g_AmbientColor_Color from r, g, g (the exe loads the ambient's green twice and never its blue,
// 0x4ec331 .. 0x4ec341); emissive and specular colours x their power; the specular's diffusion and
// sharpness; the hemisphere light's sky and ground x their powers; the rim light's colour x its
// power, its exponent and g_RimLight_EffectiveLight (0 when the flag is set, else 1: 0x1006c9a0);
// the specular, normal, multi-texture, sphere-reflection and toon maps.
void applySubstanceMaterial(ModelSubsetDraw& s, const MaterialDesc& d);

// g_vLight from SQScene's light rotation (degrees): the exe puts the light at the look-at point plus
// (0, distance, 0) turned by RotationZXY (0x4d0ec0) and Mware takes the unit vector from the look-at
// point to it (0x1005a670), which is row 1 of the rotation for a positive distance.
std::array<float, 3> sceneLightVector(const std::array<float, 3>& rotateDegrees);

// One point light's parameters as 0x10065de0 sets them: g_PointLightNearAttenuation = near / size,
// g_PointLightFarAttenuation = far / size^2, the power 0 when the size is not positive; a light with a
// range under 180 degrees is a spot: its direction turned about X, Y, Z by the light's rotation,
// g_SpotLightDir = that (w 1) normalized in four dimensions, g_SpotLightRangeDir the same turned
// about X by the range; the shader keeps a pixel while dot3(dir, L) >= dot3(dir, rangeDir) (its
// preshader), which for a point light (both 0) always holds.
struct PointLightShading {
    std::array<float, 3> position{}, color{};
    float power = 0.0f, nearAttenuation = 0.0f, farAttenuation = 0.0f;
    std::array<float, 3> spotDir{};
    float spotLimit = 0.0f;
};
PointLightShading pointLightShading(const ModelLight& l);

// What the light buffer holds at a point for one light (psFullsetShading_SceneDegree_LightArray):
// with L the unit vector to the light and d its distance, n . L x colour x power / (1 + near d +
// far d^2) where n . L >= 0 and the spot keeps the point, else 0 (g_SpotLightAttenuationCoefficient
// is the effect's 1). `n` is the surface normal as the shader has it (not normalized again).
std::array<float, 3> pointLightAt(const PointLightShading& l, const std::array<float, 3>& pos,
                                  const std::array<float, 3>& n);

}  // namespace nyan::diesel
