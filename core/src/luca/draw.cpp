#include "nyan/luca/draw.hpp"

#include "nyan/luca/exe_image.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace nyan::luca {

DrawRules drawRulesFor(LucaGame game) {
    switch (game) {
        // KOUSAI_TOSHI.exe 0x1402b0240, 0x14018d700, 0x1402aa120. Its programs do what SummerPocketsRB.exe's do.
        case LucaGame::KousaiToshi: return DrawRules::summerPockets();
        // planetarian_SnowGlobe.exe 0x14027d310, 0x14015aed0, 0x1402774f0; its programs do what CARTAGRA.exe's do.
        case LucaGame::SnowGlobe:
        case LucaGame::Cartagra: return DrawRules::cartagra();
        case LucaGame::SummerPocketsRB: return DrawRules::summerPockets();
        case LucaGame::Air: return DrawRules::air();
        case LucaGame::Lunaria: return DrawRules::lunaria();
        case LucaGame::Loopers: return DrawRules::loopers();
        case LucaGame::LittleBusters: return DrawRules::littleBusters();
        case LucaGame::Harmonia:  // HarmoniaFHD.exe 0x140267170, 0x14014e600, 0x140263570; its programs do what Kanon.exe's do
        case LucaGame::Kanon:
        case LucaGame::Unknown: break;
    }
    return DrawRules::kanon();
}

namespace {

// The exes keep these as floats; the products below depend on it.
constexpr float kPi = 3.1415927410125732f;

// Draw mode -> effect (a table Kanon.exe 0x140273200 builds on its stack; the same numbers in CARTAGRA.exe 0x1402d6f80).
constexpr std::array<uint8_t, 27> kEffect = {0, 1, 1, 1, 2, 2, 2, 19, 1, 1, 3, 4, 5, 6, 7, 8, 9, 10, 20, 12, 14, 15, 15, 15, 16, 15, 14};
// Draw mode -> blend state (Kanon.exe 0x140469350, CARTAGRA.exe 0x1404d4500, SummerPocketsRB.exe 0x1406bc600).
constexpr std::array<uint8_t, 27> kBlend = {1, 1, 2, 3, 1, 2, 3, 6, 4, 5, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 6, 1, 2, 3, 6, 5, 7};

constexpr int kModeCopyBlend = 0x80000;  // the blend state of mode 8 whatever the effect

// The mode a picture with a second colour draws with (mode 8 and 9 are looked at by the callers that care).
int levelMode(int mode, const DrawRules& rules) {
    if (rules.twoLevelModes) return mode == kModeAdd ? kModeLevelAdd : kModeLevel;
    if (mode == kModeSubtract) return kModeLevelSubtract;
    if (mode == kModeScreen) return kModeLevelScreen;
    return mode == kModeAdd ? kModeLevelAdd : kModeLevel;
}

// The mode a picture with sepia, saturation or contrast draws with.
int sepiaMode(int mode) {
    if (mode == kModeKeepAlpha) return kModeSepiaKeepAlpha;
    if (mode == kModeSubtract) return kModeSepiaSubtract;
    if (mode == kModeScreen) return kModeSepiaScreen;
    return mode == kModeAdd ? kModeSepiaAdd : kModeSepia;
}

uint32_t scaleAlpha(uint32_t color, uint32_t alpha) { return (color & 0xffffff) | (((color >> 24) * alpha / 255) << 24); }

// Every channel a * b / 255 (Kanon.exe 0x1400c3e90).
uint32_t multiply(uint32_t a, uint32_t b) {
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) out |= ((((a >> shift) & 0xff) * ((b >> shift) & 0xff)) / 255) << shift;
    return out;
}

// Sine and cosine of the projection's half angle, the polynomials Kanon.exe 0x140283ca0 uses instead of its sinf.
void sinCos(float value, float& sine, float& cosine) {
    constexpr float kTwoPi = 6.283185482025146f, kHalfPi = 1.5707963705062866f, kInvTwoPi = 0.15915493667125702f;
    float turns = kInvTwoPi * value;
    turns = value >= 0.0f ? float(int(turns + 0.5f)) : float(int(turns - 0.5f));
    float y = value - kTwoPi * turns, sign = 1.0f;
    if (y > kHalfPi) {
        y = kPi - y;
        sign = -1.0f;
    } else if (y < -kHalfPi) {
        y = -kPi - y;
        sign = -1.0f;
    }
    float y2 = y * y;
    sine = (((((-2.388985897994189e-08f * y2 + 2.7525561563379597e-06f) * y2 - 0.00019840874301735312f) * y2 + 0.008333330973982811f) * y2 -
             0.16666667163372040f) * y2 + 1.0f) * y;
    cosine = sign * (((((-2.605161455448979e-07f * y2 + 2.47604948526714e-05f) * y2 - 0.0013888378161936998f) * y2 + 0.04166663810610771f) * y2 -
                      0.5f) * y2 + 1.0f);
}

}  // namespace

int modeFromEarly(int mode) {
    constexpr std::array<int8_t, 16> kModes = {kModeOpaque, kModeNormal,   kModeAdd, kModeSubtract, kModeLevel,    kModeLevelAdd, kModeCopy, kModeKeepAlpha,
                                               kModeMask1,  0xb,           0xc,      kModeMaskRev1, 0xe,           0xf,           kModeAlphaMask, kModeYuv};
    return 0 <= mode && mode < 16 ? kModes[size_t(mode)] : -1;
}

float nearestDepth(DrawRules::Shaders shaders) { return shaders == DrawRules::Shaders::LittleBusters ? 0.0f : 0.0010000000474974513f; }

// ---- The shader pairs -----------------------------------------------------------------------------------------------

ShaderPair shaderPair(int index) {
    ShaderPair out;
    if (index < 0 || index >= kProgramCount) return out;
    if (index >= kPairCount) {
        constexpr PixelProgram kExtra[] = {PixelProgram::Fill, PixelProgram::FillAlphaMask, PixelProgram::YuvToAlpha, PixelProgram::YuvToAlphaV,
                                            PixelProgram::Map};
        out.pixel = kExtra[index - kPairCount];
        out.vertex = index == kPairFill ? VertexProgram::Fill : index == kPairMap ? VertexProgram::Map : VertexProgram::Texture;
        out.sampler = index == kPairFill ? 0 : 1;
        return out;
    }
    int effect = index % 22;
    bool palette = index / 22 % 2 != 0;
    out.is3D = index / 44 % 2 != 0;
    out.sampler = uint8_t(index / 88);
    using P = PixelProgram;
    using V = VertexProgram;
    switch (effect) {
        case 0: out.vertex = V::Texture; out.pixel = palette ? P::PaletteNoAlpha : P::NoAlpha; break;
        case 1: out.vertex = V::Texture; out.pixel = palette ? P::Palette : P::Plain; break;
        case 2: out.vertex = V::ColorLevel; out.pixel = palette ? P::PaletteColorLevel : P::ColorLevel; break;
        case 3: case 4: case 5: case 6: case 7: case 8:
            // The wipe masks: no 3D form, and always the point/clamp sampler.
            out.vertex = V::Mask;
            out.pixel = P(int(P::Mask1) + effect - 3);
            out.is3D = false;
            out.sampler = 0;
            break;
        case 9: out.vertex = V::AlphaMask; out.pixel = P::AlphaMask; break;
        case 10: out.vertex = V::AlphaMask; out.pixel = P::AlphaMask2; break;
        case 11:
            out.vertex = V::AlphaMask;
            out.pixel = P::AlphaMaskTone;
            if (out.sampler >= 2) out.sampler = 0;  // texture_2 and texture_3_alphamask_tone really use sampler 0
            break;
        case 12: out.vertex = V::Texture; out.pixel = palette ? P::Palette : P::Yuv; break;
        case 13: out.vertex = V::Texture; out.pixel = palette ? P::Palette : P::Tone; break;
        case 14: out.vertex = V::Texture; out.pixel = palette ? P::PaletteScreen : P::Screen; break;
        case 15: out.vertex = V::Sepia; out.pixel = palette ? P::PaletteSepia : P::Sepia; break;
        case 16: out.vertex = V::Sepia; out.pixel = palette ? P::PaletteSepia : P::SepiaScreen; break;
        case 17: out.vertex = V::Sepia; out.pixel = palette ? P::PaletteSepia : P::ToneSepia; break;
        case 18: out.vertex = V::Sepia; out.pixel = palette ? P::PaletteSepia : P::ToneSepiaScreen; break;
        case 19:
            out.vertex = V::ColorLevel;
            out.pixel = palette ? P::PaletteColorLevelScreen : P::ColorLevelScreen;
            // texture_2_colorlevel_screen is the plain colour level program: its last multiplication is missing.
            if (!palette && out.sampler == 2) out.pixel = P::ColorLevel;
            break;
        case 20: case 21:
            out.vertex = V::AlphaMask;
            out.pixel = effect == 20 ? P::AlphaMask0r : P::AlphaMask0a;
            // texture_1_alphamask0r and 0a read the mask from slot 2, where a draw with a mask puts nothing.
            if (out.sampler == 1) out.pixel = effect == 20 ? P::AlphaMask0rSlot2 : P::AlphaMask0aSlot2;
            break;
    }
    return out;
}

