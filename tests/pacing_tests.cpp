// DisplayClock, framesDue, PresentPlan and RefreshBeat on made-up displays: calls that come late at random, missed
// refreshes, slow pictures, other rates, stalls.
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <vector>

#include "nyan/render/display_clock.hpp"
#include "nyan/render/present_plan.hpp"

using nyan::render::DisplayClock;
using nyan::render::framesDue;
using nyan::render::PresentPlan;
using nyan::render::RefreshBeat;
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

double secondsOf(Time t) {
    return std::chrono::duration<double>(t.time_since_epoch()).count() - 1000;
}

void testKeptPeriod() {
    // Pictures that miss refreshes for a while are not another display: its period stays known through them, stated or
    // measured, and the even steps are back within a few calls of the last miss.
    for (const bool stated : {false, true}) {
        for (const double hz : {90.0, 120.0, 144.0, 165.0}) {
            std::mt19937 random(3);
            DisplayClock clock;
            clock.start(at(0));
            if (stated) clock.setKnownPeriod(1 / hz);
            double now = 0, told = 0, worst = 0, after = 0;
            int others = 0, sinceMiss = 0;
            for (int k = 0; k < 6000; ++k) {
                // Every 5 seconds or so a second in which pictures take one refresh or two, or 1.8 without a beat.
                const bool rough = k > 600 && k % 600 < 120;
                const double took = !rough ? 1 : k % 1200 < 600 ? 1.0 + random() % 2 : 1.8;
                now += took / hz;
                const double step = clock.advance(at(now));
                told += step;
                worst = std::max(worst, std::abs(told - now) * hz);
                sinceMiss = took == 1 ? sinceMiss + 1 : 0;
                if (k > 40 && std::abs(clock.period() * hz - 1) > 0.04) ++others;
                if (k > 40 && sinceMiss > 12) after = std::max(after, std::abs(step * hz - 1));
            }
            CHECK(others == 0);
            CHECK(after < 0.1);
            CHECK(worst < 1);
        }
    }
    // A stated period is there from the first call on, and gives way to calls that come steadily at another rate: faster
    // ones at once, slower ones that are no multiple of it once they have lasted.
    DisplayClock clock;
    clock.start(at(0));
    clock.setKnownPeriod(1 / 60.0);
    double now = 0;
    const auto calls = [&](double hz, int n) {
        for (int i = 0; i < n; ++i) clock.advance(at(now += 1 / hz));
        return 1 / clock.period();
    };
    CHECK(std::abs(calls(60, 1) - 60) < 0.01);
    CHECK(std::abs(calls(165, 60) - 165) < 1);
    CHECK(std::abs(calls(165, 600) - 165) < 0.1);
    clock.setKnownPeriod(1 / 165.0);
    CHECK(std::abs(calls(165, 20) - 165) < 0.1);
    CHECK(std::abs(calls(60, 60) - 165) < 0.1);
    CHECK(std::abs(calls(60, 200) - 60) < 0.1);
    // A display drawn at half its rate is still that display.
    clock.setKnownPeriod(1 / 120.0);
    CHECK(std::abs(calls(60, 1000) - 120) < 0.1);
    // Calls that never wait (no vertical sync): the time told stays the real one.
    double told = 0;
    const double from = now;
    for (int i = 0; i < 20000; ++i) told += clock.advance(at(now += 0.0007));
    CHECK(std::abs(told - (now - from)) < 0.02);
}

// A display and the system before it, as Android has them: a picture is begun, drawn by the processor, then by the
// graphics chip (one at a time), and shown at the first refresh after it is finished and its asked time has come, one a
// refresh. Its buffer is free again when the next picture is shown.
struct Device {
    double hz = 90, cpu = 0.002, compose = 0.012, told = 0.012;
    std::function<double(int)> gpu = [](int) { return 0.006; };
    std::function<double(double)> rate;      // the display's rate at a time, where it changes
    std::function<double(int)> away;         // time lost before picture k
    int buffers = 5;
    double wakeLateMs = 0.3;
    bool feedback = true, drawnKnown = true;
    bool leavesOut = false;                  // a late picture is never shown where the next one is ready too (Android 11-)
    double phaseError = 0;                   // the refreshes less where the system says they are, in refreshes
};

