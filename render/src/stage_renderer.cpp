#include "nyan/render/stage_renderer.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>

#include "font.hpp"
#include "frame_ahead.hpp"
#include "nyan/common/parallel.hpp"
#include "nyan/common/phase_times.hpp"
#include "nyan/common/sjis.hpp"
#include "nyan/cs2/emote_player.hpp"
#include "nyan/cs2/font_select.hpp"
#include "nyan/cs2/particle.hpp"
#include "nyan/cs2/hg_image.hpp"
#include "nyan/cs2/mersenne_twister.hpp"
#include "side_by_side.hpp"

namespace nyan::render {
namespace {

// How many of an animation's coming frames are decoded ahead (as many as the engine decodes first).
constexpr size_t kDecodeAhead = 6;
constexpr size_t kEmoteTextures = 8;  // models kept in textures

const char* kQuadVs = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
uniform vec2 uTarget;
uniform highp vec3 uRhw;  // 1 / w over the target (x, y, constant): (0, 0, 1) but on a tilted plane
out vec2 vUv;
out vec4 vColor;
void main() {
    vUv = aUv;
    vColor = aColor;
    vec2 p = aPos / uTarget * 2.0 - 1.0;
    gl_Position = vec4(p.x, -p.y, 0.0, 1.0) / max(dot(uRhw, vec3(aPos, 1.0)), 0.0001);
}
)";

const char* kQuadFs = R"(#version 300 es
// highp: mobile GPUs run mediump as 16-bit floats, too coarse for coordinates in a 4096-wide atlas
// (E-mote parts read their neighbours' texels: thin seams).
precision highp float;
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTex;
uniform sampler2D uTex2;
uniform float uMix;
uniform int uMode;
uniform int uOutPremul;
uniform int uAlphaTest;  // colour out times alpha (the E-mote multiply blend)
uniform int uPremul;  // the texture holds premultiplied colour (merged image parts)
// An image whose alpha limits what is drawn, laid over a screen rect (x, y, w, h; top-down): the face
// window's mask (`fmask ... MASK`), a plane's mask image (image options mr .. ma: uMaskChannel picks
// its red, green, blue or alpha, 0..3).
uniform sampler2D uScreenMask;
uniform int uHasScreenMask;
uniform int uMaskChannel;
uniform highp vec4 uMaskRect;
uniform float uMaskBeside;  // what is left beside the rect
uniform highp vec2 uTarget;
out vec4 outColor;
float screenMask() {
    if (uHasScreenMask == 0) return 1.0;
    highp vec2 m = (vec2(gl_FragCoord.x, uTarget.y - gl_FragCoord.y) - uMaskRect.xy) / uMaskRect.zw;
    if (m.x < 0.0 || m.y < 0.0 || m.x > 1.0 || m.y > 1.0) return uMaskBeside;
    vec4 t = texture(uScreenMask, m);
    return uMaskChannel == 0 ? t.r : uMaskChannel == 1 ? t.g : uMaskChannel == 2 ? t.b : t.a;
}
void shade() {
    if (uMode == 1) {
        outColor = vColor;
    } else if (uMode == 2) {
        outColor = vec4(vColor.rgb, vColor.a * texture(uTex, vUv).r);
    } else if (uMode == 3) {
        // An E-mote crossfade (cs2.exe 0x4f81d0 / 0x4f9430): both poses as straight colour, a pixel
        // clear in one taking the other's colour, then colour and alpha mixed.
        vec4 a = texture(uTex, vUv), b = texture(uTex2, vUv);
        vec3 ca = a.a > 0.0 ? a.rgb / a.a : b.a > 0.0 ? b.rgb / b.a : vec3(0.0);
        vec3 cb = b.a > 0.0 ? b.rgb / b.a : ca;
        outColor = vec4(mix(ca, cb, uMix), mix(a.a, b.a, uMix)) * vColor;
    } else {
        vec4 c = texture(uTex, vUv);
        if (uPremul == 1) c.rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);
        outColor = c * vColor;
    }
}
void main() {
    shade();
    outColor.a *= screenMask();
    if (uOutPremul == 1) outColor.rgb *= outColor.a;
    if (uAlphaTest == 1 && outColor.a <= 64.0 / 255.0) discard;  // E-mote stencil masks (ALPHAREF 0x40)
    if (uAlphaTest == 2 && outColor.a < 0.5 / 255.0) discard;  // a plane with a blend mode (ALPHAREF 1)
}
)";

// kQuadFs for what most draws are, a texture in its own colours with nothing else asked for (run()): the same
// arithmetic without the branches, as those cost a full-screen draw a good part of its time.
const char* kPlainFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTex;
out vec4 outColor;
void main() {
    outColor = texture(uTex, vUv) * vColor;
}
)";

// The same for particles, whose quads nearly always have one colour: it does not have to be worked out for
// each pixel, which those that cover the screen forty times over are drawn for. On no tilted plane.
const char* kFlatVs = R"(#version 300 es
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColor;
uniform vec2 uTarget;
out vec2 vUv;
flat out vec4 vColor;
void main() {
    vUv = aUv;
    vColor = aColor;
    vec2 p = aPos / uTarget * 2.0 - 1.0;
    gl_Position = vec4(p.x, -p.y, 0.0, 1.0);
}
)";
const char* kFlatFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
flat in vec4 vColor;
uniform sampler2D uTex;
out vec4 outColor;
void main() {
    outColor = texture(uTex, vUv) * vColor;
}
)";

// What of a picture leaves nothing of what is under it, for the depth buffer (hideParticles).
const char* kHideFs = R"(#version 300 es
precision highp float;
in vec2 vUv;
in vec4 vColor;
uniform sampler2D uTex;
uniform int uSolid;
out vec4 outColor;
void main() {
    if ((uSolid == 1 ? 1.0 : texture(uTex, vUv).a) * vColor.a < 0.9999) discard;
    outColor = vec4(0.0);
}
)";

const char* kTransitionVs = R"(#version 300 es
out vec2 vUv;
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    vUv = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* kTransitionFs = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uPrev;
uniform sampler2D uNext;
uniform sampler2D uMask;
uniform float uT;
uniform int uKind;     // 0 cut, 1 fade, 2 wipe
uniform int uHasMask;
uniform int uHard;
out vec4 outColor;
void main() {
    vec4 a = texture(uPrev, vUv);
    vec4 b = texture(uNext, vUv);
    float k = uT;
    if (uKind == 2 && uHasMask == 1) {
        // Mask images are stored top-down; framebuffer UVs are bottom-up.
        // The engine's wipes (Task_Eff2D_Wipe / kcTaskRenderWipe) build a 256-entry table each
        // frame from p = 512 t and give a pixel of mask value m the new image's weight
        // clamp(p - 256 + m, 0, 256) / 256: bright mask areas change first, each pixel over half
        // the wipe (one of Fruit's masks, 12 radial steps, fades sector after sector; one of
        // Hatsumira's goes top to bottom). `wipe` and `rwipe` run it alike.
        float m = texture(uMask, vec2(vUv.x, 1.0 - vUv.y)).r * 255.0;
        k = clamp((floor(512.0 * uT) - 256.0 + m) / 256.0, 0.0, 1.0);
        // `wipe2` (Task_Eff2D_Wipe2) switches each pixel outright once m >= 256 - 256 t.
        if (uHard == 1) k = m >= 256.0 - floor(256.0 * uT) ? 1.0 : 0.0;
    }
    outColor = mix(a, b, k);
}
)";

// `rwmos` / `rfmos` (StageRenderer::mosaic), in whole pixels from the top left as the engine counts them.
const char* kMosaicFs = R"(#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D uSrc;
uniform highp sampler2D uNext;
uniform ivec2 uSrcSize;
uniform ivec2 uSize;
uniform int uBlock;    // > 0: square blocks
uniform float uAlpha;  // the source's weight over uNext
out vec4 outColor;
ivec4 at(int x, int y) { return ivec4(texelFetch(uSrc, ivec2(x, uSrcSize.y - 1 - y), 0) * 255.0 + 0.5); }
int cell(int v, int count) {
    // 0x504500: half a block, whole blocks, and what is left the last one's.
    int first = uBlock / 2;
    return v < first ? 0 : min(1 + (v - first) / uBlock, count - 1);
}
void main() {
    ivec2 p = ivec2(int(gl_FragCoord.x), uSize.y - 1 - int(gl_FragCoord.y));
    ivec4 c;
    if (uBlock > 0) {
        c = at(cell(p.x, uSrcSize.x), cell(p.y, uSrcSize.y));
    } else if (uSrcSize == uSize) {
        c = at(p.x, p.y);
    } else if (uSize.x * 4 < uSrcSize.x || uSize.y * 4 < uSrcSize.y) {
        // 0x58d700: the mean of the whole pixels one stands for.
        vec2 ratio = vec2(uSrcSize) / vec2(uSize);
        ivec2 n = max(ivec2(ratio), ivec2(1));
        ivec2 from = ivec2(vec2(p) * ratio);
        c = ivec4(0);
        for (int y = 0; y < n.y; ++y)
            for (int x = 0; x < n.x; ++x) c += at(from.x + x, from.y + y);
        c /= n.x * n.y;
    } else {
        // 0x58d8d0: between four pixels in 1/32768ths; past the last column or row 0x58cca0 hands out the first again.
        ivec2 pos = p * ((uSrcSize << 15) / uSize);
        ivec2 i = pos >> 15, f = pos & 0x7fff, g = 0x8000 - f;
        bool right = i.x < uSrcSize.x - 1, below = i.y < uSrcSize.y - 1;
        ivec4 a = at(i.x, i.y);
        ivec4 b = right ? at(i.x + 1, i.y) : a;
        ivec4 d = below ? at(i.x, i.y + 1) : a;
        ivec4 e = right && below ? at(i.x + 1, i.y + 1) : a;
        c = (a * ((g.x * g.y) >> 15) + b * ((f.x * g.y) >> 15) + d * ((g.x * f.y) >> 15) + e * ((f.x * f.y) >> 15)) >> 15;
    }
    vec3 rgb = vec3(c.rgb) / 255.0;
    if (uAlpha < 1.0) rgb = mix(texelFetch(uNext, ivec2(gl_FragCoord.xy), 0).rgb, rgb, uAlpha);
    outColor = vec4(rgb, 1.0);
}
)";

// An FE script's screen wipe: the old frame over the new one, premultiplied, its weight going
// as in kTransitionFs (the mask's bright parts clear first).
const char* kScreenWipeFs = R"(#version 300 es
precision mediump float;
in vec2 vUv;
uniform sampler2D uPrev;
uniform sampler2D uMask;
uniform float uT;
uniform int uHasMask;
out vec4 outColor;
void main() {
    float k = uT;
    if (uHasMask == 1) {
        float m = texture(uMask, vec2(vUv.x, 1.0 - vUv.y)).r * 255.0;
        k = clamp((floor(512.0 * uT) - 256.0 + m) / 256.0, 0.0, 1.0);
    }
    vec4 a = texture(uPrev, vUv);
    outColor = vec4(a.rgb * (1.0 - k), 1.0 - k);
}
)";

GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetShaderInfoLog(s, sizeof(buf), nullptr, buf);
        fail(std::string("shader compile failed: ") + buf);
    }
    return s;
}

GLuint link(const char* vs, const char* fs) {
    GLuint p = glCreateProgram();
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char buf[2048];
        glGetProgramInfoLog(p, sizeof(buf), nullptr, buf);
        fail(std::string("shader link failed: ") + buf);
    }
    return p;
}

void setTexParams(GLint filter) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

bool isWide(uint32_t cp) {
    return (cp >= 0x3000 && cp <= 0x9FFF) || (cp >= 0xFF00 && cp <= 0xFFEF);
}

// Whether Shift-JIS has the character as two bytes (all but ASCII and the half-width kana): the
// engine's text is Shift-JIS, and a UTF-8 game's ’ takes a whole cell on PC too (Amakano 2). A
// character given by its Unicode code (`\$n;`) is measured by Windows' code page 932 conversion
// (amakanoPE.exe 0x581980 -> WideCharToMultiByte), which also maps a few by best fit.
bool sjisDoubleByte(uint32_t cp) {
    if (cp < 0x80 || (cp >= 0xFF61 && cp <= 0xFF9F) || cp == 0xFFFD) return false;
    switch (cp) {
    case 0x2014: case 0x2016: case 0x2212: case 0x301C: case 0x00A2: case 0x00A3: case 0x00AC:
        return true;
    default:
        break;
    }
    if (isWide(cp)) return true;
    thread_local std::unordered_map<uint32_t, bool> known;
    if (auto it = known.find(cp); it != known.end()) return it->second;
    std::string u;
    if (cp < 0x800) {
        u += static_cast<char>(0xC0 | (cp >> 6));
    } else if (cp < 0x10000) {
        u += static_cast<char>(0xE0 | (cp >> 12));
        u += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    } else {
        u += static_cast<char>(0xF0 | (cp >> 18));
        u += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        u += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    }
    u += static_cast<char>(0x80 | (cp & 0x3F));
    const std::string s = utf8ToSjis(u);
    return known[cp] = s.size() == 2;
}


// The engine's image `mode` (kcImage at 0x543040 / 0x543220 / 0x5431c0), rewriting the pixels
// in place, alpha untouched. 1 mono: Y = trunc(.298912 R) + trunc(.586611 G) + trunc(.114478 B)
// (per-channel 256-entry tables of float products); 2 sepia: that Y as R + 30, G + 5, B - 35,
// clamped; 3 np: 255 - each channel.
void engineColorMode(cs2::RgbaImage& img, int mode) {
    if (mode < 1 || mode > 3) return;
    uint8_t tr[256], tg[256], tb[256];
    for (int i = 0; i < 256; ++i) {
        tr[i] = static_cast<uint8_t>(static_cast<int>(static_cast<float>(i) * 0.298911988735199f));
        tg[i] = static_cast<uint8_t>(static_cast<int>(static_cast<float>(i) * 0.5866109728813171f));
        tb[i] = static_cast<uint8_t>(static_cast<int>(static_cast<float>(i) * 0.11447799950838089f));
    }
    for (size_t i = 0; i + 3 < img.pixels.size(); i += 4) {
        uint8_t* p = &img.pixels[i];
        if (mode == 3) {
            p[0] = 255 - p[0], p[1] = 255 - p[1], p[2] = 255 - p[2];
            continue;
        }
        const int y = static_cast<uint8_t>(tr[p[0]] + tg[p[1]] + tb[p[2]]);
        if (mode == 1) {
            p[0] = p[1] = p[2] = static_cast<uint8_t>(y);
        } else {
            p[0] = static_cast<uint8_t>(std::min(y + 30, 255));
            p[1] = static_cast<uint8_t>(std::min(y + 5, 255));
            p[2] = static_cast<uint8_t>(std::max(y - 35, 0));
        }
    }
}

constexpr float kHideFrom = 6;  // screens of particles from which it is worth finding out what hides them

}  // namespace

StageRenderer::StageRenderer(const cs2::AssetIndex& assets, Bytes font, Options options)
    : assets_(assets), opt_(options), font_(std::make_unique<FontAtlas>(std::move(font), opt_.fontFace)) {
    cur_ = font_.get();
    savings_ = std::getenv("NYAN_CS2_PLAIN") == nullptr;
    textAround_ = opt_.textAround;
    textRightDown_ = opt_.textRightDown;
    quadProgram_ = link(kQuadVs, kQuadFs);
    uTarget_ = glGetUniformLocation(quadProgram_, "uTarget");
    uRhw_ = glGetUniformLocation(quadProgram_, "uRhw");
    uMode_ = glGetUniformLocation(quadProgram_, "uMode");
    uTex_ = glGetUniformLocation(quadProgram_, "uTex");
    uPremul_ = glGetUniformLocation(quadProgram_, "uPremul");
    uTex2_ = glGetUniformLocation(quadProgram_, "uTex2");
    uOutPremul_ = glGetUniformLocation(quadProgram_, "uOutPremul");
    uAlphaTest_ = glGetUniformLocation(quadProgram_, "uAlphaTest");
    uMix_ = glGetUniformLocation(quadProgram_, "uMix");
    uScreenMask_ = glGetUniformLocation(quadProgram_, "uScreenMask");
    uHasScreenMask_ = glGetUniformLocation(quadProgram_, "uHasScreenMask");
    uMaskRect_ = glGetUniformLocation(quadProgram_, "uMaskRect");
    uMaskChannel_ = glGetUniformLocation(quadProgram_, "uMaskChannel");
    uMaskBeside_ = glGetUniformLocation(quadProgram_, "uMaskBeside");
    plainProgram_ = link(kQuadVs, kPlainFs);
    uPlainTarget_ = glGetUniformLocation(plainProgram_, "uTarget");
    uPlainRhw_ = glGetUniformLocation(plainProgram_, "uRhw");
    glUseProgram(plainProgram_);
    glUniform1i(glGetUniformLocation(plainProgram_, "uTex"), 0);
    flatProgram_ = link(kFlatVs, kFlatFs);
    uFlatTarget_ = glGetUniformLocation(flatProgram_, "uTarget");
    glUseProgram(flatProgram_);
    glUniform1i(glGetUniformLocation(flatProgram_, "uTex"), 0);
    hideProgram_ = link(kQuadVs, kHideFs);  // (the vertices as the pictures' own)
    uHideTarget_ = glGetUniformLocation(hideProgram_, "uTarget");
    uHideRhw_ = glGetUniformLocation(hideProgram_, "uRhw");
    uHideSolid_ = glGetUniformLocation(hideProgram_, "uSolid");
    glUseProgram(hideProgram_);
    glUniform1i(glGetUniformLocation(hideProgram_, "uTex"), 0);
    transitionProgram_ = link(kTransitionVs, kTransitionFs);
    uPrev_ = glGetUniformLocation(transitionProgram_, "uPrev");
    uNext_ = glGetUniformLocation(transitionProgram_, "uNext");
    uMask_ = glGetUniformLocation(transitionProgram_, "uMask");
    uT_ = glGetUniformLocation(transitionProgram_, "uT");
    uKind_ = glGetUniformLocation(transitionProgram_, "uKind");
    uHasMask_ = glGetUniformLocation(transitionProgram_, "uHasMask");
    uHard_ = glGetUniformLocation(transitionProgram_, "uHard");
    wipeProgram_ = link(kTransitionVs, kScreenWipeFs);
    uWipePrev_ = glGetUniformLocation(wipeProgram_, "uPrev");
    uWipeMask_ = glGetUniformLocation(wipeProgram_, "uMask");
    uWipeT_ = glGetUniformLocation(wipeProgram_, "uT");
    uWipeHasMask_ = glGetUniformLocation(wipeProgram_, "uHasMask");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offsetof(Vertex, r)));
    glBindVertexArray(0);
    glGenVertexArrays(1, &emptyVao_);

    glGenRenderbuffers(1, &sceneStencil_);
    glBindRenderbuffer(GL_RENDERBUFFER, sceneStencil_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, opt_.virtualWidth, opt_.virtualHeight);
    for (Target* t : {&scene_, &prev_, &display_, &fadeOld_, &fadeNew_, &fadeMix_, &lastFrame_, &base_, &faces_}) {
        glGenTextures(1, &t->tex);
        glBindTexture(GL_TEXTURE_2D, t->tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, opt_.virtualWidth, opt_.virtualHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     nullptr);
        setTexParams(GL_LINEAR);
        glGenFramebuffers(1, &t->fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
        if (t == &scene_) {
            bindScene();
        } else if (t == &fadeOld_ || t == &fadeNew_ || t == &faces_) {
            glGenRenderbuffers(1, &t->stencil);
            glBindRenderbuffer(GL_RENDERBUFFER, t->stencil);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, opt_.virtualWidth, opt_.virtualHeight);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, t->stencil);
        }
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

StageRenderer::~StageRenderer() {
    trimCache();
    for (auto& e : emotes_) {
        if (e.tex) glDeleteTextures(1, &e.tex);
    }
    for (auto& f : emoteFades_) {
        glDeleteTextures(1, &f.a);
        glDeleteTextures(1, &f.b);
    }
    if (surface_.fbo) {
        glDeleteFramebuffers(1, &surface_.fbo);
        glDeleteTextures(1, &surface_.tex);
    }
    for (Target* t : {&masked_, &flat_}) {
        if (!t->fbo) continue;
        glDeleteFramebuffers(1, &t->fbo);
        glDeleteTextures(1, &t->tex);
    }
    for (Target* t : {&scene_, &prev_, &display_, &fadeOld_, &fadeNew_, &fadeMix_, &lastFrame_, &base_, &faces_, &between_, &settled_, &flipNew_}) {
        glDeleteFramebuffers(1, &t->fbo);
        glDeleteTextures(1, &t->tex);
        if (t->stencil) glDeleteRenderbuffers(1, &t->stencil);
    }
    glDeleteBuffers(1, &vbo_);
    if (ebo_) glDeleteBuffers(1, &ebo_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteVertexArrays(1, &emptyVao_);
    glDeleteProgram(quadProgram_);
    glDeleteProgram(plainProgram_);
    glDeleteProgram(flatProgram_);
    glDeleteProgram(hideProgram_);
    glDeleteRenderbuffers(1, &sceneStencil_);
    glDeleteProgram(transitionProgram_);
    if (mosaicProgram_) glDeleteProgram(mosaicProgram_);
    dropMosaic();
    glDeleteProgram(wipeProgram_);
    if (movieTex_) glDeleteTextures(1, &movieTex_);
    for (auto& [n, v] : planeVideos_) {
        if (v.tex) glDeleteTextures(1, &v.tex);
    }
}

void StageRenderer::trimCache() {
    for (auto& [name, t] : textures_) glDeleteTextures(1, &t.id);
    textures_.clear();
    lru_.clear();
    textureBytes_ = 0;
    if (ahead_) ahead_->clear();
    if (picturesAhead_) picturesAhead_->clear();
    undrawn_.clear();
}

void StageRenderer::evict() {
    if (textureBytes_ > opt_.textureBudgetBytes) direct();  // what is recorded may use them
    while (textureBytes_ > opt_.textureBudgetBytes && lru_.size() > 1) {
        const std::string& victim = lru_.back();
        auto it = textures_.find(victim);
        if (it != textures_.end()) {
            textureBytes_ -= it->second.bytes;
            glDeleteTextures(1, &it->second.id);
            textures_.erase(it);
        }
        lru_.pop_back();
    }
}

bool StageRenderer::captureBase(const cs2::Stage& stage, int32_t plane, uint64_t frame) {
    // The plane's window in the shared surface and what is cut from it: native 116's copy of
    // (window + base - pos), the size less the window's corner (sscript, Happiness 2
    // 0x079a40..0x079e9e: record +716, +112, +124, +256). The size is the plane's own (`pl N w h`),
    // a colour plane's (0x01dce9 writes the same +256 / +260) or vram.xml's; a plane without any
    // has 0 and leaves nothing. sscript also adds the plane's own shift (+136, vram.xml's), 0 in
    // both games that take a plane.
    cs2::Stage flatStage = stage;
    const auto pit = flatStage.planes.find(plane);
    auto win = vramWindow(stage, plane);
    if (pit != flatStage.planes.end()) {
        cs2::Plane& p = pit->second;
        if (!win) win = std::array<int32_t, 4>{0, 0, p.width, p.height};
        if (p.fill) (*win)[2] = p.fillWidth, (*win)[3] = p.fillHeight;
        // The surface holds only the image slots' pictures: neither the colour plane that stands in
        // for the plane nor its clip is in it (sscript 0x097efb places every loaded slot).
        p.fill = false;
        p.video.clear();
    }
    if (!win) return false;
    const int w = (*win)[2] - (*win)[0], h = (*win)[3] - (*win)[1];
    if (w <= 0 || h <= 0) return false;
    const PlaneXform at = planeXform(stage, plane, cs2::Moment{frame});
    PlaneXform flat;
    flat.posX = std::trunc(at.posX) - std::trunc(at.baseX);
    flat.posY = std::trunc(at.posY) - std::trunc(at.baseY);
    flush();
    glBindFramebuffer(GL_FRAMEBUFFER, base_.fbo);
    glViewport(0, 0, opt_.virtualWidth, opt_.virtualHeight);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(opt_.virtualWidth, opt_.virtualHeight);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, opt_.virtualHeight - h, w, h);
    // Every plane's pictures that lie in the window: Happiness 2 takes plane 16, whose window is
    // planes 2 to 5's four.
    std::vector<PlaneItem> items = windowItems(stage, ownItems(stage), plane, *win);
    sortByDepth(items);
    if (!items.empty()) drawPlaneContent(flatStage, plane, items, flat, cs2::Moment{frame}, false);
    flush();
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    haveBase_ = true;
    ++textureWrites_;
    return true;
}

// "name|load=w,h[,w2,h2]|blur=x,y|mode=nn": the image as the engine's load leaves it: resized
// to a w x h canvas (cs2::resizeAtLoad), then blurred (cs2::blurImage), REBELLIONS' then resized again
// to w2 x h2, then each `mode` conversion in turn (engineColorMode).
struct StageRenderer::PictureName {
    std::string file;
    int blurX = 0, blurY = 0;
    int loadW = 0, loadH = 0, loadW2 = 0, loadH2 = 0;
    std::string colorModes;
    bool canvas = false;  // "|canvas": the frame placed on its whole canvas (texture coordinates span it)

    explicit PictureName(const std::string& name) : file(name) {
        auto bar = file.find('|');
        if (bar == std::string::npos) return;
        if (auto l = file.find("|load=", bar); l != std::string::npos) {
            std::sscanf(file.c_str() + l + 6, "%d,%d,%d,%d", &loadW, &loadH, &loadW2, &loadH2);
        }
        if (auto b = file.find("|blur=", bar); b != std::string::npos) std::sscanf(file.c_str() + b + 6, "%d,%d", &blurX, &blurY);
        if (auto m = file.find("|mode=", bar); m != std::string::npos) {
            colorModes = file.substr(m + 6, file.find('|', m + 6) - (m + 6));
        }
        canvas = file.find("|canvas", bar) != std::string::npos;
        file = file.substr(0, bar);
    }
};

StageRenderer::Picture StageRenderer::finishPicture(cs2::RgbaImage px, const cs2::HgFrame& f, const PictureName& name, bool blockShrink) {
    Picture t;
    t.offsetX = f.offsetX;
    t.offsetY = f.offsetY;
    t.baseX = f.baseX, t.baseY = f.baseY;
    t.canvasW = static_cast<int32_t>(f.totalWidth), t.canvasH = static_cast<int32_t>(f.totalHeight);
    t.attributes = f.attributes;
    if (name.loadW > 0 && name.loadH > 0) {
        // The canvas, else the frame (native 714: kcImage 0x5439f0), as sscript sized it by.
        if (t.canvasW <= 0 || t.canvasH <= 0) t.canvasW = static_cast<int32_t>(px.width), t.canvasH = static_cast<int32_t>(px.height);
        cs2::resizeAtLoad(px, t.offsetX, t.offsetY, t.baseX, t.baseY, t.canvasW, t.canvasH, &t.attributes, name.loadW, name.loadH, blockShrink);
    }
    if (name.blurX > 0 || name.blurY > 0) {
        cs2::blurImage(px, t.offsetX, t.offsetY, t.canvasW, t.canvasH, name.blurX, name.blurY);
        if (name.loadW2 > 0 && name.loadH2 > 0) {
            cs2::resizeAtLoad(px, t.offsetX, t.offsetY, t.baseX, t.baseY, t.canvasW, t.canvasH, &t.attributes, name.loadW2, name.loadH2, blockShrink);
        }
    }
    for (char c : name.colorModes) engineColorMode(px, c - '0');
    if (name.canvas && t.canvasW > 0 && t.canvasH > 0) {
        cs2::RgbaImage full;
        full.width = static_cast<uint32_t>(t.canvasW);
        full.height = static_cast<uint32_t>(t.canvasH);
        full.pixels.assign(static_cast<size_t>(full.width) * full.height * 4, 0);
        for (uint32_t y = 0; y < px.height; ++y) {
            int64_t ty = static_cast<int64_t>(y) + t.offsetY;
            if (ty < 0 || ty >= static_cast<int64_t>(full.height)) continue;
            for (uint32_t x = 0; x < px.width; ++x) {
                int64_t tx = static_cast<int64_t>(x) + t.offsetX;
                if (tx < 0 || tx >= static_cast<int64_t>(full.width)) continue;
                std::memcpy(&full.pixels[(static_cast<size_t>(ty) * full.width + static_cast<size_t>(tx)) * 4],
                            &px.pixels[(static_cast<size_t>(y) * px.width + x) * 4], 4);
            }
        }
        px = std::move(full);
        t.offsetX = t.offsetY = 0;
    }
    t.px = std::move(px);
    return t;
}

namespace {

constexpr size_t kFramesAhead = 6;  // of a small animation

// A large animation's frame (Nekopara's animated event CGs: a full-screen JPEG for each frame drawn).
bool aheadOfFrames(const cs2::HgImage& img, size_t index) {
    const cs2::HgFrame& f = img.frames()[index];
    return img.frames().size() >= 6 && static_cast<uint64_t>(f.width) * f.height >= 512 * 512;
}

}  // namespace

void StageRenderer::prepare(const std::vector<cs2::StageImage>& pictures, uint64_t frame) {
    if (!picturesAhead_) picturesAhead_ = std::make_unique<LoadAhead<Picture>>(3);
    std::vector<std::pair<std::string, LoadAhead<Picture>::Job>> jobs, later;
    for (const auto& img : pictures) {
        bool none = false;
        const std::string suffix = loadSuffix(img, frame, nullptr, nullptr, &none);
        for (const auto& part : img.parts) {
            std::vector<int64_t> ids = {-1};
            if (const cs2::AnmScript* anm = animation(part)) {
                // The frames the script names, the first of them at once and the others after every
                // picture (a large animation's are FrameAhead's).
                ids.clear();
                for (const auto& l : anm->lines) {
                    if (l.op != 0) continue;
                    const bool plain = l.p[0].type != 1 && l.p[0].value >= 0;
                    if (ids.empty() && !plain) break;
                    if (plain && ids.size() < kFramesAhead && std::find(ids.begin(), ids.end(), l.p[0].value) == ids.end()) ids.push_back(l.p[0].value);
                }
            }
            auto ref = assets_.find(part + ".hg3");
            if (none || !ref || ref->archive->loose()) continue;
            for (size_t k = 0; k < ids.size(); ++k) {
                const int64_t frameId = ids[k];
                const std::string name = part + (frameId >= 0 ? "#" + std::to_string(frameId) : std::string()) + suffix;
                if (textures_.count(name) || missingTextures_.count(name)) continue;
                (k == 0 ? jobs : later).emplace_back(name, [ref = *ref, name, frameId, k, block = opt_.blockShrink]() -> std::optional<Picture> {
                    const cs2::HgImage img = frameId < 0 ? cs2::HgImage::parse(ref.archive->read(*ref.entry))
                                                         : cs2::HgImage::open(ref.archive->openEntry(*ref.entry));
                    size_t i = 0;
                    while (frameId >= 0 && i < img.frames().size() && img.frames()[i].id != frameId) ++i;
                    if (i >= img.frames().size() || (k > 0 && aheadOfFrames(img, i))) return std::nullopt;
                    return finishPicture(img.decode(i), img.frames()[i], PictureName(name), block);
                });
            }
        }
    }
    for (auto& j : later) jobs.push_back(std::move(j));
    picturesAhead_->want(std::move(jobs));
}

void StageRenderer::fetch(const cs2::Stage& stage, cs2::Moment at, std::initializer_list<const std::vector<cs2::FesQuad>*> lists) {
    std::vector<std::string> names;
    auto want = [&](const std::string& name) {
        if (name.empty() || name[0] == '@' || textures_.count(name) || missingTextures_.count(name) || undrawn_.count(name)) return;
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    };
    if (!storyHidden_) {
        std::map<int32_t, bool> planes;  // whether each can show anything
        for (cs2::Layer layer : {cs2::Layer::Bg, cs2::Layer::Cg, cs2::Layer::Eg, cs2::Layer::Fg, cs2::Layer::Fw}) {
            for (const auto& [n, img] : stage.layer(layer)) {
                if (img.parts.empty() || img.solid) continue;
                const cs2::MotionState ms = cs2::evaluate(img.motions, at);
                if (!(ms.setVisible >= 0 ? ms.setVisible != 0 : img.visible)) continue;
                if (img.maskChannel == 0 && ms.alpha(img.alpha, at) <= 0) continue;
                auto p = planes.find(img.plane);
                if (p == planes.end()) {
                    const PlaneXform xf = planeXform(stage, img.plane, at);
                    p = planes.emplace(img.plane, xf.visible && xf.alpha > 0).first;
                }
                if (!p->second) continue;
                bool none = false;
                const std::string suffix = loadSuffix(img, at.frame, nullptr, nullptr, &none);
                if (none) continue;
                for (const auto& part : img.parts) {
                    if (!animation(part)) want(part + suffix);
                }
            }
        }
    }
    for (const auto* list : lists) {
        if (!list) continue;
        for (const auto& q : *list) {
            if (q.alpha > 0) want(q.texture);
        }
    }
    if (names.size() < 2) return;  // texture() makes a lone one
    struct Job {
        std::string name;
        cs2::AssetRef ref;
        std::shared_ptr<const cs2::HgImage> sheet;  // of a frame of several
        size_t index = 0;
        std::optional<Picture> made;
    };
    std::vector<Job> jobs;
    for (auto& name : names) {
        std::string file = PictureName(name).file;
        int64_t frameId = -1;
        if (auto hash = file.find('#'); hash != std::string::npos) {
            frameId = std::atoll(file.c_str() + hash + 1);
            file = file.substr(0, hash);
        }
        const auto ref = assets_.find(file + ".hg3");
        if (!ref || ref->archive->loose()) continue;
        if (picturesAhead_ && picturesAhead_->has(name)) continue;
        Job job{std::move(name), *ref, nullptr, 0, std::nullopt};
        if (frameId >= 0) {
            try {
                job.sheet = sheet(*ref);
            } catch (const Error&) {
                continue;  // texture() reports it
            }
            const auto& frames = job.sheet->frames();
            while (job.index < frames.size() && frames[job.index].id != frameId) ++job.index;
            // One the image doesn't have, or a large animation's (FrameAhead has its next ones).
            if (job.index >= frames.size()) continue;
            if (aheadOfFrames(*job.sheet, job.index)) continue;
        }
        jobs.push_back(std::move(job));
    }
    if (jobs.size() < 2) return;
    PhaseTimes::Scope timed(PhaseTimes::Picture);
    std::atomic<size_t> next{0};
    parallelParts(jobs.size(), 1, [&](size_t, size_t) {  // each takes the next, whatever its part
        for (size_t i; (i = next++) < jobs.size();) {
            Job& j = jobs[i];
            try {
                if (!j.sheet) j.sheet = std::make_shared<cs2::HgImage>(cs2::HgImage::parse(j.ref.archive->read(*j.ref.entry)));
                j.made = finishPicture(j.sheet->decode(j.index), j.sheet->frames()[j.index], PictureName(j.name), opt_.blockShrink);
            } catch (const std::exception&) {  // texture() finds out why
            }
        }
    }, 6);
    for (auto& j : jobs) {
        if (j.made) fetched_.emplace(std::move(j.name), std::move(*j.made));
        else undrawn_.insert(std::move(j.name));  // it can't be decoded: texture() says so if it is drawn
    }
}

void StageRenderer::warm(const std::vector<std::shared_ptr<const cs2::EmoteModel>>& models) {
    // A little for each picture drawn, so that it never adds up to a pause.
    constexpr int kUploadBytes = 4 << 20;
    for (const auto& m : models) {
        auto it = std::find_if(emotes_.begin(), emotes_.end(), [&](const EmoteEntry& e) { return e.model == m; });
        if (it == emotes_.end()) {
            if (emotes_.size() >= kEmoteTextures) {
                if (emotes_.back().used == pictures_) break;  // none of those in use goes for a guess
                glDeleteTextures(1, &emotes_.back().tex);
                emotes_.pop_back();
            }
            emotes_.push_front(newEmote(m));
            it = emotes_.begin();
        }
        it->used = pictures_;
        if (it->rows >= m->textureHeight()) continue;
        uploadRows(*it, std::max(1, kUploadBytes / (m->textureWidth() * 4)));
        return;
    }
    if (!picturesAhead_) return;
    std::string name;
    picturesAhead_->each([&](const std::string& n, const Picture&) { name = n; });
    if (!name.empty()) texture(name);
}

