// The players 4 to 6 of the batting practice: one with a glove, one of the three who play a game of their own, and the batter as the
// others see him. LITBUS_WIN32.exe, classes CPTYEA to CPTYGA; addresses at the functions.

#include <algorithm>
#include <cmath>

#include "litbus_practice_players.hpp"

namespace nyan::luca::practice {

namespace {

float whole(float value) { return static_cast<float>(static_cast<int>(value)); }

// ----------------------------------------------------------------------------------------------------------- CPTYEA (0x7aad14)

class Fifth : public Player {
public:
    using Player::Player;
    void think() override;  // 0x5b6aa0
    void act() override;    // 0x5b75a0

private:
    bool catches();     // 0x5b6bc0
    bool dives();       // 0x5b6fe0
    void moves();
    void strolls();     // 0x5b77f0
    void takes(bool high);  // 0x5b7cc0, 0x5b7ec0
    void leaps();       // 0x5b8560
    void slides();      // 0x5b80e0
    void misses();      // 0x5b8910
    void passes();      // 0x5b8ad0
    void arrive(int count);  // the way from `start` to the goal, count steps of `until`
};

void Fifth::think() {
    if (me().sees == 0) {
        setState(1 < f.rand() % 3 ? 3 : 2, 0);
    } else if (me().sees == 1 && !catches() && !dives()) {  // 0x5b6ae0
        aimAtBall();
        setState(12, 0);
    }
}

bool Fifth::catches() {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 3, reach = 60; step < kPath; step += 3, reach += 45) {
        const float far = distance(step);
        const Vec& to = f.path[static_cast<size_t>(step)];
        const float height = to.y - a.at.y;
        if (!(far < best)) continue;
        if (far < static_cast<float>(reach) && height < 600.0f) {
            setState(height < 300.0f ? 4 : 5, 0);
            a.goal = {whole(to.x), 0, whole(to.z)};
        } else if (far < static_cast<float>(reach - 525) && height < 900.0f) {
            setState(8, 0);
            a.start = a.at;
            a.goal = to;
        } else {
            continue;
        }
        a.until = step;
        f.hit.flying = false;
        a.sees = 2;
        best = far;
        found = true;
    }
    return found;
}

// Flat on the ground: the hand is up to 520 away from the feet, so that place must come to the ball, and the ball must not come
// from behind.
bool Fifth::dives() {
    static constexpr std::array<std::array<float, 2>, 8> kHand{
        {{0, 320}, {360, 200}, {420, -80}, {270, -140}, {80, -200}, {-440, -80}, {-520, 0}, {-320, 160}}};
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 3, reach = 60; step < kPath; step += 3, reach += 45) {
        const Vec &from = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
        a.direction = viewDirection(to.x - a.at.x, to.z - a.at.z);
        float handX = 0, handZ = 0;
        if (a.direction >= 0) {
            handX = kHand[static_cast<size_t>(a.direction)][0];
            handZ = kHand[static_cast<size_t>(a.direction)][1];
        }
        const Nearest near = nearest(from.x - handX, from.z - handZ, to.x - handX, to.z - handZ, a.at.x, a.at.z);
        if (!(near.distance < static_cast<float>(reach)) || !(to.y - a.at.y < 300.0f) || f.hit.speed <= 100 || !(near.distance < best)) {
            continue;
        }
        if (!(0.0f <= (near.z - a.at.z) * f.hit.way.z + (near.x - a.at.x) * f.hit.way.x)) continue;
        setState(9, 0);
        a.start = a.at;
        a.goal = {whole(to.x - handX), whole(to.y - 0.0f), whole(to.z - handZ)};
        a.until = step;
        f.hit.flying = false;
        a.sees = 2;
        found = true;
        best = near.distance;
    }
    return found;
}

void Fifth::act() {
    moves();
    // The glove is a picture of its own.
    Figure& a = me();
    a.glove = 0;
    for (int i = 0; i < 8; ++i) {
        if (48 + 4 * i < a.still && a.still < 52 + 4 * i) a.glove = i + 1;
    }
}