struct Shown {
    double begun, meant, shown, step, lead;
};

std::vector<Shown> present(const Device& d, double seconds) {
    std::mt19937 random(7);
    std::exponential_distribution<double> late(1.0);
    PresentPlan plan;
    DisplayClock clock;
    clock.start(at(0));
    struct Drawn { double begun, meant, buffer, done, shown; bool leftOut = false; };
    std::vector<Drawn> all;
    std::vector<Shown> out;
    std::vector<double> refreshes;
    for (double t = -0.0531; t < seconds + 2; t += 1 / (d.rate ? d.rate(t) : d.hz)) refreshes.push_back(t);
    const auto refreshAfter = [&](double t) { return std::upper_bound(refreshes.begin(), refreshes.end(), t) - refreshes.begin(); };
    size_t reported = 0;
    double now = 0, toldAt = -1;
    for (int k = 0; now < seconds; ++k) {
        if (d.away) now += d.away(k);
        // No more than two pictures under way at the graphics chip.
        if (k >= 2) now = std::max(now, all[k - 2].done);
        if (now - toldAt > 0.2) {
            const size_t i = refreshAfter(now);
            const double p = refreshes[i] - refreshes[i - 1];
            plan.display(at(refreshes[i] - d.phaseError * p), p, d.told);
            toldAt = now;
        }
        for (; reported < all.size() && all[reported].shown + 0.002 < now; ++reported) {
            const Drawn& r = all[reported];
            PresentPlan::Report report{at(r.begun), at(r.meant), {}, {}, {}};
            if (d.drawnKnown) report.done = at(r.done), report.buffer = at(r.buffer);
            if (d.feedback && !r.leftOut) report.shown = at(r.shown);
            plan.report(report);
        }
        CHECK(plan.known(at(now)));
        now = std::max(now, secondsOf(plan.begin()) + std::min(late(random) * d.wakeLateMs / 1000, 0.004));
        const auto picture = plan.next(at(now));
        Drawn r{now, secondsOf(picture.shown), 0, 0, 0};
        const double step = clock.show(at(now), picture.shown, picture.period);
        CHECK(k == 0 || std::abs(step - (r.meant - all[k - 1].meant)) < 1e-6);
        CHECK(std::abs(clock.period() - picture.period) < 1e-9);
        r.buffer = k >= d.buffers ? all[k - d.buffers + 1].shown : 0;
        const double drawn = std::max(now + d.cpu, r.buffer);
        r.done = std::max(drawn, k ? all[k - 1].done : 0) + d.gpu(k);
        size_t i = refreshAfter(r.done + d.compose);
        const double p = refreshes[i] - refreshes[i - 1];
        while (refreshes[i] < r.meant - 0.5 * p || (k && refreshes[i] < all[k - 1].shown + 0.5 * p)) ++i;
        r.shown = refreshes[i];
        if (d.leavesOut && k) {
            Drawn& before = all[k - 1];
            const double there = before.shown + 0.5 * p;
            if (before.shown > before.meant + 0.5 * p && r.done + d.compose <= before.shown && r.meant <= there) {
                before.leftOut = true;
                r.shown = before.shown;
            }
        }
        out.push_back({r.begun, r.meant, r.shown, step, plan.lead()});
        all.push_back(r);
        now = drawn;
    }
    return out;
}

struct Seen {
    int pictures = 0, wrong = 0;      // steps that were not the display's own interval
    std::map<int, int> refreshes;     // how many refreshes each picture was shown for
    double latency = 0, most = 0, least = 1, longest = 0;
};

Seen look(const std::vector<Shown>& all, double hz, double from, double to = 1e9) {
    Seen s;
    for (size_t k = 1; k < all.size(); ++k) {
        if (all[k].begun < from || all[k].begun > to) continue;
        const double interval = all[k].shown - all[k - 1].shown;
        ++s.pictures;
        s.wrong += std::abs(all[k].step - interval) * hz > 0.2;
        ++s.refreshes[static_cast<int>(std::round(interval * hz))];
        s.latency += all[k].shown - all[k].begun;
        s.longest = std::max(s.longest, all[k].shown - all[k].begun);
        s.most = std::max(s.most, all[k].lead), s.least = std::min(s.least, all[k].lead);
    }
    s.latency /= std::max(1, s.pictures);
    return s;
}