const StageRenderer::Texture* StageRenderer::texture(const std::string& name) {
    if (name == kBaseTexture) {
        if (!haveBase_) return nullptr;
        baseTexture_.id = base_.tex;
        baseTexture_.width = opt_.virtualWidth;
        baseTexture_.height = opt_.virtualHeight;
        return &baseTexture_;
    }
    auto it = textures_.find(name);
    if (it != textures_.end()) {
        lru_.splice(lru_.begin(), lru_, it->second.lru);
        return &it->second;
    }
    if (missingTextures_.count(name)) return nullptr;
    PhaseTimes::Scope timed(PhaseTimes::Picture);

    if (!name.empty() && name[0] == '@') {
        // Engine-provided image (save thumbnails).
        int w = 0, h = 0;
        Bytes rgba;
        if (!opt_.externalTexture || !opt_.externalTexture(name, w, h, rgba) || w <= 0 || h <= 0 ||
            rgba.size() != static_cast<size_t>(w) * h * 4) {
            missingTextures_[name] = true;
            return nullptr;
        }
        Texture t;
        t.width = w;
        t.height = h;
        t.bytes = rgba.size();
        glGenTextures(1, &t.id);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        setTexParams(GL_LINEAR);
        ++textureWrites_;
        lru_.push_front(name);
        t.lru = lru_.begin();
        textureBytes_ += t.bytes;
        auto& stored = textures_.emplace(name, t).first->second;
        evict();
        return &stored;
    }

    const PictureName wanted(name);
    std::string file = wanted.file;
    // "name#id" selects the frame with that id from a multi-frame image (UI sheets).
    int64_t frameId = -1;
    if (auto hash = file.find('#'); hash != std::string::npos) {
        frameId = std::atoll(file.c_str() + hash + 1);
        file = file.substr(0, hash);
    }
    auto ref = assets_.find(file + ".hg3");
    if (!ref) {
        missingTextures_[name] = true;
        return nullptr;
    }
    Texture t;
    try {
        Picture pic;
        std::optional<Picture> early;
        if (auto f = fetched_.extract(name)) early = std::move(f.mapped());
        else if (picturesAhead_) early = picturesAhead_->take(name);
        if (early && frameId < 0) {
            pic = std::move(*early);
        } else {
        const std::shared_ptr<const cs2::HgImage> keep =
            frameId >= 0 ? sheet(*ref) : std::make_shared<cs2::HgImage>(cs2::HgImage::parse(ref->archive->read(*ref->entry)));
        const cs2::HgImage& img = *keep;
        size_t index = 0;
        bool found = frameId < 0;
        // Two frames with one id: the first, as the FE frame data (FesInstance::frameInfo) places it.
        // The HG-3 loader walks the frames from the start and stops at the first with the id (Amakano
        // 2's cs2.exe 0x635f20). English releases keep both languages' labels so, the English first
        // (Fruit's and Eden's dialogs showed the Japanese ones).
        for (size_t i = 0; frameId >= 0 && i < img.frames().size(); ++i) {
            if (img.frames()[i].id == frameId) {
                index = i, found = true;
                break;
            }
        }
        if (!found) {
            // A frame id the image doesn't have (an .anm step past its last frame) is no image,
            // not the first frame.
            missingTextures_[name] = true;
            return nullptr;
        }
        const cs2::HgFrame& f = img.frames()[index];
        // A large animation's frames are decoded ahead on another thread, the next ones of the file that aren't loaded.
        cs2::RgbaImage px;
        const size_t frames = img.frames().size();
        if (frameId >= 0 && aheadOfFrames(img, index) && animation(file)) {
            if (!ahead_) ahead_ = std::make_unique<FrameAhead>();
            if (!early) {
                auto made = ahead_->take(img, index);
                px = made ? std::move(*made) : img.decode(index);
            }
            const std::string suffix = name.substr(std::min(name.find('|'), name.size()));
            std::vector<size_t> next;
            for (size_t k = 1; k <= kDecodeAhead && k < frames; ++k) {
                const size_t i = (index + k) % frames;
                if (!textures_.count(file + "#" + std::to_string(img.frames()[i].id) + suffix)) next.push_back(i);
            }
            ahead_->want(keep, next);
        } else if (!early) {
            px = img.decode(index);
        }
        pic = early ? std::move(*early) : finishPicture(std::move(px), f, wanted, opt_.blockShrink);
        }
        t.offsetX = pic.offsetX;
        t.offsetY = pic.offsetY;
        t.width = static_cast<int>(pic.px.width);
        t.height = static_cast<int>(pic.px.height);
        t.baseX = pic.baseX;
        t.baseY = pic.baseY;
        t.canvasW = pic.canvasW;
        t.canvasH = pic.canvasH;
        for (const auto& a : pic.attributes) t.attributes[a.id] = {a.x, a.y};
        t.bytes = pic.px.pixels.size();
        glGenTextures(1, &t.id);
        glBindTexture(GL_TEXTURE_2D, t.id);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t.width, t.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic.px.pixels.data());
        setTexParams(GL_LINEAR);
        ++textureWrites_;
        cs2::recyclePixels(std::move(pic.px.pixels));
    } catch (const Error& e) {
        std::fprintf(stderr, "texture %s: %s\n", name.c_str(), e.what());
        missingTextures_[name] = true;
        return nullptr;
    }
    lru_.push_front(name);
    t.lru = lru_.begin();
    textureBytes_ += t.bytes;
    auto& stored = textures_.emplace(name, t).first->second;
    evict();
    return &stored;
}

std::shared_ptr<const cs2::HgImage> StageRenderer::sheet(const cs2::AssetRef& ref) {
    auto it = std::find_if(sheets_.begin(), sheets_.end(), [&](const auto& s) { return s.first == ref.entry; });
    if (it == sheets_.end()) {
        auto img = std::make_shared<const cs2::HgImage>(cs2::HgImage::open(ref.archive->openEntry(*ref.entry)));
        if (sheets_.size() >= 16) sheets_.pop_back();
        sheets_.insert(sheets_.begin(), {ref.entry, std::move(img)});
    } else if (it != sheets_.begin()) {
        std::rotate(sheets_.begin(), it, it + 1);
    }
    return sheets_.front().second;
}

const StageRenderer::Texture* StageRenderer::userGlyph(uint32_t cp) {
    auto it = opt_.userFontGlyphs.find(cp);
    if (it == opt_.userFontGlyphs.end()) return nullptr;
    return texture(opt_.userFontImage + "#" + std::to_string(it->second));
}

void StageRenderer::drawUserGlyph(const Texture& t, float x, float y, float cell, float alpha) {
    // The frame's canvas is scaled to the character cell, like a full-width glyph of the font size.
    float s = cell / static_cast<float>(std::max(1, std::max(t.canvasW, t.canvasH)));
    quad(Mode::Texture, t.id, {x + t.offsetX * s, y + t.offsetY * s, t.width * s, t.height * s}, 0, 0, 1, 1, 0xFFFFFFFF,
         alpha);
}

void StageRenderer::begin(int targetW, int targetH) {
    targetW_ = static_cast<float>(targetW);
    targetH_ = static_cast<float>(targetH);
    glUseProgram(program_ = quadProgram_);
    glUniform2f(uTarget_, targetW_, targetH_);
    glUniform1i(uTex_, 0);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

namespace {
constexpr int kGrid = cs2::EmoteModel::kGrid;
constexpr size_t kGridPoints = static_cast<size_t>(cs2::EmoteModel::kPoints), kGridIndices = static_cast<size_t>(kGrid * kGrid) * 6;
constexpr size_t kMaxGrids = 65536 / kGridPoints;  // what 16-bit indices reach
}  // namespace

void StageRenderer::bindGridIndices(size_t grids) {
    if (!ebo_) glGenBuffers(1, &ebo_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    if (grids <= gridRoom_) return;
    gridRoom_ = std::min(kMaxGrids, std::max(grids * 2, size_t{128}));
    std::vector<uint16_t> index;
    index.reserve(gridRoom_ * kGridIndices);
    for (size_t g = 0; g < gridRoom_; ++g) {
        for (size_t j = 0; j < static_cast<size_t>(kGrid); ++j) {
            for (size_t i = 0; i < static_cast<size_t>(kGrid); ++i) {
                const size_t k = g * kGridPoints + j * static_cast<size_t>(kGrid + 1) + i, below = k + static_cast<size_t>(kGrid + 1);
                for (size_t p : {k, k + 1, below, k + 1, below + 1, below}) index.push_back(static_cast<uint16_t>(p));
            }
        }
    }
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(index.size() * sizeof(uint16_t)), index.data(), GL_STATIC_DRAW);
}

void StageRenderer::flush() {
    if (batch_.empty()) return;
    if (batchMode_ == Mode::Glyph) {  // upload glyphs rasterised for this batch (whichever font)
        real();  // (an atlas changes as it goes: not for a record)
        font_->flush();
        for (auto& [k, a] : fonts_) {
            if (a) a->flush();
        }
    }
    DrawOp op;
    op.kind = DrawOp::Draw;
    op.mode = static_cast<int32_t>(batchMode_);
    op.tex = batchTex_;
    op.rhw = rhw_;
    op.premul = premul_, op.multiply = multiply_, op.alphaTest = alphaTest_ ? 1 : skipClear_ ? 2 : 0;
    if (screenMask_) {
        op.mask = screenMask_;
        op.maskRect = {screenMaskRect_.x, screenMaskRect_.y, screenMaskRect_.w, screenMaskRect_.h};
        op.maskChannel = screenMaskChannel_;
        op.maskBeside = screenMaskBeside_;
    }
    if (batchMode_ == Mode::Mix) op.tex2 = batchTex2_, op.mix = batchMix_;
    op.grids = static_cast<uint32_t>(batchGrids_);
    op.count = static_cast<uint32_t>(batch_.size());
    op.particle = batchParticle_;
    if (recording_) {
        op.first = static_cast<uint32_t>(list_.vertices.size());
        list_.vertices.insert(list_.vertices.end(), batch_.begin(), batch_.end());
        list_.ops.push_back(op);
    } else {
        run(op, batch_.data());
    }
    batchGrids_ = 0;
    batch_.clear();
}

void StageRenderer::run(const DrawOp& op, const Vertex* vertices) {
    const auto& v = op.v;
    switch (op.kind) {
        case DrawOp::Draw: break;
        case DrawOp::Enable: glEnable(static_cast<GLenum>(v[0])); return;
        case DrawOp::Disable: glDisable(static_cast<GLenum>(v[0])); return;
        case DrawOp::ClearStencil:
            glClearStencil(v[0]);
            glClear(GL_STENCIL_BUFFER_BIT);
            return;
        case DrawOp::StencilFunc: glStencilFunc(static_cast<GLenum>(v[0]), v[1], 0xFF); return;
        case DrawOp::StencilOp:
            glStencilOp(static_cast<GLenum>(v[0]), static_cast<GLenum>(v[1]), static_cast<GLenum>(v[2]));
            return;
        case DrawOp::ColorMask: {
            const GLboolean on = v[0] ? GL_TRUE : GL_FALSE;
            glColorMask(on, on, on, on);
            return;
        }
        case DrawOp::Scissor: glScissor(v[0], v[1], v[2], v[3]); return;
        case DrawOp::Blend:
            glBlendFuncSeparate(static_cast<GLenum>(v[0]), static_cast<GLenum>(v[1]), GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            return;
        case DrawOp::Compose: compose(v[0], v[1]); return;
        case DrawOp::Composed: composeEnd(); return;
    }
    const Mode mode = static_cast<Mode>(op.mode);
    const bool plain = savings_ && mode == Mode::Texture && !op.premul && !op.multiply && !op.alphaTest && !op.mask;
    const bool flat = plain && op.particle == 2 && op.rhw == std::array<float, 3>{0, 0, 1};
    if (const GLuint program = flat ? flatProgram_ : plain ? plainProgram_ : quadProgram_; program != program_) glUseProgram(program_ = program);
    if (flat) {
        glUniform2f(uFlatTarget_, targetW_, targetH_);
    } else if (plain) {
        glUniform2f(uPlainTarget_, targetW_, targetH_);
        glUniform3f(uPlainRhw_, op.rhw[0], op.rhw[1], op.rhw[2]);
    } else {
        glUniform1i(uMode_, op.mode);
        glUniform3f(uRhw_, op.rhw[0], op.rhw[1], op.rhw[2]);
        glUniform1i(uPremul_, op.premul);
        glUniform1i(uOutPremul_, op.multiply);
        glUniform1i(uAlphaTest_, op.alphaTest);
        glUniform1i(uHasScreenMask_, op.mask ? 1 : 0);
    }
    if (op.multiply) glBlendFuncSeparate(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    if (op.mask) {
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, op.mask);
        glUniform1i(uScreenMask_, 1);
        glUniform4f(uMaskRect_, op.maskRect[0], op.maskRect[1], op.maskRect[2], op.maskRect[3]);
        glUniform1i(uMaskChannel_, op.maskChannel);
        glUniform1f(uMaskBeside_, op.maskBeside);
    }
    if (mode == Mode::Mix) {
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, op.tex2);
        glUniform1i(uTex2_, 2);
        glUniform1f(uMix_, op.mix);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, op.tex == kComposed ? flat_.tex : op.tex);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(op.count * sizeof(Vertex)), vertices, GL_STREAM_DRAW);
    if (op.grids > 0) {
        bindGridIndices(op.grids);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(op.grids * kGridIndices), GL_UNSIGNED_SHORT, nullptr);
    } else {
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(op.count));
    }
    if (op.multiply) glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

void StageRenderer::compose(int w, int h) {
    auto& was = composeWas_;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &was.fbo);
    glGetIntegerv(GL_VIEWPORT, was.viewport);
    glGetIntegerv(GL_SCISSOR_BOX, was.scissor);
    was.clip = glIsEnabled(GL_SCISSOR_TEST), was.stencil = glIsEnabled(GL_STENCIL_TEST);
    was.w = targetW_, was.h = targetH_;
    glActiveTexture(GL_TEXTURE0);
    if (!flat_.fbo || flatW_ != w || flatH_ != h) {
        if (flat_.fbo) {
            glDeleteFramebuffers(1, &flat_.fbo);
            glDeleteTextures(1, &flat_.tex);
        }
        glGenTextures(1, &flat_.tex);
        glBindTexture(GL_TEXTURE_2D, flat_.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        setTexParams(GL_LINEAR);
        glGenFramebuffers(1, &flat_.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, flat_.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, flat_.tex, 0);
        flatW_ = w, flatH_ = h;
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, flat_.fbo);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(w, h);
}

void StageRenderer::composeEnd() {
    const auto& was = composeWas_;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(was.fbo));
    glViewport(was.viewport[0], was.viewport[1], was.viewport[2], was.viewport[3]);
    glScissor(was.scissor[0], was.scissor[1], was.scissor[2], was.scissor[3]);
    if (was.clip) glEnable(GL_SCISSOR_TEST);
    if (was.stencil) glEnable(GL_STENCIL_TEST);
    begin(static_cast<int>(was.w), static_cast<int>(was.h));
}

void StageRenderer::state(DrawOp::Kind kind, int32_t a, int32_t b, int32_t c, int32_t d) {
    DrawOp op;
    op.kind = kind;
    op.v = {a, b, c, d};
    if (recording_) list_.ops.push_back(op);
    else run(op, nullptr);
}

void StageRenderer::real() {
    if (!recording_) return;
    recording_ = false;
    startScene();
    const size_t hidden = hideParticles();
    for (size_t i = 0; i < list_.ops.size(); ++i) {
        const DrawOp& op = list_.ops[i];
        const bool behind = i < hidden && op.particle;
        if (behind) glEnable(GL_DEPTH_TEST), glDepthMask(GL_FALSE);
        run(op, list_.vertices.data() + op.first);
        if (behind) glDisable(GL_DEPTH_TEST), glDepthMask(GL_TRUE);
    }
}

// Four corners that go round, as what they cover of a w x h screen, in screens.
static float coveredScreens(std::array<std::array<float, 2>, 4> corners, float w, float h) {
    std::array<std::array<float, 2>, 8> p{}, q{};
    std::copy(corners.begin(), corners.end(), p.begin());
    size_t n = 4;
    for (size_t side = 0; side < 4 && n; ++side) {
        const size_t k = side / 2;
        const auto in = [&](const std::array<float, 2>& v) { return side % 2 ? (k ? h : w) - v[k] : v[k]; };
        size_t m = 0;
        for (size_t i = 0; i < n; ++i) {
            const auto &a = p[i], &b = p[(i + 1) % n];
            const float da = in(a), db = in(b);
            if (da >= 0 && m < q.size()) q[m++] = a;
            if ((da >= 0) != (db >= 0) && m < q.size()) {
                const float t = da / (da - db);
                q[m++] = {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t};
            }
        }
        p = q, n = m;
    }
    float twice = 0;
    for (size_t i = 0; i < n; ++i) twice += p[i][0] * p[(i + 1) % n][1] - p[i][1] * p[(i + 1) % n][0];
    return std::fabs(twice) / (2 * w * h);
}

size_t StageRenderer::hideParticles() {
    if (!(particleScreens_ >= kHideFrom)) return 0;
    const auto& ops = list_.ops;
    size_t last = 0;
    for (size_t i = 0; i < ops.size(); ++i) {
        if (ops[i].particle) last = i + 1;
    }
    // The plain pictures after them that are drawn over what is there with all their alpha.
    std::vector<size_t> over;
    bool stencil = false, covers = true;  // begin()'s blend
    float area = 0;
    for (size_t i = 0; i < ops.size(); ++i) {
        const DrawOp& op = ops[i];
        if (op.kind == DrawOp::Blend) covers = op.v[0] == GL_SRC_ALPHA && op.v[1] == GL_ONE_MINUS_SRC_ALPHA;
        if ((op.kind == DrawOp::Enable || op.kind == DrawOp::Disable) && op.v[0] == GL_STENCIL_TEST) stencil = op.kind == DrawOp::Enable;
        if (i < last || op.kind != DrawOp::Draw || stencil || !covers || op.grids || op.premul || op.multiply || op.alphaTest || op.mask) continue;
        if (op.mode != static_cast<int32_t>(Mode::Texture) && op.mode != static_cast<int32_t>(Mode::Solid)) continue;
        if (op.rhw != std::array<float, 3>{0, 0, 1}) continue;
        const Vertex* v = &list_.vertices[op.first];
        if (!std::all_of(v, v + op.count, [](const Vertex& x) { return x.a >= 1; })) continue;
        for (uint32_t k = 0; k + 6 <= op.count; k += 6, v += 6)
            area += coveredScreens({{{v[0].x, v[0].y}, {v[1].x, v[1].y}, {v[4].x, v[4].y}, {v[2].x, v[2].y}}}, targetW_, targetH_);
        over.push_back(i);
    }
    if (!(area >= 0.1f)) return 0;
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_DEPTH_TEST);
    glDepthRangef(0, 0);  // before all that is drawn
    glUseProgram(program_ = hideProgram_);
    glUniform2f(uHideTarget_, targetW_, targetH_);
    glUniform3f(uHideRhw_, 0, 0, 1);
    glActiveTexture(GL_TEXTURE0);
    size_t next = 0;
    for (size_t i = 0; i < ops.size() && next < over.size(); ++i) {
        const DrawOp& op = ops[i];
        const bool switched = op.kind == DrawOp::Enable || op.kind == DrawOp::Disable;
        if (op.kind == DrawOp::Scissor || (switched && op.v[0] == GL_SCISSOR_TEST)) run(op, nullptr);
        if (i != over[next]) continue;
        ++next;
        glUniform1i(uHideSolid_, op.mode == static_cast<int32_t>(Mode::Solid));
        glBindTexture(GL_TEXTURE_2D, op.tex);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(op.count * sizeof(Vertex)), &list_.vertices[op.first], GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(op.count));
    }
    glDisable(GL_SCISSOR_TEST);
    glDepthRangef(0, 1);
    glDisable(GL_DEPTH_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    return last;
}

void StageRenderer::direct() {
    if (!recording_) return;
    flush();
    real();
}

bool StageRenderer::DrawList::same(const DrawList& o) const {
    // Byte for byte: what differs only in how a number is written (-0) counts as different.
    static_assert(sizeof(DrawOp) == 26 * 4 && sizeof(Vertex) == 8 * 4, "no padding: compared as bytes");
    const auto equal = [](const auto& a, const auto& b) {
        return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0);
    };
    return equal(ops, o.ops) && equal(vertices, o.vertices);
}

void StageRenderer::setSavings(bool on) {
    savings_ = on;
    kept_.tex = 0;
}

void StageRenderer::quad(Mode mode, GLuint tex, const Rect& r, float u0, float v0, float u1, float v1, uint32_t argb,
                         float alpha) {
    if (alpha <= 0.0f) return;
    if (!batch_.empty() && (mode != batchMode_ || (mode != Mode::Solid && tex != batchTex_))) flush();
    batchMode_ = mode;
    batchTex_ = tex;
    float a = ((argb >> 24) & 0xFF) / 255.0f * alpha;
    float cr = ((argb >> 16) & 0xFF) / 255.0f * tone_[0], cg = ((argb >> 8) & 0xFF) / 255.0f * tone_[1],
          cb = (argb & 0xFF) / 255.0f * tone_[2];
    const float st = shear_ * (shearY_ - r.y), sb = shear_ * (shearY_ - r.y - r.h);
    Vertex tl{r.x + st, r.y, u0, v0, cr, cg, cb, a}, tr{r.x + r.w + st, r.y, u1, v0, cr, cg, cb, a};
    Vertex bl{r.x + sb, r.y + r.h, u0, v1, cr, cg, cb, a}, br{r.x + r.w + sb, r.y + r.h, u1, v1, cr, cg, cb, a};
    batch_.insert(batch_.end(), {tl, tr, bl, tr, br, bl});
}

void StageRenderer::quadLR(Mode mode, GLuint tex, const Rect& r, float u0, float v0, float u1, float v1, uint32_t argb,
                           float left, float right) {
    if (left <= 0.0f && right <= 0.0f) return;
    if (!batch_.empty() && (mode != batchMode_ || (mode != Mode::Solid && tex != batchTex_))) flush();
    batchMode_ = mode;
    batchTex_ = tex;
    float a = ((argb >> 24) & 0xFF) / 255.0f;
    float cr = ((argb >> 16) & 0xFF) / 255.0f * tone_[0], cg = ((argb >> 8) & 0xFF) / 255.0f * tone_[1],
          cb = (argb & 0xFF) / 255.0f * tone_[2];
    const float st = shear_ * (shearY_ - r.y), sb = shear_ * (shearY_ - r.y - r.h);
    Vertex tl{r.x + st, r.y, u0, v0, cr, cg, cb, a * left}, tr{r.x + r.w + st, r.y, u1, v0, cr, cg, cb, a * right};
    Vertex bl{r.x + sb, r.y + r.h, u0, v1, cr, cg, cb, a * left}, br{r.x + r.w + sb, r.y + r.h, u1, v1, cr, cg, cb, a * right};
    batch_.insert(batch_.end(), {tl, tr, bl, tr, br, bl});
}

float StageRenderer::placeWipe(std::vector<LaidGlyph>& glyphs, size_t from) {
    // Where each glyph of the new text lies along the wipe (grisaia.exe 0x5488a0): its x in its line
    // from the line's leftmost, plus the lengths of the lines before. Returns the whole length.
    float done = 0, lineMin = 0, lineMax = 0, lineY = 0;
    bool open = false;
    for (size_t i = from; i < glyphs.size(); ++i) {
        LaidGlyph& g = glyphs[i];
        if (g.cp == 0 || g.revealAt >= 0) continue;
        int px = std::max(1, static_cast<int>(std::lround(g.size * viewScale_)));
        float right = g.x + cur_->glyph(g.cp, px).advance;
        if (!open || g.y != lineY) {
            if (open) done += lineMax - lineMin;
            lineMin = g.x, lineMax = right, lineY = g.y, open = true;
        }
        lineMin = std::min(lineMin, g.x);
        lineMax = std::max(lineMax, right);
        g.wipe = g.x - lineMin + done;
    }
    // A ruby glyph is on its base's line (amakanoPlus.exe 0x677730 runs after the ruby is placed and
    // keeps each glyph's line, +0x20): along the wipe from there by its x (fitted: the line's left
    // end is taken from the base glyphs only).
    for (LaidGlyph& g : glyphs) {
        if (g.revealAt < 0 || static_cast<size_t>(g.revealAt) >= glyphs.size()) continue;
        const LaidGlyph& b = glyphs[static_cast<size_t>(g.revealAt)];
        g.wipe = b.wipe < 0 ? -1.0f : b.wipe + (g.x - b.x);
    }
    return open ? done + lineMax - lineMin : 0;
}

float StageRenderer::wipeAlpha(float offset) const {
    // grisaia.exe 0x54cc70: a pixel k past the wipe's trailing edge keeps (ramp[k] + 1) / 256 of its
    // opacity, ramp[k] = 255 - k * 255 / width (0x54c8c0); behind the edge it is whole, past the
    // soft part nothing.
    float k = offset - wipeHead_;
    if (k < 0) return 1.0f;
    if (k >= wipeWidth_) return 0.0f;
    return (255.0f - std::floor(k * 255.0f / wipeWidth_) + 1.0f) / 256.0f;
}

void StageRenderer::quadCorners(Mode mode, GLuint tex, const Vec2 c[4], float u0, float v0, float u1, float v1,
                                uint32_t argb, float alpha) {
    if (alpha <= 0.0f) return;
    if (!batch_.empty() && (mode != batchMode_ || (mode != Mode::Solid && tex != batchTex_))) flush();
    batchMode_ = mode;
    batchTex_ = tex;
    float a = ((argb >> 24) & 0xFF) / 255.0f * alpha;
    float cr = ((argb >> 16) & 0xFF) / 255.0f * tone_[0], cg = ((argb >> 8) & 0xFF) / 255.0f * tone_[1],
          cb = (argb & 0xFF) / 255.0f * tone_[2];
    Vertex tl{c[0].x, c[0].y, u0, v0, cr, cg, cb, a}, tr{c[1].x, c[1].y, u1, v0, cr, cg, cb, a};
    Vertex br{c[2].x, c[2].y, u1, v1, cr, cg, cb, a}, bl{c[3].x, c[3].y, u0, v1, cr, cg, cb, a};
    batch_.insert(batch_.end(), {tl, tr, bl, tr, br, bl});
}

void StageRenderer::quadCorners(Mode mode, GLuint tex, const Vec2 c[4], float u0, float v0, float u1, float v1,
                                const uint32_t argb[4]) {
    if (!batch_.empty() && (mode != batchMode_ || (mode != Mode::Solid && tex != batchTex_))) flush();
    batchMode_ = mode;
    batchTex_ = tex;
    auto vertex = [&](int k, float u, float v) {
        const uint32_t x = argb[k];
        return Vertex{c[k].x, c[k].y, u, v, ((x >> 16) & 0xFF) / 255.0f * tone_[0], ((x >> 8) & 0xFF) / 255.0f * tone_[1],
                      (x & 0xFF) / 255.0f * tone_[2], ((x >> 24) & 0xFF) / 255.0f};
    };
    Vertex tl = vertex(0, u0, v0), tr = vertex(1, u1, v0), br = vertex(2, u1, v1), bl = vertex(3, u0, v1);
    batch_.insert(batch_.end(), {tl, tr, bl, tr, br, bl});
}

// cs2::planePerspective of one point's z, or of each lane's (emitEmote's four points at a time).
template <class T>
static T perspectiveOf(const T& z) {
    float d[sizeof(T) / sizeof(float)];
    std::memcpy(d, &z, sizeof z);
    for (float& v : d) v = cs2::planePerspective(v);
    T s;
    std::memcpy(&s, d, sizeof s);
    return s;
}

template <class T>
std::pair<T, T> StageRenderer::PlaneXform::map(T x, T y) const {
    const T dx = (x - baseX) * scaleX, dy = (y - baseY) * scaleY;
    T vx = posX + dx * m00 + dy * m10, vy = posY + dx * m01 + dy * m11;
    if (perspective) {
        const T s = perspectiveOf<T>(dx * m02 + dy * m12 + posZ * m22);
        vx = posX + (dx * m00 + dy * m10 + posZ * m20) * s, vy = posY + (dx * m01 + dy * m11 + posZ * m21) * s;
    }
    if (!camera) return {vx, vy};
    // cs2.exe 0x5825c0: (v - C) scaled, times the camera's matrix, then C - P added.
    const T ex = (vx - camCX) * camSX, ey = (vy - camCY) * camSY;
    return {camCX - camX + ex * c00 + ey * c10, camCY - camY + ex * c01 + ey * c11};
}

StageRenderer::Vec2 StageRenderer::PlaneXform::apply(float x, float y) const {
    const auto [vx, vy] = map(x, y);
    return {vx, vy};
}

std::array<float, 3> StageRenderer::PlaneXform::rhw() const {
    // A point's 1 / w over what it is at the plane's position's depth. With N the turned plane's
    // normal (the matrix's third row) and V the drawn point less the position, N . (V / s, 1000 -
    // 1000 / s) = posZ gives s = (1000 Nz - N . V) / (1000 Nz - posZ).
    constexpr std::array<float, 3> flat{0, 0, 1};
    if (!perspective || (m02 == 0 && m12 == 0)) return flat;
    const double below = 1000.0 * m22 - posZ;
    if (std::fabs(below) < 1e-3) return flat;  // edge on
    double a = -m20 / below, b = -m21 / below, c = 1000.0 * m22 / below - a * posX - b * posY;
    if (camera) {
        // V in terms of the point after the camera: map()'s last step undone.
        const double det = static_cast<double>(c00) * c11 - static_cast<double>(c01) * c10;
        if (std::fabs(det * camSX * camSY) < 1e-9) return flat;
        const double xx = c11 / det / camSX, xy = -c10 / det / camSX, yx = -c01 / det / camSY, yy = c00 / det / camSY;
        const double ox = static_cast<double>(camCX) - camX, oy = static_cast<double>(camCY) - camY;
        c += a * (camCX - xx * ox - xy * oy) + b * (camCY - yx * ox - yy * oy);
        const double a2 = a * xx + b * yx, b2 = a * xy + b * yy;
        a = a2, b = b2;
    }
    return {static_cast<float>(a), static_cast<float>(b), static_cast<float>(c)};
}

StageRenderer::Perspective::Perspective(StageRenderer& r, const PlaneXform& xf, float scale, float ox, float oy) : r_(r) {
    if (!xf.perspective) return;
    const auto [a, b, c] = xf.rhw();
    if (a == 0 && b == 0) return;
    on_ = true;
    r_.flush();
    r_.rhw_ = {a / scale, b / scale, c - (a * ox + b * oy) / scale};
}

StageRenderer::Perspective::~Perspective() {
    if (!on_) return;
    r_.flush();
    r_.rhw_ = {0, 0, 1};
}

void StageRenderer::planeQuad(Mode mode, GLuint tex, const PlaneXform& xf, const Vec2 p[4], float u0, float v0, float u1,
                              float v1, uint32_t argb, float alpha, float scale, float ox, float oy) {
    const Perspective tilted(*this, xf, scale, ox, oy);
    Vec2 c[4];
    for (int k = 0; k < 4; ++k) {
        const Vec2 v = xf.apply(p[k].x, p[k].y);
        c[k] = {ox + v.x * scale, oy + v.y * scale};
    }
    quadCorners(mode, tex, c, u0, v0, u1, v1, argb, alpha);
}

void StageRenderer::cameraXform(const cs2::Stage& stage, cs2::Moment at, PlaneXform& xf) const {
    auto it = stage.planes.find(cs2::kCameraPlane);
    if (it == stage.planes.end()) return;
    const cs2::Plane& c = it->second;
    cs2::MotionState ms = cs2::evaluate(c.motions, at);
    xf.camX = (ms.hasPos ? ms.x : c.x.at(at)) + ms.dx;
    xf.camY = (ms.hasPos ? ms.y : c.y.at(at)) + ms.dy;
    xf.camSX = (ms.setScaleX >= 0 ? ms.setScaleX : c.scaleX + ms.addScaleX) * ms.scaleX;
    xf.camSY = (ms.setScaleY >= 0 ? ms.setScaleY : c.scaleY + ms.addScaleY) * ms.scaleY;
    auto r = cs2::rotation2x2(c.rotX + ms.rotX, c.rotY + ms.rotY, c.rotation + ms.rotation);
    xf.c00 = r[0], xf.c01 = r[1], xf.c10 = r[2], xf.c11 = r[3];
    // The centre: half the virtual screen (0x57d220: the screen size x 0.5).
    xf.camCX = static_cast<float>(opt_.virtualWidth) * 0.5f;
    xf.camCY = static_cast<float>(opt_.virtualHeight) * 0.5f;
    xf.camera = xf.camX != 0 || xf.camY != 0 || xf.camSX != 1 || xf.camSY != 1 || xf.c00 != 1 || xf.c01 != 0 ||
                xf.c10 != 0 || xf.c11 != 1;
}

StageRenderer::PlaneXform StageRenderer::planeXform(const cs2::Stage& stage, int32_t plane, cs2::Moment at) const {
    PlaneXform xf;
    auto it = stage.planes.find(plane);
    if (it == stage.planes.end()) {
        // Untouched plane: its surface sits where vram.xml puts it.
        auto off = opt_.planeOffsets.find(plane);
        auto o = off == opt_.planeOffsets.end() ? opt_.planeOffset : off->second;
        xf.posX = static_cast<float>(o.first);
        xf.posY = static_cast<float>(o.second);
        cameraXform(stage, at, xf);
        return xf;
    }
    cameraXform(stage, at, xf);
    const cs2::Plane& p = it->second;
    cs2::MotionState ms = cs2::evaluate(p.motions, at);
    xf.baseX = static_cast<float>(p.baseX);
    xf.baseY = static_cast<float>(p.baseY);
    xf.posX = (ms.hasPos ? ms.x : p.x.at(at)) + ms.dx;
    xf.posY = (ms.hasPos ? ms.y : p.y.at(at)) + ms.dy;
    const float rx = p.rotX + ms.rotX, ry = p.rotY + ms.rotY, rz = p.rotation + ms.rotation;
    auto r = cs2::rotation2x2(rx, ry, rz);
    xf.m00 = r[0], xf.m01 = r[1], xf.m10 = r[2], xf.m11 = r[3];
    const float z = p.z.at(at) + ms.dz;
    if (rx != 0 || ry != 0 || z != 0) {
        auto m = cs2::rotation3x3(rx, ry, rz);
        auto tiny = [](float v) { return std::fabs(v) < 1e-6f ? 0.0f : v; };  // half and whole turns
        xf.m02 = tiny(m[2]), xf.m12 = tiny(m[5]), xf.m20 = m[6], xf.m21 = m[7], xf.m22 = m[8];
        xf.posZ = z;
        xf.perspective = xf.m02 != 0 || xf.m12 != 0 || xf.posZ != 0;
    }
    xf.scaleX = (ms.setScaleX >= 0 ? ms.setScaleX : p.scaleX + ms.addScaleX) * ms.scaleX;
    xf.scaleY = (ms.setScaleY >= 0 ? ms.setScaleY : p.scaleY + ms.addScaleY) * ms.scaleY;
    xf.alpha = ms.alpha(p.alpha, at) / 255.0f;
    // An mccfade writes the colour outright, its alpha the opacity (setAlpha above).
    xf.color = ms.hasColor ? (ms.color | 0xFF000000u) : p.color;
    xf.visible = ms.setVisible >= 0 ? ms.setVisible != 0 : p.visible;  // an mcdisp sets it
    return xf;
}

