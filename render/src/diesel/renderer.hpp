#pragma once

#include <array>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <set>
#include <unordered_map>
#include <string>
#include <vector>

#include "nyan/common/bytes.hpp"
#include "nyan/diesel/draw_item.hpp"
#include "nyan/diesel/movie_frames.hpp"
#include "nyan/render/gl.hpp"

namespace nyan::render::dieselr {

// A corner as the sprite program takes it.
struct Vertex {
    float x, y, w;  // game-screen pixels (y down) and the projective w
    float u, v;
    float r, g, b, a;
};

// A uniform of one program, handed to GL only when its value changes (the program keeps it): most
// items of a frame share nearly all of theirs. The program must be the one in use.
class Uniform {
public:
    Uniform() = default;
    Uniform(GLuint program, const char* name) : loc_(glGetUniformLocation(program, name)) {}
    void set(int v) {
        if (known_ && i_ == v) return;
        known_ = true;
        i_ = v;
        glUniform1i(loc_, v);
    }
    void set(float v) {
        if (same(v, 0.0f)) return;
        glUniform1f(loc_, v);
    }
    void set(float x, float y) {
        if (same(x, y)) return;
        glUniform2f(loc_, x, y);
    }

private:
    bool same(float x, float y) {
        const std::array<float, 2> v{x, y};
        if (known_ && std::memcmp(&f_, &v, sizeof v) == 0) return true;
        known_ = true;
        f_ = v;
        return false;
    }
    GLint loc_ = -1;
    bool known_ = false;
    int i_ = 0;
    std::array<float, 2> f_{};
};

// Draws a Diesel frame (the host's DrawItems, in order) on OpenGL ES 3: into a back buffer of the
// game screen's size, then the back buffer onto the window, letterboxed. Needs a current GL context.
class Renderer {
public:
    using ReadFile = std::function<std::optional<Bytes>(const std::string&)>;
    using OpenFile = diesel::MovieFrames::OpenFile;
    using Log = std::function<void(const std::string&)>;

