// The fight at the clock; see the header. Addresses without a name are LITBUS_WIN32.exe's.
#include "nyan/luca/tasks/litbus_gun_clock.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"

namespace nyan::luca {
namespace {

constexpr float kPi = 3.14159274f;
constexpr float kMiddleX = 640.0f, kMiddleY = 320.0f;  // the clock's

float real(int value) { return static_cast<float>(value); }
size_t at(int index) { return static_cast<size_t>(index); }
float sine(float a) { return static_cast<float>(std::sin(static_cast<double>(a))); }
float cosine(float a) { return static_cast<float>(std::cos(static_cast<double>(a))); }

// Variables: the player's life of 1000; who fights with him; fights won one after the other; how this one went, 1 well and 2
// poorly; 1 he has lost; 3 he is hurt already.
constexpr int kLife = 8003, kSide = 6365, kWins = 10002, kHowWell = 6005, kLost = 308;
constexpr int kDark = 65001;

// 0x897b40: where an hour breaks, on the clock, and how large.
struct Break {
    int x, y;
    float scale;
};
constexpr std::array<Break, 13> kBreaks{{{0, 0, 1.0f}, {562, 46, 0.8f}, {658, 94, 0.83f}, {708, 166, 0.87f}, {688, 242, 0.91f},
                                         {592, 308, 0.96f}, {444, 334, 1.0f}, {296, 308, 0.96f}, {198, 242, 0.91f}, {178, 166, 0.87f},
                                         {226, 94, 0.83f}, {324, 48, 0.8f}, {444, 30, 0.8f}}};
// 0x76a380: where the numbers stand on the clock; 0x80c508: how large they are. Below each other lie: as it is, somebody behind it,
// beaten.
constexpr std::array<std::array<int, 4>, 13> kNumbers{{{0, 0, 0, 0}, {406, 13, 148, 70}, {496, 50, 155, 80}, {554, 121, 126, 87},
                                                       {510, 197, 166, 105}, {418, 254, 186, 110}, {259, 289, 186, 84}, {99, 254, 188, 110},
                                                       {28, 197, 159, 105}, {24, 121, 125, 87}, {53, 50, 154, 80}, {150, 13, 148, 70},
                                                       {283, 7, 138, 51}}};
// 0x7b9948: where the one behind an hour stands, of 800.
constexpr std::array<int, 13> kFigureX{0, 514, 620, 663, 642, 541, 394, 248, 153, 126, 175, 277, 400};

// 0x8066f4, 0x80679c: the shot.
constexpr std::array<Image::ListKey, 5> kFlashKeys{{{0, 0, 0, 30, 255, 0}, {1, 0, 0, 30, 255, 0}, {2, 0, 0, 30, 255, 0}, {3, 0, 0, 30, 255, 0}, {4, 0, 0, 30, 255, 1}}};
constexpr std::array<Image::ListPart, 5> kFlashParts{{{31, 31, 0, 0, 61, 61}, {36, 36, 0, 61, 72, 72}, {80, 80, 0, 133, 160, 160}, {145, 145, 162, 0, 290, 290}, {227, 227, 0, 293, 454, 454}}};
// 0x80c388, 0x80c448: the number breaks and its pieces fall.
constexpr std::array<Image::ListKey, 15> kBreakKeys{{{0, 0, 0, 30, 255, 0}, {1, 0, -2, 30, 255, 0}, {2, 0, 0, 30, 255, 0}, {3, 0, 10, 30, 255, 0},
                                                     {4, 0, 22, 30, 255, 0}, {5, 0, 40, 30, 255, 0}, {6, 0, 64, 30, 255, 0}, {7, 0, 92, 30, 255, 0},
                                                     {8, 0, 126, 30, 255, 0}, {9, 0, 164, 30, 255, 0}, {10, 0, 206, 30, 255, 0}, {11, 0, 254, 30, 255, 0},
                                                     {12, 0, 306, 30, 255, 0}, {13, 0, 364, 30, 255, 0}, {14, 0, 428, 30, 255, 1}}};
constexpr std::array<Image::ListPart, 15> kBreakParts = [] {
    std::array<Image::ListPart, 15> parts{};
    for (int i = 0; i < 15; ++i) parts[static_cast<size_t>(i)] = {128, 128, static_cast<int16_t>(i % 4 * 256), static_cast<int16_t>(i / 4 * 256), 256, 256};
    return parts;
}();
// 0x80c130, 0x80c160: the player is hit. No end is marked: behind the fourth the exe reads on into its parts, and into the letters'.
constexpr std::array<Image::ListKey, 5> kHurtKeys{{{0, 0, 0, 48, 255, 0}, {1, 0, 0, 48, 255, 0}, {2, 0, 0, 48, 255, 0}, {3, 0, 0, 48, 255, 0}, {4, 43, 0, 0, 85, 85}}};
constexpr std::array<Image::ListPart, 5> kHurtParts{{{43, 43, 0, 0, 85, 85}, {70, 70, 0, 85, 141, 139}, {125, 125, 0, 224, 250, 249}, {175, 178, 0, 473, 350, 347}, {82, 118, 0, 0, 1280, 108}}};
// 0x80c0e8: the beaten ones, from the farthest row to the nearest.
constexpr std::array<std::array<int, 6>, 5> kFallenCuts{{{26, -70, 272, 720, 54, 24}, {38, -98, 326, 720, 78, 32}, {52, -140, 404, 720, 108, 46}, {74, -196, 244, 762, 152, 64}, {100, -266, 244, 826, 204, 86}}};

}  // namespace

// ---- what only counts

namespace gun_clock {

Aim aimAt(float x, float y) {
    Aim aim;
    aim.dx = x - kMiddleX;
    aim.dy = y - kMiddleY;
    float down = aim.dy;
    if (0.0f > down) down *= 2.0f;
    if (down > 0.0f) down *= 1.5f;
    aim.length = static_cast<float>(std::sqrt(static_cast<double>(down * down + aim.dx * aim.dx)));
    if (!(500.0f > aim.length)) {
        aim.dx = aim.dy = 0.0f;
        return aim;
    }
    const float up = (aim.dy * -1.79999995f) / 100.0f, left = aim.dx / -100.0f;
    const float angle = static_cast<float>(std::atan2(static_cast<double>(up), static_cast<double>(left)));
    float hour = static_cast<float>((static_cast<double>(angle) * 6.0) / static_cast<double>(kPi));
    hour -= 3.0f;
    hour -= 0.5f;
    if (0.0f > hour) hour += 12.0f;
    aim.hour = hour + 1.0f;
    aim.turn = ((aim.hour + 2.5f) * kPi) / 6.0f;
    return aim;
}

Rings ringsAt(int hour, int since) {
    const float place = real(hour) + 3.0f;
    float first, second;
    if (since < 0) {
        const float gone = std::fabs(sine((real(since + 900) * kPi) / 1800.0f)) * 900.0f;
        const float away = ((900.0f - gone) * 6.0f) / 900.0f;
        first = ((place - away) * kPi) / 6.0f;
        second = ((away + place) * kPi) / 6.0f;
    } else {
        first = second = (place * kPi) / 6.0f;
    }
    return {{640.0f - cosine(first) * 210.0f, 302.0f - sine(first) * 118.0f}, {640.0f - cosine(second) * 332.0f, 320.0f - sine(second) * 187.0f}};
}

int staysFor(int level) {
    constexpr std::array<int, 8> kStays{1700, 1600, 1600, 1500, 1500, 1400, 1400, 1300};
    return kStays[at(std::clamp(level, 0, 7))] - 900;
}

int waitBefore(int level, int shown, RandomGenerator& random) {
    constexpr std::array<std::array<int, 2>, 8> kWaits{{{620, 720}, {600, 650}, {580, 630}, {570, 620}, {570, 620}, {540, 590}, {540, 590}, {540, 590}}};
    int wait = 0;
    if (level >= 0 && level < 8) wait = random.between(kWaits[at(level)][0], kWaits[at(level)][1]);
    // The exe makes the wait shorter by what +0x1ff8 counts, and with a chance that +0x2008 counts it adds a pause. Nothing in the exe
    // ever raises either of the two, but the chance is drawn.
    wait = std::max(wait, 450);
    random.next();
    return shown == 0 ? 200 : wait;
}

Voices chooseVoices(int level, int life, int side, int wins, int winsNow, RandomGenerator& random) {
    Voices voices;
    // 0x7b9998: the first word is about how the player is, and about who is with him.
    constexpr std::array<std::array<int, 2>, 10> kStart{{{0, 2}, {0, 23}, {0, 40}, {-1, -1}, {41, 45}, {46, 50}, {46, 50}, {46, 50}, {-1, -1}, {51, 52}}};
    const int which = std::max(side + (life * 100 / 1000 <= 30 ? 5 : 0), 0);
    if (at(which) < kStart.size() && kStart[at(which)][0] >= 0) {
        const auto [from, to] = kStart[at(which)];
        voices.start = from + 0x9fca + (to == from ? 0 : random.next() % (to - from));
    }
    if (side == 3) {
        voices.hours = 0xa03b;
        return voices;
    }
    if (wins <= 4) voices.perfect = random.next() % 8 + 0xa03e;
    else if (winsNow <= 11) voices.perfect = wins + 0xa041;
    else voices.perfect = random.next() % 3 + 0xa04d;
    if (side == 0) voices.good = random.next() % 2 + 0xa050;
    if (side == 1) voices.good = random.next() % 25 + 0xa050;
    if (side == 2) voices.good = random.next() % 100 < 30 ? random.next() % 25 + 0xa050 : random.next() % 54 + 0xa050;
    if (side == 4) {
        voices.good = random.next() % 4 + 0xa087;
        voices.poor = 0xa095;
    } else {
        voices.poor = random.next() % 10 + 0xa08b;
    }
    voices.lost = random.next() % 3 + 0xa096;
    const int extra = level == 2 || level == 6 ? random.next() % 2 : 0;
    voices.hours = ((level + 1) / 2 + extra) * 12 + 0x9fff;
    return voices;
}

Fallen fallenAt(int place, int width, RandomGenerator& random) {
    // 0x7b9980: where the five rows begin.
    constexpr std::array<int, 6> kRows{0, 14, 26, 36, 44, 50};
    struct Row {
        int apart, from, spread, darker;
    };
    constexpr std::array<Row, 5> kPlaces{{{57, 14, 28, 100}, {66, -907, 32, 80}, {80, -2060, 40, 60}, {100, -3575, 50, 40}, {133, -5819, 66, 20}}};
    Fallen fallen;
    for (int i = 0; i < 5; ++i) {
        if (place < kRows[at(i)] || place >= kRows[at(i + 1)]) continue;
        const Row& row = kPlaces[at(i)];
        fallen.group = i;
        fallen.x = width * (random.next() % row.spread + row.from + place * row.apart) / 800;
        fallen.brightness = 255 - row.darker;
        break;
    }
    return fallen;
}

int columnOf(int number, int before, std::array<bool, 12>& used, RandomGenerator& random) {
    int column = 0;
    const auto pair = [&](int first) { return random.next() % 2 + first; };
    if (number == 0) {
        column = pair(4);
    } else if (number == 1) {
        column = random.next() % 2 == 0 ? pair(1) : pair(7);
    } else if (number == 2) {
        column = before == 1 || before == 2 ? pair(7) : pair(1);
    } else {
        std::array<int, 12> free{};
        int count = 0;
        for (int i = 0; i < 12; ++i)
            if (!used[at(i)]) free[at(count++)] = i;
        column = free[count == 0 ? 0 : at(random.next() % count)];
    }
    used[at(column)] = true;
    return column;
}

}  // namespace gun_clock

// ---- the task

LitbusGunClock::LitbusGunClock(Engine& engine) : LitbusGuns(engine), list_(engine), above_(engine) { usesPhases = true; }

void LitbusGunClock::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    hold();
    onMap_ = vm.operands().i16() != 0;
    level_ = vm.operands().i16();
    banner_ = vm.operands().i16() != 0;
    targets_ = vm.operands().i16();
    resultTo_ = vm.operands().i16();
    if (startedWithParents()) return;
    open_ = run_ = 0;
    start();
}