std::string StageRenderer::loadSuffix(const cs2::StageImage& img, uint64_t frame, float* drawX, float* drawY, bool* none) const {
    int16_t bx = img.blurX, by = img.blurY;
    std::string out;
    if (drawX) *drawX = 1, *drawY = 1;
    if (none) *none = false;
    if (img.loadScaled) {
        const cs2::ImageLoad l = cs2::imageLoad(img, frame, opt_.resizeAfterBlur);
        bx = l.blurX, by = l.blurY;
        if (none) *none = l.empty;
        // A picture too large for one texture once resized (Fruit's 600% backgrounds, 6144 x 3456)
        // stays at its size and is drawn scaled, blurred before (fitted: not the engine's order).
        // The limit is a fixed 4096 a side, the same on every device whatever its GL allows.
        constexpr int64_t kMaxSide = 4096;
        const int64_t mw = std::max(l.width, l.width2), mh = std::max(l.height, l.height2);
        if (mw > kMaxSide || mh > kMaxSide) {
            if (drawX) *drawX = l.scaleX, *drawY = l.scaleY;
        } else if (l.width > 0 || l.width2 > 0) {
            const int32_t w = l.width > 0 ? l.width : img.loadCanvasW, h = l.width > 0 ? l.height : img.loadCanvasH;
            out = "|load=" + std::to_string(w) + "," + std::to_string(h);
            if (l.width2 > 0) out += "," + std::to_string(l.width2) + "," + std::to_string(l.height2);
        }
    }
    if (bx > 0 || by > 0) out += "|blur=" + std::to_string(bx) + "," + std::to_string(by);
    if (!img.filterApplied.empty()) out += "|mode=" + img.filterApplied;
    return out;
}

void StageRenderer::drawImage(const cs2::StageImage& img, cs2::Moment at, const PlaneXform& plane, float scale,
                              float ox, float oy, float shiftX, float shiftY, ImageMask* mask) {
    if (!plane.visible) return;
    cs2::MotionState ms = cs2::evaluate(img.motions, at);
    if (!(ms.setVisible >= 0 ? ms.setVisible != 0 : img.visible)) return;  // an mcdisp sets it
    float alpha = ms.alpha(img.alpha, at) / 255.0f * plane.alpha *
                  ((plane.color >> 24) & 0xFF) / 255.0f;
    if (alpha <= 0 && !mask) return;
    // An image slot's picture is as its load left it: resized by the scale its record had then and
    // blurred (cs2::imageLoad), drawn at that size (the engine's draw takes no scale: see
    // cs2::StageImage::loadScaleX); an E-mote bank is drawn at its scale as it goes.
    float loadDrawX = 1, loadDrawY = 1;
    bool none = false;
    const std::string suffix = loadSuffix(img, at.frame, &loadDrawX, &loadDrawY, &none);
    // Resized to nothing: the engine's stretch makes an empty picture (grisaia.exe 0x5441a0 takes
    // the 0-wide result of 0x53d810; Cyanotype 0x594db0 of 0x58d700), which draws nothing.
    if (none) return;
    // `base`: the given canvas point lands on the position instead of the image's own base point
    // (the record's point, on the picture as loaded; a picture drawn scaled instead of resized,
    // too large for a texture, has its own base scaled by as much).
    if (img.baseX != INT32_MIN && !img.parts.empty()) {
        if (const Texture* t0 = texture(img.parts.front() + suffix)) {
            shiftX += static_cast<float>(t0->baseX) * loadDrawX - static_cast<float>(img.baseX);
            shiftY += static_cast<float>(t0->baseY) * loadDrawY - static_cast<float>(img.baseY);
        }
    }
    float ax = (ms.hasPos ? ms.x : img.x.at(at)) + ms.dx + shiftX;
    float ay = (ms.hasPos ? ms.y : img.y.at(at)) + ms.dy + shiftY;
    float sx = (ms.setScaleX >= 0 ? ms.setScaleX : img.scaleX.at(at) / 100.0f + ms.addScaleX) * ms.scaleX;
    float sy = (ms.setScaleY >= 0 ? ms.setScaleY : img.scaleY.at(at) / 100.0f + ms.addScaleY) * ms.scaleY;
    if (img.loadScaled) sx = loadDrawX, sy = loadDrawY;
    // `tone`: each colour channel scaled as the image was loaded; values over 100% saturate (the
    // target clamps before blending, like the engine's min(255, c * pct / 100) table).
    struct ToneScope {
        std::array<float, 3>& t;
        ~ToneScope() { t = {1, 1, 1}; }
    } toneScope{tone_};
    for (int k = 0; k < 3; ++k) {
        tone_[k] = static_cast<float>(img.toneLoaded[k]) / 100.0f * ((plane.color >> (16 - 8 * k)) & 0xFF) / 255.0f;
    }

    if (mask) {
        // The mask's first part, placed as it would be drawn; its bounding box on screen.
        const Texture* t = img.parts.empty() ? nullptr : texture(img.parts.front() + suffix);
        if (!t) return;
        const float rx = static_cast<float>(t->offsetX - t->baseX), ry = static_cast<float>(t->offsetY - t->baseY);
        const float xs[4] = {rx, rx + t->width, rx + t->width, rx};
        const float ys[4] = {ry, ry, ry + t->height, ry + t->height};
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (int k = 0; k < 4; ++k) {
            Vec2 pl = plane.apply(ax + xs[k] * sx, ay + ys[k] * sy);
            float cx = ox + pl.x * scale, cy = oy + pl.y * scale;
            x0 = std::min(x0, cx), y0 = std::min(y0, cy), x1 = std::max(x1, cx), y1 = std::max(y1, cy);
        }
        mask->tex = t->id;
        mask->rect = {x0, y0, x1 - x0, y1 - y0};
        return;
    }

    if (!img.emote.empty()) {
        sweepEmoteFades(at.frame);
        if (img.emotePlayer && img.emoteFading(at.frame)) {
            drawEmoteFade(img, at, plane, scale, ox, oy, ax, ay, sx, sy, alpha);
            return;
        }
        if (img.emotePlayer) {
            if (EmoteEntry* e = emote(img.emotePlayer->modelPtr())) drawEmote(img, *e, at, plane, scale, ox, oy, ax, ay, sx, sy, alpha);
        }
        return;
    }

    // An image slot's picture is drawn unturned: rotation motions on it (`mcrot`, `pend`, ...) only
    // move the engine object's angles, which its draw never reads. sscript's draw call (native 732;
    // Nekopara 0x091450, Fruit 0x06de70, Happiness 2 0x095259, the same in every sscript) passes the
    // angle as the constant 0.0 and transform flag 0, and the plane draws the image without its
    // angle or scale when that flag is 0 (cs2.exe 0x6444b0 -> message 0x11a -> 0x7468c0 keeps the
    // flag at +0x68; the composer 0x7435f0 reads it through 0x746910 and blits plainly; grisaia.exe
    // 0x5c3f30 / 0x5c0d10 the same). Planes and E-mote banks keep their turns.
    // Image-local rect (relative to its anchor) -> plane-local -> screen.
    auto emit = [&](Mode mode, GLuint tex, float rx, float ry, float rw, float rh, uint32_t color) {
        Vec2 c[4];
        float xs[4] = {rx, rx + rw, rx + rw, rx};
        float ys[4] = {ry, ry, ry + rh, ry + rh};
        // `\lr` `\ud` `\r90..270` (StageImage::turn): the image mirrored, then turned, about its
        // base point (cs2.exe 0x61fa50 / 0x6201f0: a point (x, y) from the base goes to (-x, y), (x,
        // -y), then (-y, x) for 90, (-x, -y) for 180, (y, -x) for 270); the texture goes with it.
        if (img.turn) {
            for (int k = 0; k < 4; ++k) {
                float x = xs[k], y = ys[k];
                if (img.turn & 1) x = -x;
                if (img.turn & 2) y = -y;
                switch (img.turn & 0x30) {
                    case 0x10: std::tie(x, y) = std::make_pair(-y, x); break;
                    case 0x20: x = -x, y = -y; break;
                    case 0x30: std::tie(x, y) = std::make_pair(y, -x); break;
                    default: break;
                }
                xs[k] = x, ys[k] = y;
            }
        }
        for (int k = 0; k < 4; ++k) c[k] = {ax + xs[k] * sx, ay + ys[k] * sy};
        planeQuad(mode, tex, plane, c, 0, 0, 1, 1, color, alpha, scale, ox, oy);
    };
    if (img.solid) {
        // A colour fill loads as a picture of its size, resized as any, REBELLIONS' second resize
        // after a blur too (not traced further; its blur is not drawn).
        float w = static_cast<float>(img.solidWidth), h = static_cast<float>(img.solidHeight);
        if (img.loadScaled) {
            const cs2::ImageLoad l = cs2::imageLoad(img, at.frame, opt_.resizeAfterBlur);
            if (l.width > 0) w = static_cast<float>(l.width), h = static_cast<float>(l.height);
            if (l.width2 > 0) w = static_cast<float>(l.width2), h = static_cast<float>(l.height2);
        }
        emit(Mode::Solid, 0, 0, 0, w, h, img.solidColor);
        return;
    }
    // An image of several parts drawn see-through is one image at that opacity: its parts are merged
    // first (Hatsumira's opening sky: a 38% sepia copy of a sky + cloud-layer image would otherwise
    // show the cloud layer's outline wherever both parts stack).
    const bool blurred = suffix.find("|blur=") != std::string::npos;
    const std::string& blurSuffix = suffix;
    if (img.parts.size() > 1 && alpha < 0.999f && !blurred) {
        bool animated = false;
        for (const auto& part : img.parts) animated = animated || animation(part);
        std::vector<std::string> parts = img.parts;
        for (auto& part : parts) part += blurSuffix;
        if (const Texture* t = animated ? nullptr : partsTexture(parts)) {
            flush();
            premul_ = true;
            emit(Mode::Texture, t->id, static_cast<float>(t->offsetX), static_cast<float>(t->offsetY),
                 static_cast<float>(t->width), static_cast<float>(t->height), 0xFFFFFFFF);
            flush();
            premul_ = false;
            return;
        }
    }
    for (size_t k = 0; k < img.parts.size(); ++k) {
        const std::string& part = img.parts[k];
        // Parts with an ANM script (`<name>.anm`) show the frame it last named that the image has
        // (cs2.exe 0x6500e0 changes frames only for an id it finds: Hatsumira's mask_noizu.anm
        // cycles frames 1-4 of a 0-3 image, and the static stays on). Before the script names one,
        // and while it is stopped, the part's own frame.
        const cs2::AnmPlayer* player = img.anm && img.anm->parts == img.parts ? img.anm->player(k) : nullptr;
        if (!player && !(img.anm && img.anm->parts == img.parts) && animation(part)) {
            auto& loose = looseAnm_[part];
            if (!loose) loose = std::make_unique<cs2::AnmPlayer>(animations_[part], 1);
            loose->advance(at.frame);
            player = loose.get();
        }
        const Texture* t = nullptr;
        if (player && !player->shown()) continue;  // DISP 0
        if (player && !player->history().empty()) {
            for (int32_t id : player->history()) {
                if ((t = texture(part + "#" + std::to_string(id) + blurSuffix))) break;
            }
        } else {
            t = texture(part + blurSuffix);
        }
        if (!t) continue;
        emit(Mode::Texture, t->id, static_cast<float>(t->offsetX - t->baseX), static_cast<float>(t->offsetY - t->baseY),
             static_cast<float>(t->width), static_cast<float>(t->height), 0xFFFFFFFF);
    }
}

StageRenderer::EmoteEntry* StageRenderer::emote(const std::shared_ptr<const cs2::EmoteModel>& model) {
    if (!model) return nullptr;
    for (auto it = emotes_.begin(); it != emotes_.end(); ++it) {
        if (it->model != model) continue;
        emotes_.splice(emotes_.begin(), emotes_, it);
        emotes_.front().used = pictures_;
        uploadRows(emotes_.front(), model->textureHeight());
        return &emotes_.front();
    }
    emotes_.push_front(newEmote(model));
    uploadRows(emotes_.front(), model->textureHeight());
    // A scene shows at most a handful of characters; older textures are dropped.
    if (emotes_.size() > kEmoteTextures) direct();  // what is recorded may use them
    while (emotes_.size() > kEmoteTextures) {
        if (emotes_.back().tex) glDeleteTextures(1, &emotes_.back().tex);
        emotes_.pop_back();
    }
    return &emotes_.front();
}

StageRenderer::EmoteEntry StageRenderer::newEmote(const std::shared_ptr<const cs2::EmoteModel>& model) {
    PhaseTimes::Scope timed(PhaseTimes::Load);
    EmoteEntry e;
    e.model = model;
    e.used = pictures_;
    glGenTextures(1, &e.tex);
    glBindTexture(GL_TEXTURE_2D, e.tex);
    setTexParams(GL_LINEAR);
    return e;
}

void StageRenderer::uploadRows(EmoteEntry& e, int rows) {
    const int w = e.model->textureWidth(), h = e.model->textureHeight();
    rows = std::min(rows, h - e.rows);
    if (rows <= 0) return;
    PhaseTimes::Scope timed(PhaseTimes::Load);
    glBindTexture(GL_TEXTURE_2D, e.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    const uint8_t* px = e.model->rgba().data();
    if (e.rows == 0) glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rows == h ? px : nullptr);
    if (rows < h) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, e.rows, w, rows, GL_RGBA, GL_UNSIGNED_BYTE, px + static_cast<size_t>(e.rows) * w * 4);
    }
    e.rows += rows;
    ++textureWrites_;
}

void StageRenderer::BankPose::look(const cs2::EmotePlayer& p, cs2::Moment at) {
    const cs2::EmoteAhead* way = at.part > 0 ? p.ahead(at.frame) : nullptr;
    if (way) way->at(at.part, inputs);
    else p.model().inputs(p.values(), inputs);
}

StageRenderer::BankPose& StageRenderer::bankPose(const std::shared_ptr<cs2::EmotePlayer>& player) {
    for (auto& b : bankPoses_) {
        if (b.player.lock() == player) return b;
    }
    std::erase_if(bankPoses_, [&](const BankPose& b) { return b.player.expired() || b.used + 60 < pictures_; });
    bankPoses_.emplace_front().player = player;
    return bankPoses_.front();
}

void StageRenderer::poseAhead(const cs2::Stage& stage, cs2::Moment at) {
    if (at.part <= 0) return;
    struct Job {
        BankPose* bank;
        std::shared_ptr<const cs2::EmotePlayer> player;
    };
    std::vector<Job> jobs;
    for (auto& b : bankPoses_) {
        if (b.used + 1 != pictures_) continue;
        auto player = b.player.lock();
        const auto& banks = stage.layer(cs2::Layer::Mpl);
        if (!player || std::none_of(banks.begin(), banks.end(), [&](const auto& i) {
                return i.second.emotePlayer == player && i.second.visible && !i.second.emoteFading(at.frame);
            })) {
            continue;
        }
        b.look(*player, at);
        if (!player->model().evaluated(b.inputs, 0, b.pose)) jobs.push_back({&b, std::move(player)});
    }
    if (jobs.size() < 2) return;
    PhaseTimes::Scope timed(PhaseTimes::Pose);
    if (!posers_) posers_ = std::make_unique<SideBySide>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u) - 1);
    posers_->run(jobs.size(), [&](size_t k) { jobs[k].player->model().evaluate(jobs[k].bank->inputs, 0, jobs[k].bank->pose); });
}

void StageRenderer::drawEmote(const cs2::StageImage& img, EmoteEntry& e, cs2::Moment at, const PlaneXform& plane,
                              float scale, float ox, float oy, float ax, float ay, float sx, float sy, float alpha) {
    // The pose, as triangles over each part's grid: model space -> screen (cs2.exe 0x574070: the
    // model at the anchor plus the profile's offset plus #scaleoffset x (1 - zoom), scaled by #scale
    // x zoom; the bank's x zoom serves both axes) -> plane.
    (void)sy;
    const float zoom = sx;
    const float ex = static_cast<float>(img.emoteX) + img.emoteScaleOffX * (1.0f - zoom);
    const float ey = static_cast<float>(img.emoteY) + img.emoteScaleOffY * (1.0f - zoom);
    const float k = img.emoteScale * zoom;
    // The bank's turn: the model's root layer turned about its origin (emotedriver 0x1001bb90:
    // degrees as node 0's angle, the layers' convention), before scale and placement.
    const float deg = img.rotation + cs2::evaluate(img.motions, at).rotation;
    const float rc = std::cos(deg * 3.14159265f / 180.0f), rs = std::sin(deg * 3.14159265f / 180.0f);
    PhaseTimes::Scope timed(PhaseTimes::Pose);
    BankPose& b = bankPose(img.emotePlayer);
    b.used = pictures_;
    b.look(*img.emotePlayer, at);
    e.model->evaluate(b.inputs, 0, b.pose);
    const Perspective tilted(*this, plane, scale, ox, oy);
    emitEmote(e, b.pose, [&](auto x, auto y) {
        const auto tx = rc * x - rs * y, ty = rs * x + rc * y;
        const auto [px, py] = plane.map(ax + ex + tx * k, ay + ey + ty * k);
        return std::pair(ox + px * scale, oy + py * scale);
    }, tone_, alpha, true);
}

template <class ToScreen>
void StageRenderer::emitEmote(const EmoteEntry& e, const cs2::EmoteModel::Pose& pose, const ToScreen& toScreen,
                              std::array<float, 3> tone, float alpha, bool stencils) {
    const float tw = static_cast<float>(e.model->textureWidth()), th = static_cast<float>(e.model->textureHeight());
    if (!batch_.empty() && (batchMode_ != Mode::Texture || batchTex_ != e.tex || batchGrids_ == 0)) flush();
    batchMode_ = Mode::Texture;
    batchTex_ = e.tex;
    // An image a clip layer cuts: its grid's triangles, each cut along the sides of the rectangle.
    // False: it is all inside.
    auto cut = [&](const cs2::EmoteModel::Draw& d, float a) {
        const std::array<float, 4>& box = pose.clips[static_cast<size_t>(d.clip)];
        const float *x = pose.x(d), *y = pose.y(d);
        constexpr int n = kGrid;
        const auto [x0, x1] = std::minmax_element(x, x + kGridPoints);
        const auto [y0, y1] = std::minmax_element(y, y + kGridPoints);
        if (*x0 >= box[0] && *y0 >= box[1] && *x1 <= box[2] && *y1 <= box[3]) return false;
        if (*x0 >= box[2] || *y0 >= box[3] || *x1 <= box[0] || *y1 <= box[1] || box[0] >= box[2] || box[1] >= box[3]) return true;
        flush();
        struct Point {
            float x, y, u, v;
        };
        std::vector<Point> shape, kept;
        auto triangle = [&](int p, int q, int r) {
            shape.clear();
            for (int k : {p, q, r}) {
                shape.push_back({x[k], y[k], (d.icon->left + d.icon->width * static_cast<float>(k % (n + 1)) / n) / tw,
                                 (d.icon->top + d.icon->height * static_cast<float>(k / (n + 1)) / n) / th});
            }
            for (int side = 0; side < 4 && !shape.empty(); ++side) {
                auto inside = [&](const Point& o) {  // how far in
                    const float at = side % 2 ? o.y : o.x;
                    return side < 2 ? at - box[static_cast<size_t>(side)] : box[static_cast<size_t>(side)] - at;
                };
                kept.clear();
                for (size_t k = 0; k < shape.size(); ++k) {
                    const Point &s = shape[k], &e = shape[(k + 1) % shape.size()];
                    const float ds = inside(s), de = inside(e);
                    if (ds >= 0) kept.push_back(s);
                    if ((ds >= 0) != (de >= 0)) {
                        const float t = ds / (ds - de);
                        kept.push_back({s.x + (e.x - s.x) * t, s.y + (e.y - s.y) * t, s.u + (e.u - s.u) * t, s.v + (e.v - s.v) * t});
                    }
                }
                shape.swap(kept);
            }
            for (size_t k = 2; k < shape.size(); ++k) {
                for (const Point& o : {shape[0], shape[k - 1], shape[k]}) {
                    const auto [px, py] = toScreen(o.x, o.y);
                    batch_.push_back({px, py, o.u, o.v, tone[0], tone[1], tone[2], a});
                }
            }
        };
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const int k = j * (n + 1) + i, below = k + n + 1;
                triangle(k, k + 1, below);
                triangle(k + 1, below + 1, below);
            }
        }
        flush();
        return true;
    };
    auto emit = [&](const cs2::EmoteModel::Draw& d, float a) {
        if (d.clip >= 0 && cut(d, a)) return;
        if (batchGrids_ == kMaxGrids) flush();
        // Four points at a time (GCC / Clang vector extensions: SSE or NEON), the same arithmetic as one.
        typedef float F4 __attribute__((vector_size(16)));
        constexpr int n = kGrid, kStride = cs2::EmoteModel::kStride;
        float sx[kStride], sy[kStride], us[n + 1], vs[n + 1];
        const float *x = pose.x(d), *y = pose.y(d);
        for (int k = 0; k < kStride; k += 4) {
            F4 px, py;
            std::memcpy(&px, x + k, sizeof px);
            std::memcpy(&py, y + k, sizeof py);
            const auto [qx, qy] = toScreen(px, py);
            std::memcpy(sx + k, &qx, sizeof qx);
            std::memcpy(sy + k, &qy, sizeof qy);
        }
        for (int i = 0; i <= n; ++i) {
            us[i] = (d.icon->left + d.icon->width * static_cast<float>(i) / n) / tw;
            vs[i] = (d.icon->top + d.icon->height * static_cast<float>(i) / n) / th;
        }
        const size_t at = batch_.size();
        batch_.resize(at + kGridPoints);
        Vertex* v = batch_.data() + at;
        for (int j = 0, k = 0; j <= n; ++j) {
            for (int i = 0; i <= n; ++i, ++k) v[k] = {sx[k], sy[k], us[i], vs[j], tone[0], tone[1], tone[2], a};
        }
        ++batchGrids_;
    };
    for (const auto& d : pose.draws) {
        const float a = alpha * d.opacity;
        if (a <= 0 || d.maskOnly) continue;
        if ((d.blend == 3) != multiply_) {
            flush();
            multiply_ = d.blend == 3;
        }
        if (stencils && d.stencilCount > 0) {
            // emotedriver.dll's stencil back end (0x10062cb0, 0x10062f70, 0x10063220, 0x100633b0): the
            // stencil cleared, each mask's images drawn unseen (depth always failing, z-fail raising the
            // stencil where it equals the masks so far, alpha test over 64/255), then the image where it
            // equals their count. Cut-outs come last and lower it, from 1 up so there is room.
            const auto* masks = &pose.stencils[d.stencilAt];
            const bool cutOuts = std::any_of(masks, masks + d.stencilCount, [](const auto& s) { return s.mode == 2; });
            flush();
            const bool mul = multiply_;
            multiply_ = false;
            state(DrawOp::Enable, GL_STENCIL_TEST);
            int ref = cutOuts ? 1 : 0;
            state(DrawOp::ClearStencil, ref);
            state(DrawOp::ColorMask, 0);
            alphaTest_ = true;
            for (const int mode : {1, 2}) {
                for (uint32_t k = 0; k < d.stencilCount; ++k) {
                    const cs2::EmoteModel::Stencil& s = masks[k];
                    if (s.mode != mode) continue;
                    const int32_t op = mode == 1 ? GL_INCR : GL_DECR;
                    state(DrawOp::StencilFunc, GL_EQUAL, ref);
                    state(DrawOp::StencilOp, GL_KEEP, op, op);
                    for (uint32_t q = 0; q < s.maskCount; ++q) {
                        const auto& m = pose.draws[pose.masks[s.maskAt + q]];
                        emit(m, 1);  // opaque, whatever its layer's opacity (0x10089d30)
                    }
                    flush();
                    ref += mode == 1;
                }
            }
            alphaTest_ = false;
            state(DrawOp::ColorMask, 1);
            state(DrawOp::StencilFunc, GL_EQUAL, ref);
            state(DrawOp::StencilOp, GL_KEEP, GL_KEEP, GL_KEEP);
            multiply_ = mul;
            emit(d, a);
            flush();
            state(DrawOp::Disable, GL_STENCIL_TEST);
            continue;
        }
        emit(d, a);
    }
    if (multiply_) {
        flush();
        multiply_ = false;
    }
}

void StageRenderer::sweepEmoteFades(uint64_t frame) {
    for (auto it = emoteFades_.begin(); it != emoteFades_.end();) {
        if (it->used + 2 < frame || it->used > frame) {
            direct();
            glDeleteTextures(1, &it->a);
            glDeleteTextures(1, &it->b);
            it = emoteFades_.erase(it);
        } else {
            ++it;
        }
    }
}

GLuint StageRenderer::poseTexture(EmoteEntry& e, const cs2::EmotePlayer& player, float offX, float offY, float modelScale,
                                  float x0, float y0, float k, int w, int h) {
    // The pose over clear black, straight-alpha parts leaving premultiplied colour; rows go in
    // mirrored so the texture reads top row first.
    direct();
    ++textureWrites_;
    flush();
    GLint prevFbo = 0, vp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, vp);
    const bool skip = std::exchange(skipClear_, false);  // (the finished plane's, not this picture's)
    bool scissor = glIsEnabled(GL_SCISSOR_TEST), stencil = glIsEnabled(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    float prevW = targetW_, prevH = targetH_;
    const auto tone = tone_;
    tone_ = {1, 1, 1};
    const bool premul = premul_;
    premul_ = false;

    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    setTexParams(GL_LINEAR);
    GLuint fbo = 0, depthStencil = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glGenRenderbuffers(1, &depthStencil);  // for the pose's stencils
    glBindRenderbuffer(GL_RENDERBUFFER, depthStencil);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depthStencil);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(w, h);
    e.model->evaluate(player.values(), 0, e.pose);
    emitEmote(e, e.pose, [&](auto x, auto y) {
        return std::pair((offX + x * modelScale - x0) * k, static_cast<float>(h) - (offY + y * modelScale - y0) * k);
    }, {1, 1, 1}, 1.0f, true);
    flush();
    multiply_ = false;
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &depthStencil);

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    begin(static_cast<int>(prevW), static_cast<int>(prevH));
    if (blendMode_) setBlendMode(blendMode_);  // (begin() leaves the normal one: the plane this is made for may have its own)
    skipClear_ = skip;
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (stencil) glEnable(GL_STENCIL_TEST);
    tone_ = tone;
    premul_ = premul;
    return tex;
}

void StageRenderer::drawEmoteFade(const cs2::StageImage& img, cs2::Moment at, const PlaneXform& plane, float scale,
                                  float ox, float oy, float ax, float ay, float sx, float sy, float alpha) {
    // cs2.exe's bank crossfade (0x4dae30): the old pose and the new, both still, mixed by
    // min(t - start, frames) / frames (0x4f9430 lerps each channel).
    EmoteEntry* oldE = emote(img.emoteFadeFrom->modelPtr());
    EmoteEntry* newE = emote(img.emotePlayer->modelPtr());
    if (!oldE || !newE) return;
    EmoteFade* f = nullptr;
    for (auto& c : emoteFades_) {
        if (c.from == img.emoteFadeFrom.get() && c.start == img.emoteFadeStart) f = &c;
    }
    // Bank-local units: screen offset from the anchor over the zoom, so each pose sits at its
    // placement offset / zoom and is drawn at its #scale (see drawEmote).
    const float zoom = sx;
    if (std::fabs(zoom) < 1e-4f) return;
    if (!f && at.part > 0) {
        // The poses' textures are the frame's, whichever picture they are first wanted for.
        const cs2::Moment whole = at.whole();
        const cs2::MotionState ms = cs2::evaluate(img.motions, whole);
        const float wx = (ms.setScaleX >= 0 ? ms.setScaleX : img.scaleX.at(whole) / 100.0f + ms.addScaleX) * ms.scaleX;
        const float wy = (ms.setScaleY >= 0 ? ms.setScaleY : img.scaleY.at(whole) / 100.0f + ms.addScaleY) * ms.scaleY;
        if (std::fabs(wx) < 1e-4f) return;
        if (wx != sx || wy != sy) {
            // (Drawn see-through for them alone.)
            drawEmoteFade(img, whole, plane, scale, ox, oy, ax, ay, wx, wy, 0.0f);
            drawEmoteFade(img, at, plane, scale, ox, oy, ax, ay, sx, sy, alpha);
            return;
        }
    }
    const float oldX = (static_cast<float>(img.emoteFadeX) + img.emoteFadeScaleOffX * (1.0f - zoom)) / zoom;
    const float oldY = (static_cast<float>(img.emoteFadeY) + img.emoteFadeScaleOffY * (1.0f - zoom)) / zoom;
    const float newX = (static_cast<float>(img.emoteX) + img.emoteScaleOffX * (1.0f - zoom)) / zoom;
    const float newY = (static_cast<float>(img.emoteY) + img.emoteScaleOffY * (1.0f - zoom)) / zoom;
    if (!f) {
        // Joint bounds of both poses, bank-local.
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        auto bounds = [&](EmoteEntry& e, const cs2::EmotePlayer& p, float offX, float offY, float ms) {
            e.model->evaluate(p.values(), 0, e.pose);
            for (const auto& d : e.pose.draws) {
                if (d.opacity <= 0 || d.maskOnly) continue;
                const float *x = e.pose.x(d), *y = e.pose.y(d);
                for (size_t q = 0; q < kGridPoints; ++q) {
                    x0 = std::min(x0, offX + x[q] * ms), x1 = std::max(x1, offX + x[q] * ms);
                    y0 = std::min(y0, offY + y[q] * ms), y1 = std::max(y1, offY + y[q] * ms);
                }
            }
        };
        bounds(*oldE, *img.emoteFadeFrom, oldX, oldY, img.emoteFadeScale);
        bounds(*newE, *img.emotePlayer, newX, newY, img.emoteScale);
        if (x1 <= x0 || y1 <= y0) return;
        x0 = std::floor(x0) - 1, y0 = std::floor(y0) - 1, x1 = std::ceil(x1) + 1, y1 = std::ceil(y1) + 1;
        // Texels per unit: about the screen's, at most 4096 a side.
        float k = std::clamp(scale * std::max(std::fabs(sx), std::fabs(sy)), 0.25f, 4.0f);
        k = std::min({k, 4096.0f / (x1 - x0), 4096.0f / (y1 - y0)});
        int w = std::max(1, static_cast<int>(std::ceil((x1 - x0) * k))), h = std::max(1, static_cast<int>(std::ceil((y1 - y0) * k)));
        EmoteFade nf;
        nf.from = img.emoteFadeFrom.get();
        nf.start = img.emoteFadeStart;
        nf.x0 = x0, nf.y0 = y0, nf.w = static_cast<float>(w) / k, nf.h = static_cast<float>(h) / k;
        nf.a = poseTexture(*oldE, *img.emoteFadeFrom, oldX, oldY, img.emoteFadeScale, x0, y0, k, w, h);
        nf.b = poseTexture(*newE, *img.emotePlayer, newX, newY, img.emoteScale, x0, y0, k, w, h);
        emoteFades_.push_back(nf);
        f = &emoteFades_.back();
    }
    f->used = at.frame;
    const float t = std::min(static_cast<float>(std::min<uint64_t>(at.frame - img.emoteFadeStart, static_cast<uint64_t>(img.emoteFadeFrames))) + at.part,
                             static_cast<float>(std::max(1, img.emoteFadeFrames)));
    const float mixT = t / static_cast<float>(std::max(1, img.emoteFadeFrames));
    flush();
    const Perspective tilted(*this, plane, scale, ox, oy);
    batchMode_ = Mode::Mix;
    batchTex_ = f->a;
    batchTex2_ = f->b;
    batchMix_ = mixT;
    const float xs[4] = {f->x0, f->x0 + f->w, f->x0 + f->w, f->x0};
    const float ys[4] = {f->y0, f->y0, f->y0 + f->h, f->y0 + f->h};
    const float us[4] = {0, 1, 1, 0}, vs[4] = {0, 0, 1, 1};
    // The bank's turn (see drawEmote), about the new pose's origin.
    const float deg = img.rotation + cs2::evaluate(img.motions, at).rotation;
    const float rc = std::cos(deg * 3.14159265f / 180.0f), rs = std::sin(deg * 3.14159265f / 180.0f);
    Vertex c[4];
    for (int q = 0; q < 4; ++q) {
        const float dx = xs[q] - newX, dy = ys[q] - newY;
        const float bx = newX + rc * dx - rs * dy, by = newY + rs * dx + rc * dy;
        Vec2 pl = plane.apply(ax + bx * zoom, ay + by * zoom);
        c[q] = {ox + pl.x * scale, oy + pl.y * scale, us[q], vs[q], tone_[0], tone_[1], tone_[2], alpha};
    }
    batch_.insert(batch_.end(), {c[0], c[1], c[3], c[1], c[2], c[3]});
    flush();
}

const StageRenderer::Texture* StageRenderer::partsTexture(const std::vector<std::string>& parts) {
    std::string key = "@@parts:";
    for (const auto& p : parts) key += p + "|";
    if (auto it = textures_.find(key); it != textures_.end()) {
        lru_.splice(lru_.begin(), lru_, it->second.lru);
        return &it->second;
    }
    // Each part sits at (offset - base) from the image's anchor; the merged canvas spans them all.
    struct Piece {
        GLuint id;
        float x, y, w, h;
    };
    std::vector<Piece> pieces;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const auto& p : parts) {
        const Texture* t = texture(p);
        if (!t) continue;
        Piece pc{t->id, static_cast<float>(t->offsetX - t->baseX), static_cast<float>(t->offsetY - t->baseY),
                 static_cast<float>(t->width), static_cast<float>(t->height)};
        x0 = std::min(x0, pc.x), y0 = std::min(y0, pc.y), x1 = std::max(x1, pc.x + pc.w), y1 = std::max(y1, pc.y + pc.h);
        pieces.push_back(pc);
    }
    if (pieces.empty()) return nullptr;
    int w = static_cast<int>(x1 - x0), h = static_cast<int>(y1 - y0);
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return nullptr;

    direct();
    ++textureWrites_;
    flush();
    GLint prevFbo = 0, vp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, vp);
    const bool skip = std::exchange(skipClear_, false);  // (the finished plane's, not this picture's)
    bool scissor = glIsEnabled(GL_SCISSOR_TEST), stencil = glIsEnabled(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    float prevW = targetW_, prevH = targetH_;

    Texture t;
    t.width = w;
    t.height = h;
    t.offsetX = static_cast<int>(x0);
    t.offsetY = static_cast<int>(y0);
    t.bytes = static_cast<size_t>(w) * h * 4;
    glGenTextures(1, &t.id);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    setTexParams(GL_LINEAR);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.id, 0);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(w, h);
    // Straight-alpha parts over clear black leave premultiplied colour (drawn with uPremul). Rows go
    // in mirrored so the texture reads top row first, like the decoded images.
    for (const auto& pc : pieces) {
        quad(Mode::Texture, pc.id, {pc.x - x0, static_cast<float>(h) - (pc.y - y0) - pc.h, pc.w, pc.h}, 0, 1, 1, 0,
             0xFFFFFFFF, 1.0f);
    }
    flush();
    glDeleteFramebuffers(1, &fbo);

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    begin(static_cast<int>(prevW), static_cast<int>(prevH));
    if (blendMode_) setBlendMode(blendMode_);  // (begin() leaves the normal one: the plane this is made for may have its own)
    skipClear_ = skip;
    if (scissor) glEnable(GL_SCISSOR_TEST);
    if (stencil) glEnable(GL_STENCIL_TEST);

    lru_.push_front(key);
    t.lru = lru_.begin();
    textureBytes_ += t.bytes;
    auto& stored = textures_.emplace(key, t).first->second;
    evict();
    return textures_.count(key) ? &stored : nullptr;
}

const cs2::Kx2Mesh* StageRenderer::mesh(const std::string& name) {
    auto it = meshes_.find(name);
    if (it == meshes_.end()) {
        std::optional<cs2::Kx2Mesh> m;
        if (auto ref = assets_.find(name + ".kx2")) {
            try {
                m = cs2::Kx2Mesh::parse(ref->archive->read(*ref->entry));
            } catch (const Error&) {
            }
        }
        it = meshes_.emplace(name, std::move(m)).first;
    }
    return it->second ? &*it->second : nullptr;
}

const cs2::AnmScript* StageRenderer::animation(const std::string& part) {
    auto it = animations_.find(part);
    if (it == animations_.end()) {
        std::shared_ptr<const cs2::AnmScript> anm;
        if (auto ref = assets_.find(part + ".anm")) {
            try {
                if (auto s = cs2::AnmScript::parse(ref->archive->read(*ref->entry))) anm = std::make_shared<const cs2::AnmScript>(std::move(*s));
            } catch (const Error&) {
            }
        }
        it = animations_.emplace(part, std::move(anm)).first;
    }
    return it->second.get();
}

std::map<int32_t, std::vector<StageRenderer::PlaneItem>> StageRenderer::ownItems(const cs2::Stage& stage) const {
    std::map<int32_t, std::vector<PlaneItem>> byPlane;
    // E-mote banks are not in these planes: each is a layer of its own (see drawScene).
    for (cs2::Layer layer : {cs2::Layer::Bg, cs2::Layer::Cg, cs2::Layer::Eg, cs2::Layer::Fg}) {
        for (const auto& [index, img] : stage.layer(layer)) byPlane[img.plane].push_back({layer, index, &img, 0, 0});
    }
    return byPlane;
}

