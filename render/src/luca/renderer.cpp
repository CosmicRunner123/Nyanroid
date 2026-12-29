#include "renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

#include "nyan/common/error.hpp"

namespace nyan::luca {
namespace {

// Quads are drawn as Direct3D draws them, triangles 0 1 2 and 1 2 3 (the diagonal matters where the corners' colours differ).
constexpr int kMaxQuads = 0x4000;

GLuint compile(GLenum type, const std::string& source) {
    GLuint shader = glCreateShader(type);
    const char* text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(shader, sizeof log, nullptr, log);
        glDeleteShader(shader);
        fail(std::string("Luca System shader compile failed: ") + log);
    }
    return shader;
}

GLuint link(const std::string& vertex, const std::string& pixel) {
    GLuint v = compile(GL_VERTEX_SHADER, vertex), p = compile(GL_FRAGMENT_SHADER, pixel);
    GLuint program = glCreateProgram();
    glAttachShader(program, v);
    glAttachShader(program, p);
    glLinkProgram(program);
    glDeleteShader(v);
    glDeleteShader(p);
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetProgramInfoLog(program, sizeof log, nullptr, log);
        glDeleteProgram(program);
        fail(std::string("Luca System shader link failed: ") + log);
    }
    return program;
}

// The same without waiting for the driver to say whether it is good.
GLuint beginLink(const std::string& vertex, const std::string& pixel) {
    const GLuint program = glCreateProgram();
    const std::pair<GLenum, const std::string&> parts[] = {{GL_VERTEX_SHADER, vertex}, {GL_FRAGMENT_SHADER, pixel}};
    for (const auto& [type, source] : parts) {
        const GLuint shader = glCreateShader(type);
        const char* text = source.c_str();
        glShaderSource(shader, 1, &text, nullptr);
        glCompileShader(shader);
        glAttachShader(program, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(program);
    return program;
}

constexpr const char* kYuvVertex = R"(#version 300 es
void main() {
    gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
)";
constexpr const char* kYuvPixel = R"(#version 300 es
precision highp float;
precision highp int;
uniform highp sampler2D planeY;
uniform highp sampler2D planeU;
uniform highp sampler2D planeV;
out vec4 color;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    color = vec4(texelFetch(planeY, p, 0).r, texelFetch(planeU, p / 2, 0).r, texelFetch(planeV, p / 2, 0).r, 0.0);
}
)";

struct Attribute {
    GLuint place;
    GLint size;
    GLenum type;
    size_t offset;
};

std::vector<Attribute> attributes(VertexProgram program) {
    constexpr GLenum F = GL_FLOAT, B = GL_UNSIGNED_BYTE;
    switch (program) {
        case VertexProgram::Fill: return {{kAttributeColor0, 4, B, 0}, {kAttributePosition, 3, F, 4}};
        case VertexProgram::Texture: return {{kAttributeUv0, 2, F, 0}, {kAttributeColor0, 4, B, 8}, {kAttributePosition, 3, F, 0xc}};
        case VertexProgram::ColorLevel:
            return {{kAttributeUv0, 2, F, 0}, {kAttributeColor0, 4, B, 8}, {kAttributeColor1, 4, B, 0xc}, {kAttributePosition, 3, F, 0x10}};
        case VertexProgram::Sepia:
            return {{kAttributePosition, 3, F, 0}, {kAttributeUv0, 2, F, 0xc}, {kAttributeColor0, 4, B, 0x14}, {kAttributeColor1, 4, B, 0x18},
                    {kAttributeColor2, 4, B, 0x1c}};
        case VertexProgram::AlphaMask:
            return {{kAttributePosition, 3, F, 0}, {kAttributeUv0, 2, F, 0xc}, {kAttributeUv1, 2, F, 0x14}, {kAttributeColor0, 4, B, 0x1c},
                    {kAttributeColor1, 4, B, 0x20}, {kAttributeColor2, 4, B, 0x24}};
        case VertexProgram::Mask:
            return {{kAttributeUv0, 2, F, 0}, {kAttributeUv1, 2, F, 8}, {kAttributeColor0, 4, B, 0x10}, {kAttributePosition, 3, F, 0x14}};
        case VertexProgram::Map:
            return {{kAttributeUv0, 2, F, 0}, {kAttributeColor0, 4, B, 8}, {kAttributePosition, 3, F, 0xc}, {kAttributeNormal, 3, F, 0x18}};
    }
    return {};
}

