// Tokyo Necro's 3D files, read as Mware.dll's loaders read them (Tokyo Necro's Mware.dll, D3D9):
// CModelLoaderBin (vtable 0x1017597c) over the shared CModelLoader readers (vtable 0x10175848).
//
// The reader keeps a position (+0x48) and the file's size (+0x4c) and reads through the file object
// (+0x40: seek +0x24, read +0x18). Its primitives:
//   +0x68 / +0xb4 (0x100428f0)  a 32-bit word
//   +0xb8 (0x10044550)          raw bytes
//   +0xac (0x10044400)          a name: spaces and tabs skipped, then bytes up to a 0, which is passed
//   +0xbc (0x10044580)          a brace: '{' or '}' at the position is passed and returned, else 0
//   +0x70 (0x10042930)          a text token: " \t\r\n,;\"" skipped; '{' or '}' alone, else bytes up to
//                               one of " \t\r\n,;\"{}"
//   +0x74 (0x10042a10)          a text name: " \t\r\n,;" skipped, an opening quote passed, bytes up to
//                               one of "\t\r\n,;\"{}", trailing spaces dropped
//   +0x78 / +0x7c               a token through atof / atoi
//   +0x6c (0x10042c10)          a token that must be the given one (else the load fails)
//   +0x64 (0x10042d90)          tokens up to one holding '{', then to its matching '}'

#include "nyan/diesel/model.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "nyan/common/error.hpp"

namespace nyan::diesel {

namespace {

struct Reader {
    ByteSpan d;
    size_t pos = 0;
    size_t end = 0;  // +0x4c: the file's size; the loops run while pos <= end

    explicit Reader(ByteSpan data) : d(data), end(data.size()) {}

