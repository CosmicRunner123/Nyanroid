// Tokyo Necro's 3D objects (TokyoNecro_en.exe with its Mware.dll, D3D9): SQModel and
// SQModelCharacter (Diesel::CModel, vtable 0x5af3c4, at SQModel +0x368; its base Diesel::CModelBase,
// constructor 0x4f1bf0), SQPointLight (Diesel::CPointLight, vtable 0x5afd98, constructor 0x4f8a30),
// SQSprite3D (natives 0x49d4a0 ff.) and SQLine (Diesel::CLine, constructor 0x46c230; the same
// natives in every Diesel exe). Each draws at its place in the task's draw list (Mware's
// CSceneModelRenderObject / CSceneLinePrimitiveRenderObject sit in the render list as the sprites'
// objects do; the particles are drawn the same way), as one DrawItem::Kind::Model.
//
// Motions follow the exe's layers (Diesel::CModelMotionManager, 0x34 bytes, constructor 0x4faf90,
// in the std::map at CModel +0x218) over Mware's animation controller (CAnimationController,
// interface vtable 0x10175590, at CSceneModel +0x88) and frame hierarchy (CModelFrame, vtable
// 0x10174c34): each frame's local matrix is its TRNS until a motion samples it, the world matrix is
// local x parent's from the model's own world matrix down, and a cross-fade blends the pose
// snapshot taken when a layer changed motion into it.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>

#include "model_character.hpp"
#include "natives.hpp"
#include "natives_table.hpp"
#include "nyan/diesel/model.hpp"
#include "nyan/diesel/model_draw.hpp"
#include "nyan/diesel/model_shading.hpp"
#include "nyan/diesel/scene_order.hpp"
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
    // g_vLight (model_shading.hpp). Fitted: the light's distance (SQScene +0x5e0, a tween no
    // native moves and the constructor 0x4cf380 leaves as it finds it) is taken as positive.
    b.lightDirection = sceneLightVector(s.lightRotate);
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

