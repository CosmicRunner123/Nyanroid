#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/render/gl.hpp"
#include "shaders.hpp"

namespace nyan::luca {

// A decoded movie picture: Y at full size, U and V at half size each way.
struct YuvPicture {
    int width = 0, height = 0;
    const uint8_t* y = nullptr;
    const uint8_t* u = nullptr;
    const uint8_t* v = nullptr;
    int yPitch = 0, uPitch = 0, vPitch = 0;
};

// Runs Luca System's draw passes (nyan/luca/draw.hpp) on OpenGL ES 3.0 as the exe's Direct3D 11 device runs them (private
// notes luca-trace/render.md). Needs a current context; everything happens at once, so a pass has to be run before the
// pictures it uses change again (Canvas::endPass, then run).
//
// Every target, the back buffer included, is a texture whose row 0 is the top of the picture, as in Direct3D; only
// present() turns it round for the window. Pictures and targets are known by the numbers in Texture::id and RenderTarget::id.
class Renderer {
public:
    explicit Renderer(DrawRules::Shaders shaders);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Compiles every program now (they are made when first used otherwise). Throws nyan::Error if one does not.
    void compileAll();
    // One more of them, ahead of its first use: once in a frame, until it says false. (Kanon.exe makes all its programs along
    // with the device, 0x140264b60 with the calls behind 0x140265f51 to 0x14026b56e; on a phone that would hold up the start.)
    // The driver is asked for the result in the frame after, so that it can work beside the game. One that fails is left to
    // its first use.
    bool compileNext();

    // -- pictures. `format` as in Texture::format: kFormatColor is R, G, B, A; every other is one byte a pixel, seen by the
    //    programs as an alpha with black. Rows top first. pixels = nullptr: all 0.
    void createPicture(uint32_t id, int width, int height, int8_t format, const uint8_t* pixels);
    void updatePicture(uint32_t id, int x, int y, int width, int height, const uint8_t* pixels, int pitch = 0);  // pitch in bytes, 0 = tight
    // A movie frame into a colour picture of its size: every pixel becomes Y, U, V, 0, two by two pixels sharing U and V
    // (Kanon.exe 0x1402aa480, CARTAGRA.exe 0x14030ef60). To be drawn with kModeYuv.
    void updateYuv(uint32_t id, const YuvPicture& picture);
    void destroyPicture(uint32_t id);
    // False once the context all of this lived in is gone (Android may take it while the app is in the background): the
    // context that is current now knows nothing of it. Then forget(), and a new Renderer.
    bool alive() const { return glIsBuffer(quadIndices_) == GL_TRUE; }
    // Nothing is given back at the end: the numbers may be another context's by now.
    void forget() { forgotten_ = true; }

    bool hasPicture(uint32_t id) const { return pictures_.count(id) != 0; }
    size_t pictureBytes() const { return bytes_; }  // what the pictures and targets take, without the depth buffers

    // -- targets
    void setBackBuffer(int width, int height);  // target 0
    void createTarget(const RenderTarget& target);
    void destroyTarget(const RenderTarget& target);

    void run(const DrawPass& pass);
    void run(const std::vector<DrawPass>& passes) {
        for (const DrawPass& pass : passes) run(pass);
    }

    // The back buffer onto a window's framebuffer, fitted with black bars (letterbox()).
    void present(GLuint framebuffer, int windowWidth, int windowHeight, int menuHeight = 0);
    // A target's pixels, R G B A, top row first (toDib24 makes the bitmap rows of a save thumbnail of them).
    std::vector<uint8_t> read(uint32_t target);

private:
    struct Picture {
        GLuint texture = 0;
        int width = 0, height = 0;
        int8_t format = 0;
    };
    struct Target {
        GLuint framebuffer = 0;
        uint32_t picture = 0;  // its colours: a key of pictures_
        int width = 0, height = 0;
    };
    // A vertex with everything a program can ask for, as floats: what lines are turned into.
    struct WideVertex {
        float position[3], uv0[2], uv1[2], color[3][4];
    };

    GLuint program(int pair);
    GLuint makeProgram(VertexProgram vertex, bool is3D, PixelProgram pixel);
    GLuint keepProgram(uint32_t key, GLuint program);
    void setConstants(const Matrices& matrices, const DrawPass& pass);
    void setBlend(Blend blend);
    void setDepth(Depth depth);
    void bindTextures(const std::array<uint32_t, 3>& ids, uint32_t except, int sampler);
    void setLayout(VertexProgram program, size_t offset);
    void drawLines(const DrawCommand& command, const DrawPass& pass);
    static WideVertex wideVertex(VertexProgram program, const uint8_t* bytes);
    static void appendLine(const WideVertex& a, const WideVertex& b, std::vector<WideVertex>& out);
    void clearPicture(GLuint texture);
    void makeTarget(uint32_t number, uint32_t picture, int width, int height);
    void dropTarget(uint32_t number);

    DrawRules::Shaders shaders_;
    std::unordered_map<uint32_t, Picture> pictures_;
    std::unordered_map<uint32_t, Target> targets_;
    std::unordered_map<uint32_t, GLuint> programs_;  // by vertex program, 3D and pixel program
    int nextPair_ = 0;         // compileNext()
    GLuint begun_ = 0;         // given to the driver by it and not asked about yet; under this key
    uint32_t begunKey_ = 0;
    size_t bytes_ = 0;
    bool forgotten_ = false;
    GLint maxTexture_ = 0;

    GLuint constants_ = 0, light_ = 0, vertices_ = 0, wideVertices_ = 0, quadIndices_ = 0;
    std::array<GLuint, kVertexPrograms> layouts_{};  // vertex arrays, one for each VertexProgram
    GLuint wideLayout_ = 0;
    std::array<GLuint, 4> samplers_{};  // bit 0 linear, bit 1 wrap
    GLuint nothing_ = 0;                // 1 x 1, all 0: what an unbound slot gives

    // updateYuv
    GLuint yuvProgram_ = 0, yuvFramebuffer_ = 0, yuvLayout_ = 0;
    std::array<GLuint, 3> yuvPlanes_{};
    int yuvWidth_ = 0, yuvHeight_ = 0;

    // A pass clears the depths it uses and nobody reads them after it, so targets of one size share them.
    struct DepthBuffer {
        GLuint buffer = 0;
        int users = 0;
    };
    std::map<std::pair<int, int>, DepthBuffer> depths_;  // by width and height
    GLuint clearFramebuffer_ = 0;

    static constexpr uint32_t kBackBufferPicture = 0xffffffff;
};

}  // namespace nyan::luca