void say(const char* what, double hz, const Seen& s) {
    std::printf("%s, %.0f Hz: %d pictures, %d wrong steps, latency %.1f ms, shown for", what, hz, s.pictures, s.wrong,
                s.latency * 1000);
    for (const auto& [n, count] : s.refreshes) std::printf(" %d:%d", n, count);
    std::printf(", lead %.1f to %.1f ms\n", s.least * 1000, s.most * 1000);
}

void testPlan() {
    for (const double hz : {60.0, 90.0, 120.0, 144.0, 165.0}) {
        const double p = 1 / hz;
        // Pictures that take less than a refresh: one each, meant for the refresh it is shown at, soon after its begin.
        Device d;
        d.hz = hz;
        d.gpu = [p](int k) { return (0.5 + 0.1 * (k % 3)) * p; };
        d.wakeLateMs = 0.7;
        if (hz > 130) d.buffers = 6;  // (Android gives more of them the more refreshes a picture is under way.)
        Seen s = look(present(d, 30), hz, 1);
        say("light", hz, s);
        CHECK(s.wrong == 0 && s.refreshes.size() == 1 && s.refreshes.count(1));
        CHECK(s.latency < 0.002 + 0.7 * p + 0.012 + 1.6 * p + 0.005);
        // Without reports from the display, and without any: the same.
        d.feedback = false;
        s = look(present(d, 30), hz, 1);
        CHECK(s.wrong == 0 && s.refreshes.size() == 1);
        d.drawnKnown = false;
        s = look(present(d, 30), hz, 1);
        CHECK(s.wrong == 0 && s.refreshes.size() == 1);
        // Two passes on every other refresh, as where the game steps.
        d.feedback = d.drawnKnown = true;
        d.gpu = [p](int k) { return k % 2 ? 1.2 * p : 0.6 * p; };
        s = look(present(d, 30), hz, 2);
        say("uneven", hz, s);
        CHECK(s.wrong == 0 && s.refreshes.size() == 1);
        // Overloaded: 20 ms a picture on 90 Hz, and the like. The steps are the display's own intervals all the same, no
        // picture is shown for more than a refresh longer than another, and the graphics chip is kept busy.
        for (const double load : {1.1, 1.5, 1.8, 2.5}) {
            d.gpu = [p, load](int k) { return load * p * (1 + 0.02 * (k % 5 - 2)); };
            s = look(present(d, 30), hz, 2);
            say("overloaded", hz, s);
            CHECK(s.wrong <= 2);
            CHECK(s.refreshes.rbegin()->first - s.refreshes.begin()->first <= 1);
            CHECK(s.pictures > 0.97 * 28 * hz / load);
            CHECK(s.most - s.least < 0.6 * p);
        }
    }
}

