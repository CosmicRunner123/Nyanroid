// The framework's tests on made-up data: fibers, the frame clock, the tasks' life and order, and input.

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "check.hpp"
#include "nyan/common/error.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/task.hpp"

namespace luca_tests {
void frameworkTests();
}

using namespace nyan::luca;

namespace {

// ---- fibers

struct Note {
    std::string& log;
    std::string text;
    ~Note() { log += text; }
};

void fibersTakeTurns() {
    std::string log;
    Fiber a;
    Fiber b;
    CHECK(!a.created() && !a.canRun());
    a.run();  // nothing to run yet
    a.create(0x20000, [&] {
        CHECK(Fiber::running() == &a);
        log += "a1 ";
        Fiber::yield();
        log += "a2 ";
        Fiber::yield();
        log += "a3 ";
    });
    b.create(0x20000, [&] {
        log += "b1 ";
        Fiber::yield();
        log += "b2 ";
    });
    CHECK_EQ(b.serial(), a.serial() + 1);
    for (int i = 0; i < 4; ++i) {
        a.run();
        b.run();
    }
    CHECK_EQ(log, "a1 b1 a2 b2 a3 ");
    CHECK(!a.canRun() && a.created());
    CHECK(Fiber::running() == nullptr);
    // A dead fiber: remake doesn't bring it back, create does.
    a.remake();
    a.run();
    CHECK_EQ(log, "a1 b1 a2 b2 a3 ");
    a.create(0x20000, [&] { log += "again"; });
    a.run();
    CHECK_EQ(log, "a1 b1 a2 b2 a3 again");
}

// The loop the session runs on a stack of its own is no fiber for the engine: yield() does nothing there.
void theLoopIsNoFiber() {
    std::string log;
    Fiber loop, task;
    task.create(0x20000, [&] {
        CHECK(Fiber::running() == &task);
        log += "t1 ";
        Fiber::yield();
        log += "t2 ";
    });
    loop.standForThread();
    loop.create(0x20000, [&] {
        CHECK(Fiber::running() == nullptr && Fiber::onOwnStack());
        task.run();
        log += "l1 ";
        Fiber::yield();
        log += "l2 ";
        Fiber::leaveThread();
        task.run();
        log += "l3 ";
    });
    loop.run();
    CHECK_EQ(log, "t1 l1 l2 ");
    loop.run();
    CHECK_EQ(log, "t1 l1 l2 t2 l3 ");
    CHECK(!Fiber::onOwnStack());
}

void nestedFibersReturnToTheirRunner() {
    std::string log;
    Fiber outer;
    Fiber inner;
    Fiber innermost;
    innermost.create(0x20000, [&] {
        for (int i = 0; i < 2; ++i) {
            log += "3";
            Fiber::yield();
        }
    });
    inner.create(0x20000, [&] {
        for (;;) {
            log += "(2";
            innermost.run();
            CHECK(Fiber::running() == &inner);
            log += ")";
            Fiber::yield();
        }
    });
    outer.create(0x20000, [&] {
        for (;;) {
            log += "[1";
            inner.run();
            log += "]";
            Fiber::yield();
        }
    });
    for (int i = 0; i < 3; ++i) {
        outer.run();
        log += " ";
    }
    CHECK_EQ(log, "[1(23)] [1(23)] [1(2)] ");
    // The inner one can also be run by somebody else in between.
    inner.run();
    CHECK_EQ(log, "[1(23)] [1(23)] [1(2)] (2)");
}

void exceptionsStayOnTheirStack() {
    std::string log;
    Fiber a;
    Fiber b;
    // Both are inside a catch block at the same time, and each must see its own exception.
    const auto body = [&log](const char* what) {
        return [&log, what] {
            for (int i = 0; i < 3; ++i) {
                try {
                    throw std::runtime_error(what);
                } catch (const std::exception& e) {
                    Fiber::yield();
                    log += e.what();
                    try {
                        throw;
                    } catch (const std::runtime_error& again) {
                        log += again.what();
                    }
                }
                CHECK(!std::current_exception());
            }
        };
    };
    a.create(0x20000, body("a"));
    b.create(0x20000, body("b"));
    for (int i = 0; i < 4; ++i) {
        a.run();
        b.run();
        CHECK(!std::current_exception());
    }
    CHECK_EQ(log, "aabbaabbaabb");
    CHECK(!a.canRun() && !b.canRun());
    // The runner's own exception is still its own while a fiber runs.
    a.create(0x20000, body("c"));
    try {
        throw nyan::Error("mine");
    } catch (const nyan::Error& e) {
        a.run();
        a.run();
        CHECK_EQ(std::string(e.what()), "mine");
        try {
            throw;
        } catch (const nyan::Error& again) {
            CHECK_EQ(std::string(again.what()), "mine");
        }
    }
}

void exceptionsComeOutOfRun() {
    Fiber outer;
    Fiber inner;
    std::string log;
    inner.create(0x20000, [&] {
        Note note{log, "inner gone "};
        Fiber::yield();
        nyan::fail("broken");
    });
    outer.create(0x20000, [&] {
        inner.run();
        try {
            inner.run();
        } catch (const nyan::Error& e) {
            log += std::string("caught ") + e.what() + " ";
        }
        Fiber::yield();
        nyan::fail("outer too");
    });
    outer.run();
    CHECK_EQ(log, "inner gone caught broken ");
    CHECK(!inner.canRun() && outer.canRun());
    CHECK(luca_tests::throws([&] { outer.run(); }));
    CHECK(!outer.canRun());
    CHECK(!luca_tests::throws([&] { outer.run(); }));
}

void unfinishedFibersAreCleanedUp() {
    std::string log;
    int after = 0;
    {
        Fiber a;
        a.create(0x20000, [&] {
            Note outer{log, "outer "};
            const std::vector<std::string> kept(100, std::string(100, 'x'));
            try {
                Note inner{log, "inner "};
                Fiber::yield();
                ++after;
            } catch (const std::exception&) {
                ++after;  // giving up a stack isn't an error
            }
            ++after;
        });
        a.run();
        CHECK(log.empty());
    }
    CHECK_EQ(log, "inner outer ");
    CHECK_EQ(after, 0);

    // remake: the stack is dropped and the function starts from the top.
    log.clear();
    Fiber b;
    int turn = 0;
    b.create(0x20000, [&] {
        const int mine = ++turn;
        Note note{log, "end" + std::to_string(mine) + " "};
        for (;;) {
            log += "run" + std::to_string(mine) + " ";
            Fiber::yield();
        }
    });
    b.run();
    b.run();
    b.remake();
    CHECK(b.canRun());
    b.run();
    b.destroy();
    CHECK(!b.created());
    b.run();
    CHECK_EQ(log, "run1 run1 end1 run2 end2 ");

    // A destructor that waits doesn't get to, while the stack goes.
    struct Waits {
        std::string& log;
        ~Waits() {
            Fiber::yield();
            log += "waited ";
        }
    };
    log.clear();
    Fiber c;
    c.create(0x20000, [&] {
        Waits waits{log};
        Fiber::yield();
        log += "never ";
    });
    c.run();
    c.destroy();
    CHECK_EQ(log, "waited ");

    // A function that catches everything and waits again gets it again.
    log.clear();
    c.create(0x20000, [&] {
        for (int i = 0; i < 3; ++i) {
            try {
                Fiber::yield();
            } catch (...) {
                log += "swallowed ";
            }
        }
    });
    c.run();
    c.destroy();
    CHECK_EQ(log, "swallowed swallowed swallowed ");

    // One that never ran, and one that holds another unfinished one.
    log.clear();
    {
        Fiber never;
        never.create(0x20000, [&] { log += "never "; });
        Fiber holder;
        holder.create(0x20000, [&] {
            Note note{log, "holder "};
            Fiber held;
            held.create(0x20000, [&] {
                Note inside{log, "held "};
                Fiber::yield();
            });
            held.run();
            Fiber::yield();
        });
        holder.run();
    }
    CHECK_EQ(log, "held holder ");
}

void fibersKeepTheirRegisters() {
    // Values the compiler likes to keep in preserved registers, and the rounding mode, survive a switch.
    Fiber a;
    double sum = 0.0;
    uint64_t mix = 0;
    volatile double third = 1.0 / 3.0;
    a.create(0x20000, [&] {
        std::fesetround(FE_UPWARD);
        double x = third;
        double y = third * 2.0;
        uint64_t m = 0x123456789abcdefULL;
        for (int i = 0; i < 100; ++i) {
            x += y * 0.5;
            y -= x * 0.001;
            m = m * 6364136223846793005ULL + static_cast<uint64_t>(i);
            Fiber::yield();
            CHECK_EQ(std::fegetround(), FE_UPWARD);
        }
        sum = x + y;
        mix = m;
        std::fesetround(FE_TONEAREST);
    });
    double x = 10.0;
    while (a.canRun()) {
        x = x * 1.01 + third;
        a.run();
        CHECK_EQ(std::fegetround(), FE_TONEAREST);
    }
    CHECK(x > 27.0 && x < 100.0);
    CHECK(sum > 1.0);
    CHECK(mix != 0);
}

// Uses about `n` * 1000 bytes of stack.
int deep(int n) {
    volatile char room[1000];
    room[n % 1000] = static_cast<char>(n);
    return n == 0 ? room[0] : deep(n - 1) + room[n % 1000];
}

void fibersHaveRoom() {
    Fiber a;
    int got = -1;
    a.create(0x20000, [&] {
        got = 0;
        deep(1000);  // 1 MiB, what the exe's own stacks may grow to
        got = 1;
    });
    a.run();
    CHECK_EQ(got, 1);
    // Many at once, as the engine has them.
    std::vector<std::unique_ptr<Fiber>> many;
    int ran = 0;
    for (int i = 0; i < 200; ++i) {
        many.push_back(std::make_unique<Fiber>());
        many.back()->create(0x20000, [&] {
            for (;;) {
                ++ran;
                Fiber::yield();
            }
        });
    }
    for (int i = 0; i < 3; ++i) {
        for (auto& f : many) f->run();
    }
    CHECK_EQ(ran, 600);
}

void fiberTests() {
    fibersTakeTurns();
    theLoopIsNoFiber();
    nestedFibersReturnToTheirRunner();
    exceptionsStayOnTheirStack();
    exceptionsComeOutOfRun();
    unfinishedFibersAreCleanedUp();
    fibersKeepTheirRegisters();
    fibersHaveRoom();
}

// ---- the frame clock

class FakeTime final : public TimeSource {
public:
    double milliseconds() override { return now; }
    void sleep(int milliseconds) override {
        now += milliseconds;
        ++sleeps;
    }
    double now = 5000.0;
    int sleeps = 0;
};

bool near(double a, double b, double by = 1e-6) { return std::fabs(a - b) <= by; }

void clockCountsFrames() {
    FakeTime time;
    FrameClock clock(time);
    CHECK_EQ(clock.counter(), 0.0);
    CHECK_EQ(clock.unitsPerFrame(), 1.0);
    // Frames that come a little early or late are whole frames.
    const double jitter[] = {16.6, 16.75, 16.667, 16.52, 16.8};
    for (int i = 0; i < 100; ++i) {
        time.now += jitter[i % 5];
        clock.step();
        CHECK_EQ(clock.counter(), i + 1.0);
        CHECK_EQ(clock.units(), 1.0);
    }
    // At 120 Hz a frame is half a unit; 59 Hz is a rounded 60.
    clock.setRefreshRate(120);
    CHECK_EQ(clock.unitsPerFrame(), 0.5);
    for (int i = 0; i < 10; ++i) {
        time.now += 1000.0 / 120.0;
        clock.step();
    }
    CHECK_EQ(clock.counter(), 105.0);
    clock.setRefreshRate(59);
    CHECK_EQ(clock.refreshRate(), 60);
    CHECK_EQ(clock.unitsPerFrame(), 1.0);
}

void clockKeepsRealTime() {
    FakeTime time;
    FrameClock clock(time);
    time.now += 16.667;
    clock.step();
    CHECK_EQ(clock.counter(), 1.0);
    // Three frames late: the time counts, and the counter stays on whole frames.
    time.now += 50.0;
    clock.step();
    CHECK(near(clock.units(), 50.0 / 16.66666603088379));
    CHECK_EQ(clock.counter(), 4.0);
    time.now += 40.0;
    clock.step();
    CHECK(near(clock.units(), 2.4, 1e-4));
    CHECK_EQ(clock.counter(), 6.0);
    // Without a display that waits, a short frame counts for what it is.
    time.now += 5.0;
    clock.step();
    CHECK(near(clock.units(), 0.3, 1e-4));
    CHECK(near(clock.counter(), 6.3, 1e-4));
    CHECK(near(clock.frameMilliseconds(), 5.0));
}

void clockDropsLongFrames() {
    FakeTime time;
    FrameClock clock(time);
    time.now += 16.667;
    clock.step();
    const double before = clock.now();
    // Up to 15 units count, more is one frame, and the time is gone.
    time.now += 249.0;
    clock.step();
    CHECK_EQ(clock.counter(), 16.0);
    time.now += 2000.0;
    clock.step();
    CHECK_EQ(clock.counter(), 17.0);
    CHECK_EQ(clock.units(), 1.0);
    CHECK(clock.rawUnits() > 100.0);
    CHECK(near(clock.now(), before + 249.0 + 16.66666603088379, 1e-3));
    time.now += 16.667;
    clock.step();
    CHECK_EQ(clock.counter(), 18.0);
    CHECK(near(clock.now(), before + 249.0 + 2 * 16.667, 1e-2));
    // The same on request, for one frame.
    clock.countNextAsOne();
    time.now += 100.0;
    clock.step();
    CHECK_EQ(clock.counter(), 19.0);
    time.now += 100.0;
    clock.step();
    CHECK_EQ(clock.counter(), 25.0);
    CHECK(near(clock.sinceStep(), 0.0));
    time.now += 3.0;
    CHECK(near(clock.sinceStep(), 3.0));
}

void clockWaitsWhileMinimised() {
    FakeTime time;
    FrameClock clock(time);
    time.now += 16.667;
    clock.step();
    time.now += 2.5;
    clock.step(true);
    CHECK_EQ(time.sleeps, 15);
    CHECK_EQ(clock.counter(), 2.0);
    Timer timer;
    CHECK(timer.stopped() && timer.elapsed(100.0) == 0.0);
    timer.restart(100.0, 5.0);
    CHECK_EQ(timer.elapsed(110.0), 15.0);
    timer.stop();
    CHECK_EQ(timer.elapsed(110.0), 0.0);
}

void clockTests() {
    clockCountsFrames();
    clockKeepsRealTime();
    clockDropsLongFrames();
    clockWaitsWhileMinimised();
}

// ---- tasks

void same(const std::string& got, const std::string& want, int line) {
    if (got == want) return;
    std::printf("FAIL line %d:\n  got  %s\n  want %s\n", line, got.c_str(), want.c_str());
    ++luca_tests::failures;
}
#define SAME(got, want) same(got, want, __LINE__)

class FakeFiles final : public FileLoader {
public:
    bool request(FileKind, int id) override {
        ++requests;
        return here(id);
    }
    bool loaded(FileKind, int id) override { return here(id); }
    void queue(FileKind, int) override { ++queued; }
    void keep(FileKind, int) override { ++kept; }
    void release(FileKind, int) override { --kept; }
    std::vector<int> filesOf(FileKind, int id) override { return parts.contains(id) ? parts[id] : std::vector<int>{id}; }
    bool here(int id) const { return id < loadedUpTo; }

