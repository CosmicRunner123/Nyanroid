#pragma once

#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "nyan/luca/draw.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/render_picture.hpp"
#include "nyan/luca/services.hpp"

namespace nyan::luca {

// Pictures that the exe draws itself: their numbers have no file. LITBUS_WIN32.exe has a table of drawers by number
// (0x9c4d70, class cCustomImage); the later exes have the table, too (Kanon.exe 0x1405b3c30), and nothing ever writes it.
class OwnPicture {
public:
    explicit OwnPicture(Services& services, int width = 0, int height = 0) : render(services, width, height) {}
    virtual ~OwnPicture() = default;
    // Before the picture that shows it is drawn: draws into `render` what is not in it yet. Slot 9.
    virtual void prepare() = 0;

    RenderPicture render;
};

class OwnPictures {
public:
    virtual ~OwnPictures() = default;
    virtual bool has(int picture) const = 0;
    // The files it is made of. Slots 7, 13 and 15.
    virtual std::vector<int> files(int picture) const = 0;
    // Slot 8. An Image that is copied shares it with the first one (slot 12).
    virtual std::shared_ptr<OwnPicture> make(int picture) = 0;
};

// ---- The maze of LITBUS_WIN32.exe ------------------------------------------------------------------------------------
//
// 20 x 20 cells of 100 units, seen from 35 units behind the eye's place. What stands in the way (walls, doors, stairs) are
// rectangles that the exe keeps as tables of numbers; they are read from the player's own exe.
struct MazeShapes {
    using Quad = std::array<MapVertex, 4>;  // counter-clockwise: 0, 1, 2, 3; drawn as 0, 3, 1, 2
    Quad floor{}, ceiling{};                      // 0x88f0b8, 0x88f148
    std::array<Quad, 4> doors{};                  // for each side that is open
    std::array<std::vector<Quad>, 16> walls;      // by the sides that are open, 0x76a2e0
    struct Side {
        std::vector<Quad> opening, wall;          // of the wide room around the stairs
    };
    std::array<Side, 4> sides;
    std::vector<std::pair<int, int>> order;       // four directions of sixteen dx, dy: the cells that are drawn first
    std::vector<int> cells;                       // where cell n lies, x + 20 y
};
// Throws nyan::Error if the exe is not the build whose tables are known.
MazeShapes readMazeShapes(const ExeImage& exe);

// The sides of a cell that are open: 1 to the west (x - 1), 2 to the south (y + 1), 4 to the east, 8 to the north.
class MazeView {
public:
    // `cell`: the state of cell n, of which the low byte counts: 1 it is part of the maze, 2 it has stairs, 4 they are to be seen, 16, 32,
    // 64, 128 its sides are closed (as above, west to north).
    MazeView(MazeShapes shapes, int height, std::function<int(int)> cell);

    struct Scene {
        MapLight light;
        std::vector<MapVertex> quads;  // four for each, as Canvas::drawQuads takes them
        bool drawn = false;            // else the picture stays empty
    };
    // The maze from the place x, y (cells and parts of them, between two while the player walks). `direction` 0 to 3 is north,
    // east, south and west; `turn` in radians is added to it. 0x5e2940.
    Scene look(float x, float y, int direction, float turn) const;
    // Some pieces of a passage, seen from 0, 0 to the north, after 0x5e24a0. `open` as above; with 16 the openings have doors.
    struct Piece {
        float x, y;
        int open;
    };
    Scene passage(const std::vector<Piece>& pieces) const;
    // The same turned by `degrees`, without the 35 units the eye stands back (picture 201, 0x5dc2a0).
    Scene turnedPassage(const std::vector<Piece>& pieces, float degrees) const;
    // The room of the stairs with all sides closed, 0x5e2700.
    Scene room() const;

    // Which cell lies there, -1 = none.
    int cellAt(int x, int y) const;
    // 0 outside of the map. 0x5d6260.
    int stateAt(int x, int y) const;
    // Which cell lies there, -1 = none.
    int cellAt(int x, int y) const { return x < 0 || y < 0 || x >= 20 || y >= 20 ? -1 : map_[static_cast<size_t>(x + y * 20)]; }

private:
    using Matrix = std::array<std::array<float, 4>, 4>;
    static Matrix product(const Matrix& a, const Matrix& b);
    static Matrix turned(float angle);
    Scene seen(const Matrix& view) const;
    int openSides(int x, int y, int state) const;
    void add(Scene& scene, const MazeShapes::Quad& quad, float x, float y) const;
    void addPiece(Scene& scene, float x, float y, int open) const;
    void addRoom(Scene& scene, float x, float y, int open) const;
    void addCell(Scene& scene, int cellX, int cellY, float x, float y, int direction, int turn) const;

    MazeShapes shapes_;
    std::function<int(int)> cell_;
    std::array<int, 400> map_{};  // 0xa65ab0
    Matrix projection_{};         // +0xb400
};

// The pictures 199 to 225 of LITBUS_WIN32.exe: the maze's places put together from parts (class cLBG), pieces of its passages (cLBG2)
// and what the player sees of it (cLBG3, picture 225, which LBBG shows).
class LittleBustersPictures final : public OwnPictures {
public:
    LittleBustersPictures(Services& services, std::function<int(int)> variable);
    ~LittleBustersPictures() override;

    bool has(int picture) const override;
    std::vector<int> files(int picture) const override;
    std::shared_ptr<OwnPicture> make(int picture) override;

    const MazeView& view() const;
    // Draws a scene into a render as large as the screen, with a depth buffer.
    void draw(const MazeView::Scene& scene, RenderPicture& into);

    // Picture 201 moves: where its nine pieces lie and how far the eye is turned, in degrees. The task of a fight sets it (its three
    // faders 0x1045af4, 0x1045a8c, 0x1045b5c); empty = all 0.
    struct Walk {
        float x = 0, y = 0, degrees = 0;
    };
    std::function<Walk()> walk;
    // What the pictures 201, 203, 207 and 212 show. 0x5dc2a0.
    static MazeView::Scene pictureScene(const MazeView& view, int picture, const Walk& at);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace nyan::luca
