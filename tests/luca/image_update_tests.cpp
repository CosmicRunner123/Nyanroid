// A picture's frame (image_update.cpp): where it is, what it is drawn with, and its step. The pictures are made up; the
// numbers are small enough to follow the exes' sums by hand, and each block names the function whose sum it is. The same
// functions run in an interpreter on random pictures, for all four exes: private/tests/luca/image_update_game_tests.cpp.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/tasks/litbus_effect.hpp"
#include "nyan/luca/texture_store.hpp"

namespace {

using namespace nyan::luca;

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

// One engine with nothing in it but a layer and a picture of 100 x 60 at 10, 6 of its canvas of 130 x 80.
struct Stage {
    Host host;
    SystemTime time;
    FrameClock clock{time};
    Services services;
    std::unique_ptr<TextureStore> store;
    std::unique_ptr<ImageWorld> world;
    std::unique_ptr<Layer> layer;
    std::unique_ptr<Image> image;

    explicit Stage(ImageRules rules = ImageRules::kanon(), MotionRules motion = MotionRules::kanon()) {
        services.host = &host, services.clock = &clock;
        services.width = 1280, services.height = 720;
        store = std::make_unique<TextureStore>(services, TextureRules{}, VideoDecoderMaker{}, false);
        services.textures = store.get(), services.motionRules = motion;
        services.motion.now = 1000.0;
        world = std::make_unique<ImageWorld>(services, rules);
        layer = std::make_unique<Layer>(services), image = std::make_unique<Image>(services);
        frame();
        dress(*image);
    }
    ~Stage() { image.reset(), layer.reset(), world.reset(); }

