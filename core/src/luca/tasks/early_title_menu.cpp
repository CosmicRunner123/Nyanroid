// The title of LITBUS_WIN32.exe: early_title_menu.hpp. Addresses without a name are that exe's.

#include "nyan/luca/tasks/early_title_menu.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/draw.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/game_files.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/sound_player.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/exit.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/options_menu.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/screen.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/start_effect.hpp"
#include "nyan/luca/tasks/title_look.hpp"
#include "nyan/luca/tasks/title_movie.hpp"

namespace nyan::luca {

namespace {

constexpr float kPi = 3.14159274f;

constexpr int kWhite = Screen::kWhite, kBlack = Screen::kBlack;

// Pictures.
constexpr int kMarks = 0xea75, kButtons = 0xea77, kGround = 0xea79, kBar = 0xea7c, kNight = 0xea7d, kCorner = 0xea7e, kLight = 0xea7f,
              kNewStart = 0xea80;

// Sounds: a loop under the third look, the one a button makes, the one under the lights.
constexpr int kLoop = 0x314b2, kChosen = 0x31510, kFlight = 0x31530;
constexpr int kMusic = 0x186be;  // +0x5ec0, written by the constructor alone
constexpr int kLoopChannel = 0, kFlightChannel = 2;  // 0xa66dd0, 0xa67310

// Sounds of the menus.
constexpr int kBack = 2, kMove = 3, kNo = 5;

// Variables.
constexpr int kReadSecond = 0x2ee2, kReadThird = 0x2ee5;
constexpr int kPlainStart = 0x2eef, kLastStart = 0x2f04, kHasStarted = 0x2f14;
constexpr int kFewerLights = 0x2ee6, kFewerLightsEnd = 0x2eec;  // each that is set takes one light away

// The scripts' names in the exe.
constexpr uint64_t kFirstScript = 0x79fb50, kSecondScript = 0x79fb5c;

constexpr int kDialogLeaves = 12;        // frames the question that led here stays at least
constexpr double kIdle = 20000.0;        // milliseconds
constexpr float kRowHeight = 88.0f;      // how far the second row pushes the first one up
constexpr int kMarkSize = 0x28;
constexpr float kFastFrames = 8.0f;

std::vector<std::vector<int>> rowsOf(const ExeImage& exe, const ExeTable& table) {
    std::vector<std::vector<int>> out;
    for (const ExeRow& row : readExeTable(exe, table)) {
        std::vector<int>& to = out.emplace_back();
        for (const ExeField& field : row) to.push_back(field.number);
    }
    return out;
}

// 0x45fe20.
bool goes(const Image& image) { return image.alpha.state == Fader<int>::Falling; }

// 0x462880.
bool onShow(const Image& image) {
    return image.stateNow() != -1 && image.visible && (image.alpha.state != Fader<int>::Rising || image.alpha.delay == 0.0f);
}

}  // namespace

// ---- how it appears: task::cTitleMenu::cStartEffect (vtable 0x79fae4), a fiber that covers the title and lets it be seen

class EarlyTitleMenu::Cover : public FiberTask {
public:
    explicit Cover(EarlyTitleMenu& title) : FiberTask(*title.engine().tasks), pictures(title.engine()), title_(title) {}

    ImageList pictures;  // +0x9d0
    int stage = 0;       // +0xa98

    void onStart() override { stage = 0; }  // 0x5417c0

    // 0x5417e0.
    void main() override {
        Engine& engine = title_.engine();
        Image* over = pictures.open(engine.screen().coveringPicture() == kWhite ? kWhite : kBlack);
        if (over) over->show(0);
        stage = 1;
        do Fiber::yield();
        while (stage == 1);
        if (engine.options->snapPointer == 2) title_.mouseToCursor();
        if (over && over->visible && !goes(*over)) over->fadeOut(60);
        const Input& input = *engine.input;
        while (over && over->stateNow() != -1 && over->alpha.edgeLength != 0.0f && over->visible) {
            if (input.keys.isPressed(bits(Key::Left, Key::Right, Key::Decide)) || input.pointers.tapped()) break;
            Fiber::yield();
        }
        end();
    }

