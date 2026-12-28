// The fight with moving targets; see the header. Addresses without a name are LITBUS_WIN32.exe's.
#include "nyan/luca/tasks/litbus_gun_range.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "nyan/luca/context.hpp"
#include "nyan/luca/cz_image.hpp"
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

float real(int value) { return static_cast<float>(value); }
size_t at(int index) { return static_cast<size_t>(index); }
int whole(float value) { return static_cast<int>(value); }
float sine(float a) { return static_cast<float>(std::sin(static_cast<double>(a))); }
float cosine(float a) { return static_cast<float>(std::cos(static_cast<double>(a))); }

// Variables, beside those of tasks/litbus_gun_clock.cpp: which one of the special fights this is, where each may bring the player's
// strength back, and how much of that he has gathered; 3 makes the targets come later and easier to hit; the place's background.
constexpr int kLife = 8003, kWins = 10002, kHowWell = 6005, kLost = 308;
constexpr int kEasier = 3, kMayGrowStrong = 307, kGathered = 6364, kPlace = 8001;
constexpr int kEnough = 20, kPlacePicture = 225;
constexpr int kDark = 65001;

// The rows, from the farthest to the nearest.
constexpr std::array<std::array<int, 2>, 6> kRows{{{0, 13}, {14, 25}, {26, 35}, {36, 43}, {44, 49}, {50, 53}}};  // 0x897be0: their places
constexpr std::array<std::array<int, 6>, 6> kUpCuts{{{0, 0, 0, 0, 48, 144}, {0, 0, 0, 144, 64, 200}, {0, 0, 0, 346, 88, 288},  // 0x80c880
                                                     {0, 0, 88, 0, 120, 400}, {0, 0, 88, 400, 156, 544}, {0, 0, 248, 0, 208, 716}}};
constexpr std::array<int, 6> kBrightness{155, 175, 195, 215, 235, 255};         // 0x7b9cc0
constexpr std::array<int, 6> kHeight{70, 90, 130, 170, 220, 290};               // 0x7b9c90
constexpr std::array<int, 6> kHangs{66, 80, 92, 120, 160, 234};                 // 0x7b9c78
constexpr std::array<float, 6> kFollows{0.0f, 0.02f, 0.04f, 0.06f, 0.08f, 0.1f};   // 0x7b9d30: how they shift as the view rises
constexpr std::array<float, 6> kShotSize{0.75f, 1.05f, 1.5f, 2.1f, 2.85f, 3.75f};  // 0x7b9d48
constexpr float kViewX = -320.0f, kViewY = -128.0f;                             // +0x3660, which nothing changes

// 0x80c8c8, 0x80c8f8: a hit of the gun that shoots by itself.
constexpr std::array<Image::ListKey, 4> kBurstKeys{{{0, 0, 0, 30, 255, 0}, {1, 0, 0, 30, 255, 0}, {2, 0, 0, 30, 255, 0}, {3, 0, 0, 30, 255, 1}}};
constexpr std::array<Image::ListPart, 4> kBurstParts{{{45, 45, 0, 0, 89, 89}, {108, 108, 0, 89, 216, 215}, {131, 131, 0, 304, 262, 262}, {200, 200, 0, 566, 400, 400}}};

constexpr std::array<int, 6> kBeats{0, 140, 310, 460, 620, 790};  // in 0x5f15f0

}  // namespace

// ---- what only counts

