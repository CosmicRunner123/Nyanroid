#pragma once

// How Luca System draws, without a graphics API in it: the exe's layer between its classes (images, text, fills, wipes)
// and Direct3D 11 (Kanon.exe 0x140273200 and around, CARTAGRA.exe 0x1402d6f80 and around).
//
// The exe records one frame as passes. A pass draws into the back buffer or into an off-screen render, always with a
// 16-bit depth buffer. Everything in it is one of 352 shader pairs (or one of four programs outside that table) with one
// of 8 blend states, three texture slots, a depth state and vertices from a ring buffer. Canvas is that layer: the same
// state cache, vertex layouts and entry points, writing DrawCommands into DrawPasses. A renderer only has to run them.
//
// All colours are 4 bytes R, G, B, A in memory order (a u32 0xAABBGGRR), all arithmetic is on the stored bytes (no sRGB).

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <cstring>
#include <string>
#include <vector>

namespace nyan::luca {

enum class LucaGame;  // exe_image.hpp

// ---- Where the exes differ ------------------------------------------------------------------------------------------

struct DrawRules {
    // Of the programs in the exe's resources these differ: the six for movies, the wipe masks, and in LOOPERS.exe the
    // screen effects with a colour level. AIR.exe and LUNARiA.exe have the same set: Kanon's movies, Cartagra's masks.
    enum class Shaders : uint8_t { Kanon, Cartagra, SummerPockets, Air, Loopers, LittleBusters };
    Shaders shaders = Shaders::Kanon;
    // An alpha-only mask picture turns "alphamask0r" into "alphamask0a". Kanon.exe does it for pair 20 alone (point
    // sampling, no wrap, 2D: 0x1402733b0), CARTAGRA.exe for effect 20 in every variant (0x1402d7140).
    bool alphaMaskAllSamplers = false;
    // CARTAGRA.exe's state cache also compares the 3D flag (0x1402d7170); Kanon.exe's does not.
    bool cacheCompares3D = false;
    // Clip kind "none" (-1): CARTAGRA.exe goes back to the last clipRect()'s region (0x1401af080, 0x1401dd290 with zeros),
    // Kanon.exe keeps the region (0x1401520e0).
    bool noClipResets = false;
    // g_mask_width. Kanon.exe: always 2.0 (0x14026d3f0). CARTAGRA.exe: 1 / a value that starts as 0.5 (0x1402d0ef0) and that
    // the screen's wipe sets (0x14024ff80).
    float maskWidth = 2.0f;

    // A second colour has two modes only, "level" and "level, add", whatever the picture's own is: LITBUS_WIN32.exe 0x466d70,
    // 0x467280, 0x467650, 0x468d30.
    bool twoLevelModes = false;
    // A tone curve changes the plain effect alone (0x4eb7a0); in the others masks, screen and sepia as well.
    bool tonePlainOnly = false;