    // `open` streams movie files (null: movies are not drawn).
    Renderer(int screenW, int screenH, ReadFile read, Log log, OpenFile open = nullptr);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    void draw(const std::vector<diesel::DrawItem>& items);
    // With the frame's render targets and masks (ScriptHost::renderTargets()).
    void draw(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets);
    // Smooth motion (presentation only): draws, into a display buffer of its own, the frame draw()
    // last drew or take() took (`from`, with its `targets`) moved `f` (0 .. 1) of the way towards `to`, the host's
    // preview of the next frame (nyan/diesel/between.hpp: what moves, and what stays as in `from`;
    // an item only in `to` is not drawn). Render targets and masks in which something moved are drawn
    // again into copies of their own where that can be done (targetsToRedraw), and live screen captures
    // are taken again, from this picture, into copies too; the last frame's copy, kept pictures and the
    // readbacks stay draw()'s: nothing draw() keeps is written. Where nothing moves at all, the
    // picture is draw()'s and nothing is drawn. present() shows this picture until the next draw().
    void drawBetween(const std::vector<diesel::DrawItem>& from, const std::vector<diesel::RenderTarget>& targets,
                     const std::vector<diesel::DrawItem>& to, float f);
    // A display refresh that draws nothing new (smooth motion between two frames): the idle counts
    // that draw() keeps (textures, movies) go on per refresh as they did when every refresh drew.
    void tick();
    // Smooth motion: the next frame, for a refresh that shows drawBetween's picture of it. All that
    // draw() does but the drawing: the frame's own picture is drawn later, from a copy of the lists,
    // when something turns out to need it (a readback, the next frame's copy of the last one, a target
    // the next frame does not draw again, a screen capture it takes and the next frame shows without
    // taking it anew, present() after showDrawn()), and never when nothing does. A frame that keeps the
    // last one's picture, or one from a save, is drawn at once.
    void take(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets);
    // What the renderer did since it was made (tests and measuring).
    struct Counts {
        uint64_t frames = 0;    // whole frames drawn (not the pictures between them)
        uint64_t batches = 0;   // the sprite program's draw calls
        uint64_t quads = 0;     // and the quads in them
        uint64_t filtered = 0;  // filter chains run
        uint64_t targets = 0;   // render targets and masks drawn
    };
    const Counts& counts() const { return counts_; }
    // present() shows draw()'s picture again (after drawBetween's).
    void showDrawn() { showDisplay_ = false; }
    // The back buffer scaled to fit `width` x `height` of framebuffer `target`, black around it.
    void present(int width, int height, GLuint target);
    // Where the back buffer lands in a `width` x `height` framebuffer: x, y, w, h (y from the top).
    std::array<float, 4> viewport(int width, int height) const;
    // A screen capture's picture (DrawItem::screen; one never drawn, or 0: the last frame) scaled
    // to width x height, RGBA rows from the top (SQSprite.saveImage, serialize).
    bool readScreen(uint32_t screen, int width, int height, std::vector<uint8_t>& rgba);
    // A render target's picture as last drawn (RenderTarget::id), scaled the same way.
    bool readTarget(uint32_t target, int width, int height, std::vector<uint8_t>& rgba);
    // Textures kept while unused for this many draws are released.
    static constexpr int kTextureIdleDraws = 600;

private:
    struct Texture {
        GLuint tex = 0;
        int w = 0, h = 0;
        uint64_t lastUsed = 0;
        bool failed = false;
        bool opaque = false;  // every pixel of it (told for files)
    };
    // A picture file's texture (`rect`: only that part of it, createSubresource's), loaded once.
    Texture* texture(const std::string& path, const std::array<int, 4>* rect = nullptr);
    Texture* lastTexture_ = nullptr;  // the one last asked for, and by what
    std::string lastTexturePath_;
    bool lastTextureWhole_ = true;
    std::array<int, 4> lastTextureRect_{};
    // A texture made in memory (loadTextTexture's), uploaded once and kept while drawn.
    Texture* pictureTexture(const std::shared_ptr<const diesel::Image>& picture);
    // A movie's texture, its picture uploaded when it changed (keyed by the movie's id).
    struct MovieTexture {
        GLuint tex = 0;
        int w = 0, h = 0;
        uint64_t serial = 0, lastUsed = 0;
    };
    MovieTexture* movieTexture(const diesel::DrawItem& d);
    std::unique_ptr<diesel::MovieFrames> movies_;
    std::map<uint32_t, MovieTexture> movieTextures_;
    // Glyphs share an atlas (R8), packed in shelves; when it fills it starts again.
    struct GlyphSlot {
        std::shared_ptr<const diesel::GlyphImage> glyph;  // kept alive while it has a slot
        int x = 0, y = 0;
    };
    static void glyphUv(const GlyphSlot& slot, float uv[4]);
    const GlyphSlot* glyphSlot(const std::shared_ptr<const diesel::GlyphImage>& g);
    static constexpr int kAtlasSize = 2048;
    GLuint atlas_ = 0;
    int atlasX_ = 1, atlasY_ = 1, atlasRow_ = 0;
    std::unordered_map<const diesel::GlyphImage*, GlyphSlot> glyphSlots_;
    void setBlend(int mode);
    // Modes 6 .. 20 read the picture so far.
    static bool readsTarget(int mode) { return mode >= 6 && mode <= 20; }
    void copyDestination(const diesel::DrawItem& d);
    GLuint dstTex_ = 0;
    int dstW_ = 0, dstH_ = 0;
    // Everything the sprite program's quads can differ in but their corners: consecutive quads with
    // the same go to GL in one draw call (which blends them in their order, as single calls do).
    struct SpriteState {
        GLuint tex = 0, sampler = 0;  // unit 0 (tex 0: a primitive)
        bool textured = false, glyph = false;
        int mode = 1;
        GLuint rule = 0;  // a transition's (0: none)
        float transNow = 0.0f, transRate = 0.0f;
        GLuint dither = 0;  // the pattern (0: no dither)
        std::array<float, 4> ditherSizeOffset{};
        GLuint displacement = 0;
        std::array<float, 2> displaceScale{};
        GLuint mask = 0;
        bool maskInverse = false;
        bool operator==(const SpriteState&) const = default;
    };
    // The item's transition, dither, mask and displacement map (which takes the linear sampler).
    void itemState(const diesel::DrawItem& d, SpriteState& s, bool displace);
    // A quad (corners: top left, top right, bottom left, bottom right) for the next draw call.
    void addQuad(const SpriteState& s, const Vertex (&v)[4]);
    // Draws the quads that wait. Before anything else draws, and before anything they read changes.
    void flushQuads();
    void applyState(const SpriteState& s);
    std::vector<Vertex> batch_;
    SpriteState batchState_;
    // Vertices into the stream buffer (vbo_, bound): the first one's place in it. The buffer is
    // written on without waiting and made anew when it is full.
    GLint stream(const Vertex* v, size_t count);
    void drawQuads(const Vertex* v, size_t quads);
    static constexpr size_t kStreamQuads = 8192;
    size_t streamAt_ = kStreamQuads * 4;
    GLuint quadIndices_ = 0;  // each quad's two triangles, as a strip's
    // A glyph whose batch runs texture filters (sweet pool's text colour filters): its coverage as
    // an RGBA texture (white, the alpha the coverage, a transparent texel round it), filtered
    // (applyFilter); `uv` gets the glyph's part of it. Leaves the frame's
    // framebuffer bound. 0 if the glyph has no pixels.
    GLuint filteredGlyph(const diesel::DrawItem& d, float uv[4]);
    GLuint glyphFilterTex_ = 0;
    std::vector<uint8_t> glyphFilterPixels_;
    // The item's dither pattern (its own, or the default one) and its size: 0 if it has none.
    GLuint ditherPattern(const diesel::DrawItem& d, std::array<float, 4>& sizeOffset);
    struct DitherUniforms {
        Uniform on, size, offset;
    };
    static constexpr int kDitherUnit = 6;
    void bindDither(GLuint pattern, const std::array<float, 4>& sizeOffset, DitherUniforms& u);
    static constexpr int kDisplacementUnit = 5;
    void drawShadow(const diesel::DrawItem& d);
    GLuint drawShadowGlyphs(const diesel::DrawItem& d);
    void beginShadows();
    // The part of a target of w x h that a shadow's glyphs lie in; false if it is laid over all of it.
    static bool shadowPart(const diesel::DrawItem& d, int w, int h, std::array<int, 4>& part);
    // Draws the shadows of a target's list that lie apart from each other, before its pass.
    void shadowsAhead(const std::vector<const diesel::DrawItem*>& list, int w, int h);
    std::map<const diesel::DrawItem*, GLuint> shadowsReady_;  // in the buffer now, with their samplers
    GLuint shadowTex_ = 0, shadowFbo_ = 0;
    int shadowW_ = 0, shadowH_ = 0;  // the shadow buffer's size: the largest target a shadow was drawn on
    void releaseIdle();
    // The material's texture filters (DrawItem::filter) on a texture `w` x `h`: the filtered picture,
    // or `src` when none runs. `fixed`: `src` is a picture that never changes (a file's or one made in
    // memory; not a movie, capture or target), so the same filters on it need not run again while the
    // result is kept. `part` (x0, y0, x1, y1): the texels the item can show (shownPart); the filters
    // draw no more than those and what the later ones need for them. Leaves the frame's program, framebuffer, viewport and blending as they
    // were.
    using Part = std::array<int, 4>;
    GLuint applyFilter(GLuint src, int w, int h, const diesel::TextureFilter& f, bool fixed, Part part);
    // The texels of a texture w x h that the item's quad can show in the part `seen` of its target, those
    // its sampling reaches included (all of them where that is not simply told).
    static Part shownPart(const diesel::DrawItem& d, int w, int h, const Part& seen);
    // Runs the filters of the frame's fixed pictures before its passes begin: run in the middle of one,
    // each makes a tile-based GPU store the target and load it again.
    void filterAhead(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets);
    // Whether the item's quad lies wholly beside a target of w x h (it draws nothing there).
    static bool offTarget(const diesel::DrawItem& d, int w, int h);
    // An item's file or memory picture (Kind::Texture).
    Texture* itemTexture(const diesel::DrawItem& d);
    // A uniform's location in a filter's or the models' program, asked for once.
    GLint location(GLuint program, const char* name);
    std::map<GLuint, std::map<std::string, GLint, std::less<>>> locations_;
    GLuint progRipple_ = 0, progRaster_ = 0, progLens_ = 0, progBlur_ = 0;
    GLuint progColor_ = 0, progGauss_ = 0, progDown_ = 0, progCommit_ = 0;
    struct Surface {
        GLuint tex = 0, fbo = 0;
        int w = 0, h = 0;
        size_t bytes() const { return static_cast<size_t>(w) * static_cast<size_t>(h) * 4; }
    };
    static void makeSurface(Surface& s, int w, int h);
    static void dropSurface(Surface& s);
    // A filter chain's result, in a texture of its own: what was filtered and how.
    struct Filtered {
        Surface out;
        GLuint src = 0;  // 0: a source that changes, never used again
        diesel::TextureFilter filter;
        Part part{};
        uint64_t pass = 0, lastUsed = 0;
    };
    std::vector<Filtered> filtered_;  // the longest unused first
    // The buffers between a chain's passes, by the texture's size: two, and shading's (the full-size
    // commit when another filter follows it; two of each smaller copy).
    struct FilterBuffers {
        Surface pass[2];
        Surface shadeFull, shadeA[4], shadeB[4];
        uint64_t lastUsed = 0;
        size_t bytes() const;
    };
    std::map<std::pair<int, int>, FilterBuffers> filterBuffers_;
    static void dropBuffers(FilterBuffers& b);
    // Fitted: what the kept results and the buffers may take (a 1920 x 1080 picture is 8 MB), and the
    // draws after which an unused one goes. (Far less than kTextureIdleDraws: a kept result names its
    // source by its texture, which must still be the same one.)
    static constexpr size_t kFilteredBytes = 64u << 20, kFilterBufferBytes = 48u << 20;
    static constexpr int kFilterIdleDraws = 120;
    uint64_t pass_ = 0;  // pictures drawn, of either kind
    // Shading on `src`, into `out` (or its own full-size buffer when that is null); `next`: the pass
    // buffer the next pass draws into, moved on as it uses them.
    // Only `part` of the result is drawn.
    GLuint shade(GLuint src, int w, int h, const diesel::TextureFilter& f, FilterBuffers& b, int& next, const Surface* out,
                 const Part& part);
    struct ShadeParts {
        Part out, across, source;  // the result and the blur down, the blur across, what is read of the picture
        std::array<Part, 4> level, levelAcross, levelDown;  // each copy blurred down, across, and as made
    };
    static ShadeParts shadeParts(int w, int h, const diesel::TextureFilter& f, const Part& out);
    GLuint filterVao_ = 0;
    // Render targets and masks: their textures, kept by id while they are named.
    struct TargetTexture {
        GLuint tex = 0, fbo = 0;
        int w = 0, h = 0;
        uint64_t lastUsed = 0;
        Part ink{};  // outside this part its alpha is 0
        // What was drawn in it, where that can be told: the same again need not be.
        struct Made {
            std::array<float, 4> clearColor{};
            std::vector<diesel::DrawItem> items;
            std::vector<uint64_t> reads;  // the serials of the targets they read
        };
        std::optional<Made> made;
        uint64_t serial = 0;  // new each time it is drawn
    };
    uint64_t serials_ = 0;
    bool madeAlready(TargetTexture& tt, const diesel::RenderTarget& t, const std::vector<const diesel::DrawItem*>& list);
    std::map<uint32_t, TargetTexture> targets_;
    // An item is drawn into the target: its part grows by the item's.
    static void addInk(TargetTexture& t, const diesel::DrawItem& d);
    // The part of the current target in which a textured item's mask lets anything of it show.
    Part maskedPart(const diesel::DrawItem& d) const;
    // Reads a framebuffer of sw x sh (rows from the bottom) and stretches it to width x height.
    bool readFramebuffer(GLuint fbo, int sw, int sh, int width, int height, std::vector<uint8_t>& rgba);
    // Screen captures (createScreen): each sprite's picture of the screen, taken when the screen's
    // pass reaches it while it captures (or put there from a save).
    struct ScreenTexture {
        GLuint tex = 0;
        uint64_t lastUsed = 0;
        bool taken = false;  // holds a capture or a loaded picture
        const diesel::ScreenPicture* picture = nullptr;  // the loaded one it shows
    };
    std::map<uint32_t, ScreenTexture> screens_;
    void captureScreens(const std::vector<diesel::DrawItem>& items);
    ScreenTexture& screenTexture(const diesel::DrawItem& d);
    void captureNow(const diesel::DrawItem& d, GLuint current);
    TargetTexture* targetTexture(const diesel::RenderTarget& t);
    void bindTarget(GLuint fbo, int w, int h);
    void drawList(const std::vector<const diesel::DrawItem*>& list);
    size_t covered(const std::vector<const diesel::DrawItem*>& list);
    void usePictures(const diesel::DrawItem& d);
    void drawParticles(const diesel::DrawItem& d);
    // Tokyo Necro's 3D (DrawItem::Kind::Model): the meshes with a depth buffer on the current
    // target (cleared at its first model of the frame), lit and fogged as the batch says.
    void drawModel(const diesel::DrawItem& d);
    struct MeshBuffers {
        GLuint vao = 0, vbo = 0, ibo = 0;
        std::shared_ptr<const diesel::ModelFile> file;  // keeps the key's pointer its own
        GLuint extraVbo = 0;  // vertex colour, tangent, binormal (model_shading.cpp)
        uint64_t lastUsed = 0;
        bool morphed = false;  // the buffer holds a draw's morphed vertices, not the file's
    };
    // The mesh's vertices (pos, normal, uv) with a draw's morphed positions / normals if it has them.
    static std::vector<float> modelVertices(const diesel::ModelMesh& m, const diesel::ModelMeshDraw* morph);
    MeshBuffers* meshBuffers(const std::shared_ptr<const diesel::ModelFile>& file, uint32_t mesh);
    std::map<std::pair<const diesel::ModelFile*, uint32_t>, MeshBuffers> meshBuffers_;
    struct DepthBuffer {
        GLuint rb = 0;
        int w = 0, h = 0;
        uint64_t cleared = 0;  // the frame it was last cleared in
    };
    std::map<GLuint, DepthBuffer> depthBuffers_;  // by framebuffer
    // Mware's scene effect for the models (model_shading.cpp): the second vertex buffer (attributes
    // 3 .. 5, while the mesh's vertex array is bound), the samplers' units, the scene's and a
    // subset's parameters with its textures, blend, cull and depth writes.
    static GLuint uploadModelExtras(const diesel::ModelMesh& m);
    void initModelSamplers();
    void setModelScene(const diesel::ModelBatch& b);
    void setModelSubset(const diesel::ModelSubsetDraw& s, const diesel::ModelBatch& b);
    uint64_t modelFrame_ = 0;
    GLuint progModel_ = 0;
    GLuint progParticle_ = 0, particleVao_ = 0, particleVbo_ = 0;
    Uniform uParticleCalc_, uParticleGroup_;
    GLuint currentFbo_ = 0;
    int currentW_ = 0, currentH_ = 0;