namespace gun_range {

int waitBefore(int level, int shown, int& since, bool easier, RandomGenerator& random) {
    // 0x7c0570 to 0x7c063f, put together on the stack.
    constexpr std::array<std::array<int, 2>, 8> kWaits{{{700, 800}, {600, 650}, {600, 650}, {550, 600}, {550, 600}, {500, 550}, {500, 550}, {450, 500}}};
    constexpr std::array<std::array<int, 2>, 8> kRests{{{300, 350}, {250, 300}, {250, 300}, {200, 250}, {200, 250}, {150, 200}, {150, 200}, {100, 150}}};
    constexpr std::array<int, 8> kEasier{310, 310, 300, 300, 290, 290, 280, 280};
    constexpr std::array<int, 5> kChances{0, 5, 10, 15, 20};
    const auto within = [&](const std::array<int, 2>& range) { return range[0] + random.next() % (range[1] - range[0] + 1); };
    const size_t row = at(std::clamp(level, 0, 7));
    int wait = within(kWaits[row]);
    const int chance = since < 5 ? kChances[at(since)] : 0;
    if (random.next() % 100 < chance) {
        wait += within(kRests[row]);
        since = 0;
        if (easier) wait += kEasier[row];
    }
    return shown == 0 ? 200 : wait;
}

Spot spotFor(int shown, std::array<bool, kPlaces>& used, RandomGenerator& random) {
    // 0x7b9cd8: the last place each may take; two of them never stand in front.
    const int last = shown == 4 || shown == 5 || shown == 10 ? 49 : 53;
    std::array<int, kPlaces> free{};
    int count = 0;
    for (int i = 0; i <= last; ++i)
        if (!used[at(i)]) free[at(count++)] = i;
    Spot spot;
    spot.place = free[count > 1 ? at(random.next() % count) : 0];
    used[at(spot.place)] = true;
    for (int row = 0; row < 6; ++row)
        if (kRows[at(row)][0] <= spot.place && spot.place <= kRows[at(row)][1]) spot.row = row;
    struct Columns {
        int apart, middle, range, least;
    };
    constexpr std::array<Columns, 6> kColumns{{{57, 28, 29, -14}, {66, 33, 33, -16}, {80, 40, 41, -20}, {100, 50, 51, -25}, {133, 66, 67, -33}, {200, 100, 101, -50}}};
    const Columns& columns = kColumns[at(spot.row)];
    spot.x = random.next() % columns.range + columns.least + (spot.place - kRows[at(spot.row)][0]) * columns.apart + columns.middle;
    return spot;
}

int sideFor(int row, int x, RandomGenerator& random) {
    constexpr std::array<int, 6> kNarrower{200, 170, 145, 125, 110, 100};  // 0x7b9ca8
    const int side = random.next() % 2 * 2 - 1;
    const int edge = 38000 / kNarrower[at(row)];
    if (x < edge) return 1;
    if (800 - edge < x) return -1;
    return side;
}

void shuffle(std::span<int> kinds, RandomGenerator& random) {
    const int count = static_cast<int>(kinds.size());
    for (int& kind : kinds) std::swap(kind, kinds[count > 1 ? at(random.next() % count) : 0]);
}

Step step(Way& way, int now, const Picture& picture, bool appears, int screenWidth) {
    constexpr std::array<float, 6> kSpeed{1.0f, 1.2f, 1.4f, 1.6f, 1.8f, 2.0f};  // 0x7b9be0
    constexpr std::array<float, 6> kRoll{1.4f, 2.6f, 3.2f, 3.8f, 5.5f, 6.5f};   // 0x7b9c00
    constexpr std::array<int, 6> kMiddle{18, 34, 42, 50, 74, 86};               // 0x7b9c20
    constexpr std::array<int, 6> kArc{188, 214, 268, 334, 442, 670};            // 0x7b9c40
    constexpr std::array<int, 6> kJump{132, 160, 188, 240, 320, 468};           // 0x7b9c60
    const size_t row = at(way.row);
    const float side = real(way.side), wide = real(screenWidth);
    const int middle = picture.width / 2;
    Step step;
    const auto turn = [&](float angle, int x, int y) { step.turns = true, step.angle = angle, step.x = x, step.y = y; };
    const auto swing = [&](int gone, float period) { return sine((real(way.turn * gone) * kPi) / period); };

    switch (way.kind) {
        case 0: case 6: case 8: case 12: case 13: case 14: break;
        default: way.dx = kSpeed[row] * 1.5f * side + way.dx;
    }
    if (way.kind == 2 || way.kind == 3) {
        // It jumps: once, a second after it stands there, or again and again.
        const int length = way.kind == 2 ? 1000 : 800;
        if (way.jump == 0 && !appears && way.jumpAt <= now - 1000) {
            way.from = now;
            way.jump = 1;
            way.jumpAt = now - 1000 + (way.kind == 2 ? 1200 : 1000);
        }
        if (way.jump == 1) {
            const int gone = now - way.from;
            if (gone < length) {
                way.dy = sine((real(gone) * kPi) / real(length)) * real(-kJump[row]);
                if (way.kind == 3) way.dy = (way.dy * wide) / 1920.0f;
            } else {
                way.dy = 0.0f;
                way.jump = way.kind == 2 ? 2 : 0;
            }
        }
        return step;
    }
    const int gone = now - way.from;
    switch (way.kind) {
        case 4:
            way.dy = gone > 1999 ? 0.0f : (sine((real(gone) * kPi) / 2000.0f) * real(-kArc[row]) * wide) / 1920.0f;
            break;
        case 5:
            if (gone < 2000) {
                way.dy = (sine((real(gone) * kPi) / 2000.0f) * real(-kArc[row]) * 0.5f * wide) / 1920.0f;
                turn(real(way.turn * gone * 360) / 2000.0f, middle, kMiddle[row]);
            } else {
                way.dy = 0.0f;
                turn(0.0f, 0, 0);
            }
            break;
        case 6: case 7:
            if (gone < 3000) turn(swing(gone, 500.0f) * 10.0f, middle, picture.height);
            else turn(0.0f, 0, 0);
            break;
        case 8: case 9:
            if (gone < 3000) turn(swing(gone, 1000.0f) * 70.0f, middle, picture.height);
            else turn(0.0f, 0, 0);
            break;
        case 10: {
            // It rolls, one round a second, slower on its edges.
            if (gone >= 3000) {
                turn(0.0f, 0, 0);
                break;
            }
            const float round = static_cast<float>(std::fmod(static_cast<double>(real(gone * 360) / 1000.0f), 360.0));
            float angle = 0.0f;
            if (round < 90.0f) angle = ((1.0f - std::fabs(sine(((90.0f - round) * kPi) / 180.0f))) * 90.0f + round * 6.0f) / 7.0f;
            else if (round < 180.0f) angle = (std::fabs(sine(((round - 90.0f) * kPi) / 180.0f)) * 90.0f + (round * 3.0f + 90.0f)) * 0.25f;
            else if (round < 270.0f) angle = ((1.0f - std::fabs(sine(((90.0f - (round - 180.0f)) * kPi) / 180.0f))) * 90.0f + (round * 3.0f + 180.0f)) * 0.25f;
            else angle = (std::fabs(sine(((round - 270.0f) * kPi) / 180.0f)) * 90.0f + (round * 6.0f + 270.0f)) / 7.0f;
            angle = side * angle;
            step.slide = std::fabs(sine((angle * kPi) / 180.0f) * kRoll[row]) * 1.70000005f * side;
            turn(angle, middle, picture.height / 2);
            break;
        }
        case 11: way.dx = kSpeed[row] * 3.0f * side + way.dx; break;
        case 12: {
            const float speed = kSpeed[row] * 3.5f, way0 = ((picture.angle - 90.0f) * kPi) / 180.0f;
            way.dx = cosine(way0) * speed + way.dx;
            way.dy = way.dy - sine(way0) * speed;
            break;
        }
        case 13:
            way.dx = kSpeed[row] * 3.5f * side + way.dx;
            if (gone < 3000) turn(swing(gone, 500.0f) * 10.0f, middle, 0);
            else turn(0.0f, 0, 0);
            break;
        case 14:
            way.dx = kSpeed[row] * 3.0f * side + way.dx;
            turn(gone < 3000 ? swing(gone, 500.0f) * 10.0f + 180.0f : 180.0f, middle, picture.height);
            break;
        default: break;
    }
    return step;
}

float Growth::at(int now) {
    constexpr std::array<SizeKey, 3> kKeys{{{3150.0f, 1.0f, 2.0f}, {5000.0f, 5.0f, 1.0f}, {-1.0f, -1.0f, -1.0f}}};  // 0x897c10
    if (runs && to <= now) {
        const SizeKey& key = kKeys[static_cast<size_t>(next)];
        if (key.until >= 0.0f) {
            from = std::exchange(to, whole(key.until));
            before = std::exchange(after, key.size);
            easing = whole(key.easing);
            ++next;
        } else {
            runs = false;
        }
    }
    if (!runs) return after;
    const int gone = now - from, length = to - from;
    const float by = after - before;
    float size = (real(gone) * by) / real(length) + before;
    if (easing == 1) {
        const float first = 1.0f - std::fabs(sine((real(length - gone) * kPi) / real(length * 2)));
        size = (1.0f - std::fabs(sine((1.0f - first) * kPi * 0.5f))) * by + before;
    } else if (easing == 2) {
        size = std::fabs(sine((real(gone) * kPi) / real(length * 2))) * by + before;
    }
    return size;
}

}  // namespace gun_range