    static DrawRules kanon() { return {}; }
    static DrawRules cartagra() { return {Shaders::Cartagra, true, true, true, 2.0f}; }
    // SummerPocketsRB.exe: its shaders are read from its resources; the three code rules are taken from CARTAGRA.exe, whose
    // shaders are the closer ones (guess: its code is encrypted, not checked in SummerPocketsRB.exe).
    static DrawRules summerPockets() { return {Shaders::SummerPockets, true, true, true, 2.0f}; }
    // AIR.exe 0x140273b10, 0x140152e00, 0x14026da50; LUNARiA.exe 0x140267aa0, 0x14014d520, 0x140263fc0: the three code
    // rules are Kanon.exe's.
    static DrawRules air() { return {Shaders::Air, false, false, false, 2.0f}; }
    static DrawRules lunaria() { return air(); }
    // LOOPERS.exe: its own shaders; the code rules as in LUNARiA.exe, the nearest in age (guess: not checked in LOOPERS.exe,
    // whose code is encrypted).
    static DrawRules loopers() { return {Shaders::Loopers, false, false, false, 2.0f}; }
    // LITBUS_WIN32.exe 0x4eb7a0 (its cache compares no 3D flag). Its programs are loose files beside it.
    static DrawRules littleBusters() { return {Shaders::LittleBusters, false, false, false, 2.0f, true, true}; }
};
DrawRules drawRulesFor(LucaGame game);  // Kanon's for an unknown one

// ---- Draw modes (the BMODE numbers) ---------------------------------------------------------------------------------

// The number an image draws with. It picks the effect (which programs) and the blend state. `mode | n << 16` keeps the
// effect of `mode` and takes the blend state of n.
enum DrawMode : int {
    kModeOpaque = 0,  // the picture's alpha is not looked at
    kModeNormal = 1,
    kModeAdd = 2,
    kModeSubtract = 3,
    kModeLevel = 4,  // 4..7: the same with a second colour mixed in (colour level)
    kModeLevelAdd = 5,
    kModeLevelSubtract = 6,
    kModeLevelScreen = 7,
    kModeCopy = 8,        // blend state 4: replaces colour and alpha
    kModeKeepAlpha = 9,   // blend state 5: normal, but the target keeps its alpha
    kModeMask1 = 0xa,     // the wipes with a rule picture: 0xa..0xc, and 0xd..0xf the other way round
    kModeMaskRev1 = 0xd,
    kModeAlphaMask = 0x10,   // alpha times the mask picture's alpha
    kModeAlphaMask2 = 0x11,  // alpha times the mask picture's red
    kModeAlphaMask0 = 0x12,  // alpha from the mask picture alone
    kModeYuv = 0x13,         // a movie frame
    kModeScreen = 0x14,
    kModeSepia = 0x15,  // 0x15..0x19: with sepia, saturation, tone: normal, add, subtract, screen, keep alpha
    kModeSepiaAdd = 0x16,
    kModeSepiaSubtract = 0x17,
    kModeSepiaScreen = 0x18,
    kModeSepiaKeepAlpha = 0x19,
    kModeMultiply = 0x1a,
};

// LITBUS_WIN32.exe has 16 modes and other numbers from 6 on (0x4eb7a0; blend states 0x769138): 6 copy, 7 keep alpha, 8..10 and
// 11..13 the wipes, 14 the mask picture, 15 a movie. Here every number of its scripts and tables becomes one of the above
// where it comes in. -1 for one it doesn't have.
int modeFromEarly(int mode);

// Blend states, Kanon.exe 0x140b9f8a0[0..7] (table in 0x140264b60). Colour = source * Fs op target * Fd. The target's
// alpha becomes the SOURCE alpha in every state but KeepAlpha: it is no coverage sum.
enum class Blend : uint8_t {
    Off = 0,
    Normal = 1,     // SRC_ALPHA, INV_SRC_ALPHA
    Add = 2,        // SRC_ALPHA, ONE
    Subtract = 3,   // target - source * alpha
    Copy = 4,       // ONE, ZERO
    KeepAlpha = 5,  // as Normal; alpha ZERO, ONE
    Screen = 6,     // INV_DEST_COLOR, ONE
    Multiply = 7,   // DEST_COLOR, INV_SRC_ALPHA
};

// Depth states, Kanon.exe 0x140b9f870[0..4]. Every one tests and writes.
enum class Depth : uint8_t { Always0 = 0, Always = 1, GreaterEqual = 2, LessEqual = 3, Less = 4 };

// ---- The shader pairs -----------------------------------------------------------------------------------------------

enum class VertexProgram : uint8_t { Fill, Texture, ColorLevel, Sepia, AlphaMask, Mask, Map };
constexpr int kVertexPrograms = 7;

enum class PixelProgram : uint8_t {
    NoAlpha, Plain, ColorLevel, Mask1, Mask2, Mask3, MaskRev1, MaskRev2, MaskRev3, AlphaMask, AlphaMask2,  // effect 0..10
    AlphaMaskTone, Yuv, Tone, Screen, Sepia, SepiaScreen, ToneSepia, ToneSepiaScreen, ColorLevelScreen,    // 11..19
    AlphaMask0r, AlphaMask0a, AlphaMask0rSlot2, AlphaMask0aSlot2,                                         // 20, 21
    PaletteNoAlpha, Palette, PaletteColorLevel, PaletteScreen, PaletteSepia, PaletteColorLevelScreen,     // the palette half
    Fill, FillAlphaMask, YuvToAlpha, YuvToAlphaV, Map,                                                    // outside the table
};

struct ShaderPair {
    VertexProgram vertex = VertexProgram::Fill;
    bool is3D = false;  // uses the perspective matrix
    PixelProgram pixel = PixelProgram::Fill;
    uint8_t sampler = 0;  // sampler state of every texture() in it: bit 0 linear (else nearest), bit 1 wrap (else clamp)
};

// Index = (wrap * 2 + linear) * 88 + 3D * 44 + palette * 22 + effect: the order of the startup log ("CreatePixelShader ...")
// of all three exes. Five numbers after the table name the programs outside it, of which LITBUS_WIN32.exe alone has the last.
constexpr int kPairCount = 352;
enum ExtraPair : int { kPairFill = 352, kPairFillAlphaMask, kPairYuvToAlpha, kPairYuvToAlphaV, kPairMap, kProgramCount };
ShaderPair shaderPair(int index);
// The names of its two programs as the exe asks its resources for them: vertex, pixel.
std::array<std::string, 2> shaderNames(int index);

// One vertex, as the exe's input layouts have it.
struct FillVertex { uint32_t color; float x, y, z; };                                             // 16 bytes
struct TextureVertex { float u, v; uint32_t color; float x, y, z; };                              // 24
struct LevelVertex { float u, v; uint32_t color, color1; float x, y, z; };                        // 28
struct SepiaVertex { float x, y, z, u, v; uint32_t color, color1, color2; };                      // 32
struct AlphaMaskVertex { float x, y, z, u, v, maskU, maskV; uint32_t color, color1, color2; };    // 40
struct MaskVertex { float u, v, maskU, maskV; uint32_t color; float x, y, z; };                   // 32
struct MapVertex { float u, v; uint32_t color; float x, y, z, normalX, normalY, normalZ; };       // 36, LITBUS_WIN32.exe only
static_assert(sizeof(MapVertex) == 36);
static_assert(sizeof(FillVertex) == 16 && sizeof(TextureVertex) == 24 && sizeof(LevelVertex) == 28);
static_assert(sizeof(SepiaVertex) == 32 && sizeof(AlphaMaskVertex) == 40 && sizeof(MaskVertex) == 32);

int vertexStride(VertexProgram program);

// ---- Pictures and off-screen renders --------------------------------------------------------------------------------

struct RenderTarget;

// What drawing reads of a picture (class cTexture; offsets of Kanon.exe's object).
struct Texture {
    uint32_t id = 0;          // the renderer finds the picture by it
    // +0x48: what the state cache compares. Each object that opens a picture gets a number of its own, so a second one with
    // the same picture sets its blend state, mask and tone (Kanon.exe 0x14029e8a0). 0 = as `id`.
    uint32_t use = 0;
    uint32_t palette = 0;     // +0x40: the renderer's number of its palette (256 x 1), 0 = none
    int16_t width = 0, height = 0;       // +0x70, +0x72: the texture's own size, texture coordinates are divided by it
    float scaleX = 1.0f, scaleY = 1.0f;  // +0x64, +0x68: only looked at when the picture shows a render
    int8_t format = 0x20;     // +0x78: 0x20 colours, 8 palette indexes, -8 alpha only, 4 palette indexes (see kFormat...)
    bool wrap = false;        // +0x7c == 1
    const RenderTarget* render = nullptr;  // +0x108: the picture is this render's
};
constexpr int8_t kFormatColor = 0x20;
constexpr int8_t kFormatIndexed = 8;
constexpr int8_t kFormatAlpha = -8;

// The sepia constants of a pass: colour bytes are unsigned, offset and gamma bytes are SIGNED (byte 0..2 = R, G, B).
struct SepiaTone {
    uint32_t color = 0;
    uint32_t offset = 0;
    uint32_t gamma = 0;
};

// An off-screen render (class cRender): a colour texture with a depth buffer of its own.
struct RenderTarget {
    uint32_t id = 0;  // the renderer's number of the target, never 0
    int width = 0, height = 0;
    Texture texture;  // what a draw of it samples
    // The depth state a pass into it starts with: LITBUS_WIN32.exe's +0x4d48, which its maze sets to Less.
    int depth = 1;
    // +0x1f84.. (CARTAGRA.exe +0x22ac..): with color != 0 the pass uses these instead of the canvas' own.
    SepiaTone sepia;
};

// ---- What a renderer gets -------------------------------------------------------------------------------------------

enum class Topology : uint8_t { Quads, Triangles, Strip4, Lines };  // Quads: vertices 4i, 4i+1, 4i+2 and 4i+1, 4i+2, 4i+3

// What LITBUS_WIN32.exe's own 3D program "lb_map3d" reads (its constant buffer cLight, 144 bytes), row by row.
struct MapLight {
    std::array<float, 16> clip{};   // c0..c3 wvp: the place on the screen; its x, y, z also measure the distance for the fog
    std::array<float, 16> world{};  // c4..c7: turns the normals (3 x 3 of it)
    std::array<float, 4> light{};   // c8: the direction the light comes from
};
static_assert(sizeof(MapLight) == 144);

struct DrawCommand {
    enum class Kind : uint8_t {
        Draw,
        Clear,    // back to opaque black and depth 1 in the middle of the back buffer's pass (Kanon.exe 0x140272ca0)
        Scissor,  // scissor = left, top, right, bottom in target pixels, for the draws that follow
    };
    Kind kind = Kind::Draw;
    Topology topology = Topology::Quads;
    Blend blend = Blend::Normal;
    Depth depth = Depth::Always;
    uint16_t pair = 0;                       // 0..kProgramCount-1
    std::array<uint32_t, 3> texture{};       // slots t0..t2, 0 = nothing bound (samples as 0, 0, 0, 0)
    uint32_t offset = 0;                     // first byte in DrawPass::vertices
    uint32_t count = 0;                      // quads, triangles or lines
    uint32_t light = 0;                      // kPairMap: which of DrawPass::lights
    std::array<int, 4> scissor{};
};

struct DrawPass {
    uint32_t target = 0;  // RenderTarget::id, 0 = the back buffer
    int width = 0, height = 0;
    // Cleared first: the back buffer to opaque black, a render to transparent black, depth to 1.
    std::array<float, 4> sepiaColor{}, sepiaOffset{}, sepiaGamma{};  // c9, c10, c11
    float maskWidth = 2.0f;                                          // c8.x
    std::vector<DrawCommand> commands;
    std::vector<uint8_t> vertices;
    std::vector<MapLight> lights;
};

// g_wvp2d and g_wvp3d for a target of this size, row by row: clip.i = dot(row i, (x, y, z, 1)), with Direct3D's
// depth range 0..1 (Kanon.exe 0x14026d3f0, CARTAGRA.exe 0x1402d0ef0).
struct Matrices {
    std::array<float, 16> screen{}, perspective{};
};
// `nearest`: the distance of the near plane. LITBUS_WIN32.exe 0x4e9f50 has 0 there, so that everything it draws in 3D is as
// far away as possible.
Matrices drawMatrices(int width, int height, float nearest = 0.0010000000474974513f);
float nearestDepth(DrawRules::Shaders shaders);

// The finished frame in a window of another size: fitted, the rest black (Kanon.exe 0x1402b7310, the end of a frame). It is
// drawn with mode 0 at x, y (half pixels are possible); linear filter when the width changes. menuHeight: the PC's menu bar, else 0.
struct Letterbox {
    float x = 0, y = 0;
    int w = 0, h = 0;
    bool linear = false;
};
Letterbox letterbox(int windowWidth, int windowHeight, int width, int height, int menuHeight = 0);

// A place in that window (a mouse or a finger) as a place in the picture; beside the picture it is outside of 0..width, 0..height.
struct PicturePoint {
    float x = 0, y = 0;
};
PicturePoint windowToPicture(float x, float y, int windowWidth, int windowHeight, int width, int height, int menuHeight = 0);

// The other way: the part of a letterboxed picture that is the frame, for save thumbnails (Kanon.exe 0x140273af0).
struct CropRect {
    int x = 0, y = 0, w = 0, h = 0;
};
CropRect withoutLetterbox(int shownWidth, int shownHeight, int width, int height, int menuHeight = 0);
// The rows of a 24-bit bitmap (bottom row first, B G R, rows of a multiple of 4 bytes) from R G B A pixels, top row first.
std::vector<uint8_t> toDib24(const std::vector<uint8_t>& rgba, int width, const CropRect& crop);

// ---- Draw parameters of one picture ---------------------------------------------------------------------------------

// The block every image keeps for its draws (Kanon.exe: image +0xec8; offsets inside it).
struct DrawParams {
    const Texture* texture = nullptr;  // +0
    int32_t pictureId = 0;             // +8: may name a solid picture (Canvas::addSolid)
    std::array<uint32_t, 4> color{0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff};  // +0xc: top left, top right, bottom left, bottom right
    uint8_t flip = 0;                  // +0x1c: bits 0x09 left-right, 0x12 upside down
    bool linear = false;               // +0x1d
    int8_t depthMode = 0;              // +0x1e: negative keeps the state, 0 and 2 always, else greater or equal
    int8_t zOffset = 0;                // +0x1f
    int8_t batchKind = -1;             // +0x22: -1 empty, 0 lines, 1 quads
    uint8_t mono = 0, saturation = 0x80, contrast = 0x80;  // +0x23..25; these values are the neutral ones
    std::array<int16_t, 4> clip{};     // +0x26
    std::vector<std::array<float, 3>> clipTriangles;  // +0x2e, +0x30: three points a triangle, x and y are used
    const Texture* tone = nullptr;         // +0x38: tone curve, 256 x 1
    const Texture* toneOverride = nullptr; // +0x40: wins over `tone`
    uint32_t color2 = 0;               // +0x48: second colour, its alpha is the amount
    int32_t mode = kModeNormal;        // +0x4c
    int32_t clipKind = -1;             // +0x50: -1 none, 0 `clip`, 11 clipTriangles, others Canvas::clipShape
    // +0x58, +0x60, +0x68: batch memory for plain, colour level and sepia vertices (kNoVertices = none)
    static constexpr uint32_t kNoVertices = 0xffffffff;
    std::array<uint32_t, 3> batch{kNoVertices, kNoVertices, kNoVertices};
    int32_t used = 0, capacity = 0;    // +0x70, +0x74: vertices