std::array<std::string, 2> shaderNames(int index) {
    if (index < 0 || index >= kProgramCount) return {};
    if (index >= kPairCount) {
        constexpr const char* kExtra[] = {"fill", "fill_alphamask", "yuvtoalpha", "yuvtoalpha_v", "lb_map3d"};
        return {index == kPairFill ? "fill_vs" : index == kPairMap ? "lb_map3d_vs" : "texture2D_vs", std::string(kExtra[index - kPairCount]) + "_ps"};
    }
    constexpr const char* kNames[] = {"noalpha", "", "colorlevel", "mask1", "mask2", "mask3", "maskRev1", "maskRev2", "maskRev3", "alphamask",
                                      "alphamask2", "alphamask_tone", "yuv", "tone", "screen", "sepia", "sepia_screen", "tone_sepia",
                                      "tone_sepia_screen", "colorlevel_screen", "alphamask0r", "alphamask0a"};
    int effect = index % 22;
    bool palette = index / 22 % 2 != 0;
    std::string dimension = index / 44 % 2 ? "3D" : "2D", number = std::to_string(index / 88);
    if (effect >= 3 && effect <= 8) return {"mask_vs", std::string(kNames[effect]) + "_ps"};
    std::string vertex = "texture" + dimension;
    if (effect == 2 || effect == 19) vertex += "_colorlevel";
    if (effect >= 15 && effect <= 18) vertex += "_sepia";
    bool mask = (effect >= 9 && effect <= 11) || effect >= 20;
    if (mask) vertex = dimension == "3D" ? "alphamask3d" : "alphamask";
    std::string pixel = kNames[effect];
    if (palette && !mask) {
        if (effect == 1 || effect == 12 || effect == 13) pixel = "palette";
        else if (effect >= 15 && effect <= 18) pixel = "palette_sepia";
        else pixel = "palette_" + pixel;
    }
    return {vertex + "_vs", "texture_" + number + (pixel.empty() ? "" : "_") + pixel + "_ps"};
}

int vertexStride(VertexProgram program) {
    switch (program) {
        case VertexProgram::Fill: return sizeof(FillVertex);
        case VertexProgram::Texture: return sizeof(TextureVertex);
        case VertexProgram::ColorLevel: return sizeof(LevelVertex);
        case VertexProgram::Sepia: return sizeof(SepiaVertex);
        case VertexProgram::AlphaMask: return sizeof(AlphaMaskVertex);
        case VertexProgram::Mask: return sizeof(MaskVertex);
        case VertexProgram::Map: return sizeof(MapVertex);
    }
    return sizeof(FillVertex);
}

// ---- Matrices -------------------------------------------------------------------------------------------------------

// Kanon.exe 0x14026d3f0, CARTAGRA.exe 0x1402d0ef0, called with a field of view of 30 degrees. The 3D matrix is
// scale(1, -1, 1) * translate(-W/2, H/2, H / (2 tan(fov/2))) * perspective(fov, W/H, 0.001, 60000): a point with z = 0
// lands where the 2D matrix puts it.
Matrices drawMatrices(int width, int height, float nearest) {
    Matrices out;
    float w = float(width), h = float(height);
    out.screen = {2.0f / w, 0, 0, -1.0f,  //
                  0, -2.0f / h, 0, 1.0f,  //
                  0, 0, 1.6666666851961054e-05f, 0,  //
                  0, 0, 0, 1.0f};
    constexpr float kFar = 60000.0f;
    float fov = 30.0f * kPi / 180.0f;
    float sine, cosine;
    sinCos(fov * 0.5f, sine, cosine);
    float yScale = cosine / sine, xScale = yScale / (w / h);
    float range = kFar / (kFar - nearest);
    float tangent = std::tan(fov * 0.5f);
    float moveX = float(-width) * 0.5f, moveY = h * 0.5f, moveZ = h / (tangent + tangent);
    out.perspective = {xScale, 0, 0, moveX * xScale,  //
                       0, -yScale, 0, moveY * yScale,  //
                       0, 0, range, moveZ * range + -range * nearest,  //
                       0, 0, 1.0f, moveZ};
    return out;
}

// ---- Where the picture lands in the window --------------------------------------------------------------------------

// Kanon.exe 0x1402b7310 (step f of the frame), CARTAGRA.exe the same: integer sizes, half pixels allowed for the place.
Letterbox letterbox(int windowWidth, int windowHeight, int width, int height, int menuHeight) {
    Letterbox out;
    int h = width != 0 ? windowWidth * height / width : 0;
    if (h < windowHeight) {
        out.w = windowWidth;
        out.h = h;
        out.x = 0.0f;
        out.y = ((float(windowHeight) - float(h)) - float(menuHeight)) * 0.5f;
    } else {
        out.h = windowHeight - menuHeight;
        out.w = height != 0 ? out.h * width / height : 0;
        out.x = (float(windowWidth) - float(out.w)) * 0.5f;
        out.y = 0.0f;
    }
    out.linear = out.w != width;
    return out;
}

// Kanon.exe 0x140271080 (x), 0x140271140 (y); CARTAGRA.exe 0x1402d4da0, 0x1402d4e60: their full screen branch, which is the
// one with bars. The exe does not cut the fitted size to whole pixels here as letterbox() does, so the two can be a fraction
// of a pixel apart.
PicturePoint windowToPicture(float x, float y, int windowWidth, int windowHeight, int width, int height, int menuHeight) {
    PicturePoint out;
    float w = float(width), rows = float(menuHeight + height), windowW = float(windowWidth), windowH = float(windowHeight);
    float fittedH = rows * windowW / w;
    if (windowH > fittedH) {
        out.x = w * x / windowW;
        out.y = (y - (windowH - fittedH) * 0.5f) * rows / fittedH;
    } else {
        float fittedW = (windowH - float(menuHeight)) * w / float(height);
        out.x = (x - (windowW - fittedW) * 0.5f) * w / fittedW;
        out.y = float(height) * y / windowH;
    }
    return out;
}

