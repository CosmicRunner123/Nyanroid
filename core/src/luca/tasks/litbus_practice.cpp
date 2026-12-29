// The page of the batting practice of LITBUS_WIN32.exe: tasks/litbus_practice.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_practice.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "nyan/luca/context.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/image_layer.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/texture_store.hpp"
#include "nyan/luca/script_file.hpp"

namespace nyan::luca {

namespace {

float real(int v) { return static_cast<float>(v); }

constexpr int kMusic = 0x186ac;
constexpr int kDark = 0xfde9;                               // the solid black picture 0x596980 leaves behind
constexpr int kVarPaused = 0x400, kVarDay = 0x1773, kVarText = 0x17b7, kVarWon = 0x17bc, kVarHas = 0x1f6f;
constexpr int kWonVariables = 0x78;
constexpr int kBox = 0xf78, kFace = 0xf7c;                  // what is said
constexpr int kView = 0xc9, kGround = 0xcb, kEverywhere = 0;  // the numbers of the areas: the camera's picture, the batter's, the screen
constexpr int kPicGround = 0x79b5, kPicButtons = 0x79b6, kPicWide = 0x79b7;
constexpr uint32_t kEnglishForm = 0x7a948c, kAskToEnd = 0x7a9458, kAskToEndEnglish = 0x7a9430;

bool fades(const Image& image) {  // 0x462670
    return image.stateNow() != -1 && image.alpha.edgeLength != 0.0f && image.visible;
}

}  // namespace

// The films of the pictures: the exe's parts have six numbers, Image::ListPart has eight.
struct practice::Films {
    static constexpr size_t kParts = 256;
    explicit Films(const ExeImage& exe) : exe(exe) {}

    const Image::ListPart* parts(uint32_t address) {
        std::vector<Image::ListPart>& made = partsAt[address];
        if (!made.empty()) return made.data();
        made.resize(kParts);
        for (size_t i = 0; i < kParts; ++i) {
            const uint32_t at = address + 12 * static_cast<uint32_t>(i);
            const auto n = [&](uint32_t k) { return static_cast<int16_t>(exe.u16(at + 2 * k)); };
            made[i] = {n(0), n(1), n(2), n(3), n(4), n(5)};
        }
        return made.data();
    }
    const Image::ListKey* keys(uint32_t address) {
        std::vector<Image::ListKey>& made = keysAt[address];
        for (uint32_t at = address; made.empty() || (made.back().last == 0 && made.size() < 4096); at += 12) {
            const auto n = [&](uint32_t k) { return static_cast<int16_t>(exe.u16(at + 2 * k)); };
            made.push_back({n(0), n(1), n(2), n(3), n(4), n(5)});
        }
        return made.data();
    }

