// What the batting practice asks of its page: sounds, and the black that lies over the field between two throws. LITBUS_WIN32.exe.

#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

// 0x5a8ec0. The request is taken, whether or not it has a sound.
Sound Field::takeSound() {
    const int request = soundRequest;
    soundRequest = 0;
    // By the request; the first three as loud as it says, 30 and 38 are heard on and on and get their place in +5ad0.
    static constexpr int kSounds[] = {0,       0x314c3, 0x314c4, 0x314c5, 0x314e4, 0x314e5, 0x314da, 0x314db, 0x314dc, 0x314dd,
                                      0x314df, 0x314c0, 0x314c1, 0x314c2, 0x314cc, 0x314c9, 0x314d1, 0x314d2, 0x314d3, 0x314d4,
                                      0x314d5, 0x314d0, 0x314d9, 0x314e1, 0x314e2, 0x314d8, 0x314cd, 0x314c6, 0x314c7, 0x314c8,
                                      0x314d7, 0x314ce, 0x314e0, 0x314cf, 0x314e3, 0x314de, 0x314ca, 0x314cb};
    if (request == 38) {
        loopB = soundVolume;
        const int which = random.between(0, 14);
        return {which == 0 ? 0x3152b : 0x3151c + which, loopB, 2};
    }
    if (request <= 0 || request > 37) return {};
    if (request == 30) {
        loopA = soundVolume;
        return {kSounds[request], loopA, 1};
    }
    return {kSounds[request], request <= 3 ? soundVolume : 255, -1};
}

// 0x5a6af0, when the page is drawn: +492c goes from 1 (opens), 4 (closes) and 7 (black for a moment) to 0 by itself. `frames`: of
// 1/60 s since the last picture; two of the steps count them, the others count pictures.
void Field::stepCurtain(int frames) {
    if (host.pageAbove()) return;
    const auto fade = [](int count, int length, bool in) {
        const float full = static_cast<float>(count * (in ? 255 : -255)) / static_cast<float>(length);
        if (count < 1) return in ? 0 : 255;
        if (count >= length) return in ? 255 : 0;
        return static_cast<int>(in ? full + 0.0f : full + 255.0f);
    };
    switch (request) {
        case 1:
            requestCount = 0;
            curtain = {true, 255};
            request = 2;
            return;
        case 2:
            curtain = {true, fade(requestCount, 100, false)};
            requestCount += frames;
            if (100 < requestCount) {
                curtain = {false, 255};
                request = 3;
            }
            return;
        case 4:
            requestCount = 0;
            request = 5;
            return;
        case 5:
            curtain = {true, fade(requestCount, 100, true)};
            if (100 < ++requestCount) {
                curtain = {false, 255};
                request = 6;
            }
            return;
        case 6:
            host.hideWords();
            request = 0;
            return;
        case 3:
        case 11: request = 0; return;
        case 7:
            requestCount = 0;
            request = 8;
            return;
        case 8:
            blink = {true, fade(requestCount, 30, true)};
            if (30 < ++requestCount) {
                requestCount = 0;
                request = 9;
            }
            return;
        case 9:
            requestCount += frames;
            if (0 < requestCount) {
                requestCount = 0;
                request = 10;
            }
            return;
        case 10:
            blink = {true, fade(requestCount, 30, false)};
            if (30 < ++requestCount) {
                blink = {false, 255};
                request = 11;
            }
            return;
        default: return;
    }
}

void bookGains(const ReadVariable& read, const WriteVariable& write, const std::function<bool(int)>& present, int ability, int who) {
    constexpr int kDay = 0x1773, kWon = 0x17bc, kHas = 0x1f6f, kPerAbility = 15;
    const int first = who < 0 ? 0 : who, last = who < 0 ? kTeam - 1 : who;
    for (int i = first; i <= last; ++i) {
        if (read(kDay) == 20 && !present(i)) continue;
        for (int a = ability < 0 ? 0 : ability; a <= (ability < 0 ? 6 : ability); ++a) {
            const int won = kWon + i + kPerAbility * a, has = kHas + i + kPerAbility * a;
            if (const int32_t points = read(won); points >= 0) write(has, read(has) + points);
            write(won, 0);
        }
    }
}

}  // namespace nyan::luca::practice
