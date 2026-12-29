// How Luca System draws: the canvas' bookkeeping, and the renderer's pixels against values worked out by hand from the
// programs' arithmetic. The second part needs an OpenGL ES 3 context (SDL_VIDEODRIVER=offscreen gives one); without one
// it is skipped.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include <SDL3/SDL.h>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/exe_image.hpp"
#include "renderer.hpp"

namespace luca_tests {

using namespace nyan::luca;

namespace {

constexpr uint32_t rgba(int r, int g, int b, int a = 255) { return uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | uint32_t(a) << 24; }
constexpr uint32_t kWhite = 0xffffffff;

bool near(float a, float b, float by = 1e-4f) { return std::abs(a - b) <= by; }

Texture texture(uint32_t id, int width, int height, int8_t format = kFormatColor) {
    Texture t;
    t.id = id;
    t.width = int16_t(width);
    t.height = int16_t(height);
    t.format = format;
    return t;
}

template <typename V>
V vertexAt(const DrawPass& pass, const DrawCommand& command, int index) {
    V out;
    std::memcpy(&out, pass.vertices.data() + command.offset + size_t(index) * sizeof(V), sizeof(V));
    return out;
}

DrawPass finish(Canvas& canvas) {
    canvas.endPass();
    std::vector<DrawPass> passes = canvas.takePasses();
    return passes.empty() ? DrawPass{} : passes.back();
}

// ---- Tables and sums ------------------------------------------------------------------------------------------------

void pairs() {
    using Names = std::array<std::string, 2>;
    CHECK_EQ(shaderNames(0), (Names{"texture2D_vs", "texture_0_noalpha_ps"}));
    CHECK_EQ(shaderNames(1), (Names{"texture2D_vs", "texture_0_ps"}));
    CHECK_EQ(shaderNames(22 + 13), (Names{"texture2D_vs", "texture_0_palette_ps"}));
    CHECK_EQ(shaderNames(44 + 20), (Names{"alphamask3d_vs", "texture_0_alphamask0r_ps"}));
    CHECK_EQ(shaderNames(88 + 22 + 16), (Names{"texture2D_sepia_vs", "texture_1_palette_sepia_ps"}));
    CHECK_EQ(shaderNames(351), (Names{"alphamask3d_vs", "texture_3_alphamask0a_ps"}));
    CHECK_EQ(shaderNames(kPairFill), (Names{"fill_vs", "fill_ps"}));
    CHECK_EQ(shaderNames(kProgramCount), (Names{"", ""}));
    std::set<Names> different;
    for (int i = 0; i < kPairCount; ++i) {
        different.insert(shaderNames(i));
        ShaderPair pair = shaderPair(i);
        bool mask = i % 22 >= 3 && i % 22 <= 8;
        CHECK_EQ(pair.vertex == VertexProgram::Mask, mask);
        CHECK_EQ(pair.is3D, !mask && i / 44 % 2 == 1);
    }
    // For each sampler and dimension 16 effects and 6 of the palette half, and the 6 wipe masks once.
    CHECK_EQ(different.size(), size_t(4 * 2 * (16 + 6) + 6));
    CHECK_EQ(shaderPair(1).sampler, 0);
    CHECK_EQ(shaderPair(88 + 1).sampler, 1);
    CHECK_EQ(shaderPair(176 + 1).sampler, 2);
    CHECK_EQ(shaderPair(264 + 3).sampler, 0);  // the wipe masks are never filtered
}

void sums() {
    Matrices m = drawMatrices(1280, 720);
    auto project = [&](const std::array<float, 16>& rows, float x, float y, float z) {
        std::array<float, 4> out;
        for (size_t i = 0; i < 4; ++i) out[i] = rows[4 * i] * x + rows[4 * i + 1] * y + rows[4 * i + 2] * z + rows[4 * i + 3];
        return out;
    };
    auto middle = project(m.screen, 640, 360, 60000);
    CHECK(near(middle[0], 0) && near(middle[1], 0) && near(middle[2], 1) && middle[3] == 1.0f);
    auto corner = project(m.screen, 1280, 0, 0);
    CHECK(near(corner[0], 1) && near(corner[1], 1) && corner[2] == 0.0f);
    for (float x : {0.0f, 300.0f, 1280.0f})  // with z = 0 both matrices put a point at the same place
        for (float y : {0.0f, 500.0f, 720.0f}) {
            auto flat = project(m.screen, x, y, 0), deep = project(m.perspective, x, y, 0);
            CHECK(near(deep[0] / deep[3], flat[0]) && near(deep[1] / deep[3], flat[1]));
        }
    // The eye is 720 / (2 tan 15) = 1343.58 in front of the picture: twice as far away, things are half as big.
    auto far = project(m.perspective, 1280, 360, 1343.58f);
    CHECK(near(far[0] / far[3], 0.5f, 1e-3f));

    Letterbox box = letterbox(1920, 1200, 1280, 720);
    CHECK(box.x == 0.0f && box.y == 60.0f && box.w == 1920 && box.h == 1080 && box.linear);
    box = letterbox(1280, 720, 1280, 720);
    CHECK(box.x == 0.0f && box.y == 0.0f && box.w == 1280 && box.h == 720 && !box.linear);
    box = letterbox(2560, 1081, 1280, 720);  // 1081 * 1280 / 720 = 1921.8
    CHECK(box.w == 1921 && box.h == 1081 && box.x == 319.5f && box.y == 0.0f);
    box = letterbox(1280, 721, 1280, 720);  // half a pixel, and still not filtered
    CHECK(box.y == 0.5f && box.h == 720 && !box.linear);

    PicturePoint point = windowToPicture(960, 600, 1920, 1200, 1280, 720);  // bars of 60 rows above and below, 1.5 times as big
    CHECK(point.x == 640.0f && point.y == 360.0f);
    point = windowToPicture(1920, 1140, 1920, 1200, 1280, 720);
    CHECK(point.x == 1280.0f && point.y == 720.0f);
    point = windowToPicture(0, 0, 1920, 1200, 1280, 720);
    CHECK(point.x == 0.0f && point.y == -40.0f);
    point = windowToPicture(1000, 180, 2000, 720, 1280, 720);  // bars of 360 columns
    CHECK(point.x == 640.0f && point.y == 180.0f);
    point = windowToPicture(300, 45, 1280, 720, 1280, 720);
    CHECK(point.x == 300.0f && point.y == 45.0f);

    CropRect crop = withoutLetterbox(1920, 1200, 1280, 720);
    CHECK(crop.x == 0 && crop.y == 60 && crop.w == 1920 && crop.h == 1080);
    crop = withoutLetterbox(2000, 720, 1280, 720);
    CHECK(crop.x == 360 && crop.y == 0 && crop.w == 1280 && crop.h == 720);

    // Two rows of three pixels: bottom row first, B G R, each row 12 bytes.
    std::vector<uint8_t> pixels;
    for (int i = 0; i < 6; ++i)
        for (int k = 0; k < 4; ++k) pixels.push_back(uint8_t(10 * i + k));
    std::vector<uint8_t> dib = toDib24(pixels, 3, CropRect{0, 0, 3, 2});
    const std::vector<uint8_t> expected = {32, 31, 30, 42, 41, 40, 52, 51, 50, 0, 0, 0, 2, 1, 0, 12, 11, 10, 22, 21, 20, 0, 0, 0};
    CHECK_EQ(dib, expected);
}

// ---- The canvas -----------------------------------------------------------------------------------------------------

void stateCache() {
    Texture color = texture(1, 64, 32), mask = texture(2, 64, 32, kFormatIndexed), tone = texture(3, 256, 1);
    Texture indexed = texture(4, 64, 32, kFormatIndexed);
    indexed.palette = 9;
    auto drawn = [](Canvas& canvas) {
        canvas.drawQuads(canvas.allocate(4 * 40));
        return finish(canvas).commands.back();
    };
    for (bool cartagra : {false, true}) {
        Canvas canvas(1280, 720, cartagra ? DrawRules::cartagra() : DrawRules::kanon());
        CHECK(!canvas.select(&color, false, kModeNormal, false));  // no pass
        canvas.beginPass(nullptr);
        CHECK(!canvas.select(nullptr, false, kModeNormal, false));
        CHECK(!canvas.select(&color, false, 27, false));
        CHECK(canvas.select(&color, true, kModeAdd, false));
        CHECK(canvas.uScale() == 1.0f / 64 && canvas.vScale() == 1.0f / 32);
        DrawCommand c = drawn(canvas);
        CHECK_EQ(c.pair, 88 + 1);
        CHECK(c.blend == Blend::Add && c.depth == Depth::Always);
        CHECK_EQ(c.texture, (std::array<uint32_t, 3>{1, 0, 0}));

        // The effect of one mode with the blend state of another. The same picture, filter and effect again: nothing changes.
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&color, false, kModeLevel | kModeCopy << 16, false));
        c = drawn(canvas);
        CHECK(c.pair == 2 && c.blend == Blend::Copy);
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&color, false, kModeNormal, false));
        CHECK(canvas.select(&color, false, kModeNormal | kModeCopy << 16, false, nullptr, &tone));
        c = drawn(canvas);
        CHECK(c.pair == 1 && c.blend == Blend::Normal && c.texture[2] == 0);

        // Tone curves, palettes, masks.
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&color, false, kModeNormal, false, nullptr, &tone));
        c = drawn(canvas);
        CHECK(c.pair == 13 && c.texture == (std::array<uint32_t, 3>{1, 0, 3}));
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&indexed, true, kModeNormal, false));  // indexes are never filtered
        c = drawn(canvas);
        CHECK(c.pair == 22 + 1 && c.texture == (std::array<uint32_t, 3>{4, 0, 9}));
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&color, false, kModeAlphaMask0, false, &mask));
        c = drawn(canvas);
        CHECK(c.pair == 21 && c.texture == (std::array<uint32_t, 3>{1, 2, 0}));
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&color, true, kModeAlphaMask0, false, &mask));
        CHECK_EQ(drawn(canvas).pair, 88 + (cartagra ? 21 : 20));  // the exes differ

        // Two dimensions, then three: Kanon.exe does not see the change.
        canvas.beginPass(nullptr);
        CHECK(canvas.select(&color, false, kModeNormal, false));
        CHECK(canvas.select(&color, false, kModeNormal, true));
        CHECK_EQ(drawn(canvas).pair, cartagra ? 44 + 1 : 1);

        // Plain colours: modes 1 to 3 only.
        canvas.beginPass(nullptr);
        CHECK(!canvas.selectFill(kModeOpaque) && !canvas.selectFill(kModeLevel));
        CHECK(canvas.selectFill(kModeSubtract));
        c = drawn(canvas);
        CHECK(c.pair == kPairFill && c.blend == Blend::Subtract);
    }
    // A render as a picture: its own texture and the scale of the picture that shows it.
    RenderTarget render;
    render.id = 5;
    render.width = render.height = 100;
    render.texture = texture(6, 100, 100);
    Texture shown = texture(7, 1, 1);
    shown.render = &render;
    shown.scaleX = 0.5f;
    Canvas canvas(1280, 720, DrawRules::kanon());
    canvas.sepia().color = rgba(255, 51, 0);
    canvas.sepia().offset = rgba(0x80, 0x7f, 1);
    canvas.beginPass(&render);
    CHECK(canvas.select(&shown, false, kModeNormal, false));
    CHECK(canvas.uScale() == 0.5f / 100 && canvas.vScale() == 1.0f / 100);
    DrawPass pass = finish(canvas);
    CHECK(pass.target == 5 && pass.width == 100 && pass.height == 100);
    CHECK(near(pass.sepiaColor[0], 1) && near(pass.sepiaColor[1], 0.2f) && pass.sepiaColor[3] == 1.0f);
    CHECK(near(pass.sepiaOffset[0], -128.0f / 255) && near(pass.sepiaOffset[1], 127.0f / 255) && pass.sepiaGamma[0] == 1.0f);
}

