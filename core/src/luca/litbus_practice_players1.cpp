// The first four of the batting practice's players: the one who throws, and three in the field. LITBUS_WIN32.exe, classes CPTYAA to
// CPTYDA; addresses at the functions. The lists are how many steps a picture stays, and which picture of the player's sheet it is.

#include <algorithm>
#include <cmath>

#include "litbus_practice_players.hpp"

namespace nyan::luca::practice {

namespace {

float whole(float value) { return static_cast<float>(static_cast<int>(value)); }

// ----------------------------------------------------------------------------------------------------------- CPTYAA (0x7aadb4)

class First : public Player {
public:
    using Player::Player;
    void think() override;  // 0x5af000
    void act() override;    // 0x5aef50

private:
    bool dodges();       // 0x5af040
    bool jumps();        // 0x5af370
    void choose();       // 0x5af6b0
    void sway();         // 0x5af940
    void windUp();       // 0x5afa00
    void showSpecial();  // 0x5afab0
    void throwIt();      // 0x5afc40
    void struck(int low, int high, int line);  // 0x5b0610, 0x5b06f0
    void falls();        // 0x5b07d0
    void hops(const Frames& frames);  // 0x5b0930, 0x5b0a30
    void passes();       // 0x5b0b30
    float aimX();        // 0x5afe50
    int speed();         // 0x5aff30
};

void First::think() {
    if (me().sees == 0 || (me().sees == 1 && !dodges() && !jumps())) setState(1, 0);
}

void First::act() {
    static constexpr int kStandLasts[] = {12, 26, 8, 72, 10, 10, 24, 12, 12, 48, 24, 32, 78, 12, 12};
    static constexpr int kStand[] = {9, 10, 11, 12, 13, 14, 15, 16, 15, 16, 15, 16, 15, 14, 8};
    static constexpr int kHopLasts[] = {3, 4, 32, 4, 4};
    static constexpr int kHopRight[] = {24, 25, 26, 24, 27}, kHopLeft[] = {28, 29, 30, 28, 31};
    static constexpr int kSetLasts[] = {40}, kSet[] = {2};
    Figure& a = me();
    switch (a.state) {
        case 1: picture(0); break;
        case 2: choose(); break;
        case 3: sway(); break;
        case 4: {  // 0x5b0570
            const Frames frames{kStandLasts, kStand};
            playOn(frames);
            if (++a.count >= frames.length()) idle();
            break;
        }
        case 5: struck(18, 17, 1); break;
        case 6: struck(20, 19, 2); break;
        case 7: falls(); break;
        case 8: hops({kHopLasts, kHopRight}); break;
        case 9: hops({kHopLasts, kHopLeft}); break;
        case 10: passes(); break;
        case 11: windUp(); break;
        case 12: showSpecial(); break;
        case 13: throwIt(); break;
        case 14: {  // 0x5afbd0
            const Frames frames{kSetLasts, kSet};
            playOn(frames);
            if (++a.count >= frames.length()) setState(13, 0);
            break;
        }
        default: break;
    }
}

bool First::dodges() {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 3; step < kPath; step += 3) {
        const float far = distance(step), height = f.path[static_cast<size_t>(step)].y - a.at.y;
        if (!(far < best) || !(far < 80.0f) || 600.0f <= height) continue;
        setState(height < 300.0f ? 5 : 6, 0);
        a.until = step;
        f.hit.flying = false;
        a.sees = 2;
        best = far;
        found = true;
    }
    return found;
}

bool First::jumps() {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 14; step < kPath; step += 3) {
        const float far = distance(step);
        const Vec& to = f.path[static_cast<size_t>(step)];
        if (!(far < best) || !(far < 320.0f) || !(to.y - a.at.y < 600.0f)) continue;
        nextCount = 0;
        nextWait = step - 14;
        nextState = to.x <= a.at.x ? 9 : 8;
        a.until = step;
        a.busy = 1;
        best = far;
        found = true;
    }
    return found;
}

// Which ball: a plain one has three chances, every one that was learned one.
void First::choose() {
    Figure& a = me();
    picture(0);
    a.at = {std::clamp(a.at.x, -50.0f, 50.0f), 0, a.home.z};
    a.until = f.rand() % 20 + 10;
    a.direction = (f.rand() & 1) != 0 ? 6 : 2;
    std::array<int, 12> kinds{};
    int count = 3;
    for (size_t i = 0; i < f.knownBalls.size(); ++i) {
        if (f.knownBalls[i]) kinds[static_cast<size_t>(count++)] = static_cast<int>(i);
    }
    f.ballKind = kinds[static_cast<size_t>(f.rand() % count)];
    if (f.lesson >= 1 && f.lesson <= 3) {
        a.until = 10;
        a.direction = 2;
        f.ballKind = 0;
    }
    if (f.lesson == 4 || f.lesson == 5) f.ballKind = 7;
    if (f.lesson == 6) {
        f.ballKind = 1;
        f.say(130);
    }
    if (f.special) f.ballKind = f.specialBall;
    if (f.ballKind >= 2 && f.ballKind <= 6) f.hardBalls += 1;
    if (f.ballKind == 7 || f.ballKind == 8) f.hardBalls += 2;
    setState(3, 0);
}

