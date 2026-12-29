#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nyan/ig/draw.hpp"
#include "nyan/ig/game_files.hpp"
#include "nyan/ig/smooth.hpp"
#include "nyan/render/gl.hpp"

namespace nyan::render::igr {

// The frame's size (SetFrameSize(1280, 720), FLOWERS.exe 0x401c21) and the client size the window is made with.
constexpr int kFrameW = 1280;
constexpr int kFrameH = 720;

// Where the 1280 x 720 frame lands in a window of `width` x `height` pixels (y down from the top): Himorogi's
// mapped rect for an enlarge mode (H:FUN_100041d0's full-screen branch, private notes
// innocentgrey-trace/draw-himorogi.md 6.2); 1, fitted, is the exes' SetEnlargeMode(1).
struct MappedRect {
    int left = 0, top = 0, width = kFrameW, height = kFrameH;
};
MappedRect mappedRect(int width, int height, int enlargeMode = 1);

// What Movie.dll's layer texture holds (private notes innocentgrey-trace/movie.md 2, 6): MovieOut (movie_out.hpp)
// fills it as the movie's graph would, the renderer uploads it whenever `version` changes.
struct MovieTexture {
    // SetImage built a graph: the layer is a desktop-format (X8R8G8B8, so opaque) texture of the picture's size
    // rounded up to powers of two. false: the layer kept its 32 x 32 A8R8G8B8 texture, which sub-state 0's
    // FillRect 0 made transparent (movie.md 10.2): nothing is seen.
    bool graph = false;
    int width = 0, height = 0;  // the layer's image size: the decoder's picture (VIDEOINFOHEADER biWidth, |biHeight|)
    // The last picture DoRenderSample copied: width * height RGBA, top row first, alpha 255. Empty: none since the
    // FillRect 0 (the whole texture opaque black).
    std::vector<uint8_t> rgba;
    uint64_t version = 0;  // changes whenever the texture's contents do
};

// Runs Innocent Grey's frame (nyan::ig::Frame) on OpenGL ES 3 as Himorogi and D3D9Layer run it on Direct3D 9
// (draw-himorogi.md 0, 5, 6, 7; draw-layer.md 8): a 1280 x 720 back buffer cleared to opaque black, every
// DrawLayer* call as one textured quad in call order, the transition snapshot over it, the frame-end captures;
// then the back buffer onto the window, fitted (enlarge mode 1). Needs a current GL context.
class Renderer {
public:
    // `files`: where Image sources are read (GameFiles::open, as OpenStream mode 1); `budgetBytes`: how much
    // picture texture memory is kept before the least recently drawn pictures are let go.
    Renderer(const ig::GameFiles& files, size_t budgetBytes);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void setLog(std::function<void(const std::string&)> log) { log_ = std::move(log); }
    // Nyanroid's read-ahead (nothing drawn changes): `path`'s picture read and decoded on a worker thread, so that
    // its first draw only uploads it. Pictures the archives do not hold are left to their draw.
    void prefetch(const std::string& path);
    // Smooth motion's draws of the next frame: whether its pictures are on the GPU, asking for those that are not (no
    // draw between two frames waits for one).
    bool ready(const std::vector<ig::DrawOp>& ops);
    // One of the pictures read ahead onto the GPU, if there is one decoded: a refresh with time to spare takes it, so
    // that a new scene's frame has none left to upload.
    void uploadAhead();
    // The time execute() spent reading, decoding and uploading pictures since the last call (ms), and how many.
    std::pair<double, int> takeLoadTime();
    // Where Movie sources take their texels (null: a movie layer draws nothing). Read on the thread that draws.
    void setMovie(const MovieTexture* movie) { movie_ = movie; }

    // Builds frame `serial` (the game's frame count) in the back buffer. The frame-end work (the transition
    // snapshot taken or let go, GetFrameImage's capture) runs once per serial; drawing the same serial again
    // only redraws it.
    void execute(const ig::Frame& frame, uint64_t serial);
    // What comes before frame `serial`'s first draw, once per serial: the snapshot a transition is done with goes, and
    // the frame's pictures are on the GPU. execute() does it; smooth motion does it alone when only drawBetween draws
    // the frame.
    void prepare(const ig::Frame& frame, uint64_t serial);
    // The serial last executed (none yet: UINT64_MAX).
    uint64_t executed() const { return executed_; }
    // Smooth motion: the picture `f` of the way (0..1) from `frame`, the one last prepared, to the next one, by `plan`
    // (ig::planBetween), in a buffer of its own; presentBetween shows it as present does the back buffer. It draws
    // what the frame drew, elsewhere, and does none of the frame-end work: the back buffer, the snapshot and the
    // captures stay the frame's.
    void drawBetween(const ig::Frame& frame, const ig::BetweenPlan& plan, float f);
    void presentBetween(int width, int height, GLuint target, int enlargeMode = 1);
    // The back buffer scaled to the mapped rect of `width` x `height` of framebuffer `target` (LINEAR), black
    // around it.
    void present(int width, int height, GLuint target, int enlargeMode = 1);
    // The thumbnail contract (ig::Game::setThumbnailSource; renderer_saves.cpp, the savedata agent's): capture
    // `capture` drawn into a `width` x `height` layer from the mapped frame rect, read back as pixels; null when the
    // capture is no longer held.
    std::shared_ptr<const ig::PixelImage> thumbnail(int capture, int width, int height);

private:
    struct Texture {
        GLuint tex = 0;
        int w = 0, h = 0;  // the texture's size (powers of two except the snapshot)
        size_t bytes() const { return static_cast<size_t>(w) * static_cast<size_t>(h) * 4; }
    };
    struct Picture {
        Texture t;
        bool ok = false;      // false: the file is missing or does not decode (nothing is drawn)
        uint64_t used = 0;    // the last serial that drew it
    };
    // A text layer's texture: keyed by the bitmap it shows now; `shown` is the bitmap its texels hold (so that
    // the next version uploads only the rows that changed).
    struct TextTexture {
        Texture t;
        std::shared_ptr<const ig::TextBitmap> shown;
        uint64_t used = 0;
    };

