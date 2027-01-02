// Unit tests for nyan_render's message layout, on made-up text, and for GameSession's story modes,
// on a made-up game. The renderer needs an OpenGL ES 3 context: SDL's offscreen video driver gives
// one (ctest sets it); without one the tests are skipped. Run via `ctest`.

#include "diesel/renderer.hpp"  // (render/src: the renderer behind the Diesel session)
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <unistd.h>
#include <zlib.h>

#include "emote_file.hpp"
#include "tone_ogg.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/common/file_source.hpp"
#include "nyan/cs2/asset_index.hpp"
#include "nyan/cs2/cst_scene.hpp"
#include "nyan/cs2/emote_player.hpp"
#include "nyan/cs2/message_text.hpp"
#include "nyan/cs2/particle.hpp"
#include "nyan/ig/game.hpp"
#include "nyan/ig/host.hpp"
#include "nyan/render/game_session.hpp"
#include "nyan/render/ig_session.hpp"
#include "nyan/render/stage_renderer.hpp"

namespace {

int failures = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

#define CHECK_EQ(actual, expected) CHECK((actual) == (expected))

// tools/gen/layout_test_font.py: a TrueType font of only a blank .notdef 500 units wide (1000 per
// em). At size 20 every character is 10 pixels wide in proportional text; in fixed pitch a
// single-byte one is 10 and a double-byte one 20.
const char kLayoutFont[] =
    "\x00\x01\x00\x00\x00\x07\x00\x40\x00\x02\x00\x30\x63\x6d\x61\x70\x00\x0c\x00\x46"
    "\x00\x00\x00\xfc\x00\x00\x00\x2c\x67\x6c\x79\x66\x00\x00\x00\x00\x00\x00\x01\x2c"
    "\x00\x00\x00\x01\x68\x65\x61\x64\x5f\x16\x40\xe0\x00\x00\x00\x7c\x00\x00\x00\x36"
    "\x68\x68\x65\x61\x03\x22\x01\x2e\x00\x00\x00\xb4\x00\x00\x00\x24\x68\x6d\x74\x78"
    "\x01\xf4\x00\x00\x00\x00\x00\xf8\x00\x00\x00\x04\x6c\x6f\x63\x61\x00\x00\x00\x00"
    "\x00\x00\x01\x28\x00\x00\x00\x04\x6d\x61\x78\x70\x00\x02\x00\x02\x00\x00\x00\xd8"
    "\x00\x00\x00\x20\x00\x01\x00\x00\x00\x01\x00\x00\x0b\x4c\x31\xbb\x5f\x0f\x3c\xf5"
    "\x00\x03\x03\xe8\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x03\x00\x02\x00\x00\x00\x00\x00\x00"
    "\x00\x01\x00\x00\x03\x20\xff\x38\x00\x00\x01\xf4\x00\x00\x00\x00\x00\x00\x00\x01"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x01\x00\x00"
    "\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x01\xf4\x00\x00\x00\x00\x00\x02\x00\x00\x00\x03"
    "\x00\x00\x00\x14\x00\x03\x00\x01\x00\x00\x00\x14\x00\x04\x00\x18\x00\x00\x00\x02"
    "\x00\x02\x00\x00\x00\x00\xff\xff\x00\x00\xff\xff\x00\x01\x00\x00\x00\x00\x00\x00"
    "\x00\x00\x00\x00";

}  // namespace