    std::map<int, std::vector<int>> parts;  // a picture that is made of several files
    int loadedUpTo = 1000;
    int requests = 0;
    int queued = 0;
    int kept = 0;
};

class FakeHost final : public TaskHost, public FrameHost {
public:
    explicit FakeHost(std::string& log) : log(log) {}
    FileLoader& files() override { return loader; }
    void drawCaptured(FiberTask& task) override { log += "captured:" + task.name() + " "; }
    bool scenarioHidden() override { return hidden; }
    void makePictureDrawer(Task& task) override { log += "drawer:" + task.name() + " "; }

    bool beginFrame() override {
        step("begin");
        return minimised;
    }
    void soundTick() override { step("sound"); }
    void readMouse() override { step("mouse"); }
    void readKeysAndTouch(uint64_t keys) override {
        ownKeys = keys;
        step("keys");
    }
    void endSkipByInput() override { step("skip"); }
    Capture captureAsked() override { return std::exchange(capture, Capture::None); }
    void beginCapture() override { step("capture("); }
    void endCapture() override { step(")capture"); }
    void beginScene() override { step("scene("); }
    bool drawCapture() override {
        step("picture");
        return hasCapture;
    }
    void beforeStep(DrawStep before) override {
        if (before >= DrawStep::Menu) step("|");
    }
    void endScene() override { step(")scene"); }
    void housekeeping() override { step("keep"); }
    void present() override { step("present"); }

    void step(const std::string& what) {
        if (steps) log += what + " ";
    }

    std::string& log;
    FakeFiles loader;
    bool hidden = false;
    bool minimised = false;
    bool steps = false;
    uint64_t ownKeys = 0;
    Capture capture = Capture::None;
    bool hasCapture = false;
};

// Kanon.exe's numbers, and a letter where it has none.
std::string stepName(DrawStep step) { return std::string(1, "B01234T56789Wi"[static_cast<size_t>(step)]); }

// A task that writes down what happens to it, by the letter it was given.
class LogTask : public Task {
public:
    LogTask(TaskList& tasks, std::string& log, std::string letter) : Task(tasks), log(log), letter(std::move(letter)) {}

    void init() override {
        note("init");
        if (onInit) onInit();
    }
    void afterAllInits() override { note("ready"); }
    void onStart() override { note("start"); }
    void listFiles(FileList& list) override {
        for (int id : wanted) list.add(static_cast<FileKind>(0), id);
    }
    void main() override {
        note("main");
        if (onMain) {
            onMain();
        } else {
            for (;;) {
                Fiber::yield();
                note("run");
            }
        }
    }
    void onEnd() override {
        CHECK(tasks().current() == this);
        note("end");
    }
    void resetFields() override { note("reset"); }
    void beforeFibers() override { slot("1"); }
    void prepareDraw() override { slot("3"); }
    void afterFibers() override { slot("15"); }
    void renderTextures() override { slot("16"); }
    void afterCapture() override { slot("17"); }
    void draw(DrawStep step) override {
        if (std::find(drawSteps.begin(), drawSteps.end(), step) != drawSteps.end()) {
            log += letter + ":draw" + stepName(step) + " ";
        }
        Task::draw(step);
    }
    void drawInPicture() override { log += letter + ":inside "; }
    void afterScene() override { slot("20"); }
    void frameStart() override { slot("21"); }
    void frameStartSecond() override { slot("22"); }
    void afterFibersAll() override { slot("23"); }
    void afterSceneAll() override { slot("24"); }
    void beforePresent() override { slot("28"); }
    bool drawsOverBars() override { return overBars; }

    void note(const char* what) {
        if (notes) log += letter + ":" + what + " ";
    }
    void slot(const char* number) {
        CHECK(tasks().current() == this);
        if (slots) log += letter + number + " ";
    }

    std::string& log;
    std::string letter;
    std::function<void()> onInit;
    std::function<void()> onMain;
    std::vector<int> wanted;
    std::vector<DrawStep> drawSteps;
    bool notes = true;
    bool slots = false;
    bool overBars = false;
};

// An engine with an App and whatever its INIT adds.
struct World {
    explicit World(TaskRules rules = {}) : host(log), tasks(host, 1920, 1080, rules), app(tasks, log, "App") {
        tasks.add(app, "App");
        app.start();
        app.notes = false;
    }
    ~World() { tasks.stop(); }

    // Tasks and parts that live until the fibers are gone.
    template <typename T, typename... Args>
    T& own(Args&&... args) {
        auto made = std::make_shared<T>(std::forward<Args>(args)...);
        owned.push_back(made);
        return *made;
    }
    LogTask& task(const char* letter) { return own<LogTask>(tasks, log, letter); }

    void frame() {
        time.now += 16.667;
        runFrame(tasks, host, clock, minimised);
    }
    // One frame, and what was logged in it.
    std::string logged() {
        log.clear();
        frame();
        std::string text = std::move(log);
        log.clear();
        if (!text.empty()) text.pop_back();
        return text;
    }
    std::string order() const {
        std::string text;
        for (const ObjectLink* o = tasks.first(); o; o = o->next()) {
            text += static_cast<const LogTask*>(static_cast<const FiberTask*>(o))->letter + " ";
        }
        return text;
    }

    std::string log;
    FakeHost host;
    TaskList tasks;
    FakeTime time;
    FrameClock clock{time};
    bool minimised = false;
    LogTask app;
    std::vector<std::shared_ptr<void>> owned;
};

void bootRunsEveryInit() {
    World w;
    LogTask& a = w.task("A");
    LogTask& b = w.task("B");
    LogTask& inner = w.task("I");
    w.app.notes = true;
    w.app.onInit = [&] {
        w.tasks.add(a, "task::A");
        Fiber::yield();
        w.tasks.add(b, "task::B");
    };
    a.onInit = [&] {
        CHECK(w.tasks.current() == &a);
        w.tasks.add(inner, "task::Inner");
        for (int i = 0; i < 3; ++i) Fiber::yield();
    };
    // Two turns a frame: App gives the first one back and finishes in the second, where A begins; A needs three more.
    SAME(w.logged(), "App:init A:init");
    CHECK(!w.tasks.running());
    SAME(w.logged(), "");
    SAME(w.logged(), "I:init B:init App:ready A:ready I:ready B:ready App:main");
    CHECK(w.tasks.running());
    SAME(a.name(), "task::A");
    // Numbers in the order of registering: B came before A's INIT.
    CHECK_EQ(w.app.id(), 0x10000);
    CHECK_EQ(a.id(), 0x20000);
    CHECK_EQ(b.id(), 0x30000);
    CHECK_EQ(inner.id(), 0x40000);
    CHECK_EQ(b.number(), 2);
    CHECK(inner.parent() == &a && a.parent() == &w.app);
    SAME(w.logged(), "App:run");
    // The child of a closed task isn't in the run order; it is behind an open one.
    SAME(w.order(), "App A B ");
    a.start();
    w.frame();
    SAME(w.order(), "App A I B ");
}

void startsAndEndsFollowTheOrder() {
    World w;
    LogTask& a = w.task("A");
    LogTask& b = w.task("B");
    LogTask& c = w.task("C");
    w.app.onInit = [&] {
        w.tasks.add(a, "task::A");
        w.tasks.add(b, "task::B");
        w.tasks.add(c, "task::C");
    };
    w.frame();
    w.log.clear();
    // B starts C, which stands behind it: C runs in the same frame. C starts A, which stands in front: the next one.
    b.onMain = [&] {
        c.start();
        for (;;) Fiber::yield();
    };
    c.onMain = [&] {
        a.start();
        Fiber::yield();
        c.note("ends");
        c.end();
        CHECK(c.state() == FiberTask::State::Started && c.endAsked());
        Fiber::yield();
        c.note("never");
    };
    b.start();
    SAME(w.logged(), "B:main C:start C:main A:start");
    SAME(w.logged(), "A:main C:ends C:end C:reset");
    CHECK(c.state() == FiberTask::State::Closed && !c.endAsked());
    SAME(w.logged(), "A:run");
    // Started again, its MAIN begins at the top. Starting an open task changes nothing.
    c.start();
    SAME(w.logged(), "A:run C:main");
    // A MAIN that returns closes its task without onEnd(). It can be opened again.
    b.end();
    w.log.clear();
    b.onMain = [&] { b.note("short"); };
    b.start();
    SAME(w.logged(), "A:run B:main B:short B:reset C:ends C:end C:reset");
    CHECK(b.state() == FiberTask::State::Closed);
    b.start();
    SAME(w.logged(), "A:run B:main B:short B:reset");
    // restart() lets an open task begin again; end() from outside takes effect at once.
    a.restart();
    SAME(w.logged(), "A:main");
    a.end();
    SAME(w.log, "A:end A:reset ");
    CHECK(a.state() == FiberTask::State::Closed);
    SAME(w.logged(), "");
}

void openMenusTakeTheInput() {
    World w;
    LogTask& script = w.task("S");
    LogTask& save = w.task("V");
    LogTask& title = w.task("T");
    LogTask& menu = w.task("M");
    LogTask& help = w.task("H");
    for (LogTask* t : {&script, &save, &title, &menu, &help}) t->notes = false;
    script.takesInput = save.takesInput = title.takesInput = menu.takesInput = help.takesInput = true;
    script.ownKeys = 1;
    save.ownKeys = 2;
    menu.ownKeys = 4;
    w.app.onInit = [&] {
        w.tasks.add(script, "task::Script");
        w.tasks.add(save, "task::Save");
        w.tasks.add(title, "task::Title");
        w.tasks.add(menu, "task::Menu");
    };
    title.onInit = [&] { w.tasks.add(save, "task::Save"); };
    menu.onInit = [&] {
        w.tasks.add(save, "task::Save");
        w.tasks.add(help, "task::Help");
    };
    w.frame();
    CHECK(save.ignoresParent && !help.ignoresParent);
    CHECK(w.tasks.active() == nullptr);
    script.start();
    CHECK(w.tasks.active() == &script);
    CHECK(script.hasFocus() && !menu.hasFocus());
    w.frame();
    SAME(w.order(), "App S V T M ");
    // The save page stays where App has placed it for the first open parent, and is pulled behind the second.
    menu.start();
    CHECK(w.tasks.active() == &menu);
    w.frame();
    SAME(w.order(), "App S V T M H ");
    CHECK(save.parent() == &menu);
    title.start();
    w.frame();
    SAME(w.order(), "App S T M V H ");
    CHECK(save.parent() == &menu);
    title.end();
    save.start();
    CHECK(w.tasks.active() == &save);
    w.frame();
    // Only the active task's keys, and those of tasks that take no input.
    CHECK_EQ(w.host.ownKeys, uint64_t{2});
    help.start();
    CHECK(w.tasks.active() == &help);  // the menu's last open child
    help.end();
    CHECK(w.tasks.active() == &help);  // until the next frame puts the tasks in order
    w.frame();
    CHECK(w.tasks.active() == &save);
    // Paused, it doesn't get the input; its parent does.
    save.pause();
    w.tasks.settleParents();
    CHECK(w.tasks.active() == &menu);
    save.resume();
    w.tasks.settleParents();
    CHECK(w.tasks.active() == &save);
    // The menu closes: the save page stands in its first place again, and is still open, because it needs no parent.
    menu.end();
    w.frame();
    SAME(w.order(), "App S V T M ");
    CHECK(save.startedWithParents() && w.tasks.active() == &save);
    // A child without a second parent goes with its parent.
    menu.start();
    help.start();
    w.frame();
    menu.end();
    w.frame();
    CHECK(help.state() == FiberTask::State::Started && !help.startedWithParents());
    CHECK(w.tasks.active() == &save);
}

// LUNARiA.exe leaves the children out when it looks for the active task: they get the input a frame later.
void childrenTakeTheInputAtOnce() {
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra, LucaGame::SummerPocketsRB, LucaGame::Air,
                                LucaGame::Lunaria, LucaGame::Loopers}) {
        const TaskRules rules = taskRulesFor(game);
        const bool atOnce = game != LucaGame::Lunaria && game != LucaGame::Loopers;
        World w(rules);
        LogTask& save = w.task("V");
        LogTask& menu = w.task("M");
        for (LogTask* t : {&save, &menu}) t->notes = false;
        save.takesInput = menu.takesInput = true;
        w.app.onInit = [&] {
            w.tasks.add(save, "task::Save");
            w.tasks.add(menu, "task::Menu");
        };
        menu.onInit = [&] { w.tasks.add(save, "task::Save"); };
        w.frame();
        save.start();
        menu.start();
        CHECK(w.tasks.active() == (atOnce ? &save : &menu));
        w.frame();
        CHECK(w.tasks.active() == &save);
    }
}