// ---- the task

LitbusGunRange::LitbusGunRange(Engine& engine)
    : LitbusGuns(engine), list_(engine), targetList_(engine), front_(engine), words_(engine), life_(engine) {
    usesPhases = commandsInOrder = true;
}

LitbusGunRange::~LitbusGunRange() = default;

void LitbusGunRange::startFromScript(ScriptVm& vm) {
    hold();
    mode_ = vm.operands().i16();
    level_ = vm.operands().i16();
    banner_ = vm.operands().i16() != 0;
    resultTo_ = vm.operands().i16();
    for (int& count : counts_) count = vm.operands().s8();
    if (startedWithParents()) return;
    open_ = run_ = 0;
    start();
}

void LitbusGunRange::scriptCommand(ScriptVm& walker) {
    const int mode = walker.operands().i16();
    walker.operands().i16();
    walker.operands().i16();
    FileList list;
    chooseFiles(list, mode, *walker.asContext());
    list.complete(*engine_.loader);
    for (const FileList::Entry& file : list.entries()) engine_.loader->queue(file.kind, file.id);
}

void LitbusGunRange::listFiles(FileList& list) { chooseFiles(list, mode_, script().context()); }

void LitbusGunRange::chooseFiles(FileList& list, int mode, Context& context) {
    for (const int id : {0x636f, 0x636b, 0x636c, 0x636d, 0x636e, 0x6370, 0x6373, 0x6374, mode + 0x6373, 0x6387, mode + 0x6389, 0x638d, 0x638f, 0x6394, 0x6395, 0x6391, 0x6392,
                         0x6397, 0x6398, 0x6399})
        list.add(FileKind::Images, id);
    for (const int id : {0x31331, mode == Burst ? 0x31335 : 0x31334, 0x31338, 0x31339, 0x3133a, 0x3133b, 0x3133c, 0x31343, 0x31344, 0x31346, 0x31347, 0x31348, 0x31349, 0x3134a,
                         0x3134b})
        list.add(FileKind::Effects, id);
    startVoice_ = context.random.next() % 18 + 0xa099;
    list.add(FileKind::Voices, startVoice_);
    for (int id = 0xa0ab; id < 0xa0bf; ++id) list.add(FileKind::Voices, id);
    perfectVoice_ = context.random.next() % 4 + 0xa0bf;
    goodVoice_ = context.random.next() % 17 + 0xa0c3;
    poorVoice_ = context.random.next() % 4 + 0xa0d4;
    lostVoice_ = context.random.next() % 10 + 0xa0d8;
    for (const int id : {perfectVoice_, goodVoice_, poorVoice_, lostVoice_}) list.add(FileKind::Voices, id);
}

void LitbusGunRange::onStart() {
    begin();
    chance_.seed(seedNow());
    coming_ = 2;
    sinceRest_ = 0;
    burstAt_ = soundAt_ = milliseconds() - 10000;
    burstChannel_ = 0;
    hits_ = missed_ = 0;
    aimX_ = real(engine_.width / 2);
    aimY_ = real(engine_.height / 2);
    shown_ = false;
    ground_ = news_ = strip_ = nullptr;
    strong_ = false;
    beat_ = -1;
    growth_ = {};
    wordPhase_ = 0;
    black_.reset();
    tint_.reset();
    red_.reset();
    engine_.screen().keepOldPicture(true, false);  // 0x4b59c0
    setTargets();
}