    Picture* picture(const std::string& path);
    // The pictures `frame` draws that have no texture yet: decoded in parallel (or taken from the read-ahead) and
    // uploaded, before the frame's first draw.
    void preparePictures(const ig::Frame& frame);
    TextTexture* textTexture(const std::shared_ptr<const ig::TextBitmap>& bitmap);
    void evictPictures();
    // The movie layer's texture brought up to *movie_ (null: no graph, nothing to draw).
    Texture* movieTexture();
    // One D3D9Layer quad (L:FUN_100017d0): `tex` 0 draws `solid` (straight ARGB as floats) instead of a texel.
    void quad(GLuint tex, int texW, int texH, bool bgra, const float solid[4], int32_t dx, int32_t dy, int32_t dw,
              int32_t dh, int32_t sx, int32_t sy, int32_t sw, int32_t sh, uint8_t alpha);
    void draw(const ig::DrawOp& op);
    // The states of a frame's draws: `fbo` cleared to opaque black, the blend, the sampler (execute, drawBetween).
    void beginDraws(GLuint fbo);
    void endDraws();
    void presentTexture(GLuint tex, int width, int height, GLuint target, int enlargeMode);
    // A LayerSource::Kind::Pixels draw (renderer_saves.cpp): the picture's texture, made on first use.
    void drawPixels(const ig::DrawOp& op);
    // A copy of the back buffer as it is now into `t` at its top left (made `w` x `h` if it is not yet).
    void copyBackBuffer(Texture& t, int w, int h);
    void release(Texture& t);
    void warnOnce(const std::string& key, const std::string& message);

    const ig::GameFiles& files_;
    size_t budget_;
    std::function<void(const std::string&)> log_;
    GLuint prog_ = 0, progPresent_ = 0;
    GLint uSize_ = -1, uMode_ = -1, uSolid_ = -1, uAlpha_ = -1;
    GLuint vao_ = 0, vbo_ = 0;
    GLuint sampler_ = 0;
    GLuint backTex_ = 0, backFbo_ = 0, scratchFbo_ = 0;
    GLuint betweenTex_ = 0, betweenFbo_ = 0;  // drawBetween's (made on first use)
    const ig::Pose* pose_ = nullptr;          // the place the next quads take instead of their op's (drawBetween)
    uint64_t serial_ = 0;  // the serial being drawn
    uint64_t prepared_ = UINT64_MAX;
    uint64_t executed_ = UINT64_MAX;
    bool dropPending_ = false;
    std::unordered_map<std::string, Picture> pictures_;
    // The worker threads that read and decode pictures (renderer.cpp), made on first use.
    struct Loader;
    std::unique_ptr<Loader> loader_;
    Loader& loader();
    GLint maxTextureSize_ = 0;
    double loadMs_ = 0;
    int loads_ = 0;
    size_t pictureBytes_ = 0;
    std::unordered_map<const ig::TextBitmap*, TextTexture> texts_;
    std::vector<TextTexture> textPool_;  // texts no frame draws now, kept to be reused
    const MovieTexture* movie_ = nullptr;
    Texture movieTex_;                    // the movie layer's texture (powers of two)
    uint64_t movieVersion_ = 0;           // the MovieTexture::version movieTex_ holds
    bool movieFresh_ = false;             // movieTex_ was just made: it holds nothing yet
    Texture snapshot_;                    // Himorogi's transition snapshot (back-buffer size)
    std::map<int, Texture> captures_;     // GetFrameImage's frames, by id (the last few)
    // renderer_saves.cpp's own state (the Pixels textures, the thumbnail read-back), defined there; made there on
    // first use (a shared_ptr, so that this header needs no definition of it).
    struct SavesState;
    std::shared_ptr<SavesState> saves_;
    std::unordered_map<std::string, bool> warned_;
};

}  // namespace nyan::render::igr
