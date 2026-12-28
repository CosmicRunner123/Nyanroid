// The duel; see the header. Addresses without a name are LITBUS_WIN32.exe's.
#include "nyan/luca/tasks/litbus_gun_duel.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "nyan/luca/context.hpp"
#include "nyan/luca/cz_image.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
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

constexpr int kLife = 8003, kHowWell = 6005, kLost = 308;
constexpr int kDark = 65001;
constexpr int kLastRow = 5;

constexpr std::array<std::array<int, 2>, 6> kRows{{{0, 13}, {14, 25}, {26, 35}, {36, 43}, {44, 49}, {50, 53}}};  // 0x897cb0: their places
constexpr std::array<std::array<int, 4>, 6> kCuts{{{0, 0, 48, 150}, {0, 150, 66, 208}, {0, 358, 92, 296},           // 0x80c970
                                                   {112, 0, 128, 414}, {112, 414, 174, 564}, {286, 0, 226, 740}}};
constexpr std::array<int, 6> kBrightness{155, 175, 195, 215, 235, 255};            // 0x7b9cc0
constexpr std::array<float, 6> kFollows{0.0f, 0.02f, 0.04f, 0.06f, 0.08f, 0.1f};   // 0x7b9d30
constexpr std::array<float, 6> kShotSize{0.75f, 1.05f, 1.5f, 2.1f, 2.85f, 3.75f};  // 0x7b9d48
constexpr float kViewX = -320.0f, kViewY = -128.0f;                                // +0x21c8, which nothing changes

// 0x80c940, 0x80c160: the blow. Nothing ends the list, and what the exe takes for its next line is the table of the rows' cuts.
constexpr std::array<Image::ListKey, 5> kBlowKeys{{{0, 0, 0, 48, 255, 0}, {1, 0, 0, 48, 255, 0}, {2, 0, 0, 48, 255, 0}, {3, 0, 0, 48, 255, 0}, {0, 0, 48, 150, 0, 150}}};
constexpr std::array<Image::ListPart, 4> kBlowParts{{{43, 43, 0, 0, 85, 85}, {70, 70, 0, 85, 141, 139}, {125, 125, 0, 224, 250, 249}, {175, 178, 0, 473, 350, 347}}};

}  // namespace

// ---- what only counts

namespace gun_duel {

Spot spotFor(int row, int sideBefore, RandomGenerator& random) {
    struct Columns {
        int apart, middle, off;
    };
    constexpr std::array<Columns, 6> kColumns{{{57, 28, 14}, {66, 33, 16}, {80, 40, 20}, {100, 50, 25}, {133, 66, 33}, {200, 100, 50}}};
    const size_t r = at(std::clamp(row, 0, kLastRow));
    Spot spot;
    spot.side = row == 0 ? random.next() % 2 * 2 - 1 : -sideBefore;
    spot.place = random.between(kRows[r][0], kRows[r][1]);
    const Columns& columns = kColumns[r];
    spot.x = random.between(-columns.off, columns.off) + (spot.place - kRows[r][0]) * columns.apart + columns.middle;
    return spot;
}

Slide slideFor(const Spot& spot, int row, int pictureWidth, bool middle, int screenWidth) {
    constexpr std::array<int, 6> kReach{600, 800, 1000, 1200, 1400, 1600};  // 0x7ba1a0
    const size_t r = at(std::clamp(row, 0, kLastRow));
    int x = whole(real(spot.x * screenWidth) / 800.0f + real(-(pictureWidth / 2))) + 80;
    if (middle) x = 360 - pictureWidth / 2;
    const int beside = (1920 - screenWidth) / 2;
    Slide slide;
    slide.to = (x - 960) * screenWidth / 1920 + beside * 2 / 3 + 960;
    slide.from = slide.to - kReach[r] * spot.side * 300 / 800;
    // Neither of them lies left of here.
    const int least = beside + 960 + kCuts[r][2] / 2 - screenWidth / 2;
    if (slide.to < least) slide.from += least - std::exchange(slide.to, least);
    if (slide.from < least) slide.to += least - std::exchange(slide.from, least);
    return slide;
}

int rowAfter(int row, RandomGenerator& random) { return std::min(row + (random.next() % 100 < 70 ? 1 : 2), kLastRow); }

float stepOf(int row, int side) {
    constexpr std::array<int, 6> kSpeed{22, 24, 25, 27, 28, 30};  // 0x7ba188
    return real(kSpeed[at(std::clamp(row, 0, kLastRow))] * side) / 60.0f * 2.0f;
}

float shake(int gone) {
    const float left = real(800 - gone) / 800.0f;
    return sine((real(gone) * kPi) / (left * 80.0f)) * left;
}

Tremble tremble(int gone) {
    const float left = real(200 - gone) / 200.0f;
    const float wave = sine((real(gone) * kPi) / (left * 50.0f));
    return {left * 48.0f * wave, left * 12.0f * wave};
}

}  // namespace gun_duel

