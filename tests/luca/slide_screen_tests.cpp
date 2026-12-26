// SlideScreen: how pages slide in and out, and how a finger pulls them down. The numbers expected here are worked out from
// the exe's arithmetic; private/tools/luca/emu/slide-screen-oracle.cpp runs the exes' own functions against it.

#include <memory>
#include <vector>

#include "check.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/slide_screen.hpp"
#include "nyan/luca/task.hpp"

namespace {

using namespace nyan::luca;

struct NoFiles final : FileLoader {
    bool request(FileKind, int) override { return true; }
    bool loaded(FileKind, int) override { return true; }
    void queue(FileKind, int) override {}
    void keep(FileKind, int) override {}
    void release(FileKind, int) override {}
};
struct Host final : TaskHost {
    NoFiles loader;
    FileLoader& files() override { return loader; }
};
struct Watch final : TimeSource {
    double at = 0.0;
    double milliseconds() override { return at; }
    void sleep(int) override {}
};

// The program, a page of it and a second one that was opened from the page. The second one is the running task.
struct Bench {
    Watch watch;
    FrameClock clock{watch};
    Host host;
    TaskList tasks;
    InputRules inputRules;
    Input input;
    Options options;
    Services services;
    Task app, root, child;

    explicit Bench(LucaGame game = LucaGame::Kanon, int width = 1280, int height = 720)
        : tasks(host, width, height), input(inputRules, width, height), app(tasks), root(tasks), child(tasks) {
        services.game = game;
        services.clock = &clock;
        services.tasks = &tasks;
        services.input = &input;
        services.options = &options;
        services.width = width;
        services.height = height;
        tasks.registerTask(app, "App");
        tasks.setCurrent(&app);
        tasks.registerTask(root, "Root");
        tasks.setCurrent(&root);
        tasks.registerTask(child, "Child");
        while (tasks.bootStep()) {}
        tasks.setCurrent(&child);
        for (int i = 0; i < 3; ++i) frame();
    }
    // The time of the next frame; every fader takes one step in it.
    void frame() {
        watch.at += 1000.0 / 60.0;
        clock.step();
        services.motion.time += 1.0;
        services.motion.step = services.motion.firstStep = 1.0;
    }
    // Runs the slide screen until it has nothing to do any more; the frames that took.
    int settle(SlideScreen& slide, int limit = 100) {
        int frames = 0;
        while (slide.step(false) && ++frames < limit) frame();
        return frames;
    }
    void press(float x, float y) {
        Pointer& p = input.pointers[0];
        p = Pointer{};
        p.position = {x, y};
        p.pressed = p.down = p.steady = true;
    }
    void drag(float by, float movement) {
        Pointer& p = input.pointers[0];
        p.pressed = false;
        p.drag = {0.0f, by};
        p.movement = {0.0f, movement};
        p.mean = {0.0f, movement};
    }
    void release() { input.pointers[0].down = input.pointers[0].pressed = false; }
    void pullable(SlideScreen& slide) {
        slide.slideIn(0);
        settle(slide);
        input.pointers[0] = Pointer{};
    }
};

void strips() {
    CHECK_EQ(slideRulesFor(LucaGame::Kanon).strip, 28);     // in the code of 0x140247e40
    CHECK_EQ(slideRulesFor(LucaGame::Air).strip, 28);       // 0x140247940
    CHECK_EQ(slideRulesFor(LucaGame::Lunaria).strip, 42);   // 0x140509a6c
    CHECK_EQ(slideRulesFor(LucaGame::Cartagra).strip, 42);  // 0x1405859f8
}

// A page of the program itself comes in alone: nothing else of the program moves.
void fromTheProgram() {
    Bench b;
    b.tasks.setCurrent(&b.root);
    SlideScreen slide(b.services);
    slide.slideIn(0);
    CHECK(slide.parentIsRoot && slide.parent == nullptr && slide.task == &b.root);
    b.frame();
    slide.step(true);
    CHECK_EQ(b.app.y(), 0.0f);
    CHECK_EQ(b.root.y(), 660.0f);
    b.settle(slide);
    CHECK_EQ(b.app.y(), 0.0f);
    CHECK_EQ(b.root.y(), 0.0f);
    slide.slideOut();
    b.settle(slide);
    CHECK_EQ(b.app.y(), 0.0f);
    CHECK(b.root.y() >= 720.0f);
}

// Twelve frames of 1/12 of the screen each; the page behind moves up, the new one stands one screen below it.
void slidingIn() {
    Bench b;
    SlideScreen slide(b.services);
    slide.slideIn(0);
    CHECK_EQ(slide.level, 1);
    CHECK_EQ(slide.strip, 28);
    CHECK_EQ(slide.height, 720);
    CHECK(slide.open && slide.linked() && slide.state == SlideScreen::Opening);
    CHECK(slide.parent == &b.root && !slide.parentIsRoot && slide.task == &b.child);
    for (int i = 1; i <= 12; ++i) {
        b.frame();
        CHECK_EQ(slide.step(true), i < 12);
        CHECK_EQ(b.root.y(), static_cast<float>(-60 * i));
        CHECK_EQ(b.child.y(), static_cast<float>(720 - 60 * i));
    }
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Resting));

    slide.slideOut();
    CHECK(!slide.open);
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SlidingOut));
    for (int i = 1; i <= 12; ++i) {
        b.frame();
        slide.step(false);
        if (i < 12) CHECK_EQ(b.root.y(), static_cast<float>(-720 + 60 * i));
        if (i < 12) CHECK_EQ(b.child.y(), static_cast<float>(60 * i));
    }
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Resting));
    slide.unlink();
    CHECK(!slide.linked());
    CHECK_EQ(b.root.y(), 0.0f);
}