    // Which of the three ways a draw takes (the same test in every entry point): neutral amounts and no second colour;
    // neutral amounts with a second colour; anything else.
    enum class Way : uint8_t { Plain, Level, Sepia };
    Way way(bool twoLevelModes = false) const;
    // The vertex colour that carries the amounts: saturation, contrast, 0, mono. (No program reads the contrast.)
    uint32_t amounts() const;
    const Texture* toneTexture() const { return toneOverride ? toneOverride : tone; }
};

// ---- The canvas -----------------------------------------------------------------------------------------------------

class Canvas {
public:
    Canvas(int width, int height, const DrawRules& rules);  // the game's design size

    int width() const { return width_; }
    int height() const { return height_; }
    DrawRules& rules() { return rules_; }
    // Sepia of the back buffer and of renders without one of their own (Kanon.exe 0x140507f18, 0x140507f1c, 0x140f44038).
    SepiaTone& sepia() { return sepia_; }

    // -- passes
    void beginPass(const RenderTarget* target);  // Kanon.exe 0x1402711e0, CARTAGRA.exe 0x1402d4f10; nullptr = back buffer
    void endPass();                              // Kanon.exe 0x1402715f0, CARTAGRA.exe 0x1402d5340
    bool inPass() const { return inPass_; }
    // Inside of a render's pass (Kanon.exe [0x140593b5c], [0x1405b3c26]): screen effects and all but the first offset of a
    // task's place are left out then.
    bool drawingRender() const { return inPass_ && pass_.target != 0; }
    // Kanon.exe 0x140272ca0: opaque black and depth 1 again. It is always the BACK BUFFER that is cleared, so in the pass of
    // a render it changes nothing.
    void clear();
    // Kanon.exe 0x140271860, before every task's drawing: forget what is bound, no clip region, scissor to the whole target.
    void resetState();
    void setScissor(int y, int width, int height);  // Kanon.exe 0x140272d80 (the left edge is always 0)
    std::vector<DrawPass> takePasses() { return std::move(passes_); }

