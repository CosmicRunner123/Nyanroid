// Around the maze of Little Busters! English Edition: tasks/litbus_maze_shows.hpp. Addresses are LITBUS_WIN32.exe's.

#include "nyan/luca/tasks/litbus_maze_shows.hpp"

#include <algorithm>
#include <cmath>

#include "nyan/luca/config_file.hpp"
#include "nyan/luca/context.hpp"
#include "nyan/luca/engine.hpp"
#include "nyan/luca/exe_image.hpp"
#include "nyan/luca/exe_tables.hpp"
#include "nyan/luca/fiber.hpp"
#include "nyan/luca/frame_clock.hpp"
#include "nyan/luca/image.hpp"
#include "nyan/luca/input.hpp"
#include "nyan/luca/loader.hpp"
#include "nyan/luca/tasks/dialog.hpp"
#include "nyan/luca/tasks/language_indicator.hpp"
#include "nyan/luca/tasks/litbus_maze.hpp"
#include "nyan/luca/tasks/message_log.hpp"
#include "nyan/luca/tasks/message_win.hpp"
#include "nyan/luca/tasks/save_data_man.hpp"
#include "nyan/luca/tasks/save_load.hpp"
#include "nyan/luca/tasks/script.hpp"
#include "nyan/luca/tasks/system_menu.hpp"

namespace nyan::luca {

namespace maze {

int shownFloor(int floor) {
    if (floor == 8) return 7;
    return floor > 8 ? floor - 9 : floor;
}

std::vector<int> lettersInRow(const std::vector<int>& widths, int between, int split, int gap, int screenWidth) {
    int all = split >= 0 ? gap : 0;
    for (const int width : widths) all += width + between;
    std::vector<int> places;
    int x = (screenWidth - all) / 2;
    for (size_t i = 0; i < widths.size(); ++i) {
        places.push_back(x + (split >= 0 && static_cast<int>(i) >= split ? gap : 0));
        x += widths[i] + between;
    }
    return places;
}

float letterWave(int frames) {
    if (frames < 1 || frames > 119) return 0.0f;
    constexpr float kPi = 3.1415927410125732f;  // 0x7bf930
    return static_cast<float>(std::sin(static_cast<double>(static_cast<float>(frames) * kPi / 60.0f))) * -112.0f;  // 0x7bfbd0, 0x7bffd8
}

ShowTables readShowTables(const ExeImage& exe) {
    namespace lb = little_busters;
    if (const LucaExe build = identifyExe(exe); build.game != LucaGame::LittleBusters || !build.knownBuild)
        fail("Luca System: the maze can't be read from this build of the exe");
    const auto cuts = [&](const ExeTable& table) {
        std::vector<Cut> out;
        for (const ExeRow& row : readExeTable(exe, table)) out.push_back({row[0].number, row[1].number, row[2].number, row[3].number});
        return out;
    };
    ShowTables t;
    t.floors = cuts(lb::kMazeFloorSigns);
    t.overLetters = cuts(lb::kMazeOverLetters);
    t.startLetters = cuts(lb::kMazeStartLetters);
    t.ways = cuts(lb::kMazeFloorWays);
    for (const ExeRow& row : readExeTable(exe, lb::kMazeFloorZooms)) t.zooms.push_back({static_cast<float>(row[0].real), static_cast<float>(row[1].real)});
    return t;
}

}  // namespace maze

namespace {

constexpr int kMiddle = Image::kMiddle;

constexpr int kFloorSigns = 0x63ab, kFloorPictures = 0x639d;
constexpr int kMapSheet = 0x63b2;
constexpr int kFrame = 0x6396, kBar = 0x6399;
constexpr int kStartLetters = 0x63b1, kOverLetters = 0x63af;
constexpr int kOverSound = 0x3137e;

constexpr int32_t kVarMapShown = 0x3c2;
constexpr int32_t kVarBar = 0x1f43, kBarFull = 0x2a8;
constexpr int32_t kVarAnswer = 0x1775;
constexpr int32_t kVarNothingBack = 26006;

// 0x484550.
bool taskRuns(const Task& task) { return task.startedWithParents() && (!task.usesPhases || task.phase() == Task::Phase::Run); }

void cutTo(Image& image, const maze::Cut& cut) {
    image.setSource(static_cast<float>(cut[0]), static_cast<float>(cut[1]), static_cast<float>(cut[2]), static_cast<float>(cut[3]));
}

}  // namespace

// ---- cLbFloorIO

LitbusLbFloorIO::LitbusLbFloorIO(Engine& engine) : LitbusEffect(engine), list_(engine) {}

LitbusLbFloorIO::Way LitbusLbFloorIO::read(ScriptVm& vm) {
    OperandReader& in = vm.asContext()->operands();
    Way way;
    way.kind = in.i16();
    way.from = maze::shownFloor(in.i16());
    way.to = maze::shownFloor(in.i16());
    return way;
}

void LitbusLbFloorIO::addFiles(FileList& list, const Way& way) {
    list.add(FileKind::Images, kFloorSigns);
    if (way.kind == 1)
        for (int floor = way.from; floor < way.to; ++floor) list.add(FileKind::Images, kFloorPictures + floor);  // 0x5dd140
}

void LitbusLbFloorIO::listFiles(FileList& list) { addFiles(list, way_); }

void LitbusLbFloorIO::startFromScript(ScriptVm& vm) {
    way_ = read(vm);
    if (jumping()) return;
    clearHurry();
    if (!startedWithParents()) startAgain();
    hold();
}

void LitbusLbFloorIO::scriptCommandAhead(ScriptVm& /*into*/, ScriptVm& look) {
    FileList files;
    addFiles(files, read(look));
    files.request(*engine_.loader);
}

void LitbusLbFloorIO::onStart() { sign_ = picture_ = nullptr; }

void LitbusLbFloorIO::main() {
    if (!tables_) tables_ = std::make_unique<maze::ShowTables>(maze::readShowTables(*engine_.exe));
    const auto goesOn = [&] { return !hurried() && !jumping(); };
    if (way_.kind == 1) picture_ = &list_.add();
    sign_ = &open(list_, kFloorSigns);
    followSkipping(list_);
    int floor = way_.kind == 1 ? way_.from : way_.to;
    int64_t since = clock();
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        // The floor before goes away.
        while (clock() - since >= 180 && clock() - since < 330 && goesOn()) Fiber::yield();
        showSign(floor);
        since = clock();
        if (way_.kind == 1 && floor < way_.to) showPicture(floor);
        while (clock() - since < 180 && goesOn()) Fiber::yield();
        if (floor == way_.to) break;
        if (picture_) picture_->fadeOut(120);
        slideY(*sign_, -120, 120);
        sign_->move[0].kind = 1;
        ++floor;
    }
    leave();
}