    [[noreturn]] void fail(const char* what) const {
        throw Error(std::string("model: ") + what + " at " + std::to_string(pos));
    }
    int byteAt(size_t p) const { return p < d.size() ? d[p] : -1; }
    uint32_t word() {
        if (pos + 4 > d.size()) fail("word past the end");
        uint32_t v = readLE32(d.data() + pos);
        pos += 4;
        return v;
    }
    float real() {
        uint32_t w = word();
        float f;
        std::memcpy(&f, &w, 4);
        return f;
    }
    void bytes(void* dst, size_t n) {
        if (pos + n > d.size()) fail("block past the end");
        std::memcpy(dst, d.data() + pos, n);
        pos += n;
    }
    int brace() {
        int c = byteAt(pos);
        if (c != '{' && c != '}') return 0;
        ++pos;
        return c;
    }
    std::string name() {
        while (pos <= end && (byteAt(pos) == ' ' || byteAt(pos) == '\t')) ++pos;
        std::string s;
        while (pos <= end) {
            int c = byteAt(pos);
            if (c <= 0) {
                ++pos;  // the 0 (or the end)
                return s;
            }
            s += static_cast<char>(c);
            ++pos;
        }
        return s;
    }
    static bool in(int c, const char* set) { return c > 0 && std::strchr(set, c) != nullptr; }
    std::string token() {
        while (pos <= end && in(byteAt(pos), " \t\r\n,;\"")) ++pos;
        int c = byteAt(pos);
        if (c == '{' || c == '}') {
            ++pos;
            return std::string(1, static_cast<char>(c));
        }
        std::string s;
        while (pos <= end) {
            c = byteAt(pos);
            if (c <= 0 || in(c, " \t\r\n,;\"{}")) break;
            s += static_cast<char>(c);
            ++pos;
        }
        return s;
    }
    std::string textName() {
        while (pos <= end && in(byteAt(pos), " \t\r\n,;")) ++pos;
        int c = byteAt(pos);
        std::string s;
        if (c == '{' || c == '}') {
            ++pos;
            return std::string(1, static_cast<char>(c));
        }
        if (c == '"') ++pos;
        while (pos <= end) {
            c = byteAt(pos);
            if (c <= 0 || in(c, "\t\r\n,;\"{}")) break;
            s += static_cast<char>(c);
            ++pos;
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    }
    int32_t textInt() { return static_cast<int32_t>(std::atoi(token().c_str())); }
    float textFloat() { return static_cast<float>(std::atof(token().c_str())); }
    void expect(const char* t) {
        if (token() != t) fail("unexpected token");
    }
    void skipBlock() {
        while (pos <= end) {
            if (token().find('{') != std::string::npos) break;
        }
        int depth = 1;
        while (pos <= end && depth > 0) {
            std::string t = token();
            if (t.find('{') != std::string::npos) ++depth;
            else if (t.find('}') != std::string::npos) --depth;
        }
        if (depth > 0) fail("unclosed block");  // 0x10042d90 reports it through +0x60
    }
};

constexpr uint32_t tag(const char (&s)[5]) {
    return static_cast<uint32_t>(static_cast<uint8_t>(s[0])) | (static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 8) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(s[3])) << 24);
}

// A colour block (DFSE, ABNT, EMSV, SPCR): '{', the power, r, g, b, '}'; (r, g, b, 1) x power.
std::array<float, 4> readColour(Reader& r, float* power) {
    r.expect("{");
    float p = r.textFloat();
    std::array<float, 4> c{r.textFloat(), r.textFloat(), r.textFloat(), 1.0f};
    for (float& v : c) v *= p;
    if (power) *power = p;
    r.expect("}");
    return c;
}

// The materials of an MLST block (0x10042e90): "MTRL name { ... }" until the block's '}'.
void readMaterials(Reader& r, std::vector<ModelMaterial>& out) {
    while (r.pos <= r.end) {
        std::string t = r.token();
        if (t.find('}') != std::string::npos) return;
        if (t != "MTRL") {
            if (r.pos <= r.end) r.skipBlock();
            continue;
        }
        ModelMaterial m;
        m.name = r.textName();
        r.expect("{");
        while (r.pos <= r.end) {
            std::string k = r.token();
            if (k.find('}') != std::string::npos) break;
            if (k == "DFSE") {
                m.diffuse = readColour(r, nullptr);
            } else if (k == "ABNT") {
                m.ambient = readColour(r, nullptr);
            } else if (k == "EMSV") {
                m.emissive = readColour(r, nullptr);
            } else if (k == "SPCR") {
                m.specular = readColour(r, &m.specularPower);
            } else if (k == "TXFL") {
                r.expect("{");
                m.texture = r.textName();
                r.expect("}");
            } else if (k == "SBST") {
                // '{', a count, that many (first, last) pairs, then typed entries until '}': type 0
                // four floats, 1 six, 2 fifteen, else a skipped block; each then a name and '}'.
                r.expect("{");
                int32_t n = r.textInt();
                for (int32_t i = 0; i < n && r.pos <= r.end; ++i) {
                    uint32_t a = static_cast<uint32_t>(r.textInt());
                    uint32_t b = static_cast<uint32_t>(r.textInt());
                    m.subsets.push_back({a, b});
                }
                while (r.pos <= r.end) {
                    std::string e = r.token();
                    if (e.find('}') != std::string::npos) break;
                    r.expect("{");
                    int32_t type = r.textInt();
                    int floats = type == 0 ? 4 : type == 1 ? 6 : type == 2 ? 15 : -1;
                    if (floats < 0) {
                        r.skipBlock();
                    } else {
                        for (int i = 0; i < floats; ++i) r.textFloat();
                    }
                    r.textName();
                    r.expect("}");
                }
            } else if (r.pos <= r.end) {
                r.skipBlock();
            }
        }
        out.push_back(std::move(m));
    }
}

void readSkin(Reader& r, ModelMesh& mesh) {
    while (r.pos <= r.end) {
        if (r.brace() == '}') return;
        uint32_t t = r.word();
        if (t == tag("BONE")) {
            r.brace();
            ModelBone b;
            b.frame = r.name();
            uint32_t n = r.word();
            if (static_cast<size_t>(n) * 8 > r.d.size()) r.fail("bone count");
            b.vertices.resize(n);
            b.weights.resize(n);
            r.bytes(b.vertices.data(), n * 4u);
            r.bytes(b.weights.data(), n * 4u);
            r.bytes(b.offset.data(), 64);
            r.brace();
            mesh.bones.push_back(std::move(b));
        } else if (r.pos <= r.end) {
            r.skipBlock();
        }
    }
}

template <typename T>
void readArray(Reader& r, std::vector<T>& v, size_t count) {
    if (count * sizeof(T) > r.d.size()) r.fail("array count");
    v.resize(count);
    r.bytes(v.data(), count * sizeof(T));
}

ModelMesh readMesh(Reader& r, uint32_t version) {
    ModelMesh m;
    m.name = r.name();
    r.brace();
    while (r.pos <= r.end) {
        if (r.brace() == '}') break;
        uint32_t t = r.word();
        if (t == tag("VRTX")) {
            r.brace();
            uint32_t n = r.word();
            if (static_cast<size_t>(n) * 16 > r.d.size()) r.fail("vertex count");
            m.positions.resize(n);
            m.colors.resize(n);
            for (uint32_t i = 0; i < n; ++i) {
                m.positions[i] = {r.real(), r.real(), r.real()};
                m.colors[i] = r.word();
            }
            r.brace();
        } else if (t == tag("FACE")) {
            r.brace();
            uint32_t faces = r.word();
            size_t n = static_cast<size_t>(faces) * 3;
            if (n * 2 > r.d.size()) r.fail("face count");
            m.indices.resize(n);
            if (n < 0xffff) {
                for (size_t i = 0; i < n; ++i) {
                    uint8_t b[2];
                    r.bytes(b, 2);
                    m.indices[i] = readLE16(b);
                }
            } else {
                r.bytes(m.indices.data(), n * 4);
            }
            r.brace();
        } else if (t == tag("NRML") || t == tag("TSPC") || t == tag("TXUV")) {
            r.brace();
            uint32_t n = r.word();
            if (n != m.positions.size()) r.fail("count differs from the vertices'");
            if (t == tag("NRML")) readArray(r, m.normals, n);
            else if (t == tag("TSPC")) readArray(r, m.tangents, n);
            else readArray(r, m.uvs, n);
            r.brace();
        } else if (t == tag("MLST")) {
            r.brace();
            uint32_t materials = 0;
            const uint32_t faces = static_cast<uint32_t>(m.faceCount());
            if (version == 0) {
                // A material per face: a subset per run of one material.
                if (r.word() != faces) r.fail("material count differs from the faces'");
                int64_t last = -1;
                for (uint32_t f = 0; f < faces; ++f) {
                    uint32_t id = r.word();
                    if (static_cast<int64_t>(id) == last && !m.subsets.empty()) {
                        ++m.subsets.back().faceCount;
                    } else {
                        m.subsets.push_back({f, 1, id});
                        last = id;
                    }
                }
                materials = r.word();
            } else {
                // Subsets as (first, last) face; the last is inclusive unless a single subset ends
                // at the face count.
                uint32_t n = r.word();
                if (static_cast<size_t>(n) * 8 > r.d.size()) r.fail("subset count");
                for (uint32_t i = 0; i < n; ++i) {
                    uint32_t a = r.word(), b = r.word();
                    uint32_t count = b - a;
                    if (n != 1 || b != faces) ++count;
                    m.subsets.push_back({a, count, i});
                }
                materials = n;
            }
            if (materials != 0) readMaterials(r, m.materials);
        } else if (t == tag("SKIN")) {
            r.brace();
            readSkin(r, m);
        } else if (r.pos <= r.end) {
            r.skipBlock();
        }
    }
    return m;
}

void readFrame(Reader& r, ModelFile& f, int parent) {
    ModelFrame fr;
    fr.name = r.name();
    fr.parent = parent;
    const int self = static_cast<int>(f.frames.size());
    f.frames.push_back(fr);
    if (parent >= 0) f.frames[parent].children.push_back(self);
    r.brace();
    while (r.pos <= r.end) {
        if (r.brace() == '}') return;
        uint32_t t = r.word();
        if (t == tag("FRME")) {
            readFrame(r, f, self);
        } else if (t == tag("TRNS")) {
            r.brace();
            std::array<float, 16> m{};
            r.bytes(m.data(), 64);
            f.frames[self].transform = m;
            r.brace();
        } else {
            r.pos += 1;  // 0x10044a80: one byte past the word
        }
    }
}

}  // namespace

