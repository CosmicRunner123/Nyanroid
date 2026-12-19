#pragma once

// Tokyo Necro's 3D files as Mware.dll (TokyoNecro_en.exe's, 2023, D3D9) reads them: models (.mdl),
// materials (.mtl), their lists (.mtllist, .morphlist) and motions (.anm). Section "3D" of the
// Diesel status notes has the trace.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"

namespace nyan::diesel {

// A material as the model file names it (Mware::CModelMaterial, 0x204 bytes, constructor
// 0x1003ab20; read by the shared reader 0x10042e90 from an MLST block's "MTRL name { ... }" text).
struct ModelMaterial {
    std::string name;
    // DFSE / ABNT / EMSV / SPCR: a power then r, g, b; the colour is (r, g, b, 1) times the power
    // (0x10044320). Defaults: white diffuse, the rest 0 (the constructor).
    std::array<float, 4> diffuse{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 4> ambient{0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> emissive{0.0f, 0.0f, 0.0f, 0.0f};
    std::array<float, 4> specular{0.0f, 0.0f, 0.0f, 0.0f};
    float specularPower = 0.0f;
    std::string texture;  // TXFL: the texture file (loaded through the graphics manager's +0x48)
    // SBST: the face ranges this material covers (first, last), as the file lists them.
    std::vector<std::array<uint32_t, 2>> subsets;
};

// A run of a mesh's faces drawn with one material (Mware::CModelSubset, 0x4c bytes).
struct ModelSubset {
    uint32_t faceStart = 0;
    uint32_t faceCount = 0;
    uint32_t material = 0;  // index into the mesh's materials
};

// One bone of a skinned mesh (SKIN / BONE, 0x10045e70): the frame it follows, the vertices it moves
// with their weights, and its offset matrix (row-major, D3D's row vectors).
struct ModelBone {
    std::string frame;
    std::vector<uint32_t> vertices;
    std::vector<float> weights;
    std::array<float, 16> offset{};
};

// A mesh (Mware::CModelMesh; MESH, read by CModelLoaderBin 0x100454b0).
struct ModelMesh {
    std::string name;
    // VRTX: position and diffuse colour (ARGB) per vertex (16 bytes each).
    std::vector<std::array<float, 3>> positions;
    std::vector<uint32_t> colors;
    std::vector<std::array<float, 3>> normals;    // NRML (12 bytes each; as many as the vertices)
    std::vector<std::array<float, 2>> uvs;        // TXUV (8 bytes each)
    std::vector<std::array<float, 6>> tangents;   // TSPC: tangent, binormal (24 bytes each)
    std::vector<uint32_t> indices;                // FACE: three per face (16-bit in the file below 0xffff)
    std::vector<ModelSubset> subsets;             // MLST
    std::vector<ModelMaterial> materials;
    std::vector<ModelBone> bones;                 // SKIN
    size_t faceCount() const { return indices.size() / 3; }
};

// A frame of the model's hierarchy (Mware::CModelFrame; FRME with its TRNS matrix, 0x10044a80).
struct ModelFrame {
    std::string name;
    int parent = -1;
    std::array<float, 16> transform{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // row-major
    std::vector<int> children;
};

// A model file (CModelLoaderBin, vtable 0x1017597c; the "BIN" magic chooses it, 0x10034110, and the
// text loader CModelLoaderText 0x10175b90 otherwise: no Tokyo Necro model is text).
struct ModelFile {
    uint32_t version = 0;          // VRSN
    std::vector<ModelFrame> frames;
    std::vector<ModelMesh> meshes;
    std::string textureFolder;     // TXFL at the top level
    // Blocks the top level records and reads after the meshes (0x10044650): morphs (MRPH), motion
    // sets (AMST), effects (EFCT) and collisions (CLSN). Counted only here.
    int morphBlocks = 0, motionBlocks = 0, effectBlocks = 0, collisionBlocks = 0;
    // The frame a mesh hangs from: the one with the mesh's name (0x100454b0's end, +0x64), else -1.
    int meshFrame(size_t mesh) const;
    // A frame's matrix with its parents' applied (row vectors: local x parent x ...).
    std::array<float, 16> worldTransform(int frame) const;
    size_t triangleCount() const;
};

// Reads a binary model. Throws nyan::Error if it is not one or a block runs past the end (the exe
// fails the load there: -1).
ModelFile parseModel(ByteSpan data);
bool isBinaryModel(ByteSpan data);

// A .mtl file: the material description the exe also builds from a script table
// (TokyoNecro_en.exe setMaterialTable 0x48f350 -> 0x48cbf0, keys in the comments) and hands Mware
// (CSceneModel +0xbc); a file is that 0xf68-byte structure as it is in memory.
struct MaterialDesc {
    int32_t version = 0;          // +0x000 "version" (2 in every file)
    int32_t visible = 0;          // +0x004 "visible"
    int32_t blendMode = 0;        // +0x008 "blend_mode"
    int32_t cullMode = 0;         // +0x00c "cull_mode"
    int32_t alphaTest = 0;        // +0x010 alpha_test.enable
    int32_t alphaBoundary = 0;    // +0x014 alpha_test.boundary (0..255)
    int32_t zWrite = 0;           // +0x018 "z_write_enable"
    struct Map {
        int32_t enable = 0;
        std::string file;         // 0x200 bytes
        std::array<float, 2> scroll{};   // uv_scroll u, v
        std::array<int32_t, 2> addressing{};  // addressing u, v
        float power = 0.0f;
    };
    Map diffuseMap;               // +0x01c, +0x020, scroll +0x220, addressing +0xf48
    Map multiTexture;             // +0x228, +0x22c, power +0x42c
    Map specularMap;              // +0x430, +0x434, scroll +0xf50, addressing +0xf58
    Map normalMap;                // +0x634, +0x638, scroll +0x838, addressing +0xf60
    Map reflectionMap;            // +0x840, +0x848, power +0xa48
    int32_t reflectionType = 0;   // +0x844 reflection_map.type
    // Colours r, g, b and their power ("diffuse_color" ...: 0x48cac0 reads r, g, b).
    std::array<float, 3> diffuse{};  float diffusePower = 0.0f;    // +0xa4c, +0xa58
    std::array<float, 3> ambient{};  float ambientPower = 0.0f;    // +0xa60, +0xa6c
    std::array<float, 3> emissive{}; float emissivePower = 0.0f;   // +0xa70, +0xa7c
    std::array<float, 3> specular{}; float specularPower = 0.0f;   // +0xa80, +0xa8c
    float diffusion = 0.0f;       // +0xa90 specular_color.diffusion
    float sharpness = 0.0f;       // +0xa94
    float shininess = 0.0f;       // +0xaa0
    int32_t hemisphere = 0;       // +0xaa4 hemishere_light.enable
    std::array<float, 3> hemisphereUp{};  // +0xaa8 up x, y, z
    float hemispherePower = 0.0f;         // +0xab4
    std::array<float, 3> skyColor{};    float skyPower = 0.0f;      // +0xab8, +0xac4
    std::array<float, 3> groundColor{}; float groundPower = 0.0f;   // +0xac8, +0xad4
    int32_t rim = 0;                    // +0xad8 rim_light.enable
    std::array<float, 3> rimColor{};    // +0xadc
    float rimPower = 0.0f, rimRange = 0.0f;  // +0xae8, +0xaec
    int32_t rimEffectiveLight = 0;      // +0xaf0
    int32_t shadowAttribute = 0;        // +0xf44 shadow.attribute
    std::array<float, 3> shadowColor{}; float shadowPower = 0.0f, shadowOffset = 0.0f;  // +0xafc, +0xb08, +0xb0c
    int32_t shadowCaster = 0, shadowReceiver = 0;  // +0xaf4, +0xaf8
    int32_t toon = 0;                   // +0xb28 toon.enable
    std::string toonFile;               // +0xb2c
    std::array<float, 3> edgeColor{};   float edgePower = 0.0f;  // +0xd2c, +0xd38 toon.edge
    std::string edgeFile;               // +0xd3c toon.edge.filename
    int32_t fog = 0;                    // +0xf3c "fog_enable"
};
constexpr size_t kMaterialDescSize = 0xf68;
MaterialDesc parseMaterialDesc(ByteSpan data);  // throws if shorter than 0xf68

// A list file's lines, split at commas (.mtllist: model file, model, mesh, material file;
// .morphlist: morph name, model file). Empty lines are skipped; CR is dropped.
std::vector<std::vector<std::string>> parseCsvList(ByteSpan data);

// One frame's keys in a motion (Mware's animation key, 0xd4 bytes: the frame name at +0x11, the
// first matrix at +0x10, the last at +0x50, the key offset at +0xd0). ANIM (version 2) keeps every
// frame's matrix in one AKEY block, `frameCount x trackCount` of them, indexed
// `frame * trackCount + offset`; AMST (version 1) keeps a block of keys a frame. Matrices are
// row-major, row vectors, as the model's frame transforms.
struct MotionTrack {
    std::string frame;
    uint32_t offset = 0;
    std::array<float, 16> first{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::array<float, 16> last{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    std::vector<std::array<float, 16>> keys;  // one a frame
};

// A motion (Mware::CAnimation, vtable 0x1017547c, 0x890 bytes, constructor 0x10040350).
struct MotionClip {
    std::string name;
    int32_t fps = 0;         // ANIM's first word: the speed (+0x48) and the frame interval (+0x4c)
    int32_t frameCount = 0;  // +0x870
    bool set = false;        // read from AMST (key type 0) rather than ANIM (key type 1)
    bool loop = false;       // AMST's LOOP block (+0x7c)
    int32_t same = 0;        // AMST's SAME block (+0x88)
    std::vector<MotionTrack> tracks;
};

// A motion file (.anm; the same BIN container, read with the motion flag: 0x10044650's second
// branch, AMST before version 2 (0x10044c50) and ANIM from version 2 (0x10045170)).
struct MotionFile {
    uint32_t version = 0;
    int animBlocks = 0, setBlocks = 0;
    std::vector<MotionClip> clips;
};
// The version and the first top-level block only.
MotionFile parseMotionHeader(ByteSpan data);
// The whole file: ANIM 0x10045170 (name, "{", fps, frame count, track count, INDX, AKEY) or AMST
// 0x10044c50 (ANIM blocks of FRME, AKEY, SAME, LOOP, OFST). Throws on a malformed file.
MotionFile parseMotion(ByteSpan data);

}  // namespace nyan::diesel
