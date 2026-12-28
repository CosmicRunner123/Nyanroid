// The pictures LITBUS_WIN32.exe draws itself, numbers 199 to 225: the classes cLBG, cLBG2 and cLBG3 with its table 0x9c4d70, as the
// task cLb fills it when the game starts (0x5d6d50). Addresses are LITBUS_WIN32.exe's.

#include <algorithm>
#include <array>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/own_pictures.hpp"
#include "nyan/luca/texture_store.hpp"

namespace nyan::luca {

namespace {

constexpr int kMazePicture = 26012;           // 0x659c: all of the maze's walls
constexpr int kEyes = 6073, kCells = 6076;    // variables: where the player is (x, y, direction); the states of the 260 cells
constexpr int kCellCount = 260;
// Which of the 17 parts make up which picture, in their order from back to front, -1 = no more. 0x5db9c0.
constexpr std::array<std::array<int8_t, 10>, 17> kPartsOf{{
    {0, 2, 5, 7, 8, -1, -1, -1, -1, -1},
    {0, 2, 4, 5, 8, -1, -1, -1, -1, -1},
    {0, 2, 5, 6, 7, -1, -1, -1, -1, -1},
    {0, 2, 3, -1, -1, -1, -1, -1, -1, -1},
    {0, 1, 2, 7, 8, 9, 10, 11, 12, -1},
    {0, 1, 2, 4, 8, 9, 10, 11, 12, -1},
    {0, 1, 2, 6, 7, 9, 10, 11, 12, -1},
    {0, 1, 2, 4, 6, 9, 10, 11, 12, -1},
    {0, 2, 7, 8, 9, 10, 13, -1, -1, -1},
    {0, 2, 4, 8, 9, 10, 13, -1, -1, -1},
    {0, 2, 6, 7, 9, 10, 13, -1, -1, -1},
    {0, 2, 4, 6, 9, 10, 13, -1, -1, -1},
    {0, 1, 2, -1, -1, -1, -1, -1, -1, -1},
    {0, 2, 14, -1, -1, -1, -1, -1, -1, -1},
    {0, 1, 2, 15, -1, -1, -1, -1, -1, -1},
    {0, 2, 14, 15, -1, -1, -1, -1, -1, -1},
    {0, 1, 2, 16, -1, -1, -1, -1, -1, -1},
}};

struct Part {
    int picture;
    std::array<int, 4> cut, place;  // x, y, width, height
};

// A place of the maze from its parts, in a render of 960 x 544 that is drawn as large as the screen (cLBG).
class PartsPicture final : public OwnPicture {
public:
    PartsPicture(Services& services, std::vector<Part> parts) : OwnPicture(services, 960, 544), services_(services), parts_(std::move(parts)) {}

    // The exe draws it anew in every frame, always the same.
    void prepare() override {
        if (render.filled()) return;
        render.begin();
        for (const Part& part : parts_) {
            Image image(services_);
            if (!image.open(part.picture, true)) continue;
            const std::array<float, 4> cut{static_cast<float>(part.cut[0]), static_cast<float>(part.cut[1]), static_cast<float>(part.cut[2]), static_cast<float>(part.cut[3])};
            image.setSource(cut[0], cut[1], cut[2], cut[3]);
            image.place[0].put(static_cast<float>(part.place[0]), static_cast<float>(part.place[1]));
            image.width = static_cast<float>(part.place[2]), image.height = static_cast<float>(part.place[3]);
            image.show();
            image.alpha.putAlpha(255, services_.motionRules);
            image.draw(0xff);
        }
        render.end();
    }

private:
    Services& services_;
    std::vector<Part> parts_;
};

}  // namespace

struct LittleBustersPictures::Impl {
    LittleBustersPictures& all;
    Services& services;
    std::function<int(int)> variable;
    std::vector<int32_t> ids;  // of those that are put together
    std::vector<Part> parts;
    MazeView view;
    TextureRef walls;
    std::weak_ptr<OwnPicture> mazeNow;  // cLBG3 has one for all that show it

    // Pieces of a passage, or the room of the stairs (cLBG2). The exe draws them anew in every frame; all but 201 stay as they are.
    struct Passage final : OwnPicture {
        Passage(Impl& of, int id) : OwnPicture(of.services), impl(of), picture(id) {}
        void prepare() override {
            if (render.filled() && !(picture == 201 && impl.all.walk)) return;
            impl.all.draw(pictureScene(impl.view, picture, impl.all.walk ? impl.all.walk() : Walk{}), render);
        }
        Impl& impl;
        int picture;
    };

