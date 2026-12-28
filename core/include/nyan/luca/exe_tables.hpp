#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

// Tables of numbers and texts that only the exe holds. What stands in them belongs to the game and is read from the player's
// own exe; here is only where they are and what a row looks like.
struct ExeTable {
    uint64_t address = 0;
    // One letter for each field of a row, without gaps: i = i32, h = i16, b = u8, f = f32, s = pointer to a text of bytes,
    // w = pointer to a text of UTF-16.
    const char* row = "";
    int rows = 0;
};

struct ExeField {
    int32_t number = 0;  // i, h, b; of an f its bits
    float real = 0;      // f
    std::string text;    // s, w: UTF-8, "" if the pointer is 0
};
using ExeRow = std::vector<ExeField>;

size_t rowBytes(const ExeTable& table, int pointerSize);
// Throws nyan::Error if the exe doesn't have that place. Addresses are good for the build they were found in only: ask
// LucaExe::knownBuild first.
std::vector<ExeRow> readExeTable(const ExeImage& exe, const ExeTable& table);
// A table of i or h alone, one row behind the other.
std::vector<int32_t> readExeNumbers(const ExeImage& exe, const ExeTable& table);

// LITBUS_WIN32.exe 1.2.4.0. Texts stand in pairs, Japanese and English. "By" names the function that reads it.
namespace little_busters {

// ---- menus and texts
constexpr ExeTable kSongs{0x801cb0, "iww", 57};             // number of the file and both titles; the first is "none". By cBGMSelect, cMusicMode
constexpr ExeTable kSongComments{0x769440, "ww", 56};       // of the music room, by song. By cMusicMode
constexpr ExeTable kBootNotice{0x7693ec, "w", 2};           // what the logos end with. By cBootLogo
constexpr ExeTable kGalleryThumbs{0x7693fc, "i", 1};        // the tab's number + place = the small picture. By cCGMode
constexpr ExeTable kQuestions{0x769600, "ww", 5};           // cInfoSelect's, by kind
constexpr ExeTable kSystemMenu{0x802f30, "ii", 9};          // the object a button opens (its address in the exe) and the mode
constexpr ExeTable kTitleButtonsLit{0x79fc00, "hhhh", 7};   // cut x, y, w, h of a lit button of the title, for its first look
constexpr ExeTable kTitleButtonsLit2{0x79fbc0, "hhhh", 7};  // the second look
constexpr ExeTable kTitleButtonsLit3{0x79fb80, "hhhh", 7};  // the third
constexpr ExeTable kTitleSubButtonsLit{0x79fb70, "hhhh", 2};
constexpr ExeTable kTitleButtons{0x895a88, "hhhhhh", 7};    // x, y, then the cut; the same looks
constexpr ExeTable kTitleButtons2{0x895a30, "hhhhhh", 7};
constexpr ExeTable kTitleButtons3{0x8959d8, "hhhhhh", 7};
constexpr ExeTable kTitleSubButtons{0x8959bc, "hhhhhh", 2};

// ---- battle and status. Persons are 0..14 in this order everywhere.
constexpr ExeTable kPersonNames{0x769770, "ww", 15};
constexpr ExeTable kItemNames{0x7697f0, "ww", 137};
constexpr ExeTable kPersonIsGirl{0x7693b0, "i", 15};         // for the crowd's things
constexpr ExeTable kCatPictures{0x769760, "i", 4};           // added to a picture by variable
constexpr ExeTable kAttackerPictures{0x7a5b78, "iiiiii", 13};   // person, pose; 0 = by the next table
constexpr ExeTable kAttackerPictures2{0x7a5b10, "ii", 13};      // person, weapon class above 4
constexpr ExeTable kPoses{0x7a5cb0, "i", 7};                    // of a weapon class
constexpr ExeTable kVictimPictures{0x7a5da0, "iiiiii", 13};
constexpr ExeTable kVictimPictures2{0x7a5d38, "ii", 13};
constexpr ExeTable kBattlePortraits{0x7a5f10, "i", 14};
constexpr ExeTable kStatusPortraits{0x79f75c, "i", 10};
constexpr ExeTable kStatusOrder{0x79f790, "i", 10};
constexpr ExeTable kStatusBadges{0x802014, "hhhh", 10};      // w, h, u, v
constexpr ExeTable kStatusTitles{0x8020ac, "hhhh", 10};
constexpr ExeTable kStatusTabs{0x8020fc, "hhhh", 20};        // for each tab chosen and not
constexpr ExeTable kThrownThings{0x8926c0, "iiiiiiiiiiii", 128};  // chance class, ten periods, flag. By 0x51ab40
constexpr ExeTable kThrownChances{0x894068, "iiiiiii", 15};       // person, class
constexpr ExeTable kThrownChancesByGirls{0x893ec0, "iiiiiii", 15};  // of kind 0 against kind 1
// What a person can find: thing, ten periods, whether there is one alone, weight. Address and length by person in 0x5174c0.
constexpr const char* kFoundRow = "iiiiiiiiiiiii";
constexpr ExeTable kFoundThings[13] = {
    {0x895850, kFoundRow, 7},  {0x8956e0, kFoundRow, 7},  {0x895508, kFoundRow, 9},  {0x895368, kFoundRow, 8},
    {0x895190, kFoundRow, 9},  {0x895058, kFoundRow, 6},  {0, kFoundRow, 0},         {0x894db0, kFoundRow, 13},
    {0x894b08, kFoundRow, 13}, {0x894728, kFoundRow, 19}, {0x894620, kFoundRow, 5},  {0x894348, kFoundRow, 14},
    {0x894210, kFoundRow, 6}};

// ---- baseball and the small games
constexpr ExeTable kPracticePlates{0x7ab000, "i", 10};
constexpr ExeTable kPracticeOrder{0x76a150, "i", 10};
constexpr ExeTable kMatchNames{0x7a6048, "i", 10};           // pictures
constexpr ExeTable kMatchCuts{0x804648, "h", 1100};          // all cuts of the match, one table behind the other: u, v, w, h. By cGm
constexpr ExeTable kStrokeDirections{0x79b288, "b", 53};      // where a stroke goes, by its number. By 0x51e7c0
constexpr ExeTable kThrowKinds{0x79b2c0, "i", 9};            // how hard each kind of throw is to hit. By 0x51e7c0
constexpr ExeTable kMatchRunners{0x896310, "ii", 20};        // where the runners stand: four steps for each of five. By 0x5821f0
constexpr ExeTable kMatchCurves{0x8963c0, "iii", 80};        // how high the ball flies: twenty of up to three rows {part of the time, height, half turns}
constexpr ExeTable kFieldNeighbours{0x76a080, "iiii", 4};    // two forms of two rows
constexpr ExeTable kLineUpCuts{0x804ee0, "h", 456};         // the cuts of the line-up. By cGmMeeting
constexpr ExeTable kFieldPlaces{0x88eba0, "ii", 9};          // where the positions are; x is 0 there, 0x429cc0 to 0x429da0 put it in
constexpr ExeTable kFieldPlacesHome{0x88edc0, "ii", 9};
constexpr ExeTable kFieldPlacesAway{0x88f070, "ii", 9};
constexpr ExeTable kFieldCells{0x805268, "ii", 9};           // column and row of a position, -1 = none
constexpr ExeTable kSculptureParts{0x8052b0, "iiiiiiiiii", 60};  // three kinds of twenty; class, needs, wanted, cut, x, y
constexpr ExeTable kSculptureRoom{0x896774, "i", 77};         // rows of piece, right, down, ended by -1: what moves for a new piece. 0x5913f0
constexpr ExeTable kSculptureCuts{0x8968a8, "h", 60};         // the pieces on their sheet
constexpr ExeTable kSculptureChances{0x7a91c0, "i", 4};
constexpr ExeTable kResultHeights{0x7a92d4, "i", 24};         // five for each result, four for the last

// ---- the maze
constexpr ExeTable kMazeGrounds{0x7b8da8, "i", 96};          // picture for a cell and what is open around it, the last 16 are kMazeBadgeOfFloor. By 0x5dad10
constexpr ExeTable kMazeBadgeOfFloor{0x7b8ee8, "i", 16};     // a floor's row of the next. By 0x5d74e0
constexpr ExeTable kMazeBadges{0x80beb0, "hhhh", 8};         // the four sheets of cells: x, y, w, h
constexpr ExeTable kMazeHearts{0x80bea0, "hhhh", 2};         // empty, full. By 0x5da5e0
constexpr ExeTable kMazeSheet{0x80bee8, "hhhh", 39};         // stairs by kind from 1 on, 3 the arrow by direction, 7 the cells by their open sides. By 0x5da870
constexpr ExeTable kMazeSomething{0x80bba8, "hhhh", 1};
// The way past the two marks of floor 8, a cell for each step: y and x of the first way, then of the second. By LBFUNC, 0x515190
constexpr ExeTable kMazePaths[4] = {{0x79b1bc, "b", 37}, {0x79b1e4, "b", 37}, {0x79b20c, "b", 37}, {0x79b234, "b", 37}};
constexpr ExeTable kMazeFloorSigns{0x80c020, "hhhh", 8};     // the sign of a floor in its picture. By 0x5dd4b0
constexpr ExeTable kMazeOverLetters{0x80c060, "hhhh", 8};    // by 0x5de410
constexpr ExeTable kMazeStartLetters{0x80c0a0, "hhhh", 9};   // by 0x5e0550
constexpr ExeTable kMazeFloorWays{0x897b00, "iiii", 4};      // the way of a floor's picture, by the floor & 3: 0x5dd4b0
constexpr ExeTable kMazeFloorZooms{0x897ae0, "ff", 4};
constexpr uint64_t kMazeAgainOrEnd = 0x7b9308;               // the two rows of the question at the end, 0x5de410
constexpr uint64_t kMazeAskRewind[2] = {0x7b8d30, 0x7b8d18};   // Japanese, English: 0x5d85c3
constexpr uint64_t kMazeAskJumpBack[2] = {0x795d24, 0x7b8d58};  // the English one is not the message window's: 0x5d84b8
constexpr ExeTable kMazeOrder{0x7b9640, "ii", 64};           // four directions of sixteen dx, dy. By 0x5e2940
constexpr ExeTable kMazeCells{0x8976d0, "i", 260};           // x + 20 y of cell n. By 0x5d6a00
constexpr ExeTable kMazeWalls{0x76a2e0, "i", 16};            // where the rectangles for the open sides 0..15 are, 0 = none. By 0x5e1da0
// Rectangles of four corners x, y, z, colour, u, v and a normal; lists of them end with a -999. By 0x5e1da0 and 0x5e19f0.
constexpr uint64_t kMazeFloor = 0x88f0b8, kMazeCeiling = 0x88f148;
constexpr uint64_t kMazeDoors[4] = {0x88f1d8, 0x88f388, 0x88f268, 0x88f2f8};  // west, south, east, north
constexpr uint64_t kMazeRoomOpenings[4] = {0x88f8f0, 0x8901f0, 0x88fbf0, 0x88fef0};
constexpr uint64_t kMazeRoomWalls[4] = {0x88f5f0, 0x88f830, 0x88f6b0, 0x88f770};
constexpr ExeTable kMazeBumpVoices{0x76a2a0, "i", 7};        // above floor 9
constexpr ExeTable kMazeBumpVoicesDeep{0x76a270, "i", 9};
constexpr ExeTable kMazePictures{0x76a220, "i", 17};         // ids that cLBG draws itself, 0 = a gap
constexpr ExeTable kMazeParts{0x80bcc0, "ihhhhiiii", 17};    // picture, cut u, v, w, h, then x, y, w, h. By 0x5db9c0

// ---- events
constexpr ExeTable kCreditWaits{0x7a1e50, "i", 8};           // ms. By cSeen4003
constexpr ExeTable kCreditStays{0x7a1e70, "i", 7};
constexpr ExeTable kShadowAlphas{0x7ba920, "i", 5};          // cTokikazeSentou's
constexpr ExeTable kShadowDelays{0x7ba940, "i", 5};
constexpr ExeTable kShadowAlphas2{0x7ba960, "i", 6};
constexpr ExeTable kShadowDelays2{0x7ba980, "i", 5};
constexpr ExeTable kShadowCells{0x80c9a0, "hhhh", 6};        // x, y, w, h

struct NamedExeTable {
    std::string_view name;
    ExeTable table;
};
const std::vector<NamedExeTable>& allTables();

}  // namespace little_busters

}  // namespace nyan::luca