void LitbusGunClock::scriptCommand(ScriptVm& walker) {
    std::array<int, 5> values{};
    for (int& value : values) value = walker.operands().i16();
    if (values[0] != 0) return;
    FileList list;
    chooseFiles(list, values[1], *walker.asContext());
    list.complete(*engine_.loader);
    for (const FileList::Entry& file : list.entries()) engine_.loader->queue(file.kind, file.id);
}

void LitbusGunClock::listFiles(FileList& list) { chooseFiles(list, level_, script().context()); }

void LitbusGunClock::chooseFiles(FileList& list, int level, Context& context) {
    for (int id = 0x636b; id <= 0x6370; ++id) list.add(FileKind::Images, id);
    for (int id = 0x637a; id <= 0x6385; ++id) list.add(FileKind::Images, id);
    for (const int id : {0x6371, 0x6372, 0x6374, 0x6375, 0x6378, 0x6379, 0x6386, 0x6387, 0x6390, 0x638a, 0x638d, 0x638f, 0x6394, 0x6395, 0x6391, 0x6392, 0x6396, 0x6399})
        list.add(FileKind::Images, id);
    for (const int id : {0x31331, 0x31334, 0x31336, 0x31337}) list.add(FileKind::Effects, id);
    for (int id = 0x31343; id <= 0x3134b; ++id) list.add(FileKind::Effects, id);

    const int lost = voices_.lost;  // the exe forgets the others only
    const int side = context.read(kSide);
    voices_ = gun_clock::chooseVoices(level, context.read(kLife), side, context.read(kWins), variable(kWins), context.random);
    if (side == 3) voices_.lost = lost;
    for (int id = 0x9fc2; id <= 0x9fc8; ++id) list.add(FileKind::Voices, id);
    for (const int id : {voices_.start, voices_.perfect, voices_.good, voices_.poor, voices_.lost})
        if (id != 0) list.add(FileKind::Voices, id);
    for (int i = 0; i < (side == 3 ? 3 : 12); ++i) list.add(FileKind::Voices, voices_.hours + i);
    list.add(FileKind::Voices, 0x9fc9);
}