// ---- the task

LitbusGunDuel::LitbusGunDuel(Engine& engine) : LitbusGuns(engine), list_(engine), front_(engine), words_(engine) {
    usesPhases = commandsInOrder = true;
    rule(TaskRule::NoSkipping) = false;  // the one that leaves [0xf2b716] alone
}

LitbusGunDuel::~LitbusGunDuel() = default;

void LitbusGunDuel::startFromScript(ScriptVm& vm) {
    for (int i = 0; i < 20; ++i) vm.operands().s8();  // +0x1fe4, which nothing reads
    if (!startedWithParents()) {
        open_ = run_ = 0;
        start();
    }
    hold();
}

void LitbusGunDuel::listFiles(FileList& list) {
    for (const int id : {0x636b, 0x636c, 0x636d, 0x636e, 0x636f, 0x6370, 0x6373, 0x6374, 0x6375, 0x6388, 0x638b, 0x638e, 0x638f, 0x6394, 0x6395, 0x6391, 0x6392, 0x6397, 0x6398, 0x6399})
        list.add(FileKind::Images, id);
    for (const int id : {0x31334, 0x3133d, 0x3133e, 0x3133f, 0x31342, 0x31343, 0x31346, 0x31349, 0x3134a, 0x3134b, 0x31347, 0x31348}) list.add(FileKind::Effects, id);
    for (int id = 0xa0ab; id < 0xa0bf; ++id) list.add(FileKind::Voices, id);
    for (int id = 0xa0fb; id < 0xa120; ++id) list.add(FileKind::Voices, id);
    RandomGenerator& random = script().context().random;
    perfectVoice_ = random.next() % 4 + 0xa0bf;
    goodVoice_ = random.next() % 17 + 0xa0c3;
    poorVoice_ = random.next() % 4 + 0xa0d4;
    for (const int id : {perfectVoice_, goodVoice_, poorVoice_}) list.add(FileKind::Voices, id);
}

void LitbusGunDuel::onStart() {
    takesInput = true;
    engine_.tasks->findActive();
    shotAt_ = milliseconds() - 10000;
    state_ = ComesUp;
    wordPhase_ = 0;
    rest_ = 0;
    aimX_ = real(engine_.width / 2);
    aimY_ = real(engine_.height / 2);
    ground_ = news_ = strip_ = nullptr;
    shown_ = false;
    random_.seed(seedNow());
    chance_.seed(seedNow());
    hardHits_ = 0;
    images_ = {};
    row_ = 0;
    spot_ = {};
    dx_ = dy_ = 0.0f;
    beat_ = -1;
    strong_ = false;
    black_.reset();
    tint_.reset();
    script().marks.windowBusy = -1;  // [0x8bbf78]
}

void LitbusGunDuel::afterFibers() {
    if ((opening() && open_ > 0 && strip_ && isThere(*strip_)) || spoken_ != 0) languageKey();
}

// ---- it begins

void LitbusGunDuel::openPictures() {
    useSceneLayers(list_);
    ground_ = &open(list_, 0x6373);
    ground_->width = real(whole(ground_->width * 2.5f));
    figure_ = &open(list_, 0x6388);
    open(list_, 0x6395);
    leaper_ = &open(list_, 0x638e);
    struck_ = &open(list_, 0x638f);
    strip_ = &open(words_, 0x6391);  // it is never shown here
    open(words_, 0x6392);
    news_ = &open(words_, 0x636f);
    takeLetters(words_);
    lifeFrame_ = &open(words_, 0x6397);
    heart_ = &open(words_, 0x6398);
    lifeBar_ = &open(words_, 0x6399);
    for (size_t i = images_.size(); i-- > 0;) images_[i] = &list_.addRef();
    miss_ = &open(front_, 0x6374);
    flash_ = &open(front_, 0x6375);
    cross_ = &open(list_, 0x6394);
    gun_ = &open(list_, 0x638b);

    pixels_ = std::make_unique<CzImage>();
    if (const auto file = engine_.loader->get(FileKind::Images, 0x6388)) {
        CzImage decoded;
        if (const CzImage* image = file->image(decoded)) *pixels_ = *image;
    }
}

