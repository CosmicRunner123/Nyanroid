// Tokyo Necro's models with Mware.dll's scene effect (model_shaders.inc): the extra vertex data, the
// scene's and the subsets' parameters, and the device states the main colour pass sets per subset
// (CSceneManagerDX9 0x10066d40 / 0x100672a0).

#include "diesel/renderer.hpp"

#include <string>

#include "nyan/diesel/model_shading.hpp"

namespace nyan::render::dieselr {
namespace {

// The texture units of the extra maps (0 is the diffuse map; 1 .. 3 and 6 are the sprites').
constexpr int kMultiUnit = 7, kSpecUnit = 8, kNormalUnit = 9, kSphereUnit = 10, kToonUnit = 11;

}  // namespace

GLuint Renderer::uploadModelExtras(const diesel::ModelMesh& m) {
    // The vertex colour (the file's ARGB; fitted: white when it has none) and the tangent frame
    // (TSPC's tangent and binormal; 0 when it has none).
    std::vector<float> v;
    v.reserve(m.positions.size() * 10);
    for (size_t i = 0; i < m.positions.size(); ++i) {
        uint32_t c = i < m.colors.size() ? m.colors[i] : 0xffffffffu;
        v.insert(v.end(), {static_cast<float>((c >> 16) & 0xff) / 255.0f, static_cast<float>((c >> 8) & 0xff) / 255.0f,
                           static_cast<float>(c & 0xff) / 255.0f, static_cast<float>(c >> 24) / 255.0f});
        std::array<float, 6> t = i < m.tangents.size() ? m.tangents[i] : std::array<float, 6>{};
        v.insert(v.end(), t.begin(), t.end());
    }
    GLuint vbo = 0;
    glGenBuffers(1, &vbo);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STATIC_DRAW);
    const GLsizei stride = 10 * sizeof(float);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(4 * sizeof(float)));
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(7 * sizeof(float)));
    return vbo;
}

void Renderer::initModelSamplers() {
    glUniform1i(glGetUniformLocation(progModel_, "uMultiTex"), kMultiUnit);
    glUniform1i(glGetUniformLocation(progModel_, "uSpecTex"), kSpecUnit);
    glUniform1i(glGetUniformLocation(progModel_, "uNormalTex"), kNormalUnit);
    glUniform1i(glGetUniformLocation(progModel_, "uSphereTex"), kSphereUnit);
    glUniform1i(glGetUniformLocation(progModel_, "uToonTex"), kToonUnit);
}

void Renderer::setModelScene(const diesel::ModelBatch& b) {
    auto loc = [&](const char* n) { return glGetUniformLocation(progModel_, n); };
    glUniformMatrix4fv(loc("uViewProj"), 1, GL_FALSE, b.viewProjection.data());
    glUniform3fv(loc("uLightColor"), 1, b.lightColor.data());
    glUniform3fv(loc("uLight"), 1, b.lightDirection.data());
    glUniform3fv(loc("uEye"), 1, b.eye.data());
    // The point lights: the 16 nearest the camera when more are listed (0x100616d0, 0x10065de0).
    const std::vector<diesel::ModelLight> lights = diesel::selectPointLights(b.lights, b.eye);
    int n = static_cast<int>(lights.size());
    glUniform1i(loc("uPointCount"), n);
    for (int i = 0; i < n; ++i) {
        diesel::PointLightShading l = diesel::pointLightShading(lights[static_cast<size_t>(i)]);
        std::string k = "[" + std::to_string(i) + "]";
        glUniform3fv(loc(("uPointPos" + k).c_str()), 1, l.position.data());
        glUniform3fv(loc(("uPointColor" + k).c_str()), 1, l.color.data());
        glUniform4f(loc(("uPointShape" + k).c_str()), l.power, l.nearAttenuation, l.farAttenuation, l.spotLimit);
        glUniform3fv(loc(("uSpotDir" + k).c_str()), 1, l.spotDir.data());
    }
    glUniform3fv(loc("uFogColor"), 1, b.fogColor.data());
    glUniform2f(loc("uFogRange"), b.fogNear, b.fogFar);
}