void LitbusGunClock::onStart() {
    begin();
    state_ = {};
    since_ = {};
    cracked_ = {};
    hourOf_ = {};
    came_ = target_ = 0;
    coming_ = 2;
    shotAt_ = milliseconds() - 10000;
    white_ = 0;
    red_.reset();
    strip_ = nullptr;
    shown_ = false;
    aim_ = {};
    wordPhase_ = 0;
    engine_.screen().keepOldPicture(true, false);  // 0x4b59c0
}

void LitbusGunClock::afterFibers() {
    if ((opening() && open_ > 0 && strip_ && isThere(*strip_)) || spoken_ != 0) languageKey();
}

// ---- it begins

void LitbusGunClock::openPictures() {
    useSceneLayers(list_);
    figure_ = &open(list_, 0x6386);
    for (ImageRef*& figure : figures_) figure = &list_.add(*figure_);
    clock_ = &open(list_, 0x6378);
    for (int n = 1; n <= kHours; ++n) hours_[at(n)] = &open(list_, 0x6379 + n);
    ringSheet_ = &open(list_, 0x6390);
    for (int n = 1; n <= kHours; ++n) {
        inner_[at(n)] = &list_.addRef();
        outer_[at(n)] = &list_.addRef();
    }
    broken_ = &open(list_, 0x6379);
    sight_ = &open(list_, 0x6395);
    cross_ = &open(list_, 0x6394);
    miss_ = &open(list_, 0x6374);
    flash_ = &open(list_, 0x6375);
    gun_ = &open(list_, 0x638a);
    strip_ = &open(list_, 0x6391);
    stripText_ = &open(list_, 0x6392);
    takeLetters(above_);
    lifeFrame_ = &open(above_, 0x6396);
    life_ = &open(above_, 0x6399);
}