void LitbusGunRange::setTargets() {
    std::vector<int> kinds;
    for (int kind = 0; kind < gun_range::kKinds; ++kind)
        for (int i = 0; i < counts_[at(kind)]; ++i) kinds.push_back(kind);
    if (static_cast<int>(kinds.size()) > gun_range::kMost) kinds.resize(gun_range::kMost);  // the exe has room for no more
    gun_range::shuffle(kinds, random_);
    targets_.assign(kinds.size(), {});
    for (size_t i = 0; i < kinds.size(); ++i) targets_[i].way.kind = kinds[i];
    shownTargets_ = 0;
    usedPlaces_ = {};
}

void LitbusGunRange::afterFibers() {
    if ((opening() && open_ > 0 && strip_ && isThere(*strip_)) || spoken_ != 0) languageKey();
}

// ---- it begins

void LitbusGunRange::openPictures() {
    useSceneLayers(list_);
    ground_ = &open(list_, 0x6373);
    ground_->width = real(whole(ground_->width * 2.5f));
    figure_ = &open(list_, 0x6387);
    for (Target& target : targets_) target.image = &targetList_.add(*figure_);
    open(list_, 0x6395);
    cross_ = &open(front_, 0x6394);
    miss_ = &open(front_, 0x6374);
    flash_ = &open(front_, mode_ + 0x6373);
    gun_ = &open(front_, mode_ + 0x6389);
    strip_ = &open(words_, 0x6391);
    stripText_ = &open(words_, 0x6392);
    news_ = &open(words_, 0x636f);
    takeLetters(words_);
    lifeFrame_ = &open(life_, 0x6397);
    heart_ = &open(life_, 0x6398);
    lifeBar_ = &open(life_, 0x6399);

    pixels_ = std::make_unique<CzImage>();
    if (const auto file = engine_.loader->get(FileKind::Images, 0x6387)) {
        CzImage decoded;
        if (const CzImage* image = file->image(decoded)) *pixels_ = *image;
    }
}

bool LitbusGunRange::onOpen() {
    Screen& screen = engine_.screen();
    switch (open_) {
        case 0:
            openPictures();
            makeTexts();
            shown_ = true;
            showAs(*ground_, 0, 0, 0);
            ground_->smooth = 1;
            screen.showPicture(kDark, 1);
            tint_.put(mode_ == Shots ? 0x70 : 0);
            showAs(*gun_, 0, 0, 0);
            gun_->setPlace(engine_.width / 2 - gun_->canvasWidth() / 2, engine_.height - gun_->canvasHeight());
            if (mode_ == Shots) {
                showAs(*lifeFrame_, 0, 0, 0);
                lifeFrame_->setPlace(20, 20);
                showAs(*lifeBar_, 0, 0, 0);
                lifeBar_->setPlace(90, 23);
                lifeBar(*lifeBar_);
                engine_.input->setCursor(2);
            } else if (mode_ == Burst) {
                lifeFrame_->drop();
                lifeBar_->drop();
            }
            playSound(0x31331);
            playMusic(0x186e3);
            open_ = 1;
            return true;
        case 1:
            if (screen.busy()) return true;
            if (mode_ == Shots && banner_) {
                strip_->wait = 15.0f;
                showAs(*strip_, 30, 0, 0);
                strip_->setPlace(0, Image::kMiddle);
                strip_->width = real(engine_.width);
                stripText_->wait = 15.0f;
                showAs(*stripText_, 0, 0, 0);
                stripText_->setSource(0, 324, 1280, 108);  // 0x80c380
                stripText_->setPlace(engine_.width, Image::kMiddle);
                slideX(*stripText_, (engine_.width - whole(stripText_->width)) / 2, 30);
            }
            open_ = 2;
            return true;
        case 2:
            if (isThere(*strip_)) {
                if (stillMoves(list_) || (!pressed(bit(Key::Decide)) && !engine_.input->pointers.pressed(0))) return true;
                strip_->fadeOut(30);
                stripText_->fadeOut(30);
            }
            open_ = 3;
            [[fallthrough]];
        case 3:
            if (stillMoves(list_)) return true;
            if (mode_ == Shots) {
                showAs(*cross_, 15, 0, 0);
                middleAt(*cross_, aimX_, aimY_);
                cross_->smooth = 1;
            }
            showWord(0);
            if (startVoice_ != 0) speak(startVoice_);
            open_ = 4;
            return false;
        default: return false;
    }
}

// ---- while it goes on

