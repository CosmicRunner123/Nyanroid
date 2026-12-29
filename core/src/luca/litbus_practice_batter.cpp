// The one who bats in the batting practice, and the count of balls and strikes. LITBUS_WIN32.exe, addresses at the functions.

#include <algorithm>
#include <cmath>

#include "nyan/luca/litbus_practice_field.hpp"

namespace nyan::luca::practice {

namespace {

float cosine(float angle) { return static_cast<float>(std::cos(static_cast<double>(angle))); }
float sine(float angle) { return static_cast<float>(std::sin(static_cast<double>(angle))); }
float size(float value) { return static_cast<float>(std::abs(static_cast<double>(value))); }

constexpr float kPi = 3.14159274f;

// An axis of the stick, with nothing for its first quarter.
float axis(bool free, float value, float reach) {
    if (!free || (-32.0f < value && value < 32.0f)) return 0;
    return 0.0f < value ? ((value - 32.0f) * reach) / 96.0f : ((-value - 32.0f) * -reach) / 96.0f;
}

// The way the stick points to, bent towards the four main ones: twelve hours, each quarter by the sine.
void bend(float& x, float& y) {
    y = -y;
    x = -x;
    float hour = (static_cast<float>(std::atan2(static_cast<double>(y), static_cast<double>(x))) * 6.0f) / kPi - 3.0f;
    while (hour < 0.0f) hour += 12.0f;
    if (0.0f <= hour && hour < 3.0f) {
        hour = size(sine((hour * kPi) / 6.0f)) * 3.0f;
    } else if (3.0f <= hour && hour < 6.0f) {
        hour = (1.0f - size(sine(((3.0f - (hour - 3.0f)) * kPi) / 6.0f))) * 3.0f + 3.0f;
    } else if (6.0f <= hour && hour < 9.0f) {
        hour = (1.0f - size(sine(((3.0f - (hour - 6.0f)) * kPi) / 6.0f))) * 3.0f + 6.0f;
    } else {
        hour = size(sine(((hour - 9.0f) * kPi) / 6.0f)) * 3.0f + 9.0f;
    }
    hour -= 0.5f;
    if (hour < 0.0f) hour += 12.0f;
    const float angle = ((hour + 1.0f + 2.5f) * kPi) / 6.0f;
    const float far = std::min(1.0f, static_cast<float>(std::sqrt(static_cast<double>(y * y + x * x)))) * -5.0f;
    x = cosine(angle) * far;
    y = sine(angle) * far;
}

// Pictures one after the other: until which step each is seen.
struct Until {
    int step, picture;
};

}  // namespace

void Field::resetBatter() {
    batterState = 2;
    batter = {-140.0f, 0, 2100.0f};
    batterPicture = 0;
    pivot = {-140.0f, 160.0f, 2100.0f};
    swinging = false;
    swing = 0;
    struck = false;
}

void Field::stepBatter(const Input& in) {
    if (host.pageAbove()) return;
    if (batterState == 2) {
        if (59 < ++batterCount) {
            batterCount = 0;
            batterState = 1;
        }
        return;
    }
    if (shown) {
        if (batterState == 1 && ++batterCount == 1) {
            batterStill = 0;
            batterStillSet = true;
        }
        if (batterState == 3 && ++batterCount == 1) {
            batterStill = 1;
            batterStillSet = true;
            soundRequest = 10;
            result = 1;
        }
        return;
    }
    switch (batterState) {
        case 0:
            batterState = 2;
            batterCount = 0;
            return;
        case 1:
            ++batterCount;
            batterPicture = batterCount < 50 ? 0 : batterCount < 58 ? 1 : batterCount < 98 ? 2 : batterCount < 106 ? 3 : 4;
            if (129 < batterCount) {
                batterCount = 0;
                batterState = 3;
            }
            batterSet = true;
            return;
        case 3: stepBat(in); return;
        case 4: stepStruck(); return;
        default: return;
    }
}

void Field::moveBatter(const Input& in) {
    const float speed = in.run ? 5.0f : 3.0f;
    float x = axis(in.stickX, in.axisX, 1.0f), y = axis(in.stickY, in.axisY, 1.0f);
    if (in.zone == -1 && (x != 0.0f || y != 0.0f)) {
        bend(x, y);
        dragX = dragY = 0;
    } else if (in.zone == 0 || in.zone == 0xcb) {
        if (in.dragging) {
            batter.x = in.dragX * 0.699999988f * 2.0f + dragFromX;
            batter.z = dragFromY - in.dragY * 1.20000005f * 2.0f;
        }
        dragX = in.flingX;
        dragY = -in.flingY;
    }
    if ((in.held & 0xf0) == 0 && (x != 0.0f || y != 0.0f)) {
        batter.z -= y;
        batter.x += x;
    } else {
        if ((in.held & 0x10) != 0) batter.z += speed;
        if ((in.held & 0x20) != 0) batter.x += speed;
        if ((in.held & 0x40) != 0) batter.z -= speed;
        if ((in.held & 0x80) != 0) batter.x -= speed;
    }
    if (2120.0f <= batter.z) batter.z = 2119.0f;
    if (250.0f <= batter.x) batter.x = 249.0f;
    if (batter.z < 1980.0f) batter.z = 1980.0f;
    if (batter.x < -250.0f) batter.x = -250.0f;
}

void Field::stepBat(const Input& in) {
    if (!frozen) moveBatter(in);
    if (in.pressed) dragX = dragY = 0;
    pivot = {batter.x + 0.0f, batter.y + 160.0f, batter.z + 0.0f};
    if (in.swing && !swinging) {
        swinging = true;
        swing = 0;
        struck = false;
        soundRequest = 10;
        if (ballState == 1) result = 1;
    }
    if (swinging) {
        if (swing < 4200) {
            swing += 150;
        } else {
            swinging = false;
            swing = -215;
        }
        static constexpr Until kPictures[] = {{-40, 4}, {180, 5}, {400, 6}, {620, 7}, {840, 8}, {1060, 9}, {1280, 10},
                                              {1500, 11}, {1720, 12}, {1940, 13}, {2160, 14}, {2380, 15}, {2600, 16}};
        batterPicture = 17;
        for (const Until& part : kPictures) {
            if (swing >= part.step) continue;
            batterPicture = part.picture;
            break;
        }
    }
    if (!struck && ballState == 1) {
        const int x = static_cast<int>(thrown.at.x) - static_cast<int>(batter.x), z = static_cast<int>(thrown.at.z) - static_cast<int>(batter.z);
        if (static_cast<int>(static_cast<float>(std::sqrt(static_cast<double>(z * z + x * x)))) < 35) {
            batterCount = 0;
            batterState = 4;
            thrown.rest(thrown.at);
            players[0]->setState(4, 0);
            soundRequest = 14;
            line = 65;
            lineWait = 150;
            resultState = 1;
            resultKind = 5;
            result = 5;
            batterSet = true;
            return;
        }
    }
    if (swinging && !frozen && !struck) {
        const float y = axis(in.stickY, in.axisY, 5.0f);
        if ((in.held & 0x40) != 0 || 1.0f < y || dragY < -10.0f) {
            aim = 1;
        } else if ((in.held & 0x10) != 0 || y < -1.0f || 10.0f < dragY) {
            aim = 2;
        } else {
            aim = 0;
        }
        hitTest();
        if (struck) hitHim();
    }
    batterSet = true;
}

// The bat has the ball.
void Field::hitHim() {
    const float side = hit.way.x * 0.5f;
    const float left = static_cast<float>(static_cast<int>(static_cast<float>(std::cos(2.356194496154785)) * 1000.0f));
    const float right = static_cast<float>(static_cast<int>(static_cast<float>(std::cos(0.7853981852531433)) * 10000.0f));
    if (side < left || right < side || hit.way.z <= 0.0f) {
        result = resultKind = 4;
        resultState = 1;
    } else {
        result = 5;
        resultKind = 3;
    }
    ++combo;
    ++hits;
    comboA = comboB = comboOn = true;
    comboCount = 0;
    counter54 = 0;
    counter5c = counter5c == 1 && host.looping(11) ? 2 : 0;
    if (combo != 1 || random.between(0, 4) == 0) {
        line = 60 + aim;
        lineWait = 150;
    }
}

// The ball had him.
void Field::stepStruck() {
    static constexpr Until kPictures[] = {{3, 20},   {6, 21},   {30, 22},  {40, 21},  {50, 20},  {58, 23},  {98, 24},  {104, 25}, {116, 26},
                                          {122, 25}, {134, 24}, {140, 25}, {152, 26}, {160, 25}, {175, 24}, {183, 25}, {213, 26}, {215, 25},
                                          {223, 24}, {231, 27}, {239, 28}, {251, 29}, {255, 30}, {261, 31}, {265, 30}, {271, 29}, {275, 30},
                                          {281, 31}, {285, 30}, {315, 29}, {325, 32}};
    ++batterCount;
    batterPicture = 33;
    for (const Until& part : kPictures) {
        if (batterCount >= part.step) continue;
        batterPicture = part.picture;
        break;
    }
    if (334 < batterCount) {
        resetBatter();
        batterState = 1;
        phase = 3;
    }
    if (lesson == 2 && batterCount == 58) {
        notice = 123;
        noticeCount = 0;
    }
    if (batterCount == 134) {
        line = 0;
        lineWait = 150;
    }
    if (batterCount == 335) {
        ballState = 0;
        const Vec& hand = figures[0].at;
        thrown.rest({hand.x + 0.0f, hand.y + 500.0f, hand.z + 0.0f});
    }
    batterSet = true;
}

// 0x5a0661, 0x5a0ef3: its film (+0x68) is left as it is.
void ThrownBall::rest(Vec place) {
    seen = false;
    alpha = 255;
    flag = false;
    from = at = before = place;
    way = {};
    speed = 0;
    whole = {place.x * 100.0f, place.y * 100.0f, place.z * 100.0f};
    base = place.y;
    climb = time = spare = 0;
}

void Field::stepCount(const Input& in) {
    if (host.pageAbove()) return;
    if (speedOn) {
        if (!speedC) {
            if (ballState == 2 || (ballState == 1 && (thrown.at.z < 2000.0f || thrown.speed == 0))) {
                speedA = speedB = speedC = speedD = true;
                speedCount = 0;
            }
        } else if (ballState == 0) {
            speedC = false;
        }
        if (speedD && ++speedCount == 120) {
            speedA = speedD = false;
            speedB = true;
        }
    }
    if (countOn) {
        countB = true;
        if (judge) {
            judge = false;
            switch (result) {
                case 1:
                    ++strikes;
                    strikeSet = true;
                    resultState = resultKind = 1;
                    break;
                case 2:
                    ++balls;
                    ballSet = true;
                    resultState = 1;
                    resultKind = 2;
                    break;
                case 3:
                    ++outs;
                    outSet = true;
                    balls = strikes = 0;
                    break;
                case 5: balls = strikes = 0; break;
                case 4:
                    if (strikes < strikesEnd - 1) {
                        strikeSet = true;
                        ++strikes;
                    }
                    break;
                default: break;
            }
            if (strikesEnd <= strikes) {
                ++outs;
                strikes = balls = 0;
                outSet = true;
                if (lesson == 7) {
                    judgement = 1;
                    stop = true;
                }
            }
            if (ballsEnd <= balls) {
                strikes = balls = 0;
                if (lesson == 7) {
                    judgement = 2;
                    stop = true;
                }
            }
            if (outsEnd <= outs) strikes = balls = outs = 0;
        }
    }
    if (comboOn) {
        ++comboCount;
        if (comboCount == 2) {
            if (1 < combo) soundRequest = 36;
        } else if (179 < comboCount) {
            comboOn = false;
            comboCount = 0;
            comboA = true;
            comboB = false;
        }
    }
    if (resultOn) {
        if (resultState == 1) {
            static constexpr std::array<int, 6> kPictures{-1, 4, 2, -1, 1, 3};
            resultCount = 0;
            resultPicture = resultKind >= 0 && resultKind < 6 ? kPictures[static_cast<size_t>(resultKind)] : -1;
            resultFlag = resultSet = true;
            resultKind = 0;
            resultState = 2;
        } else if (resultState == 2 && ++resultCount == 60) {
            resultSet = false;
            resultState = 0;
        }
    }
    ++clock;
    if (waits && in.go) {
        noticeCount = noticeEnd;
        noticeStep = 2;
        host.cutVoice();
        curtain.alpha = 0;
        request = 0;
    }
}

}  // namespace nyan::luca::practice