// Which exe tells its tasks what (their method tables: 83 methods in Kanon.exe, 85, 84, 84, 84, and 82).
void exesDifferInTheirCalls() {
    const auto rules = [](LucaGame game) {
        const TaskRules r = taskRulesFor(game);
        return (r.afterBackToTitle ? 1 : 0) | (r.drawsBackdrop ? 2 : 0) | (r.childTakesInput ? 4 : 0);
    };
    CHECK_EQ(rules(LucaGame::Kanon), 4);
    CHECK_EQ(rules(LucaGame::Unknown), 4);
    CHECK_EQ(rules(LucaGame::Cartagra), 7);
    CHECK_EQ(rules(LucaGame::SummerPocketsRB), 7);
    CHECK_EQ(rules(LucaGame::Air), 5);
    CHECK_EQ(rules(LucaGame::Lunaria), 1);
    CHECK_EQ(rules(LucaGame::Loopers), 0);
}

void mainWaitsForFiles() {
    World w;
    LogTask& a = w.task("A");
    a.wanted = {10, 20, 30};
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    w.frame();
    w.log.clear();
    FakeFiles& files = w.host.loader;
    files.loadedUpTo = 15;
    a.start();
    CHECK_EQ(files.requests, 3);
    CHECK(!a.ready() && !w.tasks.scriptMayGoOn(nullptr));
    SAME(w.logged(), "");
    files.loadedUpTo = 25;
    SAME(w.logged(), "");
    CHECK_EQ(files.requests, 9);
    CHECK_EQ(files.kept, 0);
    files.loadedUpTo = 100;
    CHECK(!a.ready());  // all there, but the task hasn't looked yet
    SAME(w.logged(), "A:main");
    CHECK_EQ(files.kept, 3);
    CHECK(a.ready() && a.scriptMayGoOn());
    a.end();
    CHECK_EQ(files.kept, 0);
    CHECK(a.files.empty());
    // The other way: asked for in every frame, never kept.
    a.asksOnce = true;
    files.requests = 0;
    files.loadedUpTo = 0;
    a.start();
    w.frame();
    CHECK_EQ(files.requests, 6);
    files.loadedUpTo = 100;
    w.log.clear();
    SAME(w.logged(), "A:main");
    CHECK_EQ(files.requests, 6);
    CHECK_EQ(files.kept, 0);
    a.queueFiles();
    CHECK_EQ(files.queued, 3);
    CHECK(a.filesLoaded());
}

// The opening phases, each two frames long; `straight` ends them with the base class's method.
class PhaseTask final : public Task {
public:
    PhaseTask(TaskList& tasks, std::string& log, bool straight) : Task(tasks), log(log), straight(straight) {
        usesPhases = true;
    }
    bool onOpen() override { return turn("open ") || (straight && Task::onOpen()); }
    bool onContinue() override { return turn("stay ") || (straight && Task::onContinue()); }
    bool onClose() override { return turn("close ") || (straight && Task::onClose()); }

    bool turn(const char* what) {
        log += what;
        return ++turns % 2 != 0;
    }
    std::string& log;
    bool straight;
    int turns = 0;
};

void openingPhasesTakeTheirFrames() {
    World w;
    auto& slow = w.own<PhaseTask>(w.tasks, w.log, false);
    auto& quick = w.own<PhaseTask>(w.tasks, w.log, true);
    auto& plain = w.own<Task>(w.tasks);
    w.app.onInit = [&] {
        w.tasks.add(slow, "task::Slow");
        w.tasks.add(quick, "task::Quick");
        w.tasks.add(plain, "task::Plain");
    };
    w.frame();
    slow.start();
    CHECK(slow.phase() == Task::Phase::Open);
    SAME(w.logged(), "open");
    SAME(w.logged(), "open");
    CHECK(slow.phase() == Task::Phase::Run);
    SAME(w.logged(), "stay");
    SAME(w.logged(), "stay");
    SAME(w.logged(), "close");
    CHECK(slow.state() == FiberTask::State::Started);
    SAME(w.logged(), "close");
    CHECK(slow.state() == FiberTask::State::Closed);
    quick.start();
    SAME(w.logged(), "open");
    SAME(w.logged(), "open stay");
    SAME(w.logged(), "stay close");
    SAME(w.logged(), "close");
    CHECK(quick.state() == FiberTask::State::Closed);
    // Without phases the plain MAIN returns at once.
    plain.start();
    CHECK(plain.phase() == Task::Phase::Run);
    w.frame();
    CHECK(plain.state() == FiberTask::State::Closed);
}

class LogPart final : public ObjectLink {
public:
    LogPart(std::string& log, std::string letter) : log(log), letter(std::move(letter)) {}
    void beforeFibers() override { log += letter + "1 "; }
    void afterOwnerFiber() override {
        log += letter + "2 ";
        if (leaves) unlink();
    }
    void prepareDraw() override { log += letter + "3 "; }
    void pause() override { log += letter + "5 "; }
    void resume() override { log += letter + "6 "; }
    std::string& log;
    std::string letter;
    bool leaves = false;
};

void framesCallEverythingInOrder() {
    World w;
    LogTask& a = w.task("A");
    LogTask& b = w.task("B");
    LogPart& lasting = w.own<LogPart>(w.log, "p");
    LogPart& first = w.own<LogPart>(w.log, "q");
    LogPart& second = w.own<LogPart>(w.log, "r");
    w.app.onInit = [&] {
        w.tasks.add(a, "task::A");
        w.tasks.add(b, "task::B");
    };
    a.onInit = [&] { w.tasks.link(lasting); };
    a.onMain = [&] {
        w.tasks.link(first);
        w.tasks.link(second);
        w.tasks.link(second);
        a.beforeFibersCalls.push_back([&] { w.log += "call "; });
        for (;;) {
            Fiber::yield();
            w.log += "MAIN ";
        }
    };
    w.frame();
    a.start();
    // Nobody asks for Backdrop here, and Behind and InPicture belong to the scenario's picture.
    a.drawSteps = {DrawStep::Backdrop, DrawStep::Behind, DrawStep::Scene,  DrawStep::Message,
                   DrawStep::Menu,     DrawStep::Overlay, DrawStep::Window, DrawStep::InPicture};
    b.drawSteps = {DrawStep::Scene, DrawStep::Window};
    b.overBars = true;
    w.frame();
    w.host.steps = true;
    w.app.slots = a.slots = b.slots = true;
    // B is closed: it hears only what all tasks hear.
    SAME(w.logged(),
         "begin sound mouse keys skip App21 A21 B21 App22 A22 B22 App1 p1 q1 r1 call A1 MAIN p2 q2 r2 App15 A15 App23 "
         "A23 B23 App3 p3 q3 r3 A3 App16 A16 App17 A17 sound scene( picture A:draw1 A:draw5 | A:draw7 | | A:draw9 | "
         ")scene "
         "App20 A20 App24 A24 B24 keep App28 A28 present");
    // A capture holds what lies under the message, or the message too; the frame goes on behind that.
    w.app.slots = a.slots = b.slots = false;
    b.notes = false;
    b.start();
    w.host.capture = FrameHost::Capture::Scene;
    SAME(w.logged(),
         "begin sound mouse keys skip p1 q1 r1 call MAIN p2 q2 r2 p3 q3 r3 capture( A:draw1 B:draw1 )capture sound "
         "scene( "
         "picture A:draw5 | A:draw7 | | A:draw9 | B:drawW )scene keep present");
    w.app.slots = a.slots = b.slots = false;
    w.host.steps = false;
    w.host.capture = FrameHost::Capture::SceneAndMessage;
    SAME(w.logged(),
         "p1 q1 r1 call MAIN p2 q2 r2 p3 q3 r3 A:draw1 B:draw1 A:draw5 A:draw7 A:draw9 B:drawW");
    // Parts made while running leave with the task, and may leave by themselves; those of the INIT stay.
    first.leaves = true;
    a.drawSteps.clear();
    b.drawSteps.clear();
    SAME(w.logged(), "p1 q1 r1 call MAIN p2 q2 r2 p3 r3");
    a.pause();
    a.resume();
    a.resume();
    SAME(w.log, "r5 r6 ");
    a.end();
    CHECK(lasting.linked() && !first.linked() && !second.linked());
    SAME(w.logged(), "");
}

void hiddenTasksDontDraw() {
    World w;
    LogTask& a = w.task("A");
    a.notes = false;
    a.onMain = [] {
        for (;;) Fiber::yield();
    };
    a.drawSteps = {DrawStep::Covered, DrawStep::SceneOver, DrawStep::Menu};
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    w.frame();
    a.start();
    SAME(w.logged(), "A:draw3 A:draw4 A:draw7");
    a.visible = false;
    SAME(w.logged(), "");
    a.visible = true;
    a.pause();
    SAME(w.logged(), "");
    // Covered: its picture stands in for the steps up to that one.
    a.resume();
    a.drawSteps.insert(a.drawSteps.begin(), DrawStep::Scene);
    a.capturedStep = DrawStep::Covered;
    SAME(w.logged(), "captured:task::A A:draw4 A:draw7");
    a.pause();
    SAME(w.logged(), "captured:task::A");
    a.capturedStep = DrawStep::Menu;
    a.resume();
    SAME(w.logged(), "A:draw1 A:draw3 A:draw4 captured:task::A");
    // Closing makes it visible again.
    a.visible = false;
    a.end();
    CHECK(a.visible && a.wasVisible);
    a.draw(DrawStep::InPicture);
    SAME(w.log, "A:inside ");
}

// CARTAGRA.exe's extra step: what lies under the scenario's picture, unless a capture covers it.
void cartagraDrawsABackdrop() {
    TaskRules rules;
    rules.drawsBackdrop = true;
    World w(rules);
    LogTask& a = w.task("A");
    a.notes = false;
    a.onMain = [] {
        for (;;) Fiber::yield();
    };
    a.drawSteps = {DrawStep::Backdrop, DrawStep::Scene, DrawStep::SceneTop, DrawStep::Message};
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    w.frame();
    a.start();
    SAME(w.logged(), "A:drawB A:draw1 A:drawT A:draw5");
    w.host.hasCapture = true;  // from an earlier frame
    SAME(w.logged(), "A:draw1 A:drawT A:draw5");
    w.host.capture = FrameHost::Capture::Scene;
    w.host.steps = true;
    SAME(w.logged(),
         "begin sound mouse keys skip capture( A:drawB A:draw1 A:drawT )capture sound scene( picture A:draw5 | | | | "
         ")scene keep present");
}

// What a task draws for the scenario's picture itself.
void theScenarioPictureAsksForBehind() {
    World w;
    LogTask& a = w.task("A");
    a.notes = false;
    a.onMain = [] {
        for (;;) Fiber::yield();
    };
    a.drawSteps = {DrawStep::Behind, DrawStep::Scene};
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    w.frame();
    w.log.clear();
    w.tasks.draw(DrawStep::Behind);
    w.tasks.drawOldBehind();
    SAME(w.log, "");
    a.start();
    // The new picture shows what is visible, the old one what was.
    a.wasVisible = false;
    w.tasks.draw(DrawStep::Behind);
    w.tasks.drawOldBehind();
    SAME(w.log, "A:draw0 ");
    w.log.clear();
    a.visible = false;
    a.wasVisible = true;
    w.tasks.draw(DrawStep::Behind);
    w.tasks.drawOldBehind();
    SAME(w.log, "A:draw0 ");
    w.log.clear();
    // A capture stands for the new one only.
    a.visible = true;
    a.capturedStep = DrawStep::Covered;
    w.tasks.draw(DrawStep::Behind);
    w.tasks.drawOldBehind();
    SAME(w.log, "A:draw0 ");
    // Whose work it interrupted goes on.
    w.tasks.setCurrent(&w.app);
    w.tasks.drawOldBehind();
    CHECK(w.tasks.current() == &w.app);
}