void LitbusGunRange::aim() {
    const Input& input = *engine_.input;
    const auto pointAt = [&](float x, float y) {
        aimX_ = std::max(x, 0.0f);
        aimY_ = std::max(y, 80.0f);
        if (real(engine_.width) < aimX_) aimX_ = real(engine_.width - 1);
        aimY_ = std::min(aimY_, real(engine_.height - 60));
    };
    if (input.mouse.left.down() || (input.mouse.moved && !input.mouse.ignorePosition)) {
        pointAt(input.mouse.x, input.mouse.y);
    } else {
        // The first finger where it taps, the second also while it is held.
        const Pointers& pointers = input.pointers;
        if (pointers.tapped(0) && !pointers.steady(0)) pointAt(pointers[0].position.x, pointers[0].position.y);
        if (pointers.down(1) || pointers.tapped(1)) pointAt(pointers[1].position.x, pointers[1].position.y);
    }
    // (The direction keys count two numbers up and down that nothing reads: +0x3668, +0x366c.)
    middleAt(*cross_, aimX_, aimY_);
    const float low = aimY_ * 0.125f;
    const float across = (aimX_ - real(engine_.width / 2)) / 1.5f;
    gun_->setSize(gun_->canvasWidth(), gun_->canvasHeight() - whole(low / 5.0f));
    const float y = real(engine_.height - whole(gun_->height)) + low + 26.0f;
    gun_->setPlace(real(engine_.width / 2 - gun_->canvasWidth() / 2) + across, y);
    turnTo(*gun_, across * 0.0625f, gun_->canvasWidth() / 2, gun_->canvasHeight());
}

void LitbusGunRange::comeUp() {
    Target& target = targets_[at(shownTargets_)];
    const int kind = target.way.kind;
    Image& image = *target.image;
    ImageRef* const keptImage = target.image;
    target = {};
    target.image = keptImage;

    const gun_range::Spot spot = gun_range::spotFor(shownTargets_, usedPlaces_, random_);
    target.way.kind = kind;
    target.way.row = spot.row;
    target.brightness = kBrightness[at(spot.row)];
    target.way.side = gun_range::sideFor(spot.row, spot.x, random_);
    const int side = target.way.side;
    playSound(0x31338);
    target.image->refer(*figure_);
    cutOut(image, kUpCuts[at(spot.row)]);
    const float x = (real(spot.x * engine_.width) / 800.0f - real(whole(image.width) / 2)) + 80.0f + real(engine_.width / 3);
    showAs(image, 24, 0, 0);
    image.setColor(255, target.brightness, target.brightness, target.brightness);
    target.y = real((random_.next() % 21 - 10 - kHeight[at(spot.row)] + 400) * engine_.height) / 600.0f;
    if (kind <= 3 || kind == 6 || kind == 8) {
        image.setPlace(x - real(side * 300), target.y);
        slideToX(image, x, 24);
    } else {
        image.setPlace(x, target.y);
    }
    target.since = milliseconds();
    target.state = Up;
    target.way.turn = random_.next() % 2 * 2 - 1;

    Fader<float>& height = image.place[0].y;
    const auto anywhere = [&] {
        height.put(real(random_.next() % 466 - 334) + height.value());
        if (height.value() < 160.0f) height.put(160.0f);
        if (483.0f < height.value()) height.put(443.0f);
    };
    if (kind == 11) {
        turnTo(image, real(side * 90), 0, 0);
        anywhere();
    } else if (kind == 12) {
        turnTo(image, real(side * 90 - 10 + random_.next() % 20), 0, 0);
        anywhere();
    } else if (kind == 13) {
        height.put(height.value() - real(kHangs[at(spot.row)]));
    } else if (kind == 14) {
        height.put(height.value() - real(kHangs[at(spot.row)] + whole(image.height)));
    }
    Fader<float>& across = image.place[0].x;
    across.put(((across.value() - 960.0f) * real(engine_.width)) / 1920.0f + 960.0f);
    height.put(((height.value() - 533.0f) * real(engine_.height)) / 1066.0f + 533.0f);

    ++shownTargets_;
    ++sinceRest_;
    coming_ = static_cast<int>(targets_.size()) <= shownTargets_ ? 4 : 2;
}

void LitbusGunRange::moveTargets() {
    if (static_cast<int>(targets_.size()) <= shownTargets_) coming_ = 4;
    if (coming_ == 2) {
        wait_ = gun_range::waitBefore(level_, shownTargets_, sinceRest_, variable(kEasier) != 0, random_);
        cameAt_ = milliseconds();
        coming_ = 3;
    }
    if (coming_ == 3 && (mode_ != Shots || milliseconds() - cameAt_ >= wait_)) comeUp();

    for (int i = 0; i < shownTargets_; ++i) {
        Target& target = targets_[at(i)];
        if (target.state != Up) continue;
        Image& image = *target.image;
        const int now = static_cast<int>(milliseconds() - target.since);
        if (!slides(image) && now - 1000 > 1900) {
            slideToX(image, real(target.way.side * 300) + image.place[0].x.value(), 24);
            image.fadeOut(24);
            playSound(0x31339);
            playSound(0x3133a);
        }
        if (image.stateNow() == -1 || !image.visible) {
            target.state = Away;
            turnTo(image, 0.0f, 0, 0);
            continue;
        }
        const gun_range::Picture picture{whole(image.width), whole(image.height), image.turn[2].nowAngle};
        const gun_range::Step step = gun_range::step(target.way, now, picture, image.alpha.edgeLength != 0.0f, engine_.width);
        if (step.slide != 0.0f) image.place[0].x.put(image.place[0].x.value() + step.slide);
        if (step.turns) turnTo(image, step.angle, step.x, step.y);
    }
}