void First::sway() {
    Figure& a = me();
    picture(0);
    a.at.x = a.direction == 2 ? a.at.x + 3.0f : a.at.x - 3.0f;
    if (50.0f < a.at.x) {
        a.at.x = 50.0f - (a.at.x - 50.0f);
        a.direction = 6;
    } else if (a.at.x < -50.0f) {
        a.at.x = -50.0f - (a.at.x + 50.0f);
        a.direction = 2;
    }
    if (++a.count >= a.until) setState(11, 0);
}

void First::windUp() {
    static constexpr int kLasts[] = {12}, kPictures[] = {1};
    const Frames frames{kLasts, kPictures};
    playOn(frames);
    if (++me().count < frames.length()) return;
    if (f.special || f.shown) {
        setState(12, 0);
    } else {
        setState(f.ballKind == 7 || f.ballKind == 8 ? 14 : 13, 0);
    }
}

void First::showSpecial() {
    static constexpr int kLasts[] = {94}, kPictures[] = {2};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    if (frames.length() <= a.count) ++a.index;
    if (a.count == 0) {
        f.sound(33, 255);
        mark(f.lesson == 4 ? 8 : 3);
    }
    picture(kPictures[0]);
    if (f.lesson == 4 && a.count == 50) {
        f.notice = 127;
        f.noticeCount = f.noticeSub = f.noticeEnd = f.noticeStep = 0;
    }
    ++a.count;
    if (f.lesson == 4 && a.count == 51) setState(13, 0);
    if (frames.length() <= a.count) setState(13, 0);
}

float First::aimX() {
    int off = f.rand() % 150;
    if (f.wide) off = f.rand() % 100 + 50;
    if (f.ballKind == 7 || f.ballKind == 8) off = 0;
    off = std::max(0, ((130 - f.ability[0][4]) * off) / 100);
    const bool left = (f.rand() & 1) != 0;
    off = std::min(125, off);
    if (left) off = -off;
    if (f.lesson == 4 || f.lesson == 5) off = 0;
    if (f.lesson == 6) off = 150;
    f.result = f.lesson != 6 && -50 < off && off < 50 ? 1 : 2;
    return whole(static_cast<float>(off) - me().at.x);
}

int First::speed() {
    int value = static_cast<int>(((static_cast<float>(f.rand()) / 32767.0f) * 0.100000001f + 0.899999976f) * 400.0f);
    if (f.ballKind == 7) {
        value = (value * 3) / 2;
    } else if (f.ballKind == 8) {
        value *= 2;
    } else if (f.ballKind == 1 || f.ballKind == 6) {
        value = (value * 2) / 3;
    }
    if (f.lesson == 4 || f.lesson == 5) value = 1200;
    if (f.lesson == 6) value = 260;
    return value;
}

void First::throwIt() {
    static constexpr int kLasts[] = {26, 8, 12, 6, 4, 48, 12}, kPictures[] = {2, 3, 4, 5, 6, 7, 8};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    playOn(frames);
    if (a.count == frames.end(2)) {
        const float x = aimX();
        const int fast = speed();
        const float time = 2000.0f / (static_cast<float>(fast) / 10.0f);
        f.throwBall(a.at, x, -2000.0f, fast, static_cast<int>(time * 0.600000024f * 0.5f - 250.0f / time));
        f.sound(f.ballKind == 7 ? 8 : f.ballKind == 8 ? 9 : 6, 255);
        if (f.lesson == 6) f.sound(7, 255);
    }
    if (a.count == frames.end(2) + 15 && (f.lesson == 5 || f.lesson == 6)) {
        f.batterState = 3;
        f.batterCount = 0;
    }
    if (a.count == frames.length() - 1 && f.special) f.say(66);
    if (++a.count >= frames.length()) idle();
}

void First::struck(int low, int high, int line) {
    Figure& a = me();
    picture(a.count < a.until ? low : high);
    if (a.count == a.until) {
        hold(true);
        f.sound(15, 255);
        f.say(line);
    }
    if (++a.count == a.until + 30) {
        if (f.lesson == 7) {
            finish();
        } else {
            setState(10, 0);
        }
    }
}

void First::falls() {
    static constexpr int kLasts[] = {12, 10, 24, 40, 40, 40, 40}, kPictures[] = {9, 21, 22, 23, 22, 23, 22};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    if (a.count == 0) watchMe(50);
    play(frames);
    if (a.count == frames.end(2)) mark(5);
    if (a.count == frames.end(1)) f.say(4);
    if (++a.count == frames.length()) finish();
}