// ---- Draw parameters ------------------------------------------------------------------------------------------------

DrawParams::Way DrawParams::way(bool twoLevelModes) const {
    if (mono != 0 || saturation != 0x80 || contrast != 0x80) return Way::Sepia;
    if (color2 == 0) return Way::Plain;
    return mode == kModeKeepAlpha && !twoLevelModes ? Way::Sepia : Way::Level;  // there is no "colour level, keep alpha" blend
}

uint32_t DrawParams::amounts() const { return uint32_t(mono) << 24 | uint32_t(contrast) << 8 | saturation; }

// ---- Canvas: passes -------------------------------------------------------------------------------------------------

Canvas::Canvas(int width, int height, const DrawRules& rules) : width_(width), height_(height), rules_(rules) {}

void Canvas::beginPass(const RenderTarget* target) {
    if (inPass_) endPass();
    pass_ = DrawPass{};
    pass_.target = target ? target->id : 0;
    pass_.width = target ? target->width : width_;
    pass_.height = target ? target->height : height_;
    const SepiaTone& tone = target && target->sepia.color != 0 ? target->sepia : sepia_;
    for (int i = 0; i < 3; ++i) {
        pass_.sepiaColor[i] = float((tone.color >> (8 * i)) & 0xff) / 255.0f;
        pass_.sepiaOffset[i] = float(int8_t(tone.offset >> (8 * i))) / 255.0f;
        pass_.sepiaGamma[i] = float(int8_t(tone.gamma >> (8 * i))) / 255.0f + 1.0f;
    }
    pass_.sepiaColor[3] = pass_.sepiaOffset[3] = pass_.sepiaGamma[3] = 1.0f;
    pass_.maskWidth = rules_.maskWidth;
    inPass_ = true;
    linear_ = textureId_ = effect_ = pairIndex_ = -1;
    textured_ = false;
    is3D_ = false;
    setDepth(target ? target->depth : 1);
    baseZ_ = 60000.0f;
    boundPair_ = kPairFill;
    blend_ = Blend::Off;
    slots_ = {};
    glyphBlock_ = kNoBlock;
    glyphStart_ = glyphNext_ = 0;
}

void Canvas::endPass() {
    if (!inPass_) return;
    flushGlyphs();
    inPass_ = false;
    passes_.push_back(std::move(pass_));
    pass_ = DrawPass{};
}

void Canvas::clear() {
    if (!inPass_ || pass_.target != 0) return;  // the exe clears the back buffer whatever the pass draws into
    DrawCommand command;
    command.kind = DrawCommand::Kind::Clear;
    pass_.commands.push_back(command);
}

void Canvas::resetState() {
    if (!inPass_) return;
    textureId_ = effect_ = pairIndex_ = -1;
    textured_ = false;
    if (regionChanged_) {
        clipRect(0, 0, 0, 0);
        regionChanged_ = false;
    }
    DrawCommand command;
    command.kind = DrawCommand::Kind::Scissor;
    command.scissor = {0, 0, pass_.width, pass_.height};
    pass_.commands.push_back(command);
}

void Canvas::setScissor(int y, int width, int height) {
    if (!inPass_) return;
    DrawCommand command;
    command.kind = DrawCommand::Kind::Scissor;
    command.scissor = {0, y, width, y + height};
    pass_.commands.push_back(command);
}

// ---- Canvas: state --------------------------------------------------------------------------------------------------

bool Canvas::select(const Texture* texture, bool linear, int mode, bool is3D, const Texture* mask, const Texture* tone) {
    int effect = mode & 0xffff;
    int blendMode = (mode >> 16) != 0 ? mode >> 16 : mode;
    if (!inPass_ || !texture || effect > 26) return false;
    if (blendMode < 0 || blendMode > 26) return false;  // the exe would read past its table; no caller gives such a mode
    const Texture& t = texture->render ? texture->render->texture : *texture;
    if (t.id == 0) return false;

    int index = kEffect[size_t(effect)];
    if (t.format == kFormatAlpha) index += 22;
    if (t.format == kFormatIndexed) index += 22;
    if (tone && rules_.tonePlainOnly) {
        if (index == 1) index = 13;
    } else if (tone) {
        if (index == 1) index = 13;
        else if (index == 9) index = 11;
        else if (index == 14) index = 18;
        else if (index == 15) index = 17;
    }
    if (is3D) index += 44;
    if (linear && t.format != kFormatIndexed) index += 88;
    if (t.wrap) index += 176;
    bool alphaMask = mask && mask->format == kFormatIndexed;
    if (alphaMask && (rules_.alphaMaskAllSamplers ? index % 88 == 20 : index == 20)) ++index;

    const int64_t use = t.use ? t.use : t.id;
    bool sameTexture = linear_ == int64_t(linear) && textureId_ == use;
    if (sameTexture && effect_ == effect && (!rules_.cacheCompares3D || is3D_ == is3D)) return true;
    flushGlyphs();
    blend_ = Blend(kBlend[size_t(blendMode)]);
    if (!sameTexture || pairIndex_ != index) {
        boundPair_ = index;
        slots_[0] = t.id;
        if (t.format == kFormatIndexed || (t.format == kFormatAlpha && t.palette != 0)) {
            slots_[1] = mask ? mask->id : 0;
            slots_[2] = t.palette;
        } else if (tone) {
            slots_[1] = mask ? mask->id : 0;
            slots_[2] = tone->id;
        } else if (mask) {
            slots_[1] = mask->id;  // slot 2 keeps what it had
        }
    }
    linear_ = linear;
    textureId_ = use;
    pairIndex_ = index;
    effect_ = effect;
    is3D_ = is3D;
    textured_ = true;
    float scaleX = 1.0f, scaleY = 1.0f;
    if (texture->render) {
        scaleX = texture->scaleX;
        scaleY = texture->scaleY;
    }
    uScale_ = scaleX / float(t.width);
    vScale_ = scaleY / float(t.height);
    return true;
}

bool Canvas::selectFill(int mode, const Texture* texture) {
    if (!inPass_) return false;
    flushGlyphs();
    if (!texture && (mode < 1 || mode > 3)) return false;
    if (!texture && textureId_ == -2 && effect_ == mode) return true;
    if (mode < 0 || mode > 26) return false;
    effect_ = mode;
    blend_ = Blend(kBlend[size_t(mode)]);
    if (texture) {
        boundPair_ = kPairFillAlphaMask;
        slots_ = {texture->id, 0, texture->palette};
        pairIndex_ = 22;
        textureId_ = texture->use ? texture->use : texture->id;
        textured_ = true;
        uScale_ = texture->scaleX / float(texture->width);
        vScale_ = texture->scaleY / float(texture->height);
    } else if (textureId_ != -2) {
        boundPair_ = kPairFill;
        textureId_ = -2;
        pairIndex_ = -1;
        textured_ = false;
    }
    return true;
}

void Canvas::selectMap(const Texture* texture, const MapLight& light) {
    if (!inPass_ || !texture) return;
    flushGlyphs();
    const Texture& t = texture->render ? texture->render->texture : *texture;
    blend_ = Blend::Normal;
    boundPair_ = kPairMap;
    slots_[0] = t.id;
    textureId_ = t.use ? t.use : t.id;
    pairIndex_ = -1;
    effect_ = -3;  // the exe's 0x11, which no picture has there
    textured_ = true;
    uScale_ = 1.0f / float(t.width);
    vScale_ = 1.0f / float(t.height);
    pass_.lights.push_back(light);
}

