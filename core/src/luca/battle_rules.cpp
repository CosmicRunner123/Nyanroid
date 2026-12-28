// BTFUNC of LITBUS_WIN32.exe from the function 100 on. Addresses are that exe's.

#include "nyan/luca/battle_rules.hpp"

#include <algorithm>
#include <initializer_list>
#include <utility>

#include "nyan/luca/exe_tables.hpp"

namespace nyan::luca {

namespace {

// The script variables the exe reads and writes by number. A pair is for the left and the right side.
enum Variable : int32_t {
    kLastSpecial = 0x13d,   // six answers of a turn
    kHits = 0x13e, kHitsWell = 0x13f, kAnswerSpeed = 0x140, kAnswerAll = 0x141, kAnswerHead = 0x142, kGuards = 0x143,
    kGuardsAgain = 0x144,
    kMostBlows = 0x155,
    kPeriod = 0x1794,
    kCatForm = 0x1795,
    kPlace = 0x1817,        // the number of the round
    kFighters = 0x1818,
    kAheadLeft = 0x181a, kAheadRight = 0x181b, kSpentLeft = 0x181c, kSpentRight = 0x181d, kState = 0x181e,
    kWeaponKind = 0x183a,
    kAttacker = 0x1852, kVictim = 0x1853,
    kBlowsA = 0x1864, kBlowsB = 0x1865,
    kThingCounts = 0x186e,
    kOwned1 = 0x1905, kOwned2 = 0x1914, kOwned3 = 0x1923,
    kTitleFirst = 0x1f51, kTitleSecond = 0x1f60,
    kSpent = 0x1fd8,
    kLife = 0x1ffc, kFullLife = 0x1ffe,
    kValues = 0x2000,       // six pairs: 0, 2, ... 12, and 0x10
    kTimesA = 0x55fb, kDamageA = 0x560f, kTimesB = 0x5623, kDamageB = 0x5637,
    kDamageMore = 0x564b,   // three
    kThings = 0x566a,       // 30 for each side
    kWeaponLeast = 0x5757, kWeaponMost = 0x5759,
};
constexpr int kThingsPerSide = 30, kBlows = 20;

int32_t limited(int32_t value) { return std::clamp(value, 0, 999); }

}  // namespace

BattleTables readBattleTables(const ExeImage& exe) {
    using namespace little_busters;
    BattleTables all;
    const auto chances = [&](const ExeTable& table, auto& to) {
        const std::vector<int32_t> numbers = readExeNumbers(exe, table);
        for (size_t i = 0; i < numbers.size(); ++i) to[i / BattleTables::kClasses][i % BattleTables::kClasses] = numbers[i];
    };
    chances(kThrownChances, all.chances);
    chances(kThrownChancesByGirls, all.chances2);
    const std::vector<int32_t> kinds = readExeNumbers(exe, kPersonIsGirl);
    std::copy(kinds.begin(), kinds.end(), all.kinds.begin());
    const std::vector<int32_t> thrown = readExeNumbers(exe, kThrownThings);
    for (size_t i = 0; i + 12 <= thrown.size(); i += 12) {
        BattleTables::Thrown& row = all.thrown.emplace_back();
        row.chance = thrown[i];
        std::copy_n(thrown.begin() + static_cast<ptrdiff_t>(i) + 1, row.allowed.size(), row.allowed.begin());
        row.alsoForTen = thrown[i + 11];
    }
    for (size_t person = 0; person < all.found.size(); ++person) {
        const ExeTable& table = kFoundThings[person];
        if (table.rows == 0) continue;
        const std::vector<int32_t> found = readExeNumbers(exe, table);
        for (size_t i = 0; i + 13 <= found.size(); i += 13) {
            BattleTables::Found& row = all.found[person].emplace_back();
            row.thing = found[i];
            std::copy_n(found.begin() + static_cast<ptrdiff_t>(i) + 1, row.allowed.size(), row.allowed.begin());
            row.onlyOne = found[i + 11];
            row.weight = found[i + 12];
        }
    }
    return all;
}

int32_t BattleRules::below(int32_t count) { return count == 0 ? 0 : v_.random.next() % count; }

// ---- 100 --------------------------------------------------------------------------------------------------------------------

int32_t BattleRules::find(int person) {
    if (person < 0 || static_cast<size_t>(person) >= tables_.found.size()) return 0;
    std::vector<std::pair<int32_t, int32_t>> open;  // the thing and the weights up to it
    int32_t sum = 0;
    for (const BattleTables::Found& row : tables_.found[static_cast<size_t>(person)]) {
        const int32_t period = v_.read(kPeriod);
        // The exe reads past its ten periods.
        if (period < 0 || period >= BattleTables::kPeriods || row.allowed[static_cast<size_t>(period)] == 0) continue;
        const auto has = [&](int who) {
            for (const int32_t first : {kOwned1, kOwned2, kOwned3}) {
                if ((v_.read(first + who) & 0xff) == row.thing) return true;
            }
            return false;
        };
        bool taken = false;
        if (row.onlyOne == 0) {
            taken = has(person);
        } else {
            for (int who = 0; who < BattleTables::kPersons; ++who) taken = has(who) || taken;
        }
        if (taken) continue;
        sum += row.weight;
        open.emplace_back(row.thing, sum);
    }
    const int32_t drawn = below(sum);
    for (const auto& [thing, upTo] : open) {
        if (drawn < upTo) return thing;
    }
    return 0;
}

// ---- 102, 103, 107, 108: the things thrown in -------------------------------------------------------------------------------

// 0x51b250, and written out for the persons' own things in 0x51ab40.
void BattleRules::offer(std::vector<int32_t>& to, int person, const std::array<int32_t, BattleTables::kClasses>* chances,
                        int thing) {
    if (thing < 0 || static_cast<size_t>(thing) >= tables_.thrown.size()) return;
    const BattleTables::Thrown& row = tables_.thrown[static_cast<size_t>(thing)];
    int32_t chance = row.chance;
    // A person's own things have no class of chance; the exe would read at address 0.
    if (chance < BattleTables::kClasses) chance = chances != nullptr && chance >= 0 ? (*chances)[static_cast<size_t>(chance)] : 0;
    if (v_.random.next() % 101 > chance) return;
    const int32_t period = v_.read(kPeriod);
    if (period < 0 || period >= BattleTables::kPeriods || row.allowed[static_cast<size_t>(period)] != 1) return;
    if (person == 10 && row.alsoForTen == 0) return;
    to.push_back(thing);
}

void BattleRules::shuffleThings(int first, int count) {
    for (int i = 0; i < count; ++i) {
        const int32_t other = first + v_.random.next() % count, mine = v_.read(first + i);
        v_.write(first + i, v_.read(other));
        v_.write(other, mine);
    }
}

void BattleRules::throwThings(int side, int person, int other) {
    const bool known = person >= 0 && person < BattleTables::kPersons;
    if (!known) return;  // the exe reads beyond its table
    const size_t who = static_cast<size_t>(person);
    const auto& chances = kindOf(person) == 0 && kindOf(other) == 1 ? tables_.chances2[who] : tables_.chances[who];
    std::vector<int32_t> list;
    const auto offerAll = [&](int from, int to, const std::array<int32_t, BattleTables::kClasses>* by) {
        for (int thing = from; thing <= to; ++thing) offer(list, person, by, thing);
    };
    offerAll(0, 0x2f, &chances);
    if (v_.read(0x3d3) != 0) offerAll(0x30, 0x37, &chances);
    offerAll(0x38, 0x50, &chances);
    if (kindOf(other) == 0) offerAll(0x52, 0x53, &chances);
    offerAll(0x55, 0x60, &chances);
    for (size_t i = 0; i < list.size(); ++i) {
        std::swap(list[i], list[static_cast<size_t>(v_.random.next() % static_cast<int32_t>(list.size()))]);
    }
    int most = 15;
    if (person <= 4) most = 10;
    if (person == 5) most = v_.read(0x3df) == 0 ? 10 : v_.read(0x3e0) != 0 ? 0 : 2;
    const int first = kThings + kThingsPerSide * side;
    int count = std::min(most, static_cast<int>(list.size()));
    for (int i = 0; i < count; ++i) v_.write(first + i, list[static_cast<size_t>(i)]);

    list.clear();
    switch (person) {
        case 0: offerAll(0x62, 0x6e, nullptr); break;
        case 1: offerAll(0x6f, 0x70, nullptr); break;
        case 2: offer(list, person, nullptr, kindOf(other) == 0 ? 0x71 : 0x72); break;
        case 4: offerAll(0x76, 0x77, nullptr); break;
        case 5:
            if (v_.read(0x3df) == 0) offerAll(0x78, 0x79, nullptr);
            else offerAll(0x7a, 0x7f, nullptr);
            break;
        default: break;
    }
    for (const int32_t thing : list) v_.write(first + count++, thing);
    v_.write(kThingCounts + side, count);
    shuffleThings(first, count);
}

void BattleRules::raiseThings(int by) {
    constexpr int32_t kFirst = 0x62, kHighest = 0x6d, kLast = 0x6e;
    const int32_t side = v_.read(kAttacker), first = kThings + kThingsPerSide * side;
    std::vector<int32_t> stay;
    for (int i = 0; i < v_.read(kThingCounts + side); ++i) {
        const int32_t thing = v_.read(first + i);
        if (thing >= kFirst && thing <= kLast) stay.push_back(thing);
    }
    for (size_t i = 0; i < stay.size(); ++i) {
        if (stay[i] <= kHighest) stay[i] = std::min(stay[i] + by, kHighest);
        v_.write(first + static_cast<int>(i), stay[i]);
    }
    v_.write(kThingCounts + side, static_cast<int32_t>(stay.size()));
}

void BattleRules::throwFixed(int kinds) {
    const int32_t side = v_.read(kAttacker), first = kThings + kThingsPerSide * side;
    const int count = 2 * kinds;
    for (int i = 0; i < count; ++i) v_.write(first + i, 0x73 + i / 2);
    v_.write(kThingCounts + side, count);
    shuffleThings(first, count);
}

// ---- 104 and 105: a turn ----------------------------------------------------------------------------------------------------

// 0x51b8b0: how many blows a side strikes at least and at most.
std::array<int32_t, 2> BattleRules::blows(int side) {
    const int32_t least = v_.read(0x1840 + side), limit = v_.read(0x1842 + side);
    const int32_t most = std::min(least + v_.read(0xfa1 + 15 * v_.read(0x1838 + side) + v_.read(kFighters + side)), limit);
    v_.write(0x187f + side, least);
    v_.write(0x1881 + side, most);
    v_.write(kMostBlows + side, most == limit ? 1 : 0);
    return {least, most};
}

// The damage of twenty blows. `plain`: no strength of the period, strength and defence count a quarter (variable 1007).
void BattleRules::damages(int first, int side, int other, bool plain, int32_t more) {
    for (int i = 0; i < kBlows; ++i) {
        const int32_t kind = v_.read(kWeaponKind + side);
        if (kind != 0 && kind != 1) continue;
        const int32_t most = v_.read(kWeaponMost + side), least = v_.read(kWeaponLeast + side);
        int32_t damage = v_.random.between(least, most), spread = damage;
        if (kind == 1) {
            int32_t strength = v_.read(kValues + side);
            strength = limited(strength - v_.read(kValues + 2 + other) * (plain ? 25 : 50) / 100) * (plain ? 25 : 20) / 100;
            damage += strength;
            spread = limited(damage);
        }
        spread = std::clamp(spread * 10 / 100, 2, 999);
        v_.write(first + i, limited(damage + v_.random.between(-spread, spread) + more));
    }
}

bool BattleRules::happens(int32_t chance) {
    const int32_t drawn = v_.random.next() % 101;
    return drawn == chance ? chance > 49 : drawn < chance;
}

// Written out for every question in 0x51b9c0: the difference of the two sides, the less of it the smaller both are, moves the
// chance up or down.
bool BattleRules::contest(int32_t mine, int32_t other, int32_t base, int32_t least, int32_t most) {
    const int32_t sum = mine + other;
    const int32_t part = sum < 30 ? 60 : sum < 60 ? 70 : sum < 90 ? 80 : sum < 120 ? 90 : 100;
    // A sum of 0 from two that are not 0 ends the exe with a division by 0.
    const int32_t moved = sum == 0 ? 0 : (mine - other) * 100 / sum * part / 200;
    return happens(std::clamp(moved + base, least, most));
}

void BattleRules::turn() {
    const int32_t a = v_.read(kAttacker), b = v_.read(kVictim);
    if (a < 0 || a > 1 || b < 0 || b > 1) return;  // the exe writes beyond its two places then
    const std::array<int32_t, 2> mine = blows(a), theirs = blows(b);
    v_.write(kBlowsA, v_.random.between(mine[0], mine[1]));
    v_.write(kBlowsB, v_.random.between(theirs[0], theirs[1]));
    for (int i = 0; i < kBlows; ++i) v_.write(kTimesA + i, 1);
    for (int i = 0; i < kBlows; ++i) v_.write(kTimesB + i, 1);

    if (v_.read(0x3ef) == 0) {
        const int32_t period = v_.read(kPeriod), more = period >= 0 && period <= 9 ? 10 + period / 2 : 0;
        damages(kDamageA, a, b, false, more);
        damages(kDamageB, b, a, false, more);
        // Person 10 is struck and strikes a fifth less hard than others.
        const auto weaken = [&](int first) {
            for (int i = 0; i < kBlows; ++i) v_.write(first + i, v_.read(first + i) * 80 / 100);
        };
        if (v_.read(kFighters + a) == 10) weaken(kDamageB);
        if (v_.read(kFighters + b) == 10) weaken(kDamageA);
    } else {
        damages(kDamageA, a, b, true, 0);
        damages(kDamageB, b, a, true, 0);
    }

    const auto value = [&](int which, int32_t side) { return v_.read(kValues + which + side); };
    const auto bit = [&] { return v_.random.next() % 2; };
    v_.write(kHits, contest(value(6, a) + value(8, a), value(6, b) + value(8, b), 90, 5, 98));
    v_.write(kHitsWell, contest(value(8, a) + value(12, a), value(8, b) + value(12, b), 5, 5, 100));
    const int32_t firstDamage = v_.read(kDamageA);
    v_.write(kDamageMore, ((mine[0] + mine[1]) / 2 + 1) * firstDamage + bit());
    const auto guards = [&] {
        const int32_t left = value(12, a) / 2 + value(6, a), right = value(12, b) / 2 + value(6, b);
        return contest(right, left, 20, 10, 100);
    };
    v_.write(kGuards, guards());
    v_.write(kAnswerSpeed, contest(value(4, b) + value(6, b), value(4, a) + value(6, a), 5, 5, 100));
    v_.write(kAnswerAll, contest(value(0, b) + value(2, b) + value(8, b), value(0, a) + value(2, a) + value(8, a), 5, 5, 100));
    v_.write(kGuardsAgain, guards());
    v_.write(kDamageMore + 1, v_.read(kDamageB) + bit());
    v_.write(kAnswerHead, contest(value(8, b), value(8, a), 5, 5, 100));
    v_.write(kDamageMore + 2, 2 * v_.read(kDamageB) + bit());

    int32_t special = 0;
    const int32_t place = v_.read(kPlace);
    if (v_.read(kFighters + b) == 6 && v_.read(1000) == 1 && v_.read(0x3ec) == 1 && place >= 0 && place < 22) {
        const int32_t times = v_.read(0x17a3);
        special = times >= 0 && times <= 3 ? 60 - 5 * times : 40;
    }
    v_.write(kLastSpecial, happens(special));
}

void BattleRules::strongTurn() {
    const int32_t a = v_.read(kAttacker), b = v_.read(kVictim);
    std::array<int32_t, 2> range{0, 0};
    // The victim's keeps the attacker's if its value is below 0.
    const auto byValue = [&](int32_t value) {
        if (value >= 140) range = {3, 5};
        else if (value >= 120) range = {2, 4};
        else if (value >= 100) range = {2, 3};
        else if (value >= 80) range = {1, 3};
        else if (value >= 60) range = {1, 2};
        else if (value >= 0) range = {1, 1};
    };
    byValue(v_.read(kValues + 0x10 + a));
    v_.write(kBlowsA, v_.random.between(range[0], range[1]));
    byValue(v_.read(kValues + 0x10 + b));
    v_.write(kBlowsB, v_.random.between(range[0], range[1]));

    const auto five = [&](int32_t number) { return v_.read(number) * 500 / 100 + v_.random.next() % 2; };
    for (const int32_t first : {kDamageA, kDamageB}) {
        for (int i = 0; i < kBlows; ++i) v_.write(first + i, limited(five(first + i)));
    }
    v_.write(kDamageMore, five(kDamageMore));
    v_.write(kDamageMore + 1, limited(five(kDamageMore + 1)));
    v_.write(kDamageMore + 2, five(kDamageMore + 2));
}

// ---- 106 --------------------------------------------------------------------------------------------------------------------

void BattleRules::judge() {
    const std::array<int32_t, 2> life{v_.read(kLife), v_.read(kLife + 1)}, full{v_.read(kFullLife), v_.read(kFullLife + 1)};
    const int32_t apart = std::abs(life[0] - life[1]);
    const bool even = apart < full[0] * 5 / 100, behind = life[0] < life[1];
    v_.write(kAheadLeft, even ? 0 : behind ? 2 : 1);
    v_.write(kAheadRight, even ? 0 : behind ? 1 : 2);
    for (int side = 0; side < 2; ++side) {
        int32_t spent = 0;
        for (int i = 0; i < 4; ++i) spent += v_.read(kSpent + 2 * i + side);
        v_.write(kSpentLeft + side, full[static_cast<size_t>(side)] * 30 / 100 <= spent ? 1 : 0);
    }
    for (int side = 0; side < 2; ++side) {
        const size_t s = static_cast<size_t>(side);
        const int32_t left = full[s] == 0 ? 0 : life[s] * 100 / full[s];  // the exe divides by 0
        const int32_t state = life[s] == 0 ? 6 : left < 16 ? 5 : left < 36 ? 4 : left < 56 ? 3 : left < 76 ? 2 : left < 100 ? 1 : 0;
        v_.write(kState + side, state);
    }
}

// ---- 200 and 201 ------------------------------------------------------------------------------------------------------------

int32_t BattleRules::choosePerson() {
    std::vector<int32_t> open;
    for (int i = 0; i < 13; ++i) {
        if (v_.read(0x180a + i) != 0) open.push_back(i);
    }
    const int32_t drawn = below(static_cast<int32_t>(open.size()));
    return open.empty() ? 0 : open[static_cast<size_t>(drawn)];
}

namespace {

struct Range {
    int from, to;  // 0: none
};

// One of the groups for each person from 0 on. The table of persons' own words for the situations 1 to 5.
constexpr Range kOwnWords[5][10] = {
    {{0x48, 0x4a}, {0, 0}, {0x4b, 0x4d}, {0x4e, 0x50}, {0x51, 0x53}, {0x54, 0x56}, {0, 0}, {0x57, 0x59}, {0x5a, 0x5b}, {0x5c, 0x5e}},
    {{0x6f, 0x70}, {0x71, 0x74}, {0, 0}, {0x75, 0x78}, {0x79, 0x7c}, {0x7d, 0x80}, {0x82, 0x83}, {0x84, 0x86}, {0x8a, 0x8b}, {0x8c, 0x8f}},
    {{0x9d, 0xa1}, {0xa2, 0xa8}, {0xa9, 0xad}, {0, 0}, {0xae, 0xb5}, {0xb6, 0xbb}, {0xbc, 0xbf}, {0xc0, 0xc4}, {0xc5, 0xca}, {0xcb, 0xcc}},
    {{0xd8, 0xdc}, {0xdd, 0xdf}, {0xe0, 0xe2}, {0xe3, 0xe5}, {0, 0}, {0xe6, 0xe8}, {0xe9, 0xea}, {0xeb, 0xee}, {0xef, 0xf1}, {0xf2, 0xf3}},
    {{0xfc, 0x102}, {0x103, 0x107}, {0x108, 0x10c}, {0x10d, 0x110}, {0x111, 0x115}, {0, 0}, {0x116, 0x11c}, {0x11d, 0x122}, {0x123, 0x127}, {0x128, 0x12d}},
};

}  // namespace

void BattleRules::giveTitle(int situation, int person, int known) {
    if (situation < 0 || situation > 10) return;  // nothing is written
    std::vector<int32_t> first, second;
    const int32_t lastFirst = v_.read(kTitleFirst + person), lastSecond = v_.read(kTitleSecond + person);
    const auto add = [&](int from, int to) {  // 0x51aa70: never the same twice running
        for (int word = from; word <= to; ++word) {
            if (word != lastFirst) first.push_back(word);
        }
    };
    const auto addSecond = [&](Range range) {  // 0x51aab0
        for (int word = range.from; word <= range.to; ++word) {
            if (word != lastSecond) second.push_back(word);
        }
    };
    const auto addRange = [&](Range range) {
        if (range.from != 0) add(range.from, range.to);
    };
    const auto draw = [&](std::initializer_list<Range> groups) {  // 0x4f1860 and one of them
        return groups.begin()[v_.random.between(0, static_cast<int32_t>(groups.size()) - 1)];
    };
    // One word after the other, as often as the variable says; the words behind the last are gone.
    const auto addSeries = [&](int variable, int from, int count) {
        const int32_t place = v_.read(variable);
        if (place >= 0 && place < count) add(from + place, from + place);
    };
    const auto own = [&] {
        if (person >= 0 && person < 10) addRange(kOwnWords[situation - 1][person]);
    };
    // The exe's own list of who is which kind, the same as its table's.
    const bool kindOne = (person >= 0 && person <= 5) || person == 11 || person == 12;

    switch (situation) {
        case 0:
            switch (person) {
                case 0: case 1: add(1, 6); break;
                case 2: add(7, 0xc); break;
                case 3: add(0xd, 0x12); break;
                case 4: add(0x13, 0x18); break;
                case 5: add(0x19, 0x1f); break;
                case 6: add(0x20, 0x27); break;
                case 7:
                    if (v_.random.between(0, 1) == 0) {
                        if (v_.read(0x3f0) != 0) add(0x28, 0x28);
                        add(0x29, 0x2d);
                    } else {
                        add(0x2e, 0x33);
                    }
                    break;
                case 8: add(0x34, 0x3b); break;
                case 9: addRange(draw({{0x3c, 0x40}, {0x41, 0x45}})); break;
                case 10: add(0x46, 0x47); break;
                default: break;
            }
            break;
        case 1:
            own();
            addRange(draw({{0x5f, 0x62}, {0x63, 0x66}, {0x67, 0x6a}, {0x6b, 0x6e}}));
            break;
        case 2:
            if (person == 6 && v_.read(0x3f1) != 0) add(0x81, 0x81);
            if (person == 9) add(0x6f, 0x6f);
            own();
            if (person == 7) addSeries(0x17a4, 0x87, 3);
            addRange(draw({{0x90, 0x93}, {0x94, 0x97}, {0x98, 0x9c}}));
            break;
        case 3:
            own();
            add(0xcd, 0xcf);
            addSeries(0x17a5, 0xd0, 3);
            addSeries(0x17a6, 0xd3, 3);
            addSeries(0x17a7, 0xd6, 2);
            break;
        case 4:
            own();
            addRange(draw({{0xf4, 0xf7}, {0xf8, 0xfb}}));
            break;
        case 5:
            own();
            addRange(draw({{0x12e, 0x12f}, {0x130, 0x131}}));
            break;
        case 6:
            addRange(draw({{0x132, 0x138}, {0x139, 0x13f}, {0x140, 0x146}, {0x147, 0x14c}, {0x14d, 0x152}}));
            addSecond(draw({{0x153, 0x158}, {0x159, 0x15e}, {0x15f, 0x164}, {0x165, 0x16b}, {0x16c, 0x172}}));
            break;
        case 7:
            if (person == 6) {
                addRange(draw({{0x17b, 0x180}, {0x181, 0x186}, {0x187, 0x18c}, {0x18d, 0x191}, {0x192, 0x196}}));
                add(0x1b5, 0x1b5);
                break;
            }
            if (person == 10) {
                add(0x1b8, 0x1b8);
                add(0x1ba, 0x1ba);
                break;
            }
            if (person == 0) add(0x173, 0x17a);
            if (person == 8) {
                addRange(draw({{0x197, 0x19c}, {0x19d, 0x1a2}, {0x1a3, 0x1a8}, {0x1a9, 0x1af}}));
                add(0x1b6, 0x1b6);
            } else if (person == 9) {
                add(0x1b0, 0x1b4);
                add(0x1af, 0x1af);
                add(0x1b5, 0x1b5);
            } else if (person == 2) {
                add(0x1b7, 0x1b7);
            } else {
                add(0x1b9, 0x1b9);
            }
            add(0x1ba, 0x1ba);
            addSeries(0x17a8, 0x1bb, 10);
            if (kindOne) {
                addSeries(0x17ab, 0x1cb, 6);
                addSeries(0x17ac, 0x1d1, 6);
            } else {
                addSeries(0x17a9, 0x1c5, 3);
                addSeries(0x17aa, 0x1c8, 3);
            }
            break;
        case 8:
            switch (person) {
                case 0:
                    if (v_.read(0x3f2) != 0) add(0x1d7, 0x1d7);
                    add(0x1d8, 0x1e0);
                    break;
                case 1: add(0x1e1, 0x1e8); break;
                case 2: add(0x1e9, 0x1ed); break;
                case 3: add(0x1ee, 0x1f2); break;
                case 4: add(0x1f3, 0x1f7); break;
                case 5: {
                    const int32_t place = v_.read(0x17ad);
                    if (place >= 0 && place < 4) add(0x1f8 + place, 0x1f8 + place);
                    else first.push_back(0x1fc);  // even if it was the last
                    break;
                }
                case 6: addRange(draw({{0x1fd, 0x203}, {0x204, 0x20a}})); break;
                case 7:
                    if (v_.random.between(0, 1) == 0) {
                        add(0x46, 0x46);
                        add(0x20b, 0x210);
                    } else {
                        add(0x211, 0x216);
                    }
                    break;
                case 9:
                    add(0x1b0, 0x1b0);
                    add(0x217, 0x21c);
                    break;
                case 10: add(0x21d, 0x21e); break;
                default: break;
            }
            break;
        case 9: {
            if (known != 1) {  // the person's own words alone
                switch (person) {
                    case 0: addRange(draw({{0x21f, 0x223}, {0x224, 0x229}})); break;
                    case 1: add(0x22a, 0x232); break;
                    case 2: add(0x233, 0x23b); break;
                    case 3: add(0x23c, 0x242); break;
                    case 4: add(0x243, 0x248); break;
                    case 5: add(0x249, 0x24e); break;
                    case 6: addRange(draw({{0x24f, 0x254}, {0x255, 0x25a}, {0x25b, 0x25f}})); break;
                    case 7:
                        if (v_.random.between(0, 1) == 0) {
                            add(0x20b, 0x20b);
                            add(0x260, 0x265);
                        } else {
                            add(0x266, 0x26c);
                        }
                        break;
                    case 8:
                        if (v_.random.between(0, 1) == 0) {
                            if (v_.read(kCatForm) == 3) add(0x26d, 0x26d);
                            add(0x26e, 0x273);
                        } else {
                            add(0x274, 0x27a);
                        }
                        break;
                    default: break;
                }
                break;
            }
            addRange(draw({{0x27b, 0x280}, {0x281, 0x286}, {0x287, 0x28c}, {0x28d, 0x292}, {0x293, 0x298}, {0x299, 0x29f}}));
            const Range drawn =
                draw({{0x2a0, 0x2a5}, {0x2a6, 0x2ab}, {0x2ac, 0x2b1}, {0x2b2, 0x2b7}, {0x2b8, 0x2be}, {0x2bf, 0x2c3}});
            addSecond(drawn);
            if (drawn.from == 0x2bf) addSecond(kindOne ? Range{0x2c6, 0x2c6} : Range{0x2c4, 0x2c5});
            break;
        }
        case 10: {  // how much life a side has left, without regard to the last title
            const int32_t state = v_.read(kState + v_.read(0x1807)), place = v_.read(kPlace);
            switch (state) {
                case 0: case 1: case 2: first.push_back(0x2c7 + state); break;
                case 3: first.push_back(place < 12 ? 0x2cb : 0x2ca); break;
                case 4: first.push_back(place < 12 ? 0x2cd : 0x2cc); break;
                case 5: first.push_back(place >= 12 ? 0x2ce : place < 2 ? 0x2d0 : 0x2cf); break;
                default: break;
            }
            break;
        }
        default: break;
    }

    // 0x51a9f0: a list without words leaves the 0 its memory was cleared with.
    const auto choose = [&](const std::vector<int32_t>& words) {
        const int32_t drawn = below(static_cast<int32_t>(words.size()));
        return words.empty() ? 0 : words[static_cast<size_t>(drawn)];
    };
    const int32_t given = choose(first);
    v_.write(kTitleFirst + person, given);
    v_.write(kTitleSecond + person, choose(second));

    // 0x51aaf0: the next word of the series that was used.
    struct Series {
        int situation, variable, from, to;
    };
    constexpr Series kSeries[] = {
        {2, 0x17a4, 0x87, 0x89},   {3, 0x17a5, 0xd0, 0xd2},   {3, 0x17a6, 0xd3, 0xd5},   {3, 0x17a7, 0xd6, 0xd7},
        {7, 0x17a8, 0x1bb, 0x1c4}, {7, 0x17a9, 0x1c5, 0x1c7}, {7, 0x17aa, 0x1c8, 0x1ca}, {7, 0x17ab, 0x1cb, 0x1d0},
        {7, 0x17ac, 0x1d1, 0x1d6}, {8, 0x17ad, 0x1f8, 0x1fc},
    };
    for (const Series& s : kSeries) {
        if (s.situation == situation && given >= s.from && given <= s.to) v_.write(s.variable, v_.read(s.variable) + 1);
    }
}

}  // namespace nyan::luca