bool LitbusGunDuel::onOpen() {
    Screen& screen = engine_.screen();
    if (open_ == 0) {
        openPictures();
        makeTexts();
        shown_ = true;
        showAs(*ground_, 0, 0, 0);
        ground_->smooth = 1;
        screen.showPicture(kDark, 1);
        tint_.put(0x70);
        showAs(*gun_, 0, 0, 0);
        gun_->setPlace(engine_.width / 2 - gun_->canvasWidth() / 2, engine_.height - whole(gun_->height));
        showAs(*lifeFrame_, 0, 0, 0);
        lifeFrame_->setPlace(20, 20);
        showAs(*lifeBar_, 0, 0, 0);
        lifeBar_->setPlace(90, 23);
        lifeBar(*lifeBar_);
        playMusic(0x186e3);
        engine_.input->setCursor(2);
        open_ = 1;
        return true;
    }
    if (screen.busy() || stillMoves(list_)) return true;
    showAs(*cross_, 15, 0, 0);
    middleAt(*cross_, aimX_, aimY_);
    cross_->smooth = 1;
    showWord(0);
    speak(0xa101);
    return false;
}

// ---- while it goes on

void LitbusGunDuel::aim() {
    const Input& input = *engine_.input;
    const auto pointAt = [&](float x, float y) {
        const auto [inX, inY] = insideOf(x, y);
        aimX_ = inX, aimY_ = inY;
    };
    if (input.mouse.left.down() || (input.mouse.moved && !input.mouse.ignorePosition)) {
        pointAt(input.mouse.x, input.mouse.y);
    } else {
        const Pointers& pointers = input.pointers;
        if (pointers.down(0) || pointers.tapped(0)) pointAt(pointers[0].position.x, pointers[0].position.y);
        if (pointers.down(1) || pointers.tapped(1)) pointAt(pointers[1].position.x, pointers[1].position.y);
    }
    // (The direction keys count two numbers up and down that nothing reads: +0x21d0, +0x21d4.)
    holdGun(*cross_, *gun_, aimX_, aimY_);
}

bool LitbusGunDuel::opponentHit() const {
    const Image& image = *images_[0];
    if (!isThere(image) || !image.texture) return false;
    const int width = whole(image.width), height = whole(image.height);
    const int left = whole(image.place[2].x.value() + image.place[0].x.value()), top = whole(image.place[2].y.value() + image.place[0].y.value());
    const int row = pixels_->header.width, first = whole(image.sourceY) * row + whole(image.sourceX);
    for (int y = whole(aimY_ - 2.0f); y <= whole(aimY_ + 2.0f); ++y) {
        for (int x = whole(aimX_ - 2.0f); x <= whole(aimX_ + 2.0f); ++x) {
            const int px = x - left, py = y - top;
            if (px < 0 || py < 0 || px >= width || py >= height) continue;
            const size_t pixel = static_cast<size_t>(first + py * row + px) * 4 + 3;
            if (pixel < pixels_->pixels.size() && pixels_->pixels[pixel] != 0) return true;
        }
    }
    return false;  // (The exe can also look at a turned picture, but nothing turns him.)
}

void LitbusGunDuel::shoot() {
    playSound(0x31334);
    shotAt_ = milliseconds();
    const bool hit = opponentHit();
    if (hit && state_ == Moves) state_ = strong_ ? IsHitHard : IsHit;
    Image* image = flash_;
    if (!hit || state_ == IsHit || !strong_) {
        image = miss_;
        showAs(*image, 0, 0, 0);
        image->setCells(image->canvasWidth(), image->canvasHeight() / 4, 0, 3, 30, false);
        image->setCentre(real(image->canvasWidth() / 2), real(image->canvasHeight() / 8));
        image->setPlace(aimX_, aimY_);
    } else {
        showAs(*image, 0, 0, 0);
        playShot(*image);
        image->setPlace(aimX_, aimY_);
        const float size = kShotSize[at(row_)] / 1.5f;
        zoomAt(image->scale, size, size, 0.0f, 0.0f);
    }
    image->alpha.delay = 10.0f;
    image->fadeOut(2);
}

