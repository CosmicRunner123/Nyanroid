// The maze of LITBUS_WIN32.exe as the player sees it: 0x5e2940 with what it calls. Which rectangles stand where, and the matrices, in
// the exe's order of sums and products. Addresses are LITBUS_WIN32.exe's.
//
// Compile with -ffp-contract=off, as image_motion.cpp.

#include <array>
#include <cstdint>

#include "nyan/common/error.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/own_pictures.hpp"

namespace nyan::luca {

namespace {

constexpr int kSide = 20;
constexpr float kPi = 3.14159274f;
constexpr float kCell = 100.0f;

// DirectXMath's XMScalarSinCos, 0x4eca60.
void sineAndCosine(float angle, float& sine, float& cosine) {
    float turns = angle * 0.159154937f;
    turns = angle < 0.0f ? turns - 0.5f : turns + 0.5f;
    float x = angle - static_cast<float>(static_cast<int>(turns)) * 6.28318548f;
    float sign = 1.0f;
    if (x > 1.57079637f) x = kPi - x, sign = -1.0f;
    else if (x < -1.57079637f) x = -kPi - x, sign = -1.0f;
    const float q = x * x;
    sine = (((((2.7525562e-06f - q * 2.3889859e-08f) * q - 0.00019840874f) * q + 0.0083333310f) * q - 0.16666667f) * q + 1.0f) * x;
    cosine = (((((2.4760495e-05f - q * 2.6051615e-07f) * q - 0.0013888378f) * q + 0.041666638f) * q - 0.5f) * q + 1.0f) * sign;
}

constexpr std::array<std::array<float, 4>, 4> kMirrored{{{-1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
constexpr std::array<std::array<float, 4>, 4> kStepBack{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 35, 1}}};

MazeShapes::Quad quadAt(const ExeImage& exe, uint64_t address) {
    MazeShapes::Quad quad;
    const std::vector<ExeRow> rows = readExeTable(exe, {address, "fffifffff", 4});
    for (size_t i = 0; i < 4; ++i) {
        const ExeRow& r = rows[i];
        // The colour in the table is not looked at.
        quad[i] = {r[4].real, r[5].real, 0xffffffffu, r[0].real, r[1].real, r[2].real, r[6].real, r[7].real, r[8].real};
    }
    return quad;
}

// Up to a rectangle whose first number is -999.
std::vector<MazeShapes::Quad> quadsAt(const ExeImage& exe, uint64_t address) {
    std::vector<MazeShapes::Quad> quads;
    if (address == 0) return quads;
    for (; exe.f32(address) != -999.0f; address += 144) {
        if (quads.size() > 64) fail("Luca System: the maze's tables have no end");
        quads.push_back(quadAt(exe, address));
    }
    return quads;
}

}  // namespace

MazeShapes readMazeShapes(const ExeImage& exe) {
    namespace lb = little_busters;
    if (const LucaExe build = identifyExe(exe); build.game != LucaGame::LittleBusters || !build.knownBuild)
        fail("Luca System: the maze can't be read from this build of the exe");
    MazeShapes s;
    s.floor = quadAt(exe, lb::kMazeFloor);
    s.ceiling = quadAt(exe, lb::kMazeCeiling);
    for (size_t i = 0; i < 4; ++i) {
        s.doors[i] = quadAt(exe, lb::kMazeDoors[i]);
        s.sides[i] = {quadsAt(exe, lb::kMazeRoomOpenings[i]), quadsAt(exe, lb::kMazeRoomWalls[i])};
    }
    const std::vector<int32_t> walls = readExeNumbers(exe, lb::kMazeWalls);
    for (size_t i = 0; i < s.walls.size(); ++i) s.walls[i] = quadsAt(exe, static_cast<uint32_t>(walls[i]));
    for (const ExeRow& row : readExeTable(exe, lb::kMazeOrder)) s.order.emplace_back(row[0].number, row[1].number);
    s.cells = readExeNumbers(exe, lb::kMazeCells);
    return s;
}

// The cells: the constructor of cLb, 0x5d6a00. The projection: 0x5e2310, which lifts the picture by 100 units of the screen.
MazeView::MazeView(MazeShapes shapes, int height, std::function<int(int)> cell) : shapes_(std::move(shapes)), cell_(std::move(cell)) {
    map_.fill(-1);
    for (size_t n = 0; n < shapes_.cells.size(); ++n) {
        const int at = shapes_.cells[n];
        if (at >= 0 && at < static_cast<int>(map_.size())) map_[static_cast<size_t>(at)] = static_cast<int>(n);
    }
    if (shapes_.order.size() < 64) shapes_.order.resize(64, {kSide, kSide});
    float sine = 0, cosine = 0;
    sineAndCosine(0.654498518f, sine, cosine);
    const float tall = cosine / sine;
    const Matrix lens{{{tall / 1.16666663f, 0, 0, 0}, {0, tall, 0, 0}, {0, 0, 1.00007999f, 1}, {0, 0, -0.800064027f, 0}}};
    const Matrix lift{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 100.0f / static_cast<float>(height), 0, 1}}};
    projection_ = product(lens, lift);
}