    const ExeImage& exe;
    std::map<uint32_t, std::vector<Image::ListPart>> partsAt;
    std::map<uint32_t, std::vector<Image::ListKey>> keysAt;
};

LitbusPractice::LitbusPractice(Engine& engine)
    : LitbusEffect(engine), list_(std::make_unique<ImageList>(engine)), menuList_(std::make_unique<ImageList>(engine)),
      texts_{Text(engine), Text(engine)} {
    usesPhases = true;  // +0x9d0
    random_.seed(seedNow());
    if (engine.exe) menu_ = practice::Menu(*engine.exe);
    stepsItself(black_), stepsItself(shade_);
    black_.skips = shade_.skips = true;  // +0x40: 0x594e97, 0x594eb1
}

LitbusPractice::~LitbusPractice() = default;

// ---- the script's commands

void LitbusPractice::party(Context&, int day, int light, int part) {
    const auto fresh = [&] {
        scene_.reset();
        field_ = std::make_unique<practice::Field>(*this, random_, ImageWorld::of(engine_).crtRandSeed);
        field_->day = day;
        field_->light = light;
        field_->part = part;
    };
    if (day == 20) {
        // Nothing is played: what twenty throws bring.
        fresh();
        for (int i = 0; i < kWonVariables; ++i) setVariable(kVarWon + i, 0);
        field_->placeEverybody();
        field_->readAbilities();
        field_->thrownBalls = 20;
        field_->spendPoints();
        field_->writeAbilities();
        return;
    }
    fresh();
    if (!jumping()) {
        if (!startedWithParents()) start();
        hold();
        return;
    }
    if (day == 15 && light == 0 && part == 10) {
        SoundRecord& music = script().context().sounds.music;
        music.id = kMusic;
        music.mode = 2;
        music.volume.set(1.0f);
    }
}

// The exe has a second object for it, which nobody sees. It is made at the first call, and its random numbers go on from there.
void LitbusPractice::partyFunction(Context&, int day, int light, int part) {
    if (!otherSeeded_) {
        otherRandom_.seed(seedNow());
        otherSeeded_ = true;
    }
    practice::Field field(*this, otherRandom_, ImageWorld::of(engine_).crtRandSeed);
    for (int i = 0; i < kWonVariables; ++i) setVariable(kVarWon + i, 0);
    field.day = day;
    field.light = light;
    field.part = part;
    field.placeEverybody();
    field.readAbilities();
    field.thrownBalls = 20;
    field.spendPoints();
    field.writeAbilities();
    // Booked, but the points stay (0x5c8620 takes them away).
    for (int who = 0; who < practice::kTeam; ++who) {
        if (variable(kVarDay) == 20 && !field.figures[static_cast<size_t>(who)].present) continue;
        for (int i = 0; i < practice::kAbilityKinds; ++i) {
            const int has = kVarHas + who + 15 * i;
            if (const int won = variable(has - (kVarHas - kVarWon)); won >= 0) setVariable(has, variable(has) + won);
        }
    }
}

bool LitbusPractice::partyAhead(Context&, int day, int light, int part) {
    if (day == 20) return false;
    FileList ahead;
    listFiles(ahead, day, light, part);
    ahead.request(*engine_.loader);
    ahead.clear(*engine_.loader);
    return true;
}

// ---- opening

void LitbusPractice::listFiles(FileList& list) {
    if (field_ && field_->day != 20) listFiles(list, field_->day, field_->light, field_->part);
}

void LitbusPractice::listFiles(FileList& list, int day, int light, int part) {
    list.add(FileKind::Music, kMusic);
    for (int id = 0x314c0; id < 0x314e6; ++id) list.add(FileKind::Effects, id);
    for (int id = 0x3151d; id < 0x3152b; ++id) list.add(FileKind::Effects, id);
    for (int id = 0x7919; id < 0x7992; ++id) list.add(FileKind::Images, id);
    list.add(FileKind::Images, light + (day == 17 && part > 29 ? 0x798d : 0x798a));
    for (const int id : {0x7992, 0x79c7, 0x7997}) list.add(FileKind::Images, light + id);
    for (const int id : {0x79b5, 0x79b6, 0x79b7, 0x7995, 0x7996, 0x7990, 0x7991}) list.add(FileKind::Images, id);
    for (int id = 0x79ae; id <= 0x79e0; ++id) list.add(FileKind::Images, id);
    LitbusPracticeGrowth::listFiles(list, light);
}

void LitbusPractice::onStart() {
    drawn_ = false;
    takesInput = true;
    engine_.tasks->findActive();
    for (Text& text : texts_) {
        text.create(492, 8, 800);  // 0x594fd0
        text.baseSize = 28;
        text.lineSpacing = 8;
        text.setShadow(0, 0, 0);
        text.clear();
    }
    random_.seed(seedNow());
    if (!words_) words_ = std::make_unique<practice::Words>(*engine_.exe);
    if (!films_) films_ = std::make_unique<practice::Films>(*engine_.exe);
    menu_.reset();
    areas_ = {};
    speechLeft_ = 0;
    voiceWaits_ = false;
    // The window goes, and is there anew for the explanations.
    engine_.messageWin().end();
    engine_.messageWin().start();
    setVariable(kVarText, 0);
    steeredAt_ = milliseconds() - 1000;
    flingX_ = flingZ_ = 0;
    zone_ = touched_ = -1;  // (+0x12d4 and +0x1290 are as the last practice has left them: 0x5956c0 does not set them)
    step_ = 0;
    state_ = kPlay;
    closing_ = 0;
    shown_ = {};  // the last practice's pictures went with its list (the exe's are the task's own, 0x5956c0 doesn't touch them)
    pause(false);
    loops_ = {};
    shade_.put(0);
    black_.put(255);
    script().marks.windowBusy = 1;
}

Image& LitbusPractice::openAt(int offset, int picture) {
    practice::Sprite& sprite = scene_->at(offset);
    sprite = {};
    sprite.picture = sprite.key = picture;
    sprite.serial = 1;
    follow(offset);
    return *shown_[static_cast<size_t>(offset - practice::Scene::kFirst) / 4].image;
}

void LitbusPractice::openPictures() {
    // (0x79af, 0x7990, 0x791c, 0x79ae and the like at +0x5aa0 to +0x5acc are opened only to be kept in memory.)
    openAt(kBox, 0x7995);
    openAt(0xff0, 0x7919);
    openAt(0xff4, 0x7919);
    openAt(0xff8, 0x791b);
    // (+0xfd0 to +0xfdc are opened, too, and never shown.)
    ground_ = &open(*menuList_, kPicGround);
    Image& small = open(*menuList_, kPicButtons);
    Image& wide = open(*menuList_, kPicWide);
    for (int i = 0; i < practice::Menu::kButtons; ++i) {
        const bool isWide = i >= practice::Menu::kHold;
        const int v = isWide ? (i - practice::Menu::kHold) * 0x40 : engine_.exe->i32(0x76a0d0 + 4 * static_cast<uint32_t>(i)) * 0x40;
        for (auto* row : {&buttons_, &lit_}) {
            Image& image = menuList_->add(isWide ? wide : small);
            image.setSource(isWide ? 128.0f : 64.0f, real(v), isWide ? 128.0f : 64.0f, 64.0f);
            image.setSize(isWide ? 128 : 64, 64);
            (*row)[static_cast<size_t>(i)] = &image;
        }
    }
}

// 0x59c270
void LitbusPractice::begin() {
    field_->readAbilities();
    field_->notice = 120;
    field_->line = -1;
    field_->queue.clear();
    field_->setUp();
    field_->request = 1;
    scene_->setUp();
    menu_.dim(*field_);
    scene_->hideGuide(0);
    scene_->hideGuide(1);
    // The exe's own pictures are open from here on: 0x45cbc0 has seen them hidden before the first draw shows them.
    for (int offset = practice::Scene::kFirst; offset < practice::Scene::kEnd; offset += 4) follow(offset);
    setVariable(kVarPaused, 0);
}

bool LitbusPractice::onOpen() {
    if (step_ < 3) {
        scene_ = std::make_unique<practice::Scene>(*field_, *engine_.exe);
        scene_->screenWidth = engine_.width;
        scene_->screenHeight = engine_.height;
        openPictures();
        begin();
        black_.put(255);
        black_.fall(30);
        drawn_ = true;
        step_ = 3;
    }
    step(read());
    if (engine_.screen().opening()) return true;
    if (!field_->flag84) engine_.scriptSounds().playMusic(kMusic, 2, 1.0f);  // 0x594b10
    if (!field_->skippable) {
        engine_.input->pointers.use();
        engine_.input->keys.use(bit(Key::PadR1));
        clearHurry();
        clearMarks();
    }
    return false;  // (+0xa50 stays 0)
}

// ---- the frame

// The menu's buttons: the list +0x11f8.
int LitbusPractice::buttonAt(float x, float y) const {
    x = std::clamp(x, 0.0f, real(engine_.width - 1));
    y = std::clamp(y, 0.0f, real(engine_.height - 1));
    for (size_t i = 0; i < areas_.size(); ++i)
        if (areas_[i].holds(x, y)) return static_cast<int>(i);
    return -1;
}

// What is played with: the list +0x118c, 0x5966a5 to 0x596761. The last of its areas is the whole screen.
int LitbusPractice::zoneAt(float x, float y) const {
    x = std::clamp(x, 0.0f, real(engine_.width - 1));
    y = std::clamp(y, 0.0f, real(engine_.height - 1));
    const std::array<int, 12>& w = field_->window;
    if (practice::Menu::Area{real(w[6]), real(w[7]), real(w[8]), real(w[9])}.holds(x, y)) return kView;
    if (practice::Menu::Area{real(w[0]), real(w[1]), real(w[2]), real(w[3])}.holds(x, y)) return kGround;
    return kEverywhere;
}

practice::Input LitbusPractice::read() {
    const Input& input = *engine_.input;
    const Keys& keys = input.keys;
    const Pointers& pointers = input.pointers;
    practice::Input in;
    in.held = static_cast<uint32_t>(keys.held & ~keys.used);
    in.run = keys.isHeld(bits(Key::PadL1, Key::Ctrl, Key::C));
    const bool decides = keys.isPressed(bits(Key::Decide, Key::Space));
    in.swing = decides || tapped() || letGo_ == kEverywhere || letGo_ == kGround;
    in.pressed = keys.isPressed(~uint64_t{0});
    in.stickX = !keys.stickXUsed;
    in.stickY = !keys.stickYUsed;
    in.axisX = keys.stick().x * 128.0f;
    in.axisY = keys.stick().y * 128.0f;
    in.zone = zone_;
    in.dragging = pointers.down();
    in.dragX = pointers.dragX();
    in.dragY = pointers.dragY();
    in.flingX = pointers.speedX();
    in.flingY = pointers.speedY();
    in.go = decides || keys.isPressed(Action::NextWholeMessage) || tapped();
    return in;
}

void LitbusPractice::steer(const practice::Input& in) {
    practice::Field& f = *field_;
    if (in.zone == kView) {
        if (in.dragging) {
            steeredAt_ = milliseconds();
            f.steerX = holdX_ - in.dragX * 10.0f;
            f.steerZ = in.dragY * 10.0f + holdZ_;
            flingX_ = in.flingX * -10.0f;
            flingZ_ = in.flingY * 10.0f;
        }
    } else if (milliseconds() - steeredAt_ < 1000) {
        const auto slows = [](float& speed, float& place) {
            if (speed == 0.0f) return;
            const float now = speed < 0.0f ? speed + 20.0f : speed - 20.0f;
            const bool turned = speed < 0.0f ? 0.0f < now : now < 0.0f;
            speed = now;
            if (!turned && now != 0.0f) place += now;
        };
        slows(flingX_, f.steerX);
        slows(flingZ_, f.steerZ);
    }
    const int aside = (0xa29 - f.window[8]) / 2;
    f.steerX = std::clamp(f.steerX, real(aside * -10), real(aside * 10));
    f.steerZ = std::min(std::max(f.steerZ, 0.0f), real((0x44d - f.window[9]) * 10));
    f.steering = milliseconds() - steeredAt_ < 1000;
}

void LitbusPractice::step(const practice::Input& in) {
    steer(in);
    if (field_->noticePage == 0) {
        field_->step(in);
        play(field_->takeSound());
    }
    field_->stepWords(in.go);
    if (field_->noticePage == 0) play(field_->takeSound());
}

void LitbusPractice::takeHold() {
    const Pointers& pointers = engine_.input->pointers;
    const Pointer& finger = pointers[0];
    if (zone_ == -1 && pointers.steady()) {  // 0x4fe3e0
        const bool flicks = finger.earlyFlick.x != 0.0f || finger.earlyFlick.y != 0.0f;  // 0x4ff580
        const Point at = flicks ? finger.quickPlace : finger.position;
        if (const int area = zoneAt(at.x, at.y); area >= 0) {
            zone_ = touched_ = area;
            if (area == kView) {
                field_->steerX = holdX_ = field_->camera.x;
                field_->steerZ = holdZ_ = field_->camera.z;
            } else if (area == kEverywhere || area == kGround) {
                field_->dragX = field_->dragFromX = field_->batter.x;
                field_->dragY = field_->dragFromY = field_->batter.z;
            }
        }
    }
    letGo_ = -1;
    if (!pointers.down()) {
        if (zone_ >= 0) letGo_ = zone_;
        zone_ = -1;
        if (!pointers.flicksUp()) touched_ = -1;
    }
}

bool LitbusPractice::menuAsked() {
    const Input& input = *engine_.input;
    const bool asked = input.keys.isPressed(bits(Key::PadX, Key::Escape, Key::W)) ||
                       (touched_ != kView && touched_ != kGround && input.pointers.flicksUp()) || input.mouse.right.clicked();
    return asked && !pageAbove() && field_->noticePage == 0 && !field_->flag89;
}

bool LitbusPractice::onContinue() {
    if (voiceWaits_) voiceWaits_ = false;  // it is asked for as the voice + 50001, which no file is
    for (int& loop : loops_)
        if (loop != 0 && !engine_.sound->effect(loop - 1).busy()) loop = 0;
    const auto finishes = [this] {
        black_.put(255);
        black_.rise(30);
        state_ = kFilesOfGrowth;
    };
    if (pageAbove()) {
        pause(true);
        return true;
    }
    switch (state_) {
        case kPlay: {
            pause(false);
            script().marks.filmRuns = !field_->skippable;
            if (field_->skippable && hurried()) {
                black_.put(255);
                black_.rise(0);
                state_ = kFilesOfGrowth;
                field_->over = true;
                break;
            }
            takeHold();
            if (menuAsked()) {
                playSystemSound(2);
                state_ = kMenuComes;
                break;
            }
            languageKey();
            const practice::Input in = read();
            // It goes on when any of the frame's steps leaves it unfinished: 0x596dc0.
            bool goesOn = frameStep() == 0;
            for (int i = 0; i < frameStep(); ++i) {
                step(in);
                goesOn = goesOn || !field_->over;
            }
            if (!goesOn) {
                engine_.input->pointers.use();
                finishes();
            }
            break;
        }
        case kFilesOfGrowth: {
            FileList next;
            LitbusPracticeGrowth::listFiles(next, field_->light);
            next.request(*engine_.loader);
            next.clear(*engine_.loader);
            state_ = kDarkens;
            break;
        }
        case kDarkens: {
            if (changes(black_)) break;
            engine_.screen().showPicture(kDark, 1);  // 0x4b5670
            drawn_ = false;
            return false;  // (+0xa50 stays 0: what closes it begins a frame later, 0x471870)
        }
        default: menuFrame(); break;
    }
    return true;
}

// ---- the menu

void LitbusPractice::menuOpens() {
    // 0x596ee4: hidden at once. The pictures make their step before the practice draws and shows them again: their films miss one.
    for (const int offset : {0xc80, 0xc7c, 0xd10, 0xca0}) {
        scene_->at(offset).shown = false;
        follow(offset);
    }
    speechLeft_ = 0;
    shade_.put(0xa0);
    shade_.rise(12);
    ground_->show(12);
    const int middle = (engine_.height - static_cast<int>(ground_->height)) / 2;
    ground_->setPlace(Image::kMiddle, engine_.height + middle);
    slideY(*ground_, middle, 12);
    for (int i = 0; i < practice::Menu::kButtons; ++i) {
        // 0x7c0b90 to 0x7c0be8
        static constexpr std::array<int, 2> kWide{630, 782};
        const int x = i < practice::Menu::kHold ? 35 + 80 * (i % practice::Menu::kRow) : kWide[static_cast<size_t>(i - practice::Menu::kHold)];
        const int y = i < practice::Menu::kRow ? 12 : i < practice::Menu::kHold ? 92 : 52;
        for (Image* image : {buttons_[static_cast<size_t>(i)], lit_[static_cast<size_t>(i)]}) {
            image->parent = ground_;
            image->setPlace2(x, y);
        }
        buttons_[static_cast<size_t>(i)]->show(12);
        lit_[static_cast<size_t>(i)]->show(0);
    }
    menu_.open();
    snaps_ = true;
    state_ = kMenu;
}

void LitbusPractice::menuCloses(bool slides) {
    if (stateOf(shade_) != Fader<int>::Falling) shade_.fall(12);
    if (slides) slideY(*ground_, (engine_.height - static_cast<int>(ground_->height)) / 2 + engine_.height, 12);
    const auto goes = [](Image& image) {
        if (image.visible && !image.fadesOut()) image.fadeOut(12);
    };
    goes(*ground_);
    for (int i = 0; i < practice::Menu::kButtons; ++i) {
        goes(*buttons_[static_cast<size_t>(i)]);
        if (lit_[static_cast<size_t>(i)]->visible) lit_[static_cast<size_t>(i)]->hide();
    }
    if (slides) engine_.input->pointers.use();
    state_ = kPlay;
}

void LitbusPractice::menuFrame() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    const Pointers& pointers = input.pointers;
    const auto runsOut = [this] {
        chosenLeft_ -= frameStep();
        if (chosenLeft_ > 0) return false;
        chosenLeft_ = 0;
        return true;
    };
    switch (state_) {
        case kMenuComes: menuOpens(); return;
        case kMenu: break;
        case kChosen:
            if (!runsOut()) return;
            menu_.choose(*field_);
            state_ = kMenu;
            if (!byKeys_) menu_.current = -1;
            return;
        case kHolds:
            if (!runsOut()) return;
            field_->held = !field_->held;
            menuCloses(false);
            return;
        case kAsks:
            if (!runsOut()) return;
            pause(true);
            engine_.dialog().ask(Dialog::kQuestion, {utf8ToUtf16(engine_.exe->string(kAskToEnd)), utf8ToUtf16(engine_.exe->string(kAskToEndEnglish)), {}});
            state_ = kAsked;
            return;
        case kAsked: {
            const Dialog& dialog = engine_.dialog();
            if (dialog.answer < 0 || (dialog.startedWithParents() && !dialog.leaving)) return;  // 0x49d250
            if (dialog.answer == 1) {
                field_->thrownBalls += field_->throwsLeft - field_->throwsEnd;
                if (variable(kVarPaused) != 0) setVariable(kVarPaused, 0);
                field_->over = true;
                state_ = kPlay;
            } else {
                if (!byKeys_) menu_.current = -1;
                state_ = kMenu;
            }
            return;
        }
        default: return;
    }