void Fifth::moves() {
    static constexpr int kLasts[] = {8, 24, 8, 8, 8, 8, 8, 12, 60}, kPictures[] = {40, 41, 42, 43, 41, 42, 43, 41, 41};
    Figure& a = me();
    switch (a.state) {
        case 1:  // 0x5b7790
            if (a.count == 0) {
                picture(a.direction);
                a.count = f.rand() % 200;
            }
            if (299 < ++a.count) idle();
            break;
        case 2: strolls(); break;
        case 3: {  // 0x5b79d0
            const Frames frames{kLasts, kPictures};
            playOn(frames);
            if (++a.count >= frames.length()) idle();
            break;
        }
        case 4: takes(false); break;
        case 5: takes(true); break;
        case 6:
            picture(45);
            a.busy = 0;
            break;
        case 7:
            picture(47);
            a.busy = 0;
            break;
        case 8: leaps(); break;
        case 9: slides(); break;
        case 10: passes(); break;
        case 11: misses(); break;
        case 12:  // 0x5b7aa0
            faceAll(0, 0);
            walk(15.0f);
            ++a.count;
            a.busy = 0;
            break;
        case 13: runHome(true, 0); break;  // 0x5b7b90
        default: break;
    }
}

void Fifth::strolls() {
    Figure& a = me();
    // The exe compares without a sign: what lies below 0 counts as large.
    const int time = a.clock % 800 - 200;
    const bool first = time >= 0 && time < 400;
    const float x = a.home.x, z = a.home.z;
    if (x == 0.0f) {
        a.goal = {whole(first ? x - 1400.0f : x + 1400.0f), 0, whole(z)};
    } else if (0.0f < x) {
        a.goal = {whole(first ? x + 1400.0f : x - 1400.0f), 0, whole(first ? z - 700.0f : z + 700.0f)};
    } else {
        a.goal = {whole(first ? x - 1400.0f : x + 1400.0f), 0, whole(first ? z - 700.0f : z + 700.0f)};
    }
    faceAll(1, 0);
    walk(7.0f);
    ++a.count;
    if (199 < a.count) a.busy = 0;
}

void Fifth::takes(bool high) {
    Figure& a = me();
    if (a.count == a.until - 50) watchMe(50);
    if (a.count < a.until) {
        if (atGoal()) {
            picture(high ? 47 : 45);
        } else {
            faceAll(0, 0);
            walk(15.0f);
        }
    } else if (high) {
        picture(46);
    }
    if (high && a.count == a.until - 1) {
        const int skill = f.ability[4][4] / 2;
        if (f.rand() % 100 < 25 - skill) {
            setState(11, 0);
            return;
        }
    }
    if (a.count == a.until) {
        hold(true);
        f.sound(15, 255);
        f.say(high ? 41 : 40);
    }
    if (!high && a.until <= a.count) picture(44);
    if (a.count == a.until + 24) {
        setState(10, 0);
        return;
    }
    ++a.count;
}

void Fifth::leaps() {
    Figure& a = me();
    a.stillScale = 100;
    if (a.count == a.until - 50) watchMe(50);
    const int left = a.count - a.until;
    if (left < -34 && (a.at.x != a.goal.x || a.at.z != a.goal.z)) {
        if (a.count == 0) faceAll(0, 0, true);
        walk(15.0f);
    } else {
        a.at.x = a.goal.x;
        a.at.y = a.goal.y;
        a.at.z = a.goal.z;
        const auto rise = [&] {
            const float off = static_cast<float>(left), top = whole(a.goal.y - 400.0f);
            const float height = whole(top - ((off * off) / 576.0f) * top);
            a.at.y = height <= 0.0f ? 0.0f : height;
        };
        if (left < -24) {
            a.at.y = 0;
            a.still = 84;
        } else if (left < 0) {
            rise();
            a.still = 85;
        } else if (left < 23) {
            rise();
            a.still = 86;
        } else {
            a.at.y = 0;
            if (left >= 35) {
                setState(10, 0);
                return;
            }
            a.still = 87;
        }
        a.stillSet = true;
    }
    if (a.count == a.until - 24) f.sound(25, 255);
    if (a.count == a.until) {
        hold(true);
        f.sound(15, 255);
        f.say(43);
    }
    ++a.count;
}

void Fifth::arrive(int count) {
    Figure& a = me();
    const float now = static_cast<float>(count), time = static_cast<float>(std::max(1, a.until));
    const auto part = [&](float from, float to) { return whole(whole(whole(whole(to - from) * now) / time) + from); };
    a.at = {part(a.start.x, a.goal.x), 0, part(a.start.z, a.goal.z)};
}

