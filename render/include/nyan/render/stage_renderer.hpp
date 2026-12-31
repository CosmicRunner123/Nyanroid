#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <array>
#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <initializer_list>
#include <set>
#include <string>
#include <unordered_map>
#include <limits>
#include <vector>

#include "nyan/common/load_ahead.hpp"
#include "nyan/media/mpeg_video.hpp"
#include "nyan/cs2/anm.hpp"
#include "nyan/cs2/asset_index.hpp"
#include "nyan/cs2/emote.hpp"
#include "nyan/cs2/fes_runtime.hpp"
#include "nyan/cs2/hg_image.hpp"
#include "nyan/cs2/kx2.hpp"
#include "nyan/cs2/particle.hpp"
#include "nyan/cs2/stage.hpp"
#include "nyan/cs2/window_theme.hpp"
#include "nyan/render/gl.hpp"

namespace nyan::render {

class FontAtlas;

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

class FrameAhead;
class SideBySide;

// Draws a cs2::Stage with OpenGL ES 3.0. Must be created, used and destroyed
// on the thread that owns the GL context.
class StageRenderer {
public:
    struct Options {
        int virtualWidth = 1024;
        int virtualHeight = 576;
        uint32_t windowColor = 0xCC000C10;  // ARGB
        bool textAround = true, textRightDown = true;  // startup.xml FONT/shadow (see FontAtlas::edge); setTextShadow
        size_t textureBudgetBytes = 384u * 1024 * 1024;
        const cs2::WindowTheme* theme = nullptr;  // real window art/layout; null = generic window
        int fontFace = 0;                         // face index within a font collection
        // "User font": characters drawn as frames of an image (code point -> frame id), e.g. a heart.
        std::string userFontImage;
        std::map<uint32_t, int32_t> userFontGlyphs;
        // vram.xml layout: where a plane the script has not touched puts its surface (pos - base),
        // per plane with a default, and each image slot's shift onto its plane's surface.
        std::pair<int32_t, int32_t> planeOffset{0, 0};
        std::map<int32_t, std::pair<int32_t, int32_t>> planeOffsets;
        // Fonts scripts name (`layout font <face>` / `fontind <n> <file>`; empty: the game's own) at
        // a weight (400, 700 bold): data and face index, or empty data if the game has no such
        // font; `fakeBold` set when bold was asked of a face that is not bold.
        std::function<Bytes(const std::string& name, int32_t weight, int& face, bool& fakeBold)> fontLoader;
        // vram.xml: each plane's window in the VRAM canvas (x, y, width, height).
        std::map<int32_t, std::array<int32_t, 4>> planeVram;
        std::map<std::pair<cs2::Layer, int32_t>, std::pair<int32_t, int32_t>> imageShift;
        // The image load's resize (cs2::resizeAtLoad / cs2::imageLoad): shrinking more than 4 times by
        // fixed blocks (the 2.6.1.76 and later exes) or by spans; REBELLIONS' second resize after a
        // blur (cs2::Game::resizesAfterBlur).
        bool blockShrink = false;
        // A line break pulls no character down with one that may not start a line and does not fit
        // (2.6.1.23; see engineBreak).
        bool noBreakPullBack = false;
        bool resizeAfterBlur = false;
        // Textures named "@..." (e.g. save thumbnails) come from here: RGBA, top row first.
        std::function<bool(const std::string& name, int& w, int& h, Bytes& rgba)> externalTexture;
    };

    StageRenderer(const cs2::AssetIndex& assets, Bytes font, Options options);
    ~StageRenderer();
    StageRenderer(const StageRenderer&) = delete;
    StageRenderer& operator=(const StageRenderer&) = delete;

