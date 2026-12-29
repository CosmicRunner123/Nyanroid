// What the maze of LITBUS_WIN32.exe computes, on made-up floors: tasks/litbus_maze.hpp, tasks/litbus_maze_shows.hpp.

#include <cmath>
#include <map>

#include "check.hpp"
#include "nyan/luca/tasks/litbus_maze.hpp"
#include "nyan/luca/tasks/litbus_maze_shows.hpp"

namespace luca_tests {

void litbusMazeTests() {
    using namespace nyan::luca;
    // A floor of three cells in a row, numbered from the west: 0x40, 0x10 = a wall in the east, in the west; the last one has stairs.
    std::map<int, int32_t> vars;
    const auto number = [](int x, int y) { return y == 5 && x >= 4 && x < 7 ? x - 4 : -1; };
    const auto read = [&](int n) { return vars[n]; };
    const auto write = [&](int n, int32_t value) { vars[n] = value; };
    const auto state = [&](int x, int y) { return number(x, y) < 0 ? 0 : vars[maze::kState + number(x, y)] & 0xff; };
    vars[maze::kState] = vars[maze::kState + 1] = 1;
    vars[maze::kState + 2] = 3;

    std::vector<int32_t> grounds(96);
    for (size_t i = 0; i < grounds.size(); ++i) grounds[i] = 1000 + static_cast<int32_t>(i);
    CHECK_EQ(maze::pictureOf(state, grounds, 5, 5, 1), 1000 + 8 + 2 + 16);  // ahead with stairs, and behind
    CHECK_EQ(maze::pictureOf(state, grounds, 5, 5, 0), 1000 + 4 + 1);       // the same cell with both ways at the sides
    CHECK_EQ(maze::pictureOf(state, grounds, 6, 5, 1), 1000 + 2 + 32);      // on the stairs
    CHECK_EQ(maze::pictureOf(state, grounds, 5, 4, 0), 0xc6);               // no cell
    // The only way on: along the row; at its end there is none; back is none; and with a way to the side it is a choice.
    CHECK_EQ(maze::onlyWay(state, 4, 5, 1, true), 1);
    CHECK_EQ(maze::onlyWay(state, 4, 5, 0, true), 1);
    CHECK_EQ(maze::onlyWay(state, 6, 5, 1, false), -1);
    CHECK_EQ(maze::onlyWay(state, 6, 5, 3, false), 3);
    const auto forked = [&](int x, int y) { return x == 5 && y == 4 ? 1 : state(x, y); };
    CHECK_EQ(maze::onlyWay(forked, 5, 5, 1, false), -1);
    CHECK_EQ(maze::onlyWay(forked, 5, 5, 1, true), 1);  // from where the player stands he may go straight on
    CHECK_EQ(maze::onlyWay(forked, 5, 5, 2, true), -1);
    vars[maze::kState + 1] |= 0x40;
    CHECK_EQ(maze::onlyWay(state, 5, 5, 1, true), -1);  // a wall
    CHECK_EQ(maze::pictureOf(state, grounds, 5, 5, 1), 1000 + 2);

    maze::Tables tables;
    for (int i = 0; i < 40; ++i) tables.sheet.push_back({i, 0, 16, 16});
    tables.something = {99, 0, 16, 16};
    vars[maze::kSeen] = 1;
    vars[maze::kStairs] = 2;
    std::vector<maze::MapPiece> pieces = maze::mapPieces(number, read, tables, 6, 5);  // the player's own cell shows unseen
    CHECK_EQ(pieces.size(), size_t{3});
    CHECK_EQ(pieces[0].x, 0x3a5 + 4 * 16);
    CHECK_EQ(pieces[0].y, 64 + 5 * 16);
    CHECK_EQ(pieces[0].cut[0], 7 + 4);
    CHECK_EQ(pieces[1].cut[0], 7 + 16 + 1);
    CHECK_EQ(pieces[2].cut[0], 2);
    vars[maze::kSomething] = 1;
    CHECK_EQ(maze::mapPieces(number, read, tables, -1, -1).back().cut[0], 99);

    const maze::Cut full{10, 0, 41, 40};
    CHECK_EQ(maze::heartOver(0, 9, full)[2], 41);
    CHECK_EQ(maze::heartOver(2, 9, full)[2], 11);
    CHECK_EQ(maze::heartOver(3, 9, full)[2], 0);
    CHECK_EQ(maze::bumpVoice(3, false), -1);
    CHECK_EQ(maze::bumpVoice(4, false), 0);
    CHECK_EQ(maze::bumpVoice(400, false), 6);
    CHECK_EQ(maze::bumpVoice(400, true), 8);
    CHECK_EQ(maze::arrowAlpha(-1), 255);
    CHECK_EQ(maze::arrowAlpha(0), 255);
    CHECK_EQ(maze::arrowAlpha(30), 1);

    // LBFUNC: are cells left to see, are there stairs, is the player on the way.
    std::array<maze::Tables::Path, 2> paths;
    paths[0].x = {0, 4, 5}, paths[0].y = {0, 5, 5};
    paths[1].x = {0, 6, 5}, paths[1].y = {0, 5, 5};
    maze::runFunction(0, number, read, write, paths);
    CHECK_EQ(vars[20001], 1);
    vars[maze::kSeen + 1] = vars[maze::kSeen + 2] = 1;
    maze::runFunction(0, number, read, write, paths);
    CHECK_EQ(vars[20001], 0);
    maze::runFunction(1, number, read, write, paths);
    CHECK_EQ(vars[20001], 0);
    vars[maze::kStairs + 17] = 1;
    maze::runFunction(1, number, read, write, paths);
    CHECK_EQ(vars[20001], 1);
    vars[0x18cb] = 1, vars[0x40a] = 1;  // on the first way
    vars[maze::kStartX] = 4, vars[maze::kStartY] = 5;
    maze::runFunction(2, number, read, write, paths);
    CHECK_EQ(vars[0x18ca], 1);
    CHECK_EQ(vars[0x18cc], 1);
    maze::runFunction(2, number, read, write, paths);  // he should have gone on
    CHECK_EQ(vars[0x18cb], 0);
    CHECK_EQ(vars[0x18cc], 0);
    maze::runFunction(6, number, read, write, paths);
    CHECK_EQ(vars[maze::kState + 2], 0);

    CHECK_EQ(maze::shownFloor(7), 7);
    CHECK_EQ(maze::shownFloor(8), 7);
    CHECK_EQ(maze::shownFloor(9), 0);
    CHECK_EQ(maze::shownFloor(16), 7);
    const std::vector<int> row = maze::lettersInRow({10, 20, 30}, 8, 2, 30, 200);
    CHECK_EQ(row[0], 43);
    CHECK_EQ(row[1], 61);
    CHECK_EQ(row[2], 119);
    CHECK_EQ(maze::lettersInRow({10, 20}, 0, -1, 30, 100)[1], 45);
    CHECK_EQ(maze::letterWave(0), 0.0f);
    CHECK_EQ(maze::letterWave(30), -112.0f);
    CHECK_EQ(maze::letterWave(90), 112.0f);
    CHECK_EQ(maze::letterWave(120), 0.0f);
}

}  // namespace luca_tests
