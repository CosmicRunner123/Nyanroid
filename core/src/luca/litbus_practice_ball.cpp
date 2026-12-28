// The ball of the batting practice: how it is thrown, hit, flies, bounces and comes to rest. LITBUS_WIN32.exe, addresses at the
// functions. The sums are single floats in the exe's order; whole numbers are cut, not rounded.

#include <algorithm>
#include <bit>
#include <cmath>

#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

namespace {

constexpr float kPi = 3.14159274f, kTurn = 6.28318548f, kQuarter = 1.57079637f, kThreeQuarters = 4.71238899f;

float whole(float value) { return static_cast<float>(static_cast<int>(value)); }
float cosine(float angle) { return static_cast<float>(std::cos(static_cast<double>(angle))); }
float sine(float angle) { return static_cast<float>(std::sin(static_cast<double>(angle))); }
float arc(float slope) { return static_cast<float>(std::atan(static_cast<double>(slope))); }
float root(float value) { return static_cast<float>(std::sqrt(static_cast<double>(value))); }

// The speed that is lost where the ball touches the ground.
int loss(int climb) { return -4 - climb / 20; }

}  // namespace

// 0x5ad1a0: flat, then a bank up to a path; behind the far one (z > 0) it goes down again. `behind`: nothing comes back from there.
float Field::groundAt(int x, int z, bool* sloped, bool* behind) {
    bool slope = false, away = false;
    float height = 0;
    if (x < 0) {
        const float way = static_cast<float>(-x) * 0.5f - static_cast<float>(z);
        if (280.0f <= way) {
            height = 325.0f;
            if (way < 1255.0f) {
                slope = true;
                height = (way - 280.0f) / 3.0f;
            }
        }
    } else {
        const float way = static_cast<float>(x) * 0.5f - static_cast<float>(z);
        if (310.0f <= way) {
            if (1240.0f <= way) {
                height = 310.0f;
                if (2260.0f <= way) {
                    if (4113.0f <= way) {
                        height = -307.666656f;
                        if (4523.0f <= way) {
                            away = true;
                            height = -567.666626f;
                        }
                    } else {
                        slope = true;
                        height = (930.0f - (way - 2260.0f)) / 3.0f;
                    }
                }
            } else {
                slope = true;
                height = (way - 310.0f) / 3.0f;
            }
        }
    }
    groundHeight = height;
    if (sloped) *sloped = slope;
    if (behind) *behind = away;
    return height;
}

// 0x5abfc0. The kinds of ball: 2 and 3 a wide curve, 4 and 5 one that breaks late, 6 one that trembles.
void Field::flyThrown(ThrownBall& ball, bool* bounced) {
    if (bounced) *bounced = false;
    ball.before = ball.at;
    const float speed = static_cast<float>(ball.speed);
    const float sumX = (ball.way.x * speed) / 100.0f + ball.sum.x, sumZ = (ball.way.z * speed) / 100.0f + ball.sum.z;
    ball.sum.x = ball.whole.x = sumX;
    ball.sum.z = ball.whole.z = sumZ;
    const float x = sumX / 100.0f, z = sumZ / 100.0f;
    ball.at.x = x;
    ball.at.z = z;
    if (ballKind == 2 || ballKind == 3) {
        const float way = z - 3000.0f, off = whole(60.0f - ((way * way * 60.0f) / 1000.0f) / 1000.0f);
        ball.at.x = ballKind == 2 ? x - off : off + x;
    }
    if (ballKind == 4 || ballKind == 5) {
        float off;
        if (z <= 2000.0f) {
            off = (z - 2000.0f) * 0.5f;
        } else {
            const float way = (4000.0f - ((z - 4000.0f) * (z - 4000.0f)) / 2000.0f) - 3000.0f;
            off = 30.0f - ((way * way * 30.0f) / 1000.0f) / 1000.0f;
        }
        ball.at.x = ballKind == 4 ? ball.at.x - whole(off) : whole(off) + ball.at.x;
    }
    if (ballKind == 6) {
        ball.at.x = static_cast<float>(rand() % 40 - 20) + ball.at.x;
        ball.at.z = static_cast<float>(rand() % 40 - 20) + ball.at.z;
    }
    const int before = ball.time;
    const float now = static_cast<float>(++ball.time);
    ball.spare = 0;
    const float y = (static_cast<float>(ball.climb * ball.time) - now * 0.600000024f * now * 0.5f) + ball.base;
    if (0.0f <= y) {
        ball.at.y = y;
        return;
    }
    ball.speed = std::max(0, ball.speed + loss(ball.climb) * 2);
    ball.base = 0;
    ball.time = 0;
    ball.at.y = 0;
    const float down = static_cast<float>(ball.climb) - static_cast<float>(before) * 0.600000024f;
    ball.climb = std::max(0, static_cast<int>(whole(-down) * 0.699999988f));
    if (bounced) *bounced = true;
}