    void draw(DrawStep step) override {  // 0x541a50
        if (step == DrawStep::Scene) pictures.draw();
    }
    void onEnd() override { pictures.unlink(); }

private:
    EarlyTitleMenu& title_;
};

// 0x53b280.
EarlyTitleMenu::EarlyTitleMenu(Engine& engine) : TitleMenu(engine), back_(engine), front_(engine) {
    cover_ = std::make_unique<Cover>(*this);
}

EarlyTitleMenu::~EarlyTitleMenu() = default;

// 0x53b750. Its pages, in the order of the exe; the cursor stands where the last story began.
void EarlyTitleMenu::init() {
    own_.resize(width, height);
    tasks().registerTask(*cover_, "StartEffect");
    tasks().add(engine_.saveLoad(), "task::SaveLoad");
    for (const char* name : {"task::ConfigWin", "task::CGMode", "task::MusicMode", "task::Keyword"}) {
        if (Task* page = engine_.findTask(name)) tasks().add(*page, name);
    }
    cursors_[0] = cursor_;
}

void EarlyTitleMenu::beforeFibers() {
    if (hasFocus()) engine_.languageIndicator().nextLanguage();
}

// 0x53b8f0. (Two voices, +0x9488 and +0x948c, may follow; nothing sets them.)
void EarlyTitleMenu::listFiles(FileList& wanted) {
    for (const int id : {kGround, kGround + 1, kGround + 2, kBar, kButtons, kMarks, kNight, kCorner, kLight, kNewStart})
        wanted.add(FileKind::Images, id);
    for (const int id : {kLoop, kChosen, kFlight}) wanted.add(FileKind::Effects, id);
    wanted.add(FileKind::Music, kMusic);
}

// 0x53bce0.
void EarlyTitleMenu::onStart() {
    requestFiles();
    shown = itemsShown = false;
    blink_ = 0;
    lightGoesRound_ = false;
    takesInput = true;
    tasks().findActive();
    white_.put(0);
    black_.put(0);
}

// 0x53bcb0: while the lights fly the player's keys for skipping count, though no story is on.
void EarlyTitleMenu::frameStartSecond() {
    if (startedWithParents() && lightsFly_) engine_.messageWin().runsDuring[1] = true;
}

// 0x541600, 0x5464b0. Of its pages it ends only its own, not the save page and the options: a save is loaded from here, too.
void EarlyTitleMenu::onEnd() {
    dropParts();
    for (auto& buttons : buttons_) buttons.clear();
    marks_ = bars_ = {};
    light_ = night_ = corner_ = newStart_ = nullptr;
    cover_->end();
    capturedStep.reset();
}

double EarlyTitleMenu::counter() const { return engine_.clock->counter(); }

bool EarlyTitleMenu::busy(Fader<int>& fader) {
    fader.step(engine_.motion, engine_.motionRules);
    return fader.busy();
}

int EarlyTitleMenu::valueOf(Fader<int>& fader) {
    fader.step(engine_.motion, engine_.motionRules);
    return fader.value();
}

void EarlyTitleMenu::fadeOut(Image* image) {
    if (image && image->visible && !goes(*image)) image->fadeOut(15);
}

void EarlyTitleMenu::fadeIn(Image* image) {
    if (image) image->show(15);
}

void EarlyTitleMenu::playMusic() { engine_.scriptSounds().playMusic(kMusic, 2, 1.0f); }

void EarlyTitleMenu::playTrack(int id, int delayMs) {
    if (id == 0) engine_.scriptSounds().stopMusic(0, true);
    else engine_.scriptSounds().playMusic(id, 2, 1.0f, delayMs);
}

// ---- the pictures

void EarlyTitleMenu::addButton(int column, const std::vector<int>& place, const std::vector<int>& lit) {
    std::vector<Button>& to = buttons_[static_cast<size_t>(column)];
    Button& button = to.emplace_back();
    button.plain = back_.open(kButtons);
    if (!button.plain) return;
    // The buttons lie in the second layer, which the cursor's row moves.
    button.plain->layerIndex = 1;
    button.plain->setPart(static_cast<float>(place[0]), static_cast<float>(place[1]), static_cast<float>(place[2]),
                          static_cast<float>(place[3]), place[4], place[5]);
    button.plain->show(0);
    Image* over = back_.open(kButtons);
    if (over) {
        over->layerIndex = 1;
        over->linked = button.plain;
        over->setSource(static_cast<float>(lit[0]), static_cast<float>(lit[1]), static_cast<float>(lit[2]), static_cast<float>(lit[3]));
    }
    button.lit = over;
    TouchAreas::Area area;
    area.id = static_cast<int>(to.size()) - 1;
    area.box = [picture = button.plain] { return TouchAreas::Box{picture->left(), picture->top(), picture->width, picture->height}; };
    areas_[static_cast<size_t>(column)].add(std::move(area));
}

void EarlyTitleMenu::layOut() {
    back_.unlink();
    front_.unlink();
    for (auto& buttons : buttons_) buttons.clear();
    for (TouchAreas& areas : areas_) areas.unlink();
    bars_ = {};
    newStart_ = nullptr;

    back_.makeLayers();
    Layer& moves = back_.layers()[1];
    moves.baseX = moves.baseY = 0.0f;
    moves.place[0].put(0.0f, 0.0f);
    if (Image* image = back_.open(kGround + look_)) {
        ground = back_.track(*image);
        image->show(0);
    }

    const ExeImage& exe = *engine_.exe;
    namespace lb = little_busters;
    const std::array<std::pair<const ExeTable*, const ExeTable*>, 3> tables{
        {{&lb::kTitleButtons, &lb::kTitleButtonsLit}, {&lb::kTitleButtons2, &lb::kTitleButtonsLit2}, {&lb::kTitleButtons3, &lb::kTitleButtonsLit3}}};
    if (look_ == Third) {
        bars_[0] = back_.open(kBar);
        bars_[1] = back_.open(kBar);
        if (bars_[0]) bars_[0]->setPlace(0, 0x23c), bars_[0]->show(0);
        if (bars_[1]) bars_[1]->setPlace(0, 0x294);
    }
    const auto places = rowsOf(exe, *tables[static_cast<size_t>(look_)].first);
    const auto lit = rowsOf(exe, *tables[static_cast<size_t>(look_)].second);
    for (size_t i = 0; i < places.size(); ++i) addButton(0, places[i], lit[i]);
    if (look_ == Second && !appeared_) {
        // "Start" is written while the player looks, the first time this look is seen.
        buttons_[0][0].plain->visible = false;
        newStart_ = back_.open(kNewStart);
        if (newStart_) {
            newStart_->setPlace(0x39, 0x23d);
            newStart_->setPart(static_cast<float>(0x39), static_cast<float>(0x23d), 0.0f, 0.0f, 0xc0, 0x30);
            newStart_->show(0);
        }
        cursors_[0] = 0;
    }
    if (look_ == Third) {
        const auto below = rowsOf(exe, lb::kTitleSubButtons), belowLit = rowsOf(exe, lb::kTitleSubButtonsLit);
        for (size_t i = 0; i < below.size(); ++i) {
            addButton(1, below[i], belowLit[i]);
            buttons_[1][i].plain->hide();
        }
        buttons_[1][0].label = kFirstScript;
        buttons_[1][1].label = kSecondScript;
        for (Button& button : buttons_[1]) button.task = &engine_.script();
    }
    std::vector<Button>& first = buttons_[0];
    const auto give = [&](Row row, FiberTask* task, int mode) {
        first[static_cast<size_t>(row)].task = task;
        first[static_cast<size_t>(row)].mode = mode;
    };
    give(Row::Start, &engine_.script(), kUnset);
    first[0].label = look_ == Second ? kSecondScript : kFirstScript;
    give(Row::Load, &engine_.saveLoad(), 1);
    give(Row::Options, engine_.findTask("task::ConfigWin"), 0);
    give(Row::Pictures, engine_.findTask("task::CGMode"), 0);
    give(Row::Music, engine_.findTask("task::MusicMode"), 0);
    give(Row::Keyword, engine_.findTask("task::Keyword"), 0);
    give(Row::Exit, &engine_.exit(), -1);

    for (size_t i = 0; i < marks_.size(); ++i) {
        Image* mark = marks_[i] = back_.open(kMarks);
        if (!mark) continue;
        mark->setSource(static_cast<float>(i == 0 ? 0 : kMarkSize), 0.0f, static_cast<float>(kMarkSize), static_cast<float>(kMarkSize));
        mark->nudge.put(static_cast<float>(i == 0 ? 10 : width - 0x32), static_cast<float>(0x240));
        mark->show(0);
    }
    marksSince_ = counter();

    night_ = front_.open(kNight);
    light_ = front_.open(kLight);
    if (light_) {
        light_->params.mode = kModeAdd;
        light_->params.linear = true;
    }
    corner_ = front_.open(kCorner);
}

// 0x540dd0.
void EarlyTitleMenu::prepareDraw() {
    if (!engine_.script().startedWithParents() && capturedStep && !captureIsMine() && engine_.screen().capture().filled()) keepPicture();
    if (!shown || !back_.layers()) return;
    rowsUp_.step(engine_.motion, engine_.motionRules);
    const float up = rowsUp_.value() * -kRowHeight;
    Layer& moves = back_.layers()[1];
    // (Without the second row the columns' place counts, which is 0.)
    moves.place[0].put(0.0f, up);
    for (Image* bar : bars_)
        if (bar) bar->nudge.put(0.0f, up);
}

// 0x540f00.
void EarlyTitleMenu::draw(DrawStep step) {
    if (step != DrawStep::Scene || !shown) return;
    back_.draw();
    const double now = counter();
    // (Under a picture of the whole screen the glow and the marks begin anew: 0xa64dfc.)
    for (size_t i = 0; i < marks_.size(); ++i) {
        const float swing = std::cos(static_cast<float>(static_cast<int>(now - marksSince_)) * kPi / 20.0f) * (i == 0 ? 4.0f : -4.0f);
        if (marks_[i]) marks_[i]->setPlace(swing, 0.0f);
    }
    if (itemsShown && (hasFocus() || drawingRender() || blink_ != 0)) {
        int strength = 0xff;
        if (blink_ != 0) {
            strength = static_cast<int>(static_cast<float>(blink_ & 4) * 0.25f * 127.0f + 128.0f);
        } else if (const int since = static_cast<int>(now - glowSince_); since >= 0) {
            strength = 0x80 - static_cast<int>(std::cos(static_cast<float>(since) * kPi / 30.0f) * -127.0f);
        }
        const std::vector<Button>& buttons = row();
        const int at = cursors_[static_cast<size_t>(column_)];
        if (at >= 0 && at < static_cast<int>(buttons.size())) {
            const Button& button = buttons[static_cast<size_t>(at)];
            if (button.plain && button.lit && onShow(*button.plain)) button.lit->drawPlain(strength);
        }
    }
    front_.draw();
    if (lightsFly_ || lightGoesRound_) drawLights();
    const auto cover = [&](Fader<int>& fader, uint32_t colour) {
        const int alpha = std::min(valueOf(fader), 0xff);
        if (alpha == 0) return;
        engine_.canvas->fillRectAtTask(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height),
                                       static_cast<uint32_t>(alpha) << 24 | colour, kModeNormal);
    };
    cover(white_, 0xffffff);
    cover(black_, 0);
}