std::vector<StageRenderer::PlaneItem> StageRenderer::windowItems(const cs2::Stage& stage,
                                                                 const std::map<int32_t, std::vector<PlaneItem>>& byPlane,
                                                                 int32_t n, const std::array<int32_t, 4>& w) const {
    std::vector<PlaneItem> items;
    for (const auto& [src, own] : byPlane) {
        const auto from = src == n ? std::optional(w) : vramWindow(stage, src);
        if (!from) continue;
        const auto& f = *from;
        bool overlap = f[0] < w[0] + w[2] && w[0] < f[0] + f[2] && f[1] < w[1] + w[3] && w[1] < f[1] + f[3];
        if (!overlap) continue;
        for (PlaneItem it : own) {
            it.offX = static_cast<float>(f[0] - w[0]);
            it.offY = static_cast<float>(f[1] - w[1]);
            items.push_back(it);
        }
    }
    std::stable_sort(items.begin(), items.end(), [](const PlaneItem& x, const PlaneItem& y) {
        return x.layer != y.layer ? x.layer < y.layer : x.index < y.index;
    });
    return items;
}

void StageRenderer::sortByDepth(std::vector<PlaneItem>& items) const {
    auto depth = [this](const PlaneItem& it) {
        return std::isnan(it.img->depth) ? cs2::defaultDepth(it.layer, it.index, mplFaceFrom_) : it.img->depth;
    };
    std::stable_sort(items.begin(), items.end(), [&](const PlaneItem& x, const PlaneItem& y) { return depth(x) < depth(y); });
}

std::map<int32_t, std::vector<StageRenderer::PlaneItem>> StageRenderer::planeItems(const cs2::Stage& stage) const {
    std::map<int32_t, std::vector<PlaneItem>> byPlane = ownItems(stage);
    // A plane moved in VRAM (`pl N vram x y`) shows whatever is drawn into its window there,
    // including other planes' images.
    std::map<int32_t, std::vector<PlaneItem>> shared;
    for (const auto& [n, p] : stage.planes) {
        if (!p.hasVram) continue;
        if (auto win = vramWindow(stage, n)) shared[n] = windowItems(stage, byPlane, n, *win);
    }
    for (auto& [n, items] : shared) byPlane[n] = std::move(items);
    for (auto& [n, items] : byPlane) sortByDepth(items);
    // A plane showing a video is drawn even with no images on it.
    for (const auto& [n, p] : stage.planes) {
        if (!p.video.empty()) byPlane[n];
    }
    return byPlane;
}

StageRenderer::PlaneVideo* StageRenderer::planeVideo(int32_t n, const cs2::Plane& p, uint64_t frame) {
    direct();
    PlaneVideo& v = planeVideos_[n];
    if (v.name != p.video) {
        v.name = p.video;
        v.video.reset();
        v.uploaded = false;
        v.start = UINT64_MAX;
        // Scripts name the clip with or without its extension (`michiru_ed_b.mpg`).
        std::string file = p.video;
        if (!(file.size() > 4 && file.compare(file.size() - 4, 4, ".mpg") == 0)) file += ".mpg";
        if (auto ref = assets_.find(file)) v.video = media::MpegVideo::open(ref->archive->openEntry(*ref->entry));
        if (!v.video) {
            missingTextures_[p.video + ".mpg"] = true;
            return nullptr;
        }
        v.video->seek(0);  // loaded: its first picture shows until it plays
    }
    if (!v.video) return nullptr;
    if (p.videoPlays != 0 && v.start != p.videoStart) {
        // A new `vcom play`: from the top.
        v.start = p.videoStart;
        v.lapStart = p.videoStart;
        v.lapsDone = 0;
        v.video->rewind();
    }
    bool changed = !v.uploaded;
    if (p.videoPlays != 0 && frame >= v.lapStart) {
        if (v.video->seek(static_cast<double>(frame - v.lapStart) / 60.0)) changed = true;
        if (v.video->ended() && (p.videoPlays < 0 || v.lapsDone + 1 < p.videoPlays)) {
            ++v.lapsDone;
            v.lapStart = frame;
            v.video->rewind();
            if (v.video->seek(0)) changed = true;
        }
    }
    if (!v.tex) glGenTextures(1, &v.tex);
    glBindTexture(GL_TEXTURE_2D, v.tex);
    if (!v.uploaded) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, v.video->width(), v.video->height(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     v.video->rgba().data());
        setTexParams(GL_LINEAR);
        v.uploaded = true;
    } else if (changed) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, v.video->width(), v.video->height(), GL_RGBA, GL_UNSIGNED_BYTE,
                        v.video->rgba().data());
    }
    return &v;
}

void StageRenderer::startScene() {
    bindScene();
    glViewport(0, 0, opt_.virtualWidth, opt_.virtualHeight);
    glClearColor(0, 0, 0, 1);
    glClearStencil(0);
    // All of it, though every user of the stencil clears it first: a tiled GPU then reads nothing back.
    glClear(savings_ ? GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT : GL_COLOR_BUFFER_BIT);
    begin(opt_.virtualWidth, opt_.virtualHeight);
}

void StageRenderer::drawScene(const cs2::Stage& stage, cs2::Moment at, float from, float to, bool over) {
    list_.ops.clear();
    list_.vertices.clear();
    particleScreens_ = 0;
    recording_ = savings_ && !over;
    if (over) {
        bindScene();
        glViewport(0, 0, opt_.virtualWidth, opt_.virtualHeight);
        begin(opt_.virtualWidth, opt_.virtualHeight);
    } else if (recording_) targetW_ = static_cast<float>(opt_.virtualWidth), targetH_ = static_cast<float>(opt_.virtualHeight);
    else startScene();
    // Each plane is its own surface, composited in plane order; inside a plane the layers go
    // bg, cg, eg, fg (a plane-0 white flash stays under the backdrop on plane 1).
    std::map<int32_t, std::vector<PlaneItem>> byPlane = planeItems(stage);
    // A colour plane (`pl N $AARRGGBB`) is drawn in its plane's place even with nothing on it.
    for (const auto& [n, p] : stage.planes) {
        if (p.fill) byPlane[n];
    }
    // A plane cross-fading on its own (`draw ... <plane>`) is drawn from its before and after,
    // in its place even when the after has nothing on it.
    std::map<int32_t, const cs2::Transition*> fades;
    for (const auto& f : stage.planeFades) {
        if (!f.from || !f.active(at.frame)) continue;
        fades[f.plane] = &f;
        byPlane[f.plane];
    }
    // Draw order is the engine's depth (base z), back to front: images by their slot's default or
    // `pri`, planes by 5000 + 1000 * plane or `pri`.
    auto imageDepth = [this](const PlaneItem& it) {
        return std::isnan(it.img->depth) ? cs2::defaultDepth(it.layer, it.index, mplFaceFrom_) : it.img->depth;
    };
    std::vector<std::pair<float, int32_t>> order;
    // The FE screens under the story (setUnderQuads), one entry per run of one depth. They were there
    // before the story's planes, so they stay under those of the same depth.
    constexpr int32_t kUnderKey = -3000000;
    std::vector<size_t> underRuns;
    for (size_t i = 0; i < underQuads_.size(); ++i) {
        if (i > 0 && underQuads_[i].layer == underQuads_[i - 1].layer) continue;
        order.push_back({static_cast<float>(underQuads_[i].layer), kUnderKey - static_cast<int32_t>(underRuns.size())});
        underRuns.push_back(i);
    }
    underRuns.push_back(underQuads_.size());
    for (auto& [n, items] : byPlane) {
        std::stable_sort(items.begin(), items.end(),
                         [&](const PlaneItem& x, const PlaneItem& y) { return imageDepth(x) < imageDepth(y); });
        auto pit = stage.planes.find(n);
        float d = pit != stage.planes.end() && !std::isnan(pit->second.depth) ? pit->second.depth : cs2::defaultPlaneDepth(n);
        order.push_back({d, n});
    }
    // E-mote banks (sscript 0x0c32f5): bank k is an "m2plane" layer of its own, object 67 + k, placed
    // by vram.xml mpl/mplNN/pos and drawn among the planes at depth 4500 + 1000 k (60100 from bank 10
    // on, 0x0c559b), just under plane k. Hiding or moving plane k leaves it alone. Its own coordinates
    // are screen coordinates. Keyed below the plane numbers.
    constexpr int32_t kBankKey = -1000000;
    // The window's face banks show only while the message window does (sscript 0x0c0e8a /
    // 0x0c14d5: banks 75-76 kept hidden unless m[0x28668], which the window's show / hide sets,
    // 0x000c78; Amakano 0x091031: 77-78, m[0x2b9a8]).
    for (const auto& [k, img] : stage.layer(cs2::Layer::Mpl)) {
        if (k >= mplFaceFrom_ && (!facesShown_ || (facesOver_ && std::isnan(img.depth)))) continue;
        float d = !std::isnan(img.depth) ? img.depth : cs2::defaultDepth(cs2::Layer::Mpl, k, mplFaceFrom_);
        order.push_back({d, kBankKey - k});
    }
    // Particle layers are render nodes of their own, not drawn through their plane: the load
    // places the layer's node at (0, 0, depth) (Happiness 0x4fd660 -> 0x582480, as a plane's
    // base z), so it goes among the planes by its depth; Happiness 2's scripts lift planes over
    // one with `pri` (planes at 16600 / 16700 over a layer at 16500).
    constexpr int32_t kParticleKey = -2000000;
    for (const auto& [slot, p] : stage.particles) {
        if (p.effect) order.push_back({p.depth, kParticleKey - slot});
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (const auto& [d, n] : order) {
        // (The FE screens under the story count as the lowest whatever their depth.)
        if (n <= kUnderKey ? over : d < from || d >= to) continue;
        if (n <= kUnderKey) {
            const auto run = static_cast<size_t>(kUnderKey - n);
            drawUnder(underRuns[run], underRuns[run + 1]);
            continue;
        }
        if (n <= kParticleKey) {
            drawParticles(particleDraw(stage, stage.particles.at(kParticleKey - n), at));
            continue;
        }
        if (n <= kBankKey) {
            int32_t k = kBankKey - n;
            drawImage(stage.layer(cs2::Layer::Mpl).at(k), at, PlaneXform{}, 1.0f, 0, 0, 0, 0);
            continue;
        }
        if (auto f = fades.find(n); f != fades.end()) drawPlaneFade(stage, *f->second, byPlane[n], at);
        else drawPlane(stage, n, byPlane[n], at);
    }
    for (auto it = planeVideos_.begin(); it != planeVideos_.end();) {
        auto shows = [&](const cs2::Stage* s) {
            if (!s) return false;
            auto p = s->planes.find(it->first);
            return p != s->planes.end() && !p->second.video.empty();
        };
        bool keep = shows(&stage) || shows(stage.transition.from.get()) ||
                    std::any_of(stage.planeFades.begin(), stage.planeFades.end(), [&](const auto& f) { return shows(f.from.get()); });
        if (keep) {
            ++it;
            continue;
        }
        if (it->second.tex) glDeleteTextures(1, &it->second.tex);
        it = planeVideos_.erase(it);
    }
    flush();
    if (!savings_ || over) return;
    if (recording_) {
        if (kept_.tex && kept_.writes == textureWrites_ && kept_.same(list_) &&
            (kept_.tex == scene_.tex || (kept_.tex == display_.tex && !mixes(stage.transition, at.frame)))) {
            recording_ = false;
            ++scenesKept_;
            return;
        }
        real();
        std::swap(list_, kept_);
        kept_.tex = scene_.tex;
        kept_.writes = textureWrites_;
    } else {
        kept_.tex = 0;  // parts of it went by the record
    }
    ++scenesDrawn_;
    const GLenum unused = GL_DEPTH_STENCIL_ATTACHMENT;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &unused);
}

void StageRenderer::drawUnder(size_t from, size_t to) {
    // In the scene's own pixels (the target is bound, begin() done).
    direct();
    flush();
    const float x = viewX_, y = viewY_, scale = viewScale_;
    viewX_ = viewY_ = 0;
    viewScale_ = 1;
    drawQuads({underQuads_.begin() + static_cast<std::ptrdiff_t>(from), underQuads_.begin() + static_cast<std::ptrdiff_t>(to)});
    flush();
    viewX_ = x, viewY_ = y, viewScale_ = scale;
}

void StageRenderer::drawPlaneFade(const cs2::Stage& stage, const cs2::Transition& tr, const std::vector<PlaneItem>& items,
                                  cs2::Moment at) {
    // Task_Eff2D_Fade: the plane's surface goes from its old pixels to its new ones, each pixel
    // old * (1 - t) + new * t, and the plane shows that. Both are drawn into surfaces of their own
    // (premultiplied, as drawing over clear black leaves them), mixed, then composited. The 2D
    // wipes on a plane (Task_Eff2D_Wipe / Wipe2) mix them per pixel through the mask, as the
    // screen's wipes do (kTransitionFs), the mask over the whole screen (the planes the games
    // wipe are screen-sized).
    const int32_t n = tr.plane;
    const cs2::Stage& old = *tr.from;
    auto oldItems = planeItems(old);
    // (One of a single frame is a jump.)
    const float gone = static_cast<float>(at.frame - tr.start) + (tr.frames > 1 ? at.part : 0.0f);
    float t = std::clamp(gone / static_cast<float>(std::max<uint32_t>(1, tr.frames)), 0.0f, 1.0f);
    const int W = opt_.virtualWidth, H = opt_.virtualHeight;
    direct();
    flush();
    auto into = [&](const Target& target) {
        glBindFramebuffer(GL_FRAMEBUFFER, target.fbo);
        glViewport(0, 0, W, H);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        begin(W, H);
    };
    into(fadeOld_);
    if (auto it = oldItems.find(n); it != oldItems.end()) drawPlane(old, n, it->second, at);
    flush();
    into(fadeNew_);
    drawPlane(stage, n, items, at);
    flush();
    into(fadeMix_);
    if (tr.kind == cs2::Transition::Kind::Wipe) {
        const Texture* mask = tr.mask.empty() ? nullptr : texture(tr.mask);
        glDisable(GL_BLEND);
        glUseProgram(transitionProgram_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, fadeOld_.tex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, fadeNew_.tex);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, mask ? mask->id : fadeNew_.tex);
        glUniform1i(uPrev_, 0);
        glUniform1i(uNext_, 1);
        glUniform1i(uMask_, 2);
        glUniform1f(uT_, t);
        glUniform1i(uKind_, 2);
        glUniform1i(uHasMask_, mask ? 1 : 0);
        glUniform1i(uHard_, tr.hard ? 1 : 0);
        glBindVertexArray(emptyVao_);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glActiveTexture(GL_TEXTURE0);
        begin(W, H);
    } else {
        glBlendFunc(GL_ONE, GL_ONE);
        auto weighted = [&](const Target& src, float k) {
            uint32_t c = static_cast<uint32_t>(std::lround(std::clamp(k, 0.0f, 1.0f) * 255.0f));
            quad(Mode::Texture, src.tex, {0, 0, static_cast<float>(W), static_cast<float>(H)}, 0, 1, 1, 0,
                 (c << 24) | (c << 16) | (c << 8) | c, 1.0f);
            flush();
        };
        weighted(fadeOld_, 1.0f - t);
        weighted(fadeNew_, t);
    }
    bindScene();
    glViewport(0, 0, W, H);
    begin(W, H);
    premul_ = true;
    quad(Mode::Texture, fadeMix_.tex, {0, 0, static_cast<float>(W), static_cast<float>(H)}, 0, 1, 1, 0, 0xFFFFFFFF, 1.0f);
    flush();
    premul_ = false;
}

std::optional<std::array<int32_t, 4>> StageRenderer::vramWindow(const cs2::Stage& stage, int32_t plane) const {
    auto def = opt_.planeVram.find(plane);
    std::array<int32_t, 4> w{0, 0, 0, 0};
    if (def != opt_.planeVram.end()) w = def->second;
    auto it = stage.planes.find(plane);
    if (it != stage.planes.end()) {
        const cs2::Plane& p = it->second;
        if (p.hasVram) w[0] = p.vramX, w[1] = p.vramY;
        if (p.width > 0 && p.height > 0) w[2] = p.width, w[3] = p.height;
        if (!p.hasVram && def == opt_.planeVram.end()) return std::nullopt;
    } else if (def == opt_.planeVram.end()) {
        return std::nullopt;
    }
    if (w[2] <= 0 || w[3] <= 0) return std::nullopt;
    return w;
}

void StageRenderer::setBlendMode(uint8_t mode) {
    // The engine's D3D blend table (kclib 0x618870): src/dest colour factors per `bmode`.
    static const GLenum kFactors[6][2] = {
        {GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA}, {GL_SRC_ALPHA, GL_ONE},  {GL_ONE, GL_ONE_MINUS_SRC_ALPHA},
        {GL_ZERO, GL_SRC_COLOR},                {GL_ONE_MINUS_DST_COLOR, GL_ZERO}, {GL_DST_COLOR, GL_ONE},
    };
    const auto& f = kFactors[mode < 6 ? mode : 0];
    state(DrawOp::Blend, static_cast<int32_t>(f[0]), static_cast<int32_t>(f[1]));
    blendMode_ = mode;
}

void StageRenderer::afterSnaps(const cs2::Stage& stage, int32_t plane, cs2::Moment at,
                               std::vector<cs2::AfterSnap>& out) const {
    const cs2::AfterImage& a = stage.planes.at(plane).after;
    // Snapshot k: the plane k frames ago, pushed k steps further. The snapshots the updates have not
    // filled yet (k > age) trail back from where the plane was when it started (cs2.exe 0x4ea3c0
    // puts snapshot k k steps back, and each update, 0x4e70c0, moves them one on); their copies are
    // not shown (cs2::AfterImage::shows), but they are their shown neighbours' (modes 1-5).
    const int64_t age = static_cast<int64_t>(at.frame - std::min(at.frame, a.start));
    const int32_t n = a.steps();
    out.resize(static_cast<size_t>(n) + 1);
    PlaneXform first;
    bool haveFirst = false;
    for (int32_t k = 0; k <= n; ++k) {
        // Mode 0 reads only the snapshots it shows (every interval-th), so a long interval stays
        // cheap; modes 1-5 also read each copy's neighbours, and another mode shows nothing.
        if (a.mode < 0 || a.mode > 5 || (a.mode == 0 && k % a.every() != 0)) {
            out[static_cast<size_t>(k)].shown = false;
            continue;
        }
        PlaneXform x;
        float steps;
        if (k <= age) {
            x = planeXform(stage, plane, at.before(static_cast<uint64_t>(k)));
            steps = static_cast<float>(k);
        } else {
            if (!haveFirst) first = planeXform(stage, plane, cs2::Moment{a.start}), haveFirst = true;
            x = first;
            steps = static_cast<float>(2 * age - k) + 2 * at.part;
        }
        cs2::AfterSnap& s = out[static_cast<size_t>(k)];
        s.x = x.posX + a.dx * steps;
        s.y = x.posY + a.dy * steps;
        s.z = x.posZ + a.dz * steps;
        s.baseX = x.baseX, s.baseY = x.baseY;
        s.m00 = x.m00, s.m01 = x.m01, s.m10 = x.m10, s.m11 = x.m11;
        s.m02 = x.m02, s.m12 = x.m12, s.m20 = x.m20, s.m21 = x.m21, s.m22 = x.m22;
        s.scaleX = x.scaleX, s.scaleY = x.scaleY;
        s.alpha = static_cast<float>(std::lround(std::clamp(x.alpha, 0.0f, 1.0f) * 255.0f));
        s.color = x.color;
        // Record +8: the plane's show flag then; 0 in the snapshots not filled yet (0x4ea3c0).
        s.shown = cs2::AfterImage::shows(k, age) && x.visible;
    }
}

StageRenderer::PlaneXform StageRenderer::afterXform(const PlaneXform& like, const cs2::AfterDraw& d) {
    PlaneXform x = like;
    const cs2::AfterSnap& s = d.xf;
    x.posX = s.x, x.posY = s.y;
    // A part of the surface (modes 4 / 5) is drawn from its own corner: moving the base by as much
    // puts plane-local (ox, oy) where (0, 0) would go.
    x.baseX = s.baseX + d.ox, x.baseY = s.baseY + d.oy;
    x.m00 = s.m00, x.m01 = s.m01, x.m10 = s.m10, x.m11 = s.m11;
    x.m02 = s.m02, x.m12 = s.m12, x.m20 = s.m20, x.m21 = s.m21, x.m22 = s.m22;
    x.posZ = s.z;
    x.perspective = s.m02 != 0 || s.m12 != 0 || s.z != 0;
    x.scaleX = s.scaleX, x.scaleY = s.scaleY;
    x.alpha = s.alpha / 255.0f;
    x.color = s.color;
    x.crop = d.crop;
    x.cropX0 = d.x0, x.cropY0 = d.y0, x.cropX1 = d.x1, x.cropY1 = d.y1;
    return x;
}

void StageRenderer::drawPlane(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items, cs2::Moment at) {
    auto pit = stage.planes.find(n);
    const cs2::Plane* p = pit == stage.planes.end() ? nullptr : &pit->second;
    PlaneXform xf = planeXform(stage, n, at);
    // A hidden plane's afterimage copies are hidden with it (cs2.exe 0x4e7450, messages 0x2f / 0x30:
    // 0x4eaa20(0) hides every copy and task +0x14c stops the updates).
    if (!xf.visible) return;
    uint8_t mode = p ? p->blendMode : 0;
    if (mode) {
        flush();
        setBlendMode(mode);
        // Every mode's states leave out what is fully clear (sengokux.exe 0x52058b.. and the six after
        // it: ALPHATESTENABLE 1, ALPHAREF 1, GREATEREQUAL; the same in the older engines). It shows in
        // the modes whose source factor is not the alpha: there a clear pixel would darken or add.
        skipClear_ = mode >= 2;
    }
    // Afterimages: copies of the plane from the last frames, oldest first, under the plane, in the
    // plane's blend (message 0x51 sets every copy's, cs2.exe 0x4e7450). In modes 4 / 5 the plane
    // itself is drawn split and turned too (cs2::afterHead).
    if (p && p->after.count > 0) {
        const cs2::AfterImage& a = p->after;
        // The plane's surface (the task's +0x164 / +0x168: its VRAM window). The screen for a plane
        // without one is only a stand-in (the engine would divide by 0): no game's scenes give
        // afterimages to such a plane.
        auto win = vramWindow(stage, n);
        const float w = win ? static_cast<float>((*win)[2]) : static_cast<float>(opt_.virtualWidth);
        const float h = win ? static_cast<float>((*win)[3]) : static_cast<float>(opt_.virtualHeight);
        afterSnaps(stage, n, at, afterSnaps_);
        const auto& sn = afterSnaps_;
        auto snap = [](const std::vector<cs2::AfterSnap>& s, int32_t i) -> const cs2::AfterSnap& { return s[static_cast<size_t>(i)]; };
        const int32_t last = a.steps();
        // Modes 1 to 5 turn a copy the way the plane went between two frames. Where it stood still at the
        // frame, or that way bends sharply on to the next, a copy keeps standing until the next one turns it.
        const bool turns = at.part > 0 && a.mode >= 1 && a.mode <= 5;
        if (turns) {
            afterSnaps(stage, n, at.whole(), afterWhole_);
            afterSnaps(stage, n, cs2::Moment{at.frame + 1}, afterNext_);
        }
        // The way from snapshot j to i, if it is not the engine's own; false: held.
        auto turned = [&](int32_t i, int32_t j, std::optional<float>& way) {
            const cs2::AfterSnap &x = snap(afterWhole_, i), &y = snap(afterWhole_, j), &u = snap(sn, i), &v = snap(sn, j);
            if (x.x == y.x && x.y == y.y && (u.x != v.x || u.y != v.y)) return false;
            way = cs2::afterWay(x, y, snap(afterNext_, i), snap(afterNext_, j), at.part);
            return way.has_value();
        };
        for (int32_t k = last; k >= 1; --k) {
            if (!snap(sn, k).shown) continue;
            cs2::AfterDraw d;
            const int32_t next = std::min(k + 1, last);
            std::optional<float> way;
            // (Mode 1 leaves every other copy unturned.)
            const bool held = turns && !(a.mode == 1 && k % 2 == 0) && !turned(a.splits() ? k : next, k - 1, way);
            const auto& from = held ? afterWhole_ : sn;
            if (cs2::afterCopy(a, k, snap(from, k - 1), snap(from, k), snap(from, next), w, h, d, way))
                drawPlaneContent(stage, n, items, afterXform(xf, d), at);
        }
        if (a.splits() && last >= 1) {
            // (The plane itself goes on all the same, with the frame's turn.)
            std::optional<float> way;
            if (turns && !turned(1, 0, way)) way = std::atan2(afterWhole_[1].y - afterWhole_[0].y, afterWhole_[1].x - afterWhole_[0].x);
            xf = afterXform(xf, cs2::afterHead(a, sn[0], sn[1], w, h, way));
        }
    }
    const cs2::Kx2Mesh* wave = p && p->raster && p->wave.dir >= 0 && !p->shape.empty() ? mesh(p->shape) : nullptr;
    if (wave) drawRaster(stage, n, items, xf, *wave, p->wave, at);
    else drawPlaneContent(stage, n, items, xf, at);
    if (mode) {
        flush();
        setBlendMode(0);
        skipClear_ = false;
    }
}

// A plane with a mask image on it (`\\ma`: Amakano 2's split screens and round portrait cut-outs),
// composed as the engine composes every plane: its images into the plane's window of video memory in
// their depth order, one after another (Happiness 2 0x64d550). sscript's load keeps the option word
// as a number (`\\mr` `\\mg` `\\mb` `\\ma` = 1..4 in object +760: Happiness 2 0x01d76c..0x01d8d8,
// Nekopara 0x01c1dd, Amakano 2 0x01cfbc, Hatsumira 0x01a302, Fruit 0x01705c), and the commit hands
// it to the picture (native 728, cs2.exe 0x55a5d0 -> kcImage +0x4c). The composer reads it there
// (0x4837f0) and draws such a picture with another routine (0x58c8c0's table 0x9956f4): where it
// lies, the alpha of what is composed so far becomes ((alpha + 1) * (m + 1) - 1) >> 8, m the
// picture's byte number - 1 (0x58e3c0; Amakano 2 0x61a2f0, Cyanotype 0x58ea50, Nekopara 0x688ee0,
// grisaia.exe 0x540390, REBELLIONS 0x556e40). So images above the mask keep their alpha. A pixel's
// bytes are blue, green, red, alpha: `\\mr` reads the blue. Happiness 2's only `\\mr` mask (6 uses)
// is grey and opaque, its fade in the colour. Beside the mask nothing on the plane shows: every
// update sscript cuts each plane's rectangle (+764) down to its mask pictures' (0x092ef4, native
// 218) and clips all the plane's pictures to it (0x097efb, native 339 -> message 0x127; the same in
// Fruit, Nekopara, Amakano 2, Hatsumira, Cyanotype and Yukikoi).
GLuint StageRenderer::maskedSurface(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items,
                                    cs2::Moment at, float& width, float& height) {
    const auto win = vramWindow(stage, n);
    const int w = std::clamp(win ? (*win)[2] : opt_.virtualWidth, 1, 4096);
    const int h = std::clamp(win ? (*win)[3] : opt_.virtualHeight, 1, 4096);
    width = static_cast<float>(w), height = static_cast<float>(h);
    direct();
    GLint fboWas = 0, vp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fboWas);
    glGetIntegerv(GL_VIEWPORT, vp);
    if (!masked_.fbo || maskedW_ != w || maskedH_ != h) {
        if (masked_.fbo) {
            glDeleteFramebuffers(1, &masked_.fbo);
            glDeleteTextures(1, &masked_.tex);
        }
        glGenTextures(1, &masked_.tex);
        glBindTexture(GL_TEXTURE_2D, masked_.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        setTexParams(GL_LINEAR);
        glGenFramebuffers(1, &masked_.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, masked_.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, masked_.tex, 0);
        maskedW_ = w, maskedH_ = h;
    }
    const float targetWWas = targetW_, targetHWas = targetH_;
    const GLuint maskWas = screenMask_;
    const Rect maskRectWas = screenMaskRect_;
    const uint8_t maskChannelWas = screenMaskChannel_;
    screenMask_ = 0;
    // The caller's clip (a plane's own is off by now; captureBase's cut is on), back at the end.
    const GLboolean clipWas = glIsEnabled(GL_SCISSOR_TEST);
    GLint boxWas[4];
    glGetIntegerv(GL_SCISSOR_BOX, boxWas);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, masked_.fbo);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(w, h);
    setBlendMode(0);  // the plane's own mode is for the whole, by the caller
    const PlaneXform flat;
    auto draw = [&](const PlaneItem& it, ImageMask* mask) {
        auto sh = opt_.imageShift.find({it.layer, it.index});
        const float sx = sh == opt_.imageShift.end() ? 0.0f : static_cast<float>(sh->second.first);
        const float sy = sh == opt_.imageShift.end() ? 0.0f : static_cast<float>(sh->second.second);
        drawImage(*it.img, at, flat, 1.0f, 0, 0, sx + it.offX, sy + it.offY, mask);
    };
    float x0 = 0, y0 = 0, x1 = width, y1 = height;
    for (const auto& it : items) {
        if (it.img->maskChannel == 0) continue;
        ImageMask m;
        draw(it, &m);
        if (!m.tex) {  // a mask picture that did not load has no rectangle: the plane shows nothing
            x1 = x0, y1 = y0;
            continue;
        }
        x0 = std::max(x0, std::floor(m.rect.x)), y0 = std::max(y0, std::floor(m.rect.y));
        x1 = std::min(x1, std::ceil(m.rect.x + m.rect.w)), y1 = std::min(y1, std::ceil(m.rect.y + m.rect.h));
    }
    glEnable(GL_SCISSOR_TEST);
    glScissor(static_cast<GLint>(x0), static_cast<GLint>(height - y1), static_cast<GLsizei>(std::max(0.0f, x1 - x0)),
              static_cast<GLsizei>(std::max(0.0f, y1 - y0)));
    for (const auto& it : items) {
        if (it.img->maskChannel == 0) {
            draw(it, nullptr);
            continue;
        }
        ImageMask m;
        draw(it, &m);
        if (!m.tex) continue;
        flush();
        // The surface holds premultiplied colour: its colour goes down with its alpha.
        glBlendFuncSeparate(GL_ZERO, GL_SRC_ALPHA, GL_ZERO, GL_SRC_ALPHA);
        screenMask_ = m.tex, screenMaskRect_ = m.rect;
        screenMaskChannel_ = cs2::maskByteChannel(it.img->maskChannel);
        quad(Mode::Solid, 0, m.rect, 0, 0, 0, 0, 0xFFFFFFFFu, 1.0f);
        flush();
        screenMask_ = 0;
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    }
    flush();
    if (!clipWas) glDisable(GL_SCISSOR_TEST);
    glScissor(boxWas[0], boxWas[1], boxWas[2], boxWas[3]);
    screenMask_ = maskWas, screenMaskRect_ = maskRectWas, screenMaskChannel_ = maskChannelWas;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(fboWas));
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    begin(static_cast<int>(targetWWas), static_cast<int>(targetHWas));
    return masked_.tex;
}

void StageRenderer::drawPlaneContent(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items,
                                     const PlaneXform& xf, cs2::Moment at, bool clip) {
    auto pit = stage.planes.find(n);
    const cs2::Plane* p = pit == stage.planes.end() ? nullptr : &pit->second;
    if (p && p->fill) {
        // A colour plane (ScenePlayer: `pl N $AARRGGBB`) is the engine's kcFEScriptObjCPlane in place
        // of the plane: a rectangle of its size from the plane's origin, in the plane's colour at its
        // opacity (one ARGB word, so `blend` / `fade` set the fill's alpha); the plane's images are
        // not shown.
        const float fw = static_cast<float>(p->fillWidth), fh = static_cast<float>(p->fillHeight);
        const Vec2 c[4] = {xf.apply(0, 0), xf.apply(fw, 0), xf.apply(fw, fh), xf.apply(0, fh)};
        quadCorners(Mode::Solid, 0, c, 0, 0, 0, 0, (xf.color & 0xFFFFFFu) | 0xFF000000u, xf.alpha);
        return;
    }
    bool stencil = false, scissor = false;
    if (clip && p) {
        // Shaped planes (`pl N <mesh>`) draw only inside their mesh's triangles.
        if (const cs2::Kx2Mesh* shape = p->shape.empty() ? nullptr : mesh(p->shape)) {
            flush();
            state(DrawOp::Enable, GL_STENCIL_TEST);
            state(DrawOp::ClearStencil);
            state(DrawOp::StencilFunc, GL_ALWAYS, 1);
            state(DrawOp::StencilOp, GL_KEEP, GL_KEEP, GL_REPLACE);
            state(DrawOp::ColorMask, 0);
            for (const auto& v : shape->vertices) {
                Vec2 s = xf.apply(v.x, v.y);
                batch_.push_back({s.x, s.y, 0, 0, 1, 1, 1, 1});
            }
            batchMode_ = Mode::Solid;
            flush();
            state(DrawOp::ColorMask, 1);
            state(DrawOp::StencilFunc, GL_EQUAL, 1);
            state(DrawOp::StencilOp, GL_KEEP, GL_KEEP, GL_KEEP);
            stencil = true;
        }
        // Planes with their own size clip what is drawn on them to that surface.
        if (p->width > 0 && p->height > 0) {
            flush();
            float w = static_cast<float>(p->width), h = static_cast<float>(p->height);
            Vec2 c[4] = {xf.apply(0, 0), xf.apply(w, 0), xf.apply(w, h), xf.apply(0, h)};
            float x0 = c[0].x, x1 = c[0].x, y0 = c[0].y, y1 = c[0].y;
            for (const auto& v : c) {
                x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
            }
            // The scene target is drawn top row first; GL scissor counts from the bottom.
            state(DrawOp::Enable, GL_SCISSOR_TEST);
            state(DrawOp::Scissor, static_cast<GLint>(std::floor(x0)), static_cast<GLint>(std::floor(targetH_ - y1)),
                  static_cast<GLsizei>(std::ceil(x1 - x0)), static_cast<GLsizei>(std::ceil(y1 - y0)));
            scissor = true;
        }
    }
    if (xf.crop) {
        // An afterimage split (modes 4 / 5): only the part's rectangle, turned with the plane, and
        // within the plane's shape when it has one (the stencil's 1 there goes up to 2).
        flush();
        if (!stencil) {
            state(DrawOp::Enable, GL_STENCIL_TEST);
            state(DrawOp::ClearStencil);
            state(DrawOp::StencilFunc, GL_ALWAYS, 1);
            state(DrawOp::StencilOp, GL_KEEP, GL_KEEP, GL_REPLACE);
        } else {
            state(DrawOp::StencilFunc, GL_EQUAL, 1);
            state(DrawOp::StencilOp, GL_KEEP, GL_KEEP, GL_INCR);
        }
        state(DrawOp::ColorMask, 0);
        float cx0 = xf.cropX0, cy0 = xf.cropY0, cx1 = xf.cropX1, cy1 = xf.cropY1;
        if (xf.perspective) {
            // The strip is open along the plane; far points don't survive the perspective: to its ends.
            const bool sized = p && p->width > 0 && p->height > 0;
            const float w = static_cast<float>(sized ? p->width : opt_.virtualWidth);
            const float h = static_cast<float>(sized ? p->height : opt_.virtualHeight);
            cx0 = std::max(cx0, 0.0f), cy0 = std::max(cy0, 0.0f), cx1 = std::min(cx1, w), cy1 = std::min(cy1, h);
        }
        const Vec2 c[4] = {xf.apply(cx0, cy0), xf.apply(cx1, cy0), xf.apply(cx1, cy1), xf.apply(cx0, cy1)};
        for (int i : {0, 1, 2, 0, 2, 3}) batch_.push_back({c[i].x, c[i].y, 0, 0, 1, 1, 1, 1});
        batchMode_ = Mode::Solid;
        flush();
        state(DrawOp::ColorMask, 1);
        state(DrawOp::StencilFunc, GL_EQUAL, stencil ? 2 : 1);
        state(DrawOp::StencilOp, GL_KEEP, GL_KEEP, GL_KEEP);
        stencil = true;
    }
    if (p && !p->video.empty()) {
        // The clip is the plane's picture, its top-left at the plane's local origin.
        if (PlaneVideo* v = planeVideo(n, *p, at.frame)) {
            float w = static_cast<float>(v->video->width()), h = static_cast<float>(v->video->height());
            const Vec2 c[4] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
            planeQuad(Mode::Texture, v->tex, xf, c, 0, 0, 1, 1, xf.color | 0xFF000000u,
                      xf.alpha * static_cast<float>((xf.color >> 24) & 0xFF) / 255.0f);
        }
    }
    // The engine composes every plane's pictures into the plane's video memory and shows that at the
    // plane's opacity (see maskedSurface). Drawn one by one at it they come out the same but where
    // they overlap: there the lower one would show through (Sengoku Koihime X fades a plane in with a
    // full-screen picture over the character). With a blend mode the same at any opacity: only the
    // composed picture meets what is behind the plane.
    const float opacity = xf.alpha * static_cast<float>((xf.color >> 24) & 0xFF) / 255.0f;
    const auto shown = [&](const PlaneItem& it) { return it.img->visible && it.img->alpha.at(at) > 0; };
    const bool together = opacity > 0 && (opacity < 1 || blendMode_ != 0) && std::count_if(items.begin(), items.end(), shown) > 1;
    const auto drawItem = [&](const PlaneItem& it, const PlaneXform& through) {
        auto sh = opt_.imageShift.find({it.layer, it.index});
        float sx = sh == opt_.imageShift.end() ? 0.0f : static_cast<float>(sh->second.first);
        float sy = sh == opt_.imageShift.end() ? 0.0f : static_cast<float>(sh->second.second);
        drawImage(*it.img, at, through, 1.0f, 0, 0, sx + it.offX, sy + it.offY);
    };
    if (std::any_of(items.begin(), items.end(), [](const PlaneItem& it) { return it.img->maskChannel != 0; })) {
        flush();
        if (stencil) state(DrawOp::Disable, GL_STENCIL_TEST);
        if (scissor) state(DrawOp::Disable, GL_SCISSOR_TEST);
        const uint8_t blend = blendMode_;
        float w = 0, h = 0;
        const bool skip = std::exchange(skipClear_, false);  // while composing a mask's clear pixels count
        const GLuint tex = maskedSurface(stage, n, items, at, w, h);
        skipClear_ = skip;
        if (blend) setBlendMode(blend);
        if (stencil) state(DrawOp::Enable, GL_STENCIL_TEST);
        if (scissor) state(DrawOp::Enable, GL_SCISSOR_TEST);
        const Vec2 c[4] = {{0, 0}, {w, 0}, {w, h}, {0, h}};
        premul_ = true;
        planeQuad(Mode::Texture, tex, xf, c, 0, 1, 1, 0, xf.color | 0xFF000000u,
                  xf.alpha * static_cast<float>((xf.color >> 24) & 0xFF) / 255.0f);
        flush();
        premul_ = false;
    } else if (together) {
        // As steps of the draw list, so that a picture that stays the same is still known to.
        const auto win = vramWindow(stage, n);
        const int32_t w = std::clamp(win ? (*win)[2] : opt_.virtualWidth, 1, 4096);
        const int32_t h = std::clamp(win ? (*win)[3] : opt_.virtualHeight, 1, 4096);
        const uint8_t blend = blendMode_;
        flush();
        if (blend) setBlendMode(0);
        const bool skip = std::exchange(skipClear_, false);
        state(DrawOp::Compose, w, h);
        for (const auto& it : items) drawItem(it, PlaneXform{});
        flush();
        state(DrawOp::Composed);
        setBlendMode(blend);
        skipClear_ = skip;
        const float fw = static_cast<float>(w), fh = static_cast<float>(h);
        const Vec2 c[4] = {{0, 0}, {fw, 0}, {fw, fh}, {0, fh}};
        premul_ = true;
        planeQuad(Mode::Texture, kComposed, xf, c, 0, 1, 1, 0, xf.color | 0xFF000000u, opacity);
        flush();
        premul_ = false;
    } else {
        for (const auto& it : items) drawItem(it, xf);
    }
    if (stencil || scissor) {
        flush();
        state(DrawOp::Disable, GL_STENCIL_TEST);
        state(DrawOp::Disable, GL_SCISSOR_TEST);
    }
}