namespace {

// Where the crown stands, as 0x5ab6a0 and 0x5ab990 take it: cvtdq2ps reads the place as whole numbers, but the page keeps single
// floats there (0x59cd61: -6400, 0, 3800). So the exe looks for it at some -976748544 and no ball ever meets it.
Vec readAsWhole(const Vec& at) {
    const auto read = [](float value) { return static_cast<float>(std::bit_cast<int32_t>(value)); };
    return {read(at.x), read(at.y), read(at.z)};
}

// A way that is thrown back by a round thing around `middle`; false: it already leads away from it.
bool mirror(HitBall& ball, const Vec& middle, float& x, float& z) {
    float inX = ball.from.x - ball.at.x, inZ = ball.from.z - ball.at.z;
    float outX = ball.at.x - middle.x, outZ = ball.at.z - middle.z;
    const float in = root(inZ * inZ + inX * inX);
    inX = in == 0.0f ? 0.0f : inX / in;
    inZ = in == 0.0f ? 0.0f : inZ / in;
    const float out = root(outZ * outZ + outX * outX);
    outX = out == 0.0f ? 0.0f : outX / out;
    outZ = out == 0.0f ? 0.0f : outZ / out;
    const float along = outZ * inZ + outX * inX;
    if (!(0.0f <= along)) return false;
    x = outX * 2.0f * along - inX;
    z = outZ * 2.0f * along - inZ;
    const float length = root(z * z + x * x);
    x = length == 0.0f ? 0.0f : x / length;
    z = length == 0.0f ? 0.0f : z / length;
    return true;
}

void turnBack(HitBall& ball, float x, float z) {
    ball.from = ball.at;
    ball.way = {x * 1000.0f, 0, z * 1000.0f};
    ball.speed = static_cast<int>(static_cast<float>(ball.speed) * 0.75f);
}

constexpr int kLock = 60;  // steps after a hit in which the thing is not there

}  // namespace

// 0x5ab6a0: the crown has four steps, each smaller than the one below. A hit makes the ball's own height the ground.
void Field::bounceOffRound(HitBall& ball, Obstacle& thing, Contact& contact, int& ground) {
    if (thing.locked) {
        if (++thing.lock <= kLock) return;
    } else {
        const Vec place = readAsWhole(thing.at);
        const float x = ball.at.x - place.x, y = ball.at.y - place.y, z = ball.at.z - place.z;
        const float far = z * z + x * x;
        if ((far < 211600.0f && 700.0f <= y && y < 900.0f) || (far < 168100.0f && 900.0f <= y && y < 1100.0f) ||
            (far < 108900.0f && 1100.0f <= y && y < 1300.0f) || (far < 32400.0f && 1300.0f <= y && y < 1500.0f)) {
            contact.round = true;
        }
        if (contact.round) {
            float wayX = 0, wayZ = 0;
            if (mirror(ball, place, wayX, wayZ)) turnBack(ball, wayX, wayZ);
            thing.locked = true;
            thing.lock = 0;
            ground = static_cast<int>(ball.at.y);
            return;
        }
    }
    thing.locked = false;
    thing.lock = 0;
}

// 0x5ab990. A ball that already leads away from the post leaves it unlocked.
void Field::bounceOffPost(HitBall& ball, Obstacle& thing, Contact& contact) {
    if (thing.postLocked) {
        if (++thing.postLock <= kLock) return;
    } else {
        const Vec place = readAsWhole(thing.at);
        const float x = ball.at.x - place.x, z = ball.at.z - place.z;
        if (z * z + x * x < 10000.0f && ball.at.y - place.y < 700.0f) contact.post = true;
        if (contact.post) {
            float wayX = 0, wayZ = 0;
            if (!mirror(ball, place, wayX, wayZ)) return;
            turnBack(ball, wayX, wayZ);
            thing.postLocked = true;
            thing.postLock = 0;
            return;
        }
    }
    thing.postLocked = false;
    thing.postLock = 0;
}