void LitbusGunClock::zoomHours(float s) {
    const float x = clock_->place[0].x.value(), y = clock_->place[0].y.value();
    zoomAt(clock_->scale, s, s, real(640 - static_cast<int>(x)), real(320 - static_cast<int>(y)));
    for (int n = 1; n <= kHours; ++n) {
        zoomAt(hours_[at(n)]->scale, s, s, kMiddleX, kMiddleY);
        hours_[at(n)]->scale.centreMode = 3;
    }
}

bool LitbusGunClock::onOpen() {
    Screen& screen = engine_.screen();
    if (open_ > 0) aim();
    switch (open_) {
        case 0:
            openPictures();
            screen.keepOldPicture(true, false);
            screen.showPicture(0x6371, 15);
            makeTexts();
            open_ = 1;
            [[fallthrough]];
        case 1:
            if (screen.opening() && !screen.transition.running) return true;
            shown_ = true;
            showAs(*gun_, 0, 0, 0);
            gun_->setPlace(640 - gun_->canvasWidth() / 2, engine_.height - static_cast<int>(gun_->height) + 10);
            showAs(*lifeFrame_, 0, 0, 0);
            lifeFrame_->setPlace(20, 20);
            if (variable(kLife) != 0) {
                showAs(*life_, 0, 0, 0);
                life_->setPlace(90, 23);
                lifeBar(*life_);
            }
            playSound(0x31331);
            playMusic(0x186e3);
            open_ = 2;
            return true;
        case 2:
            if (screen.busy()) return true;
            if (banner_) {
                strip_->wait = 15.0f;
                showAs(*strip_, 30, 0, 0);
                strip_->setPlace(0, Image::kMiddle);
                strip_->width = real(engine_.width);
                stripText_->wait = 15.0f;
                showAs(*stripText_, 0, 0, 0);
                stripText_->setSource(0, variable(kSide) == 4 ? 216.0f : 108.0f, 1280, 108);  // 0x80c370, 0x80c378
                stripText_->setPlace(engine_.width, Image::kMiddle);
                slideX(*stripText_, (engine_.width - static_cast<int>(stripText_->width)) / 2, 30);
            }
            open_ = 3;
            return true;
        case 3:
            if (stillMoves(list_)) return true;
            if (banner_) {
                if (!pressed(bit(Key::Decide)) && !tapped()) return true;
                strip_->fadeOut(30);
                stripText_->fadeOut(30);
            }
            open_ = 4;
            [[fallthrough]];
        case 4: {
            if (stillMoves(list_)) return true;
            engine_.input->setCursor(2);
            showAs(*cross_, 15, 0, 0);
            cross_->setMiddle(640, 290);
            showAs(*clock_, 15, 0, 0);
            clock_->setPlace(640 - clock_->canvasWidth() / 2, 320 - clock_->canvasHeight() / 2);
            clock_->move[0].kind = 2;
            for (int n = 1; n <= kHours; ++n) {
                showAs(*hours_[at(n)], 15, 0, 0);
                showHour(n);
                inner_[at(n)]->refer(*ringSheet_);
                outer_[at(n)]->refer(*ringSheet_);
            }
            clockSince_ = clock();
            showWord(0);
            open_ = 5;
            [[fallthrough]];
        }
        case 5: {
            const int frames = static_cast<int>(clock() - clockSince_);
            zoomHours(2.0f - real(frames) / 15.0f);
            if (frames < 15) return true;
            zoomAt(clock_->scale, 1.0f, 1.0f, 0.0f, 0.0f);
            for (int n = 1; n <= kHours; ++n) zoomAt(hours_[at(n)]->scale, 1.0f, 1.0f, 0.0f, 0.0f);
            if (voices_.start != 0) speak(voices_.start);
            return false;
        }
        default: return true;
    }
}