void LitbusGunDuel::comeUp() {
    spot_ = gun_duel::spotFor(row_, spot_.side, random_);
    playSound(0x3133d);
    const std::array<int, 4>& cut = kCuts[at(row_)];
    const int brightness = kBrightness[at(row_)];
    for (size_t i = 0; i < images_.size(); ++i) {
        ImageRef& image = *images_[i];
        image.refer(*figure_);
        image.setSource(cut[0], cut[1], cut[2], cut[3]);
        showAs(image, 12, 0, 0);
        const auto [from, to] = gun_duel::slideFor(spot_, row_, whole(image.width), state_ == Laughs || state_ == GivesUp, engine_.width);
        image.setPlace(from, engine_.height / 2);
        slideX(image, to, 30);
        image.move[0].kind = 2;
        image.wait = real(static_cast<int>(i) * 4);
        image.setColor(255 - static_cast<int>(i) * 40, brightness, brightness, brightness);
        image.smooth = 1;
    }
    since_ = milliseconds();
    dx_ = dy_ = 0.0f;
    ++state_;
}

void LitbusGunDuel::stop() {
    hitX_ = images_[0]->place[0].x.value();
    hitY_ = images_[0]->place[0].y.value();
    for (ImageRef* image : images_) {
        image->finishMove();
        image->setPlace(hitX_, hitY_);
    }
}

void LitbusGunDuel::leave() {
    cross_->fadeOut(30);
    gun_->fadeOut(30);
    if (isThere(*news_)) news_->fadeOut(30);
    tint_.put(0x70);
    tint_.rise(30);
}

void LitbusGunDuel::strike() {
    quake(20.0f);
    playSound(0x31346);
    playSound(random_.next() % 10 + 0xa0b5);
    showAs(*struck_, 0, 0, 0);
    playList(*struck_, kBlowKeys.data(), kBlowParts.data());
    zoomAt(struck_->scale, 2.5f, 2.5f, 0.0f, 0.0f);
    const int y = (random_.next() % 91 + 220) * engine_.height / 544;
    struck_->setPlaceMixed(leaper_->place[0].x.value() - 350.0f, y);
    struck_->alpha.delay = 12.0f;
    struck_->fadeOut(3);
    const int life = std::max(variable(kLife) - (strong_ ? 270 : 210), 0);
    setVariable(kLife, life);
    if (!strong_) gather(6, false);
    showLife(life);
}