// 0x5abbf0
void Field::flyHit(HitBall& ball, Obstacle& thing, Contact& contact) {
    ball.before = ball.at;
    const float speed = static_cast<float>(ball.speed);
    ball.sum.z = ball.way.z * speed + ball.sum.z;
    ball.sum.x = ball.way.x * speed + ball.sum.x;
    ball.at.x = ball.sum.x / 10000.0f;
    ball.at.z = ball.sum.z / 10000.0f;
    ball.ground = groundAt(static_cast<int>(ball.at.x), static_cast<int>(ball.at.z), &contact.sloped, &contact.behind);
    int ground = static_cast<int>(groundHeight);
    bounceOffRound(ball, thing, contact, ground);
    bounceOffPost(ball, thing, contact);
    if (ball.resting) return;

    ++ball.time;
    const float now = static_cast<float>(ball.time), floor = static_cast<float>(ground);
    float y = (static_cast<float>(ball.climb * ball.time) - now * 12.0f * now * 0.5f) / 10.0f + ball.base;
    if (y < floor) {
        ball.base = floor;
        if (!contact.round) y = floor;
        ball.speed = std::max(0, ball.speed + loss(ball.climb) * (contact.sloped ? 2 : 1));
        const float down = static_cast<float>(ball.climb) - static_cast<float>(ball.time - 1) * 12.0f;
        ball.climb = std::max(0, static_cast<int>(whole(-down) * 0.699999988f));
        if (contact.behind) {
            ball.climb = 0;
            ball.speed = 0;
            ball.seen = false;
        }
        ball.time = 0;
        contact.bounced = true;
    }
    ball.at.y = y;
}

// 0x5abdc0: a hundred steps ahead for those who want to catch it, and where and when it comes down.
void Field::predict(HitBall& ball, const Obstacle& thing) {
    HitBall ahead = ball;
    Obstacle around = thing;
    Contact contact;  // one for the whole way: a hit of the crown or the post is not forgotten
    for (Vec& place : path) {
        flyHit(ahead, around, contact);
        place = ahead.at;
    }
    const float climb = static_cast<float>(ball.climb);
    const float inside = climb * climb - (ball.base - ball.ground) * 10.0f * -24.0f;
    float time;
    if (inside < 0.0f) {
        time = (climb * 2.0f) / 12.0f;
    } else {
        const float span = root(inside);
        const float late = ((-climb - span) * 0.5f) / -6.0f;
        time = ((span - climb) * 0.5f) / -6.0f;
        if (time < late) time = late;
    }
    const float speed = static_cast<float>(ball.speed);
    ball.landingTime = static_cast<int>(time) - ball.time;
    const float left = static_cast<float>(ball.landingTime);
    ball.landing.x = (ball.way.x * speed * left + ball.sum.x) / 10000.0f;
    ball.landing.y = ball.ground;
    ball.landing.z = (ball.way.z * speed * left + ball.sum.z) / 10000.0f;
    const float slope = static_cast<float>(std::atan2(static_cast<double>(time * 12.0f - climb), static_cast<double>(speed)));
    ball.slope = static_cast<int>((slope * 180.0f) / kPi);
}

// 0x5ac270
void Field::stepBall() {
    if (ballState == 1) {
        bool bounced = false;
        flyThrown(thrown, &bounced);
        if (bounced && 10 < thrown.climb && thrown.seen) sound(1, thrown.climb * 10 - 10);
        const auto twice = [](const Vec& at) { return Vec{at.x * 2.0f, at.y, at.z}; };
        hit.at = twice(thrown.at);
        hit.before = twice(thrown.before);
        hit.seen = thrown.seen;
    } else if (ballState == 2) {
        const int climb = hit.climb;
        Contact contact;
        flyHit(hit, obstacle, contact);
        if (contact.round) {
            sound(4, 255);
        } else if (contact.post) {
            sound(5, 255);
        } else if (contact.bounced) {
            // The first test is for a ball that comes down on flat ground, by its climb after the bounce.
            if (contact.sloped) {
                if (30 < hit.climb && hit.seen) sound(2, hit.climb - 30);
            } else if (!contact.behind) {
                if (30 < hit.climb && hit.seen) sound(1, hit.climb - 30);
            } else if (30 < climb) {
                sound(3, climb - 30);
                hit.rolled = true;
            }
        }
        predict(hit, obstacle);
        const auto half = [](const Vec& at) { return Vec{at.x * 0.5f, at.y, at.z}; };
        thrown.at = half(hit.at);
        thrown.before = half(hit.before);
        thrown.seen = hit.seen;
    }

    if (ballState == 1) {
        if (thrown.at.z < 1500.0f) {
            ballState = 0;
            phase = 3;
        }
    } else if (ballState == 2 && !restWait) {
        const bool taken = std::any_of(figures.begin(), figures.end(), [](const Figure& figure) { return figure.sees == 2; });
        if (stageCaught == 0 && !taken) {
            const float far = lesson == 7 ? 4000000.0f : 144000000.0f;
            const float x = hit.at.x - 0.0f, z = hit.at.z - 2000.0f;
            if (hit.speed == 0 || far < z * z + x * x || hit.at.z < 1000.0f) {
                restWait = true;
                restLength = 120;
                restCount = 0;
                hit.flying = false;
            }
        }
    }
    if (!restWait) return;
    ++restCount;
    if (restCount == restLength - 30) request = 7;
    if (restLength <= restCount) {
        phase = 3;
        ballState = 0;
        watchAnybody();
        restWait = false;
        restLength = 0;
        restCount = 0;
    }
}