void First::hops(const Frames& frames) {
    Figure& a = me();
    a.sees = 2;
    play(frames);
    if (a.count == 0) f.say(3);
    if (++a.count == frames.length()) idle();
}

void First::passes() {
    static constexpr int kLasts[] = {8, 16, 6, 4, 48}, kPictures[] = {3, 4, 5, 6, 7};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    play(frames);
    if (a.count == frames.end(1)) {
        // 0x5b0c20: just high enough to come down at the plate
        const float z = 2100.0f - whole(a.at.z + 0.0f), x = 0.0f - whole(a.at.x + 0.0f);
        const float far = static_cast<float>(std::sqrt(static_cast<double>(z * z + x * x)));
        const float climb = ((far - 240.0f) / 30.0f) * 1.20000005f * 0.5f * 10.0f;
        throwHome({a.at.x + 0.0f, a.at.y + 200.0f, a.at.z + 0.0f}, 300, static_cast<int>(climb));
        f.sound(6, 255);
    }
    if (++a.count == frames.length()) idle();
}

// ----------------------------------------------------------------------------------------------------------- CPTYBA (0x7aad8c)

class Second : public Player {
public:
    using Player::Player;
    void look() override;   // 0x5b0e30
    void think() override;  // 0x5b0e80
    void act() override;    // 0x5b1610

private:
    bool ballFlies();   // 0x5b1040
    void leaps();       // 0x5b1cc0
    void isHit();       // 0x5b1fc0
    void plays();       // 0x5b2500
    void flees();       // 0x5b2780
    void juggles();     // 0x5b2c70
    void passes();      // 0x5b3220
};

void Second::look() {
    switch (me().role) {
        case 2:
        case 4:
            if (!ballFlies()) me().sees = 0;
            break;
        case 5:
        case 6:
        case 7:
        case 8:
            if (!ballComesBy(3, 1)) me().sees = 0;
            break;
        case 0: Player::look(); break;
        default: break;
    }
}

void Second::think() {
    Figure& a = me();
    // 0x5b1220: back to his place first
    const auto away = [&] {
        if (atHome()) return false;
        setState(18, 0);
        return true;
    };
    switch (a.role) {
        case 2: setState(1, 0); break;
        case 4: setState(4, 0); break;
        case 5: setState(5, 0); break;
        case 6:
            if (!away()) setState(6, 0);
            break;
        case 7:
            if (!away() && a.state != 8) setState(7, 0);
            break;
        case 8: setState(f.pairFree == 0 ? 11 : 12, 0); break;
        case 0:
            if (a.sees != 1) {
                setState(13, 0);
            } else if (!runToCatch(14, 15)) {
                aimAtBall();
                setState(17, 0);
            }
            break;
        default: break;
    }
}

bool Second::ballFlies() {
    Figure& a = me();
    const Vec& ball = f.hit.at;
    const float z = a.at.z - ball.z, x = a.at.x - ball.x;
    const float far = static_cast<float>(std::sqrt(static_cast<double>(z * z + x * x)));
    if (!(far < 600.0f) || !(ball.z < a.at.z) || !(ball.y - a.at.y < 1200.0f)) return false;
    setState(2, 0);
    a.start = a.at;
    const Vec around = a.role == 2 ? Vec{a.home.x, 0, a.home.z} : Vec{0, 0, 5000.0f};
    a.goal = {(a.at.x - a.at.z) + around.z, 0, (a.at.z + a.at.x) - around.x};
    f.hit.flying = false;
    a.sees = 2;
    watchMe(50);
    return true;
}