void EarlyTitleMenu::drawLights() {
    for (int i = 0; i < EarlyTitleLights::kPoints; ++i) {
        EarlyTitleLights::RingSpot ring;
        if (!lights_.grow(i, ring)) continue;
        // 0x430130: a circle of single lines.
        const int parts = std::max(static_cast<int>(ring.radius * kPi * 0.25f), 0x10);
        const uint32_t colour = static_cast<uint32_t>(ring.alpha) << 24 | 0xa88f70;
        float x = ring.x + ring.radius, y = ring.y;
        for (int part = 1; part <= parts; ++part) {
            const float angle = static_cast<float>(part) * kPi / static_cast<float>(parts / 2);
            const float nextX = std::cos(angle) * ring.radius + ring.x, nextY = ring.y - std::sin(angle) * ring.radius;
            engine_.canvas->lineAtTask(x, y, nextX, nextY, colour);
            x = nextX, y = nextY;
        }
    }
    if (!light_) return;
    EarlyTitleLights::Frame frame;
    frame.now = engine_.clock->now();
    frame.fast = engine_.script().mayShorten();
    frame.width = width, frame.height = height;
    frame.pictureWidth = light_->canvasWidth(), frame.pictureHeight = light_->canvasHeight();
    RandomGenerator& random = engine_.script().context().random;
    for (int i = 0; i < (lightGoesRound_ ? 1 : lights_.count); ++i) {
        const EarlyTitleLights::Spot spot = lightGoesRound_ ? lights_.flyRound(frame) : lights_.fly(i, frame, random);
        light_->setSize(spot.width, spot.height);
        const float x = spot.x - static_cast<float>(spot.width / 2), y = spot.y - static_cast<float>(spot.height / 2);
        light_->setPlace(x, y);
        light_->drawPlain(spot.alpha);
        if (spot.leavesRing) lights_.ringAt(i, static_cast<int>(x), static_cast<int>(y));
    }
}

