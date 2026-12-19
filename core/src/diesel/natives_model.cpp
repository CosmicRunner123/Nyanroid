// Tokyo Necro's 3D objects (TokyoNecro_en.exe with its Mware.dll, D3D9): SQModel and
// SQModelCharacter (Diesel::CModel, vtable 0x5af3c4, at SQModel +0x368; its base Diesel::CModelBase,
// constructor 0x4f1bf0), SQPointLight (Diesel::CPointLight, vtable 0x5afd98, constructor 0x4f8a30),
// SQSprite3D (natives 0x49d4a0 ff.) and SQLine (Diesel::CLine, constructor 0x46c230; the same
// natives in every Diesel exe). Each draws at its place in the task's draw list (Mware's
// CSceneModelRenderObject / CSceneLinePrimitiveRenderObject sit in the render list as the sprites'
// objects do; the particles are drawn the same way), as one DrawItem::Kind::Model.
//
// Motions, morphs, faces and physics (loadMotion .. resetPhysics, SQModelCharacter's face natives)
// are part 2 of the port: their natives stay the table's stubs.

#include <algorithm>
#include <cmath>
#include <memory>

#include "natives.hpp"
#include "nyan/diesel/model.hpp"
#include "nyan/diesel/model_draw.hpp"
#include "nyan/diesel/shake.hpp"
#include "nyan/diesel/spline.hpp"
#include "nyan/diesel/sprite_geometry.hpp"

namespace nyan::diesel {

namespace {

using V3 = std::array<float, 3>;
constexpr float kDegToRad = 0.0174532924f;  // Mware's (Matrix4x4::RotationX 0x100859e0: DAT_1017baec)

SQInteger pushFloat(HSQUIRRELVM v, float f) {
    sq_pushfloat(v, f);
    return 1;
}
SQInteger pushInt(HSQUIRRELVM v, SQInteger i) {
    sq_pushinteger(v, i);
    return 1;
}
SQInteger pushString(HSQUIRRELVM v, const std::string& s) {
    sq_pushstring(v, s.c_str(), static_cast<SQInteger>(s.size()));
    return 1;
}
int32_t argI(HSQUIRRELVM v, SQInteger idx) { return static_cast<int32_t>(argInt(v, idx)); }
V3 argV3(HSQUIRRELVM v, SQInteger idx) { return {argFloat(v, idx), argFloat(v, idx + 1), argFloat(v, idx + 2)}; }
// The curve as these natives pass it on: `curve < 0x3d ? curve : 0` (0x4f2190, 0x4de310, 0x49db90).
int32_t curve3D(HSQUIRRELVM v, SQInteger idx) {
    uint32_t c = static_cast<uint32_t>(argInt(v, idx));
    return c < 0x3d ? static_cast<int32_t>(c) : 0;
}
// A tween's value put in place (a spline's point): the value before power and the value now.
void place(Tween& t, const V3& p) {
    for (size_t i = 0; i < 3; ++i) t.nowNoPower[i] = p[i], t.now[i] = p[i] * t.power;
}
// setXTimer as Diesel's 3D nodes do it: within [0, the tween's time] (0x4915c0).
void clampTimer(Tween& t, float ms) { t.setTimer(std::clamp(ms, 0.0f, std::max(t.actionTime, 0.0f))); }

std::array<float, 16> mul(const std::array<float, 16>& a, const std::array<float, 16>& b) {
    Mat4 x, y;
    x.m = a, y.m = b;
    return (x * y).m;
}

// What the draw passes on from the scene (SQScene's light and fog, the point lights, the camera).
void fillScene(ScriptHost::Impl& h, ModelBatch& b) {
    b.viewProjection = sceneViewProjectionMatrix(h);
    if (h.sceneCamera) b.eye = h.sceneCamera->eye;
    const auto& s = h.scene3D;
    b.lightColor = s.lightColor;
    // The light's rotation as setLightPosition makes it: the rotation that takes up (0, 1, 0) to the
    // direction from the look-at point to the light. Fitted: the light shines the other way, and
    // the rotation is applied X, Y, Z as the models' (0x4f2770).
    Mat4 r = Mat4::rotationX(s.lightRotate[0] * kDegToRad) * Mat4::rotationY(s.lightRotate[1] * kDegToRad) *
             Mat4::rotationZ(s.lightRotate[2] * kDegToRad);
    b.lightDirection = {-r.at(1, 0), -r.at(1, 1), -r.at(1, 2)};
    for (const ModelLight* l : h.pointLights) b.lights.push_back(*l);
    b.fog = s.fog;
    b.fogNear = s.fogNear, b.fogFar = s.fogFar, b.fogColor = s.fogColor;
}

DrawItem modelItem(std::shared_ptr<const ModelBatch> batch, const Drawable& d) {
    DrawItem item;
    item.kind = DrawItem::Kind::Model;
    item.model = std::move(batch);
    item.smoothId = d.smoothId;
    return item;
}

// =================================================================================================
// SQModel / SQModelCharacter
// =================================================================================================

// A Mware mesh (one of Mware::CModel's, +0x1c): the file's mesh by its name (+0x50), the name the
// model was loaded by (+0xd0: CModel's load 0x10032ef0 gives every mesh the name, +0xcc) and its
// materials by name (+0x118 the count). The natives name a material by (model, mesh, material),
// as the material lists do (model file, mesh, material, .mtl).
struct ModelMaterialState {
    std::string name;
    // The resource's material (what loadMaterial / setMaterialTable / clearMaterial change) and the
    // scene model's (copied from it when the scene model is made again: remake, 0x4edf10).
    ModelSubsetDraw resource, scene;
};
struct ModelPart {
    std::shared_ptr<const ModelFile> file;
    uint32_t mesh = 0;
    std::string model, name;
    bool visible = true;    // setMeshVisible
    bool drawToEnd = false; // setMeshDrawToEnd
    std::vector<ModelMaterialState> materials;
};
// A model name as the natives compare it (0x100349d0: the whole name). Fitted: the material lists
// name the file without its folder, so the file name alone matches too.
bool sameModel(const std::string& loaded, const std::string& arg) {
    if (loaded == arg) return true;
    size_t slash = loaded.find_last_of('/');
    return slash != std::string::npos && loaded.compare(slash + 1, std::string::npos, arg) == 0;
}

ModelSubsetDraw materialFromFile(const ModelFile& f, const ModelMaterial& m, const std::string& dir) {
    ModelSubsetDraw s;
    s.diffuse = m.diffuse;
    s.ambient = {m.ambient[0], m.ambient[1], m.ambient[2]};
    s.emissive = {m.emissive[0], m.emissive[1], m.emissive[2]};
    s.specular = {m.specular[0], m.specular[1], m.specular[2]};
    s.specularPower = m.specularPower;
    // Fitted: a texture the file names is looked up in its texture folder beside the model.
    if (!m.texture.empty()) s.texture = dir + f.textureFolder + m.texture;
    return s;
}

// A .mtl's description as the draw uses it (Mware CSceneModel +0xbc; the shader's use of each field
// is fitted: Mware's shaders are compiled, and only the fields below are drawn).
void applyDesc(ModelSubsetDraw& s, const MaterialDesc& d) {
    s.texture = d.diffuseMap.enable ? normalizeSlashes(d.diffuseMap.file) : std::string();
    s.diffuse = {d.diffuse[0] * d.diffusePower, d.diffuse[1] * d.diffusePower, d.diffuse[2] * d.diffusePower, 1.0f};
    for (int i = 0; i < 3; ++i) {
        s.ambient[i] = d.ambient[i] * d.ambientPower;
        s.emissive[i] = d.emissive[i] * d.emissivePower;
        s.specular[i] = d.specular[i] * d.specularPower;
    }
    s.specularPower = d.shininess;
    s.blendMode = d.blendMode;
    s.cullMode = d.cullMode;
    s.alphaTest = d.alphaTest != 0;
    s.alphaRef = static_cast<float>(d.alphaBoundary) / 255.0f;
    s.zWrite = d.zWrite != 0;
    s.fog = d.fog != 0;
    s.wrap = d.diffuseMap.addressing[0] == 0;
    s.uvOffset = {0.0f, 0.0f};
    s.lit = true;
    s.visible = d.visible != 0;
}

struct ModelObject final : NativeObject, FrameTask, Drawable {
    ScriptHost::Impl* host;
    std::string modelPath;
    std::vector<ModelPart> parts;
    // CModelBase: the scale (+0x80, now +0x74), rotation (+0xcc, now +0xc0, degrees) and position
    // (+0x118, now +0x10c) tweens, the spline (+0x138), the shake (+0x134) and the time scale (+0x1a0).
    Tween scale{3, 1.0f, 1.0f, 1.0f};
    Tween rotate{3, 0.0f, 0.0f, 0.0f};
    Tween move{3, 0.0f, 0.0f, 0.0f};
    TimedSpline spline;
    std::unique_ptr<Shake> shake;
    float timeScale = 1.0f;

    ModelObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~ModelObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }

    // The step (0x4f2a40): the three tweens, then a running spline puts the position at its point,
    // then the shake.
    void update(ScriptHost::Impl& h) override {
        scale.step(h.clock);
        rotate.step(h.clock);
        move.step(h.clock);
        if (spline.step(h.clock)) place(move, spline.point);
        if (shake && shake->shaking()) shake->update(h.clock);
    }

    // The world matrix (0x4f2770): Scaling x RotationX x RotationY x RotationZ x Translation, the
    // shake's offset added to the position while it shakes.
    std::array<float, 16> world() const {
        V3 p = move.now;
        if (shake && shake->shaking()) {
            V3 o = shake->offset();
            for (int i = 0; i < 3; ++i) p[i] += o[i];
        }
        Mat4 m = Mat4::scaling(scale.now[0], scale.now[1], scale.now[2]) * Mat4::rotationX(rotate.now[0] * kDegToRad) *
                 Mat4::rotationY(rotate.now[1] * kDegToRad) * Mat4::rotationZ(rotate.now[2] * kDegToRad) *
                 Mat4::translation(p[0], p[1], p[2]);
        return m.m;
    }