void Second::act() {
    static constexpr int kSitLasts[] = {8, 14, 8, 60, 60}, kSit[] = {57, 58, 59, 60, 61};
    static constexpr int kIdleLasts[] = {16, 12, 40, 10, 10, 300}, kIdle[] = {41, 42, 43, 44, 45, 41};
    static constexpr int kStartleLasts[] = {12, 0}, kStartle[] = {142, 143};
    Figure& a = me();
    const auto loop = [&](const Frames& frames) {
        play(frames);
        if (++a.count == frames.length()) a.count = 0;
    };
    switch (a.state) {
        case 1: {  // 0x5b1b50: around his place
            const float angle = (static_cast<float>(a.clock % 360) * 3.14159274f) / 180.0f;
            const float x = static_cast<float>(std::cos(static_cast<double>(angle)));
            const float z = static_cast<float>(std::sin(static_cast<double>(angle)));
            a.goal = {x * 1000.0f + a.home.x, 0, z * 1000.0f + a.home.z};
            face(0, 20);
            walk(15.0f);
            ++a.count;
            break;
        }
        case 2: leaps(); break;
        case 3: isHit(); break;
        case 4:  // 0x5b2210: around the field
            a.goal = roundTheField(a.clock);
            face(0, 0);
            walk(15.0f);
            ++a.count;
            break;
        case 5: loop({kSitLasts, kSit}); break;    // 0x5b2370
        case 6: loop({kIdleLasts, kIdle}); break;  // 0x5b2430
        case 7:
            picture(41);
            ++a.count;
            break;
        case 8: plays(); break;
        case 9: {  // 0x5b2680
            const bool left = f.caught == 3;
            play({kStartleLasts, kStartle}, left ? -100 : 100);
            if (a.count == 0) mark(left ? 7 : 6);
            ++a.count;
            if (left) {
                if (f.figures[3].state == 9) return;
                setState(7, 0);
            }
            if (f.caught == 5 && f.figures[5].state != 7) setState(7, 0);
            break;
        }
        case 10: flees(); break;
        case 11:
            picture(54);
            ++a.count;
            a.busy = 0;
            break;
        case 12: juggles(); break;
        case 13: pace(101); break;
        case 14: catchRunning(101, 135, 134, 12, 16, false); break;
        case 15: catchRunning(101, 137, 136, 13, 16, false); break;
        case 16: passes(); break;
        case 17:  // 0x5b34b0
            if (a.role == 0) {
                faceAll(0, 101);
            } else {
                face(0, 0);
            }
            walk(15.0f);
            ++a.count;
            a.busy = 0;
            break;
        case 18: runHome(a.role == 0, a.role == 0 ? 101 : 0); break;
        default: break;
    }
}

void Second::leaps() {
    static constexpr int kLasts[] = {14, 6, 6, 10, 120}, kPictures[] = {62, 63, 64, 65, 64};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    playView(frames);
    walk(static_cast<float>(std::max(0, ((60 - a.count) * 10) / 60)));
    if (a.count == 0) f.say(11);
    if (a.count == frames.end(1)) f.sound(22, 255);
    if (++a.count == frames.length()) finish();
}

void Second::isHit() {
    static constexpr int kLasts[] = {6, 3, 12, 6, 5, 5, 4, 4, 5, 5, 6, 6, 7, 7, 7, 7, 8, 8, 9, 12, 7, 4, 4, 4, 99, 9999};
    static constexpr int kPictures[] = {82, 83, 84, 83, 85, 86, 87, 88, 89, 90, 91, 92, 85,
                                        86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 95, 95};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    if (a.count == 0) {
        kickOn();
        f.sound(16, 255);
        f.say(10);
        watchMe(50);
        if (a.role == 7) {
            f.players[3]->setState(3, 0);
            f.players[5]->setState(3, 0);
        }
    }
    play(frames);
    if (a.count == frames.end(3)) mark(1);
    if (a.count == frames.end(24)) {
        f.notice = 10;
        f.noticeCount = f.noticeSub = f.noticeEnd = f.noticeStep = 0;
        mark(4);
    }
    if (++a.count == frames.end(24)) finish();
}

// The game the three play (0x5ad350 says who does what).
void Second::plays() {
    static constexpr int kLookLasts[] = {5, 0}, kLook[] = {53, 46}, kStop[] = {53, 41};
    static constexpr int kSwingLasts[] = {4, 4, 4, 4, 4, 4, 6, 4, 0}, kSwing[] = {46, 47, 48, 46, 47, 48, 46, 49, 46};
    static constexpr int kWaitLasts[] = {12, 0}, kWait[] = {50, 46};
    static constexpr int kCheerLasts[] = {8, 5, 8, 5, 8, 5, 8, 5, 12, 0}, kCheer[] = {51, 52, 51, 52, 51, 52, 51, 52, 51, 46};
    static constexpr int kStretchLasts[] = {8, 6, 20, 5, 5, 0}, kStretch[] = {42, 43, 44, 43, 45, 41};
    static constexpr Frames kScenes[] = {{kLookLasts, kLook}, {kLookLasts, kLook},   {kLookLasts, kStop},      {kSwingLasts, kSwing},
                                         {kWaitLasts, kWait}, {kCheerLasts, kCheer}, {kStretchLasts, kStretch}};
    if (scene == 0) me().stillScale = -100;
    if (scene == 1) me().stillScale = 100;
    playScene(kScenes);
}