bool isBinaryModel(ByteSpan data) {
    return data.size() >= 3 && data[0] == 'B' && data[1] == 'I' && data[2] == 'N';
}

ModelFile parseModel(ByteSpan data) {
    if (!isBinaryModel(data)) throw Error("model: not a binary model");
    ModelFile f;
    Reader r(data);
    std::vector<size_t> meshes;
    // 0x10044650: a word at each position; a known one is read, any other moves on one byte.
    r.pos = 0;
    while (r.pos <= r.end) {
        if (static_cast<long>(r.end) - static_cast<long>(r.pos) < 5) break;
        uint32_t t = r.word();
        if (t == tag("VRSN")) {
            r.brace();
            f.version = static_cast<uint32_t>(r.textInt());
            r.brace();
        } else if (t == tag("FRME")) {
            if (r.byteAt(r.pos) != '{') readFrame(r, f, -1);
        } else if (t == tag("MESH")) {
            meshes.push_back(r.pos);
        } else if (t == tag("AMST")) {
            ++f.motionBlocks;
        } else if (t == tag("MRPH")) {
            ++f.morphBlocks;
        } else if (t == tag("PHSX")) {
        } else if (t == tag("EFCT")) {
            ++f.effectBlocks;
        } else if (t == tag("CLSN")) {
            ++f.collisionBlocks;
        } else if (t == tag("TXFL")) {
            r.brace();
            f.textureFolder = r.textName();
            r.brace();
        } else {
            r.pos -= 3;
        }
    }
    for (size_t p : meshes) {
        r.pos = p;
        f.meshes.push_back(readMesh(r, f.version));
    }
    return f;
}

