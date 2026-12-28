// The players 7 to 9 of the batting practice: two who play with rackets, or run around the field, and one who runs faster than the
// others. LITBUS_WIN32.exe, classes CPTYHA to CPTYJA; addresses at the functions.

#include <algorithm>
#include <cmath>

#include "litbus_practice_players.hpp"

namespace nyan::luca::practice {

namespace {

float whole(float value) { return static_cast<float>(static_cast<int>(value)); }
float root(float value) { return static_cast<float>(std::sqrt(static_cast<double>(value))); }

// The two around the field: role 4 leads, role 3 is fifty steps behind her.
class Couple : public Player {
public:
    using Player::Player;
    void reset() override {  // 0x5b9890
        Player::reset();
        lumpFront = lumpBack = false;
    }

protected:
    Player& partner() { return *f.players[static_cast<size_t>(15 - number)]; }
    Figure& other() { return partner().me(); }
    int footsteps() const { return (lumpBack ? 64 : 0) + (lumpFront ? 32 : 0); }
    void run(bool always, float pace = 20.0f) {  // 0x5bbf90
        faceAll(0, footsteps(), always);
        walk(pace);
    }
    void circle();                                  // 0x5bc090: to the goal at once, and her picture
    void lead();                                    // 0x5bac20
    void follow();                                  // 0x5bacd0, 0x5bd670
    void isHit(int line);                           // 0x5bade0, 0x5bd780
    bool reachesOnTheWay(int low, int high);        // 0x5ba1f0, 0x5bcd00
    void toPartner(int state);                      // 0x5bc3c0, 0x5be650
    bool comesTo(int before, bool walking, int waiting);  // the steps before she strikes; false when it is time
    // Strikes `strike` steps before the ball is there; the index goes on by one.
    void strikes(const Frames& frames, int strike, bool partnerToo, int sound, int line);