    // The drawing task's position ([Kanon.exe 0x140633c58]; 0x1400c5c60 x, 0x1400c5d70 y) and its own design size
    // (+0xc68, +0xc6c; 0 = none): added by the functions that say so. No task: all 0.
    struct Origin {
        bool task = false;
        float x = 0, y = 0;
        int width = 0, height = 0;
    };
    void setOrigin(const Origin& origin) { origin_ = origin; }
    Origin origin() const { return originNow ? originNow() : origin_; }
    std::function<Origin()> originNow;  // the engine's: of the task that draws

    // -- state
    // Kanon.exe 0x140273200, CARTAGRA.exe 0x1402d6f80. False: nothing to draw with. A repeated texture, filter and effect
    // changes nothing at all, not even the blend state, mask or tone.
    bool select(const Texture* texture, bool linear, int mode, bool is3D, const Texture* mask = nullptr, const Texture* tone = nullptr);
    // Kanon.exe 0x140272fc0, CARTAGRA.exe 0x1402d6d40: plain colours, or with a texture its alpha in the vertex colour.
    bool selectFill(int mode, const Texture* texture = nullptr);
    // LITBUS_WIN32.exe 0x4eba00: its program for the maze, with MapVertex and drawTriangles or drawQuads. Blends as kModeNormal.
    void selectMap(const Texture* texture, const MapLight& light);
    void setDepth(int state);  // Kanon.exe 0x140272d20: 1..4, anything else is 1
    int depth() const { return depth_; }
    // After a select: other programs and blend state for the same textures (the movies' alpha, Kanon.exe 0x14005e100).
    void overridePair(int pair, Blend blend);
    void forgetTexture();  // the "cache reset" after mask draws: linear 0, texture none, id -1
    float uScale() const { return uScale_; }
    float vScale() const { return vScale_; }
    float baseZ() const { return baseZ_; }
    void moveBaseZ(float by) { baseZ_ += by; }  // pictures with a depth of their own (Kanon.exe 0x1401138d0)