void LitbusGunDuel::act() {
    const int64_t now = milliseconds();
    const auto shakeAll = [&](int startsAfter) {
        for (size_t i = 0; i < images_.size(); ++i) {
            ImageRef& image = *images_[i];
            const int gone = std::max(static_cast<int>(now - hitAt_) - startsAfter - static_cast<int>(i) * 20, 0);
            image.place[0].x.put(gun_duel::shake(gone) * real(whole(image.width) * 4) + hitX_);
        }
    };
    const auto anySlides = [&] { return std::any_of(images_.begin(), images_.end(), [](const ImageRef* image) { return slides(*image); }); };
    switch (state_) {
        case Laughs:
        case GivesUp:
            row_ = 4;
            [[fallthrough]];
        case ComesUp: comeUp(); return;
        case Moves:
            dx_ = gun_duel::stepOf(row_, spot_.side) + dx_;
            if (now - since_ < 800) return;
            if (row_ < kLastRow) {
                row_ = gun_duel::rowAfter(row_, random_);
                state_ = ComesUp;
            } else {
                state_ = Leaps;
            }
            return;

        case IsHit:
            state_ = Shakes;
            hitAt_ = now;
            playSound(0x3133e);
            speak(chance_.between(0xa102, 0xa109));
            stop();
            for (ImageRef* image : images_) image->fadeOut(48);
            [[fallthrough]];
        case Shakes:
            if (now - hitAt_ < 800) {
                shakeAll(0);
                return;
            }
            for (ImageRef* image : images_) image->place[0].x.put(hitX_);
            if (row_ < kLastRow) {
                ++row_;
                state_ = ComesUp;
            } else {
                state_ = Leaps;
            }
            return;

        case Leaps: {
            // He is over the player: from above, or so it looks.
            for (ImageRef* image : images_) image->drop();
            showAs(*leaper_, 0, 0, 0);
            const float middle = leaper_->width * 0.5f;
            leaper_->setCentre(middle, 0.0f);
            const int column = random_.next() % 2 + 4;
            leaper_->setPlace((column * 80 + random_.next() % 40 + 20) * engine_.width / 800, 0);
            zoomAt(leaper_->scale, 1.0f, 1.0f, middle, 0.0f);
            strikes_ = real(engine_.height / 2 - 16 + random_.next() % 32);
            speakBeside(chance_.next() % 13 + 0xa113);
            state_ = Falls;
            return;
        }
        case Falls: {
            const int x = (random_.next() % 120 - 60) * 1280 / 960 + 960;
            leaper_->moveTo(x, engine_.height * -60 / 448, 12, -1);
            leaper_->alpha.delay = 12.0f;
            zoomOver(leaper_->scale, 1.75f, 1.75f, leaper_->width * 0.5f, 0.0f, 12, 0, 0);
            leaper_->fadeOut(10);
            state_ = Strikes;
            return;
        }
        case Strikes:
            if (strikes_ != 0.0f && !slides(*leaper_)) {
                strikes_ = 0.0f;
                strike();
            }
            if (isThere(*leaper_)) return;
            row_ = 0;
            if (variable(kLife) == 0) {
                state_ = Laughs;
                leave();
                return;
            }
            if (strong_) {
                // The good news comes once; after that each blow gives him some strength back.
                run_ = isThere(*news_) ? 300 : 200;
                strongSince_ = now;
            }
            state_ = ComesUp;
            return;

        case LaughsOn:
            if (!anySlides()) state_ = Over;
            return;
        case GoesAway:
            if (anySlides()) return;
            for (ImageRef* image : images_) image->fadeOut(30);
            playSound(0x31342);
            state_ = Over;
            return;

        case IsHitHard:
            state_ = Trembles;
            hitAt_ = now;
            playSound(0x3133f);
            ++hardHits_;
            speak(hardHits_ < kHardHits ? chance_.between(0xa10a, 0xa111) : 0xa112);
            stop();
            [[fallthrough]];
        case Trembles: {
            Image& last = *images_[3];
            const int gone = static_cast<int>(now - hitAt_);
            if (gone < 200) {
                const gun_duel::Tremble by = gun_duel::tremble(gone);
                last.place[0].x.put(by.across + hitX_);
                last.place[0].y.put(by.down + hitY_);
                return;
            }
            last.place[0].x.put(hitX_);
            last.place[0].y.put(hitY_);
            state_ = ShakesHard;
            return;
        }
        case ShakesHard:
            if (now - hitAt_ < 1000) {
                shakeAll(200);
                return;
            }
            row_ = 0;
            state_ = ComesUp;
            if (hardHits_ != kHardHits) return;
            state_ = GivesUp;
            leave();
            return;
        default: return;
    }
}

