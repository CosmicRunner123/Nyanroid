#pragma once

// Tokyo Necro's morphs and faces (TokyoNecro_en.exe + Mware.dll), held by an SQModel /
// SQModelCharacter object (natives_model.cpp's ModelObject owns one ModelCharacter):
//
// - Mware's morph targets: a resource mesh's list of morph meshes (CMesh +0x130 adds, +0x134
//   erases, +0x138 clears) and its two morph slots (+0x148: slot 0 overwrites the mesh's own
//   positions and normals, slot 1 fills the POSITION1 stream); the scene mesh's source slot, target
//   slot and weight (CSceneModel +0x84 -> the mesh instance's +0xf0 / +0xf4 / +0xec), which the
//   vertex shader blends with (model_morph.cpp: the morph is done on the CPU here).
// - Diesel::CModel's morph map (+0x20c: setMorph / setMorphWeight, a weight tween a mesh).
// - Diesel::CModelCharacter's face (CModelFace, +0x230): the named faces, the change between them,
//   blinking, the mouth following the voice, the queued faces; and the SQModelCharacter's lip
//   timeline (+0x4a0).
//
// The action manager (CModelFaceActionManager, +0x234: focusFace / focusEye / faceEffect) is not
// here yet.

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "runtime.hpp"
#include "nyan/diesel/model.hpp"
#include "nyan/diesel/model_draw.hpp"
#include "nyan/diesel/tween.hpp"

namespace nyan::diesel {

// A morph mesh as Mware keeps it on its target (CMesh +0x130 0x1003c7c0: the morph model's mesh
// copied, named by that mesh's name).
struct MorphTarget {
    std::string name;
    std::shared_ptr<const ModelFile> file;
    uint32_t mesh = 0;
    const ModelMesh& data() const { return file->meshes[mesh]; }
};

// A resource mesh's morphs (by its index in the resource model).
struct MeshMorphs {
    std::vector<MorphTarget> targets;
    bool baseSet = false;     // slot 0 has overwritten the mesh's positions and normals
    MorphTarget base;
    bool hasStream1 = false;  // the POSITION1 stream (made by the first morph added)
    bool slot1Set = false;
    MorphTarget slot1;
};

// A scene mesh instance's blend (+0xf0 source slot, +0xf4 target slot, +0xec weight).
struct SceneMorph {
    int32_t src = 0, dst = 0;
    float weight = 0.0f;
};

// CModel's morph map entry (0x4eeb90's node: the names at +0x28 / +0x40, the tween at +0x58, the
// dirty flag at +0x84).
struct MorphEntry {
    std::string start, end;
    Tween weight{1, 0.0f};
    bool dirty = false;
};

// One of makeFace's faces (the map value at node+0x28: eye close +0x28, eye open +0x40, mouth open
// +0x70, mouth close +0x58, change speed +0x88).
struct FaceDef {
    std::string eyeB, eyeA, mouthA, mouthB;
    float speed = 0.15f;
};

// CModelFace (0x15c bytes, constructor 0x4fece0).
struct ModelFace {
    // CAddFace (+0x20): the queued faces (+0x28 names, +0x34 times), position +0x20, count +0x24.
    std::vector<std::string> queueNames;
    std::vector<int32_t> queueMs;
    int32_t queueIndex = 0, queueCount = 0;
    std::string eyeMesh, mouthMesh;  // +0x24, +0x6c (initFace)
    // The morphs last put in the eye / mouth mesh's slots 0 and 1 (+0x3c + 0x18 slot, +0x84 + 0x18
    // slot: 0x4ff130 / 0x4ff1c0 keep the name when Mware takes it). The save keeps them and loading
    // puts them back in the slots (0x500380).
    std::array<std::string, 2> eyeSlots, mouthSlots;
    std::map<std::string, FaceDef> faces;  // +0xb4
    std::string current;             // +0xc0
    float changeSpeed = 0.0f;        // +0xd8
    float eyeChange = 0.0f;          // +0xdc
    float mouthChange = 0.0f;        // +0xe0
    float blink = 0.0f;              // +0xe4
    float mouth = 0.0f;              // +0xe8
    float blinkSpeed = 0.25f;        // +0xec
    float lipSpeed = 0.05f;          // +0xf0
    float lipTop = 1.0f;             // +0xf4
    std::array<int32_t, 20> waits{}; // +0xf8: 0, 300, .., 5700 ms
    uint32_t blinkStart = 0;         // +0x148
    int32_t blinkWait = 0;           // +0x14c
    int32_t blinking = 0;            // +0x150
    int32_t changing = 0;            // +0x154
    float queueTime = 0.0f;          // +0x158
};

struct ModelCharacter {
    bool character = false;  // an SQModelCharacter (CModelCharacter), not a plain SQModel
    std::shared_ptr<const ModelFile> resource;  // the loaded model (Mware's resource model)
    std::map<uint32_t, MeshMorphs> meshMorphs;  // by resource mesh index
    std::map<std::string, SceneMorph> scene;    // by scene mesh name (the first mesh of the name)
    std::map<std::string, MorphEntry> morphs;   // CModel +0x20c
    float timeScale = 1.0f;                     // CModel +0x1a0

