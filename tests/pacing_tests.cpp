// DisplayClock and framesDue on made-up displays: calls that come late at random, missed refreshes, other rates, stalls.
#include <cstdio>
#include <map>
#include <random>
#include <vector>

#include "nyan/render/display_clock.hpp"

using nyan::render::DisplayClock;
using nyan::render::framesDue;
using Time = DisplayClock::Time;

namespace {

int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if (!(cond)) {                                                  \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                 \
        }                                                               \
    } while (0)

Time at(double seconds) {
    return Time{} + std::chrono::duration_cast<Time::duration>(std::chrono::duration<double>(1000 + seconds));
}

struct Display {
    double hz, lateMs, missEvery = 0;
};

struct Result {
    double worstStep = 0;             // the largest a refresh's time was off the display's own, in refreshes
    double furthest = 0;              // the furthest the clock was from the real time, in refreshes
    std::map<int, int> refreshes;     // how many refreshes the game's frames were shown for
    int frames = 0;
    double seconds = 0;
};

// `seconds` of a game at `rate` frames a second. The first second is the clock's to find the beat.
Result run(const Display& d, double rate, double seconds, bool paced = true) {
    std::mt19937 random(5);
    std::exponential_distribution<double> late(1.0);
    const double period = 1 / d.hz;
    DisplayClock clock;
    clock.start(at(0));
    Result r;
    // (Frames due close to the calls: where their lateness counts.)
    double behind = 1 / rate - 0.0007, told = 0, last = 0;
    int since = 0, shown = 0;
    long previous = 0;
    for (long k = 1; k * period < seconds; ++k) {
        if (d.missEvery > 0 && k % static_cast<long>(d.missEvery) == 0) continue;
        const double now = k * period + (d.lateMs > 0 ? std::min(late(random) * d.lateMs / 1000, 0.45 * period) : 0);
        const double step = paced ? clock.advance(at(now)) : now - last;
        last = now;
        told += step;
        CHECK(step >= 0);
        behind += step;
        const int due = paced ? framesDue(behind, step, 1 / rate, clock.period(), since) : static_cast<int>(behind * rate);
        behind -= due / rate;
        if (k * period > 1) {
            r.worstStep = std::max(r.worstStep, std::abs(step / period - static_cast<double>(k - previous)));
            r.furthest = std::max(r.furthest, std::abs(told - now) / period);
            r.frames += due;
            shown += static_cast<int>(k - previous);
            if (due > 0) ++r.refreshes[shown], shown = 0;
        } else if (due > 0) {
            shown = 0;
        }
        previous = k;
    }
    r.seconds = seconds - 1;
    return r;
}

int oddFrames(const Result& r, int usual) {
    int n = 0;
    for (const auto& [refreshes, count] : r.refreshes)
        if (refreshes != usual) n += count;
    return n;
}

void testEven() {
    // Calls late by a millisecond on average, up to almost half a refresh: every refresh moves the time by the display's
    // own step, to a few hundredths, and the clock never leaves the real time by a refresh.
    for (const double hz : {59.94, 60.0, 90.0, 119.88, 120.0, 143.86, 144.0, 164.86, 240.0}) {
        for (const double rate : {55.0, 60.0}) {
            const Result r = run({hz, 1.0}, rate, 60);
            CHECK(r.worstStep < 0.08);
            CHECK(r.furthest < 0.6);
            CHECK(std::abs(r.frames - rate * r.seconds) <= 2);
        }
    }
}

void testBeat() {
    // A display that is a whole multiple of the game's rate, or a hair off it: each frame is shown for as many refreshes
    // as the last, but for the one that the hair adds up to now and then. By the calls' own times it is not.
    struct Case {
        double hz, rate;
        int each, odd;
    };
    for (const Case& c : {Case{60, 60, 1, 0}, Case{120, 60, 2, 0}, Case{59.94, 60, 1, 5}, Case{119.88, 60, 2, 9},
                          Case{164.86, 55, 3, 10}, Case{165, 55, 3, 0}, Case{110, 55, 2, 0}, Case{240, 60, 4, 0}}) {
        const Result paced = run({c.hz, 1.0}, c.rate, 60), raw = run({c.hz, 1.0}, c.rate, 60, false);
        std::printf("%.2f Hz, %.0f frames a second: %d odd frames in a minute, %d by the calls' times\n", c.hz, c.rate,
                    oddFrames(paced, c.each), oddFrames(raw, c.each));
        CHECK(oddFrames(paced, c.each) <= c.odd);
        CHECK(oddFrames(raw, c.each) > 50);
    }
    // Any other display: no frame is more than one refresh longer than another.
    for (const double hz : {90.0, 144.0, 75.0, 100.0}) {
        const Result r = run({hz, 1.0}, 60, 60);
        CHECK(r.refreshes.rbegin()->first - r.refreshes.begin()->first <= 1);
    }
}