int ModelFile::meshFrame(size_t mesh) const {
    if (mesh >= meshes.size()) return -1;
    for (size_t i = 0; i < frames.size(); ++i) {
        if (frames[i].name == meshes[mesh].name) return static_cast<int>(i);
    }
    return -1;
}

std::array<float, 16> ModelFile::worldTransform(int frame) const {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (int i = frame; i >= 0 && i < static_cast<int>(frames.size()); i = frames[i].parent) {
        const auto& p = frames[i].transform;
        std::array<float, 16> o{};
        for (int a = 0; a < 4; ++a) {
            for (int b = 0; b < 4; ++b) {
                float s = 0.0f;
                for (int k = 0; k < 4; ++k) s += m[a * 4 + k] * p[k * 4 + b];
                o[a * 4 + b] = s;
            }
        }
        m = o;
    }
    return m;
}

size_t ModelFile::triangleCount() const {
    size_t n = 0;
    for (const auto& m : meshes) n += m.faceCount();
    return n;
}

MaterialDesc parseMaterialDesc(ByteSpan data) {
    if (data.size() < kMaterialDescSize) throw Error("material: shorter than 0xf68 bytes");
    const uint8_t* p = data.data();
    auto i32 = [&](size_t o) { return static_cast<int32_t>(readLE32(p + o)); };
    auto f32 = [&](size_t o) {
        uint32_t w = readLE32(p + o);
        float f;
        std::memcpy(&f, &w, 4);
        return f;
    };
    auto str = [&](size_t o) {
        size_t n = 0;
        while (n < 0x200 && p[o + n]) ++n;
        return std::string(reinterpret_cast<const char*>(p + o), n);
    };
    auto rgb = [&](size_t o) { return std::array<float, 3>{f32(o), f32(o + 4), f32(o + 8)}; };
    MaterialDesc m;
    m.version = i32(0x000);
    m.visible = i32(0x004);
    m.blendMode = i32(0x008);
    m.cullMode = i32(0x00c);
    m.alphaTest = i32(0x010);
    m.alphaBoundary = i32(0x014);
    m.zWrite = i32(0x018);
    m.diffuseMap.enable = i32(0x01c);
    m.diffuseMap.file = str(0x020);
    m.diffuseMap.scroll = {f32(0x220), f32(0x224)};
    m.diffuseMap.addressing = {i32(0xf48), i32(0xf4c)};
    m.multiTexture.enable = i32(0x228);
    m.multiTexture.file = str(0x22c);
    m.multiTexture.power = f32(0x42c);
    m.specularMap.enable = i32(0x430);
    m.specularMap.file = str(0x434);
    m.specularMap.scroll = {f32(0xf50), f32(0xf54)};
    m.specularMap.addressing = {i32(0xf58), i32(0xf5c)};
    m.normalMap.enable = i32(0x634);
    m.normalMap.file = str(0x638);
    m.normalMap.scroll = {f32(0x838), f32(0x83c)};
    m.normalMap.addressing = {i32(0xf60), i32(0xf64)};
    m.reflectionMap.enable = i32(0x840);
    m.reflectionType = i32(0x844);
    m.reflectionMap.file = str(0x848);
    m.reflectionMap.power = f32(0xa48);
    m.diffuse = rgb(0xa4c);
    m.diffusePower = f32(0xa58);
    m.ambient = rgb(0xa60);
    m.ambientPower = f32(0xa6c);
    m.emissive = rgb(0xa70);
    m.emissivePower = f32(0xa7c);
    m.specular = rgb(0xa80);
    m.specularPower = f32(0xa8c);
    m.diffusion = f32(0xa90);
    m.sharpness = f32(0xa94);
    m.shininess = f32(0xaa0);
    m.hemisphere = i32(0xaa4);
    m.hemisphereUp = rgb(0xaa8);
    m.hemispherePower = f32(0xab4);
    m.skyColor = rgb(0xab8);
    m.skyPower = f32(0xac4);
    m.groundColor = rgb(0xac8);
    m.groundPower = f32(0xad4);
    m.rim = i32(0xad8);
    m.rimColor = rgb(0xadc);
    m.rimPower = f32(0xae8);
    m.rimRange = f32(0xaec);
    m.rimEffectiveLight = i32(0xaf0);
    m.shadowCaster = i32(0xaf4);
    m.shadowReceiver = i32(0xaf8);
    m.shadowColor = rgb(0xafc);
    m.shadowPower = f32(0xb08);
    m.shadowOffset = f32(0xb0c);
    m.toon = i32(0xb28);
    m.toonFile = str(0xb2c);
    m.edgeColor = rgb(0xd2c);
    m.edgePower = f32(0xd38);
    m.edgeFile = str(0xd3c);
    m.fog = i32(0xf3c);
    m.shadowAttribute = i32(0xf44);
    return m;
}