    // Renders a frame into framebuffer `target` (0 = the window) of size (width, height).
    // `overlay`: quads from a running FE script, drawn over the stage and under the message window.
    // `window`: the message window's own script output (art, buttons); replaces the reconstructed window art.
    // `at`: the frame, or with smooth motion a moment on the way to the next: then the story's pictures are
    // where they are at that moment, E-mote characters posed for it (cs2::EmotePlayer::ahead), the particles on
    // their way too (cs2::ParticleEffect::ahead), a wipe of an FE screen's as its quad says (FesQuad::part), the
    // window as setWindowGoesOn says, and all else (quads, text) as given.
    // Such a picture is only shown: what the renderer keeps of the frames for later (a transition's start,
    // thumbnails, a screen's wipe) is the frames' own, and settle() has to draw a frame shown by nothing
    // else before the game goes on to where that may be wanted.
    void render(const cs2::Stage& stage, cs2::Moment at, int width, int height, GLuint target = 0,
                const std::vector<cs2::FesQuad>& overlay = {}, const std::vector<cs2::FesQuad>* window = nullptr,
                const std::vector<cs2::FesQuad>* top = nullptr);
    void settle(const cs2::Stage& stage, uint64_t frame, int width, int height, const std::vector<cs2::FesQuad>& overlay,
                const std::vector<cs2::FesQuad>* window, const std::vector<cs2::FesQuad>* top);
    // Whether an FE screen was over the stage in the last picture (each frame is kept then: lastFrame_).
    bool hadOverlay() const { return hadOverlay_ || !lastOverlay_.empty(); }
    bool hadUnder() const { return hadUnder_; }  // the same for the quads under it
    // The commit (Transition::id) the last picture was of.
    uint64_t shownTransition() const { return lastTransitionId_; }
    // NVL pages: where the page's text ends (last line's top), relative to the text box; set by render().
    std::optional<std::pair<int32_t, int32_t>> novelTextEnd() const { return novelEnd_; }
    // `top`: engine screens over everything (the in-game options screen).
    // Pictures and E-mote models the story will show soon (cs2::ScenePlayer::setLoadAhead). prepare
    // has the pictures decoded, resized and blurred on threads; warm, after a picture is drawn, sends
    // a part of what is ready to the GPU. What is drawn is the same without them.
    void prepare(const std::vector<cs2::StageImage>& pictures, uint64_t frame);
    void warm(const std::vector<std::shared_ptr<const cs2::EmoteModel>>& models);
    // A full-screen movie frame (RGBA, w x h), fitted into the game's screen; `changed`: upload it.
    void renderMovie(const uint8_t* rgba, int w, int h, bool changed, int width, int height, GLuint target = 0);
    // Hide Message Window: the window and its text are not drawn.
    void setWindowHidden(bool hidden) { windowHidden_ = hidden; }
    // Default message / name text colours (the window script's `str` / `name` layout colour); 0 = white.
    // Fonts the window script chose for the message and the name (empty: the game's), and whether
    // each uses proportional spacing (`layout fontfix 0`).
    // The weight the game's text is drawn at (cs2::Game::textWeight: 700 with the config's
    // `fontweight`), for every font.
    void setTextWeight(int32_t weight) { textWeight_ = weight; }
    // The text edge (see FontAtlas::edge) as the config has it (cs2::Game::textAround /
    // textRightDown: `fshadow 0` / `fshadow 1`, from startup.xml FONT/shadow).
    void setTextShadow(bool around, bool rightdown) {
        textAround_ = around;
        textRightDown_ = rightdown;
    }
    void setTextFonts(std::string text, bool textProportional, std::string name, bool nameProportional) {
        textFont_ = std::move(text);
        nameFont_ = std::move(name);
        textProportional_ = textProportional;
        nameProportional_ = nameProportional;
    }
    // The `effspd` setting (0-4): Task_Eff_Raster advances its wave x1, 1.5, 2, 3 or 4 per frame.
    // The first window-face E-mote bank (ScenePlayer::Layout::mplFaceFrom).
    void setMplFaceFrom(int32_t n) { mplFaceFrom_ = n; }
    // Whether the message window is shown: the face banks (from mplFaceFrom) show only then.
    void setFacesShown(bool on) { facesShown_ = on; }
    void setEffectSpeed(int32_t level) {
        static constexpr float kSpeed[5] = {1.0f, 1.5f, 2.0f, 3.0f, 4.0f};
        effectSpeed_ = kSpeed[std::clamp(level, 0, 4)];
    }
    // The window script's live text layout, overriding the theme's static one where set.
    void setTextLayout(const cs2::FesInstance::StringLayout& l) { liveLayout_ = l; }
    // The speaker's name as the window script wrote it (nullopt: the scene's name).
    // `align` as FesInstance::objectAlign has it (0 left, 1 right, 2 centred in the name box).
    void setWindowName(std::optional<std::string> name, int align = 0) {
        scriptName_ = std::move(name);
        scriptNameAlign_ = align;
    }
    // The window script's sub-language text object (`strsub`): layout and font.
    void setSubText(const cs2::FesInstance::StringLayout& l, std::string font, bool proportional) {
        subLayout_ = l;
        subFont_ = std::move(font);
        subProportional_ = proportional;
    }
    void setTextColors(uint32_t text, uint32_t name, uint32_t textEdge = 0, uint32_t nameEdge = 0, uint32_t textRuby = 0) {
        textColor_ = text;
        nameColor_ = name;
        textEdge_ = textEdge;
        nameEdge_ = nameEdge;
        rubyColor_ = textRuby;
    }

    // Converts window pixel coordinates to virtual-screen coordinates (last rendered layout).
    void toVirtual(float wx, float wy, float& vx, float& vy) const;
    // Index of the choice button at virtual coordinates, or -1.
    int choiceAt(const cs2::Stage& stage, float vx, float vy) const;
    void setHoveredChoice(int index) { hovered_ = index; }
    // The game draws its own choice screen: our stand-in choice buttons stay hidden.
    void setChoicesHidden(bool hidden) { choicesHidden_ = hidden; }
    // Screens drawn among the window script's quads by priority (the choice screen and the scripts
    // beside the window, WindowScript::drawSide: the engine's one depth list of FE planes); without
    // the window's script drawn, over the window and the overlay, under `top`.
    void setDepthQuads(std::vector<cs2::FesQuad> quads) { depthQuads_ = std::move(quads); }
    // The quads of one priority band of the window (layer in (above, upTo]), the window's and a
    // screen's beside it merged by priority, the window's first on a tie.
    static std::vector<cs2::FesQuad> windowBand(const std::vector<cs2::FesQuad>& window,
                                                const std::vector<cs2::FesQuad>& depth, int32_t above, int32_t upTo);
    // Where the faces, the name and the text go among the window script's quads, by priority
    // (Nekopara's quick-save card, 61000, over the text, 60300; Hatsumira's name string, 60300, over
    // its face plane, 60100; Amakano 2's face plane, 59000, over its text and name, 58000).
    void setWindowOrder(const cs2::WindowOrder& order) { windowOrder_ = order; }
    // Black over the whole game frame, 0..1 (the fade around a load).
    void setScreenFade(float a) { screenFade_ = a; }
    // FE screens that stay up under the story (the menu Nekopara's movie player leaves open while
    // its scenes run), drawn among its planes by their `layer`. The engine has one list of planes,
    // its FE screens' and the story's, sorted by depth (a lower one is under; equal ones keep their
    // order: Nekopara's cs2.exe 0x67b800, 0x678ee0, 0x678f90): an FE PLANE's is its PRI (0x65cca0),
    // story plane n's 5000 + 1000 n (sscript 0x08d50b, native 88).
    void setUnderQuads(std::vector<cs2::FesQuad> quads) { underQuads_ = std::move(quads); }
    // A plane's pictures as its surface holds them (no turn, scale, colour or opacity of the
    // plane's, moved by its position), kept as the texture kBaseTexture names (a scene's `baseimg`,
    // see ScenePlayer); false when nothing of the plane is left to take.
    bool captureBase(const cs2::Stage& stage, int32_t plane, uint64_t frame);
    static constexpr const char* kBaseTexture = "@base";
    // Where the split between these and the screens over the story is made (fitted: the engine
    // has none): the top of what its screen effects take (0 to 45000), past every story plane and
    // below the window (60000).
    static constexpr int32_t kUnderStory = 45000;
    // The story (the stage, its overlays and the window) not drawn: black under the top screen
    // (an in-game menu's, Game::menuHidesStory).
    void setStoryHidden(bool on) { storyHidden_ = on; }
    // The config's messpd, for a window whose `layout frame` is -1.
    void setMessageSpeed(int32_t messpd) { messageSpeed_ = messpd; }
    // The last frame's wipe reveal has passed the end of the window's text.
    // The wipe of the message set at frame `start` has passed the end of its text.
    bool wipeDone(uint64_t start) const { return wipeDone_ && wipeDoneStart_ == start; }
    // Whether it may be through in the picture of `frame` (in doubt yes).
    bool wipeDoneBy(uint64_t start, uint64_t frame) const { return wipeDoneStart_ != start || wipeHeadAt(frame) >= wipeTotal_; }
    // Smooth motion: the message window goes on in the pictures between two frames too: its opacity, a text coming in
    // behind a wipe. Off, both keep to the frame (its script does something at the next that was not foreseen).
    void setWindowGoesOn(bool on) { windowGoesOn_ = on; }
    bool windowHidden() const { return windowHidden_; }
    // Whether the next pictures of a whole frame are kept for later (a screen's wipe, thumbnails): not one drawn once
    // more after an input, which the game, with one picture a frame, would show only with its next frame.
    void setKeepsFrame(bool on) { keepsFrame_ = on; }
    // An FE text box as drawTextBox lays it out: the lines' lengths added up (virtual pixels), the
    // length a wipe reveal runs along.
    std::optional<float> textWipeLength(const cs2::FesQuad& q);
    std::optional<int32_t> textLineCount(const cs2::FesQuad& q);
    std::optional<std::pair<float, float>> textDrawArea(const cs2::FesQuad& q);