    // -- vertices: space in the pass (Kanon.exe 0x1402735e0), and the four raw draws (0x140273660, 0x140273760, 0x140273860,
    //    0x140273950). Stride is the selected pair's; a count of 0 draws one.
    uint32_t allocate(size_t bytes);
    template <typename V>
    void put(uint32_t offset, const V& vertex) { std::memcpy(pass_.vertices.data() + offset, &vertex, sizeof(V)); }
    void drawQuads(uint32_t offset, int count = 1) { draw(Topology::Quads, offset, count); }
    void drawTriangles(uint32_t offset, int count = 1) { draw(Topology::Triangles, offset, count); }
    void drawStrip(uint32_t offset) { draw(Topology::Strip4, offset, 1); }
    void drawLines(uint32_t offset, int count = 1) { draw(Topology::Lines, offset, count); }

    // -- clip region: written into the depth buffer, not a scissor. It also sets the target's alpha to 0 inside the region.
    void clipRect(int x, int y, int w, int h);      // Kanon.exe 0x14017d430: all 0 or the whole screen = no region
    void clipRectAgain(int x, int y, int w, int h); // Kanon.exe 0x14017d600: all 0 = back to the last clipRect's
    void clipShape(int kind, int x, int y, int w, int h);  // Kanon.exe 0x14017d8a0
    void clipTriangles(const std::vector<std::array<float, 3>>& points);  // Kanon.exe 0x14017e580
    void applyClip(const DrawParams& p);            // Kanon.exe 0x1401520e0, CARTAGRA.exe 0x1401af080
    void applyDepth(const DrawParams& p);           // Kanon.exe 0x140152260
    // The polygons of clip kinds 12 and up: x, y pairs, three a triangle (Kanon.exe [0x1410b5a48]).
    void setClipPolygons(std::vector<std::vector<float>> polygons) { polygons_ = std::move(polygons); }