    void addFile(const std::shared_ptr<const ModelFile>& f, const std::string& path) {
        std::string dir = path.substr(0, path.find_last_of('/') + 1);
        for (uint32_t mi = 0; mi < f->meshes.size(); ++mi) {
            const ModelMesh& mesh = f->meshes[mi];
            ModelPart p;
            p.file = f;
            p.mesh = mi;
            p.model = path;
            p.name = mesh.name;
            for (const auto& m : mesh.materials) {
                ModelMaterialState st;
                st.name = m.name;
                st.resource = materialFromFile(*f, m, dir);
                st.scene = st.resource;
                p.materials.push_back(std::move(st));
            }
            if (p.materials.empty()) p.materials.emplace_back();
            parts.push_back(std::move(p));
        }
    }

    void emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) override {
        if (parts.empty()) return;
        auto batch = std::make_shared<ModelBatch>();
        fillScene(h, *batch);
        const auto w = world();
        std::vector<const ModelPart*> order;
        for (const auto& p : parts) {
            if (p.visible && !p.drawToEnd) order.push_back(&p);
        }
        for (const auto& p : parts) {
            if (p.visible && p.drawToEnd) order.push_back(&p);
        }
        for (const ModelPart* p : order) {
            const ModelMesh& mesh = p->file->meshes[p->mesh];
            ModelMeshDraw md;
            md.file = p->file;
            md.mesh = p->mesh;
            int frame = p->file->meshFrame(p->mesh);
            md.world = frame >= 0 ? mul(p->file->worldTransform(frame), w) : w;
            for (const ModelSubset& s : mesh.subsets) {
                if (s.material >= p->materials.size() || !p->materials[s.material].scene.visible) continue;
                ModelSubsetDraw sd = p->materials[s.material].scene;
                sd.firstIndex = s.faceStart * 3;
                sd.indexCount = s.faceCount * 3;
                if (sd.firstIndex + sd.indexCount > mesh.indices.size()) continue;
                md.subsets.push_back(std::move(sd));
            }
            if (mesh.subsets.empty() && p->materials[0].scene.visible) {
                ModelSubsetDraw sd = p->materials[0].scene;
                sd.indexCount = static_cast<uint32_t>(mesh.indices.size());
                md.subsets.push_back(std::move(sd));
            }
            if (!md.subsets.empty()) batch->meshes.push_back(std::move(md));
        }
        if (batch->meshes.empty()) return;
        DrawItem item = modelItem(std::move(batch), *this);
        out.push_back(std::move(item));
    }

    // The meshes a (model, mesh) pair names: no model, the meshes of that name in every model; no
    // mesh, every mesh of the model (or of all).
    template <typename F>
    int forMeshes(const std::string& model, const std::string& mesh, F f) {
        int n = 0;
        for (auto& p : parts) {
            if (!model.empty() && !sameModel(p.model, model)) continue;
            if (!mesh.empty() && p.name != mesh) continue;
            f(p);
            ++n;
        }
        return n;
    }
    // Their materials of that name (none named: all).
    template <typename F>
    int forMaterials(const std::string& model, const std::string& mesh, const std::string& material, F f) {
        int n = 0;
        forMeshes(model, mesh, [&](ModelPart& p) {
            for (auto& m : p.materials) {
                if (!material.empty() && m.name != material) continue;
                f(m);
                ++n;
            }
        });
        return n;
    }
};

NativeObject* makeModel(HSQUIRRELVM v) { return new ModelObject(&host(v), argString(v, 2)); }

#define MODEL_SELF                               \
    ModelObject* o = self<ModelObject>(v);       \
    if (!o) return sq_throwerror(v, "SQModel: not an instance");

std::shared_ptr<const ModelFile> loadModelFile(ScriptHost::Impl& h, const std::string& path) {
    auto it = h.modelFiles.find(path);
    if (it != h.modelFiles.end()) return it->second;
    std::shared_ptr<const ModelFile> f;
    if (auto data = h.readFile(path)) {
        try {
            f = std::make_shared<const ModelFile>(parseModel(*data));
        } catch (const std::exception& e) {
            h.log("model: " + path + ": " + e.what());
        }
    }
    h.modelFiles[path] = f;
    return f;
}

// loadModel(file) (0x48e7d0 -> CModel +0x94, 0x4eb190): the resource manager's model (+0x2c slot
// +0x38) and a scene model made from it (+0x30 slot +0x3c); 0, or -1 if the file does not load.
// loadEmotion (0x48e920) is the same call.
SQInteger loadModel(HSQUIRRELVM v) {
    MODEL_SELF
    std::string path = normalizeSlashes(argString(v, 2));
    auto f = loadModelFile(host(v), path);
    o->parts.clear();
    o->modelPath = path;
    if (!f) return pushInt(v, -1);
    o->addFile(f, path);
    return pushInt(v, 0);
}
// loadMesh(file) (0x48ea60 -> +0xa0, 0x4eb410): another file's meshes added to the scene model
// (CSceneModel +0x24); -1 if it does not load. The native answers 0 either way? No: the call's
// result is dropped and 0 returned (0x48ea60 returns its own 0).
SQInteger loadMesh(HSQUIRRELVM v) {
    MODEL_SELF
    std::string path = normalizeSlashes(argString(v, 2));
    auto f = loadModelFile(host(v), path);
    if (f && !o->parts.empty()) o->addFile(f, path);
    return pushInt(v, 0);
}
// setMeshVisible(model, mesh, on) (0x48ebb0 -> +0x58 -> 0x4f1ee0): no model, the meshes of that name
// (CSceneModel +0x30); else the model's (+0x34).
SQInteger setMeshVisible(HSQUIRRELVM v) {
    MODEL_SELF
    bool on = argI(v, 4) != 0;
    o->forMeshes(argString(v, 2), argString(v, 3), [&](ModelPart& p) { p.visible = on; });
    return 0;
}
// setMeshDrawToEnd(model, mesh) (0x48ecb0 -> +0x60 -> 0x4f20b0): drawn after the others. Fitted
// (0x4f20b0 not traced): the parts named go to the end of the order.
SQInteger setMeshDrawToEnd(HSQUIRRELVM v) {
    MODEL_SELF
    o->forMeshes(argString(v, 2), argString(v, 3), [&](ModelPart& p) { p.drawToEnd = true; });
    return 0;
}
// eraseMesh(mesh) (0x48edb0 -> +0x5c -> 0x4f2020). Fitted (0x4f2020 not traced): the meshes of that
// name go.
SQInteger eraseMesh(HSQUIRRELVM v) {
    MODEL_SELF
    std::string mesh = argString(v, 2);
    o->parts.erase(std::remove_if(o->parts.begin(), o->parts.end(), [&](const ModelPart& p) { return p.name == mesh; }),
                   o->parts.end());
    return 0;
}

// loadMaterial(model, mesh, material, file) (0x48f180 -> +0xb8, 0x4eb890): the .mtl read and handed
// to +0xbc with the names (as setMaterialTable's description); -1 if it does not read. Fitted
// (+0xbc, 0x4eb960, not traced): the description goes to the resource's materials the names name;
// the scene model shows it after remake.
SQInteger loadMaterial(HSQUIRRELVM v) {
    MODEL_SELF
    auto& h = host(v);
    auto data = h.readFile(normalizeSlashes(argString(v, 5)));
    if (!data) return pushInt(v, -1);
    MaterialDesc d;
    try {
        d = parseMaterialDesc(*data);
    } catch (const std::exception&) {
        return pushInt(v, -1);
    }
    o->forMaterials(argString(v, 2), argString(v, 3), argString(v, 4), [&](ModelMaterialState& m) { applyDesc(m.resource, d); });
    return pushInt(v, 0);
}