void EarlyTitleMenu::beginLights(int passed, int length) {
    int count = EarlyTitleLights::kLights;
    for (int number = kFewerLights; number <= kFewerLightsEnd; ++number)
        if (engine_.script().variable(number) != 0) --count;
    lights_.begin(count, engine_.clock->now(), passed, length);
}

// 0x541330 draws it anew under a page: only the picture that is shared has to come back (keepPicture()). What has changed on it
// (the cursor of a mouse) is not drawn anew in this exe.
void EarlyTitleMenu::retakePicture(bool) {
    retakeLater = false;
    if (engine_.script().startedWithParents() || !capturedStep) return;
    keepPicture();
}

// 0x541470: the mouse goes to the button the cursor is on. Who asks looks at the setting first, but for comeBack() after a save.
void EarlyTitleMenu::mouseToCursor() {
    if (!startedWithParents()) return;
    const std::vector<Button>& buttons = row();
    const int at = cursors_[static_cast<size_t>(column_)];
    if (at < 0 || at >= static_cast<int>(buttons.size()) || !buttons[static_cast<size_t>(at)].plain) return;
    const Image& image = *buttons[static_cast<size_t>(at)].plain;
    engine_.input->moveCursor({static_cast<float>(static_cast<int>(image.width) / 2) + image.left(),
                               static_cast<float>(static_cast<int>(image.height) / 2) + image.top()});
}

