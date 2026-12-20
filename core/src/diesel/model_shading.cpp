#include "nyan/diesel/model_shading.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/diesel/sprite_geometry.hpp"

namespace nyan::diesel {
namespace {

constexpr float kRad = 3.14159265358979f / 180.0f;  // Mware's 0x1017baec

std::string slashes(std::string p) {
    for (char& c : p) {
        if (c == '\\') c = '/';
    }
    return p;
}
std::array<float, 3> rgb(const std::array<float, 4>& c) { return {c[0], c[1], c[2]}; }
std::array<float, 3> turned(const std::array<float, 3>& v, const Mat4& m) {
    auto r = m.apply(v[0], v[1], v[2], 0.0f);
    return {r[0], r[1], r[2]};
}
// D3DXVec4Normalize of (v, 1): the xyz part.
std::array<float, 3> normalized4(const std::array<float, 3>& v) {
    float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + 1.0f);
    return {v[0] / len, v[1] / len, v[2] / len};
}

}  // namespace

std::array<float, 4> scaledColor(float r, float g, float b, float power) {
    return {r * power, g * power, b * power, power};
}

void applySubstanceMaterial(ModelSubsetDraw& s, const MaterialDesc& d) {
    s.diffuse = scaledColor(d.diffuse[0], d.diffuse[1], d.diffuse[2], d.diffusePower);
    s.ambient = rgb(scaledColor(d.ambient[0], d.ambient[1], d.ambient[1], d.ambientPower));
    s.emissive = rgb(scaledColor(d.emissive[0], d.emissive[1], d.emissive[2], d.emissivePower));
    s.specular = rgb(scaledColor(d.specular[0], d.specular[1], d.specular[2], d.specularPower));
    s.specularDiffusion = d.diffusion;
    s.specularSharpness = d.sharpness;
    s.specularMap = d.specularMap.enable ? slashes(d.specularMap.file) : std::string();
    s.normalMap = d.normalMap.enable ? slashes(d.normalMap.file) : std::string();
    s.multiMap = d.multiTexture.enable ? slashes(d.multiTexture.file) : std::string();
    s.multiPower = d.multiTexture.power;
    // reflection_map.type: 0 a sphere map (g_ReflectionMap_Sphere_Enabled); the cube map's
    // texture (g_ReflectionMap_Cube_Enabled) is not drawn here.
    s.sphereMap = d.reflectionMap.enable && d.reflectionType == 0 ? slashes(d.reflectionMap.file) : std::string();
    s.reflectionPower = d.reflectionMap.power;
    s.toonMap = d.toon ? slashes(d.toonFile) : std::string();
    s.hemisphere = d.hemisphere != 0;
    s.hemisphereUp = d.hemisphereUp;
    s.hemispherePower = d.hemispherePower;
    s.skyColor = rgb(scaledColor(d.skyColor[0], d.skyColor[1], d.skyColor[2], d.skyPower));
    s.groundColor = rgb(scaledColor(d.groundColor[0], d.groundColor[1], d.groundColor[2], d.groundPower));
    s.rim = d.rim != 0;
    s.rimColor = rgb(scaledColor(d.rimColor[0], d.rimColor[1], d.rimColor[2], d.rimPower));
    s.rimPower = d.rimRange;
    s.rimEffective = d.rimEffectiveLight ? 0.0f : 1.0f;
}

std::array<float, 3> sceneLightVector(const std::array<float, 3>& r) {
    Mat4 m = Mat4::rotationZXY(r[0] * kRad, r[1] * kRad, r[2] * kRad);
    return {m.at(1, 0), m.at(1, 1), m.at(1, 2)};
}

PointLightShading pointLightShading(const ModelLight& l) {
    PointLightShading p;
    p.position = l.position;
    p.color = l.color;
    p.power = l.power;
    p.nearAttenuation = l.nearAttenuation;
    p.farAttenuation = l.farAttenuation;
    if (l.size > 0.0f) {
        p.nearAttenuation /= l.size;
        p.farAttenuation /= l.size * l.size;
    } else {
        p.power = 0.0f;
    }
    if (l.range < 180.0f) {
        // The light's direction (Mware CScenePointLight +0x20, which its look-at setter 0x10074b30
        // makes from the position and the look-at point; fitted: the look-at point to the light,
        // so the cone opens towards the look-at point), turned X, Y, Z (Vector3D::RotationX/Y/Z,
        // 0x10087020 ff., degrees).
        std::array<float, 3> dir{l.position[0] - l.lookAt[0], l.position[1] - l.lookAt[1], l.position[2] - l.lookAt[2]};
        dir = turned(dir, Mat4::rotationX(l.rotation[0] * kRad));
        dir = turned(dir, Mat4::rotationY(l.rotation[1] * kRad));
        dir = turned(dir, Mat4::rotationZ(l.rotation[2] * kRad));
        std::array<float, 3> range = turned(dir, Mat4::rotationX(l.range * kRad));
        p.spotDir = normalized4(dir);
        std::array<float, 3> rd = normalized4(range);
        p.spotLimit = p.spotDir[0] * rd[0] + p.spotDir[1] * rd[1] + p.spotDir[2] * rd[2];
    }
    return p;
}

std::array<float, 3> pointLightAt(const PointLightShading& l, const std::array<float, 3>& pos,
                                  const std::array<float, 3>& n) {
    std::array<float, 3> v{l.position[0] - pos[0], l.position[1] - pos[1], l.position[2] - pos[2]};
    float d = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (d <= 0.0f) return {};
    for (float& c : v) c /= d;
    float ndl = v[0] * n[0] + v[1] * n[1] + v[2] * n[2];
    float att = l.power / (1.0f + l.nearAttenuation * d + l.farAttenuation * d * d);
    float spot = l.spotDir[0] * v[0] + l.spotDir[1] * v[1] + l.spotDir[2] * v[2] - l.spotLimit;
    if (ndl < 0.0f || spot < 0.0f) return {};
    return {ndl * l.color[0] * att, ndl * l.color[1] * att, ndl * l.color[2] * att};
}

std::vector<ModelLight> selectPointLights(const std::vector<ModelLight>& lights, const std::array<float, 3>& eye) {
    constexpr size_t kMax = 16;  // CSceneManager +0x528
    if (lights.size() <= kMax) return lights;
    auto key = [&](const ModelLight& l) {
        float x = l.position[0] - eye[0], y = l.position[1] - eye[1], z = l.position[2] - eye[2];
        return y * y + x * x + z * z;
    };
    std::vector<ModelLight> sorted = lights;
    std::stable_sort(sorted.begin(), sorted.end(), [&](const ModelLight& a, const ModelLight& b) { return key(a) < key(b); });
    sorted.resize(kMax);
    return sorted;
}

}  // namespace nyan::diesel
