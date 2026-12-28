// Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/battle_show.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "nyan/luca/exe_image.hpp"

namespace nyan::luca {

namespace battle_drum {

float moved(float place, float speed, int step, int count) {
    place -= static_cast<float>(step) * speed;
    if (place < 0.0f) place += static_cast<float>(count * kThing);
    return place;
}

float wayToStop(float step) {
    float way = 0.0f, speed = kFastest;
    do {
        way += step * speed;
        speed -= step * 0.125f;  // 0x7bf4c0
    } while (speed > 0.0f);
    return way;
}

int sixteenths(float place, float way) { return static_cast<int>(place + way) % kThing / 16; }

float slower(float speed, int step) {
    speed -= static_cast<float>(step * 16 - 1) / 120.0f;
    return speed < kSlowest ? kSlowest : speed;
}

bool stops(float speed, float place, int step) {
    if (speed > kSlowest) return false;
    return std::abs(static_cast<int>(place) % kThing) <= step * 2;
}

float edge(float place) { return static_cast<float>((static_cast<int>(place) + kThing / 2) / kThing * kThing); }

namespace {

// Half the width of the round picture at this line. The exe takes the tangent where an arc sine would have made it a circle, and
// rounds to a float after each step.
int half(int line) {
    const float height = static_cast<float>(std::abs(63 - line)) / 63.0f;
    const float angle = static_cast<float>(std::tan(static_cast<double>(height)));                  // 0x754560
    const float width = static_cast<float>(std::cos(static_cast<double>(angle))) * 63.0f;             // 0x752d50
    return static_cast<int>(std::fabs(width));
}

}  // namespace

std::vector<Line> lines(float gone, bool next) {
    std::vector<Line> out;
    const float left = static_cast<float>(kThing) - gone;
    if (!next) {
        for (int row = 0; static_cast<float>(row) < left; ++row) {
            const int k = half(row);
            const int v = static_cast<int>(static_cast<float>(row) + gone - 6.0f);
            out.push_back({3 - k, row - 6, static_cast<float>(63 - k), static_cast<float>(std::max(v, 0)), 2 * k});
        }
        return out;
    }
    for (int row = static_cast<int>(left); row < kThing; ++row) {
        const int k = half(row);
        out.push_back({3 - k, row, static_cast<float>(63 - k), static_cast<float>(row) - left, 2 * k});
    }
    return out;
}

}  // namespace battle_drum

int BattleLetters::left(int screenWidth) const {
    int width = 0;
    for (const Cut& cut : cuts) width += cut.w;
    if (gapBefore >= 0) width += kGap;
    return (screenWidth - width) / 2;
}

namespace {

int16_t shortAt(const ExeImage& exe, uint64_t address) { return static_cast<int16_t>(exe.u16(address)); }

BattleLetters::Cut cutAt(const ExeImage& exe, uint64_t address) {
    return {shortAt(exe, address), shortAt(exe, address + 2), shortAt(exe, address + 4), shortAt(exe, address + 6)};
}

BattleLetters lettersAt(const ExeImage& exe, uint64_t address, int count, int gapBefore) {
    BattleLetters out;
    out.gapBefore = gapBefore;
    for (int i = 0; i < count; ++i) out.cuts.push_back(cutAt(exe, address + 8 * static_cast<uint64_t>(i)));
    return out;
}

constexpr int32_t kEndOfShakes = -0x33333334;
constexpr int kMost = 64;  // of the entries of one table, in case an exe has no end where it should

std::vector<BattleShake> shakesAt(const ExeImage& exe, uint64_t address) {
    std::vector<BattleShake> out;
    for (int i = 0; i < kMost; ++i, address += 12) {
        const int32_t x = exe.i32(address);
        if (x == kEndOfShakes) break;
        out.push_back({x, exe.i32(address + 4), exe.i32(address + 8)});
    }
    return out;
}

// The keys up to the first that is the last, itself included, and all the parts they name.
BattleCuts cutsAt(const ExeImage& exe, uint64_t keys, uint64_t parts) {
    BattleCuts out;
    int most = -1;
    for (int i = 0; i < kMost; ++i, keys += 12) {
        Image::ListKey key;
        key.part = shortAt(exe, keys);
        key.x = shortAt(exe, keys + 2);
        key.y = shortAt(exe, keys + 4);
        key.ms = shortAt(exe, keys + 6);
        key.alpha = shortAt(exe, keys + 8);
        key.last = shortAt(exe, keys + 10);
        most = std::max<int>(most, key.part);
        out.keys.push_back(key);
        if (key.last != 0) break;
    }
    for (int i = 0; i <= most; ++i, parts += 12) {
        Image::ListPart part;
        part.anchorX = shortAt(exe, parts);
        part.anchorY = shortAt(exe, parts + 2);
        part.x = shortAt(exe, parts + 4);
        part.y = shortAt(exe, parts + 6);
        part.width = shortAt(exe, parts + 8);
        part.height = shortAt(exe, parts + 10);
        out.parts.push_back(part);
    }
    return out;
}

}  // namespace

BattleLook readBattleLook(const ExeImage& exe) {
    BattleLook look;
    look.letters = {lettersAt(exe, 0x804580, 6, -1), lettersAt(exe, 0x804550, 6, 4), lettersAt(exe, 0x804530, 4, -1), lettersAt(exe, 0x804500, 6, 4)};
    for (size_t i = 0; i < look.names.size(); ++i) look.names[i] = cutAt(exe, 0x895bd8 + 8 * i);
    for (size_t i = 0; i < look.ranks.size(); ++i) look.ranks[i] = cutAt(exe, 0x895b40 + 8 * i);
    look.victim = {shakesAt(exe, 0x8960d0), shakesAt(exe, 0x896088), shakesAt(exe, 0x896000)};
    look.ground = {shakesAt(exe, 0x895fb8), shakesAt(exe, 0x895f70), shakesAt(exe, 0x895ee8)};
    look.thing = shakesAt(exe, 0x895cc0);
    look.blow = cutsAt(exe, 0x89629c, 0x8962d8);
    look.strongBlow = cutsAt(exe, 0x896230, 0x89626c);
    look.sideBlow = cutsAt(exe, 0x896190, 0x8961d0);
    look.otherSideBlow = cutsAt(exe, 0x896190, 0x896200);
    look.burst = cutsAt(exe, 0x896124, 0x896160);
    look.hearts = cutsAt(exe, 0x895d08, 0x895e70);
    look.broken = cutsAt(exe, 0x895c60, 0x895c90);
    return look;
}

}  // namespace nyan::luca
