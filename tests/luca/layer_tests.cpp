// The scene's layers (image_layer.cpp), SPLINE's paths, the list that draws pictures and layers in their order, and the script's
// records of them. Where numbers come from the exes' own functions, run in an interpreter on these requests, it says so; the
// rest are sums and offsets small enough to follow by hand. On random requests, for all four exes:
// private/tests/luca/layer_game_tests.cpp.

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

#include "check.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/image_list.hpp"
#include "nyan/luca/save_stream.hpp"
#include "nyan/luca/screen_records.hpp"
#include "nyan/luca/services.hpp"

namespace {

using namespace nyan;
using namespace nyan::luca;

// The exes' sines are off by a last bit now and then.
bool near(float a, double b) { return std::fabs(static_cast<double>(a) - b) <= 1e-6 * std::max(100.0, std::fabs(b)); }

struct Stage {
    Services services;
    std::unique_ptr<ImageWorld> world;

    explicit Stage(ImageRules rules = ImageRules::kanon(), MotionRules motion = MotionRules::kanon()) {
        services.width = 1280, services.height = 720;
        services.motionRules = motion;
        world = std::make_unique<ImageWorld>(services, rules);
        frame();
    }
    void frame() {
        MotionFrame& f = services.motion;
        f.firstStep = f.step = 1.0, f.time += 1.0, f.now += 50.0 / 3.0;
    }
};

// What a frame leaves of a layer: its place, alpha and scale, the region its pictures are cut to, and that region's second
// corner if it has any.
struct Seen {
    double x, y;
    int alpha;
    double scaleX, scaleY, clipX, clipY, clipW, clipH;
    int corners;
    double cornerX, cornerY;
    int moving;
};

// Kanon.exe's 0x1401413b0 and 0x14013eef0, CARTAGRA.exe's 0x14019d860 and 0x14019af70 on the requests in scene().
const Seen kKanon[] = {
    {-611.363953, -385.177368, 187, 1, 1, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-608.359985, -383.001007, 175, 1.08333337, 0.958333313, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-607.716736, -380.143127, 162, 1.16666663, 0.916666687, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-609.000977, -376.321503, 150, 1.25, 0.875, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-611.648254, -371.319519, 137, 1.33333337, 0.833333313, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-615.000977, -365.001007, 125, 1.41666663, 0.791666687, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-618.35376, -357.319519, 112, 1.5, 0.75, 0, 0, 1280, 720, 0, 0, 0, 1},
    {-621.000977, -348.321503, 100, 1.5, 0.75, -1902.50098, -529.071533, -1.5, -0.75, 1, -1904.00098, -529.071533, 1},
    {-622.285278, -338.143127, 100, 1.5, 0.75, -1709.69763, -661.671936, 472.608765, 132.597168, 1, -1237.08887, -624.244934, 1},
    {-621.642029, -327.001007, 100, 1.5, 0.75, -1473.93237, -777.227905, 911.587708, 256.072021, 1, -562.344666, -629.13147, 1},
    {-618.638062, -315.177368, 100, 1.5, 0.75, -1199.06091, -872.151794, 1281.71301, 360.189392, 1, 82.6520538, -545.619141, 1},
    {-620, -310, 100, 1.5, 0.75, 0, 0, 1280, 720, 0, 0, 0, 0},
};
const Seen kCartagra[] = {
    {-611.363953, -385.177368, 187, 1, 1, 0, 0, -551.364014, -295.177368, 0, 0, 0, 1},
    {-604.409546, -379.050598, 175, 1.08333337, 0.958333313, 0, 0, -592.74292, -277.800598, 1, -592.74292, -661.133911, 1},
    {-600.085571, -372.511932, 162, 1.16666663, 0.916666687, 0, 0, -636.752197, -260.011963, 1, -636.752197, -626.678589, 1},
    {-598.221619, -365.542175, 150, 1.25, 0.875, 0, 0, -683.22168, -241.792175, 1, -683.22168, -591.792175, 1},
    {-598.503296, -358.174561, 137, 1.33333337, 0.833333313, 0, 0, -731.83667, -223.174561, 1, -731.83667, -556.507874, 1},
    {-600.503479, -350.50354, 125, 1.41666663, 0.791666687, 0, 0, -782.170044, -204.25354, 1, -782.170044, -520.920227, 1},
    {-603.722595, -342.688324, 112, 1.5, 0.75, 0, 0, -833.722717, -185.188354, 1, -833.722717, -485.188324, 1},
    {-621.000977, -348.321503, 100, 1.5, 0.75, -1902.50098, -529.071533, -1.5, -0.75, 1, -1904.00098, -529.071533, 1},
    {-622.285278, -338.143127, 100, 1.5, 0.75, -1709.69763, -661.671936, 472.608765, 132.597168, 1, -1237.08887, -624.244934, 1},
    {-621.642029, -327.001007, 100, 1.5, 0.75, -1473.93237, -777.227905, 911.587708, 256.072021, 1, -562.344666, -629.13147, 1},
    {-618.638062, -315.177368, 100, 1.5, 0.75, -1199.06091, -872.151794, 1281.71301, 360.189392, 1, 82.6520538, -545.619141, 1},
    {-620, -310, 100, 1.5, 0.75, 39.813385, 10.8450813, 1553.31274, 436.869202, 1, 1593.1261, 575.118896, 0},
};

// Two DRAWs. The first one's scissor lasts no frame in Kanon.exe: a layer that was never asked for a moving scissor has one
// to nothing asked for (ImageLayer::noMove()).
void scene(const Seen (&expected)[12], ImageRules rules, MotionRules motion) {
    Stage s(rules, motion);
    const bool fromOne = rules.moveKindsFromOne;
    Layer layer(s.services);
    CHECK(!layer.moving());
    layer.asked.x = 30, layer.asked.y = -20, layer.asked.baseX = 640, layer.asked.baseY = 360;
    layer.asked.alphaNow = 200, layer.asked.alpha = 100, layer.asked.alphaFrames = 8;
    layer.asked.scissor = {100, 50, 600, 400};
    layer.askedMove[0] = {100.0f, 50.0f, 10.0f, static_cast<int16_t>(fromOne ? 3 : 2), 0.0f};
    layer.askZoom(6, 1.5f, 0.75f, 0, 640, 360, 0, 0, 1);
    layer.askArc(12, 0, 180, 40.0f, 20.0f, 0, 0);
    CHECK(layer.anythingAsked());
    layer.apply();
    CHECK_EQ(layer.alpha.value(), 200);
    CHECK_EQ(layer.scissor[2], fromOne ? 600 : 0);
    for (int i = 0; i < 12; ++i) {
        if (i > 0) s.frame();
        if (i == 7) {
            auto& to = layer.asked.rectMove;
            to.w = 1280.0f, to.h = 720.0f, to.frames = 4.0f, to.kind = to.sizeKind = fromOne ? 1 : 0;
            layer.asked.spinFrames = 40;
            layer.apply();
        }
        layer.prepare();
        const Seen& e = expected[i];
        CHECK(near(layer.x(), e.x));
        CHECK(near(layer.y(), e.y));
        CHECK_EQ(layer.alpha.value(), e.alpha);
        CHECK_EQ(layer.alphaNow(), e.alpha);
        CHECK(near(layer.scaleX, e.scaleX));
        CHECK(near(layer.scaleY, e.scaleY));
        CHECK(near(layer.clipX, e.clipX));
        CHECK(near(layer.clipY, e.clipY));
        CHECK(near(layer.clipW, e.clipW));
        CHECK(near(layer.clipH, e.clipH));
        CHECK_EQ(layer.cornersUsed, e.corners != 0);
        if (layer.cornersUsed) CHECK(near(layer.corners[3], e.cornerX) && near(layer.corners[4], e.cornerY));
        CHECK_EQ(layer.moving(), e.moving != 0);
    }
}

// What a picture gets of its layer (Kanon.exe 0x14013fb00).
void clips() {
    Stage s;
    Layer layer(s.services);
    Image image(s.services);
    layer.homeX = layer.homeY = 0.0f;  // as the screen does it
    layer.reset();
    layer.apply();
    layer.prepare();
    CHECK_EQ(layer.giveTo(image), 255);
    CHECK(!image.clipFromLayer);  // as large as the screen: nothing to cut
    layer.asked.scissor = {100, 50, 600, 400}, layer.asked.alphaNow = 40;
    layer.apply();
    s.frame(), layer.prepare();
    CHECK_EQ(layer.giveTo(image), 40);
    CHECK_EQ(image.params.clipKind, 0);
    CHECK((image.params.clip == decltype(image.params.clip){100, 50, 600, 400}));
    CHECK(image.clipFromLayer);
    // Moved with the layer it hangs over the screen's edges, and what is beyond them is cut off. Scaled it has four corners.
    layer.asked.x = -640, layer.asked.y = -360;
    layer.apply();
    s.frame(), layer.prepare(), layer.giveTo(image);
    CHECK((image.params.clip == decltype(image.params.clip){0, 0, 60, 90}));  // 100 - 640 + 600, 50 - 360 + 400
    layer.askZoom(0, 2.0f, 2.0f, 0, 0, 0, 0, 0, 1);
    layer.apply();
    s.frame(), layer.prepare(), layer.giveTo(image);
    CHECK_EQ(image.params.clipKind, 11);
    CHECK_EQ(image.params.clipTriangles.size(), size_t{4});
    // Gone again: the picture forgets what it had from the layer.
    layer.reset();
    layer.prepare(), layer.giveTo(image);
    CHECK_EQ(image.params.clipKind, 0);
    CHECK(!image.clipFromLayer && image.params.clipTriangles.empty());

    // SHAKE goes by both ways of adding up; without the shakes only where the rule says so.
    for (const bool last : {false, true}) {
        s.world->rules.layerShakesLast = last;
        layer.shake[0].x = 4.0f, layer.baseX = 1.0f;
        CHECK_EQ(layer.x(true), 3.0f);
        CHECK_EQ(layer.x(false), last ? -1.0f : 3.0f);
    }
}

// Kanon.exe 0x140123a20 and 0x140159fa0, run on this list; it ends at a time of 0.
void splines() {
    const std::vector<SplineEntry> list = {{5, 100, 20}, {4, 160, -40}, {6, 30, 90}, {0, 0, 0}, {9, 9, 9}};
    struct Way {
        int loop;
        std::array<std::array<double, 2>, 18> at;
    };
    static const Way kWays[] = {
        {0, {{{60.3555527, 65.3511124}, {81.0666656, 72.0533295}, {101.599998, 78.0800018}, {121.422218, 81.4044418}, {140, 80}, {160.6875, 66.8125},
              {182.388885, 44.2777786}, {197.895828, 24.6041718}, {200, 20}, {182.422836, 34.1820984}, {150.197525, 58.9382744}, {113.083328, 88.5833359},
              {80.8395004, 117.432106}, {63.2253113, 139.799393}, {70, 150}, {70, 150}, {70, 150}, {70, 150}}}},
        {1, {{{3.07555485, 7.27111101}, {21.6266632, 14.2133331}, {48.6399994, 19.5200005}, {77.1022186, 21.8844452}, {100, 20}, {120.6875, 6.8125},
              {142.388885, -15.7222214}, {157.895828, -35.3958282}, {160, -40}, {146.26683, -26.2668343}, {122.498314, -2.4983139}, {93.8409042, 26.1590958},
              {65.4410706, 54.5589294}, {42.4452667, 77.5547333}, {30, 90}, {31.4779797, 88.5220184}, {43.7793961, 76.2206039}, {62.3418198, 57.6581802}}}},
        {-1, {{{33.0755539, 97.2711105}, {51.6266632, 104.213333}, {78.6399994, 109.520004}, {107.102219, 111.884445}, {130, 110}, {150.6875, 96.8125},
               {172.388885, 74.2777786}, {187.895828, 54.6041718}, {190, 50}, {176.26683, 63.7331657}, {152.498322, 87.5016861}, {123.840904, 116.159096},
               {95.4410706, 144.558929}, {72.4452667, 167.554733}, {60, 180}, {61.4779816, 178.522018}, {73.7793961, 166.220612}, {92.3418198, 147.658173}}}},
    };
    MotionFrame frame;
    frame.step = 1.0;
    for (const Way& way : kWays) {
        SplinePath path;
        CHECK(!path.step(frame));
        path.set(list, way.loop, 40.0f, 60.0f, {});
        for (const auto& [x, y] : way.at) {
            CHECK(path.step(frame));
            CHECK(near(path.x, x));
            CHECK(near(path.y, y));
        }
        CHECK_EQ(path.state, way.loop == 0 ? SplinePath::Ended : SplinePath::Again);
    }
    // Skipping ends one that runs once; one whose numbers are meant for another size is stretched.
    SplinePath path;
    path.set({{5, 100, 20}, {5, 200, 30}}, 0, 0.0f, 0.0f, {1280, 720, 640, 360});
    frame.skipping = true;
    CHECK(path.step(frame));
    CHECK_EQ(path.x, 400.0f);
    CHECK_EQ(path.y, 60.0f);
}

// CUSTOMMOVE 5: (int)(cosf(((now - start) + 12) * pi / 12) * 127 + 128) (Kanon.exe 0x1402f8ae0).
void customMoves() {
    Stage s;
    Layer layer(s.services);
    CHECK_EQ(s.world->customMoves.size(), size_t{1});
    layer.setCustom(5, s.world->customMoves.at(5), 0, {}, true, false, false);
    layer.stepCustom();
    CHECK_EQ(layer.alpha2.value(), 1);  // cos(pi)
    for (int i = 0; i < 6; ++i) s.frame();
    layer.stepCustom();
    CHECK_EQ(layer.alpha2.value(), 128);  // cos(3 pi / 2)
    for (int i = 0; i < 6; ++i) s.frame();
    layer.stepCustom();
    CHECK_EQ(layer.alpha2.value(), 255);
    CHECK_EQ(layer.custom.id, 5);
    layer.endCustom();
    CHECK(!layer.custom.move);
    Stage own(imageRulesFor(LucaGame::Lunaria), MotionRules::lunaria());
    CHECK(own.world->customMoves.empty());
}

struct Listed final : DrawNode {
    Listed(std::vector<int>& to, int its) : drawn(to), number(its) {}
    void draw(bool, int) override { drawn.push_back(number); }
    std::vector<int>& drawn;
    int number;
};
// Writes down when it is drawn. It says that it shows nothing then, so that Image::draw stops there.
struct ListedImage final : Image {
    ListedImage(Services& services, std::vector<int>& to, int its) : Image(services), drawn(to), number(its) { state = 5, show(); }
    int stateNow() const override {
        if (asks++ == 0) return state;
        if (asks == 2) drawn.push_back(number);
        return -1;
    }
    std::vector<int>& drawn;
    int number;
    mutable int asks = 0;
};

// Kanon.exe 0x14013a590.
void lists() {
    Stage s;
    std::vector<int> order;
    std::array<std::unique_ptr<ListedImage>, 6> images;
    ImageList list(s.services);
    Layer* const layers = list.makeLayers();
    CHECK(layers != nullptr && list.makeLayers() == nullptr);
    CHECK_EQ(list.layerCount(), 32);
    CHECK_EQ(list.size(), size_t{32});  // each has a node, for its colour
    list.add(std::make_unique<Listed>(order, 100));
    for (int i = 0; i < 6; ++i) {
        images[static_cast<size_t>(i)] = std::make_unique<ListedImage>(s.services, order, i);
        list.link(*images[static_cast<size_t>(i)]);
    }
    CHECK(images[0]->layers == layers && images[0]->layerCount == 32);
    const auto drawn = [&] {
        order.clear();
        for (const auto& image : images) image->asks = 0;
        list.draw();
        return order;
    };
    // All alike: as they were added. A node without a picture counts as order 0 of group 0.
    CHECK((drawn() == std::vector<int>{100, 0, 1, 2, 3, 4, 5}));
    images[0]->order = 3, images[1]->order = -2, images[2]->group = 1, images[3]->above = 1, images[4]->order = 3;
    CHECK((drawn() == std::vector<int>{1, 100, 5, 0, 4, 3, 2}));
    CHECK_EQ(list.nodes().back()->key, int64_t{0x8000} << 12 | 6);                              // the seventh, order 0
    CHECK_EQ((*std::next(list.nodes().begin(), 35))->key, (int64_t{1} << 36) + (int64_t{0x8000} << 12) + 3);  // group 1
    // A layer's order stands for the group of its pictures.
    for (int i = 0; i < 6; ++i) images[static_cast<size_t>(i)]->layerIndex = static_cast<int16_t>(i % 2);
    layers[0].order = 2, layers[1].order = 1;
    CHECK((drawn() == std::vector<int>{100, 1, 5, 3, 2, 0, 4}));
    // Hidden with its layer.
    layers[1].visible = false;
    CHECK((drawn() == std::vector<int>{100, 2, 0, 4}));
    layers[1].visible = true, layers[1].hiddenWithCg = true;
    CHECK_EQ(drawn().size(), size_t{7});
    s.world->lookingAtCg = true;
    CHECK_EQ(drawn().size(), size_t{4});

    // Pointers to a picture of the list turn empty with it.
    Image& own = list.add();
    PicturePointer<> kept = list.track(own), again = list.track(own);
    CHECK(kept.get() == &own && again.get() == &own);
    list.remove(own);
    CHECK(!kept && !again);
    PicturePointer<> last = list.track(list.add());
    list.unlink();
    CHECK(!last);
    CHECK_EQ(list.size(), size_t{0});
}

uint32_t number(const Bytes& b, size_t at, size_t size) {
    uint32_t v = 0;
    for (size_t i = 0; i < size; ++i) v |= static_cast<uint32_t>(b[at + i]) << (8 * i);
    return v;
}

void records() {
    // Where each exe's reset (Kanon.exe 0x140181510, CARTAGRA.exe 0x1401e1ce0, LUNARiA.exe 0x14017d5a0) and state writer have them.
    const RecordForm k = RecordForm::kanon(), c = RecordForm::cartagra(), l = RecordForm::lunaria(), p = RecordForm::summerPockets();
    PictureRecord r;
    r.picture = 0x1234, r.order = -5, r.custom = {7, 0x11223344}, r.alpha = 9, r.layer = 3, r.sepia = 0x55;
    r.source = {1.0f, 2.0f, 30.0f, 40.0f}, r.scissor = {1, 2, 3, 4}, r.flip = 3, r.blend = 2, r.maskGroup = 4, r.centreMode = 2;
    r.scaleCentreX = 77, r.scrolls = false, r.curve = 6, r.shaken = 1;
    r.motion[1].kind = 0x27, r.motion[1].x = 1.0f;
    struct Offsets {
        const RecordForm* form;
        size_t size, custom, order, source, alpha, sepia, scissor, look, flags;
    };
    for (const Offsets& o : {Offsets{&k, 0x88, 0x54, 0x5c, 0, 0x76, 0x79, 0x7a, 0x82, 0x84}, Offsets{&c, 0x98, 0x54, 0x60, 0x64, 0x86, 0x89, 0x8a, 0x92, 0x94},
                             Offsets{&l, 0xa8, 0x58, 0x6c, 0x70, 0x92, 0x95, 0x96, 0x9e, 0xa0}, Offsets{&p, 0x9c, 0x54, 0x60, 0x64, 0x86, 0x89, 0x8a, 0x96, 0x98}}) {
        const Bytes b = r.save(*o.form);
        CHECK_EQ(b.size(), o.size);
        CHECK_EQ(number(b, 0x20, 2), 0x27u);
        CHECK_EQ(number(b, 0x24, 4), 0x3f800000u);
        CHECK_EQ(number(b, 0x4c, 2), 0x1234u);
        CHECK_EQ(number(b, o.custom, 2), 7u);
        CHECK_EQ(number(b, o.custom + (o.form->wideCustomMoves ? 8 : 4), 4), 0x11223344u);
        CHECK_EQ(number(b, o.order, 2), 0xfffbu);
        if (o.source != 0) CHECK_EQ(number(b, o.source + 4, 4), 0x40000000u);
        else CHECK_EQ(number(b, 0x60, 2), 40u);
        CHECK_EQ(number(b, o.alpha, 1), 9u);
        CHECK_EQ(number(b, o.sepia, 1), 0x55u);
        CHECK_EQ(number(b, o.scissor + 6, 2), 4u);
        CHECK_EQ(number(b, o.look, 1), 0x43u);
        CHECK_EQ(number(b, o.look + 1, 1), 0x24u);
        CHECK_EQ(number(b, o.flags, 1), o.form == &p ? 8u : 2u);
        CHECK_EQ(number(b, o.flags + 1, 1), 6u);
        PictureRecord back;
        back.load(b, *o.form);
        CHECK(back.save(*o.form) == b);
        CHECK_EQ(back.order, -5);
        CHECK_EQ(back.source[1], o.source != 0 ? 2.0f : 0.0f);
        CHECK_EQ(back.scaleCentreX, o.form->keepsScaleCentre ? 77 : 0);
        CHECK(back.shown && !back.scrolls);
        // A shorter one leaves the rest.
        PictureRecord part;
        part.load(ByteSpan(b).first(0x4e), *o.form);
        CHECK_EQ(part.picture, 0x1234);
        CHECK_EQ(part.alpha, 255);
    }

    // Until the DRAW, and what CUSTOMMOVE writes: for slot 1 beside its place (exe slip).
    PictureRecord n;
    n.newScaleX = 2.0f, n.newAlpha = 60, n.newCentreX = 12.7f;
    n.commit(k);
    CHECK_EQ(n.scaleX, 2.0f);
    CHECK_EQ(n.scaleY, 1.0f);
    CHECK_EQ(n.alpha, 60);
    CHECK_EQ(n.scaleCentreX, 0);
    n.newCentreX = 12.7f;
    n.commit(c);
    CHECK_EQ(n.scaleCentreX, 12);
    n.custom.data = 5, n.setCustomMove(0, 3, k);
    CHECK_EQ(n.custom.id, 3);
    n.setCustomMove(0, 0, k);
    CHECK(n.custom.id == 0 && n.custom.data == 5);
    n.setCustomMove(0, 3, c), n.setCustomMove(0, 0, c);
    CHECK_EQ(n.custom.data, uint64_t{0});
    n.setCustomMove(1, 9, k);
    CHECK_EQ(n.order, 9);

    LayerRecord layer;
    layer.homeX = 640, layer.homeY = 360, layer.sepia = 1;
    layer.reset();
    CHECK(layer.used && layer.x == 640 && layer.baseY == 360 && layer.sepia == 0);
    layer.reset(true);
    CHECK(!layer.used);
    layer.alpha = 0x77, layer.negative = true, layer.shaken = 2;
    const Bytes b = layer.save(k), w = layer.save(l);
    CHECK_EQ(b.size(), size_t{0x60});
    CHECK_EQ(w.size(), size_t{0x68});
    CHECK_EQ(number(b, 0x32, 2), 0x77u);
    CHECK_EQ(number(b, 0x58, 1), 0x30u);
    CHECK_EQ(number(b, 0x5f, 1), 2u);
    CHECK_EQ(number(w, 0x60, 1), 0x30u);
    CHECK_EQ(number(w, 0x67, 1), 2u);

    // A state: eight layers at the most, all pictures that show something.
    ScreenRecords screen(k);
    for (size_t i = 0; i < 20; i += 2) screen.layers[i].used = true, screen.layers[i].alpha = static_cast<int16_t>(i);
    screen.picture(3, 9).picture = 5, screen.picture(8, 0).picture = 6;
    CHECK(luca_tests::throws([&] { screen.picture(9, 0); }));
    SaveWriter out;
    screen.write(out);
    CHECK_EQ(out.size(), size_t{2 + 8 * 0x61 + 2 + 2 * 0x8a});
    CHECK_EQ(out.data()[0], 8);
    CHECK_EQ(out.data()[1], 0x60);
    CHECK_EQ(out.data()[2 + 0x61], 2);  // the second layer's number
    ScreenRecords back(k);
    back.picture(0, 0).picture = 1;
    SaveReader in(out.data());
    back.read(in);
    CHECK(in.atEnd() && !in.overran());
    CHECK(back.layers[14].used && !back.layers[16].used && back.layers[14].alpha == 14);
    CHECK(back.picture(3, 9).picture == 5 && back.picture(8, 0).picture == 6 && back.picture(0, 0).picture == 0);
    CHECK_EQ(back.picture(3, 9).group, 3);
    SaveReader over(out.data());
    ScreenRecords::skip(over);
    CHECK(over.atEnd());
}

// A script's place with no size set for its numbers (30001 and 30002 at 0): the exes' cvttss2si of 0/0 and of x/0, the same on
// every processor. A whole number stays as it is.
void placesWithoutASize() {
    Stage stage;
    ImageWorld& world = *stage.world;
    CHECK(world.toScreenX(640.0f) == 640);
    world.scriptWidth = world.scriptHeight = 0;
    CHECK(world.toScreenX(0.0f) == INT32_MIN);
    CHECK(world.toScreenY(5.0f) == INT32_MIN);
    CHECK(world.toScreenX(5) == 5);
}

}  // namespace

namespace luca_tests {

void layerTests() {
    scene(kKanon, ImageRules::kanon(), MotionRules::kanon());
    scene(kCartagra, ImageRules::cartagra(), MotionRules::cartagra());
    clips();
    splines();
    customMoves();
    lists();
    records();
    placesWithoutASize();
}

}  // namespace luca_tests