void Canvas::setDepth(int state) { depth_ = state >= 1 && state <= 4 ? state : 1; }

void Canvas::overridePair(int pair, Blend blend) {
    boundPair_ = pair;
    blend_ = blend;
}

void Canvas::forgetTexture() {
    linear_ = 0;
    textureId_ = -1;
}

// ---- Canvas: raw draws ----------------------------------------------------------------------------------------------

uint32_t Canvas::allocate(size_t bytes) {
    // The exe's ring (0x600000 bytes) hands out 64-byte steps and starts over when full; a pass here has all it needs.
    size_t offset = (pass_.vertices.size() + 63) & ~size_t(63);
    pass_.vertices.resize(offset + bytes);
    return uint32_t(offset);
}

void Canvas::draw(Topology topology, uint32_t offset, int count) {
    if (!inPass_ || offset == DrawParams::kNoVertices) return;
    DrawCommand command;
    command.topology = topology;
    command.blend = blend_;
    command.depth = Depth(depth_);
    command.pair = uint16_t(boundPair_);
    command.texture = slots_;
    command.offset = offset;
    command.count = uint32_t(count == 0 ? 1 : count);
    if (boundPair_ == kPairMap) command.light = uint32_t(pass_.lights.size()) - 1;
    static constexpr int kVertices[] = {4, 3, 4, 2};
    size_t end = offset + size_t(command.count) * size_t(kVertices[int(topology)]) * size_t(vertexStride(shaderPair(boundPair_).vertex));
    if (end > pass_.vertices.size()) pass_.vertices.resize(end);
    pass_.commands.push_back(command);
}

// ---- Canvas: the clip region ----------------------------------------------------------------------------------------
//
// A region is a rectangle (or triangles) of colour 0 drawn with a depth nearer by 10, everything after it with a depth
// nearer by 9 that has to be greater or equal: it passes inside the new region and fails everywhere else.

void Canvas::clipRect(int x, int y, int w, int h) {
    if (x == 0 && y == 0 && ((w == 0 && h == 0) || (w == width_ && h == height_))) {
        setDepth(0);
        w = width_;
        h = height_;
    } else {
        if (origin().task) {
            x = int(origin().x + float(x));
            y = int(origin().y + float(y));
        }
        baseZ_ += -10.0f;
        setDepth(1);
        fillRect(float(x), float(y), float(w), float(h), 0, kModeNormal);
        setDepth(2);
        baseZ_ += 1.0f;
    }
    region_ = saved_ = saved2_ = Region{x, y, w, h};
    regionChanged_ = true;
}

void Canvas::clipRectAgain(int x, int y, int w, int h) {
    Region want{x, y, w, h};
    if (want == Region{}) {
        want = saved_;
        if (want == Region{0, 0, width_, height_}) want = saved2_;
        if (want == Region{}) want = Region{0, 0, width_, height_};
    }
    if (want == region_) return;  // the region as given is compared with the moved one: a moved task draws it every time
    regionChanged_ = true;
    if (want == Region{0, 0, width_, height_}) {
        setDepth(0);
        region_ = want;
        return;
    }
    if (want == Region{-1, -1, -1, -1}) want = Region{0, 0, width_, height_};  // 0x14017d71c
    if (origin().task) {
        want.x = int(origin().x + float(want.x));
        want.y = int(origin().y + float(want.y));
    }
    baseZ_ += -10.0f;
    setDepth(1);
    if (want.x + want.w > width_) want.w = width_ - want.x;
    if (want.y + want.h > height_) want.h = height_ - want.y;
    fillRect(float(want.x), float(want.y), float(want.w), float(want.h), 0, kModeNormal);
    region_ = want;
    baseZ_ += 1.0f;
    setDepth(2);
}

void Canvas::clipShape(int kind, int x, int y, int w, int h) {
    if (kind == 0) {
        clipRect(0, 0, 0, 0);
        return;
    }
    const int W = width_, H = height_;
    using Point = std::array<int, 2>;
    std::vector<Point> points;
    // The numbers are the exe's own, made for a 1280 x 720 screen.
    switch (kind) {
        case 1: points = {{x, y}, {x + 773, y}, {x, H + y}, {x + 773, y}, {x, H + y}, {x + 506, H + y}}; break;
        case 2: points = {{W + x, y}, {x + 773, y}, {W + x, H + y}, {x + 773, y}, {W + x, H + y}, {x + 506, H + y}}; break;
        case 5: points = {{x, y}, {H + x, y}, {x, H + y}}; break;
        case 6: points = {{x, 0}, {x + 320, 0}, {x, H}, {x + 320, 0}, {x, H}, {x + 480, H}}; break;
        case 7: points = {{x + 320, 0}, {x + 960, 0}, {x + 480, H}, {x + 960, 0}, {x + 800, H}, {x + 480, H}}; break;
        case 8: points = {{W + x, 0}, {x + 960, 0}, {W + x, H}, {x + 960, 0}, {W + x, H}, {x + 800, H}}; break;
        case 9: points = {{W + x, y}, {W - H + x, y}, {W + x, H + y}}; break;
        case 10: points = {{x, y + 433}, {x, H + y}, {W + x, H + y}, {x, y + 433}, {W + x, y + 289}, {W + x, H + y}}; break;
        default: break;
    }
    bool drawn = false;
    auto begin = [&] {
        baseZ_ += -10.0f;
        setDepth(1);
        drawn = true;
        return selectFill(kModeNormal);
    };
    if (!points.empty()) {
        begin();
        uint32_t at = allocate(points.size() * sizeof(FillVertex));
        for (size_t i = 0; i < points.size(); ++i)
            put(at + uint32_t(i * sizeof(FillVertex)), FillVertex{0, float(points[i][0]), float(points[i][1]), baseZ_});
        drawTriangles(at, int(points.size() / 3));
    } else if (kind == 3 || kind == 4) {
        begin();
        float cx = float(x), cy = float(y), rx = float(w), ry = float(h);
        if (origin().task) {
            cx += origin().x;
            cy += origin().y;
        }
        int count = std::max(16, int(std::max(ry, rx) * kPi * 0.25f));
        float half = float(unsigned(count) >> 1);
        uint32_t at = allocate(size_t(count) * 3 * sizeof(FillVertex));
        auto edge = [&](int i) {
            float angle = float(i) * kPi / half;
            return FillVertex{0, std::sin(angle) * rx + cx, cy - std::cos(angle) * ry, baseZ_};
        };
        for (int i = 0; i < count; ++i) {
            uint32_t p = at + uint32_t(size_t(i) * 3 * sizeof(FillVertex));
            put(p, FillVertex{0, cx, cy, baseZ_});
            put(p + 16, edge(i));
            put(p + 32, edge(i + 1));
        }
        drawTriangles(at, count);
    } else if (kind >= 12 && size_t(kind - 12) < polygons_.size()) {
        begin();
        const std::vector<float>& list = polygons_[size_t(kind - 12)];
        size_t count = list.size() / 2;
        uint32_t at = allocate(std::max<size_t>(count, 3) * sizeof(FillVertex));
        for (size_t i = 0; i < count; ++i)
            put(at + uint32_t(i * sizeof(FillVertex)), FillVertex{0, float(x) + list[2 * i], float(y) + list[2 * i + 1], baseZ_});
        drawTriangles(at, int(count / 3));
    }
    if (drawn) {
        baseZ_ += 1.0f;
        setDepth(2);
    }
    saved_ = Region{-1, -1, -1, -1};
    regionChanged_ = true;
}