    // The last rendered scene (stage only, no UI) scaled to w x h: RGBA, top row first.
    Bytes captureThumbnail(int w, int h);
    // One image drawn alone at the virtual screen's size, on black: ARGB, top row first (touch
    // mode's hit surfaces: sscript hides everything but the bank and captures the screen).
    std::vector<uint32_t> captureImage(const cs2::StageImage& img, uint64_t frame);

    // Off: every scene is drawn and copied and every draw takes the long shader, as without the savings
    // (DrawList, commit, run). The pictures are the same: for comparing (NYAN_CS2_PLAIN=1 starts so).
    void setSavings(bool on);
    // Scenes drawn, and those found drawn already.
    uint64_t scenesDrawn() const { return scenesDrawn_; }
    uint64_t scenesKept() const { return scenesKept_; }

    // Drops all cached textures (e.g. when the app goes to the background).
    void trimCache();

private:
    friend struct StageRendererTest;  // tests/render_tests.cpp
    int32_t mplFaceFrom_ = 10;
    bool facesShown_ = true;
    bool windowHidden_ = false;
    bool choicesHidden_ = false;
    uint32_t textColor_ = 0, nameColor_ = 0;
    uint32_t textEdge_ = 0, nameEdge_ = 0;  // outline colours; 0 = black
    uint32_t rubyColor_ = 0;                // the text's ruby colour; 0 = the text colour
    cs2::FesInstance::StringLayout liveLayout_, subLayout_;
    std::optional<std::string> scriptName_;
    int scriptNameAlign_ = 0;
    std::string subFont_;
    bool subProportional_ = false;
    float effectSpeed_ = 1.0f;  // setEffectSpeed
    struct Texture {
        GLuint id = 0;
        int width = 0, height = 0;
        int offsetX = 0, offsetY = 0, baseX = 0, baseY = 0;
        int canvasW = 0, canvasH = 0;  // the frame's full canvas (the pixels sit at offsetX/Y in it)
        std::map<uint32_t, std::pair<int, int>> attributes;  // the frame's named points (HG-3 "ats")
        size_t bytes = 0;
        std::list<std::string>::iterator lru;
    };
    struct Vertex {
        float x, y, u, v;
        float r, g, b, a;
    };
    // Mix: two textures (premultiplied) mixed by batchMix_ as straight colour and alpha.
    enum class Mode : int { Texture = 0, Solid = 1, Glyph = 2, Mix = 3 };

    const Texture* texture(const std::string& name);
    // An image file's pixels as a texture name asks for them, ready to upload.
    struct Picture {
        cs2::RgbaImage px;
        int32_t offsetX = 0, offsetY = 0, baseX = 0, baseY = 0, canvasW = 0, canvasH = 0;
        std::vector<cs2::HgAttribute> attributes;
    };
    struct PictureName;
    static Picture finishPicture(cs2::RgbaImage px, const cs2::HgFrame& f, const PictureName& name, bool blockShrink);
    std::unique_ptr<LoadAhead<Picture>> picturesAhead_;  // the story's coming pictures (prepare)
    // The pictures a frame is about to draw that nobody has made yet, decoded side by side (after a
    // load, a jump or a skip a whole scene's come at once); texture() takes them from fetched_.
    void fetch(const cs2::Stage& stage, cs2::Moment at, std::initializer_list<const std::vector<cs2::FesQuad>*> lists);
    std::map<std::string, Picture> fetched_;
    std::set<std::string> undrawn_;  // fetched once and not asked for, or not to be decoded: not fetched again
    // The texture name suffix of an image as its load leaves it ("|load=..|blur=..|mode=..").
    // `drawX` / `drawY`: the scale to draw it at (1 once resized); `none`: resized to nothing.
    std::string loadSuffix(const cs2::StageImage& img, uint64_t frame, float* drawX = nullptr, float* drawY = nullptr,
                           bool* none = nullptr) const;
    const cs2::Kx2Mesh* mesh(const std::string& name);
    // An image's parts merged into one texture (premultiplied), cached; null if they can't be.
    const Texture* partsTexture(const std::vector<std::string>& parts);
    std::unordered_map<std::string, std::optional<cs2::Kx2Mesh>> meshes_;
    // E-mote models (`mpl` banks) and their atlas textures, most recently used first; a few are kept.
    struct EmoteEntry {
        std::shared_ptr<const cs2::EmoteModel> model;  // the scene player's model (shared)
        GLuint tex = 0;
        int rows = 0;  // of the atlas sent to the texture so far (warm)
        uint64_t used = 0;  // the picture (pictures_) it was last drawn or wanted in
        cs2::EmoteModel::Pose pose;  // a crossfade's (drawEmoteFade)
    };
    std::list<EmoteEntry> emotes_;
    // A bank's pose as last drawn, kept while its inputs stay the same.
    struct BankPose {
        std::weak_ptr<const cs2::EmotePlayer> player;
        std::vector<float> inputs;
        cs2::EmoteModel::Pose pose;
        uint64_t used = 0;  // the picture (pictures_) it was last drawn in
        // The bank's values at the moment: the player's, or between two frames those on the way.
        void look(const cs2::EmotePlayer& p, cs2::Moment at);
    };
    std::list<BankPose> bankPoses_;
    BankPose& bankPose(const std::shared_ptr<cs2::EmotePlayer>& player);
    // Between frames every picture has other poses: those of the banks the last picture had are made side
    // by side before this one is drawn (each is the same made here or there).
    void poseAhead(const cs2::Stage& stage, cs2::Moment at);
    std::unique_ptr<SideBySide> posers_;
    uint64_t pictures_ = 0;  // drawn so far
    EmoteEntry* emote(const std::shared_ptr<const cs2::EmoteModel>& model);  // the whole texture there
    EmoteEntry newEmote(const std::shared_ptr<const cs2::EmoteModel>& model);  // its texture still empty
    void uploadRows(EmoteEntry& e, int rows);
    // A bank's crossfade (StageImage::emoteFadeFrom): both poses, frozen, drawn once into textures
    // over their joint bounds (bank-local units, k texels per unit).
    struct EmoteFade {
        const cs2::EmotePlayer* from = nullptr;
        uint64_t start = 0, used = 0;
        GLuint a = 0, b = 0;
        float x0 = 0, y0 = 0, w = 0, h = 0;
    };
    std::list<EmoteFade> emoteFades_;
    GLuint poseTexture(EmoteEntry& e, const cs2::EmotePlayer& player, float offX, float offY, float modelScale, float x0, float y0,
                       float k, int w, int h);
    void sweepEmoteFades(uint64_t frame);
    // The user-font image frame drawn for `cp`, or null when the font draws it.
    const Texture* userGlyph(uint32_t cp);
    bool isUserGlyph(uint32_t cp) const { return opt_.userFontGlyphs.count(cp) != 0; }
    // Draws a user-font frame filling a `cell`-pixel square whose top-left is (x, y), window pixels.
    void drawUserGlyph(const Texture& t, float x, float y, float cell, float alpha);
    void evict();

