// The rules of Little Busters!' baseball match: litbus_match_rules.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/litbus_match_rules.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <utility>

#include "nyan/luca/random.hpp"

namespace nyan::luca {
namespace {

// Two players stand against each other at a time, in the slots 0 and 1: from each of these on, one variable a slot.
constexpr int kSlotPlayer = 0x17d3, kSlotFlag = 0x17b, kSlotOrder = 0x17e2, kSlotPosition = 0x17e7;
constexpr std::array<int, 7> kSlotAbility{0x5732, 0x5737, 0x573c, 0x5741, 0x5746, 0x574b, 0x5750};
// The same of all players.
constexpr int kPlayer = 0x17bc, kPlayerFlag = 0x135;
constexpr std::array<int, 7> kPlayerAbility{0x56a6, 0x56ba, 0x56ce, 0x56e2, 0x56f6, 0x570a, 0x571e};

constexpr int kBats = 0x15f, kFields = 0x160;                       // the teams
constexpr int kOrder = 0x17ec, kPosition = 0x17fe, kTurn = 0x1812;  // nine of each team
constexpr int kInning = 0x182a, kStrikes = 0x182b, kOuts = 0x182d, kRunner = 0x182e, kRunners = 0x1832;
constexpr int kThrowOff = 0x14c, kSpecialOff = 0x153, kPlain = 0x155, kStays = 0x159;  // the last two by team

constexpr int kPlan = 0x1840, kPlanCount = 0x1841, kPlanFails = 0x166, kLeads = 0x167;  // leads: by base, 1 of the first
constexpr int kPassedBase = 0x1843, kBatterOut = 0x1844, kThrow = 0x1845, kBunts = 0x1846, kSwing = 0x1847, kForm = 0x1848;
constexpr int kStrokeKind = 0x1849, kStroke = 0x184a, kDirection = 0x184b, kSpeed = 0x184c, kCatcher = 0x184d, kCatch = 0x184e;
constexpr int kDrops = 0x184f, kSafe = 0x1850, kClose = 0x1851, kSafeAt = 0x1853, kCloseAt = 0x1857, kThrowsTo = 0x185b;
constexpr int kMayGo = 0x162, kGoes = 0x16b, kForcedOut = 0x16e, kThrownOut = 0x171, kThrown = 0x174, kStar = 0x175, kNoForce = 0x177;

int32_t bounded(int32_t value, int32_t low, int32_t high) { return std::clamp(value, low, high); }
int32_t percent(int32_t value) { return bounded(value, 0, 100); }

}  // namespace

// ---- arithmetic

int32_t MatchRules::ability(int which, int slot) const { return v(kSlotAbility[static_cast<size_t>(which)] + slot); }

int32_t MatchRules::scale(int32_t sum) { return sum < 30 ? 60 : sum < 60 ? 70 : sum < 90 ? 80 : sum < 120 ? 90 : 100; }

int32_t MatchRules::against(int32_t mine, int32_t other) {
    const int32_t sum = mine + other;
    return sum == 0 ? 0 : (mine - other) * 100 / sum * scale(sum) / 200 + 50;
}

int32_t MatchRules::lead(int32_t mine, int32_t other) {
    const int32_t sum = mine + other;
    return sum == 0 ? 0 : (mine - other) * 100 / sum * scale(sum) / 200;
}

bool MatchRules::chance(int32_t chances) {
    const int32_t drawn = random_.next() % 101;
    return drawn == chances ? chances >= 50 : drawn < chances;
}

bool MatchRules::rareChance(int32_t perThousand) {
    const int32_t drawn = random_.next() % 1001;
    return drawn == perThousand ? perThousand >= 500 : drawn < perThousand;
}

int32_t MatchRules::near(int32_t value) { return percent(value + random_.next() % 9 - 4); }

int32_t MatchRules::upTo(int32_t value) { return value == 0 ? 0 : std::min(value, 0) + random_.next() % (std::abs(value) + 1); }

int32_t MatchRules::some(int32_t slot) { return upTo(ability(6, slot) * 25 / 100); }

// ---- the slots

// Who isn't strong yet gains with every inning, the weaker by his second value, the more.
void MatchRules::tire(int slot) {
    static constexpr std::array<int8_t, 20> kGain{15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 5, 4, 4, 3, 3, 2, 2, 1, 1};
    const int32_t strength = ability(1, slot);
    const int32_t gain = (strength >= 0 && strength < 200 ? kGain[static_cast<size_t>(strength / 10)] : 0) * v(kInning);
    for (int i = 0; i < 6; ++i) set(kSlotAbility[static_cast<size_t>(i)] + slot, bounded(ability(i, slot) + gain, 0, 999));
}

void MatchRules::takePlayer(int slot, int player) {
    set(kSlotPlayer + slot, v(player + kPlayer));
    set(kSlotFlag + slot, v(player + kPlayerFlag));
    for (size_t i = 0; i < kSlotAbility.size(); ++i) set(kSlotAbility[i] + slot, v(player + kPlayerAbility[i]));
}

void MatchRules::takeFielder(int slot, int position) { takePlayer(slot, v(position + v(kFields) * 9 + kPosition)); }
void MatchRules::takeRunner(int slot, int base) { takePlayer(slot, v(v(base + kRunner) + v(kBats) * 9 + kOrder)); }
void MatchRules::takeBatter(int slot) { takePlayer(slot, v(v(v(kBats) + kTurn) + v(kBats) * 9 + kOrder)); }

void MatchRules::catcherAgainstBatter() {
    takeFielder(0, v(kCatcher));
    takeBatter(1);
    bothTire();
}

int32_t MatchRules::strokeBonus() const {
    switch (v(kDirection)) {
        case 0: return 3;
        case 2: return -3;
        case 3: return -6;
        default: return 0;
    }
}

// Who arrives: `safe`, and whether it was `close`.
void MatchRules::outOf(int32_t value, int safe, int close) {
    set(safe, value >= 50 ? 1 : 0);
    set(close, value >= 40 && value < 60 ? 1 : 0);
}

// ---- before the stroke

void MatchRules::passedBall() {
    if (random_.next() % 1001 >= 20) return;
    takeFielder(0, 0);
    int base = 0;
    while (base < 3 && v(kRunner + base) == -1) ++base;
    if (base == 3) return;
    set(kPassedBase, base);
    bothTire();
    const int32_t value = against((ability(4, 0) + ability(5, 0)) / 2, (ability(2, 1) + ability(3, 1)) / 2);
    const int32_t result = random_.next() % 9 - 4 + value;
    set(kSafe, result >= 50 ? 1 : 0);
}

void MatchRules::running() {
    const int32_t plan = v(kPlan);
    if (plan == 1 || plan == 2 || plan == 4 || plan == 7) {
        if (random_.next() % 100 < 40) set(kPlanFails, 1);
        set(kPlanCount, v(kPlanCount) + 1);  // 0x44bc20, 0x44bc80
        if (v(kPlanCount) > 1) set(kPlanFails, 1);
        if (v(kPlanFails) == 1) {
            const int32_t runners = v(kRunners);
            if (plan == 1 && (runners == 1 || runners == 5)) set(kLeads, 1);
            if (plan == 1 && runners == 2) set(kLeads + 1, 1);
            if (plan == 2) set(kLeads, 1), set(kLeads + 1, 1);
            if (plan == 7) set(kLeads + 2, 1);
            for (int base = 0; plan == 4 && base < 3; ++base)
                if (v(kRunner + base) != -1) set(kLeads + base, 1);
        }
    }
    if (plan != 0 || random_.next() % 1001 >= 20) return;
    const auto steals = [this](int base) {
        takeRunner(0, base);
        takeFielder(1, 1);
        bothTire();
        const int32_t value = near(against((ability(2, 0) + ability(5, 0)) / 2, (ability(0, 1) + ability(4, 1)) / 2));
        if (value >= 40) set(kLeads + base, 1);
    };
    if (v(kRunner + 1) != -1 && (v(kRunner + 2) == -1 || v(kLeads + 2) == 1)) steals(1);
    if (v(kRunner) != -1 && (v(kRunner + 1) == -1 || v(kLeads + 1) == 1)) steals(0);
}

void MatchRules::throwKind() {
    set(kThrow, 0);
    if (v(v(kFields) + kPlain) != 0) return;
    const auto manages = [this] {
        takeFielder(0, 0);
        tire(0);
        return chance(bounded(lead((ability(1, 0) + ability(4, 0)) / 2, 80) * 160 / 100 + 10, 10, 100));
    };
    const int32_t strikes = v(kStrikes);
    if (strikes == 1 || strikes == 2) {
        if (manages()) {
            const int32_t kind = random_.next() % 7;
            if (v(kind + kThrowOff) != 0) set(kThrow, kind);
        }
    }
    if (v(kStrikes) == 2 && manages()) {
        const int32_t kind = random_.next() % 2;
        if (v(kind + kSpecialOff) != 0) set(kThrow, kind + 7);
    }
}

// ---- the stroke

void MatchRules::stroke() {
    set(kBunts, 0);
    const int32_t plan = v(kPlan);
    const bool fails = v(kPlanFails) != 0;
    if (plan == 5 || plan == 6 || (plan == 7 && fails)) set(kBunts, 1);
    if (v(kThrow) == 0) {
        takeFielder(0, 0);
        tire(0);
        set(kSwing, chance(bounded(lead((ability(1, 0) + ability(4, 0)) / 2, 70) * 200 / 100 + 30, 20, 100)) ? 0 : 1);
        const auto wild = [this] {
            if (!rareChance(50)) return false;
            takeFielder(0, 0);
            tire(0);
            return chance(bounded(lead(80, ability(4, 0)) * 70 / 100 + 2, 2, 100));
        };
        if (v(kSwing) == 1 && wild()) set(kSwing, 2);
        if (v(kSwing) == 1 && v(kRunners) != 0 && v(kPlan) == 0 && wild()) set(kSwing, 3);
    } else {
        set(kSwing, 0);
    }
    const int32_t form = strokeForm();
    if (form >= 0) set(kForm, form);
    if (v(kForm) != 3) return;
    if (v(kBunts) == 0) strokeHard();
    else if (v(kBunts) == 1) strokeBunt();
    strokeWay();
    const int32_t stroke = v(kStroke);
    set(kDirection, stroke >= 0 && stroke < static_cast<int32_t>(tables_.directions.size()) ? tables_.directions[static_cast<size_t>(stroke)] : 0);
    set(kSpeed, 0);
}

// 3 the ball is hit; 0 it is let pass, 1 and 2 it is missed. -1: a wild throw, nothing is asked.
int32_t MatchRules::strokeForm() {
    const int32_t swing = v(kSwing);
    if (swing != 0 && swing != 1) return -1;
    const auto facing = [this] {
        takeBatter(0);
        takeFielder(1, 0);
        bothTire();
    };
    const int32_t plan = v(kPlan);
    const bool fails = v(kPlanFails) != 0;
    facing();
    const int32_t mine = (ability(3, 0) + ability(4, 0)) / 2, other = (ability(0, 1) + ability(4, 1)) / 2;
    int32_t chances = 0;
    if (swing == 0) {
        const int32_t kind = v(kThrow);
        const int32_t harder = kind >= 0 && kind < static_cast<int32_t>(tables_.throws.size()) ? tables_.throws[static_cast<size_t>(kind)] : 0;
        chances = bounded(lead(mine, other + harder) * 160 / 100 + 60, 20, 100);
        if (plan == 4 || plan == 7) chances = bounded(chances + 20, 20, 100);
    } else {
        chances = bounded(lead(mine, other) * 160 / 100, 10, 100);
    }
    const bool hits = chance(chances);
    if (hits) set(kForm, 3);
    // In these plans the batter lets it be, whatever he could.
    const bool letsBe = plan == 1 || plan == 2 || plan == 3 || ((plan == 4 || plan == 7) && !fails);
    if (hits && !letsBe) return 3;
    facing();
    int32_t form = 0;
    if (swing == 0) {
        form = chance(percent(lead(ability(4, 0), ability(4, 1)) + 50)) ? 1 : 2;
        if (v(kThrow) != 0) form = 2;
    } else {
        form = chance(percent(lead(ability(5, 0), ability(4, 1)) + 70)) ? 0 : 2;
    }
    return (plan == 4 || plan == 7) && fails ? 2 : form;
}

void MatchRules::strokeHard() {
    const auto batterFirst = [this] {
        takeBatter(0);
        takeFielder(1, 0);
        bothTire();
        return lead(ability(0, 0), ability(0, 1));
    };
    const auto pitcherWins = [this] {
        takeFielder(0, 0);
        takeBatter(1);
        bothTire();
        return chance(bounded(lead(ability(4, 0), ability(4, 1)) * 70 / 100 + 5, 5, 100));
    };
    // Each of these is asked, the last that comes true holds.
    const auto tries = [this](int32_t value, std::initializer_list<std::pair<int, int>> list) {
        for (const auto& [more, kind] : list)
            if (chance(percent(value + more))) set(kStrokeKind, kind);
    };
    const bool strong = chance(percent(batterFirst() + 50));
    if (!pitcherWins()) {
        const int32_t value = batterFirst();
        if (!strong) return tries(value, {{999, 9}, {30, 10}, {25, 12}, {20, 11}, {15, 13}});
        tries(value, {{999, 16}, {30, 17}, {20, 18}, {5, 19}});
        if (rareChance(5) && rareChance(5)) set(kStrokeKind, 19);
        return;
    }
    if (strong) return set(kStrokeKind, 15);
    const int32_t drawn = random_.next() % 100;
    set(kStrokeKind, drawn < 50 ? 0 : drawn < 70 ? 1 : 14);
}

void MatchRules::strokeBunt() {
    takeFielder(0, 0);
    takeBatter(1);
    bothTire();
    const int32_t plan = v(kPlan);
    const bool fails = v(kPlanFails) != 0;
    if (!chance(bounded(lead(ability(4, 0), ability(4, 1)) * 70 / 100 + 5, 5, 100))) {
        if (plan == 5) set(kStrokeKind, 6);
        if (plan == 6) set(kStrokeKind, 7);
        if (plan == 7 && fails) set(kStrokeKind, 8);
        return;
    }
    const int32_t drawn = random_.next() % 100;
    set(kStrokeKind, drawn < 50 ? 2 : drawn < 70 ? 3 : 4);
    if (plan == 7 && fails) set(kStrokeKind, 5);
}

// Where it goes: by the kind of the stroke, each with so many of 100. 0x51f53b
void MatchRules::strokeWay() {
    struct Part {
        int32_t below;
        int stroke;
    };
    const auto draws = [this](std::initializer_list<Part> parts) {
        const int32_t drawn = random_.next() % 100;
        for (const Part& part : parts)
            if (drawn < part.below) return set(kStroke, part.stroke);
    };
    // Mostly out of the field it is, where a team hasn't been told that it stays: one more chance for that.
    const auto leaves = [this](int stroke, int32_t chances) {
        if (random_.next() % 100 < chances) set(kStroke, stroke);
    };
    const int32_t kind = v(kStrokeKind);
    switch (kind) {
        case 1: return draws({{34, 7}, {67, 8}, {100, 11}});
        case 3: return draws({{100, 7}});
        case 4:
        case 5: return draws({{50, 6}, {100, 7}});
        case 6:
        case 7:
        case 8: return draws({{20, 0}, {40, 14}, {60, 17}, {80, 18}, {100, 22}});
        case 9:
        case 10:
        case 11:
        case 12:
        case 13:
            return draws({{7, 0}, {14, 2}, {21, 3}, {28, 4}, {35, 5}, {42, 14}, {49, 15}, {56, 16}, {63, 17}, {71, 18}, {78, 19}, {85, 20}, {92, 21}, {100, 22}});
        case 14: return draws({{20, 6}, {40, 8}, {60, 9}, {80, 10}, {100, 11}});
        case 15: draws({{9, 26}, {19, 27}, {28, 28}, {41, 29}, {55, 30}, {68, 31}, {76, 32}, {84, 33}, {92, 34}, {100, 35}}); break;
        case 16:
            draws({{7, 23}, {15, 24}, {22, 25}, {32, 29}, {42, 30}, {52, 31}, {59, 36}, {67, 37}, {74, 38}, {80, 32}, {87, 33}, {94, 34}, {100, 35}});
            break;
        case 17: draws({{9, 23}, {19, 24}, {28, 25}, {42, 29}, {58, 30}, {72, 31}, {78, 32}, {86, 33}, {94, 34}, {100, 35}}); break;
        case 18: draws({{20, 39}, {44, 40}, {64, 41}, {70, 42}, {82, 43}, {94, 44}, {100, 45}}); break;
        case 19: draws({{20, 46}, {44, 47}, {64, 48}, {70, 49}, {82, 50}, {94, 51}, {100, 52}}); break;
        default: return;
    }
    // Towards the middle, where no special play is kept from them.
    if (v(v(kFields) + kStays) != 0) return;
    const int32_t stroke = v(kStroke);
    if (kind == 18 || kind == 19) {
        const int middle = kind == 18 ? 40 : 47;
        if (stroke != middle) leaves(middle, 20);
        return;
    }
    if (stroke == 30) return;
    if ((kind == 15 && stroke == 27) || (kind != 15 && stroke == 24) || (kind == 16 && stroke == 37)) return set(kStroke, 30);
    leaves(30, 30);
}

// ---- the catch

void MatchRules::maybeStar() {
    if (v(v(kFields) + kPlain) != 0) return;
    catcherAgainstBatter();
    if (chance(bounded(lead(ability(6, 0), ability(6, 1)) * 80 / 100 + 3, 3, 100))) set(kStar, 1);
}

// 8 to 24, each after how the ball flies: what the fielder makes of it.
void MatchRules::caught(int function) {
    // The middle of the field against a ball for the back.
    if (function >= 20 && v(kCatcher) == 7 && v(v(kFields) + kStays) == 0) return set(kCatch, 6);
    catcherAgainstBatter();
    const bool usesSome = function <= 10 || function == 19 || function == 20;
    const int32_t mine = usesSome ? some(0) : 0, other = usesSome ? some(1) : 0;
    const auto half = [this](int a, int b, int slot) { return (ability(a, slot) + ability(b, slot)) / 2; };
    int32_t value = 0;
    if (function == 8 || function == 19) value = against(ability(4, 0) + mine, ability(0, 1) + other);
    else if (function <= 10) value = against(ability(4, 0) + mine, ability(4, 1) + other);
    else if (function <= 13) value = against(half(2, 4, 0), half(4, 5, 1));
    else if (function <= 18) value = against(half(3, 4, 0), ability(0, 1));
    else value = against(half(2, 5, 0) + mine, ability(0, 1) + other);
    value = near(value) + strokeBonus();

    const auto any = [this](std::initializer_list<int> list) {
        const int32_t drawn = random_.next() % static_cast<int32_t>(list.size());
        set(kCatch, list.begin()[drawn]);
    };
    switch (function) {
        case 8: case 9: case 10: case 19:  // 0x51fd30, 0x51feb0, 0x520020, 0x520b70
            set(kCatch, value + 10 >= 50 ? 3 : 5);
            if (function == 10 || function == 19) {
                const int32_t runners = v(kRunners);
                if (v(kOuts) < 2 && (runners == 1 || runners == 4 || runners == 5 || runners == 7)) set(kCatch, 3);
            }
            break;
        case 11: case 12: case 13: case 14:  // 0x5201f0, 0x520310
            set(kCatch, value + 10 >= 50 ? 1 : 5);
            break;
        case 15:  // 0x520410
            if (value + 5 >= 50) set(kCatch, 1);
            else any({0, 4, 5});
            break;
        case 17:  // 0x5207c0
            if (value >= 50) set(kCatch, 3);
            else any({0, 4, 5});
            break;
        case 16: case 18:  // 0x520560, 0x520910
            if (value - (function == 16 ? 5 : 10) < 50) return any({0, 2, 4, 5});
            set(kCatch, function == 16 ? 1 : 3);
            maybeStar();
            break;
        case 20: set(kCatch, value + 10 >= 35 ? 3 : 5); break;  // 0x520d40
        case 21: {                                              // 0x520f20
            if (value < 35) return any({4, 5});
            if (value >= 50) {
                set(kCatch, 3);
                return maybeStar();
            }
            const int32_t stroke = v(kStroke);
            if (value >= 40 || (stroke >= 36 && stroke <= 38)) set(kCatch, 1);
            else set(kCatch, stroke >= 23 && stroke <= 25 ? 5 : 0);
            break;
        }
        case 22: {  // 0x521220
            if (value - 5 < 35) return any({4, 5});
            if (value - 5 >= 50) {
                set(kCatch, 3);
                return maybeStar();
            }
            const int32_t stroke = v(kStroke);
            set(kCatch, stroke >= 23 && stroke <= 25 ? 5 : 0);
            break;
        }
        case 23:  // 0x5214d0
            if (value - 10 < 50) return set(kCatch, value - 10 < 29 ? 5 : 0);
            set(kCatch, 3);
            maybeStar();
            break;
        case 24:  // 0x521720
            if (value - 15 >= 50) {
                set(kCatch, 3);
                maybeStar();
                if (v(kStar) != 0) return;
            }
            set(kCatch, 0);
            break;
        default: break;
    }
}

// ---- after the catch

void MatchRules::baseRunners() {
    if (v(kOuts) >= 2) return;
    const auto goes = [this](int base) {
        if (v(kRunner + base) == -1 || v(kMayGo + base) != 1) return false;
        takeRunner(0, base);
        takeFielder(1, v(kCatcher));
        bothTire();
        if (near(against((ability(2, 0) + ability(5, 0)) / 2, (ability(4, 1) + ability(5, 1)) / 2)) >= 50) set(kGoes + base, 1);
        return true;
    };
    goes(2);
    if (goes(1) && v(kRunner + 2) != -1 && v(kGoes + 2) == 1) set(kGoes + 1, 1);
}

void MatchRules::runnersArrive() {
    const auto throwsTo = [this] {
        const int32_t catcher = v(kCatcher);
        return catcher >= 0 && catcher < 9 ? 2 : 0;
    };
    for (int base = 2; base >= 0; --base) {
        if (v(kRunner + base) == -1 || v(kGoes + base) != 0) continue;
        takeFielder(0, v(kCatcher));
        takeRunner(1, base);
        bothTire();
        int32_t value = percent(near(against(ability(0, 0), ability(2, 1))) + 5);
        if (v(kLeads + base) == 1) value = percent(value - 3);
        if (v(kStrokeKind) == 7) value = percent(value - 3);
        outOf(value - 4 * v(kDrops), kSafeAt + 1 + base, kCloseAt + 1 + base);
        set(kThrowsTo + 1 + base, throwsTo());
    }
    catcherAgainstBatter();
    int32_t value = percent(near(against(ability(0, 0), ability(2, 1))) + 5);
    if (v(kBunts) == 1) value = percent(percent(value - 3) + random_.next() % 19 - 9);
    outOf(value - 4 * v(kDrops), kSafeAt, kCloseAt);
    set(kThrowsTo, throwsTo());
}

void MatchRules::runnersReturn() {
    for (int base = 2; base >= 0; --base) {
        if (v(kGoes + base) != 1) continue;
        takeFielder(0, v(kCatcher));
        takeRunner(1, base);
        bothTire();
        int32_t value = percent(near(against(ability(0, 0) + ability(5, 0), ability(2, 1) + ability(3, 1))) + 5);
        if (v(kLeads + base) == 1) value = percent(value + 5);
        outOf(value - 4 * v(kDrops), kSafeAt + base, kCloseAt + base);
    }
}

void MatchRules::forced() {
    const auto runs = [this](int flag) {
        takeFielder(1, v(kCatcher));
        bothTire();
        if (near(against(ability(2, 0), ability(0, 1))) >= 50) set(flag, 1);
    };
    if (v(kRunner + 1) != -1) {
        takeRunner(0, 1);
        runs(kForcedOut + 2);
    }
    if (v(kRunner) != -1 && (v(kRunner + 1) == -1 || v(kForcedOut + 2) == 1)) {
        takeRunner(0, 0);
        runs(kForcedOut + 1);
    }
    if (v(kBatterOut) == 0 && v(kNoForce) == 0 && (v(kRunner) == -1 || v(kForcedOut + 1) == 1)) {
        takeBatter(0);
        runs(kForcedOut);
    }
    takeFielder(0, v(kCatcher));
    if (v(kForcedOut + 2) == 1) takeRunner(1, 1);
    else if (v(kForcedOut + 1) == 1) takeRunner(1, 0);
    else if (v(kForcedOut) == 1) takeBatter(1);
    else return;
    bothTire();
    outOf(near(against(ability(0, 0), ability(2, 1))), kSafe, kClose);
}

void MatchRules::homeAndThird() {
    const auto runs = [this](int base) {
        takeRunner(0, base);
        takeFielder(1, v(kCatcher));
        bothTire();
        if (near(against(ability(2, 0), ability(0, 1))) >= 50) set(kThrownOut + base, 1);
    };
    if (v(kRunner + 2) != -1) runs(2);
    if (v(kRunner + 1) != -1 && (v(kRunner + 2) == -1 || v(kThrownOut + 2) == 1)) runs(1);
    takeFielder(0, v(kCatcher));
    // (The exe puts the runners of the first two into the fielder's slot.)
    if (v(kThrownOut + 2) == 1) takeRunner(1, 2);
    else if (v(kThrownOut + 1) == 1) takeRunner(0, 1);
    else if (v(kThrownOut) == 1) takeRunner(0, 0);
    else return;
    bothTire();
    outOf(near(against(ability(0, 0), ability(2, 1))), kSafe, kClose);
}

void MatchRules::secondThrow() {
    if (v(kThrown) != 0) return;
    set(kThrown, 1);
    const int32_t kind = v(kStrokeKind);
    if (kind < 4 || kind > 14) return;
    const int32_t catcher = v(kCatcher);
    switch (v(kStroke)) {
        case 0: case 1: case 4: case 6: case 7: case 10: case 12: case 13: case 16: set(kSpeed, 0); break;
        case 2: case 8: case 14: case 18: set(kSpeed, 3); break;
        case 3: case 9: case 15: set(kSpeed, 1); break;
        case 5: case 11: case 17: case 22: set(kSpeed, 2); break;
        case 19:
            if (catcher == 2 || catcher == 3) set(kSpeed, 4);
            break;
        case 20:
            if (catcher == 3) set(kSpeed, 1);
            else if (catcher == 4) set(kSpeed, 0);
            break;
        case 21:
            if (catcher == 4 || catcher == 5) set(kSpeed, 5);
            break;
        default: break;
    }
}

// ---- which

void MatchRules::run(int function) {
    switch (function) {
        case 1: return passedBall();
        case 2: return running();
        case 3: return throwKind();
        case 4: return stroke();
        case 25: return baseRunners();
        case 26: return runnersArrive();
        case 27: return runnersReturn();
        case 28: return forced();
        case 29: return homeAndThird();
        case 30: return secondThrow();
        default:
            if (function >= 8 && function <= 24) caught(function);
    }
}

void MatchRules::findPlayer(int side, int slot) {
    const int32_t player = v(slot + kSlotPlayer);
    const auto find = [&](int from, int into) {
        for (int i = 0; i < 9; ++i)
            if (v(i + from) == player) return set(slot + into, i);
    };
    find(kOrder + (side != 0 ? 9 : 0), kSlotOrder);
    find(kPosition + (side != 0 ? 9 : 0), kSlotPosition);
}

}  // namespace nyan::luca