void LitbusGunClock::showHour(int n) {
    const auto& number = kNumbers[at(n)];
    const int state = state_[at(n)];
    const int row = state == Beaten ? 2 : state == Escaped ? 1 : 0;
    Image& hour = *hours_[at(n)];
    hour.setSource(0, real(row * number[3]), real(number[2]), real(number[3]));
    hour.place[0] = clock_->place[0];
    hour.place[1].x.put(real(number[0]));
    hour.place[1].y.put(real(number[1]));
}

// ---- while it goes on

void LitbusGunClock::aim() {
    const auto [x, y] = pointer();
    aim_ = gun_clock::aimAt(x, y);
    const bool there = aim_.length < 500.0f && startedWithParents() && phase() == Phase::Run;
    if (there) {
        cross_->visible = true;
        middleAt(*cross_, aim_.dx + kMiddleX, aim_.dy + kMiddleY);
        engine_.input->setCursor(2);
    } else {
        cross_->visible = false;
        sight_->visible = false;
        const float length = aim_.length;
        aim_ = {};
        aim_.length = length;
        engine_.input->setCursor(0);
    }
    showSight();
}

// The ring that closes in on what the player points at.
void LitbusGunClock::showSight() {
    if (!isThere(*cross_)) {
        sightSince_ = clock();
        return;
    }
    if (!(aim_.hour > 0.0f) || state_[at(static_cast<int>(aim_.hour))] > Alive) {
        sight_->visible = false;
        sightSince_ = clock();
        return;
    }
    if (!isThere(*sight_)) showAs(*sight_, 0, 0, 0);
    const int frame = static_cast<int>(clock() - sightSince_) % 15;
    const float s = 3.0f - real(frame) / 7.0f;
    const int w = static_cast<int>(real(sight_->canvasWidth()) * s), h = static_cast<int>(real(sight_->canvasHeight()) * s);
    sight_->setSize(w, h);
    sight_->setPlace((aim_.dx + kMiddleX) - real(w / 2), (aim_.dy + kMiddleY) - real(h / 2));
    sight_->setColor(frame * 255 / 14, 255, 255, 255);
}

void LitbusGunClock::comeOut(int n) {
    state_[at(n)] = Alive;
    showHour(n);
    for (ImageRef* ring : {inner_[at(n)], outer_[at(n)]}) {
        showAs(*ring, 6, 0, 0);
        ring->setCells(0x118, 0x118, 0, 9, 40);
        ring->params.mode = kModeAdd;
        ring->setCentre(140.0f, 140.0f);
    }
    coming_ = 2;
    since_[at(n)] = milliseconds() + 900;
    stays_[at(n)] = gun_clock::staysFor(level_);
    hourOf_[at(came_)] = n;
    if (variable(kSide) == 3) {
        if (!engine_.sound->voice(0).busy()) speak(voices_.hours + random_.next() % 3);
    } else if (const int voice = voices_.hours - 1 + n; voice != 0) {
        speak(voice);
    }
    ImageRef& figure = *figures_[at(came_)];
    showAs(figure, 24, 0, 0);
    const int x = kFigureX[at(n)] * engine_.width / 800 - figure.canvasWidth() / 2;
    const int from = random_.next() % 2 == 0 ? engine_.width : -engine_.width;
    figure.setPlace(from + x, engine_.height - figure.canvasHeight());
    slideX(figure, x, 24);
    ++came_;
}