int bytesPerPixel(int8_t format) { return format == kFormatColor ? 4 : 1; }

int64_t floorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
int64_t ceilDiv(int64_t a, int64_t b) { return -floorDiv(-a, b); }

}  // namespace

Renderer::Renderer(DrawRules::Shaders shaders) : shaders_(shaders) {
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexture_);

    std::vector<uint16_t> indices;
    indices.reserve(size_t(kMaxQuads) * 6);
    for (int i = 0; i < kMaxQuads; ++i)
        for (int k : {0, 1, 2, 1, 2, 3}) indices.push_back(uint16_t(4 * i + k));

    glGenBuffers(1, &constants_);
    glGenBuffers(1, &light_);
    glGenBuffers(1, &vertices_);
    glGenBuffers(1, &wideVertices_);
    glGenBuffers(1, &quadIndices_);
    glGenVertexArrays(GLsizei(layouts_.size()), layouts_.data());
    glGenVertexArrays(1, &wideLayout_);
    for (size_t i = 0; i <= layouts_.size(); ++i) {
        glBindVertexArray(i < layouts_.size() ? layouts_[i] : wideLayout_);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, quadIndices_);
        if (i == 0) glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(indices.size() * 2), indices.data(), GL_STATIC_DRAW);
        if (i < layouts_.size()) {
            for (const Attribute& a : attributes(VertexProgram(i))) glEnableVertexAttribArray(a.place);
        } else {
            for (GLuint place = 0; place < 6; ++place) glEnableVertexAttribArray(place);
        }
    }
    glBindVertexArray(0);

    glGenSamplers(GLsizei(samplers_.size()), samplers_.data());
    for (size_t i = 0; i < samplers_.size(); ++i) {
        GLint filter = i & 1 ? GL_LINEAR : GL_NEAREST, wrap = i & 2 ? GL_REPEAT : GL_CLAMP_TO_EDGE;
        glSamplerParameteri(samplers_[i], GL_TEXTURE_MIN_FILTER, filter);
        glSamplerParameteri(samplers_[i], GL_TEXTURE_MAG_FILTER, filter);
        glSamplerParameteri(samplers_[i], GL_TEXTURE_WRAP_S, wrap);
        glSamplerParameteri(samplers_[i], GL_TEXTURE_WRAP_T, wrap);
    }

    const uint8_t zero[4] = {0, 0, 0, 0};
    glGenTextures(1, &nothing_);
    glBindTexture(GL_TEXTURE_2D, nothing_);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, zero);
}

Renderer::~Renderer() {
    if (forgotten_) return;
    for (auto& [number, target] : targets_) glDeleteFramebuffers(1, &target.framebuffer);
    for (auto& [size, depth] : depths_) glDeleteRenderbuffers(1, &depth.buffer);
    glDeleteFramebuffers(1, &clearFramebuffer_);
    for (auto& [id, picture] : pictures_) glDeleteTextures(1, &picture.texture);
    for (auto& [key, program] : programs_) glDeleteProgram(program);
    glDeleteProgram(begun_);
    const GLuint buffers[] = {constants_, light_, vertices_, wideVertices_, quadIndices_};
    glDeleteBuffers(5, buffers);
    glDeleteVertexArrays(GLsizei(layouts_.size()), layouts_.data());
    glDeleteVertexArrays(1, &wideLayout_);
    glDeleteSamplers(GLsizei(samplers_.size()), samplers_.data());
    glDeleteTextures(1, &nothing_);
    if (yuvProgram_) {
        glDeleteProgram(yuvProgram_);
        glDeleteFramebuffers(1, &yuvFramebuffer_);
        glDeleteVertexArrays(1, &yuvLayout_);
        glDeleteTextures(3, yuvPlanes_.data());
    }
}

// ---- Programs -------------------------------------------------------------------------------------------------------

namespace {
uint32_t programKey(VertexProgram vertex, bool is3D, PixelProgram pixel) { return uint32_t(vertex) << 16 | uint32_t(is3D) << 8 | uint32_t(pixel); }
}  // namespace

GLuint Renderer::makeProgram(VertexProgram vertex, bool is3D, PixelProgram pixel) {
    const uint32_t key = programKey(vertex, is3D, pixel);
    auto found = programs_.find(key);
    if (found != programs_.end()) return found->second;
    if (begun_ != 0 && begunKey_ == key) {
        const GLuint program = std::exchange(begun_, 0);
        GLint ok = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (ok) return keepProgram(key, program);
        glDeleteProgram(program);
    }
    return keepProgram(key, link(vertexShaderSource(vertex, is3D), pixelShaderSource(pixel, shaders_)));
}