void LitbusLbFloorIO::showSign(int floor) {
    if (!isThere(*sign_)) showAs(*sign_, 0, 0, 0);
    // A way up never ends in the exe either; behind the table it reads on. No script asks for one.
    if (static_cast<size_t>(floor) < tables_->floors.size()) cutTo(*sign_, tables_->floors[static_cast<size_t>(floor)]);
    sign_->setPlace(kMiddle, engine_.height);
    slideY(*sign_, 0xfc, 0xf0);
    sign_->move[0].kind = 2;
    sign_->smooth = 1;
}

void LitbusLbFloorIO::showPicture(int floor) {
    take(*picture_, kFloorPictures + floor);
    const int width = picture_->canvasWidth(), height = picture_->canvasHeight();
    const int x = (engine_.width - width) / 2, y = (engine_.height - height) / 2;
    const auto which = static_cast<size_t>(floor % 4);
    const maze::Cut& way = tables_->ways.at(which);
    const std::array<float, 2>& zoom = tables_->zooms.at(which);
    showAs(*picture_, 120, 0, 0);
    picture_->setPlace(way[0] * engine_.width / 800 + x, way[1] * engine_.height / 600 + y);
    picture_->moveSlotTo(0, static_cast<float>(way[2] * engine_.width / 800 + x), static_cast<float>(way[3] * engine_.height / 600 + y), 300, 0);
    picture_->smooth = 1;
    const float cx = static_cast<float>(width / 2), cy = static_cast<float>(height / 2);
    zoomAt(picture_->scale, zoom[0], zoom[0], cx, cy);
    zoomOver(picture_->scale, zoom[1], zoom[1], cx, cy, 300, 0, 0);
}