// 0x4ec8d0.
MazeView::Matrix MazeView::product(const Matrix& a, const Matrix& b) {
    Matrix out;
    for (size_t i = 0; i < 4; ++i)
        for (size_t k = 0; k < 4; ++k) out[i][k] = (a[i][2] * b[2][k] + a[i][0] * b[0][k]) + (a[i][3] * b[3][k] + a[i][1] * b[1][k]);
    return out;
}

// About the upright axis, 0x5dcd90.
MazeView::Matrix MazeView::turned(float angle) {
    float sine = 0, cosine = 0;
    sineAndCosine(angle, sine, cosine);
    return {{{cosine, 0, -sine, 0}, {0, 1, 0, 0}, {sine, 0, cosine, 0}, {0, 0, 0, 1}}};
}

MazeView::Scene MazeView::seen(const Matrix& view) const {
    Scene scene;
    const Matrix clip = product(view, projection_);
    for (size_t i = 0; i < 4; ++i)
        for (size_t k = 0; k < 4; ++k) scene.light.clip[4 * i + k] = clip[k][i], scene.light.world[4 * i + k] = view[k][i];
    scene.light.light = {0, 0, -1, 0};
    scene.drawn = true;
    return scene;
}

int MazeView::cellAt(int x, int y) const {
    return x < 0 || y < 0 || x >= kSide || y >= kSide ? -1 : map_[static_cast<size_t>(x + y * kSide)];
}

int MazeView::stateAt(int x, int y) const {
    const int n = cellAt(x, y);
    return n < 0 ? 0 : cell_(n) & 0xff;
}

int MazeView::openSides(int x, int y, int state) const {
    int open = 0;
    if (!(state & 0x80) && stateAt(x, y - 1) & 1) open += 8;
    if (!(state & 0x40) && stateAt(x + 1, y) & 1) open += 4;
    if (!(state & 0x20) && stateAt(x, y + 1) & 1) open += 2;
    if (!(state & 0x10) && stateAt(x - 1, y) & 1) open += 1;
    return open;
}

// 0x5e17f0.
void MazeView::add(Scene& scene, const MazeShapes::Quad& quad, float x, float y) const {
    x = x * kCell, y = y * kCell;
    for (const size_t i : {0, 3, 1, 2}) {
        MapVertex v = quad[i];
        v.x = v.x + x, v.z = v.z + y;
        scene.quads.push_back(v);
    }
}

// 0x5e1da0.
void MazeView::addPiece(Scene& scene, float x, float y, int open) const {
    add(scene, shapes_.floor, x, y);
    add(scene, shapes_.ceiling, x, y);
    for (const MazeShapes::Quad& quad : shapes_.walls[static_cast<size_t>(open & 15)]) add(scene, quad, x, y);
    if (!(open & 16)) return;
    for (size_t i = 0; i < 4; ++i)
        if (open >> i & 1) add(scene, shapes_.doors[i], x, y);
}