    // -- pictures through their draw parameters. x, y, w, h on the screen; u, v, sw, sh in texture pixels.
    void drawRect(const DrawParams& p, float x, float y, float w, float h, float u, float v, float sw, float sh);  // 0x14014bbb0
    void drawRect(const DrawParams& p, float x, float y, float w, float h, float u, float v, float sw, float sh,
                  const std::array<uint32_t, 4>& colors);                                                          // 0x14014c480
    // Corners x, y, z in the order top left, top right, bottom left, bottom right (0x1401512a0).
    void drawCorners(const DrawParams& p, const std::array<float, 12>& points, float u, float v, float sw, float sh, bool is3D);
    bool selectFor(const DrawParams& p);  // 0x140152180: only the state

    bool beginBatch(DrawParams& p, const Texture* texture, int count);  // 0x14014cbe0: room for count rectangles
    void endBatch(DrawParams& p);                                       // 0x14014cde0
    // One rectangle (or a line, when one pixel high or wide) in the batch, or on its own when it does not fit (0x14014f680).
    void batchRect(DrawParams& p, uint32_t topLeft, uint32_t topRight, uint32_t bottomLeft, uint32_t bottomRight, float x, float y,
                   float w, float h, float u, float v, float sw, float sh);
    // The same for a rectangle that is turned or drawn out: corners as drawCorners() has them, one colour. planetarian_SnowGlobe.exe
    // 0x140158df0.
    void batchCorners(DrawParams& p, uint32_t color, const std::array<float, 12>& points, float u, float v, float sw, float sh);
    // The same for columns: the source is always one pixel wide (0x14014cec0).
    void batchColumn(DrawParams& p, uint32_t topLeft, uint32_t topRight, uint32_t bottomLeft, uint32_t bottomRight, float x, float y,
                     float w, float h, float u, float v, int sourceHeight);

