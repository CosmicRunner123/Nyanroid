// The batting practice of Little Busters!: the field without its page. What stands here as numbers came out of LITBUS_WIN32.exe's own
// functions, run beside these.

#include <limits>
#include <bit>

#include "check.hpp"
#include "nyan/luca/litbus_practice_field.hpp"
#include "nyan/luca/litbus_practice_menu.hpp"
#include "nyan/luca/litbus_practice_scene.hpp"

namespace luca_tests {

namespace {

using namespace nyan::luca;
using namespace nyan::luca::practice;

struct Quiet : Host {
    int32_t values[0x4000] = {};
    int32_t variable(int number) override { return values[number]; }
    void setVariable(int number, int32_t value) override { values[number] = value; }
    void playAtOnce(int sound) override { CHECK_EQ(sound, 0x314e0); }  // the only one, 0x5b28d5
};

void ground(Field& field) {
    bool sloped = false, behind = false;
    CHECK_EQ(int(field.groundAt(0, 1000, &sloped, &behind)), 0);
    CHECK(!sloped);
    CHECK_EQ(int(field.groundAt(-1000, 0, &sloped, &behind)), 73);  // on the bank
    CHECK(sloped);
    CHECK_EQ(int(field.groundAt(-9000, 0, &sloped, &behind)), 325);
    CHECK(!sloped && !behind);
    CHECK_EQ(int(field.groundAt(9100, 0, &sloped, &behind)), -567);
    CHECK(behind);
}

void flight(Field& field) {
    // A ball that is hit from the plate; the prediction and the flight are one.
    field.launch({0, 200, 2000}, {1000, 0, 800}, 400, 300);
    field.ballState = 2;
    field.stepBall();
    const auto path = field.path;
    for (size_t i = 0; i < 90; ++i) {
        field.stepBall();
        CHECK(field.hit.at.x == path[i].x && field.hit.at.y == path[i].y && field.hit.at.z == path[i].z);
    }
    CHECK(field.hit.speed < 400);  // it came down on the way
    CHECK(field.thrown.at.x == field.hit.at.x * 0.5f);

    // A thrown ball that is laid down keeps the number of its film: the next that is seen gets its film anew if its speed asks for another.
    ThrownBall thrown;
    thrown.film = 4;
    thrown.speed = 300;
    thrown.time = 9;
    thrown.rest({1, 2, 3});
    CHECK(thrown.film == 4 && thrown.speed == 0 && thrown.time == 0 && thrown.whole.z == 300.0f);
}

struct Page : Quiet {
    bool open = false;
    int events = 0, guides = 0, told = 0;
    bool pageAbove() override { return open; }
    void showEvent(std::vector<EventPage> pages) override {
        open = true;
        events += int(pages.size());
    }
    void showGuide(int, int) override { ++guides; }
    void tell(const Speech& speech) override { told += speech.voice != 0 && speech.face >= kFaces; }
};

// The beginning of a day on which two pictures explain something: a welcome, both pictures, the first throw. And its end.
void announcements() {
    Page page;
    RandomGenerator random(3);
    uint32_t crt = 3;
    Field field(page, random, crt);
    field.day = 16;
    field.setUp();
    field.notice = 120;
    field.line = -1;
    int step = 0;
    for (; step < 5000 && field.notice == 120; ++step) {
        if (step % 100 == 99) page.open = false;
        const uint32_t before = crt;
        if (field.noticePage == 0) field.step({});
        else CHECK_EQ(before, crt);
        field.stepWords(step % 50 == 0);
    }
    CHECK_EQ(field.notice, -1);
    CHECK_EQ(field.phase, 1);
    CHECK_EQ(page.events, 1);
    CHECK_EQ(page.guides, 2);
    for (; step < 20000 && page.told == 0; ++step) {
        field.step({});
        field.stepWords(false);
    }
    CHECK(page.told > 0);
    field.endNotice();
    field.notice = 122;
    page.open = false;
    field.stepWords(false);
    CHECK_EQ(page.events, 2);
    CHECK(!field.over);
    page.open = false;
    field.stepWords(false);
    CHECK(field.over);
}

// The page's black goes away by itself; a sound is taken once.
void curtain() {
    Quiet host;
    RandomGenerator random(1);
    uint32_t crt = 1;
    Field field(host, random, crt);
    field.request = 1;
    field.stepCurtain(1);
    CHECK(field.curtain.shown);
    CHECK_EQ(field.curtain.alpha, 255);
    int last = 255, pictures = 0;
    for (; pictures < 200 && field.request == 2; ++pictures) {
        field.stepCurtain(1);
        CHECK(field.curtain.alpha <= last || !field.curtain.shown);
        last = field.curtain.alpha;
    }
    CHECK_EQ(pictures, 101);
    CHECK(!field.curtain.shown);
    field.stepCurtain(1);
    CHECK_EQ(field.request, 0);
    field.request = 7;
    for (pictures = 0; pictures < 200 && field.request != 0; ++pictures) field.stepCurtain(1);
    CHECK_EQ(pictures, 65);
    field.sound(1, 77);
    CHECK_EQ(field.takeSound().volume, 77);
    CHECK(!field.takeSound());
    field.sound(30, 90);
    CHECK_EQ(field.takeSound().slot, 1);
    CHECK_EQ(field.loopA, 90);
}

// Where things are seen: from above ten to one; from behind the plate what is farther away is higher up and smaller.
void views() {
    const Scene::Spot above = Scene::fromAbove(1000, 500, 2000, 100);
    CHECK_EQ(above.x, 1400.0f);
    CHECK_EQ(above.y, 900.0f);
    CHECK_EQ(above.height, -50.0f);
    CHECK_EQ(above.shade, -10.0f);
    const Scene::Spot plate = Scene::fromBehind(0, 0, 1000, 0), mound = Scene::fromBehind(0, 0, 5000, 0);
    CHECK_EQ(plate.x, 1014.0f);
    CHECK(mound.y < plate.y);
    CHECK(mound.depth > plate.depth);
    CHECK_EQ(plate.height, 0.0f);
    const float nearSide = Scene::fromBehind(500, 0, 1000, 0).x - 1014.0f, farSide = Scene::fromBehind(500, 0, 5000, 0).x - 1014.0f;
    CHECK((nearSide > 0.0f ? nearSide : -nearSide) > (farSide > 0.0f ? farSide : -farSide));
}

// Ten thousand steps with keys from a small generator; the sum of what came of it.
uint32_t play(int day, int part, uint32_t seed, int& throws, int& hits) {
    Quiet host;
    RandomGenerator random(seed);
    uint32_t crt = seed;
    Field field(host, random, crt);
    field.day = day;
    field.part = part;
    field.setUp();
    uint32_t keys = seed, sum = 0;
    const auto draw = [&keys](uint32_t below) {
        keys = keys * 1103515245u + 12345u;
        return (keys >> 16) % below;
    };
    Input in;
    in.zone = -1;
    for (int step = 0; step < 10000; ++step) {
        if (field.phase == 0 && field.ballState == 0 && step % 300 == 0) {
            field.phase = 1;
            field.throwsLeft = 20;
        }
        if (draw(40) == 0) in.held = draw(16) << 4;
        in.swing = in.pressed = in.go = field.ballState == 1 && field.thrown.at.z < field.batter.z + 200.0f && draw(4) == 0;
        field.soundRequest = 0;
        field.line = -1;
        const int before = field.ballState;
        field.step(in);
        throws += before == 0 && field.ballState == 1;
        hits += before == 1 && field.ballState == 2;
        const auto add = [&sum](uint32_t value) { sum = (sum ^ value) * 16777619u; };
        for (const Figure& who : field.figures) {
            if (!who.present) continue;
            add(std::bit_cast<uint32_t>(who.at.x));
            add(std::bit_cast<uint32_t>(who.at.y));
            add(std::bit_cast<uint32_t>(who.at.z));
            add(uint32_t(who.state));
        }
        add(crt);
    }
    return sum;
}

// What was won goes to the abilities.
void gains() {
    Quiet host;
    constexpr int kWon = 0x17bc, kHas = 0x1f6f, kDay = 0x1773;
    const auto book = [&](int ability, int who) {
        bookGains([&](int n) { return host.variable(n); }, [&](int n, int32_t v) { host.setVariable(n, v); }, [](int i) { return i == 3; }, ability, who);
    };
    host.values[kHas + 2 + 15] = 7;
    host.values[kWon + 2 + 15] = 4;
    host.values[kWon + 3 + 15] = -1;
    book(1, 2);
    CHECK_EQ(host.values[kHas + 2 + 15], 11);
    CHECK_EQ(host.values[kWon + 2 + 15], 0);
    CHECK_EQ(host.values[kWon + 3 + 15], -1);
    host.values[kWon + 2 + 90] = 2;
    host.values[kWon + 3 + 90] = 5;
    host.values[kDay] = 20;  // only who is there
    book(-1, -1);
    CHECK_EQ(host.values[kHas + 2 + 90], 0);
    CHECK_EQ(host.values[kWon + 2 + 90], 2);
    CHECK_EQ(host.values[kHas + 3 + 90], 5);
    CHECK_EQ(host.values[kHas + 3 + 15], 0);  // -1 is not booked, but goes
    CHECK_EQ(host.values[kWon + 3 + 15], 0);
}

// 0x5a64b4, 0x5a66a4: from the 10th to the 14th day only pitcher and catcher have a place on the field; a day before the first places everybody.
// Who leaps out of the ball's way is seen from where he set out, also when he has come to where he leaps to.
void leaps(Field& field) {
    for (const auto& [who, state] : {std::pair<size_t, int>{1, 2}, {3, 8}}) {
        Figure& a = field.figures[who];
        a.start = {0, 0, 1000};
        a.goal = a.at = {100, 0, 1000};
        field.players[who]->setState(state, 0);
        a.count = 20;
        field.players[who]->act();
        CHECK(a.direction == 2 && a.stillSet && a.at.x == 100.0f);
    }
    // on the run to the leap over the ground he is on it
    Figure& far = field.figures[9];
    far.start = far.at = {0, 80, 2000};
    far.goal = {600, 400, 2600};
    far.until = 90;
    field.players[9]->setState(9, 0);
    field.players[9]->act();
    CHECK(far.at.y == 0.0f);
    // the way home of one of them goes to the goal it was given
    Figure& home = field.figures[3];
    home.at = {0, 0, 1000};
    home.goal = {0, 0, 5000};
    home.home = {0, 0, 500};
    field.players[3]->setState(15, 0);
    field.players[3]->act();
    CHECK(home.goal.z == 5000.0f && home.at.z == 1015.0f);
    CHECK(toInt(-7.9) == -7 && toInt(std::numeric_limits<float>::quiet_NaN()) == std::numeric_limits<int>::min() && toInt(3e9f) == std::numeric_limits<int>::min());
}

void places() {
    const auto there = [](int day) {
        Quiet host;
        RandomGenerator random(1);
        uint32_t crt = 1;
        Field field(host, random, crt);
        field.day = day;
        field.setUp();
        int count = 0;
        for (int i = 0; i < 10; ++i) count += field.figures[size_t(i)].present;
        return count;
    };
    for (int day = 10; day <= 14; ++day) CHECK_EQ(there(day), 2);
    CHECK(there(1) > 2);
    CHECK(there(15) > 2);
    CHECK(there(-1) >= there(1));
}

void menu() {
    Menu menu;
    menu.open();
    CHECK_EQ(menu.current, 15);
    const Menu::There all = [](int) { return true; };
    menu.right(all);
    CHECK_EQ(menu.current, 0);
    menu.left(all);
    CHECK_EQ(menu.current, 15);
    menu.left(all);
    CHECK_EQ(menu.current, 14);
    CHECK(!menu.upOrDown(all));
    menu.left(all);
    CHECK_EQ(menu.current, 6);  // the row it was in last
    CHECK(menu.upOrDown(all));
    CHECK_EQ(menu.current, 13);
    menu.right(all);
    CHECK_EQ(menu.current, 14);
    menu.left(all);
    CHECK_EQ(menu.current, 13);
    // One that is not there: the next, or else the one above or below it.
    const Menu::There some = [](int i) { return i != 12 && i != 11; };
    menu.left(some);
    CHECK_EQ(menu.current, 5);
    menu.left([](int i) { return i != 4; });
    CHECK_EQ(menu.current, 3);

    Quiet host;
    RandomGenerator random(1);
    uint32_t crt = 1;
    Field field(host, random, crt);
    field.cameraLength = 30;
    menu.current = 6;
    CHECK(menu.choose(field));
    CHECK_EQ(field.target, 22);
    CHECK_EQ(field.cameraCount, 30);
    CHECK(field.ownCamera);
    menu.current = Menu::kFree;
    CHECK(!menu.choose(field));
    CHECK(!field.ownCamera);
    CHECK_EQ(menu.marks[6], 0);
    CHECK_EQ(menu.marks[13], 1);

    field.held = true;
    Menu::Look look = menu.look(Menu::kHold, field);
    CHECK(look.shown && look.active);
    CHECK_EQ(look.plain.v, 0x80);
    CHECK_EQ(look.lit.u, 0x80);
    field.flag91 = true;
    look = menu.look(Menu::kEnd, field);
    CHECK(!look.active);
    CHECK_EQ(look.plain.u, 0x100);
    CHECK_EQ(look.plain.v, 0x40);

    CHECK_EQ(Menu::glow(-3, 0), 255);
    CHECK_EQ(Menu::glow(0, 0), 255);
    CHECK_EQ(Menu::glow(30, 0), 1);
    CHECK_EQ(Menu::glow(0, 4), 255);
    CHECK_EQ(Menu::glow(0, 3), 128);
}

}  // namespace

void litbusPracticeTests() {
    gains();
    menu();
    places();
    Quiet host;
    RandomGenerator random(1);
    uint32_t crt = 1;
    Field field(host, random, crt);
    field.day = 1;
    field.setUp();
    ground(field);
    flight(field);
    leaps(field);

    announcements();
    curtain();
    views();
    int throws = 0, hits = 0;
    const uint32_t first = play(1, 0, 5, throws, hits), again = play(1, 0, 5, throws, hits);
    CHECK_EQ(first, again);
    CHECK(play(1, 0, 6, throws, hits) != first);
    for (int day = 2; day <= 8; ++day) play(day, 0, uint32_t(day), throws, hits);
    CHECK(throws > 100);
    CHECK(hits > 5);
}

}  // namespace luca_tests
