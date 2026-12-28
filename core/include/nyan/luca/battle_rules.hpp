#pragma once

// The rules of the battles of LITBUS_WIN32.exe: the command BTFUNC with the functions from 100 on (0x515190). The scripts run a
// battle's turns and keep all of it in their variables; how often and how hard is struck, what the crowd throws in, what is found
// and which title a fighter is given is worked out here. The numbers of all this stand in the player's exe.
//
// Every draw is made with the generator of the script context that runs the command (+0x104), in the exe's order.

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "nyan/luca/random.hpp"

namespace nyan::luca {

class ExeImage;

struct BattleTables {
    static constexpr int kPersons = 15, kPeriods = 10, kClasses = 7, kThrown = 128;

    struct Thrown {
        int32_t chance = 0;                       // below 7 a class of the person's own chances, else percent
        std::array<int32_t, kPeriods> allowed{};  // by variable 6036
        int32_t alsoForTen = 0;                   // person 10 is thrown it, too
    };
    struct Found {
        int32_t thing = 0;
        std::array<int32_t, kPeriods> allowed{};
        int32_t onlyOne = 0;  // nobody else may have it
        int32_t weight = 0;
    };

    std::vector<Thrown> thrown;                                       // 0x8926c0
    std::array<std::array<int32_t, kClasses>, kPersons> chances{};    // 0x894068
    std::array<std::array<int32_t, kClasses>, kPersons> chances2{};   // 0x893ec0: person of kind 0 against one of kind 1
    std::array<int32_t, kPersons> kinds{};                            // 0x7693b0
    std::array<std::vector<Found>, 13> found;                         // 0x5174c0 has the address and length of each
};
BattleTables readBattleTables(const ExeImage& exe);

// The script variables and the generator of the context the command runs in.
struct BattleVariables {
    std::function<int32_t(int32_t)> read;
    std::function<void(int32_t, int32_t)> write;
    RandomGenerator& random;
};

class BattleRules {
public:
    BattleRules(const BattleTables& tables, BattleVariables variables) : tables_(tables), v_(std::move(variables)) {}

    // 100: a thing the person finds; 0 if there is none left. 0x5174c0.
    int32_t find(int person);
    // 102: what the crowd throws to a side whose fighter is `person`, `other` being the opponent. 0x51ab40.
    void throwThings(int side, int person, int other);
    // 103: of the things thrown to the side whose turn it is, the thirteen from 98 on stay and rise by `by`. 0x51b2f0.
    void raiseThings(int by);
    // 107 and 108: four or six things that are always the same. 0x51b450, 0x51b570.
    void throwFixed(int kinds);
    // 104: the numbers of a turn: blows, damage, what happens. 0x51b9c0.
    void turn();
    // 105: the same numbers made five times as large. 0x51cfd0.
    void strongTurn();
    // 106: who is ahead. 0x51d5e0.
    void judge();
    // 200: one of the persons 0 to 12 who can be chosen (variables 6154 on). In 0x515190.
    int32_t choosePerson();
    // 201: a title for a person by what has happened: two numbers of BattleWords::parts. 0x517870.
    void giveTitle(int situation, int person, int known);
    // 300. In 0x515190.
    int32_t kindOf(int person) const {
        return person >= 0 && person < BattleTables::kPersons ? tables_.kinds[static_cast<size_t>(person)] : 0;
    }

    // How often either strikes in this turn, side `side` first; it goes into their variables. 104's, and the page's 410. 0x51b8b0.
    std::array<int32_t, 2> blows(int side);

private:
    int32_t below(int32_t count);  // 0x4f1840: 0 without a draw if there is nothing to choose from
    bool happens(int32_t chance);
    bool contest(int32_t mine, int32_t other, int32_t base, int32_t least, int32_t most);
    void offer(std::vector<int32_t>& to, int person, const std::array<int32_t, BattleTables::kClasses>* chances, int thing);
    void shuffleThings(int first, int count);
    void damages(int first, int side, int other, bool plain, int32_t more);

    const BattleTables& tables_;
    BattleVariables v_;
};

}  // namespace nyan::luca