    languageKey();
    if (snaps_ && !slides(*ground_)) {  // 0x462840
        if (engine_.options->snapPointer == 2 && menu_.current >= 0) {  // 0x4ef4d0
            const Image& at = *buttons_[static_cast<size_t>(menu_.current)];
            input.moveCursor({real(static_cast<int>(at.placeX(true) + real(static_cast<int>(at.width) / 2))),
                              real(static_cast<int>(at.placeY(true) + real(static_cast<int>(at.height) / 2)))});
        }
        snaps_ = false;
    }
    pause(true);
    if (changes(shade_) || fades(*ground_)) return;  // 0x4625f0, 0x462670
    zone_ = -1;
    const auto usable = [this](int button) {
        return button >= 0 && button < practice::Menu::kButtons && areas_[static_cast<size_t>(button)].there();
    };
    const auto blinks = [this] { blinkFrom_ = clock() + 15; };
    const auto over = [&](int button) {
        if (!usable(button)) return;
        if (menu_.current != button) blinks();
        menu_.current = button;
    };
    if (engine_.options->unused != 0 && input.mouse.moved && !input.mouse.ignorePosition) over(buttonAt(input.mouse.x, input.mouse.y));  // 0x88e5b0
    const auto underFinger = [&] {
        const Pointer& finger = pointers[0];
        const Point at = finger.earlyFlick.x != 0.0f || finger.earlyFlick.y != 0.0f ? finger.quickPlace : finger.position;
        return buttonAt(at.x, at.y);
    };
    if (pointers.down()) over(underFinger());
    if (keys.isRepeated(bits(Key::Decide, Key::Space)) || tapped()) {  // 0x498c70: held down, it chooses again and again
        byKeys_ = !tapped();
        if (tapped()) menu_.current = underFinger();
        if (usable(menu_.current)) {
            playSystemSound(4);
            chosenLeft_ = 25;
            state_ = menu_.current == practice::Menu::kHold ? kHolds : menu_.current == practice::Menu::kEnd ? kAsks : kChosen;
            return;
        }
    }
    if (!field_->flag91 && zone_ == -1 && pointers.flicksUp()) {
        playSystemSound(2);
        chosenLeft_ = 0;
        state_ = kAsks;
        return;
    }
    const practice::Menu::There there = [this](int button) {
        return button >= 0 && button < practice::Menu::kButtons && isThere(*buttons_[static_cast<size_t>(button)]);
    };
    if (keys.isRepeated(bit(Key::Left))) {
        input.hideCursor();  // 0x4eefe0
        playSystemSound(3);
        menu_.left(there);
        blinks();
    }
    if (keys.isRepeated(bit(Key::Right))) {
        input.hideCursor();  // 0x4eefe0
        playSystemSound(3);
        menu_.right(there);
        blinks();
    }
    if (keys.isRepeated(bits(Key::Up, Key::Down))) {
        input.hideCursor();
        if (menu_.upOrDown(there)) {
            playSystemSound(3);
            blinks();
        }
    }
    if (keys.isPressed(bits(Key::PadX, Key::Cancel, Key::Escape, Key::X)) || (zone_ == -1 && pointers.flicksDown()) || input.mouse.right.clicked()) {
        playSystemSound(2);
        menuCloses(true);
    }
}