namespace nyan::render {

// Reaches StageRenderer::layoutMessage and the layout settings drawUi sets before it (a friend).
struct StageRendererTest {
    struct Laid {
        std::vector<int> line;  // each item's line, from 0
        std::vector<int> pen;   // and where its cell starts, from the box's left
    };
    // `raw` (message markup, UTF-8) at size 20, lines 30 apart, in a box `width` wide whose right
    // margin leaves `slack` more room at a line's end; the given line-break sets (null: the engine's
    // defaults).
    static Laid layout(StageRenderer& r, const std::string& raw, float width, float slack, bool proportional,
                       const std::string* sets = nullptr, float spacing = 0, bool noPullBack = false) {
        r.opt_.noBreakPullBack = noPullBack;
        r.proportional_ = proportional;
        r.wrapSlack_ = slack;
        r.letterSpacing_ = spacing;
        r.hanging_ = false;
        r.kinsoku_ = sets;
        const float sizes[5] = {20, 20, 20, 20, 20};
        const auto glyphs = r.layoutMessage(cs2::parseMessage(raw, true), {0, 0, width, 400}, sizes, 30);
        r.kinsoku_ = nullptr;
        r.letterSpacing_ = 0;
        r.opt_.noBreakPullBack = false;
        Laid out;
        for (const auto& g : glyphs) {
            out.line.push_back(static_cast<int>(std::lround(g.y / 30)));
            out.pen.push_back(static_cast<int>(std::lround(g.pen)));
        }
        return out;
    }
    // Ruby: `raw` laid out as `layout` does, with ruby size `rubySize` at every level, the text box
    // `width` wide from x 0. Each glyph: where its cell starts, its top, and the base glyph a ruby
    // glyph shows with (-1 for the text's own).
    struct Glyph {
        int pen, y, revealAt;
    };
    static std::vector<Glyph> ruby(StageRenderer& r, const std::string& raw, float width, float rubySize, float rubyOffset = 0) {
        r.proportional_ = false;
        r.wrapSlack_ = 0;
        r.letterSpacing_ = 0;
        r.hanging_ = false;
        r.kinsoku_ = nullptr;
        std::fill(std::begin(r.rubySizes_), std::end(r.rubySizes_), rubySize);
        r.rubyOffset_ = rubyOffset;
        const float sizes[5] = {20, 20, 20, 20, 20};
        const auto glyphs = r.layoutMessage(cs2::parseMessage(raw, true), {0, 100, width, 400}, sizes, 30);
        std::fill(std::begin(r.rubySizes_), std::end(r.rubySizes_), 10.0f);
        r.rubyOffset_ = 0;
        std::vector<Glyph> out;
        for (const auto& g : glyphs) {
            out.push_back({static_cast<int>(std::lround(g.pen)), static_cast<int>(std::lround(g.y)), g.revealAt});
        }
        return out;
    }
    // Where the plane's surface point (x, y) lands on the screen at a frame.
    static std::pair<float, float> planePoint(StageRenderer& r, const cs2::Plane& p, float x, float y, uint64_t frame) {
        cs2::Stage stage;
        stage.planes[1] = p;
        const auto v = r.planeXform(stage, 1, cs2::Moment{frame}).apply(x, y);
        return {v.x, v.y};
    }
    // The 1 / w the plane's shader works out where a point shows, and the engine's: 1000 / (1000 - z).
    static std::pair<float, float> planeRhw(StageRenderer& r, const cs2::Plane& p, const cs2::Plane& camera, float x, float y) {
        cs2::Stage stage;
        stage.planes[1] = p;
        stage.planes[cs2::kCameraPlane] = camera;
        const auto xf = r.planeXform(stage, 1, cs2::Moment{});
        const auto v = xf.apply(x, y);
        const auto [a, b, c] = xf.rhw();
        const float z = (x - xf.baseX) * xf.scaleX * xf.m02 + (y - xf.baseY) * xf.scaleY * xf.m12 + xf.posZ * xf.m22;
        return {a * v.x + b * v.y + c, cs2::planePerspective(z)};
    }
    // Two pixels of a 400 x 100 picture, its left half red and the rest green, drawn on the plane.
    static std::pair<uint32_t, uint32_t> tiltedPixels(StageRenderer& r, const cs2::Plane& p, std::pair<int, int> a, std::pair<int, int> b) {
        r.opt_.externalTexture = [](const std::string&, int& w, int& h, Bytes& out) {
            w = 400, h = 100;
            for (int i = 0; i < w * h; ++i) {
                const bool left = i % w < 200;
                for (int v : {left ? 255 : 0, left ? 0 : 255, 0, 255}) out.push_back(static_cast<uint8_t>(v));
            }
            return true;
        };
        cs2::Stage stage;
        stage.planes[1] = p;
        cs2::StageImage& img = stage.layer(cs2::Layer::Cg)[0];
        img.parts = {"@halves"};
        img.plane = 1;
        const int width = r.opt_.virtualWidth, height = r.opt_.virtualHeight;
        r.captureBase(cs2::Stage{}, 1, 0);  // makes the target used here
        glBindFramebuffer(GL_FRAMEBUFFER, r.base_.fbo);
        glViewport(0, 0, width, height);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        r.begin(width, height);
        r.drawPlane(stage, 1, {{cs2::Layer::Cg, 0, &img, 0, 0}}, cs2::Moment{});
        r.flush();
        const auto [first, second, unused] = basePixels(r, a, b, a);
        return {first, second};
    }
    // The same of plane 1 as the stage has it, over black (or a grey).
    static std::array<uint32_t, 3> planePixels(StageRenderer& r, const cs2::Stage& stage, std::pair<int, int> a, std::pair<int, int> b, std::pair<int, int> c, float grey = 0.0f) {
        const int width = r.opt_.virtualWidth, height = r.opt_.virtualHeight;
        r.captureBase(cs2::Stage{}, 1, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, r.base_.fbo);
        glViewport(0, 0, width, height);
        glClearColor(grey, grey, grey, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        r.begin(width, height);
        r.drawPlane(stage, 1, r.planeItems(stage).at(1), cs2::Moment{});
        r.flush();
        return basePixels(r, a, b, c);
    }
    // Three pixels of the base image (captureBase), 0xRRGGBB.
    static std::array<uint32_t, 3> basePixels(StageRenderer& r, std::pair<int, int> a, std::pair<int, int> b, std::pair<int, int> c) {
        std::array<uint32_t, 3> out{};
        glBindFramebuffer(GL_FRAMEBUFFER, r.base_.fbo);
        size_t i = 0;
        for (const auto& at : {a, b, c}) {
            uint8_t px[4] = {};
            glReadPixels(at.first, r.opt_.virtualHeight - 1 - at.second, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            out[i++] = uint32_t{px[0]} << 16 | uint32_t{px[1]} << 8 | px[2];
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        return out;
    }
    // A picture "@mask" of one colour (its width, height and RGBA) for the images that name it.
    static void maskPicture(StageRenderer& r, int w, int h, std::array<uint8_t, 4> rgba, const std::string& name = "@mask") {
        r.opt_.externalTexture = [=](const std::string&, int& ow, int& oh, Bytes& out) {
            ow = w, oh = h;
            for (int i = 0; i < w * h; ++i) out.insert(out.end(), rgba.begin(), rgba.end());
            return true;
        };
        r.missingTextures_.erase(name);
    }
    // Pictures "@p<n>" of 40 x 30 pixels, each of its own pattern in opaque and half-clear pixels, `turn`
    // giving all of them another one.
    static void patterns(StageRenderer& r, const int& turn) {
        r.opt_.externalTexture = [&turn](const std::string& name, int& w, int& h, Bytes& out) {
            w = 40, h = 30;
            const int seed = std::atoi(name.c_str() + 2) * 37 + turn * 91;
            for (int i = 0; i < w * h; ++i) {
                const int x = i % w, y = i / w;
                for (int v : {x * 6 + seed, y * 8 + seed * 3, (x ^ y) * 5, (x / 8 + y / 8 + seed) % 3 ? 255 : 120}) out.push_back(static_cast<uint8_t>(v));
            }
            return true;
        };
    }
    // While two screens are mixed: whether the mix goes into a target without the scene's stencil (some
    // drivers draw with one attached a little differently), the scene's own having it.
    static bool stencilPlaces(StageRenderer& r, const cs2::Transition& tr, uint64_t frame) {
        if (!r.mixes(tr, frame)) return true;
        const auto attached = [](GLuint fbo) {
            GLint type = GL_NONE;
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
            return type != GL_NONE;
        };
        return !attached(r.composed_->fbo) && attached(r.scene_.fbo);
    }
    // Pictures for particles, "@soft..." a round cloud and "@hard..." a chequered one, 64 pixels wide, and "@full" /
    // "@holes", opaque and with every fourth column clear.
    static void clouds(StageRenderer& r) {
        r.opt_.externalTexture = [](const std::string& name, int& w, int& h, Bytes& out) {
            w = h = 64;
            for (int i = 0; i < w * h; ++i) {
                const int x = i % w, y = i / w;
                const float d = std::hypot(static_cast<float>(x) - 31.5f, static_cast<float>(y) - 31.5f) / 31.0f;
                const float soft = d >= 1 ? 0.0f : 0.5f + 0.5f * std::cos(d * 3.14159265f);
                const bool cloud = name.starts_with("@soft"), hard = name.starts_with("@hard");
                const int a = cloud ? static_cast<int>(std::lround(200 * soft)) : hard ? ((x / 4 + y / 4) % 2 ? 255 : 0) : name.starts_with("@holes") && x % 4 == 0 ? 0 : 255;
                const std::array<int, 4> px = cloud || hard ? std::array<int, 4>{230, 120, 60, a} : std::array<int, 4>{x * 4, y * 4, 128, a};
                for (int v : px) out.push_back(static_cast<uint8_t>(v));
            }
            return true;
        };
    }
    static void textureBudget(StageRenderer& r, size_t bytes) { r.opt_.textureBudgetBytes = bytes; }
    // No picture loads.
    static void noPictures(StageRenderer& r) {
        r.opt_.externalTexture = [](const std::string&, int&, int&, Bytes&) { return false; };
    }
    // A white quad drawn over black through a 1x1 screen mask of colour (r, g, b, a), limited by
    // channel `channel` (0-3: red, green, blue, alpha; a plane's mask image `\\mr` .. `\\ma`): the
    // red of the 4x4 target's middle pixel.
    static int maskedWhite(StageRenderer& r, const uint8_t rgba[4], uint8_t channel) {
        GLuint tex = 0, fbo = 0, mask = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        glViewport(0, 0, 4, 4);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glGenTextures(1, &mask);
        glBindTexture(GL_TEXTURE_2D, mask);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        r.begin(4, 4);
        r.screenMask_ = mask;
        r.screenMaskRect_ = {0, 0, 4, 4};
        r.screenMaskChannel_ = channel;
        const StageRenderer::Vec2 c[4] = {{0, 0}, {4, 0}, {4, 4}, {0, 4}};
        r.quadCorners(StageRenderer::Mode::Solid, 0, c, 0, 0, 0, 0, 0xFFFFFFFFu, 1.0f);
        r.flush();
        r.screenMask_ = 0;
        r.screenMaskChannel_ = 3;
        uint8_t px[4] = {};
        glReadPixels(2, 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &fbo);
        glDeleteTextures(1, &tex);
        glDeleteTextures(1, &mask);
        return px[0];
    }
};

}  // namespace nyan::render

namespace {

using nyan::render::StageRendererTest;
using Lines = std::vector<int>;

// Ruby, `[base/reading]` (amakanoPlus.exe 0x67a290; the same group reader in cs2.exe and
// YukikoiMelt.exe): the reading takes no room on the line and sits its own size above its base. In
// fixed pitch at size 20 a single-byte character is 10 wide, at ruby size 10 it is 5.
void testRuby(nyan::render::StageRenderer& r) {
    using G = StageRendererTest::Glyph;
    auto pens = [](const std::vector<G>& g) {
        std::vector<int> p;
        for (const auto& x : g) p.push_back(x.pen);
        return p;
    };
    // A reading no wider than its base is spread over it: 10 pixels of room in three gaps (3, 3, 4).
    auto g = StageRendererTest::ruby(r, "[AB/xy]", 400, 10);
    CHECK_EQ(g.size(), size_t{4});
    CHECK_EQ(pens(g), (Lines{0, 10, 3, 11}));
    CHECK_EQ(g[2].y, 90);  // 10 above the line at y 100
    CHECK_EQ(g[2].revealAt, 1);
    CHECK_EQ(g[3].revealAt, 1);
    CHECK_EQ(g[0].revealAt, -1);
    // A wider one is centred on it and kept inside the box's left edge.
    g = StageRendererTest::ruby(r, "[A/wxyz]", 400, 10);
    CHECK_EQ(pens(g), (Lines{0, 0, 5, 10, 15}));
    g = StageRendererTest::ruby(r, "CD[A/wxyz]E", 400, 10);
    CHECK_EQ(pens(g), (Lines{0, 10, 20, 30, 15, 20, 25, 30}));
    CHECK_EQ(g[4].revealAt, 2);
    // ... and its right edge: from 20 it would end at 50, past the box's 40.
    g = StageRendererTest::ruby(r, "CDE[A/wxyzuv]", 40, 10);
    CHECK_EQ(pens(g), (Lines{0, 10, 20, 30, 10, 15, 20, 25, 30, 35}));
    // A ruby glyph at or left of an earlier base glyph shows with that one.
    g = StageRendererTest::ruby(r, "[AB/wxyzuv]", 400, 10);
    CHECK_EQ(g[2].revealAt, 0);
    CHECK_EQ(g[3].revealAt, 1);
    // The reading takes no room: four base characters fill a line 40 wide.
    g = StageRendererTest::ruby(r, "ABC[D/wxyz]", 40, 10);
    CHECK_EQ(g[3].y, 100);
    // `layout ruby` lowers it; `\fr<n>` sets its size (here 20: 10 wide, 20 above).
    g = StageRendererTest::ruby(r, "[A/x]", 400, 10, 4);
    CHECK_EQ(g[1].y, 94);
    g = StageRendererTest::ruby(r, "\\fr20;[AB/x]", 400, 10);
    CHECK_EQ(g[2].y, 80);
    CHECK_EQ(g[2].pen, 5);
    // A `/` outside a group, or in a reading, is drawn.
    g = StageRendererTest::ruby(r, "a/b[A/x/y]", 400, 10);
    CHECK_EQ(g.size(), size_t{7});
}

// The channels a mask can be read through.
void testMaskChannel(nyan::render::StageRenderer& r) {
    const uint8_t rgba[4] = {200, 100, 50, 255};
    const int want[4] = {200, 100, 50, 255};
    for (uint8_t ch = 0; ch < 4; ++ch) {
        const int got = StageRendererTest::maskedWhite(r, rgba, ch);
        CHECK(std::abs(got - want[ch]) <= 2);
    }
}

// A tilted plane, or one with a position z (`shake` with one), is drawn in perspective about its
// position: a point's distance times 1000 / (1000 - z) (cs2.exe 0x5883d0, 0x5828e0, 0x57ca10).
void testPlanePerspective(nyan::render::StageRenderer& r) {
    auto near = [](std::pair<float, float> v, float x, float y) { return std::fabs(v.first - x) < 0.1f && std::fabs(v.second - y) < 0.1f; };
    nyan::cs2::Plane p;
    p.baseX = 500, p.baseY = 0;
    p.x = nyan::cs2::Tween::constant(500);
    p.y = nyan::cs2::Tween::constant(300);
    CHECK(near(StageRendererTest::planePoint(r, p, 900, 100, 0), 900, 400));
    // A y tilt: x 400 from the base goes to 400 cos and z -400 sin, away from the screen; the other
    // side comes nearer.
    p.rotY = 60;
    CHECK(near(StageRendererTest::planePoint(r, p, 900, 100, 0), 648.54f, 374.27f));
    CHECK(near(StageRendererTest::planePoint(r, p, 100, 100, 0), 193.98f, 453.01f));
    // A half turn mirrors it flat.
    p.rotY = 180;
    CHECK(near(StageRendererTest::planePoint(r, p, 900, 100, 0), 100, 400));
    // A sway in z alone makes the whole plane larger and smaller: 1.25 times at z 200.
    p.rotY = 0;
    nyan::cs2::Motion m;
    m.kind = nyan::cs2::Motion::Kind::Shake;
    m.period = 10;
    m.a[2] = 1;
    m.a[4] = 200;
    p.motions.push_back(m);
    CHECK(near(StageRendererTest::planePoint(r, p, 900, 100, 5), 1000, 425));

    // The picture goes over the tilted plane in true perspective (the vertices' rhw), a turned and
    // scaled camera included.
    nyan::cs2::Plane t, camera;
    t.baseX = 200, t.baseY = 100;
    t.x = nyan::cs2::Tween::constant(400);
    t.y = nyan::cs2::Tween::constant(300);
    t.rotX = 20, t.rotY = -50, t.rotation = 30;
    camera.x = nyan::cs2::Tween::constant(40);
    camera.rotation = 15;
    camera.scaleX = 1.5f, camera.scaleY = 0.75f;
    for (auto [x, y] : {std::pair{0.0f, 0.0f}, {640.0f, 0.0f}, {0.0f, 480.0f}, {640.0f, 480.0f}}) {
        const auto [drawn, engine] = StageRendererTest::planeRhw(r, t, camera, x, y);
        CHECK(std::fabs(drawn - engine) < 1e-3f);
        const auto [plain, same] = StageRendererTest::planeRhw(r, t, nyan::cs2::Plane{}, x, y);
        CHECK(std::fabs(plain - same) < 1e-3f);
    }
    // x 200 of 400 shows at 100 / (1 + 0.1732) = 85.2 from the position, not at half the far edge's 148.6.
    nyan::cs2::Plane q;
    q.x = nyan::cs2::Tween::constant(100);
    q.y = nyan::cs2::Tween::constant(100);
    q.rotY = 60;
    const auto [left, right] = StageRendererTest::tiltedPixels(r, q, {183, 130}, {187, 130});
    CHECK_EQ(left, 0xFF0000u);
    CHECK_EQ(right, 0x00FF00u);
    StageRendererTest::noPictures(r);
}

// `baseimg <n>`: plane n's own pictures, where its position puts them, unturned and unscaled, and no
// other plane's (sscript 0x077683: cut out of the surface the image slots are drawn into).
void testBaseImage(nyan::render::StageRenderer& r) {
    using namespace nyan::cs2;
    auto solid = [](int32_t plane, int32_t x, uint32_t argb) {
        StageImage img;
        img.solid = true;
        img.solidColor = argb;
        img.solidWidth = 100, img.solidHeight = 100;
        img.x = Tween::constant(x);
        img.plane = plane;
        return img;
    };
    Stage stage;
    stage.layer(Layer::Cg)[0] = solid(1, 0, 0xFFFF0000u);
    stage.layer(Layer::Cg)[1] = solid(2, 200, 0xFF00FF00u);
    Plane p;
    p.baseX = 50, p.baseY = 0;
    p.x = Tween::constant(350);
    p.y = Tween::constant(0);
    p.scaleX = p.scaleY = 3;
    p.rotation = 45;
    p.alpha = Tween::constant(100);
    stage.planes[1] = p;
    CHECK(!r.captureBase(stage, 1, 0));  // no window and no size: nothing to cut
    p.width = 640, p.height = 360;
    stage.planes[1] = p;
    CHECK(r.captureBase(stage, 1, 0));
    const auto [a, b, c] = StageRendererTest::basePixels(r, {310, 50}, {290, 50}, {250, 50});
    CHECK_EQ(a, 0xFF0000u);
    CHECK_EQ(b, 0u);
    CHECK_EQ(c, 0u);

    // A colour plane: the pictures under the colour, cut at its size.
    Plane colour = p;
    colour.fill = true, colour.fillColor = 0xFF0000FFu;
    colour.fillWidth = 330, colour.fillHeight = 100;
    stage.planes[1] = colour;
    CHECK(r.captureBase(stage, 1, 0));
    const auto [d, e, f] = StageRendererTest::basePixels(r, {310, 50}, {340, 50}, {250, 50});
    CHECK_EQ(d, 0xFF0000u);
    CHECK_EQ(e, 0u);
    CHECK_EQ(f, 0u);

    // Another plane's pictures in the same window come along, from where that plane's window lies.
    Plane big, part;
    big.hasVram = part.hasVram = true;
    big.width = 400, big.height = 300;
    part.width = 200, part.height = 300;
    part.vramX = 200;
    stage.planes[1] = big;
    stage.planes[2] = part;
    stage.layer(Layer::Cg)[1] = solid(2, 50, 0xFF00FF00u);
    CHECK(r.captureBase(stage, 1, 0));
    const auto [g, h, i] = StageRendererTest::basePixels(r, {50, 50}, {150, 50}, {300, 50});
    CHECK_EQ(g, 0xFF0000u);
    CHECK_EQ(h, 0u);
    CHECK_EQ(i, 0x00FF00u);
}

// A mask image on a plane (`\\mr` `\\mg` `\\mb` `\\ma` = 1..4: byte number - 1 of its B, G, R, A
// pixels, cs2.exe 0x58e3c0) limits the images under it, not those above, and nothing on the plane
// shows beside it (sscript's native 339).
void testMaskImage(nyan::render::StageRenderer& r) {
    using namespace nyan::cs2;
    CHECK_EQ(int{maskByteChannel(1)}, 2);
    CHECK_EQ(int{maskByteChannel(2)}, 1);
    CHECK_EQ(int{maskByteChannel(3)}, 0);
    CHECK_EQ(int{maskByteChannel(4)}, 3);
    StageRendererTest::maskPicture(r, 100, 100, {51, 102, 153, 255});
    auto solid = [](int32_t x, int32_t width, uint32_t argb) {
        StageImage img;
        img.solid = true;
        img.solidColor = argb;
        img.solidWidth = width, img.solidHeight = 100;
        img.x = Tween::constant(x);
        img.plane = 1;
        return img;
    };
    const int want[4] = {153, 102, 51, 255};
    for (uint8_t number = 1; number <= 4; ++number) {
        Stage stage;
        stage.planes[1] = Plane{};
        stage.planes[1].width = 640, stage.planes[1].height = 360;
        stage.layer(Layer::Bg)[0] = solid(0, 200, 0xFFFFFFFFu);  // under the mask, and beside it
        StageImage& mask = stage.layer(Layer::Bg)[1];
        mask.parts = {"@mask"};
        mask.plane = 1;
        mask.maskChannel = number;
        stage.layer(Layer::Bg)[2] = solid(50, 150, 0xFF00FF00u);  // above it
        stage.layer(Layer::Bg)[0].depth = 1, mask.depth = 2, stage.layer(Layer::Bg)[2].depth = 3;
        CHECK(r.captureBase(stage, 1, 0));
        const auto [under, above, beside] = StageRendererTest::basePixels(r, {25, 50}, {75, 50}, {150, 50});
        CHECK(std::abs(static_cast<int>(under & 0xFF) - want[number - 1]) <= 2);
        CHECK_EQ(above, 0x00FF00u);
        CHECK_EQ(beside, 0u);
    }
    // The base image's cut (the size less the window's corner) holds for a masked plane too.
    {
        Stage cut;
        Plane p;
        p.hasVram = true, p.vramX = 50, p.vramY = 0;
        p.width = 100, p.height = 100;
        cut.planes[1] = p;
        cut.layer(Layer::Bg)[0] = solid(0, 100, 0xFFFFFFFFu);
        StageImage& mask = cut.layer(Layer::Bg)[1];
        mask.parts = {"@mask"};
        mask.plane = 1;
        mask.maskChannel = 4;
        cut.layer(Layer::Bg)[0].depth = 1, mask.depth = 2;
        CHECK(r.captureBase(cut, 1, 0));
        const auto [inside, past, unused] = StageRendererTest::basePixels(r, {25, 50}, {75, 50}, {150, 50});
        CHECK_EQ(inside, 0xFFFFFFu);
        CHECK_EQ(past, 0u);
        CHECK_EQ(unused, 0u);
    }
    // A mask picture that does not load leaves the plane showing nothing.
    StageRendererTest::noPictures(r);
    Stage stage;
    stage.planes[1] = Plane{};
    stage.planes[1].width = 640, stage.planes[1].height = 360;
    stage.layer(Layer::Bg)[0] = solid(0, 200, 0xFFFFFFFFu);
    StageImage& lost = stage.layer(Layer::Bg)[1];
    lost.parts = {"@no-such-mask"};
    lost.plane = 1;
    lost.maskChannel = 4;
    stage.layer(Layer::Bg)[0].depth = 1, lost.depth = 2;
    CHECK(r.captureBase(stage, 1, 0));
    const auto [under, unused1, unused2] = StageRendererTest::basePixels(r, {25, 50}, {75, 50}, {150, 50});
    CHECK_EQ(under & 0xFFFFFFu, 0u);
}

// A plane with a blend mode meets what is behind it with its pictures composed, and only where they are.
void testPlaneBlend(nyan::render::StageRenderer& r) {
    using namespace nyan::cs2;
    Stage stage;
    Plane p;
    p.width = 640, p.height = 360;
    p.blendMode = 1;  // added
    stage.planes[1] = p;
    for (int i = 0; i < 2; ++i) {
        StageImage img;
        img.solid = true;
        img.solidColor = i ? 0xFF00FF00u : 0xFFFF0000u;
        img.solidWidth = i ? 50 : 100, img.solidHeight = 100;
        img.plane = 1;
        img.depth = static_cast<float>(i + 1);
        stage.layer(Layer::Bg)[i] = img;
    }
    const auto added = StageRendererTest::planePixels(r, stage, {25, 50}, {75, 50}, {150, 50});
    CHECK_EQ(added[0] & 0xFFFFFFu, 0x00FF00u);  // not red and green together
    CHECK_EQ(added[1] & 0xFFFFFFu, 0xFF0000u);
    CHECK_EQ(added[2] & 0xFFFFFFu, 0u);
    // Multiplied over white: the pictures' colours, and the white stays where the plane has none.
    stage.planes[1].blendMode = 3;
    const auto multiplied = StageRendererTest::planePixels(r, stage, {25, 50}, {75, 50}, {150, 50}, 1.0f);
    CHECK_EQ(multiplied[0] & 0xFFFFFFu, 0x00FF00u);
    CHECK_EQ(multiplied[1] & 0xFFFFFFu, 0xFF0000u);
    CHECK_EQ(multiplied[2] & 0xFFFFFFu, 0xFFFFFFu);
    // A clear mask picture cuts the plane's pictures away: what is behind stays there too.
    StageRendererTest::maskPicture(r, 100, 100, {255, 255, 255, 0}, "@clear");
    StageImage& mask = stage.layer(Layer::Bg)[2];
    mask.parts = {"@clear"};
    mask.plane = 1;
    mask.maskChannel = 4;
    mask.depth = 3;
    const auto masked = StageRendererTest::planePixels(r, stage, {25, 50}, {75, 50}, {150, 50}, 1.0f);
    CHECK_EQ(masked[0] & 0xFFFFFFu, 0xFFFFFFu);
    CHECK_EQ(masked[1] & 0xFFFFFFu, 0xFFFFFFu);
    CHECK_EQ(masked[2] & 0xFFFFFFu, 0xFFFFFFu);
}

// A half-transparent plane shows its pictures composed first: what one hides does not show through it.
void testPlaneOpacity(nyan::render::StageRenderer& r) {
    using namespace nyan::cs2;
    auto solid = [](int32_t width, uint32_t argb, float depth) {
        StageImage img;
        img.solid = true;
        img.solidColor = argb;
        img.solidWidth = width, img.solidHeight = 100;
        img.plane = 1;
        img.depth = depth;
        return img;
    };
    Stage stage;
    Plane p;
    p.width = 640, p.height = 360;
    p.alpha = Tween::constant(128);
    stage.planes[1] = p;
    stage.layer(Layer::Bg)[0] = solid(100, 0xFFFF0000u, 1);
    stage.layer(Layer::Bg)[1] = solid(50, 0xFF00FF00u, 2);
    for (const bool turned : {false, true}) {
        if (turned) stage.planes[1].rotation = 180, stage.planes[1].x = Tween::constant(640), stage.planes[1].y = Tween::constant(360);
        const auto spot = [&](int x, int y) { return turned ? std::pair{639 - x, 359 - y} : std::pair{x, y}; };
        const auto [both, under, beside] = StageRendererTest::planePixels(r, stage, spot(25, 50), spot(75, 50), spot(150, 50));
        CHECK(std::abs(static_cast<int>((both >> 8) & 0xFF) - 128) <= 2);
        CHECK_EQ(both & 0xFF00FFu, 0u);  // no red
        CHECK(std::abs(static_cast<int>(under >> 16) - 128) <= 2);
        CHECK_EQ(under & 0xFFFFu, 0u);
        CHECK_EQ(beside, 0u);
    }
}

// An image slot's picture is drawn unturned: the engine's draw of an image slot (sscript's native 732)
// passes no angle, so a rotation motion on the slot (`mcrot`) leaves the picture as it is.
void testImageSlotUnturned(nyan::render::StageRenderer& r) {
    nyan::cs2::StageImage img;
    img.solid = true;
    img.solidColor = 0xFFFFFFFFu;
    img.solidWidth = 200, img.solidHeight = 20;
    img.x = nyan::cs2::Tween::constant(400);
    img.y = nyan::cs2::Tween::constant(200);
    nyan::cs2::Motion m;
    m.kind = nyan::cs2::Motion::Kind::Rotate;
    m.loop = true;
    m.a[0] = 8;  // a turn about z every 8 frames: a quarter turn at frame 2
    img.motions.push_back(m);
    const std::vector<uint32_t> px = r.captureImage(img, 2);
    auto white = [&](int x, int y) {
        const size_t i = static_cast<size_t>(y) * 1024 + static_cast<size_t>(x);
        return i < px.size() && (px[i] & 0xFFFFFFu) == 0xFFFFFFu;
    };
    CHECK(white(590, 210));   // the bar's far end, where it lies unturned
    CHECK(!white(395, 300));  // not turned down about its corner
}

// A choice screen beside the window goes into the window's priority bands (the engine's one depth
// list of FE planes, Nekopara cs2.exe 0x67b800): its options' plane (55000) under the window's
// plane (60000), a confirm dialog the window started (61000, 62000) over the options.
void testWindowBand() {
    using nyan::render::StageRenderer;
    auto q = [](const char* name, int32_t layer) {
        nyan::cs2::FesQuad f;
        f.texture = name;
        f.layer = layer;
        return f;
    };
    const std::vector<nyan::cs2::FesQuad> window = {q("frame", 60000), q("frame2", 60000), q("bg", 61000),
                                                     q("yes", 62000)};
    const std::vector<nyan::cs2::FesQuad> choice = {q("opt", 55000), q("optstr", 56000), q("tie", 60000)};
    auto names = [](const std::vector<nyan::cs2::FesQuad>& v) {
        std::string s;
        for (const auto& f : v) s += f.texture + " ";
        return s;
    };
    CHECK_EQ(names(StageRenderer::windowBand(window, choice, INT32_MIN, INT32_MAX)),
             std::string("opt optstr frame frame2 tie bg yes "));
    // One band (a text step between): only its quads, still merged.
    CHECK_EQ(names(StageRenderer::windowBand(window, choice, INT32_MIN, 60000)),
             std::string("opt optstr frame frame2 tie "));
    CHECK_EQ(names(StageRenderer::windowBand(window, choice, 60000, INT32_MAX)), std::string("bg yes "));
    CHECK_EQ(names(StageRenderer::windowBand(window, {}, 55000, 61000)), std::string("frame frame2 bg "));
}

// The line loop's break steps also run at the end of the text, with the last item (cs2.exe
// 0x6958b2 -> 0x6958e0 -> 0x694b90). Fixed pitch, size 20: a double-byte character 20 pixels.
void testEndOfText(nyan::render::StageRenderer& r) {
    // An opener ending the text goes to a line of its own,
    auto l = StageRendererTest::layout(r, "あいう「", 400, 0, false);
    // A line's pitch: `move` (10 here) under the tallest character above, the last one before that
    // line counting too.
    {
        const auto g = StageRendererTest::ruby(r, "A\\n\\f40;B\\nC\\f20;D\\nE\\nF", 400, 10);
        std::string tops;
        for (const auto& k : g) tops += std::to_string(k.y) + " ";
        CHECK_EQ(tops, std::string("100 100 130 130 180 180 180 230 230 260 "));
    }
    // Codes right before a wrapped character end the line above, each with its spacing: the centred
    // line moves by half of theirs.
    CHECK_EQ(StageRendererTest::layout(r, "\\pcああああああ", 100, 0, false, nullptr, 2).pen.at(0), 7);
    CHECK_EQ(StageRendererTest::layout(r, "\\pcああああ\\r\\rああ", 100, 0, false, nullptr, 2).pen.at(0), 5);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 1}));
    CHECK_EQ(l.pen.back(), 0);
    // several one to a line (the step keeps a line's first item, and that line ends the text too),
    l = StageRendererTest::layout(r, "あいう「「", 400, 0, false);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 1, 2}));
    // and one alone stays.
    l = StageRendererTest::layout(r, "「", 400, 0, false);
    CHECK_EQ(l.line, (Lines{0}));
    // A line break ends its line itself: the step then looks at the break, not at the opener.
    l = StageRendererTest::layout(r, "あ「\\nい", 400, 0, false);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 1}));
    // An opener that overflows goes down there, and the line it opens keeps it.
    l = StageRendererTest::layout(r, "あああああ「", 100, 0, false);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 1}));
    // Proportional text the same; an opener on the end of a word stays with it (fitted: words whole).
    l = StageRendererTest::layout(r, "abc (", 400, 0, true);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 1}));
    l = StageRendererTest::layout(r, "abc(", 400, 0, true);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0}));
}

// A plain space opening a later line keeps its width; only a full-width space placed first there
// has none (cs2.exe 0x69585f-0x69587d: the line's first item sets the flag the test reads).
void testLineStartSpace(nyan::render::StageRenderer& r) {
    // After a line break,
    auto l = StageRendererTest::layout(r, "ab\\n cd", 400, 0, false);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 1, 1, 1}));
    CHECK_EQ(l.pen[4], 10);
    // and after a wrap: four full stops hang and the space after them does not fit; with more than
    // three no-line-start characters to pull back over, the break stays after the stops (0x694c50),
    // and the next line starts with the space.
    l = StageRendererTest::layout(r, "あああああ.... x", 100, 50, false);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1}));
    CHECK_EQ(l.pen[10], 10);
    // A full-width space opening a later line takes no room,
    l = StageRendererTest::layout(r, "ab\\n　cd", 400, 0, false);
    CHECK_EQ(l.pen[4], 0);
    // but only as the line's first item: after a plain space it keeps its width,
    l = StageRendererTest::layout(r, "ab\\n 　c", 400, 0, false);
    CHECK_EQ(l.pen[5], 30);
    // and so does a second one, the first being placed too (with no width),
    l = StageRendererTest::layout(r, "ab\\n　　c", 400, 0, false);
    CHECK_EQ(l.pen[4], 0);
    CHECK_EQ(l.pen[5], 20);
    // also on a line a wrap opens (sets without the full-width space, so it does not hang);
    const std::string none[3] = {"", "", ""};
    l = StageRendererTest::layout(r, "ああああ　　い", 80, 0, false, none);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 1, 1, 1}));
    CHECK_EQ(l.pen[5], 0);
    CHECK_EQ(l.pen[6], 20);
    // and the first line keeps them all.
    l = StageRendererTest::layout(r, "　　c", 400, 0, false);
    CHECK_EQ(l.pen[2], 40);
    // A control code before the space (an alignment, `\r`, `\@`) is an item of the line already:
    // the space keeps its width (the codes 1-3, 7 and 8 of cs2.exe 0x695640); `\w0` is no item.
    l = StageRendererTest::layout(r, "ab\\n\\r　cd", 400, 0, false);
    CHECK_EQ(l.pen[4], 20);
    l = StageRendererTest::layout(r, "ab\\n\\w0　cd", 400, 0, false);
    CHECK_EQ(l.pen[4], 0);
    l = StageRendererTest::layout(r, "\\pcab\\n\\pc　cd", 100, 0, false);
    CHECK_EQ(l.pen[3], 30);
    CHECK_EQ(l.pen[4], 50);
    // A half-width kana is one Shift-JIS byte: half a cell, as the letters are.
    l = StageRendererTest::layout(r, "ｱb", 400, 0, false);
    CHECK_EQ(l.pen[1], 10);
    // With a letter spacing every item is followed by it, the code and the line break too: a
    // centred line starts 2 in and measures 12 + 12 + 2 of the 98 left.
    l = StageRendererTest::layout(r, "\\pcab\\nc", 100, 0, false, nullptr, 2);
    CHECK_EQ(l.pen[0], 38);
    CHECK_EQ(l.pen[1], 50);
}