GLuint Renderer::keepProgram(uint32_t key, GLuint program) {
    GLuint block = glGetUniformBlockIndex(program, "Constants");
    if (block != GL_INVALID_INDEX) glUniformBlockBinding(program, block, 0);
    const GLuint light = glGetUniformBlockIndex(program, "Light");
    if (light != GL_INVALID_INDEX) glUniformBlockBinding(program, light, 1);
    glUseProgram(program);
    constexpr const char* kSlots[] = {"t0", "t1", "t2"};
    for (GLint i = 0; i < 3; ++i) glUniform1i(glGetUniformLocation(program, kSlots[i]), i);
    programs_.emplace(key, program);
    return program;
}

GLuint Renderer::program(int pair) {
    ShaderPair p = shaderPair(pair);
    return makeProgram(p.vertex, p.is3D, p.pixel);
}

void Renderer::compileAll() {
    for (int pair = 0; pair < kProgramCount; ++pair)
        if (pair != kPairMap || shaders_ == DrawRules::Shaders::LittleBusters) program(pair);
}

bool Renderer::compileNext() {
    if (begun_ != 0) {
        GLint ok = 0;
        glGetProgramiv(begun_, GL_LINK_STATUS, &ok);
        if (ok) keepProgram(begunKey_, begun_);
        else glDeleteProgram(begun_);
        begun_ = 0;
    }
    while (nextPair_ < kProgramCount) {
        const int pair = nextPair_++;
        if (pair == kPairMap && shaders_ != DrawRules::Shaders::LittleBusters) continue;
        const ShaderPair p = shaderPair(pair);
        const uint32_t key = programKey(p.vertex, p.is3D, p.pixel);
        if (programs_.count(key)) continue;
        begun_ = beginLink(vertexShaderSource(p.vertex, p.is3D), pixelShaderSource(p.pixel, shaders_));
        begunKey_ = key;
        return true;
    }
    return false;
}

// ---- Pictures -------------------------------------------------------------------------------------------------------

void Renderer::createPicture(uint32_t id, int width, int height, int8_t format, const uint8_t* pixels) {
    if (id == 0) fail("Luca System renderer: picture number 0");
    if (width < 1 || height < 1 || width > maxTexture_ || height > maxTexture_)
        fail("Luca System renderer: a picture of " + std::to_string(width) + " x " + std::to_string(height) + " does not fit this device (" +
             std::to_string(maxTexture_) + ")");
    destroyPicture(id);
    Picture picture;
    picture.width = width;
    picture.height = height;
    picture.format = format;
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &picture.texture);
    glBindTexture(GL_TEXTURE_2D, picture.texture);
    bool color = format == kFormatColor;
    glTexStorage2D(GL_TEXTURE_2D, 1, color ? GL_RGBA8 : GL_R8, width, height);
    if (!color) {  // what Direct3D's A8_UNORM gives: 0, 0, 0, a
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_ZERO);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_G, GL_ZERO);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_ZERO);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_RED);
    }
    pictures_[id] = picture;
    bytes_ += size_t(width) * size_t(height) * size_t(bytesPerPixel(format));
    if (pixels) {
        updatePicture(id, 0, 0, width, height, pixels);
    } else {
        clearPicture(picture.texture);
    }
}