void LitbusPractice::menuPictures() {
    if (state_ <= kMenuComes || state_ > kAsks) return;  // 0x59a27a; while it asks they stay as they are
    const int glow = practice::Menu::glow(static_cast<int>(clock() - blinkFrom_), chosenLeft_);
    for (int i = 0; i < practice::Menu::kButtons; ++i) {
        const auto n = static_cast<size_t>(i);
        const practice::Menu::Look look = menu_.look(i, *field_);
        const int w = i < practice::Menu::kHold ? 64 : 128;
        Image &image = *buttons_[n], &lit = *lit_[n];
        const auto cut = [&](Image& each, const practice::Menu::Cell& cell) {
            each.setSource(real(cell.u), real(cell.v), real(w), 64.0f);
            each.setSize(w, 64);
        };
        cut(image, look.plain);
        cut(lit, look.lit);
        image.visible = look.shown;  // 0x59a2a7
        areas_[n] = look.active && isThere(image) ? practice::Menu::Area{image.left() - 12.0f, image.top() - 12.0f, image.width + 24.0f, image.height + 24.0f}
                                                  : practice::Menu::Area{};
        lit.visible = i == menu_.current;
        if (lit.visible && glow >= 0) lit.setColor(glow, 255, 255, 255);
    }
}

// ---- closing