// A page without one behind it moves itself, not the first task, which is everybody's parent.
void slidingInAsTheFirst() {
    Bench b(LucaGame::Lunaria, 1920, 1080);
    b.tasks.setCurrent(&b.root);
    SlideScreen slide(b.services);
    slide.slideIn(100);
    CHECK(slide.parentIsRoot && slide.parent == nullptr);
    CHECK_EQ(slide.strip, 100);
    b.frame();
    slide.step(true);
    CHECK_EQ(b.root.y(), 990.0f);  // 1080 - 1080 / 12
    CHECK_EQ(b.app.y(), 0.0f);
    b.settle(slide);
    CHECK_EQ(b.root.y(), 0.0f);
    slide.slideOut();
    b.settle(slide);
    // It stays below the screen until it is closed: both of its pairs hold a whole screen then.
    CHECK_EQ(slide.mover->y[0].fader.value(), 1080.0f);
    CHECK_EQ(slide.mover->y[1].fader.value(), 1080.0f);
    CHECK_EQ(b.root.y(), 2160.0f);
}

void slidingInAlone() {
    Bench b;
    SlideScreen slide(b.services);
    slide.slideInAlone(40);
    CHECK_EQ(slide.home, 720.0f);
    b.settle(slide);
    CHECK_EQ(b.root.y(), 0.0f);
    CHECK_EQ(b.child.y(), 0.0f);
}

// Levels within one page: what it draws stands lower by as many screens as it has moved up.
void deeper() {
    Bench b;
    SlideScreen slide(b.services);
    slide.slideIn(0);
    b.settle(slide);
    slide.slideDeeper(0);
    CHECK_EQ(slide.level, 2);
    CHECK(slide.deepening);
    b.frame();
    slide.step(true);
    CHECK_EQ(b.root.y(), -780.0f);  // 720 more in 12 frames
    CHECK_EQ(TaskOffsets::of(b.child, b.services).drawnY.fader.value(), 60.0f);
    b.settle(slide);
    slide.step(false);
    CHECK(!slide.deepening);
    CHECK_EQ(b.root.y(), -1440.0f);
    CHECK_EQ(TaskOffsets::of(b.child, b.services).drawnY.fader.value(), 720.0f);

    slide.slideBack();
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SlidingBack));
    b.settle(slide);
    CHECK_EQ(slide.level, 1);
    CHECK_EQ(b.root.y(), -720.0f);
    CHECK_EQ(TaskOffsets::of(b.child, b.services).drawnY.fader.value(), 0.0f);
    slide.slideBack();  // the last level: out
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SlidingOut));
}

void pulling() {
    // Only in the strip at the top, and only if the page takes input.
    {
        Bench b;
        SlideScreen slide(b.services);
        b.pullable(slide);
        b.press(600, 28);
        slide.step(true);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Resting));
        b.press(600, 27);
        slide.step(false);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Resting));
        slide.mayBePulled = false;
        slide.step(true);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Resting));
        slide.mayBePulled = true;
        slide.step(true);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Pulled));
    }
    // Less than a third of the way: back, in 240 * 12 / 720 frames.
    const auto pulled = [](Bench& b, SlideScreen& slide, float way, float speed) {
        b.pullable(slide);
        b.press(600, 10);
        slide.step(true);
        b.frame();
        b.drag(way, speed);
        slide.step(true);
        CHECK_EQ(b.child.y(), way);
        CHECK_EQ(b.root.y(), way - 720.0f);
        b.release();
        b.frame();
        slide.step(true);
    };
    {
        Bench b;
        SlideScreen slide(b.services);
        pulled(b, slide, 240, 0);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SpringBack));
        CHECK_EQ(b.settle(slide), 4);
        CHECK_EQ(b.child.y(), 0.0f);
        CHECK(slide.open);
    }
    {
        Bench b;  // more than a third: out, in the frames that are left
        SlideScreen slide(b.services);
        pulled(b, slide, 360, 0);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SlidingOut));
        CHECK(!slide.open);
        CHECK_EQ(b.settle(slide), 6);
    }
    {
        Bench b;  // the same, but on its way up again
        SlideScreen slide(b.services);
        pulled(b, slide, 360, -1);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SpringBack));
    }
    {
        Bench b;  // a flick: more than 10 pixels in a frame
        SlideScreen slide(b.services);
        pulled(b, slide, 60, 10);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SpringBack));
    }
    {
        Bench b;
        SlideScreen slide(b.services);
        pulled(b, slide, 60, 11);
        CHECK_EQ(slide.state, static_cast<int>(SlideScreen::SlidingOut));
        CHECK_EQ(b.settle(slide), 11);
    }
}

// A list with a group open keeps the page where it is.
void lists() {
    struct List final : ObjectLink, SlidingList {
        bool holds = true;
        std::vector<int> left;
        bool holdsSlide() const override { return holds; }
        void slidBack(const SlideScreen&, int level) override { left.push_back(level); }
    };
    Bench b;
    List list;
    b.tasks.link(list);
    SlideScreen slide(b.services);
    b.pullable(slide);
    b.press(600, 10);
    slide.step(true);
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Resting));
    list.holds = false;
    slide.step(true);
    CHECK_EQ(slide.state, static_cast<int>(SlideScreen::Pulled));
    b.release();
    b.frame();
    slide.step(true);
    b.settle(slide);

    slide.slideDeeper(0);
    b.settle(slide);
    CHECK(list.left.empty());
    slide.slideBack();
    CHECK(list.left == std::vector<int>{2});
}

}  // namespace

namespace luca_tests {

void slideScreenTests() {
    strips();
    slidingIn();
    fromTheProgram();
    slidingInAsTheFirst();
    slidingInAlone();
    deeper();
    pulling();
    lists();
}

}  // namespace luca_tests