int LitbusGunRange::targetHit() const {
    const bool easier = variable(kEasier) != 0;
    const auto hits = [&](const Image& image) {
        const int width = whole(image.width), height = whole(image.height);
        const int left = whole(image.place[2].x.value() + image.place[0].x.value()), top = whole(image.place[2].y.value() + image.place[0].y.value());
        const int row = pixels_->header.width, first = whole(image.sourceY) * row + whole(image.sourceX);
        const auto shows = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= width || y >= height) return false;
            if (easier) return true;
            const size_t pixel = static_cast<size_t>(first + y * row + x) * 4 + 3;
            return pixel < pixels_->pixels.size() && pixels_->pixels[pixel] != 0;
        };
        const float angle = image.turn[2].nowAngle;
        const float back = (angle * -kPi) / 180.0f, c = cosine(back), s = sine(back);
        for (int y = whole(aimY_ - 2.0f); y <= whole(aimY_ + 2.0f); ++y) {
            for (int x = whole(aimX_ - 2.0f); x <= whole(aimX_ + 2.0f); ++x) {
                if (angle == 0.0f) {
                    if (shows(x - left, y - top)) return true;
                    continue;
                }
                const float dx = real(x - left) - image.turn[2].nowCentreX, dy = real(y - top) - image.turn[2].nowCentreY;
                if (shows(whole((c * dx - s * dy) + image.turn[2].nowCentreX), whole(s * dx + c * dy + image.turn[2].nowCentreY))) return true;
            }
        }
        return false;
    };
    for (int i = 0; i < shownTargets_; ++i) {
        const Target& target = targets_[at(i)];
        if (target.state == Up && target.image->stateNow() != -1 && target.image->visible && target.image->texture && hits(*target.image)) return i;
    }
    return -1;
}

void LitbusGunRange::fallOver(Target& target) {
    target.fall = &targetList_.addRef();
    target.state = Down;
    Image& fall = *target.fall;
    const Image& image = *target.image;
    target.fall->refer(*figure_);
    cutOut(fall, kFallenCuts[at(target.way.row)]);
    showAs(fall, 0, 0, 0);
    const float x = (image.place[0].x.value() + real(whole(image.width) / 2)) - real(whole(fall.width) / 2);
    float y = image.place[0].y.value();
    if (mode_ == Burst) y = y + real(whole(image.height) / 2);
    y = y - real(whole(fall.height));
    fall.setPlace(x, y);
    const float ground = ((target.y - target.way.dy) + real(whole(image.height))) - real(whole(fall.height));
    // The second one was to last as long as it falls far sideways; the exe takes 0 for where it comes from, and it is over at once
    // unless it lies left of the screen.
    target.falling = {MoveKey{6.0f, x, y - 32.0f, 2.0f}, MoveKey{((0.0f - x) * 15.0f) / 200.0f, x, ground, 1.0f}, MoveKey{-1.0f, x, ground, 0.0f}};
    moveAlong(fall, target.falling);
    fall.setColor(255, target.brightness, target.brightness, target.brightness);
}

void LitbusGunRange::shoot() {
    playSound(0x31334);
    burstAt_ = milliseconds();
    const int hit = targetHit();
    if (hit < 0) {
        showAs(*miss_, 0, 0, 0);
        miss_->setCells(miss_->canvasWidth(), miss_->canvasHeight() / 4, 0, 3, 30, false);
        miss_->setCentre(real(miss_->canvasWidth() / 2), real(miss_->canvasHeight() / 8));
        miss_->setPlace(aimX_, aimY_);
        miss_->alpha.delay = 10.0f;
        miss_->fadeOut(2);
        return;
    }
    Target& target = targets_[at(hit)];
    fallOver(target);
    target.image->drop();
    showAs(*flash_, 0, 0, 0);
    playShot(*flash_);
    flash_->setPlace(aimX_, aimY_);
    const float size = kShotSize[at(target.way.row)] / 1.5f;
    zoomAt(flash_->scale, size, size, 0.0f, 0.0f);
    flash_->alpha.delay = 10.0f;
    flash_->fadeOut(2);
    playSound(0x3133b);
    playSound(0x3133c);
    speak(random_.next() % 10 + 0xa0ab);
}

// The other gun: a sound every 30 ms, and every 100 ms it hits the first one that stands there.
void LitbusGunRange::burst() {
    if (milliseconds() - soundAt_ > 29) {
        engine_.sound->effect(burstChannel_).play({.id = 0x31335, .mode = -1});
        burstChannel_ = (burstChannel_ + 1) % 24;
        soundAt_ = milliseconds();
    }
    if (milliseconds() - burstAt_ < 100) return;
    burstAt_ = milliseconds();
    for (int i = 0; i < shownTargets_; ++i) {
        Target& target = targets_[at(i)];
        if (target.state != Up || !isThere(*target.image)) continue;
        fallOver(target);
        const float x = target.falling[0].x - (aimX_ * 640.0f) / real(engine_.width);
        const float y = (target.image->place[0].y.value() + real(whole(target.image->height) / 2)) - (aimY_ * 256.0f) / real(engine_.height);
        target.image->drop();
        showAs(*flash_, 0, 0, 0);
        playList(*flash_, kBurstKeys.data(), kBurstParts.data());
        flash_->setPlace(x, y);
        const float size = kShotSize[at(target.way.row)] / 1.5f;
        zoomAt(flash_->scale, size, size, 0.0f, 0.0f);
        flash_->alpha.delay = 10.0f;
        flash_->fadeOut(2);
        return;
    }
}

bool LitbusGunRange::allGone() const {
    return std::all_of(targets_.begin(), targets_.end(), [](const Target& target) {
        const Image& image = *target.image;
        const bool fades = image.stateNow() != -1 && image.alpha.edgeLength != 0.0f && image.visible;
        return (target.state == Away || target.state == Down) && !slides(image) && !fades;
    });
}