    // Batched quad drawing in the current target's pixel space.
    void begin(int targetW, int targetH);
    void quad(Mode mode, GLuint tex, const Rect& r, float u0, float v0, float u1, float v1, uint32_t argb, float alpha);
    // As quad, the opacity going linearly from `left` at the left edge to `right` at the right.
    void quadLR(Mode mode, GLuint tex, const Rect& r, float u0, float v0, float u1, float v1, uint32_t argb, float left,
                float right);
    struct Vec2 {
        float x, y;
    };
    // Arbitrary quad: corners top-left, top-right, bottom-right, bottom-left.
    void quadCorners(Mode mode, GLuint tex, const Vec2 c[4], float u0, float v0, float u1, float v1, uint32_t argb,
                     float alpha);
    // As quadCorners, each corner with its own colour and opacity (ARGB), blended across the quad.
    void quadCorners(Mode mode, GLuint tex, const Vec2 c[4], float u0, float v0, float u1, float v1,
                     const uint32_t argb[4]);
    // Plane-local -> screen transform for one frame.
    struct PlaneXform {
        float baseX = 0, baseY = 0, posX = 0, posY = 0;
        // The rotation's x and y columns (row vector times matrix): z turn and the x/y tilts.
        float m00 = 1, m01 = 0, m10 = 0, m11 = 1, scaleX = 1, scaleY = 1;
        // A tilted plane, or one with a position z, is drawn in perspective about its position: a
        // point's z (its row-vector product with the third column; posZ is the point's z going in)
        // scales its distance by cs2::planePerspective. cs2.exe: 0x5883d0 makes the vertices, and
        // 0x5828e0 puts a triangle with any z off 0 in perspective, anchored by default (`persmode`
        // 0, message 0x52; no scene sets another) at the plane's position, before the camera.
        // grisaia.exe 0x533a40, Nekopara 0x67dab0, Amakano 2 0x60e770, Cyanotype 0x582e90 the same.
        bool perspective = false;
        float m02 = 0, m12 = 0, m20 = 0, m21 = 0, m22 = 1, posZ = 0;
        float alpha = 1;
        uint32_t color = 0xFFFFFFFF;  // the plane's `color`, modulating what it draws
        bool visible = true;
        // The 2D camera after the plane (cs2::kCameraPlane): the point v goes to
        // C - P + (S (v - C)) R, C (camCX, camCY) the screen centre, P (camX, camY), S and R as
        // the camera's scale and its turn (row vector times matrix).
        bool camera = false;
        float camCX = 0, camCY = 0, camX = 0, camY = 0, camSX = 1, camSY = 1;
        float c00 = 1, c01 = 0, c10 = 0, c11 = 1;
        // Only this part of the plane's surface (plane-local) is drawn: an afterimage split
        // (cs2::AfterDraw).
        bool crop = false;
        float cropX0 = 0, cropY0 = 0, cropX1 = 0, cropY1 = 0;
        Vec2 apply(float x, float y) const;
        // The same on floats or on vectors of them.
        template <class T>
        std::pair<T, T> map(T x, T y) const;
        // 1 / w over the screen (x, y, constant) for a tilted plane: the engine's vertices carry
        // rhw = 1 / (1000 - z) (the matrix 0x57ca10 has 1 / (1000 - z) at its corner; Nekopara
        // 0x678160, Amakano 2 0x608880, Cyanotype 0x57cfc0, grisaia.exe 0x52e8c0, REBELLIONS
        // 0x52ed30 the same) in Direct3D's XYZRHW format, which maps the texture in true
        // perspective whatever tiles kc2DDivModel (0x587d50) cuts the plane into.
        std::array<float, 3> rhw() const;
    };
    // While it lives, batches are drawn with a tilted plane's 1 / w (nothing for a flat one).
    class Perspective {
    public:
        Perspective(StageRenderer& r, const PlaneXform& xf, float scale = 1, float ox = 0, float oy = 0);
        ~Perspective();
        Perspective(const Perspective&) = delete;
        Perspective& operator=(const Perspective&) = delete;