void showingWaitsForThePicture() {
    World w;
    LogTask& a = w.task("A");
    a.notes = false;
    a.drawsInPicture = true;
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    w.frame();
    w.log.clear();
    // A started task gets its drawing objects once.
    a.start();
    a.start();
    SAME(w.log, "drawer:task::A ");
    CHECK(a.startedInScript);
    // Hidden before a jump, it shows with the next picture only.
    a.visible = false;
    w.host.hidden = true;
    a.start();
    CHECK(!a.visible && a.wasVisible && a.showWithPicture == 1);
    w.host.hidden = false;
    a.showWithPicture = 2;
    a.wasVisible = false;
    w.tasks.pictureFrame();
    CHECK(a.showWithPicture == 0 && a.wasVisible && !a.visible);
    a.visible = true;
    a.afterWipe = 1;
    w.tasks.pictureFrame();
    CHECK(!a.visible && !a.wasVisible && a.afterWipe == 0 && a.state() == FiberTask::State::Started);
    a.afterWipe = 2;
    w.tasks.pictureFrame();
    CHECK(a.state() == FiberTask::State::Closed && !a.startedInScript);
}

void questionsAreKeptForAFrame() {
    World w;
    LogTask& a = w.task("A");
    LogTask& b = w.task("B");
    LogTask& game = w.task("Game");
    a.notes = b.notes = game.notes = false;
    w.app.onInit = [&] {
        w.tasks.add(a, "task::A");
        w.tasks.add(b, "task::B");
        w.tasks.addGameTask(game, "task::Game");
        w.tasks.numberGameTasks({});
    };
    w.frame();
    a.rule(TaskRule::NoLog) = true;
    b.rule(TaskRule::NoSaving) = true;
    CHECK(!w.tasks.anyTask(TaskRule::NoLog));
    a.start();
    b.start();
    CHECK(w.tasks.anyTask(TaskRule::NoSaving));  // never kept
    CHECK(!w.tasks.anyTask(TaskRule::NoLog));
    w.frame();
    CHECK(w.tasks.anyTask(TaskRule::NoLog));
    CHECK(!w.tasks.anyTask(TaskRule::NoMenus));
    CHECK(game.drawsInPicture && !a.drawsInPicture);  // only the game's own tasks draw inside the scenario's picture
    game.start();
    w.tasks.endGameTasks();
    CHECK(game.state() == FiberTask::State::Closed && a.state() == FiberTask::State::Started);
    // endAll leaves those that ask for it.
    b.survivesEndAll = true;
    w.app.survivesEndAll = true;
    w.tasks.endAll();
    CHECK(a.state() == FiberTask::State::Closed && b.state() == FiberTask::State::Started);
}

nyan::ByteSpan bytesOf(std::string_view text) { return {reinterpret_cast<const uint8_t*>(text.data()), text.size()}; }

void scriptNumbersFollowTheFile() {
    static constexpr char kTaskFile[] = "task::two\0task::Gone\0task::Row[1]\0task::One\0task::Row[0]\0";
    World w;
    const auto make = [&](const char* name, int index = 0) {
        LogTask& made = w.task(name);
        made.arrayIndex = index;
        w.tasks.addGameTask(made, std::string("task::") + name);
        return &made;
    };
    LogTask* one = nullptr;
    LogTask* two = nullptr;
    LogTask* left = nullptr;
    LogTask* row0 = nullptr;
    LogTask* row1 = nullptr;
    w.app.onInit = [&] {
        one = make("One");
        left = make("Left");
        two = make("Two");
        row0 = make("Row", 0);
        row1 = make("Row", 1);
        w.tasks.numberGameTasks(bytesOf(std::string_view(kTaskFile, sizeof(kTaskFile) - 1)));
    };
    w.frame();
    CHECK(w.tasks.byScriptNumber(1) == two);
    CHECK(w.tasks.byScriptNumber(2) == nullptr);
    CHECK(w.tasks.byScriptNumber(3) == row1);
    CHECK(w.tasks.byScriptNumber(4) == one);
    CHECK(w.tasks.byScriptNumber(5) == row0);
    CHECK(w.tasks.byScriptNumber(6) == left);
    CHECK(w.tasks.byScriptNumber(0) == nullptr && w.tasks.byScriptNumber(7) == nullptr);
    CHECK_EQ(w.tasks.scriptTasks().size(), size_t{6});
    // They come behind the engine's own tasks in the list of the broadcasts.
    CHECK_EQ(w.tasks.all().size(), size_t{6});
    CHECK_EQ(row1->number(), 5);
    // A game's own tasks draw inside the scenario's picture: each start gets a place among the pictures.
    CHECK(one->drawsInPicture && row1->drawsInPicture);
    w.log.clear();
    one->start();
    CHECK(w.log.find("drawer:task::One") != std::string::npos);
}

void childFibersHaveNamesOfTheirOwn() {
    World w;
    LogTask& a = w.task("A");
    a.notes = false;
    struct Child final : FiberTask {
        using FiberTask::FiberTask;
        void main() override {
            for (;;) {
                ++runs;
                Fiber::yield();
            }
        }
        int runs = 0;
    };
    auto& scroll = w.own<Child>(w.tasks);
    auto& unnamed = w.own<Child>(w.tasks);
    scroll.stackSize = unnamed.stackSize = 0x10000;
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    a.onInit = [&] {
        w.tasks.registerTask(scroll, "Scroll");
        w.tasks.registerTask(unnamed, "");
    };
    int nested = 0;
    a.onMain = [&] {
        for (;;) {
            if (nested) {
                scroll.runNested();
                CHECK(w.tasks.current() == nullptr);
            }
            Fiber::yield();
        }
    };
    w.frame();
    SAME(scroll.name(), "task::A::Scroll");
    SAME(unnamed.name(), "task::A::002");
    CHECK_EQ(scroll.id(), 0x20001);
    a.start();
    scroll.start();
    w.frame();
    CHECK_EQ(scroll.runs, 1);
    nested = 1;
    w.frame();
    CHECK_EQ(scroll.runs, 3);
    // They are paused with their owner.
    a.pause();
    CHECK(scroll.paused());
    a.resume();
    CHECK(!scroll.paused());
}

void messagesGoDownTheTree() {
    World w;
    struct Listener final : Task {
        Listener(TaskList& tasks, std::string& log, char letter, bool uses)
            : Task(tasks), log(log), letter(letter), uses(uses) {}
        void main() override {
            for (;;) Fiber::yield();
        }
        bool windowMessage(uint32_t message, uint64_t, int64_t) override {
            log += letter + std::to_string(message) + " ";
            return uses;
        }
        std::string& log;
        char letter;
        bool uses;
    };
    auto& a = w.own<Listener>(w.tasks, w.log, 'a', false);
    auto& b = w.own<Listener>(w.tasks, w.log, 'b', true);
    auto& closed = w.own<Listener>(w.tasks, w.log, 'c', true);
    w.app.onInit = [&] {
        w.tasks.add(a, "task::A");
        w.tasks.add(b, "task::B");
        w.tasks.add(closed, "task::C");
    };
    w.frame();
    a.start();
    w.frame();
    w.log.clear();
    CHECK(!w.tasks.windowMessage(5, 0, 0));
    b.start();
    CHECK(w.tasks.windowMessage(6, 0, 0));
    SAME(w.log, "a5 a6 b6 ");
}

void listsKnowThePartsOfAPicture() {
    FakeFiles loader;
    loader.parts[5] = {20, 5};
    loader.loadedUpTo = 10;
    FileList list;
    list.add(static_cast<FileKind>(0), 5);
    CHECK(!list.allLoaded(loader));  // the picture itself is there, the one it is drawn on isn't
    CHECK(!list.requestOnly(loader));
    CHECK_EQ(loader.requests, 2);
    loader.loadedUpTo = 30;
    CHECK(list.allLoaded(loader) && list.requestOnly(loader));
}

void loadsRebuildTheTasks() {
    struct Extra final : Task {
        using Task::Task;
        void main() override {
            for (;;) Fiber::yield();
        }
        void listFiles(FileList& list) override { list.add(static_cast<FileKind>(0), 50); }
        bool rebuild() override {
            CHECK(tasks().rebuilding());
            ++calls;
            if (calls == 1) {
                end();  // the state of the scenario stays what the load has made it
                start();
                return true;
            }
            return false;
        }
        int calls = 0;
    };
    World w;
    auto& extra = w.own<Extra>(w.tasks);
    extra.drawsInPicture = true;
    extra.hasNumbers = true;
    extra.savedNumbers = {7, 8};
    w.app.onInit = [&] { w.tasks.add(extra, "task::Extra"); };
    w.frame();
    extra.start();
    extra.shownBeforeLoad = true;
    w.host.loader.loadedUpTo = 10;
    w.host.loader.requests = 0;
    CHECK(w.tasks.rebuildAfterLoad());
    CHECK_EQ(extra.calls, 0);
    CHECK_EQ(w.host.loader.requests, 1);
    w.host.loader.loadedUpTo = 100;
    CHECK(w.tasks.rebuildAfterLoad());
    CHECK(extra.numbers == extra.savedNumbers);
    CHECK(extra.startedInScript && extra.shownBeforeLoad);
    CHECK(!w.tasks.rebuildAfterLoad());
    CHECK_EQ(extra.calls, 2);
    CHECK(!w.tasks.rebuilding());

    // A task that the script hasn't started: CARTAGRA.exe leaves its numbers alone.
    for (const LucaGame game : {LucaGame::Kanon, LucaGame::Cartagra}) {
        World other(taskRulesFor(game));
        auto& idle = other.own<Extra>(other.tasks);
        idle.hasNumbers = true;
        idle.savedNumbers = {7, 8};
        other.app.onInit = [&] { other.tasks.add(idle, "task::Extra"); };
        other.frame();
        idle.calls = 1;
        idle.numbers = {1, 2};
        other.tasks.rebuildAfterLoad();
        CHECK(idle.numbers == (game == LucaGame::Cartagra ? std::array<int, 2>{1, 2} : std::array<int, 2>{7, 8}));
    }
}

void broadcastsReachTheirTasks() {
    World w({.afterBackToTitle = true});
    struct Ears final : Task {
        Ears(TaskList& tasks, std::string& log, char letter) : Task(tasks), log(log), letter(letter) {}
        void main() override {
            for (;;) Fiber::yield();
        }
        void onSleep() override { log += std::string("sleep") + letter + " "; }
        void onWake() override { log += std::string("wake") + letter + " "; }
        void onBackToTitle() override { log += std::string("title") + letter + " "; }
        void afterBackToTitle() override { log += std::string("after") + letter + " "; }
        void onLanguageChange() override { log += std::string("language") + letter + " "; }
        void onMinimisedChange() override { log += std::string("window") + letter + " "; }
        void onLayersSwapped(int a, int b) override { log += letter + std::to_string(a) + std::to_string(b) + " "; }
        std::string& log;
        char letter;
    };
    auto& open = w.own<Ears>(w.tasks, w.log, 'o');
    auto& closed = w.own<Ears>(w.tasks, w.log, 'c');
    w.app.onInit = [&] {
        w.tasks.addGameTask(open, "task::Open");
        w.tasks.addGameTask(closed, "task::Closed");
        w.tasks.numberGameTasks({});
    };
    w.frame();
    open.start();
    w.frame();
    w.log.clear();
    w.tasks.sleep();
    w.tasks.wake();
    w.tasks.backToTitle();
    w.tasks.languageChanged();
    SAME(w.log, "sleepo wakeo titleo aftero titlec afterc languageo ");
    w.log.clear();
    closed.startedInScript = true;
    w.tasks.layersSwapped(1, 2, false);
    w.tasks.layersSwapped(3, 4, true);
    SAME(w.log, "o12 o34 c34 ");
    // Minimising is told once each way.
    w.host.minimised = true;
    SAME(w.logged(), "windowo windowc");
    SAME(w.logged(), "");
    w.host.minimised = false;
    SAME(w.logged(), "windowo windowc");
    CHECK(w.tasks.scriptTasks().empty());
}

void positionsAddUp() {
    struct Still final : Glide {
        explicit Still(float v) : v(v) {}
        float value() override { return v; }
        void reset() override { v = 0.0f; }
        float v;
    };
    Still five(5.0f), two(2.0f), ten(10.0f), one(1.0f);
    World w;
    LogTask& a = w.task("A");
    LogTask& b = w.task("B");
    a.notes = b.notes = false;
    w.app.onInit = [&] { w.tasks.add(a, "task::A"); };
    a.onInit = [&] { w.tasks.add(b, "task::B"); };
    b.offsetsX[0] = &five;
    b.offsetsX[7] = &two;
    b.offsetsY[0] = &five;
    b.offsetsY[1] = &two;
    a.offsetsX[3] = &ten;
    a.offsetsY[2] = &one;
    w.frame();
    a.start();
    b.start();
    CHECK_EQ(b.x(), 17.0f);
    CHECK_EQ(b.y(), 8.0f);
    CHECK_EQ(b.y(true), 5.0f);
    b.fixedY = true;
    CHECK_EQ(b.y(), 0.0f);
    b.end();
    CHECK_EQ(five.v, 0.0f);
    CHECK_EQ(ten.v, 10.0f);
}