namespace {

// The direction of a way as the hit test takes it (0x5ac5e0, written out there twice).
float angleOf(float x, float y) {
    if (x == 0.0f) return y < 0.0f ? kThreeQuarters : kQuarter;
    const float angle = arc(y / x);
    if (x < 0.0f) {
        return y < 0.0f ? (kQuarter - angle) + kThreeQuarters : kQuarter - (kQuarter - -angle);
    }
    return y < 0.0f ? kThreeQuarters - (kQuarter - -angle) : (kQuarter - angle) + kQuarter;
}

}  // namespace

// 0x5ac5e0: the bat is a line of 150 from the pivot; the ball is hit when it is 50 to 150 away from there, the bat has just swept
// over its place and the ball crosses the line with this step. It leaves mirrored at the bat, up to 20 degrees beside.
void Field::hitTest() {
    const float turn = ((static_cast<float>(swing) + 2700.0f) * kTurn) / 3600.0f;
    const float tipX = cosine(turn) * 150.0f + pivot.x, tipZ = sine(turn) * 150.0f + pivot.z;
    const float offX = thrown.at.x - pivot.x, offZ = thrown.at.z - pivot.z, far = offZ * offZ + offX * offX;
    bool swept = false;
    if (2500.0f <= far && far < 22500.0f) {
        float angle;
        if (offX == 0.0f) {
            angle = offZ < 0.0f ? 0.0f : kPi;
        } else {
            angle = arc(offZ / offX);
            angle = offX < 0.0f ? angle + kThreeQuarters : angle + kQuarter;
        }
        angle = (angle * 3600.0f) / kTurn;
        swept = 0.0f <= angle && angle < 1800.0f && static_cast<float>(swing) - 350.0f < angle && angle < static_cast<float>(swing);
    }
    const float backZ = thrown.before.z - thrown.at.z, backX = thrown.before.x - thrown.at.x;
    const float batX = tipX - pivot.x, batZ = tipZ - pivot.z;
    if (((backZ + tipZ) - pivot.z) * batX - ((backX + tipX) - pivot.x) * batZ <= 0.0f || !swept) return;

    // where the ball's way and the bat's line meet
    float batSlope = 0, ballSlope = 0, meetX = 0, meetZ = 0;
    const bool upright = thrown.before.x == thrown.at.x;
    if (!upright) ballSlope = (thrown.at.z - thrown.before.z) / (thrown.at.x - thrown.before.x);
    if (pivot.x != tipX) batSlope = batZ / batX;
    if (upright) {
        if (pivot.x == tipX) return;
        meetZ = (thrown.before.x - pivot.x) * batSlope + pivot.z;
        meetX = thrown.before.x;
    } else {
        meetX = pivot.x;
        if (pivot.x != tipX) {
            if (ballSlope == batSlope) return;
            meetX = (((ballSlope * thrown.before.x - thrown.before.z) - batSlope * pivot.x) + pivot.z) / (ballSlope - batSlope);
        }
        meetZ = (meetX - thrown.before.x) * ballSlope + thrown.before.z;
    }

    const float bat = batX != 0.0f ? arc(batZ / batX) : kQuarter;
    const float inX = (backX + meetX) - meetX, inZ = (backZ + meetZ) - meetZ;
    const float cosBat = cosine(-bat), sinBat = sine(-bat);
    const float alongZ = cosBat * inZ + sinBat * inX, alongX = cosBat * inX - sinBat * inZ;
    const float out = angleOf(alongX, alongZ);
    const float leave = (static_cast<float>(rand() % 400 - 200) * kTurn) / 3600.0f + (out + bat);
    float wayX = cosine(leave), wayZ = sine(leave);
    const float square = wayZ * wayZ + wayX * wayX;
    if (square == 0.0f) {
        wayX = wayZ = 0.0f;
    } else {
        const float length = root(square);
        wayX = wayX / length;
        wayZ = wayZ / length;
    }

    struck = true;
    ballState = 2;
    thrown.alpha = 255;
    hit.seen = true;
    hit.alpha = 255;
    hit.flying = true;
    hit.from = hit.at = hit.before = {thrown.at.x * 2.0f, thrown.at.y, thrown.at.z};
    hit.way = {wayX * 1000.0f * 2.0f, 0, wayZ * 1000.0f};
    hit.speed = rand() % 300 + 300;
    hit.base = hit.from.y;
    hit.sum = {hit.at.x * 10000.0f, hit.at.y * 10000.0f, hit.at.z * 10000.0f};
    hit.climb = rand() % 200 + 300;
    hit.time = 0;
    hit.ground = 0;
    hit.stopped = false;
    path.fill({});
    if (aim == 1) {
        hit.climb += 300;
        soundRequest = 13;
    } else if (aim == 2) {
        soundRequest = 11;
        hit.climb /= 2;
    } else {
        soundRequest = 12;
    }
    soundVolume = 255;
    watch(1, 0, false);
}