// The room around the stairs, seven cells wide. 0x5e19f0.
void MazeView::addRoom(Scene& scene, float x, float y, int open) const {
    for (int across = -3; across < 4; ++across) {
        for (int down = -3; down < 5; ++down) {
            add(scene, shapes_.floor, static_cast<float>(across) + x, static_cast<float>(down) + y);
            add(scene, shapes_.ceiling, static_cast<float>(across) + x, static_cast<float>(down) + y);
        }
    }
    for (size_t side = 0; side < 4; ++side) {
        if (!(open >> side & 1)) continue;
        for (const MazeShapes::Quad& quad : shapes_.sides[side].opening) add(scene, quad, x, y);
        for (int i = -3; i < 4; ++i) {
            if (i == 0) continue;
            for (const MazeShapes::Quad& quad : shapes_.sides[side].wall) {
                if (side % 2 == 0) add(scene, quad, x, static_cast<float>(i) + y);
                else add(scene, quad, static_cast<float>(i) + x, y);
            }
        }
    }
}

// 0x5e32b0. While the player turns, more to the sides is drawn.
void MazeView::addCell(Scene& scene, int cellX, int cellY, float x, float y, int direction, int turn) const {
    int west = -4, east = 4, north = -4, south = 4;
    const bool still = turn == 0;
    if ((direction == 0 || direction == 2) && still) west = -2, east = 2;
    if ((direction == 1 || direction == 3) && still) north = -2, south = 2;
    if (direction == 0) south = 1;
    if (direction == 1) west = -1;
    if (direction == 2) north = -1;
    if (direction == 3) east = 1;
    const int dx = static_cast<int>(static_cast<float>(cellX) - x), dy = static_cast<int>(static_cast<float>(cellY) - y);
    if (dx < west || dx > east || dy < north || dy > south) return;
    const int state = stateAt(cellX, cellY);
    if (!(state & 1)) return;
    int open = openSides(cellX, cellY, state);
    if (open == 0) return;
    if (state & 2) open += 16;
    if (cellX != 19 || cellY != 19) return addPiece(scene, static_cast<float>(cellX - 10), static_cast<float>(cellY - 10), open);

    // The maze's end has two cells more behind it. 0x5e2090, whose two walls stand in the code.
    static constexpr auto wall = [](float x, float north, float south, float top, float bottom, float normal, float uNorth, float uSouth) {
        return MazeShapes::Quad{{{uNorth, normal < 0 ? top : bottom, 0xffffffffu, x, normal < 0 ? 50.0f : -30.000002f, north, normal, 0, 0},
                                 {uNorth, normal < 0 ? bottom : top, 0xffffffffu, x, normal < 0 ? -30.000002f : 50.0f, north, normal, 0, 0},
                                 {uSouth, normal < 0 ? bottom : top, 0xffffffffu, x, normal < 0 ? -30.000002f : 50.0f, south, normal, 0, 0},
                                 {uSouth, normal < 0 ? top : bottom, 0xffffffffu, x, normal < 0 ? 50.0f : -30.000002f, south, normal, 0, 0}}};
    };
    add(scene, shapes_.floor, 9.0f, 9.0f);
    add(scene, shapes_.ceiling, 9.0f, 9.0f);
    add(scene, wall(35.0f, -50.0f, 50.0f, 0.801f, 0.999f, -1.0f, 0.0f, 1.0f), 9.0f, 9.0f);
    add(scene, wall(-35.0f, -50.0f, 50.0f, 0.201f, 0.399000019f, 1.0f, 1.0f, 0.0f), 9.0f, 9.0f);
    addPiece(scene, 9.0f, 10.0f, 10);
    addPiece(scene, 9.0f, 11.0f, 10);
}

// 0x5e24a0.
MazeView::Scene MazeView::passage(const std::vector<Piece>& pieces) const {
    Scene scene = seen(product(kMirrored, kStepBack));
    for (const Piece& p : pieces) addPiece(scene, p.x, p.y, p.open);
    return scene;
}