void Second::flees() {
    static constexpr int kLasts[] = {8, 6, 6, 6, 8, 10, 12, 14, 14, 100};
    static constexpr int kPictures[] = {97, 98, 99, 100, 97, 98, 99, 101, 80, 81};
    static constexpr int kFlyLasts[] = {4, 4, 4, 4, 6, 8, 4, 4, 6, 999}, kFly[] = {0, 1, 0, 1, 2, 3, 4, 5, 6, 7};
    const Frames frames{kLasts, kPictures}, fly{kFlyLasts, kFly};
    Figure& a = me();
    play(frames);
    if (a.count == 0) {
        f.host.playAtOnce(0x314e0);  // 0x5b28d5
        f.score(1, 5);
        f.score(3, 5);
        f.score(5, 5);
    }
    if (a.count < frames.end(6)) {
        a.goal = {whole(a.at.x + 0.0f), whole(a.at.y + 0.0f), whole(a.at.z + 1000.0f)};
        walk(4.0f);
    }
    // 0x5b2ae0: what flies out of the hands of the three
    size_t index = 0;
    while (index < 9 && fly.end(index) <= a.count) ++index;
    a.index = static_cast<int>(index);
    Field::Flyer& flyer = f.flyers[0];
    flyer.picture = kFly[index];
    if (a.count == 0) flyer.on = true;
    flyer.at.x = a.home.x;
    flyer.at.z = a.home.z - 100.0f;
    const int top = fly.end(3);
    const float width = static_cast<float>((top / 2) * -2);
    int height = 0;
    if (width != 0.0f) {
        const float off = static_cast<float>(a.count - top / 2);
        height = static_cast<int>(100.0f - ((off * off) / (width * width)) * 100.0f);
    }
    flyer.at.y = std::max(0.0f, static_cast<float>(height));
    ++a.count;
}

void Second::juggles() {
    static constexpr int kLasts[] = {232, 8, 40, 8, 14, 8, 60, 10}, kPictures[] = {54, 55, 56, 57, 58, 59, 60, 61};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    a.busy = 0;
    a.count %= frames.length();
    play(frames);
    if (a.count == frames.end(0)) {
        f.pairFlying = false;
        f.pairWay = {};
    }
    if (a.count == frames.end(4)) {
        f.pairFlying = true;
        f.pairFrom = f.pairAt = {a.at.x, 300.0f, a.at.z};
        f.pairTime = 0;
        f.pairWay = {34.0f, 72.0f, 0};
        if (f.target == 3) f.watch(3, 50, true);
    }
    ++a.count;
}

void Second::passes() {
    static constexpr int kLasts[] = {12, 24, 9, 48}, kPictures[] = {138, 139, 140, 141};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    play(frames);
    if (a.count == 36) {
        throwHome({a.at.x + 0.0f, a.at.y + 200.0f, a.at.z + 0.0f}, 400, 400);  // 0x5b3300
        f.sound(6, 255);
    }
    if (++a.count == frames.length()) idle();
}

// ----------------------------------------------------------------------------------------------------------- CPTYCA (0x7aad64)

class Third : public Player {
public:
    using Player::Player;
    void look() override {  // 0x5b3760
        if (me().role == 0 ? !reaches() : me().role == 11 && !returns()) me().sees = 0;
    }
    void think() override {  // 0x5b3790
        if (me().role == 0) setState(1, 0);
        if (me().role == 11) setState(5, 0);
    }
    void act() override;  // 0x5b3710

private:
    bool reaches();                        // 0x5b37c0
    bool returns();                        // 0x5b3aa0
    void rushes(const Frames& frames, int sound, int line);  // 0x5b3f10, 0x5b40f0
};

// A line of 2800 before her place; the ball crosses it in half a second or more.
bool Third::reaches() {
    if (!foretold()) return false;
    Figure& a = me();
    const float right = a.home.x + 1400.0f, left = a.home.x - 1400.0f, back = a.home.z + 700.0f, front = a.home.z - 700.0f;
    for (int step = 49; step < kPath; step += 3) {
        const Vec &from = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
        const Crossing met = crossing(from, to, right, back, left, front);
        if (!met.found) continue;
        if (!(to.y < 600.0f)) continue;
        const float offX = met.x - a.at.x, offZ = met.z - a.at.z;
        a.goal = {met.x, 0, met.z};
        const float far = offZ * offZ + offX * offX;
        int next = 0;
        if (far <= 25600.0f) {
            next = 2;
        } else if (far <= 409600.0f) {
            next = 4;
        } else if (f.figures[8].present) {
            next = 3;
        } else {
            continue;
        }
        nextState = next;
        nextWait = step - 49;
        nextCount = 0;
        f.hit.flying = false;
        a.sees = 2;
        return true;
    }
    return false;
}

bool Third::returns() {
    if (!foretold()) return false;
    const Vec &from = f.path[48], &to = f.path[49];
    Figure& a = me();
    if (!(nearest(from.x, from.z, to.x, to.z, a.at.x, a.at.z).distance < 160.0f) || !(to.y - a.at.y < 600.0f)) return false;
    setState(6, 0);
    watchMe(50);
    f.hit.flying = false;
    a.sees = 2;
    return true;
}

constexpr int kRushPictures[] = {4, 5, 6, 7, 8, 24, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 8, 24, 8, 7, 6, 5, 4};