bool LitbusPractice::onClose() {
    SoundChannel& voice = engine_.sound->voice(0);
    if (closing_ == 0) {
        field_->spendPoints();
        field_->writeAbilities();
        voice.stop(0);
        ++closing_;  // and on at once, unless a voice was heard: 0x597f8a
    }
    if (voice.busy()) return true;
    for (int i = 0; i < SoundPlayer::kEffects; ++i) engine_.sound->effect(i).stop(0);
    drawn_ = false;
    if (!hurried()) clearMarks();
    pause(false);
    goOn();
    script().marks.windowBusy = 0;
    script().marks.filmRuns = false;
    script().startReadingAhead(true);  // 0x43dcb0, 0x485e10 to 0x5980ff
    return false;
}

void LitbusPractice::onEnd() {
    script().marks.windowBusy = 0;
    script().marks.filmRuns = false;
    drawn_ = false;
    list_->unlink();
    menuList_->unlink();
    shown_ = {};
    ground_ = nullptr;
    buttons_ = lit_ = {};
}

// ---- what the field asks for

bool LitbusPractice::pageAbove() {
    for (const Task* task : engine_.tasks->all())
        if (const auto* event = dynamic_cast<const LitbusPracticeEvent*>(task)) return event->startedWithParents();
    return false;
}

