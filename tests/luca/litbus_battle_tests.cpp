// The battles of Little Busters! on made-up numbers: what BTFUNC works out (battle_rules.cpp).

#include <algorithm>
#include <map>
#include <vector>

#include "check.hpp"
#include "nyan/luca/battle_rules.hpp"

namespace luca_tests {

using namespace nyan::luca;

namespace {

BattleTables madeTables() {
    BattleTables t;
    for (int i = 0; i < BattleTables::kThrown; ++i) {
        BattleTables::Thrown row;
        row.chance = i < 0x62 ? i % 7 : 200;
        row.allowed.fill(i % 5 == 0 ? 0 : 1);
        row.alsoForTen = i % 2;
        t.thrown.push_back(row);
    }
    for (int p = 0; p < BattleTables::kPersons; ++p) {
        t.chances[static_cast<size_t>(p)].fill(200);
        t.chances2[static_cast<size_t>(p)].fill(-1);
        t.kinds[static_cast<size_t>(p)] = p < 5 ? 1 : 0;
    }
    BattleTables::Found alone, usual;
    alone.thing = 7, alone.onlyOne = 1, alone.weight = 10;
    usual.thing = 9, usual.weight = 5;
    alone.allowed.fill(1), usual.allowed.fill(1);
    usual.allowed[3] = 0;
    t.found[1] = {alone, usual};
    return t;
}

struct Bench {
    std::map<int, int> v;
    RandomGenerator random{11};
    BattleTables tables = madeTables();
    BattleRules rules{tables, {[this](int32_t n) { return v[n]; }, [this](int32_t n, int32_t to) { v[n] = to; }, random}};

