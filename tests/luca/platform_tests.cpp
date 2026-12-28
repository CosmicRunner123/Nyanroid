// What stands between the engine and the app: the sound output, the display's time and the numbers of a movie. The sounds
// here are made up; loops of real Ogg files and real movies are looked at in the tests on the games.

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <vector>

#include "check.hpp"
#include "nyan/audio/mixer.hpp"
#include "nyan/luca/display_time.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/movie_player.hpp"
#include "nyan/luca/sound_output.hpp"

namespace luca_tests {

using namespace nyan;
using namespace nyan::luca;

namespace {

constexpr double kPi = 3.14159265358979323846;

bool near(double a, double b, double by) { return std::fabs(a - b) <= by; }

// ---- change of rates ------------------------------------------------------------------------------------------------

// A tone from one rate to another, put in and taken out in pieces of odd sizes, against the tone itself.
void tone(int from, int to, double hertz, double off) {
    Resampler r(from, to, 2);
    const int frames = from / 5;
    std::vector<float> in(static_cast<size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        in[static_cast<size_t>(i) * 2] = static_cast<float>(0.5 * std::sin(2 * kPi * hertz * i / from));
        in[static_cast<size_t>(i) * 2 + 1] = 0.25f;  // silence that isn't at 0: it must not tremble
    }
    std::vector<float> out, block(2 * 777);
    int put = 0;
    while (true) {
        const int n = std::min(frames - put, 331);
        if (n > 0) r.push(in.data() + put * 2, n);
        else r.finish();
        put += n;
        for (int got; (got = r.pull(block.data(), 777)) > 0;) out.insert(out.end(), block.begin(), block.begin() + got * 2);
        if (n == 0) break;
    }
    // As long as the sound: every output frame that lies before the end of the last input frame.
    const auto expected = static_cast<size_t>((static_cast<int64_t>(frames) * to + from - 1) / from);
    CHECK_EQ(out.size() / 2, expected);
    double most = 0, side = 0;
    // The ends are cut off sharply, which no filter can follow.
    for (size_t i = 60; i + 60 < out.size() / 2; ++i) {
        most = std::max(most, std::fabs(out[i * 2] - 0.5 * std::sin(2 * kPi * hertz * static_cast<double>(i) / to)));
        side = std::max(side, std::fabs(out[i * 2 + 1] - 0.25));
    }
    CHECK(most < off);
    CHECK(side < 1e-6);
}

void resampling() {
    tone(44100, 48000, 1000, 1e-4);  // nothing comes late: output frame 0 is input frame 0
    tone(44100, 48000, 15000, 1e-3);
    tone(48000, 44100, 1000, 1e-4);
    tone(44100, 96000, 5000, 1e-4);
    tone(96000, 48000, 5000, 1e-4);
    tone(44056, 48000, 1000, 1e-3);  // more places between two frames than the table has rows
    // What the lower rate can't hold is gone instead of coming back as another tone.
    Resampler r(96000, 48000, 1);
    std::vector<float> in(9600), out(4800);
    for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<float>(std::sin(2 * kPi * 35000 * static_cast<double>(i) / 96000));
    r.push(in.data(), 9600);
    const int n = r.pull(out.data(), 4800);
    CHECK(n > 4700);
    double most = 0;
    for (int i = 60; i < n - 60; ++i) most = std::max(most, static_cast<double>(std::fabs(out[static_cast<size_t>(i)])));
    CHECK(most < 1e-3);
    // Equal rates: the very same numbers.
    Resampler same(48000, 48000, 1);
    same.push(in.data(), 500);
    CHECK_EQ(same.pull(out.data(), 4800), 500);
    CHECK(std::equal(out.begin(), out.begin() + 500, in.begin()));
}

// ---- the mixer ------------------------------------------------------------------------------------------------------

// Frame n is n / 65536 on the left; on the right the same below 0.
class Ramp final : public SampleSource {
public:
    Ramp(int frames, int rate = 48000, int channels = 2) : frames_(frames), rate_(rate), channels_(channels) {}
    int rate() const override { return rate_; }
    int channels() const override { return channels_; }
    int read(float* out, int frames) override {
        const int n = std::min(frames, frames_ - at_);
        if (n <= 0) return -1;
        for (int i = 0; i < n; ++i) {
            *out++ = value(at_ + i);
            if (channels_ == 2) *out++ = -value(at_ + i);
        }
        at_ += n;
        return n;
    }
    static float value(int i) { return static_cast<float>(i) / 65536.0f; }

private:
    int frames_, rate_, channels_;
    int at_ = 0;
};

// Has nothing for the first few times it is asked.
class Late final : public SampleSource {
public:
    explicit Late(int times) : times_(times) {}
    int rate() const override { return 48000; }
    int channels() const override { return 1; }
    int read(float* out, int frames) override {
        if (times_-- > 0) return 0;
        std::fill_n(out, frames, 0.5f);
        return frames;
    }

private:
    int times_;
};

void mixing() {
    SoundMixer m(48000);
    std::vector<float> out(960 * 2);
    const int a = m.start(std::make_unique<Ramp>(5000));
    CHECK(a != 0);
    // Nothing of it before its first level, and then from its first sample on, at that level at once.
    m.prepare(960);
    m.mix(out.data(), 960);
    CHECK(std::all_of(out.begin(), out.end(), [](float v) { return v == 0.0f; }));
    CHECK(!m.running(a) && !m.ended(a));
    CHECK_EQ(m.playedMilliseconds(a), 0.0);
    m.setPlainLevel(a, 1.0f);
    m.prepare(960);
    m.mix(out.data(), 960);
    bool right = true;
    for (int i = 0; i < 960; ++i) {
        right &= out[static_cast<size_t>(i) * 2] == Ramp::value(i) && out[static_cast<size_t>(i) * 2 + 1] == -Ramp::value(i);
    }
    CHECK(right);
    CHECK(m.running(a) && !m.ended(a));
    CHECK_EQ(m.playedMilliseconds(a), 20.0);
    // A new level is reached 240 frames later, in even steps.
    m.setPlainLevel(a, 0.5f);
    m.prepare(960);
    m.mix(out.data(), 960);
    CHECK(near(out[0], Ramp::value(960) * (1 - 0.5 / 240), 1e-6));
    CHECK(near(out[119 * 2], Ramp::value(960 + 119) * 0.75, 1e-6));
    CHECK_EQ(out[239 * 2], Ramp::value(960 + 239) * 0.5f);
    CHECK_EQ(out[959 * 2], Ramp::value(960 + 959) * 0.5f);
    // Two at once; the second one through DirectSound's levels: a quarter is -12.04 dB, which it takes as -1204 hundredths,
    // and a pan to one side leaves nothing on the other.
    const int b = m.start(std::make_unique<Ramp>(100, 48000, 1));
    m.setLevel(b, 0.25f, 1.0f);
    m.prepare(960);
    m.mix(out.data(), 960);
    const double quarter = std::pow(10.0, -1204 / 2000.0);
    CHECK(near(out[99 * 2], Ramp::value(1920 + 99) * 0.5, 1e-7));
    CHECK(near(out[99 * 2 + 1], -Ramp::value(1920 + 99) * 0.5 + Ramp::value(99) * quarter, 1e-7));
    CHECK(near(out[100 * 2 + 1], -Ramp::value(1920 + 100) * 0.5, 1e-7));
    CHECK(m.ended(b));
    m.stop(b);
    CHECK(m.ended(b));  // a handle that is gone
    // To its end: 5000 frames, 2880 have been played.
    m.prepare(960);
    m.mix(out.data(), 960);
    m.prepare(960);
    m.mix(out.data(), 960);
    CHECK(!m.ended(a));
    CHECK_EQ(out[959 * 2], Ramp::value(4799) * 0.5f);
    m.prepare(960);
    m.mix(out.data(), 960);
    CHECK(m.ended(a));
    CHECK_EQ(out[199 * 2], Ramp::value(4999) * 0.5f);
    CHECK_EQ(out[200 * 2], 0.0f);
    m.stop(a);
    // A stopped one is silent 5 ms later.
    const int c = m.start(std::make_unique<Ramp>(48000));
    m.setPlainLevel(c, 1.0f);
    m.prepare(960);
    m.mix(out.data(), 960);
    m.stop(c);
    m.prepare(960);
    m.mix(out.data(), 960);
    CHECK(out[0] > 0.0f && out[100 * 2] > 0.0f);
    CHECK(std::all_of(out.begin() + 240 * 2, out.end(), [](float v) { return v == 0.0f; }));
    // No rate, too many channels: can't be played.
    CHECK_EQ(m.start(std::unique_ptr<SampleSource>()), 0);
    CHECK_EQ(m.start(std::make_unique<Ramp>(10, 0)), 0);
    CHECK_EQ(m.start(std::make_unique<Ramp>(10, 48000, 3)), 0);
    CHECK_EQ(m.start(SoundFile{}, 1, false), 0);  // nobody gives files
}

void lateSource() {
    // What the source hasn't got yet is waited for: the place in the sound stands still.
    SoundMixer m(48000);
    std::vector<float> out(480 * 2);
    const int a = m.start(std::make_unique<Late>(1));
    m.setPlainLevel(a, 1.0f);
    int turns = 0;
    while (m.playedMilliseconds(a) == 0.0 && ++turns < 100000) m.mix(out.data(), 480);
    CHECK(m.playedMilliseconds(a) > 0.0);
    CHECK(!m.ended(a));
}

void shorterThanTheDevicesBlock() {
    // 2 ms of sound and a device that takes 85 ms at once: all of it is in that block, and it is over.
    SoundMixer m(48000);
    const int a = m.start(std::make_unique<Ramp>(96));
    std::vector<float> out(4096 * 2);
    m.mix(out.data(), 4096);  // no level yet: it waits
    CHECK(out[2] == 0.0f && !m.ended(a));
    m.setPlainLevel(a, 1.0f);
    m.mix(out.data(), 4096);
    CHECK(near(out[95 * 2], Ramp::value(95), 1e-6) && out[96 * 2] == 0.0f);
    CHECK(m.running(a) && m.ended(a));
}

void withoutDevice() {
    // Runs without a device pass the time themselves, as long as nobody else does.
    SoundMixer m(48000);
    const int a = m.start(std::make_unique<Ramp>(48000));
    m.setPlainLevel(a, 1.0f);
    for (int i = 0; i < 30; ++i) m.passSilently(1000.0 / 60.0);
    CHECK(near(m.playedMilliseconds(a), 500.0, 0.1));
    std::vector<float> out(800 * 2);
    m.prepare(800);
    m.mix(out.data(), 800);
    m.passSilently(1000.0 / 60.0);
    CHECK(near(m.playedMilliseconds(a), 500.0 + 1000.0 / 60.0, 0.1));
}

void throughTheProjectsMixer() {
    audio::Mixer device(48000);
    std::vector<float> out(2000 * 2);
    {
        SoundMixer m(48000);
        m.attach(device);
        const int a = m.start(std::make_unique<Ramp>(3000));
        m.setPlainLevel(a, 1.0f);
        m.prepare(2000);
        device.render(out.data(), 2000);
        bool right = true;
        for (int i = 0; i < 2000; ++i) right &= out[static_cast<size_t>(i) * 2] == Ramp::value(i);
        CHECK(right);
        // It goes on when nothing plays.
        m.prepare(2000);
        device.render(out.data(), 2000);
        CHECK(m.ended(a));
        m.prepare(2000);
        device.render(out.data(), 2000);
        const int b = m.start(std::make_unique<Ramp>(3000));
        m.setPlainLevel(b, 1.0f);
        m.prepare(2000);
        device.render(out.data(), 2000);
        // Heard within a block of 5 ms and what the device's mixer holds back.
        CHECK(out[1999 * 2] > Ramp::value(1500));
        SoundMixer other(44100);
        CHECK(throws([&] { other.attach(device); }));
    }
    device.render(out.data(), 2000);
    CHECK(std::all_of(out.begin(), out.end(), [](float v) { return v == 0.0f; }));
}

// ---- the display's time ---------------------------------------------------------------------------------------------

class HandTime final : public TimeSource {
public:
    double now = 1000.0;
    double slept = 0.0;
    double milliseconds() override { return now; }
    void sleep(int milliseconds) override {
        now += milliseconds;
        slept += milliseconds;
    }
};

void displayTime() {
    const double period = 1000.0 / 60.0;
    HandTime real;
    DisplayTime time(real);
    FrameClock clock(time);
    // The display's moments, reported up to a millisecond too late: every frame counts for exactly one.
    time.frameBegins();
    clock.step();
    const double late[] = {0.3, 0.9, 0.1, 0.0, 1.0, 0.6, 0.2, 0.4};
    double beat = 1000.0;
    for (int i = 0; i < 400; ++i) {
        real.now += 5.0;  // the frame's work
        time.frameLeaves();
        beat += period;
        real.now = beat + late[i % 8];
        time.frameBegins();
        clock.step();
        CHECK_EQ(clock.units(), 1.0);
    }
    CHECK(near(time.milliseconds(), beat, 1.5));
    CHECK_EQ(real.slept, 0.0);
    // One frame takes too long: the display has shown the last one twice, and three times.
    real.now += 20.0;
    time.frameLeaves();
    beat += 2 * period;
    real.now = beat + 0.2;
    time.frameBegins();
    clock.step();
    CHECK(near(clock.units(), 2.0, 0.03));  // only single frames are rounded, but the counter is
    CHECK_EQ(clock.counter(), std::round(clock.counter()));
    // A frame that waited for its time by itself (a movie's) and is asked for the next one at once, since the display has a
    // buffer to spare: the picture is only shown at the second beat, so the next frame begins there.
    for (int i = 0; i < 10; ++i) {
        real.now += 17.0;
        time.frameLeaves();
        real.now += 0.4;
        time.frameBegins();
        clock.step();
        CHECK(near(clock.frameMilliseconds(), 2 * period, 0.5));
    }
    CHECK(real.slept > 100.0);
    // Off the beat altogether: it begins anew.
    time.frameLeaves();
    real.now += 507.3;
    time.frameBegins();
    const double before = time.milliseconds();
    // The app sleeps for a minute. For the engine it is one frame.
    time.frameLeaves();
    time.pause();
    CHECK(time.paused());
    const double asleep = time.milliseconds();
    real.now += 60000.0;
    CHECK_EQ(time.milliseconds(), asleep);
    time.frameBegins();
    CHECK(!time.paused());
    CHECK(near(time.milliseconds(), before, 1.0));
    real.now += 5.0;
    CHECK(near(time.milliseconds(), before + 5.0, 1.0));
    // The same without anybody having said so before (the app's menu).
    time.frameLeaves();
    const double held = time.milliseconds();
    real.now += 60000.0;
    time.dropGap();
    time.frameBegins();
    CHECK(near(time.milliseconds(), held, 0.01));
    // Another display.
    time.setRefreshRate(120.0);
    clock.setRefreshRate(120);
    time.frameLeaves();
    clock.step();
    for (int i = 0; i < 20; ++i) {
        time.frameLeaves();
        real.now += 1000.0 / 120.0;
        time.frameBegins();
        clock.step();
        CHECK_EQ(clock.units(), 0.5);
    }
}

// LITBUS_WIN32.exe 0x507970: whole steps, 60 a second at the most.
void wholeSteps() {
    CHECK(FrameClock::stepsFor(LucaGame::LittleBusters) == FrameClock::Steps::Whole);
    CHECK(FrameClock::stepsFor(LucaGame::Kanon) == FrameClock::Steps::Parts);
    HandTime time;
    FrameClock clock(time, FrameClock::Steps::Whole);
    clock.step();
    const auto after = [&](double milliseconds) {
        time.now += milliseconds;
        clock.step();
        return clock.units();
    };
    CHECK_EQ(after(17), 1.0);
    CHECK_EQ(after(3), 1.0);   // never less than one
    CHECK_EQ(after(20), 1.0);
    CHECK_EQ(after(21), 2.0);  // more than a quarter over counts as one more
    CHECK_EQ(after(1000), 60.0);  // a long frame counts in full
    clock.countNextAsOne();
    CHECK_EQ(after(1000), 1.0);
    CHECK_EQ(clock.counter(), std::floor(clock.counter()));

    // A display of 120 Hz: every other frame moves things on.
    HandTime fast;
    FrameClock often(fast, FrameClock::Steps::Whole);
    often.setRefreshRate(120);
    int moved = 0;
    for (int i = 0; i < 240; ++i) {
        fast.now += 1000.0 / 120.0;
        often.step();
        moved += often.due() ? 1 : 0;
    }
    CHECK(moved >= 119 && moved <= 121);
    while (often.due()) fast.now += 8, often.step();
    often.nextIsDue();
    fast.now += 8;
    often.step();
    CHECK(often.due());
}

void madeUpTime() {
    HandTime real;
    DisplayTime time(real);
    FrameClock clock(time);
    time.setMadeUp(true);
    time.frameBegins();
    clock.step();
    const double begin = clock.counter();
    for (int i = 0; i < 100; ++i) {
        time.frameLeaves();
        time.frameBegins();
        clock.step();
    }
    CHECK_EQ(clock.counter(), begin + 100.0);
    // Waiting moves the time, and the frame ends at the display's next beat.
    time.sleep(20);
    time.frameLeaves();
    time.frameBegins();
    clock.step();
    CHECK_EQ(clock.counter(), begin + 102.0);
    CHECK_EQ(real.slept, 0.0);
    // Whoever has to go on meanwhile hears of it, but only while the time is made up.
    int heard = 0;
    time.onMadeUpSleep = [&heard](int milliseconds) { heard += milliseconds; };
    time.sleep(5);
    CHECK_EQ(heard, 5);
    // Back to the real one: it goes on from there.
    const double at = time.milliseconds();
    time.setMadeUp(false);
    real.now += 7.0;
    CHECK(near(time.milliseconds(), at + 7.0, 1e-6));
    time.sleep(5);
    CHECK_EQ(heard, 5);
}

// ---- movies ---------------------------------------------------------------------------------------------------------

void movieNumbers() {
    const auto read = [](std::string_view text) {
        std::set<int> numbers;
        readKeyFrames(text, numbers);
        return numbers;
    };
    CHECK_EQ(read("4,19,2000"), (std::set<int>{4, 19, 2000}));
    CHECK_EQ(read("8, 41 ,x5"), (std::set<int>{5, 8, 41}));  // everything but digits and commas is passed over
    CHECK_EQ(read(",12,"), (std::set<int>{0, 12}));          // an empty place counts as 0, but not the last one
    CHECK(read("").empty() && read("0").empty() && read("abc").empty());
    CHECK(movieRulesFor(LucaGame::Kanon).rate == MovieRateRule::Thirty);
    CHECK(movieRulesFor(LucaGame::Cartagra).rate == MovieRateRule::FrameDuration);
    CHECK(movieRulesFor(LucaGame::Lunaria).rate == MovieRateRule::FrameDuration);
    CHECK(movieRulesFor(LucaGame::Air).rate == MovieRateRule::FrameDuration);
    CHECK(movieRulesFor(LucaGame::LittleBusters).early && !movieRulesFor(LucaGame::Kanon).early);
    // No movie: nothing opens, and a player without one is over at once.
    class Text final : public RandomAccessFile {
    public:
        uint64_t size() const override { return 64; }
        void readAt(uint64_t, void* to, size_t length) const override { std::fill_n(static_cast<uint8_t*>(to), length, uint8_t{'n'}); }
    };
    HandTime real;
    FrameClock clock(real);
    MoviePlayer player(clock, nullptr, {});
    CHECK(!player.open(std::make_shared<Text>()));
    CHECK(!player.isOpen());
    CHECK(!player.advance());
    CHECK(!player.due());
    player.waitUntilDue();
    CHECK_EQ(real.slept, 0.0);
}

}  // namespace

void platformTests() {
    resampling();
    mixing();
    lateSource();
    shorterThanTheDevicesBlock();
    withoutDevice();
    throughTheProjectsMixer();
    displayTime();
    madeUpTime();
    wholeSteps();
    movieNumbers();
}

}  // namespace luca_tests