// ---- MAIN, 0x53bdc0

void EarlyTitleMenu::main() {
    Script& script = engine_.script();
    look_ = lookFor(script.variable(kReadSecond) != 0, script.variable(kReadThird) != 0);
    if (step == 0) open();
    for (;;) {
        if (step == 0) {
            chosen = nullptr;
            leave(row()[static_cast<size_t>(useButtons())]);
        }
        if (step == 1) comeBack();
    }
}

void EarlyTitleMenu::open() {
    Screen& screen = engine_.screen();
    while (screen.opening()) Fiber::yield();
    Dialog& dialog = engine_.dialog();
    while (dialog.startedWithParents() && static_cast<int>(counter() - dialog.openedAt) < kDialogLeaves) Fiber::yield();
    if (look_ == Third) engine_.sound->effect(kLoopChannel).play({.id = kLoop, .mode = 2});
    playMusic();
    cover_->start();
    while (cover_->startedWithParents() && cover_->stage == 0) Fiber::yield();
    column_ = 0;
    rowsUp_.put(0.0f);
    layOut();
    glowSince_ = counter() + 15;
    engine_.clock->countNextAsOne();
    if (screen.coveringPicture() != kWhite) screen.showPicture(kBlack, 0);
    cover_->stage = 2;
    glowSince_ = counter() - 30;
    while (!screen.takenOver()) Fiber::yield();
    dialog.end();
    shown = itemsShown = true;
    if (look_ == Second && !appeared_) appear();
    engine_.script().noteInput();
    firstTime = false;
}

void EarlyTitleMenu::appear() {
    while (cover_->startedWithParents()) Fiber::yield();
    if (newStart_) {
        newStart_->setCells(0xc0, 0x30, 0, 0x3f, 1);
        while (newStart_->stateNow() != -1 && newStart_->visible && newStart_->cells.now != newStart_->cells.last) Fiber::yield();
        newStart_->hide();
    }
    glowSince_ = counter() - 30;
    if (buttons_[0][0].plain) buttons_[0][0].plain->visible = true;
    appeared_ = true;
}

void EarlyTitleMenu::leave(const Button& button) {
    standAside();
    takesInput = false;
    tasks().findActive();
    dropParts();
    // (0x512990 would play a voice for the button; the title never asks it for one.)
    const uint64_t label = button.label;
    FiberTask* task = button.task;
    const int mode = button.mode;
    if (task == &engine_.script()) {
        Script& script = engine_.script();
        cursor_ = cursors_[static_cast<size_t>(column_)];
        script.openingAsked = 1;
        chosen = &script;
        const int number = engine_.scriptMachine().scripts().numberOf(engine_.exe->string(label));
        if (number >= 0) script.startAt(number, 0, true);
    } else {
        chosen = task;
        if (task) task->startWithMode(mode);
    }
    ++step;
}