void LitbusGunClock::appear() {
    for (int n = 1; n <= kHours; ++n) {
        if (state_[at(n)] != Alive || milliseconds() - since_[at(n)] < stays_[at(n)]) continue;
        state_[at(n)] = Escaped;
        showHour(n);
        inner_[at(n)]->drop();
        outer_[at(n)]->drop();
        for (int i = 0; i < came_; ++i) {
            if (hourOf_[at(i)] != n) continue;
            Image& figure = *figures_[at(i)];
            const float x = figure.place[0].x.value();
            slideToX(figure, (random_.next() % 2 == 0 ? 600.0f : -600.0f) + x, 24);
            figure.fadeOut(24);
            break;
        }
    }
    if (coming_ == 2) {
        if (targets_ <= came_) {
            coming_ = 0;
            return;
        }
        wait_ = gun_clock::waitBefore(level_, came_, random_);
        cameAt_ = milliseconds();
        coming_ = 3;
    } else if (coming_ == 3 && wait_ <= milliseconds() - cameAt_) {
        const int free = static_cast<int>(std::count(state_.begin() + 1, state_.end(), static_cast<int>(Empty)));
        if (free != 0) {
            int which = random_.next() % free;
            for (int n = 1; n <= kHours; ++n) {
                if (state_[at(n)] != Empty || which-- != 0) continue;
                comeOut(n);
                break;
            }
        }
    }
    for (int i = 0; i < came_; ++i) {
        const int n = hourOf_[at(i)];
        if (state_[at(n)] != Alive) continue;
        const gun_clock::Rings rings = gun_clock::ringsAt(n, static_cast<int>(milliseconds() - since_[at(n)]));
        inner_[at(n)]->setPlace(rings.inner.x, rings.inner.y);
        outer_[at(n)]->setPlace(rings.outer.x, rings.outer.y);
    }
}

void LitbusGunClock::shoot() {
    playSound(0x31334);
    random_.next();  // +0x2060: a turn nothing uses
    shotAt_ = milliseconds();
    const float x = aim_.dx + kMiddleX, y = aim_.dy + kMiddleY;
    const int hour = static_cast<int>(aim_.hour);
    if (state_[at(hour)] == Alive) {
        target_ = hour;
        showAs(*flash_, 0, 0, 0);
        playList(*flash_, kFlashKeys.data(), kFlashParts.data());
        flash_->setPlace(x, y);
        flash_->holdScale(1.29999995f);
        flash_->alpha.delay = 10.0f;
        flash_->fadeOut(2);
        white_ = 12;
    } else if (isThere(*cross_)) {
        showAs(*miss_, 0, 0, 0);
        miss_->setCells(miss_->canvasWidth(), miss_->canvasHeight() / 4, 0, 3, 30, false);
        miss_->setCentre(real(miss_->canvasWidth() / 2), real(miss_->canvasHeight() / 8));
        miss_->setPlace(x, y);
        miss_->alpha.delay = 10.0f;
        miss_->fadeOut(2);
    }
}

void LitbusGunClock::hitLands() {
    const int n = target_;
    target_ = 0;
    if (variable(kSide) == 4 && !cracked_[at(n)]) {  // he needs two
        cracked_[at(n)] = true;
        playSound(0x31336);
        return;
    }
    playSound(0x31337);
    state_[at(n)] = Beaten;
    showHour(n);
    for (int i = 0; i < came_; ++i) {
        if (hourOf_[at(i)] != n) continue;
        figures_[at(i)]->visible = false;
        hourOf_[at(i)] = 0;
    }
    inner_[at(n)]->drop();
    outer_[at(n)]->drop();
    showAs(*broken_, 0, 0, 0);
    playList(*broken_, kBreakKeys.data(), kBreakParts.data());
    const Break& place = kBreaks[at(n)];
    const float y = (clock_->place[0].y.value() + real(place.y)) - 10.0f;
    broken_->setPlace((real(place.x) + clock_->place[0].x.value()) - 90.0f, y);
    zoomAt(broken_->scale, place.scale, place.scale, 0.0f, 0.0f);
    broken_->list.hideAtEnd = 1;
}

bool LitbusGunClock::anythingLeft() const {
    for (int n = 1; n <= kHours; ++n)
        if (state_[at(n)] == Alive || isThere(*inner_[at(n)]) || isThere(*outer_[at(n)])) return true;
    for (int i = 0; i < std::min(targets_, kHours); ++i)
        if (isThere(*figures_[at(i)])) return true;
    return false;
}