// LITBUS_WIN32.exe.
void earlyRules() {
    CHECK_EQ(modeFromEarly(5), int(kModeLevelAdd));
    CHECK_EQ(modeFromEarly(6), int(kModeCopy));
    CHECK_EQ(modeFromEarly(7), int(kModeKeepAlpha));
    CHECK_EQ(modeFromEarly(8), int(kModeMask1));
    CHECK_EQ(modeFromEarly(13), int(kModeMaskRev1) + 2);
    CHECK_EQ(modeFromEarly(14), int(kModeAlphaMask));
    CHECK_EQ(modeFromEarly(15), int(kModeYuv));
    CHECK_EQ(modeFromEarly(16), -1);
    CHECK_EQ(modeFromEarly(-1), -1);
    CHECK_EQ(shaderNames(kPairMap), (std::array<std::string, 2>{"lb_map3d_vs", "lb_map3d_ps"}));
    CHECK_EQ(vertexStride(VertexProgram::Map), 36);

    Canvas canvas(1280, 720, drawRulesFor(LucaGame::LittleBusters));
    Texture color = texture(1, 64, 32), mask = texture(2, 64, 32, kFormatIndexed), tone = texture(3, 256, 1);
    canvas.beginPass(nullptr);
    CHECK(canvas.select(&color, false, kModeAlphaMask, false, &mask, &tone));
    canvas.drawQuads(canvas.allocate(160));
    CHECK(canvas.select(&color, false, kModeNormal, false, nullptr, &tone));
    canvas.drawQuads(canvas.allocate(96));
    DrawParams p;
    p.texture = &color;
    p.color2 = 0x80ffffff;
    for (int mode : {int(kModeKeepAlpha), int(kModeSubtract), int(kModeCopy), int(kModeAdd)}) {
        p.mode = mode;
        canvas.drawRect(p, 0, 0, 8, 8, 0, 0, 8, 8);
    }
    DrawPass pass = finish(canvas);
    CHECK_EQ(pass.commands.size(), size_t{6});
    CHECK_EQ(pass.commands[0].pair, 9);
    CHECK_EQ(pass.commands[1].pair, 13);
    for (size_t i = 2; i < 6; ++i) {
        CHECK_EQ(pass.commands[i].pair, 2);
        CHECK(pass.commands[i].blend == (i == 5 ? Blend::Add : Blend::Normal));
    }

    // The maze's program: its light goes with the draw, and what follows it is chosen anew.
    RenderTarget render;
    render.id = 5;
    render.width = render.height = 8;
    render.texture = texture(6, 8, 8);
    render.depth = 4;
    canvas.beginPass(&render);
    CHECK(canvas.select(&color, false, kModeNormal, false));
    MapLight light;
    light.light[0] = 7;
    canvas.selectMap(&color, light);
    CHECK_EQ(canvas.uScale(), 1.0f / 64);
    canvas.drawTriangles(canvas.allocate(3 * 36));
    light.light[0] = 8;
    canvas.selectMap(&color, light);
    canvas.drawQuads(canvas.allocate(4 * 36));
    CHECK(canvas.select(&color, false, kModeNormal, false));
    canvas.drawQuads(canvas.allocate(96));
    pass = finish(canvas);
    CHECK_EQ(pass.commands.size(), size_t{3});
    CHECK(pass.commands[0].pair == kPairMap && pass.commands[0].depth == Depth::Less && pass.commands[0].blend == Blend::Normal);
    CHECK_EQ(pass.lights[pass.commands[1].light].light[0], 8.0f);
    CHECK_EQ(pass.lights[pass.commands[0].light].light[0], 7.0f);
    CHECK_EQ(pass.commands[2].pair, 1);

    const Matrices flat = drawMatrices(1280, 720, nearestDepth(DrawRules::Shaders::LittleBusters));
    CHECK(flat.perspective[8] == 0 && flat.perspective[9] == 0 && flat.perspective[10] == 1.0f && flat.perspective[11] == flat.perspective[15]);
}

