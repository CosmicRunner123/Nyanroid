// Pictures without a file, which the exe draws itself: an image that shows one, and the maze of LITBUS_WIN32.exe, here made of
// shapes that tell where they come from. That the maze's corners are the exe's own is checked by
// private/tests/luca/litbus_maze_exe.cpp.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

#include "check.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/picture_effects.hpp"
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

struct MadePicture final : OwnPicture {
    explicit MadePicture(Services& services) : OwnPicture(services, 320, 180) {}
    void prepare() override {
        ++prepared;
        render.begin();
        render.end();
    }
    int prepared = 0;
};

struct MadePictures final : OwnPictures {
    explicit MadePictures(Services& s) : services(s) {}
    bool has(int picture) const override { return picture == 50; }
    std::vector<int> files(int) const override { return {}; }
    std::shared_ptr<OwnPicture> make(int) override {
        last = std::make_shared<MadePicture>(services);
        return last;
    }
    Services& services;
    std::shared_ptr<MadePicture> last;
};

void anImageShowsOne() {
    Host host;
    Canvas canvas(320, 180, drawRulesFor(LucaGame::LittleBusters));
    Services services;
    services.host = &host, services.canvas = &canvas, services.game = LucaGame::LittleBusters;
    services.width = 320, services.height = 180;
    services.motion.time = 10.0, services.motion.now = 160.0, services.motion.step = services.motion.firstStep = 1.0;
    services.motionRules = MotionRules::littleBusters();
    TextureStore store(services, TextureRules{}, VideoDecoderMaker{}, false);
    services.textures = &store;
    ImageWorld world(services, imageRulesFor(LucaGame::LittleBusters));
    PictureEffects effects(services, effectRulesFor(LucaGame::LittleBusters));
    world.effects = &effects;
    MadePictures made(services);
    world.ownPictures = &made;

    Image image(services);
    CHECK(image.open(50, true));
    CHECK(made.last && image.own == made.last);
    CHECK_EQ(image.ownWidth, 320);
    CHECK_EQ(image.ownHeight, 180);
    image.show();
    image.update();
    image.prepareDraw();
    CHECK_EQ(made.last->prepared, 1);
    canvas.beginPass(nullptr);
    image.draw(255);
    canvas.endPass();
    int draws = 0;
    for (const DrawPass& pass : canvas.takePasses())
        for (const DrawCommand& c : pass.commands)
            if (c.kind == DrawCommand::Kind::Draw) {
                ++draws;
                CHECK_EQ(c.texture[0], made.last->render.target().texture.id);
            }
    CHECK_EQ(draws, 1);

    // A copy shows the same one; it lives until the last of them has gone.
    Image copy(services);
    copy.copyFrom(image);
    CHECK(copy.own == image.own);
    const std::weak_ptr<MadePicture> alive = made.last;
    made.last.reset();
    image.letGo(false);
    CHECK(!image.own && !alive.expired());
    copy.letGo(false);
    CHECK(alive.expired());
}

// Every shape is a point: its u says which shape it is.
MazeShapes madeShapes() {
    const auto shape = [](float name) {
        MazeShapes::Quad quad{};
        for (MapVertex& v : quad) v.u = name, v.color = 0xffffffffu, v.normalZ = 1.0f;
        return quad;
    };
    MazeShapes s;
    s.floor = shape(1), s.ceiling = shape(2);
    for (size_t i = 0; i < 4; ++i) {
        s.doors[i] = shape(10.0f + static_cast<float>(i));
        s.sides[i].opening = {shape(20.0f + static_cast<float>(i))};
        s.sides[i].wall = {shape(30.0f + static_cast<float>(i))};
    }
    for (size_t i = 0; i < 16; ++i) s.walls[i] = {shape(100.0f + static_cast<float>(i))};
    for (int direction = 0; direction < 4; ++direction)
        for (int i = 0; i < 16; ++i) s.order.emplace_back(0, 0);
    s.cells = {5 + 20 * 5, 6 + 20 * 5, 6 + 20 * 4};  // two side by side, the third to the north of the second
    return s;
}

std::set<int> shapesIn(const MazeView::Scene& scene) {
    std::set<int> names;
    for (const MapVertex& v : scene.quads) names.insert(static_cast<int>(v.u));
    return names;
}

void theMaze() {
    std::vector<int> cells{1, 1, 1};
    const MazeView view(madeShapes(), 180, [&](int n) { return cells[static_cast<size_t>(n)]; });
    CHECK_EQ(view.stateAt(5, 5), 1);
    CHECK_EQ(view.stateAt(5, 4), 0);
    CHECK_EQ(view.stateAt(-1, 5), 0);
    CHECK_EQ(view.stateAt(20, 5), 0);

    // From the second cell to the west: the first is open to the east (4), its own to the west and the north (1 + 8), and the third
    // to the south (2).
    MazeView::Scene scene = view.look(6, 5, 3, 0);
    CHECK(scene.drawn);
    CHECK(shapesIn(scene).count(104) && shapesIn(scene).count(109));
    // A closed side shuts the way from that cell only.
    cells[1] = 1 | 16;
    CHECK(shapesIn(view.look(6, 5, 3, 0)).count(108));
    CHECK(shapesIn(view.look(6, 5, 3, 0)).count(104));
    // What is not part of the maze yet is neither drawn nor open.
    cells = {0, 1, 1};
    CHECK(!shapesIn(view.look(6, 5, 3, 0)).count(104));

    // Pieces: floor, ceiling and the walls; with 16 a door for each open side.
    scene = view.passage({{0, 0, 10}, {2, 3, 16 + 5}});
    CHECK_EQ(scene.quads.size(), size_t(4 * (3 + 3 + 2)));
    CHECK((shapesIn(scene) == std::set<int>{1, 2, 10, 12, 105, 110}));
    CHECK_EQ(scene.quads.back().x, 200.0f);
    CHECK_EQ(scene.quads.back().z, 300.0f);
    // The room: 7 by 8 floors and ceilings.
    CHECK_EQ(view.room().quads.size(), size_t(4 * 2 * 7 * 8));

    // What lies straight ahead is in the middle, and lower than half by the 100 units (of 180) the picture is lifted by.
    scene = view.passage({});
    const auto row = [&](size_t i, float x, float y, float z) {
        const auto& m = scene.light.clip;
        return m[4 * i] * x + m[4 * i + 1] * y + m[4 * i + 2] * z + m[4 * i + 3];
    };
    CHECK(std::fabs(row(0, 0, 0, 300)) < 1e-3f && std::fabs(row(3, 0, 0, 300)) > 1.0f);
}

}  // namespace

namespace luca_tests {

void ownPicturesTests() {
    anImageShowsOne();
    theMaze();
}

}  // namespace luca_tests
