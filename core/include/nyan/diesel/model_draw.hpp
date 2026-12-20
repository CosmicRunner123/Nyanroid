#pragma once

// What a renderer needs to draw Tokyo Necro's 3D objects (SQModel, SQSprite3D) at their
// place in the task's draw list: the meshes with their world matrices and materials, the scene
// camera's view and projection, and the lights. Built by natives_model.cpp; drawn by the renderer's
// 3D pass with a depth buffer (DrawItem::Kind::Model).

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "nyan/diesel/model.hpp"

namespace nyan::diesel {

// One run of a mesh's faces with its material as the draw uses it.
struct ModelSubsetDraw {
    uint32_t firstIndex = 0, indexCount = 0;  // into the mesh's indices
    std::string texture;                      // "" untextured
    std::array<float, 4> diffuse{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 3> ambient{}, emissive{}, specular{};
    float specularPower = 0.0f;
    std::array<float, 2> uvOffset{};          // the diffuse map's scroll, as far as it has run
    // The normal and specular maps' scrolls (g_NormalMap_TexcoordOffset, g_SpecularMap_TexcoordOffset:
    // the scene subset's +0x1ec and +0x1d4, which setAnimationBumpUV and CModel +0x13c run).
    std::array<float, 2> normalUvOffset{}, specularUvOffset{};
    int32_t blendMode = 0;                    // MaterialDesc::blendMode (0 opaque, 1 alpha, 2 add, ...)
    bool alphaTest = false;
    float alphaRef = 0.0f;                    // 0..1
    int32_t cullMode = 0;                     // MaterialDesc::cullMode
    bool zWrite = true;
    bool fog = false;
    bool lit = true;                          // false: the colour as it is (sprites in 3D, lines)
    bool wrap = true;                         // texture addressing (wrap, else clamp)
    bool visible = true;                      // MaterialDesc::visible / setMaterialVisible
    // Technique_FullsetShading_Substance's own material (Mware.dll's g_*_Color parameters, from the
    // description structs TokyoNecro_en.exe 0x4eb960 hands the scene model; model_shading.hpp).
    // `diffuse`, `ambient`, `emissive` and `specular` above are its g_DiffuseColor_Color (alpha the
    // power), g_AmbientColor_Color, g_EmissiveColor_Color and g_SpecularColor_Color.
    float specularDiffusion = 0.0f, specularSharpness = 0.0f;  // the highlight's exponent, its scale - 1
    std::string specularMap, normalMap, multiMap, sphereMap, toonMap;  // "" none
    float multiPower = 0.0f, reflectionPower = 0.0f;
    bool hemisphere = false;
    std::array<float, 3> hemisphereUp{}, skyColor{}, groundColor{};
    float hemispherePower = 0.0f;
    bool rim = false;
    std::array<float, 3> rimColor{};
    float rimPower = 0.0f, rimEffective = 0.0f;  // the exponent; g_RimLight_EffectiveLight
};

// A mesh drawn once: its file (kept alive here; the renderer keys its buffers on the pointer and the
// mesh index), the world matrix (row-major, row vectors: model space -> world) and its subsets.
struct ModelMeshDraw {
    std::shared_ptr<const ModelFile> file;
    uint32_t mesh = 0;
    std::array<float, 16> world{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::vector<ModelSubsetDraw> subsets;
    // Morphed vertices (Mware's morph blend, done on the CPU: model_morph.cpp), else null: the file's.
    std::shared_ptr<const std::vector<std::array<float, 3>>> positions, normals;
};

// A point light as the draw sees it (SQPointLight's CScenePointLight).
struct ModelLight {
    std::array<float, 3> position{};
    std::array<float, 3> color{1.0f, 1.0f, 1.0f};
    float power = 1.0f;
    float size = 0.0f;           // setSize
    float range = 360.0f;        // setRange (degrees of the cone about the look-at direction)
    std::array<float, 3> lookAt{};
    float nearAttenuation = 0.0f, farAttenuation = 0.0f;
    std::array<float, 3> rotation{};  // SQPointLight.rotate (degrees): turns the spot's direction
};

struct ModelBatch {
    std::vector<ModelMeshDraw> meshes;
    // The scene camera: view x projection (row vectors), and the eye.
    std::array<float, 16> viewProjection{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::array<float, 3> eye{};
    // The scene's directional light (SQScene): g_LightColor, and g_vLight, the unit vector from the
    // look-at point towards the light (model_shading.hpp's sceneLightVector).
    std::array<float, 3> lightColor{};
    std::array<float, 3> lightDirection{0.0f, 1.0f, 0.0f};
    std::vector<ModelLight> lights;
    // The scene's fog (SQScene.setFogEnable / setFogParameter): linear from near to far.
    bool fog = false;
    float fogNear = 0.0f, fogFar = 0.0f;
    std::array<float, 3> fogColor{};
    // The object's own colour (SQModel.setDiffuseColor; SQSprite3D's colour and fade): multiplies.
    std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
    size_t triangles() const {
        size_t n = 0;
        for (const auto& m : meshes) {
            for (const auto& s : m.subsets) n += s.indexCount / 3;
        }
        return n;
    }
};

}  // namespace nyan::diesel