// Proportional text keeps words whole (fitted); a run with no ASCII letter, digit or quote mark is
// no word, whatever sets the script loads, so its characters take the engine's break: set-0 ones
// hang at a line's end while they fit in the full width (cs2.exe 0x694c50). Every character is 10
// pixels; the box is 100 wide with 40 more at a line's end.
void testPunctuationRuns(nyan::render::StageRenderer& r) {
    auto l = StageRendererTest::layout(r, "aaaaaaaaa ♪」", 100, 40, true);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
    CHECK_EQ(l.pen[10], 100);
    // A run holding a letter or a digit is a word and goes down whole.
    l = StageRendererTest::layout(r, "aaaaaaaaa abc", 100, 40, true);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1}));
    l = StageRendererTest::layout(r, "aaaaaaaaa 1」", 100, 40, true);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1}));
    // So does a quote mark: ♪" stays whole within the full width (♪ alone would leave " to the next
    // line).
    l = StageRendererTest::layout(r, "aaaaaaaa ♪\"", 100, 40, true);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
    // Where a script empties the sets (only the full-width space left in set 0), nothing hangs and
    // the break stays at the overflow (0x6958e0 -> 0x694b90 / 0x694c50 / 0x694ec0 move nothing):
    // ～ ends the line and ♪ opens the next,
    const std::string emptied[3] = {"\xE3\x80\x80", "", ""};
    l = StageRendererTest::layout(r, "aaaaaaaa ～♪", 100, 0, true, emptied);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}));
    // 」 after …… goes down alone, though the run would fit in the full width,
    l = StageRendererTest::layout(r, "aaaaaaa ……」", 100, 40, true, emptied);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1}));
    // ASCII no-line-start punctuation makes no word though the sets leave it out: ! does not hang,
    l = StageRendererTest::layout(r, "aaaaaaaa !!!", 100, 40, true, emptied);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1}));
    // and a word still goes down whole.
    l = StageRendererTest::layout(r, "aaaaaaaaa abc", 100, 40, true, emptied);
    CHECK_EQ(l.line, (Lines{0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1}));
}

// A character that may not start a line and does not fit pulls the one before down with it; in
// 2.6.1.23 it opens the next line alone (Grisaia.exe 0x4e5230). Five characters fill the box.
void testBreakPullBack(nyan::render::StageRenderer& r) {
    auto both = [&](const std::string& raw, float slack, bool old) {
        return StageRendererTest::layout(r, raw, 100, slack, false, nullptr, 0, old).line;
    };
    CHECK_EQ(both("あああああ。い", 0, false), (Lines{0, 0, 0, 0, 1, 1, 1}));
    CHECK_EQ(both("あああああ。い", 0, true), (Lines{0, 0, 0, 0, 0, 1, 1}));
    // One that fits in the margin hangs in both; the next does not.
    CHECK_EQ(both("あああああ！」い", 30, false), (Lines{0, 0, 0, 0, 1, 1, 1, 1}));
    CHECK_EQ(both("あああああ！」い", 30, true), (Lines{0, 0, 0, 0, 0, 0, 1, 1}));
    // A full-width space stays whatever the room, and a line break after it ends its line; the old
    // loop leaves such a space to the next line.
    CHECK_EQ(both("あああああ　\\nい", 30, false), (Lines{0, 0, 0, 0, 0, 0, 0, 1}));
    CHECK_EQ(both("あああああ　\\nい", 30, true), (Lines{0, 0, 0, 0, 0, 1, 1, 2}));
    CHECK_EQ(both("あああああ　い", 0, true), (Lines{0, 0, 0, 0, 0, 1, 1}));
}

// The bytes of a KIF archive (not encrypted) and of a .cst scene (not compressed), as core_tests
// writes them.
void putLE32(std::string& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i)));
}

std::string kifFile(const std::vector<std::pair<std::string, std::string>>& files) {
    std::string out("KIF\0", 4);
    putLE32(out, static_cast<uint32_t>(files.size()));
    uint32_t offset = 8 + 72 * static_cast<uint32_t>(files.size());
    for (const auto& [name, data] : files) {
        std::string n = name;
        n.resize(64, '\0');
        out += n;
        putLE32(out, offset);
        putLE32(out, static_cast<uint32_t>(data.size()));
        offset += static_cast<uint32_t>(data.size());
    }
    for (const auto& f : files) out += f.second;
    return out;
}

std::string fesFile(const std::string& text) {
    uLongf size = compressBound(static_cast<uLong>(text.size()));
    std::string z(size, '\0');
    compress(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()));
    z.resize(size);
    std::string out("FES\0", 4);
    putLE32(out, static_cast<uint32_t>(z.size()));
    putLE32(out, static_cast<uint32_t>(text.size()));
    putLE32(out, 0);
    return out + z;
}

std::string cstFile(const std::vector<std::pair<nyan::cs2::CstLineType, std::string>>& lines) {
    std::string offsets, strings;
    for (const auto& [type, text] : lines) {
        putLE32(offsets, static_cast<uint32_t>(strings.size()));
        strings += '\x01';
        strings += static_cast<char>(type);
        strings += text;
        strings += '\0';
    }
    std::string body;
    putLE32(body, static_cast<uint32_t>(12 + offsets.size() + strings.size()));
    putLE32(body, 0);
    putLE32(body, 0);
    putLE32(body, static_cast<uint32_t>(offsets.size()));
    body += offsets + strings;
    std::string out = "CatScene";
    putLE32(out, 0);
    putLE32(out, static_cast<uint32_t>(body.size()));
    return out + body;
}

// A made-up sscript.kcs holding only a skip test (a switch on `keyskip` with cases 0, 1 and 2, two
// asks for key 12, then the auto tests up to `ret 0, 0`), with or without the test of `auto`'s fifth
// number (see core_tests' testStoryInputModes). Operand types: 3 a number, 0x33 memory.
std::string kcsFile(bool autoNumber) {
    std::string code;
    auto ins = [&](uint8_t op, std::initializer_list<std::pair<uint8_t, uint32_t>> args) {
        code.push_back(static_cast<char>(op));
        for (auto [type, v] : args) {
            code.push_back(static_cast<char>(type));
            putLE32(code, v);
        }
    };
    const uint8_t num = 3, mem = 0x33, sp = 0x63;
    ins(0x25, {{mem, 0x28708}});
    ins(0x33, {});
    for (uint32_t k = 0; k < 3; ++k) ins(0x34, {{num, k}, {num, 100}});
    ins(0x29, {{num, 100}});
    for (int k = 0; k < 2; ++k) ins(0x25, {{num, 12}}), ins(0x2b, {{num, 285}, {num, 4}});
    if (autoNumber) {
        ins(0x0c, {{mem, 0x28860}});
        ins(0x0d, {{mem, 0x28854}, {sp, 0}});
    } else {
        ins(0x0e, {{mem, 0x20b70}, {mem, 0x8000009cu}});
    }
    ins(0x2c, {{num, 4}, {num, 0}});
    ins(0x2c, {{num, 0}, {num, 0}});
    std::string out(0x34, '\0');
    std::copy_n("KCS", 4, out.begin());
    out[4 + 2 * 4] = 0x34;
    for (int b = 0; b < 4; ++b) out[4 + 3 * 4 + static_cast<size_t>(b)] = static_cast<char>(code.size() >> (8 * b));
    uLongf size = compressBound(static_cast<uLong>(code.size()));
    std::string z(size, '\0');
    compress(reinterpret_cast<Bytef*>(z.data()), &size, reinterpret_cast<const Bytef*>(code.data()), static_cast<uLong>(code.size()));
    return out + z.substr(0, size);
}

// GameSession's story modes, with the older sscript (no fifth-number test) and the newer one: the
// window's commands while the Force Skip key is held (counted or not) and under the scene's `auto
// on`, and skip mode, which stays on but skips only where the skip test counts it.
void testStoryModes(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using State = nyan::cs2::ScenePlayer::State;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-modes-" + std::to_string(::getpid()));
    for (const bool newer : {false, true}) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
            {"sscript.kcs", kcsFile(newer)},
            {"start.cst", cstFile({{T::Message, "One"},       // 0
                                   {T::Input, ""},            // 1
                                   {T::Command, "auto on"},   // 2
                                   {T::Message, "Two"},       // 3
                                   {T::Input, ""},            // 4
                                   {T::Command, "auto off"},  // 5
                                   {T::Command, "keyskip off"},
                                   {T::Message, "Three"},     // 7
                                   {T::Input, ""},            // 8
                                   {T::Command, "keyskip"},
                                   {T::Message, "Four"},      // 10
                                   {T::Input, ""},            // 11
                                   {T::Message, "Five"},      // 12
                                   {T::Input, ""},            // 13
                                   {T::Command, "keyskip off"},
                                   {T::Message, "Six"},       // 15
                                   {T::Input, ""}})},         // 16
        });
        nyan::render::Session::Options o;
        o.fallbackFont = font;
        nyan::render::GameSession s(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        auto& game = s.game();
        auto& p = game.player();
        const auto& w = game.windowScript();
        auto& conf = game.config_store();
        auto steps = [&](int n) {
            for (int k = 0; k < n; ++k) s.step();
        };
        // The input line the story waits at (-1: not at one).
        auto at = [&] { return p.state() == State::Input ? static_cast<int>(p.lineIndex()) : -1; };
        auto slots = [&] {
            std::string out;
            for (int k = 0; k < 12; ++k) out += w.slotOn(k) ? '1' : '0';
            return out;
        };
        auto clickTo = [&](int line) {
            for (int k = 0; k < 20 && at() != line; ++k) {
                s.advance();
                s.step();
            }
        };
        steps(3);
        const int one = at();
        CHECK(one >= 0);
        const std::string usual = slots();
        CHECK_EQ(usual.substr(1, 1) + usual.substr(8, 1), std::string("11"));  // auto, hide
        // The key held where it does not count (ctrlmode, unread text): the story stays, and every
        // command is off while it is held (not mode 0, all on).
        conf["ctrlmode"] = 1;
        s.key(17, true);
        steps(3);
        CHECK_EQ(at(), one);
        CHECK_EQ(slots(), std::string("000000000000"));
        s.key(17, false);
        steps(1);
        CHECK_EQ(slots(), usual);
        conf["ctrlmode"] = 0;
        // The scene's `auto on`: every command off, the player's auto too.
        clickTo(one + 3);
        steps(1);  // the commands as the step after the line sees them
        CHECK_EQ(at(), one + 3);
        CHECK(p.sceneAuto());
        CHECK_EQ(slots(), std::string("000000000000"));
        s.setAuto(true);
        steps(1);
        CHECK_EQ(slots(), std::string("000000000000"));
        s.setAuto(false);
        // Skip mode there (text read or not): the window shows it (slot 0), but only where the skip
        // test lets it does it pass the forced auto's message; the older test never does.
        conf["fullskip"] = 1;
        s.setSkip(true);
        steps(5);
        CHECK_EQ(slots().substr(0, 1), std::string("1"));
        if (newer) {
            CHECK_EQ(at(), one + 7);  // on to the `keyskip off` stretch, where skip mode holds
        } else {
            CHECK_EQ(at(), one + 3);
            s.setSkip(false);
            clickTo(one + 7);
            s.setSkip(true);
        }
        // `keyskip off`: skip mode stays on and does not skip.
        steps(5);
        CHECK_EQ(at(), one + 7);
        CHECK_EQ(slots().substr(0, 1), std::string("1"));
        s.setSkip(false);
        clickTo(one + 10);
        CHECK_EQ(at(), one + 10);
        // The key held where it counts: no skip mode for the window either (its slot 0 off too).
        s.key(17, true);
        s.step();
        CHECK_EQ(slots(), std::string("000000000000"));
        s.key(17, false);
        // `keyskip` on again: skip mode passes the messages up to the next `keyskip off`.
        s.setSkip(true);
        steps(5);
        CHECK_EQ(at(), one + 15);
    }
    fs::remove_all(dir);
    // A `fesjs` screen in the story: skip mode goes on after it, and auto with it.
    for (const bool skip : {true, false}) {
        fs::create_directories(dir);
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
            {"card.fes", fesFile("#START\nwait 5\nexit 0\n#END\n")},
            {"start.cst", cstFile({{T::Message, "One"}, {T::Input, ""}, {T::Command, "fesjs card"}, {T::Message, "Two"}, {T::Input, ""},
                                   {T::Message, "Three"}, {T::Input, ""}, {T::Command, "wait"}})},
        });
        nyan::render::Session::Options o;
        o.fallbackFont = font;
        nyan::render::GameSession s(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        auto& p = s.game().player();
        for (int k = 0; k < 3; ++k) s.step();
        CHECK(p.state() == State::Input);
        const auto one = p.lineIndex();
        s.game().config_store()["fullskip"] = 1;
        if (skip) s.setSkip(true);
        else s.setAuto(true);
        bool screen = false;
        for (int k = 0; k < 2000 && p.lineIndex() != one + 5; ++k) {
            s.step();
            screen = screen || p.state() == State::Fes;
        }
        CHECK(screen);
        CHECK_EQ(p.lineIndex(), one + 5);
        fs::remove_all(dir);
    }
    // The Confirm key held: its repeats go where the press went. A press a screen took is not the
    // story's once the screen has closed; one the story took goes on turning its pages.
    {
        fs::create_directories(dir);
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
            {"card.fes", fesFile("#DEFINE\nPLANE pl\nBUTTON b\n#OBJECT SIZE PRI DISP\npl 1280,720 10 1\n#OBJECT SIZE PL PRI ENABLE\n"
                                 "b 1280,720 pl 1 1\n#START\nnext WAIT\n#WAIT\nnothing\n#b.PUSH_L\nexit 0\n#END\n")},
            {"start.cst", cstFile({{T::Command, "fesjs card"}, {T::Message, "One"}, {T::Input, ""}, {T::Message, "Two"}, {T::Input, ""},
                                   {T::Message, "Three"}, {T::Input, ""}, {T::Command, "wait"}})},
        });
        nyan::render::Session::Options o;
        o.fallbackFont = font;
        nyan::render::GameSession s(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        auto& p = s.game().player();
        s.frame(1280, 720);
        s.pointerMove(100, 100);
        for (int k = 0; k < 5; ++k) s.step();
        CHECK(p.state() == State::Fes);
        s.pointerMove(110, 110);
        s.step();
        s.key(13, true);
        for (int k = 0; k < 20 && p.state() != State::Input; ++k) s.step();
        CHECK(p.state() == State::Input);
        const auto one = p.lineIndex();
        for (int k = 0; k < 100; ++k) {
            s.key(13, true);
            s.step();
        }
        CHECK_EQ(p.lineIndex(), one);
        s.key(13, false);
        for (int k = 0; k < 100 && p.lineIndex() <= one; ++k) {
            s.key(13, true);
            s.step();
        }
        CHECK(p.lineIndex() > one);
        fs::remove_all(dir);
    }
    {
        fs::create_directories(dir);
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({
            {"card.fes", fesFile("#START\nwait 5\nexit 0\n#END\n")},
            {"start.cst", cstFile({{T::Message, "One"}, {T::Input, ""}, {T::Command, "fesjs card"}, {T::Message, "Two"}, {T::Input, ""},
                                   {T::Message, "Three"}, {T::Input, ""}, {T::Command, "wait"}})},
        });
        nyan::render::Session::Options o;
        o.fallbackFont = font;
        nyan::render::GameSession s(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        auto& p = s.game().player();
        for (int k = 0; k < 3; ++k) s.step();
        const auto one = p.lineIndex();
        for (int k = 0; k < 400 && p.lineIndex() < one + 5; ++k) {
            s.key(13, true);
            s.step();
        }
        CHECK(p.lineIndex() >= one + 5);
        fs::remove_all(dir);
    }
}


// --- Innocent Grey's session (ig_session.cpp) around a frozen frame, with a made-up Hiver folder ---------------------

void igPutVarint(nyan::Bytes& out, uint32_t v) {
    uint8_t groups[5];
    int n = 0;
    do {
        groups[n++] = static_cast<uint8_t>(v & 0x7f);
        v >>= 7;
    } while (v);
    for (int i = n - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>((groups[i] << 1) | (i == 0 ? 1 : 0)));
}