// All 0, without sending that many zeros.
void Renderer::clearPicture(GLuint texture) {
    if (!clearFramebuffer_) glGenFramebuffers(1, &clearFramebuffer_);
    glBindFramebuffer(GL_FRAMEBUFFER, clearFramebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fail("Luca System renderer: the device cannot clear a picture");
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t* pixels, int pitch) {
    auto found = pictures_.find(id);
    if (found == pictures_.end() || width <= 0 || height <= 0) return;
    const Picture& picture = found->second;
    if (x < 0 || y < 0 || x + width > picture.width || y + height > picture.height) fail("Luca System renderer: an update outside its picture");
    int pixel = bytesPerPixel(picture.format);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, picture.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, pitch / pixel);
    glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, pixel == 4 ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

void Renderer::updateYuv(uint32_t id, const YuvPicture& frame) {
    auto found = pictures_.find(id);
    if (found == pictures_.end()) return;
    const Picture& picture = found->second;
    if (picture.format != kFormatColor || picture.width < frame.width || picture.height < frame.height)
        fail("Luca System renderer: a movie frame for the wrong picture");
    if (!yuvProgram_) {
        yuvProgram_ = link(kYuvVertex, kYuvPixel);
        glUseProgram(yuvProgram_);
        glUniform1i(glGetUniformLocation(yuvProgram_, "planeY"), 0);
        glUniform1i(glGetUniformLocation(yuvProgram_, "planeU"), 1);
        glUniform1i(glGetUniformLocation(yuvProgram_, "planeV"), 2);
        glGenFramebuffers(1, &yuvFramebuffer_);
        glGenVertexArrays(1, &yuvLayout_);
    }
    const int chromaW = (frame.width + 1) / 2, chromaH = (frame.height + 1) / 2;
    bool fresh = yuvWidth_ != frame.width || yuvHeight_ != frame.height;
    if (fresh) {
        if (yuvPlanes_[0]) glDeleteTextures(3, yuvPlanes_.data());
        glGenTextures(3, yuvPlanes_.data());
        yuvWidth_ = frame.width;
        yuvHeight_ = frame.height;
    }
    const uint8_t* planes[] = {frame.y, frame.u, frame.v};
    const int pitches[] = {frame.yPitch, frame.uPitch, frame.vPitch};
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (int i = 0; i < 3; ++i) {
        int w = i == 0 ? frame.width : chromaW, h = i == 0 ? frame.height : chromaH;
        glActiveTexture(GLenum(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, yuvPlanes_[size_t(i)]);
        glBindSampler(GLuint(i), samplers_[0]);
        if (fresh) glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, w, h);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, pitches[i]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RED, GL_UNSIGNED_BYTE, planes[i]);
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, yuvFramebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, picture.texture, 0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_DITHER);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, frame.width, frame.height);
    glUseProgram(yuvProgram_);
    glBindVertexArray(yuvLayout_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::destroyPicture(uint32_t id) {
    auto found = pictures_.find(id);
    if (found == pictures_.end()) return;
    bytes_ -= size_t(found->second.width) * size_t(found->second.height) * size_t(bytesPerPixel(found->second.format));
    glDeleteTextures(1, &found->second.texture);
    pictures_.erase(found);
}

// ---- Targets --------------------------------------------------------------------------------------------------------

void Renderer::makeTarget(uint32_t number, uint32_t picture, int width, int height) {
    dropTarget(number);
    createPicture(picture, width, height, kFormatColor, nullptr);
    Target target;
    target.picture = picture;
    target.width = width;
    target.height = height;
    DepthBuffer& depth = depths_[{width, height}];
    if (depth.users++ == 0) {
        glGenRenderbuffers(1, &depth.buffer);
        glBindRenderbuffer(GL_RENDERBUFFER, depth.buffer);
        // 16 bits as in the exe: the clip regions compare depths for "greater or equal", so the rounding has to be the same.
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, width, height);
    }
    glGenFramebuffers(1, &target.framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, pictures_[picture].texture, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth.buffer);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    targets_[number] = target;
    if (status != GL_FRAMEBUFFER_COMPLETE) fail("Luca System renderer: the device cannot draw into a picture");
}

void Renderer::dropTarget(uint32_t number) {
    auto found = targets_.find(number);
    if (found == targets_.end()) return;
    glDeleteFramebuffers(1, &found->second.framebuffer);
    const auto depth = depths_.find({found->second.width, found->second.height});
    if (--depth->second.users == 0) {
        glDeleteRenderbuffers(1, &depth->second.buffer);
        depths_.erase(depth);
    }
    destroyPicture(found->second.picture);
    targets_.erase(found);
}

void Renderer::setBackBuffer(int width, int height) {
    auto found = targets_.find(0);
    if (found != targets_.end() && found->second.width == width && found->second.height == height) return;
    makeTarget(0, kBackBufferPicture, width, height);
}

void Renderer::createTarget(const RenderTarget& target) {
    if (target.id == 0 || target.texture.id == 0) fail("Luca System renderer: a target without a number");
    makeTarget(target.id, target.texture.id, target.width, target.height);
}

void Renderer::destroyTarget(const RenderTarget& target) { dropTarget(target.id); }