    // -- plain colours
    void fillRect(float x, float y, float w, float h, uint32_t color, int mode);         // 0x140095e50
    void fillRectAtTask(float x, float y, float w, float h, uint32_t color, int mode);   // 0x140095d50: with the origin
    void fillRectAtTask(float x, float y, float w, float h, const std::array<uint32_t, 4>& colors, int mode);  // 0x140095f20
    void lineAtTask(float x1, float y1, float x2, float y2, uint32_t color);             // 0x1400960b0
    void circleAtTask(float x, float y, float radius, uint32_t color);                   // LITBUS_WIN32.exe 0x430130

    // Pictures that are one colour (ids the exe's tables name): Kanon.exe [0x141044160].
    struct Solid {
        int32_t id = 0;
        uint32_t color = 0;
        int32_t width = 0, height = 0;
    };
    void addSolid(const Solid& solid) { solids_.push_back(solid); }
    const Solid* solid(int id) const;  // 0x1400c3d70
    bool fillSolid(int id, const std::array<uint32_t, 4>& colors, float x, float y, float w, float h, int mode);  // 0x1400c3e90
    bool fillSolid(int id, uint8_t alpha, float x, float y, float w, float h);                                   // 0x1400c3dc0

    // -- text: glyph quads of one atlas gathered until the state changes
    // Leaning text: a point at height y moves by (slant.y - y) * 0.3 - slant.x / 11. (NaN in either = upright, as in the exe.)
    struct Slant {
        float y = 0, x = 0;
    };
    // Kanon.exe 0x1400f20c0 (one colour) and 0x1400f22c0 (four: top left, top right, bottom left, bottom right): selects the
    // atlas and adds the glyph. x, y without the origin; u, v, sw, sh in the atlas' pixels.
    void glyph(const Texture* atlas, int mode, const std::array<uint32_t, 4>& colors, float x, float y, float w, float h, float u, float v,
               float sw, float sh, const Slant* slant = nullptr);
    // Kanon.exe 0x140104cb0 / 0x1401048a0: adds a glyph for the atlas already selected; x, y on the screen, u..sh as
    // texture coordinates (already divided by the atlas' size).
    void addGlyph(const std::array<uint32_t, 4>& colors, float x, float y, float w, float h, float u, float v, float sw, float sh,
                  const Slant* slant = nullptr);
    void flushGlyphs();  // Kanon.exe 0x1400f24d0
    // A transform for every glyph corner (Kanon.exe [0x140593b57] and the first two columns of the matrix at 0x1405727b8):
    // x' = (x, y, baseZ, 1) . column 0, then y' = (x', y, baseZ, 1) . column 1: it takes the new x, a slip of the exe.
    struct GlyphMatrix {
        float m[4][2] = {{1, 0}, {0, 1}, {0, 0}, {0, 0}};
    };
    void setGlyphMatrix(const GlyphMatrix* matrix);

private:
    struct Corners;