void EarlyTitleMenu::comeBack() {
    while (chosen && chosen->startedWithParents()) Fiber::yield();
    const bool toCursor = chosen == &engine_.saveLoad();  // +0xade8, by the end of 0x4a3f50
    chosen = nullptr;
    listFiles(files);
    FileLoader& loader = tasks().host().files();
    files.complete(loader);
    files.request(loader);
    while (files.wait(loader)) Fiber::yield();
    layOut();
    shown = true;
    playMusic();
    takesInput = true;
    tasks().findActive();
    capturedStep.reset();
    while (engine_.screen().opening()) Fiber::yield();
    engine_.sound->music().ownVolume.reset();  // the music page has set it (0xa6b824 = 0x88e644)
    glowSince_ = counter() + 15;
    step = 0;
    if (look_ == Third) engine_.sound->effect(kLoopChannel).play({.id = kLoop, .mode = 2});
    if (toCursor || engine_.options->snapPointer == 2) mouseToCursor();
}

// ---- the buttons, 0x53cdc0

int EarlyTitleMenu::stepLeft(int cursor, const std::vector<bool>& usable) {
    while (--cursor >= 0)
        if (usable[static_cast<size_t>(cursor)]) return cursor;
    return 0;
}

int EarlyTitleMenu::stepRight(int cursor, const std::vector<bool>& usable) {
    while (++cursor < static_cast<int>(usable.size()))
        if (usable[static_cast<size_t>(cursor)]) return cursor;
    return static_cast<int>(usable.size()) - 1;
}

std::vector<bool> EarlyTitleMenu::usable() const {
    std::vector<bool> out;
    for (const Button& button : buttons_[static_cast<size_t>(column_)]) {
        const Image* image = button.plain;
        out.push_back(image && image->stateNow() != -1 && image->visible &&
                      (image->alpha.state != Fader<int>::Rising || image->alpha.delay == 0.0f));
    }
    return out;
}

bool EarlyTitleMenu::moved(int before) {
    if (cursors_[static_cast<size_t>(column_)] == before) return false;
    glowSince_ = counter() + 15;
    engine_.sound->playSystem(kMove);
    return true;
}

int EarlyTitleMenu::useButtons() {
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (savesSystemData) {
            if (engine_.screen().opening()) continue;
            savesSystemData = false;
            engine_.saveDataMan().writeSystemData(true);
            continue;
        }
        if (const int chosenNow = input(); chosenNow != kStays) return chosenNow;
        Script& script = engine_.script();
        if (look_ != Third && script.variable(kHasStarted) != 0 && script.sinceInput.elapsed(engine_.clock->now()) >= kIdle) idle();
    }
}

int EarlyTitleMenu::input() {
    Script& script = engine_.script();
    Input& in = *engine_.input;
    int& cursor = cursors_[static_cast<size_t>(column_)];
    const int count = static_cast<int>(row().size());
    const int before = cursor;
    if (in.pointers.down()) script.noteInput();
    // 0x53cf28 on: the finger rests (+0x330 of the pointers, 0x4fbed0), hasn't gone up or down more than sideways and doesn't flick.
    const float along = std::abs(in.pointers.dragX()), across = std::abs(in.pointers.dragY());
    if ((across < 10.0f || across < along) && in.pointers.steady() && in.pointers.earlyFlickX() == 0.0f &&
        in.pointers.earlyFlickY() == 0.0f) {
        if (const int under = areas().under(in.pointers); under >= 0 && under < count) {
            cursor = under;
            if (!moved(before)) glowSince_ = counter() + 15;
        }
    }
    if (!hasFocus()) return kStays;
    if (engine_.options->unused != 0 && in.mouse.moved) {
        const int now = cursor;
        if (const int under = areas().underMouse(in, {}); under >= 0 && under < count) {
            cursor = under;
            moved(now);
        }
    }
    if (in.pointers.tapped() && in.pointers.earlyFlickY() == 0.0f) {  // 0x4fe0e0
        script.noteInput();
        const int under = areas().under(in.pointers);
        if (under < 0 || under >= count) return kStays;
        cursor = under;
        return decide();
    }
    const Keys& keys = in.keys;
    const auto only = [&](Key key) { return (keys.held & ~bit(key)) == 0 && keys.isRepeated(bit(key)); };
    if (only(Key::Left) || only(Key::Right)) {
        script.noteInput();
        cursor = only(Key::Left) ? stepLeft(cursor, usable()) : stepRight(cursor, usable());
        moved(before);
        return kStays;
    }
    // (The shoulder keys, the page keys and swipes turn to another column; but the title says there is one: +0x5c74 is 1.)
    if (!in.pointers.down() && keys.isPressed(bit(Key::Decide)) && cursor >= 0) return decide();
    if (column_ > 0 && (keys.isPressed(bits(Key::Cancel, Key::Escape, Key::X, Key::Up)) || in.mouse.right.clicked() || in.pointers.flicksDown() ||
                        (engine_.options->wheelTurnsPages != 0 && in.mouse.wheel < 0))) {
        closeSecondRow();
    }
    return kStays;
}