// setMaterialTable(model, mesh, material, table) (0x48f350 -> 0x48cbf0 -> +0xbc): the description
// read from a table, its keys as the .mtl's fields (model.hpp). Fitted: the integer keys' names
// (0x48c8e0 is handed them in registers) and "u" / "v" for the scroll and addressing.
float tableFloat(HSQUIRRELVM v, SQInteger t, const char* key, float fallback) {
    sq_pushstring(v, key, -1);
    if (SQ_FAILED(sq_get(v, t))) return fallback;
    SQFloat f = fallback;
    SQInteger i = 0;
    if (sq_gettype(v, -1) == OT_FLOAT) sq_getfloat(v, -1, &f);
    else if (sq_gettype(v, -1) == OT_INTEGER && SQ_SUCCEEDED(sq_getinteger(v, -1, &i))) f = static_cast<SQFloat>(i);
    sq_pop(v, 1);
    return f;
}
int32_t tableInt(HSQUIRRELVM v, SQInteger t, const char* key, int32_t fallback) {
    return static_cast<int32_t>(tableFloat(v, t, key, static_cast<float>(fallback)));
}
std::string tableString(HSQUIRRELVM v, SQInteger t, const char* key) {
    sq_pushstring(v, key, -1);
    if (SQ_FAILED(sq_get(v, t))) return {};
    const SQChar* s = nullptr;
    std::string out;
    if (sq_gettype(v, -1) == OT_STRING && SQ_SUCCEEDED(sq_getstring(v, -1, &s)) && s) out = s;
    sq_pop(v, 1);
    return out;
}
// The table at key pushed (true) or nothing pushed.
bool pushTable(HSQUIRRELVM v, SQInteger t, const char* key) {
    sq_pushstring(v, key, -1);
    if (SQ_FAILED(sq_get(v, t))) return false;
    if (sq_gettype(v, -1) != OT_TABLE) {
        sq_pop(v, 1);
        return false;
    }
    return true;
}
void readMap(HSQUIRRELVM v, SQInteger t, const char* key, MaterialDesc::Map& m) {
    if (!pushTable(v, t, key)) return;
    SQInteger mt = sq_gettop(v);
    m.enable = tableInt(v, mt, "enable", m.enable);
    std::string f = tableString(v, mt, "filename");
    if (!f.empty()) m.file = f;
    m.power = tableFloat(v, mt, "power", m.power);
    if (pushTable(v, mt, "uv_scroll")) {
        SQInteger st = sq_gettop(v);
        m.scroll = {tableFloat(v, st, "u", m.scroll[0]), tableFloat(v, st, "v", m.scroll[1])};
        sq_pop(v, 1);
    }
    if (pushTable(v, mt, "addressing")) {
        SQInteger at = sq_gettop(v);
        m.addressing = {tableInt(v, at, "u", m.addressing[0]), tableInt(v, at, "v", m.addressing[1])};
        sq_pop(v, 1);
    }
    sq_pop(v, 1);
}
void readColor(HSQUIRRELVM v, SQInteger t, const char* key, std::array<float, 3>& c, float& power) {
    if (!pushTable(v, t, key)) return;
    SQInteger ct = sq_gettop(v);
    c = {tableFloat(v, ct, "r", c[0]), tableFloat(v, ct, "g", c[1]), tableFloat(v, ct, "b", c[2])};
    power = tableFloat(v, ct, "power", power);
    sq_pop(v, 1);
}
SQInteger setMaterialTable(HSQUIRRELVM v) {
    MODEL_SELF
    if (sq_gettype(v, 5) != OT_TABLE) return pushInt(v, -1);
    MaterialDesc d;
    d.version = tableInt(v, 5, "version", 0);
    d.visible = tableInt(v, 5, "visible", 0);
    d.blendMode = tableInt(v, 5, "blend_mode", 0);
    d.cullMode = tableInt(v, 5, "cull_mode", 0);
    d.fog = tableInt(v, 5, "fog_enable", 0);
    if (pushTable(v, 5, "alpha_test")) {
        SQInteger at = sq_gettop(v);
        d.alphaTest = tableInt(v, at, "enable", 0);
        d.alphaBoundary = tableInt(v, at, "boundary", 0);
        sq_pop(v, 1);
    }
    d.zWrite = tableInt(v, 5, "z_write_enable", 0);
    readMap(v, 5, "diffuse_map", d.diffuseMap);
    readMap(v, 5, "multi_texture", d.multiTexture);
    readMap(v, 5, "specular_map", d.specularMap);
    readMap(v, 5, "normal_map", d.normalMap);
    readMap(v, 5, "reflection_map", d.reflectionMap);
    readColor(v, 5, "diffuse_color", d.diffuse, d.diffusePower);
    readColor(v, 5, "ambient_color", d.ambient, d.ambientPower);
    readColor(v, 5, "emissive_color", d.emissive, d.emissivePower);
    readColor(v, 5, "specular_color", d.specular, d.specularPower);
    if (pushTable(v, 5, "specular_color")) {
        SQInteger st = sq_gettop(v);
        d.diffusion = tableFloat(v, st, "diffusion", 0.0f);
        d.sharpness = tableFloat(v, st, "sharpness", 0.0f);
        d.shininess = tableFloat(v, st, "shininess", 0.0f);
        sq_pop(v, 1);
    }
    o->forMaterials(argString(v, 2), argString(v, 3), argString(v, 4), [&](ModelMaterialState& m) { applyDesc(m.resource, d); });
    return pushInt(v, 0);
}

// setMaterialVisible(model, mesh, material, on) (0x48f5d0 -> +0xc0) / getMaterialVisible
// (0x48f740 -> +0xc4). Fitted (+0xc0 / +0xc4 not traced): the materials, resource and scene; 0, or
// -1 if none is named.
SQInteger setMaterialVisible(HSQUIRRELVM v) {
    MODEL_SELF
    bool on = argI(v, 5) != 0;
    int n = o->forMaterials(argString(v, 2), argString(v, 3), argString(v, 4),
                            [&](ModelMaterialState& m) { m.resource.visible = m.scene.visible = on; });
    return pushInt(v, n ? 0 : -1);
}
SQInteger getMaterialVisible(HSQUIRRELVM v) {
    MODEL_SELF
    int on = 0;
    o->forMaterials(argString(v, 2), argString(v, 3), argString(v, 4), [&](ModelMaterialState& m) { on = m.scene.visible ? 1 : 0; });
    return pushInt(v, on);
}
// setMaterialDiffuseColor(model, mesh, material, r, g, b, time) (0x48f8b0 -> +0xc8 with (r, g, b, 1)).
// Fitted (+0xc8 not traced): the colour set at once on the resource and the scene model.
SQInteger setMaterialDiffuseColor(HSQUIRRELVM v) {
    MODEL_SELF
    std::array<float, 4> c{argFloat(v, 5), argFloat(v, 6), argFloat(v, 7), 1.0f};
    int n = o->forMaterials(argString(v, 2), argString(v, 3), argString(v, 4),
                            [&](ModelMaterialState& m) { m.resource.diffuse = m.scene.diffuse = c; });
    return pushInt(v, n ? 0 : -1);
}
// clearMaterial (0x48fa40 -> +0xcc, 0x4ed860): every material of the resource set to zeros (the
// texture animations, colours, maps and switches), then remake. Fitted: what a zeroed material
// draws (no texture, black, visible).
SQInteger clearMaterial(HSQUIRRELVM v) {
    MODEL_SELF
    for (auto& p : o->parts) {
        for (auto& m : p.materials) {
            ModelSubsetDraw z;
            z.diffuse = {0.0f, 0.0f, 0.0f, 0.0f};
            m.resource = m.scene = z;
        }
    }
    return 0;
}
// remake (0x48f540 -> +0xd0, 0x4edf10): the scene model made again from the resource.
SQInteger remake(HSQUIRRELVM v) {
    MODEL_SELF
    for (auto& p : o->parts) {
        for (auto& m : p.materials) m.scene = m.resource;
    }
    return 0;
}
// setDiffuseColor(r, g, b, a) (0x490860 -> +0x140, 0x4eef70): every material's diffuse colour on the
// resource (+0xa0 with no names) and on the scene model (+0x148).
SQInteger setDiffuseColor(HSQUIRRELVM v) {
    MODEL_SELF
    std::array<float, 4> c{argFloat(v, 2), argFloat(v, 3), argFloat(v, 4), argFloat(v, 5)};
    for (auto& p : o->parts) {
        for (auto& m : p.materials) m.resource.diffuse = m.scene.diffuse = c;
    }
    return 0;
}
// setAnimationColorUV(mesh, material, u, v) (0x490640 -> +0x134) and setAnimationBumpUV (+0x138):
// the maps' scroll. Fitted: the colour map's offset set (the bump map is not drawn).
SQInteger setAnimationColorUV(HSQUIRRELVM v) {
    MODEL_SELF
    std::array<float, 2> uv{argFloat(v, 4), argFloat(v, 5)};
    o->forMaterials("", argString(v, 2), argString(v, 3), [&](ModelMaterialState& m) { m.resource.uvOffset = m.scene.uvOffset = uv; });
    return 0;
}
SQInteger setAnimationBumpUV(HSQUIRRELVM v) {
    MODEL_SELF
    (void)o;
    return 0;
}

// The names (0x490cb0 ff. -> the resource model's +0x54 .. +0x70).
SQInteger getMeshNum(HSQUIRRELVM v) {  // 0x490cb0: "" every mesh (+0x58), else the model's (+0x54)
    MODEL_SELF
    std::string model = argString(v, 2);
    if (model.empty()) return pushInt(v, static_cast<SQInteger>(o->parts.size()));
    return pushInt(v, o->forMeshes(model, "", [](ModelPart&) {}));
}
// getMeshName(model, index) (0x490d00: +0x60 / +0x5c): the index'th mesh's name, "" if none.
SQInteger getMeshName(HSQUIRRELVM v) {
    MODEL_SELF
    std::string model = argString(v, 2);
    int32_t index = argI(v, 3), i = 0;
    for (const auto& p : o->parts) {
        if (!model.empty() && !sameModel(p.model, model)) continue;
        if (i++ == index) return pushString(v, p.name);
    }
    return pushString(v, "");
}
// getMeshVisible(model, mesh) (0x490dc0 -> +0x38): 0 unless both are named.
SQInteger getMeshVisible(HSQUIRRELVM v) {
    MODEL_SELF
    std::string model = argString(v, 2), mesh = argString(v, 3);
    if (model.empty() || mesh.empty()) return pushInt(v, 0);
    int on = 0;
    o->forMeshes(model, mesh, [&](ModelPart& p) { on = p.visible ? 1 : 0; });
    return pushInt(v, on);
}
// getMaterialNum(model, mesh) (0x490e20: +0x64 / +0x68 -> the mesh's +0x118): the first mesh named's
// materials (Mware 0x10034d60), 0 if none.
SQInteger getMaterialNum(HSQUIRRELVM v) {
    MODEL_SELF
    std::string model = argString(v, 2), mesh = argString(v, 3);
    for (const auto& p : o->parts) {
        if ((model.empty() || sameModel(p.model, model)) && p.name == mesh)
            return pushInt(v, static_cast<SQInteger>(p.materials.size()));
    }
    return pushInt(v, 0);
}
// getMaterialName(model, mesh, index) (0x490e70: +0x6c / +0x70): the mesh's index'th material.
SQInteger getMaterialName(HSQUIRRELVM v) {
    MODEL_SELF
    std::string model = argString(v, 2), mesh = argString(v, 3);
    SQInteger i = argInt(v, 4);
    for (const auto& p : o->parts) {
        if ((model.empty() || sameModel(p.model, model)) && p.name == mesh) {
            if (i >= 0 && static_cast<size_t>(i) < p.materials.size()) return pushString(v, p.materials[static_cast<size_t>(i)].name);
            break;
        }
    }
    return pushString(v, "");
}
// getModelName(mesh) (0x490bf0): no mesh, null; else the name the first mesh of that name was
// loaded by (the resource model's +0x50, 0x100348c0), "" if none.
SQInteger getModelName(HSQUIRRELVM v) {
    MODEL_SELF
    std::string mesh = argString(v, 2);
    if (mesh.empty()) {
        sq_pushnull(v);
        return 1;
    }
    for (const auto& p : o->parts) {
        if (p.name == mesh) return pushString(v, p.model);
    }
    return pushString(v, "");
}