    bool lumpFront = false, lumpBack = false;       // +4e4, +4e5: what the ball did to her
    Vec meet;                                       // +4e8
};

void Couple::circle() {
    Figure& a = me();
    // 0x5aede0, 0x5aee90: along the circle, whatever way she went
    static constexpr std::array<int, 8> kViews{0, 7, 6, 5, 4, 3, 2, 1};
    float angle = 0;
    if (a.role == 4) {
        angle = static_cast<float>(a.clock) * 0.00333333341f + 3.14159274f;
    } else {
        angle = static_cast<float>(a.clock - 50) * 0.00333333341f + 3.14159274f + 6.28318548f;
    }
    const int eighth = static_cast<int>(angle / 0.785398185f + 0.392699093f) % 8;
    a.direction = eighth >= 0 ? kViews[static_cast<size_t>(eighth)] : eighth;
    int scale = 0, from = 0;
    if (a.direction >= 0) {
        scale = 100;
        from = footsteps() + 4 * a.direction;
    }
    const bool anew = a.count == 0;
    if (anew || scale != a.rowScale || from != a.rowFrom) {
        a.row = 0;
        a.rowScale = scale;
        a.rowFrom = from;
        a.still = anew ? 0 : -1;
        a.rowSet = true;
    }
    a.at.x = a.goal.x;
    a.at.y = a.goal.y;
    a.at.z = a.goal.z;
}

void Couple::lead() {
    me().goal = roundTheField(me().clock);
    circle();
    ++me().count;
}

void Couple::follow() {
    Figure& a = me();
    const Vec before = a.at;
    a.goal = roundTheField(a.clock - 50);
    circle();
    const float x = other().at.x - a.at.x, z = other().at.z - a.at.z;
    if (z * z + x * x < 518400.0f) a.at = before;
    ++a.count;
}

void Couple::isHit(int line) {
    Figure& a = me();
    if (a.count == 0) {
        a.goal = a.role == 4 ? roundTheField(a.clock) : other().at;
        run(true, 0.0f);
    }
    if (a.count == a.until) {
        static constexpr std::array<std::array<int, 2>, 8> kLooks{{{0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}, {-1, -1}, {-1, 0}, {-1, 1}}};
        int x = 0, z = 0;
        if (a.direction >= 0) {
            x = kLooks[static_cast<size_t>(a.direction)][0];
            z = kLooks[static_cast<size_t>(a.direction)][1];
        }
        if (static_cast<int>(static_cast<float>(z) * f.hit.way.z + static_cast<float>(x) * f.hit.way.x) < 1) {
            lumpFront = true;
            f.sound(18, 255);
        } else {
            lumpBack = true;
            f.sound(19, 255);
        }
        f.say(line);
        run(true, 0.0f);
        hold(false);
        watchMe(50);
    }
    ++a.count;
    if (a.count == a.until + 90) finish();
    if (a.count == a.until + 119) {
        // They change places.
        const int ahead = a.role == 4 ? 3 : 4;
        a.role = ahead;
        const auto place = [](Figure& who) {
            const Vec at = roundTheField(who.role == 4 ? who.clock : who.clock - 50);
            who.at = at;
        };
        place(a);
        other().role = 7 - ahead;
        place(other());
        partner().idle();
    }
}

// The ball meets the one who runs somewhere on her way within the time of its own.
bool Couple::reachesOnTheWay(int low, int high) {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 6; step <= 96; step += 6) {
        const Vec &from = f.path[static_cast<size_t>(step - 6)], &to = f.path[static_cast<size_t>(step)];
        int reach = 15 * (step - 6) - 150;
        for (int wait = 6; wait < step - 10; wait += 6, reach -= 90) {
            const int clock = a.role == 4 ? a.clock + wait : a.clock - 50 + wait;
            const Vec at = roundTheField(clock), was = roundTheField(clock - 10);
            const float ahead = whole(to.z - at.z) * whole(at.z - was.z) + whole(to.x - at.x) * whole(at.x - was.x);
            if (!((a.role == 4 && 0.0f < ahead) || (a.role == 3 && ahead < 0.0f))) continue;
            const float far = nearest(from.x, from.z, to.x, to.z, at.x, at.z).distance;
            if (!(far < static_cast<float>(reach)) || !(to.y - 0.0f < 600.0f) || !(far < best)) continue;
            nextCount = 0;
            nextWait = wait;
            nextState = 300.0f <= to.y - 0.0f ? high : low;
            found = true;
            a.start = a.at;
            meet = {whole(to.x), 0, whole(to.z)};
            a.until = step - wait;
            f.hit.flying = false;
            a.sees = 2;
            best = far;
        }
    }
    return found;
}

void Couple::toPartner(int state) {
    HitBall& ball = f.hit;
    ball.at.y = 400.0f;
    Figure& to = other();
    const float z = to.at.z - ball.at.z, x = to.at.x - ball.at.x;
    const float far = root(z * z + x * x), time = far / 100.0f;
    f.launch(ball.at, {(x / far) * 1000.0f, 0, (z / far) * 1000.0f}, 1000, static_cast<int>(time * 1.20000005f * 0.5f * 10.0f));
    partner().setState(state, 0);
    f.hit.flying = false;
    to.sees = 2;
    to.until = static_cast<int>(time);
    f.watch(1, 50, false);
}

bool Couple::comesTo(int before, bool walking, int waiting) {
    Figure& a = me();
    if (a.count == a.until - 50) watchMe(50);
    if (a.count >= a.until - before) return false;
    if (!walking || atGoal()) {
        if (waiting != 0) {
            picture(waiting);
        } else {
            picture(a.spare < 4 ? 149 : a.spare < 8 ? 153 : 154);
            ++a.spare;
        }
    } else {
        run(a.count == 0);
    }
    ++a.count;
    return true;
}

void Couple::strikes(const Frames& frames, int strike, bool partnerToo, int sound, int line) {
    Figure& a = me();
    const int since = strike - a.until, last = static_cast<int>(frames.lasts.size()) - 1;
    picture(frames.pictures[static_cast<size_t>(std::clamp(a.index, 0, last))]);
    if (a.count + since == strike) {
        if (partnerToo) {
            toPartner(number == 7 ? 5 : 4);
        } else {
            hitHome(700, 300);
        }
        f.sound(sound, 255);
        f.say(line);
    }
    ++a.count;
    if (frames.end(static_cast<size_t>(std::clamp(a.index, 0, last))) <= a.count + since && last < ++a.index) idle();
}

constexpr int kRacket[] = {129, 130, 131, 132, 133, 134, 135, 136, 137, 138};
constexpr int kNever = 99999999;

// ----------------------------------------------------------------------------------------------------------- CPTYHA (0x7aacc4)

class Eighth : public Couple {
public:
    using Couple::Couple;
    void look() override;   // 0x5b98d0
    void think() override;  // 0x5b9940
    void act() override;    // 0x5ba9c0

private:
    bool reachesStanding();  // 0x5b99a0
    bool reachesAlone();     // 0x5b9d50
    bool comesNear();        // 0x5ba940
    void lesson();           // 0x5bb410
    void misses();           // 0x5bbd50
};

void Eighth::look() {
    Figure& a = me();
    const bool both = other().present && (other().role == 4 || other().role == 3);
    bool seen = true;
    if (a.role == 4 || a.role == 3) {
        seen = both ? reachesOnTheWay(9, 8) : reachesAlone();
    } else if (a.role == 11) {
        seen = comesNear();
    } else if (a.role == 0) {
        seen = reachesStanding();
    }
    if (!seen) a.sees = 0;
}

void Eighth::think() {
    switch (me().role) {
        case 4: setState(2, 0); break;
        case 3: setState(3, 0); break;
        case 0: setState(atHome() ? 1 : 13, 0); break;
        case 11: setState(1, 0); break;
        default: break;
    }
}

bool Eighth::reachesStanding() {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 40, reach = 20; reach < 1220; step += 3, reach += 60) {
        const Vec& to = f.path[static_cast<size_t>(step)];
        const float far = distance(step);
        if (!(far < static_cast<float>(reach)) || !(to.y - a.at.y < 300.0f)) continue;
        if (static_cast<int>(f.groundAt(static_cast<int>(to.x), static_cast<int>(to.z))) != 0 || !(far < best)) continue;
        setState(f.lesson == 3 ? 11 : 5, 0);
        a.goal = {whole(to.x), 0, whole(to.z)};
        a.until = step;
        f.hit.flying = false;
        a.sees = 2;
        best = far;
        found = true;
    }
    return found;
}