void errorsLeaveTheFrame() {
    World w;
    LogTask& a = w.task("A");
    LogTask& b = w.task("B");
    w.app.onInit = [&] {
        w.tasks.add(a, "task::A");
        w.tasks.add(b, "task::B");
    };
    w.frame();
    a.onMain = [&] {
        Fiber::yield();
        nyan::fail("something is missing");
    };
    b.onMain = [&] {
        // Whatever a MAIN holds is given back when the tasks are stopped.
        struct Held {
            std::string& log;
            ~Held() { log += "freed"; }
        } held{w.log};
        for (;;) Fiber::yield();
    };
    a.start();
    b.start();
    w.frame();
    CHECK(luca_tests::throws([&] { w.frame(); }));
    CHECK(Fiber::running() == nullptr);
    w.log.clear();
    w.tasks.stop();
    SAME(w.log, "freed");
}

void taskTests() {
    bootRunsEveryInit();
    startsAndEndsFollowTheOrder();
    openMenusTakeTheInput();
    childrenTakeTheInputAtOnce();
    exesDifferInTheirCalls();
    mainWaitsForFiles();
    openingPhasesTakeTheirFrames();
    framesCallEverythingInOrder();
    hiddenTasksDontDraw();
    cartagraDrawsABackdrop();
    theScenarioPictureAsksForBehind();
    showingWaitsForThePicture();
    questionsAreKeptForAFrame();
    scriptNumbersFollowTheFile();
    childFibersHaveNamesOfTheirOwn();
    messagesGoDownTheTree();
    listsKnowThePartsOfAPicture();
    loadsRebuildTheTasks();
    broadcastsReachTheirTasks();
    positionsAddUp();
    errorsLeaveTheFrame();
}

// ---- input

// An Input with a clock, and a message window in the lower part of the screen.
struct Hands {
    explicit Hands(const InputRules& rules = InputRules::kanon()) : input(rules, 1280, 720) {
        areas.add(0, {0, 0, 1280, 500});
        areas.add(1, {0, 500, 1280, 220});
        frame.now = 10000.0;
        frame.messageAreas = &areas;
    }
    void run(int frames = 1) {
        for (int i = 0; i < frames; ++i) {
            frame.now += 1000.0 / 60.0;
            input.readMouse(frame);
            input.readKeysAndTouch(frame);
        }
    }
    // Presses, waits, lets go; ends in the frame that sees the release.
    void touch(float x, float y, int frames = 1) {
        input.pointers.touchDown(1, x, y);
        run(frames);
        input.pointers.touchUp(1);
        run(2);
    }

    TouchAreas areas;
    InputFrame frame;
    Input input;
};

void keysHaveEdges() {
    Hands hands;
    Keys& keys = hands.input.keys;
    hands.run();
    CHECK(hands.input.device == Device::Mouse && !hands.input.active);

    keys.setKey(1, bit(Key::Decide), true);
    hands.run();
    CHECK(keys.pressed == bit(Key::Decide) && keys.held == bit(Key::Decide) && keys.released == 0);
    CHECK(keys.devicePressed == bit(Key::Decide));
    CHECK(hands.input.device == Device::Keys && hands.input.active);
    keys.setKey(1, bit(Key::Decide), true);  // the system's own repeat
    hands.run();
    CHECK(keys.pressed == 0 && keys.isHeld(bit(Key::Decide)));
    // Another key for the same thing: no new press, and no release until both are up.
    keys.setPadButton(1, bit(Key::Decide), true);
    keys.setKey(1, bit(Key::Decide), false);
    hands.run();
    CHECK(keys.pressed == 0 && keys.released == 0 && keys.held != 0);
    keys.setPadButton(1, bit(Key::Decide), false);
    hands.run();
    CHECK(keys.held == 0 && keys.released == bit(Key::Decide));

    // Down and up between two frames: there for one.
    keys.setKey(2, bit(Key::Space), true);
    keys.setKey(2, bit(Key::Space), false);
    hands.run();
    CHECK(keys.isPressed(bit(Key::Space)));
    hands.run();
    CHECK(keys.held == 0 && keys.released == bit(Key::Space));

    // What somebody has used counts for nobody else until it is let go, and the mark stays a frame longer.
    keys.setKey(3, bits(Key::Cancel), true);
    hands.run();
    keys.use(bit(Key::Cancel));
    CHECK(!keys.isPressed(bit(Key::Cancel)) && !keys.isHeld(bit(Key::Cancel)));
    hands.run(3);
    CHECK(!keys.isHeld(bit(Key::Cancel)));
    keys.setKey(3, bits(Key::Cancel), false);
    hands.run();
    CHECK(keys.used == bit(Key::Cancel));
    hands.run();
    CHECK(keys.used == 0);

    // A key that isn't held can't be used up: it counts when it is pressed later.
    keys.use(~uint64_t{0});
    CHECK(keys.used == 0);
    keys.setKey(3, bits(Key::Cancel), true);
    hands.run();
    CHECK(keys.isPressed(bit(Key::Cancel)));
    keys.setKey(3, bits(Key::Cancel), false);
    hands.run(2);

    // The same for everything, from the next frame on.
    keys.setKey(4, bit(Key::Up), true);
    hands.run();
    keys.useHeldFromNextFrame();
    CHECK(keys.isHeld(bit(Key::Up)));
    hands.run();
    CHECK(!keys.isHeld(bit(Key::Up)));
    // It takes a key pressed right after it along.
    keys.setKey(5, bit(Key::Space), true);
    hands.run();
    CHECK(!keys.isHeld(bit(Key::Up)) && !keys.isPressed(bit(Key::Space)));
    keys.setKey(6, bit(Key::Tab), true);
    hands.run();
    CHECK(!keys.isHeld(bit(Key::Up)) && keys.isPressed(bit(Key::Tab)));

    // Shortcuts of the system, a menu of the window, the end.
    keys.setSystemKey(true);
    hands.run(2);
    CHECK(keys.held == 0);
    keys.setSystemKey(false);
    hands.run();
    CHECK(keys.isPressed(bit(Key::Tab)) && keys.isPressed(bit(Key::Up)));
    hands.frame.interrupted = true;
    hands.run();
    CHECK(keys.pressed == 0 && !keys.isHeld(~uint64_t{0}));
    hands.frame.interrupted = false;
    hands.run();
    CHECK(!keys.isHeld(~uint64_t{0}));
    keys.releaseAll();
    hands.run(2);
    CHECK(keys.held == 0 && keys.used == 0);
}

// The frames in which `keys` count as pressed again.
std::vector<int> repeats(Hands& hands, uint64_t keys, int frames, bool directions = false) {
    std::vector<int> found;
    for (int i = 0; i < frames; ++i) {
        hands.run();
        const Keys& state = hands.input.keys;
        if (((directions ? state.repeatedDirections : state.repeated) & keys) != 0) found.push_back(i);
    }
    return found;
}

void keysRepeat() {
    {
        Hands hands;
        hands.input.keys.setKey(1, bit(Key::Down), true);
        CHECK((repeats(hands, bit(Key::Down), 31) == std::vector<int>{0, 19, 24, 29}));
        CHECK(hands.input.keys.downRepeated() == false);
    }
    {
        // Half units at 120 Hz: the same times.
        Hands hands;
        hands.frame.units = 0.5;
        hands.input.keys.setKey(1, bit(Key::PageUp), true);
        CHECK((repeats(hands, bit(Key::PageUp), 60) == std::vector<int>{0, 39, 49, 59}));
    }
    {
        // Another key repeats now, the direction goes on by itself.
        Hands hands;
        Keys& keys = hands.input.keys;
        keys.setKey(1, bit(Key::Down), true);
        hands.run(5);
        keys.setKey(2, bit(Key::Decide), true);
        hands.run(20);
        CHECK(keys.repeated == bit(Key::Decide) && keys.repeatedDirections == bit(Key::Down));
        // Up goes before down when both are new, the stick before either.
        keys.releaseAll();
        hands.run(2);
        keys.setKey(1, bits(Key::Down, Key::Up), true);
        hands.run(20);
        CHECK(keys.repeated == bit(Key::Up));
        // Keys without a repeat of their own leave the running one alone.
        keys.setKey(3, bit(Key::F1), true);
        hands.run(5);
        CHECK(keys.repeated == bit(Key::Up) && keys.isHeld(bit(Key::F1)));
        CHECK(keys.upRepeated() && !keys.downRepeated());
    }
}

void stickIsFourKeys() {
    Hands hands;
    Keys& keys = hands.input.keys;
    keys.setStick(0.2f, 0.0f);
    hands.run();
    CHECK(keys.stickX == 0.0f && keys.held == 0);
    keys.setStick(0.25f + 0.75f * 0.5f, -0.25f - 0.75f * 0.25f);
    hands.run();
    CHECK(keys.stickX == 0.5f && keys.stickY == -0.25f && keys.held == 0);
    keys.setStick(0.93f, -1.0f);
    hands.run();
    CHECK(keys.pressed == bits(Key::StickRight, Key::StickUp) && keys.stickY == -1.0f);
    CHECK(keys.devicePressed == 0);
    CHECK(keys.rightRepeated() && keys.upPressed() && !keys.downPressed());

    // A list that is moved by the stick itself takes the axis for itself until the stick is back.
    keys.stickXUsed = true;
    hands.run();
    CHECK(keys.held == bit(Key::StickUp));
    keys.setStick(0.7f, -1.0f);
    hands.run();
    CHECK(keys.stickXUsed);
    keys.setStick(0.6f, -1.0f);
    hands.run();
    CHECK(!keys.stickXUsed);
    keys.setStick(1.0f, -1.0f);
    hands.run();
    CHECK(keys.pressed == bit(Key::StickRight));

    InputOptions options;
    options.stickIsDirection = false;
    hands.input.setOptions(options);
    keys.setStick(0.0f, 0.0f);
    hands.run(2);
    keys.setStick(0.0f, 1.0f);
    hands.run();
    CHECK(keys.isPressed(bit(Key::StickDown)) && !keys.downPressed() && !keys.downRepeated());
}

void wheelIsAKey() {
    Hands hands;
    Input& input = hands.input;
    input.mouse.turnWheel(-1);
    hands.run();
    CHECK(input.mouse.wheel == -1 && input.keys.pressed == bit(Key::WheelUp) && input.keys.held == bit(Key::WheelUp));
    CHECK(input.device == Device::Mouse);
    CHECK(input.keys.isPressed(Action::Log));
    input.mouse.turnWheel(-2);
    hands.run();
    CHECK(input.mouse.wheel == -2 && input.keys.isPressed(bit(Key::WheelUp)));
    input.mouse.turnWheel(1);
    input.mouse.turnSideWheel(3);
    hands.run();
    CHECK(input.keys.isPressed(bit(Key::WheelDown)) && !input.keys.isPressed(bit(Key::WheelUp)));
    CHECK(input.mouse.sideWheel == 3);
    hands.run();
    CHECK(input.mouse.wheel == 0 && input.mouse.sideWheel == 0 && input.keys.held == 0);

    // A list under the mouse takes the wheel for itself: no action for exactly one frame.
    input.keys.withhold(Key::WheelUp);
    input.mouse.turnWheel(-1);
    hands.run();
    CHECK(input.keys.isPressed(bit(Key::WheelUp)) && !input.keys.isPressed(Action::Log));
    input.mouse.turnWheel(-1);
    hands.run();
    CHECK(input.keys.isPressed(Action::Log));
}