void Canvas::clipTriangles(const std::vector<std::array<float, 3>>& points) {
    baseZ_ += -10.0f;
    setDepth(1);
    selectFill(kModeNormal);
    std::vector<std::array<float, 3>> list = points;
    if (list.size() == 4) list = {points[0], points[1], points[2], points[1], points[2], points[3]};
    if (list.empty() || list.size() % 3 != 0) {  // the exe leaves everything as it is here, the depth, too
        regionChanged_ = true;
        return;
    }
    uint32_t at = allocate(list.size() * sizeof(FillVertex));
    for (size_t i = 0; i < list.size(); ++i) put(at + uint32_t(i * sizeof(FillVertex)), FillVertex{0, list[i][0], list[i][1], baseZ_});
    drawTriangles(at, int(list.size() / 3));
    baseZ_ += 1.0f;
    setDepth(2);
    region_ = Region{-1, -1, -1, -1};
    regionChanged_ = true;
}

void Canvas::applyClip(const DrawParams& p) {
    if (p.clipKind == -1) {
        // CARTAGRA.exe 0x1401af080 only: back to the region the last clipRect() has set.
        if (rules_.noClipResets && !(region_ == Region{0, 0, width_, height_})) clipRectAgain(0, 0, 0, 0);
        return;
    }
    if (p.clipKind == 0) clipRectAgain(p.clip[0], p.clip[1], p.clip[2], p.clip[3]);
    else if (p.clipKind == 11) clipTriangles(p.clipTriangles);
    else clipShape(p.clipKind, p.clip[0], p.clip[1], p.clip[2], p.clip[3]);
}

void Canvas::applyDepth(const DrawParams& p) {
    if (p.depthMode == 2) setDepth(1);
    else if (p.depthMode >= 0) setDepth(p.depthMode == 0 ? 1 : 2);
}

// ---- Canvas: pictures -----------------------------------------------------------------------------------------------

// One rectangle of the way the picture draws, as four vertices (top left, top right, bottom left, bottom right) in the layout of the selected programs.
struct Canvas::Corners {
    float x[4], y[4], z[4], u[4], v[4];
    uint32_t color[4];
};

namespace {

size_t strideOf(DrawParams::Way way) {
    return way == DrawParams::Way::Plain ? sizeof(TextureVertex) : way == DrawParams::Way::Level ? sizeof(LevelVertex) : sizeof(SepiaVertex);
}

}  // namespace

void Canvas::putVertex(uint32_t offset, DrawParams::Way way, const DrawParams& p, float x, float y, float z, float u, float v, uint32_t color) {
    switch (way) {
        case DrawParams::Way::Plain: put(offset, TextureVertex{u, v, color, x, y, z}); break;
        case DrawParams::Way::Level: put(offset, LevelVertex{u, v, color, p.color2, x, y, z}); break;
        case DrawParams::Way::Sepia: put(offset, SepiaVertex{x, y, z, u, v, color, p.amounts(), p.color2}); break;
    }
}

void Canvas::putCorners(uint32_t offset, DrawParams::Way way, const DrawParams& p, const Corners& c) {
    for (uint32_t i = 0; i < 4; ++i)
        putVertex(offset + i * uint32_t(strideOf(way)), way, p, c.x[i], c.y[i], c.z[i], c.u[i], c.v[i], c.color[i]);
}

void Canvas::setSource(Corners& c, const DrawParams& p, float u, float v, float sw, float sh) const {
    float left = u * uScale_, right = (u + sw) * uScale_, top = v * vScale_, bottom = (v + sh) * vScale_;
    if (p.flip & 0x09) std::swap(left, right);
    if (p.flip & 0x12) std::swap(top, bottom);
    for (int i = 0; i < 4; ++i) {
        c.u[i] = i & 1 ? right : left;
        c.v[i] = i & 2 ? bottom : top;
    }
}

namespace {

void setPlace(float* xs, float* ys, float* zs, float x, float y, float w, float h, float z) {
    for (int i = 0; i < 4; ++i) {
        xs[i] = i & 1 ? x + w : x;
        ys[i] = i & 2 ? y + h : y;
        zs[i] = z;
    }
}

}  // namespace

// Kanon.exe 0x14014bbb0, CARTAGRA.exe 0x1401a8b10.
void Canvas::drawRect(const DrawParams& p, float x, float y, float w, float h, float u, float v, float sw, float sh) {
    const float clipW = float(width_), clipH = float(height_);
    if (!(x + w >= 0.0f) || !(clipW > x) || !(y + h >= 0.0f) || !(clipW > y)) return;  // y against the WIDTH, as the exe does
    if (solid(p.pictureId)) {
        if (w == float(width_) && h == float(height_) && p.clipKind != -1) {
            clipShape(0, 0, 0, 0, 0);
            applyClip(p);
        } else if (region_.w != 0 || region_.h != 0) {
            applyClip(p);
        }
        applyDepth(p);
        fillSolid(p.pictureId, p.color, x, y, w, h, p.mode);
        return;
    }
    if (w == sw && h == sh && p.flip == 0) {  // not scaled: cut to the screen, so that no texel is sampled twice at the edge
        float right = x + w, bottom = y + h;
        if (x < 0.0f && right > 0.0f) {
            u -= x;
            w = sw = right;
            x = 0.0f;
        }
        if (y < 0.0f && bottom > 0.0f) {
            v -= y;
            h = sh = bottom;
            y = 0.0f;
        }
        if (x + w > clipW) w = sw = clipW - x;
        if (y + h > clipH) h = sh = clipH - y;
    }
    applyClip(p);
    DrawParams::Way way = p.way(rules_.twoLevelModes);
    int mode = p.mode;
    if (way != DrawParams::Way::Plain) mode = (way == DrawParams::Way::Level ? levelMode(p.mode, rules_) : sepiaMode(p.mode)) | (p.mode == kModeCopy && !rules_.twoLevelModes ? kModeCopyBlend : 0);
    if (!select(p.texture, p.linear, mode, false, nullptr, p.toneTexture())) return;
    Corners c;
    setPlace(c.x, c.y, c.z, x, y, w, h, float(p.zOffset) + baseZ_);
    setSource(c, p, u, v, sw, sh);
    std::copy(p.color.begin(), p.color.end(), c.color);
    uint32_t at = allocate(4 * strideOf(way));
    putCorners(at, way, p, c);
    applyDepth(p);
    drawQuads(at);
}

// Kanon.exe 0x14014c480, CARTAGRA.exe 0x1401a93f0. It has no copy or keep-alpha forms of the coloured ways.
void Canvas::drawRect(const DrawParams& p, float x, float y, float w, float h, float u, float v, float sw, float sh,
                      const std::array<uint32_t, 4>& colors) {
    applyClip(p);
    if (!(x + w >= 0.0f) || !(float(width_) > x) || !(y + h >= 0.0f) || !(float(height_) > y)) return;
    if (solid(p.pictureId)) {
        fillSolid(p.pictureId, colors, x, y, w, h, p.mode);
        return;
    }
    DrawParams::Way way = p.way(rules_.twoLevelModes);
    if (way == DrawParams::Way::Sepia && p.mono == 0 && p.saturation == 0x80 && p.contrast == 0x80) way = DrawParams::Way::Level;
    int mode = way == DrawParams::Way::Plain ? p.mode : way == DrawParams::Way::Level ? levelMode(p.mode, rules_) : int(kModeSepia);
    if (!select(p.texture, p.linear, mode, false, nullptr, p.toneTexture())) return;
    Corners c;
    setPlace(c.x, c.y, c.z, x, y, w, h, float(p.zOffset) + baseZ_);
    setSource(c, p, u, v, sw, sh);
    std::copy(colors.begin(), colors.end(), c.color);
    uint32_t at = allocate(4 * strideOf(way));
    putCorners(at, way, p, c);
    applyDepth(p);
    drawQuads(at);
}