void rectangles() {
    Texture picture = texture(1, 64, 32);
    DrawParams p;
    p.texture = &picture;
    p.color = {rgba(1, 2, 3, 4), rgba(5, 6, 7, 8), rgba(9, 10, 11, 12), rgba(13, 14, 15, 16)};
    Canvas canvas(1280, 720, DrawRules::kanon());
    auto one = [&](auto draw) {
        canvas.beginPass(nullptr);
        draw();
        return finish(canvas);
    };
    DrawPass pass = one([&] { canvas.drawRect(p, 100, 200, 32, 16, 8, 4, 32, 16); });
    CHECK_EQ(pass.commands.size(), size_t(1));
    auto v = vertexAt<TextureVertex>(pass, pass.commands[0], 3);
    CHECK(v.x == 132 && v.y == 216 && v.z == 60000 && v.u == 40.0f / 64 && v.v == 20.0f / 32 && v.color == p.color[3]);
    // Mirrored, and nearer by its own step.
    p.flip = 1;
    p.zOffset = -3;
    pass = one([&] { canvas.drawRect(p, 100, 200, 32, 16, 8, 4, 32, 16); });
    v = vertexAt<TextureVertex>(pass, pass.commands[0], 0);
    CHECK(v.x == 100 && v.z == 59997 && v.u == 40.0f / 64 && v.v == 4.0f / 32);
    p.flip = 0;
    p.zOffset = 0;
    // Not scaled: cut to the screen, the source with it. Scaled: left alone.
    pass = one([&] { canvas.drawRect(p, -10, 700, 32, 32, 0, 0, 32, 32); });
    v = vertexAt<TextureVertex>(pass, pass.commands[0], 0);
    CHECK(v.x == 0 && v.y == 700 && v.u == 10.0f / 64);
    v = vertexAt<TextureVertex>(pass, pass.commands[0], 3);
    CHECK(v.x == 22 && v.y == 720 && v.u == 32.0f / 64 && v.v == 20.0f / 32);
    pass = one([&] { canvas.drawRect(p, -10, 700, 64, 64, 0, 0, 32, 32); });
    CHECK(vertexAt<TextureVertex>(pass, pass.commands[0], 0).x == -10);
    // Off the screen. Downwards the exe compares with the width.
    CHECK(one([&] { canvas.drawRect(p, 1280, 0, 32, 32, 0, 0, 32, 32); }).commands.empty());
    CHECK(!one([&] { canvas.drawRect(p, 0, 800, 32, 32, 0, 0, 32, 32); }).commands.empty());
    CHECK(one([&] { canvas.drawRect(p, 0, 1280, 32, 32, 0, 0, 32, 32); }).commands.empty());
    // A second colour, then sepia: other vertices, other programs.
    p.color2 = rgba(50, 60, 70, 80);
    pass = one([&] { canvas.drawRect(p, 0, 0, 32, 32, 0, 0, 32, 32); });
    auto level = vertexAt<LevelVertex>(pass, pass.commands[0], 1);
    CHECK(pass.commands[0].pair == 2 && level.color == p.color[1] && level.color1 == p.color2 && level.x == 32);
    p.mono = 200;
    p.saturation = 0x40;
    p.mode = kModeCopy;
    pass = one([&] { canvas.drawRect(p, 0, 0, 32, 32, 0, 0, 32, 32); });
    auto sepia = vertexAt<SepiaVertex>(pass, pass.commands[0], 2);
    CHECK(pass.commands[0].pair == 15 && pass.commands[0].blend == Blend::Copy);
    CHECK(sepia.color == p.color[2] && sepia.color1 == rgba(0x40, 0x80, 0, 200) && sepia.color2 == p.color2 && sepia.y == 32);
    // Turned in space, that way of drawing mixes up the lower corners' colours.
    pass = one([&] { canvas.drawCorners(p, {0, 0, 5, 32, 0, 5, 0, 32, 5, 32, 32, 5}, 0, 0, 32, 32, true); });
    CHECK(pass.commands[0].pair == 44 + 15);
    CHECK(vertexAt<SepiaVertex>(pass, pass.commands[0], 2).color == p.color[1] && vertexAt<SepiaVertex>(pass, pass.commands[0], 3).color == p.color[2]);
    CHECK(vertexAt<SepiaVertex>(pass, pass.commands[0], 0).z == 5);
    // A picture that is one colour.
    DrawParams plain;
    plain.pictureId = 65001;
    plain.color.fill(rgba(255, 128, 0, 100));
    canvas.addSolid({65001, rgba(200, 200, 200, 200), 30, 40});
    pass = one([&] { canvas.drawRect(plain, 10, 20, 50, 60, 0, 0, 1, 1); });
    auto fill = vertexAt<FillVertex>(pass, pass.commands[0], 3);
    CHECK(pass.commands[0].pair == kPairFill && fill.x == 60 && fill.y == 80 && fill.color == rgba(200, 100, 0, 78));
}

void batches() {
    Texture picture = texture(1, 64, 32);
    Canvas canvas(1280, 720, DrawRules::kanon());
    DrawParams p;
    p.texture = &picture;
    auto run = [&](int room, int count, float w, float h) {
        canvas.beginPass(nullptr);
        CHECK(canvas.beginBatch(p, p.texture, room));
        for (int i = 0; i < count; ++i) canvas.batchRect(p, 1, 2, 3, 4, 10, float(i), w, h, 5, 6, w, h);
        canvas.endBatch(p);
        return finish(canvas).commands;
    };
    auto commands = run(3, 3, 8, 8);
    CHECK(commands.size() == 1 && commands[0].topology == Topology::Quads && commands[0].count == 3);
    commands = run(2, 3, 8, 8);  // no room for the third: what waits is drawn, then the third alone
    CHECK(commands.size() == 2 && commands[0].count == 2 && commands[1].count == 1);
    commands = run(4, 5, 8, 1);  // rows are lines
    CHECK(commands.size() == 1 && commands[0].topology == Topology::Lines && commands[0].count == 5);
    // With a second colour the last rectangle that fits is drawn twice, with sepia every one is.
    p.color2 = rgba(1, 1, 1, 1);
    commands = run(3, 3, 8, 8);
    CHECK(commands.size() == 2 && commands[0].count == 1 && commands[1].count == 3 && commands[0].offset == commands[1].offset + 8 * 28);
    p.mono = 1;
    commands = run(3, 3, 8, 8);
    CHECK(commands.size() == 4 && commands[3].count == 3);
    // Where a line's ends go.
    p = DrawParams{};
    p.texture = &picture;
    canvas.beginPass(nullptr);
    canvas.beginBatch(p, p.texture, 4);
    canvas.batchRect(p, 1, 2, 3, 4, 10, 20, 30, 1, 5, 6, 30, 1);
    canvas.endBatch(p);
    DrawPass pass = finish(canvas);
    auto a = vertexAt<TextureVertex>(pass, pass.commands[0], 0), b = vertexAt<TextureVertex>(pass, pass.commands[0], 1);
    CHECK(a.x == 10 && a.y == 20.5f && a.u == 5.0f / 64 && a.v == 6.5f / 32 && a.color == 1);
    CHECK(b.x == 40 && b.y == 20.5f && b.u == 35.0f / 64 && b.color == 3);  // the bottom left colour, as in the exe
}

