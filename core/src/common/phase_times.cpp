#include "nyan/common/phase_times.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>
#include <thread>
#include <utility>
#ifdef __ANDROID__
#include <android/log.h>
#include <sys/system_properties.h>
#endif

namespace nyan {
namespace {

constexpr std::array<const char*, PhaseTimes::Count> kNames = {"step", "emote", "load", "look", "draw", "pose", "picture"};
using Phases = std::array<double, PhaseTimes::Count>;

int interval() {
#ifdef __ANDROID__
    char v[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.nyan.times", v) > 0 ? std::atoi(v) : 0;
#else
    const char* v = std::getenv("NYAN_TIMES");
    return v ? std::atoi(v) : 0;
#endif
}

int every() {
    static const int n = interval();
    return n;
}

void print(const std::string& line) {
#ifdef __ANDROID__
    __android_log_print(ANDROID_LOG_INFO, "nyanroid", "%s", line.c_str());
#else
    std::fprintf(stderr, "%s\n", line.c_str());
#endif
}

struct State {
    int every = nyan::every();
    std::thread::id thread = std::this_thread::get_id();
    int now = -1;       // the phase running
    double since = 0;   // when it was last counted
    Phases frame{}, sum{}, worst{};
    std::chrono::steady_clock::time_point began;  // the outermost phase
    double wall = 0, worstWall = 0;               // the frame's time by the clock, waits included
    double worstTotal = -1;
    uint64_t worstFrame = 0;
    int frames = 0;
    bool started = false;  // the first picture's frame holds the start (or a skip): not counted
};

State& state() {
    static State s;
    return s;
}

// The thread's CPU time: other programs on a busy machine don't count.
double cpuMs() {
    timespec t{};
#ifdef CLOCK_THREAD_CPUTIME_ID
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
#else
    timespec_get(&t, TIME_UTC);
#endif
    return static_cast<double>(t.tv_sec) * 1e3 + static_cast<double>(t.tv_nsec) / 1e6;
}

void turn(State& s, int to) {
    const double t = cpuMs();
    if (s.now < 0) s.began = std::chrono::steady_clock::now();
    if (to < 0) s.wall += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s.began).count();
    if (s.now >= 0) s.frame[static_cast<size_t>(s.now)] += t - s.since;
    s.now = to;
    s.since = t;
}

struct Start {
    std::chrono::steady_clock::time_point began, last;
    double cpu = 0;
    std::string parts;
    bool running = false;
};

Start& start() {
    static Start s;
    return s;
}

std::string list(const Phases& p, double by) {
    std::string out;
    for (size_t i = 0; i < p.size(); ++i) {
        char b[48];
        std::snprintf(b, sizeof b, " %s %.3f", kNames[i], p[i] / by);
        out += b;
    }
    return out;
}

}  // namespace

bool PhaseTimes::on() { return state().every > 0; }

PhaseTimes::Scope::Scope(Phase p) {
    State& s = state();
    if (s.every <= 0 || s.thread != std::this_thread::get_id()) {
        outer_ = -2;
        return;
    }
    outer_ = s.now;
    turn(s, p);
}

PhaseTimes::Scope::~Scope() {
    if (outer_ != -2) turn(state(), outer_);
}

void PhaseTimes::frameDone(uint64_t frame) {
    State& s = state();
    if (s.every <= 0) return;
    if (!std::exchange(s.started, true)) {
        if (Start& st = start(); st.running) {
            startPart("first picture");
            st.running = false;
            char total[48];
            std::snprintf(total, sizeof total, "start: %.1f ms:", std::chrono::duration<double, std::milli>(st.last - st.began).count());
            print(total + st.parts);
        }
        s.frame = {}, s.wall = 0;
        return;
    }
    double total = 0;
    for (size_t i = 0; i < s.frame.size(); ++i) s.sum[i] += s.frame[i], total += s.frame[i];
    if (total > s.worstTotal) s.worstTotal = total, s.worst = s.frame, s.worstFrame = frame;
    s.worstWall = std::max(s.worstWall, s.wall);
    s.frame = {}, s.wall = 0;
    if (++s.frames < s.every) return;
    double all = 0;
    for (double v : s.sum) all += v;
    char head[96], mid[96];
    std::snprintf(head, sizeof head, "times to frame %llu: mean %.3f ms:", static_cast<unsigned long long>(frame), all / s.frames);
    std::snprintf(mid, sizeof mid, " | worst by the clock %.1f, worst %.3f at %llu:", s.worstWall, s.worstTotal, static_cast<unsigned long long>(s.worstFrame));
    const std::string line = head + list(s.sum, s.frames) + mid + list(s.worst, 1);
    print(line);
    s.sum = {}, s.worstTotal = -1, s.worstWall = 0, s.frames = 0;
}

void PhaseTimes::startBegins() {
    if (every() <= 0) return;
    Start& s = start();
    s = {};
    s.running = true;
    s.began = s.last = std::chrono::steady_clock::now();
    s.cpu = cpuMs();
}

void PhaseTimes::startPart(const char* name) {
    Start& s = start();
    if (!s.running) return;
    const auto now = std::chrono::steady_clock::now();
    const double cpu = cpuMs();
    char b[96];
    std::snprintf(b, sizeof b, " %s %.1f (%.1f)", name, std::chrono::duration<double, std::milli>(now - s.last).count(), cpu - s.cpu);
    s.parts += b;
    s.last = now, s.cpu = cpu;
}

}  // namespace nyan