    void dress(Image& each) {
        store->create(each.textures[0], 100, 60, kFormatColor, nullptr);
        PicturePlace& p = const_cast<PicturePlace&>(each.textures[0].place());
        p.left = 10, p.top = 6, p.shownWidth = 100, p.shownHeight = 60, p.canvasWidth = 130, p.canvasHeight = 80;
        each.texture = each.extras = each.textures.data();
        each.state = 5, each.ownWidth = 100, each.ownHeight = 60;
        each.width = each.sourceWidth = 100.0f, each.height = each.sourceHeight = 60.0f;
        each.show();
    }
    void inLayer() { image->layers = layer.get(), image->layerIndex = 0; }
    // The next frame of 1/60 s, or of so many.
    void frame(double step = 1.0) {
        MotionFrame& f = services.motion;
        f.firstStep = f.step = step, f.time += step, f.now += step * 20.0;
    }
    int step(double by = 1.0) {
        frame(by);
        return image->update();
    }
};

void places() {
    // Kanon.exe 0x140110af0, 0x140111320, 0x140111c60, 0x1401123f0: every part added up, the camera taken off.
    Stage s;
    Image& i = *s.image;
    i.place[0].put(200.0f, 100.0f), i.place[1].put(1.0f, 2.0f), i.place[4].put(0.25f, 0.5f), i.nudge.put(30.0f, 40.0f);
    i.centreX[0] = 20.0f, i.centreY[0] = 5.0f, i.offsetX = 7, i.offsetY = 8, i.cameraX = 3.0f, i.cameraY = 4.0f;
    i.params.linear = false;
    i.languagePlace[0] = {1000.0f, 1000.0f}, i.languagePlace[1] = {50.0f, 60.0f}, s.services.language = static_cast<Language>(1);
    CHECK_EQ(i.placeX(false), 285.25f);  // 200 + 1 + 0.25 + 30 + 7 - 3 + 50
    CHECK_EQ(i.placeX(true), 295.25f);   // and where the picture lies in its canvas
    CHECK_EQ(i.placeY(true), 212.5f);    // 100 + 2 + 0.5 + 40 + 8 - 4 + 60 + 6
    CHECK_EQ(i.left(), 275.0f);          // without the anchor, whole
    s.world->shiftX = 2.0f;
    CHECK_EQ(i.drawX(), 277.0f);
    i.params.linear = true;
    CHECK_EQ(i.drawX(), 277.25f);
    CHECK_EQ(i.left(), 275.25f);
    // What shakes and circles it.
    i.shake[0].x = 4.0f, i.shake[1].x = 5.0f, i.shakeList.x = 6.0f, i.arc[1].frames = 9, i.arc[1].x = 100.0f;
    CHECK_EQ(i.placeX(false), 400.25f);
    i.shakesOff = 1;  // the list of shakes stays
    CHECK_EQ(i.placeX(false), 391.25f);

    // Mirrored, the inset and the anchor count from the other side: 130 - 100 - 10 and 130 - 20.
    Stage m;
    m.image->centreX[0] = 20.0f, m.image->flip = 1;
    CHECK_EQ(m.image->insetX(), 20.0f);
    CHECK_EQ(m.image->insetY(), 6.0f);
    CHECK_EQ(m.image->drawX(), -90.0f);
    CHECK_EQ(m.image->left(), -60.0f);  // 20 - (100 - 20): from the size it is drawn at (0x140111b60)
    m.image->fullWidth = 200.0f;
    CHECK_EQ(m.image->insetX(), 90.0f);
    CHECK_EQ(m.image->drawX(), -90.0f);
    CHECK_EQ(m.image->left(), -90.0f);
    Stage c(ImageRules::cartagra(), MotionRules::cartagra());
    c.image->centreX.fill(20.0f), c.image->flip = 1;
    CHECK_EQ(c.image->left(), -90.0f);  // 20 - (130 - 20): from its canvas (CARTAGRA.exe 0x14016c030)
}

void placesOfOthers() {
    // Kanon.exe 0x140110af0: one that hangs on another begins where that one's canvas does.
    Stage s;
    Image other(s.services);
    s.dress(other);
    other.place[0].put(300.0f, 200.0f), other.place[2].put(11.0f, 12.0f), other.place[4].put(1.0f, 1.0f);
    other.centreX[0] = 50.0f, other.shake[0].x = 3.0f, other.arc[0].frames = 5, other.arc[0].x = 20.0f;
    s.image->place[0].put(5.0f, 6.0f);
    s.image->parent = &other;
    CHECK_EQ(s.image->placeX(false), 290.0f);  // 300 + 11 + 1 + 3 + 20 - 50 + 5
    CHECK_EQ(s.image->placeY(false), 219.0f);
    s.image->parent = nullptr, s.image->linked = &other;
    CHECK_EQ(s.image->placeX(false), 316.0f);  // the first four parts
    s.image->linkedSlot = 2;
    CHECK_EQ(s.image->placeX(false), 16.0f);
    s.image->linkedShakes = true;
    CHECK_EQ(s.image->placeX(false), 39.0f);

    // Both in one layer: it moves them once.
    s.layer->place[0].put(1000.0f, 0.0f), s.layer->baseX = 0.0f;
    s.inLayer(), other.layers = s.layer.get(), other.layerIndex = 0;
    s.image->linked = nullptr, s.image->parent = &other;
    CHECK_EQ(s.image->placeX(false), 1290.0f);
    s.image->parent = nullptr;
    CHECK_EQ(s.image->placeX(false), 1005.0f);
    s.image->noLayer = true;
    CHECK_EQ(s.image->drawX(), 15.0f);
    CHECK_EQ(s.image->left(), 1015.0f);
}

void shakesOfTheLayer() {
    // A picture that is not to shake, in a layer that does.
    const auto drawn = [](ImageRules rules) {
        Stage s(rules);
        s.inLayer(), s.layer->shake[0].x = 8.0f, s.image->shakesOff = 1;
        CHECK_EQ(s.image->placeX(false), 0.0f);
        return s.image->drawX();
    };
    CHECK_EQ(drawn(ImageRules::kanon()), 10.0f);     // 0x140110af0
    CHECK_EQ(drawn(ImageRules::cartagra()), 10.0f);  // 0x14016ad10
    CHECK_EQ(drawn(ImageRules::lunaria()), 2.0f);    // 0x14010b980: it shakes the other way
    CHECK_EQ(drawn(ImageRules::air()), 2.0f);        // 0x14010f810
}

void preparing() {
    // Kanon.exe 0x1401138d0, 0x140113c30.
    Stage s;
    Image& i = *s.image;
    i.smooth = 0;
    i.saturation = 0x40, i.saturation2 = 0xff, i.contrast = 0x60, i.sepia = 3;
    i.prepare();
    CHECK(!i.params.linear);
    CHECK_EQ(int(i.params.saturation), 0x7f);  // 64 * 255 / 128
    CHECK_EQ(int(i.params.contrast), 0x60);
    CHECK_EQ(int(i.params.mono), 3);
    s.inLayer(), s.layer->saturation = 0x140, s.layer->contrast = 0x100, s.layer->sepia = 2;
    i.prepare();
    CHECK_EQ(int(i.params.saturation), 0xff);  // 127 * 320 / 128 is more
    CHECK_EQ(int(i.params.contrast), 0xc0);
    CHECK_EQ(int(i.params.mono), 2);
    i.merging = true;
    i.prepare();
    CHECK_EQ(int(i.params.mono), 0);
    CHECK_EQ(int(i.params.contrast), 0x60);
    i.color = {0xff102030, 0x80102030, 0x00102030, 0xffffffff};
    i.prepare(0x33);
    CHECK_EQ(i.params.color[0], 0x33102030u);
    CHECK_EQ(i.params.color[1], 0x19102030u);  // 128 * 51 / 255
    CHECK_EQ(i.params.color[2], 0x00102030u);

    // What keeps the fractions of its place: a move only if the picture says "while it moves", the rest always.
    const auto linear = [](auto&& change, int8_t smooth = 0) {
        Stage t;
        t.image->smooth = smooth;
        t.inLayer();
        change(t);
        t.image->prepare();
        return t.image->params.linear;
    };
    CHECK(linear([](Stage&) {}, 1));
    CHECK(!linear([](Stage&) {}, -1));
    CHECK(linear([](Stage& t) { t.image->move[3].frames = 2; }, -1));
    CHECK(!linear([](Stage& t) { t.image->move[3].frames = 2; }));
    CHECK(linear([](Stage& t) { t.image->scaleY = 0.5f; }));
    CHECK(linear([](Stage& t) { t.image->arc[1].forEver = true; }));
    CHECK(linear([](Stage& t) { t.image->raster.on = true; }));
    CHECK(linear([](Stage& t) { t.layer->scaleX = 2.0f; }));
    CHECK(!linear([](Stage& t) { t.image->raster.on = true, const_cast<Texture*>(t.image->texture->texture())->format = kFormatIndexed; }));
}

void alphas() {
    // Kanon.exe 0x140119b80.
    Stage s;
    Image& i = *s.image;
    i.alpha.put(200), i.alpha2.put(100), i.layerAlpha = 128;
    CHECK_EQ(i.alphaNow(255), 39);  // 200 * 128 / 255 = 100, * 100 / 255
    CHECK_EQ(i.alphaNow(51), 7);
    i.layerAlpha = -1;  // not known yet: whole
    CHECK_EQ(i.alphaNow(255), 78);
    const Image::ListKey key{};
    i.list.next = &key, i.list.alpha = 51;
    CHECK_EQ(i.alphaNow(255), 15);
    i.wave.state = 2, i.wave.alpha = 255;
    CHECK_EQ(i.alphaNow(255), 20);
    s.world->wholeAlpha = true;  // MCFADE does not ask
    CHECK_EQ(i.alphaNow(255), 20);
    i.wave.state = 0;
    CHECK_EQ(i.alphaNow(255), 255);
    i.visible = false;
    CHECK_EQ(i.alphaNow(255), 0);
}

void fades() {
    // Kanon.exe 0x14011a930.
    Stage s;
    Image& i = *s.image;
    i.hide();
    CHECK_EQ(s.step(), 0);
    i.alpha.put(200);
    i.show(4);
    CHECK_EQ(s.step(), 1);
    CHECK_EQ(i.alphaNow(255), 50);  // the first step at once
    CHECK_EQ(i.update(), 50);       // a frame's second update does nothing
    CHECK_EQ(s.step(), 1);
    CHECK_EQ(i.alphaNow(255), 100);
    i.updated = true;
    CHECK_EQ(s.step(), 100);        // nor does one that comes after an early one
    CHECK(!i.updated);
    CHECK_EQ(i.alphaNow(255), 100);
    s.step(), s.step();
    CHECK(!i.moving());
    i.fadeOut(2);
    CHECK(i.fadesOut() && i.moving());
    s.step();
    CHECK_EQ(i.alphaNow(255), 100);
    s.step();
    CHECK(!i.visible);
    CHECK_EQ(i.stateNow(), 5);
    CHECK_EQ(i.alpha.state, int(Fader<int>::Off));

    // One that goes away at its end, and one that goes when a fade has brought it to 0.
    i.show(), i.leavesAtEnd = true, i.fadeOut(1);
    s.step();
    CHECK_EQ(i.stateNow(), -1);
    Stage t;
    t.image->alpha.glide(0, 2), t.image->dropAfterFade = true;
    t.step();
    CHECK_EQ(t.image->stateNow(), 5);
    t.step();
    CHECK_EQ(t.image->stateNow(), -1);

    // Skipping ends a fade, but not one that is kept.
    Stage k;
    k.image->followsSkipping = true, k.services.motion.skipping = true;
    k.image->alpha.glide(55, 100), k.image->alpha2.glideKept(0, 255);
    k.step();
    CHECK_EQ(k.image->alpha.value(), 55);
    CHECK_EQ(k.image->alpha2.value(), 254);

    // A fade with a delay of its own begins when that is over.
    Stage d;
    d.image->asked.alphaWaiting = 0, d.image->asked.alphaFrames = 5, d.image->asked.alphaDelay = 2.0f;
    d.step();
    CHECK_EQ(d.image->alpha.value(), 255);
    d.step();
    CHECK_EQ(d.image->alpha.value(), 204);
    CHECK_EQ(int(d.image->asked.alphaWaiting), -1);
}

void waiting() {
    // DELAY holds the moves and the fades, a wait only the moves; the fades go on in the frame that ends it, the moves in the
    // next. The other parts' own glide knows neither.
    Stage s;
    Image& i = *s.image;
    i.delay = 2.0f, i.alpha.glide(0, 5), i.place[1].x.glide(10.0f, 5);
    s.step();
    CHECK_EQ(i.alpha.value(), 255);
    s.step();
    CHECK_EQ(i.delay, 0.0f);
    CHECK_EQ(i.alpha.value(), 204);
    CHECK_EQ(i.place[1].x.value(), 4.0f);
    s.step();
    CHECK_EQ(i.alpha.value(), 153);
    i.wait = 1.0f, i.place[0].put(0.0f, 0.0f);
    i.move[0].set(i.place[0], 100.0f, 0.0f, 10, 0);
    s.step();
    CHECK_EQ(i.alpha.value(), 102);
    CHECK_EQ(i.move[0].elapsed, 0.0f);

    // While a task holds the scene, CARTAGRA.exe's (0x140175600) count nothing.
    for (const bool cartagra : {false, true}) {
        Stage h(cartagra ? ImageRules::cartagra() : ImageRules::kanon());
        h.services.motion.sceneHeld = true, h.image->delay = 3.0f;
        h.step();
        CHECK_EQ(h.image->delay, cartagra ? 3.0f : 2.0f);
        h.image->delay = 0.0f, h.image->arc[0].frames = 10, h.image->arc[0].to = 90.0f;
        h.step();
        CHECK_EQ(h.image->arc[0].elapsed, cartagra ? 0.0f : 1.0f);
    }

    // The nudge is nobody's to step: it does when it is read, once a frame (Kanon.exe 0x14003e730).
    Stage n;
    n.image->nudge.x.glide(30.0f, 3);
    n.step();
    CHECK_EQ(n.image->nudge.x.value(), 0.0f);
    CHECK_EQ(n.image->placeX(false), 10.0f);
    CHECK_EQ(n.image->placeX(false), 10.0f);
}

void cells() {
    // Cells of 50 x 40 in a canvas of 130 x 80: two in a row, 30 ms each; a frame is 20 ms.
    const auto make = [](int first, int last, int loop, int atEnd) {
        auto s = std::make_unique<Stage>();
        Image::Cells& c = s->image->cells;
        c.ms = 30, c.first = static_cast<int16_t>(first), c.last = static_cast<int16_t>(last), c.now = static_cast<int8_t>(first);
        c.width = 50, c.height = 40, c.loop = static_cast<int8_t>(loop), c.atEnd = static_cast<int8_t>(atEnd);
        return s;
    };
    auto s = make(0, 2, 1, 0);
    Image& i = *s->image;
    s->step();
    CHECK(i.sourceX == 0.0f && i.sourceY == 0.0f && i.width == 50.0f && i.height == 40.0f);
    CHECK_EQ(int(i.cells.now), 1);
    s->step();
    CHECK(i.sourceX == 50.0f && i.sourceY == 0.0f);
    CHECK_EQ(int(i.cells.now), 1);
    s->step(), s->step();
    CHECK(i.sourceX == 0.0f && i.sourceY == 40.0f);
    CHECK_EQ(int(i.cells.now), 2);
    s->step();
    CHECK_EQ(int(i.cells.now), 0);  // and again
    // When a cell came is kept in whole milliseconds: the next one comes that much earlier.
    auto w = make(0, 5, 0, 0);
    w->image->cells.ms = 20, w->services.motion.now += 0.75;
    w->step(), w->step(0.98);
    CHECK_EQ(int(w->image->cells.now), 2);

    for (const int atEnd : {0, 1, 2}) {
        auto e = make(0, 1, 0, atEnd);
        for (int n = 0; n < 5; ++n) e->step();
        CHECK_EQ(e->image->stateNow(), atEnd == 1 ? -1 : 5);
        CHECK_EQ(e->image->visible, atEnd == 0);
        if (atEnd == 0) CHECK_EQ(int(e->image->cells.now), 1);
    }
    auto back = make(2, 0, 0, 1);  // backwards nothing ends it
    for (int n = 0; n < 9; ++n) back->step();
    CHECK_EQ(int(back->image->cells.now), 0);
    CHECK_EQ(back->image->stateNow(), 5);
}

void lists() {
    static const std::array<Image::ListPart, 3> parts{{{}, {5, 6, 20, 30, 40, 50}, {7, 8, 21, 31, 41, 51}}};
    static const std::array<Image::ListKey, 3> keys{{{0, 1, 2, 40, 100, 0}, {1, 3, 4, 20, 200, 0}, {-1, 9, 9, 20, 0, 1}}};
    Stage s;
    Image& i = *s.image;
    i.list.parts = parts.data(), i.list.firstPart = 1, i.list.next = keys.data(), i.list.until = s.services.motion.now;
    s.step();
    CHECK(i.sourceX == 20.0f && i.sourceY == 30.0f && i.width == 40.0f && i.height == 50.0f);
    CHECK(i.centreX[0] == 5.0f && i.centreY[0] == 6.0f && i.offsetX == 1 && i.offsetY == 2);
    CHECK_EQ(i.alphaNow(255), 100);
    s.step();
    CHECK_EQ(int(i.offsetX), 1);
    s.step();
    CHECK(i.sourceX == 21.0f && i.offsetX == 3 && i.centreY[0] == 8.0f);
    // The last key shows nothing and hides the picture.
    i.list.hideAtEnd = 1;
    CHECK_EQ(s.step(), 0);
    CHECK(!i.list.next && !i.visible && i.offsetX == 9);
    CHECK_EQ(i.stateNow(), 5);
}

// LITBUS_WIN32.exe 0x458d23: while its task pauses, a picture's waits, move, cells and film stand still; its zoom goes on. The film's
// next part is due as the pause ends (0x459469).
void standingStill() {
    static const std::array<Image::ListPart, 3> parts{{{}, {0, 0, 20, 30, 40, 50}, {0, 0, 21, 31, 41, 51}}};
    static const std::array<Image::ListKey, 3> keys{{{0, 0, 0, 400, 255, 0}, {1, 0, 0, 400, 255, 0}, {-1, 0, 0, 20, 0, 1}}};
    Stage s(ImageRules::littleBusters(), MotionRules::littleBusters());
    Image& i = *s.image;
    i.list.parts = parts.data(), i.list.firstPart = 1, i.list.next = keys.data(), i.list.until = s.services.motion.now;
    s.step();
    CHECK_EQ(i.sourceX, 20.0f);
    i.standsStill = true;
    for (int n = 0; n < 60; ++n) s.step();
    CHECK_EQ(i.sourceX, 20.0f);
    i.standsStill = false;
    s.step();
    CHECK_EQ(i.sourceX, 21.0f);  // at once, though its 0.4 s had only begun

    Stage w(ImageRules::littleBusters(), MotionRules::littleBusters());
    w.image->wait = 3.0f;
    w.image->standsStill = true;
    for (int n = 0; n < 9; ++n) w.step();
    CHECK_EQ(w.image->wait, 3.0f);
    w.image->standsStill = false;
    w.step();
    CHECK_EQ(w.image->wait, 2.0f);
}

void rows() {
    // A row of three pictures, two frames each, is counted also when none of them is there.
    Stage s;
    Image& i = *s.image;
    i.frames.count = 3, i.frames.frames = 2, i.frames.loop = 1;
    s.step();
    CHECK_EQ(int(i.frames.now), 0);
    s.step();
    CHECK_EQ(int(i.frames.now), 1);
    s.step(5.0);
    CHECK_EQ(int(i.frames.now), 0);  // two further on
    CHECK_EQ(i.frames.elapsed, 1.0f);
    s.world->framesStandStill = true;
    s.step(9.0);
    CHECK_EQ(int(i.frames.now), 0);
    s.world->framesStandStill = false, i.frames.loop = 0;
    s.step(20.0);
    CHECK_EQ(int(i.frames.now), 2);  // without a loop the last one stays
    i.alpha.put(0), i.frames.now = 0;
    s.step(9.0);
    CHECK_EQ(int(i.frames.now), 0);  // nor does it go on where nobody can see it
}

// LITBUS_WIN32.exe: whole steps, and what its requests do that the later ones do not.
void early() {
    Stage s(ImageRules::littleBusters(), MotionRules::littleBusters());
    Image& i = *s.image;
    // 0x462710: WAIT waits for a timed shake, never for a quake, not even for one that ends.
    i.shake[0].setQuake(s.services.motionRules, 1, 8, 20.0f, 0, 2, 0, 0.0f);
    CHECK(!i.moving());
    i.shake[0] = {};
    i.shake[1].state = Shake::Timed;
    CHECK(i.moving());
    i.shake[1] = {};

    // 0x45efa0: no frames end the arc there is with the next DRAW, and it leaves its place.
    const float home = i.drawX();
    i.askEndlessArc(16, 0, 90, 50.0f, 50.0f, 0, 0);
    i.apply();
    for (int n = 0; n < 5; ++n) s.step();
    CHECK(i.arc[0].frames == 16 && i.arc[0].x != 0.0f);
    i.askEndlessArc(0, 0, 0, 0.0f, 0.0f, 0, 0);
    i.apply();
    CHECK_EQ(i.arc[0].frames, 0);
    CHECK_EQ(i.drawX(), home);

    // 0x4667a0: a layer's goes round for ever by the low byte of its frames.
    s.layer->askEndlessArc(256, 0, 90, 5.0f, 5.0f, 0);
    CHECK(!s.layer->asked.arc[0].forEver);
    s.layer->askEndlessArc(257, 0, 90, 5.0f, 5.0f, 0);
    CHECK(s.layer->asked.arc[0].forEver);

    // 0x464d00, 0x44fe70: after its DRAW nothing is asked any more, so a text opens no scene; neither a moving scissor nor
    // the layer a picture is asked into counts.
    s.layer->apply();
    CHECK(!s.layer->anythingAsked());
    CHECK_EQ(s.layer->scissor[2], 0);
    s.layer->asked.alphaNow = 100;
    CHECK(s.layer->anythingAsked());
    i.apply();
    i.clearAsked();
    CHECK(!i.anythingAsked());
    i.asked.layer = 2;
    CHECK(!i.anythingAsked());
    i.asked.alphaNow = 100;
    CHECK(i.anythingAsked());
    // In Kanon.exe (0x14010d0e0) the layer does count.
    Stage k;
    k.image->clearAsked();
    k.image->asked.layer = 2;
    CHECK(k.image->anythingAsked());
}

// What the small games of LITBUS_WIN32.exe ask about a picture.
struct Asks : LitbusEffect {
    using LitbusEffect::changesInAnyWay, LitbusEffect::isThere, LitbusEffect::slides, LitbusEffect::stillMoves;
};

// LITBUS_WIN32.exe 0x45cc13: a picture that is shown while nothing draws it doesn't move on until something does; in
// the later exes the frame moves it on.
void shownBehindAPage() {
    for (const bool early : {true, false}) {
        Stage s(imageRulesFor(early ? LucaGame::LittleBusters : LucaGame::Kanon));
        Image& i = *s.image;
        i.visible = false;
        i.prepareDraw();
        CHECK_EQ(i.updated, early);
        i.visible = true;
        i.alpha.put(0xff), i.alpha.rise(10);
        i.prepareDraw();
        CHECK_EQ(i.alpha.edgeElapsed > 0.0f, !early);
        i.updated = false;  // what draw() does first
        i.update(0xff);
        CHECK(i.alpha.edgeElapsed > 0.0f);
    }
}

void busyPictures() {
    Stage s(imageRulesFor(LucaGame::LittleBusters));
    Image& i = *s.image;
    const auto are = [&](bool slides, bool moves, bool changes) {
        return Asks::slides(i) == slides && Asks::stillMoves(i) == moves && Asks::changesInAnyWay(i) == changes;
    };
    CHECK(are(false, false, false));
    i.alpha.put(0), i.alpha.rise(12);  // 0x462840 asks for the movement alone: a fade is none
    CHECK(are(false, true, true));
    i.alpha.put(0xff);
    i.moveSlotTo(0, 300.0f, 100.0f, 9, 0);  // 0x45d8d0
    CHECK(are(true, true, true));
    i.move[0].kind = 20;  // from here on the kinds are others
    CHECK(!Asks::slides(i));
    i.move[0].kind = 0, i.visible = false;
    CHECK(are(false, false, false));

    // How large it is: 0x451cb0 the picture itself, 0x451d50 its canvas, about whose middle it turns.
    i.visible = true;
    CHECK_EQ(i.canvasWidth(), 100);
    CHECK_EQ(i.canvasHeight(), 60);
    CHECK_EQ(i.placedWidth(), 130);
    CHECK_EQ(i.placedHeight(), 80);
}

}  // namespace

namespace luca_tests {

void imageUpdateTests() {
    places();
    placesOfOthers();
    shakesOfTheLayer();
    preparing();
    alphas();
    fades();
    waiting();
    cells();
    lists();
    standingStill();
    rows();
    early();
    busyPictures();
    shownBehindAPage();
}

}  // namespace luca_tests