bool Eighth::reachesAlone() {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 24, reach = -500; step < kPath; step += 3, reach += 60) {
        const Vec& to = f.path[static_cast<size_t>(step)];
        const float far = distance(step), height = to.y - a.at.y;
        const auto take = [&](int state) {
            if (static_cast<int>(f.groundAt(static_cast<int>(to.x), static_cast<int>(to.z))) != 0 || !(far < best)) return;
            setState(state, 0);
            a.goal = {whole(to.x), 0, whole(to.z)};
            a.until = step;
            f.hit.flying = false;
            a.sees = 2;
            best = far;
            found = true;
        };
        if (far < static_cast<float>(reach + 520) && 300.0f <= height && height < 600.0f) take(6);
        if (far < static_cast<float>(reach) && height < 300.0f && 49 < step) take(7);
    }
    return found;
}

// The exe takes the ball's x for its z here.
bool Eighth::comesNear() {
    Figure& a = me();
    const float z = a.at.z - f.hit.at.x, x = a.at.x - f.hit.at.x;
    if (!(z * z + x * x < 57600.0f) || !(f.hit.at.y - a.at.y < 600.0f)) return false;
    setState(10, 0);
    f.hit.flying = false;
    a.sees = 2;
    return true;
}

void Eighth::act() {
    static constexpr int kStandLasts[] = {10, 40, 8, 3, 3, 3, 3, 3, 6, 40}, kShotLasts[] = {10, 13, 8, 3, 3, 3, 3, 3, 6, 99};
    static constexpr int kHighLasts[] = {8, 16, 6, 60}, kHighToLasts[] = {4, 6, 6, kNever}, kHigh[] = {149, 150, 151, 152};
    static constexpr int kLowLasts[] = {6, 6, 6, 12, 24, 10}, kLowToLasts[] = {6, 6, 6, 12, 24, kNever}, kLow[] = {153, 155, 156, 154, 153, 149};
    Figure& a = me();
    switch (a.state) {
        case 1: {
            const Frames frames{kStandLasts, kRacket};
            play(frames);
            if (++a.count == frames.length()) idle();
            break;
        }
        case 2: lead(); break;
        case 3: follow(); break;
        case 4: isHit(72); break;
        case 5: {  // 0x5bb200
            if (comesTo(40, true, 129)) break;
            const Frames frames{kShotLasts, kRacket};
            const int since = 40 - a.until;
            size_t index = 0;
            while (index < 9 && frames.end(index) <= a.count + since) ++index;
            a.index = static_cast<int>(index);
            picture(kRacket[index]);
            if (a.count + since == 40) {
                hitHome(700, 300);
                f.sound(13, 255);
                f.say(70);
            }
            if (++a.count == frames.length()) idle();
            break;
        }
        case 6:  // 0x5bb610
            if (!comesTo(24, true, 149)) strikes({kHighLasts, kHigh}, 24, false, 35, 73);
            break;
        case 7:  // 0x5bb7b0
            if (!comesTo(6, true, 0)) strikes({kLowLasts, kLow}, 6, false, 35, 73);
            break;
        case 8:  // 0x5bb990
            if (a.count == 0) a.goal = meet;
            if (!comesTo(10, true, 149)) strikes({kHighToLasts, kHigh}, 10, true, 35, 73);
            break;
        case 9:  // 0x5bbb50
            if (a.count == 0) a.goal = meet;
            if (!comesTo(6, true, 0)) strikes({kLowToLasts, kLow}, 6, true, 35, 73);
            break;
        case 10: misses(); break;
        case 11: lesson(); break;
        case 12:
            run(a.count == 0);
            ++a.count;
            a.busy = 0;
            break;
        case 13:
            a.goal = a.home;
            run(a.count == 0);
            ++a.count;
            if (atHome()) idle();
            break;
        default: break;
    }
}