void testMissed() {
    // One refresh missed, whatever the phase the frames fall at: the frames it owed come with the next, none stays owed.
    for (const auto& [hz, rate] : {std::pair{60.0, 60.0}, {120.0, 60.0}, {165.0, 55.0}, {240.0, 60.0}}) {
        for (int phase = 0; phase < 100; ++phase) {
            DisplayClock clock;
            clock.start(at(0));
            double behind = phase / 100.0 / rate, worst = 0;
            int since = 0, most = 0;
            for (int k = 1; k < 1000; ++k) {
                if (k == 600 + phase % 5) continue;
                const double step = clock.advance(at(k / hz));
                behind += step;
                const int due = framesDue(behind, step, 1 / rate, clock.period(), since);
                behind -= due / rate;
                if (k > 100) worst = std::max(worst, behind * rate), most = std::max(most, due);
            }
            CHECK(worst < 1 + 0.3 * rate / hz);
            CHECK(most <= 2);
        }
    }
    // One call more than half a refresh late: no frame falls on another refresh for it.
    for (const double hz : {60.0, 120.0, 180.0, 240.0}) {
        for (int phase = 0; phase < 100; ++phase) {
            DisplayClock clock;
            clock.start(at(0));
            double behind = phase / 100.0 / 60;
            int since = 0, shown = 0, odd = 0;
            for (int k = 1; k < 1000; ++k) {
                const double step = clock.advance(at((k + (k == 600 ? 0.6 : 0.0)) / hz));
                behind += step;
                const int due = framesDue(behind, step, 1 / 60.0, clock.period(), since);
                behind -= due / 60.0;
                ++shown;
                if (due == 0) continue;
                odd += k > 100 && (due != 1 || shown != static_cast<int>(hz / 60));
                shown = 0;
            }
            CHECK(odd == 0);
        }
    }
    // Pictures that take one refresh and two in turn have no beat between the two: each moves by its own time.
    for (const auto& [hz, few] : {std::pair{120.0, 1}, {144.0, 2}, {60.0, 1}}) {
        DisplayClock clock;
        clock.start(at(0));
        double now = 0, worst = 0;
        for (int k = 0; k < 3000; ++k) {
            const double step = (few + k % 2) / hz;
            now += step;
            worst = std::max(worst, std::abs(clock.advance(at(now)) - step));
        }
        CHECK(worst < 0.0001);
    }
    // Now and then a refresh passes with no call: the next one moves the time by two.
    const Result r = run({120, 0.5, 97}, 60, 60);
    CHECK(r.worstStep < 0.1);
    CHECK(std::abs(r.frames - 60 * r.seconds) <= 2);
}

void testChanges() {
    // The display's rate changes, the app is away, the calls lose their beat: the clock stays with the real time.
    std::mt19937 random(9);
    std::uniform_real_distribution<double> any(0.001, 0.02);
    DisplayClock clock;
    clock.start(at(0));
    double now = 0, told = 0;
    const auto call = [&](double after) {
        now += after;
        told += clock.advance(at(now));
        return std::abs(told - now);
    };
    double furthest = 0;
    for (int i = 0; i < 300; ++i) furthest = std::max(furthest, call(1 / 120.0));
    CHECK(furthest < 0.0005);
    for (int i = 0; i < 300; ++i) furthest = std::max(furthest, call(1 / 60.0));
    for (int i = 0; i < 300; ++i) furthest = std::max(furthest, call(1 / 120.0));
    for (int i = 0; i < 300; ++i) furthest = std::max(furthest, call(1 / 90.0));
    CHECK(furthest < 0.012);
    // (Each time the beat is found again within a third of a second, and the steps are even from then on.)
    for (const double hz : {164.86, 60.0, 120.0, 90.0}) {
        double worst = 0;
        for (int i = 0; i < 300; ++i) {
            const double before = told;
            call(1 / hz);
            if (i >= 60) worst = std::max(worst, std::abs((told - before) * hz - 1));
        }
        CHECK(worst < 0.05);
    }
    CHECK(std::abs(clock.period() - 1 / 90.0) < 1e-5);
    CHECK(call(7.5) < 1e-6);  // a stall is the real time, at once
    for (int i = 0; i < 300; ++i) CHECK(call(1 / 90.0) < 0.012);
    for (int i = 0; i < 3000; ++i) furthest = std::max(furthest, call(any(random)));
    CHECK(furthest < 0.03);
    CHECK(call(0) < 0.03);
}

}  // namespace

int main() {
    testEven();
    testBeat();
    testMissed();
    testChanges();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all pacing tests passed\n");
    return 0;
}