    void draw(Topology topology, uint32_t offset, int count);
    void putVertex(uint32_t offset, DrawParams::Way way, const DrawParams& p, float x, float y, float z, float u, float v, uint32_t color);
    void putCorners(uint32_t offset, DrawParams::Way way, const DrawParams& p, const Corners& corners);
    void setSource(Corners& corners, const DrawParams& p, float u, float v, float sw, float sh) const;
    void drawPending(DrawParams& p);
    uint32_t takeBatch(DrawParams& p, DrawParams::Way way, int count);
    void putBatch(DrawParams& p, const std::array<uint32_t, 4>& color, float x, float y, float w, float h, float u, float v, float sw, float sh,
                  bool column);
    void fillCorners(float x, float y, float w, float h, const std::array<uint32_t, 4>& colors, int mode);
    void toTask(float& x, float& y, float& w, float& h) const;

    struct Region {
        int x = 0, y = 0, w = 0, h = 0;
        bool operator==(const Region&) const = default;
    };

    int width_, height_;
    DrawRules rules_;
    SepiaTone sepia_;
    Origin origin_;
    std::vector<DrawPass> passes_;
    DrawPass pass_;
    bool inPass_ = false;

    // What the exe keeps of the state (its addresses in Kanon.exe), as numbers because -1 and -2 mean something.
    int64_t linear_ = -1;     // 0x140507df0
    int64_t textureId_ = -1;  // 0x140507dec: -2 = plain colours
    int64_t effect_ = -1;     // 0x140507de8
    int64_t pairIndex_ = -1;  // 0x140507de0
    bool is3D_ = false;       // CARTAGRA.exe only
    bool textured_ = false;   // 0x140ba2870 != 0
    int depth_ = 1;           // 0x140507df4
    float uScale_ = 0, vScale_ = 0, baseZ_ = 60000.0f;  // 0x140ba2864, 0x140ba2860, 0x140ba2884
    // What is bound right now.
    int boundPair_ = kPairFill;
    Blend blend_ = Blend::Off;
    std::array<uint32_t, 3> slots_{};

    // 0x140b9d6bc.., 0x140b9dec4.., 0x140b9decc.. and the flag 0x140bd23a9. They outlive a pass although the depth buffer
    // does not: resetState() is what keeps them right.
    Region region_, saved_, saved2_;
    bool regionChanged_ = false;
    std::vector<std::vector<float>> polygons_;
    std::vector<Solid> solids_;

    static constexpr uint32_t kNoBlock = 0xffffffff;
    uint32_t glyphBlock_ = kNoBlock;        // 0x140b1d630
    int glyphStart_ = 0, glyphNext_ = 0;    // 0x140633cac, 0x140633cb8: vertices
    bool glyphMatrixOn_ = false;
    GlyphMatrix glyphMatrix_;
};

}  // namespace nyan::luca