std::vector<std::vector<std::string>> parseCsvList(ByteSpan data) {
    std::vector<std::vector<std::string>> out;
    std::string line;
    auto flush = [&] {
        if (!line.empty()) {
            std::vector<std::string> f;
            size_t s = 0;
            while (true) {
                size_t c = line.find(',', s);
                f.push_back(line.substr(s, c == std::string::npos ? std::string::npos : c - s));
                if (c == std::string::npos) break;
                s = c + 1;
            }
            out.push_back(std::move(f));
        }
        line.clear();
    };
    for (uint8_t b : data) {
        if (b == '\n') flush();
        else if (b != '\r') line += static_cast<char>(b);
    }
    flush();
    return out;
}

MotionFile parseMotionHeader(ByteSpan data) {
    if (!isBinaryModel(data)) throw Error("motion: not a binary file");
    MotionFile m;
    Reader r(data);
    // The motion branch of 0x10044650: VRSN, then ANIM (version 2) or AMST (below 2); any other word
    // moves on one byte. The blocks themselves are not read here, so only the first is counted.
    while (r.pos <= r.end) {
        if (static_cast<long>(r.end) - static_cast<long>(r.pos) < 5) break;
        uint32_t t = r.word();
        if (t == tag("VRSN")) {
            r.brace();
            m.version = static_cast<uint32_t>(r.textInt());
            r.brace();
        } else if (m.version == 2 && t == tag("ANIM")) {
            ++m.animBlocks;
            break;
        } else if (m.version < 2 && t == tag("AMST")) {
            ++m.setBlocks;
            break;
        } else {
            r.pos -= 3;
        }
    }
    return m;
}