std::vector<uint8_t> Renderer::read(uint32_t number) {
    auto found = targets_.find(number);
    if (found == targets_.end()) return {};
    const Target& target = found->second;
    std::vector<uint8_t> out(size_t(target.width) * size_t(target.height) * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, target.width, target.height, GL_RGBA, GL_UNSIGNED_BYTE, out.data());
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return out;
}

// ---- States ---------------------------------------------------------------------------------------------------------

void Renderer::setConstants(const Matrices& matrices, const DrawPass& pass) {
    ShaderConstants c{};
    std::copy(matrices.screen.begin(), matrices.screen.end(), c.screen);
    std::copy(matrices.perspective.begin(), matrices.perspective.end(), c.perspective);
    c.maskWidth[0] = pass.maskWidth;
    std::copy(pass.sepiaColor.begin(), pass.sepiaColor.end(), c.sepiaColor);
    std::copy(pass.sepiaOffset.begin(), pass.sepiaOffset.end(), c.sepiaOffset);
    std::copy(pass.sepiaGamma.begin(), pass.sepiaGamma.end(), c.sepiaGamma);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, constants_);
    glBufferData(GL_UNIFORM_BUFFER, sizeof c, &c, GL_STREAM_DRAW);
}

void Renderer::setBlend(Blend blend) {
    if (blend == Blend::Off) {
        glDisable(GL_BLEND);
        return;
    }
    glEnable(GL_BLEND);
    glBlendEquationSeparate(blend == Blend::Subtract ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD, GL_FUNC_ADD);
    struct Factors {
        GLenum source, target;
    };
    constexpr Factors kColor[] = {{GL_ONE, GL_ZERO},
                                  {GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA},
                                  {GL_SRC_ALPHA, GL_ONE},
                                  {GL_SRC_ALPHA, GL_ONE},
                                  {GL_ONE, GL_ZERO},
                                  {GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA},
                                  {GL_ONE_MINUS_DST_COLOR, GL_ONE},
                                  {GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA}};
    Factors color = kColor[int(blend)];
    bool keep = blend == Blend::KeepAlpha;
    glBlendFuncSeparate(color.source, color.target, keep ? GL_ZERO : GL_ONE, keep ? GL_ONE : GL_ZERO);
}

void Renderer::setDepth(Depth depth) {
    constexpr GLenum kFunction[] = {GL_ALWAYS, GL_ALWAYS, GL_GEQUAL, GL_LEQUAL, GL_LESS};
    glDepthFunc(kFunction[int(depth)]);
}

void Renderer::bindTextures(const std::array<uint32_t, 3>& ids, uint32_t except, int sampler) {
    for (size_t i = 0; i < 3; ++i) {
        // Direct3D gives nothing (0) for a picture that is being drawn into; so does an unknown number.
        auto found = ids[i] == 0 || ids[i] == except ? pictures_.end() : pictures_.find(ids[i]);
        glActiveTexture(GLenum(GL_TEXTURE0 + i));
        glBindTexture(GL_TEXTURE_2D, found == pictures_.end() ? nothing_ : found->second.texture);
        glBindSampler(GLuint(i), samplers_[size_t(sampler)]);
    }
}

void Renderer::setLayout(VertexProgram program, size_t offset) {
    glBindVertexArray(layouts_[size_t(program)]);
    glBindBuffer(GL_ARRAY_BUFFER, vertices_);
    GLsizei stride = vertexStride(program);
    for (const Attribute& a : attributes(program))
        glVertexAttribPointer(a.place, a.size, a.type, a.type == GL_UNSIGNED_BYTE, stride, reinterpret_cast<const void*>(offset + a.offset));
}

// ---- Running a pass -------------------------------------------------------------------------------------------------