// 0x5ab550: one of them throws it, or it is thrown at one of them.
void Field::launch(Vec at, Vec way, int speed, int climb) {
    hit.from = hit.at = hit.before = at;
    hit.way = way;
    hit.speed = speed;
    hit.seen = true;
    hit.alpha = 255;
    hit.flying = false;
    hit.time = 0;
    hit.ground = 0;
    hit.sum = {whole(at.x * 10000.0f), whole(at.y * 10000.0f), whole(at.z * 10000.0f)};
    hit.base = at.y;
    hit.climb = climb;
    hit.landing = {};
    hit.landingTime = 0;
    hit.slope = 0;
    path.fill({});
}

// 0x5ab2d0
void Field::clearBalls() {
    ballState = 0;
    thrown = {};
    hit = {};
    path.fill({});
    restWait = false;
    restLength = 0;
    restCount = 0;
}

namespace {

// A way of 1000 from one place to another, whole numbers all of it (0x5affc0, 0x5b0c20).
Vec wayTo(const Vec& from, const Vec& to) {
    const float x = whole(to.x - from.x), y = whole(to.y - from.y), z = whole(to.z - from.z);
    const float length = root(y * y + x * x + z * z);
    if (length == 0.0f) return {};
    return {whole((x * 1000.0f) / length), whole((y * 1000.0f) / length), whole((z * 1000.0f) / length)};
}

}  // namespace

// 0x5affc0. In the first three lessons the ball goes to the batter (figure 7) or straight over the plate.
void Field::throwBall(const Vec& from, float wayX, float wayZ, int speed, int climb) {
    const float length = root(wayX * wayX + wayZ * wayZ);
    float x = 0, z = 0;
    if (length != 0.0f) {
        x = wayX / length;
        z = wayZ / length;
    }
    ballState = 1;
    thrown.seen = true;
    thrown.alpha = 255;
    thrown.flag = true;
    thrown.way = {x * 1000.0f, 0, z * 1000.0f};
    thrown.from = {from.x + 0.0f, from.y + 500.0f, from.z + 0.0f};
    thrown.climb = climb;
    thrown.speed = speed;
    shownSpeed = speed / 5;
    thrown.time = 0;
    thrown.spare = 0;
    thrown.at = thrown.before = thrown.from;
    thrown.whole = thrown.sum = {thrown.from.x * 100.0f, thrown.from.y * 100.0f, thrown.from.z * 100.0f};
    thrown.base = thrown.from.y;

    if (lesson == 1 || lesson == 3) {
        launch({whole(thrown.from.x), whole(thrown.from.y), whole(thrown.from.z)}, wayTo(from, figures[7].at), 600, 250);
        ballState = 2;
        hit.flying = true;
    } else if (lesson == 2) {
        const float straight = root(4032400.0f);
        thrown.way = {whole(-180000.0f / straight), 0, whole(-2000000.0f / straight)};
        thrown.speed = 600;
        thrown.climb = 0;
    }
}

}  // namespace nyan::luca::practice