void keysHaveActions() {
    const auto actionOfKey = [](Hands& hands, Key key) {
        Keys& keys = hands.input.keys;
        keys.setKey(9, bit(key), true);
        hands.run();
        Action found = Action::None;
        for (int i = 1; i < kActions; ++i) {
            if (keys.isPressed(static_cast<Action>(i))) found = static_cast<Action>(i);
        }
        keys.setKey(9, bit(key), false);
        hands.run(2);
        return found;
    };
    Hands kanon;
    Hands cartagra(InputRules::cartagra());
    Hands summer(InputRules::summerPockets());
    for (Hands* hands : {&kanon, &cartagra, &summer}) {
        CHECK(actionOfKey(*hands, Key::Decide) == Action::GoOn);
        CHECK(actionOfKey(*hands, Key::Cancel) == Action::NextWholeMessage);
        CHECK(actionOfKey(*hands, Key::Left) == Action::RewindOnce);
        CHECK(actionOfKey(*hands, Key::Up) == Action::Log);
        CHECK(actionOfKey(*hands, Key::Down) == Action::HideWindow);
        CHECK(actionOfKey(*hands, Key::PadR1) == Action::SkipWhileHeld);
        CHECK(actionOfKey(*hands, Key::PadL1) == Action::RewindWhileHeld);
        CHECK(actionOfKey(*hands, Key::SkipSwitch) == Action::SkipSwitch);
        CHECK(actionOfKey(*hands, Key::RewindSwitch) == Action::RewindSwitch);
        CHECK(actionOfKey(*hands, Key::StickUp) == Action::HideWindowStick);
        CHECK(actionOfKey(*hands, Key::StickLeft) == Action::JumpBackward);
        CHECK(actionOfKey(*hands, Key::StickRight) == Action::JumpForward);
        CHECK(actionOfKey(*hands, Key::PadX) == Action::SystemMenu);
        CHECK(actionOfKey(*hands, Key::Escape) == Action::SystemMenu);
        CHECK(actionOfKey(*hands, Key::A) == Action::AutoMode);
        CHECK(actionOfKey(*hands, Key::S) == Action::QuickSave);
        CHECK(actionOfKey(*hands, Key::F2) == Action::QuickLoad);
        CHECK(actionOfKey(*hands, Key::L) == Action::Language);
        CHECK(actionOfKey(*hands, Key::H) == Action::ButtonHelp);
        CHECK(actionOfKey(*hands, Key::X) == Action::NextWholeMessage);
        CHECK(actionOfKey(*hands, Key::Ctrl) == Action::None);
    }
    CHECK(actionOfKey(kanon, Key::F5) == Action::None);
    // The keyboard's F5 to F8 are dead there; a pad button with the same bit does something.
    CHECK(actionOfKey(cartagra, Key::F5) == Action::None);
    CHECK(actionOfKey(cartagra, Key::F8) == Action::None);
    const auto actionOfPad = [](Hands& hands, Key key, Action action) {
        hands.input.keys.setPadButton(9, bit(key), true);
        hands.run();
        const bool pressed = hands.input.keys.isPressed(action);
        hands.input.keys.setPadButton(9, bit(key), false);
        hands.run(2);
        return pressed;
    };
    CHECK(actionOfPad(cartagra, Key::F5, Action::SkipWhileHeld));
    CHECK(actionOfPad(cartagra, Key::F8, Action::RewindSwitch));

    // The numbers of the settings.
    for (const bool fastest : {false, true}) {
        for (int number = 0; number < (fastest ? kActions : 0x17); ++number) {
            CHECK_EQ(Keys::numberOf(Keys::actionOf(number, fastest), fastest), number);
        }
    }
    CHECK_EQ(Keys::numberOf(Action::RewindWhileHeld, false), 6);
    CHECK_EQ(Keys::numberOf(Action::ButtonHelp, false), 0x16);
    CHECK(Keys::actionOf(200, false) == Action::None && Keys::actionOf(-1, true) == Action::None);
    CHECK_EQ(kanon.input.keys.assigned[32], 15);
    CHECK_EQ(cartagra.input.keys.assigned[28], 19);

    InputOptions options;
    options.r1 = 1;
    options.l1 = 2;
    options.wheelDown = 2;
    options.pageUp = 0;
    options.select = 0;
    options.skipSpeed = 4;
    for (Hands* hands : {&kanon, &cartagra}) {
        hands->input.keys.assigned[hands == &kanon ? 35 : 31] = 1;
        hands->input.setOptions(options);
        CHECK(actionOfKey(*hands, Key::PadL1) == Action::None);
        CHECK(actionOfKey(*hands, Key::PageUp) == Action::GoOn);
        CHECK(actionOfKey(*hands, Key::PadSelect) == Action::QuickLoad);
        hands->input.mouse.turnWheel(1);
        hands->run();
        CHECK(hands->input.keys.isPressed(Action::GoOn));
    }
    CHECK(actionOfKey(kanon, Key::C) == Action::SkipSwitch);
    CHECK(actionOfKey(cartagra, Key::C) == Action::FastestSkipSwitch);
    CHECK(actionOfKey(cartagra, Key::RewindHeld) == Action::FastestRewindWhileHeld);

    // Keys a task reads itself, and times when nothing may be skipped.
    kanon.input.setOptions({});
    kanon.frame.ownKeys = bits(Key::Left, Key::Right);
    CHECK(actionOfKey(kanon, Key::Left) == Action::None && actionOfKey(kanon, Key::PadR1) == Action::SkipWhileHeld);
    kanon.frame.skipKeysOff = true;
    CHECK(actionOfKey(kanon, Key::PadR1) == Action::None && actionOfKey(kanon, Key::PadL1) == Action::None);
    CHECK(actionOfKey(kanon, Key::SkipSwitch) == Action::SkipSwitch);
    kanon.input.keys.neverActions = bit(Key::Space);
    CHECK(actionOfKey(kanon, Key::Space) == Action::None);
}

void keysAnswerQuestions() {
    Hands hands;
    Keys& keys = hands.input.keys;
    CHECK_EQ(keys.digitPressed(), -1);
    keys.setKey(1, bits(Key::Digit7, Key::Digit9), true);
    hands.run();
    CHECK_EQ(keys.digitPressed(), 7);
    keys.use(bit(Key::Digit7));
    CHECK_EQ(keys.digitPressed(), 9);
    keys.releaseAll();

    keys.setKey(1, bit(Key::Decide), true);
    keys.setStick(1.0f, 0.0f);
    hands.run();
    CHECK(keys.isPressedAlone(Action::GoOn));
    keys.releaseAll();
    hands.run();
    keys.setKey(2, bit(Key::Ctrl), true);
    keys.setKey(1, bit(Key::Decide), true);
    hands.run();
    CHECK(keys.isPressed(Action::GoOn) && !keys.isPressedAlone(Action::GoOn));
    // Ctrl was pressed ten frames later than Enter.
    keys.releaseAll();
    hands.run(2);
    keys.setKey(1, bit(Key::Decide), true);
    hands.run(10);
    keys.setKey(2, bit(Key::Ctrl), true);
    hands.run(4);
    CHECK(std::abs(keys.heldFor(bit(Key::Ctrl)) - 50) <= 1);
    CHECK(std::abs(keys.heldFor(bit(Key::Decide)) - 216) <= 1);
    CHECK_EQ(keys.heldFor(bit(Key::Space)), 0);

    // A game that plays by itself.
    keys.releaseAll();
    hands.run(2);
    hands.frame.automatic = bit(Key::Decide);
    int presses = 0;
    for (int i = 0; i < 90; ++i) {
        hands.run();
        presses += keys.isPressed(bit(Key::Decide));
        CHECK(keys.devicePressed == 0);
    }
    CHECK_EQ(presses, 3);
}

void mouseHasButtons() {
    Hands hands;
    Mouse& mouse = hands.input.mouse;
    // Before the first event it is nowhere; with that one it has moved, though it is where it was.
    hands.run(2);
    CHECK(mouse.ignorePosition && !mouse.moved && !hands.input.pointers.isMouse);
    mouse.moveTo(300.0f, 200.0f);
    hands.run();
    CHECK(mouse.moved && mouse.ignorePosition && mouse.x == 300.0f && mouse.inside);
    hands.run();
    CHECK(mouse.moved && !mouse.ignorePosition && hands.input.device == Device::Mouse);
    CHECK(!mouse.changedPlace && (mouse.previous == Point{300.0f, 200.0f}));
    hands.run();
    CHECK(!mouse.moved && !hands.input.active);
    mouse.moveTo(1280.0f, 200.0f);
    hands.run();
    CHECK(!mouse.inside && mouse.moved && hands.input.active);
    CHECK(mouse.changedPlace && (mouse.previous == Point{300.0f, 200.0f}));

    mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(mouse.left.pressed && mouse.left.held && mouse.left.clicked());
    mouse.left.used = true;
    CHECK(!mouse.left.clicked() && !mouse.left.down());
    hands.run();
    CHECK(!mouse.left.pressed && mouse.left.held && !mouse.left.down());
    // Right besides left is a button of its own.
    mouse.setButton(Mouse::Right, true);
    hands.run();
    CHECK(mouse.both.pressed && mouse.both.held && !mouse.right.held && !mouse.lastWasRight);
    mouse.setButton(Mouse::Left, false);
    hands.run();
    CHECK(mouse.left.released && !mouse.left.used && mouse.both.released && mouse.right.pressed && mouse.lastWasRight);
    mouse.setButton(Mouse::Right, false);
    hands.run();
    CHECK(mouse.right.released && !mouse.right.held);
    // Left besides right: both, and the right one stays held.
    mouse.setButton(Mouse::Right, true);
    hands.run();
    mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(mouse.both.pressed && mouse.right.held && mouse.left.pressed && !mouse.right.pressed);
    mouse.setButton(Mouse::Left, false);
    mouse.setButton(Mouse::Right, false);
    hands.run();
    CHECK(!mouse.both.held && !mouse.right.held && !mouse.left.held);

    // A click between two frames, twice.
    mouse.setButton(Mouse::Middle, true);
    mouse.setButton(Mouse::Middle, false);
    hands.run();
    CHECK(mouse.middle.pressed && mouse.middle.held);
    mouse.doubleClick(Mouse::Left);
    mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(mouse.middle.released && mouse.left.pressed && mouse.left.doubleClicked);
    mouse.setButton(Mouse::Left, false);
    hands.run();
    CHECK(!mouse.left.doubleClicked);
    mouse.setButton(Mouse::Back, true);
    mouse.setButton(Mouse::Back, false);
    hands.run();
    CHECK(mouse.back.pressed && !mouse.forward.held);
    hands.run();
    CHECK(mouse.back.released);
    mouse.setButton(Mouse::Forward, true);
    hands.run(3);
    CHECK(mouse.forward.held);
    mouse.setButton(Mouse::Forward, false);
    hands.run();
    CHECK(mouse.forward.held);
    hands.run();
    CHECK(mouse.forward.released && !mouse.forward.held);
    hands.frame.alive = false;
    mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(!mouse.left.held && !mouse.left.pressed);
}

void cursorHides() {
    Hands hands;
    Input& input = hands.input;
    Mouse& mouse = input.mouse;
    mouse.moveTo(10.0f, 10.0f);
    hands.run(2);
    CHECK(input.pointers.isMouse && !mouse.cursorHidden());
    // While the script runs it goes after two seconds.
    input.setCursor(1);
    CHECK(mouse.cursorHidden() && input.device == Device::Touch && !input.pointers.isMouse);
    mouse.moveTo(12.0f, 10.0f);
    hands.run();
    CHECK(!mouse.cursorHidden() && mouse.cursorMode == 1 && input.pointers.isMouse);
    hands.run(119);
    CHECK(!mouse.cursorHidden());
    hands.run(3);
    CHECK(mouse.cursorHidden());

    // The pad takes it away until the mouse is used.
    input.setCursor(0);
    CHECK(!mouse.cursorHidden() && input.device == Device::Mouse && input.pointers.isMouse);
    input.keys.setPadButton(1, bit(Key::Decide), true);
    hands.run();
    CHECK(mouse.cursorHidden() && mouse.cursorMode == -1 && input.device == Device::Keys && !input.pointers.isMouse);
    input.keys.setPadButton(1, 0, false);
    hands.run(2);
    mouse.setButton(Mouse::Left, true);
    CHECK(!mouse.cursorHidden() && mouse.cursorMode == 0);
    mouse.setButton(Mouse::Left, false);
    hands.run(2);

    // The window has changed under the mouse: nine movements are the window's.
    input.hideCursor();
    mouse.cursorMode = -2;
    int movements = 0;
    while (mouse.cursorHidden() && movements < 20) mouse.moveTo(100.0f + static_cast<float>(++movements), 50.0f);
    CHECK_EQ(movements, 10);
    CHECK_EQ(mouse.cursorMode, 0);

    // A dialog asks for the cursor on its button.
    hands.run(2);
    CHECK(!input.takeCursorWish().has_value());
    input.moveCursor({640.0f, 400.0f});
    CHECK((input.takeCursorWish() == Point{640.0f, 400.0f}) && !input.takeCursorWish().has_value());
}

void fingersTap() {
    Hands hands;
    Input& input = hands.input;
    Pointers& pointers = input.pointers;
    pointers.touchDown(7, 100.9f, 600.0f);
    hands.run();
    CHECK(pointers.pressed() && pointers.down() && pointers.touches() == 1 && !pointers.isMouse);
    CHECK(input.device == Device::Touch && input.active);
    CHECK((pointers[0].position == Point{100.0f, 600.0f}));  // whole pixels
    pointers.touchMove(7, 109.0f, 605.0f);
    pointers.touchUp(7);
    hands.run();
    CHECK(pointers.down() && !pointers.pressed() && !pointers.tapped());
    hands.run();
    CHECK(!pointers.down() && pointers.tapped() && pointers.firstPress() && !pointers[0].doubleTap);
    CHECK(pointers.flickX() == 0.0f && pointers.flickY() == 0.0f);
    hands.run();
    CHECK(!pointers.tapped() && !pointers.anyPress());
    // Its place is kept until the mouse is used.
    CHECK((pointers.lastTouch == Point{109.0f, 605.0f}));
    input.mouse.moveTo(5.0f, 6.0f);
    hands.run();
    CHECK(!pointers.lastTouch.has_value() && pointers.isMouse);

    // A second one soon after and near by. Its last movement is just quick enough for a flick, too.
    pointers.touchDown(1, 120.0f, 610.0f);
    hands.run();
    pointers.touchMove(1, 130.0f, 610.0f);
    pointers.touchUp(1);
    hands.run(2);
    CHECK(pointers.tapped() && pointers[0].doubleTap && pointers.flickX() == 10.0f);
    hands.run();
    hands.touch(300.0f, 610.0f);
    CHECK(pointers.tapped() && !pointers[0].doubleTap);
    hands.run(60);
    hands.touch(300.0f, 610.0f);
    CHECK(pointers.tapped() && !pointers[0].doubleTap);
    pointers.use();
    CHECK(!pointers.tapped());
    hands.run(3);

    // Too long, and too far.
    hands.touch(300.0f, 300.0f, 20);
    CHECK(!pointers.tapped() && !pointers.anyPress());
    hands.run();
    pointers.touchDown(1, 300.0f, 300.0f);
    for (int i = 1; i <= 6; ++i) {
        hands.run();
        pointers.touchMove(1, 300.0f, 300.0f + 9.0f * static_cast<float>(i));
    }
    hands.run(4);
    pointers.touchUp(1);
    hands.run(2);
    CHECK(!pointers.tapped() && !pointers.down());

    // Taken away by the system: nothing.
    hands.run(3);
    pointers.touchDown(1, 300.0f, 300.0f);
    hands.run(2);
    pointers.cancelTouches();
    hands.run();
    CHECK(!pointers.tapped() && !pointers.down() && !pointers.anyPress());
}