StageRenderer::ParticleDraw StageRenderer::particleDraw(const cs2::Stage& stage, const cs2::ParticleLayer& p, cs2::Moment at) {
    // The engine's draw callback (Happiness 0x4fcf70, Amakano 2 0x586b90) works in screen terms
    // (cs2::projectParticles) and applies only what the layer is attached to: sscript attaches
    // every layer to the camera (native 1068 -> message 0x250, Happiness sscript 0x09f8e1), whose
    // position, scale and matrix (0x580d00 / 0x580db0 / 0x580d50) give C - P + S R (v - C). The
    // plane is not applied: the plugins follow it themselves from the fields the engine fills
    // (ParticleEffect::setPlanePos). Nor are the plane's alpha, colour or visibility.
    ParticleDraw d;
    const Texture* t = texture(p.texture + "|canvas");
    if (!t) return d;
    d.tex = t->id;
    PlaneXform xf;
    cameraXform(stage, at, xf);
    int32_t alpha = cs2::particleLayerOpacity(static_cast<int32_t>(std::lround(p.alpha.at(at))));
    const auto quads = cs2::projectParticles(*p.effect, static_cast<float>(opt_.virtualWidth), static_cast<float>(opt_.virtualHeight), alpha,
                                             p.effect->ahead(at.frame), at.part);
    d.blend = static_cast<uint8_t>(std::clamp(p.effect->blend(), 0, 5));
    d.sampler = &p.effect->samplerStates();
    d.quads.reserve(quads.size());
    for (const auto& q : quads) {
        if ((q.alpha[0] | q.alpha[1] | q.alpha[2] | q.alpha[3]) == 0) continue;
        // Record corners are top-left, top-right, bottom-left, bottom-right; each keeps its own
        // colour and alpha (the engine's vertices, a two-triangle strip: 0x580bf0 type 5).
        auto argb = [&](int k) { return static_cast<uint32_t>(q.alpha[k]) << 24 | q.rgb[k]; };
        d.quads.push_back({{xf.apply(q.c[0][0], q.c[0][1]), xf.apply(q.c[1][0], q.c[1][1]), xf.apply(q.c[3][0], q.c[3][1]),
                            xf.apply(q.c[2][0], q.c[2][1])},
                           {argb(0), argb(1), argb(3), argb(2)}, q.u0, q.v0, q.u1, q.v1});
    }
    return d;
}

void StageRenderer::particleQuads(const ParticleDraw& d) {
    flush();
    bool flat = true;
    for (const auto& q : d.quads) {
        flat = flat && std::equal(q.argb + 1, q.argb + 4, q.argb);
        quadCorners(Mode::Texture, d.tex, q.c, q.u0, q.v0, q.u1, q.v1, q.argb);
    }
    batchParticle_ = flat ? 2 : 1;
    flush();
    batchParticle_ = 0;
}

void StageRenderer::drawParticles(const ParticleDraw& d) {
    if (!d.tex) return;
    // The plugin's sampler states (cs2::ParticleEffect::samplerStates): the texture's address
    // modes for this layer's draw only. Otherwise the engine's MIRROR, which within the texture's
    // [0, 1] samples as the renderer's CLAMP_TO_EDGE does.
    const bool addressed = std::any_of(d.sampler->begin(), d.sampler->end(), [](const auto& s) { return s.type == 1 || s.type == 2; });
    if (addressed) direct();
    // The layer's own blend (the plugin's, cs2::ParticleEffect::blend()), then the one before.
    const uint8_t before = blendMode_;
    if (d.blend != before) {
        flush();
        setBlendMode(d.blend);
    }
    if (addressed) {
        flush();
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, d.tex);
        for (const auto& s : *d.sampler) {
            if (s.type != 1 && s.type != 2) continue;
            const GLint mode = s.value == 1 ? GL_REPEAT : s.value == 2 ? GL_MIRRORED_REPEAT : GL_CLAMP_TO_EDGE;
            glTexParameteri(GL_TEXTURE_2D, s.type == 1 ? GL_TEXTURE_WRAP_S : GL_TEXTURE_WRAP_T, mode);
        }
    }
    if (recording_) {
        for (const auto& q : d.quads) particleScreens_ += screens(q);
    }
    particleQuads(d);
    if (addressed) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, d.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    if (d.blend != before) setBlendMode(before);
}

float StageRenderer::screens(const ParticleDraw::Quad& q) const {
    const float w = static_cast<float>(opt_.virtualWidth), h = static_cast<float>(opt_.virtualHeight);
    const auto [x0, x1] = std::minmax({q.c[0].x, q.c[1].x, q.c[2].x, q.c[3].x});
    const auto [y0, y1] = std::minmax({q.c[0].y, q.c[1].y, q.c[2].y, q.c[3].y});
    const float box = std::max(0.0f, std::min(x1, w) - std::max(x0, 0.0f)) * std::max(0.0f, std::min(y1, h) - std::max(y0, 0.0f));
    const float own = std::fabs((q.c[2].x - q.c[0].x) * (q.c[3].y - q.c[1].y) - (q.c[3].x - q.c[1].x) * (q.c[2].y - q.c[0].y)) / 2;
    return std::min(box, own) / (w * h);
}

void StageRenderer::drawRaster(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items,
                               const PlaneXform& xf, const cs2::Kx2Mesh& grid, const cs2::Raster& raster,
                               cs2::Moment at) {
    const cs2::Raster wave = raster.at(at);  // through a `raster fade`
    // The plane is drawn flat into its own surface, then through its mesh with the vertices swayed
    // (Task_Eff_Raster's vertex callback) and the texture coordinates left in place.
    int w = std::clamp(static_cast<int>(std::ceil(grid.x1)), 1, 4096);
    int h = std::clamp(static_cast<int>(std::ceil(grid.y1)), 1, 4096);
    direct();
    flush();
    if (!surface_.fbo || surfaceW_ != w || surfaceH_ != h) {
        if (surface_.fbo) {
            glDeleteFramebuffers(1, &surface_.fbo);
            glDeleteTextures(1, &surface_.tex);
        }
        glGenTextures(1, &surface_.tex);
        glBindTexture(GL_TEXTURE_2D, surface_.tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        setTexParams(GL_LINEAR);
        glGenFramebuffers(1, &surface_.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, surface_.fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, surface_.tex, 0);
        surfaceW_ = w;
        surfaceH_ = h;
    }
    GLint prevFbo = 0, vp[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glGetIntegerv(GL_VIEWPORT, vp);
    float prevW = targetW_, prevH = targetH_;
    glBindFramebuffer(GL_FRAMEBUFFER, surface_.fbo);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(w, h);
    setBlendMode(0);  // the plane's own mode is the mesh's, below
    PlaneXform flat;
    const bool skip = std::exchange(skipClear_, false);
    drawPlaneContent(stage, n, items, flat, at, false);
    flush();
    skipClear_ = skip;
    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    begin(static_cast<int>(prevW), static_cast<int>(prevH));
    if (auto p = stage.planes.find(n); p != stage.planes.end() && p->second.blendMode) setBlendMode(p->second.blendMode);

    // The wave scrolls one pixel per 60 fps frame and wraps every whole <cycle> pixels.
    const float kTwoPi = 6.2831853f;
    int32_t cycle = std::max(1, static_cast<int32_t>(wave.cycle));
    // Task_Eff_Raster counts its time at the `effspd` speed (setEffectSpeed).
    const float time = static_cast<float>(at.frame - std::min(at.frame, wave.start));
    const bool between = at.part > 0 && at.frame >= wave.start && !raster.held(at.frame);
    float phase = std::fmod(between ? (time + at.part) * effectSpeed_ : std::floor(time * effectSpeed_), static_cast<float>(cycle));
    const Perspective tilted(*this, xf);
    for (const auto& v : grid.vertices) {
        float x = v.x, y = v.y;
        if (wave.dir == 1) x += std::sin(std::fmod(phase + v.y, wave.cycle) * kTwoPi / wave.cycle) * wave.amplitude;
        else y += std::sin(std::fmod(phase + v.x, wave.cycle) * kTwoPi / wave.cycle) * wave.amplitude;
        Vec2 s = xf.apply(x, y);
        batch_.push_back({s.x, s.y, v.x / static_cast<float>(w), 1.0f - v.y / static_cast<float>(h), 1, 1, 1, xf.alpha});
    }
    batchMode_ = Mode::Texture;
    batchTex_ = surface_.tex;
    premul_ = true;
    flush();
    premul_ = false;
}

void StageRenderer::sizeTarget(Target& t, int w, int h) {
    if (t.fbo) {
        glDeleteFramebuffers(1, &t.fbo);
        glDeleteTextures(1, &t.tex);
    }
    glGenTextures(1, &t.tex);
    glBindTexture(GL_TEXTURE_2D, t.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    setTexParams(GL_LINEAR);
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
}

void StageRenderer::bindScene() {
    glBindFramebuffer(GL_FRAMEBUFFER, scene_.fbo);
    if (!std::exchange(scene_.scenes, true))
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, sceneStencil_);
}

void StageRenderer::bindPlain(Target& t) {
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    if (std::exchange(t.scenes, false))
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
}

void StageRenderer::commit(const cs2::Transition& tr) {
    if (tr.id == lastTransitionId_) return;
    lastTransitionId_ = tr.id;
    // A render transition going on over a new commit keeps its old picture.
    const uint64_t pictured = tr.pictured ? tr.pictured : tr.id;
    if (tr.kind != cs2::Transition::Kind::Cut && pictured != tr.id && pictured == pictured_) return;
    pictured_ = pictured;
    if (tr.redrawn && tr.from) {
        // Its old picture is drawn from the stage as it was, only the depths it works on.
        const bool had = displayed_;
        kept_.tex = 0;
        drawScene(*tr.from, cs2::Moment{tr.fromFrame}, tr.depthFrom, tr.depthTo);
        kept_.tex = 0;
        std::swap(prev_, scene_);
        havePrev_ = had || havePrev_;
        return;
    }
    // A new commit: what was on screen (the last frame: settle) becomes the transition's starting image.
    std::swap(prev_, display_);
    // Any screen shown before counts, whatever its id: loading a save restarts the stage's
    // commit count at 0, and the next transition (a quick load's first `rdraw`) still fades
    // out of what is on screen.
    havePrev_ = displayed_;
}

bool StageRenderer::mixes(const cs2::Transition& tr, uint64_t frame) const {
    return havePrev_ && tr.active(frame);
}

void StageRenderer::composite(const cs2::Stage& stage, cs2::Moment at) {
    const auto& tr = stage.transition;
    const bool mixing = mixes(tr, at.frame);
    const bool mosaics = mixing && (tr.kind == cs2::Transition::Kind::Mosaic || tr.kind == cs2::Transition::Kind::FadeMosaic);
    if (!mosaics && !mosaicPictures_.empty()) dropMosaic();
    if (flipNew_.fbo && !(mixing && tr.kind == cs2::Transition::Kind::CellFlip)) {
        glDeleteFramebuffers(1, &flipNew_.fbo), glDeleteTextures(1, &flipNew_.tex);
        flipNew_ = {};
    }
    if (savings_ && !mixing) {
        // The scene as it is: nothing to copy. A frame's becomes display_ by changing places with it (or
        // is there already: drawScene); a picture between two frames is shown from where it was drawn.
        const bool there = kept_.tex && kept_.tex == display_.tex;
        if (!there && at.part <= 0) std::swap(scene_, display_);
        composed_ = there || at.part <= 0 ? &display_ : &scene_;
        if (at.part <= 0) displayed_ = true;
        return;
    }
    if (at.part > 0 && !between_.fbo) sizeTarget(between_, opt_.virtualWidth, opt_.virtualHeight);
    Target& mix = at.part > 0 ? between_ : display_;
    composed_ = &mix;
    float t = 1.0f;
    int kind = 0;
    if (mixing) {
        // (One of a single frame is a jump.)
        const float part = tr.frames > 1 && at.frame >= tr.start + tr.delay ? at.part : 0.0f;
        t = std::min(1.0f, (static_cast<float>(tr.elapsed(at.frame)) + part) / static_cast<float>(tr.frames));
        kind = tr.kind == cs2::Transition::Kind::Fade ? 1 : 2;
    }
    if (mosaics) {
        bindPlain(mix);
        mosaic(tr, static_cast<uint32_t>(tr.elapsed(at.frame)), mix);
        if (at.part <= 0) displayed_ = true;
        return;
    }
    // The page turn draws the new screen whole, then the old one on the turning page; the break
    // the new screen whole, then the old one's pieces.
    const bool pageFlip = kind != 0 && tr.kind == cs2::Transition::Kind::PageFlip;
    const bool breaking = kind != 0 && tr.kind == cs2::Transition::Kind::Break;
    const bool cellFlip = kind != 0 && tr.kind == cs2::Transition::Kind::CellFlip;
    if (pageFlip || breaking || cellFlip) kind = 0;
    const Texture* mask = kind == 2 && !tr.mask.empty() ? texture(tr.mask) : nullptr;

    bindPlain(mix);
    glViewport(0, 0, opt_.virtualWidth, opt_.virtualHeight);
    if (savings_) {  // all of it is drawn over
        const GLenum old = GL_COLOR_ATTACHMENT0;
        glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &old);
    }
    glDisable(GL_BLEND);
    glUseProgram(transitionProgram_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, prev_.tex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, scene_.tex);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, mask ? mask->id : scene_.tex);
    glUniform1i(uPrev_, 0);
    glUniform1i(uNext_, 1);
    glUniform1i(uMask_, 2);
    glUniform1f(uT_, pageFlip || breaking || cellFlip ? 1.0f : t);
    glUniform1i(uKind_, kind);
    glUniform1i(uHasMask_, mask ? 1 : 0);
    glUniform1i(uHard_, tr.hard ? 1 : 0);
    glBindVertexArray(emptyVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glActiveTexture(GL_TEXTURE0);
    if (pageFlip) drawPageFlip(tr, t);
    if (cellFlip) drawCellFlip(tr, t);
    if (breaking) drawBreak(tr, tr.elapsed(at.frame), tr.frames > 1 && at.frame >= tr.start + tr.delay ? at.part : 0.0f);
    if (at.part <= 0) displayed_ = true;
}

void StageRenderer::dropMosaic() {
    for (Target& t : mosaicPictures_) {
        if (t.fbo) glDeleteFramebuffers(1, &t.fbo), glDeleteTextures(1, &t.tex);
    }
    mosaicPictures_.clear();
    mosaicLevels_.clear();
}

void StageRenderer::drawMosaic(GLuint src, int sw, int sh, GLuint fbo, int w, int h, int block, float alpha) {
    if (!mosaicProgram_) mosaicProgram_ = link(kTransitionVs, kMosaicFs);
    glDisable(GL_BLEND);
    glUseProgram(mosaicProgram_);
    auto uniform = [&](const char* name) { return glGetUniformLocation(mosaicProgram_, name); };
    glUniform1i(uniform("uSrc"), 0);
    glUniform1i(uniform("uNext"), 1);
    glBindVertexArray(emptyVao_);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, w, h);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, scene_.tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, src);
    glUniform2i(uniform("uSrcSize"), sw, sh);
    glUniform2i(uniform("uSize"), w, h);
    glUniform1i(uniform("uBlock"), block);
    glUniform1f(uniform("uAlpha"), alpha);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
}

void StageRenderer::makeMosaic(const cs2::Transition& tr, int32_t picture) {
    // Both keep their pictures from the start (cs2::mosaicLevels), the new screen's too for `rwmos`, whatever
    // the stage does meanwhile; `rfmos` fades over the live one.
    const int W = opt_.virtualWidth, H = opt_.virtualHeight;
    if (mosaicLevels_.empty() || mosaicStart_ != tr.start) {
        dropMosaic();
        mosaicStart_ = tr.start;
        mosaicLevels_ = cs2::mosaicLevels(tr, W, H);
        mosaicPictures_.resize(mosaicLevels_.size());
    }
    // Each from the one a step finer: the old screen's come in that order, the new one's from the end.
    const size_t n = mosaicLevels_.size();
    GLuint src = picture ? scene_.tex : prev_.tex;
    int sw = W, sh = H;
    for (size_t i = 0; i < n; ++i) {
        const size_t k = picture ? n - 1 - i : i;
        const auto& l = mosaicLevels_[k];
        if (l.picture != picture || mosaicPictures_[k].fbo) return;
        sizeTarget(mosaicPictures_[k], l.w, l.h);
        drawMosaic(src, sw, sh, mosaicPictures_[k].fbo, l.w, l.h, 0, 1.0f);
        src = mosaicPictures_[k].tex, sw = l.w, sh = l.h;
    }
}

void StageRenderer::mosaic(const cs2::Transition& tr, uint32_t elapsed, const Target& mix) {
    const int W = opt_.virtualWidth, H = opt_.virtualHeight;
    makeMosaic(tr, 0);
    const int32_t k = cs2::mosaicLevelAt(mosaicLevels_, elapsed);
    if (k < 0) {
        drawMosaic(scene_.tex, W, H, mix.fbo, W, H, 0, 1.0f);
    } else {
        const auto& l = mosaicLevels_[static_cast<size_t>(k)];
        drawMosaic(mosaicPictures_[static_cast<size_t>(k)].tex, l.w, l.h, mix.fbo, W, H, tr.mosaicSoft || l.block == 1 ? 0 : l.block,
                   static_cast<float>(l.alpha) / 255.0f);
    }
}

void StageRenderer::drawBreak(const cs2::Transition& tr, uint64_t elapsed, float part) {
    // cs2.exe kcTaskRenderWBreak. Pass 0 clears to black and draws the layers to depth 45000 (the
    // new screen, drawn above), pass 1 the old screen's pieces, pass 2 the layers past it (the
    // window, drawn later here). Coordinates are D3D's pretransformed pixels (a corner at -0.5).
    const float W = static_cast<float>(opt_.virtualWidth), H = static_cast<float>(opt_.virtualHeight);
    using M3 = std::array<float, 9>;
    auto mul = [](const M3& a, const M3& b) {
        M3 r{};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) r[i * 3 + j] = a[i * 3] * b[j] + a[i * 3 + 1] * b[3 + j] + a[i * 3 + 2] * b[6 + j];
        return r;
    };
    // D3DXMatrixRotationX / Y / Z, for row vectors (v' = v M).
    auto rotX = [](float a) { float c = std::cos(a), s = std::sin(a); return M3{1, 0, 0, 0, c, s, 0, -s, c}; };
    auto rotY = [](float a) { float c = std::cos(a), s = std::sin(a); return M3{c, 0, -s, 0, 1, 0, s, 0, c}; };
    auto rotZ = [](float a) { float c = std::cos(a), s = std::sin(a); return M3{c, s, 0, -s, c, 0, 0, 0, 1}; };
    auto apply = [](const std::array<float, 3>& v, const M3& m) {
        return std::array<float, 3>{v[0] * m[0] + v[1] * m[3] + v[2] * m[6], v[0] * m[1] + v[1] * m[4] + v[2] * m[7],
                                    v[0] * m[2] + v[1] * m[5] + v[2] * m[8]};
    };
    if (tr.start != breakStart_ || elapsed < breakElapsed_) {
        // Message 0x209 -> 0x5fda00: the screen in cells, w x h pixels from the top left (the last
        // ones run past the edge), each two triangles (corners 0 1 2 and 1 2 3 of x0 y0, x1 y0,
        // x0 y1, x1 y1). Each piece: its centre (the corners' mean); a speed, random 0-1 times
        // `speed`, along (0, 0, 1) turned about x by (its distance from the screen's centre / the
        // centre's from the corner) x 45 degrees and about z by atan2(dx, -dy) of that offset,
        // then flattened (z 0): straight outwards, faster the farther out; a spin about each axis
        // of `spin` x (0.5 - random 0-1) degrees a frame. The randoms are the engine's MT19937
        // (0x5c1fa0, the output / 2^32), shared with everything else it draws randoms for, so the
        // pieces cannot match a PC run: here a generator of its own, seeded as the engine's first
        // (4357). Fitted: not compared with PC.
        breakStart_ = tr.start;
        breakElapsed_ = 0;
        breakPieces_.clear();
        cs2::MersenneTwister rng(4357);
        auto rnd = [&] { return static_cast<float>(static_cast<double>(rng.next()) * 2.3283064365386963e-10); };
        const int cw = std::max(1, tr.breakCellW), ch = std::max(1, tr.breakCellH);
        const float cx = W * 0.5f, cy = H * 0.5f, reach = std::sqrt(cx * cx + cy * cy);
        const float kRad = 3.14159274f / 180.0f;
        for (int y = 0; static_cast<float>(y) < H; y += ch) {
            for (int x = 0; static_cast<float>(x) < W; x += cw) {
                const float xs[4] = {static_cast<float>(x), static_cast<float>(x + cw), static_cast<float>(x), static_cast<float>(x + cw)};
                const float ys[4] = {static_cast<float>(y), static_cast<float>(y), static_cast<float>(y + ch), static_cast<float>(y + ch)};
                for (const auto& tri : {std::array<int, 3>{0, 1, 2}, std::array<int, 3>{1, 2, 3}}) {
                    BreakPiece p;
                    for (int k = 0; k < 3; ++k) {
                        const int i = tri[static_cast<size_t>(k)];
                        p.corner[static_cast<size_t>(k)] = {xs[i] - 0.5f, ys[i] - 0.5f, xs[i] / W, ys[i] / H};
                    }
                    for (int a = 0; a < 2; ++a)
                        p.centre[static_cast<size_t>(a)] = (p.corner[0][static_cast<size_t>(a)] + p.corner[1][static_cast<size_t>(a)] +
                                                            p.corner[2][static_cast<size_t>(a)]) / 3.0f;
                    const float dx = p.centre[0] - cx, dy = p.centre[1] - cy;
                    const float dist = std::sqrt(dx * dx + dy * dy);
                    const float speed = rnd() * tr.breakSpeed;
                    const M3 aim = mul(rotX(dist / reach * 0.785398185f), rotZ(static_cast<float>(std::atan2(static_cast<double>(dx), -static_cast<double>(dy)))));
                    p.vel = apply({0, 0, speed}, aim);
                    p.vel[2] = 0;
                    for (float& w : p.spin) w = tr.breakSpin * 0.5f * 3.14159274f / 180.0f - rnd() * (tr.breakSpin * kRad);
                    breakPieces_.push_back(p);
                }
            }
        }
    }
    // Each frame (0x5fe640 pass 1): the frames since the last, dt, turn each piece on by its spin x
    // dt about x, then y, then z, and move it by its velocity x dt; a corner is its offset from the
    // centre turned, plus the centre and the movement. Alpha 255 less elapsed x 255 / frames.
    const float dt = static_cast<float>(elapsed - breakElapsed_);
    breakElapsed_ = elapsed;
    auto fly = [&](BreakPiece& p, float time) {
        p.turn = mul(mul(mul(p.turn, rotX(p.spin[0] * time)), rotY(p.spin[1] * time)), rotZ(p.spin[2] * time));
        for (int a = 0; a < 3; ++a) p.pos[static_cast<size_t>(a)] += p.vel[static_cast<size_t>(a)] * time;
    };
    if (dt > 0) {
        for (auto& p : breakPieces_) fly(p, dt);
    }
    const uint64_t frames = std::max<uint64_t>(1, tr.frames);
    const float alpha = part > 0 ? std::max(0.0f, 1.0f - (static_cast<float>(elapsed) + part) / static_cast<float>(frames))
                                 : static_cast<float>(255 - std::min<uint64_t>(255, elapsed * 255 / frames)) / 255.0f;
    // Seen from 1000 in front (0x5fea60): a corner with z 0 stays where it is; others scale by
    // 1000 / (1000 - z) about the texture's far corner (W, H; its size, the screen's where the
    // device takes any size), as the engine does. Nearer pieces drawn last (the engine tests depth).
    struct V { float x, y, u, v; };
    std::vector<std::pair<float, std::array<V, 3>>> tris;
    tris.reserve(breakPieces_.size());
    for (const auto& piece : breakPieces_) {
        BreakPiece p = piece;
        if (part > 0) fly(p, part);  // on from the frame's place, which stays the piece's
        std::array<V, 3> t{};
        float depth = 0;
        for (size_t k = 0; k < 3; ++k) {
            const auto& c = p.corner[k];
            auto q = apply({c[0] - p.centre[0], c[1] - p.centre[1], 0.0f}, p.turn);
            q[0] += p.centre[0] + p.pos[0], q[1] += p.centre[1] + p.pos[1], q[2] += p.pos[2];
            float x = q[0], y = q[1];
            if (q[2] != 0.0f) {
                const float den = 1000.0f - q[2];
                const float s = std::max(0.0f, 1000.0f / (den != 0.0f ? den : 1.0f));
                x = (x - W) * s + W, y = (y - H) * s + H;
            }
            depth += q[2];
            t[k] = {x + 0.5f, y + 0.5f, c[2], 1.0f - c[3]};
        }
        tris.push_back({depth, t});
    }
    std::stable_sort(tris.begin(), tris.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    begin(static_cast<int>(W), static_cast<int>(H));
    glEnable(GL_BLEND);
    batchMode_ = Mode::Texture;
    batchTex_ = prev_.tex;
    for (const auto& [d, t] : tris) {
        for (const auto& v : t) batch_.push_back({v.x, v.y, v.u, v.v, 1, 1, 1, alpha});
    }
    flush();
}

void StageRenderer::drawCellFlip(const cs2::Transition& tr, float t) {
    // cs2.exe kcTaskRenderCFlip (Amakano 2). On start (message 400, 0x592ea0) the screen is cut into
    // w x h cells (0x5925a0), and their corners and centres are turned by sweep = angle + axis
    // about the screen's centre (0x592370: x cos + y sin, y cos - x sin, 0x60fc00's turn); the line
    // runs from the largest turned centre y to the smallest less the band. Each frame (0x5932e0) a
    // cell whose centre is d past the line is turned over by min(d / band, 1) x pi: none, the old
    // screen flat; up to pi / 2 the old screen's cell, from there the new screen's cell by that
    // less pi; pi, the new screen flat. A turn takes the corners relative to the cell's centre,
    // turns them by -axis, about x by the angle (0x60fae0: y cos, z = -y sin), back by axis, sees
    // them from 2000 in front (x and y times 2000 / (2000 + z), 0x608880 / 0x60fe40), adds the
    // centre and turns back by -sweep. The draw (0x593080) fills the screen with the colour, then the
    // old screen's cells, then the new one's. Both are pictures taken once, the new one before the time starts (native 859
    // with 1, 0x5854a0 -> texture 1; the draw binds -2, 0x577f40), so what moves on it stands still until the end.
    const float W = static_cast<float>(opt_.virtualWidth), H = static_cast<float>(opt_.virtualHeight);
    const float cx = W * 0.5f, cy = H * 0.5f;
    const int cw = std::max(1, tr.flipCellW), ch = std::max(1, tr.flipCellH);
    const int cols = (static_cast<int>(W) + cw - 1) / cw, rows = (static_cast<int>(H) + ch - 1) / ch;
    const float kPi = 3.14159274f;
    struct P { float x, y; };
    auto turn = [](P p, float a) { const float c = std::cos(a), s = std::sin(a); return P{p.x * c + p.y * s, p.y * c - p.x * s}; };
    const float sweep = tr.flipAngle + tr.flipAxis;
    auto turned = [&](float x, float y) { return turn(P{x - cx, y - cy}, sweep); };
    float maxY = -10000.0f, minY = 10000.0f;
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            const P c = turned(static_cast<float>(i * cw) + cw * 0.5f, static_cast<float>(j * ch) + ch * 0.5f);
            maxY = std::max(maxY, c.y), minY = std::min(minY, c.y);
        }
    }
    const float band = std::max(1.0f, tr.flipBand);
    const float line = t * ((minY - band) - maxY) + maxY;
    struct V { float x, y, u, v; };
    std::vector<V> front, back;
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            const float x0 = static_cast<float>(i * cw), y0 = static_cast<float>(j * ch);
            const float x1 = std::min(W, x0 + cw), y1 = std::min(H, y0 + ch);
            const P c = turned(x0 + cw * 0.5f, y0 + ch * 0.5f);
            float a = 0;
            if (c.y >= line) a = c.y - line >= band ? kPi : (c.y - line) / band * kPi;
            const bool old = a < kPi * 0.5f;
            const float by = old ? a : a - kPi;  // the angle the shown face is turned by
            auto place = [&](float x, float y) {
                V out{x, y, x / W, 1.0f - y / H};
                if (a == 0 || a >= kPi) return out;
                const P v = turned(x, y);
                P d = turn(P{v.x - c.x, v.y - c.y}, -tr.flipAxis);
                const float z = -d.y * std::sin(by);
                d.y *= std::cos(by);
                d = turn(d, tr.flipAxis);
                const float s = std::max(0.0f, 2000.0f / (2000.0f + z));
                const P back = turn(P{d.x * s + c.x, d.y * s + c.y}, -sweep);
                out.x = back.x + cx, out.y = back.y + cy;
                return out;
            };
            const V a0 = place(x0, y0), b0 = place(x1, y0), c0 = place(x0, y1), d0 = place(x1, y1);
            auto& to = old ? front : back;
            to.insert(to.end(), {a0, b0, c0, b0, d0, c0});
        }
    }
    begin(static_cast<int>(W), static_cast<int>(H));
    glDisable(GL_BLEND);
    const Vec2 screen[4] = {{0, 0}, {W, 0}, {W, H}, {0, H}};
    quadCorners(Mode::Solid, 0, screen, 0, 0, 1, 1, tr.flipColor | 0xFF000000u, 1.0f);
    flush();
    for (const auto* cells : {&front, &back}) {
        batchMode_ = Mode::Texture;
        batchTex_ = cells == &front ? prev_.tex : flipNew_.fbo ? flipNew_.tex : scene_.tex;
        for (const auto& v : *cells) batch_.push_back({v.x, v.y, v.u, v.v, 1, 1, 1, 1});
        flush();
    }
    glEnable(GL_BLEND);
}

void StageRenderer::drawPageFlip(const cs2::Transition& tr, float t) {
    // cs2.exe kcTaskRenderPFlip. The page is the screen in 32-pixel cells (0x591090). On start
    // (message 0x18c, 0x5916e0) each point is turned by the angle about the screen's centre and the
    // span of its turned y noted; each frame (0x591d30) the fold line runs from the largest y to
    // the smallest less the radius, and points past it wrap round a cylinder of that radius (an
    // arc of a / r for the distance a past the line), going on flat beyond the fold's arc (fold x
    // radius) in the turned-over direction. Points are then seen from 2000 in front of the page
    // (x and y times 2000 / (2000 + depth), 0x608880) and turned back.
    const float W = static_cast<float>(opt_.virtualWidth), H = static_cast<float>(opt_.virtualHeight);
    const float cx = W * 0.5f, cy = H * 0.5f, r = tr.flipRadius;
    const float ca = std::cos(tr.flipAngle), sa = std::sin(tr.flipAngle);
    const float cf = std::cos(tr.flipFold), sf = std::sin(tr.flipFold);
    const int cell = 32;
    const int cols = (static_cast<int>(W) + cell - 1) / cell, rows = (static_cast<int>(H) + cell - 1) / cell;
    struct P { float X, Y; };
    auto turned = [&](float x, float y) { float rx = x - cx, ry = y - cy; return P{rx * ca + ry * sa, ry * ca - rx * sa}; };
    float maxY = -100000.0f, minY = 100000.0f;
    for (int j = 0; j <= rows; ++j) {
        for (int i = 0; i <= cols; ++i) {
            P p = turned(std::min(W, static_cast<float>(i * cell)), std::min(H, static_cast<float>(j * cell)));
            maxY = std::max(maxY, p.Y), minY = std::min(minY, p.Y);
        }
    }
    const float line = ((minY - r) - maxY) * t + maxY;
    struct V { float x, y, depth, u, v; };
    auto place = [&](float x, float y) {
        P p = turned(x, y);
        float px = p.X, py = p.Y, dz = 0;
        if (p.Y >= line) {
            float a = p.Y - line;
            if (a >= tr.flipFold * r) {
                float a2 = a - tr.flipFold * r;
                py = line + r * sf + cf * a2;
                dz = r * (cf - 1.0f) - sf * a2;
            } else {
                float b = r > 0 ? a / r : 0.0f;
                py = line + r * std::sin(b);
                dz = r * std::cos(b) - r;
            }
            float s = std::max(0.0f, 2000.0f / (dz + 2000.0f));
            px *= s, py *= s;
        }
        // Back from the turned frame (0x60fc00 with -angle).
        return V{cx + px * ca - py * sa, cy + py * ca + px * sa, dz, x / W, 1.0f - y / H};
    };
    std::vector<std::array<V, 3>> tris;
    tris.reserve(static_cast<size_t>(cols * rows * 2));
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < cols; ++i) {
            float x0 = static_cast<float>(i * cell), y0 = static_cast<float>(j * cell);
            float x1 = std::min(W, x0 + cell), y1 = std::min(H, y0 + cell);
            V a = place(x0, y0), b = place(x1, y0), c = place(x0, y1), d = place(x1, y1);
            tris.push_back({a, b, c});
            tris.push_back({b, d, c});
        }
    }
    // The engine draws with depth; here far triangles first (the turned part is nearer).
    std::stable_sort(tris.begin(), tris.end(), [](const auto& p, const auto& q) {
        return p[0].depth + p[1].depth + p[2].depth > q[0].depth + q[1].depth + q[2].depth;
    });
    begin(static_cast<int>(W), static_cast<int>(H));
    glDisable(GL_BLEND);
    batchMode_ = Mode::Texture;
    batchTex_ = prev_.tex;
    for (const auto& tri : tris) {
        for (const auto& v : tri) batch_.push_back({v.x, v.y, v.u, v.v, 1, 1, 1, 1});
    }
    flush();
    glEnable(GL_BLEND);
}