namespace {

std::array<float, 16> readMatrix(Reader& r) {
    std::array<float, 16> m{};
    r.bytes(m.data(), 64);
    return m;
}

// ANIM (0x10045170): the name, '{', the speed (an int: the speed +0x48 and the frame interval +0x4c
// both take it), the frame count, the track count, then "INDX" '{' and a track each (key offset,
// name length, the name's bytes, first and last matrices), and "AKEY" '{' with every frame's
// matrices, frame-major.
MotionClip readAnim(Reader& r) {
    MotionClip c;
    c.name = r.name();
    r.brace();
    c.fps = static_cast<int32_t>(r.word());
    c.frameCount = static_cast<int32_t>(r.word());
    int32_t trackCount = static_cast<int32_t>(r.word());
    if (c.frameCount < 0 || trackCount < 0 || static_cast<size_t>(trackCount) * 136 > r.d.size()) r.fail("motion counts");
    if (r.word() != tag("INDX")) r.fail("no INDX");
    r.brace();
    for (int32_t i = 0; i < trackCount; ++i) {
        MotionTrack t;
        t.offset = r.word();
        uint32_t n = r.word();
        if (n > r.d.size() - std::min(r.pos, r.d.size())) r.fail("track name");
        t.frame.assign(reinterpret_cast<const char*>(r.d.data() + r.pos), n);
        r.pos += n;
        while (!t.frame.empty() && t.frame.back() == '\0') t.frame.pop_back();
        t.first = readMatrix(r);
        t.last = readMatrix(r);
        c.tracks.push_back(std::move(t));
    }
    r.brace();
    if (r.word() != tag("AKEY")) r.fail("no AKEY");
    r.brace();
    size_t keys = static_cast<size_t>(c.frameCount) * static_cast<size_t>(trackCount);
    if (keys * 64 > r.d.size() - std::min(r.pos, r.d.size())) r.fail("AKEY past the end");
    const size_t base = r.pos;
    for (auto& t : c.tracks) {
        if (t.offset >= static_cast<uint32_t>(std::max(trackCount, 0))) continue;  // fitted: out of range, no keys
        t.keys.resize(static_cast<size_t>(c.frameCount));
        for (int32_t f = 0; f < c.frameCount; ++f) {
            std::memcpy(t.keys[static_cast<size_t>(f)].data(),
                        r.d.data() + base + (static_cast<size_t>(f) * static_cast<size_t>(trackCount) + t.offset) * 64, 64);
        }
    }
    r.pos = base + keys * 64;
    r.brace();
    r.brace();
    return c;
}

// AMST (0x10044c50): the name, '{', the speed, then blocks until '}': ANIM '{' (FRME '{' name '}',
// AKEY '{' a word, the key count, the keys '}', SAME '{' a word '}', others passed) '}', LOOP '{' a
// word (1 loops) '}', OFST '{' a count, then name / word pairs '}'.
MotionClip readSet(Reader& r) {
    MotionClip c;
    c.set = true;
    c.name = r.name();
    r.brace();
    c.fps = static_cast<int32_t>(r.word());
    while (r.pos <= r.end) {
        if (r.brace() == '}') break;
        if (r.end - std::min(r.pos, r.end) < 4) break;
        uint32_t t = r.word();
        if (t == tag("ANIM")) {
            MotionTrack track;
            r.brace();
            while (r.pos <= r.end) {
                if (r.brace() == '}') break;
                if (r.end - std::min(r.pos, r.end) < 4) break;
                uint32_t k = r.word();
                if (k == tag("FRME")) {
                    r.brace();
                    track.frame = r.name();
                    r.brace();
                } else if (k == tag("AKEY")) {
                    r.brace();
                    r.word();
                    uint32_t n = r.word();
                    if (static_cast<size_t>(n) * 64 > r.d.size()) r.fail("AMST key count");
                    track.keys.resize(n);
                    for (auto& m : track.keys) m = readMatrix(r);
                    r.brace();
                } else if (k == tag("SAME")) {
                    r.brace();
                    c.same = r.word() == 1 ? 1 : 0;
                    r.brace();
                }
            }
            if (!track.keys.empty()) {
                track.first = track.keys.front();
                track.last = track.keys.back();
            }
            c.frameCount = std::max(c.frameCount, static_cast<int32_t>(track.keys.size()));
            c.tracks.push_back(std::move(track));
        } else if (t == tag("LOOP")) {
            r.brace();
            c.loop = r.word() == 1;
            r.brace();
        } else if (t == tag("OFST")) {
            r.brace();
            int32_t n = static_cast<int32_t>(r.word());
            for (int32_t i = 0; i < n && r.pos <= r.end; ++i) {
                r.name();
                r.word();
            }
            r.brace();
        }
    }
    return c;
}

}  // namespace

MotionFile parseMotion(ByteSpan data) {
    if (!isBinaryModel(data)) throw Error("motion: not a binary file");
    MotionFile m;
    Reader r(data);
    while (r.pos <= r.end) {
        if (static_cast<long>(r.end) - static_cast<long>(r.pos) < 5) break;
        uint32_t t = r.word();
        if (t == tag("VRSN")) {
            r.brace();
            m.version = static_cast<uint32_t>(r.textInt());
            r.brace();
        } else if (m.version == 2 && t == tag("ANIM")) {
            ++m.animBlocks;
            m.clips.push_back(readAnim(r));
        } else if (m.version < 2 && t == tag("AMST")) {
            ++m.setBlocks;
            m.clips.push_back(readSet(r));
        } else {
            r.pos -= 3;
        }
    }
    return m;
}

}  // namespace nyan::diesel