// Kanon.exe 0x1401512a0, CARTAGRA.exe 0x1401ae2f0.
void Canvas::drawCorners(const DrawParams& p, const std::array<float, 12>& points, float u, float v, float sw, float sh, bool is3D) {
    applyClip(p);
    float minX = points[0], maxX = points[0], minY = points[1], maxY = points[1];
    for (int i = 1; i < 4; ++i) {
        minX = std::min(minX, points[size_t(3 * i)]);
        maxX = std::max(maxX, points[size_t(3 * i)]);
        minY = std::min(minY, points[size_t(3 * i + 1)]);
        maxY = std::max(maxY, points[size_t(3 * i + 1)]);
    }
    if (p.clip[2] != 0 && p.clip[3] != 0) {
        int left = p.clip[0] + int(origin().x), top = p.clip[1] + int(origin().y);
        if (float(p.clip[2] + left) <= minX || float(p.clip[3] + top) <= minY || maxX < float(left) || maxY < float(top)) return;
    } else if (float(width_) <= minX || float(height_) <= minY || maxX < 0.0f || maxY < 0.0f) {
        return;
    }
    Corners c;
    for (size_t i = 0; i < 4; ++i) {
        c.x[i] = points[3 * i];
        c.y[i] = points[3 * i + 1];
        c.z[i] = is3D ? points[3 * i + 2] : float(p.zOffset) + baseZ_;
        c.color[i] = p.color[i];
    }
    if (const Solid* s = solid(p.pictureId)) {
        // The exe does not look at the answer; with a picture's programs still set it would draw rubbish.
        if (!selectFill(p.mode) && textured_) return;
        uint32_t at = allocate(4 * sizeof(FillVertex));
        for (uint32_t i = 0; i < 4; ++i) {
            uint32_t color = (s->color & 0xffffff) | ((p.color[i] >> 24) * (s->color >> 24) / 255) << 24;
            put(at + i * 16, FillVertex{color, c.x[i], c.y[i], float(p.zOffset) + baseZ_});
        }
        applyDepth(p);
        drawQuads(at);
        return;
    }
    DrawParams::Way way = p.way(rules_.twoLevelModes);
    int mode = p.mode;
    if (way != DrawParams::Way::Plain) mode = (way == DrawParams::Way::Level ? levelMode(p.mode, rules_) : sepiaMode(p.mode)) | (p.mode == kModeCopy && !rules_.twoLevelModes ? kModeCopyBlend : 0);
    if (!select(p.texture, p.linear, mode, is3D, nullptr, p.toneTexture())) return;
    setSource(c, p, u, v, sw, sh);
    if (way == DrawParams::Way::Sepia && is3D) {  // a slip both exes share: the lower corners take the wrong colours
        c.color[2] = p.color[1];
        c.color[3] = p.color[2];
    }
    uint32_t at = allocate(4 * strideOf(way));
    putCorners(at, way, p, c);
    applyDepth(p);
    drawQuads(at);
}

// Kanon.exe 0x140152180, CARTAGRA.exe 0x1401af160.
bool Canvas::selectFor(const DrawParams& p) {
    bool ok;
    if (uint32_t(p.pictureId) >= 65000) {
        ok = selectFill(p.mode);
    } else {
        int mode = p.color2 != 0 ? levelMode(p.mode, rules_) : p.mode == kModeNormal && p.mono != 0 ? int(kModeSepia) : p.mode;
        ok = select(p.texture, p.linear, mode, false, nullptr, p.toneTexture());
    }
    if (ok) applyDepth(p);
    return ok;
}

// ---- Canvas: batches ------------------------------------------------------------------------------------------------

// Kanon.exe 0x14014cbe0, CARTAGRA.exe 0x1401a9b50.
bool Canvas::beginBatch(DrawParams& p, const Texture* texture, int count) {
    p.batch = {DrawParams::kNoVertices, DrawParams::kNoVertices, DrawParams::kNoVertices};
    p.used = 0;
    p.batchKind = -1;
    DrawParams::Way way = p.way(rules_.twoLevelModes);
    int mode = way == DrawParams::Way::Plain   ? p.mode
               : way == DrawParams::Way::Level ? levelMode(p.mode, rules_)
                                               : sepiaMode(p.mode) | (p.mode == kModeCopy ? kModeCopyBlend : 0);
    if (!texture || !select(texture, p.linear, mode, false, nullptr, p.toneTexture())) return false;
    int vertices = count * 4;
    if (vertices == 0) return true;
    p.batch[size_t(way)] = allocate(size_t(vertices) * strideOf(way));
    p.capacity = vertices;
    return true;
}

void Canvas::drawPending(DrawParams& p) {
    for (int way = 2; way >= 0; --way) {  // the exe looks at all three, sepia first; one of them has vertices at most
        if (p.batchKind == 0) drawLines(p.batch[size_t(way)], p.used / 2);
        if (p.batchKind == 1) drawQuads(p.batch[size_t(way)], p.used / 4);
    }
    p.batchKind = -1;
    p.batch = {DrawParams::kNoVertices, DrawParams::kNoVertices, DrawParams::kNoVertices};
    p.capacity = 0;
}

// Kanon.exe 0x14014cde0, CARTAGRA.exe 0x1401a9d50.
void Canvas::endBatch(DrawParams& p) { drawPending(p); }

// Room for `count` vertices in the batch, or kNoVertices when it is full, absent or holds the other kind.
uint32_t Canvas::takeBatch(DrawParams& p, DrawParams::Way way, int count) {
    uint32_t base = p.batch[size_t(way)];
    if (base == DrawParams::kNoVertices || p.used + count > p.capacity) return DrawParams::kNoVertices;
    uint32_t at = base + uint32_t(size_t(p.used) * strideOf(way));
    p.used += count;
    return at;
}

// What a rectangle does at the end of Kanon.exe 0x14014f680 (CARTAGRA.exe 0x1401ac690) and 0x14014cec0 (0x1401a9e30). The
// exe decides anew whether to draw what it has just put into the batch, with a different test in each branch, and some of
// those tests are wrong: a rectangle can be drawn at once AND again with the batch. That shows (half-transparent
// pixels are blended twice), so it is kept.
void Canvas::batchRect(DrawParams& p, uint32_t topLeft, uint32_t topRight, uint32_t bottomLeft, uint32_t bottomRight, float x, float y, float w,
                       float h, float u, float v, float sw, float sh) {
    putBatch(p, {topLeft, topRight, bottomLeft, bottomRight}, x, y, w, h, u, v, sw, sh, false);
}

void Canvas::batchColumn(DrawParams& p, uint32_t topLeft, uint32_t topRight, uint32_t bottomLeft, uint32_t bottomRight, float x, float y, float w,
                         float h, float u, float v, int sourceHeight) {
    putBatch(p, {topLeft, topRight, bottomLeft, bottomRight}, x, y, w, h, u, v, 1.0f, float(sourceHeight), true);
}