FontAtlas* StageRenderer::atlasFor(const std::string& key, int32_t want) {
    // A font a script chose (`layout font` / `fontind`), loaded once; the game's font otherwise.
    // Bold (the config's `fontweight`, or the string's `layout weight`): the family's bold face
    // where there is one, else the face emboldened as Windows does (FontAtlas fakeBold); the game's
    // font too.
    const int32_t weight = (want > 0 ? want : textWeight_) > 550 ? 700 : 400;
    if (weight == 400 && (key.empty() || !opt_.fontLoader)) return font_.get();
    auto it = fonts_.find({key, weight});
    if (it == fonts_.end()) {
        int face = 0;
        bool fake = false;
        Bytes data = opt_.fontLoader ? opt_.fontLoader(key, weight, face, fake) : Bytes{};
        if (data.empty() && key.empty() && font_->valid()) {
            // The stand-in for a game font Nyanroid lacks (MS Gothic), emboldened.
            data = font_->data();
            face = font_->face();
            fake = !cs2::fontFamilyInfo(data, face).bold;
        }
        std::unique_ptr<FontAtlas> atlas;
        if (!data.empty()) {
            atlas = std::make_unique<FontAtlas>(std::move(data), face, fake);
            if (!atlas->valid()) atlas.reset();
        }
        it = fonts_.emplace(std::make_pair(key, weight), std::move(atlas)).first;
    }
    if (it->second) return it->second.get();
    return key.empty() ? font_.get() : atlasFor({});
}

float StageRenderer::measure(const std::string& text, float sizeV) const {
    int px = std::max(1, static_cast<int>(std::lround(sizeV * viewScale_)));
    float w = 0;
    uint32_t prev = 0;
    for (size_t i = 0; i < text.size();) {
        uint32_t cp = nextCodepoint(text, i);
        if (prev) w += cur_->kern(prev, cp, px);
        w += cur_->glyph(cp, px).advance;
        prev = cp;
    }
    return w / viewScale_;
}

void StageRenderer::drawText(const std::string& text, float x, float y, float sizeV, uint32_t argb, float alpha,
                             size_t maxChars) {
    int px = std::max(1, static_cast<int>(std::lround(sizeV * viewScale_)));
    float penX = viewX_ + x * viewScale_;
    float baseY = viewY_ + y * viewScale_ + cur_->ascent(px);
    size_t n = 0;
    uint32_t prev = 0;
    float shadow = std::max(1.0f, px / 14.0f);
    for (size_t i = 0; i < text.size() && n < maxChars; ++n) {
        uint32_t cp = nextCodepoint(text, i);
        if (prev) penX += cur_->kern(prev, cp, px);
        const Glyph& g = cur_->glyph(cp, px);
        if (g.x1 > g.x0) {
            Rect r{penX + g.x0, baseY + g.y0, g.x1 - g.x0, g.y1 - g.y0};
            Rect s{r.x + shadow, r.y + shadow, r.w, r.h};
            quad(Mode::Glyph, cur_->texture(), s, g.u0, g.v0, g.u1, g.v1, 0xB0000000, alpha);
            quad(Mode::Glyph, cur_->texture(), r, g.u0, g.v0, g.u1, g.v1, argb, alpha);
        }
        penX += g.advance;
        prev = cp;
    }
}

std::vector<StageRenderer::LaidGlyph> StageRenderer::layoutMessage(const cs2::MessageText& text, const Rect& area,
                                                                   const float sizes[5], float lineHeight,
                                                                   const Rect* alignBox) const {
    // In the game's own pixels, the result placed on the screen at the end: the engine measures and
    // lays out its text at the game's size whatever the window's (grisaia.exe 0x548670 / 0x548430,
    // Nekopara 0x693240, Amakano 2 0x625b00: the glyph's size +0x1c into the measure, no window
    // scale), so a line breaks at the same place on every screen, also where a word ends exactly at
    // the edge. Measured at the screen's size, rounding made Fruit's letters 4% too wide at
    // 1280x720, and a full page took a fifth line, off the screen.
    std::vector<LaidGlyph> out;
    const float left = area.x;
    const float right = left + area.w;
    const float lineH = lineHeight;
    float penX = left;
    float penY = area.y;
    const float startY = penY;
    size_t lineStart = 0;  // index in `out` of the first glyph on the current line

    struct Item {
        uint32_t cp;
        int px;         // the size in the game's pixels
        float size;
        uint32_t color;
        uint8_t align;
        bool dbcs;      // double-byte in Shift-JIS
        int16_t group;  // `[...]` word group, -1 none
        bool italic;
        bool ruby;      // a group's reading (glyph type 2)
        uint8_t codes;  // control codes right before it (TextSpan::codes)
    };
    std::vector<Item> items;
    bool anyRuby = false;
    for (const auto& span : text.spans) {
        // `\f<n>`: pixels outright; `\f+<n>` / `\f-<n>`: from the level's size (cs2.exe 0x6937a0).
        // Ruby: `\fr<n>` pixels, else the ruby size of its level (`layout rsize`).
        const int level = std::clamp(static_cast<int>(span.size) + 2, 0, 4);
        float size = span.px >= 0 ? static_cast<float>(span.px)
                     : span.ruby  ? std::max(1.0f, rubySizes_[level])
                                  : std::max(1.0f, sizes[level] + span.dpx);
        int px = std::max(1, static_cast<int>(std::lround(size)));
        anyRuby |= span.ruby;
        bool first = true;
        for (size_t i = 0; i < span.text.size();) {
            const uint32_t cp = nextCodepoint(span.text, i);
            items.push_back({cp, px, size, span.color, span.align, sjisDoubleByte(cp), span.group, span.italic, span.ruby, uint8_t{0}});
            if (first) items.back().codes = span.codes;
            first = false;
        }
    }

    // CatSystem2 lays text out on a fixed grid: a full-width character occupies one cell of
    // the font size, a half-width (ASCII/half-width kana) character half a cell. Glyphs are
    // centred in their cell.
    auto cellOf = [&](const Item& it) {
        // Proportional text (`layout fontfix 0`): each glyph its own advance, rounded to whole pixels
        // as the engine's FreeType renderer does (Yukikoi's English lines measure exactly so).
        if (proportional_ && !isUserGlyph(it.cp)) return std::round(cur_->glyph(it.cp, it.px).advance);
        // A double-byte character is `size` wide in fixed mode, whatever its glyph's width (grisaia.exe
        // 0x546a30, the GDI measure): Amakano 1's ’ in Meiryo takes a whole cell on PC.
        if (it.dbcs || isUserGlyph(it.cp)) return it.size;
        // A single-byte character in fixed mode: its own width, at least (size + 1) / 2 whole pixels
        // (grisaia.exe 0x546a30, the GDI measure: GetTextExtentPoint32 raised to that minimum). GDI's
        // widths are the hinted advances, the scaled ones rounded to whole pixels: Amakano 1's Meiryo
        // lines on PC run 9-10 pixels longer than floored widths give (MS Gothic's and Grisaia's
        // half-width letters are the same either way).
        return std::max(std::floor((it.size + 1.0f) / 2.0f), std::round(cur_->glyph(it.cp, it.px).advance));
    };
    auto advanceOf = [&](const Item& it) { return cellOf(it) + letterSpacing_; };
    // `layout indent` (grisaia.exe 0x54a670 with 0x549ba0 / 0x549af0): when the text opens with a
    // bracket, every later line (wrapped or after a newline) starts that bracket's width in, unless
    // it begins with a bracket itself. The engine's sets: （［｛「『([{｢, and the same without 『.
    auto opensBracket = [](uint32_t cp) {
        switch (cp) {
        case 0xFF08: case 0xFF3B: case 0xFF5B: case 0x300C: case 0x300E: case '(': case '[': case '{': case 0xFF62:
            return true;
        default:
            return false;
        }
    };
    float hang = 0;
    if (hanging_ && !items.empty() && opensBracket(items[0].cp)) hang = advanceOf(items[0]);
    auto lineLeft = [&](size_t next) { return next < items.size() && opensBracket(items[next].cp) ? left : left + hang; };

    // Line breaks (cs2.exe 0x695640 with 0x694b90 / 0x694c50 / 0x694ec0; grisaia.exe 0x54a670 with
    // 0x549c80 / 0x549d40 / 0x549fb0; ported in engineBreak below). A glyph that would end past
    // width - margin right ends the line, and the break is then adjusted with the text object's sets
    // (cs2::FesInstance::kKinsokuDefaults, or the script's `layout prof`), in short:
    // - an opener (set 1) is not left at a line's end: it moves down (0x694b90);
    // - a no-line-start character (set 0) that overflows stays on the line when it fits in the box's
    //   full width (the right margin is room for it; a full-width space always stays), else it pulls
    //   up to three characters back down with it so the next line does not start with it (0x694c50);
    // - a group the break falls inside stays whole on the line when its rest fits in the full width,
    //   and so do the set 0 characters right after it, the plain space among them, else it moves down
    //   whole (0x694ec0, the characters after it from 0x695081 and back to before the group at
    //   0x69516b; set 2's …‥― runs too). The engine's groups are `[...]`
    //   (0x696010 / 0x692a60); English text breaks only between words on PC, so each run of
    //   characters other than spaces holding an ASCII letter, digit or quote mark (with the
    //   punctuation on it) is a group here (fitted: Nekopara 3 and Yukikoi's English lines against
    //   PC screenshots; see wordEnd).
    const float fullRight = right + wrapSlack_;
    std::u32string sets[3];
    static const std::u32string punct = [] {
        std::u32string all;
        for (const char* src : cs2::FesInstance::kKinsokuDefaults) {
            const std::string t = src;
            for (size_t p = 0; p < t.size();) all.push_back(nextCodepoint(t, p));
        }
        return all;
    }();
    for (int k = 0; k < 3; ++k) {
        const std::string src = kinsoku_ ? kinsoku_[k] : std::string(cs2::FesInstance::kKinsokuDefaults[k]);
        for (size_t p = 0; p < src.size();) sets[k].push_back(nextCodepoint(src, p));
    }
    // The sets hold Shift-JIS codes: Unicode's other readings of the same code count as them.
    auto norm = [](uint32_t cp) -> uint32_t {
        switch (cp) {
        case 0x2014: return 0x2015;  // ― (0x815C)
        case 0x301C: return 0xFF5E;  // ～ (0x8160)
        case 0x2212: return 0xFF0D;  // － (0x817C)
        default: return cp;
        }
    };
    auto inSet = [&](int k, uint32_t cp) { return sets[k].find(norm(cp)) != std::u32string::npos; };
    auto attaches = [&](uint32_t cp) { return !isWide(cp) || punct.find(norm(cp)) != std::u32string::npos; };
    // The glyphs laid out together from item i on: a `[...]` group, a run of set 2, or one character
    // (0x694ec0: a glyph's group is set only between brackets, 0x696010 / 0x692a60). Proportional
    // text also keeps unbracketed words whole (Fitted: Nekopara's and Yukikoi's English, all
    // proportional, break only between words on PC, by a mechanism not found; fixed-pitch text
    // breaks inside them, as Amakano 1's translation does on PC).
    // A proportional word (fitted, above): the attached run from i holding an ASCII character other
    // than a space or the engine's no-line-start punctuation (!),.:;?]}, the ASCII of its default
    // set 0): a letter, a digit, or a quote mark, bracket or dash going with them, so English runs
    // such as `♡"` stay whole; i itself when there is none. The class is the character's, whatever
    // sets the script loads, so a run of other punctuation (♪」, ①」, !?」, ……」, ～♪) is never a
    // word. The engine has no word groups outside `[...]` and hangs set-0 characters while each is
    // narrower than the room (cs2.exe 0x694c50, 0x694d42-0x694d45; grisaia.exe 0x549d40,
    // 0x549e3a-0x549e3d): such a run takes its break as a lone character does, with the text
    // object's sets (where a script empties them but for the full-width space, as Nekopara's
    // Japanese and Chinese windows do, nothing else hangs and the break stays at the overflow:
    // 0x6958e0 -> 0x694b90 / 0x694c50 / 0x694ec0 find nothing to move).
    static const std::u32string asciiStops = [] {
        std::u32string s;
        const std::string t = cs2::FesInstance::kKinsokuDefaults[0];
        for (size_t p = 0; p < t.size();) {
            if (const uint32_t cp = nextCodepoint(t, p); cp < 0x80) s.push_back(cp);
        }
        return s;
    }();
    auto wordChar = [](uint32_t cp) { return cp > ' ' && cp < 0x80 && asciiStops.find(cp) == std::u32string::npos; };
    auto wordEnd = [&](size_t i) {
        size_t j = i;
        bool word = false;
        while (proportional_ && j < items.size() && items[j].group < 0 && items[j].cp != ' ' && items[j].cp != '\n' && attaches(items[j].cp))
            word |= wordChar(items[j++].cp);
        return word ? j : i;
    };
    auto unitEnd = [&](size_t i) {
        const uint32_t cp = items[i].cp;
        if (items[i].group >= 0) {
            size_t j = i;
            while (j < items.size() && items[j].group == items[i].group) ++j;
            return j;
        }
        if (cp == ' ' || cp == '\n') return i + 1;
        if (const size_t j = wordEnd(i); j > i) return j;
        if (inSet(2, cp)) {
            size_t j = i;
            while (j < items.size() && inSet(2, items[j].cp)) ++j;
            return j;
        }
        return i + 1;
    };
    // Where each proportional word starts (for a break that would split one).
    std::vector<size_t> wordStart(items.size(), SIZE_MAX);
    for (size_t i = 0; i < items.size();) {
        const size_t j = items[i].group < 0 ? wordEnd(i) : i;
        for (size_t k = i; k < j; ++k) wordStart[k] = i;
        i = std::max(j, i + 1);
    }
    // The engine's adjustment of a break when item `over` would end past the margin, the pen then at
    // x (cs2.exe 0x695640 -> 0x694b90, 0x694c50, then 0x694ec0 when that returns 1; grisaia.exe
    // 0x54a670 -> 0x549c80, 0x549d40, 0x549fb0; REBELLIONS.exe 0x545dce), or at the end of the text
    // (`over` one past the last item). Returns the last item kept on the line. R is the room in the
    // full width from x. In order:
    // - an opener (set 1) does not end a line: the break moves back over openers;
    // - no-line-start characters (set 0) from `over` on hang while each is narrower than the room
    //   left (a full-width space always), the room losing each one's width and letter spacing; after
    //   a hung 。 the next one does not hang, and the group step is skipped. One that does not fit
    //   pulls the break back over up to three set-0 characters before it and the character before
    //   them, so that character opens the next line; with four or more the break stays;
    // - a run the break now splits (a [..] group or a run of one set-2 character) stays whole on the
    //   line if the rest of it is narrower than R, and the set-0 characters after it (line breaks
    //   passed over) fit in what is left, bare widths each; otherwise it moves down whole.
    // 2.6.1.23 (the 2011 Japanese Fruit's Grisaia.exe: 0x4e35a0 -> 0x4e5150, 0x4e5230, 0x4e5520)
    // has the same three steps, but its middle one pulls nothing back: a set-0 character that does
    // not fit, the full-width space too, opens the next line. A line break right after a hung
    // full-width space leaves that space to the next line, and the group step is skipped.
    auto engineBreak = [&](size_t over, float x) {
        const size_t first = lineStart;
        const float R = fullRight - x;
        size_t end = over - 1;
        while (end > first && inSet(1, items[end].cp)) --end;
        bool groups = items[end].cp != '\n';
        if (groups) {
            float room = R;
            uint32_t prev = 0;
            size_t beforeSpace = end;
            for (size_t j = end + 1; j < items.size(); ++j) {
                const uint32_t cp = items[j].cp;
                if (cp == '\n') {
                    if (opt_.noBreakPullBack && prev == 0x3000) {
                        end = beforeSpace;
                        groups = false;
                        break;
                    }
                    end = j;
                    break;
                }
                if (!inSet(0, cp)) break;
                if (prev == 0x3002 && cp != 0x3002) {
                    groups = false;
                    break;
                }
                if (cp == 0x3000) beforeSpace = end;
                if (opt_.noBreakPullBack && room <= cellOf(items[j])) break;
                if (room <= cellOf(items[j]) && cp != 0x3000) {
                    const size_t keep = end;
                    for (int n = 0; end > first; ++n) {
                        if (n > 3) {
                            end = keep;
                            break;
                        }
                        if (items[end].cp != '\n' && !inSet(0, items[end].cp)) {
                            --end;
                            break;
                        }
                        --end;
                    }
                    break;
                }
                end = j;
                room -= advanceOf(items[j]);
                prev = cp;
            }
        }
        if (!groups) return end;
        size_t k = end;
        int32_t group = -1;
        uint32_t code = 0;
        bool run = false;
        for (; k > first; --k) {
            const Item& t = items[k];
            if (t.cp == '\n') continue;
            if (!inSet(2, t.cp)) {
                if (t.group < 0 || (group >= 0 && t.group != group)) break;
                group = t.group;
            }
            run = true;
            code = t.cp;
        }
        if (!run) return end;
        size_t u = end + 1;
        bool splits = false;
        for (; u < items.size(); ++u) {
            if (items[u].cp == '\n') continue;
            if (group < 0 ? items[u].cp != code : items[u].group != group) break;
            splits = true;
        }
        if (!splits) return end;
        float rest = 0;
        // The group's rest leaves out its ruby (amakanoPlus.exe 0x679140: glyphs of +0x24 0 only).
        for (size_t v = end + 1; v < u; ++v) rest += items[v].cp == '\n' || items[v].ruby ? 0.0f : cellOf(items[v]);
        if (rest >= R) return k;
        end = u - 1;
        float room = R - rest;
        for (size_t v = u; v < items.size(); ++v) {
            if (items[v].cp == '\n') {
                end = v;
                continue;
            }
            if (!inSet(0, items[v].cp)) break;
            if (cellOf(items[v]) > room) return k;
            end = v;
            room -= cellOf(items[v]);
        }
        return end;
    };
    size_t unit = 0;  // the end of the unit being placed
    size_t forced = SIZE_MAX;  // a break decided ahead: the line ends after this item
    for (size_t i = 0;; ++i) {
        if (i == items.size()) {
            // When the items run out, the line loop runs the same steps with the last item (cs2.exe
            // 0x6958b2-0x6958b6, then 0x6958e0-0x6958f8; grisaia.exe 0x54a8f2 -> 0x54a920-0x54a938;
            // REBELLIONS.exe 0x545e90 -> 0x545f0c-0x545f2b; amakanoPE.exe and Amakano 2's cs2.exe
            // 0x585ea2 -> 0x585ed0-0x585ee8; amakanoPlus.exe 0x679b32 -> 0x679b60-0x679b78). Past
            // the end nothing hangs or splits, so only the opener step acts: openers (set 1) ending
            // the text go to a line of their own, the line keeping at least its first item
            // (0x694b90), and that line is checked in turn. A line that a forced end closed on the
            // last item had its steps at the overflow, as did one ended by a line break.
            if (forced != SIZE_MAX || lineStart >= items.size()) break;
            const size_t end = engineBreak(items.size(), penX);
            // A proportional word keeps an opener on its end whole (fitted, as above).
            if (end + 1 >= items.size() || (wordStart[end + 1] != SIZE_MAX && wordStart[end + 1] == wordStart[end])) break;
            out.resize(end + 1);
            i = end + 1;
            penX = lineLeft(i);
            penY += lineH;
            lineStart = out.size();
            unit = i;
        }
        const Item& it = items[i];
        if (forced != SIZE_MAX && i > forced) {
            if (items[forced].cp != '\n') {
                penX = lineLeft(i);
                penY += lineH;
                lineStart = out.size();
            }
            forced = SIZE_MAX;
            unit = i;
        }
        if (it.ruby) {
            // A ruby glyph takes no room on its line: the line loop measures and places only glyphs
            // whose +0x24 is 0 (amakanoPlus.exe 0x6798c0; cs2.exe 0x695640 the same). Its place is
            // worked out once the lines are placed (below).
            out.push_back({it.cp, penX, penY, it.size, it.color, -1, penX, 0, it.align, it.italic});
            continue;
        }
        if (it.cp == '\n') {
            out.push_back({0, penX, penY, it.size, it.color, -1, penX, letterSpacing_, it.align});
            out.back().lead = it.codes * letterSpacing_;
            out.back().newline = true;
            // Before a forced end the break stays on the line with no width, and the line goes on
            // to that end (cs2.exe 0x695640, grisaia.exe 0x54a670 give every item up to it one line;
            // a break only gets a position).
            if (forced != SIZE_MAX && i < forced) continue;
            penX = lineLeft(i + 1);
            penY += lineH;
            lineStart = out.size();
            unit = i + 1;
            if (forced == i) forced = SIZE_MAX;
            continue;
        }
        if (i >= unit) {
            // A unit starts: does it go on this line?
            unit = unitEnd(i);
            float w = 0;
            for (size_t j = i; j < unit; ++j) w += items[j].ruby ? 0.0f : advanceOf(items[j]);
            size_t breakAt = SIZE_MAX;  // the item the next line starts with
            if (forced == SIZE_MAX && (it.cp != ' ' || opt_.noBreakPullBack) && out.size() > lineStart && penX + w > right) {
                if (wordEnd(i) == unit && unit > i) {
                    // A proportional word (fitted): whole on the line if its first glyph fits within
                    // the margin and all of it within the full width, else down.
                    if (!(penX + advanceOf(it) <= right && penX + w < fullRight)) breakAt = i;
                    while (breakAt != SIZE_MAX && breakAt > lineStart + 1 && inSet(1, items[breakAt - 1].cp)) --breakAt;
                } else {
                    size_t o = i;
                    float x = penX;
                    while (o < unit && (items[o].ruby || x + cellOf(items[o]) <= right)) {
                        if (!items[o].ruby) x += advanceOf(items[o]);
                        ++o;
                    }
                    if (o < unit) {
                        // The end may lie past a line break: 0x694ec0's set-0 scan passes it
                        // (cs2.exe 0x695081, grisaia.exe 0x54a1be: a break moves the end on).
                        size_t end = engineBreak(o, x);
                        // Nor does a break split a proportional word (fitted, as above).
                        if (end + 1 < items.size() && wordStart[end + 1] != SIZE_MAX && wordStart[end + 1] == wordStart[end] &&
                            wordStart[end] > lineStart)
                            end = wordStart[end] - 1;
                        if (end < i) breakAt = end + 1;
                        else forced = end;
                    }
                }
            }
            if (breakAt != SIZE_MAX) {
                out.resize(breakAt);
                penX = lineLeft(breakAt);
                penY += lineH;
                lineStart = out.size();
                i = breakAt;
                unit = unitEnd(i);
            }
        }
        const Item& g = items[i];
        float cellW = advanceOf(g);
        // A full-width space placed first on a line other than the first takes no room. The line
        // loop's flag (set on the first line, clear at a later one's start) is set by each item the
        // line measures, the zeroed space too, so only the line's first item can be a 0x8140 whose
        // width goes to 0, and a second one keeps its width (cs2.exe 0x69585f-0x69587d, grisaia.exe
        // 0x54a89f-0x54a8bd, Grisaia2.bin / Grisaia3.bin / Himawari.exe 0x54d55f-0x54d57d,
        // REBELLIONS.exe 0x545df6-0x545e6b, amakanoPE.exe 0x585e4f-0x585e6d, Amakano 2's cs2.exe
        // 0x627f4f-0x627f7d, Cyanotype's cs2.exe 0x59c6bf-0x59c6ed, YukikoiMelt.exe
        // 0x5ec81f-0x5ec84d). Yukikoi's novel pages centre such a second line without it. The
        // control codes (`\p?`, `\r`, `\@`, `\wr`) are items without a width that the line measures
        // the same way (only codes 4 to 6 are read before that test), so a space after one at a
        // line's start keeps its width, as one of Hatsumira's centred lines does. After a wrap the
        // code before the space is the line above's last item and changes nothing.
        // A plain space opening a line, after a wrap or a line break, keeps its width: 0x8140 is
        // the only code the line loops test there, and the positioning gives every item its width.
        const bool wrapped = out.size() == lineStart && lineStart > 0 && items[lineStart - 1].cp != '\n';
        const bool afterCode = g.codes > 0 && !wrapped;
        // Those codes stand on the line above, each with its letter spacing.
        if (g.codes > 0 && wrapped) out.back().trail = g.codes * letterSpacing_;
        const float lead = afterCode ? g.codes * letterSpacing_ : 0.0f;  // `layout move` follows every item
        penX += lead;
        if (g.cp == 0x3000 && penY > startY && out.size() == lineStart && !afterCode) {
            out.push_back({0, penX, penY, g.size, g.color, -1, penX, letterSpacing_, g.align});
            out.back().lead = lead;
            continue;
        }
        float glyphW = isUserGlyph(g.cp) ? cellW : cur_->glyph(g.cp, g.px).advance;
        out.push_back({g.cp, penX + (cellW - glyphW) / 2.0f, penY, g.size, g.color, -1, penX, cellW, g.align, g.italic});
        out.back().lead = lead;
        penX += cellW;
    }

    if (!out.empty() && !out.back().newline) out.back().trail = text.tail.codes * letterSpacing_;

    // The pitch: a line's top is the one's above plus `layout move`'s second value plus the tallest
    // of the characters above, the last one before that line counting too (cs2.exe 0x695640, grisaia.exe
    // 0x54a670, amakanoPlus.exe 0x6798c0: a line's height starts from the size of the last character
    // placed and grows with each one). Before the first character that size is the first item's, or
    // the layout's normal one when a code or a line break opens the text. Breaks, codes and ruby
    // have no part in it, and a line's characters all share its top.
    if (!items.empty()) {
        const float move = lineHeight - sizes[2];
        float last = items[0].codes > 0 || items[0].cp == '\n' ? sizes[2] : items[0].size;
        float top = area.y;
        for (size_t a = 0; a < out.size();) {
            const float y = out[a].y;
            float tallest = last;
            size_t b = a;
            for (; b < out.size() && out[b].y == y; ++b) {
                if (b < items.size() && !items[b].ruby && !out[b].newline) tallest = std::max(tallest, last = out[b].size);
            }
            for (size_t k = a; k < b; ++k) out[k].y = top;
            top += move + tallest;
            // (Two lines never share a top, or they would be read as one below.)
            top = std::max(top, out[a].y + 1.0f);
            a = b;
        }
    }

    // `\pl` / `\pc` / `\pr` (cs2.exe 0x695640): the lines are broken first, then each line is placed
    // left to right in runs of one alignment. A centred run moves into the middle of the room left
    // on the line, a right-aligned run to its end; text after a run follows it. A run that starts
    // the line measures its room from the align box. Every item takes its width and the letter
    // spacing, the line break closing the line and the control codes too (+0x5c, read
    // at 0x695abb, 0x695c1b, 0x695cd9 and 0x695e1d); a centred run's room is halved in whole pixels.
    const float boxLeft = alignBox ? alignBox->x : left;
    const float boxRight = alignBox ? boxLeft + alignBox->w : right;
    for (size_t a = 0; a < out.size();) {
        size_t b = a;
        while (b < out.size() && out[b].y == out[a].y) ++b;
        float pen = out[a].pen - out[a].lead;
        bool lineBegin = true;
        for (size_t r = a; r < b;) {
            size_t e = r;
            float w = 0;
            // The codes before a run's first glyph belong to the run before it (its alignment code
            // is the last of them).
            pen += out[r].lead;
            while (e < b && out[e].align == out[r].align) w += out[e].adv + (e > r ? out[e].lead : 0.0f), ++e;
            w += e < b ? out[e].lead : out[e - 1].trail;
            float at = pen;
            if (out[r].align != 0) {
                const float from = lineBegin ? boxLeft + (pen - left) : pen;
                const float room = std::max(0.0f, boxRight - from - w);
                at = from + (out[r].align == 1 ? std::floor(room / 2) : room);
            }
            if (w > 0) lineBegin = false;
            for (size_t k = r; k < e; ++k) {
                if (k > r) at += out[k].lead;
                out[k].x += at - out[k].pen;
                out[k].pen = at;
                at += out[k].adv;
            }
            pen = at;
            r = e;
        }
        a = b;
    }
    if (anyRuby && out.size() == items.size()) {
        // Ruby (amakanoPlus.exe 0x67a290, run after the lines and their alignment are placed; the
        // group reader and the line loop are the same in cs2.exe 0x696010 / 0x695640 and
        // YukikoiMelt.exe 0x5ed460). For each group with a reading: the base is the group's glyphs
        // before it, the reading the rest. In pixels from the text box's left edge, as the engine's
        // glyphs are placed (+0x10), widths the measured ones (+0x18, no `move` spacing):
        // - a reading no wider than its base is spread over it: the room left is cut into one more
        //   gap than it has characters, each character after the next gap (whole pixels, the room
        //   divided by the gaps still to come);
        // - a wider one is centred on it, its run starting (width - base) / 2 to the left, kept at
        //   0 or more and moved left when it would reach the box's width;
        // - each ruby glyph sits its own size above its base's last glyph, plus `layout ruby`, and
        //   takes that glyph's time; walking back over the base, a glyph that starts at or right of
        //   it gives it its place and time instead (so a base broken over two lines lends each
        //   part's glyphs to the reading over it).
        const float boxLeft = std::isnan(rubyBoxLeft_) ? left : rubyBoxLeft_;
        const long boxW = std::lround(fullRight - boxLeft);
        auto rel = [&](float x) { return std::lround(x - boxLeft); };
        // A glyph's measured width: 0 for a line break and a full-width space that took none.
        auto measured = [&](size_t k) { return items[k].cp == '\n' || out[k].cp == 0 ? 0L : std::lround(cellOf(items[k])); };
        std::vector<size_t> anchor(items.size(), SIZE_MAX);
        for (size_t s = 0; s < items.size();) {
            if (items[s].group < 0) {
                ++s;
                continue;
            }
            const int16_t g = items[s].group;
            size_t e = s;
            while (e < items.size() && items[e].group == g) ++e;
            size_t r0 = s;
            while (r0 < e && !items[r0].ruby) ++r0;
            if (r0 == e || r0 == 0) {
                s = e;
                continue;
            }
            long baseW = 0, pos = -1;
            bool posSet = false;
            for (size_t k = s; k < r0; ++k) {
                baseW += measured(k);
                if (items[k].cp != '\n' && !posSet) pos = rel(out[k].pen), posSet = true;
            }
            long rubyW = 0;
            unsigned long real = 0;
            for (size_t k = r0; k < e; ++k) {
                rubyW += std::lround(cellOf(items[k]));
                if (items[k].cp != '\n') ++real;
            }
            std::vector<long> xs;
            if (rubyW <= baseW) {
                unsigned long spare = static_cast<unsigned long>(baseW - rubyW), gaps = real + 1;
                for (size_t k = r0; k < e; ++k) {
                    const long gap = static_cast<long>(spare / gaps);
                    xs.push_back(pos + gap);
                    if (items[k].cp != '\n') {
                        spare -= static_cast<unsigned long>(gap);
                        pos += std::lround(cellOf(items[k])) + gap;
                        --gaps;
                    }
                }
            } else {
                pos -= (rubyW - baseW) >> 1;
                if (pos < 0) pos = 0;
                if (boxW <= pos + rubyW) pos = boxW - rubyW;
                for (size_t k = r0; k < e; ++k) {
                    xs.push_back(pos);
                    if (items[k].cp != '\n') pos += std::lround(cellOf(items[k]));
                }
            }
            const size_t last = r0 - 1;  // the engine takes the glyph before the reading
            for (size_t k = r0; k < e; ++k) {
                const long x = xs[k - r0];
                size_t a = last;
                for (size_t j = last; j-- > s;) {
                    if (rel(out[j].pen) < x) break;
                    a = j;
                }
                LaidGlyph& rg = out[k];
                const float cellW = cellOf(items[k]);
                const float glyphW = isUserGlyph(items[k].cp) ? cellW : cur_->glyph(items[k].cp, items[k].px).advance;
                rg.pen = boxLeft + static_cast<float>(x);
                rg.x = rg.pen + (cellW - glyphW) / 2.0f;
                rg.adv = cellW;
                rg.y = out[a].y - static_cast<float>(items[k].px) + rubyOffset_;
                anchor[k] = items[a].ruby ? anchor[a] : a;
            }
            s = e;
        }
        // The text's own glyphs first, in order (the reveal counts them), then the ruby, each with
        // the index of the glyph it shows with.
        std::vector<size_t> index(items.size(), SIZE_MAX);
        std::vector<LaidGlyph> laid;
        laid.reserve(out.size());
        for (size_t k = 0; k < items.size(); ++k) {
            if (items[k].ruby) continue;
            index[k] = laid.size();
            laid.push_back(out[k]);
        }
        for (size_t k = 0; k < items.size(); ++k) {
            if (!items[k].ruby) continue;
            LaidGlyph rg = out[k];
            rg.revealAt = anchor[k] != SIZE_MAX && index[anchor[k]] != SIZE_MAX ? static_cast<int32_t>(index[anchor[k]])
                                                                                : std::numeric_limits<int32_t>::max();
            laid.push_back(rg);
        }
        out.swap(laid);
    } else if (anyRuby) {
        // (Not expected: the loop gives every item one entry.) The ruby is left out.
        std::vector<LaidGlyph> laid;
        for (size_t k = 0; k < out.size() && k < items.size(); ++k) {
            if (!items[k].ruby) laid.push_back(out[k]);
        }
        out.swap(laid);
    }
    for (LaidGlyph& g : out) {
        g.x = viewX_ + g.x * viewScale_;
        g.y = viewY_ + g.y * viewScale_;
        g.pen = viewX_ + g.pen * viewScale_;
        g.adv *= viewScale_;
    }
    return out;
}

std::vector<Rect> StageRenderer::choiceRects(const cs2::Stage& stage) const {
    std::vector<Rect> rects;
    float W = static_cast<float>(opt_.virtualWidth), H = static_cast<float>(opt_.virtualHeight);
    float w = W * 0.6f, h = H * 0.075f, gap = H * 0.025f;
    float total = stage.choices.size() * h + (stage.choices.empty() ? 0 : (stage.choices.size() - 1) * gap);
    float y = H * 0.42f - total / 2;
    for (size_t i = 0; i < stage.choices.size(); ++i) {
        rects.push_back({(W - w) / 2, y, w, h});
        y += h + gap;
    }
    return rects;
}

int StageRenderer::choiceAt(const cs2::Stage& stage, float vx, float vy) const {
    if (choicesHidden_) return -1;
    auto rects = choiceRects(stage);
    for (size_t i = 0; i < rects.size(); ++i) {
        if (rects[i].contains(vx, vy)) return static_cast<int>(i);
    }
    return -1;
}

void StageRenderer::toVirtual(float wx, float wy, float& vx, float& vy) const {
    vx = (wx - viewX_) / viewScale_;
    vy = (wy - viewY_) / viewScale_;
}