// script.iga (IGA0 version 2) holding scripts stored NOTed, as the games keep them.
nyan::Bytes igArchive(const std::vector<std::pair<std::string, nyan::Bytes>>& scripts) {
    nyan::Bytes index, names, data;
    uint32_t nameAt = 0;
    for (const auto& [name, bytes] : scripts) {
        igPutVarint(index, nameAt);
        igPutVarint(index, static_cast<uint32_t>(data.size()));
        igPutVarint(index, static_cast<uint32_t>(bytes.size()));
        for (unsigned char c : name) igPutVarint(names, c);
        nameAt += static_cast<uint32_t>(name.size());
        for (size_t i = 0; i < bytes.size(); ++i)
            data.push_back(static_cast<uint8_t>(static_cast<uint8_t>(~bytes[i]) ^ ((i + 2) & 0xff)));
    }
    nyan::Bytes out = {'I', 'G', 'A', '0', 0x12, 0x34, 0x56, 0x78, 2, 0, 0, 0, 2, 0, 0, 0};
    igPutVarint(out, static_cast<uint32_t>(index.size()));
    out.insert(out.end(), index.begin(), index.end());
    igPutVarint(out, static_cast<uint32_t>(names.size()));
    out.insert(out.end(), names.begin(), names.end());
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

// A Script.dll with Hiver's timestamp (0x599f3338) and one section: enough for GameFiles to call the folder Hiver.
nyan::Bytes igHiverPe() {
    nyan::Bytes b(0x400, 0);
    auto le32 = [&](size_t at, uint32_t v) {
        for (int k = 0; k < 4; ++k) b[at + k] = static_cast<uint8_t>(v >> (8 * k));
    };
    b[0] = 'M', b[1] = 'Z';
    le32(0x3c, 0x80);
    b[0x80] = 'P', b[0x81] = 'E';
    b[0x84] = 0x4c, b[0x85] = 0x01, b[0x86] = 1;
    le32(0x88, 0x599f3338);
    b[0x94] = 0xe0;
    b[0x98] = 0x0b, b[0x99] = 0x01;
    le32(0x98 + 28, 0x10000000);
    const size_t sec = 0x98 + 0xe0;
    std::memcpy(&b[sec], ".text", 5);
    le32(sec + 8, 0x100);
    le32(sec + 12, 0x1000);
    le32(sec + 16, 0x100);
    le32(sec + 20, 0x200);
    return b;
}

// var 0 = 0; var 0 += 1 while var 0 < n (two instructions a turn); ba (the fast-forward off); 5a.
nyan::Bytes igCounter(uint32_t n) {
    nyan::Bytes b = {0x04, 0x08, 0, 0, 0, 0, 0, 0, 0x05, 0x08, 0, 0, 1, 0, 0, 0, 0x09, 0x10, 0, 0, 0, 0, 0, 0};
    for (uint32_t v : {n, 8u})
        for (int k = 0; k < 4; ++k) b.push_back(static_cast<uint8_t>(v >> (8 * k)));
    b.insert(b.end(), {0xba, 0x04, 0, 0, 0x5a, 0x04, 0, 0});
    return b;
}

// The session's half of a frozen frame (render/src/ig_session.cpp): the window's messages queued while the window
// thread waits for the frame lock (toWindow) and run in order when the frame ends, dropped for good on a hang; the
// clock following real time while a long frame runs and not ticking until it ends.
void testIgSession(const nyan::Bytes& font) {
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-ig-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir / "plugin");
    std::ofstream(dir / "plugin" / "Script.dll", std::ios::binary) << std::string(
        reinterpret_cast<const char*>(igHiverPe().data()), igHiverPe().size());
    // h.s: the counter to 0x90000 (past one slice), then a jump to itself instead of ba.
    nyan::Bytes h = igCounter(0x90000);
    h.resize(32);
    h.insert(h.end(), {0x0d, 0x08, 0, 0, 32, 0, 0, 0});
    const nyan::Bytes iga = igArchive({{"l.s", igCounter(700000)},
                                       {"j.s", nyan::Bytes{0x0d, 0x08, 0, 0, 0, 0, 0, 0}},
                                       {"h.s", h}});
    std::ofstream(dir / "script.iga", std::ios::binary) << std::string(reinterpret_cast<const char*>(iga.data()), iga.size());
    nyan::render::Session::Options o;
    o.fallbackFont = font;
    auto open = [&] {
        return nyan::render::createIgSession(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
    };
    {
        // A long frame after a frame that posted WM_USER (a window-mode request): the window thread waits for the
        // frame lock while the step function's loop runs on.
        auto s = open();
        nyan::ig::Game& g = nyan::render::igGame(*s);
        g.startScript("l.s");
        g.setWindowMode(1);
        s->step();  // one instruction; UpdateFrameBuffer posts WM_USER
        CHECK(g.host.modePosted && !g.frozen());
        g.interp().fastForward = true;
        const uint32_t before = g.now();
        s->step();  // a million instructions: the frame stays open
        CHECK(g.frameOpen() && g.windowThreadWaiting());
        CHECK_EQ(g.now(), before);  // no pacer tick: the frame has not ended
        // The window's messages meanwhile: kept in order. Alt+Enter's argument is read when it runs.
        s->wheel(1);
        s->wheel(-2);
        s->key(0x12, true);
        s->key(0x0d, true);  // Alt+Enter: ChangeWindowMode(GetWindowMode() == 0)
        s->key(0x0d, false);
        s->key(0x12, false);
        CHECK_EQ(g.windowMode(), 0);
        CHECK_EQ(g.host.windowModeRequest, 1);
        SDL_Delay(40);
        s->step();  // the loop leaves: the frame ends, the posted mode lands, then the queued messages run
        CHECK(!g.frameOpen() && !g.windowThreadWaiting());
        // The clock: the real time since the long frame's last slice began (at least the 40 ms), then one period.
        CHECK(g.now() >= before + 40 + 18);
        // Alt+Enter ran after the frame: GetWindowMode() was 1 by then, so it asked for 0, between frames: at once.
        CHECK_EQ(g.windowMode(), 0);
        s->step();
        CHECK_EQ(g.input().wheel, -240);  // the later wheel message ran last
    }
    {
        // Alt+F4 while the window thread waits: OnExit runs only when the frame ends.
        auto s = open();
        nyan::ig::Game& g = nyan::render::igGame(*s);
        g.startScript("l.s");
        g.setWindowMode(1);
        s->step();
        g.interp().fastForward = true;
        s->step();
        CHECK(g.windowThreadWaiting());
        s->key(0x12, true);
        s->key(0x73, true);
        s->key(0x73, false);
        s->key(0x12, false);
        CHECK(!g.exitRequested());
        s->step();
        CHECK(g.exitRequested());
    }
    {
        // No request waiting: the window thread is free during the long frame, so its messages run at once.
        auto s = open();
        nyan::ig::Game& g = nyan::render::igGame(*s);
        g.startScript("l.s");
        s->step();
        g.interp().fastForward = true;
        s->step();
        CHECK(g.frameOpen() && !g.windowThreadWaiting());
        s->key(0x12, true);
        s->key(0x73, true);
        s->key(0x12, false);
        CHECK(g.exitRequested());
    }
    {
        // A hang with the window thread waiting: its messages never run (the PC's window does not respond).
        auto s = open();
        nyan::ig::Game& g = nyan::render::igGame(*s);
        g.startScript("j.s");
        g.setWindowMode(1);
        s->step();
        g.interp().fastForward = true;
        s->step();  // jump to itself: a proven endless loop
        CHECK(g.hung() && g.windowThreadWaiting());
        const uint32_t now = g.now();
        s->key(0x12, true);
        s->key(0x73, true);
        s->key(0x12, false);
        for (int k = 0; k < 3; ++k) s->step();
        CHECK(!g.exitRequested());
        CHECK_EQ(g.windowMode(), 0);
        CHECK_EQ(g.now(), now);
    }
    {
        // A long frame that turns into a hang: the messages queued while it ran are dropped with it.
        auto s = open();
        nyan::ig::Game& g = nyan::render::igGame(*s);
        g.startScript("h.s");
        g.setWindowMode(1);
        s->step();
        g.interp().fastForward = true;
        s->step();
        CHECK(g.frameOpen() && g.windowThreadWaiting());
        s->key(0x12, true);
        s->key(0x73, true);
        s->key(0x12, false);
        for (int k = 0; k < 3; ++k) s->step();
        CHECK(g.hung());
        CHECK(!g.exitRequested());
        CHECK(nyan::render::igCloseWindow(*s));  // a window that does not answer is ended
    }
    {
        // The host's part (ig/host.hpp). A resume file that is not a save of this game: dropped, a fresh start.
        nyan::render::Session::Options so = o;
        so.saveDirectory = (dir / "saves").string();
        const fs::path resume = dir / "saves" / "nyanroid-resume.dat";  // the store's "save/" is its folder
        fs::create_directories(resume.parent_path());
        std::ofstream(resume, std::ios::binary) << "zq";
        auto s = nyan::render::createIgSession(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, so);
        nyan::ig::Game& g = nyan::render::igGame(*s);
        CHECK(!fs::exists(resume));
        CHECK_EQ(g.state(), nyan::ig::states::Logos);
        // The logos: no story, so Return to Title and Settings are refused. No FLOWERS.exe: the GOG name.
        CHECK(!s->inStory());
        CHECK(!s->returnToTitle());
        CHECK(!s->openSettings());
        CHECK(!nyan::render::igExeStartup(*s).has_value());
        CHECK_EQ(s->title(), std::string("Flowers - Le Volume Sur Hiver"));
        // A story runs: the skip button pressed for the player waits for the buttons; off again, withdrawn.
        g.startScript("l.s");
        s->step();
        // No line shown yet, so the window's buttons do not run: the app menu's story items are not offered.
        CHECK(nyan::ig::storyRuns(g));
        CHECK(!nyan::ig::windowButtonsRun(g));
        CHECK(!s->inStory());
        s->setSkip(true);
        CHECK_EQ(g.text.hostButton, 4);
        s->setSkip(false);
        CHECK_EQ(g.text.hostButton, 0);
        // The window's close button: the game's quit dialog, not the end of the window.
        CHECK(!nyan::render::igCloseWindow(*s));
        s->step();
        CHECK(g.exitRequested());
        // To the background with the quit dialog up: config.dat written, no place to keep.
        s->suspend();
        CHECK(fs::exists(dir / "saves" / "config.dat"));
        CHECK(!fs::exists(resume));
    }
    fs::remove_all(dir);
}

// Smooth motion in the session: a refresh that shows a mix draws it alone (the frame itself only where it is shown or
// copied from), and a display known to be faster than the game stays that through a spell of missed refreshes.
void testIgSmooth(const nyan::Bytes& font) {
    namespace fs = std::filesystem;
    using nyan::render::Session;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-ig-smooth-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir / "plugin");
    const auto write = [&](const char* name, const nyan::Bytes& b) {
        std::ofstream(dir / name, std::ios::binary) << std::string(reinterpret_cast<const char*>(b.data()), b.size());
    };
    write("plugin/Script.dll", igHiverPe());
    // Slot 1 moves from x 100 to x 1100 in 900 ms (ops 72 and 73, linear), then Halt.
    nyan::Bytes m = {0x72, 0x14, 0, 1};
    for (int v : {100, 50, 100, 100, 255, 0, 0, 0}) m.push_back(v & 0xff), m.push_back(static_cast<uint8_t>(v >> 8));
    m.insert(m.end(), {0x73, 0x14, 1, 3});
    for (int v : {1100, 50, 100, 100}) m.push_back(v & 0xff), m.push_back(static_cast<uint8_t>(v >> 8));
    m.insert(m.end(), {255, 0, 0, 0, 0x84, 3, 0, 0, 0x74, 0x04, 0, 0, 0x5a, 0x04, 0, 0});
    write("script.iga", igArchive({{"m.s", m}}));
    Session::Options o;
    o.fallbackFont = font;
    const auto open = [&](bool smooth) {
        auto s = nyan::render::createIgSession(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        nyan::ig::Game& g = nyan::render::igGame(*s);
        g.startScript("m.s");
        nyan::ig::createLayer(g.scene.slots[1], 200, 100);
        nyan::ig::fillLayer(g.scene.slots[1], 0xff40c080);
        nyan::ig::SlotRect& r = g.scene.rect[1];
        r.x = 0, r.y = 50, r.w = r.sw = 200, r.h = r.sh = 100;
        s->setSmoothMotion(smooth);
        return s;
    };
    constexpr int kW = 320, kH = 180;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto shown = [&](Session& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    {
        // The slide, and a cross-fade begun in it from another colour: `alone` draws no frame but those shown.
        auto alone = open(true), both = open(true), off = open(false);
        int moved = 0;
        for (int f = 0; f < 70; ++f) {
            for (Session* s : {alone.get(), both.get(), off.get()}) {
                nyan::ig::Game& g = nyan::render::igGame(*s);
                if (f == 15) g.setTransitionType(0), g.beginTransition(500);
                s->step();
                if (f == 15) nyan::ig::fillLayer(g.scene.slots[1], 0xffc04010);
            }
            const nyan::Bytes frame = shown(*off, 0);
            CHECK(shown(*both, 0) == frame);
            const nyan::Bytes mix = shown(*alone, 0.5f);
            CHECK(shown(*both, 0.5f) == mix);
            moved += mix != frame;
            if (f % 7 == 3) CHECK(shown(*alone, 0) == frame);
            // Turned off and on again in the middle.
            if (f % 20 == 10) {
                alone->setSmoothMotion(false);
                CHECK(shown(*alone, 0.5f) == frame);
                alone->setSmoothMotion(true);
                CHECK(shown(*alone, 0.5f) == mix);
            }
        }
        CHECK(moved > 40);
    }
    {
        auto s = open(true);
        Session::Time now = std::chrono::steady_clock::now();
        s->setClock([&] { return now; });
        // `calls` refreshes of `ms` each: how many of them showed a frame itself, not a mix.
        const auto run = [&](int calls, double ms) {
            int whole = 0;
            for (int i = 0; i < calls; ++i) {
                now += std::chrono::nanoseconds(static_cast<int64_t>(ms * 1e6));
                s->frame(kW, kH, fbo);
                whole += s->shownFrame() == static_cast<double>(s->frameNumber());
            }
            return whole;
        };
        run(60, 1000.0 / 90);
        CHECK_EQ(run(90, 1000.0 / 90), 0);
        CHECK_EQ(run(60, 1000.0 / 45), 0);  // every second refresh missed for 1.3 s
        CHECK_EQ(run(90, 1000.0 / 90), 0);
        run(130, 1000.0 / 40);  // another display, slower than the game: its frames as they are (once it has lasted 2 s)
        CHECK_EQ(run(40, 1000.0 / 40), 40);
        run(60, 1000.0 / 90);
        CHECK_EQ(run(60, 1000.0 / 90), 0);
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Smooth motion of a CatSystem2 story, on a made-up scene of colour planes: moves, a loop, transitions
// begun in the middle of motion, a plane's fade, afterimages. Off, whole frames with pictures between
// them, and pictures between alone must agree on every frame, and the live path moves evenly.
void testStorySmooth(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-story-smooth-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::vector<std::pair<T, std::string>> lines;
    for (const char* line : {
             "pl 2 $ff40c080 200 100", "pl 2 base 0 0", "pl 2 pos 100 100", "wait 5",
             // A slide, and a new picture faded in while it goes on; one more over that fade.
             "pl 2 move 60 600 60", "wait 15",
             "pl 3 $ffc04010 300 300", "pl 3 base 0 0", "pl 3 pos 500 150", "rdraw 20", "wait 12",
             "pl 4 $ff2040f0 150 400", "pl 4 base 0 0", "pl 4 pos 60 40", "rdraw 9", "wait 40",
             // Loops, a plane's own fade, a cut while they run.
             "pl 3 mcmove 50 300 200", "pl 4 fade 30 255 40", "wait 24", "pl 5 $ff909090 90 90", "pl 5 base 0 0", "pl 5 pos 700 60", "wait 17",
             "pl 3 stop", "pl 2 mcshake 40 60 0 6", "rwmos 16 40", "wait 25", "pl 2 stop", "wbreak 30 64 64", "wait 11", "pl 5 $ffffffff 400 90", "pl 5 base 0 0", "draw 20 5", "wait 30",
             // Afterimages of a plane that stops.
             "pl 5 after 4 2", "pl 5 move 20 500 100", "wait 60", "rpflip 30", "pl 2 $ff801080 500 500", "pl 2 base 0 0", "wait 40"})
        lines.push_back({T::Command, line});
    lines.push_back({T::Message, "One"});
    lines.push_back({T::Input, ""});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({{"start.cst", cstFile(lines)}});
    constexpr int kW = 320, kH = 180;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto open = [&](bool smooth) {
        Session::Options o;
        o.fallbackFont = font;
        auto s = std::make_unique<GameSession>(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        s->setSmoothMotion(smooth);
        return s;
    };
    const auto pixels = [&] {
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    const auto shown = [&](GameSession& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        return pixels();
    };
    {
        std::vector<std::unique_ptr<GameSession>> alone;
        for (int k = 0; k < 7; ++k) alone.push_back(open(true));
        auto both = open(true), off = open(false);
        int moved = 0, wrong = 0, mixes = 0;
        for (int f = 0; f < 350; ++f) {
            // The dice of the pieces (`wbreak`) are the same for each.
            auto step = [&](GameSession& s) {
                nyan::cs2::fixRandomSeed(static_cast<uint32_t>(f));
                s.step();
            };
            step(*off), step(*both);
            const nyan::Bytes frame = shown(*off, 0.5f);  // (off: always the frame itself)
            wrong += shown(*both, 0) != frame;
            const nyan::Bytes mix = shown(*both, 0.5f);
            moved += mix != frame;
            wrong += shown(*both, 0) != frame;
            // Sessions that draw between frames alone, but for every seventh frame, each another.
            for (size_t k = 0; k < alone.size(); ++k) {
                step(*alone[k]);
                if (static_cast<size_t>(f) % 7 == k) wrong += shown(*alone[k], 0) != frame;
                else mixes += shown(*alone[k], 0.5f) != mix;
            }
            if (f % 50 == 20) {
                both->setSmoothMotion(false);
                wrong += shown(*both, 0.5f) != frame;
                both->setSmoothMotion(true);
                wrong += shown(*both, 0.5f) != mix;
            }
        }
        CHECK_EQ(wrong, 0);
        CHECK_EQ(mixes, 0);
        CHECK(moved > 180);
        for (const auto& s : alone) CHECK_EQ(s->missedStarts(), uint64_t{0});
        CHECK_EQ(off->game().player().frame(), alone[0]->game().player().frame());
    }
    // The live path: on faster displays the slide goes evenly, one that is not faster shows the frames.
    for (const double rate : {60.0, 90.0, 120.0, 144.0, 165.0}) {
        auto s = open(true);
        Session::Time now = std::chrono::steady_clock::now();
        s->setClock([&] { return now; });
        std::vector<double> at;
        double last = 0;
        int back = 0, whole = 0, inSlide = 0;
        for (int i = 0; i < static_cast<int>(rate * 6); ++i) {
            now += std::chrono::nanoseconds(static_cast<int64_t>(1e9 / rate));
            s->frame(kW, kH, fbo);
            back += s->shownFrame() < last;
            last = s->shownFrame();
            const auto& planes = s->game().player().stage().planes;
            const auto it = planes.find(2);
            const auto n = s->game().player().frame();
            if (it == planes.end() || !it->second.x.moves(n) || n < it->second.x.start + 2) continue;
            ++inSlide;
            whole += s->shownFrame() == static_cast<double>(s->frameNumber());
            at.push_back(s->shownFrame());
        }
        CHECK_EQ(back, 0);
        CHECK(inSlide > static_cast<int>(rate * 0.8));
        CHECK_EQ(whole, rate > 61 ? 0 : inSlide);
        double most = 0;
        for (size_t i = 1; i < at.size(); ++i) most = std::max(most, std::fabs((at[i] - at[i - 1]) * rate / 60 - 1));
        CHECK(most < 0.1);
        CHECK_EQ(s->missedStarts(), uint64_t{0});
    }
    // Skip begun in the middle of a motion: the picture between that is up is not followed by the frame
    // before it.
    for (const bool held : {false, true}) {
        auto s = open(true);
        Session::Time now = std::chrono::steady_clock::now();
        s->setClock([&] { return now; });
        const auto refresh = [&] {
            now += std::chrono::nanoseconds(1000000000 / 240);
            s->frame(kW, kH, fbo);
        };
        const auto past = [&] { return s->shownFrame() - static_cast<double>(s->frameNumber()); };
        while (s->frameNumber() < 30) refresh();
        while (past() < 0.2 || past() > 0.6) refresh();
        const double last = s->shownFrame();
        const uint64_t n = s->frameNumber();
        if (held) s->key(0x11, true);  // Ctrl
        else s->setSkip(true);
        refresh();
        CHECK_EQ(s->frameNumber(), n);
        CHECK(s->shownFrame() > last);
        // From the next frame on the story goes by in whole ones.
        while (s->frameNumber() == n) refresh();
        CHECK_EQ(past(), 0.0);
        refresh();
        CHECK_EQ(past(), 0.0);
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Smooth motion under a script that is up over the story all the time, while something moves: a frame shown by
// pictures between alone is drawn whole only where that script may wipe, and then its wipes start from it.
void testCardSmooth(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-card-smooth-" + std::to_string(::getpid()));
    constexpr int kW = 320, kH = 180;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto shown = [&](GameSession& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    for (const bool wipes : {false, true}) {
        fs::remove_all(dir);
        fs::create_directories(dir);
        const std::string head = "#DEFINE\nCPLANE card\n#OBJECT POS SIZE COLOR PRI DISP\ncard 40,40 200,120 0xffffe040 45000 1\n#START\nnext A\n#A\n";
        const std::string code = wipes ? "wait 31\ncard pos 700,300\nrwipe 12\nwait 31\ncard pos 40,40\nrwipe 12\n" : "wait 31\ncard pos 700,300\nwait 31\ncard pos 40,40\n";
        std::vector<std::pair<T, std::string>> lines;
        for (const char* line : {"pl 2 $ff40c080 300 300", "pl 2 base 0 0", "pl 2 pos 100 100", "pl 2 mcmove 50 900 300", "fesds 0 1 1 card"})
            lines.push_back({T::Command, line});
        lines.push_back({T::Message, "One"});
        lines.push_back({T::Input, ""});
        std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({{"start.cst", cstFile(lines)}, {"card.fes", fesFile(head + code + "#END\n")}});
        const auto open = [&](bool smooth) {
            Session::Options o;
            o.fallbackFont = font;
            auto s = std::make_unique<GameSession>(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
            s->setSmoothMotion(smooth);
            return s;
        };
        auto off = open(false), alone = open(true);
        int wrong = 0, moved = 0, over = 0;
        for (int f = 0; f < 240; ++f) {
            off->step(), alone->step();
            const nyan::Bytes frame = shown(*off, 0.5f);
            over += off->renderer().hadOverlay();
            // (Of a wipe under way the picture itself is looked at, else those between alone.)
            const bool look = f % 31 > 3 && f % 31 < 12;
            const nyan::Bytes other = shown(*alone, look ? 0 : 0.5f);
            if (look) wrong += other != frame;
            else moved += other != frame;
        }
        CHECK_EQ(wrong, 0);
        CHECK(moved > 150);
        CHECK(over > 230);
        if (wipes) CHECK(alone->settledFrames() > 100);
        else CHECK(alone->settledFrames() < 8);
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Smooth motion of what the scripts draw, through the session: a screen the scene starts, over a plane that moves, with
// slides, fades, a loop, wipes of the screen, a text coming in behind one, a button, a screen it starts in turn and
// random numbers. With clicks and moves of the pointer between the pictures, whole frames, the scripts' numbers and the
// dice are those without smooth motion, however the frames were shown.
void testMenuSmooth(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-menu-smooth-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string motions = "#SUBCOMMAND\noneshot move motMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n"
                                "oneshot fade motFade p[30] p[0] p[0] : [0] [1] [2]\n"
                                "continue mcmove mcMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n";
    const std::string menu = motions +
        "#DEFINE\nCPLANE back\nCPLANE bar\nCPLANE spark\nCPLANE veil\nPLANE pl\nSTRING say\nCIMAGE box\nBUTTON go\n"
        "#OBJECT POS SIZE COLOR PRI DISP\nback 100,60 900,560 0xc0203050 10 1\nbar 100,60 40,560 0xffe0a020 20 1\n"
        "spark 300,200 60,60 0xffffffff 30 1\nveil 0,0 1280,720 0x00c02040 60 1\n"
        "#OBJECT POS SIZE PRI DISP\npl 700,100 300,300 40 1\nsay 200,400 600,80 50 1\n"
        "#OBJECT PL POS SIZE COLOR PRI DISP\nbox pl 20,20 80,80 0xff30c030 1 1\n"
        "#OBJECT PL POS SIZE PRI DISP ENABLE\ngo pl 0,0 300,300 5 1 1\n"
        "#START\nbar move 70 900 60\nspark mcmove 25 600 300\nsay layout size 40\nsay layout scrolltype 1\nsay layout wipewidth 120\n"
        "say layout frame 4\nsay str Smooth\nsay draw\nnext A\n"
        "#A\nwait 40\npl move 30 750 200\nveil fade 20 0 160\nwait 33\nveil fade 9 160 0\nbar pos 100 60\nrwipe 15\nwait 20\n"
        "bar move 50 900 60\nrand 9 1 1000\n$8 += 1\nexecfes over\nwait 30\nendfes\npl move 30 700 100\nwait 35\nnext A\n"
        "#go.FOCUS\nbox color 0xffffff00\n$7 += 1\nrwipe 6\n#go.UNFOCUS\nbox color 0xff30c030\n"
        "#go.PUSH_L\nbox move 12 200 200\nrand 6 1 1000\nrwipe 8\n#END\n";
    const std::string over = motions + "#DEFINE\nCPLANE card\n#OBJECT POS SIZE COLOR PRI DISP\ncard 1280,500 300,150 0xff8020c0 55 1\n"
                             "#START\ncard move 25 900 500\nwait 1000\n#END\n";
    std::vector<std::pair<T, std::string>> lines;
    for (const char* line : {"pl 2 $ff40c080 300 300", "pl 2 base 0 0", "pl 2 pos 100 100", "pl 2 mcmove 50 900 300", "wait 10", "fesjs menu"})
        lines.push_back({T::Command, line});
    lines.push_back({T::Message, "One"});
    lines.push_back({T::Input, ""});
    std::ofstream(dir / "scene.int", std::ios::binary)
        << kifFile({{"start.cst", cstFile(lines)}, {"menu.fes", fesFile(menu)}, {"over.fes", fesFile(over)}});
    constexpr int kW = 640, kH = 360;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto shown = [&](GameSession& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    // One without smooth motion; one with, that draws every frame whole and two pictures after it; and five that draw
    // pictures between alone but for every fifth frame, each another.
    std::vector<std::unique_ptr<GameSession>> all;
    for (int k = 0; k < 7; ++k) {
        Session::Options o;
        o.fallbackFont = font;
        all.push_back(std::make_unique<GameSession>(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o));
        all.back()->setSmoothMotion(k > 0);
    }
    std::vector<std::array<int32_t, 5>> state(all.size());
    int wrong = 0, apart = 0, moved = 0, inputs = 0;
    nyan::Bytes frame;
    for (int f = 0; f < 420; ++f) {
        for (size_t k = 0; k < all.size(); ++k) {
            GameSession& s = *all[k];
            nyan::cs2::fixRandomSeed(static_cast<uint32_t>(f));
            s.step();
            const auto& v = s.game().vars();
            state[k] = {v.get(6), v.get(7), v.get(8), v.get(9), nyan::cs2::randomBetween(0, 1 << 20)};
            apart += state[k] != state[0];
            if (k == 0) {
                frame = shown(s, 0.5f);  // (off: the frame itself)
            } else if (k == 1) {
                wrong += shown(s, 0) != frame;
                moved += shown(s, 0.5f) != frame;
            } else if (static_cast<size_t>(f) % 5 == k - 2) {
                wrong += shown(s, 0) != frame;
            } else {
                shown(s, 0.3f);
            }
            // Input after a picture, the same for all: over the button and away, a press and its release.
            const float x = f % 2 ? 470.0f : 20.0f;
            if (f % 23 == 11) s.pointerMove(x, 130);
            if (f % 37 == 20) s.mouseButton(1, true, 470, 130);
            if (f % 37 == 24) s.mouseButton(1, false, 470, 130);
            inputs += f % 23 == 11 || f % 37 == 20;
            if (k > 0) shown(s, 0.8f);
        }
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(apart, 0);
    CHECK(moved > 250);
    CHECK(inputs > 100);
    CHECK(state[0][0] > 0 && state[0][1] > 5 && state[0][2] > 1 && state[0][3] > 0);  // the button was entered and pressed, the screen went round
    for (const auto& s : all) CHECK_EQ(s->missedStarts(), uint64_t{0});
    CHECK_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Smooth motion of what the scripts draw, where the next update is not as it was told. A sound that ends by itself between
// two steps sends the script on to a wipe, which starts from the frame before, whole. A tap, and one that goes on with
// the story, comes between two pictures: what is on its way goes on, as in a session that was not touched.
void testMenuSmoothTurns(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-menu-turns-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    const std::string motions = "#SUBCOMMAND\noneshot move motMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n"
                                "continue mcmove mcMove p[30] px[0] py[0] pz[0] : [0] 0 0 0 [1] [2] [3]\n";
    const std::string quiz = motions + "#DEFINE\nCPLANE back\nCPLANE bar\nCPLANE card\nSOUND se\n"
                             "#OBJECT POS SIZE COLOR PRI DISP\nback 100,60 900,560 0xc0203050 10 1\nbar 100,60 40,560 0xffe0a020 20 1\n"
                             "card 300,200 300,200 0xff40c0ff 30 1\n#OBJECT GROUP STYPE CHANNEL\nse se 1 10\n"
                             "#START\nbar mcmove 90 900 60\nnext A\n#A\n$1 += 1\nse load tone\nse play 1 0 1\nwait se\ncard pos 700 250\nrwipe 12\nwait 30\n"
                             "se load tone\nse play 1 0 1\nwait 20\nnext A\n#se.STOP\ncard pos 300 200\nrwipe 5\n#END\n";
    const std::string card = motions + "#DEFINE\nCPLANE bar\nPLANE pl\nBUTTON go\n#OBJECT POS SIZE COLOR PRI DISP\nbar 100,60 40,560 0xffe0a020 20 1\n"
                             "#OBJECT POS SIZE PRI DISP\npl 0,400 100,100 40 1\n#OBJECT PL POS SIZE PRI DISP ENABLE\ngo pl 0,0 100,100 5 1 1\n"
                             "#START\nbar move 200 900 60\nwait 1000\n#go.PUSH_L\n$2 += 1\nbar pos 600 60\n#END\n";
    const auto start = [](const char* line) {
        return cstFile({{T::Command, line}, {T::Message, "One"}, {T::Input, ""}, {T::Message, "Two"}, {T::Input, ""}});
    };
    const nyan::Bytes tone = toneOgg();
    for (const char* name : {"a", "b", "c"}) fs::create_directories(dir / name);
    std::ofstream(dir / "a" / "scene.int", std::ios::binary)
        << kifFile({{"start.cst", start("fesjs quiz")}, {"quiz.fes", fesFile(quiz)}, {"tone.ogg", std::string(tone.begin(), tone.end())}});
    std::ofstream(dir / "b" / "scene.int", std::ios::binary) << kifFile({{"start.cst", start("fesjs card")}, {"card.fes", fesFile(card)}});
    std::ofstream(dir / "c" / "scene.int", std::ios::binary) << kifFile({{"start.cst", start("fesds 0 1 1 card")}, {"card.fes", fesFile(card)}});
    constexpr int kW = 640, kH = 360;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto open = [&](const char* name, bool smooth, nyan::audio::Mixer* mixer = nullptr) {
        Session::Options o;
        o.fallbackFont = font;
        auto s = std::make_unique<GameSession>(std::make_unique<nyan::DirectoryGameFolder>((dir / name).string()), mixer, o);
        s->setSmoothMotion(smooth);
        return s;
    };
    const auto shown = [&](GameSession& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    {
        // One that draws whole frames, and five with a picture between alone but for every fifth frame, each another.
        nyan::audio::Mixer mixers[6]{nyan::audio::Mixer(48000), nyan::audio::Mixer(48000), nyan::audio::Mixer(48000),
                                     nyan::audio::Mixer(48000), nyan::audio::Mixer(48000), nyan::audio::Mixer(48000)};
        std::vector<std::unique_ptr<GameSession>> all;
        for (int k = 0; k < 6; ++k) all.push_back(open("a", k > 0, &mixers[k]));
        std::vector<float> sound(1600);
        int wrong = 0;
        nyan::Bytes frame;
        for (int f = 0; f < 240; ++f) {
            for (int k = 0; k < 6; ++k) {
                mixers[k].render(sound.data(), 800);
                all[k]->step();
                if (k == 0) frame = shown(*all[k], 0);
                else if (f % 5 == k - 1) wrong += shown(*all[k], 0) != frame;
                else shown(*all[k], 0.4f);
            }
        }
        CHECK_EQ(wrong, 0);
        CHECK(all[0]->game().vars().get(1) > 2);  // the sounds came to their ends
        for (const auto& s : all) CHECK_EQ(s->game().vars().get(1), all[0]->game().vars().get(1));
    }
    for (const char* name : {"b", "c"}) {
        // Each frame from the 20th on, another pair: one tapped between the pictures, one left alone.
        int back = 0, on = 0;
        for (int at = 20; at < 32; ++at) {
            auto touched = open(name, true), alone = open(name, true);
            for (int f = 0; f < at; ++f) {
                for (auto* s : {touched.get(), alone.get()}) s->step(), shown(*s, 0);
            }
            const nyan::Bytes frame = shown(*alone, 0);
            CHECK(shown(*touched, 0.4f) == shown(*alone, 0.4f));
            // On an empty place: a press that waits for the hover (b), a click that ends the wait of the story (c).
            touched->mouseButton(1, true, 500, 20);
            if (*name == 'c') touched->mouseButton(1, false, 500, 20);
            const nyan::Bytes then = shown(*touched, 0.6f);
            back += then == frame;
            on += then == shown(*alone, 0.6f);
        }
        CHECK_EQ(back, 0);
        CHECK_EQ(on, 12);
    }
    {
        // A press on the button, held back until the step is done, puts the bar elsewhere in the next frame: it is told, and
        // the bar waits. (Its hover came in an earlier picture.)
        auto s = open("b", true), alone = open("b", true);
        for (int f = 0; f < 20; ++f) {
            for (auto* p : {s.get(), alone.get()}) p->step(), shown(*p, 0);
        }
        s->mouseButton(1, true, 31, 281);
        CHECK(shown(*s, 0.5f) == shown(*alone, 0));
        CHECK(shown(*alone, 0.5f) != shown(*alone, 0));
        CHECK_EQ(s->game().vars().get(2), 0);
        s->step();
        CHECK_EQ(s->game().vars().get(2), 1);
    }
    CHECK_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// An HG-3 picture of one white square, `size` pixels to a side.
std::string whitePicture(uint32_t size) {
    const auto put = [](std::string& out, uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(v >> (8 * i))); };
    // The bytes as differences from the ones before: 255 for the first pixel, then none, in four parts of two bits.
    std::string data(static_cast<size_t>(size) * size * 4, '\0');
    data[data.size() / 4 * 3] = 0x55;
    // One run that is copied: a bit, then the length of all and the run's as Elias gamma codes.
    std::vector<bool> bits{true};
    for (int k = 0; k < 2; ++k) {
        const int digits = std::bit_width(data.size()) - 1;
        for (int b = 0; b < digits; ++b) bits.push_back(false);
        for (int b = digits; b >= 0; --b) bits.push_back((data.size() >> b & 1) != 0);
    }
    std::string cmd((bits.size() + 7) / 8, '\0');
    for (size_t b = 0; b < bits.size(); ++b) cmd[b / 8] = static_cast<char>(cmd[b / 8] | bits[b] << (b % 8));
    const auto packed = [](const std::string& s) {
        uLongf n = compressBound(static_cast<uLong>(s.size()));
        std::string z(n, '\0');
        compress(reinterpret_cast<Bytef*>(z.data()), &n, reinterpret_cast<const Bytef*>(s.data()), static_cast<uLong>(s.size()));
        z.resize(n);
        return z;
    };
    const std::string zd = packed(data), zc = packed(cmd);
    std::string tags;
    const auto tag = [&](std::string name, const std::string& body, bool last) {
        name.resize(8, '\0');
        tags += name;
        put(tags, last ? 0 : static_cast<uint32_t>(16 + body.size()));
        put(tags, static_cast<uint32_t>(body.size()));
        tags += body;
    };
    std::string info, img;
    for (uint32_t v : {size, size, 32u, 0u, 0u, size, size, 1u, 0u, 0u}) put(info, v);
    for (size_t v : {size_t{0}, size_t{size}, zd.size(), data.size(), zc.size(), cmd.size()}) put(img, static_cast<uint32_t>(v));
    tag("stdinfo", info, false);
    tag("img0000", img + zd + zc, true);
    std::string out = "HG-3";
    put(out, 12), put(out, 0x300), put(out, 0), put(out, 0);
    return out + tags;
}

// Smooth motion of the particles, on made-up layers: some alone and some at once, two on one plugin's globals, new
// floats, fades, a stop, transitions among them. Whole frames are those without smooth motion, whatever was shown
// between them; the pictures between are the same however they came about; no frame is drawn unseen that nothing
// needs; and the layers' own state is never touched.
void testParticlesSmooth(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-particles-smooth-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::vector<std::pair<T, std::string>> lines;
    for (const char* line : {
             "particle3 0 sakura white 40 5000 -1 1 60 90 200 1", "wait 40",
             // Twice the same plugin, over a slide.
             "pl 2 $ff204060 200 100", "pl 2 base 0 0", "pl 2 pos 100 100", "pl 2 move 90 700 300",
             "particle3 1 concent white 40 5100 -1 10 50 100 640 360 1500 900", "particle3 2 concent white 30 5200 -1 10 40 100 300 360 1500 900", "wait 50",
             "rdraw 20", "pl 3 $ff802010 300 300", "pl 3 base 0 0", "pl 3 pos 500 150", "rdraw 20", "wait 30",
             "particle3 2 stop", "particle3 1 fade 20 255 60", "wait 30", "particle3 stop",
             "particle3 3 dark_tri white 36 5000 -1 640 250 550 425 730 425 20 200 90", "wait 60",
             "particle3 3 set 200 100 300 200 900 500 20 200 150", "wait 30", "particle3 3 alpha 0", "wait 10", "particle3 3 alpha 255", "wait 10",
             "particle2 4 snow white 30 5000 -1 -1500 300 10 40 5 20 40 80 20 300 100 60 1", "wait 40", "wbreak 30 64 64", "wait 40"})
        lines.push_back({T::Command, line});
    lines.push_back({T::Message, "One"});
    lines.push_back({T::Input, ""});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile({{"start.cst", cstFile(lines)}, {"white.hg3", whitePicture(32)}});
    constexpr int kW = 640, kH = 360;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto open = [&](bool smooth) {
        Session::Options o;
        o.fallbackFont = font;
        auto s = std::make_unique<GameSession>(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        s->setSmoothMotion(smooth);
        return s;
    };
    const auto shown = [&](GameSession& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    auto off = open(false), both = open(true), alone = open(true), third = open(true), seen = open(true);
    int wrong = 0, mixes = 0, moved = 0, apart = 0;
    for (int f = 0; f < 470; ++f) {
        for (auto* s : {off.get(), both.get(), alone.get(), third.get(), seen.get()}) {
            nyan::cs2::fixRandomSeed(static_cast<uint32_t>(f));
            s->step();
        }
        const nyan::Bytes frame = shown(*off, 0.5f);  // (off: always the frame itself)
        wrong += shown(*both, 0) != frame;
        const nyan::Bytes mix = shown(*both, 0.5f);
        moved += mix != frame;
        wrong += shown(*both, 0) != frame;
        mixes += shown(*alone, 0.5f) != mix;
        shown(*third, 0.25f);
        mixes += shown(*third, 0.5f) != mix;
        // (One that draws nothing for frames has no picture for a transition to start from.)
        const bool fades = off->game().player().stage().transition.active(off->game().player().frame());
        if (f % 7 == 3 && !fades) mixes += shown(*seen, 0.5f) != mix;
        if (f % 11 == 5 && !fades) wrong += shown(*seen, 0) != frame;
        if (f % 30 == 20) {
            both->setSmoothMotion(false);
            wrong += shown(*both, 0.5f) != frame;
            both->setSmoothMotion(true);
            wrong += shown(*both, 0.5f) != mix;
        }
        // The layers are where they are without it.
        const auto& layers = off->game().player().stage().particles;
        for (auto* s : {both.get(), alone.get(), third.get(), seen.get()}) {
            const auto& own = s->game().player().stage().particles;
            apart += own.size() != layers.size();
            for (const auto& [slot, p] : layers) {
                const auto it = own.find(slot);
                if (it == own.end() || !p.effect || !it->second.effect) continue;
                const auto a = nyan::cs2::projectParticles(*p.effect, 1280, 720, 256), b = nyan::cs2::projectParticles(*it->second.effect, 1280, 720, 256);
                apart += !std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) {
                    return std::equal(x.c, x.c + 4, y.c) && std::equal(x.alpha, x.alpha + 4, y.alpha) && std::equal(x.rgb, x.rgb + 4, y.rgb);
                });
            }
        }
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(mixes, 0);
    CHECK_EQ(apart, 0);
    CHECK(moved > 330);
    for (auto* s : {both.get(), alone.get(), third.get(), seen.get()}) CHECK_EQ(s->missedStarts(), uint64_t{0});
    CHECK(alone->settledFrames() < 12);  // (once a transition or so)
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Smooth motion with a menu up over a story in which only particles move: they keep to the frames there, and no frame
// is drawn once more, unseen, for them. A menu that opens between two frames does not take the picture back.
void testParticlesMenu(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-particles-menu-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    std::vector<std::pair<T, std::string>> lines;
    for (const char* line : {"particle3 0 sakura white 40 5000 -1 1 60 90 200 1", "wait 10"}) lines.push_back({T::Command, line});
    lines.push_back({T::Message, "One"});
    lines.push_back({T::Input, ""});
    const std::string menu = "#DEFINE\nCPLANE card\n#OBJECT POS SIZE COLOR PRI DISP\ncard 40,40 200,120 0xffffe040 45000 1\n#START\nnext A\n#A\nwait 5\n#END\n";
    std::ofstream(dir / "scene.int", std::ios::binary)
        << kifFile({{"start.cst", cstFile(lines)}, {"config.fes", fesFile(menu)}, {"white.hg3", whitePicture(32)}});
    constexpr int kW = 320, kH = 180;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    Session::Options o;
    o.fallbackFont = font;
    GameSession s(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
    s.setSmoothMotion(true);
    Session::Time now = std::chrono::steady_clock::now();
    s.setClock([&] { return now; });
    double last = 0;
    int back = 0;
    const auto refresh = [&] {
        now += std::chrono::nanoseconds(1000000000 / 240);
        s.frame(kW, kH, fbo);
        back += s.shownFrame() < last;
        last = s.shownFrame();
    };
    const auto past = [&] { return s.shownFrame() - static_cast<double>(s.frameNumber()); };
    int between = 0;
    while (s.frameNumber() < 60) refresh(), between += past() > 0;
    CHECK(between > 100);
    while (past() < 0.2 || past() > 0.6) refresh();
    const uint64_t n = s.frameNumber();
    s.game().openSystemScreen("config");
    CHECK(s.game().systemScreen() != nullptr);
    refresh();
    CHECK_EQ(s.frameNumber(), n);
    CHECK(past() > 0);
    while (s.frameNumber() == n) refresh();
    const uint64_t unseen = s.settledFrames();
    between = 0;
    while (s.frameNumber() < n + 60) refresh(), between += past() > 0;
    CHECK(s.game().systemScreen() != nullptr);
    CHECK_EQ(between, 0);
    CHECK_EQ(s.settledFrames(), unseen);
    CHECK_EQ(back, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// An older kind of character (testdata::oldEmoteModel): a clip, a mask that is unseen itself, a cut-out.
void testOldCharacter() {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-old-character-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir / "saves");
    std::vector<std::pair<std::string, std::string>> files{{"m2view.cnf", "#profile\nwho who.pfl\n"},
                                                           {"who.pfl", "#charaname\na one old\n#motname\na 0 base who.dif\n"},
                                                           {"who.dif", "#position\n0 0\n#scale\n1\n"},
                                                           {"old.psz", testdata::oldEmoteModel(true)}};
    files.push_back({"start.cst", cstFile({{T::Command, "mpl 0 who,a,0"}, {T::Command, "mpl 0 pos -128 -72"}, {T::Input, ""}})});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    constexpr int kW = 1024, kH = 576;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    {
        Session::Options o;
        o.saveDirectory = (dir / "saves").string();
        GameSession s(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        for (int f = 0; f < 20; ++f) s.step();
        s.renderBetween(kW, kH, 0, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        // The pixel at a place of the model, whose origin is the middle of the picture.
        const auto at = [&](int x, int y) {
            const size_t k = (static_cast<size_t>(kH / 2 - 1 - y) * kW + static_cast<size_t>(kW / 2 + x)) * 4;
            return std::array<int, 3>{px[k], px[k + 1], px[k + 2]};
        };
        const std::array<int, 3> skin{0x30, 0x20, 0x10}, none{0, 0, 0};
        CHECK(at(0, 40) == skin);  // passed over
        CHECK(at(203, 0) == skin);
        CHECK(at(215, 0) == skin);
        CHECK(at(216, 0) == none);  // past the clip (it goes on to 218)
        for (int eye : {-150, 150}) {
            CHECK(at(eye - 7, 0) == none);  // in the mask alone
            CHECK(at(eye - 5, 0) == skin);
            CHECK(at(eye + 7, 0) == skin);
            CHECK(at(eye + 8, 0) == none);  // in the picture alone
        }
        // The cut-out shows itself (grey, thin); what is under it is gone.
        const auto hole = at(0, 90);
        CHECK(hole[0] == hole[2] && std::abs(hole[0] - 0x50 * 0x60 / 255) <= 1);
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Smooth motion of an E-mote character's pose, on a made-up one: a loop, blinks, springs, changes at once and
// eased, a crossfade. Whole frames are those without smooth motion, whatever was shown between them; the
// pictures between are the same however they came about; and the character turns evenly.
void testCharacterSmooth(const nyan::Bytes& font) {
    using T = nyan::cs2::CstLineType;
    using nyan::render::GameSession;
    using nyan::render::Session;
    namespace fs = std::filesystem;
    const char* tmp = std::getenv("TMPDIR");
    const fs::path dir = fs::path(tmp && *tmp ? tmp : "/tmp") / ("nyan-render-character-smooth-" + std::to_string(::getpid()));
    fs::remove_all(dir);
    fs::create_directories(dir);
    auto files = testdata::emoteFiles();
    std::vector<std::pair<T, std::string>> lines;
    for (const char* line : {"mpl 0 who,a,0,0,0", "mpl 0 pos -450 -100", "wait 130", "mpl 0 move 40 -150 -100", "wait 60",
                             "mpl 0 who,a,0,0,1", "wait 25", "mpl 0 who,a,1,2,1", "rdraw 10", "wait 40", "mpl 0 m2intmot nod", "wait 30",
                             "mpl 1 who,a,0,0,0", "mpl 1 pos 150 -100", "mpl 1 mcshake 1 60 9 9", "wait 30",
                             "mpl 0 who,b,0,0,0", "wait 50"})
        lines.push_back({T::Command, line});
    lines.push_back({T::Message, "One"});
    lines.push_back({T::Input, ""});
    files.push_back({"start.cst", cstFile(lines)});
    std::ofstream(dir / "scene.int", std::ios::binary) << kifFile(files);
    std::ofstream(dir / "emotedriver.dll", std::ios::binary) << testdata::emoteLibrary();
    constexpr int kW = 1024, kH = 576;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    int opened = 0;
    const auto open = [&](bool smooth) {
        Session::Options o;
        o.fallbackFont = font;
        o.saveDirectory = (dir / ("saves" + std::to_string(opened++))).string();
        fs::create_directories(o.saveDirectory);
        auto s = std::make_unique<GameSession>(std::make_unique<nyan::DirectoryGameFolder>(dir.string()), nullptr, o);
        s->setSmoothMotion(smooth);
        return s;
    };
    const auto pixels = [&] {
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    const auto shown = [&](GameSession& s, float f) {
        s.renderBetween(kW, kH, f, fbo);
        return pixels();
    };
    // Where the red square (the character's body) is, by the weight of its pixels (its edges are on whole ones).
    const auto red = [](const nyan::Bytes& px) {
        double sum = 0, at = 0;
        for (size_t k = 0; k < px.size(); k += 4) {
            const int r = px[k] - px[k + 1];
            if (r > 0) sum += r, at += r * static_cast<double>((k / 4) % kW);
        }
        return sum > 0 ? at / sum : -1;
    };
    {
        auto off = open(false), both = open(true), alone = open(true), third = open(true), seen = open(true);
        int wrong = 0, mixes = 0, moved = 0, uneven = 0, even = 0;
        double before = -1, half = -1;
        for (int f = 0; f < 430; ++f) {
            for (auto* s : {off.get(), both.get(), alone.get(), third.get(), seen.get()}) {
                nyan::cs2::fixRandomSeed(static_cast<uint32_t>(f));
                s->step();
            }
            const nyan::Bytes frame = shown(*off, 0.5f);  // (off: always the frame itself)
            wrong += shown(*both, 0) != frame;
            if (f > 40 && f < 120) {  // standing, only its idle going on
                const double x = red(frame);
                if (before > 0 && half > 0) {
                    ++even;
                    uneven += std::fabs(half - (before + x) / 2) > 1;
                }
                before = x;
            }
            const nyan::Bytes mix = shown(*both, 0.5f);
            half = f > 40 && f < 120 ? red(mix) : -1;
            moved += mix != frame;
            wrong += shown(*both, 0) != frame;
            // Between frames alone; after another picture between; and only now and then.
            mixes += shown(*alone, 0.5f) != mix;
            shown(*third, 0.25f);
            mixes += shown(*third, 0.5f) != mix;
            if (f % 7 == 3) mixes += shown(*seen, 0.5f) != mix;
            if (f % 11 == 5) wrong += shown(*seen, 0) != frame;
            if (f % 50 == 20) {
                both->setSmoothMotion(false);
                wrong += shown(*both, 0.5f) != frame;
                both->setSmoothMotion(true);
                wrong += shown(*both, 0.5f) != mix;
            }
        }
        CHECK_EQ(wrong, 0);
        CHECK_EQ(mixes, 0);
        CHECK(moved > 380);
        CHECK(even > 70);
        CHECK_EQ(uneven, 0);
        for (auto* s : {both.get(), alone.get(), third.get(), seen.get()}) {
            CHECK_EQ(s->missedStarts(), uint64_t{0});
            for (const auto& [i, img] : off->game().player().stage().layer(nyan::cs2::Layer::Mpl)) {
                CHECK(img.emotePlayer->values() == s->game().player().stage().layer(nyan::cs2::Layer::Mpl).at(i).emotePlayer->values());
            }
        }
    }
    // The live path: as many places as refreshes, evenly, and never back.
    for (const double rate : {90.0, 120.0}) {
        for (const bool smooth : {false, true}) {
            auto s = open(smooth);
            Session::Time now = std::chrono::steady_clock::now();
            s->setClock([&] { return now; });
            double last = -1, least = 1e9, most = -1e9;
            while (s->frameNumber() < 116) {
                now += std::chrono::nanoseconds(static_cast<int64_t>(1e9 / rate));
                s->frame(kW, kH, fbo);
                if (s->frameNumber() < 90) continue;  // (from here on it turns back at one speed)
                const double x = red(pixels());
                if (last > 0) least = std::min(least, x - last), most = std::max(most, x - last);
                last = x;
            }
            const double step = 96.0 / 39 * 60 / rate;  // (pixels, each place up to half of one off)
            if (smooth) CHECK(least > 0.5 && least > step - 1 && most < step + 1);
            else CHECK(least < 0.1);
        }
    }
    // Skip and a load in the middle of it: the same as without.
    {
        std::map<GameSession*, std::optional<nyan::cs2::ScenePlayer::Resume>> points;
        auto on = open(true), off = open(false);
        int wrong = 0;
        for (int f = 0; f < 560; ++f) {
            for (auto* s : {on.get(), off.get()}) {
                auto& player = s->game().player();
                if (f == 100) s->key(0x11, true);  // Ctrl
                if (f == 130) s->key(0x11, false);
                if (f == 450) points[s] = player.capture();
                if (f == 500 && points[s]) player.load(*points[s], 0, 0);
                s->step();
            }
            shown(*on, 0.5f);
            const nyan::Bytes frame = shown(*off, 0.5f);
            wrong += shown(*on, 0) != frame;
        }
        CHECK_EQ(wrong, 0);
        CHECK(points[on.get()].has_value());
        CHECK_EQ(on->game().player().frame(), off->game().player().frame());
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    fs::remove_all(dir);
}

// Afterimages turned the way their plane goes (modes 1 to 5), of one that jolts to and fro: between two
// frames, nothing lights up that is dark in both but the edges.
void testAfterBends(const nyan::Bytes& font) {
    using namespace nyan::cs2;
    using nyan::render::StageRenderer;
    constexpr int kW = 320, kH = 240;
    AssetIndex assets;
    StageRenderer::Options o;
    o.virtualWidth = kW, o.virtualHeight = kH;
    o.planeVram[1] = {0, 0, 160, 16};
    StageRenderer r(assets, font, o);
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    Stage stage;
    Plane& p = stage.planes[1];
    p.fill = true, p.fillColor = 0xFFFFFFFFu, p.fillWidth = 160, p.fillHeight = 16;
    p.baseX = 80, p.baseY = 8;
    p.x = Tween::constant(160), p.y = {90, 150, 0, 60, 0};
    Motion jolt;  // a wave of 3 frames: 0, 20, -20, 0, ...
    jolt.kind = Motion::Kind::Shake, jolt.loop = true, jolt.period = 30, jolt.a[0] = 30, jolt.a[2] = 20;
    p.motions = {jolt};
    p.after.count = 3, p.after.alpha = 255;
    const auto lit = [&](Moment at) {
        std::vector<uint8_t> px(static_cast<size_t>(kW) * kH * 4), out;
        r.render(stage, at, kW, kH, fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        for (size_t i = 0; i < px.size(); i += 4) out.push_back(px[i] > 127);
        return out;
    };
    for (const int mode : {1, 2, 3, 4, 5}) {
        p.after.mode = mode;
        int most = 0, moved = 0;
        for (uint64_t n = 20; n < 32; ++n) {
            const auto a = lit({n}), b = lit({n + 1});
            for (const float part : {0.2f, 0.33f, 0.5f, 0.7f, 0.9f}) {
                const auto c = lit({n, part});
                int fresh = 0;
                for (size_t i = 0; i < c.size(); ++i) fresh += c[i] && !a[i] && !b[i];
                most = std::max(most, fresh);
                moved += c != a;
            }
        }
        // (Of a plane's 2560. In modes 4 and 5 it goes as a bar of half of them, upright, on its way.)
        const int fine = mode >= 4 ? 1500 : 300;
        if (most >= fine) std::printf("afterimage mode %d: %d pixels\n", mode, most);
        CHECK(most < fine);
        CHECK(moved > 40);
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// Render transitions over a stage that changes under them, on made-up colour planes and pictures.
void testTransitionPictures(const nyan::Bytes& font) {
    using namespace nyan::cs2;
    using nyan::render::StageRenderer;
    constexpr int kW = 200, kH = 120;
    AssetIndex assets;
    StageRenderer::Options o;
    o.virtualWidth = kW, o.virtualHeight = kH;
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    // The frame's pixels, top row first.
    auto shown = [&](StageRenderer& r, const Stage& s, uint64_t frame) {
        r.render(s, Moment{frame}, kW, kH, fbo);
        nyan::Bytes px(kW * kH * 4), out;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        for (int y = kH; y-- > 0;) out.insert(out.end(), px.begin() + y * kW * 4, px.begin() + (y + 1) * kW * 4);
        return out;
    };
    auto rgb = [](const nyan::Bytes& px, int x, int y) {
        const size_t at = static_cast<size_t>(y * kW + x) * 4;
        return std::array<int, 3>{px[at], px[at + 1], px[at + 2]};
    };
    auto near = [](std::array<int, 3> a, std::array<int, 3> b) {
        return std::abs(a[0] - b[0]) <= 1 && std::abs(a[1] - b[1]) <= 1 && std::abs(a[2] - b[2]) <= 1;
    };
    auto plane = [](uint32_t color, int x, int w) {
        Plane p;
        p.fill = true, p.fillColor = p.color = color;
        p.fillWidth = w, p.fillHeight = kH;
        p.x = Tween::constant(x);
        return p;
    };
    for (const bool savings : {true, false}) {
        StageRenderer r(assets, font, o);
        r.setSavings(savings);
        Stage s;
        s.planes[1] = plane(0xFFFF0000u, 0, 100);
        s.transition.id = 1;
        shown(r, s, 1);
        // Red to green over 10 frames.
        s.planes[1] = plane(0xFF00FF00u, 0, 100);
        s.transition.id = 2, s.transition.pictured = 2, s.transition.kind = Transition::Kind::Fade, s.transition.render = true;
        s.transition.start = 2, s.transition.frames = 10;
        CHECK(near(rgb(shown(r, s, 4), 50, 50), {204, 51, 0}));
        // A new commit half way: the fade goes on, the new plane as far in as the rest.
        s.planes[2] = plane(0xFF0000FFu, 100, 100);
        s.transition.id = 3;
        auto px = shown(r, s, 7);
        CHECK(near(rgb(px, 50, 50), {128, 128, 0}));
        CHECK(near(rgb(px, 150, 50), {0, 0, 128}));
        // Its old picture taken again: of the stage as it was, blue whole and red gone.
        auto from = std::make_shared<Stage>(s);
        from->transition = {};
        s.planes[2] = plane(0xFFFF0000u, 100, 100);
        s.transition.id = 4, s.transition.pictured = 4, s.transition.redrawn = true, s.transition.from = from, s.transition.fromFrame = 7;
        px = shown(r, s, 8);
        CHECK(near(rgb(px, 50, 50), {0, 255, 0}));
        CHECK(near(rgb(px, 150, 50), {153, 0, 102}));
        // Depths: plane 2 (7000) left out of a fade up to 6500: whole at once, and not in the old picture.
        from = std::make_shared<Stage>(s);
        from->transition = {};
        s.planes[1] = plane(0xFF0000FFu, 0, 200);
        s.planes[2] = plane(0xFFFFFFFFu, 150, 50);
        s.transition = {};
        s.transition.id = s.transition.pictured = 5, s.transition.kind = Transition::Kind::Fade, s.transition.render = true;
        s.transition.start = 9, s.transition.frames = 10;
        s.transition.depthTo = 6500, s.transition.redrawn = true, s.transition.from = from, s.transition.fromFrame = 8;
        px = shown(r, s, 11);
        CHECK(near(rgb(px, 50, 50), {0, 204, 51}));
        CHECK(near(rgb(px, 125, 50), {0, 0, 51}));
        CHECK(near(rgb(px, 175, 50), {255, 255, 255}));
        // Two planes fading by themselves, one begun later, beside each other.
        s.transition = {};
        s.transition.id = 6;
        s.planes.clear();
        auto solid = [](int32_t n, uint32_t color, int x) {
            StageImage img;
            img.solid = true, img.solidColor = color, img.solidWidth = 100, img.solidHeight = kH;
            img.plane = n, img.x = Tween::constant(x);
            return img;
        };
        s.layer(Layer::Cg)[1] = solid(1, 0xFF0000FFu, 0), s.layer(Layer::Cg)[2] = solid(2, 0xFFFFFFFFu, 100);
        from = std::make_shared<Stage>(s);
        s.layer(Layer::Cg)[1] = solid(1, 0xFFFF0000u, 0), s.layer(Layer::Cg)[2] = solid(2, 0xFF00FF00u, 100);
        for (int32_t n : {1, 2}) {
            Transition f;
            f.kind = Transition::Kind::Fade, f.plane = n, f.frames = 10, f.start = 20 + static_cast<uint64_t>(n) * 2, f.from = from;
            s.planeFades.push_back(f);
        }
        px = shown(r, s, 27);
        CHECK(near(rgb(px, 50, 50), {128, 0, 128}));
        CHECK(rgb(px, 175, 50)[1] >= 254 && rgb(px, 175, 50)[0] > 170 && rgb(px, 175, 50)[0] < 185);
    }
    // `rwmos` / `rfmos` against the same sums done here, pixel for pixel.
    struct Picture {
        int w = 0, h = 0;
        std::vector<int> v;
        int at(int x, int y, int c) const { return v[static_cast<size_t>((y * w + x) * 3 + c)]; }
    };
    auto shrink = [](const Picture& s, int w, int h) {
        Picture d{w, h, {}};
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                for (int c = 0; c < 3; ++c) {
                    if (s.w == w && s.h == h) {
                        d.v.push_back(s.at(x, y, c));
                    } else if (w * 4 < s.w || h * 4 < s.h) {
                        const float rx = static_cast<float>(s.w) / static_cast<float>(w), ry = static_cast<float>(s.h) / static_cast<float>(h);
                        int sum = 0;
                        for (int j = 0; j < static_cast<int>(ry); ++j) {
                            for (int i = 0; i < static_cast<int>(rx); ++i)
                                sum += s.at(static_cast<int>(static_cast<float>(x) * rx) + i, static_cast<int>(static_cast<float>(y) * ry) + j, c);
                        }
                        d.v.push_back(sum / (static_cast<int>(rx) * static_cast<int>(ry)));
                    } else {
                        const int u = x * ((s.w << 15) / w), v = y * ((s.h << 15) / h), i = u >> 15, j = v >> 15;
                        const int fx = u & 0x7fff, fy = v & 0x7fff, gx = 0x8000 - fx, gy = 0x8000 - fy;
                        const bool right = i + 1 < s.w, below = j + 1 < s.h;
                        const int a = s.at(i, j, c), b = right ? s.at(i + 1, j, c) : a, e = below ? s.at(i, j + 1, c) : a;
                        const int f = right && below ? s.at(i + 1, j + 1, c) : a;
                        d.v.push_back((a * ((gx * gy) >> 15) + b * ((fx * gy) >> 15) + e * ((gx * fy) >> 15) + f * ((fx * fy) >> 15)) >> 15);
                    }
                }
            }
        }
        return d;
    };
    auto picture = [](const nyan::Bytes& px) {
        Picture p{kW, kH, {}};
        for (size_t i = 0; i < px.size(); ++i) {
            if (i % 4 != 3) p.v.push_back(px[i]);
        }
        return p;
    };
    const int turn = 3;
    for (const auto kind : {Transition::Kind::Mosaic, Transition::Kind::FadeMosaic}) {
        for (const bool soft : {false, true}) {
            StageRenderer r(assets, font, o);
            StageRendererTest::patterns(r, turn);
            Stage s;
            for (int n = 0; n < 12; ++n) {
                StageImage img;
                img.parts = {"@p" + std::to_string(n)};
                img.plane = 1;
                img.x = Tween::constant(n % 5 * 40), img.y = Tween::constant(n / 5 * 40);
                s.layer(Layer::Cg)[n] = img;
            }
            s.transition.id = 1;
            const Picture old = picture(shown(r, s, 1));
            for (auto& [n, img] : s.layer(Layer::Cg)) img.x = Tween::constant((n * 7) % 160);
            StageRenderer plain(assets, font, o);
            StageRendererTest::patterns(plain, turn);
            const Picture fresh = picture(shown(plain, s, 1));
            Transition& t = s.transition;
            t.id = t.pictured = 2, t.kind = kind, t.render = true, t.start = 2, t.frames = 18, t.mosaic = 24, t.mosaicSoft = soft;
            const auto levels = mosaicLevels(t, kW, kH);
            std::vector<Picture> all(levels.size());
            const size_t n = levels.size();
            for (size_t k = 0; k < n && levels[k].picture == 0; ++k) all[k] = shrink(k ? all[k - 1] : old, levels[k].w, levels[k].h);
            for (size_t k = n; k-- > 0 && levels[k].picture == 1;) all[k] = shrink(k + 1 < n ? all[k + 1] : fresh, levels[k].w, levels[k].h);
            int off = 0, most = 0;
            for (uint32_t e = 0; e < 18; ++e) {
                const Picture got = picture(shown(r, s, 2 + e));
                const int32_t k = mosaicLevelAt(levels, e);
                Picture want = fresh;
                int alpha = 255;
                if (k >= 0) {
                    const auto& l = levels[static_cast<size_t>(k)];
                    const Picture& from = all[static_cast<size_t>(k)];
                    alpha = l.alpha;
                    if (soft || l.block == 1) {
                        want = shrink(from, kW, kH);
                    } else {
                        auto cell = [&](int v, int count) { return v < l.block / 2 ? 0 : std::min(1 + (v - l.block / 2) / l.block, count - 1); };
                        for (int y = 0; y < kH; ++y) {
                            for (int x = 0; x < kW; ++x) {
                                for (int c = 0; c < 3; ++c) want.v[static_cast<size_t>((y * kW + x) * 3 + c)] = from.at(cell(x, l.w), cell(y, l.h), c);
                            }
                        }
                    }
                }
                for (size_t i = 0; i < want.v.size(); ++i) {
                    const int v = alpha == 255 ? want.v[i] : (want.v[i] * alpha + fresh.v[i] * (255 - alpha)) / 255;
                    const int d = std::abs(v - got.v[i]);
                    most = std::max(most, d);
                    off += d > (alpha == 255 ? 0 : 1);
                }
            }
            if (off) std::fprintf(stderr, "mosaic %d soft %d: %d off, by at most %d\n", static_cast<int>(kind), soft, off, most);
            CHECK_EQ(off, 0);
        }
    }
    // A picture of two parts is put together where it is first drawn, in the middle of its plane: with the plane's own
    // blend (added to the grey below) the first time as after, a mask on the plane or none.
    for (int k = 0; k < 2 * 5 * 5; ++k) {
        const bool savings = k % 2;
        StageRenderer r(assets, font, o);
        r.setSavings(savings);
        StageRendererTest::patterns(r, turn);
        Stage s;
        s.planes[1] = plane(0xFF606060u, 0, kW);
        s.planes[2].blendMode = static_cast<uint8_t>(1 + k / 2 % 5);
        StageImage img;
        img.parts = {"@p1", "@p2"};
        img.plane = 2, img.x = Tween::constant(20), img.y = Tween::constant(20), img.alpha = Tween::constant(128);
        s.layer(Layer::Cg)[0] = img;
        if (k / 10) {
            StageImage mask = img;
            mask.parts = {"@p3"}, mask.maskChannel = static_cast<uint8_t>(k / 10), mask.alpha = Tween::constant(255), mask.x = Tween::constant(30);
            s.layer(Layer::Cg)[1] = mask;
        }
        s.transition.id = 1;
        const nyan::Bytes first = shown(r, s, 1);
        shown(r, Stage{}, 2);
        CHECK(shown(r, s, 3) == first);
    }
    // The old screen stays up for `delay` frames; `rwmos` takes the new screen's pictures from its second frame, over a
    // scene that moves on, whatever is drawn: pictures between frames only, or none before the middle.
    {
        Stage s;
        s.planes[1] = plane(0xFFFF0000u, 0, 100);
        s.transition.id = 1;
        const Stage before = s;
        s.planes[1] = plane(0xFF00FF00u, 0, 100);
        s.planes[2] = plane(0xFF0000FFu, 100, 40);
        s.planes[2].x = Tween{100, 160, 2, 30};
        Transition& t = s.transition;
        t.id = t.pictured = 2, t.kind = Transition::Kind::Mosaic, t.render = true, t.start = 2, t.frames = 18, t.delay = 3, t.mosaic = 24;
        std::vector<nyan::Bytes> want;
        StageRenderer every(assets, font, o);
        const nyan::Bytes old = shown(every, before, 1);
        for (uint64_t f = 2; f < 26; ++f) want.push_back(shown(every, s, f));
        for (uint64_t f = 2; f <= 5; ++f) CHECK(want[f - 2] == old);
        CHECK(want[4 + 5] != old);
        // `rcflip` as well: what moves on the new screen stands still on the cells' backs until the time is over, then goes
        // on from where it is.
        {
            Stage c = s;
            c.transition.kind = Transition::Kind::CellFlip, c.transition.flipCellW = c.transition.flipCellH = 40;
            Stage still = c;
            still.planes[2].x = Tween::constant(s.planes[2].x.value(3));
            StageRenderer a(assets, font, o), b(assets, font, o), late(assets, font, o);
            shown(a, before, 1), shown(b, before, 1), shown(late, before, 1);
            for (uint64_t f = 2; f < 23; ++f) {
                const nyan::Bytes px = shown(a, c, f);
                CHECK(px == shown(b, still, f));
                if (f <= 5) CHECK(px == old);
                if (f >= 14) CHECK(shown(late, c, f) == px);
            }
            StageRenderer plain(assets, font, o);
            Stage fresh = c;
            fresh.transition = {};
            fresh.transition.id = 1;
            CHECK(shown(a, c, 23) == shown(plain, fresh, 23));
        }
        for (uint64_t first : {2, 3, 8, 14}) {
            StageRenderer r(assets, font, o);
            shown(r, before, 1);
            int wrong = 0;
            for (uint64_t f = first; f < 26; ++f) {
                r.render(s, Moment{f, 0.5f}, kW, kH, fbo);
                if (f > first) wrong += shown(r, s, f) != want[f - 2];
            }
            CHECK_EQ(wrong, 0);
        }
    }
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// What the renderer saves (a scene like the last not drawn again, one nothing is mixed with not copied, the
// short shader) changes no pixel: made-up stages go to one renderer with it and one without, and every
// picture, and what is kept of it for thumbnails and transitions, has to be the same.
void testSceneSavings(const nyan::Bytes& font) {
    using namespace nyan::cs2;
    using nyan::render::StageRenderer;
    constexpr int kW = 200, kH = 120;
    AssetIndex assets;
    StageRenderer::Options o;
    o.virtualWidth = kW, o.virtualHeight = kH;
    StageRenderer saving(assets, font, o), whole(assets, font, o);
    whole.setSavings(false);
    saving.setSavings(true);
    int turn = 0;
    for (StageRenderer* r : {&saving, &whole}) StageRendererTest::patterns(*r, turn);
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 300, 200, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    std::vector<FesQuad> overlay, under;
    int wrong = 0, misplaced = 0;
    // Both draw it; whether the pictures agree.
    auto shows = [&](const Stage& stage, Moment at) {
        nyan::Bytes shown[2], kept[2];
        int i = 0;
        for (StageRenderer* r : {&saving, &whole}) {
            r->setUnderQuads(under);
            r->render(stage, at, 300, 200, fbo, overlay);
            shown[i].resize(300 * 200 * 4);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            glReadPixels(0, 0, 300, 200, GL_RGBA, GL_UNSIGNED_BYTE, shown[i].data());
            kept[i++] = r->captureThumbnail(kW, kH);
            misplaced += !StageRendererTest::stencilPlaces(*r, stage.transition, at.frame);
        }
        CHECK_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
        const bool same = shown[0] == shown[1] && kept[0] == kept[1];
        wrong += !same;
        return same;
    };
    auto picture = [](int n, int32_t plane, int32_t x, int32_t y) {
        StageImage img;
        img.parts = {"@p" + std::to_string(n)};
        img.plane = plane;
        img.x = Tween::constant(x), img.y = Tween::constant(y);
        return img;
    };
    auto quadAt = [](float x, float y, float w, float h, uint32_t color, int32_t layer) {
        FesQuad q;
        q.color = color;
        q.layer = layer;
        const float xs[4] = {x, x + w, x + w, x}, ys[4] = {y, y, y + h, y + h};
        std::copy(xs, xs + 4, q.x), std::copy(ys, ys + 4, q.y);
        return q;
    };
    uint64_t frame = 10;
    Stage stage;
    stage.layer(Layer::Bg)[0] = picture(1, 1, 20, 20);
    stage.layer(Layer::Cg)[0] = picture(2, 1, 60, 30);
    CHECK(shows(stage, Moment{frame}));
    // Still: drawn once.
    const uint64_t drawn = saving.scenesDrawn();
    for (int i = 0; i < 5; ++i) CHECK(shows(stage, Moment{++frame}));
    CHECK_EQ(saving.scenesDrawn(), drawn);
    CHECK_EQ(saving.scenesKept(), uint64_t{5});
    CHECK_EQ(whole.scenesKept(), uint64_t{0});
    // Another commit of the same: drawn, as what was shown is kept to go from.
    stage.transition.id = 1;
    CHECK(shows(stage, Moment{++frame}));
    // Changes of every kind are seen, each back again too.
    auto changes = [&](const std::function<void(Stage&)>& change) {
        const Stage before = stage;
        const uint64_t n = saving.scenesDrawn();
        change(stage);
        CHECK(shows(stage, Moment{++frame}));
        CHECK(shows(stage, Moment{++frame}));
        CHECK_EQ(saving.scenesDrawn() - n, uint64_t{1});
        stage = before;
        CHECK(shows(stage, Moment{++frame}));
        CHECK_EQ(saving.scenesDrawn() - n, uint64_t{2});
    };
    auto cg = [](Stage& s) -> StageImage& { return s.layer(Layer::Cg)[0]; };
    changes([&](Stage& s) { cg(s).x = Tween::constant(61); });
    changes([&](Stage& s) { cg(s).alpha = Tween::constant(254); });
    changes([&](Stage& s) { cg(s).parts = {"@p3"}; });
    changes([&](Stage& s) { cg(s).turn = 1; });
    changes([&](Stage& s) { cg(s).toneLoaded[1] = 99; });
    changes([&](Stage& s) { cg(s).depth = -1e6f; });
    changes([&](Stage& s) { cg(s).visible = false; });
    changes([&](Stage& s) { s.planes[1].color = 0xFFFEFFFFu; });
    changes([&](Stage& s) { s.planes[1].blendMode = 1; });
    changes([&](Stage& s) { s.planes[1].rotY = 20; });
    changes([&](Stage& s) { s.planes[1].width = 70, s.planes[1].height = 50; });
    changes([&](Stage& s) { s.planes[kCameraPlane].x = Tween::constant(3); });
    changes([&](Stage& s) { s.planes[2].fill = true, s.planes[2].fillColor = s.planes[2].color = 0xFF102030u, s.planes[2].fillWidth = s.planes[2].fillHeight = 25; });
    // The same stage, other pixels: the pictures loaded again, and the plane kept as the base image.
    turn = 1;
    for (StageRenderer* r : {&saving, &whole}) r->trimCache();
    uint64_t n = saving.scenesDrawn();
    CHECK(shows(stage, Moment{++frame}));
    CHECK_EQ(saving.scenesDrawn(), n + 1);
    stage.layer(Layer::Eg)[0] = picture(0, 3, 100, 60);
    stage.layer(Layer::Eg)[0].parts = {StageRenderer::kBaseTexture};
    stage.planes[1].width = 120, stage.planes[1].height = 80;
    CHECK(shows(stage, Moment{++frame}));
    Stage other = stage;
    other.layer(Layer::Bg)[0].parts = {"@p7"};
    for (StageRenderer* r : {&saving, &whole}) CHECK(r->captureBase(other, 1, frame));
    CHECK(shows(stage, Moment{++frame}));
    for (StageRenderer* r : {&saving, &whole}) CHECK(r->captureBase(stage, 1, frame));
    n = saving.scenesDrawn();
    CHECK(shows(stage, Moment{++frame}));
    CHECK_EQ(saving.scenesDrawn(), n + 1);
    // Under a fade the scene stays where it was drawn and only the mix is made again, unless a picture taken
    // on its own went into the scene's target. The fade over and gone back into, it has to be drawn for it.
    stage.layer(Layer::Cg)[0].x = Tween::constant(90);
    stage.transition.id = 2, stage.transition.kind = Transition::Kind::Fade;
    stage.transition.start = ++frame, stage.transition.frames = 10;
    n = saving.scenesDrawn();
    for (int i = 0; i < 4; ++i) CHECK(shows(stage, Moment{++frame}));
    CHECK_EQ(saving.scenesDrawn(), n + 1);
    for (StageRenderer* r : {&saving, &whole}) r->captureImage(picture(1, 1, 0, 0), frame);
    CHECK(shows(stage, Moment{++frame}));
    CHECK_EQ(saving.scenesDrawn(), n + 2);
    for (int i = 0; i < 10; ++i) CHECK(shows(stage, Moment{++frame}));
    CHECK_EQ(saving.scenesDrawn(), n + 2);
    CHECK(shows(stage, Moment{frame - 10}));
    CHECK_EQ(saving.scenesDrawn(), n + 3);
    // Any mixture of all of it, over transitions of every kind, moments between frames, screens over and
    // under the story, a cache too small for the pictures and commits counted from 0 again.
    MersenneTwister dice(7);
    auto roll = [&](uint32_t n) { return static_cast<int>(dice.next() % n); };
    n = saving.scenesKept();
    for (int i = 0; i < 1500; ++i) {
        if (i % 500 == 250) {
            for (StageRenderer* r : {&saving, &whole}) StageRendererTest::textureBudget(*r, 3 * 40 * 30 * 4);
        } else if (i % 500 == 0) {
            for (StageRenderer* r : {&saving, &whole}) StageRendererTest::textureBudget(*r, size_t{1} << 26);
        }
        const int32_t plane = 1 + roll(3);
        switch (roll(25)) {
            case 0: stage.layer(Layer::Bg)[roll(2)] = picture(roll(9), plane, roll(150), roll(90)); break;
            case 1: stage.layer(Layer::Cg)[roll(3)] = picture(roll(9), plane, roll(150), roll(90)); break;
            case 2: stage.layer(Layer::Cg).erase(roll(3)); break;
            case 3: stage.layer(Layer::Cg)[0].x = {roll(150), roll(150), frame, static_cast<uint32_t>(1 + roll(12)), 0}; break;
            case 4: stage.planes[plane].alpha = {roll(256), roll(256), frame, static_cast<uint32_t>(1 + roll(12)), 0}; break;
            case 5: stage.planes[plane].blendMode = static_cast<uint8_t>(roll(6)); break;
            case 6: stage.planes[plane].rotX = static_cast<float>(roll(3) * 20); break;
            case 7: {
                AfterImage& a = stage.planes[plane].after;
                a.count = roll(3), a.mode = roll(6), a.dx = 3, a.start = frame;
                break;
            }
            case 8: stage.planes[plane].width = roll(2) * 150, stage.planes[plane].height = 100; break;
            case 9: {
                StageImage& m = stage.layer(Layer::Fg)[0] = picture(roll(9), plane, 30, 30);
                m.maskChannel = static_cast<uint8_t>(roll(3) ? 0 : 1 + roll(4));
                break;
            }
            case 10: {
                StageImage& two = stage.layer(Layer::Fg)[1] = picture(roll(9), plane, 50, 30);
                two.parts.push_back("@p" + std::to_string(roll(9)));
                two.alpha = Tween::constant(120);
                break;
            }
            case 11: stage.planes.erase(plane); break;
            case 12: overlay = roll(2) ? std::vector<FesQuad>{quadAt(10, 10, 60, 40, 0x80FF8000u, 50000)} : std::vector<FesQuad>{}; break;
            case 13: under = roll(3) == 0 ? std::vector<FesQuad>{quadAt(0, 0, 90, 90, 0xFF0080FFu, 6500)} : std::vector<FesQuad>{}; break;
            case 14: {
                Transition& t = stage.transition;
                auto from = std::make_shared<Stage>(stage);
                from->transition = {};
                from->planeFades.clear();
                const uint64_t id = roll(12) ? t.id + 1 : 0;
                t = {};
                t.id = id;
                t.kind = static_cast<Transition::Kind>(roll(8));
                t.frames = static_cast<uint32_t>(roll(14));
                t.start = frame;
                t.mosaic = 12;
                t.flipAngle = 0.4f, t.flipRadius = 20;
                t.hard = roll(2);
                if (t.kind == Transition::Kind::Wipe && roll(2)) t.mask = "@p" + std::to_string(roll(9));
                t.mosaicSoft = roll(2);
                t.render = true;
                if (roll(3) == 0) t.depthTo = static_cast<float>(5500 + 1000 * roll(3));
                if (roll(4) == 0) t.redrawn = true, t.from = from, t.fromFrame = frame;
                t.pictured = t.id;
                if (roll(3) == 0) {
                    Transition f;
                    f.kind = roll(2) ? Transition::Kind::Fade : Transition::Kind::Wipe;
                    if (f.kind == Transition::Kind::Wipe) f.mask = "@p" + std::to_string(roll(9));
                    f.frames = static_cast<uint32_t>(roll(14)), f.start = frame, f.plane = plane, f.from = from;
                    std::erase_if(stage.planeFades, [&](const Transition& o) { return o.plane == plane; });
                    stage.planeFades.push_back(f);
                }
                break;
            }
            case 18: {
                // A new commit under a running one, its old picture kept or taken again.
                Transition& t = stage.transition;
                if (t.kind == Transition::Kind::Cut) break;
                ++t.id;
                if (roll(2)) {
                    auto from = std::make_shared<Stage>(stage);
                    from->transition = {};
                    t.pictured = t.id, t.redrawn = true, t.from = from, t.fromFrame = frame;
                }
                break;
            }
            case 15:
                overlay.push_back(quadAt(0, 0, kW, kH, 0, 50000));
                overlay.back().texture = "@wipe:" + std::to_string(frame) + ":6:";
                break;
            case 16: for (StageRenderer* r : {&saving, &whole}) r->captureImage(picture(roll(9), 1, 0, 0), frame); break;
            case 17: for (StageRenderer* r : {&saving, &whole}) r->captureBase(stage, plane, frame); break;
            default: break;  // nothing new
        }
        // (A frame passed with pictures between alone is settled, as GameSession does.)
        const int pictures = roll(4);
        if (pictures != 1) shows(stage, Moment{frame});
        if (pictures == 1 || pictures == 2) shows(stage, Moment{frame, 0.5f});
        if (pictures == 1) {
            for (StageRenderer* r : {&saving, &whole}) r->settle(stage, frame, 300, 200, overlay, nullptr, nullptr);
        }
        if (roll(3)) ++frame;
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(misplaced, 0);
    CHECK(saving.scenesKept() - n > 150);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// A particle layer's effect with records of one's own.
struct MadeParticles : nyan::cs2::ParticleEffect {
    MadeParticles(int32_t blend, uint32_t seed) : ParticleEffect({}, 1), dice(seed) { blend_ = blend; }
    std::unique_ptr<ParticleEffect> copy() const override { return std::unique_ptr<ParticleEffect>(new MadeParticles(*this)); }
    void take(const ParticleEffect& e) override { *this = static_cast<const MadeParticles&>(e); }
    void step(int32_t) override {
        for (auto& r : records_) r.pos[0] += 3, r.pos[1] -= 2;
    }
    // One more quad: its middle, half its width and its turn, on the screen.
    void add(float x, float y, float half, uint8_t alpha, float turn = 0) {
        nyan::cs2::ParticleRecord r;
        for (size_t k = 0; k < 4; ++k) {
            r.v[k].x = k % 2 ? half : -half, r.v[k].y = k / 2 ? half : -half;
            r.v[k].u = static_cast<float>(k % 2), r.v[k].v = static_cast<float>(k / 2);
            r.v[k].alpha = alpha;
        }
        r.pos = {x, y, 0};
        r.rot = {0, 0, turn};
        records_.push_back(r);
    }
    void clear() { records_.clear(); }
    void cutHalf() {
        for (auto& r : records_) r.v[1].u = r.v[3].u = 0.5f;
    }
    // The corners of each in shades of their own.
    void shade() {
        for (auto& r : records_) {
            for (size_t k = 0; k < 4; ++k) r.v[k].alpha = static_cast<uint8_t>(r.v[k].alpha * (4 - k) / 4);
        }
    }
    void repeat() { samplerStates_ = {{1, 1}, {2, 1}}; }
    nyan::cs2::MersenneTwister dice;
};

// What a recorded scene saves on particles changes no pixel: one drawn again only when it has changed, quads of one
// colour by a shader of their own, those behind opaque parts of a later picture left out. On made-up layers, a
// renderer with the savings against one without.
void testParticleSavings(const nyan::Bytes& font) {
    using namespace nyan::cs2;
    using nyan::render::StageRenderer;
    constexpr int kW = 480, kH = 270;
    AssetIndex assets;
    StageRenderer::Options o;
    o.virtualWidth = kW, o.virtualHeight = kH;
    StageRenderer plain(assets, font, o), saving(assets, font, o);
    const std::array<StageRenderer*, 2> both{&plain, &saving};
    for (StageRenderer* r : both) StageRendererTest::clouds(*r);
    plain.setSavings(false), saving.setSavings(true);
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    const auto drawn = [&](StageRenderer& r, const Stage& stage, Moment at) {
        r.render(stage, at, kW, kH, fbo);
        nyan::Bytes px(static_cast<size_t>(kW) * kH * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    int wrong = 0;
    const auto shows = [&](const Stage& stage, Moment at) {
        std::array<nyan::Bytes, 2> px, kept;
        for (size_t i = 0; i < 2; ++i) {
            px[i] = drawn(*both[i], stage, at);
            if (at.part <= 0) kept[i] = both[i]->captureThumbnail(kW, kH);
        }
        wrong += px[0] != px[1] || kept[0] != kept[1];
        CHECK_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    };
    const auto layer = [](Stage& s, int32_t slot, const char* picture, int32_t blend, float depth) {
        ParticleLayer& p = s.particles[slot];
        p.texture = picture;
        p.depth = depth;
        auto e = std::make_shared<MadeParticles>(blend, static_cast<uint32_t>(slot) + 1);
        p.effect = e;
        return e;
    };
    // `screens` of quads of 200 pixels, all within the screen.
    const auto crowd = [](MadeParticles& e, float screens, uint8_t alpha) {
        e.clear();
        MersenneTwister dice(5);
        const int n = static_cast<int>(std::lround(screens * kW * kH / (200.0f * 200.0f)));
        for (int i = 0; i < n; ++i) e.add(100 + static_cast<float>(dice.next() % 280), 100 + static_cast<float>(dice.next() % 70), 100, alpha);
    };
    const auto picture = [](const char* name, int32_t plane, int32_t x, int32_t y, int32_t percent) {
        StageImage img;
        img.parts = {name};
        img.plane = plane;
        img.x = Tween::constant(x), img.y = Tween::constant(y);
        img.scaleX = img.scaleY = Tween::constant(percent);
        return img;
    };
    Stage stage;
    stage.layer(Layer::Bg)[0] = picture("@full", 1, 0, 0, 800);
    uint64_t frame = 10;
    // Every blend, soft and sharp, few and many; with a sampler of the plugin's; half a picture; four colours.
    for (int32_t blend = 0; blend < 6; ++blend) {
        for (const char* name : {"@soft", "@hard"}) {
            for (float screens : {2.0f, 20.0f}) crowd(*layer(stage, 1, name, blend, 20000), screens, 90), shows(stage, Moment{++frame});
        }
    }
    auto dark = layer(stage, 1, "@soft", 0, 20000);
    crowd(*dark, 20, 90), dark->repeat();
    shows(stage, Moment{++frame});
    dark = layer(stage, 1, "@soft", 0, 20000);
    crowd(*dark, 20, 90), dark->cutHalf(), dark->shade();
    shows(stage, Moment{++frame});
    CHECK_EQ(wrong, 0);
    // Several layers under a picture with clear parts, one between them, and one that hides them all.
    crowd(*layer(stage, 2, "@soft2", 0, 20100), 9, 40);
    auto light = layer(stage, 3, "@soft3", 1, 20200);
    crowd(*light, 6, 30), light->add(60, 60, 12, 255, 0.4f);
    stage.layer(Layer::Fg)[0] = picture("@holes", 30, 80, 40, 300);
    for (float depth : {30000.0f, 20150.0f, 20050.0f}) stage.planes[30].depth = depth, shows(stage, Moment{++frame});
    stage.layer(Layer::Fg)[0] = picture("@full", 30, 0, 0, 800);
    stage.planes[30].depth = 30000;
    shows(stage, Moment{++frame});
    // Still: drawn once.
    const uint64_t kept = saving.scenesKept();
    shows(stage, Moment{++frame});
    CHECK_EQ(saving.scenesKept(), kept + 1);
    stage.layer(Layer::Fg).erase(0);
    // Pictures on the way to the next frame.
    for (int i = 0; i < 20; ++i) {
        ++frame;
        ParticleEffect::GlobalsAhead globals;
        for (auto& [slot, p] : stage.particles) p.effect->foresee(frame, {0, 0}, false, globals);
        for (float part : {0.0f, 0.33f, 0.66f}) shows(stage, Moment{frame, part});
        for (auto& [slot, p] : stage.particles) p.effect->dropAhead(), p.effect->advance(1);
    }
    CHECK_EQ(wrong, 0);
    // Anything over anything, a cache too small for the pictures among it.
    MersenneTwister dice(11);
    const auto roll = [&](uint32_t n) { return static_cast<int>(dice.next() % n); };
    for (int i = 0; i < 400; ++i) {
        if (i % 100 == 60) {
            for (StageRenderer* r : both) StageRendererTest::textureBudget(*r, 2 * 64 * 64 * 4);
        } else if (i % 100 == 0) {
            for (StageRenderer* r : both) StageRendererTest::textureBudget(*r, size_t{1} << 26);
        }
        const int32_t slot = roll(4);
        switch (roll(10)) {
            case 0: case 1: case 2: {
                auto e = layer(stage, slot, roll(6) ? (roll(2) ? "@soft" : "@soft2") : "@hard", roll(5) ? roll(2) : roll(6), static_cast<float>(20000 + 100 * roll(5)));
                crowd(*e, static_cast<float>(roll(18)), static_cast<uint8_t>(20 + roll(80)));
                if (!roll(4)) e->shade();
                break;
            }
            case 3: stage.particles.erase(slot); break;
            case 4: case 5: stage.layer(Layer::Fg)[0] = picture(roll(2) ? "@full" : "@holes", 30, roll(200), roll(100), 100 * (1 + roll(8))); break;
            case 6: stage.planes[30].depth = static_cast<float>(20050 + 100 * roll(6)); break;
            case 7: stage.layer(Layer::Fg).erase(0); break;
            case 8: stage.planes[30].alpha = Tween::constant(roll(3) ? 255 : 128), stage.planes[30].width = roll(2) * 200, stage.planes[30].height = 90; break;
            case 9: {
                Transition& t = stage.transition;
                const uint64_t id = t.id + 1;
                t = {};
                t.id = id, t.kind = roll(2) ? Transition::Kind::Fade : Transition::Kind::Cut, t.frames = 6, t.start = frame;
                break;
            }
        }
        shows(stage, Moment{frame});
        if (roll(4)) ++frame;
    }
    CHECK_EQ(wrong, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

// Smooth motion on the Diesel renderer (drawBetween), on made-up lists: a white bar slides under a
// live capture of it, a capture of that capture, a mask and a copied target. Each shows the bar where
// the picture between has it, and what draw() keeps (its picture, captures, targets) is untouched.
void testDieselBetween() {
    using nyan::diesel::DrawItem;
    using nyan::diesel::RenderTarget;
    using nyan::render::dieselr::Renderer;
    constexpr int kW = 64, kH = 64;
    Renderer r(kW, kH, [](const std::string&) { return std::nullopt; }, [](const std::string&) {});
    GLuint tex = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, kW, kH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    auto quad = [](uint64_t id, DrawItem::Kind kind, float x, float y, float w, float h) {
        DrawItem d;
        d.kind = kind;
        d.smoothId = id;
        d.blendMode = 1;
        d.filtering = false;
        d.quad.corner = {{{x, y, 1.0f}, {x + w, y, 1.0f}, {x, y + h, 1.0f}, {x + w, y + h, 1.0f}}};
        for (auto& c : d.color) c = {1.0f, 1.0f, 1.0f, 1.0f};
        return d;
    };
    auto capture = [&](uint64_t id, uint32_t screen, int srcX, int srcY, float x, float y, float w, float h) {
        DrawItem d = quad(id, DrawItem::Kind::Screen, x, y, w, h);
        d.screen = screen;
        d.srcX = srcX, d.srcY = srcY, d.srcW = static_cast<int>(w), d.srcH = static_cast<int>(h);
        return d;
    };
    auto shown = [&](uint64_t id, uint32_t target, float y) {
        DrawItem d = quad(id, DrawItem::Kind::Target, 0, y, kW, 8);
        d.renderTarget = target;
        d.srcW = kW, d.srcH = 8;
        return d;
    };
    // Rows: 0-15 the bar; 16-31 a capture of it; 32-47 a capture of that; 48-55 target 2, a copy of
    // target 1, which has the bar too; 56-63 a white strip through mask 3, which has the bar.
    auto frame = [&](float x) {
        std::vector<DrawItem> l;
        l.push_back(quad(1, DrawItem::Kind::Color, x, 0, 8, 16));
        l.push_back(capture(2, 7, 0, 0, 0, 16, kW, 16));
        l.push_back(capture(3, 8, 0, 16, 0, 32, kW, 16));
        l.push_back(quad(4, DrawItem::Kind::Color, x, 0, 8, 8));
        l.back().target = 1;
        l.push_back(shown(5, 2, 48));
        l.push_back(quad(6, DrawItem::Kind::Color, x, 0, 8, kH));
        l.back().target = 3;
        l.push_back(quad(7, DrawItem::Kind::Color, 0, 56, kW, 8));
        l.back().mask = 3;
        return l;
    };
    std::vector<RenderTarget> targets(3);
    for (uint32_t i = 0; i < 3; ++i) targets[i].id = i + 1, targets[i].width = kW, targets[i].height = kH;
    targets[1].reset = false, targets[1].copyFrom = 1;
    targets[2].mask = true;
    auto picture = [&]() {
        std::vector<uint8_t> px(kW * kH * 4);
        r.present(kW, kH, fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        return px;
    };
    // The first white column of a row, and whether the 8 from there are all there is.
    auto bar = [&](const std::vector<uint8_t>& px, int y) {
        const uint8_t* row = &px[static_cast<size_t>(kH - 1 - y) * kW * 4];
        int first = -1, count = 0;
        for (int x = 0; x < kW; ++x) {
            if (row[x * 4] < 128) continue;
            if (first < 0) first = x;
            ++count;
        }
        return count == 8 ? first : -count - 1;
    };
    const int kRows[5] = {8, 24, 40, 51, 60};
    const auto a = frame(0), b = frame(16);
    r.draw(a, targets);
    r.draw(a, targets);
    const auto before = picture();
    std::vector<uint8_t> kept[4], after;
    r.readScreen(7, kW, kH, kept[0]), r.readScreen(8, kW, kH, kept[1]);
    r.readTarget(2, kW, kH, kept[2]), r.readTarget(3, kW, kH, kept[3]);
    for (int y : kRows) CHECK_EQ(bar(before, y), 0);
    for (float f : {0.25f, 0.5f, 0.75f}) {
        r.drawBetween(a, targets, b, f);
        const auto between = picture();
        for (int y : kRows) CHECK_EQ(bar(between, y), static_cast<int>(16 * f));
    }
    r.readScreen(7, kW, kH, after);
    CHECK(after == kept[0]);
    r.readScreen(8, kW, kH, after);
    CHECK(after == kept[1]);
    r.readTarget(2, kW, kH, after);
    CHECK(after == kept[2]);
    r.readTarget(3, kW, kH, after);
    CHECK(after == kept[3]);
    r.showDrawn();
    CHECK(picture() == before);
    // Nothing moves: the frame's own picture. A capture turned off keeps the picture it had.
    r.drawBetween(a, targets, a, 0.5f);
    CHECK(picture() == before);
    auto still = a, next = b;
    still[1].capture = next[1].capture = false;
    r.draw(still, targets);
    r.drawBetween(still, targets, next, 0.5f);
    const auto off = picture();
    CHECK_EQ(bar(off, 8), 8);
    CHECK_EQ(bar(off, 24), 0);
    // A capture shown by its name before the pass takes it: the picture between shows the frame's own
    // capture there (it is all that is left), never an empty or older copy.
    auto early = [&](float x) {
        std::vector<DrawItem> l{capture(8, 11, 0, 0, 0, 16, kW, 16), quad(1, DrawItem::Kind::Color, x, 0, 8, 16),
                                capture(2, 11, 0, 0, 0, 32, kW, 16)};
        l[0].capture = false;
        return l;
    };
    r.draw(early(0), {});
    r.draw(early(0), {});
    r.drawBetween(early(0), {}, early(16), 0.5f);
    const auto named = picture();
    CHECK_EQ(bar(named, 8), 8);
    CHECK_EQ(bar(named, 24), 0);
    CHECK_EQ(bar(named, 40), 0);
    // A copy of the last frame (the app's fade) is only read: it stays while the bar beside it moves.
    auto fade = [&](float x) {
        std::vector<DrawItem> l{quad(1, DrawItem::Kind::Color, x, 0, 8, 16), capture(2, 9, 0, 0, 0, 16, kW, 16)};
        l[1].capture = false;
        l[1].takeLastFrame = true;
        return l;
    };
    r.draw(a, targets);
    r.draw(fade(16), {});
    r.readScreen(9, kW, kH, kept[0]);
    CHECK_EQ(bar(picture(), 24), 0);
    r.drawBetween(fade(16), {}, fade(32), 0.5f);
    const auto faded = picture();
    CHECK_EQ(bar(faded, 8), 24);
    CHECK_EQ(bar(faded, 24), 0);
    r.readScreen(9, kW, kH, after);
    CHECK(after == kept[0]);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
}

}  // namespace

int main() {
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::printf("render tests skipped: SDL_Init: %s\n", SDL_GetError());
        return 0;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_Window* window = SDL_CreateWindow("nyan_render_tests", 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    SDL_GLContext ctx = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!ctx) {
        std::printf("render tests skipped: no OpenGL ES 3 context: %s\n", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    }
    {
        nyan::cs2::AssetIndex assets;
        const auto* data = reinterpret_cast<const uint8_t*>(kLayoutFont);
        nyan::render::StageRenderer renderer(assets, nyan::Bytes(data, data + sizeof(kLayoutFont) - 1), {});
        testEndOfText(renderer);
        testLineStartSpace(renderer);
        testPunctuationRuns(renderer);
        testBreakPullBack(renderer);
        testRuby(renderer);
        testMaskChannel(renderer);
        testPlaneOpacity(renderer);
        testMaskImage(renderer);
        testPlaneBlend(renderer);
        testImageSlotUnturned(renderer);
        testPlanePerspective(renderer);
        testBaseImage(renderer);
        testWindowBand();
        testStoryModes(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testIgSession(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testIgSmooth(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testStorySmooth(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testCardSmooth(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testMenuSmooth(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testMenuSmoothTurns(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testOldCharacter();
        testCharacterSmooth(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testParticlesSmooth(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testParticlesMenu(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testAfterBends(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testTransitionPictures(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testSceneSavings(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testParticleSavings(nyan::Bytes(data, data + sizeof(kLayoutFont) - 1));
        testDieselBetween();
    }
    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("render tests passed");
    return 0;
}