    private:
        StageRenderer& r_;
        bool on_ = false;
    };
    std::array<float, 3> rhw_{0, 0, 1};
    // A quad of the plane's surface (plane-local corners as quadCorners') through its transform,
    // then scaled and moved on the target.
    void planeQuad(Mode mode, GLuint tex, const PlaneXform& xf, const Vec2 p[4], float u0, float v0, float u1, float v1,
                   uint32_t argb, float alpha, float scale = 1, float ox = 0, float oy = 0);
    // The camera's part of a plane's transform (PlaneXform::camera).
    void cameraXform(const cs2::Stage& stage, cs2::Moment at, PlaneXform& xf) const;
    PlaneXform planeXform(const cs2::Stage& stage, int32_t plane, cs2::Moment at) const;
    void flush();
    void bindGridIndices(size_t grids);

    // A scene is first recorded, as all the GL is told to draw it: each batch with its textures, uniforms and
    // vertices, and the state set between them. One like the picture scene_ or display_ still holds is not
    // drawn again. It is the commands that are compared, not the stage, so a new field of the stage or of a
    // plane needs nothing here; these do:
    // - a uniform or texture flush() gives a batch goes in DrawOp (4-byte fields, no padding);
    // - GL state the scene's drawing sets goes through state(), never straight to GL;
    // - whatever writes a texture a scene can show (an upload, drawing into it) raises textureWrites_;
    // - whatever draws into scene_ or display_ besides drawScene and composite clears kept_.tex;
    // - drawing with targets of its own, reading GL state back or changing a texture's parameters calls
    //   direct() first. The scene is then drawn as it goes from there on, and never kept: videos,
    //   particles whose plugin sets the sampler, raster waves, mask pictures, a plane's own fade, the screens
    //   under the story.
    struct DrawOp {
        enum Kind : int32_t { Draw, Enable, Disable, ClearStencil, StencilFunc, StencilOp, ColorMask, Scissor, Blend, Compose, Composed };
        Kind kind = Draw;
        std::array<int32_t, 4> v{};  // what a state is set to
        int32_t mode = 0, premul = 0, multiply = 0, alphaTest = 0, maskChannel = 0;
        GLuint tex = 0, tex2 = 0, mask = 0;
        float mix = 0, maskBeside = 0;
        std::array<float, 4> maskRect{};
        std::array<float, 3> rhw{};
        uint32_t grids = 0, first = 0, count = 0;  // vertices: from where in the list's, how many
        int32_t particle = 0;  // a particle layer's: 1, or 2 when each quad has one colour
    };
    struct DrawList {
        std::vector<DrawOp> ops;
        std::vector<Vertex> vertices;
        GLuint tex = 0;       // the target's texture that holds its picture; 0: none does
        uint64_t writes = 0;  // textureWrites_ then
        bool same(const DrawList& o) const;
    };
    DrawList list_, kept_;  // being recorded; the last one drawn
    bool recording_ = false;
    bool savings_ = true;
    uint64_t textureWrites_ = 0, scenesDrawn_ = 0, scenesKept_ = 0;
    void run(const DrawOp& op, const Vertex* vertices);
    void state(DrawOp::Kind kind, int32_t a = 0, int32_t b = 0, int32_t c = 0, int32_t d = 0);
    void real();    // draws what is recorded and goes on without a record
    void direct();  // the same, the batch being made included
    void startScene();
    // Particles a later picture of the recorded scene hides whole are not drawn: that picture's opaque texels
    // are put into the depth buffer before them. Up to which command that is so (0: nothing of the kind).
    size_t hideParticles();