int EarlyTitleMenu::decide() {
    const int cursor = cursors_[static_cast<size_t>(column_)];
    if (!row()[static_cast<size_t>(cursor)].task) {  // (all have one in the exe)
        engine_.sound->playSystem(kNo);
        return kStays;
    }
    if (cover_->startedWithParents()) cover_->end();
    if (look_ == Third && column_ == 0 && cursor == 0) {
        playStart(false);
        blinkFor();
        for (Button& button : buttons_[0]) fadeOut(button.plain);
        fadeOut(bars_[0]);
        column_ = 1;
        for (Button& button : buttons_[1]) fadeIn(button.plain);
        fadeIn(bars_[1]);
        rowsUp_.glide(1.0f, 15);
        for (;;) {
            rowsUp_.step(engine_.motion, engine_.motionRules);
            if (!rowsUp_.busy()) break;
            glowSince_ = counter() - 30;
            Fiber::yield();
        }
        if (engine_.options->snapPointer == 2) mouseToCursor();
        return kStays;
    }
    playStart(false);
    glowSince_ = counter() + 60;
    const bool story = cursor == 0;
    // (Two voices of the title would end here: +0x9498.)
    if (look_ == Third) engine_.sound->effect(kLoopChannel).fadeOutStop(60);
    blinkFor();
    if (story && startedWithParents()) startStory();
    return cursor;
}

void EarlyTitleMenu::closeSecondRow() {
    engine_.sound->playSystem(kBack);
    rowsUp_.glide(0.0f, 15);
    for (Button& button : buttons_[0]) fadeIn(button.plain);
    fadeIn(bars_[0]);
    for (Button& button : buttons_[1]) fadeOut(button.plain);
    fadeOut(bars_[1]);
    column_ = 0;
    for (;;) {
        rowsUp_.step(engine_.motion, engine_.motionRules);
        if (!rowsUp_.busy()) break;
        Fiber::yield();
    }
    if (engine_.options->snapPointer == 2) mouseToCursor();
}

// 0x31510 on a free channel of the script's. As a button's sound it follows the menus' volume (0x88e640), raised by what the two
// volumes are to each other at the start (0x88e88c / 0x88e890), so that it is as loud as an effect; here that is worked into the
// loudness, for the channel follows the effects' volume.
void EarlyTitleMenu::playStart(bool full) {
    float volume = 1.0f;
    if (!full) {
        const Options& now = *engine_.options;
        const Options first = OptionsRules::littleBusters(0).defaults;
        volume = static_cast<float>(first.effectVolume * 0xff / std::max(first.systemVolume, 1)) / 255.0f *
                 static_cast<float>(now.systemVolume) / static_cast<float>(std::max(now.effectVolume, 1));
    }
    engine_.scriptSounds().playEffect({.channel = -1, .id = kChosen, .volume = volume});
}

void EarlyTitleMenu::blinkFor() {
    blink_ = 30;
    while (blink_ > 0) {
        Fiber::yield();
        blink_ = std::max(blink_ - static_cast<int>(engine_.clock->units()), 0);
    }
}

// 0x4f0cd0(2): the story is to begin at once.
bool EarlyTitleMenu::skipAsked() {
    RunMarks& marks = engine_.script().marks;
    const Input& in = *engine_.input;
    if (marks.runMode != RunMarks::kNone || in.keys.isPressed(Action::NextWholeMessage)) {
        marks.runMode = RunMarks::kNextWhole;
        return true;
    }
    if (in.keys.isPressed(Action::SkipSwitch) || in.pointers.skipFlick()) marks.skipping = true;
    return false;
}