void testPlanTrouble() {
    for (const double hz : {60.0, 90.0, 120.0, 165.0}) {
        const double p = 1 / hz;
        // Bursts of slow pictures: right again after each, and the lead comes down again.
        Device d;
        d.hz = hz;
        d.gpu = [p](int k) { return k % 1500 >= 1000 && k % 1500 < 1010 ? 2.2 * p : 0.6 * p; };
        std::vector<Shown> all = present(d, 40);
        Seen s = look(all, hz, 2);
        say("bursts", hz, s);
        CHECK(s.wrong < 6 * (40 * hz / 1500 + 1));
        CHECK(std::abs((all.back().meant - all.back().shown)) < 0.1 * p);
        // One slow picture now and then does not move the lead.
        d.gpu = [p](int k) { return k % 400 == 399 ? 1.4 * p : 0.6 * p; };
        s = look(present(d, 40), hz, 2);
        say("one slow", hz, s);
        CHECK(s.most - s.least < 0.6 * p);
        CHECK(s.wrong <= 2 * (40 * hz / 400));
        // The system needs longer than it says: learnt from the display's times, once.
        d.gpu = [p](int) { return 0.5 * p; };
        d.compose = d.told + 1.3 * p;
        all = present(d, 60);
        s = look(all, hz, 0);
        say("slow to show", hz, s);
        CHECK(s.wrong <= 40);
        CHECK(look(all, hz, 3, 7).wrong == 0);
        d.compose = d.told;
        // The refreshes are not where the system says: found from the pictures' times.
        for (const double error : {-0.4, 0.3, 0.45}) {
            d.phaseError = error;
            all = present(d, 20);
            s = look(all, hz, 1);
            CHECK(s.wrong == 0 && s.refreshes.size() == 1);
            CHECK(std::abs(all.back().meant - all.back().shown) < 0.02 * p);
        }
        d.phaseError = 0;
        // Few buffers: the lead does not run away waiting for them.
        for (const int buffers : {3, 4}) {
            d.buffers = buffers;
            s = look(present(d, 30), hz, 2);
            say("few buffers", hz, s);
            CHECK(s.wrong <= 8);
            CHECK(s.most < 0.002 + 0.012 + 3 * p + 0.005);
        }
        d.buffers = 5;
        // Away for a time: the first picture back moves by it, the rest as before.
        d.away = [](int k) { return k == 500 ? 7.5 : k == 900 ? 0.18 : 0.0; };
        all = present(d, 40);
        s = look(all, hz, 1);
        CHECK(s.wrong <= 1);
        CHECK(std::abs(all[500].step - (all[500].shown - all[499].shown)) < 0.6 * p);
        CHECK(all[500].step > 7.4);
    }
    // A picture left out gives its buffer back together with another's. That is not taken for fewer buffers for good: the
    // pictures come one a refresh again.
    for (const double hz : {60.0, 90.0, 120.0}) {
        Device d;
        d.hz = hz;
        d.leavesOut = true;
        d.gpu = [hz](int) { return 0.6 / hz; };
        d.compose = d.told + 1.3 / hz;
        const Seen s = look(present(d, 60), hz, 3);
        say("left out", hz, s);
        CHECK(s.wrong <= 20);
        CHECK(s.pictures > 0.995 * 57 * hz);
    }
    // The display changes its rate: followed as soon as it is told, a fifth of a second later here.
    Device d;
    d.rate = [](double t) { return t < 10 ? 120.0 : t < 20 ? 60.0 : t < 30 ? 90.0 : 120.0; };
    d.gpu = [](int) { return 0.004; };
    const std::vector<Shown> all = present(d, 40);
    for (const auto& [from, hz] : {std::pair{1.0, 120.0}, {10.5, 60.0}, {20.5, 90.0}, {30.5, 120.0}}) {
        const Seen s = look(all, hz, from, from + 8);
        say("another rate", hz, s);
        CHECK(s.wrong == 0 && s.refreshes.size() == 1);
    }
    for (const Shown& s : all) CHECK(std::abs(s.meant - s.shown) < 0.3);
    // Told and not told by turns (the app left and come back to): no time is lost or won by it.
    {
        DisplayClock clock;
        clock.start(at(0));
        double told = 0, now = 0;
        for (int k = 0; k < 9000; ++k) {
            now += k % 300 == 299 ? 0.4 : 1 / 90.0;
            told += k / 150 % 2 ? clock.show(at(now), at(now + 0.03), 1 / 90.0) : clock.advance(at(now));
        }
        CHECK(std::abs(told - now) < 0.1);
    }
    // Nothing told, or long ago: not known.
    PresentPlan plan;
    CHECK(!plan.known(at(0)));
    plan.display(at(1), 1 / 90.0, 0.01);
    CHECK(plan.known(at(1.5)) && !plan.known(at(5)));
}