void StageRenderer::drawGlyphs(const std::vector<LaidGlyph>& glyphs, const cs2::TextReveal& reveal, float alpha, bool outline,
                               uint32_t defaultColor, uint32_t edgeColor) {
    if (!edgeColor) edgeColor = 0xFF000000;
    if (!defaultColor) defaultColor = 0xFFFFFFFF;
    struct Upright {
        float& s;
        ~Upright() { s = 0; }
    } upright{shear_};
    for (size_t i = 0; i < glyphs.size(); ++i) {
        const LaidGlyph& lg = glyphs[i];
        // A ruby glyph shows with its base glyph (amakanoPlus.exe 0x67a290: that glyph's time).
        if (!reveal.shows(lg.revealAt >= 0 ? static_cast<size_t>(lg.revealAt) : i)) continue;
        shear_ = 0;
        if (lg.cp == 0 || lg.cp == ' ') continue;
        int px = std::max(1, static_cast<int>(std::lround(lg.size * viewScale_)));
        if (const Texture* ug = userGlyph(lg.cp)) {
            drawUserGlyph(*ug, lg.x, lg.y, lg.size * viewScale_, alpha);
            continue;
        }
        // The edge first: looking up the glyph may clear a full atlas, so it is fetched again then.
        // Glyph and edge are both made at the game's pixel size and scaled with the screen, as the
        // engine draws its text images at that size (FreeType's cache at the layout size: LSG
        // 0x66ce70; GDI's GetGlyphOutline: 0x691a60) into the frame it then stretches to the window.
        const bool edged = outline && (textAround_ || textRightDown_);
        const int gamePx = std::max(1, static_cast<int>(std::lround(lg.size)));
        const uint32_t gen = cur_->generation();
        Glyph e = edged ? cur_->edge(lg.cp, gamePx, textAround_, textRightDown_) : Glyph{};
        const Glyph g = cur_->glyph(lg.cp, gamePx);
        if (edged && cur_->generation() != gen) e = cur_->edge(lg.cp, gamePx, textAround_, textRightDown_);
        if (g.x1 <= g.x0) continue;
        float baseY = lg.y + cur_->ascent(px);
        Rect r{lg.x + g.x0 * viewScale_, baseY + g.y0 * viewScale_, (g.x1 - g.x0) * viewScale_, (g.y1 - g.y0) * viewScale_};
        // `\ti;`: the engine asks GDI for the face in italic (Yukikoi 0x5e82b0, lfItalic); for a face
        // with no italic, as Yukikoi's, Windows slants the glyph itself: sheared by 1/4 about the
        // baseline, the advance kept (Wine's reproduction of it). Its edge goes with it.
        shear_ = lg.italic ? 0.25f : 0.0f;
        shearY_ = baseY;
        float d = std::max(1.0f, viewScale_);
        // Under a wipe reveal the opacity runs across the glyph with the wipe's ramp.
        const bool wiped = wipeOn_ && lg.wipe >= 0;
        auto emitUV = [&](const Rect& q, const Glyph& t, uint32_t color) {
            if (!wiped) {
                quad(Mode::Glyph, cur_->texture(), q, t.u0, t.v0, t.u1, t.v1, color, alpha);
                return;
            }
            float l = wipeAlpha(lg.wipe + (q.x - lg.x)), rr = wipeAlpha(lg.wipe + (q.x + q.w - lg.x));
            quadLR(Mode::Glyph, cur_->texture(), q, t.u0, t.v0, t.u1, t.v1, color, alpha * l, alpha * rr);
        };
        if (wiped && wipeAlpha(lg.wipe) <= 0.0f) continue;
        if (edged) {
            // The engine's edge in the layout's edge colour (FontAtlas::edge), worked out at the
            // game's pixel size and scaled with the screen.
            if (e.x1 > e.x0) {
                emitUV({lg.x + e.x0 * viewScale_, baseY + e.y0 * viewScale_, (e.x1 - e.x0) * viewScale_,
                        (e.y1 - e.y0) * viewScale_},
                       e, edgeColor);
            }
        } else if (!outline) {
            emitUV({r.x + d, r.y + d, r.w, r.h}, g, 0xB0000000);
        }
        emitUV(r, g, lg.color ? lg.color : lg.revealAt >= 0 && rubyColor_ ? rubyColor_ : defaultColor);
    }
}

void StageRenderer::setFrameScissor() {
    float w = opt_.virtualWidth * viewScale_, h = opt_.virtualHeight * viewScale_;
    glScissor(static_cast<GLint>(viewX_), static_cast<GLint>(std::floor(targetH_ - viewY_ - h)),
              static_cast<GLsizei>(std::ceil(w)), static_cast<GLsizei>(std::ceil(h)));
}

void StageRenderer::drawWindowFaces(const cs2::Stage& stage, uint64_t frame) {
    glBindFramebuffer(GL_FRAMEBUFFER, faces_.fbo);
    glViewport(0, 0, opt_.virtualWidth, opt_.virtualHeight);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(opt_.virtualWidth, opt_.virtualHeight);
    for (const auto& [k, img] : stage.layer(cs2::Layer::Mpl)) {
        if (k >= mplFaceFrom_ && std::isnan(img.depth)) drawImage(img, cs2::Moment{frame}, PlaneXform{}, 1.0f, 0, 0, 0, 0);
    }
    flush();
}

float StageRenderer::wipeHeadAt(uint64_t frame) const {
    const uint64_t elapsed = frame > wipeDoneStart_ ? frame - wipeDoneStart_ : 0;
    const float pos = wipeSpeed_ <= 0 ? 1e9f : static_cast<float>(wipeSize_ * elapsed * 2 / static_cast<uint64_t>(wipeSpeed_));
    return pos * viewScale_ - wipeWidth_;
}

void StageRenderer::drawUi(const cs2::Stage& stage, uint64_t frame, float part) {
    float W = static_cast<float>(opt_.virtualWidth), H = static_cast<float>(opt_.virtualHeight);
    auto toScreen = [&](Rect r) {
        return Rect{viewX_ + r.x * viewScale_, viewY_ + r.y * viewScale_, r.w * viewScale_, r.h * viewScale_};
    };
    const auto& w = stage.window;
    novelEnd_.reset();
    // Fade-outs (`frameoff fade N`) keep drawing until the alpha tween reaches zero.
    float winAlpha = std::clamp(w.alpha.value(frame), 0, 255) / 255.0f;
    if (part > 0 && w.alpha.moves(frame)) winAlpha += (std::clamp(w.alpha.value(frame + 1), 0, 255) / 255.0f - winAlpha) * part;
    // The style's own window, whether the novel flag is on or not: novel pages are drawn as the
    // style's text object lays them out (an NVSTRING page, whatever the style is called),
    // as the window script that gets the messages is the style's (see ScenePlayer::applyViewStyle).
    const cs2::WindowLayout* L = opt_.theme ? opt_.theme->find(w.style) : nullptr;
    // A style the game's theme lacks has no window at all (its window task gets no script:
    // WindowTheme::find); the generic window stands in only for a game without a theme.
    if (!L && opt_.theme && !opt_.theme->styles.empty()) winAlpha = 0;

    if (windowHidden_) winAlpha = 0;
    if (winAlpha > 0) {
        Rect textArea;
        float sizes[5];
        float lineHeight;
        float textSlack = 0;  // the layout's right margin (see wrapSlack_)
        if (L) {
            // The game's own window: its background layers (window-image frames) at the window origin.
            // The first layer is the tinted panel and takes the window opacity; the rest are decoration.
            // (A window script draws its own art: its quads, below.)
            for (size_t b = 0; !windowQuads_ && b < L->backgroundFrames.size(); ++b) {
                const Texture* bg = texture(L->image + "#" + std::to_string(L->backgroundFrames[b]));
                if (!bg) continue;
                float layerAlpha = b == 0 ? ((opt_.windowColor >> 24) & 0xFF) / 255.0f : 1.0f;
                quad(Mode::Texture, bg->id,
                     toScreen({static_cast<float>(L->originX + bg->offsetX), static_cast<float>(L->originY + bg->offsetY),
                               static_cast<float>(bg->width), static_cast<float>(bg->height)}),
                     0, 0, 1, 1, 0xFFFFFFFF, winAlpha * layerAlpha);
            }
            const bool live = liveLayout_.sizes[0] >= 0;
            for (int i = 0; i < 5; ++i) sizes[i] = static_cast<float>(live ? liveLayout_.sizes[i] : L->fontSizes[i]);
            const int32_t ruby = liveLayout_.ruby >= 0 ? liveLayout_.ruby : L->rubySize;
            const int32_t moveY = liveLayout_.moveY >= 0 ? liveLayout_.moveY : L->moveY;
            // Each line reserves ruby space above the glyphs: pitch = size + rsize.
            // Lines are the font size plus the layout's `move` gap apart (as measured against the
            // original's window and backlog); older layouts without `move` fall back to the ruby space.
            lineHeight = sizes[2] + static_cast<float>(moveY >= 0 ? moveY : ruby > 0 ? ruby : L->lineSpacing);
            // The first line starts the layout's top margin into the box (the older windows' margin and
            // ruby space were within a pixel or two; Yukikoi's English layout, margin 0 with ruby 10,
            // tells them apart).
            const int32_t top = liveLayout_.margin[1] >= 0 ? liveLayout_.margin[1] : ruby;
            // Lines run from the layout's left margin to its right margin short of the box's width
            // (grisaia.exe 0x54a670 / Hatsumira 0x63cf20: start x = margin left, a glyph that would end
            // past width - margin right starts a new line). Hatsumira's earlier full-width wrapping
            // made up for a wider stand-in font; its own face is not found.
            const int32_t left = liveLayout_.margin[0] >= 0 ? liveLayout_.margin[0] : 0;
            const int32_t right = liveLayout_.margin[2] >= 0 ? liveLayout_.margin[2] : L->marginRight;
            textArea = {static_cast<float>(L->text.x + left), static_cast<float>(L->text.y + top),
                        static_cast<float>(std::max(1, L->text.w - left - right)), static_cast<float>(L->text.h)};
            textSlack = static_cast<float>(std::max(0, right));
            if (L->novel) {
                // NVSTRING: the name column, then the text from the layout's left margin past it (the
                // margin once: the script's as it runs, else the static reading's); the first line its
                // top margin into the box.
                const int32_t marginLeft = liveLayout_.margin[0] >= 0 ? liveLayout_.margin[0] : L->marginLeft;
                const int32_t marginTop = liveLayout_.margin[1] >= 0 ? liveLayout_.margin[1] : L->marginTop;
                textArea.y = static_cast<float>(L->text.y + marginTop);
                textArea.x = static_cast<float>(L->text.x + L->nameColumn + marginLeft);
                textArea.w = static_cast<float>(std::max(1, L->text.w - L->nameColumn - marginLeft - right));
            }
        } else {
            float textSize = H * 0.042f;
            for (int i = 0; i < 5; ++i) sizes[i] = textSize * (i == 0 ? 0.65f : i == 1 ? 0.8f : i == 3 ? 1.25f : i == 4 ? 1.5f : 1.0f);
            lineHeight = textSize * 1.5f;
            if (w.novel) {
                quad(Mode::Solid, 0, toScreen({0, 0, W, H}), 0, 0, 0, 0, 0xA0000000, winAlpha);
                textArea = {W * 0.08f, H * 0.08f, W * 0.84f, H * 0.84f};
            } else {
                Rect win{W * 0.03f, H * 0.725f, W * 0.94f, H * 0.255f};
                quad(Mode::Solid, 0, toScreen(win), 0, 0, 0, 0, opt_.windowColor, winAlpha);
                textArea = {win.x + W * 0.035f, win.y + H * 0.035f, win.w - W * 0.07f, win.h - H * 0.05f};
                if (!w.name.empty() && w.textVisible) {
                    drawText(w.name, win.x + W * 0.035f, win.y - H * 0.05f, textSize, 0xFFFFE6A0, winAlpha, SIZE_MAX);
                }
            }
            for (const auto& [index, img] : stage.layer(cs2::Layer::Fw)) {
                drawImage(img, cs2::Moment{frame}, PlaneXform{}, viewScale_, viewX_, viewY_);
            }
        }

        // The name (when the window has a name string), the faces and the message text, each drawn
        // where the window script's priorities put it among its quads.
        auto drawName = [&] {
            if (!L) return;
            const std::string& shownName = scriptName_ ? *scriptName_ : w.name;
            if (!L->novel && !L->nameHidden && !w.name.empty() && !shownName.empty() && w.textVisible && L->nameText) {
                cs2::MessageText name;
                name.spans.push_back({shownName});
                // A `\pc` / `\pr` name is centred / right-aligned in its box (the layout's span
                // alignment: 1 centre, 2 right).
                const int align = scriptName_ ? scriptNameAlign_ : 0;
                name.spans.back().align = static_cast<uint8_t>(align == 2 ? 1 : align == 1 ? 2 : 0);
                const float boxW = align != 0 && L->name.w > 0 ? static_cast<float>(L->name.w) : 10000.0f;
                float nsz[5];
                for (float& v : nsz) v = static_cast<float>(L->nameSize);
                cur_ = atlasFor(nameFont_);
                proportional_ = nameProportional_;
                auto glyphs = layoutMessage(name, {static_cast<float>(L->name.x), static_cast<float>(L->name.y), boxW, 100},
                                            nsz, static_cast<float>(L->nameSize));
                drawGlyphs(glyphs, {glyphs.size()}, winAlpha, true, nameColor_, nameEdge_);
                cur_ = atlasFor({});
                proportional_ = false;
            }
        };
        auto drawFaces = [&] {
            if (!L) return;
            // Face sprites: anchored at the window's face base point, clipped to the face plane.
            if (!stage.layer(cs2::Layer::Fw).empty()) {
                flush();
                // Face plane clip, intersected with the game frame (which is already the scissor).
                Rect clip = toScreen({static_cast<float>(L->faceClip.x), static_cast<float>(L->faceClip.y),
                                      static_cast<float>(L->faceClip.w), static_cast<float>(L->faceClip.h)});
                Rect frameRect{viewX_, viewY_, W * viewScale_, H * viewScale_};
                float x0 = std::max(clip.x, frameRect.x), y0 = std::max(clip.y, frameRect.y);
                float x1 = std::min(clip.x + clip.w, frameRect.x + frameRect.w);
                float y1 = std::min(clip.y + clip.h, frameRect.y + frameRect.h);
                glScissor(static_cast<GLint>(std::floor(x0)), static_cast<GLint>(std::floor(targetH_ - y1)),
                          static_cast<GLsizei>(std::max(0.0f, std::ceil(x1 - x0))),
                          static_cast<GLsizei>(std::max(0.0f, std::ceil(y1 - y0))));
                // The mask's alpha shapes the window (Cyanotype's soft-edged face panel).
                if (L->faceMaskId >= 0) {
                    const Texture* m = texture(L->faceMask + "#" + std::to_string(L->faceMaskId));
                    if (m) {
                        screenMask_ = m->id, screenMaskChannel_ = 3, screenMaskBeside_ = 1.0f;
                        screenMaskRect_ = toScreen({static_cast<float>(L->faceMaskRect.x), static_cast<float>(L->faceMaskRect.y),
                                                    static_cast<float>(L->faceMaskRect.w), static_cast<float>(L->faceMaskRect.h)});
                    }
                }
                PlaneXform faceXf;
                faceXf.posX = static_cast<float>(L->faceX);
                faceXf.posY = static_cast<float>(L->faceY);
                for (const auto& [index, img] : stage.layer(cs2::Layer::Fw)) {
                    // Re-based on an attribute point of its frame: draw it as if that were its base.
                    float sx = 0, sy = 0;
                    if (L->faceAttr >= 0 && !img.parts.empty()) {
                        if (const Texture* t = texture(img.parts.front() + loadSuffix(img, frame))) {
                            if (auto a = t->attributes.find(static_cast<uint32_t>(L->faceAttr)); a != t->attributes.end()) {
                                sx = static_cast<float>(t->baseX - a->second.first);
                                sy = static_cast<float>(t->baseY - a->second.second);
                            }
                        }
                    }
                    drawImage(img, cs2::Moment{frame}, faceXf, viewScale_, viewX_, viewY_, sx, sy);
                }
                flush();
                screenMask_ = 0;
                screenMaskChannel_ = 3;
                screenMaskBeside_ = 0.0f;
                setFrameScissor();
            }
        };
        auto drawMessage = [&] {
            // A text box of no size (the window image lacks its frames) is a 0 x 0 string sprite in
            // the engine: the text is not seen (WindowTheme's buildLayout).
            if (w.textVisible && !(L && (L->text.w <= 0 || L->text.h <= 0))) {
                if (L) {
                    cur_ = atlasFor(textFont_);
                    proportional_ = textProportional_;
                    // `layout move <x> <y>`: x pixels after each character, y between the lines (the
                    // 2011 Japanese Fruit's Grisaia.exe: `move` 0x5c9040 puts them at +0x4c / +0x50 of
                    // the text settings, the line loop 0x4e35a0 adds the first to each width). Only
                    // Ikinari Anata ni Koishiteiru says an x other than 0, its window 2: half-width
                    // letters 12 pixels apart at size 19, as on PC screenshots.
                    letterSpacing_ = static_cast<float>(std::max(0, liveLayout_.moveX >= 0 ? liveLayout_.moveX : L->moveX));
                    hanging_ = (liveLayout_.indent >= 0 ? liveLayout_.indent : L->indent) != 0;
                    wrapSlack_ = textSlack;
                    kinsoku_ = liveLayout_.kinsokuSet ? liveLayout_.kinsoku : nullptr;
                    // The ruby: `layout rsize` / `ruby` (the script's as it runs, else the static
                    // reading's), kept inside the text box (its left edge; the right is the area's
                    // right plus the right margin, wrapSlack_).
                    for (int i = 0; i < 5; ++i) rubySizes_[i] = static_cast<float>(liveLayout_.rubySizes[i] >= 0 ? liveLayout_.rubySizes[i] : L->rubySizes[i]);
                    rubyOffset_ = static_cast<float>(liveLayout_.rubyOffset != INT32_MIN ? liveLayout_.rubyOffset : L->rubyOffset);
                    rubyBoxLeft_ = static_cast<float>(L->text.x);
                }
                if (L && L->novel) {
                    drawNovelPage(w, *L, textArea, sizes, lineHeight, winAlpha);
                } else {
                    auto glyphs = layoutMessage(w.text, textArea, sizes, lineHeight);
                    const bool wipe = L && liveLayout_.scrollType == 1 && liveLayout_.wipeWidth > 0;
                    if (wipe && w.revealed < w.text.length()) {
                        // `layout scrolltype 1` (grisaia.exe 0x54c2b0): the new text appears behind a wipe
                        // running along it line after line, size x frames x 2 / frame pixels in.
                        const int32_t speed = liveLayout_.frame >= 0 ? liveLayout_.frame : messageSpeed_;
                        wipeSpeed_ = speed, wipeSize_ = static_cast<uint64_t>(sizes[2]);
                        wipeDoneStart_ = w.wipeStart;
                        wipeTotal_ = placeWipe(glyphs, w.wipeFrom);
                        wipeWidth_ = static_cast<float>(liveLayout_.wipeWidth) * viewScale_;
                        wipeHead_ = wipeHeadAt(frame);
                        wipeOn_ = true;
                        wipeDone_ = wipeHead_ >= wipeTotal_;
                        if (part > 0 && speed > 0) wipeHead_ += (wipeHeadAt(frame + 1) - wipeHead_) * part;
                        drawGlyphs(glyphs, {glyphs.size()}, winAlpha, true, textColor_, textEdge_);
                        wipeOn_ = false;
                    } else {
                        drawGlyphs(glyphs, {w.revealed, w.wipeFrom, &w.due, w.dueNow}, winAlpha, L != nullptr, L ? textColor_ : 0, textEdge_);
                    }
                    if (L && !w.subText.empty() && subLayout_.sizes[0] >= 0) {
                        // The sub language under the text (meswnd.fes MES_SHOW: `str endpos -1` then
                        // `strsub pos <x> <y + end + 32>`; MES_DRAW draws both at the same speed): its own
                        // layout and font, from the top of the main text's last line.
                        float subSizes[5];
                        for (int i = 0; i < 5; ++i) subSizes[i] = static_cast<float>(subLayout_.sizes[i]);
                        // In game pixels (layoutMessage gives the screen's).
                        const size_t lastBase = baseGlyphs(glyphs);
                        const float endY = lastBase == 0 ? 0.0f : (glyphs[lastBase - 1].y - viewY_) / viewScale_ - glyphs[lastBase - 1].size - static_cast<float>(L->text.y);
                        const int32_t sl = subLayout_.margin[0] >= 0 ? subLayout_.margin[0] : 0;
                        const int32_t st = subLayout_.margin[1] >= 0 ? subLayout_.margin[1] : 0;
                        const int32_t sr = subLayout_.margin[2] >= 0 ? subLayout_.margin[2] : 0;
                        const Rect subArea{static_cast<float>(L->text.x + sl), static_cast<float>(L->text.y) + endY + 32.0f + static_cast<float>(st),
                                           static_cast<float>(std::max(1, L->text.w - sl - sr)), static_cast<float>(L->text.h)};
                        const float subLine = subSizes[2] + static_cast<float>(subLayout_.moveY >= 0 ? subLayout_.moveY : 0);
                        cur_ = atlasFor(subFont_);
                        proportional_ = subProportional_;
                        hanging_ = subLayout_.indent > 0;
                        wrapSlack_ = static_cast<float>(sr);
                        kinsoku_ = subLayout_.kinsokuSet ? subLayout_.kinsoku : nullptr;
                        for (int i = 0; i < 5; ++i) rubySizes_[i] = static_cast<float>(subLayout_.rubySizes[i] >= 0 ? subLayout_.rubySizes[i] : 10);
                        rubyOffset_ = static_cast<float>(subLayout_.rubyOffset != INT32_MIN ? subLayout_.rubyOffset : 0);
                        rubyBoxLeft_ = static_cast<float>(L->text.x);
                        auto subGlyphs = layoutMessage(w.subText, subArea, subSizes, subLine);
                        drawGlyphs(subGlyphs, {w.revealed, w.wipeFrom, &w.subDue, w.dueNow}, winAlpha, true, textColor_, textEdge_);
                    }
                }
                cur_ = atlasFor({});
                proportional_ = false;
                hanging_ = false;
                wrapSlack_ = 0;
                kinsoku_ = nullptr;
                letterSpacing_ = 0;
                std::fill(std::begin(rubySizes_), std::end(rubySizes_), 10.0f);
                rubyOffset_ = 0;
                rubyBoxLeft_ = std::numeric_limits<float>::quiet_NaN();
            }
        };
        if (L && windowQuads_) {
            // The engine draws the window's FE planes and string planes in one list by depth, an FE
            // plane's being its PRI, equal ones in their order (Nekopara cs2.exe 0x65cca0; the list
            // 0x67b800, sorted by 0x678ee0; grisaia.exe 0x52f600 the same). The face plane is the
            // plane of the script's DIFIMAGE `face`, the name and the text its STRING objects; their
            // PRI place them among the script's planes (cs2::windowOrder). Hatsumira, Fruit,
            // Labyrinth, Eden, Yukikoi: face 60100, text 60200, name 60300 (the name over the face);
            // Happiness 2: face 60100, text 60200, and its name is the script's own `str_name` quads
            // at 60300 (no `name` string, so the name step draws nothing); Nekopara: face 60100,
            // name plane and text 60300; Amakano 1 / Amakano+, LSG, Cyanotype: text 60300, name
            // 60400, face 61000; Amakano 2: text and name 58000, face 59000 (the face over both).
            // A new plane or string goes at the list's end (0x678f90) and the sort is stable (0x6785f0,
            // 0x678560), so of two with one PRI the one declared later is on top. Quads of a plane with
            // the same PRI as one of these go under it here: the only such pair of any game is
            // Nekopara's name plane, declared before its text (Amakano 2's name and text share one too,
            // apart on the screen). Without such an object, the old order (name, faces,
            // text, all over the quads up to the text's).
            int32_t done = INT32_MIN;
            depthDrawn_ = true;  // the screen beside the window goes in these bands
            // The E-mote faces (`fmpl`) are nodes of the same list at 60100 (Nekopara's sscript
            // 0x0c0d61): over the window's plane, under the name plate and the text (60300).
            bool faces = facesOver_;
            auto drawFaceBanks = [&](int32_t before) {
                const auto d = static_cast<int32_t>(cs2::defaultDepth(cs2::Layer::Mpl, mplFaceFrom_, mplFaceFrom_));
                if (!faces || before <= d) return;
                faces = false;
                if (d > done) drawWindowQuads(done, d), done = d;
                flush();
                premul_ = true;
                quad(Mode::Texture, faces_.tex, {viewX_, viewY_, W * viewScale_, H * viewScale_}, 0, 1, 1, 0, 0xFFFFFFFF, 1.0f);
                flush();
                premul_ = false;
            };
            for (const cs2::WindowStep& st : cs2::windowSteps(windowOrder_)) {
                drawFaceBanks(st.pri);
                if (st.pri > done) drawWindowQuads(done, st.pri), done = st.pri;
                if (st.kind == cs2::WindowStep::Name) drawName();
                else if (st.kind == cs2::WindowStep::Faces) drawFaces();
                else drawMessage();
            }
            drawFaceBanks(INT32_MAX);
            if (done < INT32_MAX) drawWindowQuads(done, INT32_MAX);
        } else {
            drawName();
            drawFaces();
            drawMessage();
        }
    }

    float textSize = H * 0.042f;
    auto rects = choiceRects(stage);
    if (choicesHidden_) rects.clear();
    for (size_t i = 0; i < rects.size(); ++i) {
        bool hot = static_cast<int>(i) == hovered_;
        quad(Mode::Solid, 0, toScreen(rects[i]), 0, 0, 0, 0, hot ? 0xE0306080 : 0xD0101820, 1.0f);
        quad(Mode::Solid, 0, toScreen({rects[i].x, rects[i].y + rects[i].h - H * 0.004f, rects[i].w, H * 0.004f}), 0,
             0, 0, 0, hot ? 0xFFFFE6A0 : 0x80FFFFFF, 1.0f);
        const std::string& p = stage.choices[i].prompt;
        float size = textSize;
        float tw = measure(p, size);
        drawText(p, rects[i].x + (rects[i].w - tw) / 2, rects[i].y + (rects[i].h - size * 1.2f) / 2, size,
                 0xFFFFFFFF, 1.0f, SIZE_MAX);
    }
}

void StageRenderer::drawNovelPage(const cs2::MessageWindow& w, const cs2::WindowLayout& L, const Rect& area,
                                  const float sizes[5], float lineHeight, float alpha) {
    // An NVSTRING page: each message starts on a new line under the last, its speaker right-aligned
    // in the name column (the box's first `DIV` pixels) on the message's first line. The page reveals
    // as one text, message after message. The engine does the same with segments: a wait's end sends
    // MES_INSERT before the next text (Fruit's sscript 0x09172b, 0x0050a9), and the object then
    // starts a text and a name segment together, under the last text's lowest line (cs2.exe
    // 0x69da30, height 0x694570), so a wrapped message moves the next name down with its text.
    // Lines past the box go on down to the plane's edge, the screen's here.
    std::vector<cs2::MessageWindow::NovelLine> paras = w.novelLines;
    if (paras.empty()) paras.push_back({0, w.name});
    float endX = area.x, endY = area.y;
    cs2::TextReveal reveal{w.revealed, w.wipeFrom, &w.due, w.dueNow};
    float y = area.y;
    for (size_t p = 0; p < paras.size(); ++p) {
        size_t from = std::min(paras[p].at, w.text.spans.size());
        size_t to = p + 1 < paras.size() ? std::min(paras[p + 1].at, w.text.spans.size()) : w.text.spans.size();
        cs2::MessageText part;
        for (size_t s = from; s < to; ++s) part.spans.push_back(w.text.spans[s]);
        // The separator before the next message is its own "\n" span; it counts as revealed text.
        size_t sep = 0;
        if (!part.spans.empty() && part.spans.back().text == "\n" && p + 1 < paras.size()) {
            part.spans.pop_back();
            sep = 1;
        }
        // `\pc` lines are centred in the text column, the room right of the name column up to the
        // right margin (the alignment takes the middle of the room left on the line, 0x695640;
        // Yukikoi's opening on PC: the line's middle at the column's, x 650 of 1280, not the box's).
        const Rect box{area.x, y, area.w, area.h};
        auto glyphs = layoutMessage(part, {area.x, y, area.w, area.h}, sizes, lineHeight, &box);
        const size_t base = baseGlyphs(glyphs);
        if (base > 0 && reveal.shows(0) && !paras[p].name.empty()) {
            cs2::MessageText name;
            name.spans.push_back({paras[p].name});
            // Right-aligned: the name ends at the column's edge.
            float endX = static_cast<float>(L.text.x + L.nameColumn);
            const size_t lead = std::min(paras[p].name.find_first_not_of('\n'), paras[p].name.size());
            float width = measure(paras[p].name.substr(lead), sizes[2]);  // (its breaks go down with the text's)
            auto ng = layoutMessage(name, {endX - width, y, width + sizes[2], lineHeight}, sizes, lineHeight);
            drawGlyphs(ng, {ng.size()}, alpha, true, textColor_, textEdge_);
        }
        drawGlyphs(glyphs, reveal, alpha, true, textColor_, textEdge_);
        reveal.at += part.length() + sep;
        // The next message starts under this one's lowest character, `move` further down (cs2.exe
        // 0x69da30: the segment's y plus 0x694570, its +0x240, the largest y + size, plus +0x60).
        float height = 0;
        for (size_t k = 0; k < base; ++k) {
            const LaidGlyph& g = glyphs[k];
            if (g.newline) continue;
            const float top = (g.y - viewY_) / viewScale_;
            height = std::max(height, top + g.size - y);
            std::string ch;
            if (k + 1 == base || glyphs[k + 1].newline) {
                const uint32_t c = g.cp;
                if (c < 0x80) ch += static_cast<char>(c);
                else if (c < 0x800) ch += static_cast<char>(0xC0 | c >> 6), ch += static_cast<char>(0x80 | (c & 0x3F));
                else ch += static_cast<char>(0xE0 | c >> 12), ch += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), ch += static_cast<char>(0x80 | (c & 0x3F));
                endX = (g.x - viewX_) / viewScale_ + (c ? measure(ch, g.size) : 0.0f);
                endY = top;
            }
        }
        y += height + (lineHeight - sizes[2]);
    }
    novelEnd_ = std::pair<int32_t, int32_t>{static_cast<int32_t>(std::lround(endX - static_cast<float>(L.text.x))),
                                            static_cast<int32_t>(std::lround(endY - static_cast<float>(L.text.y)))};
}

StageRenderer::BoxLayout StageRenderer::layoutPanelText(const cs2::FesQuad& q) {
    // A SAVEPANEL's string (its update: grisaia.exe 0x5220e0, Amakano 1's cs2.exe 0x55b220, Yukikoi
    // 0x5b5a70, REBELLIONS 0x4933e0), drawn glyph by glyph with a GDI font image, no string plane:
    // each glyph steps its ink's right end + 4 (the image's rectangle, 0x546b50), a space half a
    // cell and a full-width one a cell, all 2 less with an edge on. A new line starts before a
    // character, anywhere in a word, once the line is past <chars> cells less half a one; a space
    // (or anything without ink) counts as a whole cell there. What does not fit in <lines> is left out.
    BoxLayout L;
    const int size = std::max(1, static_cast<int>(std::lround(q.textSize)));
    const int limit = q.lineChars * size - size / 2;
    const int less = q.edgeAround > 0 || q.edgeRightDown > 0 ? 2 : 0;
    L.boxW = q.x[2] - q.x[0];
    L.lineH = q.lineHeight;
    for (size_t i = 0; i < q.text.size();) {
        L.cps.push_back(nextCodepoint(q.text, i));
        L.sizes.push_back(static_cast<float>(size));
    }
    L.cells.assign(L.cps.size(), 0.0f);
    BoxLayout::Line cur{0, 0, 0};
    int at = 0;
    for (size_t i = 0; i < L.cps.size(); ++i) {
        const uint32_t cp = L.cps[i];
        if (limit < at || cp == '\n') {
            cur.end = i;
            L.lines.push_back(cur);
            if (static_cast<int>(L.lines.size()) >= q.maxLines) return L;
            cur = {i, i, 0};
            at = 0;
            if (cp == '\n') {
                cur.begin = i + 1;
                continue;
            }
        }
        int step = size, count = size;
        if (cp == ' ') {
            step = size / 2;
        } else if (isUserGlyph(cp)) {
            step = count = size + 3;  // Nekopara 0x690e50
        } else {
            const Glyph& g = cur_->glyph(cp, size);
            if (g.x1 > g.x0) step = count = static_cast<int>(std::lround(g.x1)) + 4;
            else if (!sjisDoubleByte(cp)) step = size / 2;  // one without ink, as a space
        }
        L.cells[i] = static_cast<float>(step - less);
        cur.width += L.cells[i];
        at += count - less;
    }
    cur.end = L.cps.size();
    L.lines.push_back(cur);
    return L;
}

StageRenderer::BoxLayout StageRenderer::layoutTextBox(const cs2::FesQuad& q) {
    if (q.panelText) return layoutPanelText(q);
    // Text laid out on the engine's cell grid (full-width = size, half-width at least half of it), wrapped
    // at the line width, cut after `maxLines`, aligned per line; glyphs start at the line's top.
    // Widths are measured at the game's own size, as the engine does (see layoutMessage), so the
    // lines are the same on every screen.
    BoxLayout L;
    const float size = q.textSize > 0 ? q.textSize : 12;
    L.boxW = q.x[2] - q.x[0];
    const float boxH = q.y[2] - q.y[0];
    const float lineW = q.lineChars > 0 ? std::min(L.boxW, q.lineChars * size) : L.boxW;
    const int maxLines = std::max(1, q.maxLines);
    L.lineH = q.lineHeight > 0 ? q.lineHeight : std::max(size, boxH / maxLines);
    // `\f<n>` switches the size for what follows (Fruit's choice labels: `\f26Run\f10　\f26away`).
    auto& cps = L.cps;
    auto& sizes = L.sizes;
    float curSize = size;
    for (size_t i = 0; i < q.text.size();) {
        if (q.text[i] == '\\' && i + 2 < q.text.size() && q.text[i + 1] == 'f' &&
            std::isdigit(static_cast<unsigned char>(q.text[i + 2]))) {
            size_t j = i + 2;
            int n = 0;
            while (j < q.text.size() && std::isdigit(static_cast<unsigned char>(q.text[j]))) n = n * 10 + (q.text[j++] - '0');
            curSize = static_cast<float>(std::max(1, n));
            i = j;
            continue;
        }
        cps.push_back(nextCodepoint(q.text, i));
        sizes.push_back(curSize);
    }
    auto pxOf = [&](size_t i) { return std::max(1, static_cast<int>(std::lround(sizes[i]))); };
    L.cells.assign(cps.size(), 0.0f);
    for (size_t i = 0; i < cps.size(); ++i) {
        const uint32_t cp = cps[i];
        if (cp == '\n') continue;
        if (q.proportional && !isUserGlyph(cp)) L.cells[i] = std::round(cur_->glyph(cp, pxOf(i)).advance);
        // Fixed pitch, as in layoutMessage: a STRING's text is the same class (cs2.exe 0x693240).
        else if (sjisDoubleByte(cp) || isUserGlyph(cp)) L.cells[i] = sizes[i];
        else L.cells[i] = std::max(std::floor((sizes[i] + 1.0f) / 2.0f), std::round(cur_->glyph(cp, pxOf(i)).advance));
    }

    // Break into lines: [begin, end) code point ranges and their widths.
    BoxLayout::Line cur{0, 0, 0};
    auto& lines = L.lines;
    for (size_t i = 0; i < cps.size() && static_cast<int>(lines.size()) < maxLines; ++i) {
        uint32_t cp = cps[i];
        if (cp == '\n') {
            cur.end = i;
            lines.push_back(cur);
            cur = {i + 1, i + 1, 0};
            continue;
        }
        bool wordStart = i == 0 || cps[i - 1] == ' ' || isWide(cp) || isWide(cps[i - 1]);
        if (wordStart && cp != ' ') {
            float w = 0;
            for (size_t j = i; j < cps.size() && cps[j] != ' ' && cps[j] != '\n'; ++j) {
                w += L.cells[j];
                if (isWide(cps[j])) break;
            }
            if (cur.width + w > lineW && cur.width > 0) {
                cur.end = i;
                lines.push_back(cur);
                cur = {i, i, 0};
            }
        }
        if (cp == ' ' && cur.width == 0) {
            cur.begin = i + 1;
            continue;
        }
        cur.width += L.cells[i];
    }
    if (static_cast<int>(lines.size()) < maxLines && cur.begin < cps.size()) {
        cur.end = cps.size();
        lines.push_back(cur);
    }
    return L;
}