void Third::act() {
    static constexpr int kCatchLasts[] = {2, 6, 12, 8, 20, 8, 30, 8, 14, 8, 60, 8, 12, 6, 8, 30, 10, 10, 10, 10, 10, 10, 10};
    static constexpr int kCatch[] = {0, 4, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 4, 0, 1, 2, 3, 0, 1, 2, 3};
    static constexpr int kFastLasts[] = {13, 5, 3, 4, 4, 4, 4, 4, 2, 3, 2, 4, 2, 30, 6, 10, 6, 40, 6, 8, 5, 5, 5, 16, 5, 5, 5, 10, 7};
    static constexpr int kFarLasts[] = {3, 5, 3, 4, 4, 14, 4, 4, 2, 3, 2, 4, 2, 30, 6, 10, 6, 40, 6, 8, 5, 5, 5, 16, 5, 5, 5, 10, 7};
    static constexpr int kHitLasts[] = {10, 25, 8, 3, 3, 3, 3, 3, 6, 40}, kHit[] = {25, 26, 27, 28, 29, 30, 31, 32, 33, 34};
    Figure& a = me();
    switch (a.state) {
        case 1:  // 0x5b3d90
            if (a.count == 0) {
                a.row = 0;
                a.rowScale = 100;
                a.rowFrom = 0;
                a.still = 0;
                a.rowSet = true;
            }
            ++a.count;
            break;
        case 2: {  // 0x5b3dd0
            const Frames frames{kCatchLasts, kCatch};
            play(frames);
            if (a.count == 48) {
                hold(false);
                f.sound(15, 255);
                f.say(20);
            }
            if (a.count == frames.end(8)) {
                throwHome({a.at.x, 400.0f, a.at.z}, 500, 300);  // 0x5b4520
                f.sound(6, 255);
            }
            if (++a.count == frames.length()) idle();
            break;
        }
        case 3: rushes({kFarLasts, kRushPictures}, 24, 21); break;
        case 4: rushes({kFastLasts, kRushPictures}, 23, 20); break;
        case 5: {  // 0x5b42d0
            const Frames frames{kHitLasts, kHit};
            play(frames);
            if (++a.count == frames.length()) idle();
            break;
        }
        case 6: {  // 0x5b43d0: she bats, too
            const Frames frames{kHitLasts, kHit};
            play(frames);
            if (a.count == frames.end(4)) {
                throwHome(f.hit.at, 700, 300);  // 0x5b46a0
                f.sound(12, 255);
                f.say(22);
            }
            if (++a.count == frames.length()) idle();
            break;
        }
        default: break;
    }
}

void Third::rushes(const Frames& frames, int sound, int line) {
    Figure& a = me();
    play(frames);
    if (a.count == frames.end(0)) f.sound(sound, 255);
    if (a.count == frames.end(5)) {
        a.at = a.goal;
        watchMe(50);
    }
    if (a.count == frames.end(10)) {
        hold(false);
        f.sound(15, 255);
        f.say(line);
    }
    if (a.count == frames.end(15)) {
        throwHome({a.at.x, 400.0f, a.at.z}, 500, 300);
        f.sound(6, 255);
    }
    if (a.count == frames.end(25)) a.at = a.home;
    if (++a.count == frames.length()) idle();
}

// ----------------------------------------------------------------------------------------------------------- CPTYDA (0x7aad3c)

class Fourth : public Player {
public:
    using Player::Player;
    void look() override;   // 0x5b4830
    void think() override;  // 0x5b4870
    void act() override;    // 0x5b4f40

private:
    bool ballFlies();  // 0x5b4dd0
    void plays();      // 0x5b5460
    void slips();      // 0x5b5ac0
    void juggles();    // 0x5b5690
    void leaps();      // 0x5b60e0
    void isHit();      // 0x5b5860
    void passes();     // 0x5b6790
};

void Fourth::look() {
    switch (me().role) {
        case 3:
            if (!ballFlies()) me().sees = 0;
            break;
        case 7:
        case 8:
            if (!ballComesBy(9, 3)) me().sees = 0;
            break;
        case 0: Player::look(); break;
        default: break;
    }
}

void Fourth::think() {
    Figure& a = me();
    switch (a.role) {
        case 7:
            if (!atHome()) {
                setState(15, 0);
                a.goal = a.home;
            } else if (a.state != 2) {
                setState(1, 0);
            }
            break;
        case 8: setState(f.pairFree == 0 ? 5 : 6, 0); break;
        case 3: setState(7, 0); break;
        case 0:
            if (a.sees != 1) {
                setState(10, 0);
            } else if (!runToCatch(11, 12)) {
                aimAtBall();
                setState(14, 0);
            }
            break;
        default: break;
    }
}

