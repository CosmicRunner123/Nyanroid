// The batting practice's pictures: see the header. LITBUS_WIN32.exe.

#include "nyan/luca/litbus_practice_scene.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>

namespace nyan::luca::practice {

namespace {

int whole(float value) { return static_cast<int>(value); }

// The slope of the ground below something in the air: 0x5ad1a0's formula; Field has it as groundAt().
float slope(int x, int z) {
    const float d = x < 0 ? static_cast<float>(-x) * 0.5f - static_cast<float>(z) : static_cast<float>(x) * 0.5f - static_cast<float>(z);
    if (x < 0) {
        if (d < 280.0f) return 0;
        return d < 1255.0f ? (d - 280.0f) / 3.0f : 325.0f;
    }
    if (d < 310.0f) return 0;
    if (d < 1240.0f) return (d - 310.0f) / 3.0f;
    if (d < 2260.0f) return 310.0f;
    if (d < 4113.0f) return (930.0f - (d - 2260.0f)) / 3.0f;
    return d < 4523.0f ? -307.666656f : -567.666626f;
}

// Which film the ball has, by its speed: 4 when it rests, then from 3 down to 0 for 400 and more. In 0x59de80.
int ballFilmOf(int speed) {
    float film = 4.0f;
    if (speed != 0) {
        film = 3.0f;
        if (0 < speed) film = speed < 400 ? static_cast<float>(speed * -3) / 400.0f + 3.0f : 0.0f;
    }
    return whole(film);
}

// 0x59c1e0: how small the thrown ball is, 0 to 4, by its distance.
float farnessOf(int depth) {
    if (depth < 2500) return 0;
    if (depth == 2500) return 1.0f;
    if (depth >= 6000) return 4.0f;
    return static_cast<float>(depth * 3 - 7500) / 3500.0f + 1.0f;
}

}  // namespace

// ---- 0x59b100: which parts of the sheet a picture has, and its films

uint32_t Scene::partsOf(int key) {
    switch (key) {
        case 1: return 0x808050;
        case 2: return 0x807fd8;
        case 3: return 0x807f60;
        case 4: return 0x807bd0;
        case 6: return 0x80652c;
        case 7: return 0x80649c;
        case 0x7919: return 0x8080c8;
        case 0x791b: return 0x808140;
        case 0x791c: return 0x80b748;
        case 0x791d: return 0x808158;
        case 0x791e: return 0x8074c0;
        case 0x791f: return 0x80664c;
        case 0x792b: return 0x807a60;
        case 0x792c: return 0x807a00;
        case 0x792d: return 0x8079b8;
        case 0x792e: return 0x806424;
        case 0x792f: return 0x8078c8;
        case 0x7930: return 0x807898;
        case 0x7931: return 0x807868;
        case 0x7932:
        case 0x7933:
        case 0x7934: return 0x8077d8;
        case 0x7935: return 0x807790;
        case 0x7990: return 0x807ed0;
        case 0x79af: return 0x807ea0;
        case 0x79b0: return 0x807a90;
        case 0x79b6: return 0x807b08;
        case 0x79bb: return 0x807760;
        case 0x79bd: return 0x8065bc;
        case 0x79bf: return 0x80b6b8;
        case 0x79c0: return 0x80b640;
        case 0x79c4: return 0x80b550;
        case 0x79c5: return 0x80b4f0;
        case 0x79c6: return 0x80b5b0;
        case 0x79c7:
        case 0x79c8:
        case 0x79c9: return 0x8063ac;
        case 0x79ca: return 0x80b370;
        case 0x79cb: return 0x80acb0;
        case 0x79cc: return 0x80aaf0;
        case 0x79cd: return 0x80a390;
        case 0x79ce: return 0x809f40;
        case 0x79cf: return 0x809d00;
        case 0x79d0: return 0x809bf8;
        case 0x79d1: return 0x809438;
        case 0x79d2: return 0x808be8;
        case 0x79d3: return 0x808678;
        case 0x79d4: return 0x808558;
        case 0x79df: return 0x808420;
        case 0x79e0: return 0x808320;
        default: return key >= 0x79d5 && key <= 0x79de ? 0x807550 : 0;
    }
}

uint32_t Scene::filmOf(int key, int film) const {
    const auto table = [key]() -> uint32_t {
        switch (key) {
            case 0x791b: return 0x76a1ac;
            case 0x791c: return 0x80b730;
            case 0x791e:
            case 0x79df: return 0x76a1b4;
            case 0x792b: return 0x76a1a8;
            case 0x792c: return 0x76a188;
            case 0x792d: return 0x76a180;
            case 0x792e: return 0x76a17c;
            case 0x792f: return 0x76a178;
            case 0x7930: return 0x76a148;
            case 0x7931: return 0x76a108;
            case 0x7932:
            case 0x7933:
            case 0x7934: return 0x76a078;
            case 0x7935: return 0x7697e8;
            case 0x79bb: return 0x7696bc;
            case 0x79ca: return 0x76a200;
            case 0x79cb: return 0x76a1f8;
            case 0x79cc: return 0x76a1f4;
            case 0x79cd: return 0x76a1e8;
            case 0x79ce: return 0x76a1e0;
            case 0x79cf: return 0x76a1d4;
            case 0x79d0: return 0x76a1d0;
            case 0x79d1: return 0x76a1cc;
            case 0x79d2: return 0x76a1c8;
            case 0x79d3: return 0x76a1c4;
            case 0x79d4: return 0x76a1bc;
            case 0x79e0: return 0x76a1b0;
            default: return key >= 0x79d5 && key <= 0x79de ? 0x769628 : 0;
        }
    }();
    return table ? exe_.u32(table + static_cast<uint32_t>(film) * 4) : 0;
}

// ---- what is done to a picture

// 0x59be40: some keys are numbers of its own for parts of one sheet; the pictures of the field get the light of the day.
void Scene::make(int offset, int key) {
    Sprite& s = at(offset);
    const int serial = s.serial + 1, films = s.films;
    s = Sprite{};
    s.serial = serial;
    s.films = films;
    s.key = key;
    s.picture = key >= 1 && key <= 3 ? 0x7929 : key == 4 || key == 0x79b6 ? 0x7921 : key == 6 || key == 7 ? 0x7937 : key;
    if ((key >= 0x791c && key <= 0x791e) || (key >= 0x792b && key <= 0x7931 && key != 0x792e) || (key >= 0x79ca && key <= 0x79e0))
        s.light = f_.light == 1 || f_.light == 2 ? f_.light : 0;
    if (partsOf(key)) cell(offset, 0);
}

void Scene::place(int offset, float x, float y) {
    at(offset).x[0] = x;
    at(offset).y[0] = y;
}
void Scene::placeWhole(int offset, float x, float y) { place(offset, static_cast<float>(whole(x)), static_cast<float>(whole(y))); }
void Scene::lift(int offset, float height) { at(offset).y[2] = static_cast<float>(whole(height)); }

void Scene::part(Sprite& s, uint32_t address) {
    const auto number = [&](uint32_t i) { return static_cast<float>(static_cast<int16_t>(exe_.u16(address + 2 * i))); };
    s.anchorX = number(0);
    s.anchorY = number(1);
    s.u = number(2);
    s.v = number(3);
    s.width = s.w = number(4);
    s.height = s.h = number(5);
    ++s.cells;
}

void Scene::cell(int offset, int which) {
    Sprite& s = at(offset);
    if (!s.picture) return;
    if (!s.parts) s.parts = partsOf(s.key);
    if (!s.parts) return;
    s.shown = true;
    part(s, s.parts + static_cast<uint32_t>(which * 12));
}

void Scene::play(int offset, int film) {
    Sprite& s = at(offset);
    if (!s.picture || !partsOf(s.key)) return;
    s.parts = partsOf(s.key);
    s.next = s.again = filmOf(s.key, film);
    ++s.films;
}

void Scene::playOnce(int offset, int film) {
    Sprite& s = at(offset);
    if (!s.picture || !partsOf(s.key)) return;
    s.parts = partsOf(s.key);
    s.next = filmOf(s.key, film);
    s.again = 0;
    s.goesAtEnd = false;
    ++s.films;
    // Its first part is there at once, but not yet the point it hangs from.
    if (const int first = static_cast<int16_t>(exe_.u16(s.next)); first >= 0) {
        const float x = s.anchorX, y = s.anchorY;
        part(s, s.parts + static_cast<uint32_t>((s.first + first) * 12));
        s.anchorX = x;
        s.anchorY = y;
    }
}

void Scene::playOnceAndGo(int offset, int film) {
    playOnce(offset, film);
    at(offset).goesAtEnd = true;
}

void Scene::stop(int offset) {
    Sprite& s = at(offset);
    s.next = s.again = s.parts = 0;
    ++s.films;
}

void Scene::ballFilm(int offset, int which) {
    at(offset).parts = 0x80b748;
    at(offset).next = at(offset).again = exe_.u32(0x80b730 + static_cast<uint32_t>(which) * 4);
    ++at(offset).films;
}

void Scene::squeeze(int offset) {
    at(offset).rgb = 0;
    at(offset).alpha = 0x50;
    at(offset).squeezed = true;
}

// ---- where a point is seen

Scene::Spot Scene::fromAbove(int x, int height, int z, int ground) {
    return {static_cast<float>(x / 10 + 1300), static_cast<float>(1100 - z / 10), 0, static_cast<float>(-height / 10), static_cast<float>(-ground / 10)};
}

// The camera stands 2000 high, 1000 behind the plate, looking down by 25 degrees. The exe multiplies its matrices out by hand; the
// order of the sums is its own.
Scene::Spot Scene::fromBehind(float x, float height, float z, float other, bool cut) {
    static const float c = static_cast<float>(std::cos(-0.4363323152065277)), s = static_cast<float>(std::sin(-0.4363323152065277));
    const float dx = x + 0.0f, dz = z - 1000.0f;
    const float depth = s * -2000.0f + c * dz;
    Spot spot;
    spot.depth = depth;
    spot.x = dx * 850.0f / depth + 1014.0f;
    spot.y = 115.0f - (c * -2000.0f + -s * dz) * 400.0f / depth;
    const auto above = [&](float h) { return (c * (h - 2000.0f) + -s * dz) * 400.0f / (s * (h - 2000.0f) + c * dz); };
    const float up = above(height);
    spot.height = (115.0f - (cut ? static_cast<float>(whole(up)) : up)) - spot.y;
    spot.shade = (115.0f - above(other)) - spot.y;
    return spot;
}

// ---- 0x59d330

void Scene::setUp() {
    // In 0x595f20; not seen before a mark is set.
    for (int i = 0; i < 4; ++i) {
        Sprite& s = at(0xe44 + 4 * i);
        s = Sprite{};
        s.serial = 1;
        s.picture = s.key = 0x792c;
    }
    // 0x59d250: what is behind the batter.
    make(0xc68, f_.noScore ? (f_.light != 0) + 0x798d : f_.light == 1 ? 0x798b : f_.light == 2 ? 0x798c : 0x798a);
    at(0xc68).shown = true;
    // The field from above, a part of it as large as its window.
    make(0xc70, f_.light + 0x7992);
    at(0xc70).smooth = at(0xc70).shown = true;
    make(0xd18, f_.light + 0x7997);
    place(0xd18, 0, 0x275);
    at(0xd18).shown = true;
    setUpBalls();
    make(0xd20, f_.light + 0x79c7);
    place(0xd20, -6400, 0);
    at(0xd20).shown = true;
    setUpFigures();
    // 0x5a1160, 0x5a14f0: the ball of the two, the disc.
    for (const int slot : {0xd24, 0xcb0, 0xd28, 0xcb4}) {
        const bool pair = slot == 0xd24 || slot == 0xcb0;
        make(slot, 0x791c);
        play(slot, pair ? 2 : 0);
        if (pair) at(slot).first = 2;
        if (slot < 0xd00) squeeze(slot);
        at(slot).shown = false;
    }
    // 0x5a3dd0
    make(0xd2c, 0x79c6);
    make(0xd30, 0x79c4);
    make(0xd34, 0x79c4);
    make(0xd38, 0x79c5);
    for (const int slot : {0xd2c, 0xd30, 0xd34, 0xd38}) at(slot).shown = false;
    setUpBoard();
    for (const int slot : {0xfe4, 0xfe8}) {
        make(slot, 0x7991);
        at(slot).width = static_cast<float>(screenWidth);
        at(slot).height = static_cast<float>(screenHeight);
        at(slot).shown = false;
    }
}

// 0x59da80: the thrown ball and its shadow, the one in the field and its shadow.
void Scene::setUpBalls() {
    for (const int slot : {0xc80, 0xc7c, 0xd10, 0xca0}) {
        make(slot, 0x791c);
        play(slot, 0);
        if (slot == 0xc80 || slot == 0xd10) at(slot).smooth = true;
        else squeeze(slot);
        at(slot).shown = false;
    }
}

void Scene::setUpFigures() {
    // 0x59f000, 0x59f7e0: pitcher and batter as they are seen from behind the plate, their shadows.
    make(0xc74, 0x7990);
    at(0xc74).alpha = 0x80;
    make(0xc8c, 0x79ca);
    for (const int slot : {0xc90, 0xc88}) {
        place(slot, 0, 0);
        at(slot).shown = false;
    }
    make(0xc98, f_.shown ? 0x791e : 0x791d);
    make(0xc78, 0x7990);
    cell(0xc78, 9);
    at(0xc78).alpha = 0x80;
    // 0x5a4800
    for (int i = 0; i < kFigures; ++i) {
        static constexpr std::array<int, 13> kKeys{0x79ca, 0x79cb, 0x79cc, 0x79cd, 0x79ce, 0x79cf, 0x79d0, 0x79d1, 0x79d2, 0x79d3, 0x79d4, 0x79df, 0x79e0};
        const int figure = 0xd94 + 4 * i, shadow = 0xcb8 + 4 * i;
        const int cat = i < kCats ? 0 : f_.order[static_cast<size_t>(i - kCats)];
        make(figure, i < kCats ? kKeys[static_cast<size_t>(i)] : cat >= 0 && cat <= 9 ? 0x79d5 + cat : 0x79d5);
        at(figure).shown = false;
        make(shadow, 0x7990);
        at(shadow).alpha = 0x80;
        cell(shadow, i == 5 || i == 6 || i == 11 ? 10 : i == 12 ? 11 : 0);
        if (i != 5 && i != 6 && i != 11 && i != 12) at(shadow).shown = false;
        for (const int slot : {0xdec + 4 * i, 0xd3c + 4 * i}) {
            place(slot, 0, 0);
            at(slot).shown = false;
        }
    }
}

void Scene::setUpBoard() {
    // 0x5a1bb0: how many throws are left.
    make(0xe54, 0x79b1);
    make(0xe58, 0x79b3);
    make(0xe5c, 0x79b0);
    make(0xe60, 0x79b0);
    place(0xe54, 0x3da, 0x27e);
    place(0xe58, 0x485, 0x27e);
    place(0xe5c, 0x42e, 0x273);
    place(0xe60, 0x456, 0x273);
    for (const int slot : {0xe54, 0xe58, 0xe5c, 0xe60}) at(slot).shown = f_.leftOn;
    // How fast it was.
    make(0xe64, 0x79c0);
    place(0xe64, 0x3ca, 400);
    make(0xe68, 0x79be);
    place(0xe68, 0x3ca, 0x1aa);
    for (const int slot : {0xe6c, 0xe70, 0xe74}) {
        make(slot, 0x79bf);
        place(slot, 0x3ca, 0x1aa);
        at(slot).shown = false;
    }
    at(0xe64).shown = at(0xe68).shown = false;
    // Strikes, balls, outs.
    if (f_.countOn) {
        make(0xe7c, f_.shown ? 0x79ba : 0x79b9);
        place(0xe7c, 0x319, 0x21a);
        at(0xe7c).shown = true;
        const auto lamps = [&](int slot, int count, float y, int colour) {
            for (int i = 0; i < count - 1; ++i) {
                const float x = static_cast<float>(0x330 + 10 * i);
                make(slot - 0x3c + 4 * i, 0x79bb);
                place(slot - 0x3c + 4 * i, x, y);
                cell(slot - 0x3c + 4 * i, 3);
                make(slot + 4 * i, 0x79bb);
                place(slot + 4 * i, x, y);
                at(slot + 4 * i).first = colour;
                at(slot + 4 * i).shown = false;
            }
        };
        lamps(0xebc, f_.strikesEnd, 0x231, 0);
        lamps(0xecc, f_.ballsEnd, 0x223, 1);
        lamps(0xeec, f_.outsEnd, 0x23f, 2);
    }
    make(0xe78, 0x79c2);
    place(0xe78, 0, 0x278);
    at(0xe78).shown = true;  // 0x5a2836; drawn only while the ball is held
    // Hits in a row.
    const int x = f_.window[4] + 0x381;
    make(0xefc, 0x792a);
    place(0xefc, static_cast<float>(x + 0x8e), 0x17f);
    at(0xefc).shown = false;
    for (int i = 0; i < 3; ++i) {
        make(0xf00 + 4 * i, 1 + i);
        place(0xf00 + 4 * i, static_cast<float>(x + 0x7c), 0x177);
    }
    make(0xf0c, 0x791f);
    place(0xf0c, 0x16c, 0x118);
    at(0xf0c).shown = false;
    // 0x5a35e0: the map.
    make(0xf10, 0x79ae);
    place(0xf10, 0x393, 0x47);
    at(0xf10).shown = true;
    for (const int slot : {0xf14, 0xf18}) {
        make(slot, 0x79af);
        at(slot).smooth = true;
        at(slot).shown = false;
    }
    for (int i = 0; i < kFigures; ++i) {
        const int slot = 0xf20 + 4 * i;
        make(slot, 0x79af);
        at(slot).smooth = true;
        at(slot).shown = false;
        if (i == 9) {
            cell(slot, 1);
        } else if (i <= 8 || i == 12) {
            cell(slot, 3);
        } else {
            cell(slot, 0);
            at(slot).rgb = 0xffff00;
            at(slot).alpha = 0x80;
        }
    }
}

// ---- 0x59d6f0

// 0x59de80
void Scene::stepPitch() {
    Sprite &ball = at(0xc80), &shadow = at(0xc7c), &hit = at(0xd10), &hitShadow = at(0xca0);
    if (f_.ballState == 0) {
        ball.shown = shadow.shown = hit.shown = hitShadow.shown = false;
        f_.hit.at = {};
    } else if (f_.ballState == 1 || f_.ballState == 2) {
        const ThrownBall& thrown = f_.thrown;
        ball.shown = shadow.shown = thrown.seen;
        if (thrown.seen) {
            const Spot spot = fromBehind(thrown.at.x, thrown.at.y, thrown.at.z, std::bit_cast<float>(thrown.spare));
            farness = farnessOf(whole(spot.depth));
            const float x = static_cast<float>(f_.window[4]) + spot.x, y = static_cast<float>(f_.window[5]) + spot.y;
            place(0xc80, x, y);
            place(0xc7c, x, y);
            if (thrown.alpha > -1) ball.alpha = static_cast<uint8_t>(thrown.alpha);
            lift(0xc80, spot.height);
            lift(0xc7c, spot.shade);
            shadow.first = whole(farness);
            ball.depth = whole(shadow.y[0]);
            if (const int size = ballFilmOf(thrown.speed); size != f_.thrown.film) {
                f_.thrown.film = size;
                ballFilm(0xc80, size);
                ballFilm(0xc7c, size);
            }
        }
        hit.shown = hitShadow.shown = f_.hit.seen;
        if (f_.hit.resting && hitShadow.shown) hitShadow.shown = false;
        if (f_.hit.seen) {
            f_.groundHeight = slope(whole(f_.hit.at.x), whole(f_.hit.at.z));
            const float height = f_.hit.at.y;
            const Spot spot{f_.hit.at.x / 10.0f + 1300.0f, 1100.0f - f_.hit.at.z / 10.0f, 0, -(height / 10.0f), -(f_.groundHeight / 10.0f)};
            const int high = whole(height);
            const float small = high <= 0 ? 2.0f : high < 3000 ? static_cast<float>(high * -2) / 3000.0f + 2.0f : 0.0f;
            const int dark = whole(high <= 0 ? 80.0f : high < 3000 ? static_cast<float>(high * -30) / 3000.0f + 80.0f : 50.0f);
            place(0xd10, f_.screenX + spot.x, f_.screenY + spot.y);
            place(0xca0, f_.screenX + spot.x, f_.screenY + spot.y);
            lift(0xd10, spot.height);
            lift(0xca0, spot.shade);
            hit.depth = whole(hitShadow.y[0]);
            if (f_.hit.alpha > -1) hit.alpha = static_cast<uint8_t>(f_.hit.alpha);
            hitShadow.alpha = static_cast<uint8_t>(dark);
            if (f_.hit.film != 5) {
                // Higher is larger: what it shows is cut down by up to 4 of 13 parts.
                hit.first = 0;
                const float size = (13.0f - small * 2.0f) / 13.0f;
                hit.width = hit.w * size;
                hit.height = hit.h * size;
                hit.x[3] = (hit.w - hit.width) * 0.5f;
                hit.y[3] = (hit.h - hit.height) * 0.5f;
                hitShadow.first = whole(small);
            }
            const int size = f_.hit.resting ? 5 : ballFilmOf(f_.hit.speed);
            if (size != f_.hit.film) {
                f_.hit.film = size;
                if (size == 5) {
                    hit.first = hitShadow.first = 0;
                    playOnceAndGo(0xd10, 5);
                    playOnceAndGo(0xca0, 5);
                } else {
                    ballFilm(0xd10, size);
                    ballFilm(0xca0, size);
                }
            }
        }
    }
    if (!f_.hit.rolled) return;
    f_.hit.rolled = false;
    // Where it hits the ground.
    f_.groundHeight = slope(whole(f_.hit.at.x), whole(f_.hit.at.z));
    const Vec& at3 = f_.hit.at;
    const Spot spot{at3.x / 10.0f + 1300.0f, 1100.0f - at3.z / 10.0f, 0, -(at3.y / 10.0f), -(f_.groundHeight / 10.0f)};
    if (f_.light >= 0 && f_.light <= 2) {
        static constexpr std::array<int, 3> kDust{0x7932, 0x7934, 0x7933};
        make(0xd14, kDust[static_cast<size_t>(f_.light)]);
    }
    place(0xd14, f_.screenX + spot.x, f_.screenY + spot.y);
    lift(0xd14, spot.height);
    at(0xd14).shown = true;
    playOnceAndGo(0xd14, 0);
}

// 0x5a1970: the disc.
void Scene::stepSecond() {
    Sprite &disc = at(0xd28), &shadow = at(0xcb4);
    disc.shown = shadow.shown = f_.discShown;
    if (!f_.discShown) return;
    const float x = f_.discAt.x / 10.0f + 1300.0f, y = 1100.0f - f_.discAt.z / 10.0f;
    place(0xd28, f_.screenX + x, f_.screenY + y);
    place(0xcb4, f_.screenX + x, f_.screenY + y);
    lift(0xd28, -(f_.discAt.y / 10.0f));
    lift(0xcb4, 0);
    disc.first = shadow.first = 2;
    if (const int size = ballFilmOf(f_.discSpeed); size != f_.discFilm) {
        f_.discFilm = size;
        ballFilm(0xd28, size);
        ballFilm(0xcb4, size);
    }
}

// 0x5a4030
void Scene::stepExtras() {
    const auto put = [&](int slot, const Vec& v, int which) {
        f_.groundHeight = slope(whole(v.x), whole(v.z));
        const Spot spot = fromAbove(whole(v.x), whole(v.y), whole(v.z), whole(f_.groundHeight));
        place(slot, spot.x + f_.screenX, spot.y + f_.screenY);
        lift(slot, spot.height);
        cell(slot, which);
    };
    at(0xd2c).shown = f_.stageOn;
    if (!f_.stageOn) return;
    put(0xd2c, f_.stageAt, f_.stagePicture);
    for (int i = 0; i < 3; ++i) {
        const Field::Flyer& flyer = f_.flyers[static_cast<size_t>(i)];
        at(0xd30 + 4 * i).shown = flyer.on;
        if (flyer.on) put(0xd30 + 4 * i, flyer.at, flyer.picture);
    }
}

// The sign over a head. 0x5a55a0, 0x59f220: the slots of what stays and of what bursts.
int Scene::effect(int slot, int key, bool film) {
    make(slot, key);
    if (film) play(slot, 0);
    else playOnceAndGo(slot, 0);
    at(slot).shown = true;
    return slot;
}

// 0x59f220: the pitcher as the batter sees him.
void Scene::stepPlayer() {
    const Figure& figure = f_.figures[0];
    Sprite& s = at(0xc8c);
    s.shown = figure.shown;
    if (!figure.shown) return;
    const Vec v{static_cast<float>(whole(figure.at.x)), static_cast<float>(whole(figure.at.y)), static_cast<float>(whole(figure.at.z))};
    const Spot spot = fromBehind(v.x, v.y, v.z, v.y, true);
    if (figure.markSet) {
        switch (figure.mark) {
            case 0:
                stop(0xc90);
                stop(0xca0);
                at(0xc90).shown = at(0xca0).shown = false;
                break;
            case 1: effect(0xc90, 0x792b, true); break;
            case 3: effect(0xc88, 0x792d, false); break;
            case 5: effect(0xc88, 0x792f, false); break;
            case 8:
                effect(0xc88, 0x792d, false);
                playOnceAndGo(0xc88, 1);
                break;
            default: break;
        }
    }
    const float x = static_cast<float>(f_.window[4]) + spot.x, y = static_cast<float>(f_.window[5]) + spot.y;
    placeWhole(0xc8c, x, y);
    placeWhole(0xc74, x, y + 3.0f);
    placeWhole(0xc90, x, y);
    placeWhole(0xc88, x, y);
    lift(0xc8c, spot.height);
    lift(0xc74, spot.shade);
    lift(0xc90, spot.height);
    lift(0xc88, spot.height);
    s.shown = true;
    part(s, 0x80b370 + static_cast<uint32_t>(figure.still * 12));
    s.mirrored = figure.stillScale < 0;
}

// 0x5a0f50: the batter.
void Scene::stepCatcher() {
    if (f_.batterSet) {
        f_.batterSet = false;
        at(0xc98).shown = true;
        part(at(0xc98), 0x808158 + static_cast<uint32_t>(f_.batterPicture * 12));
    }
    if (f_.batterStillSet) {
        f_.batterStillSet = false;
        playOnce(0xc98, f_.batterStill);
    }
    const Spot spot = fromBehind(f_.batter.x, f_.batter.y, f_.batter.z, 0);
    const float x = static_cast<float>(f_.window[4]) + spot.x, y = static_cast<float>(f_.window[5]) + spot.y;
    placeWhole(0xc98, x, y);
    placeWhole(0xc78, x, y);
    lift(0xc98, spot.height);
    lift(0xc78, spot.shade);
}

// 0x5a55a0
void Scene::stepFigure(int who) {
    Figure& figure = f_.figures[static_cast<size_t>(who)];
    const int body = 0xd94 + 4 * who, shadow = 0xcb8 + 4 * who, sign = 0xdec + 4 * who, burst = 0xd3c + 4 * who;
    at(body).shown = at(shadow).shown = figure.shown;
    if (!figure.shown) return;
    const int px = whole(figure.at.x), pz = whole(figure.at.z);
    f_.groundHeight = slope(px, pz);
    const Spot spot = fromAbove(px, whole(figure.at.y), pz, whole(f_.groundHeight));
    const float x = spot.x + f_.screenX, y = spot.y + f_.screenY;
    for (const int slot : {body, shadow, sign, burst}) place(slot, x, y);
    lift(body, spot.height);
    lift(shadow, spot.shade);
    lift(sign, spot.height);
    lift(burst, spot.height);
    at(body).depth = whole(at(shadow).y[0] - at(body).anchorY / 3.0f);
    at(burst).depth = at(body).depth;
    if (who < kTeam) placeWhole(shadow, static_cast<float>(whole(x)), static_cast<float>(whole(y) + (who == 6 ? 0 : 3)));  // 0x59b9a0
    if (figure.stillSet) {
        figure.stillSet = false;
        stop(body);
        cell(body, figure.still);
        at(body).mirrored = figure.stillScale < 0;
    }
    if (figure.rowSet) {
        figure.rowSet = false;
        at(body).first = static_cast<int16_t>(figure.rowFrom);
        play(body, figure.row);
        at(body).mirrored = figure.rowScale < 0;
    }
    if (figure.markSet) {
        figure.markSet = false;
        switch (figure.mark) {
            case 0:
                stop(sign);
                stop(burst);
                at(sign).shown = at(burst).shown = false;
                break;
            case 1: effect(sign, 0x792b, true); break;
            case 3:
            case 8: effect(burst, 0x792d, false); break;
            case 4: effect(sign, 0x792e, false); break;
            case 5: effect(burst, 0x792f, false); break;
            case 6: effect(sign, 0x7930, false); break;
            case 7: effect(sign, 0x7931, false); break;
            case 9: effect(sign, 0x7935, false); break;
            default: break;
        }
        for (const int slot : {sign, burst}) {
            place(slot, x, y);
            lift(slot, spot.height);
        }
    }
    cell(shadow, who == 5 || who == 6 || who == 11 ? 10 : who == 12 ? 11 : figure.glove);
}

// 0x59ed60: the shade at the lower edge; and the height of the ground below the ball.
void Scene::stepShade() {
    place(0xd18, f_.screenX, f_.screenY + 629.0f);
    f_.groundHeight = slope(whole(f_.hit.at.x), whole(f_.hit.at.z));
}

// 0x5a2e40
void Scene::stepBoard() {
    if (f_.leftOn) {
        cell(0xe5c, f_.throwsLeft / 10);
        cell(0xe60, f_.throwsLeft % 10);
    }
    if (f_.speedB) {
        f_.speedB = false;
        if (f_.speedA) {
            static constexpr std::array<int, 9> kNames{2, 1, 4, 3, 5, 6, 7, 8, 0};
            cell(0xe64, f_.ballKind >= 0 && f_.ballKind < 9 ? kNames[static_cast<size_t>(f_.ballKind)] : 2);
            speed = f_.shownSpeed;
            if (f_.special) {
                cell(0xe64, 9);
                if (f_.specialBall == 8) speed = -1;
            }
        }
        speedCount = 0x12;
        speedShown = f_.speedA;
    }
    if (f_.countB) {
        const auto lamps = [&](int slot, int count, int on, bool& set) {
            for (int i = 0; i < count; ++i) at(slot + 4 * i).shown = i < on;
            if (set) {
                set = false;
                if (on > 0) playOnce(slot + 4 * (on - 1), 0);
            }
        };
        lamps(0xebc, 4, f_.strikes, f_.strikeSet);
        lamps(0xecc, 8, f_.balls, f_.ballSet);
        lamps(0xeec, 3, f_.outs, f_.outSet);
    }
    if (f_.comboA) {
        f_.comboA = false;
        comboShown = f_.comboB;
        comboCount = 6;
        if (f_.comboB) combo = f_.combo;
    }
    Sprite& result = at(0xf0c);
    if (f_.resultFlag) cell(0xf0c, f_.resultPicture);
    // 0x59c020, in every picture, so that its place wanders off to the left. -65536 means the middle (0x4533f0): it comes back there.
    {
        const int x = whole(result.x[0]), y = whole(result.y[0]), next = x + (f_.resultSet ? 20 : -20);
        place(0xf0c, next == -0x10000 ? (static_cast<float>(screenWidth) - result.width) * 0.5f : static_cast<float>(next), static_cast<float>(y));
        result.slideX = x;
        result.slideY = y;
        ++result.slides;
        result.comes = !f_.resultSet;
        if (result.comes) result.shown = true;
        ++result.fades;
    }
    if (f_.marksSet) {
        f_.marksSet = false;
        for (int i = 0; i < 4; ++i) {
            playOnceAndGo(0xe44 + 4 * i, 0);
            at(0xe44 + 4 * i).alpha = 0xc0;
            at(0xe44 + 4 * i).shown = true;
        }
    }
    for (int i = 0; i < 4; ++i) {
        const Vec& mark = f_.marks[static_cast<size_t>(i)];
        // 0x5a33c0 takes the mark's height for its z. The ball's next step has this ground.
        f_.groundHeight = slope(whole(mark.x), whole(mark.y));
        const Spot spot = fromAbove(whole(mark.x), whole(mark.y), whole(mark.z), whole(f_.groundHeight));
        place(0xe44 + 4 * i, spot.x + f_.screenX, spot.y + f_.screenY);
    }
}

// 0x5a3a40
void Scene::stepMap() {
    if (!f_.plates) return;
    const auto put = [&](int slot, const Vec& v) {
        const int x = whole(v.x), z = whole(v.z);
        const float mx = x <= -20000 ? 496.0f : x >= 20000 ? 896.0f : static_cast<float>((x + 20000) * 400) / 40000.0f + 496.0f;
        const float my = z <= -15000 ? 285.0f : z >= 15000 ? -15.0f : static_cast<float>((-15000 - z) * 300) / 30000.0f + 285.0f;
        place(slot, mx * 200.0f / 160.0f + 146.0f, my * 100.0f / 80.0f + 28.0f);
    };
    at(0xf10).shown = true;
    at(0xf14).shown = false;
    if (f_.ballState == 1 || f_.ballState == 2) {
        if (f_.hit.seen) put(0xf14, f_.hit.at);
        at(0xf14).shown = f_.hit.seen;
    }
    if (f_.discOn) {
        if (f_.discShown) put(0xf18, f_.discAt);
        at(0xf18).shown = f_.discShown;
    }
    for (int i = 0; i < kFigures; ++i) {
        const Figure& figure = f_.figures[static_cast<size_t>(i)];
        if (figure.shown) put(0xf20 + 4 * i, figure.at);
        at(0xf20 + 4 * i).shown = figure.shown;
    }
}

// ---- 0x598be0

std::array<int, 4> Scene::rectangle(Clip clip) const {
    switch (clip) {
        case Clip::Pitch: return {f_.window[0], f_.window[1], f_.window[2], f_.window[3]};
        case Clip::Field: return {f_.window[6], f_.window[7], f_.window[8], f_.window[9]};
        case Clip::Map: return {0x300, 0x1e, 0x1fd, 0xa4};
        default: return {0, 0, screenWidth, screenHeight};
    }
}

void Scene::draw(int offset, Clip clip) {
    if (at(offset).picture) drawn.push_back({offset, clip, at(offset)});
}

// 0x598160: they are put into rows by where they stand; within one the first comes first.
void Scene::sort(int offset) {
    const Sprite& s = at(offset);
    if (!s.picture || !s.shown) return;
    const float foot = s.depth != 0 ? s.y[2] + static_cast<float>(s.depth) + 100.0f : s.y[0] + s.y[2] + 100.0f;
    const int row = whole(foot);
    if (row >= 0 && row < static_cast<int>(rows_.size())) rows_[static_cast<size_t>(row)].push_back(offset);
}

void Scene::drawSorted(Clip clip) {
    for (std::vector<int>& row : rows_) {
        for (const int offset : row) draw(offset, clip);
        row.clear();
    }
}

// 0x5982b0
void Scene::drawSpeed() {
    Sprite &name = at(0xe64), &plate = at(0xe68);
    const auto below = [&] {
        name.y[2] = 17.0f;
        draw(0xe64, Clip::None);
        name.y[2] = 0.0f;
    };
    if (speedCount == 0) {
        if (!speedShown) return;
        name.rgb = plate.rgb = 0xffffff;
        name.alpha = plate.alpha = 255;
        draw(0xe64, Clip::None);
        draw(0xe68, Clip::None);
        if (speed == -1) return below();
        for (const int slot : {0xe6c, 0xe70, 0xe74}) draw(slot, Clip::None);
        return;
    }
    --speedCount;
    int x = speedCount * 100 / 0x12, alpha = 0xff - speedCount * 0xff / 0x12;
    if (!speedShown) {
        x = 100 - x;
        alpha = 0xff - alpha;
    }
    const auto show = [&](int slot, int by) {
        Sprite& s = at(slot);
        s.x[2] = static_cast<float>(by);
        s.alpha = static_cast<uint8_t>(alpha);
        s.rgb = 0xffffff;
        s.shown = true;
        draw(slot, Clip::None);
    };
    show(0xe64, x);
    if (speed == -1) {
        below();
        show(0xe68, x + 0x62);
        return;
    }
    std::string digits = std::to_string(speed);
    show(0xe68, x + (static_cast<int>(digits.size()) * 15 + 4) * 2);
    digits.resize(3);
    for (int i = 0; i < 3; ++i) {
        const int slot = 0xe6c + 4 * i;
        if (const char digit = digits[static_cast<size_t>(i)]) {
            cell(slot, digit - '0');
            show(slot, x + 30 * i);
        } else {
            at(slot).shown = false;
        }
    }
}

// 0x5987f0: one picture for each of three colours, drawn again for each digit.
void Scene::drawCombo() {
    if (combo <= 1) return;
    int x = 0, alpha = 255;
    const bool changes = comboCount != 0;
    if (changes) {
        --comboCount;
        x = comboCount * 30 / 6;
        alpha = 0xff - comboCount * 0xff / 6;
        if (!comboShown) {
            x = 30 - x;
            alpha = 0xff - alpha;
        }
    } else if (!comboShown) {
        return;
    }
    const std::string digits = std::to_string(combo);
    const int slot = 0xf00 + 4 * std::min(combo / 5, 2);
    if (changes) {
        at(0xefc).x[2] = static_cast<float>(x);
        for (const int each : {0xefc, slot}) {
            at(each).alpha = static_cast<uint8_t>(alpha);
            at(each).rgb = 0xffffff;
            at(each).shown = true;
        }
    }
    draw(0xefc, Clip::None);
    x -= 42 * (static_cast<int>(digits.size()) - 1);
    for (const char digit : digits) {
        cell(slot, digit - '0');
        at(slot).x[2] = static_cast<float>(x);
        draw(slot, Clip::None);
        x += 42;
    }
}

// 0x598be0, from the clip window of the pitch on; the page itself draws what lies behind and on top of it.
void Scene::step() {
    drawn.clear();
    // 0x5a6af0 has done this to the pictures themselves.
    at(0xfe4).shown = f_.curtain.shown;
    at(0xfe4).alpha = static_cast<uint8_t>(f_.curtain.alpha);
    at(0xfe8).shown = f_.blink.shown;
    at(0xfe8).alpha = static_cast<uint8_t>(f_.blink.alpha);
    rows_.resize(static_cast<size_t>(screenHeight + 100));
    draw(0xc68, Clip::None);
    for (const int slot : {0xc78, 0xc74, 0xc7c, 0xc88, 0xc8c, 0xc90}) draw(slot, Clip::Pitch);
    if (Sprite& ball = at(0xc80); ball.picture) {
        const int first = ball.first;
        if (first <= 4) {
            ball.first = 0;
            const float size = (13.0f - farness * 2.0f) / 13.0f;
            ball.width = ball.w * size;
            ball.height = ball.h * size;
            ball.x[3] = (ball.w - ball.width) * 0.5f;
            ball.y[3] = (ball.h - ball.height) * 0.5f;
        } else {
            ball.x[3] = ball.y[3] = 0;
        }
        sort(0xc80);
    }
    for (const int slot : {0xc94, 0xc98, 0xc9c}) sort(slot);
    drawSorted(Clip::Pitch);
    // The field: its picture is moved below the window.
    place(0xc70, f_.screenX, f_.screenY);  // the end of 0x59e890
    Sprite& ground = at(0xc70);
    ground.x[1] = static_cast<float>(f_.window[6]) - ground.x[0] - 4.0f;
    ground.y[1] = static_cast<float>(f_.window[7]) - ground.y[0] - 4.0f;
    ground.u = ground.x[1];
    ground.v = ground.y[1];
    ground.width = ground.w = static_cast<float>(f_.window[8] + 8);
    ground.height = ground.h = static_cast<float>(f_.window[9] + 8);
    draw(0xc70, Clip::Field);

    stepPitch();
    stepSecond();
    stepExtras();
    {  // 0x59ef10
        const Obstacle& obstacle = f_.obstacle;
        const Spot spot = fromAbove(whole(obstacle.at.x), whole(obstacle.at.y), whole(obstacle.at.z), whole(obstacle.at.y));
        place(0xd20, spot.x + f_.screenX, spot.y + f_.screenY);
        lift(0xd20, spot.height);
        if (f_.obstacleAlpha > -1) at(0xd20).alpha = static_cast<uint8_t>(f_.obstacleAlpha);
        at(0xd20).shown = true;
    }
    stepPlayer();
    stepCatcher();
    for (int i = 0; i < kFigures; ++i) stepFigure(i);
    {  // 0x5a1380
        Sprite &ball = at(0xd24), &shadow = at(0xcb0);
        ball.shown = shadow.shown = f_.pairFlying;
        if (f_.pairFlying) {
            const float x = f_.pairAt.x / 10.0f + 1300.0f, y = 1100.0f - f_.pairAt.z / 10.0f;
            place(0xd24, f_.screenX + x, f_.screenY + y);
            place(0xcb0, f_.screenX + x, f_.screenY + y);
            lift(0xd24, -(f_.pairAt.y / 10.0f));
            lift(0xcb0, 0);
            ball.shown = shadow.shown = true;
            part(ball, 0x80b760);
            part(shadow, 0x80b760);
        }
    }
    stepShade();
    stepBoard();
    stepMap();

    for (const int slot : {0xcac, 0xcb0, 0xcb4, 0xca0, 0xca8}) draw(slot, Clip::Field);
    for (int i = 0; i < kFigures; ++i) draw(0xcb8 + 4 * i, Clip::Field);
    for (const int slot : {0xd10, 0xd14, 0xd1c, 0xd20, 0xd24, 0xd28, 0xd2c, 0xd30, 0xd34, 0xd38, 0xe44, 0xe48, 0xe4c, 0xe50}) sort(slot);
    for (int i = 0; i < kFigures; ++i)
        for (const int slot : {0xd3c, 0xd94, 0xdec}) sort(slot + 4 * i);
    drawSorted(Clip::Field);
    draw(0xd18, Clip::Field);
    draw(0xfe8, Clip::Field);

    for (const int slot : {0xe54, 0xe58, 0xe5c, 0xe60}) draw(slot, Clip::None);
    drawSpeed();
    if (f_.held) {
        // It blinks once in two seconds.
        const float wave = static_cast<float>(std::cos(static_cast<double>(static_cast<float>(f_.clock) * 3.14159274f / 60.0f)));
        draw(0xe78, Clip::None);
        drawn.back().alpha = 0xff - whole(wave * 127.0f + 128.0f);
    }
    if (f_.countB) {
        draw(0xe7c, Clip::None);
        const auto row = [&](int slot, int count) {
            for (int i = 0; i < count; ++i) draw(slot + 4 * i, Clip::None);
        };
        row(0xe80, 4);
        row(0xe90, 8);
        row(0xeb0, 3);
        row(0xebc, 4);
        row(0xecc, 8);
        row(0xeec, 4);  // one too many: the plate of the hits in a row
    }
    drawCombo();
    draw(0xf0c, Clip::None);
    if (f_.plates) {
        draw(0xf10, Clip::None);
        for (const int slot : {0xf14, 0xf18, 0xf1c}) draw(slot, Clip::Map);
        for (int i = 0; i < kFigures; ++i) draw(0xf20 + 4 * i, Clip::Map);
    }
    speechAt = drawn.size();
    for (const int slot : {0xfe0, 0xfec, 0xff0, 0xff4, 0xff8, 0xffc, 0xf7c, 0xfe4, 0xfd0, 0xfd4, 0xfd8, 0xfdc}) draw(slot, Clip::None);
}

void Scene::showGuide(int slot, int which) {
    const int x = (screenWidth - 0x188) / 2, y = (screenHeight - 0x72) / 2;
    const int guide = slot == 0 ? 0xff0 : 0xff4;
    place(guide, static_cast<float>(x), static_cast<float>(y));
    cell(guide, which);
    at(guide).shown = true;
    place(0xff8, static_cast<float>(x + 0x1e0), static_cast<float>(y + 0x52));
    at(0xff8).shown = true;
    play(0xff8, 0);
}

void Scene::hideGuide(int slot) {
    at(slot == 0 ? 0xff0 : 0xff4).shown = false;
    stop(0xff8);
    at(0xff8).shown = false;
}

}  // namespace nyan::luca::practice