bool LitbusGunRange::onContinue() {
    Screen& screen = engine_.screen();
    clearMarks();
    if (run_ < 2) aim();
    switch (run_) {
        case 0:
            if (stillMoves(list_) || wordRuns()) return true;
            run_ = 1;
            if (mode_ == Burst) burstAt_ = soundAt_ = milliseconds() + 500;
            forgetSpoken();
            [[fallthrough]];
        case 1:
            if (!hasFocus()) return true;
            if (allGone()) {
                stopMusic(50);
                run_ = 2;
                return true;
            }
            moveTargets();
            if (mode_ == Shots && (pressed(bit(Key::Decide) | bit(Key::PadL1) | bit(Key::PadR1)) || tapped() || engine_.input->pointers.tapped(1))) shoot();
            else if (mode_ == Burst) burst();
            return true;
        case 2:
            hits_ = static_cast<int>(std::count_if(targets_.begin(), targets_.end(), [](const Target& target) { return target.state == Down; }));
            missed_ = mode_ == Burst ? 0 : static_cast<int>(targets_.size()) - hits_;
            black_.put(255);
            black_.rise(30);
            run_ = 3;
            [[fallthrough]];
        case 3:
            if (stateOf(black_) == Fader<int>::Rising) return true;
            forgetSpoken();
            tint_.fall(-1);
            lifeFrame_->visible = lifeBar_->visible = false;
            playSound(0x31343);
            until_ = milliseconds() + 300;
            run_ = 4;
            [[fallthrough]];
        case 4:
            if (milliseconds() < until_) return true;
            engine_.input->setCursor(0);
            useSceneLayers(front_);
            takeShooters(front_, missed_);
            if (lifeFrame_->stateNow() != -1) lifeFrame_->visible = lifeBar_->visible = true;
            gun_->visible = cross_->visible = false;
            if (missed_ == 0) {
                run_ = 100;
            } else {
                std::array<bool, 10> columns{};
                showShooters(columns);
                playSound(0x31344);
                run_ = 5;
            }
            black_.fall(30);
            return true;
        case 5:
            if (stateOf(black_) == Fader<int>::Falling) return true;
            letShoot();
            run_ = 6;
            [[fallthrough]];
        case 6:
            if (!shotsFly()) run_ = strong_ ? 200 : 100;
            return true;
        case 100:
            if (stateOf(black_) == Fader<int>::Falling) return true;
            result();
            run_ = 101;
            [[fallthrough]];
        case 101:
            if (wordRuns()) return true;
            black_.rise(30);
            run_ = 102;
            [[fallthrough]];
        case 102:
            if (stateOf(black_) == Fader<int>::Rising) return true;
            forgetSpoken();
            for (ImageList* list : {&list_, &targetList_, &front_, &words_, &life_}) list->unlink();  // 0x438e90
            ground_ = news_ = strip_ = nullptr;
            shown_ = false;
            screen.showPicture(kDark, 1);
            run_ = 103;
            return true;
        case 103:
            black_.fall(0);
            if (mode_ != 0) {
                if (variable(kLife) != 0) {
                    clearCell();
                    setVariable(kPlace, kPlacePicture);
                    recordPicture(0, 0, kPlacePicture, 0, 0);
                    drawRecords(20);
                }
                run_ = 104;
            }
            [[fallthrough]];
        case 104:
            if (mode_ != 0) {
                if (screen.busy()) return true;
                if (mode_ == Burst && level_ != 4) playMusic(0x186ad);
            }
            takesInput = false;
            engine_.tasks->findActive();
            readAheadAgain();
            return false;

        // ---- the good news
        case 200:
            run_ = 201;
            return true;
        case 201: {
            if (!engine_.loader->loaded(FileKind::Voices, newsVoice_) || !engine_.loader->loaded(FileKind::Effects, 0x31348)) return true;
            playMusic(0x186e1);
            showWord(3);
            showAs(*news_, 60, 0, 0);
            news_->setPlace(212, 0);
            const auto y = [&](int height) { return real(engine_.height * height / 448); };
            // The exe has the frames and the easing the wrong way round: it is there after a few.
            newsWay_ = {MoveKey{2.0f, 212.0f, y(186), 84.0f}, MoveKey{1.0f, 212.0f, y(74), 51.0f}, MoveKey{2.0f, 212.0f, y(-34), 54.0f}, MoveKey{1.0f, 212.0f, y(10), 103.0f},
                        MoveKey{-1.0f, 212.0f, y(10), -1.0f}};
            moveAlong(*news_, newsWay_);
            newsSince_ = milliseconds();
            growth_ = {};
            growth_.runs = true;
            if (newsVoice_ != 0) speak(newsVoice_);
            run_ = 202;
            return true;
        }
        case 202:
            if (wordPhase_ < 3 || growth_.runs || slides(*news_)) return true;
            until_ = milliseconds();
            playSound(0x31348);
            lifeBefore_ = variable(kLife);
            run_ = 203;
            [[fallthrough]];
        case 203: {
            const int gone = static_cast<int>(milliseconds() - until_);
            const int life = gone < 2000 ? (1000 - lifeBefore_) * gone / 2000 + lifeBefore_ : 1000;
            setVariable(kLife, life);
            showLife(life);
            if (gone < 2000) return true;
            until_ = milliseconds();
            run_ = 204;
            [[fallthrough]];
        }
        case 204:
            if (milliseconds() - until_ <= 999) return true;
            run_ = 205;
            wordPhase_ = 4;
            [[fallthrough]];
        case 205:
            if (wordRuns()) return true;
            black_.rise(60);
            stopMusic(60);
            run_ = 206;
            [[fallthrough]];
        case 206:
            if (stateOf(black_) == Fader<int>::Rising) return true;
            strong_ = false;
            setVariable(kLost, 0);
            if (resultTo_ != 0) setVariable(resultTo_, 2);
            setVariable(kGathered, 0);
            forgetSpoken();
            run_ = 102;
            return true;
        default: return true;
    }
}