    // What the player sees of the maze: drawn again when he has moved or a cell has changed (cLBG3; picture 213 of cLBG2, too).
    struct Maze final : OwnPicture {
        explicit Maze(Impl& of) : OwnPicture(of.services), impl(of) {}
        void prepare() override {
            const auto& read = impl.variable;
            std::array<int, 3> eyesNow{read(kEyes), read(kEyes + 1), read(kEyes + 2)};
            std::array<uint8_t, kCellCount> cellsNow;
            for (int i = 0; i < kCellCount; ++i) cellsNow[static_cast<size_t>(i)] = static_cast<uint8_t>(read(kCells + i));
            if (render.filled() && eyesNow == eyes && cellsNow == cells) return;
            eyes = eyesNow;
            cells = cellsNow;
            impl.all.draw(impl.view.look(static_cast<float>(eyes[0]), static_cast<float>(eyes[1]), eyes[2], 0.0f), render);
        }
        Impl& impl;
        std::array<int, 3> eyes{-1, -1, -1};
        std::array<uint8_t, kCellCount> cells{};
    };
};

LittleBustersPictures::LittleBustersPictures(Services& services, std::function<int(int)> variable) {
    if (!services.exe) fail("Luca System: the maze needs the game's exe");
    const std::function<int(int)> cell = [variable](int n) { return variable(kCells + n); };
    impl_ = std::make_unique<Impl>(Impl{*this, services, variable, readExeNumbers(*services.exe, little_busters::kMazePictures), {},
                                        MazeView(readMazeShapes(*services.exe), services.height, cell), {}, {}});
    for (const ExeRow& r : readExeTable(*services.exe, little_busters::kMazeParts)) {
        impl_->parts.push_back({r[0].number, {r[1].number, r[2].number, r[3].number, r[4].number}, {r[5].number, r[6].number, r[7].number, r[8].number}});
    }
}

LittleBustersPictures::~LittleBustersPictures() = default;

const MazeView& LittleBustersPictures::view() const { return impl_->view; }

namespace {
bool isPassage(int id) { return id == 201 || id == 203 || id == 207 || id == 212; }
bool isMaze(int id) { return id == 213 || id == 225; }
}  // namespace

bool LittleBustersPictures::has(int picture) const {
    return picture != 0 && (isPassage(picture) || isMaze(picture) || std::ranges::find(impl_->ids, picture) != impl_->ids.end());
}

std::vector<int> LittleBustersPictures::files(int picture) const {
    if (isPassage(picture) || isMaze(picture)) return {kMazePicture};
    std::vector<int> files;
    for (const Part& part : impl_->parts) files.push_back(part.picture);
    return files;
}

std::shared_ptr<OwnPicture> LittleBustersPictures::make(int picture) {
    if (isPassage(picture)) return std::make_shared<Impl::Passage>(*impl_, picture);
    if (picture == 213) return std::make_shared<Impl::Maze>(*impl_);
    if (picture == 225) {
        std::shared_ptr<OwnPicture> maze = impl_->mazeNow.lock();
        if (!maze) impl_->mazeNow = maze = std::make_shared<Impl::Maze>(*impl_);
        return maze;
    }
    const auto row = std::ranges::find(impl_->ids, picture);
    if (row == impl_->ids.end()) return nullptr;
    std::vector<Part> parts;
    for (const int8_t number : kPartsOf[static_cast<size_t>(row - impl_->ids.begin())])
        if (number >= 0) parts.push_back(impl_->parts[static_cast<size_t>(number)]);
    return std::make_shared<PartsPicture>(impl_->services, std::move(parts));
}

MazeView::Scene LittleBustersPictures::pictureScene(const MazeView& view, int picture, const Walk& at) {
    switch (picture) {
    case 201: {
        std::vector<MazeView::Piece> pieces{{at.x, at.y, 9}};
        for (int i = 1; i <= 6; ++i) pieces.push_back({at.x - static_cast<float>(i), at.y, 5});
        pieces.push_back({at.x, at.y - 1.0f, 10});
        pieces.push_back({at.x, at.y - 2.0f, 10});
        return view.turnedPassage(pieces, at.degrees);
    }
    case 203: return view.passage({{0, 0, 10}, {0, 1, 10}, {0, 2, 10}, {0, 3, 15}, {1, 3, 5}, {-1, 3, 5}, {0, 4, 10}});
    case 207: return view.passage({{0, 0, 10}, {0, 1, 26}});
    default: return view.room();
    }
}

void LittleBustersPictures::draw(const MazeView::Scene& scene, RenderPicture& into) {
    Services& services = impl_->services;
    if (!impl_->walls) services.textures->openNow(impl_->walls, kMazePicture);
    into.setDepth(static_cast<int>(Depth::Less));
    into.begin();
    if (!scene.quads.empty() && impl_->walls) {
        Canvas& canvas = *services.canvas;
        canvas.selectMap(impl_->walls.texture(), scene.light);
        const uint32_t from = canvas.allocate(scene.quads.size() * sizeof(MapVertex));
        for (size_t i = 0; i < scene.quads.size(); ++i) canvas.put(from + static_cast<uint32_t>(i * sizeof(MapVertex)), scene.quads[i]);
        canvas.drawQuads(from, static_cast<int>(scene.quads.size() / 4));
    }
    into.end();
}

}  // namespace nyan::luca
