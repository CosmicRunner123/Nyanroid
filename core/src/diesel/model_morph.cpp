// Mware's morphs (Mware.dll) and Diesel::CModel's morph map (TokyoNecro_en.exe), for SQModel and
// SQModelCharacter (model_character.hpp).
//
// Mware does the blend in its vertex shaders (the vs_2_0 programs that take g_MorphingWeight,
// e.g. the one at file offset 0x1b5e3c, and their preshader): with S[0] the mesh's position and
// S[1..3] its POSITION1..3 streams, the position is lerp(S[g_MorphID_Src], S[g_MorphID_Dst], w)
// when 0 < w, else S[0]; the normal is the mesh's own (slot 0 replaces it). The draw (0x1006bb40)
// sets the weight and the two slots from the mesh instance (+0xec, +0xf0, +0xf4) when the weight is
// above 0. Here the same blend is done on the CPU and handed to the renderer as the draw's vertices.

#include <algorithm>
#include <cmath>

#include "model_character.hpp"
#include "nyan/diesel/morph.hpp"
#include "natives.hpp"
#include "nyan/diesel/random.hpp"

namespace nyan::diesel {

namespace {

// The morph model (IModel +0x18, 0x100330b0: a model of its own, loaded from the file). Fitted:
// read through the host's model cache, as loadModel's files are.
std::shared_ptr<const ModelFile> morphFile(ScriptHost::Impl& h, const std::string& path) {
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

// The resource model's first mesh of the name (IModel +0x68), or -1.
int resourceMesh(const ModelFile* f, const std::string& name) {
    if (!f) return -1;
    for (size_t i = 0; i < f->meshes.size(); ++i) {
        if (f->meshes[i].name == name) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace

MorphPositions blendMorph(const MorphPositions& base, const MorphPositions& src, const MorphPositions& dst, float w) {
    if (!(0.0f < w)) return base;
    MorphPositions out(base.size());
    for (size_t i = 0; i < base.size(); ++i) {
        const auto& p = i < src.size() ? src[i] : base[i];
        const auto& q = i < dst.size() ? dst[i] : base[i];
        for (size_t k = 0; k < 3; ++k) out[i][k] = p[k] + w * (q[k] - p[k]);
    }
    return out;
}

float lipLevel(const int16_t* pcm, int frames, int channels) {
    if (frames <= 0 || channels <= 0) return 0.0f;
    float sum = 0.0f;
    for (int c = 0; c < channels; ++c) {
        float sq = 0.0f;
        for (int i = 0; i < frames; ++i) {
            float x = static_cast<float>(pcm[static_cast<size_t>(i) * static_cast<size_t>(channels) + static_cast<size_t>(c)]) *
                      (1.0f / 32768.0f);
            sq += x * x;
        }
        float rms = std::sqrt((1.0f / static_cast<float>(frames)) * sq);
        sum += rms == 0.0f ? -96.0f : 20.0f * std::log10(rms);
    }
    float level = sum / static_cast<float>(channels) * 0.00862069f + 0.82758623f;
    return std::clamp(level, 0.0f, 1.0f);
}

// CModelCharacter's loadModel / loadEmotion (0x4f49d0 / 0x4f4940): CModel's load, then, if it
// loaded, a new CModelFace (0x4fece0). Mware's new resource and scene models start with no morphs
// and no blends. Fitted: Mware's resource manager may hand back a model it already holds, with the
// morphs it was given; here each object's morphs are its own.
void ModelCharacter::modelLoaded(ScriptHost::Impl& h, std::shared_ptr<const ModelFile> f) {
    resource = std::move(f);
    meshMorphs.clear();
    scene.clear();
    if (!resource || !character) return;
    // CModelFace's constructor (0x4fece0): the blink waits 0, 300, .., 5700 ms; the blink starts
    // now with a wait drawn by a CRandom seeded with the clock (GetInt(0, 19)).
    face = std::make_unique<ModelFace>();
    for (int i = 0; i < 20; ++i) face->waits[static_cast<size_t>(i)] = i * 300;
    face->blinkStart = h.clock.milliTime;
    MwareRandom r(static_cast<int32_t>(face->blinkStart));
    face->blinkWait = face->waits[static_cast<size_t>(r.nextInt(0, 19))];
}

// loadMorph(mesh, file) (SQ 0x497320 -> 0x48ee40 -> CModel +0xa4, 0x4eb470): -1 without a model;
// else IModel +0x18 (0x100330b0) with type 1: -2 if the model has no mesh of the name, -3 if the
// file does not load; each of the file's meshes with the target's vertex count is added as a morph
// named by its mesh (CMesh +0x130, 0x1003c7c0, which also makes the POSITION1 stream); 0.
int32_t ModelCharacter::loadMorph(ScriptHost::Impl& h, const std::string& mesh, const std::string& file) {
    if (!resource) return -1;
    int target = resourceMesh(resource.get(), mesh);
    if (target < 0) return -2;
    auto f = morphFile(h, normalizeSlashes(file));
    if (!f) return -3;
    MeshMorphs& m = meshMorphs[static_cast<uint32_t>(target)];
    const size_t count = resource->meshes[static_cast<size_t>(target)].positions.size();
    for (uint32_t i = 0; i < f->meshes.size(); ++i) {
        if (f->meshes[i].positions.size() != count) continue;  // -2, not looked at
        m.targets.push_back({f->meshes[i].name, f, i});
        m.hasStream1 = true;
    }
    return 0;
}

// loadMorphList(file) (0x497330 -> 0x48ef40 -> CModel +0xa8, 0x4eb4f0): the CSV file's rows {mesh,
// morph file}; -1 if it does not load, a row has other than two fields or a loadMorph fails (the
// rows before it stay loaded); else 0.
int32_t ModelCharacter::loadMorphList(ScriptHost::Impl& h, const std::string& file) {
    auto data = h.readFile(normalizeSlashes(file));
    if (!data) return -1;
    auto rows = parseCsvList(*data);
    if (rows.empty()) return -1;
    for (const auto& row : rows) {
        if (row.size() != 2) return -1;
        if (loadMorph(h, row[0], row[1]) < 0) return -1;
    }
    return 0;
}

// eraseMorph(mesh, name) (0x497350 -> CModel +0xac, 0x4eb830 -> IModel +0x1c, 0x10033210): -2
// without the mesh; else every morph of the name goes (CMesh +0x134, 0x1003ca80). Slots already
// filled keep their copy.
int32_t ModelCharacter::eraseMorph(const std::string& mesh, const std::string& name) {
    int target = resourceMesh(resource.get(), mesh);
    if (target < 0) return -2;
    auto& t = meshMorphs[static_cast<uint32_t>(target)].targets;
    std::erase_if(t, [&](const MorphTarget& m) { return m.name == name; });
    return 0;
}

// clearMorph(mesh) (0x497360 -> CModel +0xb4, 0x4eb860 -> IModel +0x20, 0x100332e0): -2 without
// the mesh, else its morphs all go (CMesh +0x138, 0x1003cb50, which returns nothing: fitted 0).
int32_t ModelCharacter::clearMorph(const std::string& mesh) {
    int target = resourceMesh(resource.get(), mesh);
    if (target < 0) return -2;
    meshMorphs[static_cast<uint32_t>(target)].targets.clear();
    return 0;
}

// getMorphNum(mesh) (0x490f40 -> CSceneModel +0x30 -> CMorphingController +0xc, 0x10042490): the
// mesh's morph count (CMesh +0x11c), 0 without the mesh.
int32_t ModelCharacter::morphCount(const std::string& mesh) const {
    int target = resourceMesh(resource.get(), mesh);
    if (target < 0) return 0;
    auto it = meshMorphs.find(static_cast<uint32_t>(target));
    return it == meshMorphs.end() ? 0 : static_cast<int32_t>(it->second.targets.size());
}

// getMorphName(mesh, index) (0x498550 -> 0x490f60 -> +0x34 -> controller +0x10 -> CMesh +0x12c,
// 0x1003c710): the index's morph name, "" for an index out of range or no mesh.
std::string ModelCharacter::morphName(const std::string& mesh, int32_t index) const {
    int target = resourceMesh(resource.get(), mesh);
    if (target < 0) return "";
    auto it = meshMorphs.find(static_cast<uint32_t>(target));
    if (it == meshMorphs.end()) return "";
    const auto& t = it->second.targets;
    if (static_cast<uint32_t>(index) > static_cast<uint32_t>(t.size()) - 1u || t.empty()) return "";
    const std::string& n = t[static_cast<size_t>(index)].name;
    return n.size() < 0x80 ? n : "";
}

// CSceneModel +0xf0 (-> CMorphingController +0x18, 0x100426c0 -> CMesh +0x148, 0x1003cd00): the
// resource mesh's slot filled from its morph of the name. -2 without the mesh, the morph, or the
// slot's stream (slot 0 the mesh's own, slot k the POSITIONk stream, only POSITION1 ever made);
// slot 0 overwrites the mesh's positions and normals for good.
int32_t ModelCharacter::setSlot(const std::string& mesh, uint32_t slot, const std::string& morph) {
    int target = resourceMesh(resource.get(), mesh);
    if (target < 0 || slot >= 6) return -2;
    MeshMorphs& m = meshMorphs[static_cast<uint32_t>(target)];
    const MorphTarget* t = nullptr;
    for (const auto& x : m.targets) {
        if (x.name == morph) {
            t = &x;
            break;
        }
    }
    if (!t) return -2;
    if (slot == 0) {
        m.base = *t;
        m.baseSet = true;
        return 0;
    }
    if (slot != 1 || !m.hasStream1) return -2;
    m.slot1 = *t;
    m.slot1Set = true;
    return 0;
}

// CSceneModel +0x84 (0x1006f360): the first scene mesh of the name takes the source slot, the
// target slot and the weight (-2 if there is none: nothing reads it).
void ModelCharacter::setBlend(const std::string& mesh, int32_t src, int32_t dst, float w) {
    SceneMorph& s = scene[mesh];
    s.src = src;
    s.dst = dst;
    s.weight = w;
}

// setMorph(mesh, start, end) (SQModel 0x490400 -> CModel +0x128, 0x4eeb90): the mesh's entry
// (made with a weight of 0, marked to apply); no start keeps the last end as the start (the new end
// if there was none); then slot 0 <- start and slot 1 <- end (+0xf0): 0, or -1 if either fails.
int32_t ModelCharacter::setMorph(const std::string& mesh, const std::string& start, const std::string& end) {
    auto [it, fresh] = morphs.try_emplace(mesh);
    MorphEntry& e = it->second;
    if (fresh) e.dirty = true;
    if (start.empty()) {
        e.start = e.end;
        if (e.start.empty()) e.start = end;
    } else {
        e.start = start;
    }
    e.end = end;
    if (setSlot(mesh, 0, e.start) < 0) return -1;
    return setSlot(mesh, 1, e.end) < 0 ? -1 : 0;
}

// setMorphWeight(mesh, weight, ms, curve) (0x490590 -> +0x12c, 0x4eee80): an entry's tween from
// where it is to the weight (curves above 60: 0), marked to apply; nothing without an entry.
void ModelCharacter::setMorphWeight(const std::string& mesh, float w, int32_t ms, int32_t curve) {
    auto it = morphs.find(mesh);
    if (it == morphs.end()) return;
    uint32_t c = static_cast<uint32_t>(curve);
    it->second.weight.moveTo({w, 0.0f, 0.0f}, ms, c < 0x3d ? curve : 0);
    it->second.dirty = true;
}

// The time scale (CModel +0x6c, 0x4ef2b0): every entry's tween too.
void ModelCharacter::setTimeScale(float s) {
    timeScale = s;
    for (auto& [name, e] : morphs) e.weight.timeScale = s;
}

// CModelCharacter +0x40 (0x4f5470): CModel's (0x4ef1b0: each entry, in name order, whose tween
// ran this frame or that is marked, sets its mesh's blend slot 0 -> 1 at its weight; the mark
// stays), then the face's (0x4ffaf0) while a face is changing the change weights, else the blink and
// the mouth (within 0 .. 1).
void ModelCharacter::apply(ScriptHost::Impl& h) {
    if (!resource) return;
    for (auto& [mesh, e] : morphs) {
        bool ran = e.weight.step(h.clock);
        if (ran || e.dirty) setBlend(mesh, 0, 1, e.weight.now[0]);
    }
    if (!face) return;
    ModelFace& f = *face;
    if (f.changing) {
        setBlend(f.eyeMesh, 0, 1, f.eyeChange);
        setBlend(f.mouthMesh, 0, 1, f.mouthChange);
        return;
    }
    setBlend(f.eyeMesh, 0, 1, f.blink);
    setBlend(f.mouthMesh, 0, 1, std::clamp(f.mouth, 0.0f, 1.0f));
}

void ModelCharacter::deform(ModelMeshDraw& md, const ModelFile* file, uint32_t mesh, const std::string& name,
                            bool firstOfName) const {
    if (!file || file != resource.get() || mesh >= file->meshes.size()) return;
    const ModelMesh& own = file->meshes[mesh];
    auto mm = meshMorphs.find(mesh);
    const MeshMorphs* m = mm == meshMorphs.end() ? nullptr : &mm->second;
    const SceneMorph* s = nullptr;
    if (firstOfName) {
        auto it = scene.find(name);
        if (it != scene.end() && it->second.weight > 0.0f) s = &it->second;
    }
    const bool based = m && m->baseSet;
    if (!based && !s) return;
    const auto& base = based ? m->base.data().positions : own.positions;
    const auto& baseNormals = based ? m->base.data().normals : own.normals;
    if (!s) {
        md.positions = std::make_shared<const std::vector<std::array<float, 3>>>(base);
        md.normals = std::make_shared<const std::vector<std::array<float, 3>>>(baseNormals);
        return;
    }
    // The streams as the shader reads them. Fitted: a POSITION1 stream no morph has filled yet
    // (Mware makes it when the first morph is added) is read as the mesh's positions; streams 2 and
    // 3 are never made.
    auto stream = [&](int32_t k) -> const std::vector<std::array<float, 3>>& {
        if (k == 1 && m && m->slot1Set) return m->slot1.data().positions;
        return base;
    };
    auto out = std::make_shared<MorphPositions>(blendMorph(base, stream(s->src), stream(s->dst), s->weight));
    md.positions = std::move(out);
    if (based) md.normals = std::make_shared<const std::vector<std::array<float, 3>>>(baseNormals);
}

}  // namespace nyan::diesel