// Through the sign to the floor.
void LitbusLbFloorIO::leave() {
    const int cx = static_cast<int>(sign_->width * 0.5f), cy = static_cast<int>(sign_->height * 0.5f);
    zoomOver(sign_->scale, 7.0f, 7.0f, static_cast<float>(cx), static_cast<float>(cy), 120, 1, 0);
    turnOver(*sign_, 60.0f, cx, cy, 120, 1, 0);
    sign_->alpha.delay = 80.0f;
    sign_->fadeOut(40);
    const auto busy = [&] { return zooms(*sign_) || sign_->turn[2].frames != 0.0f || sign_->turn[2].swing > 0 || sign_->fades(); };
    while (isThere(*sign_) && busy() && !hurried() && !jumping()) Fiber::yield();
    goOn();
}

void LitbusLbFloorIO::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

// ---- cLbEventMap

LitbusLbEventMap::LitbusLbEventMap(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusLbEventMap::listFiles(FileList& list) { list.add(FileKind::Images, kMapSheet); }

void LitbusLbEventMap::startFromScript(ScriptVm& vm) {
    if (vm.asContext()->operands().i16() == 1) {
        if (!startedWithParents()) startAgain();
        return;
    }
    if (!startedWithParents()) return;
    setVariable(kVarMapShown, 0);
    if (jumping()) return end();
    leaves_ = true;
}

void LitbusLbEventMap::onStart() {
    leaves_ = false;
    map_ = nullptr;
    setVariable(kVarMapShown, 1);
}

void LitbusLbEventMap::main() {
    map_ = &open(list_, kMapSheet);
    while (!leaves_) Fiber::yield();
    setVariable(kVarMapShown, 0);
}

void LitbusLbEventMap::draw(DrawStep step) {
    if (step != DrawStep::SceneOver || !map_) return;
    if (LitbusLb* const maze = LitbusLb::of(engine_)) maze->drawMap(*map_);
}

bool LitbusLbEventMap::rebuild() {
    if (variable(kVarMapShown) == 0) end();
    else if (!startedWithParents()) startAgain();
    return false;
}

// ---- cLbKaifuku

LitbusLbKaifuku::LitbusLbKaifuku(Engine& engine) : LitbusEffect(engine), list_(engine) {}

void LitbusLbKaifuku::listFiles(FileList& list) {
    list.add(FileKind::Images, kFrame);
    list.add(FileKind::Images, kBar);
}

void LitbusLbKaifuku::startFromScript(ScriptVm& /*vm*/) {
    if (jumping()) return setVariable(kVarBar, kBarFull);
    if (!startedWithParents()) startAgain();
    hold();
}

void LitbusLbKaifuku::main() {
    Image& frame = open(list_, kFrame);
    Image& bar = open(list_, kBar);
    showAs(frame, 0, 0, 0);
    frame.setPlace(20, -frame.canvasHeight());
    slideY(frame, 20, 12);
    while (slides(frame)) Fiber::yield();
    for (bool first = true;; first = false) {
        if (!first) Fiber::yield();
        if (jumping()) return setVariable(kVarBar, kBarFull);
        if (variable(kVarBar) >= kBarFull) break;
        setVariable(kVarBar, variable(kVarBar) + 4);
        const int width = variable(kVarBar) * bar.canvasWidth() / 1000;
        if (!isThere(bar) && width > 0) showAs(bar, 0, 0, 0);
        bar.setPlace(90, 23);
        bar.setSource(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(bar.canvasHeight()));
    }
    setVariable(kVarBar, kBarFull);
    frame.wait = 60.0f;
    slideY(frame, -frame.canvasHeight(), 12);
    bar.wait = 60.0f;
    slideY(bar, 4 - frame.canvasHeight(), 12);
    while (slides(frame)) Fiber::yield();
    goOn();
}

void LitbusLbKaifuku::draw(DrawStep step) {
    if (step == DrawStep::SceneOver) list_.draw();
}

// ---- the letters

LitbusLetterRow::LitbusLetterRow(Engine& engine) : LitbusEffect(engine), list_(engine) {}

bool LitbusLetterRow::comesBack() const {
    const Script& s = script();
    return s.restoringOrLoaded() || s.jumpedBack;
}

const maze::ShowTables& LitbusLetterRow::tables() {
    if (!tables_) tables_ = std::make_unique<maze::ShowTables>(maze::readShowTables(*engine_.exe));
    return *tables_;
}

void LitbusLetterRow::onStart() {
    step_ = 0;
    if (!comesBack()) return;
    if (taskRuns(engine_.messageWin())) engine_.messageWin().close(-1, false);  // 0x4ae460
    if (Task* const name = engine_.findTask("task::VcName"); name && name->startedWithParents()) name->end();
}

void LitbusLetterRow::draw(DrawStep step) {
    if (step == DrawStep::Scene) list_.draw();
}

void LitbusLetterRow::forgetDialog() const {
    Script& s = script();
    s.endRestore();  // 0x4c0970
    if (s.jumpedBack) engine_.dialog().end();
    s.jumpedBack = false;
}

// ---- cLbGameStart

LitbusLbGameStart::LitbusLbGameStart(Engine& engine) : LitbusLetterRow(engine) {}

void LitbusLbGameStart::listFiles(FileList& list) { list.add(FileKind::Images, kStartLetters); }

void LitbusLbGameStart::startFromScript(ScriptVm& vm) {
    if (jumping()) return;
    vm.notAtEnd = false;
    if (!startedWithParents()) startAgain();
}

void LitbusLbGameStart::onStart() {
    letters_.clear();
    LitbusLetterRow::onStart();
}

void LitbusLbGameStart::putUp() {
    constexpr int kFrames = 26, kFrom = 450, kY = 0x100, kBehind = 12;
    constexpr float kLarge = 6.0f;
    std::vector<int> widths;
    for (Image* const letter : letters_) widths.push_back(static_cast<int>(letter->width));
    places_ = maze::lettersInRow(widths, 0, 4, 30, engine_.width);
    for (size_t i = 0; i < letters_.size(); ++i) {
        Image& letter = *letters_[i];
        showAs(letter, comesBack() ? 0 : kFrames, 0, 0);
        letter.setPlace((i % 2 == 0 ? kFrom : -kFrom) + engine_.width / 2, kY);
        letter.alpha.delay = static_cast<float>(static_cast<int>(i) * kBehind);
        slideX(letter, places_[i], kFrames);
        const float cx = static_cast<float>(static_cast<int>(letter.width) / 2), cy = static_cast<float>(static_cast<int>(letter.height) / 2);
        zoomAt(letter.scale, kLarge, kLarge, cx, cy);
        zoomOver(letter.scale, 1.0f, 1.0f, cx, cy, kFrames, 0, 0);
    }
    if (!comesBack()) step_ = 1;
    since_ = clock();
}

// All of them come towards the player from the middle of the screen.
void LitbusLbGameStart::goAway() {
    constexpr int kFrames = 60;
    constexpr float kLarge = 6.0f;
    for (Image* const letter : letters_) {
        const float cx = static_cast<float>(engine_.width / 2) - letter->place[0].x.value();
        const float cy = static_cast<float>(static_cast<int>(letter->height) / 2 + 0x100) - letter->place[0].y.value();
        zoomAt(letter->scale, 1.0f, 1.0f, cx, cy);
        zoomOver(letter->scale, kLarge, kLarge, cx, cy, kFrames, 1, 0);
        letter->fadeOut(kFrames);
    }
    step_ = 3;
    since_ = clock();
}

bool LitbusLbGameStart::pressed() {
    const Keys& keys = engine_.input->keys;
    if (!keys.isPressed(Action::GoOn) && !keys.isPressed(Action::NextWholeMessage) && !tapped()) return false;
    wholeKey();
    if (step_ != 1) return true;
    for (Image* const letter : letters_) {
        letter->alpha.finishWhole();
        letter->finishMove();
        zoomAt(letter->scale, 1.0f, 1.0f, 0.0f, 0.0f);
    }
    step_ = 2;
    return true;
}

void LitbusLbGameStart::main() {
    Image& sheet = list_.add();
    // (The exe makes fifteen of them and uses nine.)
    take(sheet, kStartLetters);
    for (const maze::Cut& cut : tables().startLetters) {
        ImageRef& letter = list_.addRef();
        letter.refer(sheet);
        cutTo(letter, cut);
        letters_.push_back(&letter);
    }
    putUp();
    forgetDialog();
    bool seen = false;
    while (moving() && !(seen = pressed())) Fiber::yield();
    if (!seen) {
        since_ = clock();
        do {
            if (engine_.input->keys.isPressed(Action::GoOn) || hurried()) break;
            Fiber::yield();
        } while (clock() - since_ < 60);
    }
    if (!hurried()) {
        goAway();
        while (moving()) Fiber::yield();
    }
    goOn();
}

void LitbusLbGameStart::prepareDraw() {
    int busy = 0;
    if (step_ == 1) {
        if (hurried()) {
            for (size_t i = 0; i < letters_.size(); ++i) {
                Image& letter = *letters_[i];
                showAs(letter, 0, 0, 0);
                letter.finishMove();
                letter.setPlaceMixed(places_[i], letter.place[0].y.value());
                letter.setScale(1.0f);
            }
        } else {
            for (const Image* const letter : letters_) busy += letter->fades() ? 1 : 0;
        }
    } else if (step_ == 3) {
        for (const Image* const letter : letters_) busy += isThere(*letter) ? 1 : 0;
    } else {
        return;
    }
    if (busy == 0) ++step_;
}

// ---- cLbGameOver

LitbusLbGameOver::LitbusLbGameOver(Engine& engine) : LitbusLetterRow(engine) { commandsInOrder = true; }

void LitbusLbGameOver::listFiles(FileList& list) {
    for (int picture = 0x63ad; picture <= 0x63b0; ++picture) list.add(FileKind::Images, picture);
    list.add(FileKind::Effects, kOverSound);
}

void LitbusLbGameOver::startFromScript(ScriptVm& vm) {
    Context& c = *vm.asContext();
    c.shown.what = 102;
    c.shown.index = 0;
    const ByteSpan all = c.instruction().operands;
    ShownText text;
    const ScriptText words = c.operands().utf16Text();
    // One text for both languages.
    text.text[0] = text.text[1] = words.str();
    text.offset = static_cast<int32_t>(all.data() - c.script()->data().data()) + static_cast<int32_t>(c.operands().lastOffset());
    c.shown.texts[0] = text;
    vm.notAtEnd = false;
    if (!startedWithParents()) startAgain();
}

void LitbusLbGameOver::onStart() {
    letters_.clear();
    asking_ = 0;
    answer_ = 0;
    turned_ = false;
    LitbusLetterRow::onStart();
}

// The question's own keys count while it is open.
void LitbusLbGameOver::beforeFibers() {
    const Dialog& question = engine_.dialog2();
    if (asking_ != 0 && (question.answer < 0 || (!question.leaving && question.open()))) return;
    wholeKey();
}

void LitbusLbGameOver::putUp() {
    constexpr int kFrames = 20, kY = 156, kBehind = 8;
    std::vector<int> widths;
    for (Image* const letter : letters_) widths.push_back(static_cast<int>(letter->width));
    const std::vector<int> places = maze::lettersInRow(widths, 8, 4, 30, engine_.width);
    for (size_t i = 0; i < letters_.size(); ++i) {
        letters_[i]->alpha.delay = static_cast<float>(static_cast<int>(i) * kBehind);
        showAs(*letters_[i], comesBack() ? 0 : kFrames, 0, 0);
        letters_[i]->setPlace(places[i], kY);
    }
    if (script().rewindBegins()) {
        for (Image* const letter : letters_) {
            letter->alpha.finishWhole();
            letter->finishMove();
            letter->place[0].y.put(static_cast<float>(kY));
        }
        step_ = 2;
    } else if (!comesBack()) {
        step_ = 1;
    }
    since_ = clock();
}

void LitbusLbGameOver::playAgain() {
    for (size_t i = 0; i < letters_.size(); ++i) {
        Image& letter = *letters_[i];
        letter.wait = static_cast<float>(i * 8);
        slideYTo(letter, letter.place[0].y.value() + 96.0f, 40);  // 0x7bfc00
        letter.move[0].kind = 2;
    }
    since_ = clock();
    step_ = 3;
}

void LitbusLbGameOver::giveUp() {
    for (size_t i = 0; i < letters_.size(); ++i) {
        Image& letter = *letters_[i];
        letter.wait = static_cast<float>(i * 8);
        slideY(letter, engine_.height, 120);
        letter.move[0].kind = 1;
        letter.fadeOut(110);
    }
    since_ = clock();
    step_ = 5;
}

void LitbusLbGameOver::prepareDraw() {
    int busy = 0;
    if (step_ == 1) {
        for (size_t i = 0; i < letters_.size(); ++i) {
            const int frames = static_cast<int>(clock() - since_) - static_cast<int>(i) * 8;
            const bool cutShort = hurried();
            letters_[i]->place[2].y.put(cutShort ? 0.0f : maze::letterWave(frames));
            if (!cutShort && frames < 120) ++busy;
        }
    } else if (step_ == 3) {
        for (Image* const letter : letters_) {
            if (!isThere(*letter)) continue;
            ++busy;
            if (slides(*letter)) continue;
            slideY(*letter, -96, 60);
            letter->move[0].kind = 1;
            letter->fadeOut(59);
        }
    } else if (step_ == 5) {
        for (const Image* const letter : letters_) busy += isThere(*letter) ? 1 : 0;
    } else {
        return;
    }
    if (busy == 0) ++step_;
}

void LitbusLbGameOver::ask() {
    asking_ = 1;
    Dialog& question = engine_.dialog2();
    const uint64_t rows = little_busters::kMazeAgainOrEnd;
    question.ask(Dialog::kList, exeTexts(*engine_.exe, {rows, rows, 0}));
    question.lower = engine_.height / 16;
    if (atOnce_) question.boxFade.finishNow(engine_);
    atOnce_ = false;
    clearMarks();
}

bool LitbusLbGameOver::goesBack(bool mindTasks) {
    return script().rewindBegins(mindTasks) && script().history.count > 0 && variable(kVarNothingBack) == 0;
}

// What makes the script hurry on once there is an answer.
void LitbusLbGameOver::skipKeys() {
    RunMarks& marks = script().marks;
    Input& input = *engine_.input;
    const int32_t skipAll = engine_.options->skipAll;
    if (skipAll == 1 || (skipAll == 0 && script().lineRead())) {
        if (input.pointers.skipFlick()) {
            marks.skipping = true;
            marks.rewindMode = 0;
            if (input.pointers.down() && !input.pointers[0].used) marks.swipe = 2;
        }
        if (input.keys.isPressed(Action::SkipSwitch) && !input.keys.isHeld(Action::RewindWhileHeld)) {
            marks.skipping = true;
            marks.rewindMode = 0;
            input.hideCursor();
            input.keys.use(input.keys.of(Action::SkipSwitch));
        }
    }
    wholeKey();
}

void LitbusLbGameOver::menus() {
    Input& input = *engine_.input;
    Keys& keys = input.keys;
    TaskList& tasks = *engine_.tasks;
    if (keys.isPressed(Action::SystemMenu) || input.pointers.flicksUp() || (engine_.options->rightClick == 0 && input.mouse.right.clicked())) {
        if (!engine_.systemMenu().startedWithParents() && !tasks.anyTask(TaskRule::NoMenus)) engine_.systemMenu().start();
    } else if (((keys.isPressedAlone(Action::Log) && !keys.isPressed(bit(Key::Up))) || input.pointers.flicksDown()) &&
               !tasks.anyTask(TaskRule::NoLog)) {  // Up moves the question's cursor, whatever it does elsewhere: 0x5deba6
        input.pointers.use(0);
        if (engine_.messageLog().open(true)) playSystemSound(2);
    } else if (keys.isPressedAlone(Action::QuickLoad)) {
        if (!engine_.saveLoad().startedWithParents()) {
            const bool there = engine_.saveDataMan().quickLoad() == 1;  // [0xcac7c4]
            playSystemSound(there ? 2 : 5);
            if (there) engine_.saveLoad().startWithMode(SaveLoad::kQuickLoad);
        }
    } else if (!engine_.languageIndicator().nextLanguage() && keys.isPressedAlone(Action::QuickSave)) {
        if ((!input.pointers.down() || input.pointers[0].used) && !tasks.anyTask(TaskRule::NoMenus)) {
            engine_.saveDataMan().quickSave();
            keys.use(keys.of(Action::QuickSave));
        }
    }
    if (keys.isPressedAlone(Action::AutoMode)) {
        RunMarks& marks = script().marks;
        if (marks.autoMode == 0) engine_.messageWin().autoSince = engine_.clock->counter();
        marks.autoMode = marks.autoMode == 0 ? 1 : 0;
        keys.use(keys.of(Action::AutoMode));
    }
}

LitbusLbGameOver::Asked LitbusLbGameOver::waitForAnswer() {
    Dialog& question = engine_.dialog2();
    for (;;) {
        if (turned_) Fiber::yield();
        turned_ = true;
        if (question.answer >= 0) {
            skipKeys();
            if (question.leaving || !question.open()) return Asked::Answered;
        }
        if (asking_ > 1 || !question.hasFocus()) continue;
        menus();
        if (goesBack(true)) return question.answer < 0 ? Asked::GoesBack : Asked::Again;
    }
}

// The letters go; the player may still go back to the question.
bool LitbusLbGameOver::lettersGone() {
    MessageWin& window = engine_.messageWin();
    const Dialog& other = engine_.dialog();
    while (moving()) {
        bool back = false;
        if (window.question == MessageWin::kJumpBack && !other.open() && other.answer == 1) {
            window.question = MessageWin::kNoQuestion;
            back = true;
        } else if (!other.open()) {
            skipKeys();
            back = goesBack(false);
        }
        if (back) {
            rule(TaskRule::NoRewinding) = rule(TaskRule::Selection) = false;
            putUp();
            return false;
        }
        Fiber::yield();
    }
    return true;
}

void LitbusLbGameOver::rememberPlace() {
    script().pushUndo();     // 0x4bf110
    script().pushHistory();  // 0x4be7e0
}

void LitbusLbGameOver::close() {
    script().marks.filmRuns = false;
    takesInput = false;
    engine_.tasks->findActive();
    rule(TaskRule::Selection) = false;
}

void LitbusLbGameOver::main() {
    atOnce_ = script().fromSave;
    asking_ = 0;
    for (const maze::Cut& cut : tables().overLetters) {
        letters_.push_back(&open(list_, kOverLetters));
        cutTo(*letters_.back(), cut);
    }
    followSkipping(list_);
    putUp();
    forgetDialog();
    if (!jumping()) playSound(kOverSound);
    while (moving()) Fiber::yield();
    script().marks.runMode = RunMarks::kNone;
    do {
        Asked asked;
        do {
            ask();
            asked = waitForAnswer();
        } while (asked == Asked::Again);
        if (asked == Asked::GoesBack) {
            engine_.dialog2().end();
            script().goBack(false);
            end();
            return close();
        }
        if (asking_ == 1) script().readAheadAnew();
        asking_ = 2;
        rule(TaskRule::NoRewinding) = rule(TaskRule::Selection) = true;
        script().marks.filmRuns = false;
        answer_ = engine_.dialog2().answer == 1 ? 0 : 1;
        if (answer_ == 0) playAgain();
        else giveUp();
    } while (!lettersGone());
    rememberPlace();
    setVariable(kVarAnswer, answer_);
    goOn();
    rule(TaskRule::NoRewinding) = false;
    close();
}

void LitbusLbGameOver::onEnd() {
    engine_.dialog2().end();
    script().marks.filmRuns = false;
}

// A jump begins at the question: the row under the cursor is the answer.
void LitbusLbGameOver::onScriptInit() {
    setVariable(kVarAnswer, engine_.dialog2().list.cursorItem());
    engine_.dialog2().end();
    rememberPlace();
    end();
}

}  // namespace nyan::luca