void Renderer::run(const DrawPass& pass) {
    auto found = targets_.find(pass.target);
    if (found == targets_.end()) {
        if (pass.target != 0) return;
        setBackBuffer(pass.width, pass.height);
        found = targets_.find(0);
    }
    const Target target = found->second;
    glBindFramebuffer(GL_FRAMEBUFFER, target.framebuffer);
    glViewport(0, 0, target.width, target.height);
    glDisable(GL_CULL_FACE);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DITHER);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearDepthf(1.0f);
    auto clear = [&](float alpha) {
        glClearColor(0.0f, 0.0f, 0.0f, alpha);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    };
    clear(pass.target == 0 ? 1.0f : 0.0f);
    setConstants(drawMatrices(pass.width, pass.height, nearestDepth(shaders_)), pass);
    if (!pass.vertices.empty()) {
        glBindBuffer(GL_ARRAY_BUFFER, vertices_);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(pass.vertices.size()), pass.vertices.data(), GL_STREAM_DRAW);
    }

    int currentPair = -1, currentBlend = -1, currentDepth = -1;
    bool texturesKnown = false;
    std::array<uint32_t, 3> currentTextures{};
    int currentSampler = -1;
    int64_t currentLight = -1;
    for (const DrawCommand& c : pass.commands) {
        if (c.kind == DrawCommand::Kind::Clear) {
            glDisable(GL_SCISSOR_TEST);  // Direct3D's clear looks at no scissor
            clear(1.0f);
            continue;
        }
        if (c.kind == DrawCommand::Kind::Scissor) {
            int left = std::max(0, c.scissor[0]), top = std::max(0, c.scissor[1]);
            int right = std::max(left, c.scissor[2]), bottom = std::max(top, c.scissor[3]);
            if (left == 0 && top == 0 && right >= target.width && bottom >= target.height) glDisable(GL_SCISSOR_TEST);
            else {
                glEnable(GL_SCISSOR_TEST);
                glScissor(left, top, right - left, bottom - top);
            }
            continue;
        }
        ShaderPair pair = shaderPair(c.pair);
        if (int(c.pair) != currentPair) {
            glUseProgram(program(c.pair));
            currentPair = c.pair;
        }
        if (c.pair == kPairMap && c.light < pass.lights.size() && int64_t(c.light) != currentLight) {
            glBindBufferBase(GL_UNIFORM_BUFFER, 1, light_);
            glBufferData(GL_UNIFORM_BUFFER, sizeof(MapLight), &pass.lights[c.light], GL_STREAM_DRAW);
            currentLight = c.light;
        }
        if (!texturesKnown || c.texture != currentTextures || pair.sampler != currentSampler) {
            bindTextures(c.texture, target.picture, pair.sampler);
            texturesKnown = true;
            currentTextures = c.texture;
            currentSampler = pair.sampler;
        }
        if (int(c.blend) != currentBlend) {
            setBlend(c.blend);
            currentBlend = int(c.blend);
        }
        if (int(c.depth) != currentDepth) {
            setDepth(c.depth);
            currentDepth = int(c.depth);
        }
        size_t stride = size_t(vertexStride(pair.vertex));
        size_t each = c.topology == Topology::Lines ? 2 : c.topology == Topology::Triangles ? 3 : 4;
        if (c.offset + size_t(c.count) * each * stride > pass.vertices.size()) continue;
        switch (c.topology) {
            case Topology::Quads:
                for (uint32_t done = 0; done < c.count; done += kMaxQuads) {
                    setLayout(pair.vertex, c.offset + size_t(done) * 4 * stride);
                    glDrawElements(GL_TRIANGLES, GLsizei(std::min<uint32_t>(kMaxQuads, c.count - done)) * 6, GL_UNSIGNED_SHORT, nullptr);
                }
                break;
            case Topology::Triangles:
                setLayout(pair.vertex, c.offset);
                glDrawArrays(GL_TRIANGLES, 0, GLsizei(c.count) * 3);
                break;
            case Topology::Strip4:
                setLayout(pair.vertex, c.offset);
                glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
                break;
            case Topology::Lines: drawLines(c, pass); break;
        }
    }
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &depth);  // nobody reads the depth of a finished pass
    glBindVertexArray(0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ---- Lines ----------------------------------------------------------------------------------------------------------
//
// OpenGL leaves open which pixels a line covers, Direct3D does not: a pixel is drawn when the line leaves the diamond
// around its centre (Direct3D 11's documented rule; not measured on a PC). The exe draws one pixel wide pictures and rows
// of waving pictures as lines, so each is turned into the rectangle of exactly those pixels. What the ends hold is
// carried on in a straight line to the rectangle's edges, so that every pixel's centre gets what the line gives it.

Renderer::WideVertex Renderer::wideVertex(VertexProgram program, const uint8_t* bytes) {
    WideVertex out{};
    for (const Attribute& a : attributes(program)) {
        float* to = a.place == kAttributePosition ? out.position
                    : a.place == kAttributeUv0    ? out.uv0
                    : a.place == kAttributeUv1    ? out.uv1
                                                  : out.color[a.place - kAttributeColor0];
        if (a.type == GL_FLOAT) std::memcpy(to, bytes + a.offset, size_t(a.size) * sizeof(float));
        else
            for (int i = 0; i < a.size; ++i) to[i] = float(bytes[a.offset + size_t(i)]) / 255.0f;
    }
    return out;
}

void Renderer::appendLine(const WideVertex& a, const WideVertex& b, std::vector<WideVertex>& out) {
    constexpr int64_t kOne = 256;  // Direct3D places vertices on a grid of 1/256 pixel
    auto snap = [](float v) { return int64_t(std::nearbyint(double(v) * 256.0)); };
    const int64_t x0 = snap(a.position[0]), y0 = snap(a.position[1]), x1 = snap(b.position[0]), y1 = snap(b.position[1]);
    auto mix = [&](double t, float x, float y) {
        WideVertex v;
        constexpr size_t kFloats = sizeof(WideVertex) / sizeof(float);
        const float *from = &a.position[0], *to = &b.position[0];
        float* put = &v.position[0];
        for (size_t i = 0; i < kFloats; ++i) put[i] = float(double(from[i]) + (double(to[i]) - double(from[i])) * t);
        v.position[0] = x;
        v.position[1] = y;
        return v;
    };
    auto add = [&](int64_t left, int64_t top, int64_t right, int64_t bottom, double t00, double t10, double t01, double t11) {
        out.push_back(mix(t00, float(left), float(top)));
        out.push_back(mix(t10, float(right), float(top)));
        out.push_back(mix(t01, float(left), float(bottom)));
        out.push_back(mix(t11, float(right), float(bottom)));
    };
    if (y0 == y1) {
        if (x0 == x1) return;
        int64_t row = ceilDiv(y0, kOne) - 1, middle = row * kOne + kOne / 2;
        int64_t d = std::abs(y0 - middle), first, last;
        bool lower = y0 > middle;
        if (x1 > x0) {
            first = lower ? ceilDiv(x0 + d, kOne) - 1 : floorDiv(x0 + d, kOne);
            last = lower ? ceilDiv(x1 + d, kOne) - 2 : floorDiv(x1 + d, kOne) - 1;
        } else {
            first = lower ? floorDiv(x1 - d, kOne) + 1 : ceilDiv(x1 - d, kOne);
            last = lower ? floorDiv(x0 - d, kOne) : ceilDiv(x0 - d, kOne) - 1;
        }
        if (last < first) return;
        double t0 = double(first * kOne - x0) / double(x1 - x0), t1 = double((last + 1) * kOne - x0) / double(x1 - x0);
        add(first, row, last + 1, row + 1, t0, t1, t0, t1);
        return;
    }
    if (x0 == x1) {
        int64_t column = ceilDiv(x0, kOne) - 1, d = std::abs(x0 - (column * kOne + kOne / 2)), first, last;
        if (y1 > y0) {
            first = ceilDiv(y0 + d, kOne) - 1;
            last = ceilDiv(y1 + d, kOne) - 2;
        } else {
            first = ceilDiv(y1 - d, kOne);
            last = ceilDiv(y0 - d, kOne) - 1;
        }
        if (last < first) return;
        double t0 = double(first * kOne - y0) / double(y1 - y0), t1 = double((last + 1) * kOne - y0) / double(y1 - y0);
        add(column, first, column + 1, last + 1, t0, t0, t1, t1);
        return;
    }
    // A slanting line, pixel by pixel (the exe has none in its pictures; points on the diamond's rim are taken as outside).
    const double dx = double(x1 - x0), dy = double(y1 - y0);
    const bool wide = std::abs(dx) >= std::abs(dy);
    const int64_t low = floorDiv(wide ? std::min(x0, x1) : std::min(y0, y1), kOne) - 1, high = floorDiv(wide ? std::max(x0, x1) : std::max(y0, y1), kOne) + 1;
    for (int64_t along = low; along <= high; ++along) {
        double t = (double(along * kOne + kOne / 2) - double(wide ? x0 : y0)) / (wide ? dx : dy);
        int64_t across = int64_t(std::floor((double(wide ? y0 : x0) + (wide ? dy : dx) * t) / double(kOne)));
        for (int64_t other = across - 1; other <= across + 1; ++other) {
            double cx = double((wide ? along : other) * kOne + kOne / 2), cy = double((wide ? other : along) * kOne + kOne / 2);
            double enter = 0.0, leave = 1.0;
            for (int side = 0; side < 4 && enter < leave; ++side) {  // the diamond: sx * (x - cx) + sy * (y - cy) < 1/2
                double sx = side & 1 ? -1.0 : 1.0, sy = side & 2 ? -1.0 : 1.0;
                double at = sx * (double(x0) - cx) + sy * (double(y0) - cy) - double(kOne / 2), slope = sx * dx + sy * dy;
                if (slope == 0.0) {
                    if (at >= 0.0) leave = -1.0;
                } else if (slope > 0.0) {
                    leave = std::min(leave, -at / slope);
                } else {
                    enter = std::max(enter, -at / slope);
                }
            }
            bool endInside = std::abs(double(x1) - cx) + std::abs(double(y1) - cy) < double(kOne / 2);
            if (enter < leave && !endInside) {
                int64_t px = wide ? along : other, py = wide ? other : along;
                add(px, py, px + 1, py + 1, t, t, t, t);
            }
        }
    }
}

void Renderer::drawLines(const DrawCommand& command, const DrawPass& pass) {
    VertexProgram layout = shaderPair(command.pair).vertex;
    size_t stride = size_t(vertexStride(layout));
    const uint8_t* from = pass.vertices.data() + command.offset;
    std::vector<WideVertex> quads;
    for (uint32_t i = 0; i < command.count; ++i, from += 2 * stride) appendLine(wideVertex(layout, from), wideVertex(layout, from + stride), quads);
    if (quads.empty()) return;
    glBindVertexArray(wideLayout_);
    glBindBuffer(GL_ARRAY_BUFFER, wideVertices_);
    glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(quads.size() * sizeof(WideVertex)), quads.data(), GL_STREAM_DRAW);
    size_t total = quads.size() / 4;
    for (size_t done = 0; done < total; done += kMaxQuads) {
        size_t base = done * 4 * sizeof(WideVertex);
        auto place = [&](GLuint where, GLint size, size_t offset) {
            glVertexAttribPointer(where, size, GL_FLOAT, GL_FALSE, sizeof(WideVertex), reinterpret_cast<const void*>(base + offset));
        };
        place(kAttributePosition, 3, offsetof(WideVertex, position));
        place(kAttributeUv0, 2, offsetof(WideVertex, uv0));
        place(kAttributeUv1, 2, offsetof(WideVertex, uv1));
        for (GLuint i = 0; i < 3; ++i) place(kAttributeColor0 + i, 4, offsetof(WideVertex, color) + i * 4 * sizeof(float));
        glDrawElements(GL_TRIANGLES, GLsizei(std::min<size_t>(kMaxQuads, total - done)) * 6, GL_UNSIGNED_SHORT, nullptr);
    }
}