std::optional<int32_t> StageRenderer::textLineCount(const cs2::FesQuad& q) {
    // cs2.exe's count (0x5a1860): 1 plus each break, the wrap pass's included (0x5a2700 inserts
    // one where it wraps), less a break that ends the text; all of the text, not the lines shown.
    if (viewScale_ <= 0) return std::nullopt;  // nothing drawn yet
    cs2::FesQuad all = q;
    all.maxLines = 1 << 20;
    cur_ = atlasFor(all.font, all.weight);
    const BoxLayout L = layoutTextBox(all);
    cur_ = atlasFor({});
    return std::max<int32_t>(1, static_cast<int32_t>(L.lines.size()));
}

std::optional<std::pair<float, float>> StageRenderer::textDrawArea(const cs2::FesQuad& q) {
    // The laid-out text's extent within the box: the widest line, and the last line's top plus the
    // size (cs2.exe 0x59db80: the largest x + width and y + height of the glyphs).
    if (viewScale_ <= 0) return std::nullopt;  // nothing drawn yet
    cs2::FesQuad all = q;
    all.maxLines = 1 << 20;
    cur_ = atlasFor(all.font, all.weight);
    const BoxLayout L = layoutTextBox(all);
    cur_ = atlasFor({});
    if (L.lines.empty()) return std::make_pair(0.0f, 0.0f);
    float w = 0;
    for (const auto& ln : L.lines) w = std::max(w, ln.width);
    return std::make_pair(w, (L.lines.size() - 1) * L.lineH + q.textSize);
}

std::optional<float> StageRenderer::textWipeLength(const cs2::FesQuad& q) {
    if (viewScale_ <= 0) return std::nullopt;  // nothing drawn yet
    cur_ = atlasFor(q.font, q.weight);
    const BoxLayout L = layoutTextBox(q);
    cur_ = atlasFor({});
    float total = 0;
    for (const auto& ln : L.lines) total += ln.width;
    return total;
}

void StageRenderer::drawBoxRuby(const cs2::FesQuad& q, const cs2::RubySpan& r, const std::vector<std::pair<float, float>>& at,
                                const BoxLayout& L) {
    // As layoutMessage places a reading (amakanoPlus.exe 0x67a290): spread over a base no narrower
    // than it, else centred on it within the box; each character its own size above the base
    // character under it.
    const int px = std::max(1, static_cast<int>(std::lround(q.rubySize)));
    const size_t end = std::min(at.size(), r.at + r.count);
    if (q.rubySize <= 0 || r.at >= end || std::isnan(at[r.at].first) || std::isnan(at[end - 1].first)) return;  // cut off
    long baseW = 0, rubyW = 0;
    for (size_t k = r.at; k < end; ++k) baseW += std::lround(L.cells[k]);
    std::vector<std::pair<uint32_t, long>> glyphs;  // the character and its width
    for (size_t i = 0; i < r.text.size();) {
        const uint32_t cp = nextCodepoint(r.text, i);
        const float adv = std::round(cur_->glyph(cp, px).advance);
        const long w = std::lround(q.proportional ? adv : sjisDoubleByte(cp) ? static_cast<float>(px) : std::max(std::floor((px + 1.0f) / 2.0f), adv));
        glyphs.emplace_back(cp, w);
        rubyW += w;
    }
    long pos = std::lround(at[r.at].first);
    const bool spread = rubyW <= baseW;
    if (!spread) {
        pos = std::max(0L, pos - ((rubyW - baseW) >> 1));
        if (std::lround(L.boxW) <= pos + rubyW) pos = std::lround(L.boxW) - rubyW;
    }
    long spare = baseW - rubyW, gaps = static_cast<long>(glyphs.size()) + 1;
    const uint32_t color = q.rubyColor ? q.rubyColor : q.color;
    const bool around = q.edgeAround >= 0 ? q.edgeAround != 0 : textAround_;
    const bool rightDown = q.edgeRightDown >= 0 ? q.edgeRightDown != 0 : textRightDown_;
    for (const auto& [cp, w] : glyphs) {
        if (spread) {
            const long gap = spare / gaps--;
            spare -= gap;
            pos += gap;
        }
        size_t a = end - 1;
        for (size_t j = end - 1; j-- > r.at;) {
            if (std::lround(at[j].first) < pos) break;
            a = j;
        }
        const bool edged = q.outlineColor && (around || rightDown);
        const uint32_t gen = cur_->generation();
        Glyph e = edged ? cur_->edge(cp, px, around, rightDown) : Glyph{};
        const Glyph g = cur_->glyph(cp, px);
        if (edged && cur_->generation() != gen) e = cur_->edge(cp, px, around, rightDown);
        const float gx = viewX_ + (q.x[0] + static_cast<float>(pos) + (static_cast<float>(w) - g.advance) / 2) * viewScale_;
        const float gy = viewY_ + (q.y[0] + at[a].second - static_cast<float>(px) + static_cast<float>(q.rubyOffset)) * viewScale_ +
                         cur_->ascent(std::max(1, static_cast<int>(std::lround(static_cast<float>(px) * viewScale_))));
        auto emit = [&](const Glyph& t, uint32_t c) {
            if (t.x1 <= t.x0) return;
            quad(Mode::Glyph, cur_->texture(), {gx + t.x0 * viewScale_, gy + t.y0 * viewScale_, (t.x1 - t.x0) * viewScale_, (t.y1 - t.y0) * viewScale_},
                 t.u0, t.v0, t.u1, t.v1, c, q.alpha);
        };
        if (edged) emit(e, q.outlineColor);
        emit(g, color);
        pos += w;
    }
}

void StageRenderer::drawStringObject(const cs2::FesQuad& q) {
    // A log entry: a string object like the message window's (cs2.exe 0x75fb40, 0x752eb0), so the same
    // reader, line loop and ruby (layoutMessage), with the object's own layout.
    const cs2::FesMessage& m = *q.message;
    cur_ = atlasFor(q.font, q.weight);
    proportional_ = q.proportional;
    letterSpacing_ = std::max(0.0f, m.moveX);
    hanging_ = m.indent;
    wrapSlack_ = std::max(0.0f, m.marginRight);
    kinsoku_ = m.kinsokuSet ? m.kinsoku : nullptr;
    std::copy(std::begin(m.rubySizes), std::end(m.rubySizes), std::begin(rubySizes_));
    rubyOffset_ = static_cast<float>(q.rubyOffset);
    const uint32_t ruby = std::exchange(rubyColor_, q.rubyColor);
    const bool around = std::exchange(textAround_, q.edgeAround >= 0 ? q.edgeAround != 0 : textAround_);
    const bool rightDown = std::exchange(textRightDown_, q.edgeRightDown >= 0 ? q.edgeRightDown != 0 : textRightDown_);
    const float pitch = m.sizes[2] + m.moveY;
    const Rect area{q.x[0], q.y[0], std::max(1.0f, q.x[2] - q.x[0] - wrapSlack_), q.y[2] - q.y[0]};
    auto glyphs = layoutMessage(*m.text, area, m.sizes, pitch);
    // The lines past the block are not seen, a reading going with its base.
    const float bottom = viewY_ + (q.y[0] + static_cast<float>(q.maxLines) * pitch - 0.5f) * viewScale_;
    const size_t base = baseGlyphs(glyphs);
    float end = 0;  // the last character's line top, from the box's
    for (size_t i = 0; i < glyphs.size(); ++i) {
        LaidGlyph& g = glyphs[i];
        const size_t a = i < base ? i : static_cast<size_t>(g.revealAt);
        if (i < base && !g.newline) end = (g.y - viewY_) / viewScale_ - q.y[0];
        if (a >= base || glyphs[a].y >= bottom) g.cp = 0;
    }
    drawGlyphs(glyphs, {glyphs.size()}, q.alpha, true, q.color, q.outlineColor);
    rubyColor_ = ruby, textAround_ = around, textRightDown_ = rightDown;
    cur_ = atlasFor({});
    proportional_ = false;
    letterSpacing_ = 0;
    hanging_ = false;
    wrapSlack_ = 0;
    kinsoku_ = nullptr;
    std::fill(std::begin(rubySizes_), std::end(rubySizes_), 10.0f);
    rubyOffset_ = 0;
    if (!q.subMessage) return;
    // The sub-language text (see drawTextBox): under the last character's line top.
    cs2::FesQuad s = q;
    s.message = q.subMessage;
    s.subMessage.reset();
    s.font = q.subFont.empty() ? q.font : q.subFont;
    s.maxLines = 8;
    for (int k = 0; k < 4; ++k) {
        s.x[k] += q.subX;
        s.y[k] += end + q.subY;
    }
    s.y[2] = s.y[3] = s.y[0] + static_cast<float>(s.maxLines) * pitch;
    drawStringObject(s);
}

void StageRenderer::drawTextBox(const cs2::FesQuad& q) {
    if (q.message) {
        drawStringObject(q);
        return;
    }
    cur_ = atlasFor(q.font, q.weight);
    const BoxLayout L = layoutTextBox(q);
    const auto& cps = L.cps;
    const auto& sizes = L.sizes;
    const auto& lines = L.lines;
    const float size = q.textSize > 0 ? q.textSize : 12;
    const int px = std::max(1, static_cast<int>(std::lround(size * viewScale_)));
    const float boxW = L.boxW, lineH = L.lineH;
    auto pxOf = [&](size_t i) { return std::max(1, static_cast<int>(std::lround(sizes[i] * viewScale_))); };

    // A reveal after the script's `draw` (FesQuad::revealElapsed). `layout scrolltype 1`: the wipe
    // of grisaia.exe 0x54c2b0, as the message window's: size x frames x 2 / speed pixels along the
    // lines (each glyph at its x from the line's start plus the lengths of the lines before), a
    // pixel k past the trailing edge (wipewidth behind) keeping (255 - k x 255 / wipewidth + 1) /
    // 256 of its opacity (0x54cc70). Otherwise glyph by glyph, frames-per-glyph apart.
    const bool revealing = q.revealElapsed >= 0 && q.revealSpeed > 0;
    const bool wipe = revealing && q.scrollType == 1 && q.wipeWidth > 0;
    const float ww = static_cast<float>(q.wipeWidth);
    float head = 0;
    if (wipe) {
        const auto s = static_cast<uint64_t>(std::max(1.0f, size));
        const auto headAt = [&](int64_t elapsed) { return static_cast<float>(s * static_cast<uint64_t>(elapsed) * 2 / static_cast<uint64_t>(q.revealSpeed)) - ww; };
        head = headAt(q.revealElapsed);
        if (q.part > 0) head += (headAt(q.revealElapsed + 1) - head) * q.part;
    }
    auto ramp = [&](float off) {
        const float k = off - head;
        if (k < 0) return 1.0f;
        if (k >= ww) return 0.0f;
        return (255.0f - std::floor(k * 255.0f / ww) + 1.0f) / 256.0f;
    };
    size_t shown = SIZE_MAX;
    if (revealing && !wipe && q.revealFramesPerGlyph > 0)
        shown = static_cast<size_t>(static_cast<double>(q.revealElapsed) / q.revealFramesPerGlyph);
    std::vector<size_t> order(cps.size());  // glyphs before each one, line breaks left out
    for (size_t i = 0, n = 0; i < cps.size(); ++i) {
        order[i] = n;
        if (cps[i] != '\n') ++n;
    }

    // Where each character shown starts (pixels of the game, from the box's corner) and its line's top.
    std::vector<std::pair<float, float>> at(q.ruby.empty() ? 0 : cps.size(), {NAN, NAN});
    float done = 0;  // the lines before, along the wipe
    for (size_t l = 0; l < lines.size(); ++l) {
        const BoxLayout::Line& ln = lines[l];
        float width = 0;
        int linePx = px;  // mixed sizes share the baseline of the largest
        for (size_t i = ln.begin; i < ln.end; ++i) {
            width += L.cells[i];
            linePx = std::max(linePx, pxOf(i));
        }
        float penX = q.align == 1 ? boxW - width : q.align == 2 ? (boxW - width) / 2 : 0;
        const float lineStart = penX;
        for (size_t i = ln.begin; i < ln.end; ++i) {
            uint32_t cp = cps[i];
            float cw = L.cells[i];
            const float off = done + (penX - lineStart);
            if (i < at.size()) at[i] = {penX, static_cast<float>(l) * lineH};
            const float cellX = viewX_ + (q.x[0] + penX) * viewScale_;
            if ((wipe && ramp(off) <= 0.0f) || (!wipe && order[i] >= shown)) {
                penX += cw;
                continue;
            }
            if (const Texture* ug = userGlyph(cp)) {
                drawUserGlyph(*ug, cellX, viewY_ + (q.y[0] + l * lineH) * viewScale_, sizes[i] * viewScale_,
                              q.alpha * (wipe ? ramp(off + cw / 2) : 1.0f));
                penX += cw;
                continue;
            }
            // The edge switches: the string's own (`layout shadow`), else the config's.
            const bool around = q.edgeAround >= 0 ? q.edgeAround != 0 : textAround_;
            const bool rightDown = q.edgeRightDown >= 0 ? q.edgeRightDown != 0 : textRightDown_;
            const bool edged = q.outlineColor && (around || rightDown);
            // Glyph and edge at the game's pixel size, scaled with the screen (see drawGlyphs).
            const int gamePx = std::max(1, static_cast<int>(std::lround(sizes[i])));
            const uint32_t gen = cur_->generation();
            Glyph e = edged ? cur_->edge(cp, gamePx, around, rightDown) : Glyph{};
            const Glyph g = cur_->glyph(cp, gamePx);
            if (edged && cur_->generation() != gen) e = cur_->edge(cp, gamePx, around, rightDown);
            if (g.x1 > g.x0) {
                float gx = cellX + (cw - g.advance) * viewScale_ / 2;
                float gy = viewY_ + (q.y[0] + l * lineH) * viewScale_ + cur_->ascent(linePx);
                if (q.panelText) {
                    // At the pen, one pixel in and down; the baseline at the font's ascent, at most
                    // a cell down (grisaia.exe 0x546b50).
                    gx = cellX + viewScale_;
                    gy = viewY_ + (q.y[0] + l * lineH + std::min(std::round(cur_->ascent(gamePx)), size) + 1) * viewScale_;
                }
                Rect r{gx + g.x0 * viewScale_, gy + g.y0 * viewScale_, (g.x1 - g.x0) * viewScale_, (g.y1 - g.y0) * viewScale_};
                auto emit = [&](const Rect& rr, const Glyph& t, uint32_t color) {
                    if (!wipe) {
                        quad(Mode::Glyph, cur_->texture(), rr, t.u0, t.v0, t.u1, t.v1, color, q.alpha);
                        return;
                    }
                    const float a0 = ramp(off + (rr.x - cellX) / viewScale_), a1 = ramp(off + (rr.x + rr.w - cellX) / viewScale_);
                    quadLR(Mode::Glyph, cur_->texture(), rr, t.u0, t.v0, t.u1, t.v1, color, q.alpha * a0, q.alpha * a1);
                };
                // The engine's edge (FontAtlas::edge) in the layout's edge colour, at the game's size.
                if (edged && e.x1 > e.x0) {
                    emit({gx + e.x0 * viewScale_, gy + e.y0 * viewScale_, (e.x1 - e.x0) * viewScale_, (e.y1 - e.y0) * viewScale_},
                         e, q.outlineColor);
                }
                emit(r, g, q.color);
            }
            penX += cw;
        }
        done += width;
    }
    for (const auto& r : q.ruby) drawBoxRuby(q, r, at, L);
    cur_ = atlasFor({});
    if (!q.subText.empty()) {
        // The sub-language text (a log entry's): its own string under the main one (cs2.exe
        // 0x75fe90 / 0x7603a0), at the entry's y plus `shift_sub` plus, when there is main text,
        // where that text ends: the string plane's answer to message 0x1e0 (0x69cf50 -> 0x699630,
        // kept by 0x7536a0 and read by 0x7536e0) is the last character's x + width and its line's
        // top (0x69b5f0 +0x2bc / +0x2c0), no size added. Same size and pitch, its own font. (The
        // LOGSTRING keeps one such answer, from its plane's last sync; here each entry's own.)
        const float mainH = lines.empty() ? 0.0f : static_cast<float>(lines.size() - 1) * lineH;
        cs2::FesQuad s = q;
        s.text = q.subText;
        s.font = q.subFont.empty() ? q.font : q.subFont;
        s.subText.clear();
        s.ruby = q.subRuby;
        s.subRuby.clear();
        s.maxLines = 8;
        for (int k = 0; k < 4; ++k) {
            s.x[k] += q.subX;
            s.y[k] += mainH + q.subY;
        }
        s.y[2] = s.y[3] = s.y[0] + s.maxLines * lineH;
        drawTextBox(s);
    }
}

Bytes StageRenderer::captureThumbnail(int w, int h) {
    if (w <= 0 || h <= 0 || !display_.tex) return {};
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    setTexParams(GL_LINEAR);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, w, h);
    begin(w, h);
    // Same orientation as on screen; rows are read back bottom-up and flipped below.
    quad(Mode::Texture, display_.tex, {0, 0, static_cast<float>(w), static_cast<float>(h)}, 0, 1, 1, 0, 0xFFFFFFFF,
         1.0f);
    // The screen over the stage (a scene's FE screen, e.g. Amakano 2's map) is part of the picture.
    if (!lastOverlay_.empty()) {
        const float vs = viewScale_, vx = viewX_, vy = viewY_;
        viewScale_ = static_cast<float>(w) / static_cast<float>(opt_.virtualWidth);
        viewX_ = viewY_ = 0;
        drawQuads(lastOverlay_);
        flush();
        viewScale_ = vs, viewX_ = vx, viewY_ = vy;
    }
    flush();
    Bytes px(static_cast<size_t>(w) * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    Bytes out(px.size());
    size_t row = static_cast<size_t>(w) * 4;
    for (int y = 0; y < h; ++y) std::memcpy(&out[y * row], &px[(h - 1 - y) * row], row);
    for (size_t i = 3; i < out.size(); i += 4) out[i] = 255;  // opaque
    return out;
}

std::vector<uint32_t> StageRenderer::captureImage(const cs2::StageImage& img, uint64_t frame) {
    // Drawn into the scene target, which the next frame then draws afresh.
    if (kept_.tex == scene_.tex) kept_.tex = 0;
    const int w = opt_.virtualWidth, h = opt_.virtualHeight;
    bindScene();
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(w, h);
    cs2::StageImage shown = img;
    shown.visible = true;
    drawImage(shown, cs2::Moment{frame}, PlaneXform{}, 1.0f, 0, 0, 0, 0);
    flush();
    Bytes px(static_cast<size_t>(w) * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    std::vector<uint32_t> out(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const uint8_t* row = &px[static_cast<size_t>(h - 1 - y) * w * 4];  // bottom-up
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = row + x * 4;
            out[static_cast<size_t>(y) * w + x] = (uint32_t{p[3]} << 24) | (uint32_t{p[0]} << 16) | (uint32_t{p[1]} << 8) | p[2];
        }
    }
    return out;
}

std::vector<cs2::FesQuad> StageRenderer::windowBand(const std::vector<cs2::FesQuad>& window,
                                                    const std::vector<cs2::FesQuad>& depth, int32_t above,
                                                    int32_t upTo) {
    // The window's quads of this band, and those of a screen beside it merged in by priority: on a
    // tie the window's first, its planes having gone into the list before the screen's (the list's
    // merge keeps equal depths in their order, Nekopara cs2.exe 0x678560). Each list keeps its own
    // order.
    std::vector<cs2::FesQuad> part;
    auto in = [&](const cs2::FesQuad& q) { return q.layer > above && q.layer <= upTo; };
    auto d = depth.begin();
    auto nextDepth = [&] {
        while (d != depth.end() && !in(*d)) ++d;
    };
    nextDepth();
    for (const auto& q : window) {
        if (!in(q)) continue;
        for (; d != depth.end() && d->layer < q.layer; ++d, nextDepth()) part.push_back(*d);
        part.push_back(q);
    }
    for (; d != depth.end(); ++d, nextDepth()) part.push_back(*d);
    return part;
}

void StageRenderer::drawWindowQuads(int32_t above, int32_t upTo) {
    drawQuads(windowBand(*windowQuads_, depthQuads_, above, upTo));
}

void StageRenderer::drawQuads(const std::vector<cs2::FesQuad>& quads) {
    for (const auto& q : quads) {
        // A quad clipped to its container's VIEWPORT: the scissor narrowed to that rectangle (within
        // the game frame) while it draws.
        bool scissorWas = false;
        if (q.clip) {
            flush();
            scissorWas = glIsEnabled(GL_SCISSOR_TEST);
            glEnable(GL_SCISSOR_TEST);
            const float fx0 = viewX_, fy0 = viewY_;
            const float fx1 = fx0 + opt_.virtualWidth * viewScale_, fy1 = fy0 + opt_.virtualHeight * viewScale_;
            const float x0 = std::max(fx0, viewX_ + q.clipX * viewScale_), y0 = std::max(fy0, viewY_ + q.clipY * viewScale_);
            const float x1 = std::min(fx1, viewX_ + (q.clipX + q.clipW) * viewScale_);
            const float y1 = std::min(fy1, viewY_ + (q.clipY + q.clipH) * viewScale_);
            glScissor(static_cast<GLint>(std::floor(x0)), static_cast<GLint>(std::floor(targetH_ - y1)),
                      static_cast<GLsizei>(std::max(0.0f, std::ceil(x1 - x0))),
                      static_cast<GLsizei>(std::max(0.0f, std::ceil(y1 - y0))));
        }
        // A quad of a plane with a MASK object: drawn through that picture's alpha over its rectangle.
        const GLuint maskWas = screenMask_;
        const Rect maskRectWas = screenMaskRect_;
        const uint8_t maskChannelWas = screenMaskChannel_;
        bool masked = false;
        if (!q.mask.empty()) {
            if (const Texture* m = texture(q.mask)) {
                flush();
                screenMask_ = m->id;
                screenMaskChannel_ = 3;
                screenMaskRect_ = {viewX_ + q.maskX * viewScale_, viewY_ + q.maskY * viewScale_, q.maskW * viewScale_,
                                   q.maskH * viewScale_};
                masked = true;
            }
        }
        auto unclip = [&] {
            if (masked) {
                flush();
                screenMask_ = maskWas;
                screenMaskRect_ = maskRectWas;
                screenMaskChannel_ = maskChannelWas;
            }
            if (!q.clip) return;
            flush();
            setFrameScissor();
            if (!scissorWas) glDisable(GL_SCISSOR_TEST);
        };
        if (!q.text.empty()) {
            drawTextBox(q);
            unclip();
            continue;
        }
        Vec2 c[4];
        for (int k = 0; k < 4; ++k) c[k] = {viewX_ + q.x[k] * viewScale_, viewY_ + q.y[k] * viewScale_};
        if (q.texture.empty()) {
            quadCorners(Mode::Solid, 0, c, 0, 0, 0, 0, q.color, q.alpha);
            unclip();
            continue;
        }
        if (q.texture.starts_with("@wipe:")) {  // drawScreenWipe
            unclip();
            continue;
        }
        const Texture* t = texture(q.texture);
        if (t && q.corners) {
            // A PARTICLE object's record (cs2::FesInstance::particleQuads): each corner its own colour
            // and alpha, with the layer's blend, as drawParticles draws a scene's.
            const uint8_t before = blendMode_;
            const uint8_t blend = static_cast<uint8_t>(std::clamp<int>(q.blend, 0, 5));
            if (blend != before) {
                flush();
                setBlendMode(blend);
            }
            quadCorners(Mode::Texture, t->id, c, q.u0, q.v0, q.u1, q.v1, q.cornerColor.data());
            if (blend != before) {
                flush();
                setBlendMode(before);
            }
        } else if (t) {
            // The image's `tone`: each channel scaled; over 100% saturates (the target clamps).
            const auto was = tone_;
            for (int k = 0; k < 3; ++k) tone_[k] = q.tone[k] / 100.0f;
            quadCorners(Mode::Texture, t->id, c, q.u0, q.v0, q.u1, q.v1, 0xFFFFFFFF, q.alpha);
            tone_ = was;
        }
        unclip();
    }
}

void StageRenderer::drawScreenWipe(const std::vector<cs2::FesQuad>& overlay, cs2::Moment at, float vw, float vh) {
    const cs2::FesQuad* w = nullptr;
    for (const auto& q : overlay) {
        if (q.texture.starts_with("@wipe:")) w = &q;
    }
    if (!w) {
        wipeStart_ = UINT64_MAX;
        return;
    }
    // "@wipe:<start>:<frames>:<mask>"
    unsigned long long start = 0, frames = 1;
    int used = 0;
    if (std::sscanf(w->texture.c_str() + 6, "%llu:%llu:%n", &start, &frames, &used) < 2) return;
    const std::string mask = w->texture.substr(6 + static_cast<size_t>(used));
    if (start != wipeStart_) {
        // It starts from the frame shown just before; without one (the script's first frame) from
        // the stage beneath it.
        wipeStart_ = start;
        wipeFromSnapshot_ = haveLastFrame_ && lastFrameAt_ + 1 >= start;
    }
    const float t = std::clamp((static_cast<float>(at.frame - start) + w->part) / static_cast<float>(std::max(1ULL, frames)), 0.0f, 1.0f);
    const Texture* m = mask.empty() ? nullptr : texture(mask);
    flush();
    glViewport(static_cast<GLint>(viewX_), static_cast<GLint>(viewY_), static_cast<GLsizei>(vw), static_cast<GLsizei>(vh));
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(wipeProgram_);
    glActiveTexture(GL_TEXTURE0);
    // Without a recent frame: an `rdraw` / `rwipe` from the stage before its last change; a plane's
    // `draw` (boxed) from the stage as it stands, under the script's own empty picture there (the
    // engine's DRAW starts from the FE layer's last composite, never the story before it; prev_
    // still holds the last story picture after the story ended, which flashed for a frame).
    const GLuint from = wipeFromSnapshot_ ? lastFrame_.tex : w->clip ? composed_->tex : prev_.tex;
    glBindTexture(GL_TEXTURE_2D, from);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, m ? m->id : lastFrame_.tex);
    glUniform1i(uWipePrev_, 0);
    glUniform1i(uWipeMask_, 2);
    glUniform1f(uWipeT_, t);
    glUniform1i(uWipeHasMask_, m ? 1 : 0);
    glBindVertexArray(emptyVao_);
    if (w->clip) {
        // A plane's `draw` (FesInstance's ScreenWipe box): the fade only inside the plane.
        const float x0 = std::max(viewX_, viewX_ + w->clipX * viewScale_), y0 = std::max(viewY_, viewY_ + w->clipY * viewScale_);
        const float x1 = std::min(viewX_ + vw, viewX_ + (w->clipX + w->clipW) * viewScale_);
        const float y1 = std::min(viewY_ + vh, viewY_ + (w->clipY + w->clipH) * viewScale_);
        glScissor(static_cast<GLint>(std::floor(x0)), static_cast<GLint>(std::floor(targetH_ - y1)),
                  static_cast<GLsizei>(std::max(0.0f, std::ceil(x1 - x0))), static_cast<GLsizei>(std::max(0.0f, std::ceil(y1 - y0))));
    }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (w->clip) setFrameScissor();
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glViewport(0, 0, static_cast<GLsizei>(targetW_), static_cast<GLsizei>(targetH_));
    begin(static_cast<int>(targetW_), static_cast<int>(targetH_));
}

void StageRenderer::render(const cs2::Stage& stage, cs2::Moment at, int width, int height, GLuint target,
                           const std::vector<cs2::FesQuad>& overlay, const std::vector<cs2::FesQuad>* window,
                           const std::vector<cs2::FesQuad>* top) {
    const uint64_t frame = at.frame;
    if (!settling_) ++pictures_;
    fetch(stage, at, {&overlay, window, top, &depthQuads_, &underQuads_});
    struct Drop {
        StageRenderer& r;
        ~Drop() {  // what was not drawn after all
            for (const auto& f : r.fetched_) r.undrawn_.insert(f.first);
            r.fetched_.clear();
        }
    } drop{*this};
    windowQuads_ = window;
    hadOverlay_ = !overlay.empty();
    if (at.part <= 0 && keepsFrame_) lastOverlay_ = overlay;
    // As a story starts over a menu that stays up, the menu is what was on screen, so it is what the
    // story's first transition starts from. Its first frame drawn may be past that transition's
    // start (a late frame runs several updates), which would fade from the last story's picture.
    if (!underQuads_.empty() && !hadUnder_) {
        bindPlain(display_);
        glViewport(0, 0, opt_.virtualWidth, opt_.virtualHeight);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        begin(opt_.virtualWidth, opt_.virtualHeight);
        drawUnder(0, underQuads_.size());
        if (kept_.tex == display_.tex) kept_.tex = 0;
        displayed_ = true;
    }
    hadUnder_ = !underQuads_.empty();
    // The window's E-mote faces go with its script's planes when those are drawn (see drawUi's bands).
    facesOver_ = false;
    if (window && facesShown_ && !storyHidden_ && !windowHidden_ && stage.window.alpha.value(frame) > 0 && opt_.theme &&
        opt_.theme->find(stage.window.style)) {
        for (const auto& [k, img] : stage.layer(cs2::Layer::Mpl)) facesOver_ |= k >= mplFaceFrom_ && std::isnan(img.depth);
    }
    commit(stage.transition);
    poseAhead(stage, at);
    // The layers a render transition leaves out go over it whole, once the screens are mixed (Transition::depthTo).
    const float to = mixes(stage.transition, frame) ? stage.transition.depthTo : std::numeric_limits<float>::infinity();
    const bool above = to < std::numeric_limits<float>::infinity() && (facesShown_ || cs2::drawsOutside(stage, -1e9f, to, mplFaceFrom_));
    const float below = above ? to : std::numeric_limits<float>::infinity();
    // `rwmos` and `rcflip` take the new screen's pictures from the frame after their keyword (Cyanotype 0x0bddb4, 0x0beab4:
    // native 859 in the update's third step), also where that frame was not drawn itself or this is a picture between two.
    const cs2::Transition& tr = stage.transition;
    const bool flips = tr.kind == cs2::Transition::Kind::CellFlip;
    const bool taken = flips ? flipNew_.fbo && flipStart_ == tr.start
                             : mosaicStart_ == tr.start && !mosaicPictures_.empty() && mosaicPictures_.back().fbo;
    if ((flips || tr.kind == cs2::Transition::Kind::Mosaic) && !taken && mixes(tr, frame) && frame >= tr.start + std::min<uint32_t>(1, tr.delay)) {
        drawScene(stage, cs2::Moment{tr.start + std::min<uint32_t>(1, tr.delay)}, -std::numeric_limits<float>::infinity(), below);
        if (flips) {
            sizeTarget(flipNew_, opt_.virtualWidth, opt_.virtualHeight);
            drawMosaic(scene_.tex, opt_.virtualWidth, opt_.virtualHeight, flipNew_.fbo, opt_.virtualWidth, opt_.virtualHeight, 0, 1.0f);
            flipStart_ = tr.start;
        } else {
            makeMosaic(tr, 1);
        }
    }
    drawScene(stage, at, -std::numeric_limits<float>::infinity(), below);
    composite(stage, at);
    if (above) {
        Target& mix = at.part > 0 ? between_ : display_;
        std::swap(scene_, mix);
        drawScene(stage, at, to, std::numeric_limits<float>::infinity(), true);
        std::swap(scene_, mix);
        bindPlain(mix);
    }
    if (settling_ && overlay.empty()) return;  // nothing else is kept
    if (facesOver_) drawWindowFaces(stage, frame);

    // Letterbox the virtual screen into the window.
    viewScale_ = std::min(static_cast<float>(width) / opt_.virtualWidth, static_cast<float>(height) / opt_.virtualHeight);
    float vw = opt_.virtualWidth * viewScale_, vh = opt_.virtualHeight * viewScale_;
    viewX_ = std::floor((width - vw) / 2);
    viewY_ = std::floor((height - vh) / 2);

    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, width, height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    begin(width, height);
    // Framebuffer textures are bottom-up, hence the flipped V.
    if (!storyHidden_) quad(Mode::Texture, composed_->tex, {viewX_, viewY_, vw, vh}, 0, 1, 1, 0, 0xFFFFFFFF, 1.0f);
    flush();
    glDisable(GL_BLEND);
    begin(width, height);
    // Nothing may draw outside the game frame (letterbox margins stay black).
    glEnable(GL_SCISSOR_TEST);
    setFrameScissor();
    depthDrawn_ = false;
    if (!storyHidden_) {
        drawQuads(overlay);
        drawUi(stage, frame, windowGoesOn_ ? at.part : 0.0f);
        drawScreenWipe(overlay, at, vw, vh);
    }
    if (!depthDrawn_) drawQuads(depthQuads_);  // no window script drawn: over all of it, as before
    if (top) drawQuads(*top);
    if (screenFade_ > 0) quad(Mode::Solid, 0, {viewX_, viewY_, vw, vh}, 0, 0, 1, 1, 0xFF000000, screenFade_);
    flush();
    glDisable(GL_SCISSOR_TEST);
    // While an FE script shows (and no wipe runs), keep the finished game area: a `rwipe` starts
    // from it.
    if (!overlay.empty() && wipeStart_ == UINT64_MAX && at.part <= 0 && keepsFrame_) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, target);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, lastFrame_.fbo);
        glBlitFramebuffer(static_cast<GLint>(viewX_), static_cast<GLint>(viewY_), static_cast<GLint>(viewX_ + vw),
                          static_cast<GLint>(viewY_ + vh), 0, 0, opt_.virtualWidth, opt_.virtualHeight, GL_COLOR_BUFFER_BIT,
                          GL_LINEAR);
        glBindFramebuffer(GL_FRAMEBUFFER, target);
        haveLastFrame_ = true;
        lastFrameAt_ = frame;
    }
}

void StageRenderer::settle(const cs2::Stage& stage, uint64_t frame, int width, int height, const std::vector<cs2::FesQuad>& overlay,
                           const std::vector<cs2::FesQuad>* window, const std::vector<cs2::FesQuad>* top) {
    if (width <= 0 || height <= 0) return;
    if (!overlay.empty() && (!settled_.fbo || settledW_ != width || settledH_ != height)) {
        // The whole picture is kept then (lastFrame_), drawn at the window's size as it would have been shown.
        sizeTarget(settled_, width, height);
        settledW_ = width, settledH_ = height;
    }
    settling_ = true;
    render(stage, cs2::Moment{frame}, width, height, settled_.fbo, overlay, window, top);
    settling_ = false;
}

void StageRenderer::renderMovie(const uint8_t* rgba, int w, int h, bool changed, int width, int height, GLuint target) {
    if (!movieTex_) glGenTextures(1, &movieTex_);
    glBindTexture(GL_TEXTURE_2D, movieTex_);
    if (w != movieW_ || h != movieH_) {
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        setTexParams(GL_LINEAR);
        movieW_ = w, movieH_ = h;
    } else if (changed) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    }
    // The game's screen in the window (as render() letterboxes it), the movie fitted inside it.
    viewScale_ = std::min(static_cast<float>(width) / opt_.virtualWidth, static_cast<float>(height) / opt_.virtualHeight);
    float vw = opt_.virtualWidth * viewScale_, vh = opt_.virtualHeight * viewScale_;
    viewX_ = std::floor((width - vw) / 2);
    viewY_ = std::floor((height - vh) / 2);
    float s = std::min(vw / static_cast<float>(w), vh / static_cast<float>(h));
    float mw = w * s, mh = h * s;
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, width, height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_BLEND);
    begin(width, height);
    quad(Mode::Texture, movieTex_, {viewX_ + std::floor((vw - mw) / 2), viewY_ + std::floor((vh - mh) / 2), mw, mh}, 0, 0, 1, 1,
         0xFFFFFFFF, 1.0f);
    flush();
}

}  // namespace nyan::render