bool LitbusGunDuel::onContinue() {
    Screen& screen = engine_.screen();
    clearMarks();
    if (run_ < 2) aim();
    const auto setLife = [&](int life) {
        setVariable(kLife, life);
        showLife(life);
    };
    switch (run_) {
        case 0:
            if (stillMoves(list_) || wordRuns()) return true;
            run_ = 1;
            forgetSpoken();
            [[fallthrough]];
        case 1:
            if (!hasFocus()) return true;
            act();
            if (state_ == Over) {
                rest_ = 60;
                stopMusic(60);
                run_ = 2;
                return true;
            }
            if (state_ != ComesUp && state_ != Moves) return true;
            if (shotAsked() && milliseconds() - shotAt_ >= 100) shoot();
            return true;
        case 2:
            if (rest_ > 0) {
                --rest_;
                return true;
            }
            black_.put(255);
            run_ = 100;
            [[fallthrough]];
        case 100:
            engine_.input->setCursor(0);
            if (variable(kLife) == 0) {
                setVariable(kLost, 1);
                setVariable(kHowWell, 1);
            } else {
                black_.put(0);
                showWord(1);
                playSound(0x31349);
                setVariable(kLost, 0);
                setVariable(kHowWell, 0);
            }
            run_ = 101;
            [[fallthrough]];
        case 101:
            if (wordRuns()) return true;
            black_.put(255);
            black_.rise(30);
            run_ = 102;
            [[fallthrough]];
        case 102:
            if (changes(black_)) return true;
            forgetSpoken();
            screen.showPicture(kDark, 1);
            black_.fall(0);
            takesInput = false;
            engine_.tasks->findActive();
            readAheadAgain();
            shown_ = false;
            return false;

        // ---- the good news
        case 200:
            strongSince_ = milliseconds();
            run_ = 201;
            return true;
        case 201:
            if (!engine_.loader->loaded(FileKind::Voices, newsVoice_) || !engine_.loader->loaded(FileKind::Effects, 0x31348)) return true;
            playMusic(0x186e1);
            bringNews(96);
            run_ = 202;
            return true;
        case 202:
            if (milliseconds() - newsSince_ <= 1000) return true;
            speakBeside(newsVoice_);
            run_ = 203;
            return true;
        case 203:
            if (wordPhase_ < 3 || !newsStands()) return true;
            until_ = milliseconds();
            tint_.fall(30);
            run_ = 204;
            playSound(0x31348);
            lifeBefore_ = variable(kLife);
            [[fallthrough]];
        case 204: {
            const int gone = static_cast<int>(milliseconds() - until_);
            if (gone < 1000) {
                setLife((1000 - lifeBefore_) * gone / 1000 + lifeBefore_);
                return true;
            }
            setLife(1000);
            run_ = 205;
            until_ = milliseconds();
            [[fallthrough]];
        }
        case 205:
            if (milliseconds() - until_ <= 999) return true;
            run_ = 206;
            wordPhase_ = 4;
            [[fallthrough]];
        case 206:
            if (wordRuns()) return true;
            forgetSpoken();
            stopMusic(60);
            run_ = 207;
            [[fallthrough]];
        case 207:
            if (engine_.sound->music().busy()) return true;
            run_ = 1;
            playMusic(0x186e3);
            return true;
        case 300:
            until_ = milliseconds();
            run_ = 301;
            playSound(0x31348);
            lifeBefore_ = variable(kLife);
            [[fallthrough]];
        case 301: {
            const int gone = static_cast<int>(milliseconds() - until_);
            if (gone < 500) {
                setLife(gone * 110 / 500 + lifeBefore_);
                return true;
            }
            setLife(lifeBefore_ + 110);
            run_ = 302;
            [[fallthrough]];
        }
        case 302:
            if (milliseconds() - until_ < 1500) return true;
            forgetSpoken();
            until_ = milliseconds();
            run_ = 1;
            return true;
        default: return true;
    }
}

void LitbusGunDuel::goodNews() {
    if (strong_) return;
    LitbusGuns::goodNews();
    strong_ = true;
}

void LitbusGunDuel::showLife(int life) {
    lifeBar_->visible = life != 0;
    if (life != 0) lifeBar(*lifeBar_);
}

bool LitbusGunDuel::onClose() {
    pixels_.reset();
    goOn();
    return false;
}

// ---- the drawing

void LitbusGunDuel::prepareDraw() {
    if (!shown_) return;
    const int left = whole(kViewX - 160.0f);
    if (ground_) ground_->setPlaceMixed(left, kViewY);
    for (ImageRef* image : images_)
        if (image) image->place[2].put(real(left) + dx_, (dy_ + kViewY) - kFollows[at(row_)] * kViewY);
    growNews();
    stepWord();
}

void LitbusGunDuel::draw(DrawStep step) {
    if (step != DrawStep::Scene || !shown_) return;
    list_.draw();
    front_.draw();
    plate(0x0000ff, std::min(valueOf(tint_), 255));
    words_.draw();
    if (isThere(*lifeFrame_)) drawHearts(*heart_, *lifeFrame_, run_ >= 200, false);
    drawSpoken();
    plate(0, std::min(valueOf(black_), 255));
}

}  // namespace nyan::luca