void fingersRest() {
    Hands hands;
    Pointers& pointers = hands.input.pointers;
    pointers.touchDown(1, 500.0f, 600.0f);
    int first = -1;
    int steady = -1;
    int longPress = -1;
    for (int i = 0; i < 60; ++i) {
        hands.run();
        if (first < 0 && pointers.firstPress()) first = i;
        if (steady < 0 && pointers.steady()) steady = i;
        if (longPress < 0 && pointers.longPress(40.0f)) longPress = i;
    }
    CHECK_EQ(first, 5);    // 70 ms after the press
    CHECK_EQ(steady, 10);  // 150 ms
    CHECK_EQ(longPress, 40);
    CHECK(pointers.steadySideways() && pointers.anyPress() && !pointers.firstPress());
    pointers[0].usedLongPress = true;
    CHECK(!pointers.longPress(40.0f));
    pointers.touchMove(1, 503.0f, 600.0f);
    hands.run();
    CHECK(pointers[0].stillFor == 0.0f && pointers.dragX() == 3.0f);
    CHECK(pointers.speedX() == 1.0f || pointers.speedX() == 3.0f);
    pointers[0].usedDrag = true;
    CHECK(pointers.dragX() == 0.0f && !pointers.steady());

    pointers.holdHere();
    CHECK(pointers[0].start == pointers[0].position && pointers[0].steady);
}

void fingersFlick() {
    Hands hands;
    Pointers& pointers = hands.input.pointers;
    // To the right, 60 pixels a frame.
    pointers.touchDown(1, 100.0f, 600.0f);
    hands.run();
    pointers.touchMove(1, 160.0f, 610.0f);
    hands.run();
    CHECK(pointers.earlyFlickX() == 60.0f && pointers.quickFlickX() == 60.0f && pointers.earlyFlickY() == 0.0f);
    CHECK(pointers.flicksRight() && !pointers.flicksLeft() && !pointers.flicksDown());
    pointers.touchMove(1, 220.0f, 620.0f);
    hands.run();
    CHECK(pointers.earlyFlickX() == 0.0f && !pointers.flicksRight());  // given already
    pointers.touchUp(1);
    hands.run();
    CHECK(pointers.flickX() == 0.0f);
    hands.run();
    CHECK(pointers.flickX() == 60.0f && pointers.flickedRight() && !pointers.tapped());
    CHECK(pointers.skipFlick());
    pointers.useFlick();
    CHECK(pointers.flickX() == 0.0f && !pointers.flickedRight());
    hands.run();
    CHECK(pointers[0].flick.x == 0.0f && pointers[0].state == Pointer::State::Idle);

    // Upwards. Only the direction that is larger answers.
    pointers.touchDown(1, 100.0f, 600.0f);
    hands.run();
    pointers.touchMove(1, 130.0f, 520.0f);
    hands.run();
    CHECK(pointers.earlyFlickY() == -80.0f && pointers.earlyFlickX() == 0.0f && pointers.flicksUp());
    pointers.touchUp(1);
    hands.run(2);
    // Sideways goes first and takes the mark, though it isn't the direction.
    CHECK(pointers[0].flick.x == 30.0f && pointers[0].flick.y == 0.0f);
    CHECK(pointers.flickX() == 0.0f && pointers.flickY() == 0.0f);
    hands.run();

    // A jump isn't a flick.
    pointers.touchDown(1, 100.0f, 100.0f);
    hands.run();
    pointers.touchMove(1, 100.0f, 400.0f);
    hands.run();
    CHECK(pointers[0].usedFlick && pointers.earlyFlickY() == 0.0f);
    pointers.cancelTouches();
    hands.run(2);

    // Late in the press the speed counts, not the way of one frame: 45 pixels in 16.7 ms are enough, 41 aren't.
    for (const float step : {45.0f, 41.0f}) {
        pointers.touchDown(1, 100.0f, 100.0f);
        hands.run(30);
        pointers.touchMove(1, 100.0f + step, 100.0f);
        hands.run();
        CHECK((pointers.earlyFlickX() != 0.0f) == (step == 45.0f));
        CHECK((pointers.quickFlickX() != 0.0f) == (step == 45.0f));
        pointers.cancelTouches();
        hands.run(2);
    }

    // The wheel turns pages if it may.
    hands.input.mouse.turnSideWheel(-1);
    hands.input.mouse.turnWheel(-1);
    hands.run();
    CHECK(!pointers.flickedLeft() && !pointers.pullsDown());
    InputOptions options;
    options.wheelTurnsPages = true;
    hands.input.setOptions(options);
    CHECK(pointers.flickedLeft() && pointers.flicksLeft() && !pointers.flickedRight());
    CHECK(pointers.flicksDown() && pointers.pullsDown() && !pointers.flicksUp());
}

void fingersSwipe() {
    Hands hands;
    Input& input = hands.input;
    Pointers& pointers = input.pointers;
    InputOptions options;
    const auto swipe = [&](float x, float y, float byX, float byY) {
        pointers.cancelTouches();
        hands.run(2);
        pointers.touchDown(1, x, y);
        hands.run();
        for (int i = 1; i <= 10; ++i) {
            pointers.touchMove(1, x + byX * static_cast<float>(i) / 10.0f, y + byY * static_cast<float>(i) / 10.0f);
            hands.run();
        }
    };
    // Half the screen times 0.8 is all of it.
    options.swipeSkips = 1;
    input.setOptions(options);
    swipe(200.0f, 600.0f, 128.0f, 30.0f);
    CHECK(pointers.skipAmount(false) == 128.0f / 512.0f && pointers.skipSwipe == 128.0f / 512.0f);
    CHECK(pointers.rewindAmount(false) == 0.0f && pointers.swipeAmount() == 0.25f);
    swipe(200.0f, 600.0f, 20.0f, 0.0f);
    CHECK(pointers.skipAmount(false) == 0.0f && pointers.skipAmount(true) == 20.0f / 512.0f);
    swipe(200.0f, 600.0f, 60.0f, 70.0f);
    CHECK(pointers.skipAmount(false) == 0.0f && pointers.skipSwipe == 0.0f);
    swipe(800.0f, 600.0f, -256.0f, 0.0f);
    CHECK(pointers.rewindAmount(false) == 0.5f && pointers.skipAmount(true) == 0.0f && pointers.swipeAmount() == -0.5f);
    // Only over the message.
    swipe(200.0f, 400.0f, 128.0f, 150.0f);
    CHECK(pointers.skipAmount(true) == 0.0f && pointers.rewindAmount(true) == 0.0f);

    // The other way round.
    options.swipeDirection = 1;
    input.setOptions(options);
    swipe(800.0f, 600.0f, -256.0f, 0.0f);
    CHECK(pointers.skipAmount(false) == 0.5f && pointers.skipSwipe == 0.5f && pointers.rewindAmount(false) == 0.0f);
    // The signed way knows nothing of the option.
    CHECK(pointers.swipeAmount() == -0.5f);
    swipe(200.0f, 600.0f, 128.0f, 0.0f);
    CHECK(pointers.skipAmount(true) == 0.0f && pointers.rewindAmount(false) == 0.25f && pointers.swipeAmount() == 0.25f);

    // Lines not read yet need Ctrl, and Ctrl may be forbidden; rewinding never is.
    options = {};
    input.setOptions(options);
    swipe(200.0f, 600.0f, 128.0f, 0.0f);
    CHECK(pointers.skipAmount(false) == 0.0f && pointers.skipSwipe == 0.0f);
    hands.frame.messageRead = true;
    hands.run();
    CHECK(pointers.skipAmount(false) == 0.25f && pointers.skipSwipe == 0.25f);
    hands.frame.messageRead = false;
    input.keys.setKey(1, bit(Key::Ctrl), true);
    hands.run();
    CHECK(pointers.skipAmount(false) == 0.25f);
    hands.frame.ctrlSkips = false;
    hands.run();
    CHECK(pointers.skipAmount(false) == 0.0f);
    options.swipeSkips = 2;
    input.setOptions(options);
    hands.frame.ctrlSkips = hands.frame.messageRead = true;
    hands.run();
    CHECK(pointers.skipAmount(false) == 0.0f && !pointers.skipFlick());

    // A quick movement against the direction is told at once.
    options.swipeSkips = 0;
    input.setOptions(options);
    pointers.cancelTouches();
    hands.run(2);
    pointers.touchDown(1, 800.0f, 600.0f);
    hands.run();
    pointers.touchMove(1, 750.0f, 600.0f);
    hands.run();
    CHECK(pointers.rewindSwipe == 1.0f && pointers.skipSwipe == 0.0f);
}

void earlyKeys() {
    Hands hands(InputRules::littleBusters());
    Keys& keys = hands.input.keys;
    InputOptions options;
    options.start = 0;
    options.up = 1;
    options.wheelUp = 1;
    options.pageUp = 1;
    hands.input.setOptions(options);
    hands.run();
    CHECK(keys.of(Action::QuickSave) == bits(Key::PadStart, Key::F1, Key::S));
    CHECK(keys.of(Action::QuickLoad) == bit(Key::F2));
    CHECK(keys.of(Action::Keywords) == bit(Key::Up));
    CHECK(keys.of(Action::RewindOnce) == bits(Key::Left, Key::WheelUp));
    CHECK(keys.of(Action::HideWindow) == bits(Key::Space, Key::PageUp));
    CHECK(keys.of(Action::Log) == bits(Key::PadY, Key::M));
    CHECK(keys.of(Action::SystemMenu) == bits(Key::PadX, Key::Escape, Key::W));
    options.start = 1;
    hands.input.setOptions(options);
    hands.run();
    CHECK(keys.of(Action::QuickSave) == bit(Key::F1));

    // No key takes the mouse's place, and a press is a long one only if the option lets the mouse make gestures: a finger's, too.
    Pointers& pointers = hands.input.pointers;
    hands.input.setCursor(0);
    keys.setKey(1, bit(Key::A), true);
    hands.run(2);
    CHECK(hands.input.device == Device::Mouse && pointers.isMouse);
    keys.setKey(1, bit(Key::A), false);
    // A finger that is down when the mouse's arrow comes back is still a finger.
    pointers.touchDown(3, 200.0f, 200.0f);
    hands.run();
    hands.input.setCursor(0);
    CHECK(!pointers.isMouse);
    pointers.touchUp(3);
    hands.run(2);
    CHECK(pointers.tapped());
    // A pad's stick is no more than its four keys: nothing below their mark.
    keys.setStick(0.5f, 0.0f);
    hands.run();
    CHECK_EQ(keys.stick().x, 0.0f);
    keys.setStick(0.95f, 0.0f);
    hands.run();
    CHECK(keys.stick().x > 0.0f);
    keys.setStick(0.0f, 0.0f);
    hands.run();
    // Outside of the picture the mouse is at its edge.
    hands.input.mouse.moveTo(-20.0f, 5000.0f);
    hands.run();
    CHECK_EQ(hands.input.mouse.x, 0.0f);
    CHECK_EQ(hands.input.mouse.y, 719.0f);
    pointers.touchDown(1, 400.0f, 300.0f);
    options.mouseGestures = false;
    hands.input.setOptions(options);
    hands.run(60);
    CHECK(pointers.down() && !pointers.longPress(40.0f));
    options.mouseGestures = true;
    hands.input.setOptions(options);
    CHECK(pointers.longPress(40.0f));
}

void twoFingers() {
    for (const bool cartagra : {false, true}) {
        Hands hands(cartagra ? InputRules::cartagra() : InputRules::kanon());
        Pointers& pointers = hands.input.pointers;
        pointers.touchDown(1, 400.0f, 300.0f);
        hands.run(2);
        pointers.touchDown(2, 500.0f, 300.0f);
        hands.run();
        CHECK(pointers.pressed(1) && pointers.down(0) && pointers.touches() == 2);
        CHECK((pointers.firstWhenSecondCame == Point{400.0f, 300.0f}));
        CHECK(pointers[0].usedTap && pointers[1].usedFlick == false);
        CHECK(pointers[0].usedFlick == cartagra);
        CHECK(pointers.pinch(500.0f, 0.0f, 1.0f) == 0.0f);
        pointers.touchMove(1, 350.0f, 300.0f);
        pointers.touchMove(2, 550.0f, 300.0f);
        hands.run();
        CHECK(pointers.pinch(500.0f, 0.0f, 1.0f) == 0.2f);  // 100 pixels more, by 500
        CHECK(pointers.pinch(500.0f, 0.0f, 101.0f) == 0.0f);
        CHECK(pointers[1].usedFlick);
        pointers.touchMove(1, 425.0f, 300.0f);
        pointers.touchMove(2, 475.0f, 300.0f);
        hands.run();
        CHECK(pointers.pinch(500.0f, 0.0f, 1.0f) == -0.5f);  // half of what it was
        CHECK(pointers.pinch(500.0f, 60.0f, 1.0f) == 0.0f);  // together

        // The first one leaves; the second one takes its place, and its own is given up 30 ms later.
        pointers.touchUp(1);
        hands.run();
        CHECK(pointers.touches() == 2);
        hands.run();
        CHECK(pointers.touches() == 1 && pointers[0].position.x == 475.0f && !pointers[0].pressed);
        CHECK(pointers[1].down);
        hands.run();
        CHECK(pointers[1].down);
        hands.run();
        CHECK(!pointers[1].down && pointers[0].down);
        pointers.touchUp(2);
        hands.run(2);
        CHECK(!pointers.tapped() && !pointers[0].down);
    }
}