    // Only what lies in the depths [from, to); over: on top of what scene_ holds.
    void drawScene(const cs2::Stage& stage, cs2::Moment at, float from = -std::numeric_limits<float>::infinity(),
                   float to = std::numeric_limits<float>::infinity(), bool over = false);
    // An image drawn through a plane; off: its VRAM offset when shown through another plane's window.
    struct PlaneItem {
        cs2::Layer layer;
        int32_t index;
        const cs2::StageImage* img;
        float offX, offY;
    };
    // The plane's window in VRAM (x, y, width, height), if it has a known one.
    std::optional<std::array<int32_t, 4>> vramWindow(const cs2::Stage& stage, int32_t plane) const;
    void setBlendMode(uint8_t mode);
    uint8_t blendMode_ = 0;  // the mode setBlendMode last set
    // The plane's afterimage snapshots 0..steps() at a frame (cs2::AfterSnap), and a copy's transform.
    void afterSnaps(const cs2::Stage& stage, int32_t plane, cs2::Moment at, std::vector<cs2::AfterSnap>& out) const;
    static PlaneXform afterXform(const PlaneXform& like, const cs2::AfterDraw& d);
    std::vector<cs2::AfterSnap> afterSnaps_, afterWhole_, afterNext_;  // reused each frame
    void drawPlane(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items, cs2::Moment at);
    // Each plane's images (with what other planes show through its VRAM window), in depth order.
    std::map<int32_t, std::vector<PlaneItem>> planeItems(const cs2::Stage& stage) const;
    // Each plane's own images; what of them lies in plane n's window w; a plane's in depth order.
    std::map<int32_t, std::vector<PlaneItem>> ownItems(const cs2::Stage& stage) const;
    std::vector<PlaneItem> windowItems(const cs2::Stage& stage, const std::map<int32_t, std::vector<PlaneItem>>& byPlane,
                                       int32_t n, const std::array<int32_t, 4>& w) const;
    void sortByDepth(std::vector<PlaneItem>& items) const;
    void drawPlaneFade(const cs2::Stage& stage, const cs2::Transition& tr, const std::vector<PlaneItem>& items, cs2::Moment at);
    // clip: apply the plane's shape and size (off when drawing it flat into its own surface).
    // A particle layer, drawn on its own among the planes (drawScene).
    struct ParticleDraw {
        GLuint tex = 0;  // 0: nothing to draw
        uint8_t blend = 0;
        const std::vector<cs2::ParticleEffect::SamplerState>* sampler = nullptr;
        struct Quad {
            Vec2 c[4];  // on the scene, as quadCorners takes them
            uint32_t argb[4];
            float u0, v0, u1, v1;
        };
        std::vector<Quad> quads;
    };
    ParticleDraw particleDraw(const cs2::Stage& stage, const cs2::ParticleLayer& p, cs2::Moment at);
    void drawParticles(const ParticleDraw& d);
    void particleQuads(const ParticleDraw& d);
    float screens(const ParticleDraw::Quad& q) const;  // what a quad covers of the scene (at most)
    // The plane's images composed flat with its mask images applied (premultiplied, its first row at
    // v 1), and its size.
    GLuint maskedSurface(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items, cs2::Moment at,
                         float& width, float& height);
    void drawPlaneContent(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items, const PlaneXform& xf,
                          cs2::Moment at, bool clip = true);
    void drawRaster(const cs2::Stage& stage, int32_t n, const std::vector<PlaneItem>& items, const PlaneXform& xf,
                    const cs2::Kx2Mesh& grid, const cs2::Raster& wave, cs2::Moment at);
    // A mask image's texture and its screen rectangle (drawImage with `mask` set computes this
    // instead of drawing).
    struct ImageMask {
        GLuint tex = 0;
        Rect rect{};
    };
    void drawImage(const cs2::StageImage& img, cs2::Moment at, const PlaneXform& plane, float scale, float ox,
                   float oy, float shiftX = 0, float shiftY = 0, ImageMask* mask = nullptr);
    void drawEmote(const cs2::StageImage& img, EmoteEntry& e, cs2::Moment at, const PlaneXform& plane, float scale,
                   float ox, float oy, float ax, float ay, float sx, float sy, float alpha);
    // A pose's images through `toScreen` (model space -> target), with blend modes and stencils.
    // toScreen takes a coordinate pair as floats or as fours of them and gives a pair of the same.
    template <class ToScreen>
    void emitEmote(const EmoteEntry& e, const cs2::EmoteModel::Pose& pose, const ToScreen& toScreen, std::array<float, 3> tone, float alpha, bool stencils);
    void drawEmoteFade(const cs2::StageImage& img, cs2::Moment at, const PlaneXform& plane, float scale, float ox,
                       float oy, float ax, float ay, float sx, float sy, float alpha);
    void commit(const cs2::Transition& tr);
    bool mixes(const cs2::Transition& tr, uint64_t frame) const;  // whether a screen transition is on
    void composite(const cs2::Stage& stage, cs2::Moment at);
    void drawCellFlip(const cs2::Transition& tr, float t);
    void drawPageFlip(const cs2::Transition& tr, float t);
    void drawBreak(const cs2::Transition& tr, uint64_t elapsed, float part);
    void drawNovelPage(const cs2::MessageWindow& w, const cs2::WindowLayout& L, const Rect& area, const float sizes[5],
                       float lineHeight, float alpha);
    void drawUi(const cs2::Stage& stage, uint64_t frame, float part = 0);  // `part`: setWindowGoesOn
    // The window script's quads whose priority is over `above` and up to `upTo`.
    void drawWindowQuads(int32_t above, int32_t upTo);
    void drawQuads(const std::vector<cs2::FesQuad>& quads);
    std::vector<cs2::FesQuad> lastOverlay_;  // the screen drawn over the stage last frame (thumbnails)
    bool hadOverlay_ = false, windowGoesOn_ = false, keepsFrame_ = true;
    void drawTextBox(const cs2::FesQuad& q);
    void drawStringObject(const cs2::FesQuad& q);
    // drawTextBox's layout (in the box font, cur_): code points, their sizes and cell widths, lines.
    struct BoxLayout {
        std::vector<uint32_t> cps;
        std::vector<float> sizes, cells;
        struct Line {
            size_t begin, end;
            float width;
        };
        std::vector<Line> lines;
        float lineH = 0, boxW = 0;
    };
    BoxLayout layoutTextBox(const cs2::FesQuad& q);
    BoxLayout layoutPanelText(const cs2::FesQuad& q);
    // A reading over part of the box's text (`at`: where its characters were drawn).
    void drawBoxRuby(const cs2::FesQuad& q, const cs2::RubySpan& r, const std::vector<std::pair<float, float>>& at,
                     const BoxLayout& L);
    const std::vector<cs2::FesQuad>* windowQuads_ = nullptr;
    cs2::WindowOrder windowOrder_;
    void setFrameScissor();
    void drawText(const std::string& text, float x, float y, float sizeV, uint32_t argb, float alpha, size_t maxChars);
    struct LaidGlyph {
        uint32_t cp;
        float x, y;  // virtual coords of pen on baseline
        float size;  // virtual pixel size
        uint32_t color;
        float wipe = -1;  // the wipe reveal: where the glyph's left edge is along the text (-1: shown)
        float pen = 0, adv = 0;  // window pixels: the glyph's cell start and width
        uint8_t align = 0;       // its span's `\pl` / `\pc` / `\pr`
        bool italic = false;     // its span's `\ti;`
        // A ruby glyph: the index of the base glyph it shows with (amakanoPlus.exe 0x67a290 gives
        // it that glyph's time); -1 for the text's own glyphs. Ruby glyphs follow all the others.
        int32_t revealAt = -1;
        float lead = 0;  // the letter spacing of the control codes right before it
        // The same of the codes after it that end its line (a wrap before the next character).
        float trail = 0;
        bool newline = false;  // a line break
    };
    // The glyphs before the ruby ones (the text's own, one per character of MessageText::length()).
    static size_t baseGlyphs(const std::vector<LaidGlyph>& glyphs) {
        size_t n = glyphs.size();
        while (n > 0 && glyphs[n - 1].revealAt >= 0) --n;
        return n;
    }
    // The wipe reveal in progress (window pixels): the wipe's trailing edge along the text and its
    // soft width. Glyphs with a `wipe` offset take their opacity from it.
    // Glyphs drawn slanted (`\ti;`): each vertex moved right by shear_ times its height over the
    // baseline shearY_ (window pixels); 0 upright.
    float shear_ = 0, shearY_ = 0;
    bool wipeOn_ = false;
    float wipeHead_ = 0, wipeWidth_ = 1;
    bool wipeDone_ = false;
    float wipeHeadAt(uint64_t frame) const;  // its trailing edge then
    float wipeTotal_ = 0;
    uint64_t wipeSize_ = 1;
    int32_t wipeSpeed_ = 0;
    uint64_t wipeDoneStart_ = UINT64_MAX;  // the message (its wipeStart) wipeDone_ is about
    int32_t messageSpeed_ = 4;
    float wipeAlpha(float offset) const;
    float placeWipe(std::vector<LaidGlyph>& glyphs, size_t from);
    // sizes: virtual pixel size for each cs2::TextSize level (Smaller..Larger); lineHeight in virtual pixels.
    // alignBox: the left and width centred or right-aligned text starting a line is placed in (the
    // area when null).
    std::vector<LaidGlyph> layoutMessage(const cs2::MessageText& text, const Rect& area, const float sizes[5],
                                         float lineHeight, const Rect* alignBox = nullptr) const;
    // Draws the first `count` glyphs and the ruby of those; ruby without a colour of its own takes
    // the ruby colour (rubyColor_), else the default.
    void drawGlyphs(const std::vector<LaidGlyph>& glyphs, const cs2::TextReveal& reveal, float alpha, bool outline,
                    uint32_t defaultColor = 0, uint32_t edgeColor = 0);
    std::vector<Rect> choiceRects(const cs2::Stage& stage) const;
    float measure(const std::string& text, float sizeV) const;