// She shows how it is done.
void Eighth::lesson() {
    static constexpr int kLasts[] = {10, 13, 8, 3, 3, 3, 3, 3, 6, 9999};
    if (comesTo(40, false, 139)) return;
    const Frames frames{kLasts, kRacket};
    Figure& a = me();
    const int count = a.count + 40 - a.until;
    size_t index = 0;
    while (index < 9 && frames.end(index) <= count) ++index;
    a.index = static_cast<int>(index);
    picture(kRacket[index] + 10);
    if (count == frames.end(5)) {
        // 0x5bc1a0: a hundred degrees to the side
        const float x = static_cast<float>(std::cos(1.7453292608261108)) * 1000.0f;
        const float z = static_cast<float>(std::sin(1.7453292608261108)) * 1000.0f;
        f.launch(f.hit.at, {x, 0, z}, 700, 700);
        f.watch(1, 50, false);
        f.sound(13, 255);
        f.say(70);
    }
    if (count == frames.end(8) + 60) f.say(68);
    if (a.count == frames.end(8) + 180) {
        f.notice = 123;
        f.noticeCount = 0;
    }
    ++a.count;
}

void Eighth::misses() {
    static constexpr int kLasts[] = {10, 6, 24, 8, 8, 8, kNever}, kPictures[] = {157, 158, 159, 160, 161, 162, 161};
    Figure& a = me();
    play({kLasts, kPictures});
    if (a.count == 0) {
        f.sound(16, 255);
        f.say(71);
        bounceBack();
        watchMe(50);
    } else if (a.count == 80) {
        f.say(67);
    } else if (a.count == 120) {
        f.notice = 123;
        f.noticeCount = 0;
    }
    ++a.count;
}

// ----------------------------------------------------------------------------------------------------------- CPTYIA (0x7aac9c)

class Ninth : public Couple {
public:
    using Couple::Couple;
    void look() override {  // 0x5bc510
        const int role = me().role;
        if (role == 4 || role == 3) {
            if (!reachesOnTheWay(8, 8)) me().sees = 0;
        } else if (role == 0 && !reachesStanding()) {
            me().sees = 0;
        }
    }
    void think() override {  // 0x5bc550
        const int role = me().role;
        setState(role == 4 ? 3 : role == 3 ? 4 : f.flag92 ? 2 : atHome() ? 1 : 12, 0);
    }
    void act() override;  // 0x5bd440

private:
    bool reachesStanding();  // 0x5bc5d0
    void catches();          // 0x5be110
    void hits();             // 0x5be2f0
};