    std::vector<int> things(int side) {
        std::vector<int> all;
        for (int i = 0; i < v[0x186e + side]; ++i) all.push_back(v[0x566a + 30 * side + i]);
        return all;
    }
};

void found() {
    Bench b;
    std::map<int, int> count;
    for (int i = 0; i < 300; ++i) ++count[b.rules.find(1)];
    CHECK_EQ(count.size(), size_t{2});
    CHECK(count[7] > count[9] && count[9] > 50);
    b.v[0x1914 + 12] = 0x107;  // somebody else has the one thing: the low byte counts
    CHECK_EQ(b.rules.find(1), 9);
    b.v[0x1905 + 12] = 9;  // that another has the usual one doesn't matter
    CHECK_EQ(b.rules.find(1), 9);
    b.v[0x1794] = 3;
    CHECK_EQ(b.rules.find(1), 0);
    CHECK_EQ(b.rules.find(6), 0);
    CHECK_EQ(b.rules.find(99), 0);
}

void thrown() {
    Bench b;
    b.rules.throwThings(1, 6, 7);
    std::vector<int> all = b.things(1);
    CHECK_EQ(all.size(), size_t{15});
    CHECK(b.things(0).empty());
    std::sort(all.begin(), all.end());
    CHECK(std::adjacent_find(all.begin(), all.end()) == all.end());
    for (const int thing : all) CHECK(thing % 5 != 0 && (thing < 0x30 || thing > 0x37) && thing != 0x54 && thing <= 0x60);
    // One of kind 0 against one of kind 1 goes by the other table; here that gives nothing.
    b.rules.throwThings(1, 6, 2);
    CHECK(b.things(1).empty());
    // Ten of the crowd's and the person's own.
    b.rules.throwThings(0, 0, 7);
    all = b.things(0);
    CHECK_EQ(std::count_if(all.begin(), all.end(), [](int thing) { return thing < 0x62; }), 10);
    CHECK_EQ(all.size(), size_t{10 + 10});  // thirteen, of which three aren't allowed
    // They alone stay and rise, but for the last.
    b.v[0x1852] = 0;
    b.rules.raiseThings(4);
    all = b.things(0);
    CHECK_EQ(all.size(), size_t{10});
    for (const int thing : all) CHECK(thing >= 0x66 && thing <= 0x6e);
    b.rules.throwFixed(3);
    all = b.things(0);
    std::sort(all.begin(), all.end());
    CHECK(all == std::vector<int>({0x73, 0x73, 0x74, 0x74, 0x75, 0x75}));
    // Person 10 gets only what is marked.
    b.rules.throwThings(0, 10, 7);
    for (const int thing : b.things(0)) CHECK(thing % 2 == 1);
}

void turn() {
    Bench b;
    b.v[0x1852] = 0, b.v[0x1853] = 1;
    b.v[0x1840] = 2, b.v[0x1842] = 3, b.v[0xfa1 + 6] = 4, b.v[0x1818] = 6;  // two blows and up to four more, three at most
    b.v[0x1841] = 1, b.v[0x1843] = 1;
    b.v[0x5757] = b.v[0x5759] = 50, b.v[0x183a] = 1, b.v[0x2000] = 100, b.v[0x2003] = 40;
    b.v[0x5758] = b.v[0x575a] = 990, b.v[0x183b] = 0;
    b.v[0x2006] = 500;
    b.rules.turn();
    CHECK_EQ(b.v[0x187f], 2);
    CHECK_EQ(b.v[0x1881], 3);
    CHECK_EQ(b.v[0x155], 1);
    CHECK(b.v[0x1864] >= 2 && b.v[0x1864] <= 3);
    CHECK_EQ(b.v[0x1865], 1);
    for (int i = 0; i < 20; ++i) {
        // 50 + (100 - 20) * 20 % = 66, 6 more or less, 10 for the first period.
        CHECK(b.v[0x560f + i] >= 70 && b.v[0x560f + i] <= 82);
        CHECK(b.v[0x5637 + i] >= 901 && b.v[0x5637 + i] <= 999);
        CHECK_EQ(b.v[0x55fb + i], 1);
    }
    CHECK(b.v[0x564c] - b.v[0x5637] == 0 || b.v[0x564c] - b.v[0x5637] == 1);
    b.v[0x2010] = 150, b.v[0x2011] = -1;  // the other side's range stays the first one's
    const int damage = b.v[0x560f];
    b.rules.strongTurn();
    CHECK(b.v[0x1864] >= 3 && b.v[0x1864] <= 5 && b.v[0x1865] >= 3 && b.v[0x1865] <= 5);
    CHECK(b.v[0x560f] == 5 * damage || b.v[0x560f] == 5 * damage + 1);
    CHECK_EQ(b.v[0x5637], 999);
}

void judge() {
    Bench b;
    b.v[0x1ffe] = b.v[0x1fff] = 200;
    b.v[0x1ffc] = 100, b.v[0x1ffd] = 109;
    b.v[0x1fd8] = 30, b.v[0x1fde] = 30, b.v[0x1fd9] = 59;
    b.rules.judge();
    CHECK(b.v[0x181a] == 0 && b.v[0x181b] == 0 && b.v[0x181c] == 1 && b.v[0x181d] == 0);
    CHECK(b.v[0x181e] == 3 && b.v[0x181f] == 3);
    b.v[0x1ffc] = 0, b.v[0x1ffd] = 200;
    b.rules.judge();
    CHECK(b.v[0x181a] == 2 && b.v[0x181b] == 1 && b.v[0x181e] == 6 && b.v[0x181f] == 0);
}

void titles() {
    Bench b;
    // A series goes on by one each time it is drawn, and ends.
    for (int i = 0; i < 4000; ++i) {
        const int before = b.v[0x1f51 + 7], place = b.v[0x17a4];
        b.rules.giveTitle(2, 7, 0);
        const int now = b.v[0x1f51 + 7];
        CHECK(now != before);
        if (now >= 0x87 && now <= 0x89) CHECK(now == 0x87 + place && b.v[0x17a4] == place + 1);
        else CHECK_EQ(b.v[0x17a4], place);
    }
    CHECK_EQ(b.v[0x17a4], 3);
    b.rules.giveTitle(6, 3, 0);
    CHECK(b.v[0x1f51 + 3] >= 0x132 && b.v[0x1f51 + 3] <= 0x152 && b.v[0x1f60 + 3] >= 0x153 && b.v[0x1f60 + 3] <= 0x172);
    // The person's own words alone, or everybody's.
    b.rules.giveTitle(9, 2, 0);
    CHECK(b.v[0x1f51 + 2] >= 0x233 && b.v[0x1f51 + 2] <= 0x23b && b.v[0x1f60 + 2] == 0);
    b.rules.giveTitle(9, 2, 1);
    CHECK(b.v[0x1f51 + 2] >= 0x27b && b.v[0x1f60 + 2] >= 0x2a0);
    b.v[0x1807] = 1, b.v[0x181f] = 5, b.v[0x1817] = 1;
    b.rules.giveTitle(10, 4, 0);
    CHECK_EQ(b.v[0x1f51 + 4], 0x2d0);
    b.rules.giveTitle(11, 4, 0);
    CHECK_EQ(b.v[0x1f51 + 4], 0x2d0);
    b.v[0x180a + 12] = 1;
    CHECK_EQ(b.rules.choosePerson(), 12);
}

}  // namespace

void litbusBattleTests() {
    found();
    thrown();
    turn();
    judge();
    titles();
}

}  // namespace luca_tests