    const cs2::AssetIndex& assets_;
    Options opt_;
    std::unique_ptr<FontAtlas> font_;
    // Script-chosen fonts by name, and bold ones (the game's own too) by name and weight.
    std::map<std::pair<std::string, int32_t>, std::unique_ptr<FontAtlas>> fonts_;
    int32_t textWeight_ = 400;
    bool textAround_ = true, textRightDown_ = true;
    FontAtlas* cur_ = nullptr;   // the font text is being laid out / drawn in
    bool proportional_ = false;  // that text uses glyph advances, not the cell grid
    float letterSpacing_ = 0;    // window pixels after each character (`layout move <x>`)
    bool hanging_ = false;
    // For the next layoutMessage: the right margin, room a word or a closing character may still
    // take at a line's end, and the text object's line-break sets (null: the engine's defaults).
    float wrapSlack_ = 0;
    const std::string* kinsoku_ = nullptr;
    // For the next layoutMessage: the ruby's size at each level, how much lower it sits (`layout
    // rsize` / `ruby`), and the text box's left edge, which a wide reading is kept inside (NaN:
    // the area's left).
    float rubySizes_[5] = {10, 10, 10, 10, 10};
    float rubyOffset_ = 0;
    float rubyBoxLeft_ = std::numeric_limits<float>::quiet_NaN();
    bool storyHidden_ = false;
    float screenFade_ = 0;       // `layout indent`: later lines hang under an opening bracket
    std::string textFont_, nameFont_;
    bool textProportional_ = false, nameProportional_ = false;
    FontAtlas* atlasFor(const std::string& key, int32_t weight = 0);  // weight 0: the config's

    GLuint quadProgram_ = 0, plainProgram_ = 0, transitionProgram_ = 0;
    GLuint flatProgram_ = 0, hideProgram_ = 0;
    GLint uFlatTarget_ = -1, uHideTarget_ = -1, uHideRhw_ = -1, uHideSolid_ = -1;
    GLuint program_ = 0;  // which of these is on
    GLint uPlainTarget_ = -1, uPlainRhw_ = -1;
    GLint uTarget_ = -1, uRhw_ = -1, uMode_ = -1, uTex_ = -1, uPremul_ = -1, uTex2_ = -1, uMix_ = -1, uOutPremul_ = -1, uAlphaTest_ = -1;
    GLint uScreenMask_ = -1, uHasScreenMask_ = -1, uMaskRect_ = -1, uMaskChannel_ = -1, uMaskBeside_ = -1;
    GLuint screenMask_ = 0;  // while set, drawing is limited by this texture over screenMaskRect_
    float screenMaskBeside_ = 0.0f;  // what screenMask_ leaves beside its rect
    uint8_t screenMaskChannel_ = 3;  // the channel of screenMask_ that limits it: 0-3 red, green, blue, alpha
    Rect screenMaskRect_{};
    bool premul_ = false;  // the current batch's texture holds premultiplied colour
    bool multiply_ = false;  // the current batch blends as an E-mote multiply layer
    bool skipClear_ = false;  // ... fully clear pixels (a plane with a blend mode)
    bool alphaTest_ = false;  // the current batch discards alpha <= 64/255 (E-mote stencil masks)
    std::vector<cs2::FesQuad> depthQuads_;
    bool depthDrawn_ = false;  // this frame's depthQuads_ went with the window's (drawWindowQuads)
    std::vector<cs2::FesQuad> underQuads_;
    bool hadUnder_ = false;  // they were there at the last frame
    void drawUnder(size_t from, size_t to);
    std::array<float, 3> tone_{1, 1, 1};  // colour scale for quads being emitted (an image's `tone`)
    GLint uPrev_ = -1, uNext_ = -1, uMask_ = -1, uT_ = -1, uKind_ = -1, uHasMask_ = -1, uHard_ = -1;
    // An FE script's `rwipe` / `rdraw` over the whole screen: the frame as last shown, drawn over the
    // new one and wiped away.
    GLuint wipeProgram_ = 0;
    GLint uWipePrev_ = -1, uWipeMask_ = -1, uWipeT_ = -1, uWipeHasMask_ = -1;
    GLuint vao_ = 0, vbo_ = 0, emptyVao_ = 0;
    std::vector<Vertex> batch_;
    // E-mote images in the batch: batch_ then holds their grids' points (cs2::EmoteModel::kPoints each),
    // drawn through the cells' indices in ebo_, which has them for gridRoom_ grids.
    size_t batchGrids_ = 0, gridRoom_ = 0;
    int32_t batchParticle_ = 0;  // DrawOp::particle
    float particleScreens_ = 0;  // what the recorded particles cover, in screens (at most)
    GLuint ebo_ = 0;
    GLuint batchTex_ = 0, batchTex2_ = 0;
    float batchMix_ = 0;
    Mode batchMode_ = Mode::Texture;
    float targetW_ = 0, targetH_ = 0;