// ---- The window -----------------------------------------------------------------------------------------------------

void Renderer::present(GLuint framebuffer, int windowWidth, int windowHeight, int menuHeight) {
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, windowWidth, windowHeight);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    auto found = targets_.find(0);
    if (found == targets_.end() || windowWidth <= 0 || windowHeight <= 0) return;
    const Target& target = found->second;
    Letterbox box = letterbox(windowWidth, windowHeight, target.width, target.height, menuHeight);
    // Mode 0 of an ordinary draw into the exe's back buffer. A window's row 0 is its bottom, so y is turned back.
    Matrices matrices = drawMatrices(windowWidth, windowHeight);
    for (size_t i = 4; i < 8; ++i) matrices.screen[i] = -matrices.screen[i];
    setConstants(matrices, DrawPass{});
    const float right = box.x + float(box.w), bottom = box.y + float(box.h);
    const TextureVertex corners[] = {{0, 0, 0xffffffff, box.x, box.y, 0}, {1, 0, 0xffffffff, right, box.y, 0},
                                     {0, 1, 0xffffffff, box.x, bottom, 0}, {1, 1, 0xffffffff, right, bottom, 0}};
    glUseProgram(makeProgram(VertexProgram::Texture, false, PixelProgram::NoAlpha));
    bindTextures({target.picture, 0, 0}, 0, box.linear ? 1 : 0);
    glBindBuffer(GL_ARRAY_BUFFER, vertices_);
    glBufferData(GL_ARRAY_BUFFER, sizeof corners, corners, GL_STREAM_DRAW);
    setLayout(VertexProgram::Texture, 0);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, nullptr);
    glBindVertexArray(0);
}

}  // namespace nyan::luca