bool Ninth::reachesStanding() {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    const auto take = [&](int state, Vec goal, int step, float far) {
        setState(state, 0);
        a.goal = goal;
        a.until = step;
        f.hit.flying = false;
        a.sees = 2;
        best = far;
        found = true;
    };
    if (f.flag92) {
        for (int step = 40; step < kPath; step += 3) {
            const float far = distance(step);
            if (!(far < best) || !(far < 240.0f) || !(f.path[static_cast<size_t>(step)].y - a.at.y < 400.0f)) continue;
            take(7, {whole(a.at.x), 0, whole(a.at.z)}, step, far);
        }
        return found;
    }
    for (int step = 42, reach = 300; reach < 1460; step += 3, reach += 60) {
        const Vec &from = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
        const float far = nearest(from.x - 300.0f, from.z + 200.0f, to.x - 300.0f, to.z + 200.0f, a.at.x, a.at.z).distance;
        if (!(far < static_cast<float>(reach)) || !(to.y - a.at.y < 300.0f)) continue;
        if (static_cast<int>(f.groundAt(static_cast<int>(to.x), static_cast<int>(to.z))) != 0 || !(far < best)) continue;
        take(6, {whole(whole(to.x) - 300.0f), 0, whole(whole(to.z) + 200.0f)}, step, far);
    }
    return found;
}

void Ninth::act() {
    static constexpr int kStandLasts[] = {48, 8, 8, 8, 12, 12, 12, 12, 16, 16, 16, 16};
    static constexpr int kStand[] = {139, 140, 141, 140, 139, 140, 141, 140, 139, 140, 141, 140};
    static constexpr int kSit[] = {172, 173, 174, 173, 172, 173, 174, 173, 172, 173, 174, 173};
    static constexpr int kShotLasts[] = {20, 12, 6, 2, 2, 2, 2, 2, 6, 40}, kToLasts[] = {8, 2, 2, 2, 2, 2, 6, kNever};
    static constexpr int kSitShot[] = {162, 163, 164, 165, 166, 167, 168, 169, 170, 171}, kTo[] = {131, 132, 133, 134, 135, 136, 137, 138};
    Figure& a = me();
    const auto stand = [&](const Frames& frames) {
        if (a.count == 0) a.count = f.rand() % 36;
        playOn(frames);
        if (++a.count >= frames.length()) idle();
    };
    switch (a.state) {
        case 1: stand({kStandLasts, kStand}); break;
        case 2: stand({kStandLasts, kSit}); break;
        case 3: lead(); break;
        case 4: follow(); break;
        case 5: isHit(81); break;
        case 6:  // 0x5bdbb0
            if (!comesTo(42, true, 129)) strikes({kShotLasts, kRacket}, 42, false, 13, 80);
            break;
        case 7:  // 0x5bdd90
            if (!comesTo(40, false, 162)) strikes({kShotLasts, kSitShot}, 40, false, 13, 80);
            break;
        case 8:  // 0x5bdf20
            if (a.count == 0) a.goal = meet;
            if (!comesTo(10, true, 129)) strikes({kToLasts, kTo}, 10, true, 13, 80);
            break;
        case 9: catches(); break;
        case 10: hits(); break;
        case 11:
            run(a.count == 0);
            ++a.count;
            a.busy = 0;
            break;
        case 12:
            a.goal = a.home;
            run(a.count == 0);
            ++a.count;
            if (atHome()) idle();
            break;
        default: break;
    }
}

// The last player throws to her.
void Ninth::catches() {
    static constexpr int kPictures[4][5] = {
        {150, 149, 148, 149, 150}, {32, 143, 142, 143, 32}, {28, 145, 144, 145, 28}, {24, 147, 146, 147, 24}};  // 0x7c0560 ...
    Figure& a = me();
    if (a.count == 0) {
        const Figure& from = f.figures[9];
        const int view = viewDirection(whole(from.at.x - a.at.x), whole(from.at.z - a.at.z));
        a.direction = view >= 5 ? 8 - view : 0;
    }
    const int part = a.count < a.until ? (a.count < 8 ? 0 : a.count < 16 ? 1 : 2) : a.count < a.until + 8 ? 3 : 4;
    picture(kPictures[a.direction][part]);
    if (a.count == a.until) {
        hold(false);
        f.sound(15, 255);
        f.say(82);
    }
    if (a.until <= a.count) {
        setState(10, 0);
        return;
    }
    ++a.count;
}