void Canvas::putBatch(DrawParams& p, const std::array<uint32_t, 4>& color, float x, float y, float w, float h, float u, float v, float sw, float sh,
                      bool column) {
    if (!textured_) return;
    applyDepth(p);
    using Way = DrawParams::Way;
    // The exe forgets mode 9 here and would write the wrong layout for it; way() keeps to the layout beginBatch chose.
    const Way way = p.way(rules_.twoLevelModes);
    const float z = float(p.zOffset) + baseZ_;
    const size_t stride = strideOf(way);
    bool horizontal = h == 1.0f && sh == 1.0f, vertical = column ? w == 1.0f : w == 1.0f && sw == 1.0f;
    if (column && way == Way::Plain && vertical) horizontal = false;  // this one branch looks at the width first
    if (horizontal || vertical) {
        // A line, not a rectangle: one pixel wide, through the pixels' middles.
        if (horizontal && way == Way::Plain && !column && w == 0.0f) w = sw = 1.0f;
        bool take = horizontal ? p.batchKind < 1 : (column && way == Way::Plain ? p.batchKind < 1 : true);
        uint32_t at = take ? takeBatch(p, way, 2) : DrawParams::kNoVertices;
        if (at == DrawParams::kNoVertices) at = allocate(2 * stride);
        else if (p.batchKind < 0) p.batchKind = !horizontal && way == Way::Sepia && !column ? 1 : 0;  // 1 = quads: a slip, two lines become one
        if (horizontal) {
            // The plain way gives the right end the BOTTOM LEFT colour, the other two the top right one.
            putVertex(at, way, p, x, y + 0.5f, z, u * uScale_, (v + 0.5f) * vScale_, color[0]);
            putVertex(at + uint32_t(stride), way, p, x + w, y + 0.5f, z, (u + sw) * uScale_, (v + 0.5f) * vScale_, color[way == Way::Plain ? 2 : 1]);
        } else {
            // The coloured ways forget the source's left edge at the lower end: u = 1 texel (all columns of the picture lean
            // over to its first one).
            float lowerU = way == Way::Plain ? (u + 0.5f) * uScale_ : way == Way::Level && !column ? (u + 0.5f) * uScale_ : sw * uScale_;
            putVertex(at, way, p, x + 0.5f, y, z, (u + 0.5f) * uScale_, v * vScale_, color[0]);
            putVertex(at + uint32_t(stride), way, p, x + 0.5f, y + h, z, lowerU, (v + sh) * vScale_, color[way == Way::Plain ? 1 : 2]);
        }
        if (column && way == Way::Plain) {
            if (p.batchKind == 0 && p.batch[0] != DrawParams::kNoVertices && p.used + 2 <= p.capacity) return;
            drawPending(p);
            drawLines(at);
            return;
        }
        bool pending = false;
        if (way == Way::Plain) pending = p.batch[0] != DrawParams::kNoVertices && p.used <= p.capacity;
        else if (way == Way::Level) pending = p.batch[1] != DrawParams::kNoVertices && (horizontal ? p.used : p.used + 2) <= p.capacity;
        else pending = p.batch[1] != DrawParams::kNoVertices && p.used <= p.capacity;  // the sepia way looks at the wrong batch
        if (!pending) drawLines(at);
        return;
    }
    uint32_t at = p.batchKind < 0 || p.batchKind == 1 ? takeBatch(p, way, 4) : DrawParams::kNoVertices;
    if (at == DrawParams::kNoVertices) {
        drawPending(p);
        at = allocate(4 * stride);
    } else if (p.batchKind < 0) {
        p.batchKind = 1;
    }
    Corners c;
    setPlace(c.x, c.y, c.z, x, y, w, h, z);
    float left = u * uScale_, right = (u + sw) * uScale_, top = v * vScale_, bottom = (v + sh) * vScale_;
    for (int i = 0; i < 4; ++i) {
        c.u[i] = i & 1 ? right : left;
        c.v[i] = i & 2 ? bottom : top;
        c.color[i] = color[size_t(i)];
    }
    putCorners(at, way, p, c);
    bool pending = false;
    if (p.batchKind == 1) {
        if (way == Way::Plain) pending = p.batch[0] != DrawParams::kNoVertices && (column ? p.used + 4 : p.used) <= p.capacity;
        else pending = p.batch[1] != DrawParams::kNoVertices && p.used + 4 <= p.capacity;  // again the wrong batch for sepia
    }
    if (!pending) drawQuads(at);
}

// The only one of the three that turns the source round by p.flip. What it has put into the batch it draws at once, too, unless the batch
// is one of the plain way (the same kind of slip as in putBatch()).
void Canvas::batchCorners(DrawParams& p, uint32_t color, const std::array<float, 12>& points, float u, float v, float sw, float sh) {
    if (!textured_) return;
    applyDepth(p);
    const DrawParams::Way way = p.way(rules_.twoLevelModes);
    uint32_t at = p.batchKind < 0 || p.batchKind == 1 ? takeBatch(p, way, 4) : DrawParams::kNoVertices;
    if (at == DrawParams::kNoVertices) {
        drawPending(p);
        at = allocate(4 * strideOf(way));
    } else if (p.batchKind < 0) {
        p.batchKind = 1;
    }
    Corners c;
    for (size_t i = 0; i < 4; ++i) {
        c.x[i] = points[3 * i];
        c.y[i] = points[3 * i + 1];
        c.z[i] = float(p.zOffset) + baseZ_;
        c.color[i] = color;
    }
    setSource(c, p, u, v, sw, sh);
    putCorners(at, way, p, c);
    if (p.batchKind != 1 || p.batch[0] == DrawParams::kNoVertices || p.used + 4 > p.capacity) drawQuads(at);
}

// ---- Canvas: plain colours ------------------------------------------------------------------------------------------

void Canvas::fillRect(float x, float y, float w, float h, uint32_t color, int mode) { fillCorners(x, y, w, h, {color, color, color, color}, mode); }

void Canvas::fillCorners(float x, float y, float w, float h, const std::array<uint32_t, 4>& colors, int mode) {
    if (!selectFill(mode)) return;
    uint32_t at = allocate(4 * sizeof(FillVertex));
    for (uint32_t i = 0; i < 4; ++i) put(at + i * 16, FillVertex{colors[i], i & 1 ? x + w : x, i & 2 ? y + h : y, baseZ_});
    drawQuads(at);
}

void Canvas::toTask(float& x, float& y, float& w, float& h) const {
    const Origin at = origin();
    if (!at.task) return;
    x += at.x;
    y += at.y;
    if (at.width == 0) return;
    x = float(width_) * x / float(at.width);
    y = float(height_) * y / float(at.height);
    w = float(width_) * w / float(at.width);
    h = float(height_) * h / float(at.height);
}

void Canvas::fillRectAtTask(float x, float y, float w, float h, uint32_t color, int mode) {
    toTask(x, y, w, h);
    fillRect(x, y, w, h, color, mode);
}

void Canvas::fillRectAtTask(float x, float y, float w, float h, const std::array<uint32_t, 4>& colors, int mode) {
    toTask(x, y, w, h);
    fillCorners(x, y, w, h, colors, mode);
}