void LitbusPractice::play(const practice::Sound& sound) {
    if (!sound) return;
    ScriptSounds::Effect effect;
    effect.id = sound.id;
    effect.mode = 0;
    effect.volume = real(sound.volume) / 255.0f;
    if (sound.slot >= 0) {  // 0x594bd0: a place has the effects' channel before it for its own, and the sound is begun anew when it ends
        effect.channel = sound.slot - 1;
        loops_[static_cast<size_t>(sound.slot)] = sound.slot;
    }
    engine_.scriptSounds().playEffect(effect);
}

bool LitbusPractice::looping(int slot) {
    const int loop = loops_[static_cast<size_t>(slot)];
    return loop != 0 && engine_.sound->effect(loop - 1).busy();
}

void LitbusPractice::stopLoop(int slot) {
    int& loop = loops_[static_cast<size_t>(slot)];
    if (loop != 0) engine_.scriptSounds().stopEffect(loop - 1, 0, 0);
    loop = 0;
}

bool LitbusPractice::speaking() { return voiceWaits_ || engine_.sound->voice(0).busy(); }

void LitbusPractice::playAtOnce(int sound) { playSound(sound); }

void LitbusPractice::cutVoice() { engine_.sound->voice(0).stop(0); }

// 0x5a74f0
void LitbusPractice::tell(const practice::Speech& speech) {
    if (!pageAbove() && speech.voice > 0) voiceWaits_ = !engine_.sound->voice(0).play({.id = speech.voice, .mode = -1});
    practice::Sprite& box = scene_->at(kBox);
    box.shown = true;
    box.x[0] = 0;
    box.y[0] = 0x202;
    practice::Sprite& face = scene_->at(kFace);
    const int serial = face.serial + 1;
    face = {};
    face.serial = serial;
    face.picture = face.key = speech.face;
    face.light = field_->light == 1 || field_->light == 2 ? field_->light : 0;
    face.shown = true;
    face.y[0] = 0x1ba;
    follow(kBox);
    follow(kFace);
    const Image& at = *shown_[static_cast<size_t>(kBox - practice::Scene::kFirst) / 4].image;
    const practice::Words::Text words = words_->find(speech.words ? speech.words : speech.voice, speech.which);
    const auto wide = [this](uint64_t address) { return address ? utf8ToUtf16(engine_.exe->wideString(address)) : std::u16string(); };
    std::u16string english = wide(kEnglishForm);
    if (const size_t hole = english.find(u"%s"); hole != std::u16string::npos) english.replace(hole, 2, wide(words.english));
    for (Text& text : texts_) {
        text.x = static_cast<int>(at.left() + 302.0f);
        text.y = static_cast<int>(at.top() + 11.0f);
        text.clear();
    }
    texts_[0].setText(wide(words.japanese), -1);
    texts_[1].setText(english, -1);
    speechLeft_ = 180;
}

