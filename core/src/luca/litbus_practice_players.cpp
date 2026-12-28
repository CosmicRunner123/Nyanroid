// What all players of the batting practice have in common. LITBUS_WIN32.exe, class CPTFLDER (vtable 0x7aaed8).

#include <algorithm>
#include <cmath>

#include "litbus_practice_players.hpp"

namespace nyan::luca::practice {

namespace {

float root(float value) { return static_cast<float>(std::sqrt(static_cast<double>(value))); }
float whole(float value) { return static_cast<float>(static_cast<int>(value)); }

}  // namespace

Crossing crossing(const Vec& from, const Vec& to, float x1, float z1, float x2, float z2) {
    float ball = 0, line = 0;
    if (from.x != to.x) ball = (to.z - from.z) / (to.x - from.x);
    if (x1 != x2) line = (z2 - z1) / (x2 - x1);
    Crossing met;
    if (from.x == to.x) {
        if (x1 == x2) return met;
        met.x = from.x;
        met.z = (from.x - x1) * line + z1;
    } else if (x1 == x2) {
        met.x = x1;
        met.z = (x1 - from.x) * ball + from.z;
    } else {
        if (ball == line) return met;
        met.x = (((ball * from.x - from.z) - line * x1) + z1) / (ball - line);
        met.z = (met.x - from.x) * ball + from.z;
    }
    const auto within = [](float value, float one, float other) { return (one <= value && value <= other) || (other <= value && value <= one); };
    met.found = within(met.x, from.x, to.x) && within(met.z, from.z, to.z) && within(met.x, x1, x2) && within(met.z, z1, z2);
    return met;
}

Vec roundTheField(int clock) {
    const float angle = static_cast<float>(clock) * 0.00333333341f + 3.14159274f;
    const float x = static_cast<float>(std::cos(static_cast<double>(angle))), z = static_cast<float>(std::sin(static_cast<double>(angle)));
    return {x * 4500.0f, 0, z * 4500.0f + 5000.0f};
}

std::unique_ptr<Player> makePlayer(Field& field, int number) {
    if (number < 4) return makeFirst(field, number);
    if (number < 7) return makeSecond(field, number);
    if (number < 10) return makeThird(field, number);
    return makeOthers(field, number);
}

Figure& Player::me() { return f.figures[static_cast<size_t>(number)]; }

void Player::reset() {
    nextState = nextWait = nextCount = 0;
    ending = false;
    endWait = endCount = 0;
    scene = 0;
}

// 0x5ae710
void Player::step() {
    Figure& a = me();
    const int saw = a.sees;
    if (saw != 2) {
        if (f.ballState == 2 && f.hit.flying) {
            look();
        } else {
            a.sees = 0;
        }
    }
    // Who is busy thinks again only when the ball comes into sight or leaves it.
    if (a.busy == 0 || (saw == 0 && a.sees == 1) || (saw == 1 && a.sees == 0)) think();
    act();
    for (size_t i = trail.size() - 1; i > 0; --i) trail[i] = trail[i - 1];
    trail[0] = a.at;
    if (nextState != 0 && ++nextCount >= nextWait) {
        setState(nextState, 0);
        nextState = nextWait = nextCount = 0;
    }
    if (ending && ++endCount >= endWait) {
        a.sees = 0;
        f.ballState = 0;
        f.phase = 3;
        f.watchAnybody();
        idle();
        ending = false;
        endWait = endCount = 0;
    }
    ++a.clock;
}

// 0x5ae9c0
void Player::idle() {
    Figure& a = me();
    a.state = a.busy = a.sees = a.index = a.count = a.spare = a.mark = 0;
    a.markSet = true;
}

// 0x5aea20
void Player::setState(int state, int count) {
    Figure& a = me();
    if (a.state == state) return;
    a.state = state;
    a.busy = 1;
    a.index = 0;
    a.count = count;
    a.spare = 0;
}

// 0x5ae840: those in the field see the ball when it comes down on their side, the others when it flies away from them within
// thirty degrees; nobody sees one on the bank.
void Player::look() {
    Figure& a = me();
    const HitBall& ball = f.hit;
    a.sees = 0;
    if (ball.from.x == ball.at.x && ball.from.y == ball.at.y && ball.from.z == ball.at.z) return;
    if (a.post < 6) {
        const float half = ball.landing.x * 0.5f;
        if (ball.landing.x < 0.0f ? half + 8000.0f < ball.landing.z : 8000.0f - half < ball.landing.z) return;
    }
    if (static_cast<int>(f.groundAt(static_cast<int>(ball.at.x), static_cast<int>(ball.at.z))) != 0) return;
    const auto angle = [](float x, float z) { return static_cast<float>(std::atan2(static_cast<double>(x), static_cast<double>(z))); };
    const float off = angle(ball.at.x - ball.from.x, ball.at.z - ball.from.z) - angle(a.home.x - ball.from.x, a.home.z - ball.from.z);
    if (off < 0.523598790f || 5.75958681f < off) a.sees = 1;
}

int Player::Frames::end(size_t index) const {
    int sum = 0;
    for (size_t i = 0; i <= index && i < lasts.size(); ++i) sum += lasts[i];
    return sum;
}

void Player::picture(int still, int scale) {
    Figure& a = me();
    a.still = still;
    a.stillScale = scale;
    a.stillSet = true;
}

void Player::play(const Frames& frames, int scale) {
    Figure& a = me();
    size_t index = 0;
    while (index + 1 < frames.lasts.size() && frames.end(index) <= a.count) ++index;
    a.index = static_cast<int>(index);
    picture(frames.pictures[index], scale);
}

void Player::playOn(const Frames& frames) {
    Figure& a = me();
    if (static_cast<size_t>(a.index) < frames.lasts.size() && frames.end(static_cast<size_t>(a.index)) <= a.count) ++a.index;
    const auto last = static_cast<int>(frames.pictures.size()) - 1;
    picture(frames.pictures[static_cast<size_t>(a.index < last ? a.index : last)]);
}

void Player::playView(const Frames& frames) {
    Figure& a = me();
    size_t index = 0;
    while (index + 1 < frames.lasts.size() && frames.end(index) <= a.count) ++index;
    a.index = static_cast<int>(index);
    a.direction = viewDirection(a.goal.x - a.at.x, a.goal.z - a.at.z);
    if (a.direction < 0) return;
    const bool mirrored = a.direction < 4;
    picture(frames.pictures[index] + 4 * (mirrored ? a.direction : 8 - a.direction), mirrored ? -100 : 100);
}

// 0x5aea60, 0x5aebb0: `row` is always 0; an animation starts anew when the direction changes.
void Player::face(int row, int from, bool always) {
    Figure& a = me();
    int direction = viewDirection(a.goal.x - a.at.x, a.goal.z - a.at.z);
    if (direction == -1) direction = a.direction == -1 ? 5 : a.direction;
    a.direction = direction;
    const bool mirrored = direction < 4;
    const int scale = mirrored ? -100 : 100, first = from + 4 * (mirrored ? direction : 8 - direction);
    const bool anew = always || a.count == 0;
    if (!anew && scale == a.rowScale && first == a.rowFrom) return;
    a.row = row;
    a.rowScale = scale;
    a.rowFrom = first;
    a.still = anew ? 0 : -1;
    a.rowSet = true;
}

void Player::faceAll(int row, int from, bool always) {
    Figure& a = me();
    int direction = viewDirection(a.goal.x - a.at.x, a.goal.z - a.at.z);
    if (direction == -1) direction = a.direction == -1 ? 5 : a.direction;
    a.direction = direction;
    const int first = from + 4 * direction;
    const bool anew = always || a.count == 0;
    if (!anew && a.rowScale == 100 && first == a.rowFrom) return;
    a.row = row;
    a.rowScale = 100;
    a.rowFrom = first;
    a.still = anew ? 0 : -1;
    a.rowSet = true;
}

void Player::walk(float speed) {
    Figure& a = me();
    const float z = a.goal.z - a.at.z, x = a.goal.x - a.at.x;
    const float way = root(x * x + 0.0f + z * z);
    if (way < speed) {
        a.at.x = a.goal.x;
        a.at.z = a.goal.z;
    } else {
        a.at.x = (x / way) * speed + a.at.x;
        a.at.z = (z / way) * speed + a.at.z;
    }
}

void Player::mark(int kind) {
    me().mark = kind;
    me().markSet = true;
}

void Player::finish() {
    ending = true;
    endWait = 30;
    endCount = 0;
    f.request = 7;
}

void Player::hold(bool stopped) {
    f.hit.seen = false;
    f.hit.speed = 0;
    if (stopped) f.hit.stopped = true;
}

void Player::watchMe(int frames, bool force) { f.watch(number + 10, frames, force); }

bool Player::atHome() {
    const Figure& a = me();
    return a.at.x == a.home.x && a.at.y == a.home.y && a.at.z == a.home.z;
}

bool Player::atGoal() {
    const Figure& a = me();
    return a.at.x == a.goal.x && a.at.y == a.goal.y && a.at.z == a.goal.z;
}

bool Player::foretold() {
    const Vec& first = f.path[0];
    return first.x != 0.0f || first.y != 0.0f || first.z != 0.0f;
}

float Player::distance(int step) {
    const Vec &from = f.path[static_cast<size_t>(step - 3)], &to = f.path[static_cast<size_t>(step)];
    return nearest(from.x, from.z, to.x, to.z, me().at.x, me().at.z).distance;
}

// The end of 0x5b0e80, which most of them have.
void Player::aimAtBall() {
    Figure& a = me();
    const Vec &from = f.path.front(), &to = f.path.back(), &landing = f.hit.landing;
    const Nearest near = nearest(from.x, from.z, to.x, to.z, a.at.x, a.at.z);
    const bool down = near.z < landing.z;
    a.goal = {static_cast<float>(static_cast<int>(down ? landing.x : near.x)), 0,
              static_cast<float>(static_cast<int>(down ? landing.z : near.z))};
}

void Player::playScene(std::span<const Frames, 7> scenes) {
    if (scene == 99) return;
    Figure& a = me();
    if (scene >= 0 && scene < 7) {
        play(scenes[static_cast<size_t>(scene)], a.stillScale);
    } else {
        a.index = 0;
    }
    ++a.count;
}

bool Player::runToCatch(int low, int high) {
    if (!foretold()) return false;
    Figure& a = me();
    float best = 1e8f;
    bool found = false;
    for (int step = 3, reach = 60; step < kPath; step += 3, reach += 45) {
        const float far = distance(step);
        const Vec& to = f.path[static_cast<size_t>(step)];
        const float height = to.y - a.at.y;
        if (!(far < best) || !(far < static_cast<float>(reach)) || 600.0f <= height) continue;
        setState(height < 300.0f ? low : high, 0);
        a.goal = {static_cast<float>(static_cast<int>(to.x)), 0, static_cast<float>(static_cast<int>(to.z))};
        a.until = step;
        f.hit.flying = false;
        a.sees = 2;
        best = far;
        found = true;
    }
    return found;
}

bool Player::ballComesBy(int state, int whose) {
    Figure& a = me();
    for (int step = 0; step < kPath; step += 3) {
        const Vec& to = f.path[static_cast<size_t>(step)];
        const float z = a.at.z - to.z, x = a.at.x - to.x;
        if (25600.0f <= z * z + x * x || 600.0f <= to.y - a.at.y) continue;
        nextState = state;
        nextWait = step;
        nextCount = 0;
        f.hit.flying = false;
        a.sees = 2;
        f.caught = whose;
        return true;
    }
    return false;
}

void Player::pace(int from) {
    Figure& a = me();
    const auto whole = [](float value) { return static_cast<float>(static_cast<int>(value)); };
    const float side = 0.0f < a.home.x ? 700.0f : a.home.x < 0.0f ? -700.0f : 0.0f;
    const Vec one{whole(a.home.x - 1400.0f), whole(a.home.y + 0.0f), whole(a.home.z + side)};
    const Vec other{whole(a.home.x + 1400.0f), whole(a.home.y + 0.0f), whole(a.home.z - side)};
    const auto same = [](const Vec& left, const Vec& right) { return left.x == right.x && left.y == right.y && left.z == right.z; };
    if (!same(a.goal, one) && !same(a.goal, other)) a.goal = one;
    if (same(a.at, a.goal)) a.goal = same(a.goal, one) ? other : one;
    faceAll(0, from);
    walk(15.0f);
    ++a.count;
    if (199 < a.count) a.busy = 0;
}

void Player::catchRunning(int from, int waiting, int caught, int line, int next, bool stopped) {
    Figure& a = me();
    if (a.count == a.until - 50) watchMe(50);
    if (a.count < a.until) {
        if (atGoal()) {
            picture(waiting);
        } else {
            faceAll(0, from);
            walk(15.0f);
        }
    }
    if (a.count == a.until) {
        hold(stopped);
        f.sound(15, 255);
        f.say(line);
    }
    if (a.until <= a.count) picture(caught);
    if (a.count == a.until + 48) {
        setState(next, 0);
        return;
    }
    ++a.count;
}

void Player::throwHome(Vec from, int speed, int climb) {
    const auto whole = [](float value) { return static_cast<float>(static_cast<int>(value)); };
    const Vec start{whole(from.x), whole(from.y), whole(from.z)};
    const float x = whole(0.0f - start.x), z = whole(2100.0f - start.z);  // 0x84d114
    const float length = root(x * x + 0.0f + z * z);
    Vec way;
    if (length != 0.0f) way = {whole((x * 1000.0f) / length), 0, whole((z * 1000.0f) / length)};
    f.launch(start, way, speed, climb);
    f.watch(1, 50, false);
}

void Player::hitHome(int speed, int climb) {
    const Vec& from = f.hit.at;
    const float x = whole(whole(0.0f - from.x)), z = whole(2100.0f - from.z);
    const float length = root(x * x + 0.0f + z * z);
    Vec way;
    if (length != 0.0f) way = {whole((x * 1000.0f) / length), 0, whole((z * 1000.0f) / length)};
    f.launch(from, way, speed, climb);
    f.watch(1, 50, false);
}

void Player::bounceBack() {
    const HitBall ball = f.hit;
    f.launch(ball.at, {whole(ball.way.x * -1.0f), whole(ball.way.y * -1.0f), whole(ball.way.z * -1.0f)},
             static_cast<int>(static_cast<float>(ball.speed) * 0.100000001f), 0);
}

// Run to where the ball will be, up to it, on in the same direction down to the ground and a bit further on it. 0x5c0740 does it for
// the ball, 0x5c1150 with one that somebody else has by then.
void Player::leapAcross(bool ball) {
    Figure& a = me();
    if (!ball) a.sees = 2;
    const Vec before = a.at;
    if (ball && a.count == a.until - 50) watchMe(50);
    const int top = static_cast<int>(a.goal.y), low = std::min(300, top), time = std::max(1, a.until), count = a.count;
    const int x = static_cast<int>(a.goal.x - a.start.x), z = static_cast<int>(a.goal.z - a.start.z);
    const float length = static_cast<float>(time);
    const float rise = root(static_cast<float>(top - low) / 0.600000024f), fall = root(static_cast<float>(top) / 0.600000024f);
    const int jump = static_cast<int>(length - rise), end = static_cast<int>(fall + length);
    const auto towards = [&](int way, float from) {
        return whole(whole(whole(whole(static_cast<float>(count) * static_cast<float>(way)) / length)) + from);
    };
    const auto past = [&](int since, int way, float from) {
        const float far = whole(static_cast<float>(since) * static_cast<float>(way)) * 5.0f;
        return whole(whole(whole(far) / static_cast<float>(time * 2)) + from);
    };
    const auto height = [&](int since) {
        const float off = static_cast<float>(since);
        const float y = static_cast<float>(top) - off * 0.600000024f * off;
        a.at.y = y < 0.0f ? 0.0f : y;
    };
    if (count < jump) {
        if (count == 0) faceAll(0, 0, true);
        a.at.x = towards(x, a.start.x);
        a.at.z = towards(z, a.start.z);
    } else if (count < time) {
        a.at.x = towards(x, a.start.x);
        a.at.z = towards(z, a.start.z);
        height(count - time);
        picture(a.direction * 4 + 85);
    } else if (count < end) {
        a.at.x = past(count - time, x, a.goal.x);
        a.at.z = past(count - time, z, a.goal.z);
        height(count - time);
        picture(a.direction * 4 + 86);
    } else if (count < end + 15) {
        const int left = (count - end) - 15;
        const float slide = static_cast<float>(225 - left * left);
        const auto on = [&](float from, float to) {
            return whole(whole(whole(whole(slide * whole(to - from)) / length) / 15.0f) * 0.5f);
        };
        a.at.x = on(a.start.x, a.goal.x) + past(end - time, x, a.goal.x);
        a.at.z = past(end - time, z, a.goal.z) + on(a.start.z, a.goal.z);
        a.at.y = 0;
        picture(a.direction * 4 + 87);
    } else if (count < end + 19) {
        picture(a.direction * 4 + 84);
    }
    if (ball && count == jump) f.say(91);
    if (ball && count == time) {
        hold(false);
        f.sound(15, 255);
        f.say(91);
    }
    if (count == end) {
        f.sound(26, 255);
        f.leaveMarks(a);
    }
    if (ball) {
        // not up the bank
        if (0 < static_cast<int>(f.groundAt(static_cast<int>(a.at.x), static_cast<int>(a.at.z)))) {
            a.at.x = whole(before.x);
            a.at.z = whole(before.z);
        }
    } else if (count < jump && f.hit.stopped) {
        idle();
    }
    if (++a.count == end + 19) {
        if (ball) {
            setState(11, 0);
        } else {
            idle();
        }
    }
}

void Player::kickOn() {
    const HitBall& ball = f.hit;
    f.launch(ball.at, ball.way, static_cast<int>(static_cast<float>(ball.speed) * 0.300000012f),
             static_cast<int>(static_cast<float>(ball.climb) * 0.300000012f));
}

// 0x5b35c0
void Player::runHome(bool eight, int from) {
    Figure& a = me();
    a.goal = a.home;
    if (eight) {
        faceAll(0, from);
    } else {
        face(0, from);
    }
    walk(15.0f);
    ++a.count;
    if (atHome()) idle();
}

}  // namespace nyan::luca::practice