    // Offscreen targets at virtual resolution: scene being drawn, previous frame snapshot, composited output.
    struct Target {
        GLuint fbo = 0, tex = 0;
        GLuint stencil = 0;  // its own, for plane shapes and E-mote masks (the scene's: sceneStencil_)
        bool scenes = false;  // sceneStencil_ is attached
    };
    Target scene_, prev_, display_;
    // scene_, prev_ and display_ change places (commit, composite), so the stencil goes to the one the scene
    // is drawn into, and is off the one two screens are mixed into: a driver may draw with one attached a
    // little differently (llvmpipe does), and the mix never had it.
    GLuint sceneStencil_ = 0;
    void bindScene();
    void bindPlain(Target& t);
    Target between_;  // display_'s part for a mix between two frames, which display_ never holds
    const Target* composed_ = &display_;  // where composite left the picture to show
    bool settling_ = false;  // settle(): the frame is drawn to be kept, not shown
    Target settled_;         // where that goes, with an FE screen over the stage
    int settledW_ = 0, settledH_ = 0;
    static void sizeTarget(Target& t, int w, int h);  // made (again) at this size
    // The window's E-mote faces (banks from mplFaceFrom_), drawn among the window script's planes.
    Target faces_;
    bool facesOver_ = false;  // this frame has them there, not in the scene
    void drawWindowFaces(const cs2::Stage& stage, uint64_t frame);
    Target base_;  // captureBase
    bool haveBase_ = false;
    Texture baseTexture_;  // what texture() hands out for kBaseTexture
    Target surface_;  // a plane drawn flat for `raster`, sized to its mesh
    // A half-transparent plane's pictures, composed flat (DrawOp::Compose .. Composed): what they are
    // drawn into, and the target, viewport and clip to go back to.
    Target flat_;
    int flatW_ = 0, flatH_ = 0;
    static constexpr GLuint kComposed = ~GLuint{0};  // DrawOp::tex: flat_'s, whatever it is by then
    struct { GLint fbo = 0, viewport[4] = {}, scissor[4] = {}; GLboolean clip = 0, stencil = 0; float w = 0, h = 0; } composeWas_;
    void compose(int w, int h);
    void composeEnd();
    Target masked_;   // a plane with a mask image, composed flat (maskedSurface)
    int maskedW_ = 0, maskedH_ = 0;
    // A plane's own cross-fade (`draw ... <plane>`): its images before and after, and their mix.
    std::optional<std::pair<int32_t, int32_t>> novelEnd_;
    GLuint movieTex_ = 0;
    int movieW_ = 0, movieH_ = 0;
    // Plane videos (`pl N video`): a decoder and texture per plane, stepped by the stage's clock.
    struct PlaneVideo {
        std::string name;
        std::unique_ptr<media::MpegVideo> video;
        uint64_t start = UINT64_MAX;  // the plane's videoStart this state follows
        uint64_t lapStart = 0;        // frame the current play-through began
        int32_t lapsDone = 0;
        GLuint tex = 0;
        bool uploaded = false;
    };
    std::map<int32_t, PlaneVideo> planeVideos_;
    // The plane's video picture for this frame (decoding up to it), or null.
    PlaneVideo* planeVideo(int32_t n, const cs2::Plane& p, uint64_t frame);
    Target fadeOld_, fadeNew_, fadeMix_;
    // The finished frame (game area) while an FE script shows: what its `rwipe` starts from.
    Target lastFrame_;
    uint64_t lastFrameAt_ = 0;
    bool haveLastFrame_ = false;
    uint64_t wipeStart_ = UINT64_MAX;
    bool wipeFromSnapshot_ = false;
    void drawScreenWipe(const std::vector<cs2::FesQuad>& overlay, cs2::Moment at, float vw, float vh);
    int surfaceW_ = 0, surfaceH_ = 0;
    uint64_t lastTransitionId_ = 0;
    uint64_t pictured_ = 0;  // the commit prev_ is from (Transition::pictured)
    // `rwmos` / `rfmos`: the levels of the one that began at mosaicStart_, and their pictures.
    std::vector<cs2::MosaicLevel> mosaicLevels_;
    std::vector<Target> mosaicPictures_;
    uint64_t mosaicStart_ = 0;
    GLuint mosaicProgram_ = 0;
    void mosaic(const cs2::Transition& tr, uint32_t elapsed, const Target& mix);
    void makeMosaic(const cs2::Transition& tr, int32_t picture);  // the old screen's (0) or the new one's (1), from scene_
    void drawMosaic(GLuint src, int sw, int sh, GLuint fbo, int w, int h, int block, float alpha);
    void dropMosaic();
    // The new screen's picture of the `rcflip` that began at flipStart_ (none: no fbo).
    Target flipNew_;
    uint64_t flipStart_ = 0;
    // `wbreak`'s pieces (see drawBreak): each triangle's centre, its offset so far, velocity, spin
    // per frame about x, y and z, and its turn so far (3 x 3, row vectors as D3DX); the corners.
    struct BreakPiece {
        std::array<float, 3> centre{}, pos{}, vel{}, spin{};
        std::array<float, 9> turn{1, 0, 0, 0, 1, 0, 0, 0, 1};
        std::array<std::array<float, 4>, 3> corner{};  // x, y (D3D pixel coordinates), u, v
    };
    std::vector<BreakPiece> breakPieces_;
    uint64_t breakStart_ = UINT64_MAX;
    uint64_t breakElapsed_ = 0;
    bool havePrev_ = false;
    bool displayed_ = false;  // a composited frame exists (the next transition can start from it)

    // Letterbox placement of the virtual screen in the window.
    float viewX_ = 0, viewY_ = 0, viewScale_ = 1;
    int hovered_ = -1;

    std::unordered_map<std::string, Texture> textures_;
    std::unordered_map<std::string, bool> missingTextures_;
    // The multi-frame images last used, newest first: their frame headers (and the whole file of a
    // small one, see cs2::HgImage::open), so going from one to another and back costs nothing. The
    // engine keeps each loaded image's frames too (cs2.exe 0x745ba0).
    std::vector<std::pair<const cs2::KifEntry*, std::shared_ptr<const cs2::HgImage>>> sheets_;
    std::shared_ptr<const cs2::HgImage> sheet(const cs2::AssetRef& ref);
    std::unique_ptr<FrameAhead> ahead_;  // an animation's coming frames
    std::unordered_map<std::string, std::shared_ptr<const cs2::AnmScript>> animations_;
    const cs2::AnmScript* animation(const std::string& part);
    // A part's script for an image the scene player hasn't stepped yet (it makes the image's own
    // players): run on the screen's clock.
    std::unordered_map<std::string, std::unique_ptr<cs2::AnmPlayer>> looseAnm_;
    std::list<std::string> lru_;
    size_t textureBytes_ = 0;
};

}  // namespace nyan::render