void LitbusPractice::showEvent(std::vector<practice::EventPage> pages) {
    clearWords();
    for (Task* task : engine_.tasks->all())
        if (auto* event = dynamic_cast<LitbusPracticeEvent*>(task)) return event->show(*this, std::move(pages));
}

void LitbusPractice::showGuide(int slot, int cell) { scene_->showGuide(slot, cell); }
void LitbusPractice::hideGuide(int slot) { scene_->hideGuide(slot); }

// 0x5a6cb7
void LitbusPractice::hideWords() {
    speechLeft_ = 0;
    clearWords();
}

// 0x5a79e0
void LitbusPractice::clearWords() {
    scene_->at(kFace).shown = scene_->at(kBox).shown = false;
    follow(kFace);
    follow(kBox);
    for (Text& text : texts_) text.clear();
}

// ---- what is seen

// What has changed goes into the picture; the rest is as its films and moves have left it.
void LitbusPractice::wear(Image& image, const practice::Sprite& s, practice::Sprite& last) {
    for (size_t i = 0; i < 4; ++i) {
        if (s.x[i] != last.x[i]) image.place[i].x.put(s.x[i]);
        if (s.y[i] != last.y[i]) image.place[i].y.put(s.y[i]);
    }
    if (s.anchorX != last.anchorX || s.anchorY != last.anchorY) image.setCentre(s.anchorX, s.anchorY);
    if (s.u != last.u || s.v != last.v || s.w != last.w || s.h != last.h) {
        // Written as they are: the field's begins up to four dots before its picture (0x59917f, 0x59923c).
        image.sourceX = s.u;
        image.sourceY = s.v;
        image.sourceWidth = s.w;
        image.sourceHeight = s.h;
    }
    if (s.width != last.width || s.height != last.height || s.w != last.w || s.h != last.h) {
        image.width = s.width;
        image.height = s.height;
    }
    if (s.rgb != last.rgb || s.alpha != last.alpha) image.setColor(s.alpha, s.rgb & 0xff, s.rgb >> 8 & 0xff, s.rgb >> 16 & 0xff);  // as it lies at +0x460: red first
    if (s.mirrored != last.mirrored) image.flip = s.mirrored ? 1 : 0;
    if (s.squeezed && !last.squeezed) zoomAt(image.scale, 0.8f, 0.8f, 0.0f, 0.0f);  // 0x59bd50
    if (s.shown != last.shown) {
        if (s.shown) image.show(0);
        else image.visible = false;
    }
    last = s;
}

void LitbusPractice::follow(int offset) {
    Shown& shown = shown_[static_cast<size_t>(offset - practice::Scene::kFirst) / 4];
    const practice::Sprite& sprite = scene_->at(offset);
    if (sprite.serial != shown.last.serial) {
        const bool plain = offset == kBox || offset == kFace || (offset >= 0xe44 && offset <= 0xe50) || (offset >= 0xff0 && offset <= 0xff8);
        if (shown.image) list_->remove(*shown.image);
        shown.image = sprite.picture ? list_->open(sprite.picture) : nullptr;
        if (shown.image) shown.image->standsStill = paused_;
        shown.last = practice::Sprite{};
        shown.last.serial = sprite.serial;
        if (shown.image) {
            if (!plain) shown.image->smooth = sprite.smooth ? 1 : 0, shown.image->params.linear = sprite.smooth;  // +0x4cf, +0x489
            if (sprite.light != 0) shown.image->params.toneOverride = engine_.textures->toneCurve(99 + sprite.light);
        }
    }
    if (!shown.image) return;
    Image& image = *shown.image;
    const practice::Sprite before = shown.last;
    wear(image, sprite, shown.last);
    if (sprite.films != before.films) {
        Image::ListAnimation& film = image.list;
        film.parts = sprite.parts ? films_->parts(sprite.parts) : nullptr;
        film.sized = false;
        film.next = sprite.next ? films_->keys(sprite.next) : nullptr;
        film.again = sprite.again ? films_->keys(sprite.again) : nullptr;
        film.hideAtEnd = sprite.goesAtEnd ? 1 : 0;
        film.until = engine_.motion.now;
        if (film.next && !film.again && film.next->part >= 0) film.alpha = film.next->alpha;  // +0x1780, in 0x45ec00
    }
    image.list.firstPart = static_cast<int16_t>(sprite.first);
    if (sprite.slides != before.slides) {  // 0x59c020
        image.moveSlotTo(0, real(sprite.slideX), real(sprite.slideY), 12, 0);
        image.move[0].kind = 1;
    }
    if (sprite.fades != before.fades) {
        if (sprite.comes) image.show(12);
        else image.fadeOut(12);
    }
}