void Canvas::lineAtTask(float x1, float y1, float x2, float y2, uint32_t color) {
    if (const Origin at = origin(); at.task) {
        x1 += at.x;
        y1 += at.y;
        x2 += at.x;
        y2 += at.y;
    }
    if (!selectFill(kModeNormal)) return;
    uint32_t at = allocate(2 * sizeof(FillVertex));
    put(at, FillVertex{color, x1 + 0.5f, y1 + 0.5f, baseZ_});
    put(at + 16, FillVertex{color, x2 + 0.5f, y2 + 0.5f, baseZ_});
    drawLines(at);
}

// All its lines are one draw, and their ends lie on the pixels' corners (lineAtTask adds half a pixel).
void Canvas::circleAtTask(float x, float y, float radius, uint32_t color) {
    if (const Origin at = origin(); at.task) {
        x += at.x;
        y += at.y;
    }
    constexpr float kPi = 3.1415927f;                                  // 0x7bf930
    const int lines = std::max(static_cast<int>(radius * kPi * 0.25f), 0x10);  // 0x7bf4d0
    if (!selectFill(kModeNormal)) return;
    const uint32_t from = allocate(static_cast<uint32_t>(lines) * 2 * sizeof(FillVertex));
    float before = 0.0f;
    const auto place = [&](float angle) {
        return FillVertex{color, static_cast<float>(std::cos(static_cast<double>(angle))) * radius + x,
                          y - static_cast<float>(std::sin(static_cast<double>(angle))) * radius, baseZ_};
    };
    for (int i = 1; i <= lines; ++i) {
        const float angle = static_cast<float>(i) * kPi / static_cast<float>(lines / 2);
        const uint32_t at = from + static_cast<uint32_t>(i - 1) * 32;
        put(at, place(before));
        put(at + 16, place(angle));
        before = angle;
    }
    drawLines(from, lines);
}

const Canvas::Solid* Canvas::solid(int id) const {
    for (const Solid& s : solids_)
        if (s.id == id) return &s;
    return nullptr;
}

bool Canvas::fillSolid(int id, const std::array<uint32_t, 4>& colors, float x, float y, float w, float h, int mode) {
    const Solid* s = solid(id);
    if (!s) return false;
    if (w == 0.0f) w = float(s->width);
    if (h == 0.0f) h = float(s->height);
    fillCorners(x, y, w, h, {multiply(colors[0], s->color), multiply(colors[1], s->color), multiply(colors[2], s->color), multiply(colors[3], s->color)},
                mode);
    return true;
}

bool Canvas::fillSolid(int id, uint8_t alpha, float x, float y, float w, float h) {
    const Solid* s = solid(id);
    if (!s) return false;
    if (w == 0.0f) w = float(s->width);
    if (h == 0.0f) h = float(s->height);
    fillRect(x, y, w, h, scaleAlpha(s->color, alpha), kModeNormal);
    return true;
}

// ---- Canvas: text ---------------------------------------------------------------------------------------------------

void Canvas::glyph(const Texture* atlas, int mode, const std::array<uint32_t, 4>& colors, float x, float y, float w, float h, float u, float v,
                   float sw, float sh, const Slant* slant) {
    if (origin().task) {
        x += origin().x;
        y += origin().y;
    }
    if (0.0f > x + w || x > float(width_) || 0.0f > y + h || y > float(height_)) return;
    bool leaning = slant && !std::isnan(slant->y);
    bool linear = w != sw || h != sh || glyphMatrixOn_ || leaning;
    // The exe adds the glyph whatever select says; only a missing atlas makes it say no.
    if (!select(atlas, linear, mode, false)) return;
    addGlyph(colors, x, y, w, h, uScale_ * u, vScale_ * v, uScale_ * sw, vScale_ * sh, slant);
}

void Canvas::addGlyph(const std::array<uint32_t, 4>& colors, float x, float y, float w, float h, float u, float v, float sw, float sh,
                      const Slant* slant) {
    if (!inPass_) return;
    if (0.0f > x + w || x > float(width_) || 0.0f > y + h || y > float(height_)) return;
    constexpr int kBlockVertices = 0x18000 / int(sizeof(TextureVertex));
    if (glyphNext_ >= 0xffe) {
        flushGlyphs();
        glyphStart_ = glyphNext_ = 0;
        glyphBlock_ = kNoBlock;
    }
    if (glyphBlock_ == kNoBlock) glyphBlock_ = allocate(kBlockVertices * sizeof(TextureVertex));
    float top = 0.0f, bottom = 0.0f;
    if (slant && !std::isnan(slant->y) && !std::isnan(slant->x)) {
        top = (slant->y - y) * 0.30000001192092896f - slant->x * 0.09090909361839294f;
        bottom = (slant->y - y - h) * 0.30000001192092896f - slant->x * 0.09090909361839294f;
    }
    float xs[4] = {top + x, x + w + top, bottom + x, x + w + bottom};
    float ys[4] = {y, y, y + h, y + h};
    for (int i = 0; i < 4; ++i) {
        if (glyphMatrixOn_) {
            const auto& m = glyphMatrix_.m;
            float moved = xs[i] * m[0][0] + ys[i] * m[1][0] + baseZ_ * m[2][0] + m[3][0];
            ys[i] = moved * m[0][1] + ys[i] * m[1][1] + baseZ_ * m[2][1] + m[3][1];
            xs[i] = moved;
        }
        put(glyphBlock_ + uint32_t(size_t(glyphNext_ + i) * sizeof(TextureVertex)),
            TextureVertex{i & 1 ? u + sw : u, i & 2 ? v + sh : v, colors[size_t(i)], xs[i], ys[i], baseZ_});
    }
    glyphNext_ += 4;
}

void Canvas::flushGlyphs() {
    if (!inPass_ || glyphStart_ == glyphNext_) return;
    int start = glyphStart_;
    glyphStart_ = glyphNext_;
    drawQuads(glyphBlock_ + uint32_t(size_t(start) * sizeof(TextureVertex)), (glyphNext_ - start) / 4);
}

void Canvas::setGlyphMatrix(const GlyphMatrix* matrix) {
    glyphMatrixOn_ = matrix != nullptr;
    if (matrix) glyphMatrix_ = *matrix;
}

// ---- Reading a picture back -----------------------------------------------------------------------------------------

// Kanon.exe 0x140273af0: the rows a letterboxed picture fills, or its columns.
CropRect withoutLetterbox(int shownWidth, int shownHeight, int width, int height, int menuHeight) {
    CropRect out{0, 0, shownWidth, shownHeight};
    if (float(shownWidth) / float(shownHeight) <= float(width) / float(height)) {
        out.h = shownWidth * height / width;
        out.y = (shownHeight - out.h - menuHeight) / 2;
    } else {
        out.w = shownHeight * width / height;
        out.x = (shownWidth - out.w) / 2;
    }
    return out;
}

std::vector<uint8_t> toDib24(const std::vector<uint8_t>& rgba, int width, const CropRect& crop) {
    size_t pitch = (size_t(crop.w) * 3 + 3) & ~size_t(3);
    std::vector<uint8_t> out(pitch * size_t(crop.h));
    for (int row = 0; row < crop.h; ++row) {
        const uint8_t* from = rgba.data() + (size_t(crop.y + row) * size_t(width) + size_t(crop.x)) * 4;
        uint8_t* to = out.data() + size_t(crop.h - 1 - row) * pitch;
        for (int i = 0; i < crop.w; ++i) {
            to[3 * i] = from[4 * i + 2];
            to[3 * i + 1] = from[4 * i + 1];
            to[3 * i + 2] = from[4 * i];
        }
    }
    return out;
}

}  // namespace nyan::luca