    // CModelCharacter's own (+0x230 ..).
    std::unique_ptr<ModelFace> face;
    int32_t mouthOverride = 0;   // +0x240 (no native sets it)
    float mouseWeight = 0.0f;    // +0x244 (setMouseWeight)
    int32_t eyeOverride = 0;     // +0x248 (no native sets it)
    float eyeWeight = 0.0f;      // +0x24c
    ScriptHost::Impl::SoundRecord* voice = nullptr;  // +0x250 (setVoice)
    std::string frameEyeL = "eye_L1", frameEyeR = "eye_R1", frameHead = "Bip01Head", frameSpineRoot;
    // The physics switches enablePhysics / physicsKinematic hand Mware's scene model (CSceneModel
    // +0x1c / +0x18 -> its +0x84's +0x74 / +0x70; not followed further: kept here).
    int32_t physicsEnabled = 0, physicsKinematic = 0;

    // SQModelCharacter's lip timeline (+0x4a0 the keys {time s, weight}, +0x4ac the time, +0x4b0
    // the clock it last read, +0x4b4 the key).
    std::vector<std::pair<float, float>> lipKeys;
    float lipElapsed = 0.0f, lipLast = 0.0f;
    int32_t lipIndex = 0;

    // --- model_morph.cpp ---
    // loadModel / loadEmotion: a new resource and scene model (and, for a character, a new face).
    void modelLoaded(ScriptHost::Impl& h, std::shared_ptr<const ModelFile> f);
    int32_t loadMorph(ScriptHost::Impl& h, const std::string& mesh, const std::string& file);
    int32_t loadMorphList(ScriptHost::Impl& h, const std::string& file);
    int32_t eraseMorph(const std::string& mesh, const std::string& name);
    int32_t clearMorph(const std::string& mesh);
    int32_t morphCount(const std::string& mesh) const;
    std::string morphName(const std::string& mesh, int32_t index) const;
    int32_t setSlot(const std::string& mesh, uint32_t slot, const std::string& morph);  // +0xf0
    void setBlend(const std::string& mesh, int32_t src, int32_t dst, float w);         // +0x84
    int32_t setMorph(const std::string& mesh, const std::string& start, const std::string& end);
    void setMorphWeight(const std::string& mesh, float w, int32_t ms, int32_t curve);
    void setTimeScale(float s);
    // The draw's apply (CModelCharacter +0x40, 0x4f5470): the morph map, then the face.
    void apply(ScriptHost::Impl& h);
    // A scene mesh's vertices as the shader would blend them, if anything morphs it.
    void deform(ModelMeshDraw& md, const ModelFile* file, uint32_t mesh, const std::string& name, bool firstOfName) const;

    // --- natives_character.cpp ---
    // The frame's update before the model's own (SQModelCharacter 0x497140, CModelCharacter 0x4f5330).
    void update(ScriptHost::Impl& h);
};

// The ModelCharacter of an SQModel / SQModelCharacter `this` (natives_model.cpp), or null.
ModelCharacter* modelCharacterOf(HSQUIRRELVM v);
// The morph and face natives a class registers (natives_character.cpp): those `className`'s table
// row lists, not already in `c`.
void addCharacterNatives(ClassNatives& c, const char* className);

}  // namespace nyan::diesel