void clipRegions() {
    Canvas canvas(1280, 720, DrawRules::kanon());
    Texture picture = texture(1, 8, 8);
    DrawParams p;
    p.texture = &picture;
    p.clipKind = 0;
    p.clip = {10, 20, 30, 40};
    canvas.beginPass(nullptr);
    canvas.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);
    canvas.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);  // the same region: not drawn again
    p.clip = {};                                     // back to the last clipRect's, here the whole screen
    canvas.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);
    DrawPass pass = finish(canvas);
    CHECK_EQ(pass.commands.size(), size_t(4));
    auto region = vertexAt<FillVertex>(pass, pass.commands[0], 3);
    CHECK(pass.commands[0].pair == kPairFill && pass.commands[0].depth == Depth::Always);
    CHECK(region.x == 40 && region.y == 60 && region.z == 59990 && region.color == 0);
    CHECK(vertexAt<TextureVertex>(pass, pass.commands[1], 0).z == 59991 && pass.commands[1].depth == Depth::Always);  // the picture's own depth mode is 0
    // The region holds because of the depth mode a picture keeps (negative) or asks for.
    p.depthMode = -1;
    p.clip = {10, 20, 30, 40};
    canvas.beginPass(nullptr);
    canvas.resetState();
    canvas.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);
    canvas.resetState();
    p.clipKind = -1;
    canvas.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);
    pass = finish(canvas);
    CHECK_EQ(pass.commands.size(), size_t(5));  // scissor, region, picture, scissor, picture
    CHECK(pass.commands[0].kind == DrawCommand::Kind::Scissor && pass.commands[0].scissor == (std::array<int, 4>{0, 0, 1280, 720}));
    CHECK(pass.commands[2].depth == Depth::GreaterEqual && pass.commands[4].depth == Depth::Always);
    // The moved task's region.
    Canvas moved(1280, 720, DrawRules::kanon());
    moved.setOrigin({true, 5.75f, -3.25f, 0, 0});
    moved.beginPass(nullptr);
    moved.clipRect(10, 20, 30, 40);
    pass = finish(moved);
    region = vertexAt<FillVertex>(pass, pass.commands[0], 0);
    CHECK(region.x == 15 && region.y == 16);
    // Triangles, four points meaning a rectangle, and the ellipse.
    moved.setOrigin({});
    moved.beginPass(nullptr);
    moved.clipTriangles({{0, 0, 0}, {9, 0, 0}, {0, 9, 0}, {9, 9, 0}});
    moved.clipShape(3, 100, 100, 50, 20);
    pass = finish(moved);
    CHECK(pass.commands[0].topology == Topology::Triangles && pass.commands[0].count == 2);
    CHECK_EQ(pass.commands[1].count, uint32_t(39));  // 50 * pi / 4 = 39.27
    auto top = vertexAt<FillVertex>(pass, pass.commands[1], 1);
    CHECK(top.x == 100 && top.y == 80);
    // A picture without a region after one that had its own: CARTAGRA.exe goes back to the last clipRect()'s, Kanon.exe keeps
    // what is there.
    for (bool resets : {false, true}) {
        Canvas other(1280, 720, resets ? DrawRules::cartagra() : DrawRules::kanon());
        other.beginPass(nullptr);
        other.clipRect(10, 20, 30, 40);
        p.clipKind = 0;
        p.clip = {100, 100, 5, 5};
        other.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);
        p.clipKind = -1;
        other.drawRect(p, 0, 0, 100, 100, 0, 0, 8, 8);
        pass = finish(other);
        CHECK_EQ(pass.commands.size(), size_t(resets ? 5 : 4));
        CHECK(pass.commands.back().depth == Depth::GreaterEqual);
        if (resets) CHECK(vertexAt<FillVertex>(pass, pass.commands[3], 0).x == 10);
    }
    // Four times -1 is the whole screen, from its corner on. Points that make no triangles leave the depth as it is.
    Canvas last(1280, 720, DrawRules::kanon());
    last.beginPass(nullptr);
    last.clipRectAgain(-1, -1, -1, -1);
    CHECK(last.baseZ() == 59991);
    last.clipTriangles({{0, 0, 0}, {9, 0, 0}});
    CHECK(last.baseZ() == 59981 && last.depth() == 1);
    pass = finish(last);
    CHECK_EQ(pass.commands.size(), size_t(1));
    region = vertexAt<FillVertex>(pass, pass.commands[0], 0);
    CHECK(region.x == 0 && region.y == 0);
    region = vertexAt<FillVertex>(pass, pass.commands[0], 3);
    CHECK(region.x == 1280 && region.y == 720);
}

void glyphs() {
    Canvas canvas(1280, 720, DrawRules::kanon());
    Texture atlas = texture(1, 512, 512);
    canvas.setOrigin({true, 100, 50, 0, 0});
    canvas.beginPass(nullptr);
    std::array<uint32_t, 4> white{kWhite, kWhite, kWhite, kWhite};
    for (int i = 0; i < 3; ++i) canvas.glyph(&atlas, kModeNormal, white, float(24 * i), 0, 24, 24, 48, 0, 24, 24);
    canvas.glyph(&atlas, kModeNormal, white, 2000, 0, 24, 24, 48, 0, 24, 24);  // outside
    canvas.fillRect(0, 0, 10, 10, kWhite, kModeNormal);                        // ends the run of glyphs
    Canvas::Slant slant{100, 11};
    canvas.glyph(&atlas, kModeNormal, white, 0, 0, 24, 24, 48, 0, 24, 24, &slant);
    DrawPass pass = finish(canvas);
    CHECK_EQ(pass.commands.size(), size_t(3));
    CHECK(pass.commands[0].count == 3 && pass.commands[0].pair == 1 && pass.commands[1].pair == kPairFill);
    auto v = vertexAt<TextureVertex>(pass, pass.commands[0], 4);
    CHECK(v.x == 124 && v.y == 50 && v.u == 48.0f / 512 && v.v == 0);
    // Leaning: filtered, and moved by (100 - y) * 0.3 - 1.
    CHECK(pass.commands[2].count == 1 && pass.commands[2].pair == 88 + 1);
    v = vertexAt<TextureVertex>(pass, pass.commands[2], 0);
    CHECK(near(v.x, 114, 1e-3f));
    v = vertexAt<TextureVertex>(pass, pass.commands[2], 2);
    CHECK(near(v.x, 106.8f, 1e-3f));
    // More than one block holds.
    canvas.beginPass(nullptr);
    for (int i = 0; i < 1100; ++i) canvas.glyph(&atlas, kModeNormal, white, float(i % 40), 0, 24, 24, 0, 0, 24, 24);
    pass = finish(canvas);
    uint32_t total = 0;
    for (const DrawCommand& c : pass.commands) total += c.count;
    CHECK(pass.commands.size() == 2 && total == 1100);
}

// ---- Pixels ---------------------------------------------------------------------------------------------------------