// Each hit he takes gives him something, too. In 0x5efd4a.
void LitbusGunRange::tired() {
    if (variable(kMayGrowStrong) == 0) return;
    int gathered = variable(kGathered) + 4;
    if (gathered == kEnough) goodNews();
    setVariable(kGathered, std::min(gathered, kEnough));
}

void LitbusGunRange::goodNews() {  // 0x5f49e0
    strongSince_ = milliseconds();
    strong_ = true;
    beat_ = 0;
    newsVoice_ = chance_.next() % 6 + 0xa0fb;
    engine_.loader->queue(FileKind::Voices, newsVoice_);
    engine_.loader->queue(FileKind::Effects, 0x31348);
}

void LitbusGunRange::showLife(int life) {
    lifeBar_->visible = life != 0;
    if (life != 0) lifeBar(*lifeBar_);
}

void LitbusGunRange::result() {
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
        say(perfectVoice_);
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
        setVariable(kHowWell, 2);
        tell(1);
        say(lostVoice_);
        return;
    }
    showWord(1);
    playSound(0x31349);
    setVariable(kLost, 0);
    tell(2);
    const bool poor = hits_ * 2 < static_cast<int>(targets_.size());
    say(poor ? poorVoice_ : goodVoice_);
    setVariable(kHowWell, poor ? 2 : 1);
}

bool LitbusGunRange::onClose() {
    pixels_.reset();
    goOn();
    over();
    return false;
}

// ---- the drawing

void LitbusGunRange::prepareDraw() {
    if (!shown_) return;
    const float left = real(whole(kViewX - 160.0f));
    if (ground_) ground_->setPlaceMixed(whole(left), kViewY);
    for (int i = 0; i < shownTargets_; ++i) {
        const Target& target = targets_[at(i)];
        for (Image* image : {static_cast<Image*>(target.image), static_cast<Image*>(target.fall)}) {
            if (image) image->place[2].put(left + target.way.dx, (kViewY + target.way.dy) - kFollows[at(target.way.row)] * kViewY);
        }
    }
    if (growth_.runs && news_) {
        const float size = growth_.at(static_cast<int>(milliseconds() - newsSince_));
        if (growth_.runs) zoomAt(news_->scale, size, size, real(news_->canvasWidth() / 2), real(news_->canvasHeight() / 2));
    }
    stepWord();
}

void LitbusGunRange::drawHearts() {
    if (variable(kMayGrowStrong) == 0) return;
    const int now = static_cast<int>(milliseconds() - strongSince_);
    if (beat_ >= 0 && kBeats[at(beat_)] <= now) {
        playSound(0x31347);
        beat_ = beat_ + 1 < static_cast<int>(kBeats.size()) ? beat_ + 1 : -1;
    }
    Image& heart = *heart_;
    heart.visible = true;
    const int alpha = static_cast<int>(lifeFrame_->params.color[0] >> 24);
    const int gathered = variable(kGathered), full = gathered / 4, part = gathered % 4;
    for (int i = 0; i < 5; ++i) {
        heart.setSource(0, 0, 44, 34);  // 0x80c870, 0x80c878
        heart.setPlace(260 + i * 46, 48);
        if (strong_) {
            // They beat one after the other.
            const int gone = std::max(now - i * 32, 0), length = 640 + i * 128;
            const float size = gone < length ? std::fabs(sine((real(gone) * kPi) / real(length)) * (real(i) * 0.4f + 2.0f)) * 0.5f + 1.0f : 1.0f;
            heart.holdScale(size);
            whiten(heart, 32 - whole(sine((real(gone) * kPi) / 1000.0f) * -32.0f));
        }
        if (i < full) {
            heart.draw(alpha);
            heart.setSource(0, 48, 44, 34);
        } else if (i == full && part != 0) {
            heart.setSource(0, 48, real(part * 40 / 4 + 2), 34);
        }
        heart.draw(alpha);
    }
    heart.visible = false;
}

void LitbusGunRange::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene) return;
    if (shown_) {
        list_.draw();
        for (int row = 0; row < 6; ++row) {
            for (int i = 0; i < shownTargets_; ++i)
                if (targets_[at(i)].fall && targets_[at(i)].way.row == row) targets_[at(i)].fall->draw();
            for (int i = 0; i < shownTargets_; ++i)
                if (targets_[at(i)].way.row == row) targets_[at(i)].image->draw();
        }
        plate(0x0000ff, std::min(valueOf(red_), 255));
        front_.draw();
        plate(0x0000ff, std::min(valueOf(tint_), 255));
        words_.draw();
        life_.draw();
        drawHearts();
    }
    drawSpoken();
    plate(0, std::min(valueOf(black_), 255));
}

}  // namespace nyan::luca