void mouseIsAFinger() {
    Hands hands;
    Input& input = hands.input;
    Pointers& pointers = input.pointers;
    input.mouse.moveTo(200.0f, 600.0f);
    hands.run(3);
    CHECK(pointers.isMouse && (pointers[0].position == Point{200.0f, 600.0f}) && !pointers.down());
    input.mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(pointers.pressed() && pointers.touches() == 0 && !pointers[0].touching && input.device == Device::Mouse);
    // However long it takes, it is a click; resting isn't a long press unless the mouse makes gestures.
    hands.run(60);
    CHECK(!pointers.longPress(40.0f) && !pointers.steady());
    input.mouse.setButton(Mouse::Left, false);
    hands.run();
    CHECK(pointers.tapped());
    hands.run();

    // A press starts where the mouse was a frame ago.
    input.mouse.moveTo(210.0f, 600.0f);
    input.mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(pointers[0].start.x == 200.0f && pointers[0].position.x == 210.0f);
    const auto drag = [&](bool stops) {
        for (int i = 1; i <= 4; ++i) {
            input.mouse.moveTo(210.0f + 60.0f * static_cast<float>(i), 600.0f);
            hands.run();
        }
        if (!stops) input.mouse.moveTo(510.0f, 600.0f);
        input.mouse.setButton(Mouse::Left, false);
        hands.run();
    };
    drag(false);
    CHECK(pointers.flickX() == 0.0f && !pointers.tapped());
    hands.run();
    InputOptions options;
    options.mouseGestures = true;
    options.swipeSkips = 1;
    for (const bool byTask : {false, true}) {
        input.setOptions(byTask ? InputOptions{} : options);
        hands.frame.mouseGestures = byTask;
        // The mouse has to be let go while it moves.
        for (const bool stops : {true, false}) {
            input.mouse.moveTo(210.0f, 600.0f);
            hands.run();
            input.mouse.setButton(Mouse::Left, true);
            hands.run();
            drag(stops);
            CHECK(pointers.flickX() == (stops ? 0.0f : 60.0f));
            CHECK(pointers.skipFlick() != stops);
            hands.run();
        }
    }
    hands.frame.mouseGestures = false;

    // A finger takes over, and the mouse events Windows makes of it don't count.
    pointers.touchDown(1, 50.0f, 50.0f);
    hands.run();
    CHECK(!pointers.isMouse && input.device == Device::Touch);
    input.mouse.moveTo(50.0f, 50.0f);
    input.mouse.setButton(Mouse::Left, true);
    hands.run();
    CHECK(!input.mouse.moved && !input.mouse.left.held && !pointers.isMouse);
    input.mouse.setButton(Mouse::Left, false);
    pointers.touchUp(1);
    hands.run(3);
    CHECK(!pointers.isMouse && (pointers[0].position == Point{50.0f, 50.0f}));
    input.mouse.moveTo(60.0f, 50.0f);
    hands.run();
    CHECK(pointers.isMouse && input.device == Device::Mouse && pointers[0].position.x == 60.0f);
}

void areasAreFound() {
    Hands hands;
    Input& input = hands.input;
    TouchAreas areas;
    CHECK_EQ(areas.at({5.0f, 5.0f}), -1);
    float x = 100.0f;
    TouchAreas::Area moving;
    moving.id = 3;
    moving.box = [&x] { return TouchAreas::Box{x, 100.0f, 50.0f, 20.0f}; };
    moving.left = 10.0f;
    moving.bottom = 5.0f;
    areas.add(moving);
    areas.add(-2, {0.0f, 0.0f, 300.0f, 300.0f});
    areas.add(4, {140.0f, 100.0f, 50.0f, 20.0f});
    TouchAreas::Area round;
    round.id = 5;
    round.box = [] { return TouchAreas::Box{250.0f, 250.0f}; };
    round.radius = 10.0f;
    areas.add(round);
    // Left and top edge belong to it, right and bottom don't; the first one wins, unless its number is negative.
    CHECK_EQ(areas.at({90.0f, 100.0f}), 3);
    CHECK_EQ(areas.at({89.0f, 100.0f}), -2);
    CHECK_EQ(areas.at({149.0f, 124.0f}), 3);
    CHECK_EQ(areas.at({150.0f, 110.0f}), 4);
    CHECK_EQ(areas.at({120.0f, 125.0f}), -2);
    CHECK_EQ(areas.at({256.0f, 258.0f}), 5);
    CHECK_EQ(areas.at({258.0f, 258.0f}), -2);
    CHECK_EQ(areas.at({400.0f, 10.0f}), -1);
    x = 400.0f;
    CHECK_EQ(areas.at({145.0f, 110.0f}), 4);
    CHECK_EQ(areas.at({145.0f, 110.0f}, {50.0f, 0.0f}), -2);
    CHECK_EQ(areas.at({470.0f, 110.0f}, {50.0f, 0.0f}), 3);

    CHECK_EQ(areas.underMouse(input, {}), -1);
    input.mouse.moveTo(150.0f, 100.0f);
    hands.run(2);
    CHECK_EQ(areas.underMouse(input, {}), 4);
    CHECK_EQ(areas.underMouse(input, {0.0f, -1.0f}), -2);
    CHECK_EQ(areas.under(input.pointers), 4);
    input.pointers[0].used = true;
    CHECK_EQ(areas.under(input.pointers), -1);
    areas.unlink();
    CHECK(areas.empty());
}

void oneTakesItAll() {
    Hands hands;
    Input& input = hands.input;
    input.mouse.setButton(Mouse::Left, true);
    input.keys.setKey(1, bit(Key::Decide), true);
    hands.run();
    input.useEverything();
    CHECK(!input.mouse.left.clicked() && !input.keys.isPressed(Action::GoOn) && !input.pointers.pressed());
    CHECK(input.mouse.ignorePosition);
    input.freeEverything();
    CHECK(input.mouse.left.clicked() && input.keys.isPressed(Action::GoOn) && input.pointers.pressed());

    // Typing into a text field isn't the keyboard's turn.
    input.mouse.setButton(Mouse::Left, false);
    input.keys.releaseAll();
    hands.run(3);
    input.device = Device::Touch;
    input.ignoredDevice = static_cast<int>(Device::Keys);
    input.keys.setKey(1, bit(Key::Decide), true);
    hands.run();
    CHECK(input.device == Device::Touch);
    input.ignoredDevice = -1;
    hands.run();
    CHECK(input.device == Device::Keys);
    // Neither are the keys that go with the mouse.
    input.keys.releaseAll();
    input.device = Device::Mouse;
    input.keys.setKey(2, bit(Key::X), true);
    hands.run();
    CHECK(input.device == Device::Mouse);
    input.keys.setKey(3, bit(Key::Ctrl), true);
    hands.run();
    CHECK(input.device == Device::Mouse);  // X is still held
    input.keys.releaseAll();
    input.keys.setKey(3, bit(Key::Ctrl), true);
    hands.run();
    CHECK(input.device == Device::Keys);
}

// What the code of each exe does with the same input (LOOPERS.exe and SummerPocketsRB.exe as far as it can be told).
void exesDifferInTheirInput() {
    struct Expected {
        LucaGame game;
        bool f4, f5;            // the keyboard has the key
        bool cursorGoes;        // when the pad is used
        bool ctrlIsKeyboard;    // Ctrl alone makes it the last device
        bool secondFinger;      // takes the first one's flick away
        bool swipeAsks;
    };
    constexpr Expected kExpected[] = {
        {LucaGame::Kanon, true, true, true, true, false, false},
        {LucaGame::Unknown, true, true, true, true, false, false},
        {LucaGame::Cartagra, false, false, true, false, true, true},
        {LucaGame::SummerPocketsRB, true, false, true, false, true, true},
        {LucaGame::Air, true, false, true, true, false, true},
        {LucaGame::Lunaria, true, false, false, true, false, false},
        {LucaGame::Loopers, true, true, false, true, false, false},
    };
    for (const Expected& expected : kExpected) {
        const InputRules rules = inputRulesFor(expected.game);
        CHECK(rules.forbiddenSkipStopsSwipe == expected.swipeAsks);
        Hands hands(rules);
        Input& input = hands.input;
        input.mouse.moveTo(10.0f, 10.0f);
        hands.run(2);

        input.device = Device::Mouse;
        input.keys.setKey(1, bit(Key::Ctrl), true);
        hands.run();
        CHECK((input.device == Device::Keys) == expected.ctrlIsKeyboard);
        input.keys.setKey(1, bit(Key::Ctrl), false);
        hands.run(2);

        input.keys.setKey(1, bit(Key::F4), true);
        hands.run();
        CHECK(input.keys.isPressed(bit(Key::F4)) == expected.f4);
        input.keys.setKey(1, bit(Key::F4), false);
        input.keys.setKey(2, bit(Key::F5), true);
        hands.run();
        CHECK(input.keys.isPressed(bit(Key::F5)) == expected.f5);
        input.keys.setKey(2, bit(Key::F5), false);
        hands.run(2);
        CHECK(!input.mouse.cursorHidden());

        input.keys.setPadButton(3, bit(Key::F5), true);
        hands.run();
        CHECK(input.keys.isPressed(bit(Key::F5)));  // the pad's button counts in all of them
        CHECK(input.device == Device::Keys);
        CHECK(input.mouse.cursorHidden() == expected.cursorGoes);
        input.keys.setPadButton(3, 0, false);
        hands.run(2);
        input.setCursor(0);
        input.keys.setStick(0.5f, 0.0f);
        hands.run();
        CHECK(input.mouse.cursorHidden() == expected.cursorGoes);
        input.keys.setStick(0.0f, 0.0f);
        hands.run(2);

        input.pointers.touchDown(1, 400.0f, 300.0f);
        hands.run(2);
        input.pointers.touchDown(2, 500.0f, 300.0f);
        hands.run();
        CHECK(input.pointers[0].usedFlick == expected.secondFinger);
    }
    CHECK(inputRulesFor(LucaGame::Kanon).keys == &kKanonKeys && inputRulesFor(LucaGame::Loopers).keys == &kKanonKeys);
    CHECK(inputRulesFor(LucaGame::Cartagra).keys == &kCartagraKeys);
    for (const LucaGame game : {LucaGame::SummerPocketsRB, LucaGame::Air, LucaGame::Lunaria}) {
        CHECK(inputRulesFor(game).keys == &kSummerPocketsKeys);
    }

    // LITBUS_WIN32.exe 0x52a3a0: another meaning for several values, and a key that opens its dictionary.
    Hands early(inputRulesFor(LucaGame::LittleBusters));
    InputOptions options;
    options.up = 0;
    options.down = 0;
    options.wheelUp = 2;
    options.wheelDown = 1;
    options.start = 0;
    options.pageUp = 1;
    early.input.setOptions(options);
    early.run();
    const Keys& keys = early.input.keys;
    CHECK(keys.of(Action::Log) == bits(Key::Up, Key::PadY, Key::M, Key::WheelUp));
    CHECK((keys.of(Action::HideWindow) & bits(Key::Down, Key::PageUp)) == bit(Key::PageUp));
    CHECK((keys.of(Action::GoOn) & bit(Key::WheelDown)) != 0);
    CHECK((keys.of(Action::QuickSave) & bits(Key::S, Key::PadStart)) == bits(Key::S, Key::PadStart));
    CHECK(keys.of(Action::Keywords) == 0);
    options.up = 1;
    options.start = 1;
    early.input.setOptions(options);
    early.run();
    CHECK(keys.of(Action::Keywords) == bit(Key::Up));
    CHECK((keys.of(Action::QuickSave) & bits(Key::S, Key::PadStart)) == 0);
}

void inputTests() {
    keysHaveEdges();
    keysRepeat();
    stickIsFourKeys();
    wheelIsAKey();
    keysHaveActions();
    keysAnswerQuestions();
    mouseHasButtons();
    cursorHides();
    fingersTap();
    fingersRest();
    fingersFlick();
    fingersSwipe();
    earlyKeys();
    twoFingers();
    mouseIsAFinger();
    areasAreFound();
    oneTakesItAll();
    exesDifferInTheirInput();
}

}  // namespace

void luca_tests::frameworkTests() {
    fiberTests();
    clockTests();
    taskTests();
    inputTests();
}