void Fifth::slides() {
    Figure& a = me();
    if (a.count == a.until - 50) watchMe(50);
    a.direction = viewDirection(whole(a.goal.x - a.start.x), whole(a.goal.z - a.start.z));
    if (a.count < a.until - 10) {
        if (a.count == 0) faceAll(0, 0, true);
        arrive(a.count);
    } else if (a.count < a.until) {
        arrive(a.count);
        picture(a.direction * 4 + 49);
    } else if (a.count < a.until + 15) {
        arrive(a.count);
        picture(a.direction * 4 + 50);
    } else {
        if (a.until + 22 <= a.count) {
            setState(10, 0);
            return;
        }
        picture(a.direction * 4 + 51);
    }
    if (a.count == a.until - 10) {
        f.sound(26, 255);
        f.say(42);
        f.leaveMarks(a);
    }
    if (a.count == a.until) hold(true);
    ++a.count;
}

// The ball jumps out of the glove.
void Fifth::misses() {
    static constexpr int kLasts[] = {120, 10, 40, 8, 12, 8, 16, 8, 12, 8, 16, 8, 12, 8};
    static constexpr int kPictures[] = {46, 88, 89, 90, 91, 90, 89, 90, 91, 90, 89, 90, 91, 90};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    play(frames);
    if (a.count == 0) {
        f.hit.stopped = true;
        const Vec way = f.hit.way;
        f.launch(f.hit.at, {whole(way.x * -1.0f), whole(way.y * -1.0f), whole(way.z * -1.0f)},
                 static_cast<int>(static_cast<float>(f.hit.speed) * 0.100000001f), 0);
        f.sound(15, 255);
    }
    if (a.count == 120) f.say(44);
    if (++a.count == frames.length()) finish();
}

void Fifth::passes() {
    static constexpr int kLasts[] = {8, 16, 6, 48}, kPictures[] = {80, 81, 82, 83};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    picture(kPictures[static_cast<size_t>(std::clamp(a.index, 0, 3))]);
    if (a.count == 23) {
        throwHome({a.at.x + 0.0f, a.at.y + 400.0f, a.at.z + 0.0f}, 500, 300);  // 0x5b8b90
        f.sound(6, 255);
    }
    ++a.count;
    if (frames.end(static_cast<size_t>(a.index)) <= a.count && 3 < ++a.index) {
        idle();
        setState(13, 0);
    }
}

// ----------------------------------------------------------------------------------------------------------- CPTYFA (0x7aacec)

class Sixth : public Player {
public:
    using Player::Player;
    void look() override;   // 0x5b8d40
    void think() override;  // 0x5b8d70
    void act() override;    // 0x5b8f00

private:
    bool ballComes();  // 0x5b8de0
    void plays();      // 0x5b8fb0
    void runs();       // 0x5b91b0
    void isHit();      // 0x5b93a0
};

void Sixth::look() {
    const int role = me().role;
    if ((role == 7 || role == 9 || role == 10) && !ballComes()) me().sees = 0;
}

void Sixth::think() {
    Figure& a = me();
    if (a.role == 9) setState(5, 0);
    if (a.role == 10) setState(6, 0);
    if (a.role == 7) {
        if (!atHome()) {
            setState(9, 0);
        } else if (a.state != 2) {
            setState(1, 0);
        }
    }
}

bool Sixth::ballComes() {
    if (!foretold()) return false;
    Figure& a = me();
    const Vec &from = f.path[35], &to = f.path[38];
    if (!(nearest(from.x, from.z, to.x, to.z, a.at.x, a.at.z).distance < 160.0f) || !(to.y - a.at.y < 600.0f)) return false;
    setState(7, 0);
    f.hit.flying = false;
    a.sees = 2;
    watchMe(50);
    f.caught = 5;
    return true;
}

void Sixth::act() {
    Figure& a = me();
    switch (a.state) {
        case 1:
            picture(1, -100);
            ++a.count;
            a.busy = 0;
            break;
        case 2: plays(); break;
        case 3:  // 0x5b9100
            picture(9, -100);
            ++a.count;
            if (f.caught == 1) {
                if (f.figures[1].state == 3) return;
                setState(1, 0);
            }
            if (f.caught == 3 && f.figures[3].state != 9) setState(1, 0);
            break;
        case 4:
            picture(9, -100);
            ++a.count;
            break;
        case 5:  // 0x5b9160
            if (a.count == 0) {
                a.row = 2;
                a.rowScale = 100;
                a.rowFrom = 0;
                a.still = 0;
                a.rowSet = true;
            }
            ++a.count;
            a.busy = 0;
            break;
        case 6: runs(); break;
        case 7: isHit(); break;
        case 8:  // 0x5b9540
            face(0, 0);
            walk(15.0f);
            ++a.count;
            a.busy = 0;
            break;
        case 9: runHome(false, 0); break;  // 0x5b9630
        default: break;
    }
}

