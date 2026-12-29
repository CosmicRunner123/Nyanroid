// The batting practice's field: who stands where, the phases from throw to throw, the camera, the little scenes among the players,
// the points. LITBUS_WIN32.exe, addresses at the functions.

#include <algorithm>
#include <cmath>
#include <utility>

#include "litbus_practice_players.hpp"

namespace nyan::luca::practice {

namespace {

constexpr float kPi = 3.14159274f, kTurn = 6.28318548f, kQuarter = 1.57079637f;

float cosine(float angle) { return static_cast<float>(std::cos(static_cast<double>(angle))); }
float sine(float angle) { return static_cast<float>(std::sin(static_cast<double>(angle))); }
float root(float value) { return static_cast<float>(std::sqrt(static_cast<double>(value))); }

constexpr double kTiny = 2.22044605e-16f;  // 0x7bf550

// The variables the practice reads and writes.
constexpr int kPaused = 0x400, kGains = 0x17bc, kAbilities = 0x1f6f, kLearned = 0x1fe6, kKnownBalls = 0x3f5, kPausedThrows = 0x197f,
              kPausedPlace = 0x1980, kPausedPosts = 0x1fe7, kPausedRoles = 0x1ff1;

}  // namespace

// 0x5a9980. The arcus tangent leaves half a turn open; the exe tells the halves apart by x alone.
int viewDirection(float x, float z) {
    float angle;
    if (x == 0.0f) {
        if (z == 0.0f) return -1;
        angle = z < 0.0f ? kPi : 0.0f;
    } else {
        angle = static_cast<float>(std::atan(static_cast<double>(z / x)));
        angle = (0.0f <= x ? kQuarter : 4.71238899f) - angle;
    }
    const int tenths = toInt((angle * 3600.0f) / kTurn);
    if (tenths <= 225) return 0;
    for (int part = 1; part < 8; ++part) {
        if (tenths < 226 + 450 * part) return part;
    }
    return 0;
}

// 0x5a9b10
Nearest nearest(float x1, float z1, float x2, float z2, float px, float pz) {
    Nearest out;
    const auto to = [&](float x, float z) {
        out.x = x;
        out.z = z;
        out.dx = x - px;
        out.dz = z - pz;
        out.distance = root(out.dz * out.dz + out.dx * out.dx + 0.0f);
    };
    if (std::abs(static_cast<double>(x1 - x2)) < kTiny && std::abs(static_cast<double>(z1 - z2)) < kTiny) {
        to(x1, z1);
        return out;
    }
    // the way turned by a quarter
    const float c = static_cast<float>(std::cos(-1.5707963705062866)), s = static_cast<float>(std::sin(-1.5707963705062866));
    float nz = (z2 - z1) * c + (x2 - x1) * s, nx = (x2 - x1) * c - (z2 - z1) * s;
    const float length = root(nz * nz + nx * nx);
    nx = length == 0.0f ? 0.0f : nx / length;
    nz = length == 0.0f ? 0.0f : nz / length;
    const float off = (px - x1) * nx + (pz - z1) * nz;
    const float x = -(off * nx) + px, z = -(off * nz) + pz;
    out = {x, z, x - px, z - pz, std::abs(off)};
    if ((x <= x1 && x1 < x2) || (x2 <= x1 && x1 <= x)) {
        to(x1, z1);
    } else if ((x <= x2 && x2 <= x1) || (x1 < x2 && x2 <= x)) {
        to(x2, z2);
    }
    return out;
}

Field::Field(Host& host, RandomGenerator& random, uint32_t& crtSeed) : host(host), random(random), crtSeed(crtSeed) {
    for (int i = 0; i < kFigures; ++i) players[static_cast<size_t>(i)] = makePlayer(*this, i);
}
Field::~Field() = default;

int Field::rand() {
    crtSeed = crtSeed * 0x343fdu + 0x269ec3u;  // 0x72a50e
    return static_cast<int>((crtSeed >> 16) & 0x7fff);
}

void Field::sound(int number, int volume) {
    soundRequest = number;
    soundVolume = std::clamp(volume, 0, 255);
}

void Field::say(int number) {
    line = number;
    lineWait = 150;
    queue.clear();
}

// The ring at +5ee4 has seventeen places, one of which stays free.
void Field::sayLater(int number) {
    if (queue.size() < 16) queue.push_back(number);
}

void Field::score(int figure, int number) {
    points[static_cast<size_t>(figure)] += number;
    if (noPoints) return;
    Figure& who = figures[static_cast<size_t>(figure)];
    who.mark = 4;
    who.markSet = true;
    soundRequest = 34;
}

// 0x59c810
void Field::setUp() {
    throwsLeft = 20;
    throwsEnd = 0;
    freePlace = -1;
    leftOn = true;
    held = skipOpening = false;
    speedOn = true;
    speedD = false;
    speedCount = 0;
    countOn = countB = false;
    strikes = balls = outs = result = 0;
    judge = false;
    strikesEnd = 3;
    ballsEnd = 4;
    outsEnd = 3;
    resultOn = false;
    resultState = resultKind = resultCount = 0;
    plates = true;
    if (host.variable(0x95) == 0) flag92 = true;

    // A single throw that shows something: no cats, no points, no talk.
    const auto demonstration = [&](int skipVariable) {
        noCats = noPoints = noTalk = true;
        plates = false;
        if (host.variable(skipVariable) != 0) skippable = true;
    };
    if (day == 1) {
        flag92 = true;
    } else if (day >= 2 && day <= 8) {
        flag92 = false;
    } else if (day == 15) {
        wide = true;
        speedOn = false;
        if (part >= 10 && part <= 12) {
            frozen = true;
            notice = 126;
            demonstration(0x2f12);
            ending = 2;
            flag91 = true;
            lesson = part - 9;
            throwsLeft -= part - 10;
            throwsEnd = throwsLeft - 1;
        } else if (part == 0) {
            throwsLeft -= 3;
        }
    } else if (day == 16) {
        speedOn = false;
    } else if (day == 17) {
        speedOn = false;
        if (part == 10) {
            lesson = 7;
            notice = 121;
            noScore = true;
            noCats = noPoints = noTalk = true;
            ending = 1;
            resultOn = true;
            countOn = true;
            strikesEnd = 4;
            ballsEnd = 8;
            outsEnd = 3;
            plates = false;
        } else if (part == 20) {
            throwsEnd = throwsLeft / 2;
        } else if (part == 21) {
            throwsLeft /= 2;
        } else if (part >= 30 && part <= 32) {
            notice = 121;
            noScore = shown = flag84 = true;
            throwsEnd = throwsLeft - 1;
            demonstration(0x2f13);
            flag89 = true;
            ending = 1;
            flag90 = flag91 = true;
            countOn = true;
            leftOn = false;
            lesson = part - 26;
            strikes = part - 30;
            if (part == 32) wide = true;
        }
    }

    if (host.variable(kPaused) == 0) {
        if (part != 21) {
            for (int i = 0; i < 120; ++i) host.setVariable(kGains + i, 0);
        }
    } else {
        freePlace = host.variable(kPausedPlace);
        throwsLeft = host.variable(kPausedThrows);
        resumed = true;
    }
    placeEverybody();
    phase = 0;
    window = noScore ? std::array<int, 12>{492, 198, 296, 390, -374, 120, -1, -1, 0, 0, 0, 0}
                     : std::array<int, 12>{866, 198, 296, 390, 0, 120, 100, 58, 664, 436, 332, 218};
    target = 0;  // 0x59e810
    ownCamera = false;
    camera = cameraFrom = cameraTo = {};
    cameraLength = cameraCount = 0;
    clearBalls();
    obstacle = {{-6400.0f, 0, 3800.0f}, false, false, 0, 0};
    ballKind = 0;
    shownSpeed = 0;
    resetBatter();
    clearPair();
    clearDisc();
    clearScene();
    idleOn = -1;
    idleCount = 0;
    request = 0;
}

namespace {

struct Places {
    std::array<int, 10> posts, roles;  // of the figures 1 to 9; 0 and 6 are set by themselves
};

constexpr int kNo = -1;
// 0x5a6490: the days 0 to 8, then the parts of the story days.
constexpr std::array<Places, 9> kDays{{
    {{kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, 4}, {kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, 0}},
    {{kNo, 10, 5, 10, 7, 10, kNo, 9, 2, 3}, {kNo, 7, 0, 7, 0, 7, kNo, 0, 0, 0}},
    {{kNo, 17, 5, 17, 4, 10, kNo, 9, 2, 8}, {kNo, 8, 0, 8, 0, 9, kNo, 0, 0, 0}},
    {{kNo, 10, 5, 7, 8, 16, kNo, 14, 14, 6}, {kNo, 6, 0, 3, 0, 10, kNo, 4, 3, 0}},
    {{kNo, 10, 5, 8, 6, 16, kNo, 14, kNo, 7}, {kNo, 5, 0, 0, 0, 10, kNo, 4, kNo, 0}},
    {{kNo, 14, 10, 7, 3, 16, kNo, 9, 2, 5}, {kNo, 4, 11, 3, 0, 10, kNo, 0, 0, 0}},
    {{kNo, 8, 10, 7, 5, 16, kNo, 9, 2, 4}, {kNo, 2, 11, 0, 0, 10, kNo, 0, 0, 0}},
    {{kNo, 6, 5, 7, 8, 10, kNo, 14, 14, 2}, {kNo, 0, 0, 0, 0, 9, kNo, 3, 4, 0}},
    {{kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo}, {kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo, kNo}},
}};

struct Story {
    int day, part;
    Places places;
    int freePlace;  // kKeep: as it is
};
constexpr int kKeep = -2;
constexpr std::array<Story, 14> kStory{{
    {15, 0, {{kNo, kNo, kNo, kNo, kNo, kNo, kNo, 9, kNo, 4}, {kNo, kNo, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, kKeep},
    {15, 10, {{kNo, kNo, kNo, kNo, kNo, kNo, kNo, 15, kNo, 4}, {kNo, kNo, kNo, kNo, kNo, kNo, kNo, 11, kNo, 0}}, kKeep},
    {15, 11, {{kNo, kNo, kNo, kNo, kNo, kNo, kNo, 15, kNo, 4}, {kNo, kNo, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, kKeep},
    {15, 12, {{kNo, kNo, kNo, kNo, kNo, kNo, kNo, 15, kNo, 4}, {kNo, kNo, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, kKeep},
    {16, 0, {{kNo, 14, kNo, kNo, kNo, kNo, kNo, 9, kNo, 3}, {kNo, 4, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, 5},
    {16, 1, {{kNo, 10, kNo, kNo, kNo, kNo, kNo, 9, kNo, 5}, {kNo, 5, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, 2},
    {17, 20, {{kNo, 14, kNo, kNo, kNo, kNo, kNo, 9, kNo, 2}, {kNo, 4, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, 4},
    {17, 21, {{kNo, 10, kNo, kNo, kNo, kNo, kNo, 9, kNo, 4}, {kNo, 4, kNo, kNo, kNo, kNo, kNo, 0, kNo, 0}}, -1},
    {18, 0, {{kNo, 10, kNo, kNo, kNo, kNo, kNo, 14, kNo, 5}, {kNo, 6, kNo, kNo, kNo, kNo, kNo, 4, kNo, 0}}, 3},
    {18, 1, {{kNo, 14, 5, kNo, kNo, kNo, kNo, 9, kNo, 3}, {kNo, 4, 0, kNo, kNo, kNo, kNo, 0, kNo, 0}}, 4},
    {19, 0, {{kNo, 14, 10, kNo, 6, kNo, kNo, 9, kNo, 4}, {kNo, 4, 11, kNo, 0, kNo, kNo, 0, kNo, 0}}, 2},
    {19, 1, {{kNo, 10, 5, kNo, 8, kNo, kNo, 14, kNo, 2}, {kNo, 5, 0, kNo, 0, kNo, kNo, 4, kNo, 0}}, 3},
    {21, 0, {{kNo, 10, 5, 7, 3, kNo, kNo, 14, kNo, 2}, {kNo, 6, 0, 3, 0, kNo, kNo, 4, kNo, 0}}, 4},
    {21, 1, {{kNo, 17, 5, 17, 2, kNo, kNo, 9, kNo, 4}, {kNo, 8, 0, 8, 0, kNo, kNo, 0, kNo, 0}}, 3},
}};

}  // namespace

void Field::choosePosts() {
    const auto put = [&](const Places& places) {  // 0x5a63b0, 0x5a6420
        for (size_t i = 0; i < kTeam; ++i) {
            figures[i].post = places.posts[i];
            figures[i].role = places.roles[i];
        }
    };
    const auto everybody = [&](bool absences) {
        for (size_t i = 0; i < kTeam; ++i) figures[i].present = true;
        if (absences) {
            if (host.variable(0x27) == 0) figures[8].present = false;
            if (host.variable(0x4e) != 0) figures[4].present = false;
        }
        drawPosts();
    };
    if (day >= 0 && day <= 8) {
        put(kDays[static_cast<size_t>(day)]);
    } else if (day == 9) {
        for (int i : {11, 12}) {
            figures[static_cast<size_t>(i)].post = 19;
            figures[static_cast<size_t>(i)].role = -1;
        }
    } else if (day >= 10 && day <= 14) {
        // 0x5a64b4: nobody but pitcher and catcher
    } else if (day < 0) {
        everybody(false);  // 0x5a66a4
    } else if (day >= 15 && day <= 21 && day != 20) {
        for (const Story& story : kStory) {
            if (story.day != day || story.part != part) continue;
            put(story.places);
            if (story.freePlace != kKeep) freePlace = story.freePlace;
        }
    } else {
        everybody(true);
    }
    figures[0].post = 0;
    figures[0].role = 0;
    figures[6].post = 13;
    figures[6].role = 1;
}

int Field::freePost() {
    const int first = random.next() % 7 + 2;
    for (int post = first;;) {
        if (++post > 8) post = 2;
        if (post == first) return -1;
        if (used[static_cast<size_t>(post)] == 0) return post;
    }
}

// 0x5a5ea0. `x & 1` of the exe is of a number that is never negative.
void Field::drawPosts() {
    used.fill(0);
    const auto coin = [&] { return random.next() & 1; };
    const auto put = [&](int figure, int role, int post) {
        figures[static_cast<size_t>(figure)].role = role;
        figures[static_cast<size_t>(figure)].post = post;
    };
    auto& a = figures;
    if (a[5].present) {
        const int what = !a[1].present || !a[3].present ? coin() + 1 : random.next() % 3;
        if (what == 0) {
            put(1, 7, 10);
            put(3, 7, 10);
            put(5, 7, 10);
            used[10] = 1;
        } else if (what == 1) {
            put(5, 9, 10);
            used[10] = 1;
        } else {
            put(5, 10, 16);
            used[16] = 1;
        }
    }
    if (a[1].present && a[1].post == -1) {
        int from = 0, to = 3;
        if (!a[3].present) {
            from = 2;
            to = 5;
        }
        if (used[10] != 0) to = 3;
        // 4 and 5 leave him without a role.
        switch (random.between(from, to)) {
            case 0:
                put(1, 8, 17);
                put(3, 8, 17);
                used[7] = 1;
                break;
            case 1:
                put(1, 2, 8);
                used[8] = 1;
                break;
            case 2:
                put(1, 4, 14);
                used[14] = 1;
                break;
            case 3: a[1].role = 0; break;
            default: break;
        }
    }
    if (a[3].present && a[3].post == -1) {
        if ((a[1].role == 2 ? 0 : coin()) == 0) {
            a[3].role = 0;
        } else {
            put(3, 3, 6);
            used[6] = 1;
        }
    }
    if (a[7].present) {
        if ((a[1].role == 4 ? 1 : coin()) == 0) {
            put(7, 4, 14);
            used[14] = 1;
        } else {
            put(7, 0, 9);
            used[9] = 1;
        }
    }
    if (a[8].present) {
        if (!flag92 && a[7].role == 4) {
            if (coin() == 0) {
                put(8, 3, 14);
            } else {
                put(8, 4, 14);
                put(7, 3, 14);
            }
            used[14] = 1;
        } else {
            used[2] = 1;
            put(8, 0, 2);
        }
    }
    if (a[2].present) {
        if ((used[10] == 0 ? coin() : 1) == 0) {
            put(2, 11, 10);
            used[10] = 1;
        } else if ((used[8] == 0 ? random.between(0, 1) : 0) == 0) {
            put(2, 0, 5);
            used[5] = 1;
        } else {
            put(2, 0, 8);
            used[8] = 1;
        }
    }
    if (a[4].present) a[4].role = 0;
    if (a[9].present) a[9].role = 0;
    for (int i = 0; i < kTeam; ++i) {
        Figure& who = a[static_cast<size_t>(i)];
        if (i == 0 || i == 6 || who.role != 0 || who.post != -1) continue;
        const int post = freePost();
        if (post == -1) continue;
        who.post = post;
        used[static_cast<size_t>(post)] = 1;
    }
    if (const int post = freePost(); post != -1) freePlace = post;
}

// 0x5a4380
void Field::placeEverybody() {
    for (Figure& who : figures) who.post = who.role = -1;
    if (host.variable(kPaused) == 0) {
        if (day == 20) {
            figures[6].post = 13;
            figures[6].present = true;
            if (part == 8 || part < 0 || part >= kFigures) return;  // (past the last the exe writes elsewhere)
            figures[static_cast<size_t>(part)].post = 2;
            figures[static_cast<size_t>(part)].present = true;
            return;
        }
        choosePosts();
    } else {
        for (int i = 0; i < kTeam; ++i) {
            figures[static_cast<size_t>(i)].post = host.variable(kPausedPosts + i);
            figures[static_cast<size_t>(i)].role = host.variable(kPausedRoles + i);
        }
    }
    if (day > 16) {
        figures[11].post = 19;
        figures[11].role = -1;
    }
    if (host.variable(0xb3) != 0 && day > 17) {
        figures[12].post = 20;
        figures[12].role = -1;
    }
    if (figures[1].role == 2) {
        figures[10].post = figures[1].post;
        figures[10].role = 3;
    }
    if (figures[3].role == 3) {
        figures[10].post = figures[3].post;
        figures[10].role = 2;
    }
    if (!noCats) {
        // Three around the plate, the others where nobody stands.
        for (size_t i = 13; i < 16; ++i) {
            figures[i].post = 18;
            figures[i].role = 0;
        }
        used.fill(0);
        for (size_t i = 0; i < 11; ++i) {
            if (figures[i].post != -1) used[static_cast<size_t>(figures[i].post)] = 1;
        }
        size_t cat = 16;
        for (int post = 2; post < 13; ++post) {
            if (cat < kFigures && used[static_cast<size_t>(post)] == 0) {
                figures[cat].post = post;
                figures[cat].role = 0;
                ++cat;
            }
        }
        used.fill(0);
        for (int i = 0; i < 10; ++i) used[static_cast<size_t>(i)] = i;
        for (int i = 0; i < 100; ++i) {
            const auto one = static_cast<size_t>(random.next() % 10), other = static_cast<size_t>(random.next() % 10);
            std::swap(used[one], used[other]);
        }
        std::copy_n(used.begin(), order.size(), order.begin());
    }
    for (int i = 0; i < kFigures; ++i) {
        Figure& who = figures[static_cast<size_t>(i)];
        who.state = who.busy = who.sees = 0;
        who.present = who.post != -1;
        sendHome(i);
        const int post = who.post, role = who.role, glove = who.glove;
        const Vec home = who.home;
        who = Figure{};
        who.post = post;
        who.role = role;
        who.glove = glove;
        who.present = who.shown = post != -1;
        who.home = who.at = home;
        players[static_cast<size_t>(i)]->reset();
    }
}

// 0x5ae080. The posts from 18 on are drawn until they are far enough from the others; the exe tries without end, too.
void Field::sendHome(int figure) {
    static constexpr std::array<Vec, 17> kPosts{{{0, 0, 4050},     {0, 0, 1500},     {4000, 0, 4000},  {2000, 0, 6000}, {-4000, 0, 4000},
                                                 {-2000, 0, 6000}, {4500, 0, 7000},  {0, 0, 8000},     {-4500, 0, 7000}, {6000, 0, 3500},
                                                 {-6000, 0, 3500}, {-7000, 0, 5000}, {7000, 0, 5000},  {0, 0, 2000},    {-4500, 0, 5000},
                                                 {2000, 0, 2000},  {7500, 320, 2000}}};
    Figure& who = figures[static_cast<size_t>(figure)];
    if (who.post >= 0 && who.post < 17) who.home = kPosts[static_cast<size_t>(who.post)];
    if (who.post == -1) who.home = {};
    if (figure == 3 && who.role == 7) who.home = {who.home.x + 500.0f, who.home.y + 0.0f, who.home.z - 200.0f};
    if (figure == 5 && who.role == 7) who.home = {who.home.x - 500.0f, who.home.y + 0.0f, who.home.z - 200.0f};
    if (figure == 1 && who.post == 17) who.home = {-2000.0f, 0, 8000.0f};
    if (figure == 3 && who.post == 17) who.home = {2000.0f, 0, 8000.0f};

    const auto crowded = [&](int first, int last, int post, float least) {
        for (int i = first; i < last; ++i) {
            const Figure& other = figures[static_cast<size_t>(i)];
            if (i == figure || !other.present || (post != -1 && other.post != post)) continue;
            const float x = other.home.x - who.home.x, z = other.home.z - who.home.z;
            if (!(least <= z * z + x * x)) return true;
        }
        return false;
    };
    const auto put = [&](float angle, int radius, float z) {
        who.home.x = cosine(angle) * static_cast<float>(radius) * 2.0f;
        who.home.y = 0;
        who.home.z = sine(angle) * static_cast<float>(radius) + z;
    };
    if (who.post == 18) {
        do {
            const float angle = (static_cast<float>(rand() % 360) * kTurn) / 360.0f;
            put(angle, rand() % 500 + 500, 4000.0f);
        } while (crowded(kCats, kFigures, 18, 250000.0f));
    } else if (who.post == 19) {
        do {
            const float angle = (static_cast<float>(rand() % 90 + 45) * kTurn) / 360.0f;
            put(angle, rand() % 2000 + 3000, 2000.0f);
        } while (crowded(0, kFigures, -1, 1000000.0f));
    } else if (who.post == 20) {
        do {
            float angle = (static_cast<float>(rand() % 20 + 45) * kTurn) / 360.0f;
            if ((rand() & 1) == 0) angle = kPi - angle;
            put(angle, rand() % 2000 + 5000, 2000.0f);
        } while (crowded(0, kFigures, -1, 1000000.0f));
    }
}

// 0x59d750
void Field::stepPhase() {
    const auto end = [&](int kind, int count) {
        phase = 0;
        notice = kind;
        noticeCount = count;
    };
    switch (phase) {
        case 1:
            phaseCount = phaseSub = 0;
            phase = 2;
            break;
        case 2: {
            ++phaseCount;
            flag9b = true;
            counter5c = 0;
            if (stop) return end(123, 0);
            if (host.variable(kPaused) != 0 || figures[0].state == 8 || figures[0].state == 9) return;
            const int left = throwsLeft;
            if (left <= throwsEnd) {
                switch (lesson) {
                    case 1:
                    case 2:
                    case 3:
                    case 7: return end(123, 0);
                    case 4:
                    case 5: return end(123, 30);
                    case 6: return end(123, 60);
                    default: return end(left < 1 ? 122 : 123, 0);
                }
            }
            if (held) return;
            ++thrownBalls;
            throwsLeft = left - 1;
            phase = 5;
            if (special) {
                host.setVariable(kPaused, 1);
                line = 5;
                lineWait = 150;
                return;
            }
            if (noTalk) return;
            if (day == 16 && left - 1 == 18) special28 = 1;
            int missing = 9;
            for (size_t i = 0; i < kTeam; ++i) missing -= figures[i].present ? 1 : 0;
            missing = std::max(0, missing);
            if (random.between(0, std::min(3, missing)) == 0 || special28 == 1) {
                line = 200;
                lineWait = 150;
            }
            break;
        }
        case 3:
            phaseCount = phaseSub = 0;
            phase = 4;
            break;
        case 4:
            if (++phaseCount == 1) judge = true;
            if ((lesson == 7 ? 0 : 60) < phaseCount) phase = 2;
            break;
        case 5:
            phase = 0;
            players[0]->setState(2, 0);
            struck = false;
            combo = 0;
            break;
        default: break;
    }
}

// 0x5ace60
void Field::watch(int who, int frames, bool force) {
    if (ownCamera && !force) return;
    cameraFrom = camera;
    target = who;
    cameraCount = 0;
    cameraLength = frames;
    if (who >= 10 && who < 10 + kFigures) cameraTo = figures[static_cast<size_t>(who - 10)].at;
    if (who == 1) cameraTo = hit.at;
    if (who == 3) cameraTo = pairAt;
    if (who == 4) cameraTo = discAt;
}

// 0x5acf80: anybody on the field but the batter; all cats together are one of them.
void Field::watchAnybody() {
    if (ownCamera) return;
    std::array<int, 24> who{};
    int count = 0;
    const auto add = [&](int figure) {
        if (figures[static_cast<size_t>(figure)].present) who[static_cast<size_t>(count++)] = figure;
    };
    for (int i : {0, 1, 2, 3, 4, 5, 7, 8, 9}) add(i);
    who[static_cast<size_t>(count++)] = -1;
    add(11);
    add(12);
    int chosen = who[static_cast<size_t>(rand() % count)];
    if (chosen == -1) {
        count = 0;
        for (int i = kCats; i < kFigures; ++i) add(i);
        if (count == 0) return;
        chosen = who[static_cast<size_t>(rand() % count)];
    }
    cameraLength = 0;
    target = chosen + 10;
    cameraFrom = camera;
    cameraCount = 0;
}

// 0x59e890: the camera goes from where it was to its target; the player's own hand on it goes before for a second.
void Field::stepCamera() {
    if (steering) {
        camera.x = steerX;
        camera.z = steerZ;
    } else if (target == 1 || target == 3 || target == 4 || (target >= 10 && target < 32)) {
        ++cameraCount;
        const auto left = [&](int way) {
            if (cameraCount < 1) return static_cast<float>(way);
            if (cameraCount >= cameraLength) return 0.0f;
            return static_cast<float>(-(cameraCount * way)) / static_cast<float>(cameraLength) + static_cast<float>(way);
        };
        const Vec& at = target == 1   ? hit.at
                        : target == 3 ? pairAt
                        : target == 4 ? discAt
                                      : figures[static_cast<size_t>(target - 10)].at;
        camera.x = at.x + left(toInt(cameraFrom.x - cameraTo.x));
        camera.z = at.z + left(toInt(cameraFrom.z - cameraTo.z));
        camera.y = 0;
    }
    const float x = static_cast<float>(window[10]) - (camera.x / 10.0f + 1300.0f);
    const float y = (static_cast<float>(window[11]) - (1100.0f - camera.z / 10.0f)) - 40.0f;
    // 0x59eca6 to 0x59ed0e, in this order: what is no number stays
    const auto within = [](float v, float least) { return v > 0.0f ? 0.0f : least > v ? least : v; };
    screenX = within(x, static_cast<float>(window[8] - 2601));
    screenY = within(y, static_cast<float>(window[9] - 1101));
    screenX = static_cast<float>(window[6]) + screenX;
    screenY = static_cast<float>(window[7]) + screenY;
}

// 0x5ad2e0
void Field::clearScene() {
    stageAt = {-6000.0f, 0, 3100.0f};
    stageCaught = stageClock = 0;
    stageOn = figures[1].role == 7 && figures[3].role == 7 && figures[5].role == 7;
}

namespace {

struct Cue {
    int length, scene;
};
int endOf(std::span<const int> lengths, size_t index) {
    int end = 0;
    for (size_t i = 0; i <= index; ++i) end += lengths[i];
    return end;
}

// 0x897608, 0x897634, 0x897660 with 0x7aaae4, 0x7aab14, 0x7aab44: what the three do while nothing comes their way.
constexpr std::array<int, 11> kPlayLengths{20, 80, 80, 80, 10, 20, 80, 80, 150, 20, 100};
constexpr std::array<int, 10> kPlayFive{99, 99, 99, 99, 99, 4, 4, 99, 2, 6};
constexpr std::array<int, 10> kPlayThree{4, 3, 4, 99, 99, 99, 99, 5, 2, 6};
constexpr std::array<int, 10> kPlayOne{3, 4, 3, 2, 1, 3, 3, 5, 2, 6};
// 0x89768c, 0x7aab6c: the thing between them when the ball falls into it.
constexpr std::array<int, 11> kStageLengths{50, 4, 3, 3, 3, 4, 4, 6, 6, 6, 9};

}  // namespace

// 0x5ad350: the figures 1, 3 and 5 around something at (-6000, 3100).
void Field::stepScene() {
    if (!stageOn) return;
    Player &one = *players[1], &three = *players[3], &five = *players[5];
    // The place of the ball in fifty steps, by the prediction (+2704).
    const Vec& soon = path[50];
    if (ballState == 2 && hit.flying) {
        const float x = stageAt.x - soon.x, z = stageAt.z - soon.z;
        if (z * z + x * x < 25600.0f && soon.y - stageAt.y < 600.0f) {
            hit.flying = false;
            stageCaught = 1;
            stageCount = 0;
            watch(11, 50, false);
        }
    }
    if (stageCaught != 0) {
        size_t index = 0;
        while (index < kStageLengths.size() && stageCount >= endOf(kStageLengths, index)) ++index;
        stagePicture = static_cast<int>(index);
        if (stageCount == 50) {
            one.setState(10, 0);
            three.setState(4, 0);
            five.setState(4, 0);
            say(121);
            sayLater(122);
            sayLater(123);
        }
        if (50 < stageCount && stageCount == 290 && (!queue.empty() || (line > 119 && line < 124) || host.speaking())) stageCount = 289;
        if (stageCount == 290) request = 7;
        if (++stageCount == 320) {
            stageCaught = 0;
            ballState = 0;
            phase = 3;
            stagePicture = 0;
            watchAnybody();
            one.idle();
            three.idle();
            five.idle();
            for (Flyer& flyer : flyers) flyer.on = false;
        }
    }
    if (one.me().state == 7 && three.me().state == 1 && five.me().state == 1) {
        one.setState(8, 0);
        three.setState(2, 0);
        five.setState(2, 0);
        stageClock = 0;
    }
    if (one.me().state == 8 && three.me().state == 2 && five.me().state == 2) {
        stageClock %= endOf(kPlayLengths, kPlayLengths.size() - 1);
        const auto begin = [&](Player& who, int state, int first, std::span<const int> scenes) {
            const auto put = [&](int scene) {
                who.me().state = 0;
                who.setState(state, 0);
                who.scene = scene;
            };
            if (stageClock == 0) put(first);
            for (size_t i = 0; i < scenes.size(); ++i) {
                if (stageClock == endOf(kPlayLengths, i)) put(scenes[i]);
            }
        };
        begin(one, 8, 0, kPlayOne);
        begin(three, 2, 1, kPlayThree);
        begin(five, 2, 0, kPlayFive);
        ++stageClock;
    }
}

// 0x5ada50: the figures 1 and 3 throw something to each other.
void Field::clearPair() {
    pairOn = figures[1].role == 8 && figures[3].role == 8;
    pairAt = pairOn ? figures[3].at : Vec{};
    pairFrom = pairAt;
    pairFlying = false;
    pairWay = {};
    pairFree = 0;
}

// 0x5adb10
void Field::stepPair() {
    if (!pairOn) return;
    const Figure &one = figures[1], &three = figures[3];
    const bool away = (one.role == 8 && one.state != 11 && one.state != 12) || (three.role == 8 && three.state != 5 && three.state != 6);
    pairFree = away ? 0 : 1;
    if (pairFlying) {
        const float time = static_cast<float>(pairTime);
        const float fall = time * 0.600000024f;
        ++pairTime;
        pairAt.x = pairWay.x * time + pairFrom.x;
        pairAt.y = (pairWay.y * time + pairFrom.y) - static_cast<float>(toInt(fall * time));
        pairAt.z = pairWay.z * time + pairFrom.z;
    }
    if (pairAt.y < 0.0f) pairFlying = false;
}

// 0x5adc20
void Field::clearDisc() {
    discOn = discShown = false;
    discAt = discFrom = {};
    discWay = {2000.0f, 0, 0};
    discSpeed = discClimb = discTime = 0;
    discBounced = false;
    discFilm = 0;
    for (size_t i = kCats; i < kFigures; ++i) {
        if (figures[i].post != 18) continue;
        discOn = discShown = true;
        discAt = discFrom = {-1000.0f, -1000.0f, -1000.0f};
        return;
    }
}

// 0x5adee0
void Field::launchDisc(Vec at, Vec way, int speed) {
    discOn = discShown = true;
    discAt = discFrom = at;
    discWay = way;
    discSpeed = speed;
    discClimb = discTime = 0;
    discBounced = false;
}

// 0x5add20
void Field::stepDisc() {
    if (!discOn) return;
    ++discTime;
    const float time = static_cast<float>(discTime), speed = static_cast<float>(discSpeed);
    const float fall = static_cast<float>(discTime * discTime) * 0.600000024f;
    discAt.x = ((discWay.x * speed * time) / 10.0f) / 1000.0f + discFrom.x;
    discAt.z = ((discWay.z * speed * time) / 10.0f) / 1000.0f + discFrom.z;
    discAt.y = (static_cast<float>((discClimb * discTime) / 10) + discFrom.y) - fall;
    if (0 < toInt(groundAt(toInt(discAt.x), toInt(discAt.z)))) {
        discOn = discShown = false;
        return;
    }
    if (discAt.y < 0.0f) {
        discSpeed = std::max(0, discSpeed - 4 - discClimb / 20);
        discClimb = toInt((static_cast<float>(discClimb) / 10.0f - time * 1.20000005f) * -0.699999988f * 10.0f);
        discTime = 0;
        discAt.y = 0;
        discFrom = discAt;
        discBounced = true;
    }
}

// 0x5a1760: two sounds that go on as long as the camera is near what makes them.
void Field::stepLoops() {
    stepDisc();
    const auto volume = [&](const Vec& at) {
        const int x = toInt(std::abs(static_cast<double>(at.x - camera.x)));
        const int far = std::max(x, toInt(std::abs(static_cast<double>(at.z - camera.z))));
        if (far <= 1500) return 255;
        if (far >= 2000) return 0;
        return toInt(static_cast<float>((1500 - far) * 255) / 500.0f + 255.0f);
    };
    if (discShown) {
        loopA = volume(discAt);
        if (!host.looping(1)) {
            if (0 < loopA) {
                soundRequest = 30;
                soundVolume = loopA;
            }
        } else if (loopA == 0) {
            host.stopLoop(1);
        }
    }
    if (figures[11].present) {
        ++meowWait;
        loopB = volume(figures[11].at);
        if (!host.looping(2)) {
            if (0 < loopB && -1 < meowWait) {
                soundVolume = loopB;
                soundRequest = 38;
                meowWait = random.between(-300, -200);
            }
        } else if (loopB == 0) {
            host.stopLoop(2);
        }
    }
}

// 0x5aece0: four places in front of someone.
void Field::leaveMarks(const Figure& figure) {
    for (Vec& place : marks) {
        place.x = (static_cast<float>(rand() % 400) + figure.at.x) - 200.0f;
        place.y = figure.at.y + 0.0f;
        place.z = (static_cast<float>(rand() % 400) + figure.at.z) - 200.0f;
        const float angle = static_cast<float>(2 - figure.direction) * kQuarter * 0.5f;
        place.x = cosine(angle) * 300.0f + place.x;
        place.z = sine(angle) * 300.0f + place.z;
    }
    marksSet = true;
}

void Field::readAbilities() {
    for (int who = 0; who < kTeam; ++who) {
        for (int what = 0; what < 7; ++what) {
            ability[static_cast<size_t>(who)][static_cast<size_t>(what)] = host.variable(kAbilities + who + 15 * what);
        }
    }
    learned = host.variable(kLearned);
    for (size_t i = 0; i < knownBalls.size(); ++i) knownBalls[i] = host.variable(kKnownBalls + static_cast<int>(i)) != 0;
}

// What was won goes into variables of its own, 9 at most; cPtParameterUp adds it to the abilities.
void Field::writeAbilities() {
    for (int who = 0; who < kTeam; ++who) {
        for (int what = 0; what < 7; ++what) {
            const int gain = kGains + who + 15 * what;
            const int won = ability[static_cast<size_t>(who)][static_cast<size_t>(what)] - host.variable(kAbilities + who + 15 * what);
            host.setVariable(gain, std::clamp(host.variable(gain) + won, 0, 9));
        }
    }
    host.setVariable(kLearned, learned);
    for (size_t i = 0; i < knownBalls.size(); ++i) host.setVariable(kKnownBalls + static_cast<int>(i), knownBalls[i] ? 1 : 0);
}

int Field::drawAbility(const std::array<int, 6>& weights) {
    const int drawn = random.next() % 100;
    int sum = 0;
    for (int i = 0; i < 6; ++i) {
        sum += weights[static_cast<size_t>(i)];
        if (drawn < sum) return i;
    }
    return 6;
}

void Field::spendPoints() {
    static constexpr std::array<std::array<int, 6>, kTeam> kWeights{{{20, 20, 15, 15, 15, 15},
                                                                     {10, 15, 25, 20, 15, 15},
                                                                     {17, 15, 17, 17, 17, 17},
                                                                     {10, 10, 20, 20, 25, 15},
                                                                     {10, 15, 20, 25, 10, 20},
                                                                     {10, 15, 15, 15, 25, 20},
                                                                     {15, 15, 15, 15, 20, 20},
                                                                     {20, 25, 15, 20, 10, 10},
                                                                     {20, 20, 10, 15, 20, 15},
                                                                     {16, 16, 17, 17, 17, 17}}};
    for (size_t who = 0; who < kTeam; ++who) {
        int& sum = points[who];
        switch (who) {
            case 0: sum += hardBalls / 2 + thrownBalls; break;
            case 1: sum += (thrownBalls * 3) / 2; break;
            case 6: sum += counter10 / 2 + thrownBalls; break;
            case 9: sum += (thrownBalls * 9) / 10; break;
            default: sum += thrownBalls; break;
        }
        for (int i = 0; i < sum; ++i) ++ability[who][static_cast<size_t>(drawAbility(kWeights[who]))];
    }
}

// 0x59c390
void Field::step(const Input& in) {
    stepPhase();
    stepBall();
    stepLoops();
    const bool before = obstacle.at.x - 1000.0f <= hit.at.x && hit.at.x <= obstacle.at.x + 1000.0f && hit.at.y <= 1500.0f &&
                        obstacle.at.z <= hit.at.z && hit.at.z <= obstacle.at.z + 1500.0f;
    obstacleAlpha = before ? 128 : 255;
    stepBatter(in);
    for (int i = 0; i < kFigures; ++i) {
        if (figures[static_cast<size_t>(i)].present) players[static_cast<size_t>(i)]->step();
    }
    stepScene();
    stepPair();
    stepCamera();
    stepCount(in);
    if (idleOn == 0) {
        if (idleCount == 0) {
            request = 7;
        } else if (idleCount == 30) {
            watchAnybody();
        }
    }
    ++idleCount;
}

}  // namespace nyan::luca::practice