// move(x, y, z, time, curve) (0x48fed0 -> 0x4f2190): the spline stops, then the position tween; with
// time 0 the matrix is made again (+0x68) and switchMotion's +0x108(0) runs.
SQInteger move(HSQUIRRELVM v) {
    MODEL_SELF
    o->spline.reset();
    o->move.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
// scale (0x48ff10, tween +0x80) and rotate (0x48ffe0, tween +0xcc).
SQInteger scale(HSQUIRRELVM v) {
    MODEL_SELF
    o->scale.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger rotate(HSQUIRRELVM v) {
    MODEL_SELF
    o->rotate.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
// shake / randomShake(frequency, interpolation, time, tempo, beatTempo) (0x4900b0 -> 0x4f2450,
// 0x4901a0 -> 0x4f2500): from SQMATH_V3_1 to SQMATH_V3_2 (the host's +0xec / +0xf8), a new
// CEffectShake / CEffectRandomShake replaces the old, with the model's time scale.
SQInteger startShake(HSQUIRRELVM v, bool random) {
    MODEL_SELF
    auto& h = host(v);
    const float* m = h.mathVars;
    // CRandom() seeds from timeGetTime (Fitted: the host's seed plus the frame clock's time, as the
    // sprites' shakes).
    auto s = std::make_unique<Shake>(random, h.randomSeed + static_cast<int32_t>(h.clock.milliTime));
    s->set({m[0], m[1], m[2]}, {m[3], m[4], m[5]}, static_cast<uint32_t>(argI(v, 2)), argI(v, 3),
           static_cast<uint32_t>(argI(v, 4)), argSetterCurve(v, 5), argSetterCurve(v, 6));
    s->setTimeScale(o->timeScale);
    o->shake = std::move(s);
    return 0;
}
SQInteger shake(HSQUIRRELVM v) { return startShake(v, false); }
SQInteger randomShake(HSQUIRRELVM v) { return startShake(v, true); }
// resetSpline (0x490290 -> 0x4f25d0), setSpline(x, y, z, time, weight) (0x4902a0: the time as
// unsigned), beginSpline(time, curve) (0x490350 -> 0x4f2650: begun, then the position at its point).
SQInteger resetSpline(HSQUIRRELVM v) {
    MODEL_SELF
    o->spline.reset();
    return 0;
}
float unsignedMs(int32_t t) { return static_cast<float>(static_cast<double>(t) + (t < 0 ? 4294967296.0 : 0.0)); }
SQInteger setSpline(HSQUIRRELVM v) {
    MODEL_SELF
    o->spline.add(argV3(v, 2), unsignedMs(argI(v, 5)), argFloat(v, 6));
    return 0;
}
SQInteger beginSpline(HSQUIRRELVM v) {
    MODEL_SELF
    o->spline.begin(argI(v, 2), argSetterCurve(v, 3));
    place(o->move, o->spline.point);
    return 0;
}
// setTimeScale (the task's +0x8c -> CModel +0x6c, 0x4ef2b0): its own, the three tweens', the
// shake's and the spline's.
SQInteger setTimeScale(HSQUIRRELVM v) {
    MODEL_SELF
    float s = argFloat(v, 2);
    o->timeScale = s;
    for (Tween* t : {&o->scale, &o->rotate, &o->move, &o->spline.t}) t->timeScale = s;
    if (o->shake) o->shake->setTimeScale(s);
    return 0;
}
// getMove / getScale / getRotate (0x4908a0 ff.): SQMATH_RET 1..3 the value now, 4 zero.
SQInteger getMove(HSQUIRRELVM v) {
    MODEL_SELF
    host(v).setResult(o->move.now[0], o->move.now[1], o->move.now[2], 0.0f);
    return 0;
}
SQInteger getScale(HSQUIRRELVM v) {
    MODEL_SELF
    host(v).setResult(o->scale.now[0], o->scale.now[1], o->scale.now[2], 0.0f);
    return 0;
}
SQInteger getRotate(HSQUIRRELVM v) {
    MODEL_SELF
    host(v).setResult(o->rotate.now[0], o->rotate.now[1], o->rotate.now[2], 0.0f);
    return 0;
}
SQInteger isMoving(HSQUIRRELVM v) {  // 0x490a30: +0x128
    MODEL_SELF
    return pushInt(v, o->move.active);
}
SQInteger isScaling(HSQUIRRELVM v) {  // 0x490a40
    MODEL_SELF
    return pushInt(v, o->scale.active);
}
SQInteger isRotating(HSQUIRRELVM v) {  // 0x490a50
    MODEL_SELF
    return pushInt(v, o->rotate.active);
}
// The timers (0x491450 ff.). Fitted: the 0x1a8 check getMoveTimer makes (the scene model exists) is
// a loaded model here.
SQInteger getMoveTimer(HSQUIRRELVM v) {
    MODEL_SELF
    return pushFloat(v, o->parts.empty() ? 0.0f : o->move.timer);
}
SQInteger getScaleTimer(HSQUIRRELVM v) {
    MODEL_SELF
    return pushFloat(v, o->parts.empty() ? 0.0f : o->scale.timer);
}
SQInteger getRotateTimer(HSQUIRRELVM v) {
    MODEL_SELF
    return pushFloat(v, o->parts.empty() ? 0.0f : o->rotate.timer);
}
SQInteger getSplineTimer(HSQUIRRELVM v) {
    MODEL_SELF
    return pushFloat(v, o->spline.t.timer);
}
SQInteger getShakeTimer(HSQUIRRELVM v) {
    MODEL_SELF
    return pushFloat(v, o->shake ? o->shake->timer() : 0.0f);
}
SQInteger setMoveTimer(HSQUIRRELVM v) {  // 0x4915c0: within [0, the time]
    MODEL_SELF
    clampTimer(o->move, argFloat(v, 2));
    return 0;
}
SQInteger setScaleTimer(HSQUIRRELVM v) {  // 0x491640
    MODEL_SELF
    clampTimer(o->scale, argFloat(v, 2));
    return 0;
}
SQInteger setRotateTimer(HSQUIRRELVM v) {  // 0x4916c0
    MODEL_SELF
    clampTimer(o->rotate, argFloat(v, 2));
    return 0;
}
SQInteger setSplineTimer(HSQUIRRELVM v) {  // 0x491740
    MODEL_SELF
    o->spline.setTimer(argFloat(v, 2));
    place(o->move, o->spline.point);
    return 0;
}
SQInteger setShakeTimer(HSQUIRRELVM v) {  // 0x491780
    MODEL_SELF
    if (!o->shake) return 0;
    float t = argFloat(v, 2), time = o->shake->time();
    o->shake->setTimer(t >= 0.0f ? std::min(t, time) : 0.0f);
    return 0;
}

// The task object's flags (shared stubs 0x4964df ff.; the erase flag +0xbc).
template <typename T>
SQInteger setPriorityT(HSQUIRRELVM v) {
    T* o = self<T>(v);
    if (!o) return sq_throwerror(v, "not an instance");
    host(v).setDrawPriority(o, argI(v, 2));
    return 0;
}
template <typename T>
SQInteger getPriorityT(HSQUIRRELVM v) {
    T* o = self<T>(v);
    if (!o) return sq_throwerror(v, "not an instance");
    return pushInt(v, host(v).drawPriority(o));
}
template <typename T>
SQInteger setEraseT(HSQUIRRELVM v) {
    T* o = self<T>(v);
    if (!o) return sq_throwerror(v, "not an instance");
    o->erase = argI(v, 2);
    return 0;
}
template <typename T>
SQInteger getEraseT(HSQUIRRELVM v) {
    T* o = self<T>(v);
    if (!o) return sq_throwerror(v, "not an instance");
    return pushInt(v, o->erase);
}

// =================================================================================================
// SQPointLight
// =================================================================================================

// Diesel::CPointLight (constructor 0x4f8a30) and its Mware light (+0x50, the scene manager's +0x40):
// the tweens of position (+0x84), colour (+0xd0), power (+0x104), rotation (+0x148), range (+0x17c,
// 360) and size (+0x1a8), each with a flag (+0x220 ..) the natives set; the light the draw sees.
struct PointLightObject final : NativeObject, FrameTask, Drawable {
    ScriptHost::Impl* host;
    Tween move{3, 0.0f, 0.0f, 0.0f};
    Tween color{3, 0.0f, 0.0f, 0.0f};
    Tween power{1, 0.0f};
    Tween rotate{3, 0.0f, 0.0f, 0.0f};
    Tween range{1, 360.0f};
    Tween size{1, 0.0f};
    TimedSpline spline;
    int32_t moved = 0, colored = 0, powered = 0, rotated = 0, sized = 0, ranged = 0;
    float timeScale = 1.0f;
    bool made = false;
    int32_t enable = 1;
    ModelLight light;  // the Mware light

    PointLightObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~PointLightObject() override {
        unlist();
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }
    void list() {
        if (std::find(host->pointLights.begin(), host->pointLights.end(), &light) == host->pointLights.end())
            host->pointLights.push_back(&light);
    }
    void unlist() {
        auto& l = host->pointLights;
        l.erase(std::remove(l.begin(), l.end(), &light), l.end());
    }
    // The update (vtable +0x70, 0x4f9990). Fitted (0x4f9990 not read through): the tweens step, a
    // running spline moves the position, and each tween a native set is handed to the light.
    void update(ScriptHost::Impl& h) override {
        for (Tween* t : {&move, &color, &power, &rotate, &range, &size}) t->step(h.clock);
        if (spline.step(h.clock)) place(move, spline.point), moved = 1;
        if (!made) return;
        if (moved) light.position = move.now;
        if (colored) light.color = color.now;
        if (powered) light.power = power.now[0];
        if (sized) light.size = size.now[0];
        if (ranged) light.range = range.now[0];
        if (enable && erase == 0) list();
        else unlist();
    }
};

NativeObject* makePointLight(HSQUIRRELVM v) { return new PointLightObject(&host(v), argString(v, 2)); }

#define LIGHT_SELF                                       \
    PointLightObject* o = self<PointLightObject>(v);     \
    if (!o) return sq_throwerror(v, "SQPointLight: not an instance");

// create(x, y, z, lookX, lookY, lookZ) (0x4de180 -> 0x4f8e70): the Mware light at the position with
// power 1, colour DAT_005b2eb0 (fitted: white), size 1, attenuation 0.5 / 0.75 and range 180 (+0x30);
// the position tween jumps there; then the look-at point. Answers 0.
SQInteger lightCreate(HSQUIRRELVM v) {
    LIGHT_SELF
    V3 p = argV3(v, 2);
    o->light = ModelLight{};
    o->light.position = p;
    o->light.power = 1.0f;
    o->light.color = {1.0f, 1.0f, 1.0f};
    o->light.size = 1.0f;
    o->light.nearAttenuation = 0.5f;
    o->light.farAttenuation = 0.75f;
    o->light.range = 180.0f;
    o->light.lookAt = argV3(v, 5);
    o->move.set(p, p, 0, 0);
    o->made = true;
    if (o->enable) o->list();
    return pushInt(v, 0);
}
SQInteger lightMove(HSQUIRRELVM v) {  // 0x4de310: +0x220, tween +0x84
    LIGHT_SELF
    o->moved = 1;
    o->spline.reset();
    o->move.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger lightRotate(HSQUIRRELVM v) {  // 0x4de3b0: +0x22c, tween +0x148
    LIGHT_SELF
    o->rotated = 1;
    o->rotate.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger lightSetColor(HSQUIRRELVM v) {  // 0x4de460: +0x224, tween +0xd0
    LIGHT_SELF
    o->colored = 1;
    o->color.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger lightSetPower(HSQUIRRELVM v) {  // 0x4de510: +0x228, tween +0x104
    LIGHT_SELF
    o->powered = 1;
    o->power.moveTo({argFloat(v, 2), 0.0f, 0.0f}, argI(v, 3), curve3D(v, 4));
    return 0;
}
SQInteger lightSetSize(HSQUIRRELVM v) {  // 0x4de650: tween +0x1a8, +0x230
    LIGHT_SELF
    o->size.moveTo({argFloat(v, 2), 0.0f, 0.0f}, argI(v, 3), curve3D(v, 4));
    o->sized = 1;
    return 0;
}
SQInteger lightSetRange(HSQUIRRELVM v) {  // 0x4de6a0: tween +0x17c, +0x234
    LIGHT_SELF
    o->range.moveTo({argFloat(v, 2), 0.0f, 0.0f}, argI(v, 3), curve3D(v, 4));
    o->ranged = 1;
    return 0;
}
SQInteger lightSetEnable(HSQUIRRELVM v) {  // 0x4de630: the light's +0x14
    LIGHT_SELF
    o->enable = argI(v, 2);
    if (o->made && o->enable) o->list();
    else o->unlist();
    return 0;
}
SQInteger lightGetEnable(HSQUIRRELVM v) {  // 0x4de940: the light's +0x40
    LIGHT_SELF
    return pushInt(v, o->enable);
}
SQInteger lightSetNear(HSQUIRRELVM v) {  // 0x4de840: the light's +0x28
    LIGHT_SELF
    o->light.nearAttenuation = argFloat(v, 2);
    return 0;
}
SQInteger lightSetFar(HSQUIRRELVM v) {  // 0x4de860
    LIGHT_SELF
    o->light.farAttenuation = argFloat(v, 2);
    return 0;
}
SQInteger lightGetNear(HSQUIRRELVM v) {  // 0x4de980: the light's +0x54
    LIGHT_SELF
    return pushFloat(v, o->light.nearAttenuation);
}
SQInteger lightGetFar(HSQUIRRELVM v) {  // 0x4de9a0
    LIGHT_SELF
    return pushFloat(v, o->light.farAttenuation);
}
SQInteger lightSetLookAt(HSQUIRRELVM v) {  // 0x4de7c0: the light's +0x34
    LIGHT_SELF
    o->light.lookAt = argV3(v, 2);
    return 0;
}
SQInteger lightGetLookAt(HSQUIRRELVM v) {  // 0x4de9d0: SQMATH_RET, w 0
    LIGHT_SELF
    host(v).setResult(o->light.lookAt[0], o->light.lookAt[1], o->light.lookAt[2], 0.0f);
    return 0;
}
// The getters. Fitted where not read (0x4de880, 0x4de960, 0x4de9c0): the light's values; getPower
// (0x4de970) reads CPointLight +0x100, here the light's power.
SQInteger lightGetMove(HSQUIRRELVM v) {
    LIGHT_SELF
    host(v).setResult(o->move.now[0], o->move.now[1], o->move.now[2], 0.0f);
    return 0;
}
SQInteger lightGetRotate(HSQUIRRELVM v) {
    LIGHT_SELF
    host(v).setResult(o->rotate.now[0], o->rotate.now[1], o->rotate.now[2], 0.0f);
    return 0;
}
SQInteger lightGetColor(HSQUIRRELVM v) {  // 0x4de8d0: SQMATH_RET r, g, b, a
    LIGHT_SELF
    host(v).setResult(o->light.color[0], o->light.color[1], o->light.color[2], 1.0f);
    return 0;
}
SQInteger lightGetPower(HSQUIRRELVM v) {
    LIGHT_SELF
    return pushFloat(v, o->light.power);
}
SQInteger lightGetSize(HSQUIRRELVM v) {
    LIGHT_SELF
    return pushFloat(v, o->light.size);
}
SQInteger lightGetRange(HSQUIRRELVM v) {
    LIGHT_SELF
    return pushFloat(v, o->light.range);
}
SQInteger lightIsMoving(HSQUIRRELVM v) {  // 0x4de920
    LIGHT_SELF
    return pushInt(v, o->move.active || o->spline.t.active ? 1 : 0);
}
SQInteger lightIsRotating(HSQUIRRELVM v) {  // 0x4de930
    LIGHT_SELF
    return pushInt(v, o->rotate.active);
}
SQInteger lightResetSpline(HSQUIRRELVM v) {  // 0x4de6f0
    LIGHT_SELF
    o->spline.reset();
    return 0;
}
SQInteger lightSetSpline(HSQUIRRELVM v) {  // 0x4de700
    LIGHT_SELF
    o->spline.add(argV3(v, 2), unsignedMs(argI(v, 5)), argFloat(v, 6));
    return 0;
}
SQInteger lightBeginSpline(HSQUIRRELVM v) {  // 0x4de7b0
    LIGHT_SELF
    o->spline.begin(argI(v, 2), argSetterCurve(v, 3));
    o->moved = 1;
    return 0;
}
SQInteger lightSetTimeScale(HSQUIRRELVM v) {
    LIGHT_SELF
    float s = argFloat(v, 2);
    o->timeScale = s;
    for (Tween* t : {&o->move, &o->color, &o->power, &o->rotate, &o->range, &o->size, &o->spline.t}) t->timeScale = s;
    return 0;
}
#define LIGHT_TIMER(Get, Set, field)                       \
    SQInteger Get(HSQUIRRELVM v) {                         \
        LIGHT_SELF                                         \
        return pushFloat(v, o->field.timer);               \
    }                                                      \
    SQInteger Set(HSQUIRRELVM v) {                         \
        LIGHT_SELF                                         \
        clampTimer(o->field, argFloat(v, 2));              \
        return 0;                                          \
    }
LIGHT_TIMER(lightGetMoveTimer, lightSetMoveTimer, move)        // 0x4deac0 / 0x4deb30
LIGHT_TIMER(lightGetRotateTimer, lightSetRotateTimer, rotate)  // 0x4dead0 / 0x4deba0
LIGHT_TIMER(lightGetColorTimer, lightSetColorTimer, color)     // 0x4deae0 / 0x4dec10
LIGHT_TIMER(lightGetPowerTimer, lightSetPowerTimer, power)     // 0x4deaf0 / 0x4dec80
LIGHT_TIMER(lightGetSizeTimer, lightSetSizeTimer, size)        // 0x4deb00 / 0x4deca0
LIGHT_TIMER(lightGetRangeTimer, lightSetRangeTimer, range)     // 0x4deb10 / 0x4decc0
#undef LIGHT_TIMER
SQInteger lightGetSplineTimer(HSQUIRRELVM v) {  // 0x4deb20
    LIGHT_SELF
    return pushFloat(v, o->spline.t.timer);
}
SQInteger lightSetSplineTimer(HSQUIRRELVM v) {  // 0x4dece0
    LIGHT_SELF
    o->spline.setTimer(argFloat(v, 2));
    place(o->move, o->spline.point);
    o->moved = 1;
    return 0;
}

// =================================================================================================
// SQSprite3D
// =================================================================================================

// A picture standing in the scene (create 0x49d4a0: the texture through the graphics manager's
// +0x48, a Mware sprite of its size (+0x80), handed to the scene manager (+0x30 slot +0x2c) with
// blend mode 2 (+0x1c)): the position (+0x594), colour (+0x5e0), fade (+0x4b8), scale and rotation
// tweens, the centre (+0x690) and pivot (+0x69c), the picture's size (+0x688).
struct Sprite3DObject final : NativeObject, FrameTask, Drawable {
    ScriptHost::Impl* host;
    std::string picture;
    int width = 0, height = 0;
    Tween move{3, 0.0f, 0.0f, 0.0f};
    Tween color{3, 1.0f, 1.0f, 1.0f};
    Tween fade{1, 1.0f};
    Tween scale{3, 1.0f, 1.0f, 1.0f};
    Tween rotate{3, 0.0f, 0.0f, 0.0f};
    Tween volume{1, 1.0f};
    TimedSpline spline;
    V3 center{}, pivot{};
    int32_t blendMode = 2;
    int32_t loop = 0, playing = 0, paused = 0;
    float volumePower = 1.0f;
    float timeScale = 1.0f;

    Sprite3DObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~Sprite3DObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }
    void update(ScriptHost::Impl& h) override {
        for (Tween* t : {&move, &color, &fade, &scale, &rotate, &volume}) t->step(h.clock);
        if (spline.step(h.clock)) place(move, spline.point);
    }
    // The quad: the picture's size in world units about its centre, scaled and rotated about the
    // pivot, at the position. Fitted (the Mware sprite's matrix, CSprite3D 0x10173a6c, not read).
    void emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) override {
        if (picture.empty() || width <= 0 || height <= 0 || !(fade.now[0] > 0.0f)) return;
        auto f = std::make_shared<ModelFile>();
        ModelMesh m;
        float w = static_cast<float>(width), ht = static_cast<float>(height);
        float x0 = -w * 0.5f - center[0], x1 = w * 0.5f - center[0];
        float y0 = ht * 0.5f - center[1], y1 = -ht * 0.5f - center[1];
        m.positions = {{x0, y0, 0.0f}, {x1, y0, 0.0f}, {x0, y1, 0.0f}, {x1, y1, 0.0f}};
        m.uvs = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 1.0f}};
        m.normals = {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}, {0, 0, -1}};
        m.colors = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
        m.indices = {0, 1, 2, 2, 1, 3};
        f->meshes.push_back(std::move(m));
        auto batch = std::make_shared<ModelBatch>();
        fillScene(h, *batch);
        ModelMeshDraw md;
        md.file = f;
        Mat4 world = Mat4::translation(-pivot[0], -pivot[1], -pivot[2]) * Mat4::scaling(scale.now[0], scale.now[1], scale.now[2]) *
                     Mat4::rotationX(rotate.now[0] * kDegToRad) * Mat4::rotationY(rotate.now[1] * kDegToRad) *
                     Mat4::rotationZ(rotate.now[2] * kDegToRad) * Mat4::translation(pivot[0], pivot[1], pivot[2]) *
                     Mat4::translation(move.now[0], move.now[1], move.now[2]);
        md.world = world.m;
        ModelSubsetDraw s;
        s.indexCount = 6;
        s.texture = picture;
        s.diffuse = {color.now[0], color.now[1], color.now[2], fade.now[0]};
        s.blendMode = blendMode;
        s.lit = false;
        s.zWrite = false;
        s.wrap = false;
        md.subsets.push_back(std::move(s));
        batch->meshes.push_back(std::move(md));
        DrawItem item = modelItem(std::move(batch), *this);
        out.push_back(std::move(item));
    }
};

NativeObject* makeSprite3D(HSQUIRRELVM v) { return new Sprite3DObject(&host(v), argString(v, 2)); }

#define S3D_SELF                                     \
    Sprite3DObject* o = self<Sprite3DObject>(v);     \
    if (!o) return sq_throwerror(v, "SQSprite3D: not an instance");

// create(x, y, z, file) (0x49d4a0): 0, or -1 if the picture does not load.
SQInteger s3dCreate(HSQUIRRELVM v) {
    S3D_SELF
    std::string file = normalizeSlashes(argString(v, 5));
    int w = 0, ht = 0;
    if (!host(v).textureSize(file, w, ht)) return pushInt(v, -1);
    o->picture = file;
    o->width = w, o->height = ht;
    V3 p = argV3(v, 2);
    o->move.set(p, p, 0, 0);
    o->blendMode = 2;
    return pushInt(v, 0);
}
// createMovie(x, y, z, file, ...) (0x49d760). Fitted: a movie in 3D is not drawn; answers -1.
SQInteger s3dCreateMovie(HSQUIRRELVM v) {
    S3D_SELF
    (void)o;
    return pushInt(v, -1);
}
SQInteger s3dSetBlendMode(HSQUIRRELVM v) {  // 0x49da90
    S3D_SELF
    o->blendMode = argI(v, 2);
    return 0;
}
SQInteger s3dSetColor(HSQUIRRELVM v) {  // 0x49dab0: tween +0x5e0
    S3D_SELF
    o->color.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger s3dGetColor(HSQUIRRELVM v) {  // 0x49db50
    S3D_SELF
    host(v).setResult(o->color.now[0], o->color.now[1], o->color.now[2], 0.0f);
    return 0;
}
SQInteger s3dMove(HSQUIRRELVM v) {  // 0x49db90: tween +0x594
    S3D_SELF
    o->move.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger s3dScale(HSQUIRRELVM v) {  // 0x49dc30
    S3D_SELF
    o->scale.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger s3dRotate(HSQUIRRELVM v) {  // 0x49dcd0
    S3D_SELF
    o->rotate.moveTo(argV3(v, 2), argI(v, 5), curve3D(v, 6));
    return 0;
}
SQInteger s3dFade(HSQUIRRELVM v) {  // 0x49dd70: tween +0x4b8
    S3D_SELF
    o->fade.moveTo({argFloat(v, 2), 0.0f, 0.0f}, argI(v, 3), curve3D(v, 4));
    return 0;
}
SQInteger s3dResetSpline(HSQUIRRELVM v) {
    S3D_SELF
    o->spline.reset();
    return 0;
}
SQInteger s3dSetSpline(HSQUIRRELVM v) {
    S3D_SELF
    o->spline.add(argV3(v, 2), unsignedMs(argI(v, 5)), argFloat(v, 6));
    return 0;
}
SQInteger s3dBeginSpline(HSQUIRRELVM v) {
    S3D_SELF
    o->spline.begin(argI(v, 2), argSetterCurve(v, 3));
    return 0;
}
SQInteger s3dSetTimeScale(HSQUIRRELVM v) {
    S3D_SELF
    float s = argFloat(v, 2);
    o->timeScale = s;
    for (Tween* t : {&o->move, &o->color, &o->fade, &o->scale, &o->rotate, &o->volume, &o->spline.t}) t->timeScale = s;
    return 0;
}
// The movie controls (play 0x49dff0 .. seek 0x49e160): kept (no movie plays in 3D here).
SQInteger s3dPlay(HSQUIRRELVM v) {
    S3D_SELF
    o->playing = 1, o->paused = 0;
    return 0;
}
SQInteger s3dStop(HSQUIRRELVM v) {
    S3D_SELF
    o->playing = 0, o->paused = 0;
    return 0;
}
SQInteger s3dPause(HSQUIRRELVM v) {
    S3D_SELF
    o->paused = 1;
    return 0;
}
SQInteger s3dNothing(HSQUIRRELVM v) {
    S3D_SELF
    (void)o;
    return 0;
}
SQInteger s3dSetVolume(HSQUIRRELVM v) {  // 0x49e050
    S3D_SELF
    o->volume.moveTo({argFloat(v, 2), 0.0f, 0.0f}, argI(v, 3), curve3D(v, 4));
    return 0;
}
SQInteger s3dSetVolumePower(HSQUIRRELVM v) {  // 0x49e0a0
    S3D_SELF
    o->volumePower = argFloat(v, 2);
    return 0;
}
SQInteger s3dSetLoop(HSQUIRRELVM v) {  // 0x49e130
    S3D_SELF
    o->loop = argI(v, 2);
    return 0;
}
SQInteger s3dSetCenter(HSQUIRRELVM v) {  // 0x49e180: (x, y, 0)
    S3D_SELF
    o->center = {argFloat(v, 2), argFloat(v, 3), 0.0f};
    return 0;
}
SQInteger s3dSetPivot(HSQUIRRELVM v) {  // 0x49e1d0
    S3D_SELF
    o->pivot = {argFloat(v, 2), argFloat(v, 3), 0.0f};
    return 0;
}
SQInteger s3dGetSize(HSQUIRRELVM v) {  // 0x49e220: SQMATH_RET the picture's size, then 0, 0
    S3D_SELF
    host(v).setResult(static_cast<float>(o->width), static_cast<float>(o->height), 0.0f, 0.0f);
    return 0;
}
SQInteger s3dGetFade(HSQUIRRELVM v) {
    S3D_SELF
    return pushFloat(v, o->fade.now[0]);
}
SQInteger s3dGetMove(HSQUIRRELVM v) {
    S3D_SELF
    host(v).setResult(o->move.now[0], o->move.now[1], o->move.now[2], 0.0f);
    return 0;
}
SQInteger s3dGetScale(HSQUIRRELVM v) {
    S3D_SELF
    host(v).setResult(o->scale.now[0], o->scale.now[1], o->scale.now[2], 0.0f);
    return 0;
}
SQInteger s3dGetRotate(HSQUIRRELVM v) {
    S3D_SELF
    host(v).setResult(o->rotate.now[0], o->rotate.now[1], o->rotate.now[2], 0.0f);
    return 0;
}
SQInteger s3dZero(HSQUIRRELVM v) {
    S3D_SELF
    (void)o;
    return pushInt(v, 0);
}
SQInteger s3dGetVolume(HSQUIRRELVM v) {
    S3D_SELF
    return pushFloat(v, o->volume.now[0]);
}
SQInteger s3dIsFading(HSQUIRRELVM v) {
    S3D_SELF
    return pushInt(v, o->fade.active);
}
SQInteger s3dIsMoving(HSQUIRRELVM v) {
    S3D_SELF
    return pushInt(v, o->move.active);
}
SQInteger s3dIsScaling(HSQUIRRELVM v) {
    S3D_SELF
    return pushInt(v, o->scale.active);
}
SQInteger s3dIsRotating(HSQUIRRELVM v) {
    S3D_SELF
    return pushInt(v, o->rotate.active);
}
SQInteger s3dIsPlaying(HSQUIRRELVM v) {
    S3D_SELF
    return pushInt(v, o->playing && !o->paused ? 1 : 0);
}
SQInteger s3dIsPaused(HSQUIRRELVM v) {
    S3D_SELF
    return pushInt(v, o->paused);
}
#define S3D_TIMER(Get, Set, field)                       \
    SQInteger Get(HSQUIRRELVM v) {                       \
        S3D_SELF                                         \
        return pushFloat(v, o->field.timer);             \
    }                                                    \
    SQInteger Set(HSQUIRRELVM v) {                       \
        S3D_SELF                                         \
        clampTimer(o->field, argFloat(v, 2));            \
        return 0;                                        \
    }
S3D_TIMER(s3dGetFadeTimer, s3dSetFadeTimer, fade)
S3D_TIMER(s3dGetScaleTimer, s3dSetScaleTimer, scale)
S3D_TIMER(s3dGetRotateTimer, s3dSetRotateTimer, rotate)
S3D_TIMER(s3dGetMoveTimer, s3dSetMoveTimer, move)
S3D_TIMER(s3dGetColorTimer, s3dSetColorTimer, color)
S3D_TIMER(s3dGetVolumeTimer, s3dSetVolumeTimer, volume)
#undef S3D_TIMER
SQInteger s3dGetSplineTimer(HSQUIRRELVM v) {
    S3D_SELF
    return pushFloat(v, o->spline.t.timer);
}
SQInteger s3dSetSplineTimer(HSQUIRRELVM v) {
    S3D_SELF
    o->spline.setTimer(argFloat(v, 2));
    place(o->move, o->spline.point);
    return 0;
}

// =================================================================================================
// SQLine
// =================================================================================================

// Diesel::CLine (constructor 0x46c230, 0x194 bytes; TokyoNecro_en.exe's natives 0x4e3fe0 ff., the
// same in every Diesel exe): two points, each with a position (+0x60 + 0x4c i, 3D), a colour
// (+0x90 + 0x4c i) and a fade, drawn as a line on the object's target. Index -1 sets both.
// Fitted: CLine's own update and draw (vtable +0x90 / +0x94 setters) are not read; the line is
// drawn in screen pixels by the draw list as a thin quad.
struct LineObject final : NativeObject, FrameTask, Drawable {
    ScriptHost::Impl* host;
    std::array<Tween, 2> pos{Tween{3, 0.0f, 0.0f, 0.0f}, Tween{3, 0.0f, 0.0f, 0.0f}};
    std::array<Tween, 2> color{Tween{3, 1.0f, 1.0f, 1.0f}, Tween{3, 1.0f, 1.0f, 1.0f}};
    std::array<Tween, 2> fade{Tween{1, 1.0f}, Tween{1, 1.0f}};
    int32_t blendMode = 1;
    bool made = false;
    float timeScale = 1.0f;

    LineObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~LineObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }
    void update(ScriptHost::Impl& h) override {
        for (int i = 0; i < 2; ++i) pos[i].step(h.clock), color[i].step(h.clock), fade[i].step(h.clock);
    }
    void emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) override {
        if (!made) return;
        const auto& a = pos[0].now;
        const auto& b = pos[1].now;
        float dx = b[0] - a[0], dy = b[1] - a[1];
        float len = std::sqrt(dx * dx + dy * dy);
        if (!(len > 0.0f)) return;
        float nx = -dy / len * 0.5f, ny = dx / len * 0.5f;
        DrawItem d;
        d.kind = DrawItem::Kind::Color;
        d.quad.corner = {{{a[0] + nx, a[1] + ny, 0.0f}, {b[0] + nx, b[1] + ny, 0.0f}, {a[0] - nx, a[1] - ny, 0.0f}, {b[0] - nx, b[1] - ny, 0.0f}}};
        for (int k = 0; k < 4; ++k) {
            int i = (k == 1 || k == 3) ? 1 : 0;
            d.color[k] = {color[i].now[0], color[i].now[1], color[i].now[2], fade[i].now[0]};
        }
        d.blendMode = blendMode;
        d.smoothId = smoothId;
        out.push_back(std::move(d));
    }
};

NativeObject* makeLine(HSQUIRRELVM v) { return new LineObject(&host(v), argString(v, 2)); }

#define LINE_SELF                                \
    LineObject* o = self<LineObject>(v);         \
    if (!o) return sq_throwerror(v, "SQLine: not an instance");

// The point indices: -1 both, 0 or 1 that one, others nothing (setColor 0x4e4140).
template <typename F>
void forPoints(int32_t i, F f) {
    if (i < 0) f(0), f(1);
    else if (i < 2) f(i);
}
SQInteger lineCreate(HSQUIRRELVM v) {  // 0x4e3fe0: a new CLine; answers 0
    LINE_SELF
    o->made = true;
    return pushInt(v, 0);
}
SQInteger lineFade(HSQUIRRELVM v) {  // 0x4e4090: (index, fade, time, curve)
    LINE_SELF
    float f = argFloat(v, 3);
    int32_t t = argI(v, 4), c = curve3D(v, 5);
    forPoints(argI(v, 2), [&](int i) { o->fade[i].moveTo({f, 0.0f, 0.0f}, t, c); });
    return 0;
}
SQInteger lineMove(HSQUIRRELVM v) {  // 0x4e40c0: (index, x, y, time, curve), z kept
    LINE_SELF
    float x = argFloat(v, 3), y = argFloat(v, 4);
    int32_t t = argI(v, 5), c = curve3D(v, 6);
    forPoints(argI(v, 2), [&](int i) { o->pos[i].moveTo({x, y, o->pos[i].nowNoPower[2]}, t, c); });
    return 0;
}
SQInteger lineMove3D(HSQUIRRELVM v) {  // 0x4e40f0: (index, x, y, z, time, curve)
    LINE_SELF
    V3 p = argV3(v, 3);
    int32_t t = argI(v, 6), c = curve3D(v, 7);
    forPoints(argI(v, 2), [&](int i) { o->pos[i].moveTo(p, t, c); });
    return 0;
}
SQInteger lineSetColor(HSQUIRRELVM v) {  // 0x4e4140: (index, r, g, b, time, curve)
    LINE_SELF
    V3 c3 = argV3(v, 3);
    int32_t t = argI(v, 6), c = curve3D(v, 7);
    forPoints(argI(v, 2), [&](int i) { o->color[i].moveTo(c3, t, c); });
    return 0;
}
SQInteger lineSetBlendMode(HSQUIRRELVM v) {  // 0x4e4120
    LINE_SELF
    o->blendMode = argI(v, 2);
    return 0;
}
int32_t lineIndex(HSQUIRRELVM v) { return std::clamp(argI(v, 2), 0, 1); }
SQInteger lineGetFade(HSQUIRRELVM v) {  // 0x4e45f0
    LINE_SELF
    return pushFloat(v, o->fade[lineIndex(v)].now[0]);
}
SQInteger lineGetMove(HSQUIRRELVM v) {  // 0x4e4620
    LINE_SELF
    const auto& p = o->pos[lineIndex(v)].now;
    host(v).setResult(p[0], p[1], p[2], 0.0f);
    return 0;
}
SQInteger lineGetColor(HSQUIRRELVM v) {  // 0x4e4520
    LINE_SELF
    const auto& p = o->color[lineIndex(v)].now;
    host(v).setResult(p[0], p[1], p[2], 0.0f);
    return 0;
}
SQInteger lineSetSurface(HSQUIRRELVM v) {  // 0x4e4300
    LINE_SELF
    setDrawableSurface(host(v), *o, argString(v, 2));
    return 0;
}
SQInteger lineSetCamera(HSQUIRRELVM v) {  // 0x4e4410. Fitted: kept off (the line draws in pixels)
    LINE_SELF
    (void)o;
    return 0;
}
SQInteger lineSetTimeScale(HSQUIRRELVM v) {
    LINE_SELF
    float s = argFloat(v, 2);
    o->timeScale = s;
    for (int i = 0; i < 2; ++i) o->pos[i].timeScale = o->color[i].timeScale = o->fade[i].timeScale = s;
    return 0;
}
SQInteger lineIsFading(HSQUIRRELVM v) {
    LINE_SELF
    return pushInt(v, o->fade[lineIndex(v)].active);
}
SQInteger lineIsMoving(HSQUIRRELVM v) {
    LINE_SELF
    return pushInt(v, o->pos[lineIndex(v)].active);
}
#define LINE_TIMER(Get, Set, field)                                 \
    SQInteger Get(HSQUIRRELVM v) {                                  \
        LINE_SELF                                                   \
        return pushFloat(v, o->field[lineIndex(v)].timer);          \
    }                                                               \
    SQInteger Set(HSQUIRRELVM v) {                                  \
        LINE_SELF                                                   \
        float ms = argFloat(v, 3);                                  \
        forPoints(argI(v, 2), [&](int i) { clampTimer(o->field[i], ms); }); \
        return 0;                                                   \
    }
LINE_TIMER(lineGetFadeTimer, lineSetFadeTimer, fade)
LINE_TIMER(lineGetMoveTimer, lineSetMoveTimer, pos)
LINE_TIMER(lineGetColorTimer, lineSetColorTimer, color)
#undef LINE_TIMER

}  // namespace

ClassNatives modelNatives() {
    ClassNatives c;
    c.make = makeModel;
    c.methods = {{"setPriority", setPriorityT<ModelObject>},
                 {"getPriority", getPriorityT<ModelObject>},
                 {"setErase", setEraseT<ModelObject>},
                 {"getErase", getEraseT<ModelObject>},
                 {"loadModel", loadModel},
                 {"loadEmotion", loadModel},
                 {"loadMesh", loadMesh},
                 {"setMeshVisible", setMeshVisible},
                 {"setMeshDrawToEnd", setMeshDrawToEnd},
                 {"eraseMesh", eraseMesh},
                 {"loadMaterial", loadMaterial},
                 {"setMaterialTable", setMaterialTable},
                 {"setMaterialVisible", setMaterialVisible},
                 {"getMaterialVisible", getMaterialVisible},
                 {"setMaterialDiffuseColor", setMaterialDiffuseColor},
                 {"clearMaterial", clearMaterial},
                 {"remake", remake},
                 {"setDiffuseColor", setDiffuseColor},
                 {"setAnimationColorUV", setAnimationColorUV},
                 {"setAnimationBumpUV", setAnimationBumpUV},
                 {"getMeshNum", getMeshNum},
                 {"getMeshName", getMeshName},
                 {"getMeshVisible", getMeshVisible},
                 {"getMaterialNum", getMaterialNum},
                 {"getMaterialName", getMaterialName},
                 {"getModelName", getModelName},
                 {"move", move},
                 {"scale", scale},
                 {"rotate", rotate},
                 {"shake", shake},
                 {"randomShake", randomShake},
                 {"resetSpline", resetSpline},
                 {"setSpline", setSpline},
                 {"beginSpline", beginSpline},
                 {"setTimeScale", setTimeScale},
                 {"getMove", getMove},
                 {"getScale", getScale},
                 {"getRotate", getRotate},
                 {"isMoving", isMoving},
                 {"isScaling", isScaling},
                 {"isRotating", isRotating},
                 {"getMoveTimer", getMoveTimer},
                 {"getScaleTimer", getScaleTimer},
                 {"getRotateTimer", getRotateTimer},
                 {"getSplineTimer", getSplineTimer},
                 {"getShakeTimer", getShakeTimer},
                 {"setMoveTimer", setMoveTimer},
                 {"setScaleTimer", setScaleTimer},
                 {"setRotateTimer", setRotateTimer},
                 {"setSplineTimer", setSplineTimer},
                 {"setShakeTimer", setShakeTimer}};
    return c;
}

ClassNatives pointLightNatives() {
    ClassNatives c;
    c.make = makePointLight;
    c.methods = {{"setPriority", setPriorityT<PointLightObject>},
                 {"getPriority", getPriorityT<PointLightObject>},
                 {"setErase", setEraseT<PointLightObject>},
                 {"getErase", getEraseT<PointLightObject>},
                 {"create", lightCreate},
                 {"move", lightMove},
                 {"rotate", lightRotate},
                 {"setColor", lightSetColor},
                 {"setPower", lightSetPower},
                 {"setTimeScale", lightSetTimeScale},
                 {"setEnable", lightSetEnable},
                 {"setSize", lightSetSize},
                 {"setNearAttenuation", lightSetNear},
                 {"setFarAttenuation", lightSetFar},
                 {"resetSpline", lightResetSpline},
                 {"setSpline", lightSetSpline},
                 {"beginSpline", lightBeginSpline},
                 {"isMoving", lightIsMoving},
                 {"isRotating", lightIsRotating},
                 {"getEnable", lightGetEnable},
                 {"getMove", lightGetMove},
                 {"getSize", lightGetSize},
                 {"getColor", lightGetColor},
                 {"getPower", lightGetPower},
                 {"getNearAttenuation", lightGetNear},
                 {"getFarAttenuation", lightGetFar},
                 {"setRange", lightSetRange},
                 {"setLookAt", lightSetLookAt},
                 {"getLookAt", lightGetLookAt},
                 {"getRange", lightGetRange},
                 {"getRotate", lightGetRotate},
                 {"getMoveTimer", lightGetMoveTimer},
                 {"getRotateTimer", lightGetRotateTimer},
                 {"getColorTimer", lightGetColorTimer},
                 {"getPowerTimer", lightGetPowerTimer},
                 {"getSizeTimer", lightGetSizeTimer},
                 {"getRangeTimer", lightGetRangeTimer},
                 {"getSplineTimer", lightGetSplineTimer},
                 {"setMoveTimer", lightSetMoveTimer},
                 {"setRotateTimer", lightSetRotateTimer},
                 {"setColorTimer", lightSetColorTimer},
                 {"setPowerTimer", lightSetPowerTimer},
                 {"setSizeTimer", lightSetSizeTimer},
                 {"setRangeTimer", lightSetRangeTimer},
                 {"setSplineTimer", lightSetSplineTimer}};
    return c;
}

ClassNatives sprite3DNatives() {
    ClassNatives c;
    c.make = makeSprite3D;
    c.methods = {{"setPriority", setPriorityT<Sprite3DObject>},
                 {"getPriority", getPriorityT<Sprite3DObject>},
                 {"setErase", setEraseT<Sprite3DObject>},
                 {"getErase", getEraseT<Sprite3DObject>},
                 {"create", s3dCreate},
                 {"createMovie", s3dCreateMovie},
                 {"setBlendMode", s3dSetBlendMode},
                 {"setColor", s3dSetColor},
                 {"getColor", s3dGetColor},
                 {"move", s3dMove},
                 {"scale", s3dScale},
                 {"rotate", s3dRotate},
                 {"fade", s3dFade},
                 {"resetSpline", s3dResetSpline},
                 {"setSpline", s3dSetSpline},
                 {"beginSpline", s3dBeginSpline},
                 {"setTimeScale", s3dSetTimeScale},
                 {"play", s3dPlay},
                 {"stop", s3dStop},
                 {"pause", s3dPause},
                 {"onResume", s3dNothing},
                 {"setVolume", s3dSetVolume},
                 {"setVolumePower", s3dSetVolumePower},
                 {"setLoop", s3dSetLoop},
                 {"seek", s3dNothing},
                 {"setCenter", s3dSetCenter},
                 {"setPivot", s3dSetPivot},
                 {"getSize", s3dGetSize},
                 {"getFade", s3dGetFade},
                 {"getMove", s3dGetMove},
                 {"getScale", s3dGetScale},
                 {"getRotate", s3dGetRotate},
                 {"getDurationTime", s3dZero},
                 {"getRemainTime", s3dZero},
                 {"getTotalTime", s3dZero},
                 {"getVolume", s3dGetVolume},
                 {"isFading", s3dIsFading},
                 {"isMoving", s3dIsMoving},
                 {"isScaling", s3dIsScaling},
                 {"isRotating", s3dIsRotating},
                 {"isPlaying", s3dIsPlaying},
                 {"isPaused", s3dIsPaused},
                 {"getFadeTimer", s3dGetFadeTimer},
                 {"getScaleTimer", s3dGetScaleTimer},
                 {"getRotateTimer", s3dGetRotateTimer},
                 {"getMoveTimer", s3dGetMoveTimer},
                 {"getColorTimer", s3dGetColorTimer},
                 {"getSplineTimer", s3dGetSplineTimer},
                 {"getVolumeTimer", s3dGetVolumeTimer},
                 {"setFadeTimer", s3dSetFadeTimer},
                 {"setScaleTimer", s3dSetScaleTimer},
                 {"setRotateTimer", s3dSetRotateTimer},
                 {"setMoveTimer", s3dSetMoveTimer},
                 {"setColorTimer", s3dSetColorTimer},
                 {"setSplineTimer", s3dSetSplineTimer},
                 {"setVolumeTimer", s3dSetVolumeTimer}};
    return c;
}

ClassNatives lineNatives() {
    ClassNatives c;
    c.make = makeLine;
    c.methods = {{"setPriority", setPriorityT<LineObject>},
                 {"getPriority", getPriorityT<LineObject>},
                 {"setErase", setEraseT<LineObject>},
                 {"getErase", getEraseT<LineObject>},
                 {"create", lineCreate},
                 {"fade", lineFade},
                 {"move", lineMove},
                 {"move3D", lineMove3D},
                 {"setBlendMode", lineSetBlendMode},
                 {"getFade", lineGetFade},
                 {"getMove", lineGetMove},
                 {"setColor", lineSetColor},
                 {"getColor", lineGetColor},
                 {"setTimeScale", lineSetTimeScale},
                 {"setSurface", lineSetSurface},
                 {"setCamera", lineSetCamera},
                 {"isFading", lineIsFading},
                 {"isMoving", lineIsMoving},
                 {"getFadeTimer", lineGetFadeTimer},
                 {"getMoveTimer", lineGetMoveTimer},
                 {"getColorTimer", lineGetColorTimer},
                 {"setFadeTimer", lineSetFadeTimer},
                 {"setMoveTimer", lineSetMoveTimer},
                 {"setColorTimer", lineSetColorTimer}};
    return c;
}

}  // namespace nyan::diesel