void Sixth::plays() {
    static constexpr int kLookLasts[] = {5, 0}, kLook[] = {13, 6}, kStop[] = {13, 1};
    static constexpr int kSwingLasts[] = {4, 4, 4, 4, 4, 4, 6, 4, 0}, kSwing[] = {6, 7, 8, 6, 7, 8, 6, 9, 6};
    static constexpr int kWaitLasts[] = {12, 0}, kWait[] = {10, 6};
    static constexpr int kCheerLasts[] = {8, 5, 8, 5, 8, 5, 8, 5, 12, 0}, kCheer[] = {11, 12, 11, 12, 11, 12, 11, 12, 11, 6};
    static constexpr int kStretchLasts[] = {8, 6, 20, 5, 5, 0}, kStretch[] = {2, 3, 4, 3, 5, 1};
    static constexpr Frames kScenes[] = {{kLookLasts, kLook}, {kLookLasts, kLook},   {kLookLasts, kStop},      {kSwingLasts, kSwing},
                                         {kWaitLasts, kWait}, {kCheerLasts, kCheer}, {kStretchLasts, kStretch}};
    playScene(kScenes);
}

// To and fro on the path above the field.
void Sixth::runs() {
    static constexpr Vec kFar{11500.0f, 310.0f, 4000.0f}, kNear{7500.0f, 310.0f, 2000.0f};  // 0x1077fb4, 0x1077fc0
    const float z = kNear.z - kFar.z, x = kNear.x - kFar.x;
    const float length = static_cast<float>(std::sqrt(static_cast<double>(z * z + x * x)));
    const int round = static_cast<int>(length / 7.5f) * 2;
    Figure& a = me();
    a.goal = a.clock % round < round / 2 ? kFar : kNear;
    face(0, 0);
    walk(7.0f);
    ++a.count;
}

void Sixth::isHit() {
    static constexpr int kLasts[] = {24, 6, 4, 4, 12, 12, 40, 120}, kPictures[] = {39, 40, 41, 42, 43, 44, 43, 45};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    if (a.count == 0) a.stillScale = 0.0f < f.hit.way.x ? -100 : 100;
    play(frames, a.stillScale);
    if (a.count == 38) {
        f.sound(17, 255);
        f.say(50);
        // 0x5b9760
        const Vec way = f.hit.way;
        f.launch(f.hit.at, {whole(way.x * -1.0f), whole(way.y * -1.0f), whole(way.z * -1.0f)}, 100, 300);
        f.watch(1, 50, false);
        if (a.role == 7) {
            f.players[1]->setState(9, 0);
            f.players[3]->setState(3, 0);
        }
    }
    if (++a.count == frames.length()) finish();
}

// ----------------------------------------------------------------------------------------------------------- CPTYGA (0x7aa604)

class Batter : public Player {
public:
    using Player::Player;
    void think() override { setState(1, 0); }  // 0x5b9880
    void act() override {                      // 0x5b9800
        static constexpr std::array<int, 34> kPictures{0, 0, 0,  1,  1,  2,  3,  3,  4,  4,  5,  5,  6,  6,  6,  7,  7,
                                                       8, 8, 8, 10, 11, 12, 13, 14, 15, 16, 16, 17, 18, 19, 20, 21, 21};
        Figure& a = me();
        if (a.state != 1) return;
        a.at = {f.batter.x * 1.89999998f - 50.0f, f.batter.y, f.batter.z + 20.0f};
        picture(kPictures[static_cast<size_t>(std::clamp(f.batterPicture, 0, 33))]);
    }
};

}  // namespace

std::unique_ptr<Player> makeSecond(Field& field, int number) {
    switch (number) {
        case 4: return std::make_unique<Fifth>(field, number);
        case 5: return std::make_unique<Sixth>(field, number);
        default: return std::make_unique<Batter>(field, number);
    }
}

}  // namespace nyan::luca::practice
