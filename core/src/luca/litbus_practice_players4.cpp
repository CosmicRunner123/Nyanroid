// The visitors (10 to 12) and the cats (13 to 21) of the batting practice. LITBUS_WIN32.exe, classes CPTYKA to CPTYNA; addresses at
// the functions.

#include <algorithm>
#include <cmath>

#include "litbus_practice_players.hpp"

namespace nyan::luca::practice {

namespace {

float whole(float value) { return static_cast<float>(static_cast<int>(value)); }
float root(float value) { return static_cast<float>(std::sqrt(static_cast<double>(value))); }
float cosine(float angle) { return static_cast<float>(std::cos(static_cast<double>(angle))); }
float sine(float angle) { return static_cast<float>(std::sin(static_cast<double>(angle))); }

// ----------------------------------------------------------------------------------------------------------- CPTYKA (0x7aac4c)

// The one who follows the second player around.
class Follower : public Player {
public:
    using Player::Player;
    void reset() override {  // 0x5c1c80
        Player::reset();
        turns = 0;
        turned = 0;
    }
    void look() override { me().sees = 0; }  // 0x5c1d10
    void think() override {                  // 0x5c1d20
        if (me().role == 3) {
            setState(1, 0);
        } else if (me().role == 2) {
            setState(2, 0);
        }
    }
    void act() override;  // 0x5c1cd0

private:
    void sounds();
    int turns = 0;      // +4e4
    float turned = 0;   // +4e8
};

void Follower::sounds() {
    const Figure& a = me();
    if (std::abs(a.at.x - f.camera.x) < 2000.0f && std::abs(a.at.z - f.camera.z) < 2000.0f && a.clock % 30 == 0) {
        if (f.rand() % 6 == 0) f.sound(31, 255);
    }
}

void Follower::act() {
    Figure& a = me();
    switch (a.state) {
        case 1: {  // 0x5c1d50: behind him, and around him while he leaps
            const Figure& whom = f.figures[1];
            if (whom.state == 2) {
                if (turns == 0) turned = (static_cast<float>(a.clock % 360) * 3.14159274f) / 180.0f - 1.2566371f;
                const float angle = ((static_cast<float>(turns % 360) * 3.14159274f) / 180.0f) * 2.0f + turned;
                a.goal = {cosine(angle) * 500.0f + whom.at.x, 0, sine(angle) * 500.0f + whom.at.z};
                ++turns;
            } else {
                turns = 0;
                a.goal = whom.clock < 50 ? whom.home : f.players[1]->trail[49];
            }
            face(1, 0);
            walk(15.0f);
            ++a.count;
            sounds();
            break;
        }
        case 2: {  // 0x5c1ff0: around his place
            const float angle = (static_cast<float>(a.clock % 360) * 3.14159274f) / 180.0f;
            a.goal = {cosine(angle) * 1000.0f + a.home.x, 0, sine(angle) * 1000.0f + a.home.z};
            face(1, 0);
            walk(15.0f);
            ++a.count;
            sounds();
            break;
        }
        case 3:  // 0x5c21e0
            face(1, 0);
            walk(15.0f);
            ++a.count;
            a.busy = 0;
            break;
        case 4:  // 0x5c22d0
            a.goal = a.at;
            face(1, 0);
            walk(15.0f);
            ++a.count;
            if (atGoal()) idle();
            break;
        default: break;
    }
}

// What both who stand and look do now and then.
class Onlooker : public Player {
public:
    using Player::Player;

protected:
    void stands() {  // 0x5bfba0
        Figure& a = me();
        if (a.count == 0) a.count = f.rand() % 200;
        picture(0);
        if (299 < ++a.count) idle();
    }
    void once(const Frames& frames) {
        play(frames);
        if (++me().count == frames.length()) idle();
    }
};

// ----------------------------------------------------------------------------------------------------------- CPTYMA (0x7aac24)

class Kicker : public Onlooker {
public:
    using Onlooker::Onlooker;
    void look() override {  // 0x5c3f00
        if (!reaches()) me().sees = 0;
    }
    void think() override {  // 0x5c42a0
        static constexpr std::array<int, 6> kStates{1, 2, 3, 4, 5, 6};
        setState(kStates[static_cast<size_t>(f.rand() % 6)], 0);
    }
    void act() override;  // 0x5c42d0

private:
    bool reaches();   // 0x5c3f20
    void looksOut();
    void walksAbout();  // 0x5c4690
    int from = 0, to = 0;  // +4e4, +4e8
};

// The ball crosses a line of a thousand that turns with its way; he turns the way of the ball to himself then.
bool Kicker::reaches() {
    if (!foretold()) return false;
    Figure& a = me();
    for (int step = 3; step < kPath; step += 3) {
        const Vec &start = f.path[static_cast<size_t>(step - 3)], &end = f.path[static_cast<size_t>(step)];
        const float z = end.z - start.z, x = -(end.x - start.x), length = root(x * x + z * z);
        float acrossX = 0, acrossZ = 0;
        if (length != 0.0f) {
            acrossX = z / length;
            acrossZ = x / length;
        }
        const float sideX = acrossX * 500.0f, sideZ = acrossZ * 500.0f;
        if (!crossing(start, end, a.at.x - sideX, a.at.z - sideZ, a.at.x + sideX, a.at.z + sideZ).found || !(end.y < 450.0f)) continue;
        setState(7, 0);
        a.until = step + 1;
        f.hit.flying = false;
        a.sees = 2;
        HitBall& ball = f.hit;
        const float wayZ = ball.way.z / 1000.0f, wayX = ball.way.x / 1000.0f, way = root(wayZ * wayZ + wayX * wayX);
        const float toX = a.at.x - ball.at.x, toZ = a.at.z - ball.at.z, far = root(toZ * toZ + toX * toX);
        float newX = 0, newZ = 0;
        if (far != 0.0f) {
            newX = toX / far;
            newZ = toZ / far;
        }
        ball.way.x = newX * way * 1000.0f;
        ball.way.z = newZ * way * 1000.0f;
        return true;
    }
    return false;
}

void Kicker::act() {
    static constexpr int kArmsLasts[] = {12, 8, 8, 12, 6, 10, 6, 10, 6, 10, 6, 12, 8, 24, 10, 80};
    static constexpr int kArms[] = {1, 2, 3, 4, 3, 2, 3, 4, 3, 2, 3, 4, 3, 2, 1, 0};
    static constexpr int kNodLasts[] = {24, 96, 20, 80}, kNod[] = {1, 5, 6, 0};
    static constexpr int kTurnLasts[] = {32, 24, 24, 32, 24, 80}, kTurn[] = {7, 8, 0, 7, 8, 0};
    static constexpr int kKickLasts[] = {10, 94}, kKick[] = {9, 10};
    Figure& a = me();
    switch (a.state) {
        case 1: stands(); break;
        case 2: once({kArmsLasts, kArms}); break;
        case 3: looksOut(); break;
        case 4: once({kNodLasts, kNod}); break;
        case 5: once({kTurnLasts, kTurn}); break;
        case 6: walksAbout(); break;
        case 7:  // 0x5c4a40
            picture(9);
            if (++a.count == a.until) {
                f.sound(20, 255);
                setState(8, 0);
            }
            break;
        case 8: {  // 0x5c4a90
            const Frames frames{kKickLasts, kKick};
            play(frames);
            if (a.count == 0) {
                hitHome(700, 300);
                mark(9);
            }
            if (++a.count == frames.length()) idle();
            break;
        }
        default: break;
    }
}

void Kicker::looksOut() {
    static constexpr int kLasts[] = {20, 96, 28, 48, 20, 96, 20, 80}, kPictures[] = {22, 23, 24, 25, 24, 23, 22, 0};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    picture(kPictures[static_cast<size_t>(std::clamp(a.index, 0, 7))]);
    ++a.count;
    if (a.count < frames.end(static_cast<size_t>(std::clamp(a.index, 0, 7)))) return;
    if (++a.index == 5) {
        // nine times out of ten once more
        if (f.rand() % 10 < 9) {
            a.index = 1;
            a.count = frames.end(0);
        }
    } else if (7 < a.index) {
        idle();
    }
}

void Kicker::walksAbout() {
    static constexpr int kLasts[] = {12, 8, 8, 12, 6, 6,  6,  6,  6,  6,  6, 10, 16, 5,  5,  8,
                                     8,  0, 12, 12, 12, 12, 12, 0, 12, 12, 12, 12, 12, 0, 8, 80};
    static constexpr int kPictures[] = {1,  3,  11, 12, 11, 12, 11, 12, 11, 12, 11, 12, 11, 13, 14, 15,
                                        16, 15, 16, 17, 18, 19, 20, 21, 20, 19, 18, 17, 16, 15, 22, 0};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    picture(kPictures[static_cast<size_t>(std::clamp(a.index, 0, 31))]);
    if ((17 < a.index && a.index < 23) || (23 < a.index && a.index < 29)) {
        const float part = static_cast<float>(a.clock - from) / static_cast<float>(to - from);
        const float gone = 1.0f - cosine(part * part * 3.14159274f);
        const auto between = [&](float start, float goal) { return whole(whole(whole(gone * whole(goal - start)) * 0.5f) + start); };
        a.at = {between(a.start.x, a.goal.x), between(a.start.y, a.goal.y), between(a.start.z, a.goal.z)};
    }
    ++a.count;
    if (a.count < kLasts[static_cast<size_t>(std::clamp(a.index, 0, 31))] + a.spare) return;
    ++a.index;
    a.count = a.spare = 0;
    if (a.index == 30 && f.rand() % 3 < 2) a.index = 18;
    const auto go = [&](float way, size_t pause, size_t last) {
        a.start = a.at;
        a.goal = {whole(a.at.x + 0.0f), whole(a.at.y + 0.0f), whole(a.at.z + way)};
        from = a.clock;
        to = (a.clock - frames.end(pause)) + frames.end(last);
    };
    if (a.index == 17 || a.index == 23 || a.index == 29) {
        a.spare = f.rand() % 100 + 300;
    } else if (a.index == 18) {
        go(300.0f, 17, 22);
    } else if (a.index == 24) {
        go(-300.0f, 23, 28);
    } else if (31 < a.index) {
        idle();
    }
}

// ----------------------------------------------------------------------------------------------------------- CPTYNA (0x7aabfc)

class Catcher : public Onlooker {
public:
    using Onlooker::Onlooker;
    void look() override {  // 0x5c4b60
        if (!comes()) me().sees = 0;
    }
    void think() override { setState(f.rand() % 2 != 0 ? 2 : 1, 0); }  // 0x5c4c40
    void act() override;                                               // 0x5c4c70

private:
    bool comes();  // 0x5c4b80
    static constexpr int kLasts[] = {6, 8, 6, 30, 6, 6, 80, 8, 12, 8, 8, 8};
    int side = 0;  // +4e4: -100 when the ball comes on the left
};

bool Catcher::comes() {
    Figure& a = me();
    const Vec& there = f.path[50];
    const float z = a.at.z - 500.0f, offX = there.x - a.at.x, offZ = there.z - z;
    if (!(offZ * offZ + offX * offX < 1000000.0f) || !(there.z < z)) return false;
    setState(f.combo < 2 ? 3 : 4, 0);
    side = there.x < a.at.x ? -100 : 100;
    f.hit.flying = false;
    a.sees = 2;
    watchMe(50);
    return true;
}

void Catcher::act() {
    static constexpr int kIdleLasts[] = {99, 8, 100, 10}, kIdle[] = {0, 1, 2, 1};
    static constexpr int kPictures[] = {3, 4, 5, 6, 7, 8, 6, 9, 4, 3, 2, 1};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    if (a.state == 1) stands();
    if (a.state == 2) once({kIdleLasts, kIdle});
    if (a.state != 3 && a.state != 4) return;
    const bool back = a.state == 4;
    size_t index = 0;
    while (index < 11 && frames.end(index) <= a.count) ++index;
    a.index = static_cast<int>(index);
    picture(kPictures[index] + (side != -100 ? 9 : 0));
    const int caught = frames.end(3);
    if (a.count == caught) {
        if (back) {
            throwHome(f.hit.at, 700, 100);  // 0x5c5080
        } else {
            f.hit.speed = 0;
            f.hit.stopped = f.hit.resting = true;
        }
        f.sound(21, 255);
        f.say(140);
    }
    if (a.count == caught + 45) f.say(141);
    if (!back && a.count == caught + 120) finish();
    ++a.count;
    if (a.count == caught + 149) {
        if (back) {
            idle();
        } else {
            f.hit.resting = false;
        }
    }
}

// ----------------------------------------------------------------------------------------------------------- CPTYLA (0x7aabd4)

class Cat : public Player {
public:
    using Player::Player;
    void reset() override {  // 0x5c2400
        Player::reset();
        me().direction = f.rand() % 2 != 0 ? 2 : 6;
    }
    void think() override;  // 0x5c2460
    void act() override;    // 0x5c27c0

private:
    int scale() { return me().direction < 5 ? -100 : 100; }
    void lies(const Frames& frames);       // 0x5c2c00, 0x5c2dc0
    void washes();                         // 0x5c2cc0
    void leaps();                          // 0x5c34c0
    void takes();                          // 0x5c2e60
    void chases();                         // 0x5c3c00
    void thrown(bool high);                // 0x5c3840, 0x5c3160
    void discFrom();
};

void Cat::think() {
    Figure& a = me();
    if (a.sees == 1) {
        if (foretold()) {
            for (int step = 10; step < 52; step += 3) {
                const Vec &before = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
                if (!(nearest(before.x, before.z, to.x, to.z, a.at.x, a.at.z).distance < 120.0f)) continue;
                const auto flat = [&] { return static_cast<int>(f.groundAt(static_cast<int>(to.x), static_cast<int>(to.z))) == 0; };
                if (to.y < 300.0f && flat()) {
                    setState(8, 0);
                    a.until = step;
                    a.goal = {whole(to.x), 0, whole(to.z)};
                    f.hit.flying = false;
                    a.sees = 2;
                    return;
                }
                if (300.0f <= to.y && to.y < 600.0f && flat()) {
                    setState(7, 49 - step);
                    a.start = a.at;
                    a.goal = to;
                    f.hit.flying = false;
                    a.sees = 2;
                    return;
                }
            }
        }
        setState(2, 0);
        a.goal = {whole(f.hit.landing.x), 0, whole(f.hit.landing.z)};
        return;
    }
    if (a.sees != 0) return;
    const float x = a.home.x - a.at.x, z = a.home.z - a.at.z;
    if (z * z + x * x <= 9000000.0f) {
        const float offZ = f.discAt.z - a.at.z, offX = f.discAt.x - a.at.x;
        if (f.discOn && offZ * offZ + offX * offX < 9000000.0f) {
            const int what = f.rand() % 1000;
            setState(what == 0 ? 4 : what == 1 ? 6 : what == 2 ? 5 : 9, 0);
            return;
        }
        if (atHome()) {
            static constexpr std::array<int, 3> kStates{4, 6, 5};
            setState(kStates[static_cast<size_t>(f.rand() % 3)], 0);
            return;
        }
    }
    setState(3, 0);
}

void Cat::act() {
    static constexpr int kLieLasts[] = {60, 12, 48, 8, 8, 60}, kLie[] = {0, 1, 2, 3, 1, 0};
    static constexpr int kRollLasts[] = {80, 8, 24, 10, 10, 12, 10, 10, 12, 10, 24, 10, 10, 12, 10, 10, 12, 10, 24, 10};
    static constexpr int kRoll[] = {0, 8, 9, 10, 11, 9, 10, 11, 9, 10, 9, 10, 11, 9, 10, 11, 9, 10, 9, 8};
    Figure& a = me();
    switch (a.state) {
        case 1:  // 0x5c2840
            if (a.count == 0) a.count = f.rand() % 30;
            picture(0, scale());
            if (49 < ++a.count) idle();
            break;
        case 2: {  // 0x5c28a0
            face(0, 0);
            const Vec before = a.at;
            walk(15.0f);
            if (0 < static_cast<int>(f.groundAt(static_cast<int>(a.at.x), static_cast<int>(a.at.z)))) a.at = before;
            ++a.count;
            a.busy = 0;
            break;
        }
        case 3: runHome(false, 0); break;  // 0x5c2ad0
        case 4: lies({kLieLasts, kLie}); break;
        case 5: lies({kRollLasts, kRoll}); break;
        case 6: washes(); break;
        case 7: leaps(); break;
        case 8: takes(); break;
        case 9: chases(); break;
        case 10: thrown(true); break;
        case 11: thrown(false); break;
        default: break;
    }
}

void Cat::lies(const Frames& frames) {
    Figure& a = me();
    const int last = static_cast<int>(frames.lasts.size()) - 1;
    const auto index = static_cast<size_t>(std::clamp(a.index, 0, last));
    picture(frames.pictures[index], scale());
    ++a.count;
    if (frames.end(index) <= a.count && last < ++a.index) idle();
}

void Cat::washes() {
    static constexpr int kLasts[] = {80, 10, 48, 14, 24, 10, 48, 14, 24, 10, 48, 14, 24, 10, 48, 14, 24, 10, 48, 10, 80};
    static constexpr int kPictures[] = {0, 4, 5, 6, 7, 6, 5, 6, 7, 6, 5, 6, 7, 6, 5, 6, 7, 6, 5, 4, 0};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    const auto index = static_cast<size_t>(std::clamp(a.index, 0, 20));
    picture(kPictures[index], scale());
    ++a.count;
    if (a.count < frames.end(index)) return;
    ++a.index;
    if (a.count == 19) {
        if (f.rand() % 10 < 9) {
            a.index = 2;
            a.count = frames.end(1);
        }
    } else if (20 < a.index) {
        idle();
    }
}

// What the cat does with the ball: it takes it for a disc that all run after.
void Cat::discFrom() {
    const HitBall& ball = f.hit;
    f.launchDisc(ball.at, {whole(ball.way.x * -1.0f), whole(ball.way.y * -1.0f), whole(ball.way.z * -1.0f)},
                 static_cast<int>(static_cast<float>(ball.speed) * 0.100000001f));
}

void Cat::leaps() {
    Figure& a = me();
    const float top = std::max(0.0f, a.goal.y - 200.0f), time = root(top * 2.0f), now = static_cast<float>(a.count);
    const float off = 49.0f - time, down = time + 49.0f;
    if (now < off || down <= now) {
        a.at.y = 0;
        picture(12);
    } else {
        const float length = 49.0f - off, half = off - 49.0f;
        a.at.x = ((a.goal.x - a.start.x) * (now - off)) / length + a.start.x;
        a.at.z = ((a.goal.z - a.start.z) * (now - off)) / length + a.start.z;
        a.at.y = top - (top / (half * half)) * ((now - 49.0f) * (now - 49.0f));
        if (a.at.y <= 0.0f) a.at.y = 0;
        picture(now < (down - off) * 0.5f + off ? 13 : now < (down - off) * 3.0f * 0.25f + off ? 14 : 15);
    }
    if (a.count == static_cast<int>(off)) f.sound(25, 255);
    if (a.count == 49 && 400 < f.hit.speed) {
        setState(10, 0);
        a.start = a.at;
        const Vec& way = f.hit.way;
        a.goal = {whole(way.x + a.at.x), whole(way.y + a.at.y), whole(way.z + a.at.z)};
        return;
    }
    if (a.count == 50) {
        discFrom();
        hold(true);
        f.sound(28, 255);
        f.say(111);
        f.watch(4, 50, false);
    }
    if (down + 16.0f <= static_cast<float>(a.count)) {
        a.sees = 0;
        f.ballState = 0;
        f.phase = 3;
        idle();
        return;
    }
    ++a.count;
}

void Cat::takes() {
    Figure& a = me();
    if (a.count < a.until) {
        if (atGoal()) {
            picture(12);
        } else {
            face(0, 0);
            walk(15.0f);
        }
    }
    if (a.count == a.until - 1 && 400 < f.hit.speed) {
        setState(11, 0);
        a.start = a.at;
        const Vec& way = f.hit.way;
        a.goal = {whole(a.at.x + way.x), whole(a.at.y + way.y), whole(a.at.z + way.z)};
        return;
    }
    if (a.count == a.until) {
        discFrom();
        f.watch(4, 50, false);
        hold(true);
        f.sound(27, 255);
        f.say(110);
    }
    ++a.count;
    if (a.until + 10 <= a.count) {
        a.sees = 0;
        f.ballState = 0;
        f.phase = 3;
        idle();
    }
}

void Cat::chases() {
    if (!f.discOn) {
        idle();
        return;
    }
    Figure& a = me();
    a.goal = {f.discAt.x, 0, f.discAt.z};
    face(0, 0);
    const Vec before = a.at;
    walk(15.0f);
    // not into the one before it
    for (int other = kCats; other < number; ++other) {
        const Figure& cat = f.figures[static_cast<size_t>(other)];
        if (cat.state != 9) continue;
        const float z = cat.at.z - a.at.z, x = cat.at.x - a.at.x;
        if (57600.0f <= z * z + x * x) continue;
        a.at = before;
        break;
    }
    const float x = a.goal.x - a.at.x, z = a.goal.z - a.at.z;
    if (f.discBounced && f.discAt.y < 300.0f && z * z + x * x < 14400.0f) {
        f.discFrom = f.discAt;
        f.discSpeed = f.rand() % 50 + 100;
        f.discClimb = f.rand() % 200 + 50;
        f.discTime = 0;
        f.discBounced = false;
        const Vec way = f.discWay;
        const float cos = static_cast<float>(std::cos(0.7853981852531433)), sin = static_cast<float>(std::sin(0.7853981852531433));
        f.discWay.x = (cos * way.x * 0.5f - sin * way.z) * 2.0f;
        f.discWay.z = sin * way.x * 0.5f + cos * way.z;
    }
    if (++a.count % 200 == 0) a.busy = 0;
}

// A hard ball throws the cat off its feet; the one who throws falls over it then.
void Cat::thrown(bool high) {
    Figure& a = me();
    if (a.count == 0) {
        discFrom();
        hold(true);
        f.sound(29, 255);
        f.say(112);
    }
    const auto views = [&](int& first, int& size) {
        const float x = whole(a.goal.x - a.start.x), z = whole(a.goal.z - a.start.z);
        first = 0;
        size = 100;
        if (0.0f < x && z < x) {
            first = 4;
        } else if (x < 0.0f && z < -x) {
            first = 4;
            size = -100;
        }
    };
    int first = 0, size = 100, landed = 30;
    const float now = static_cast<float>(a.count);
    if (high) {
        views(first, size);
        const float top = a.start.y <= 0.0f ? 0.0f : a.start.y, time = root(top / 0.200000003f);
        if (time <= now) {
            a.at.y = 0;
            first += now < time + 8.0f || time + 16.0f <= now ? 38 : 39;
        } else {
            walk(7.0f);
            a.at.y = top - (top / (time * time)) * (now * now);
            if (a.at.y <= 0.0f) a.at.y = 0;
            first += 8.0f <= now ? 37 : 36;
        }
        landed = static_cast<int>(time);
    } else {
        const float off = now - 15.0f;
        if (35.0f <= now) {
            a.at.y = 0;
        } else {
            a.at.y = 67.5f - off * 0.300000012f * off;
            if (a.at.y < 0.0f) a.at.y = 0;
            walk(7.0f);
        }
        views(first, size);
        first += a.count < 8 ? 36 : now < 30.0f ? 37 : now < 38.0f || 46.0f <= now ? 38 : 39;
    }
    picture(first, size);
    ++a.count;
    if (a.count == landed + 16) {
        mark(1);
        f.say(high ? 64 : 63);
    }
    if (a.count == landed + 120) {
        f.players[0]->setState(7, 0);
        f.hit.flying = false;
        f.figures[0].sees = 2;
    }
    if (a.count == landed + 240) idle();
}

}  // namespace

std::unique_ptr<Player> makeOthers(Field& field, int number) {
    switch (number) {
        case 10: return std::make_unique<Follower>(field, number);
        case 11: return std::make_unique<Kicker>(field, number);
        case 12: return std::make_unique<Catcher>(field, number);
        default: return std::make_unique<Cat>(field, number);
    }
}

}  // namespace nyan::luca::practice