bool LitbusGunClock::onContinue() {
    Screen& screen = engine_.screen();
    if (variable(kSide) == 3) engine_.scriptSounds().picked |= 1;  // [0x89bf3c]
    switch (run_) {
        case 0:
            aim();
            if (stillMoves(list_) || wordRuns()) return true;
            run_ = 1;
            [[fallthrough]];
        case 1: {
            if (!hasFocus()) return true;
            if (target_ != 0 && milliseconds() - shotAt_ > 99) hitLands();
            if (!isThere(*broken_) && target_ == 0 && coming_ == 0 && !anythingLeft()) {
                sight_->fadeOut(30);
                cross_->fadeOut(30);
                gun_->fadeOut(30);
                stopMusic(50);
                run_ = 2;
                rest_ = 60;
                return true;
            }
            appear();
            aim();
            if (shotAsked() && target_ == 0 && milliseconds() - shotAt_ > 99) shoot();
            if (white_ != 0) {
                --white_;
                const int amount = white_ * 160 / 12;
                whiten(*clock_, amount);
                for (int n = 1; n <= kHours; ++n) whiten(*hours_[at(n)], amount);
            }
            if (!isThere(*gun_)) showAs(*gun_, 0, 0, 0);
            return true;
        }
        case 2:
            if (rest_ > 0) {
                --rest_;
                return true;
            }
            engine_.input->setCursor(0);
            screen.keepOldPicture(true, false);
            lifeFrame_->visible = life_->visible = false;
            list_.unlink();
            forgetSpoken();
            gun_ = nullptr;
            ringSheet_ = nullptr;
            strip_ = nullptr;
            hits_ = static_cast<int>(std::count(state_.begin() + 1, state_.end(), static_cast<int>(Beaten)));
            missed_ = targets_ - hits_;
            screen.showPicture(kDark, 30);
            run_ = 3;
            [[fallthrough]];
        case 3:
            if (screen.opening() && !screen.transition.running) return true;
            playSound(0x31343);
            until_ = milliseconds() + 300;
            run_ = 4;
            [[fallthrough]];
        case 4:
            if (milliseconds() < until_) return true;
            useSceneLayers(list_);
            for (Image*& one : beaten_) one = &open(list_, 0x6387);
            figure_ = &open(list_, 0x638d);
            for (size_t i = shooters_.size(); i-- > 0;) shooters_[i] = &list_.add(*figure_);
            hurt_ = &open(list_, 0x638f);
            lifeFrame_->visible = life_->visible = true;
            showBeaten();
            if (missed_ == 0) {
                run_ = 100;
            } else {
                showShooters();
                playSound(0x31344);
                run_ = 5;
            }
            screen.showPicture(0x6372, 30);
            return true;
        case 5:
            if (screen.busy()) return true;
            letShoot();
            run_ = 6;
            [[fallthrough]];
        case 6:
            if (!shotsFly()) run_ = 100;
            return true;
        case 100:
            if (screen.busy()) return true;
            result();
            run_ = 101;
            [[fallthrough]];
        case 101:
            if (wordRuns()) return true;
            screen.keepOldPicture(true, false);
            list_.unlink();
            above_.unlink();
            forgetSpoken();
            shown_ = false;
            screen.showPicture(kDark, 30);
            run_ = 102;
            [[fallthrough]];
        case 102:
            if (screen.busy()) return true;
            if (onMap_) clearCell();
            run_ = 103;
            [[fallthrough]];
        case 103:
            if (screen.busy()) return true;
            takesInput = false;
            engine_.tasks->findActive();
            readAheadAgain();
            return false;
        default: return true;
    }
}

// ---- what became of them

void LitbusGunClock::showBeaten() {
    std::array<bool, 49> used{};
    for (int i = 0; i < hits_; ++i) {
        std::array<int, 49> free{};
        int count = 0;
        for (int place = 0; place < 49; ++place)
            if (!used[at(place)]) free[at(count++)] = place;
        const int place = free[count == 0 ? 0 : at(random_.next() % count)];
        used[at(place)] = true;
        const gun_clock::Fallen fallen = gun_clock::fallenAt(place, engine_.width, random_);
        Image& one = *beaten_[at(i)];
        showAs(one, 0, 0, 0);
        const auto& cut = kFallenCuts[at(fallen.group)];
        one.setCentre(real(cut[0]), real(cut[1]));
        one.setSource(real(cut[2]), real(cut[3]), real(cut[4]), real(cut[5]));
        one.setPlace(fallen.x, engine_.height / 2 + random_.next() % 8);
        one.setColor(255, fallen.brightness, fallen.brightness, fallen.brightness);
    }
}