bool Fourth::ballFlies() {
    Figure& a = me();
    const Vec& ball = f.hit.at;
    const float x = a.at.x - ball.x, z = a.at.z - ball.z;
    if (!(z * z + x * x < 360000.0f) || !(ball.z < a.at.z)) return false;
    setState(8, 0);
    a.start = a.at;
    a.goal = {(a.at.x - a.at.z) + a.home.z, 0, (a.at.z + a.at.x) - a.home.x};
    f.hit.flying = false;
    a.sees = 2;
    watchMe(50);
    return true;
}

void Fourth::act() {
    static constexpr int kStartleLasts[] = {12, 0}, kStartle[] = {149, 150};
    Figure& a = me();
    switch (a.state) {
        case 1:
            picture(48);
            ++a.count;
            break;
        case 2: plays(); break;
        case 3:  // 0x5b55b0
            play({kStartleLasts, kStartle});
            if (a.count == 0) mark(6);
            ++a.count;
            if (f.caught == 1) {
                if (f.figures[1].state == 3) return;
                setState(1, 0);
            }
            if (f.caught == 5 && f.figures[5].state != 7) setState(1, 0);
            break;
        case 4: slips(); break;
        case 5:
            picture(33);
            ++a.count;
            a.busy = 0;
            break;
        case 6: juggles(); break;
        case 7:  // 0x5b5fc0: fifty steps behind the one he follows
            a.goal = f.figures[10].clock < 50 ? f.figures[10].home : f.players[10]->trail[49];
            faceAll(0, 0);
            walk(15.0f);
            ++a.count;
            break;
        case 8: leaps(); break;
        case 9: isHit(); break;
        case 10: pace(108); break;
        case 11: catchRunning(108, 142, 141, 32, 13, true); break;
        case 12: catchRunning(108, 144, 143, 33, 13, true); break;
        case 13: passes(); break;
        case 14:  // 0x5b6870
            faceAll(0, a.role == 0 ? 108 : 0);
            walk(15.0f);
            ++a.count;
            a.busy = 0;
            break;
        case 15: runHome(true, a.role == 0 ? 108 : 0); break;
        default: break;
    }
}

void Fourth::plays() {
    static constexpr int kLookLasts[] = {5, 0}, kLook[] = {56, 49}, kStop[] = {56, 100};
    static constexpr int kSwingLasts[] = {4, 4, 4, 4, 4, 4, 6, 4, 0}, kSwing[] = {49, 50, 51, 49, 50, 51, 49, 52, 49};
    static constexpr int kWaitLasts[] = {12, 0}, kWait[] = {53, 49};
    static constexpr int kCheerLasts[] = {8, 5, 8, 5, 8, 5, 8, 5, 12, 0}, kCheer[] = {54, 55, 54, 55, 54, 55, 54, 55, 54, 49};
    static constexpr int kStretchLasts[] = {8, 6, 20, 5, 5, 0}, kStretch[] = {105, 106, 107, 106, 108, 100};
    static constexpr Frames kScenes[] = {{kLookLasts, kLook}, {kLookLasts, kLook},   {kLookLasts, kStop},      {kSwingLasts, kSwing},
                                         {kWaitLasts, kWait}, {kCheerLasts, kCheer}, {kStretchLasts, kStretch}};
    playScene(kScenes);
}

void Fourth::slips() {
    static constexpr int kLasts[] = {8, 32, 8, 12, 999}, kPictures[] = {151, 152, 153, 154, 153};
    static constexpr int kOneLasts[] = {4, 4, 6, 8, 4, 4, 6, 999}, kOne[] = {0, 1, 2, 3, 4, 5, 6, 7};
    static constexpr int kTwoLasts[] = {8, 4, 4, 4, 4, 4, 4, 6, 6, 6, 8, 8, 8, 8, 12, 999};
    static constexpr int kTwo[] = {0, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 6, 7, 6};
    const Frames frames{kLasts, kPictures}, one{kOneLasts, kOne}, two{kTwoLasts, kTwo};
    Figure& a = me();
    play(frames);
    a.at.x = static_cast<float>(std::min(a.count, frames.end(3)) * 3) + a.home.x;
    // two hops, the second lower
    const auto arch = [](float off, float half, float height) {
        return half == 0.0f ? 0.0f : static_cast<float>(static_cast<int>(height - ((off * off) / (half * half)) * height));
    };
    if (a.count < frames.end(1)) {
        const int half = frames.end(1) / 2;
        a.at.y = arch(static_cast<float>(a.count - half), static_cast<float>(-half), 50.0f);
    } else {
        const int middle = (frames.end(3) + frames.end(1)) / 2;
        a.at.y = arch(static_cast<float>(a.count - middle), static_cast<float>(frames.end(1) - middle), 30.0f);
    }
    if (a.at.y <= 0.0f) a.at.y = 0.0f;

    const auto index = [&](const Frames& of) {
        size_t i = 0;
        while (i + 1 < of.lasts.size() && of.end(i) <= a.count) ++i;
        a.index = static_cast<int>(i);
        return of.pictures[i];
    };
    // 0x5b5c70
    Field::Flyer& left = f.flyers[1];
    left.picture = index(one);
    if (a.count == 0) left.on = true;
    left.at.x = std::max((a.home.x - 50.0f) - static_cast<float>(a.count * 5), (a.home.x - 50.0f) - static_cast<float>(one.end(1) * 5));
    left.at.z = a.home.z;
    left.at.y = std::max(0.0f, arch(static_cast<float>(a.count), static_cast<float>(-one.end(1)), 50.0f));
    // 0x5b5e10
    Field::Flyer& right = f.flyers[2];
    right.picture = index(two);
    if (a.count == two.end(0)) right.on = true;
    right.at.x = std::max(a.at.x - static_cast<float>(a.count * 2), a.at.x - static_cast<float>(two.end(13) * 2));
    right.at.z = a.at.z;
    const int middle = two.end(13) / 2;
    const float half = static_cast<float>(two.end(0) - middle), off = static_cast<float>(a.count - middle);
    const int height = half == 0.0f ? 0 : static_cast<int>(400.0f - ((off * off) / (half * half)) * 400.0f);
    right.at.y = std::max(100.0f, static_cast<float>(height + 400));
    ++a.count;
}