    int screenW_, screenH_;
    ReadFile read_;
    Log log_;
    GLuint prog_ = 0, progPresent_ = 0;
    Uniform uSize_, uMode_, uTextured_, uGlyph_;
    Uniform uTransition_, uTransNow_, uTransRate_, uMasked_, uMaskInverse_;
    GLuint vao_ = 0, vbo_ = 0;
    GLuint samplerNearest_ = 0, samplerLinear_ = 0, samplerRepeat_ = 0, samplerRepeatNearest_ = 0, samplerDither_ = 0;
    GLuint ditherDefault_ = 0;
    DitherUniforms spriteDither_, particleDither_;
    Uniform uDisplaced_, uDisplaceScale_;
    GLuint backTex_ = 0, backFbo_ = 0;
    std::map<std::string, Texture> textures_;
    struct PictureTexture {
        Texture t;
        std::shared_ptr<const diesel::Image> picture;  // held so the key stays its own
    };
    std::map<const diesel::Image*, PictureTexture> pictures_;
    std::set<int> unsupportedModes_;
    uint64_t draws_ = 0;
    // Smooth motion: inside drawBetween's pass (nothing draw() keeps is written), and whether
    // present() shows its picture; the display buffer, the targets' and the live captures' display
    // copies (swapped with draw()'s for the pass), and which of each the pass draws and takes.
    bool display_ = false;
    bool showDisplay_ = false;
    GLuint displayTex_ = 0, displayFbo_ = 0;
    std::map<uint32_t, TargetTexture> displayTargets_;
    std::map<uint32_t, ScreenTexture> displayScreens_;
    std::set<uint32_t> redraw_, retake_;
    // The frame take() took and has not drawn.
    struct Waiting {
        bool on = false;
        std::vector<diesel::DrawItem> items;
        std::vector<diesel::RenderTarget> targets;
    } waiting_;
    bool late_ = false;  // draw() is drawing it now
    // Targets a frame did not draw, as nothing visible showed them: what it would have drawn in them.
    Waiting putOff_;
    bool settling_ = false;  // draw() is drawing them now, and nothing else
    std::set<uint32_t> putOff(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets);
    // Draws them, if there are any; for a new frame, only when it does not draw each of them anew.
    void settleTargets();
    void settleTargets(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets);
    // Whether nothing but its own picture comes of a frame, so that it can wait.
    bool canWait(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets) const;
    // Draws the waiting frame, if there is one.
    void drawWaiting();
    // A new frame comes: the waiting one is drawn if the new one builds on it, else forgotten.
    void leaveWaiting(const std::vector<diesel::DrawItem>& items, const std::vector<diesel::RenderTarget>& targets);
    Counts counts_;
};

}  // namespace nyan::render::dieselr