// She throws the ball up, and hits it home.
void Ninth::hits() {
    static constexpr int kLasts[] = {0, 8, 8, 8, 0, 6, 0, 0, 8, 8, 8, 30, 8};
    static constexpr int kPictures[] = {151, 152, 153, 154, 153, 155, 156, 157, 158, 159, 160, 161, 32};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    play(frames);
    if (a.count == frames.end(0)) {
        f.launch({whole(a.at.x - 240.0f), whole(a.at.y + 400.0f), whole(a.at.z - 1.0f)}, {0, 1.0f, 0}, 0, 130);
    }
    if (a.count == frames.end(5)) {
        hold(false);
        a.start = f.hit.at;
    }
    if (a.count == frames.end(9)) {
        const float x = whole(whole(0.0f - a.start.x)), z = whole(2100.0f - a.start.z);
        const float length = root(x * x + 0.0f + z * z);
        Vec way;
        if (length != 0.0f) way = {whole((x * 1000.0f) / length), 0, whole((z * 1000.0f) / length)};
        f.launch(a.start, way, 700, 300);
        f.watch(1, 50, false);
        f.sound(6, 255);
    }
    if (++a.count >= frames.length()) idle();
}

// ----------------------------------------------------------------------------------------------------------- CPTYJA (0x7aac74)

class Tenth : public Player {
public:
    using Player::Player;
    void think() override;  // 0x5be910
    void act() override;    // 0x5be7a0

private:
    bool catches();   // 0x5bea70
    bool dives();     // 0x5bf4c0
    void moves();
    void takes(int waiting, int caught, int after);  // 0x5bff10, 0x5c00c0, 0x5c0270, 0x5c0430
    void passes();    // 0x5c05f0
    void throws();    // 0x5c1900
    Player& last() { return *f.players[8]; }
    bool lastThere() { return f.figures[8].present && f.figures[8].role == 0 && !f.flag92; }
};

void Tenth::think() {
    if (me().sees == 0) {
        if (!atHome()) {
            setState(4, 0);
        } else {
            setState(f.rand() % 2 != 0 ? 2 : 1, 0);
        }
    } else if (me().sees == 1 && !catches() && !dives()) {
        aimAtBall();
        setState(3, 0);
    }
}

// With the hand on the side the ball comes by, low ones only.
bool Tenth::catches() {
    Figure& a = me();
    const HitBall& ball = f.hit;
    int side = 0;
    if (ball.way.x == 0.0f) {
        if (a.at.x != 0.0f) side = 0.0f < a.at.x ? 1 : -1;
    } else {
        const float line = (a.at.x - ball.from.x) * (ball.way.z / ball.way.x) + ball.from.z;
        if (a.at.z != line) side = (0.0f < ball.way.x) == (a.at.z <= line) ? 1 : -1;
    }
    if (!foretold()) return false;
    float best = 1e8f;
    bool found = false;
    for (int step = 3, reach = 80; step < kPath; step += 3, reach += 60) {
        const Vec &from = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
        const float height = to.y - a.at.y;
        const auto take = [&](int state, float shift, float far) {
            setState(state, 0);
            a.goal = {whole(whole(to.x) + shift), 0, whole(to.z)};
            a.until = step;
            f.hit.flying = false;
            a.sees = 2;
            best = far;
            found = true;
        };
        const auto away = [&](float shift) { return nearest(from.x + shift, from.z, to.x + shift, to.z, a.at.x, a.at.z).distance; };
        const float near = static_cast<float>(reach);
        float far = away(0.0f);
        if (far < near && height < 600.0f && far < best) take(300.0f <= height ? 6 : 5, 0.0f, far);
        far = away(-230.0f);
        if (side == -1 && far < near && height < 150.0f && far < best) take(7, -230.0f, far);
        far = away(230.0f);
        if (side == 1 && far < near && height < 150.0f && far < best) take(8, 230.0f, far);
    }
    return found;
}