void testPlannedFrames() {
    // The game's frames on planned pictures (smooth motion off): as even as by the calls, from the first second on.
    for (const auto& [hz, rate, each] : {std::tuple{60.0, 60.0, 1}, {120.0, 60.0, 2}, {165.0, 55.0, 3}, {90.0, 60.0, 0}, {144.0, 60.0, 0}}) {
        Device d;
        d.hz = hz;
        d.gpu = [](int) { return 0.003; };
        const std::vector<Shown> all = present(d, 60);
        std::map<int, int> refreshes;
        double behind = 0;
        int since = 0, shown = 0, frames = 0;
        for (const Shown& s : all) {
            behind += s.step;
            const int due = framesDue(behind, s.step, 1 / rate, 1 / hz, since);
            behind -= due / rate;
            ++shown;
            if (s.begun < 1) {
                if (due) shown = 0;
                continue;
            }
            frames += due;
            if (due) ++refreshes[shown], shown = 0;
        }
        CHECK(std::abs(frames - 59 * rate) <= 2);
        if (each) CHECK(refreshes.size() == 1 && refreshes.begin()->first == each);
        else CHECK(refreshes.rbegin()->first - refreshes.begin()->first <= 1);
    }
}

void testRefreshBeat() {
    // Four consecutive refreshes looked at every fifth of a second, told with some error, some of them missed.
    std::mt19937 random(11);
    std::uniform_real_distribution<double> error(-0.00004, 0.00004);
    for (const double hz : {60.0, 90.0, 120.0, 144.0, 165.0}) {
        RefreshBeat beat;
        long k = 0;
        for (int run = 0; run < 100; ++run) {
            for (int i = 0; i < 4; ++i) {
                k += run > 3 && random() % 10 == 0 ? 2 : 1;
                beat.add(at(k / hz + error(random)));
            }
            if (run > 0) CHECK(std::abs(beat.period() * hz - 1) < 0.02);
            k += static_cast<long>(0.2 * hz);
        }
        CHECK(std::abs(beat.period() * hz - 1) < 0.004);
        // Half the rate, and back.
        double t = k / hz;
        for (const double other : {hz / 2, hz, hz * 0.75}) {
            for (int run = 0; run < 4; ++run, t += 0.2)
                for (int i = 0; i < 4; ++i) beat.add(at(t += 1 / other));
            CHECK(std::abs(beat.period() * other - 1) < 0.004);
        }
        // Where the system says when the next one is, one look is enough.
        beat.add(at(t + 1), 1 / 80.0);
        CHECK(std::abs(beat.period() * 80 - 1) < 1e-6);
    }
}

// Without smooth motion the clock goes by the calls alone: what the host tells of the display changes nothing, and nothing
// is kept from when smooth motion was on.
void testNotRemembering() {
    std::mt19937 random(11);
    std::uniform_real_distribution<double> part(0, 1);
    DisplayClock plain, told;
    plain.remember(false);
    told.remember(false);
    plain.start(at(0));
    told.start(at(0));
    double t = 0;
    for (int i = 0; i < 4000; ++i) {
        t += (part(random) < 0.1 ? 2 : 1) / 90.0 + 0.002 * part(random);
        if (i % 40 == 0) told.setKnownPeriod(i % 80 ? 1 / 60.0 : 1 / 120.0);
        CHECK(plain.advance(at(t)) == told.advance(at(t)));
        CHECK(plain.period() == told.period());
    }
    // On, with every picture told its refresh, then off again: the calls are measured anew.
    told.remember(true);
    for (int i = 0; i < 100; ++i, t += 1 / 60.0) told.show(at(t), at(t + 0.03), 1 / 60.0);
    told.remember(false);
    CHECK(told.period() == 0);
    t -= 1 / 60.0;  // (the last call's time)
    for (int i = 0; i < 100; ++i) told.advance(at(t += 1 / 90.0));
    CHECK(std::abs(told.period() * 90 - 1) < 0.001);
}

}  // namespace

int main() {
    testNotRemembering();
    testEven();
    testBeat();
    testMissed();
    testChanges();
    testKeptPeriod();
    testPlan();
    testPlanTrouble();
    testPlannedFrames();
    testRefreshBeat();
    if (failures) {
        std::printf("%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("all pacing tests passed\n");
    return 0;
}