void Renderer::setModelSubset(const diesel::ModelSubsetDraw& s, const diesel::ModelBatch& b) {
    auto loc = [&](const char* n) { return glGetUniformLocation(progModel_, n); };
    GLuint wrapSampler = s.wrap ? samplerRepeat_ : samplerLinear_;
    // A map on its unit: true if it has a picture.
    auto bind = [&](const std::string& path, int unit, GLuint sampler) {
        Texture* t = path.empty() ? nullptr : texture(path);
        if (!t || t->w <= 0 || t->h <= 0) return false;
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
        glBindTexture(GL_TEXTURE_2D, t->tex);
        glBindSampler(static_cast<GLuint>(unit), sampler);
        return true;
    };
    bool textured = bind(s.texture, 0, wrapSampler);
    // Fitted: the extra maps are sampled as the diffuse map is addressed (the effect's sampler
    // states for them are not read); the sphere and toon maps clamp.
    bool normal = bind(s.normalMap, kNormalUnit, wrapSampler);
    glUniform1i(loc("uMulti"), bind(s.multiMap, kMultiUnit, wrapSampler) ? 1 : 0);
    glUniform1i(loc("uSpecMap"), bind(s.specularMap, kSpecUnit, wrapSampler) ? 1 : 0);
    glUniform1i(loc("uNormalMap"), normal ? 1 : 0);
    glUniform1f(loc("uNormalEnabled"), normal ? 1.0f : 0.0f);
    glUniform1i(loc("uSphere"), bind(s.sphereMap, kSphereUnit, samplerLinear_) ? 1 : 0);
    glUniform1i(loc("uToon"), bind(s.toonMap, kToonUnit, samplerLinear_) ? 1 : 0);
    glActiveTexture(GL_TEXTURE0);

    std::array<float, 4> diffuse = s.diffuse;
    for (size_t i = 0; i < 4; ++i) diffuse[i] *= b.color[i];
    glUniform1i(loc("uTextured"), textured ? 1 : 0);
    glUniform1i(loc("uLit"), s.lit ? 1 : 0);
    glUniform4fv(loc("uDiffuse"), 1, diffuse.data());
    glUniform3fv(loc("uAmbient"), 1, s.ambient.data());
    glUniform3fv(loc("uEmissive"), 1, s.emissive.data());
    glUniform3fv(loc("uSpecular"), 1, s.specular.data());
    glUniform1f(loc("uDiffusion"), s.specularDiffusion);
    glUniform1f(loc("uSharpness"), s.specularSharpness);
    glUniform1f(loc("uMultiPower"), s.multiPower);
    glUniform1f(loc("uReflectionPower"), s.reflectionPower);
    glUniform1i(loc("uHemisphere"), s.hemisphere ? 1 : 0);
    glUniform3fv(loc("uHemisphereUp"), 1, s.hemisphereUp.data());
    glUniform1f(loc("uHemispherePower"), s.hemispherePower);
    glUniform3fv(loc("uSky"), 1, s.skyColor.data());
    glUniform3fv(loc("uGround"), 1, s.groundColor.data());
    glUniform1i(loc("uRim"), s.rim ? 1 : 0);
    glUniform3fv(loc("uRimColor"), 1, s.rimColor.data());
    glUniform1f(loc("uRimPower"), s.rimPower);
    glUniform1f(loc("uRimEffective"), s.rimEffective);
    glUniform2fv(loc("uUvOffset"), 1, s.uvOffset.data());
    glUniform2fv(loc("uSpecUvOffset"), 1, s.specularUvOffset.data());
    glUniform2fv(loc("uNormalUvOffset"), 1, s.normalUvOffset.data());
    glUniform1i(loc("uAlphaTest"), s.alphaTest ? 1 : 0);
    glUniform1f(loc("uAlphaRef"), s.alphaRef);
    // g_FogEnable: the scene's fog and the subset's (0x1006ca80).
    glUniform1i(loc("uFog"), b.fog && s.fog ? 1 : 0);
    glDepthMask(s.zWrite ? GL_TRUE : GL_FALSE);
    // The blend (the subset's +0x8c through the graphics' blend state, the sprites' modes:
    // 0x1001d830) and the cull mode (the subset's +0x9c: 0 D3DCULL_CCW, 1 D3DCULL_CW, 2 none,
    // 0x10085390). D3D's front faces are clockwise on the screen, which with the rows turned over
    // here are GL's counter-clockwise ones.
    // Sprites and lines in 3D keep both faces, as before (not part of this port).
    setBlend(s.blendMode);
    switch (s.lit ? s.cullMode : 2) {
    case 0: glEnable(GL_CULL_FACE), glFrontFace(GL_CCW), glCullFace(GL_BACK); break;
    case 1: glEnable(GL_CULL_FACE), glFrontFace(GL_CCW), glCullFace(GL_FRONT); break;
    default: glDisable(GL_CULL_FACE); break;
    }
}

}  // namespace nyan::render::dieselr