MazeView::Scene MazeView::turnedPassage(const std::vector<Piece>& pieces, float degrees) const {
    Scene scene = seen(product(turned((degrees * kPi) / 180.0f), kMirrored));
    for (const Piece& p : pieces) addPiece(scene, p.x, p.y, p.open);
    return scene;
}

MazeView::Scene MazeView::room() const {
    Scene scene = seen(product(turned(0.0f), kMirrored));
    addRoom(scene, 0.0f, 0.0f, 0);
    return scene;
}

MazeView::Scene MazeView::look(float x, float y, int direction, float turn) const {
    static constexpr std::array<float, 4> kAngle{kPi, 4.71238899f, 0.0f, 1.57079637f};  // 0x7c0af0
    direction &= 3;
    const int cellX = static_cast<int>(x), cellY = static_cast<int>(y);
    int roomX = cellX, roomY = cellY;
    int state = stateAt(cellX, cellY), ahead = 0, next = 0;
    if (direction == 0 || direction == 2) {
        ahead = stateAt(cellX, static_cast<int>(y + 0.65f));
        next = stateAt(cellX, static_cast<int>(y + 0.95f));
    } else {
        ahead = stateAt(static_cast<int>(x + 0.65f), cellY);
        next = stateAt(static_cast<int>(x + 0.95f), cellY);
    }
    float partX = x - static_cast<float>(cellX), partY = y - static_cast<float>(cellY);
    // On its way out of the stairs' room the player still sees it, and on the way in from the last bit of the cell before.
    if (state & 2 && !(ahead & 2)) {
        const bool near = (0.0f < partX && static_cast<double>(partX) < 0.2) || (0.0f < partY && static_cast<double>(partY) < 0.2 && state & 4);
        state = near ? state | 6 : 0;
    }
    bool entering = false;
    if (!(state & 2) && next & 2) {
        state = 0;
        if (next & 4) {
            if (0.0f < partX && static_cast<double>(partX) > 0.15) {
                state = next, entering = true;
                partX = 1.0f - partX;
                roomX = static_cast<int>(x + 0.95f);
            } else if (0.0f < partY && static_cast<double>(partY) > 0.15) {
                state = next, entering = true;
                partY = 1.0f - partY;
                roomY = static_cast<int>(y + 0.95f);
            }
        }
    }

    const float angle = kAngle[static_cast<size_t>(direction)] + turn;
    if (state & 2) {
        if (!(state & 4)) return {.light = {}, .quads = {}, .drawn = true};
        Scene scene = seen(product(turned(angle), kMirrored));
        const float by = entering ? 2.5f : -2.5f;
        addRoom(scene, partX * by, partY * by, openSides(roomX, roomY, state));
        return scene;
    }
    Matrix place{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {(x - 10.0f) * -kCell, 0, (y - 10.0f) * -kCell, 1}}};
    Scene scene = seen(product(product(product(place, turned(angle)), kMirrored), kStepBack));
    // What is near comes first (the depth buffer does the rest), then all others.
    std::array<bool, kSide * kSide> done{};
    const int turning = static_cast<int>(turn);
    for (size_t i = 0; i < 16; ++i) {
        const auto [dx, dy] = shapes_.order[static_cast<size_t>(direction) * 16 + i];
        const int cx = cellX + dx, cy = cellY + dy;
        if (cx < 0 || cy < 0 || cx >= kSide || cy >= kSide) continue;
        addCell(scene, cx, cy, x, y, direction, turning);
        done[static_cast<size_t>(cx + cy * kSide)] = true;
    }
    for (int cy = 0; cy < kSide; ++cy)
        for (int cx = 0; cx < kSide; ++cx)
            if (!done[static_cast<size_t>(cx + cy * kSide)]) addCell(scene, cx, cy, x, y, direction, turning);
    return scene;
}

}  // namespace nyan::luca
