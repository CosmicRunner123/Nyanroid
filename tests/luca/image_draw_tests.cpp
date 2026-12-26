// How a picture is drawn: every scale and turn, mirrored and laid on its side, the rows of RASTER, pictures with a second
// part, merged pictures, masks. The pictures are made up. What is expected was printed by Kanon.exe's own functions
// (0x14011fd80, then 0x140119f30) for these very pictures, run in an interpreter: the calls they make on the drawing layer.
// They are made here on a second canvas, and both canvases must have been given the same vertices. The same comparison on
// random pictures and for all four exes is private/tests/luca/image_draw_game_tests.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/picture_effects.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/texture_store.hpp"

namespace {

using namespace nyan::luca;

constexpr double kTime = 5000.0;

// Three textures of one picture: itself, its second part, a mask.
void makeTextures(TextureStore& store, std::array<TextureRef, 3>& t) {
    const int sizes[3][2] = {{100, 60}, {40, 24}, {200, 160}};
    const int places[3][2] = {{10, 6}, {30, 20}, {0, 0}};
    for (size_t i = 0; i < 3; ++i) {
        store.create(t[i], sizes[i][0], sizes[i][1], kFormatColor, nullptr);
        PicturePlace& p = const_cast<PicturePlace&>(t[i].place());
        p.left = static_cast<int16_t>(places[i][0]), p.top = static_cast<int16_t>(places[i][1]);
        p.shownWidth = static_cast<int16_t>(sizes[i][0]), p.shownHeight = static_cast<int16_t>(sizes[i][1]);
        p.canvasWidth = i == 2 ? 200 : 130, p.canvasHeight = i == 2 ? 160 : 80;
    }
}

void place(Image& image, float x, float y) { image.place[0].put(x, y); }
void angle(Turn& turn, float degrees, float x, float y) { turn.set(degrees, x, y, 0); }
void zoom(Zoom& z, float x, float y, float centreX, float centreY, int mode) {
    z.from = z.to = z.now = {x, y, centreX, centreY};
    z.centreMode = mode;
    z.used = true;
}

constexpr int kCases = 13;
const char* const kNames[kCases] = {"plain", "scaled", "turned", "in depth", "mirrored, on its side", "in a layer", "a quake", "with a distance",
                                    "raster", "squeezed", "two parts", "two parts, half transparent", "under a mask"};

void arrange(int number, Image& image, Layer& layer, Image& mask, std::array<TextureRef, 3>& t) {
    const auto show = [&](Image& each, size_t texture) {
        each.state = 5, each.visible = true, each.shown = true;
        each.texture = &t[texture], each.extras = &t[0];
        const PicturePlace& p = t[texture].place();
        each.ownWidth = p.shownWidth, each.ownHeight = p.shownHeight;
        each.width = each.sourceWidth = p.shownWidth, each.height = each.sourceHeight = p.shownHeight;
        each.color.fill(0xffffffff);
        each.alpha.put(255);
    };
    show(image, 0);
    show(mask, 2);
    image.params.mode = kModeNormal;
    place(image, 200.0f, 100.0f);
    image.centreX[0] = 20.0f, image.centreY[0] = 10.0f;
    layer.alpha.put(255);
    switch (number) {
    case 0: image.alpha.put(128), image.sepia = 40, image.params.color2 = 0x00102030; break;
    case 1: zoom(image.scale, 1.5f, 0.5f, 50.0f, 30.0f, Zoom::AfterTurn); break;
    case 2: angle(image.turn[2], 30.0f, 50.0f, 30.0f), zoom(image.scale, 2.0f, 2.0f, 0.0f, 0.0f, Zoom::BeforeTurn); break;
    case 3: angle(image.turn[1], 40.0f, 25.0f, 0.0f), angle(image.turn[0], -15.0f, 0.0f, 12.0f); break;
    case 4: image.flip = 5, angle(image.turn[2], 10.0f, 0.0f, 0.0f); break;
    case 5:
        image.layers = &layer, image.layerIndex = 0;
        layer.baseX = 640.0f, layer.baseY = 360.0f, layer.scaleX = layer.scaleY = 0.75f, layer.scaleMode = Zoom::AfterTurn;
        angle(layer.turn[2], 90.0f, 0.0f, 0.0f), layer.spinFrames = 100, layer.spinStart = kTime - 30.0;
        layer.alpha.put(200);
        break;
    case 6: zoom(image.scale2, 0.9f, 1.1f, 640.0f, 360.0f, Zoom::Given); break;
    case 7: image.distance = 2.0f, image.layers = &layer, image.layerIndex = 0, layer.scaleX = 1.5f, layer.scaleY = 1.5f, layer.baseX = 30.0f; break;
    case 8:
        image.height = image.sourceHeight = 5.0f;
        image.raster.on = true, image.raster.period = 60, image.raster.waveLength = 4, image.raster.start = kTime - 10.0;
        image.raster.amplitude.put(12.0f);
        break;
    case 9:
        image.appearing = 7, image.alpha.state = Fader<int>::Falling;
        image.alpha.held = image.alpha.from = 255, image.alpha.to = 0;
        image.alpha.edgeLength = 20.0f, image.alpha.edgeElapsed = 5.0f;
        zoom(image.scale, 2.0f, 1.0f, 0.0f, 0.0f, Zoom::AfterTurn);
        break;
    case 10: image.extra = 7; break;
    case 11: image.extra = 7, image.alpha.put(100), image.color.fill(0x80ffffff); break;
    case 12: image.mask = &mask, image.maskIndex = 0, image.maskKind = 1, place(mask, 150.0f, 70.0f); break;
    default: break;
    }
}

// (The program that prints the expected calls takes only what stands above.)
#ifndef IMAGE_DRAW_ARRANGEMENTS_ONLY
struct Host final : EngineHost {
    void createPicture(uint32_t, int, int, int8_t, const uint8_t*) override {}
    void updatePicture(uint32_t, int, int, int, int, const uint8_t*, int) override {}
    void updateMoviePicture(uint32_t, const MoviePlanes&) override {}
    void destroyPicture(uint32_t) override {}
    void createTarget(const RenderTarget&) override {}
    void destroyTarget(const RenderTarget&) override {}
    void run(const std::vector<DrawPass>&) override {}
    std::vector<uint8_t> readTarget(uint32_t) override { return {}; }
    SoundOutput& soundOutput() override { std::abort(); }
    void log(const std::string&) override {}
    int64_t wallClock() override { return 0; }
    void quit() override {}
    void vibrate(float) override {}
    void setWindowTitle(const std::string&) override {}
};

// One call: 'r' rectangle (x, y, w, h, source x, y, w, h), 'c' four corners and the source, '3' the same with depth, 'b' the rows
// begin, 'w' a row (as a rectangle), 'e' they end, 's' the clip is taken away, 'f' a filled rectangle, '(' and ')' a render's pass.
struct Call {
    char what;
    std::array<float, 16> f;
    uint32_t color, color2;
    int mode, mono, flip;
    bool linear;
    int texture;  // 0..2, 9 = the render
};

// what; numbers; colour, second colour; mode, mono, mirrored; linear; texture
const std::vector<Call> kExpected[kCases] = {
    // plain
    {
        {'r', {190.0f, 96.0f, 100.0f, 60.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0x80ffffff, 0x00102030, 1, 40, 0, true, 0},
    },
    // scaled
    {
        {'c', {160.0f, 113.0f, 0.0f, 310.0f, 113.0f, 0.0f, 160.0f, 143.0f, 0.0f, 310.0f, 143.0f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // turned
    {
        {'c', {208.37822f, 62.0910339f, 0.0f, 381.583313f, 162.091034f, 0.0f, 148.37822f, 166.014084f, 0.0f, 321.583313f, 266.014099f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // in depth
    {
        {'3', {198.188446f, 96.5451889f, -22.4975681f, 274.792877f, 96.5451889f, 41.7811966f, 198.188446f, 154.500732f, -22.4975681f, 274.792877f, 154.500732f, 41.7811966f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // mirrored, on its side
    {
        {'c', {194.775238f, 69.4186859f, 0.0f, 177.410431f, 167.89946f, 0.0f, 135.686783f, 58.999794f, 0.0f, 118.32196f, 157.480576f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 5, true, 0},
    },
    // in a layer
    {
        {'c', {899.796143f, 652.602417f, 0.0f, 828.466919f, 629.426147f, 0.0f, 913.701904f, 609.804932f, 0.0f, 842.372742f, 586.628662f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xc8ffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // a quake
    {
        {'f', {0.0f, 0.0f, 1280.0f, 720.0f}, 0xff000000, 0x00000000, 1, 0, 0, false, 3},
        {'c', {235.0f, 69.6000061f, 0.0f, 325.0f, 69.6000061f, 0.0f, 235.0f, 135.599991f, 0.0f, 325.0f, 135.599991f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // with a distance
    {
        {'c', {887.5f, -33.0f, 0.0f, 962.5f, -33.0f, 0.0f, 887.5f, 12.0f, 0.0f, 962.5f, 12.0f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // raster
    {
        {'b', {10.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
        {'w', {196.928207f, 96.0f, 100.0f, 1.0f, 0.0f, 0.0f, 100.0f, 1.0f}, 0xffffffff, 0x00000000, 0, 0, 0, false, 3},
        {'w', {192.070557f, 97.0f, 100.0f, 1.0f, 0.0f, 1.0f, 100.0f, 1.0f}, 0xffffffff, 0x00000000, 0, 0, 0, false, 3},
        {'w', {186.0f, 98.0f, 100.0f, 1.0f, 0.0f, 2.0f, 100.0f, 1.0f}, 0xffffffff, 0x00000000, 0, 0, 0, false, 3},
        {'w', {182.272598f, 99.0f, 100.0f, 1.0f, 0.0f, 3.0f, 100.0f, 1.0f}, 0xffffffff, 0x00000000, 0, 0, 0, false, 3},
        {'w', {183.071793f, 100.0f, 100.0f, 1.0f, 0.0f, 4.0f, 100.0f, 1.0f}, 0xffffffff, 0x00000000, 0, 0, 0, false, 3},
        {'e', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
    },
    // squeezed
    {
        {'c', {180.0f, 105.0f, 0.0f, 380.0f, 105.0f, 0.0f, 180.0f, 147.0f, 0.0f, 380.0f, 147.0f, 0.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
    },
    // two parts
    {
        {'r', {190.0f, 96.0f, 100.0f, 60.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 1, 0, 0, true, 0},
        {'s', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
        {'r', {210.0f, 110.0f, 40.0f, 24.0f, 0.0f, 0.0f, 40.0f, 24.0f}, 0xffffffff, 0x00000000, 9, 0, 0, true, 1},
    },
    // two parts, half transparent
    {
        {'(', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
        {'r', {190.0f, 96.0f, 100.0f, 60.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 8, 0, 0, true, 0},
        {'s', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
        {'r', {210.0f, 110.0f, 40.0f, 24.0f, 0.0f, 0.0f, 40.0f, 24.0f}, 0xffffffff, 0x00000000, 9, 0, 0, true, 1},
        {')', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
        {'r', {190.0f, 96.0f, 100.0f, 60.0f, 190.0f, 96.0f, 100.0f, 60.0f}, 0x32ffffff, 0x00000000, 1, 0, 0, true, 9},
    },
    // under a mask
    {
        {'(', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
        {'r', {40.0f, 26.0f, 100.0f, 60.0f, 0.0f, 0.0f, 100.0f, 60.0f}, 0xffffffff, 0x00000000, 8, 0, 0, true, 0},
        {')', {}, 0x00000000, 0x00000000, 0, 0, 0, false, 3},
    },
};

struct Scene {
    Host host;
    Services services;
    Canvas canvas;
    std::unique_ptr<TextureStore> store;
    std::unique_ptr<ImageWorld> world;
    std::unique_ptr<PictureEffects> effects;
    std::array<TextureRef, 3> textures;

    explicit Scene(LucaGame game = LucaGame::Kanon) : canvas(1280, 720, drawRulesFor(game)) {
        services.host = &host, services.canvas = &canvas, services.game = game;
        services.width = 1280, services.height = 720;
        services.motion.time = kTime, services.motion.now = kTime * 16.0, services.motion.step = services.motion.firstStep = 1.0;
        services.motionRules = MotionRules::kanon();
        store = std::make_unique<TextureStore>(services, TextureRules{}, VideoDecoderMaker{}, false);
        services.textures = store.get();
        world = std::make_unique<ImageWorld>(services, imageRulesFor(game));
        effects = std::make_unique<PictureEffects>(services, effectRulesFor(game));
        world->effects = effects.get();
        makeTextures(*store, textures);
    }
};

// The exe's calls on a canvas.
std::vector<DrawPass> replay(const std::vector<Call>& calls, const Scene& scene, const RenderTarget* render) {
    Canvas canvas(1280, 720, DrawRules::kanon());
    bool back = false;
    DrawParams batch;
    for (const Call& c : calls) {
        const auto& f = c.f;
        DrawParams p;
        p.texture = c.texture == 9 ? &render->texture : c.texture < 3 ? scene.textures[static_cast<size_t>(c.texture)].texture() : nullptr;
        p.color.fill(c.color);
        p.color2 = c.color2, p.mode = c.mode, p.mono = static_cast<uint8_t>(c.mono), p.linear = c.linear;
        p.flip = static_cast<uint8_t>(c.flip), p.depthMode = -1;
        if (c.what == '(') {
            canvas.beginPass(render);
            continue;
        }
        if (c.what == ')') {
            canvas.endPass();
            continue;
        }
        if (!canvas.inPass()) canvas.beginPass(nullptr), back = true;
        switch (c.what) {
        case 'r': canvas.drawRect(p, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]); break;
        case 'c':
        case '3': {
            std::array<float, 12> at;
            std::copy_n(f.begin(), 12, at.begin());
            canvas.drawCorners(p, at, f[12], f[13], f[14], f[15], c.what == '3');
            break;
        }
        case 'b': batch = p, canvas.beginBatch(batch, p.texture, static_cast<int>(f[0])); break;
        case 'w': canvas.batchRect(batch, c.color, c.color, c.color, c.color, f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7]); break;
        case 'e': canvas.endBatch(batch); break;
        case 's': canvas.clipShape(0, 0, 0, 0, 0); break;
        case 'f': canvas.fillRectAtTask(f[0], f[1], f[2], f[3], c.color, c.mode); break;
        default: CHECK(false);
        }
    }
    if (back) canvas.endPass();
    return canvas.takePasses();
}

bool isFloat(VertexProgram program, size_t word) {
    switch (program) {
    case VertexProgram::Fill: return word != 0;
    case VertexProgram::Texture:
    case VertexProgram::ColorLevel: return word < 2 || word > (program == VertexProgram::Texture ? 2u : 3u);
    default: return word < 5;
    }
}

void compare(int number, const std::vector<DrawPass>& mine, const std::vector<DrawPass>& theirs) {
    const auto fault = [&](const char* what, size_t at) {
        std::printf("FAIL image_draw, \"%s\": %s %zu\n", kNames[number], what, at);
        ++luca_tests::failures;
    };
    if (mine.size() != theirs.size()) return fault("passes, not", theirs.size());
    for (size_t i = 0; i < mine.size(); ++i) {
        const DrawPass &a = mine[i], &b = theirs[i];
        if (a.target != b.target) return fault("target of pass", i);
        if (a.commands.size() != b.commands.size() || a.vertices.size() != b.vertices.size()) return fault("size of pass", i);
        for (size_t k = 0; k < a.commands.size(); ++k) {
            const DrawCommand &c = a.commands[k], &d = b.commands[k];
            if (c.kind != d.kind || c.blend != d.blend || c.depth != d.depth || c.pair != d.pair || c.texture != d.texture || c.count != d.count || c.offset != d.offset)
                return fault("state of command", k);
            if (c.topology != d.topology) return fault("shape of command", k);
            if (c.kind != DrawCommand::Kind::Draw) continue;
            const size_t corners = c.topology == Topology::Lines ? 2 : c.topology == Topology::Triangles ? 3 : 4;
            const VertexProgram program = shaderPair(c.pair).vertex;
            const size_t words = static_cast<size_t>(vertexStride(program)) / 4;
            for (size_t w = 0; w < c.count * corners * words; ++w) {
                uint32_t x, y;
                std::memcpy(&x, a.vertices.data() + c.offset + 4 * w, 4), std::memcpy(&y, b.vertices.data() + d.offset + 4 * w, 4);
                if (x == y) continue;
                float g, h;
                std::memcpy(&g, &x, 4), std::memcpy(&h, &y, 4);
                // The last bits of sine and cosine differ from one math library to the next.
                if (!isFloat(program, w % words) || !(std::fabs(g - h) < 2e-3f)) return fault("vertices of command", k);
            }
        }
    }
}

void drawsAsTheExe() {
    for (int number = 0; number < kCases; ++number) {
        Scene scene;
        {
            Image image(scene.services), mask(scene.services);
            Layer layer(scene.services);
            arrange(number, image, layer, mask, scene.textures);
            image.prepareDraw();
            const RenderTarget* render = image.merged ? &image.merged->target() : image.maskMerge.render ? &image.maskMerge.render->target() : nullptr;
            CHECK_EQ(render != nullptr, number == 11 || number == 12);
            if (number == 12) {
                // The merged picture stands in its render as far from the mask's corner as on the screen.
                CHECK_EQ(image.maskMerge.x, 190);
                CHECK_EQ(image.maskMerge.y, 96);
            } else {
                scene.canvas.beginPass(nullptr);
                image.draw(255);
                scene.canvas.endPass();
            }
            const std::vector<DrawPass> mine = scene.canvas.takePasses();
            compare(number, mine, replay(kExpected[number], scene, render));
            // Everything the merging changes for a while is as it was.
            CHECK_EQ(image.params.mode, static_cast<int>(kModeNormal));
            CHECK_EQ(image.merging, false);
            CHECK_EQ(image.place[0].x.held, 200.0f);
            CHECK_EQ(image.color[0], number == 11 ? 0x80ffffffu : 0xffffffffu);
        }
        scene.effects->endFrame();
    }
}

// What keeps a picture from being drawn.
void drawsNothing() {
    for (int why = 0; why < 7; ++why) {
        Scene scene;
        Image image(scene.services), mask(scene.services);
        Layer layer(scene.services);
        arrange(0, image, layer, mask, scene.textures);
        switch (why) {
        case 0: image.visible = false; break;
        case 1: image.shown = false; break;
        case 2: image.neverDrawn = true; break;
        case 3: image.onlyLanguage = 2; break;  // the player reads language 0
        case 4: image.layers = &layer, image.layerIndex = 0, layer.visible = false; break;
        case 5: image.layers = &layer, image.layerIndex = 0, layer.hiddenWithCg = true, scene.world->lookingAtCg = true; break;
        case 6: place(image, 1400.0f, 100.0f); break;  // to the right of the screen
        default: break;
        }
        scene.canvas.beginPass(nullptr);
        image.draw(255);
        scene.canvas.endPass();
        for (const DrawPass& pass : scene.canvas.takePasses()) {
            for (const DrawCommand& c : pass.commands) CHECK(c.kind != DrawCommand::Kind::Draw);
        }
    }
}

// A task of the script draws the mask into a render of its own (not in Kanon.exe). The render lies where a picture of its place
// would: moved with the screen's shift. The mask's kind does not matter: a picture with kind 0 is merged too.
void takesTheMaskOfATask() {
    Scene scene(LucaGame::Cartagra);
    Image image(scene.services), mask(scene.services);
    Layer layer(scene.services);
    arrange(0, image, layer, mask, scene.textures);
    RenderPicture task(scene.services);
    task.begin(), task.end();
    task.setPosition(150.0f, 70.0f);
    scene.world->maskTask = [&task](int number) { return number == 2 ? &task : nullptr; };
    scene.world->shiftX = 5.5f;
    image.maskIsTask = true, image.maskIndex = 2;
    image.prepareDraw();
    CHECK(image.maskMerge.render != nullptr);
    // CARTAGRA.exe 0x14017ace0 keeps where the picture stands to its mask: x = (10 - 20 + 5.5) + (200 - (int)155.5) = 40.5, cut.
    CHECK_EQ(image.maskMerge.x, 40);
    CHECK_EQ(image.maskMerge.y, 26);
    scene.effects->endFrame();
    // CARTAGRA.exe's faces' mask lies in the window's layer: it moves and shakes with it, and the picture stands the other way to it.
    Layer window(scene.services);
    window.shake[0].x = 7.0f, window.shake[0].y = -3.0f;
    task.layer = &window;
    CHECK_EQ(task.viewAsIs().x, 162.0f);
    CHECK_EQ(task.viewAsIs().y, 67.0f);
    CHECK(task.viewAsIs().inLayer);
    CHECK_EQ(task.viewAsIs().layerShakeX, 7.0f);
    task.layer = nullptr;
    // No task draws a mask of this number, and there is no mask picture either.
    image.maskIndex = 1;
    image.maskMerge = {};
    image.prepareDraw();
    CHECK(image.maskMerge.render == nullptr);
}

// A mask of a kind that names one of several pictures (MASK in a script): they are objects of their own, not one array.
void takesTheMaskByItsPlace() {
    const auto drawn = [](int number) {
        Scene scene;
        Image image(scene.services), first(scene.services), second(scene.services);
        Layer layer(scene.services);
        arrange(0, image, layer, first, scene.textures);
        arrange(0, image, layer, second, scene.textures);
        second.texture = &scene.textures[1];
        Image* const items[2] = {&first, &second};
        image.mask = &first, image.maskItems = items;
        image.maskKind = static_cast<int16_t>(MaskKind::Item);
        image.maskIndex = static_cast<decltype(image.maskIndex)>(number);
        image.prepareDraw();
        scene.canvas.beginPass(nullptr);
        image.draw(255);
        scene.canvas.endPass();
        std::vector<std::array<uint32_t, 3>> textures;
        for (const DrawPass& pass : scene.canvas.takePasses())
            for (const DrawCommand& c : pass.commands)
                if (c.kind == DrawCommand::Kind::Draw) textures.push_back(c.texture);
        return textures;
    };
    CHECK(!drawn(0).empty() && drawn(0).back()[1] != 0);
    CHECK(drawn(0).back()[1] != drawn(1).back()[1]);
}

// Of a picture with versions for languages the one of the player's is shown, at its own size.
void takesTheLanguage() {
    Scene scene;
    Image image(scene.services), mask(scene.services);
    Layer layer(scene.services);
    arrange(0, image, layer, mask, scene.textures);
    image.languages = 2;
    scene.services.language = static_cast<Language>(2);  // there is no third version: the last one
    image.chooseLanguage();
    CHECK(image.texture == &scene.textures[1]);
    CHECK_EQ(image.width, 40.0f);
    CHECK_EQ(image.sourceHeight, 24.0f);
    // A picture that shows only a part of itself keeps its size.
    scene.services.language = static_cast<Language>(0);
    image.width = 30.0f;
    image.chooseLanguage();
    CHECK(image.texture == &scene.textures[0]);
    CHECK_EQ(image.width, 30.0f);
}
#endif

}  // namespace

#ifndef IMAGE_DRAW_ARRANGEMENTS_ONLY
namespace luca_tests {
void imageDrawTests() {
    drawsAsTheExe();
    drawsNothing();
    takesTheMaskOfATask();
    takesTheMaskByItsPlace();
    takesTheLanguage();
}
}  // namespace luca_tests
#endif