void Fourth::juggles() {
    static constexpr int kLasts[] = {232, 8, 40, 8, 14, 8, 60, 10}, kPictures[] = {33, 34, 35, 36, 37, 38, 39, 40};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    a.busy = 0;
    a.count %= frames.length();
    // half a round behind the other
    const int count = (a.count + frames.length() / 2) % frames.length();
    size_t index = 0;
    while (index < 7 && frames.end(index) <= count) ++index;
    a.index = static_cast<int>(index);
    picture(kPictures[index]);
    if (count == frames.end(0)) {
        f.pairFlying = false;
        f.pairWay = {};
    }
    if (count == frames.end(4)) {
        f.pairFlying = true;
        f.pairFrom = f.pairAt = {a.at.x, 300.0f, a.at.z};
        f.pairTime = 0;
        f.pairWay = {-33.0f, 72.0f, 0};
    }
    ++a.count;
}

void Fourth::leaps() {
    static constexpr int kLasts[] = {14, 6, 6, 10, 100}, kPictures[] = {67, 68, 69, 70, 69};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    size_t index = 0;
    while (index < 4 && frames.end(index) <= a.count) ++index;
    a.index = static_cast<int>(index);
    a.direction = viewDirection(a.goal.x - a.at.x, a.goal.z - a.at.z);
    if (a.direction >= 0) picture(kPictures[index] + 4 * a.direction);
    walk(static_cast<float>(std::max(0, ((60 - a.count) * 10) / 60)));
    if (a.count == 0) f.say(31);
    if (a.count == frames.end(1)) f.sound(22, 255);
    if (++a.count == frames.length()) finish();
}

void Fourth::isHit() {
    static constexpr int kLasts[] = {6, 3, 12, 5, 20, 5, 5, 4, 4, 4, 4, 4, 8, 5, 12, 6, 15, 8, 6, 6, 6, 6, 7, 7, 7, 7, 5, 3, 3, 5, 99};
    static constexpr int kPictures[] = {57, 58, 59, 58, 60, 61, 60, 61, 60, 61, 60, 61, 62, 63, 62, 63,
                                        62, 63, 64, 65, 64, 65, 64, 65, 64, 65, 66, 84, 85, 86, 85};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    if (a.count == 0) {
        kickOn();
        f.sound(16, 255);
        f.say(30);
        watchMe(50);
        if (a.role == 7) {
            f.players[1]->setState(9, 0);
            f.players[5]->setState(3, 0);
        }
    }
    play(frames);
    if (a.count == frames.end(2)) mark(1);
    if (a.count == frames.length()) {
        f.notice = 30;
        f.noticeCount = f.noticeSub = f.noticeEnd = f.noticeStep = 0;
        mark(4);
    }
    if (++a.count == frames.length()) finish();
}

void Fourth::passes() {
    static constexpr int kLasts[] = {12, 24, 9, 48}, kPictures[] = {145, 146, 147, 148};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    play(frames);
    if (a.count == 36) {
        throwHome({a.at.x + 0.0f, a.at.y + 200.0f, a.at.z + 0.0f}, 400, 400);
        f.sound(6, 255);
    }
    if (++a.count == frames.length()) idle();
}

}  // namespace

std::unique_ptr<Player> makeFirst(Field& field, int number) {
    switch (number) {
        case 0: return std::make_unique<First>(field, number);
        case 1: return std::make_unique<Second>(field, number);
        case 2: return std::make_unique<Third>(field, number);
        default: return std::make_unique<Fourth>(field, number);
    }
}

}  // namespace nyan::luca::practice