void LitbusGunClock::showShooters() {
    std::array<bool, 12> used{};
    int column = 0;
    for (int i = 0; i < missed_; ++i) {
        column = gun_clock::columnOf(i, column, used, random_);
        Image& one = *shooters_[at(i)];
        showAs(one, 0, 0, 0);
        const int down = random_.next() % 32, across = random_.next() % 30;
        one.setMiddle((across + column * 60 + 15) * engine_.width / 800, engine_.height / 2 - 32 + down);
        startY_[at(i)] = one.place[0].y.value();
    }
}

void LitbusGunClock::letShoot() {
    for (int i = 0; i < missed_; ++i) {
        Image& one = *shooters_[at(i)];
        one.wait = real(i * 30);
        const int x = (random_.next() % 240 - 120) * 1280 / 960 - static_cast<int>(one.width) / 2 + engine_.width / 2;
        one.moveTo(x, engine_.height * -60 / 448, 12, 0);
        one.alpha.delay = real(i * 30 + 12);
        zoomAt(one.scale, 1.0f, 1.0f, 0.0f, 0.0f);
        zoomOver(one.scale, 1.75f, 1.75f, one.width * 0.5f, 0.0f, hurried() ? 0 : 12, 0, 0);
        one.fadeOut(10);
    }
}

bool LitbusGunClock::shotsFly() {
    bool any = false;
    for (int i = 0; i < missed_; ++i) {
        Image& one = *shooters_[at(i)];
        if (startY_[at(i)] != 0.0f) {
            const float from = startY_[at(i)];
            one.holdScale((one.place[0].y.value() - from) / (100.0f - from) + 1.0f);
            if (!slides(one)) {
                startY_[at(i)] = 0.0f;
                quake(20.0f);
                playSound(0x31346);
                speak(random_.next() % 6 + 0x9fc2);
                showAs(*hurt_, 0, 0, 0);
                playList(*hurt_, kHurtKeys.data(), kHurtParts.data());
                const int y = random_.next() % 182 + 440;
                hurt_->setPlaceMixed(real(static_cast<int>(one.width) >> 1) + one.place[0].x.value(), y);
                zoomAt(hurt_->scale, 3.0f, 3.0f, 0.0f, 0.0f);
                hurt_->alpha.delay = 12.0f;
                hurt_->fadeOut(3);
                red_.put(0x80);
                red_.fall(6);
                const int life = std::max(variable(kLife) - 80, 0);
                setVariable(kLife, life);
                if (life == 0) life_->drop();
                else lifeBar(*life_);
            }
        }
        any = any || isThere(one);
    }
    return any;
}

void LitbusGunClock::result() {
    const auto say = [&](int voice) {
        if (voice != 0) speak(voice);
    };
    const auto tell = [&](int value) {
        if (resultTo_ != 0) setVariable(resultTo_, value);
    };
    if (missed_ == 0) {
        showWord(2);
        setVariable(kHowWell, 0);
        playSound(0x3134b);
        say(voices_.perfect);
        countWin();
        setVariable(kLost, 0);
        tell(2);
        return;
    }
    setVariable(kWins, 0);
    if (variable(kLife) == 0) {
        showWord(4);
        playSound(0x3134a);
        setVariable(kLost, 1);
        tell(1);
        say(voices_.lost);
        speak(0x9fc9);
        return;
    }
    showWord(1);
    playSound(0x31349);
    setVariable(kLost, 0);
    tell(2);
    const bool poor = hits_ * 2 < targets_;
    say(poor ? voices_.poor : voices_.good);
    setVariable(kHowWell, poor ? 2 : 1);
}

bool LitbusGunClock::onClose() {
    over();
    goOn();
    return false;
}

// ---- the drawing

void LitbusGunClock::prepareDraw() {
    if (!shown_) return;
    if (gun_ && isThere(*gun_)) {
        // It follows the pointer and points at it.
        float length = std::min(aim_.length, 1.0f);
        if (0.2 > static_cast<double>(length)) length = 0.0f;
        const float low = 20.0f - (length * 20.0f) * sine(aim_.turn);
        const float below = ((low * 96.0f) / 150.0f) * 0.5f;
        gun_->setSize(gun_->canvasWidth(), gun_->canvasHeight() - static_cast<int>(low));
        const float y = (real(engine_.height - static_cast<int>(gun_->height)) + below) + 30.0f;
        gun_->setPlace(real(640 - gun_->canvasWidth() / 2) + aim_.dx * 0.5f, y);
        turnTo(*gun_, y / 9.0f, gun_->canvasWidth() / 2, gun_->canvasHeight());
    }
    stepWord();
}

void LitbusGunClock::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    if (shown_) list_.draw();
    if (const int alpha = valueOf(red_); alpha != 0) plate(0x0000ff, std::min(alpha, 255));
    above_.draw();
    drawSpoken();
}

}  // namespace nyan::luca