struct Context {
    SDL_Window* window = nullptr;
    SDL_GLContext context = nullptr;
    Context() {
        if (!SDL_Init(SDL_INIT_VIDEO)) return;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        window = SDL_CreateWindow("nyan_luca_tests", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        context = window ? SDL_GL_CreateContext(window) : nullptr;
    }
    ~Context() {
        if (context) SDL_GL_DestroyContext(context);
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
    }
};

constexpr int kW = 64, kH = 48;

struct Board {
    Renderer renderer;
    Canvas canvas;
    std::vector<uint8_t> pixels;
    int width = kW;

    explicit Board(const DrawRules& rules) : renderer(rules.shaders), canvas(kW, kH, rules) { renderer.setBackBuffer(kW, kH); }
    void show(uint32_t target = 0, int across = kW) {
        canvas.endPass();
        renderer.run(canvas.takePasses());
        pixels = renderer.read(target);
        width = across;
    }
    uint32_t at(int x, int y) const {
        const uint8_t* p = pixels.data() + (size_t(y) * size_t(width) + size_t(x)) * 4;
        return rgba(p[0], p[1], p[2], p[3]);
    }
};

bool close(uint32_t got, uint32_t want, int by = 1) {
    for (int shift = 0; shift < 32; shift += 8)
        if (std::abs(int(got >> shift & 255) - int(want >> shift & 255)) > by) {
            std::printf("  got %3d %3d %3d %3d, not %3d %3d %3d %3d\n", got & 255, got >> 8 & 255, got >> 16 & 255, got >> 24, want & 255, want >> 8 & 255,
                        want >> 16 & 255, want >> 24);
            return false;
        }
    return true;
}

void blendModes(Board& board) {
    // One texel, 200 100 50 with alpha 128, over 100 150 200 with alpha 255. a = 128 / 255 = 0.50196.
    const uint8_t texel[] = {200, 100, 50, 128};
    board.renderer.createPicture(1, 1, 1, kFormatColor, texel);
    Texture picture = texture(1, 1, 1);
    struct Case {
        int mode;
        uint32_t color2, expected;
    };
    const uint32_t kRed = rgba(255, 0, 0, 64);  // amount 0.25098
    const Case cases[] = {
        {kModeOpaque, 0, rgba(200, 100, 50, 255)},
        {kModeNormal, 0, rgba(150, 125, 125, 128)},    // 200 a + 100 (1 - a) ...; the target takes the picture's alpha
        {kModeAdd, 0, rgba(200, 200, 225, 128)},       // 200 a + 100 ...
        {kModeSubtract, 0, rgba(0, 100, 175, 128)},    // 100 - 200 a ...
        {kModeCopy, 0, rgba(200, 100, 50, 128)},
        {kModeKeepAlpha, 0, rgba(150, 125, 125, 255)},
        {kModeScreen, 0, rgba(161, 171, 205, 128)},    // 200 a (1 - 100/255) + 100 ...
        {kModeMultiply, 0, rgba(89, 104, 119, 128)},   // 200 a * 100/255 + 100 (1 - a) ...
        {kModeNormal, kRed, rgba(157, 112, 118, 128)}, // the texel first becomes 213.8 74.9 37.45
        {kModeAdd, kRed, rgba(207, 188, 219, 128)},
        // LITBUS_WIN32.exe has the second colour only with the modes normal and add: any other is drawn as normal.
        {kModeSubtract, kRed, board.canvas.rules().twoLevelModes ? rgba(157, 112, 118, 128) : rgba(0, 112, 181, 128)},
    };
    DrawParams p;
    p.texture = &picture;
    int x = 0;
    board.canvas.beginPass(nullptr);
    board.canvas.fillRect(0, 0, kW, kH, rgba(100, 150, 200), kModeNormal);
    for (const Case& c : cases) {
        p.mode = c.mode;
        p.color2 = c.color2;
        board.canvas.drawRect(p, float(x), 3, 2, 2, 0, 0, 1, 1);
        x += 4;
    }
    board.show();
    x = 0;
    for (const Case& c : cases) {
        CHECK(close(board.at(x, 3), c.expected) && close(board.at(x + 1, 4), c.expected));
        CHECK_EQ(board.at(x + 2, 3), rgba(100, 150, 200));
        CHECK_EQ(board.at(x, 5), rgba(100, 150, 200));
        x += 4;
    }
}

void colorMath(Board& board) {
    const uint8_t texel[] = {200, 100, 50, 255};
    board.renderer.createPicture(1, 1, 1, kFormatColor, texel);
    std::vector<uint8_t> curve;  // red the other way round, green halved, blue as it is
    for (int i = 0; i < 256; ++i)
        for (int v : {255 - i, i / 2, i, 0}) curve.push_back(uint8_t(v));
    board.renderer.createPicture(2, 256, 1, kFormatColor, curve.data());
    Texture picture = texture(1, 1, 1), tone = texture(2, 256, 1);
    auto draw = [&](const DrawParams& p, SepiaTone sepia) {
        board.canvas.sepia() = sepia;
        board.canvas.beginPass(nullptr);
        board.canvas.drawRect(p, 8, 8, 2, 2, 0, 0, 1, 1);
        board.show();
        return board.at(9, 9);
    };
    DrawParams p;
    p.texture = &picture;
    p.tone = &tone;
    CHECK(close(draw(p, {}), rgba(55, 50, 50)));
    p.tone = nullptr;
    p.saturation = 0;  // grey: 200 * 0.3086 + 100 * 0.6094 + 50 * 0.082 = 126.76
    CHECK(close(draw(p, {}), rgba(127, 127, 127)));
    // Red 200 * 1.6914 - 100 * 0.6094 - 50 * 0.082 = 273.2, green -200 * 0.3086 + 100 * 1.3906 - 4.1 = 73.2, blue -26.8.
    p.saturation = 0xff;
    CHECK(close(draw(p, {}), rgba(255, 73, 0)));
    // Sepia at full strength: grey 200 * 0.299 + 100 * 0.587 + 50 * 0.114 = 124.2 (the saturation 0x80 adds 0.0), in white,
    // in a colour, and with an offset of +16 and a power of 1 + 127/255.
    p.saturation = 0x80;
    p.mono = 255;
    CHECK(close(draw(p, {rgba(255, 255, 255), 0, 0}), rgba(124, 124, 124)));
    CHECK(close(draw(p, {rgba(255, 128, 0), rgba(0, 0, 100), 0}), rgba(124, 62, 100)));
    CHECK(close(draw(p, {rgba(255, 255, 255), rgba(16, 0, 0), rgba(0, 127, 0)}), rgba(140, 87, 124)));  // 255 * (124.19 / 255) ^ 1.498 = 86.8
    p.mono = 128;  // half of it
    CHECK(close(draw(p, {rgba(255, 255, 255), 0, 0}), rgba(162, 112, 87)));
    // The second colour is mixed in before the sepia: half black first.
    p.color2 = rgba(0, 0, 0, 128);
    p.mono = 0;
    CHECK(close(draw(p, {}), rgba(100, 50, 25)));
    p.color.fill(rgba(128, 255, 0, 255));  // the vertex colour multiplies last
    CHECK(close(draw(p, {}), rgba(50, 50, 0)));
}

void palettes(Board& board) {
    std::vector<uint8_t> colors(256 * 4), indexes = {3, 200, 200, 3};
    auto set = [&](int i, uint32_t c) {
        for (int k = 0; k < 4; ++k) colors[size_t(4 * i + k)] = uint8_t(c >> (8 * k));
    };
    set(3, rgba(10, 20, 30, 255));
    set(200, rgba(250, 128, 0, 128));
    board.renderer.createPicture(1, 2, 2, kFormatIndexed, indexes.data());
    board.renderer.createPicture(2, 256, 1, kFormatColor, colors.data());
    Texture picture = texture(1, 2, 2, kFormatIndexed);
    picture.palette = 2;
    DrawParams p;
    p.texture = &picture;
    p.linear = true;  // no effect: indexes are not mixed
    p.mode = kModeCopy;
    board.canvas.beginPass(nullptr);
    board.canvas.drawRect(p, 0, 0, 8, 8, 0, 0, 2, 2);
    board.show();
    CHECK(close(board.at(0, 0), rgba(10, 20, 30, 255), 0) && close(board.at(3, 3), rgba(10, 20, 30, 255), 0));
    CHECK(close(board.at(4, 0), rgba(250, 128, 0, 128), 0) && close(board.at(7, 3), rgba(250, 128, 0, 128), 0) && close(board.at(0, 4), rgba(250, 128, 0, 128), 0));
    CHECK(close(board.at(7, 7), rgba(10, 20, 30, 255), 0) && close(board.at(8, 0), rgba(0, 0, 0, 255), 0));
}

void masks(Board& board, const DrawRules& rules) {
    const uint8_t texel[] = {200, 100, 50, 128};
    std::vector<uint8_t> levels, reds;
    for (int i = 0; i < 8; ++i) {
        levels.push_back(uint8_t(32 * i));
        for (int v : {32 * i, 0, 0, 255}) reds.push_back(uint8_t(v));
    }
    board.renderer.createPicture(1, 1, 1, kFormatColor, texel);
    board.renderer.createPicture(2, 8, 1, kFormatIndexed, levels.data());
    board.renderer.createPicture(3, 8, 1, kFormatColor, reds.data());
    Texture picture = texture(1, 1, 1), mask = texture(2, 8, 1, kFormatIndexed), red = texture(3, 8, 1);
    auto alphaMask = [&](int mode, const Texture& m) {
        board.canvas.beginPass(nullptr);
        CHECK(board.canvas.select(&picture, false, mode | kModeCopy << 16, false, &m));
        uint32_t at = board.canvas.allocate(4 * sizeof(AlphaMaskVertex));
        for (uint32_t i = 0; i < 4; ++i) {
            float u = float(i & 1), v = float(i >> 1);
            board.canvas.put(at + i * 40, AlphaMaskVertex{u * 8, v * 4, board.canvas.baseZ(), u, v, u, v, kWhite, rgba(0x80, 0x80, 0, 0), 0});
        }
        board.canvas.drawQuads(at);
        board.show();
    };
    alphaMask(kModeAlphaMask, mask);  // 128 * 96 / 255 = 48.2
    CHECK(close(board.at(3, 2), rgba(200, 100, 50, 48)) && close(board.at(0, 0), rgba(200, 100, 50, 0)));
    alphaMask(kModeAlphaMask2, red);
    CHECK(close(board.at(3, 2), rgba(200, 100, 50, 48)));
    alphaMask(kModeAlphaMask0, red);
    CHECK(close(board.at(3, 2), rgba(200, 100, 50, 96)));
    alphaMask(kModeAlphaMask0, mask);
    CHECK(close(board.at(3, 2), rgba(200, 100, 50, 96)));

    auto wipe = [&](int mode, int amount) {
        board.canvas.beginPass(nullptr);
        CHECK(board.canvas.select(&picture, false, mode | kModeCopy << 16, false, &mask));
        uint32_t at = board.canvas.allocate(4 * sizeof(MaskVertex));
        for (uint32_t i = 0; i < 4; ++i) {
            float u = float(i & 1), v = float(i >> 1);
            board.canvas.put(at + i * 32, MaskVertex{u, v, u, v, rgba(255, 255, 255, amount), u * 8, v * 4, board.canvas.baseZ()});
        }
        board.canvas.drawQuads(at);
        board.show();
    };
    // Amount 128 (0.50196). Kanon.exe: threshold 0.50196 * 1.5 - 0.5 = 0.25294, times 2. The others: with the width 2
    // that is k = 0.5, the same threshold.
    CHECK_EQ(rules.maskWidth, 2.0f);
    wipe(kModeMask1, 128);
    CHECK(close(board.at(1, 1), rgba(200, 100, 50, 0)));                            // 32
    CHECK(close(board.at(3, 1), rgba(200, 100, 50, 63)));                           // 96: (0.37647 - 0.25294) * 2 = 0.24706
    CHECK(close(board.at(7, 1), rgba(200, 100, 50, 255)));                          // 224: over 1
    wipe(kModeMask1 + 1, 128);
    CHECK(close(board.at(3, 1), rgba(200, 100, 50, 36)));                           // (1 - cos(0.24706 pi)) / 2 = 0.1426
    wipe(kModeMask1 + 2, 128);                                                      // drawn where the amount is below the mask
    CHECK(close(board.at(3, 1), rgba(200, 100, 50, 0)) && close(board.at(5, 1), rgba(200, 100, 50, 255)));
    wipe(kModeMaskRev1, 128);
    CHECK(close(board.at(7, 1), rgba(200, 100, 50, 0)) && close(board.at(0, 1), rgba(200, 100, 50, 255)));
    wipe(kModeMaskRev1 + 2, 128);
    CHECK(close(board.at(5, 1), rgba(200, 100, 50, 0)) && close(board.at(3, 1), rgba(200, 100, 50, 255)));
}

void clipping(Board& board) {
    const uint8_t texel[] = {255, 255, 255, 255};
    board.renderer.createPicture(1, 1, 1, kFormatColor, texel);
    Texture picture = texture(1, 1, 1);
    DrawParams p;
    p.texture = &picture;
    p.depthMode = -1;
    p.clipKind = 0;
    p.clip = {10, 12, 20, 8};
    board.canvas.beginPass(nullptr);
    board.canvas.resetState();
    board.canvas.fillRect(0, 0, kW, kH, rgba(0, 0, 255), kModeNormal);
    board.canvas.drawRect(p, 0, 0, kW, kH, 0, 0, 1, 1);
    p.clip = {30, 40, 4, 4};  // another one: the first is closed
    p.color.fill(rgba(255, 0, 0));
    board.canvas.drawRect(p, 0, 0, kW, kH, 0, 0, 1, 1);
    p.clipKind = 5;  // half a square, from its top left corner
    p.clip = {0, 0, 0, 0};
    p.color.fill(rgba(0, 255, 0));
    board.canvas.drawRect(p, 0, 0, 5, kH, 0, 0, 1, 1);
    board.show();
    auto color = [&](int x, int y) { return board.at(x, y) & 0xffffff; };  // the later regions took the alpha away
    const uint32_t white3 = 0xffffff, blue = rgba(0, 0, 255, 0), red = rgba(255, 0, 0, 0), green = rgba(0, 255, 0, 0);
    CHECK(color(10, 12) == white3 && color(29, 19) == white3 && color(9, 12) == blue && color(30, 12) == blue && color(10, 11) == blue && color(10, 20) == blue);
    CHECK(color(30, 40) == red && color(33, 43) == red && color(34, 43) == blue);
    CHECK(color(0, 0) == green && color(4, 42) == green && color(4, 45) == blue && color(5, 5) == blue);
    // The region itself leaves the colour and takes the alpha away.
    board.canvas.beginPass(nullptr);
    board.canvas.fillRect(0, 0, kW, kH, rgba(9, 8, 7), kModeNormal);
    board.canvas.clipRect(1, 1, 2, 2);
    board.show();
    CHECK(board.at(1, 1) == rgba(9, 8, 7, 0) && board.at(3, 3) == rgba(9, 8, 7, 255));
}

void lines(Board& board) {
    // A picture whose pixels say where they are.
    std::vector<uint8_t> pixels;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            for (int v : {x * 10, y * 10, 77, 255}) pixels.push_back(uint8_t(v));
    board.renderer.createPicture(1, 16, 16, kFormatColor, pixels.data());
    Texture picture = texture(1, 16, 16);
    DrawParams p;
    p.texture = &picture;
    board.canvas.beginPass(nullptr);
    board.canvas.beginBatch(p, p.texture, 16);
    for (int row = 0; row < 8; ++row) board.canvas.batchRect(p, kWhite, kWhite, kWhite, kWhite, float(10 + row), float(5 + row), 12, 1, 2, float(row), 12, 1);
    board.canvas.endBatch(p);
    p.batchKind = -1;
    board.canvas.beginBatch(p, p.texture, 16);
    for (int column = 0; column < 4; ++column)
        board.canvas.batchRect(p, kWhite, kWhite, kWhite, kWhite, float(40 + column), 20, 1, 6, float(column), 3, 1, 6);
    board.canvas.endBatch(p);
    board.show();
    const uint32_t none = rgba(0, 0, 0);
    // A row covers exactly its pixels.
    for (int row = 0; row < 8; ++row) {
        CHECK(board.at(9 + row, 5 + row) == none && board.at(22 + row, 5 + row) == none);
        CHECK(close(board.at(10 + row, 5 + row), rgba(20, row * 10, 77), 0) && close(board.at(21 + row, 5 + row), rgba(130, row * 10, 77), 0));
    }
    // A column comes out one pixel higher: Direct3D gives a point on the diamonds' upper corners to the pixel above. The
    // picture itself stays where it was: its upper row is the one before the source.
    for (int column = 0; column < 4; ++column) {
        CHECK(board.at(40 + column, 18) == none && board.at(40 + column, 25) == none);
        CHECK(close(board.at(40 + column, 19), rgba(column * 10, 20, 77), 0) && close(board.at(40 + column, 24), rgba(column * 10, 70, 77), 0));
    }
    board.canvas.beginPass(nullptr);
    board.canvas.lineAtTask(5, 5, 15, 5, rgba(255, 0, 0));    // the last pixel is not part of a line
    board.canvas.lineAtTask(20, 10, 30, 20, rgba(0, 255, 0));
    board.show();
    CHECK(board.at(4, 5) == none && board.at(5, 5) == rgba(255, 0, 0) && board.at(14, 5) == rgba(255, 0, 0) && board.at(15, 5) == none);
    CHECK(board.at(20, 10) == rgba(0, 255, 0) && board.at(29, 19) == rgba(0, 255, 0) && board.at(30, 20) == none && board.at(21, 10) == none);
}

void earlyPrograms(Board& board) {
    // Every index of a palette comes out as itself, although the exe cuts and doesn't round.
    std::vector<uint8_t> colors(256 * 4), indexes(256);
    for (int i = 0; i < 256; ++i) {
        indexes[size_t(i)] = uint8_t(i);
        colors[size_t(4 * i)] = uint8_t(i);
        colors[size_t(4 * i + 3)] = 255;
    }
    board.renderer.createPicture(1, 64, 4, kFormatIndexed, indexes.data());
    board.renderer.createPicture(2, 256, 1, kFormatColor, colors.data());
    Texture picture = texture(1, 64, 4, kFormatIndexed);
    picture.palette = 2;
    DrawParams p;
    p.texture = &picture;
    p.mode = kModeCopy;
    board.canvas.beginPass(nullptr);
    board.canvas.drawRect(p, 0, 0, 64, 4, 0, 0, 64, 4);
    board.show();
    int wrong = 0;
    for (int i = 0; i < 256; ++i) wrong += board.at(i % 64, i / 64) != rgba(i, 0, 0, 255);
    CHECK_EQ(wrong, 0);

    // The corners' colours don't reach a picture under a mask; two of the wipes find no rule picture.
    const uint8_t texel[] = {200, 100, 50, 128}, half[] = {96};
    board.renderer.createPicture(3, 1, 1, kFormatColor, texel);
    board.renderer.createPicture(4, 1, 1, kFormatIndexed, half);
    Texture plain = texture(3, 1, 1), mask = texture(4, 1, 1, kFormatIndexed);
    board.canvas.beginPass(nullptr);
    CHECK(board.canvas.select(&plain, false, kModeAlphaMask | kModeCopy << 16, false, &mask));
    uint32_t at = board.canvas.allocate(4 * sizeof(AlphaMaskVertex));
    for (uint32_t i = 0; i < 4; ++i)
        board.canvas.put(at + i * 40, AlphaMaskVertex{float(i & 1) * 8, float(i >> 1) * 8, board.canvas.baseZ(), 0, 0, 0, 0, rgba(9, 9, 9, 9), 0xffffffff, 0xffffffff});
    board.canvas.drawQuads(at);
    board.show();
    CHECK(close(board.at(3, 3), rgba(200, 100, 50, 48)));
    for (const auto& [mode, alpha] : {std::pair{kModeMask1 + 2, 0}, {kModeMaskRev1 + 2, 255}, {kModeMask1, 63}}) {
        board.canvas.beginPass(nullptr);
        CHECK(board.canvas.select(&plain, false, mode | kModeCopy << 16, false, &mask));
        at = board.canvas.allocate(4 * sizeof(MaskVertex));
        for (uint32_t i = 0; i < 4; ++i) board.canvas.put(at + i * 32, MaskVertex{0, 0, 0, 0, rgba(255, 255, 255, 128), float(i & 1) * 8, float(i >> 1) * 8, board.canvas.baseZ()});
        board.canvas.drawQuads(at);
        board.show();
        CHECK(close(board.at(3, 3), rgba(200, 100, 50, alpha)));
    }

    // The maze: darker with the distance and by the angle, and what is nearer stays in front.
    RenderTarget render;
    render.id = 7;
    render.width = 16;
    render.height = 16;
    render.texture = texture(8, 16, 16);
    render.depth = int(Depth::Less);
    board.renderer.createTarget(render);
    auto wall = [&](float w, float depth, const std::array<float, 3>& normal, uint32_t color) {
        MapLight light;  // the middle of the picture is the eye's axis; all four corners are equally far away
        light.clip = {w, 0, 0, 0, 0, w, 0, 0, 0, 0, w, 0, 0, 0, 0, w};
        light.world = {0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // x and y change places
        light.light = {0, 0.5f, 1, 0};
        board.canvas.selectMap(&plain, light);
        const uint32_t from = board.canvas.allocate(4 * sizeof(MapVertex));
        for (uint32_t i = 0; i < 4; ++i)
            board.canvas.put(from + i * 36, MapVertex{0, 0, color, i & 1 ? 1.0f : -1.0f, i >> 1 ? 1.0f : -1.0f, depth, normal[0], normal[1], normal[2]});
        board.canvas.drawQuads(from);
    };
    auto shade = [](float w, float depth, float dot) {
        return (1.0f - (w * std::sqrt(2.0f + depth * depth) - 70.0f) / 350.0f) * (dot * 0.4f + 0.6f);
    };
    board.canvas.beginPass(&render);
    wall(100, 0.5f, {0, 0, 3}, kWhite);
    wall(100, 0.75f, {0, 0, 1}, rgba(255, 0, 0));  // behind it
    board.show(7, 16);
    float want = shade(100, 0.5f, 1);
    CHECK(close(board.at(8, 8), rgba(int(200 * want / 2), int(100 * want / 2), int(50 * want / 2), 128), 2));
    board.canvas.beginPass(&render);
    wall(200, 0.5f, {2, 0, 0}, kWhite);  // turned: along y, where half of the light comes from
    board.show(7, 16);
    want = shade(200, 0.5f, 0.5f);
    CHECK(close(board.at(3, 12), rgba(int(200 * want / 2), int(100 * want / 2), int(50 * want / 2), 128), 2));
    board.canvas.beginPass(&render);
    wall(300, 0.5f, {0, 0, 1}, kWhite);  // too far: black
    board.show(7, 16);
    CHECK(close(board.at(8, 8), rgba(0, 0, 0, 128)));
}

void rendersAndWindow(Board& board) {
    RenderTarget render;
    render.id = 1;
    render.width = 16;
    render.height = 8;
    render.texture = texture(10, 16, 8);
    board.renderer.createTarget(render);
    board.canvas.beginPass(&render);
    board.canvas.fillRect(0, 0, 8, 4, rgba(255, 0, 0, 128), kModeNormal);  // over nothing: the colour is darkened, the alpha is the fill's
    board.show(1, 16);
    CHECK(close(board.at(0, 0), rgba(128, 0, 0, 128)) && board.at(8, 0) == 0 && board.at(0, 4) == 0);
    Texture shown = texture(11, 16, 8);
    shown.render = &render;
    DrawParams p;
    p.texture = &shown;
    p.mode = kModeCopy;
    board.canvas.beginPass(nullptr);
    board.canvas.drawRect(p, 3, 5, 16, 8, 0, 0, 16, 8);
    board.show();
    CHECK(close(board.at(3, 5), rgba(128, 0, 0, 128)) && board.at(11, 5) == 0 && board.at(3, 9) == 0 && board.at(3, 4) == rgba(0, 0, 0));
    // In the middle of a pass back to black.
    board.canvas.beginPass(nullptr);
    board.canvas.fillRect(0, 0, 8, 8, kWhite, kModeNormal);
    board.canvas.clear();
    board.canvas.setScissor(4, 6, 2);
    board.canvas.fillRect(0, 0, 8, 8, kWhite, kModeNormal);
    board.show();
    CHECK(board.at(0, 3) == rgba(0, 0, 0) && board.at(0, 4) == kWhite && board.at(5, 5) == kWhite && board.at(6, 5) == rgba(0, 0, 0) && board.at(0, 6) == rgba(0, 0, 0));

    // The window: 64 x 48 in 128 x 128 is 128 x 96 with 16 black rows above and below, the picture the right way up.
    board.canvas.beginPass(nullptr);
    board.canvas.fillRect(0, 0, kW, kH / 2, rgba(255, 0, 0, 0), kModeNormal);
    board.canvas.fillRect(0, 0, kW, kH / 2, rgba(255, 0, 0), kModeNormal);
    board.canvas.fillRect(0, kH / 2, kW, kH / 2, rgba(0, 255, 0), kModeNormal);
    board.show();
    GLuint window[2];
    glGenFramebuffers(1, &window[0]);
    glGenRenderbuffers(1, &window[1]);
    glBindRenderbuffer(GL_RENDERBUFFER, window[1]);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 128, 128);
    glBindFramebuffer(GL_FRAMEBUFFER, window[0]);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, window[1]);
    board.renderer.present(window[0], 128, 128);
    std::vector<uint8_t> pixels(128 * 128 * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, window[0]);
    glReadPixels(0, 0, 128, 128, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    auto at = [&](int x, int y) {  // y from the window's top
        const uint8_t* q = pixels.data() + (size_t(127 - y) * 128 + size_t(x)) * 4;
        return rgba(q[0], q[1], q[2], q[3]);
    };
    CHECK(at(0, 15) == rgba(0, 0, 0) && at(0, 16) == rgba(255, 0, 0) && at(127, 60) == rgba(255, 0, 0) && at(64, 111) == rgba(0, 255, 0) && at(64, 112) == rgba(0, 0, 0));
    glDeleteFramebuffers(1, &window[0]);
    glDeleteRenderbuffers(1, &window[1]);
}

void movies(Board& board, const DrawRules& rules) {
    // 4 x 2: Y counts up, one U V pair for the left block, another for the right one; rows with room at their ends.
    const uint8_t y[] = {16, 60, 128, 235, 0, 0, 100, 180, 200, 16, 0, 0}, u[] = {128, 90, 0}, v[] = {128, 240, 0};
    board.renderer.createPicture(1, 4, 2, kFormatColor, nullptr);
    board.renderer.updateYuv(1, YuvPicture{4, 2, y, u, v, 6, 3, 3});
    Texture movie = texture(1, 4, 2);
    DrawParams p;
    p.texture = &movie;
    p.mode = kModeCopy;
    board.canvas.beginPass(nullptr);
    board.canvas.drawRect(p, 0, 0, 4, 2, 0, 0, 4, 2);
    p.mode = kModeYuv;
    board.canvas.drawRect(p, 0, 4, 4, 2, 0, 0, 4, 2);
    board.show();
    CHECK_EQ(board.at(0, 0), rgba(16, 128, 128, 0));
    CHECK_EQ(board.at(3, 0), rgba(235, 90, 240, 0));
    CHECK_EQ(board.at(1, 1), rgba(180, 128, 128, 0));
    CHECK_EQ(board.at(2, 1), rgba(200, 90, 240, 0));
    // Y 16 with neutral chroma (128 / 255 is 0.00196 over the middle) is black, Y 60 grey: Kanon.exe (60 - 15.94) * 1.1644 =
    // 51.3, the others (60 - 16.32) * 1.1674 = 51.0. The chroma's 0.5 adds red +0.9, green -0.4, blue +1.1.
    CHECK(close(board.at(0, 4), rgba(1, 0, 1)));
    CHECK(close(board.at(1, 4), rules.shaders == DrawRules::Shaders::Kanon ? rgba(52, 51, 52) : rgba(52, 51, 52)));
    // Y 128, U 90, V 240: grey 130.4; red + 1.7927 * 112.5, green + 0.2133 * 37.5 - 0.5329 * 112.5, blue - 2.1124 * 37.5.
    CHECK(close(board.at(2, 4), rgba(255, 78, 51)));
}

}  // namespace

void renderTests() {
    pairs();
    sums();
    stateCache();
    earlyRules();
    rectangles();
    batches();
    clipRegions();
    glyphs();
    Context context;
    if (!context.context) {
        std::printf("Luca System renderer tests skipped: no OpenGL ES 3 context\n");
        return;
    }
    for (const DrawRules& rules : {DrawRules::kanon(), DrawRules::cartagra(), DrawRules::summerPockets(), DrawRules::littleBusters()}) {
        Board board(rules);
        {
            Renderer ahead(rules.shaders);  // one after the other, and what is made that way draws as well
            int made = 0;
            while (ahead.compileNext()) ++made;
            CHECK(made > 40 && made < kProgramCount && !ahead.compileNext());
            CHECK(glGetError() == GL_NO_ERROR);
        }
        while (board.renderer.compileNext()) {}
        board.renderer.compileAll();
        blendModes(board);
        colorMath(board);
        palettes(board);
        if (rules.shaders == DrawRules::Shaders::LittleBusters) earlyPrograms(board);
        else masks(board, rules);
        clipping(board);
        lines(board);
        rendersAndWindow(board);
        movies(board, rules);
        CHECK(glGetError() == GL_NO_ERROR);
    }
}

}  // namespace luca_tests