void EarlyTitleMenu::fadeToBlack() {
    black_.put(0xff);
    black_.rise(90, engine_.motionRules);
    engine_.scriptSounds().stopMusic(90, true);
    const Input& in = *engine_.input;
    RunMarks& marks = engine_.script().marks;
    while (busy(black_)) {
        Fiber::yield();
        if (in.keys.isPressed(Action::GoOn) || in.pointers.tapped() || in.pointers.skipAmount(false) != 0.0f) black_.finishWhole();
        if (in.keys.isPressed(Action::NextWholeMessage)) {
            marks.runMode = RunMarks::kNextWhole;
            black_.finishWhole();
        }
        if (in.keys.isPressed(Action::SkipSwitch) || in.pointers.skipFlick()) {
            marks.skipping = true;
            black_.finishWhole();
        }
    }
}

void EarlyTitleMenu::lightsUntilBlackFalls() {
    if (night_) night_->show(0);
    black_.fall(60, engine_.motionRules);
    while (busy(black_)) {
        Fiber::yield();
        if (skipAsked()) break;
        if (engine_.script().mayShorten()) black_.edgeElapsed += kFastFrames;
    }
}

void EarlyTitleMenu::pauseBeforeWhite() {
    int left = 0x10e;
    while (left > 0) {
        Fiber::yield();
        RunMarks& marks = engine_.script().marks;
        if (marks.runMode != RunMarks::kNone || engine_.input->keys.isPressed(Action::NextWholeMessage)) {
            marks.runMode = RunMarks::kNextWhole;
            return;
        }
        left -= static_cast<int>(engine_.clock->units());
        if (engine_.script().mayShorten()) left -= static_cast<int>(kFastFrames);
    }
}

void EarlyTitleMenu::whiteOut() {
    white_.put(0xff);
    white_.rise(0x84, engine_.motionRules);
    while (busy(white_)) {
        Fiber::yield();
        if (skipAsked()) break;
        if (engine_.script().mayShorten()) white_.edgeElapsed += kFastFrames;
    }
    engine_.screen().showPicture(kWhite, 0);
    lightsFly_ = false;
}

void EarlyTitleMenu::startStory() {
    fadeToBlack();
    itemsShown = false;
    for (Button& button : buttons_[0])
        if (button.plain) button.plain->hide();
    Script& script = engine_.script();
    script.setVariable(kHasStarted, 1);
    RandomGenerator& random = script.context().random;
    if (script.variable(kPlainStart) == 0 && script.variable(kLastStart) == 1) {
        beginLights(500, 1000);
        lights_.newPoints(random, true, 0, 0, true);
        lights_.narrow(engine_.clock->now());
        lightGoesRound_ = true;
        lightsUntilBlackFalls();
        pauseBeforeWhite();
        whiteOut();
        return;
    }
    if (column_ != 0) return;
    engine_.sound->effect(kFlightChannel).play({.id = kFlight, .mode = 2});
    beginLights(625, 1250);
    lights_.newPoints(random, true, 0, 0, true);
    lightsFly_ = true;
    lightsUntilBlackFalls();
    pauseBeforeWhite();
    playStart(true);
    whiteOut();
    engine_.sound->effect(kFlightChannel).stop(0);
}

void EarlyTitleMenu::idle() {
    black_.put(0xff);
    black_.rise(90, engine_.motionRules);
    while (busy(black_)) Fiber::yield();
    itemsShown = false;
    beginLights(625, 1250);
    lights_.newPoints(engine_.script().context().random, true, 0, 0, false);
    lightsFly_ = true;
    if (night_) night_->show(0);
    if (corner_) {
        corner_->show(0);
        corner_->setSize(corner_->canvasWidth(), corner_->canvasHeight());
        corner_->setPlace(static_cast<float>(width) - corner_->width - 12.0f, static_cast<float>(height) - corner_->height - 12.0f);
        corner_->color.fill(0xb4ffffff);
    }
    black_.fall(60, engine_.motionRules);
    while (busy(black_)) Fiber::yield();
    const Input& in = *engine_.input;
    while (!in.pointers.pressed() && !in.keys.isPressed(~uint64_t{1})) Fiber::yield();
    white_.put(0xff);
    white_.rise(0x50, engine_.motionRules);
    while (busy(white_)) Fiber::yield();
    if (night_) night_->visible = false;
    if (corner_) corner_->visible = false;
    lightsFly_ = false;
    white_.fall(60, engine_.motionRules);
    engine_.script().noteInput();
    itemsShown = true;
}

}  // namespace nyan::luca