bool Tenth::dives() {
    static constexpr std::array<std::array<float, 2>, 8> kHand{
        {{0, 320}, {320, 160}, {520, 0}, {440, -80}, {80, -200}, {-270, -140}, {-420, -80}, {-360, 200}}};
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 3, reach = 120; step < kPath; step += 3, reach += 90) {
        const Vec &from = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
        a.direction = viewDirection(to.x - a.at.x, to.z - a.at.z);
        float handX = 0, handZ = 0;
        if (a.direction >= 0) {
            handX = kHand[static_cast<size_t>(a.direction)][0];
            handZ = kHand[static_cast<size_t>(a.direction)][1];
        }
        const Nearest near = nearest(from.x - handX, from.z - handZ, to.x - handX, to.z - handZ, a.at.x, a.at.z);
        if (!(near.distance < static_cast<float>(reach)) || !(to.y - a.at.y < 100.0f) || f.hit.speed <= 100) continue;
        if (static_cast<int>(f.groundAt(static_cast<int>(to.x), static_cast<int>(to.z))) != 0 || !(near.distance < best)) continue;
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

void Tenth::act() {
    moves();
    Figure& a = me();
    a.glove = 0;
    for (int i = 0; i < 8; ++i) {
        if (84 + 4 * i < a.still && a.still < 88 + 4 * i) a.glove = i + 1;
    }
}

void Tenth::moves() {
    static constexpr int kLasts[] = {8, 8, 12, 6, 16, 6, 12, 6, 40}, kPictures[] = {1, 2, 3, 2, 1, 2, 3, 2, 1};
    Figure& a = me();
    switch (a.state) {
        case 1:  // 0x5bfba0
            if (a.count == 0) a.count = f.rand() % 200;
            picture(0);
            if (299 < ++a.count) idle();
            break;
        case 2: {  // 0x5bfc00
            const Frames frames{kLasts, kPictures};
            play(frames);
            if (++a.count == frames.length()) idle();
            break;
        }
        case 3:  // 0x5bfcf0
            faceAll(0, 0);
            walk(20.0f);
            ++a.count;
            a.busy = 0;
            break;
        case 4:  // 0x5bfde0
            a.goal = a.home;
            faceAll(0, 0);
            walk(20.0f);
            ++a.count;
            if (atHome()) setState(2, 0);
            break;
        case 5: takes(69, 68, 68); break;
        case 6: takes(71, 70, 70); break;
        case 7: takes(73, 74, 75); break;
        case 8: takes(81, 82, 83); break;
        case 9: leapAcross(true); break;
        case 10: leapAcross(false); break;
        case 11: passes(); break;
        default: break;
    }
}

void Tenth::takes(int waiting, int caught, int after) {
    Figure& a = me();
    if (a.count < a.until && !atGoal()) {
        faceAll(0, 0);
        walk(20.0f);
    } else {
        picture(a.count < a.until ? waiting : a.count < a.until + 24 ? caught : after);
    }
    if (a.count == a.until) {
        hold(false);
        f.sound(15, 255);
        f.say(90);
    }
    if (++a.count == a.until + 10) setState(11, 0);
}

void Tenth::passes() {
    static constexpr int kLasts[] = {8, 16, 6, 48, 8}, kPictures[] = {36, 37, 38, 39, 36};
    const Frames frames{kLasts, kPictures};
    Figure& a = me();
    const float x = lastThere() ? f.figures[8].at.x : 0.0f, z = lastThere() ? f.figures[8].at.z : 2100.0f;
    a.direction = viewDirection(x - a.at.x, z - a.at.z);
    size_t index = 0;
    while (index < 4 && frames.end(index) <= a.count) ++index;
    a.index = static_cast<int>(index);
    picture(kPictures[index] + a.direction * 4);
    if (a.count == 24) {
        throws();
        f.sound(6, 255);
    }
    if (++a.count == frames.length()) idle();
}

void Tenth::throws() {
    Figure& a = me();
    if (!lastThere()) {
        throwHome({a.at.x + 0.0f, a.at.y + 200.0f, a.at.z + 0.0f}, 500, 300);
        return;
    }
    Figure& to = f.figures[8];
    const Vec from{whole(a.at.x + 0.0f), whole(a.at.y + 200.0f), whole(a.at.z + 0.0f)};
    const float offX = to.at.x - from.x, offZ = to.at.z - from.z;
    const float time = (root(offZ * offZ + offX * offX) - 240.0f) / 160.0f;
    const float x = whole(offX), z = whole(offZ), length = root(x * x + 0.0f + z * z);  // 0x594960
    Vec way;
    if (length != 0.0f) way = {whole((x * 1000.0f) / length), 0, whole((z * 1000.0f) / length)};
    f.launch(from, way, 1600, static_cast<int>(time * 1.20000005f * 0.5f * 10.0f));
    f.watch(1, 50, false);
    last().setState(9, 0);
    f.hit.flying = false;
    to.sees = 2;
    to.until = static_cast<int>(time);
}

}  // namespace

std::unique_ptr<Player> makeThird(Field& field, int number) {
    switch (number) {
        case 7: return std::make_unique<Eighth>(field, number);
        case 8: return std::make_unique<Ninth>(field, number);
        default: return std::make_unique<Tenth>(field, number);
    }
}

}  // namespace nyan::luca::practice