// A .mtl's description as the draw uses it (Mware CSceneModel +0xbc; the Substance technique's
// parameters: model_shading.hpp).
void applyDesc(ModelSubsetDraw& s, const MaterialDesc& d) {
    s.texture = d.diffuseMap.enable ? normalizeSlashes(d.diffuseMap.file) : std::string();
    applySubstanceMaterial(s, d);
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

// A motion in the scene model's animation controller (one CAnimation and the controller's entry for
// it: the time at entry +0x4c).
struct MotionEntry {
    std::string name;                         // the CAnimation's name (+0x4c setter): the block's
    std::shared_ptr<const MotionFile> file;   // keeps `clip` alive
    const MotionClip* clip = nullptr;
    float time = 0.0f;                        // the controller entry's +0x4c
    float speed = 0.0f;                       // +0x48 (setMotionSpeed)
    float interval = 0.0f;                    // +0x4c, the speed the file gave (getOriginalMotionSpeed)
    float maxTime = 0.0f;                     // +0x44: the frame count x the interval
    bool loop = false;                        // +0x3c
    std::vector<int> frames;                  // the model frame each track drives (-1: none)
};

// A key at `t` (CAnimation +0x5c, 0x10040850, with the stream's index and weight from 0x100410e0):
// before the start the first matrix; then between key i-1 and key i, the first i with t < i x the
// interval, weighted w = (t_i - t) / (t_i - t_(i-1)) on key i-1; at or past the last key the last
// matrix (fitted: looping motions past the end blend last and first with weights not read; the last
// matrix is used).
std::array<float, 16> sampleTrack(const MotionTrack& tr, float t, float interval) {
    const size_t n = tr.keys.size();
    if (t <= 0.0f || n == 0) return tr.first;
    if (n < 2 || interval <= 0.0f) return tr.last;
    for (size_t i = 1; i < n; ++i) {
        float ti = static_cast<float>(i) * interval;
        if (t < ti) {
            float tp = static_cast<float>(i - 1) * interval;
            float w = (ti - t) / (ti - tp);
            std::array<float, 16> m{};
            for (int k = 0; k < 16; ++k) m[k] = tr.keys[i - 1][k] * w + tr.keys[i][k] * (1.0f - w);
            return m;
        }
    }
    return tr.last;
}

// One layer (CModelMotionManager): the motion now (+0x28, -1 none), its timer (+0x2c, ms), and the
// queue (+0x30: the position +0x20 and the entries {motion, duration (ms, < 0: until the motion is
// over), 0} at +0x24; a "LOOP" entry is motion -1 and sends the position back to the start).
struct MotionLayer {
    int current = -1;
    float timer = 0.0f;
    uint32_t pos = 0;
    std::vector<std::pair<int, int32_t>> queue;
};

// The frame time Mware's cross-fade steps by (the core's +0x30, 1000 / fps). Fitted: Tokyo Necro's
// 60 frames a second (the exe's own 16.666666 at 0x5b2d90).
constexpr float kCoreFrameMs = 1000.0f / 60.0f;

// The task object's lock, disused and hidable flags (TokyoNecro_en.exe: the natives 0x4964ee,
// 0x496505, 0x4964c5, 0x4964d7, 0x4964e4, 0x4964fb call vtable +0x84 / +0x88 / +0x8c / +0x90 /
// +0x64 / +0x68, which SQModel, SQModelCharacter, SQPointLight, SQSprite3D and SQLine share with
// SQSprite: 0x48c730 / 0x48c740 store and answer the task's +0x4c +0x20 (lock), 0x48c750 /
// 0x48c760 its +0x24 (disused), 0x48c7b0 / 0x48c7c0 the object's +0x54 (hidable). SQHoloMem's
// 0x51f91d ff. reach copies of the same code (0x504790, 0x5047a0, 0x5047e0); SQBone's 0x483efb ff.
// call +0x2c .. +0x38, 0x4816e0 .. 0x481710: its task's +0x28 +0x20 / +0x24). Nothing else reads
// them here, as for the sprites.
struct TaskFlags {
    int32_t lock = 0, disused = 0, hidable = 0;
};

struct ModelObject final : NativeObject, FrameTask, Drawable, TaskFlags {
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
    // The motions: the controller's entries, the exe's layers, the stop flag (CModel +0x22c).
    std::shared_ptr<const ModelFile> mainFile;  // the frame hierarchy (loadModel's file)
    std::vector<MotionEntry> motions;
    std::map<uint32_t, MotionLayer> layers;
    int32_t stopAllMotion = 0;
    // The pose: each frame's local matrix (+0x54), world (+0x254), blended world (+0x1d4) and the
    // snapshot the cross-fade starts from (+0x214); the cross-fade weight (the controller's +0x14).
    std::vector<std::array<float, 16>> local, combined, blended, snapshot;
    float blend = 0.0f;
    bool waitMotion = false;  // SQModel +0x394 (waitMotion)
    ModelCharacter chara;     // the morphs, and an SQModelCharacter's face (model_character.hpp)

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
    // CSceneObject<ISceneModel> (SQModel +0x36c, vtable 0x5ab674): valid once a model is loaded.
    bool sceneObject() const override { return true; }
    bool sceneValid() const override { return !parts.empty(); }

    // The step (0x4f2a40): the three tweens, then a running spline puts the position at its point,
    // then the shake.
    void update(ScriptHost::Impl& h) override {
        chara.update(h);
        scale.step(h.clock);
        rotate.step(h.clock);
        move.step(h.clock);
        if (spline.step(h.clock)) place(move, spline.point);
        if (shake && shake->shaking()) shake->update(h.clock);
        // 0x4ef0b0: the layers step by the frame's time (the frame speed in 60 Hz frames, times the
        // time scale) unless every motion is stopped; then the matrices (0x4ef170).
        float dt = h.clock.frameSpeed * (1000.0f / 60.0f) * timeScale;
        if (stopAllMotion == 0) {
            for (auto& [id, layer] : layers) stepLayer(layer, dt);
        }
        if (!parts.empty()) stepScrolls();
        buildPose();
    }

    // --- The texture animations (CModelTextureAnimationManager, CModel +0x220) ---
    // An entry (0x44 bytes): the map (0 the diffuse map: setAnimationColorUV, CModel +0x134; 1 the
    // normal map: setAnimationBumpUV, +0x138; 2 the specular map: +0x13c, which no native reaches),
    // the mesh and material names, the offset so far (+0x34) and the speed (+0x3c) a frame.
    struct TextureScroll {
        int32_t map = 0;
        std::string mesh, material;
        std::array<float, 2> offset{}, speed{};
    };
    std::vector<TextureScroll> scrolls;
    float scrollTimeScale = 1.0f;  // the manager's +0x24 (1 as made; setTimeScale)
    // 0x4fb740: the entry of the same map, mesh and material starts again from offset 0 at the new
    // speed (kept even at speed 0); else a speed other than (0, 0) adds an entry.
    void setScroll(int32_t map, const std::string& mesh, const std::string& material, std::array<float, 2> speed) {
        for (auto& e : scrolls) {
            if (e.map == map && e.mesh == mesh && e.material == material) {
                e.offset = {0.0f, 0.0f};
                e.speed = speed;
                return;
            }
        }
        if (speed[0] != 0.0f || speed[1] != 0.0f) scrolls.push_back({map, mesh, material, {0.0f, 0.0f}, speed});
    }
    // 0x4fb9f0 (the end of CModel's update 0x4ef0b0, once a model is loaded): each offset moves by its
    // speed x the time scale (a frame's, not the frame's time), then goes to the scene model's subsets
    // of that mesh and material (Mware CSceneModel +0x124 / +0x128 / +0x12c, 0x10070460 ..: the names
    // compared whole) as the map's texcoord offset (the subset's +0x100 / +0x108 / +0x110).
    void stepScrolls() {
        for (auto& e : scrolls) {
            e.offset[0] = e.offset[0] + e.speed[0] * scrollTimeScale;
            e.offset[1] = e.offset[1] + e.speed[1] * scrollTimeScale;
            for (auto& p : parts) {
                if (p.name != e.mesh) continue;
                for (auto& m : p.materials) {
                    if (m.name != e.material) continue;
                    auto& dst = e.map == 0 ? m.scene.uvOffset : e.map == 1 ? m.scene.normalUvOffset : m.scene.specularUvOffset;
                    dst = e.offset;
                }
            }
        }
    }

    // --- The motion controller (CAnimationController 0x10175590) ---
    int findMotion(const std::string& name) const {  // +0x14 (0x10041d30)
        for (size_t i = 0; i < motions.size(); ++i) {
            if (motions[i].name == name) return static_cast<int>(i);
        }
        return -1;
    }
    MotionEntry* motion(int idx) { return idx >= 0 && idx < static_cast<int>(motions.size()) ? &motions[static_cast<size_t>(idx)] : nullptr; }
    void resetMotion(int idx) {  // +0x1c: the time back to 0
        if (MotionEntry* m = motion(idx)) m->time = 0.0f;
    }
    bool motionOver(int idx) {  // +0x3c (CAnimation +0x84): past the last time, strictly
        MotionEntry* m = motion(idx);
        return m && m->time > m->maxTime;
    }
    // +0x38 (0x10042300): the cross-fade weight, the pose it fades from taken now.
    void setBlend(float b) {
        blend = b;
        if (blended.size() != local.size()) buildPose();
        snapshot = blended;
    }
    // +0x34 (0x10042030): the time on by interval x speed x dt / 1000; the frames the motion drives
    // set from it (identity where a track has no keys); a looping motion past its end back to 0; the
    // cross-fade weight down by 0.05 a core frame.
    void advanceMotion(int idx, float dtMs) {
        MotionEntry* m = motion(idx);
        if (!m) return;
        m->time += m->interval * (m->speed * (dtMs * 0.001f));
        for (size_t t = 0; t < m->clip->tracks.size() && t < m->frames.size(); ++t) {
            int f = m->frames[t];
            if (f < 0 || f >= static_cast<int>(local.size())) continue;
            local[static_cast<size_t>(f)] = sampleTrack(m->clip->tracks[t], m->time, m->interval);
        }
        if (m->loop && motionOver(idx)) resetMotion(idx);
        blend = std::max(0.0f, blend - dtMs * 0.05f / kCoreFrameMs);
    }

    // --- The layers (CModelMotionManager) ---
    // 0x4fb100: the layer's motion changed.
    void switchTo(MotionLayer& l, int idx) { l.current = idx; }
    // 0x4fb160: the queue emptied, the motion none.
    void clearLayer(MotionLayer& l) {
        l.queue.clear();
        l.pos = 0;
        switchTo(l, -1);
    }
    // 0x4fb1f0: at the queue's entry, the timer runs (a duration >= 0) until past the duration, or
    // (< 0) the motion runs until over; then the entry's motion starts from 0 with a full
    // cross-fade, the position moves on (to the start at a LOOP entry). The motion now advances.
    void stepLayer(MotionLayer& l, float dt) {
        if (!l.queue.empty() && l.pos < l.queue.size()) {
            const auto [idx, dur] = l.queue[l.pos];
            bool next;
            if (dur < 0) {
                next = motionOver(l.current);
            } else {
                l.timer += dt;
                next = l.timer > static_cast<float>(dur);
            }
            if (next) {
                switchTo(l, idx);
                l.timer = 0.0f;
                setBlend(1.0f);
                resetMotion(l.current);
                ++l.pos;
                if (l.pos < l.queue.size() && l.queue[l.pos].first == -1) l.pos = 0;
            }
        }
        if (l.current >= 0) advanceMotion(l.current, dt);
    }
    MotionLayer& layer(uint32_t id) { return layers[id]; }

    // --- The frame hierarchy ---
    void resetFrames() {  // CSceneModel +0x80 -> every frame's TRNS back (0x10039c80)
        local.clear();
        if (!mainFile) return;
        for (const auto& f : mainFile->frames) local.push_back(f.transform);
    }
    // 0x4ef170: the model's world matrix as the root's (0x1003a420), each frame's world local x
    // parent's (0x10039a00), then the blend (0x10039ce0): weight <= 0 the world, else snapshot x
    // weight + world x (1 - weight).
    void buildPose() {
        if (!mainFile) {
            combined.clear();
            blended.clear();
            return;
        }
        const auto& frames = mainFile->frames;
        if (local.size() != frames.size()) resetFrames();
        const auto w = world();
        combined.assign(frames.size(), w);
        for (size_t i = 0; i < frames.size(); ++i) {
            int p = frames[i].parent;
            combined[i] = mul(local[i], p >= 0 && p < static_cast<int>(i) ? combined[static_cast<size_t>(p)] : w);
        }
        // Parents listed after their children (not in Tokyo Necro's files): once more in order.
        for (size_t i = 0; i < frames.size(); ++i) {
            int p = frames[i].parent;
            if (p >= static_cast<int>(i)) combined[i] = mul(local[i], combined[static_cast<size_t>(p)]);
        }
        blended = combined;
        if (blend > 0.0f && snapshot.size() == combined.size()) {
            for (size_t i = 0; i < blended.size(); ++i) {
                for (int k = 0; k < 16; ++k) blended[i][k] = snapshot[i][k] * blend + combined[i][k] * (1.0f - blend);
            }
        }
    }
    int frameIndex(const std::string& name) const {
        if (!mainFile) return -1;
        for (size_t i = 0; i < mainFile->frames.size(); ++i) {
            if (mainFile->frames[i].name == name) return static_cast<int>(i);
        }
        return -1;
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
        chara.apply(h);
        if (parts.empty()) return;
        auto batch = std::make_shared<ModelBatch>();
        fillScene(h, *batch);
        const auto w = world();
        if (mainFile && blended.size() != mainFile->frames.size()) buildPose();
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
            if (p->file == mainFile && frame >= 0 && frame < static_cast<int>(blended.size())) {
                md.world = blended[static_cast<size_t>(frame)];
            } else {
                // Fitted: loadMesh's meshes hang from their own file's frames, unanimated.
                md.world = frame >= 0 ? mul(p->file->worldTransform(frame), w) : w;
            }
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
            if (md.subsets.empty()) continue;
            bool firstOfName = true;
            for (const auto& q : parts) {
                if (&q == p) break;
                if (q.name == p->name) firstOfName = false;
            }
            chara.deform(md, p->file.get(), p->mesh, p->name, firstOfName);
            batch->meshes.push_back(std::move(md));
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
NativeObject* makeModelCharacter(HSQUIRRELVM v) {
    auto* o = new ModelObject(&host(v), argString(v, 2));
    o->chara.character = true;
    return o;
}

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
    // Fitted: a new resource model has its own motions (Mware keeps them on the resource model).
    o->mainFile = f;
    o->motions.clear();
    o->layers.clear();
    o->blend = 0.0f;
    o->resetFrames();
    o->buildPose();
    o->chara.modelLoaded(host(v), f);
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
// +0xc8 (0x4ed6d0) hands the resource (+0x148) and the scene model (+0xa0) the diffuse description
// the .mtl's goes through: the colour (r, g, b, 1), so g_DiffuseColor_Color's alpha is 1 here, and the
// last argument in its +0x10 (g_DiffuseColor_HalfLambertEnabled, which the Substance pixel shader
// does not read).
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
// setAnimationColorUV(mesh, material, u, v) (0x490640 -> +0x134, 0x4eef10) and setAnimationBumpUV
// (0x490750 -> +0x138, 0x4eef30): the diffuse / normal map's scroll speed a frame (0x4fb740 with map
// 0 / 1); the update moves the offset (ModelObject::stepScrolls).
SQInteger setAnimationColorUV(HSQUIRRELVM v) {
    MODEL_SELF
    o->setScroll(0, argString(v, 2), argString(v, 3), {argFloat(v, 4), argFloat(v, 5)});
    return 0;
}
SQInteger setAnimationBumpUV(HSQUIRRELVM v) {
    MODEL_SELF
    o->setScroll(1, argString(v, 2), argString(v, 3), {argFloat(v, 4), argFloat(v, 5)});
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

// --- Motions (CModel vtable +0x98 .. +0x148; the natives 0x48fbf0 ff. and SQModelCharacter's
// 0x497290 ff. call the same slots) ---

std::shared_ptr<const MotionFile> loadMotionFile(ScriptHost::Impl& h, const std::string& path) {
    auto it = h.motionFiles.find(path);
    if (it != h.motionFiles.end()) return it->second;
    std::shared_ptr<const MotionFile> f;
    if (auto data = h.readFile(path)) {
        try {
            f = std::make_shared<const MotionFile>(parseMotion(*data));
        } catch (const std::exception& e) {
            h.log("motion: " + path + ": " + e.what());
        }
    }
    h.motionFiles[path] = f;
    return f;
}
// The name a path gives (0x4318e0 / 0x4ee7b0): no folders, no extension.
std::string motionKey(const std::string& path) {
    std::string n = path.substr(path.find_last_of('/') + 1);
    size_t dot = n.find('.');
    return dot == std::string::npos ? n : n.substr(0, dot);
}
// loadMotion(file) (+0x98, 0x4eb2b0): a name already known answers 0; else the resource model reads
// the file (+0x10) into the controller, -1 if it fails, and the names are listed again (0x4eafc0).
// Each block is one motion of its own name, its tracks bound to the frames of their names.
SQInteger loadMotion(HSQUIRRELVM v) {
    MODEL_SELF
    std::string path = normalizeSlashes(argString(v, 2));
    if (o->findMotion(motionKey(path)) >= 0) return pushInt(v, 0);
    if (!o->mainFile) return pushInt(v, -1);
    auto f = loadMotionFile(host(v), path);
    if (!f || f->clips.empty()) return pushInt(v, -1);
    for (const MotionClip& c : f->clips) {
        MotionEntry e;
        e.name = c.name;
        e.file = f;
        e.clip = &c;
        e.speed = static_cast<float>(c.fps);
        e.interval = e.speed;  // 0x10045170: +0x68 (the interval) set from +0x6c (the speed)
        e.maxTime = static_cast<float>(c.frameCount) * e.interval;
        e.loop = c.loop;
        for (const auto& t : c.tracks) e.frames.push_back(o->frameIndex(t.frame));
        int at = o->findMotion(c.name);
        if (at >= 0) {
            o->motions[static_cast<size_t>(at)] = std::move(e);
        } else {
            o->motions.push_back(std::move(e));
        }
    }
    return pushInt(v, 0);
}
// eraseMotion(name) (+0x9c -> the resource's +0x14, the controller's +0xc). Fitted: layers on that
// motion have none; those after it keep theirs.
SQInteger eraseMotion(HSQUIRRELVM v) {
    MODEL_SELF
    int idx = o->findMotion(argString(v, 2));
    if (idx < 0) return 0;
    o->motions.erase(o->motions.begin() + idx);
    auto fix = [&](int& m) {
        if (m == idx) m = -1;
        else if (m > idx) --m;
    };
    for (auto& [id, l] : o->layers) {
        fix(l.current);
        for (auto& e : l.queue) {
            if (e.first >= 0) fix(e.first);
        }
    }
    return 0;
}
// setMotionSpeed(name, speed: int) (+0xd4, 0x4edf60): the speed (+0x48) as a float; setMotionLoop
// (+0xd8, 0x4edfe0) the loop flag. Unknown names change nothing.
SQInteger setMotionSpeed(HSQUIRRELVM v) {
    MODEL_SELF
    if (MotionEntry* m = o->motion(o->findMotion(argString(v, 2)))) m->speed = static_cast<float>(argI(v, 3));
    return 0;
}
SQInteger setMotionLoop(HSQUIRRELVM v) {
    MODEL_SELF
    if (MotionEntry* m = o->motion(o->findMotion(argString(v, 2)))) m->loop = argI(v, 3) != 0;
    return 0;
}
// setLayerMotion(layer, name) (+0xec, 0x4ee1b0): only a known name. Layer 0 empties every layer
// and drops all but layer 0. The layer (made if new) then plays the motion alone from 0, with a full
// cross-fade unless its queue still had entries to run (then none).
void setLayerMotion(ModelObject* o, uint32_t id, const std::string& name) {
    int idx = o->findMotion(name);
    if (idx < 0) return;
    if (id == 0) {
        for (auto it = o->layers.begin(); it != o->layers.end();) {
            o->clearLayer(it->second);
            if (it->first != 0) it = o->layers.erase(it);
            else ++it;
        }
    }
    MotionLayer& l = o->layer(id);
    float b = 1.0f;
    if (l.queue.size() > 1 && l.queue.size() != l.pos) b = 0.0f;  // 0x4fb3e0: entries left
    o->clearLayer(l);
    o->switchTo(l, idx);
    l.timer = 0.0f;
    o->setBlend(b);
    o->resetMotion(l.current);
}
// addLayerMotion(layer, name, duration) (+0xf0, 0x4ee3d0): a known name, or "LOOP" (motion -1),
// queued on the layer (made if new) with its duration.
void addLayerMotion(ModelObject* o, uint32_t id, const std::string& name, int32_t dur) {
    int idx = o->findMotion(name);
    bool loop = name == "LOOP";
    if (idx < 0 && !loop) return;
    MotionLayer& l = o->layer(id);
    l.queue.emplace_back(loop ? -1 : idx, dur);
}
SQInteger nSetLayerMotion(HSQUIRRELVM v) {
    MODEL_SELF
    setLayerMotion(o, static_cast<uint32_t>(argI(v, 2)), argString(v, 3));
    return 0;
}
SQInteger nAddLayerMotion(HSQUIRRELVM v) {
    MODEL_SELF
    addLayerMotion(o, static_cast<uint32_t>(argI(v, 2)), argString(v, 3), argI(v, 4));
    return 0;
}
// setMotion(name) (+0xdc, 0x4ee050): every layer emptied, then layer 0's motion. addMotion(name,
// duration) (+0xe0) queues on layer 0.
SQInteger nSetMotion(HSQUIRRELVM v) {
    MODEL_SELF
    for (auto& [id, l] : o->layers) o->clearLayer(l);
    setLayerMotion(o, 0, argString(v, 2));
    return 0;
}
SQInteger nAddMotion(HSQUIRRELVM v) {
    MODEL_SELF
    addLayerMotion(o, 0, argString(v, 2), argI(v, 3));
    return 0;
}
// changeLayerActiveMotionFrameTime(layer, time, keepBlend) (+0xf4, 0x4ee570): the layer's motion at
// that time (+0x3c), the cross-fade dropped unless asked to keep it, the frames set from it
// (advance by 0) and the matrices made again; -1 with no such layer or motion.
SQInteger changeLayerActiveMotionFrameTime(HSQUIRRELVM v) {
    MODEL_SELF
    auto it = o->layers.find(static_cast<uint32_t>(argI(v, 2)));
    if (it == o->layers.end() || it->second.current < 0 || !o->motion(it->second.current)) return pushInt(v, -1);
    int idx = it->second.current;
    o->motion(idx)->time = argFloat(v, 3);
    if (argI(v, 4) == 0) o->setBlend(0.0f);
    o->advanceMotion(idx, 0.0f);
    o->buildPose();
    return pushInt(v, 0);
}
// setLayerActiveMotionIndex(layer, n) (+0xf8 -> 0x4fb340): the queue's position n; entry n - 1, if
// there is one, starts from 0 with a full cross-fade.
SQInteger setLayerActiveMotionIndex(HSQUIRRELVM v) {
    MODEL_SELF
    auto it = o->layers.find(static_cast<uint32_t>(argI(v, 2)));
    if (it == o->layers.end()) return 0;
    MotionLayer& l = it->second;
    int32_t n = argI(v, 3);
    l.pos = static_cast<uint32_t>(n);
    if (!l.queue.empty() && static_cast<uint32_t>(n) - 1u < l.queue.size()) {
        o->switchTo(l, l.queue[static_cast<uint32_t>(n) - 1u].first);
        l.timer = 0.0f;
        o->setBlend(1.0f);
        o->resetMotion(l.current);
    }
    return 0;
}
// setLayerActiveMotionTimer(layer, ms) (+0x104, 0x4ef650) / getLayerActiveMotionTimer (+0x100,
// 0x4ef5f0: 0 with no such layer) / getLayerActiveMotionIndex (+0xfc, 0x4ee6c0: the queue position).
SQInteger setLayerActiveMotionTimer(HSQUIRRELVM v) {
    MODEL_SELF
    auto it = o->layers.find(static_cast<uint32_t>(argI(v, 2)));
    if (it != o->layers.end()) it->second.timer = argFloat(v, 3);
    return 0;
}
SQInteger getLayerActiveMotionTimer(HSQUIRRELVM v) {
    MODEL_SELF
    auto it = o->layers.find(static_cast<uint32_t>(argI(v, 2)));
    return pushFloat(v, it == o->layers.end() ? 0.0f : it->second.timer);
}
SQInteger getLayerActiveMotionIndex(HSQUIRRELVM v) {
    MODEL_SELF
    auto it = o->layers.find(static_cast<uint32_t>(argI(v, 2)));
    return pushInt(v, it == o->layers.end() ? 0 : static_cast<SQInteger>(it->second.pos));
}
// getLayerActiveMotionFrameTime(layer) (0x491270). Fitted (not traced): the layer's motion's time,
// 0 without one.
SQInteger getLayerActiveMotionFrameTime(HSQUIRRELVM v) {
    MODEL_SELF
    auto it = o->layers.find(static_cast<uint32_t>(argI(v, 2)));
    MotionEntry* m = it == o->layers.end() ? nullptr : o->motion(it->second.current);
    return pushFloat(v, m ? m->time : 0.0f);
}
// setStopAllMotion(flag) (+0xe4, 0x4ee140): the layers stop stepping while set.
SQInteger setStopAllMotion(HSQUIRRELVM v) {
    MODEL_SELF
    o->stopAllMotion = argI(v, 2);
    return 0;
}
// waitMotion (0x48fdf0): SQModel +0x394 set.
SQInteger waitMotion(HSQUIRRELVM v) {
    MODEL_SELF
    o->waitMotion = true;
    return 0;
}
// switchMotion (0x48fe00 -> +0x108(0), 0x4ee720): the cross-fade dropped, every layer stepped by 0
// (a due queue entry starts), the matrices made again.
SQInteger switchMotion(HSQUIRRELVM v) {
    MODEL_SELF
    o->setBlend(0.0f);
    for (auto& [id, l] : o->layers) o->stepLayer(l, 0.0f);
    o->buildPose();
    return 0;
}
// resetPose (0x48fe20 -> +0x148, 0x4ef030): every layer emptied and dropped, every frame back to
// its TRNS (CSceneModel +0x80).
SQInteger resetPose(HSQUIRRELVM v) {
    MODEL_SELF
    for (auto& [id, l] : o->layers) o->clearLayer(l);
    o->layers.clear();
    o->resetFrames();
    o->buildPose();
    return 0;
}
// isMotionOver(layer) (+0x118, 0x4ee950): layer 0 every layer (all over: 1), else that one (none:
// 1). A layer without a motion is over; isRemainMotion(layer) (+0x11c, 0x4eea40): queue entries
// left (layer 0: on any layer).
SQInteger isMotionOver(HSQUIRRELVM v) {
    MODEL_SELF
    int32_t id = argI(v, 2);
    auto over = [&](const MotionLayer& l) { return l.current < 0 || o->motionOver(l.current); };
    if (id == 0) {
        for (const auto& [k, l] : o->layers) {
            if (!over(l)) return pushInt(v, 0);
        }
        return pushInt(v, 1);
    }
    auto it = o->layers.find(static_cast<uint32_t>(id));
    return pushInt(v, it == o->layers.end() || over(it->second) ? 1 : 0);
}
SQInteger isRemainMotion(HSQUIRRELVM v) {
    MODEL_SELF
    int32_t id = argI(v, 2);
    auto remain = [](const MotionLayer& l) { return !l.queue.empty() && l.pos < l.queue.size(); };
    if (id == 0) {
        for (const auto& [k, l] : o->layers) {
            if (remain(l)) return pushInt(v, 1);
        }
        return pushInt(v, 0);
    }
    auto it = o->layers.find(static_cast<uint32_t>(id));
    return pushInt(v, it != o->layers.end() && remain(it->second) ? 1 : 0);
}
// getMotionMaxFrameTimeByName (+0x110 -> the controller's +0x24) / getOriginalMotionSpeedByName
// (+0x114 -> +0x2c): 0 for an unknown name.
SQInteger getMotionMaxFrameTimeByName(HSQUIRRELVM v) {
    MODEL_SELF
    MotionEntry* m = o->motion(o->findMotion(argString(v, 2)));
    return pushFloat(v, m ? m->maxTime : 0.0f);
}
SQInteger getOriginalMotionSpeedByName(HSQUIRRELVM v) {
    MODEL_SELF
    MotionEntry* m = o->motion(o->findMotion(argString(v, 2)));
    return pushFloat(v, m ? m->interval : 0.0f);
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
    o->scrollTimeScale = s;  // 0x4ef2b0: the texture animations' +0x24 too
    o->timeScale = s;
    for (Tween* t : {&o->scale, &o->rotate, &o->move, &o->spline.t}) t->timeScale = s;
    if (o->shake) o->shake->setTimeScale(s);
    o->chara.setTimeScale(s);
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
#define TASK_FLAG(Set, Get, member)                                     \
    template <typename T>                                               \
    SQInteger Set(HSQUIRRELVM v) {                                      \
        T* o = self<T>(v);                                              \
        if (!o) return sq_throwerror(v, "not an instance");             \
        o->member = argI(v, 2);                                         \
        return 0;                                                       \
    }                                                                   \
    template <typename T>                                               \
    SQInteger Get(HSQUIRRELVM v) {                                      \
        T* o = self<T>(v);                                              \
        if (!o) return sq_throwerror(v, "not an instance");             \
        return pushInt(v, o->member);                                   \
    }
TASK_FLAG(setLockT, getLockT, lock)
TASK_FLAG(setDisusedT, getDisusedT, disused)
TASK_FLAG(setHidableT, getHidableT, hidable)
#undef TASK_FLAG

// =================================================================================================
// SQBone
// =================================================================================================

// SQBone (create 0x4d4950): a frame of a model task's scene model (CSceneModel +0x84 by name, kept
// at +0x2c), read through its blended world matrix (the frame interface's +0x10, 0x1003a3f0: main
// +0x1d4). Here the task and frame names, looked up at each call.
struct BoneObject final : NativeObject, TaskFlags {
    std::string task, frame;
    bool bound = false;
};
NativeObject* makeBone(HSQUIRRELVM) { return new BoneObject; }

#define BONE_SELF                         \
    BoneObject* o = self<BoneObject>(v);  \
    if (!o) return sq_throwerror(v, "SQBone: not an instance");

ModelObject* boneModel(HSQUIRRELVM v, const BoneObject& b) {
    return b.bound ? dynamic_cast<ModelObject*>(host(v).findTask(b.task)) : nullptr;
}
// The frame's blended world matrix as of the model's last rebuild (null: no such model or frame).
const std::array<float, 16>* boneMatrix(HSQUIRRELVM v, const BoneObject& b) {
    ModelObject* m = boneModel(v, b);
    if (!m) return nullptr;
    if (m->mainFile && m->blended.size() != m->mainFile->frames.size()) m->buildPose();
    int f = m->frameIndex(b.frame);
    return f >= 0 && f < static_cast<int>(m->blended.size()) ? &m->blended[static_cast<size_t>(f)] : nullptr;
}
// Matrix4x4::Dissolution's rotation: each upper row over its length.
std::array<float, 16> rotationOf(const std::array<float, 16>& m) {
    std::array<float, 16> r{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    for (int i = 0; i < 3; ++i) {
        float l = std::sqrt(m[i * 4] * m[i * 4] + m[i * 4 + 1] * m[i * 4 + 1] + m[i * 4 + 2] * m[i * 4 + 2]);
        for (int k = 0; k < 3; ++k) r[i * 4 + k] = l > 0.0f ? m[i * 4 + k] / l : 0.0f;
    }
    return r;
}
// (right x up) . front: negative for a mirrored frame.
float handedness(const std::array<float, 16>& r) {
    float cx = r[1] * r[6] - r[2] * r[5], cy = r[2] * r[4] - r[0] * r[6], cz = r[0] * r[5] - r[1] * r[4];
    return cx * r[8] + cy * r[9] + cz * r[10];
}
// create(model, frame) (0x4d4950): the model task of that name and its frame; 0, else -1.
SQInteger boneCreate(HSQUIRRELVM v) {
    BONE_SELF
    std::string task = argString(v, 2), frame = argString(v, 3);
    o->bound = false;
    if (task.empty()) return pushInt(v, -1);
    auto* m = dynamic_cast<ModelObject*>(host(v).findTask(task));
    if (!m || m->frameIndex(frame) < 0) return pushInt(v, -1);
    o->task = task;
    o->frame = frame;
    o->bound = true;
    return pushInt(v, 0);
}
// getPosition (0x4d4a40): SQMATH_RET the matrix's translation, w 0.
SQInteger boneGetPosition(HSQUIRRELVM v) {
    BONE_SELF
    const auto* m = boneMatrix(v, *o);
    if (m) host(v).setResult((*m)[12], (*m)[13], (*m)[14], 0.0f);
    else host(v).setResult(0.0f, 0.0f, 0.0f, 0.0f);
    return 0;
}
// getRotate (0x4d4b00): the rotation (Dissolution), its front row negated for a mirrored frame,
// then Euler angles in degrees (0x4319d0): x = asin(-m21); with |cos x| < 0.001 (0x5b2ca0),
// y = atan2(-m02, m00) and z = 0; else y = atan2(m20, m22) and z = asin(m01 / cos x), pi - z when
// m11 < 0.
SQInteger boneGetRotate(HSQUIRRELVM v) {
    BONE_SELF
    const auto* mp = boneMatrix(v, *o);
    if (!mp) {
        host(v).setResult(0.0f, 0.0f, 0.0f, 0.0f);
        return 0;
    }
    auto r = rotationOf(*mp);
    if (handedness(r) < 0.0f) {
        for (int k = 8; k < 11; ++k) r[k] = -r[k];
    }
    constexpr float kRadToDeg = 57.2957763671875f;  // 0x5b2dac
    float x = std::asin(std::clamp(-r[9], -1.0f, 1.0f));
    float c = std::cos(x);
    float y, z;
    if (std::fabs(c) < 0.001f) {
        y = std::atan2(-r[2], r[0]);
        z = 0.0f;
    } else {
        y = std::atan2(r[8], r[10]);
        z = std::asin(std::clamp(r[1] / c, -1.0f, 1.0f));
        if (r[5] < 0.0f) z = 3.14159274f - z;
    }
    host(v).setResult(x * kRadToDeg, y * kRadToDeg, z * kRadToDeg, 0.0f);
    return 0;
}
// getRight (0x4d4f00) / getUp (0x4d4e10): the rotation's first / second row.
SQInteger boneAxis(HSQUIRRELVM v, int row) {
    BONE_SELF
    const auto* mp = boneMatrix(v, *o);
    if (!mp) {
        host(v).setResult(0.0f, 0.0f, 0.0f, 0.0f);
        return 0;
    }
    const auto r = rotationOf(*mp);
    host(v).setResult(r[row * 4], r[row * 4 + 1], r[row * 4 + 2], 0.0f);
    return 0;
}
SQInteger boneGetRight(HSQUIRRELVM v) { return boneAxis(v, 0); }
SQInteger boneGetUp(HSQUIRRELVM v) { return boneAxis(v, 1); }
// getFront (0x4d4ff0): (0, 0, +-1), the sign the handedness's, through the whole matrix as a point
// (TransformCoord), normalised.
SQInteger boneGetFront(HSQUIRRELVM v) {
    BONE_SELF
    const auto* mp = boneMatrix(v, *o);
    if (!mp) {
        host(v).setResult(0.0f, 0.0f, 0.0f, 0.0f);
        return 0;
    }
    const auto& m = *mp;
    float s = handedness(rotationOf(m)) >= 0.0f ? 1.0f : -1.0f;
    float w = s * m[11] + m[15];
    float p[3];
    for (int k = 0; k < 3; ++k) p[k] = (s * m[8 + k] + m[12 + k]) / (w != 0.0f ? w : 1.0f);
    float l = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
    if (l > 0.0f) {
        for (float& q : p) q /= l;
    }
    host(v).setResult(p[0], p[1], p[2], 0.0f);
    return 0;
}
// getChildNum (0x4d51f0: the frame's +0x30) / getChildName(i) (0x4d5200: "" past the end).
SQInteger boneGetChildNum(HSQUIRRELVM v) {
    BONE_SELF
    ModelObject* m = boneModel(v, *o);
    int f = m ? m->frameIndex(o->frame) : -1;
    return pushInt(v, f < 0 ? 0 : static_cast<SQInteger>(m->mainFile->frames[static_cast<size_t>(f)].children.size()));
}
SQInteger boneGetChildName(HSQUIRRELVM v) {
    BONE_SELF
    ModelObject* m = boneModel(v, *o);
    int f = m ? m->frameIndex(o->frame) : -1;
    int32_t i = argI(v, 2);
    if (f < 0) return pushString(v, "");
    const auto& ch = m->mainFile->frames[static_cast<size_t>(f)].children;
    if (i < 0 || i >= static_cast<int32_t>(ch.size())) return pushString(v, "");
    return pushString(v, m->mainFile->frames[static_cast<size_t>(ch[static_cast<size_t>(i)])].name);
}
// attachRigidBody(body, ...) (0x4d4d10): with a frame and a task of that name, the body's Bullet
// object handed to the frame (+0x50); 0, else -1. Fitted: no rigid body moves a frame here (no
// Tokyo Necro script makes one). detachRigidBody (0x4d4df0): nothing to undo here.
SQInteger boneAttachRigidBody(HSQUIRRELVM v) {
    BONE_SELF
    std::string name = argString(v, 2);
    if (!o->bound || name.empty() || !host(v).findTask(name)) return pushInt(v, -1);
    return pushInt(v, 0);
}
SQInteger boneNothing(HSQUIRRELVM) { return 0; }

// =================================================================================================
// SQHoloMem
// =================================================================================================

// Tokyo Necro's save / load cube menu (natives registered by 0x51fb10): a camera of its own
// (+0x370, set up by init 0x522040), its move (+0x3bc), rotate (+0x408) and light (+0x464 rotate,
// +0x4b0 move) tweens, and the cube grid (Diesel::CMemoryGrid, 0xd0 bytes, constructor 0x525ac0, at
// +0x37c): 1024 cube ids handed out from a free list in order (+0x5c, the used list +0x64), each
// cube (0x11c8 bytes, 0x52dee0) with its grid index (+0x1130), position (+0xd1c, the index x 143),
// scale (+0xc88) and rotate (+0xcd0) tweens and clickable flag (+0x1148).
//
// Fitted: the cubes, thumbnails, menu and electric currents are not drawn; the grid's own
// animations (shine, open, rainbow, lock, thumbnails, focus) are kept as asked, not run.
struct HoloCube {
    int32_t index[3]{};
    Tween position{3, 0.0f, 0.0f, 0.0f};
    Tween rotation{3, 0.0f, 0.0f, 0.0f};
    Tween scale{3, 1.0f, 1.0f, 1.0f};
    int32_t clickable = 0;
    int32_t locked = 0;
};

struct HoloMemObject final : NativeObject, FrameTask, Drawable, TaskFlags {
    ScriptHost::Impl* host;
    Tween cameraMove{3, 0.0f, 0.0f, 0.0f}, cameraRotate{3, 0.0f, 0.0f, 0.0f};
    Tween lightMove{3, 0.0f, 0.0f, 0.0f}, lightRotate{3, 0.0f, 0.0f, 0.0f};
    bool ready = false;              // init has made the grid
    std::vector<int32_t> freeIds;    // +0x5c
    std::vector<int32_t> usedIds;    // +0x64, in the order handed out
    std::map<int32_t, HoloCube> cubes;
    int32_t menuClickId = -1;        // the grid's +0x88
    int32_t menuDisabled = 0;        // the menu's +0x174
    int32_t mode = 0, stop = 0;      // +0x64c, +0x648

    HoloMemObject(ScriptHost::Impl* h, std::string n) : host(h) {
        taskName = std::move(n);
        created = h->clock.milliTime;
        h->addTask(this);
        h->addDrawable(this, 0, created);
    }
    ~HoloMemObject() override {
        host->removeTask(this);
        host->removeDrawable(this);
    }
    Drawable* drawable() override { return this; }
    void update(ScriptHost::Impl& h) override {
        for (Tween* t : {&cameraMove, &cameraRotate, &lightMove, &lightRotate}) t->step(h.clock);
        for (auto& [id, c] : cubes) {
            c.position.step(h.clock);
            c.rotation.step(h.clock);
            c.scale.step(h.clock);
        }
    }
    HoloCube* cube(int32_t id) {
        auto it = cubes.find(id);
        return it == cubes.end() ? nullptr : &it->second;
    }
    // The view (0x5288d0): from the rotation (Quaternion::RotationXYZ) the eye 1000 behind the
    // target (the move tween) and the up direction; LookAt. Fitted: the rotation in degrees.
    std::array<float, 16> view() const {
        Mat4 r = Mat4::rotationX(cameraRotate.now[0] * kDegToRad) * Mat4::rotationY(cameraRotate.now[1] * kDegToRad) *
                 Mat4::rotationZ(cameraRotate.now[2] * kDegToRad);
        auto tf = [&](float x, float y, float z) {
            return V3{x * r.at(0, 0) + y * r.at(1, 0) + z * r.at(2, 0), x * r.at(0, 1) + y * r.at(1, 1) + z * r.at(2, 1),
                      x * r.at(0, 2) + y * r.at(1, 2) + z * r.at(2, 2)};
        };
        V3 back = tf(0.0f, 0.0f, -1000.0f), up = tf(0.0f, 1.0f, 0.0f);
        const V3& at = cameraMove.now;
        V3 eye{at[0] + back[0], at[1] + back[1], at[2] + back[2]};
        return Mat4::lookAtLH(eye, at, up).m;
    }
};
NativeObject* makeHoloMem(HSQUIRRELVM v) { return new HoloMemObject(&host(v), argString(v, 2)); }

#define HOLO_SELF                                \
    HoloMemObject* o = self<HoloMemObject>(v);   \
    if (!o) return sq_throwerror(v, "SQHoloMem: not an instance");

void pushXYZ(HSQUIRRELVM v, float x, float y, float z, bool ints) {
    sq_newtable(v);
    const char* k[3] = {"x", "y", "z"};
    float c[3] = {x, y, z};
    for (int i = 0; i < 3; ++i) {
        sq_pushstring(v, k[i], -1);
        if (ints) sq_pushinteger(v, static_cast<SQInteger>(c[i]));
        else sq_pushfloat(v, c[i]);
        sq_newslot(v, -3, SQFalse);
    }
}
float tableNumber(HSQUIRRELVM v, SQInteger t, const char* key) {
    float f = 0.0f;
    sq_pushstring(v, key, -1);
    if (SQ_SUCCEEDED(sq_get(v, t < 0 ? t - 1 : t))) {
        SQFloat x = 0;
        if (sq_gettype(v, -1) == OT_INTEGER || sq_gettype(v, -1) == OT_FLOAT) {
            sq_getfloat(v, -1, &x);
            f = static_cast<float>(x);
        }
        sq_pop(v, 1);
    }
    return f;
}
int32_t holoCurve(int32_t c) { return static_cast<uint32_t>(c) < 0x3d ? c : 0; }

// init (0x522040): the camera target (0, 0, -1000) at +0x380, the tweens at 0, the light at
// (0, 0, -800), the camera's projection (the screen's size, 1 .. 8000) and the grid made.
SQInteger holoInit(HSQUIRRELVM v) {
    HOLO_SELF
    for (Tween* t : {&o->cameraMove, &o->cameraRotate, &o->lightMove, &o->lightRotate}) place(*t, {0.0f, 0.0f, 0.0f});
    o->cubes.clear();
    o->usedIds.clear();
    o->freeIds.clear();
    for (int32_t i = 0; i < 0x400; ++i) o->freeIds.push_back(i);  // 0x525ac0
    o->menuClickId = -1;
    o->ready = true;
    return pushInt(v, 0);
}
// finalize (0x522440): the grid released; 0.
SQInteger holoFinalize(HSQUIRRELVM v) {
    HOLO_SELF
    o->cubes.clear();
    o->usedIds.clear();
    o->freeIds.clear();
    o->ready = false;
    return pushInt(v, 0);
}
// rotateCamera / moveCamera / rotateLight / moveLight (x, y, z, time, curve) (0x520340, 0x520420,
// 0x520500, 0x5205b0): the tween (curve < 0x3d, else 0); the camera's view made again.
SQInteger holoTween(HSQUIRRELVM v, Tween HoloMemObject::*t) {
    HOLO_SELF
    (o->*t).moveTo(argV3(v, 2), argI(v, 5), holoCurve(argI(v, 6)));
    return 0;
}
SQInteger holoRotateCamera(HSQUIRRELVM v) { return holoTween(v, &HoloMemObject::cameraRotate); }
SQInteger holoMoveCamera(HSQUIRRELVM v) { return holoTween(v, &HoloMemObject::cameraMove); }
SQInteger holoRotateLight(HSQUIRRELVM v) { return holoTween(v, &HoloMemObject::lightRotate); }
SQInteger holoMoveLight(HSQUIRRELVM v) { return holoTween(v, &HoloMemObject::lightMove); }
// addCube(x, y, z, ...) (0x520910 -> 0x526a90): the next free id's cube at that grid index, placed
// at the index x 143 at once (0x5b2dc0); nothing once 1024 are out.
SQInteger holoAddCube(HSQUIRRELVM v) {
    HOLO_SELF
    if (o->freeIds.empty()) return 0;
    int32_t id = o->freeIds.front();
    o->freeIds.erase(o->freeIds.begin());
    o->usedIds.push_back(id);
    HoloCube c;
    for (int i = 0; i < 3; ++i) c.index[i] = argI(v, 2 + i);
    place(c.position, {c.index[0] * 143.0f, c.index[1] * 143.0f, c.index[2] * 143.0f});
    o->cubes[id] = c;
    return 0;
}
// deleteCube(id) (0x526ca0): a used id back on the free list.
SQInteger holoDeleteCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    auto it = std::find(o->usedIds.begin(), o->usedIds.end(), id);
    if (it == o->usedIds.end()) return 0;
    o->usedIds.erase(it);
    o->cubes.erase(id);
    o->freeIds.push_back(id);
    return 0;
}
// moveCube(id, x, y, z, time, curve) (0x527000): the position tween to the index x 143, the index
// kept.
SQInteger holoMoveCube(HSQUIRRELVM v) {
    HOLO_SELF
    HoloCube* c = o->cube(argI(v, 2));
    if (!c) return 0;
    for (int i = 0; i < 3; ++i) c->index[i] = argI(v, 3 + i);
    c->position.moveTo({c->index[0] * 143.0f, c->index[1] * 143.0f, c->index[2] * 143.0f}, argI(v, 6),
                       holoCurve(argI(v, 7)));
    return 0;
}
// scaleCube(id, scale, time, curve) (0x527160) / rotateCube(id, x, y, z, time, curve) (0x527230): a
// negative id every cube.
SQInteger holoScaleCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    float s = argFloat(v, 3);
    for (auto& [k, c] : o->cubes) {
        if (id < 0 || k == id) c.scale.moveTo({s, s, s}, argI(v, 4), argI(v, 5));
    }
    return 0;
}
SQInteger holoRotateCube(HSQUIRRELVM v) {
    HOLO_SELF
    int32_t id = argI(v, 2);
    for (auto& [k, c] : o->cubes) {
        if (id < 0 || k == id) c.rotation.moveTo(argV3(v, 3), argI(v, 6), holoCurve(argI(v, 7)));
    }
    return 0;
}
// getCubeIndex(id) (0x520b10): {x, y, z} the cube's grid index, null for no such cube.
SQInteger holoGetCubeIndex(HSQUIRRELVM v) {
    HOLO_SELF
    HoloCube* c = o->cube(argI(v, 2));
    if (!c) {
        sq_pushnull(v);
        return 1;
    }
    pushXYZ(v, static_cast<float>(c->index[0]), static_cast<float>(c->index[1]), static_cast<float>(c->index[2]), true);
    return 1;
}
// setCubeClickable(id, on) (0x520c60, +0x1148) / getCubeClickable(id) (0x520ca0: 0 for no cube).
SQInteger holoSetCubeClickable(HSQUIRRELVM v) {
    HOLO_SELF
    if (HoloCube* c = o->cube(argI(v, 2))) c->clickable = argI(v, 3);
    return 0;
}
SQInteger holoGetCubeClickable(HSQUIRRELVM v) {
    HOLO_SELF
    HoloCube* c = o->cube(argI(v, 2));
    return pushInt(v, c ? c->clickable : 0);
}
// setCubeLock(id, ...) (0x521ee0 -> 0x52f910) / eraseCubeLock (0x521f20 -> 0x52fe60): kept.
SQInteger holoSetCubeLock(HSQUIRRELVM v) {
    HOLO_SELF
    if (HoloCube* c = o->cube(argI(v, 2))) c->locked = 1;
    return 0;
}
SQInteger holoEraseCubeLock(HSQUIRRELVM v) {
    HOLO_SELF
    if (HoloCube* c = o->cube(argI(v, 2))) c->locked = 0;
    return 0;
}
// getUsingCubeID (0x521ff0): an array of the used ids in the order handed out.
SQInteger holoGetUsingCubeID(HSQUIRRELVM v) {
    HOLO_SELF
    sq_newarray(v, 0);
    for (int32_t id : o->usedIds) {
        sq_pushinteger(v, id);
        sq_arrayappend(v, -2);
    }
    return 1;
}
// getCubePosition(id, corner) (0x521380 -> 0x5285f0): the cube's point 65 in front of it (a corner
// 0 .. 3 moved +-32.5), turned by its rotation (RotationZXY), through the view and on to the screen
// (half the width right, half the height down); {x, y, z}, null for no such cube.
SQInteger holoGetCubePosition(HSQUIRRELVM v) {
    HOLO_SELF
    HoloCube* c = o->cube(argI(v, 2));
    if (!c) {
        sq_pushnull(v);
        return 1;
    }
    int32_t corner = argI(v, 3);
    V3 p{0.0f, 0.0f, -65.0f};
    static const float kCorner[4][2] = {{-32.5f, 32.5f}, {32.5f, 32.5f}, {-32.5f, -32.5f}, {32.5f, -32.5f}};
    if (corner >= 0 && corner < 4) {
        p[0] += kCorner[corner][0];
        p[1] += kCorner[corner][1];
    }
    Mat4 r = Mat4::rotationZXY(c->rotation.now[0] * kDegToRad, c->rotation.now[1] * kDegToRad, c->rotation.now[2] * kDegToRad);
    V3 q{p[0] * r.at(0, 0) + p[1] * r.at(1, 0) + p[2] * r.at(2, 0) + c->position.now[0],
         p[0] * r.at(0, 1) + p[1] * r.at(1, 1) + p[2] * r.at(2, 1) + c->position.now[1],
         p[0] * r.at(0, 2) + p[1] * r.at(1, 2) + p[2] * r.at(2, 2) + c->position.now[2]};
    const auto m = o->view();
    float x = q[0] * m[0] + q[1] * m[4] + q[2] * m[8] + m[12];
    float y = q[0] * m[1] + q[1] * m[5] + q[2] * m[9] + m[13];
    float z = q[0] * m[2] + q[1] * m[6] + q[2] * m[10] + m[14];
    float w2 = static_cast<float>(host(v).screenWidth() / 2), h2 = static_cast<float>(host(v).screenHeight() / 2);
    pushXYZ(v, x + w2, -y + h2, z, false);  // fitted: the orthographic camera's unit a pixel
    return 1;
}
// getScrollDir (0x521490): the view's rotation applied to (0, 1, 0) taken off the screen's scale;
// getFrontDir (0x521610): to (0, 0, 1), normalised. {x, y, z}.
V3 viewDir(const std::array<float, 16>& m, V3 d) {
    return {d[0] * m[0] + d[1] * m[4] + d[2] * m[8], d[0] * m[1] + d[1] * m[5] + d[2] * m[9],
            d[0] * m[2] + d[1] * m[6] + d[2] * m[10]};
}
SQInteger holoGetScrollDir(HSQUIRRELVM v) {
    HOLO_SELF
    float h2 = static_cast<float>(host(v).screenHeight() / 2);
    V3 d = viewDir(o->view(), {0.0f, h2 != 0.0f ? -1.0f / h2 : 0.0f, 0.0f});
    pushXYZ(v, d[0], d[1], d[2], false);
    return 1;
}
SQInteger holoGetFrontDir(HSQUIRRELVM v) {
    HOLO_SELF
    V3 d = viewDir(o->view(), {0.0f, 0.0f, 1.0f});
    float l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l > 0.0f) {
        for (float& c : d) c /= l;
    }
    pushXYZ(v, d[0], d[1], d[2], false);
    return 1;
}
// calcCameraDir(rotation {x, y, z}) (0x521720): the two directions getScrollDir and getFrontDir
// give for a camera at that rotation; {scroll_dir, front}.
SQInteger holoCalcCameraDir(HSQUIRRELVM v) {
    HOLO_SELF
    // Fitted: the rotation's up and front directions (Mware's LookAt and inverse not followed).
    float rx = 0, ry = 0, rz = 0;
    if (sq_gettype(v, 2) == OT_TABLE) {
        rx = tableNumber(v, 2, "x");
        ry = tableNumber(v, 2, "y");
        rz = tableNumber(v, 2, "z");
    }
    Mat4 r = Mat4::rotationX(rx * kDegToRad) * Mat4::rotationY(ry * kDegToRad) * Mat4::rotationZ(rz * kDegToRad);
    auto tf = [&](V3 d) {
        return V3{d[0] * r.at(0, 0) + d[1] * r.at(1, 0) + d[2] * r.at(2, 0), d[0] * r.at(0, 1) + d[1] * r.at(1, 1) + d[2] * r.at(2, 1),
                  d[0] * r.at(0, 2) + d[1] * r.at(1, 2) + d[2] * r.at(2, 2)};
    };
    V3 front = tf({0.0f, 0.0f, 1.0f}), up = tf({0.0f, 1.0f, 0.0f});
    sq_newtable(v);
    sq_pushstring(v, "scroll_dir", -1);
    pushXYZ(v, up[0], up[1], up[2], false);
    sq_newslot(v, -3, SQFalse);
    sq_pushstring(v, "front", -1);
    pushXYZ(v, front[0], front[1], front[2], false);
    sq_newslot(v, -3, SQFalse);
    return 1;
}
// mouseHitCheck (0x521140 -> 0x528ab0): the pointer's line into the scene against each cube's box;
// the nearest clickable cube hit is chosen (0x529eb0). Fitted: the box is the cube's position
// +-32.5 (its model's size not read), the line runs straight into the screen from the pointer, and
// the choice answers the cube's id (-1 none).
SQInteger holoMouseHitCheck(HSQUIRRELVM v) {
    HOLO_SELF
    auto& h = host(v);
    float mx = static_cast<float>(h.input.mouse.x() - h.screenWidth() / 2);
    float my = static_cast<float>(h.screenHeight() / 2 - h.input.mouse.y());
    const auto m = o->view();
    int32_t best = -1;
    float bestZ = 3.4028235e38f;
    for (int32_t id : o->usedIds) {
        HoloCube* c = o->cube(id);
        if (!c || !c->clickable) continue;
        const V3& p = c->position.now;
        float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
        float y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
        float z = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
        float s = 32.5f * c->scale.now[0];
        if (std::fabs(mx - x) <= s && std::fabs(my - y) <= s && z < bestZ) {
            bestZ = z;
            best = id;
        }
    }
    if (best >= 0) o->menuClickId = best;
    return pushInt(v, best);
}
// setMode (0x521e00, +0x64c) / setStop (0x522be0, +0x648).
SQInteger holoSetMode(HSQUIRRELVM v) {
    HOLO_SELF
    o->mode = argI(v, 2);
    return 0;
}
SQInteger holoSetStop(HSQUIRRELVM v) {
    HOLO_SELF
    o->stop = argI(v, 2);
    return 0;
}
// The menu: hideMenu (0x521e40: the menu's index -1), enableMenu / disableMenu (0x521e70 / 0x521e90:
// the menu's +0x174), getMenuClickID (0x521eb0: the grid's +0x88), clearMenuClickID (0x521ec0: -1).
SQInteger holoHideMenu(HSQUIRRELVM v) {
    HOLO_SELF
    return 0;
}
SQInteger holoEnableMenu(HSQUIRRELVM v) {
    HOLO_SELF
    o->menuDisabled = 0;
    return 0;
}
SQInteger holoDisableMenu(HSQUIRRELVM v) {
    HOLO_SELF
    o->menuDisabled = 1;
    return 0;
}
SQInteger holoGetMenuClickID(HSQUIRRELVM v) {
    HOLO_SELF
    return pushInt(v, o->menuClickId);
}
SQInteger holoClearMenuClickID(HSQUIRRELVM v) {
    HOLO_SELF
    o->menuClickId = -1;
    return 0;
}
// The grid's own animations (showMenu 0x521e10, focusFace 0x520660, rotateThumb 0x5206b0,
// setThumbColor 0x520770, changeThumbStart / End 0x520840 / 0x5208d0, setCubeShineIn / Out
// 0x520c00 / 0x520c30, setCubeOpen 0x521330, setCubeRainbow 0x521f60, addElectricCurrent
// 0x520ce0). Fitted: kept, not drawn.
SQInteger holoNothing(HSQUIRRELVM v) {
    HOLO_SELF
    return 0;
}

// =================================================================================================
// SQPointLight
// =================================================================================================

// Diesel::CPointLight (constructor 0x4f8a30) and its Mware light (+0x50, the scene manager's +0x40):
// the tweens of position (+0x84), colour (+0xd0), power (+0x104), rotation (+0x148), range (+0x17c,
// 360) and size (+0x1a8), each with a flag (+0x220 ..) the natives set; the light the draw sees.
struct PointLightObject final : NativeObject, FrameTask, Drawable, TaskFlags {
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
    // SQPointLight's CSceneObject<IScenePointLight> (vtable 0x5aea00; valid once made, visible while
    // not erased, 0x491420) would start its list's scene render at its place (priority 0, from the
    // CRenderingTaskObject constructor 0x44c490), but that list is the task current when the light
    // was made (0x452390) and the lists of tasks are one list here. Fitted: a light starts no scene
    // render; it lights every scene drawn while listed (fillScene).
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
        if (rotated) light.rotation = rotate.now;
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
// +0x1c 2 and blend mode 1 (+0x18)): the position (+0x594), colour (+0x5e0), fade (+0x4b8), scale and rotation
// tweens, the centre (+0x690) and pivot (+0x69c), the picture's size (+0x688).
struct Sprite3DObject final : NativeObject, FrameTask, Drawable, TaskFlags {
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
    // The scene sprite's blend mode (scene object +0x18 -> CSceneSubset +0xd0, 0x10075fc0 /
    // 0x10076750): create hands 1 (and 2 to +0x1c, the subset's +0xcc).
    int32_t blendMode = 1;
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
    // CSceneObject<ISceneSprite> (+0x374, vtable 0x5abb68): valid once create made the sprite.
    bool sceneObject() const override { return true; }
    bool sceneValid() const override { return !picture.empty(); }
    void update(ScriptHost::Impl& h) override {
        for (Tween* t : {&move, &color, &fade, &scale, &rotate, &volume}) t->step(h.clock);
        if (spline.step(h.clock)) place(move, spline.point);
    }
    // The quad (Mware::CSprite3D +0x18, 0x10028f90): corners (-w/2, h/2), (w/2, h/2), (-w/2, -h/2),
    // (w/2, -h/2) of the picture's size, through the sprite's matrix (the exe hands the identity);
    // UVs of the source rectangle (0, 0, w, h) inset half a texel, ((x + 0.5) / W .. (x + w - 0.5) /
    // W, the texture's +0x14 taken as 1 / its size); one colour for all four. The scene object's
    // matrix (0x49cf40): Translation(-((centre - 0.5) x size + pivot)) x Scaling(scale) x
    // RotationZXY(rotate, degrees) x Translation(position). The colour (0x49d180): the colour tween
    // x 255 and the fade x 255 as bytes.
    void emit(ScriptHost::Impl& h, std::vector<DrawItem>& out) override {
        if (picture.empty() || width <= 0 || height <= 0) return;
        auto f = std::make_shared<ModelFile>();
        ModelMesh m;
        const float w = static_cast<float>(width), ht = static_cast<float>(height);
        const Sprite3DQuad q = sprite3DQuad(w, ht);
        for (int i = 0; i < 4; ++i) {
            m.positions.push_back({q.position[i][0], q.position[i][1], q.position[i][2]});
            m.uvs.push_back({q.uv[i][0], q.uv[i][1]});
        }
        m.normals = {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}, {0, 0, -1}};
        m.colors = {0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu};
        m.indices = {0, 1, 2, 2, 1, 3};
        f->meshes.push_back(std::move(m));
        auto batch = std::make_shared<ModelBatch>();
        fillScene(h, *batch);
        ModelMeshDraw md;
        md.file = f;
        const auto anchor = sprite3DAnchor(center, pivot, w, ht);
        Mat4 world = Mat4::translation(-anchor[0], -anchor[1], -anchor[2]) * Mat4::scaling(scale.now[0], scale.now[1], scale.now[2]) *
                     Mat4::rotationZXY(rotate.now[0] * kDegToRad, rotate.now[1] * kDegToRad, rotate.now[2] * kDegToRad) *
                     Mat4::translation(move.now[0], move.now[1], move.now[2]);
        md.world = world.m;
        ModelSubsetDraw s;
        s.indexCount = 6;
        s.texture = picture;
        s.diffuse = {sprite3DByte(color.now[0]), sprite3DByte(color.now[1]), sprite3DByte(color.now[2]), sprite3DByte(fade.now[0])};
        s.blendMode = blendMode;
        s.lit = false;
        // Fitted: the scene sprite's subset (CSceneSprite 0x10075c50) is drawn with depth test, no
        // depth writes, clamped addressing (its +0x24 / +0x28 settings, 0x10076700 / 0x1003af90, not
        // followed into the shader).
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
    o->blendMode = 1;
    return pushInt(v, 0);
}
// createMovie(x, y, z, file, ...) (0x49d760). Fitted: a movie in 3D is not drawn; answers -1.
SQInteger s3dCreateMovie(HSQUIRRELVM v) {
    S3D_SELF
    (void)o;
    return pushInt(v, -1);
}
SQInteger s3dSetBlendMode(HSQUIRRELVM v) {  // 0x49da90: the scene object's +0x18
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
struct LineObject final : NativeObject, FrameTask, Drawable, TaskFlags {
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
                 {"setLock", setLockT<ModelObject>},
                 {"getLock", getLockT<ModelObject>},
                 {"setDisused", setDisusedT<ModelObject>},
                 {"getDisused", getDisusedT<ModelObject>},
                 {"setHidable", setHidableT<ModelObject>},
                 {"getHidable", getHidableT<ModelObject>},
                 {"getPriority", getPriorityT<ModelObject>},
                 {"setErase", setEraseT<ModelObject>},
                 {"getErase", getEraseT<ModelObject>},
                 {"loadModel", loadModel},
                 {"loadEmotion", loadModel},
                 {"loadMesh", loadMesh},
                 {"loadMotion", loadMotion},
                 {"eraseMotion", eraseMotion},
                 {"setMotionSpeed", setMotionSpeed},
                 {"setMotionLoop", setMotionLoop},
                 {"setMotion", nSetMotion},
                 {"addMotion", nAddMotion},
                 {"setLayerMotion", nSetLayerMotion},
                 {"addLayerMotion", nAddLayerMotion},
                 {"changeLayerActiveMotionFrameTime", changeLayerActiveMotionFrameTime},
                 {"setLayerActiveMotionIndex", setLayerActiveMotionIndex},
                 {"setLayerActiveMotionTimer", setLayerActiveMotionTimer},
                 {"getLayerActiveMotionTimer", getLayerActiveMotionTimer},
                 {"getLayerActiveMotionIndex", getLayerActiveMotionIndex},
                 {"getLayerActiveMotionFrameTime", getLayerActiveMotionFrameTime},
                 {"setStopAllMotion", setStopAllMotion},
                 {"waitMotion", waitMotion},
                 {"switchMotion", switchMotion},
                 {"resetPose", resetPose},
                 {"isMotionOver", isMotionOver},
                 {"isRemainMotion", isRemainMotion},
                 {"getMotionMaxFrameTimeByName", getMotionMaxFrameTimeByName},
                 {"getOriginalMotionSpeedByName", getOriginalMotionSpeedByName},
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
    addCharacterNatives(c, "SQModel");
    return c;
}

ModelCharacter* modelCharacterOf(HSQUIRRELVM v) {
    ModelObject* o = self<ModelObject>(v);
    return o ? &o->chara : nullptr;
}

// SQModelCharacter's natives: SQModel's less those its registration lacks (TokyoNecro_en.exe binds
// setMaterialTable, setMaterialTexture, setMaterialSampler, setMorph, setMorphWeight and link for
// SQModel only, so on SQModelCharacter they are script errors: "the index does not exist").
ClassNatives modelCharacterNatives() {
    ClassNatives c = modelNatives();
    const NativeName* listed = nullptr;
    for (const NativeClass* k = kNativeClasses; k->name[0] && !listed; ++k) {
        if (std::strcmp(k->name, "SQModelCharacter") == 0) listed = k->methods;
    }
    std::vector<NativeImpl> kept;
    for (const auto& m : c.methods) {
        bool in = false;
        for (const NativeName* n = listed; n && n->name[0] && !in; ++n) in = std::strcmp(m.name, n->name) == 0;
        if (in) kept.push_back(m);
    }
    c.methods = std::move(kept);
    addCharacterNatives(c, "SQModelCharacter");
    c.make = makeModelCharacter;
    return c;
}

ClassNatives pointLightNatives() {
    ClassNatives c;
    c.make = makePointLight;
    c.methods = {{"setPriority", setPriorityT<PointLightObject>},
                 {"setLock", setLockT<PointLightObject>},
                 {"getLock", getLockT<PointLightObject>},
                 {"setDisused", setDisusedT<PointLightObject>},
                 {"getDisused", getDisusedT<PointLightObject>},
                 {"setHidable", setHidableT<PointLightObject>},
                 {"getHidable", getHidableT<PointLightObject>},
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
                 {"setLock", setLockT<Sprite3DObject>},
                 {"getLock", getLockT<Sprite3DObject>},
                 {"setDisused", setDisusedT<Sprite3DObject>},
                 {"getDisused", getDisusedT<Sprite3DObject>},
                 {"setHidable", setHidableT<Sprite3DObject>},
                 {"getHidable", getHidableT<Sprite3DObject>},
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

ClassNatives boneNatives() {
    ClassNatives c;
    c.make = makeBone;
    c.methods = {{"create", boneCreate},
                 {"setLock", setLockT<BoneObject>},
                 {"getLock", getLockT<BoneObject>},
                 {"setDisused", setDisusedT<BoneObject>},
                 {"getDisused", getDisusedT<BoneObject>},
                 {"getPosition", boneGetPosition},
                 {"getRotate", boneGetRotate},
                 {"attachRigidBody", boneAttachRigidBody},
                 {"detachRigidBody", boneNothing},
                 {"getChildNum", boneGetChildNum},
                 {"getChildName", boneGetChildName},
                 {"getUp", boneGetUp},
                 {"getRight", boneGetRight},
                 {"getFront", boneGetFront}};
    return c;
}

ClassNatives holoMemNatives() {
    ClassNatives c;
    c.make = makeHoloMem;
    c.methods = {{"setPriority", setPriorityT<HoloMemObject>},
                 {"setLock", setLockT<HoloMemObject>},
                 {"getLock", getLockT<HoloMemObject>},
                 {"setDisused", setDisusedT<HoloMemObject>},
                 {"getDisused", getDisusedT<HoloMemObject>},
                 {"setHidable", setHidableT<HoloMemObject>},
                 {"getHidable", getHidableT<HoloMemObject>},
                 {"getPriority", getPriorityT<HoloMemObject>},
                 {"setErase", setEraseT<HoloMemObject>},
                 {"getErase", getEraseT<HoloMemObject>},
                 {"init", holoInit},
                 {"finalize", holoFinalize},
                 {"rotateCamera", holoRotateCamera},
                 {"rotateLight", holoRotateLight},
                 {"moveCamera", holoMoveCamera},
                 {"moveLight", holoMoveLight},
                 {"focusFace", holoNothing},
                 {"rotateThumb", holoNothing},
                 {"setThumbColor", holoNothing},
                 {"changeThumbStart", holoNothing},
                 {"changeThumbEnd", holoNothing},
                 {"addCube", holoAddCube},
                 {"deleteCube", holoDeleteCube},
                 {"moveCube", holoMoveCube},
                 {"scaleCube", holoScaleCube},
                 {"rotateCube", holoRotateCube},
                 {"getCubeIndex", holoGetCubeIndex},
                 {"addElectricCurrent", holoNothing},
                 {"mouseHitCheck", holoMouseHitCheck},
                 {"setCubeClickable", holoSetCubeClickable},
                 {"getCubeClickable", holoGetCubeClickable},
                 {"getCubePosition", holoGetCubePosition},
                 {"showMenu", holoNothing},
                 {"hideMenu", holoHideMenu},
                 {"enableMenu", holoEnableMenu},
                 {"disableMenu", holoDisableMenu},
                 {"getMenuClickID", holoGetMenuClickID},
                 {"clearMenuClickID", holoClearMenuClickID},
                 {"setCubeLock", holoSetCubeLock},
                 {"eraseCubeLock", holoEraseCubeLock},
                 {"setCubeRainbow", holoNothing},
                 {"setCubeShineIn", holoNothing},
                 {"setCubeShineOut", holoNothing},
                 {"getUsingCubeID", holoGetUsingCubeID},
                 {"calcCameraDir", holoCalcCameraDir},
                 {"getScrollDir", holoGetScrollDir},
                 {"getFrontDir", holoGetFrontDir},
                 {"setCubeOpen", holoNothing},
                 {"setMode", holoSetMode},
                 {"setStop", holoSetStop}};
    return c;
}

ClassNatives lineNatives() {
    ClassNatives c;
    c.make = makeLine;
    c.methods = {{"setPriority", setPriorityT<LineObject>},
                 {"setLock", setLockT<LineObject>},
                 {"getLock", getLockT<LineObject>},
                 {"setDisused", setDisusedT<LineObject>},
                 {"getDisused", getDisusedT<LineObject>},
                 {"setHidable", setHidableT<LineObject>},
                 {"getHidable", getHidableT<LineObject>},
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