// +0x9e8. Its pictures stand still with it (0x472cd0), but not the menu's (+0x46a = 0 at 0x596fe5, 0x597049, 0x59708a). They are
// stepped before this task's own drawing begins, so they have to know it here.
void LitbusPractice::pause(bool stands) {
    paused_ = stands;
    for (const Shown& each : shown_)
        if (each.image) each.image->standsStill = stands;
}

void LitbusPractice::drawSpeech() {
    Shown& box = shown_[static_cast<size_t>(kBox - practice::Scene::kFirst) / 4];
    if (!box.image || !box.image->visible) return;
    box.image->draw(255);
    texts_[english() ? 1 : 0].draw(255);
}

void LitbusPractice::draw(DrawStep drawStep) {
    if (drawStep != DrawStep::Scene || !drawn_ || !scene_) return;
    // What the films, moves and fades have made of the pictures since.
    for (int offset = practice::Scene::kFirst; offset < practice::Scene::kEnd; offset += 4) {
        Shown& shown = shown_[static_cast<size_t>(offset - practice::Scene::kFirst) / 4];
        if (!shown.image) continue;
        const Image& image = *shown.image;
        practice::Sprite& s = scene_->at(offset);
        const auto back = [&](auto practice::Sprite::*field, auto value) {
            if (s.*field == shown.last.*field) s.*field = value;
            shown.last.*field = value;
        };
        back(&practice::Sprite::shown, image.visible);
        back(&practice::Sprite::u, image.sourceX);
        back(&practice::Sprite::v, image.sourceY);
        back(&practice::Sprite::w, image.sourceWidth);
        back(&practice::Sprite::h, image.sourceHeight);
        back(&practice::Sprite::width, image.width);
        back(&practice::Sprite::height, image.height);
        back(&practice::Sprite::anchorX, image.centreX[0]);
        back(&practice::Sprite::anchorY, image.centreY[0]);
        if (image.move[0].frames > 0 && s.x[0] == shown.last.x[0] && s.y[0] == shown.last.y[0]) {
            s.x[0] = shown.last.x[0] = image.place[0].x.value();
            s.y[0] = shown.last.y[0] = image.place[0].y.value();
        }
    }
    field_->stepCurtain(frameStep());
    scene_->step();

    // Before them all, behind the backdrop; in the parts 30 to 32 after the map, later never.
    const int part = field_->part;
    Canvas& canvas = *engine_.canvas;
    practice::Scene::Clip clip = practice::Scene::Clip::None;
    for (size_t i = 0; i <= scene_->drawn.size(); ++i) {
        if (i == scene_->speechAt) {
            if (speechLeft_ > 0) {
                --speechLeft_;
            } else if (!speaking() && scene_->at(kBox).shown) {
                scene_->at(kBox).shown = scene_->at(kFace).shown = false;
                follow(kBox);
                follow(kFace);
                for (Text& text : texts_) text.clear();
            }
            if (part >= 30 && part <= 32) drawSpeech();
        }
        if (i == scene_->drawn.size()) break;
        const practice::Scene::Drawn& each = scene_->drawn[i];
        if (each.clip != clip) {
            clip = each.clip;
            const std::array<int, 4> r = scene_->rectangle(clip);
            canvas.clipRect(r[0], r[1], r[2], r[3]);
        }
        Shown& shown = shown_[static_cast<size_t>(each.offset - practice::Scene::kFirst) / 4];
        const practice::Sprite now = scene_->at(each.offset);
        scene_->at(each.offset) = each.offset == kFace ? now : each.sprite;  // the face may just have gone
        follow(each.offset);
        scene_->at(each.offset) = now;
        if (shown.image) shown.image->draw(each.alpha);
        if (i == 0 && part < 30) drawSpeech();
    }
    if (clip != practice::Scene::Clip::None) canvas.clipRect(0, 0, 0, 0);
    for (int offset = practice::Scene::kFirst; offset < practice::Scene::kEnd; offset += 4) follow(offset);

    plate(0, std::min(valueOf(shade_), 255));
    menuPictures();
    menuList_->draw();
    plate(0, std::min(valueOf(black_), 255));
}

}  // namespace nyan::luca
